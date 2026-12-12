/* image.c - open, generate, save and compare images.
 *
 * File reading and writing use the stb libraries by Sean Barrett
 * (https://github.com/nothings/stb, MIT or public domain).
 */
#include "seam.h"

#include <stdio.h>
#include <stdlib.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#define MAX_GENERATED_SIDE 20000

/* Small repeatable random generator (xorshift32), so that the generated
 * picture is the same on every machine. */
static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

static void set_pixel(Image *img, int row, int col, int r, int g, int b)
{
    uint8_t *p = img->pixels + 3 * ((size_t)row * (size_t)img->stride + (size_t)col);
    p[0] = (uint8_t)r;
    p[1] = (uint8_t)g;
    p[2] = (uint8_t)b;
}

/* Smooth background (cheap to delete) with a disc and a checkerboard on it
 * (expensive to delete). The two shapes should survive the carving. */
static void draw_scene(Image *img)
{
    const int w = img->width, h = img->height;
    const int unit = (w < h ? w : h) / 10 + 1; /* shapes scale with the image */
    uint32_t random = 2463534242u;

    for (int row = 0; row < h; row++) {
        for (int col = 0; col < w; col++) {
            int noise = (int)(next_random(&random) % 4);
            int shade = (int)(80L * row / h);
            int r = 110 + shade + noise, g = 150 + shade / 2 + noise, b = 215 - shade + noise;

            long dr = row - h / 2, dc = col - w / 4;
            bool disc = dr * dr + dc * dc < 4L * unit * unit;
            bool board = labs((long)row - h / 2) < 2L * unit &&
                         labs((long)col - 3L * w / 4) < 2L * unit;

            if (disc) {
                int light = (row + col) / (unit / 8 + 1) % 2 ? 60 : 0;
                r = 190 + light, g = 60 + light, b = 40;
            } else if (board) {
                int light = (row / (unit / 2 + 1) + col / (unit / 2 + 1)) % 2 ? 200 : 0;
                r = g = b = 30 + light;
            }
            set_pixel(img, row, col, r, g, b);
        }
    }
}

static bool generate(Image *img, int width, int height, bool flat)
{
    if (width < 1 || height < 1 || width > MAX_GENERATED_SIDE || height > MAX_GENERATED_SIDE) {
        fprintf(stderr, "error: generated size must be 1 to %d on each side\n", MAX_GENERATED_SIDE);
        return false;
    }

    img->width = img->stride = width;
    img->height = height;
    img->pixels = malloc(3 * (size_t)width * (size_t)height);
    if (!img->pixels) {
        fprintf(stderr, "error: not enough memory for a %dx%d image\n", width, height);
        return false;
    }

    if (flat) {
        for (int row = 0; row < height; row++)
            for (int col = 0; col < width; col++)
                set_pixel(img, row, col, 120, 120, 120);
    } else {
        draw_scene(img);
    }
    return true;
}

bool image_open(Image *img, const char *source)
{
    int width, height, channels, used = 0;

    if (sscanf(source, "gen:%dx%d%n", &width, &height, &used) == 2 && source[used] == '\0')
        return generate(img, width, height, false);
    if (sscanf(source, "flat:%dx%d%n", &width, &height, &used) == 2 && source[used] == '\0')
        return generate(img, width, height, true);

    img->pixels = stbi_load(source, &img->width, &img->height, &channels, 3);
    img->stride = img->width;
    if (!img->pixels) {
        fprintf(stderr, "error: cannot open '%s': %s\n", source, stbi_failure_reason());
        return false;
    }
    return true;
}

bool image_save_png(const Image *img, const char *path)
{
    if (!stbi_write_png(path, img->width, img->height, 3, img->pixels, 3 * img->stride)) {
        fprintf(stderr, "error: cannot write '%s'\n", path);
        return false;
    }
    return true;
}

void image_free(Image *img)
{
    free(img->pixels); /* stb also allocates with malloc */
    img->pixels = NULL;
}

uint64_t image_checksum(const Image *img)
{
    uint64_t hash = 14695981039346656037ull; /* FNV-1a, 64 bit */

    for (int row = 0; row < img->height; row++) {
        const uint8_t *p = img->pixels + 3 * (size_t)row * (size_t)img->stride;
        for (size_t i = 0; i < 3 * (size_t)img->width; i++) {
            hash ^= p[i];
            hash *= 1099511628211ull;
        }
    }
    return hash;
}
