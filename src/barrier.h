/* barrier.h - a meeting point for threads: nobody passes until all arrived.
 *
 * Two versions with the same behaviour but a different way of waiting:
 *
 *   sleeping  pthread_barrier_wait. The operating system may put a waiting
 *             thread to sleep. Kind to other programs, but slow to wake up.
 *   spinning  our own. A waiting thread keeps checking a counter in a loop.
 *             Reacts very fast, but uses a full CPU while it waits.
 */
#ifndef BARRIER_H
#define BARRIER_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>

typedef struct {
    bool spin;
    int threads;
    pthread_barrier_t sleeping; /* used only when spin is false */

    /* Used only when spin is true. Each has its own 64-byte cache line:
     * otherwise every arrival would slow down the threads watching `round`. */
    _Alignas(64) atomic_int arrived;
    _Alignas(64) atomic_uint round;
} Barrier;

/* Returns 0, or a pthreads error number. */
int barrier_init(Barrier *barrier, int threads, bool spin);
void barrier_wait(Barrier *barrier);
void barrier_destroy(Barrier *barrier);

#endif
