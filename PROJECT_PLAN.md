# Project plan: parallel seam carving with pthreads

## 1. The problem

Seam carving shrinks a photo **without squashing or cropping the important things in it**.
It finds the least noticeable top-to-bottom path of pixels (a "seam"), deletes it, and repeats.
Deleting 300 seams makes the image 300 pixels narrower, while people and buildings keep their shape.

One seam takes four stages:

| Stage | What it does | How hard to parallelise |
|---|---|---|
| 1. Energy | Score each pixel by how different its neighbours are | Easy: split by rows |
| 2. Cost table | `M[i][j] = E[i][j] + min(M[i-1][j-1], M[i-1][j], M[i-1][j+1])` | **Hard: every row needs the row above** |
| 3. Backtrack | Walk up from the cheapest bottom pixel to get the seam | Serial, very short |
| 4. Remove | Shift pixels left to close the gap | Easy: split by rows |

**Stage 2 is the heart of the project.** All values are integers, so serial and parallel outputs must match exactly.

## 2. The question we answer

> How should threads coordinate in stage 2, when each row depends on the one above?

| | Design A: row by row | Design B: triangular blocks |
|---|---|---|
| Split | Each thread gets a range of columns | Each strip of rows is cut into triangles |
| Waiting | 1 barrier per row | 2 barriers per strip |
| Barriers per seam (1080 rows, strip height 128) | 1080 | 18 |
| Cost | Simple code, a lot of waiting | Harder code, little waiting |

```
Design B, one strip:   \ 1 /\ 1 /\ 1 /    round 1: all "1" triangles in parallel
                        \ /2 \ /2 \ /     round 2: all "2" triangles in parallel
```

We run both designs with two kinds of barrier:

- **Sleeping:** `pthread_barrier_wait`. A waiting thread may be put to sleep by the OS.
- **Spinning:** our own barrier using C11 atomics. A waiting thread keeps checking in a loop.

## 3. Evidence that it works on our hardware

Measured with a throwaway prototype: median of 3 runs, 4 threads, WSL limited to 4 virtual CPUs.
**These were preliminary. The final design numbers are in `report/report.md`, section 8.**

| Version | 1920x1080, 100 seams | 3840x2160, 60 seams |
|---|---|---|
| Design A, sleeping barrier | **0.15x (about 7x slower than serial)** | **0.30x** |
| Design B, sleeping barrier, strip 256 | 2.3x | 2.3x |
| Design A, spinning barrier | 2.4x | 2.5x |
| Design B, spinning barrier, strip 256 | 2.5x | 2.4x |

- **Why A with a sleeping barrier fails:** at 1920 wide, one row is about 2.3 microseconds of work, but a row plus its barrier took about 80.
- **Uncertain choice settled by measuring:** triangles clearly win with sleeping barriers. With spinning barriers the two designs are nearly equal.
- All outputs matched serial on 5 small test sizes, with 1, 2, 3, 4 and 7 threads.

## 4. Who does what

| | Member A: pixels | Member B: seam search |
|---|---|---|
| Serial code | Image load/save, energy, seam removal | Cost table, backtrack |
| Parallel code | Energy and removal split by rows | Design A, Design B, spinning barrier |
| Support work | Benchmark script and graphs | Correctness tests and race check |
| Report | Problem, energy/removal, results and trends | Dependencies, Designs A and B, bottleneck |

Together: agree on `seam.h` first, review each other's code, and make sure **both can explain all of it**.

## 5. Files

```
src/seam.h          shared structs and function declarations (agree on this first)
src/common.c        timer, working memory, splitting work into ranges
src/job.c           argument checks and report, shared by both programs
src/image.c         load, save, synthetic image generator            (A)
src/energy.c        energy: serial rows function, used by both       (A)
src/remove.c        seam removal                                     (A)
src/dp.c            cost table and backtrack, on any range of columns (B)
src/barrier.c       sleeping and spinning barrier                    (B)
src/main_serial.c   serial program                                   (A)
src/main_parallel.c pthreads program: Design A and Design B          (B)
tests/test_stages.c checks each stage against every possible seam    (B)
tests/run_tests.sh  correctness tests on the programs                (B)
bench/design_compare.sh  measures designs, barriers, strip heights   (B)
bench/bench.sh      final timings to CSV;  bench/plot.py  graphs     (A, to do)
third_party/        stb_image.h, stb_image_write.h (credited)
Makefile  README.md  report
```

## 6. Shared data rules

| Data | Who writes it | Who reads it | What keeps it safe |
|---|---|---|---|
| Image rows | The thread owning those rows | Neighbours read one row above/below | Barrier after removal |
| Energy `E` | The thread owning those rows | Any thread, in stage 2 | Barrier after energy |
| Cost table `M` | The thread owning that column range or triangle | Neighbouring threads | Barrier per row (A) or per round (B) |
| `seam[]` | Thread 0 only | All threads | Barrier after backtrack |

No mutex is needed, because no two threads ever write the same cell.

## 7. Correctness tests

Each test compares the parallel output with serial, **byte for byte**.

| Type | Case |
|---|---|
| Normal | 1920x1080 photo, 100 seams |
| Uneven partition | 1003x517 with 3 and 7 threads (does not divide evenly) |
| Boundary | 1x1 image, 2-pixel-wide image, more threads than rows, 0 seams, one seam short of full width |
| Ties | Flat single-colour image, where every seam costs the same (rule: pick the leftmost) |
| Race check | `make test-tsan` runs all the tests with ThreadSanitizer |
| Missing barriers | Delete each barrier in turn and confirm the output goes wrong, which shows each one is needed |

## 8. Measurements

- **Sizes:** 1920x1080 and 3840x2160. Add 960x540 to show the trend.
- **Threads:** 2, 4 and 8. Add 16 to show what happens beyond the 8 physical cores.
- **Versions:** serial, A and B with each barrier, and strip heights 16 to 256.
- **Runs:** at least 3 each (5 is better). Report the median, and list outliers instead of deleting them.
- **Speedup:** median serial time / median parallel time, plus time per stage. Leave file loading out and say so.
- **Graphs:** speedup vs threads, time per stage, time vs strip height.

**Before measuring:** WSL now uses all 16 logical CPUs (`processors=16` in `%USERPROFILE%\.wslconfig`,
it was 4). Close other programs while timing.

## 9. Order of work

**Member B is finished with steps 1 to 5 and has drafted the report sections for step 6.**
Member A's remaining work is listed in `FRIEND_TASKS.md`. Both members should read all the code.

| Step | Member A | Member B | Done when |
|---|---|---|---|
| 1 | Agree on `seam.h` | Agree on `seam.h` | It compiles |
| 2 | Image, energy, removal (serial) | Cost table, backtrack (serial) | Serial program shrinks a real photo |
| 3 | Parallel energy and removal | Design A | Output matches serial |
| 4 | Benchmark script | Design B, spinning barrier | All tests pass |
| 5 | Run timings, make graphs | Race check, edge cases | CSV and graphs are final |
| 6 | Write own report sections | Write own report sections | ZIP builds from a clean folder |

## 10. How it meets the "complex computing problem" rows

| Requirement | Our answer |
|---|---|
| 1 Conflicting requirements | Spinning barriers are fast but burn CPU while waiting; taller strips wait less but give fewer triangles to share out |
| 2 Depth of analysis | Design A vs Design B |
| 3 Depth of knowledge | Section 6, plus `pthread_create`, `pthread_join`, `pthread_barrier_wait` and atomics |
| 8 Interdependence | Energy, cost table, backtrack and removal feed each other for every seam |
| 9 Requirement identification | Strip height and barrier type are chosen by measuring |

## 11. Reused material to credit

| Source | What we use | How |
|---|---|---|
| S. Avidan, A. Shamir, "Seam carving for content-aware image resizing", ACM Trans. Graphics 26(3), 2007. https://doi.org/10.1145/1276377.1276390 | The algorithm | Idea; we write our own code |
| S. Westrick, "Parallel Seam Carving", 2020. https://shwestrick.github.io/2020/07/29/seam-carve.html | Triangular blocks (Design B) | Idea; the original is in Parallel ML, ours is C with pthreads |
| B. G. Omotoso, "Parallelizing A Content-Aware Image Resizing with OpenSHMEM", MSc thesis, Middle Tennessee State Univ., 2020. https://jewlscholar.mtsu.edu/bitstreams/8af54999-3317-4970-b6c8-7ee8deb70fcd/download | One barrier per row with pthreads (Design A) | Idea and comparison |
| B. Barney, "POSIX Threads Programming", LLNL. https://hpc-tutorials.llnl.gov/posix/ | pthreads reference | Reference |
| `pthread_barrier_wait` manual page. https://man7.org/linux/man-pages/man3/pthread_barrier_wait.3p.html | Barrier behaviour | Reference |
| S. Barrett, stb libraries (MIT or public domain). https://github.com/nothings/stb | Reading and writing PNG/JPG | **Code reused as is** |
| Claude (AI assistant) | Topic search, prototype, this plan, source code, tests, report drafts | Credit as your course's AI policy requires |

Use your own photo as the test image, so there is no image licence to worry about.
