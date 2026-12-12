/* job.c - the parts of both programs that are not about carving. */
#include "seam.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool parse_count(const char *text, int min, int *value)
{
    char *end;
    errno = 0;
    long n = strtol(text, &end, 10);
    if (errno || end == text || *end != '\0' || n < min || n > INT_MAX) return false;
    *value = (int)n;
    return true;
}

static void job_free(Job *job)
{
    work_free(&job->work);
    image_free(&job->img);
}

int job_open(Job *job, const char *input, const char *output, const char *seams)
{
    memset(job, 0, sizeof *job);
    job->output = output;

    if (!parse_count(seams, 0, &job->seams)) {
        fprintf(stderr, "error: SEAMS must be a whole number, 0 or more\n");
        return 2;
    }
    if (strcmp(input, output) == 0) {
        fprintf(stderr, "error: OUTPUT would overwrite INPUT\n");
        return 2;
    }
    if (!image_open(&job->img, input)) return 1;
    job->old_width = job->img.width;

    if (job->seams >= job->img.width) {
        fprintf(stderr, "error: cannot remove %d seams from an image %d pixels wide\n",
                job->seams, job->img.width);
        job_free(job);
        return 1;
    }
    if (!work_init(&job->work, &job->img)) {
        fprintf(stderr, "error: not enough memory\n");
        job_free(job);
        return 1;
    }
    return 0;
}

int job_finish(Job *job, const char *version, int threads, const StageTimes *times)
{
    const Image *img = &job->img;
    int status = 0;

    if (strcmp(job->output, "-") != 0 && !image_save_png(img, job->output)) {
        status = 1;
    } else {
        printf("version    %s\n", version);
        printf("threads    %d\n", threads);
        printf("size       %dx%d -> %dx%d\n", job->old_width, img->height, img->width, img->height);
        printf("energy     %.6f s\n", times->energy);
        printf("cost       %.6f s\n", times->cost);
        printf("backtrack  %.6f s\n", times->backtrack);
        printf("removal    %.6f s\n", times->removal);
        printf("total      %.6f s\n", times->total);
        printf("checksum   %016" PRIx64 "\n", image_checksum(img));
    }
    job_free(job);
    return status;
}
