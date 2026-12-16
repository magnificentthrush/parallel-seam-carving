# Codebase overview: parallel seam carving

Updated: 2026-12-19  
Commit analyzed: `065fb20`

## Purpose

This project implements content-aware image resizing (vertical seam carving) in C. It includes a serial reference program and a POSIX-pthreads parallel program. Both programs repeatedly remove the least noticeable top-to-bottom path of pixels, so an image becomes narrower without uniformly squashing important objects.

The assignment focus is parallel computation: preserve exact output while comparing two ways to parallelize the dynamic-programming cost-table stage and two barrier implementations.

## Repository structure

```text
src/                 implementation
  seam.h             shared data types and function interface
  image.c            image loading, synthetic images, PNG output, checksum
  energy.c           pixel energy calculation
  dp.c               dynamic-programming cost table and seam backtracking
  remove.c           in-place seam removal
  common.c           timing, work allocation, balanced range splitting
  job.c              argument validation, setup, final reporting
  main_serial.c      serial executable entry point
  main_parallel.c    pthreads executable, both cost-table designs
  barrier.[ch]       sleeping and spinning barriers
tests/               stage-level and end-to-end correctness tests
bench/               design comparison, timing scripts, CSV data and plotting
third_party/         stb image libraries and license
report/              report source, generated DOCX, figures and demo images
docs/                study notes and this overview
build/               compiled objects and executables
```

## Core data model

`Image` stores RGB pixels in a flat buffer. `width` is the current logical width; `stride` is the original row storage width and does not change as seams are removed. `Work` owns reusable `energy`, `cost`, and `seam` arrays. `seam[row]` is the column removed from that row.

All ranges use half-open intervals `[first, last)`. `split_range()` assigns balanced, non-overlapping row or column ranges using integer division, so uneven dimensions and more threads than items are supported.

## One seam: control and data flow

For each requested seam, both executables do this:

1. **Energy** (`energy.c`): for every pixel, sum RGB differences between left/right and above/below neighbors. Edge neighbors are clamped to the edge pixel.
2. **Cost table** (`dp.c`): compute `cost[r][c] = energy[r][c] + min(cost[r-1][c-1..c+1])`. The first row equals its energy.
3. **Backtrack** (`dp.c`): choose the smallest bottom-row cost, then walk upward through the cheapest of up to three predecessors. Strict `<` comparisons make ties choose the leftmost path.
4. **Removal** (`remove.c`): delete one pixel from every row and use `memmove` to close the overlapping gap. The caller decreases logical width once.

The serial version runs each stage on the whole image. The parallel version creates threads once, reuses them for every seam, and has each thread own a fixed row range for energy/removal. Thread 0 alone backtracks; all threads then remove their row ranges.

## Parallel synchronization

The ownership rule is: between barriers, each memory location is either written by exactly one thread or only read. Therefore the program needs barriers but no mutex.

- After energy: all cost-table readers must see all energy rows.
- During design A: a barrier follows every cost-table row because a cell can need a neighboring thread's value from the previous row.
- During design B: one barrier separates independent shrinking triangles from gap-filling triangles, and one ends each strip.
- After backtracking: all threads must see the seam written by thread 0.
- After removal: the next energy stage reads neighboring rows that other threads have just modified.

`barrier.c` offers `pthread_barrier_wait` (sleeping) and a custom C11-atomic barrier (spinning). The spinning barrier uses an arrival counter and generation/round, with acquire/release ordering to publish writes correctly. It pauses and occasionally calls `sched_yield` so excess threads do not permanently starve the thread needed to release the barrier.

## Cost-table designs

### Design A: rows

Each thread owns a column range and processes every row. It waits after each row. This is straightforward but requires one barrier per image row, so sleeping-barrier overhead dominates on normal images.

### Design B: triangles

Rows are grouped into strips. A thread computes a shrinking triangle whose width reduces by one column on each side per row; its cells do not depend on another triangle. After a barrier, threads compute the gaps between triangles. The strip ends with a second barrier. This reduces synchronization to roughly two barriers per strip. Strip height trades fewer barriers against fewer triangles available for load balancing.

## Build, run and test

The project targets Linux/Ubuntu or WSL with GCC, Make, Bash, pthreads and the standard math library.

```bash
make
build/seam_serial INPUT OUTPUT SEAMS
build/seam_parallel INPUT OUTPUT SEAMS THREADS [rows|triangles] [sleep|spin] [STRIP]
make test
make test-asan
make test-tsan
make zip
```

Inputs may be image files, `gen:WIDTHxHEIGHT`, or `flat:WIDTHxHEIGHT`. Output `-` skips writing. The programs print stage timings and a checksum; the required correctness condition is that serial and parallel outputs match byte for byte.

## Verification and measured conclusions

`tests/test_stages.c` checks the energy definition, the cost recurrence, the globally cheapest seam over every possible seam on hundreds of tiny images, seam removal, and uneven ranges. `tests/run_tests.sh` compares serial and parallel PNGs across designs, barriers, thread counts, uneven partitions, ties, boundaries, invalid input, and save/reload. Sanitizers add memory/undefined-behavior and race checks.

The checked-in report concludes that design B with the spinning barrier and about 8 threads is the best measured configuration on the test machine. The cost stage is the bottleneck: design A with sleeping barriers is dramatically slower because it pays an OS barrier for every row. More threads eventually hurt because barrier contention, spinning, scheduling, and memory bandwidth outweigh additional parallel work.

## Important caveats

- The parallel version must be compared against the serial reference for exact image equality, not only visual similarity.
- Thread count and strip height are machine-dependent performance choices; the report's best setting is experimental evidence for that machine, not a universal constant.
- The checked-in worktree has an existing modified `report/report.docx`; this overview does not alter it.
- `README.md` already existed, so it was not replaced. `AGENTS.md` and `CLAUDE.md` were absent and are bootstrapped as navigation pointers to this overview.
