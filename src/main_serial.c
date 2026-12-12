/* main_serial.c - the serial reference program.
 *
 * Usage: seam_serial INPUT OUTPUT SEAMS
 */
#include "seam.h"

#include <stdio.h>

static void carve(Image *img, Work *work, int seams, StageTimes *times)
{
    const double start = now_seconds();

    for (int s = 0; s < seams; s++) {
        double t0 = now_seconds();

        compute_energy(img, work->energy, 0, img->height);
        double t1 = now_seconds();

        for (int row = 0; row < img->height; row++)
            compute_cost_span(img, work->energy, work->cost, row, 0, img->width);
        double t2 = now_seconds();

        find_seam(img, work->cost, work->seam);
        double t3 = now_seconds();

        remove_seam(img, work->seam, 0, img->height);
        img->width--;
        double t4 = now_seconds();

        times->energy += t1 - t0;
        times->cost += t2 - t1;
        times->backtrack += t3 - t2;
        times->removal += t4 - t3;
    }
    times->total = now_seconds() - start;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr,
                "usage: %s INPUT OUTPUT SEAMS\n"
                "  INPUT   image file, or gen:WIDTHxHEIGHT, or flat:WIDTHxHEIGHT\n"
                "  OUTPUT  PNG file to write, or - to write nothing\n"
                "  SEAMS   how many pixels narrower the image should become\n",
                argv[0]);
        return 2;
    }

    Job job;
    int status = job_open(&job, argv[1], argv[2], argv[3]);
    if (status != 0) return status;

    StageTimes times = {0};
    carve(&job.img, &job.work, job.seams, &times);

    return job_finish(&job, "serial", 1, &times);
}
