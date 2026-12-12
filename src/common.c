/* common.c - timer, working memory and splitting work into ranges. */
#include "seam.h"

#include <stdlib.h>
#include <time.h>

double now_seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

bool work_init(Work *work, const Image *img)
{
    size_t cells = (size_t)img->stride * (size_t)img->height;

    /* calloc, so no stage can ever read uninitialised memory. */
    work->energy = calloc(cells, sizeof *work->energy);
    work->cost = calloc(cells, sizeof *work->cost);
    work->seam = calloc((size_t)img->height, sizeof *work->seam);

    if (!work->energy || !work->cost || !work->seam) {
        work_free(work);
        return false;
    }
    return true;
}

void work_free(Work *work)
{
    free(work->energy);
    free(work->cost);
    free(work->seam);
    work->energy = NULL;
    work->cost = NULL;
    work->seam = NULL;
}

void split_range(int count, int parts, int index, int *first, int *last)
{
    *first = (int)((long long)count * index / parts);
    *last = (int)((long long)count * (index + 1) / parts);
}
