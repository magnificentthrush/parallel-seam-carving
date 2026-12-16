# Study notes: answers to the questions in issues 1 and 7

These notes were written by an AI assistant (Claude) to help you prepare. **Reading them is not the
same as understanding the code.** Check every answer against the source file it points to, and make
sure you can explain it without the notes before you close issue 1 or 7.

## Issue 1: energy, removal and image code (Member A)

**How a pixel gets its score** (`src/energy.c`). Energy is the colour difference between the left and
right neighbours plus the difference between the upper and lower neighbours, summed over red, green and
blue. At an edge, the missing neighbour is replaced by the pixel itself, so an edge pixel only counts one
side. All values are integers, so serial and parallel results can be compared byte for byte.

**Why `memmove` and not `memcpy`** (`src/remove.c`). Removing pixel `seam[row]` shifts the rest of the
row one pixel (3 bytes) to the left. Source and destination overlap. `memcpy` is undefined for
overlapping ranges, `memmove` is defined to handle them.

**Opening, saving and the report** (`src/image.c`, `src/job.c`). `job_open` reads a PNG or JPEG with
stb_image, or makes a test image for `gen:WxH` (random-looking pattern) or `flat:WxH` (one colour). It
allocates the energy and cost tables once. `job_finish` writes the PNG (unless the output is `-`) and
prints the version, threads, time of each stage, total time and a checksum of the final pixels.

**How energy and removal are split** (`carve_as_member()` in `src/main_parallel.c`). Each thread gets a
fixed range of rows from `split_range(height, threads, id)`. It computes energy only for its rows and
removes the seam only from its rows.

**Q1. Energy reads pixels from rows owned by other threads. Why is that safe?**
During the energy stage nobody writes pixels. All threads only read them, and reading the same memory
from several threads at once is not a race. Each thread writes only the energy values of its own rows.

**Q2. Why must all threads wait after removal, before the next energy stage?**
Energy of a thread's top and bottom row reads one row of each neighbour. If a neighbour has not yet
removed its seam from that row, the row still has the old pixels in the old places, and the energy is
wrong. That error changes the next seam and every seam after it. This was tested: without this barrier
the images are wrong and ThreadSanitizer reports a race.

**Q3. What does `split_range()` do with 517 rows and 7 threads?**
Thread `i` gets rows `[517*i/7, 517*(i+1)/7)`, rounded down: boundaries 0, 73, 147, 221, 295, 369,
443, 517. Thread 0 gets 73 rows, the others 74 each. The sizes never differ by more than one, and no row
is left out or counted twice.

## Issue 7: the parallel code and the barriers (Member B)

**The cost table and walking back up** (`src/dp.c`). `compute_cost_span` fills part of one row:
`cost = energy + min(three cells above)`, with fewer neighbours at the edges. `find_seam` takes the
smallest value of the bottom row (the leftmost one on a tie) and walks up, always taking the cheapest of
the up to three cells above.

**Why each barrier is there** (`src/main_parallel.c`):

| Barrier | Reason |
|---|---|
| After energy | The cost table reads energy values that other threads wrote |
| After each row (design A) | The edge cells of a range need the neighbour's cells in the row above |
| After round 1 (design B) | The gaps read cells of both triangles next to them |
| After round 2 (design B) | The next strip reads the last row of this strip |
| After backtracking | All threads read the seam that thread 0 wrote |
| After removal | The next energy stage reads one row of each neighbour |

**Spinning barrier** (`src/barrier.c`). Each thread adds 1 to `arrived`. The last one resets the
counter and increases `round`. The others wait in a loop until `round` changes, with a short pause
between checks and a `sched_yield` after 1000 checks.

**What the tests prove** (`tests/`). `test_stages.c` checks the stages alone: the serial seam against
every possible seam on tiny images, energy against a slow direct version, a cost table checked by hand,
cost rows computed in uneven pieces (as the threads do) against whole rows, and `split_range`. `run_tests.sh`
runs the whole programs on normal sizes, uneven splits and boundary cases and compares the output images
and checksums with the serial program. `make test-asan` and `make test-tsan` repeat everything with
memory and race checkers.

**Q1. Why do the triangles in round 1 not need each other's cells?**
A triangle starts as `2*strip` columns of the top row and loses one column on each side per row. A cell
needs the cells above it at `col-1`, `col` and `col+1`. Because the triangle is one column narrower on
each side than the row above it, these three cells are always inside the same triangle (or in the strip
above, which is already finished). So no triangle reads anything another triangle writes in this round.

**Q2. Why is there no mutex in the program?**
Between two barriers, every memory location is either written by exactly one thread or only read. A
mutex protects memory that several threads write at the same time, and that never happens here. The
barriers give the ordering that is needed.

**Q3. Why does thread 0 take both half gaps at the image edges?**
Gap `t` lies where triangles `t-1` and `t` meet. Gap 0 is at the left edge and gap `count` at the right
edge, so each is cut in half. Thread 0 already has gap 0 in its range, and it also takes gap `count`.
Two half gaps make one full gap, so thread 0 does about the same work as every other thread. Without
that extra loop, the right edge would never be computed (one of the deliberate bugs in report section 6).

**Q4. What can go wrong without the `release` ordering, although the images looked correct?**
The `release` store to `round` together with the `acquire` load in the waiting loop guarantees that
everything written before the barrier is visible after it. Without it, the compiler or a CPU with a
weaker memory model (for example ARM) may let a thread see the new `round` before it sees the cost or
pixel values that were written before it, so it computes with old values. On x86 the CPU keeps the order
of stores by itself, so the images happened to be correct, but the C program is still wrong.
ThreadSanitizer found the race.
