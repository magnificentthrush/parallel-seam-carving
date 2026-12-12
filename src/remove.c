/* remove.c - stage 4: delete one pixel per row and close the gap. */
#include "seam.h"

#include <string.h>

void remove_seam(Image *img, const int *seam, int first_row, int last_row)
{
    const size_t row_bytes = 3 * (size_t)img->stride;

    for (int row = first_row; row < last_row; row++) {
        uint8_t *gap = img->pixels + (size_t)row * row_bytes + 3 * (size_t)seam[row];
        size_t pixels_after = (size_t)(img->width - 1 - seam[row]);

        memmove(gap, gap + 3, 3 * pixels_after); /* ranges overlap: not memcpy */
    }
}
