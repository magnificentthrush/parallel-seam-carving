/* barrier.c - sleeping and spinning barriers. */
#include "barrier.h"

#include <sched.h>

/* Pause a little between checks. If many threads check without a break, they
 * get in the way of the one thread that has to update the counter. Measured
 * with 1, 4, 16 and 64: up to 16 made no clear difference at 4 and 8 threads,
 * 64 was slower. */
#define PAUSES_PER_CHECK 16

/* After this many checks, let another thread use the CPU. This matters when
 * there are more threads than CPUs: the thread we are waiting for may not be
 * running at all, and spinning would only keep it off the CPU. */
#define CHECKS_BEFORE_YIELD 1000

/* Tells the CPU that this is a waiting loop, which saves power and helps the
 * other thread on the same core. */
static inline void cpu_relax(void)
{
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#endif
}

int barrier_init(Barrier *barrier, int threads, bool spin)
{
    barrier->spin = spin;
    barrier->threads = threads;
    atomic_init(&barrier->arrived, 0);
    atomic_init(&barrier->round, 0);
    return spin ? 0 : pthread_barrier_init(&barrier->sleeping, NULL, (unsigned)threads);
}

void barrier_destroy(Barrier *barrier)
{
    if (!barrier->spin) pthread_barrier_destroy(&barrier->sleeping);
}

/* The last thread to arrive starts the next round, and that releases the rest.
 *
 * Memory order: everything a thread wrote before the barrier must be visible
 * to every thread after it. Arriving (acq_rel) hands our writes to the last
 * thread. Its store to `round` (release) passes them all on to each thread
 * that then sees the new round (acquire). */
static void spin_wait(Barrier *barrier)
{
    unsigned my_round = atomic_load_explicit(&barrier->round, memory_order_relaxed);
    int before_me = atomic_fetch_add_explicit(&barrier->arrived, 1, memory_order_acq_rel);

    if (before_me == barrier->threads - 1) {
        /* Reset first, so that the counter is ready when the others leave. */
        atomic_store_explicit(&barrier->arrived, 0, memory_order_relaxed);
        atomic_store_explicit(&barrier->round, my_round + 1, memory_order_release);
        return;
    }

    int checks = 0;
    while (atomic_load_explicit(&barrier->round, memory_order_acquire) == my_round) {
        for (int i = 0; i < PAUSES_PER_CHECK; i++) cpu_relax();
        if (++checks == CHECKS_BEFORE_YIELD) {
            sched_yield();
            checks = 0;
        }
    }
}

void barrier_wait(Barrier *barrier)
{
    if (barrier->spin)
        spin_wait(barrier);
    else
        pthread_barrier_wait(&barrier->sleeping);
}
