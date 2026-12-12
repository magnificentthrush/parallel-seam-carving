/* test_stages.c - checks each stage on images small enough to verify fully.
 *
 * The main check: on hundreds of tiny random images, try EVERY possible seam
 * and confirm that the program picks exactly the cheapest, leftmost one.
 */
#include "seam.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ROWS 6

static int checks, failures;

static void check(bool ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

/* Image with random pixels. A small `levels` gives many ties. */
static Image random_image(int width, int height, int stride, int levels)
{
    Image img = {width, height, stride, malloc(3 * (size_t)stride * (size_t)height)};
    if (!img.pixels) exit(1);
    for (size_t i = 0; i < 3 * (size_t)stride * (size_t)height; i++)
        img.pixels[i] = (uint8_t)(rand() % levels * (255 / levels));
    return img;
}

static void compute_all_costs(const Image *img, Work *work)
{
    compute_energy(img, work->energy, 0, img->height);
    for (int row = 0; row < img->height; row++)
        compute_cost_span(img, work->energy, work->cost, row, 0, img->width);
}

/* Energy written the slow, obvious way, straight from the definition. */
static int pixel(const Image *img, int row, int col, int c)
{
    if (row < 0) row = 0;
    if (row >= img->height) row = img->height - 1;
    if (col < 0) col = 0;
    if (col >= img->width) col = img->width - 1;
    return img->pixels[3 * (row * img->stride + col) + c];
}

static int simple_energy(const Image *img, int row, int col)
{
    int sum = 0;
    for (int c = 0; c < 3; c++)
        sum += abs(pixel(img, row, col - 1, c) - pixel(img, row, col + 1, c)) +
               abs(pixel(img, row - 1, col, c) - pixel(img, row + 1, col, c));
    return sum;
}

/* Tries every seam, from the bottom row up and left to right, and keeps the
 * first cheapest one. That is the same tie rule as find_seam(). */
static int path[MAX_ROWS], best_path[MAX_ROWS];
static long best_cost;

static void try_all_seams(const Image *img, int row, int col, long cost)
{
    if (col < 0 || col >= img->width) return;
    path[row] = col;
    cost += simple_energy(img, row, col);
    if (row == 0) {
        if (best_cost < 0 || cost < best_cost) {
            best_cost = cost;
            memcpy(best_path, path, sizeof path);
        }
        return;
    }
    for (int step = -1; step <= 1; step++)
        try_all_seams(img, row - 1, col + step, cost);
}

static void test_against_every_seam(void)
{
    for (int n = 0; n < 600; n++) {
        int width = 1 + rand() % 7, height = 1 + rand() % MAX_ROWS;
        int stride = width + rand() % 3; /* as if seams were already removed */
        Image img = random_image(width, height, stride, n % 2 ? 2 : 255);
        Work work;
        if (!work_init(&work, &img)) exit(1);

        compute_all_costs(&img, &work);

        bool energy_ok = true;
        for (int row = 0; row < height; row++)
            for (int col = 0; col < width; col++)
                energy_ok &= work.energy[row * stride + col] == simple_energy(&img, row, col);
        check(energy_ok, "energy matches the definition");

        int32_t cost = find_seam(&img, work.cost, work.seam);
        best_cost = -1;
        for (int col = 0; col < width; col++)
            try_all_seams(&img, height - 1, col, 0);
        check(cost == best_cost, "seam cost is the true minimum");
        check(memcmp(work.seam, best_path, sizeof(int) * (size_t)height) == 0,
              "seam is the leftmost cheapest one");

        Image before = img;
        size_t bytes = 3 * (size_t)stride * (size_t)height;
        before.pixels = malloc(bytes);
        if (!before.pixels) exit(1);
        memcpy(before.pixels, img.pixels, bytes);
        remove_seam(&img, work.seam, 0, height);

        bool removal_ok = true;
        for (int row = 0; row < height; row++)
            for (int col = 0; col < width - 1; col++)
                for (int c = 0; c < 3; c++) {
                    int old_col = col < work.seam[row] ? col : col + 1;
                    removal_ok &= img.pixels[3 * (row * stride + col) + c] ==
                                  before.pixels[3 * (row * stride + old_col) + c];
                }
        check(removal_ok, "removal deletes only the seam pixels");

        image_free(&before);
        work_free(&work);
        image_free(&img);
    }
}

/* A cost table small enough to check by hand. */
static void test_known_table(void)
{
    Image img = {3, 3, 3, NULL};
    const int32_t energy[9] = {1, 4, 3,
                               5, 2, 6,
                               7, 8, 1};
    const int32_t expected[9] = {1, 4, 3,
                                 6, 3, 9,
                                 10, 11, 4};
    int32_t cost[9] = {0};
    int seam[3];

    for (int row = 0; row < 3; row++) compute_cost_span(&img, energy, cost, row, 0, 3);
    check(memcmp(cost, expected, sizeof cost) == 0, "known table: costs");
    check(find_seam(&img, cost, seam) == 4, "known table: total");
    check(seam[0] == 0 && seam[1] == 1 && seam[2] == 2, "known table: path");
}

/* The parallel version depends on this: doing the rows and columns in uneven
 * pieces must give the same answer as doing them all at once. */
static void test_uneven_pieces(void)
{
    const int width = 101, height = 67;
    Image img = random_image(width, height, width, 255);
    Work whole, pieces;
    if (!work_init(&whole, &img) || !work_init(&pieces, &img)) exit(1);
    size_t bytes = sizeof(int32_t) * (size_t)width * (size_t)height;

    compute_all_costs(&img, &whole);
    for (int parts = 2; parts <= 80; parts += 13) { /* also more parts than rows */
        int first, last;
        memset(pieces.energy, 0, bytes);
        memset(pieces.cost, 0, bytes);
        for (int p = parts - 1; p >= 0; p--) {
            split_range(height, parts, p, &first, &last);
            compute_energy(&img, pieces.energy, first, last);
        }
        for (int row = 0; row < height; row++)
            for (int p = parts - 1; p >= 0; p--) {
                split_range(width, parts, p, &first, &last);
                compute_cost_span(&img, pieces.energy, pieces.cost, row, first, last);
            }
        check(memcmp(whole.energy, pieces.energy, bytes) == 0, "energy in uneven pieces");
        check(memcmp(whole.cost, pieces.cost, bytes) == 0, "costs in uneven pieces");
    }

    /* Columns outside the image must be ignored, not written. */
    memset(pieces.cost, 0, bytes);
    for (int row = 0; row < height; row++)
        compute_cost_span(&img, pieces.energy, pieces.cost, row, -5, width + 5);
    check(memcmp(whole.cost, pieces.cost, bytes) == 0, "columns outside the image");

    work_free(&whole);
    work_free(&pieces);
    image_free(&img);
}

/* Ranges must touch with no gap or overlap, and differ by at most one item. */
static void test_split_range(void)
{
    for (int count = 0; count <= 40; count++)
        for (int parts = 1; parts <= 17; parts++) {
            int expected_first = 0, smallest = count, largest = 0;
            bool ok = true;
            for (int p = 0; p < parts; p++) {
                int first, last;
                split_range(count, parts, p, &first, &last);
                ok &= first == expected_first && last >= first;
                expected_first = last;
                if (last - first < smallest) smallest = last - first;
                if (last - first > largest) largest = last - first;
            }
            check(ok && expected_first == count && largest - smallest <= 1,
                  "ranges cover everything once and evenly");
        }
}

int main(void)
{
    srand(1); /* fixed seed: every run tests the same images */
    test_known_table();
    test_against_every_seam();
    test_uneven_pieces();
    test_split_range();
    printf("stages: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
