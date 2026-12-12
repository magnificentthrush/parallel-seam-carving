/* main_parallel.c - the pthreads program.
 *
 * Usage: seam_parallel INPUT OUTPUT SEAMS THREADS [DESIGN [BARRIER [STRIP]]]
 *
 * The threads are created once and stay alive for all seams. For every seam
 * they go through the four stages together:
 *
 *   1. energy     each thread does its own rows
 *   2. cost       DESIGN A "rows" or DESIGN B "triangles", see below
 *   3. backtrack  thread 0 only, the others wait
 *   4. removal    each thread does its own rows
 *
 * A barrier is a meeting point: nobody passes until everybody has arrived.
 * No mutex is needed, because no two threads ever write the same memory
 * between two barriers.
 */
#include "barrier.h"
#include "seam.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_THREADS 256
#define MAX_STRIP 10000

/* The choices that we compare in the report. */
typedef struct {
    int threads;
    bool triangles; /* false: design A, true: design B               */
    bool spin;      /* false: sleeping barrier, true: spinning one   */
    int strip;      /* design B: rows per strip, 0 = choose per seam */
} Options;

/* Shared by all threads. Nothing in here changes while they run, except the
 * memory that img.pixels and work point to, and the state of the barrier. */
typedef struct {
    Image img;
    Work work;
    int seams;
    Options options;
    Barrier barrier;
} Team;

/* Private to one thread. */
typedef struct {
    Team *team;
    int id; /* 0, 1, ... threads - 1 */
    StageTimes times;
} Member;

/* DESIGN A: row by row, with one barrier per row.
 *
 * A cell needs three cells of the row above, and the outer two may belong to
 * a neighbouring thread. So everyone must finish a row before anyone starts
 * the next one.
 *
 * Follows the pthreads version described in B. G. Omotoso, "Parallelizing A
 * Content-Aware Image Resizing with OpenSHMEM", MSc thesis, 2020. */
static void cost_by_rows(Team *team, const Image *img, int id)
{
    int first_col, last_col;
    split_range(img->width, team->options.threads, id, &first_col, &last_col);

    for (int row = 0; row < img->height; row++) {
        compute_cost_span(img, team->work.energy, team->work.cost, row, first_col, last_col);
        barrier_wait(&team->barrier);
    }
}

/* DESIGN B: triangles, with two barriers per strip of rows.
 *
 *     0      1      2          The top row of a strip is cut into pieces,
 *   \----/ \----/ \----/       each 2 * strip columns wide. Going down, each
 *  . \  / . \  / . \  / .      piece loses one column on both sides, so it
 * ... \/ ... \/ ... \/ ...     never needs a cell from a neighbouring piece.
 *
 * Round 1: the shrinking triangles, all independent of each other.
 * Round 2: the growing triangles (dots) that fill the gaps between them. They
 *          need only cells from round 1 and from the strip above.
 *
 * The idea is from S. Westrick, "Parallel Seam Carving", 2020, where it is
 * written in Parallel ML. https://shwestrick.github.io/2020/07/29/seam-carve.html */
static void cost_by_triangles(Team *team, const Image *img, int id)
{
    const int32_t *energy = team->work.energy;
    int32_t *cost = team->work.cost;
    const int threads = team->options.threads;

    /* By default, just high enough to give each thread one triangle: the
     * fewest barriers that still keep every thread busy. Rounded up. */
    int strip = team->options.strip;
    if (strip == 0) strip = (img->width + 2 * threads - 1) / (2 * threads);

    const int base = 2 * strip;
    const int count = (img->width + base - 1) / base;

    int first, last;
    split_range(count, threads, id, &first, &last);

    for (int top = 0; top < img->height; top += strip) {
        int rows = img->height - top < strip ? img->height - top : strip;

        /* Round 1: triangle t starts as columns [t * base, (t + 1) * base). */
        for (int t = first; t < last; t++)
            for (int i = 0; i < rows; i++)
                compute_cost_span(img, energy, cost, top + i, t * base + i, (t + 1) * base - i);
        barrier_wait(&team->barrier);

        /* Round 2: gap t lies around column t * base, where triangles t - 1
         * and t meet. Gaps 0 and `count` are cut in half by the image edges,
         * so thread 0 takes both and the work stays even. */
        for (int t = first; t < last; t++)
            for (int i = 1; i < rows; i++)
                compute_cost_span(img, energy, cost, top + i, t * base - i, t * base + i);
        if (id == 0)
            for (int i = 1; i < rows; i++)
                compute_cost_span(img, energy, cost, top + i, count * base - i, count * base + i);
        barrier_wait(&team->barrier);
    }
}

static void *carve_as_member(void *argument)
{
    Member *me = argument;
    Team *team = me->team;
    Work *work = &team->work;

    /* A private copy of the header: every thread counts the width down itself,
     * so the width is never shared. The pixels are still the shared ones. */
    Image img = team->img;

    int first_row, last_row;
    split_range(img.height, team->options.threads, me->id, &first_row, &last_row);

    for (int s = 0; s < team->seams; s++) {
        double t0 = now_seconds();

        compute_energy(&img, work->energy, first_row, last_row);
        barrier_wait(&team->barrier); /* stage 2 reads energy written by other threads */
        double t1 = now_seconds();

        if (team->options.triangles)
            cost_by_triangles(team, &img, me->id);
        else
            cost_by_rows(team, &img, me->id);
        double t2 = now_seconds(); /* both designs end with a barrier */

        if (me->id == 0) find_seam(&img, work->cost, work->seam);
        barrier_wait(&team->barrier); /* stage 4 reads the seam written by thread 0 */
        double t3 = now_seconds();

        remove_seam(&img, work->seam, first_row, last_row);
        img.width--;
        barrier_wait(&team->barrier); /* the next energy reads one row of each neighbour */
        double t4 = now_seconds();

        me->times.energy += t1 - t0;
        me->times.cost += t2 - t1;
        me->times.backtrack += t3 - t2;
        me->times.removal += t4 - t3;
    }
    return NULL;
}

/* Stops the whole program if a pthreads call failed. Returning normally would
 * leave threads waiting forever at a barrier that can never fill up. */
static void require(int error, const char *call)
{
    if (error) {
        fprintf(stderr, "error: %s: %s\n", call, strerror(error));
        exit(1);
    }
}

static void carve(Image *img, Work *work, int seams, Options options, StageTimes *times)
{
    static pthread_t handles[MAX_THREADS];
    static Member members[MAX_THREADS];
    const int threads = options.threads;
    Team team = {.img = *img, .work = *work, .seams = seams, .options = options};

    /* The total includes creating and joining the threads. */
    const double start = now_seconds();

    require(barrier_init(&team.barrier, threads, options.spin), "pthread_barrier_init");
    for (int id = 0; id < threads; id++) {
        members[id] = (Member){.team = &team, .id = id};
        require(pthread_create(&handles[id], NULL, carve_as_member, &members[id]),
                "pthread_create");
    }
    for (int id = 0; id < threads; id++)
        require(pthread_join(handles[id], NULL), "pthread_join");
    barrier_destroy(&team.barrier);

    /* Every stage ends with a barrier, so all threads see nearly the same
     * stage times. We report those of thread 0. They include waiting. */
    *times = members[0].times;
    times->total = now_seconds() - start;
    img->width -= seams;
}

/* Reads a choice between two words. Returns false if it is neither. */
static bool parse_choice(const char *text, const char *no, const char *yes, bool *value)
{
    *value = strcmp(text, yes) == 0;
    return *value || strcmp(text, no) == 0;
}

int main(int argc, char **argv)
{
    if (argc < 5 || argc > 8) {
        fprintf(stderr,
                "usage: %s INPUT OUTPUT SEAMS THREADS [DESIGN [BARRIER [STRIP]]]\n"
                "  INPUT    image file, or gen:WIDTHxHEIGHT, or flat:WIDTHxHEIGHT\n"
                "  OUTPUT   PNG file to write, or - to write nothing\n"
                "  SEAMS    how many pixels narrower the image should become\n"
                "  THREADS  1 to %d\n"
                "  DESIGN   triangles (default) or rows\n"
                "  BARRIER  spin (default) or sleep\n"
                "  STRIP    rows per strip for triangles: auto (default) or 1 to %d\n",
                argv[0], MAX_THREADS, MAX_STRIP);
        return 2;
    }

    Options options = {.triangles = true, .spin = true, .strip = 0};
    if (!parse_count(argv[4], 1, &options.threads) || options.threads > MAX_THREADS) {
        fprintf(stderr, "error: THREADS must be a whole number from 1 to %d\n", MAX_THREADS);
        return 2;
    }
    if (argc > 5 && !parse_choice(argv[5], "rows", "triangles", &options.triangles)) {
        fprintf(stderr, "error: DESIGN must be rows or triangles\n");
        return 2;
    }
    if (argc > 6 && !parse_choice(argv[6], "sleep", "spin", &options.spin)) {
        fprintf(stderr, "error: BARRIER must be sleep or spin\n");
        return 2;
    }
    if (argc > 7 && !options.triangles) {
        fprintf(stderr, "error: STRIP is only for the triangles design\n");
        return 2;
    }
    if (argc > 7 && strcmp(argv[7], "auto") != 0 &&
        (!parse_count(argv[7], 1, &options.strip) || options.strip > MAX_STRIP)) {
        fprintf(stderr, "error: STRIP must be auto or a whole number from 1 to %d\n", MAX_STRIP);
        return 2;
    }

    Job job;
    int status = job_open(&job, argv[1], argv[2], argv[3]);
    if (status != 0) return status;

    StageTimes times = {0};
    carve(&job.img, &job.work, job.seams, options, &times);

    char version[64];
    snprintf(version, sizeof version, "%s %s%s%s", options.triangles ? "triangles" : "rows",
             options.spin ? "spin" : "sleep", options.triangles ? " " : "",
             !options.triangles ? "" : options.strip ? argv[7] : "auto");
    return job_finish(&job, version, options.threads, &times);
}
