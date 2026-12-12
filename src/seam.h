/* seam.h - shared types and functions for the serial and parallel programs.
 *
 * Every stage works on a RANGE of rows or columns, not on the whole image.
 * The serial program passes the full range. The parallel program passes each
 * thread its own range, so both run exactly the same arithmetic.
 *
 * All ranges are half-open: [first, last) includes first but not last.
 */
#ifndef SEAM_H
#define SEAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* RGB image, 8 bits per channel.
 * `width` shrinks by one for each seam removed. `stride` never changes, so
 * pixel (row, col) always starts at pixels[3 * (row * stride + col)]. */
typedef struct {
    int width;
    int height;
    int stride;
    uint8_t *pixels;
} Image;

/* Working memory for finding one seam. It is allocated once and reused.
 * energy and cost use the same layout as the image: [row * stride + col]. */
typedef struct {
    int32_t *energy; /* how noticeable each pixel is                     */
    int32_t *cost;   /* cheapest path from the top row down to each pixel */
    int *seam;       /* seam[row] = column to delete in that row          */
} Work;

/* Seconds spent in each stage. */
typedef struct {
    double energy;
    double cost;
    double backtrack;
    double removal;
    double total;
} StageTimes;

/* ---- common.c ---- */
double now_seconds(void);
bool work_init(Work *work, const Image *img);
void work_free(Work *work);

/* Splits `count` items into `parts` ranges that are as equal as possible and
 * gives back range number `index` (0, 1, ...). If there are more parts than
 * items, some ranges are empty. */
void split_range(int count, int parts, int index, int *first, int *last);

/* ---- job.c ---- */

/* Everything both programs need besides the carving itself. */
typedef struct {
    Image img;
    Work work;
    int seams;
    int old_width;
    const char *output;
} Job;

/* Reads a whole number of at least `min`. Returns false if it is not one. */
bool parse_count(const char *text, int min, int *value);

/* Checks the arguments, opens the image and allocates memory.
 * Returns 0, or the exit code to stop with after printing an error. */
int job_open(Job *job, const char *input, const char *output, const char *seams);

/* Saves the image, prints the report and frees everything.
 * Returns the exit code of the program. */
int job_finish(Job *job, const char *version, int threads, const StageTimes *times);

/* ---- image.c ---- */

/* Opens an image. `source` is a file name (PNG, JPG, BMP...) or:
 *   gen:WIDTHxHEIGHT   a generated scene, the same every time
 *   flat:WIDTHxHEIGHT  one single colour, so every seam is a tie */
bool image_open(Image *img, const char *source);
bool image_save_png(const Image *img, const char *path);
void image_free(Image *img);

/* One number that stands for all visible pixels. Two programs that print the
 * same checksum for the same input almost certainly made the same image. */
uint64_t image_checksum(const Image *img);

/* ---- energy.c ---- */

/* Stage 1. Writes energy for rows [first_row, last_row).
 * Reads one row of pixels above and below that range. */
void compute_energy(const Image *img, int32_t *energy, int first_row, int last_row);

/* ---- dp.c ---- */

/* Stage 2. Writes cost for columns [first_col, last_col) of one row.
 * Needs columns [first_col - 1, last_col + 1) of the row above to be done.
 * Columns outside the image are skipped. */
void compute_cost_span(const Image *img, const int32_t *energy, int32_t *cost,
                       int row, int first_col, int last_col);

/* Stage 3. Fills seam[] with the cheapest seam and returns its total cost.
 * If several seams tie, it takes the leftmost choice at every step. */
int32_t find_seam(const Image *img, const int32_t *cost, int *seam);

/* ---- remove.c ---- */

/* Stage 4. Deletes the seam pixel from rows [first_row, last_row).
 * Does NOT change img->width: the caller does that once, after all rows. */
void remove_seam(Image *img, const int *seam, int first_row, int last_row);

#endif
