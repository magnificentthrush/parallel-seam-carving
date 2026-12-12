/* dp.c - stages 2 and 3: find the cheapest seam with dynamic programming.
 *
 * cost[row][col] = energy[row][col]
 *                + min(cost[row-1][col-1], cost[row-1][col], cost[row-1][col+1])
 *
 * The algorithm is from Avidan and Shamir, "Seam carving for content-aware
 * image resizing", ACM Transactions on Graphics 26(3), 2007.
 */
#include "seam.h"

void compute_cost_span(const Image *img, const int32_t *energy, int32_t *cost,
                       int row, int first_col, int last_col)
{
    const int width = img->width;
    const size_t start = (size_t)row * (size_t)img->stride;
    const int32_t *e = energy + start;
    int32_t *now = cost + start;

    if (first_col < 0) first_col = 0;
    if (last_col > width) last_col = width;

    if (row == 0) {
        for (int col = first_col; col < last_col; col++)
            now[col] = e[col];
        return;
    }

    const int32_t *above = now - img->stride;
    for (int col = first_col; col < last_col; col++) {
        int32_t best = above[col];
        if (col > 0 && above[col - 1] < best) best = above[col - 1];
        if (col < width - 1 && above[col + 1] < best) best = above[col + 1];
        now[col] = e[col] + best;
    }
}

int32_t find_seam(const Image *img, const int32_t *cost, int *seam)
{
    const int width = img->width;
    const int last = img->height - 1;
    const int32_t *line = cost + (size_t)last * (size_t)img->stride;

    /* Cheapest end point. Using < (not <=) keeps the leftmost on a tie. */
    int col = 0;
    for (int c = 1; c < width; c++)
        if (line[c] < line[col]) col = c;

    const int32_t total = line[col];
    seam[last] = col;

    /* Walk up, always taking the cheapest of the (up to) three cells above. */
    for (int row = last - 1; row >= 0; row--) {
        line -= img->stride;
        int first = col > 0 ? col - 1 : col;
        int end = col < width - 1 ? col + 1 : col;

        int best = first;
        for (int c = first + 1; c <= end; c++)
            if (line[c] < line[best]) best = c;

        col = best;
        seam[row] = col;
    }
    return total;
}
