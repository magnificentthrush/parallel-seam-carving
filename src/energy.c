/* energy.c - stage 1: score how noticeable each pixel is.
 *
 * Energy = colour change between the left and right neighbours
 *        + colour change between the upper and lower neighbours,
 * added up over red, green and blue. At the image edge, the missing neighbour
 * is replaced by the pixel itself.
 *
 * Integers only, so serial and parallel results can be compared exactly.
 */
#include "seam.h"

#include <stdlib.h>

void compute_energy(const Image *img, int32_t *energy, int first_row, int last_row)
{
    const int width = img->width;
    const size_t row_bytes = 3 * (size_t)img->stride;

    for (int row = first_row; row < last_row; row++) {
        const uint8_t *here = img->pixels + (size_t)row * row_bytes;
        const uint8_t *above = row > 0 ? here - row_bytes : here;
        const uint8_t *below = row < img->height - 1 ? here + row_bytes : here;
        int32_t *out = energy + (size_t)row * (size_t)img->stride;

        for (int col = 0; col < width; col++) {
            int left = col > 0 ? col - 1 : col;
            int right = col < width - 1 ? col + 1 : col;
            int sum = 0;

            for (int c = 0; c < 3; c++) {
                sum += abs(here[3 * left + c] - here[3 * right + c]);
                sum += abs(above[3 * col + c] - below[3 * col + c]);
            }
            out[col] = sum;
        }
    }
}
