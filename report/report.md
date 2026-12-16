# Parallel seam carving with pthreads

Course: CS-417 Parallel Processing. Instructor: Sir Waheed Ahmed. Group members: **Yawar Kamal (2023763)** and **Muaz Nadeem (2023322)**

## 1. The problem

A picture often has to fit a different width, for example on a phone screen. Scaling it squashes
everything, including faces and buildings, and cropping cuts off whole parts of it. **Seam carving**
(Avidan and Shamir, 2007) makes the picture narrower by removing one pixel from every row, along the path
where it is noticed least. Repeated many times, this takes width out of plain areas such as sky or water
and keeps the important objects at their original shape.

![Lighthouse photo: original, plain resize, seam carving](photo_demo.jpg)

*Left: original photo, 1600x1067. Middle: plain resize to 1200 pixels wide. Right: our program after
removing 400 seams, also 1200 wide. Photo: "St Mary's Lighthouse at high tide" by Garry Dawson, CC0
(public domain), from Wikimedia Commons. Full-size files: `photo_original.jpg` and `photo_carved.jpg`.*

In the plain resize, the lighthouse and the houses are squeezed by 25% like everything else. Seam carving
keeps the lighthouse and the houses at almost their original width and takes the width out of the sea and
the sky instead. It is not perfect: the large wave in the front is slightly bent, because the waves have
high energy everywhere and some seams had to pass through them.

```bash
build/seam_serial   lighthouse.jpg serial.png 400        # 3.76 s
build/seam_parallel lighthouse.jpg parallel.png 400 8    # 1.29 s with 8 threads
cmp serial.png parallel.png && echo same                 # same
```

Both programs printed the same checksum (`29d802825b199421`), and the two PNG files are identical, byte
for byte.

![Generated test image: original, plain resize, seam carving](serial_demo.png)

*The same comparison on a generated test image (`gen:` input), which the benchmarks use.*

Each removed seam needs four steps over the whole image: score every pixel (energy), fill a table of the
cheapest path to every pixel (cost), walk back up that table (backtrack), and delete the seam (removal).
For a 3840x2160 picture that is about 8 million pixels per seam, and 100 seams mean 100 rounds. That is
enough work to be worth running in parallel, and the cost step makes it interesting, because each of its
rows depends on the row above (section 2).

Our program is written in C with POSIX threads (pthreads). `seam_serial` is the reference.
`seam_parallel` must produce exactly the same image, byte for byte, with any number of threads.

## 2. How one seam is found

A vertical seam is a path from the top row to the bottom row with one pixel per row. From one row to
the next it moves at most one column left or right. Removing the cheapest seam makes the image one
pixel narrower where it is noticed least. To remove 100 pixels, we repeat this 100 times.

The number of possible seams grows exponentially with the height, so we cannot try them all.
Dynamic programming avoids that. For each pixel we store the cost of the cheapest path that reaches it
from the top:

```
cost[row][col] = energy[row][col] + min( cost[row-1][col-1],
                                         cost[row-1][col],
                                         cost[row-1][col+1] )
```

The smallest value in the bottom row is where the cheapest seam ends. We then walk back up and always
take the cheapest of the three cells above.

This formula is also what makes the problem hard to parallelise. **Every cell needs three cells from
the row above**, so the rows cannot be calculated independently. Energy and removal have no such
problem.

## 3. Energy and removal

**Energy** (`src/energy.c`) measures how much a pixel stands out. It is the colour difference between the
left and right neighbours plus the difference between the upper and lower neighbours, added up over red,
green and blue:

```
energy = sum over r, g, b of |left - right| + |above - below|
```

At the edge of the image, a missing neighbour is replaced by the pixel itself. Everything is an integer,
so there is no rounding and serial and parallel results can be compared exactly.

**Removal** (`src/remove.c`) deletes the pixel `seam[row]` in each row and moves the rest of the row one
pixel to the left. The source and destination of that move overlap, so we use `memmove`, which is defined
for overlapping memory, and not `memcpy`, which is not. The rows keep their original length in memory
(the *stride*) and only the width shrinks, so nothing has to be copied to a new buffer.

**How both stages are split.** Every thread gets a fixed block of rows, computed once with
`split_range(height, threads, id)`. Thread `i` gets the rows from `height*i/threads` up to
`height*(i+1)/threads`. With 517 rows and 7 threads that gives 73, 74, 74, 74, 74, 74 and 74 rows: the
blocks touch without a gap or overlap and differ by at most one row.

**Why no coordination is needed inside these stages.** In the energy stage, every thread *writes* only the
energy of its own rows. It *reads* pixels, including one row of each neighbouring block, but nobody writes
pixels in this stage, and reading shared memory at the same time is safe. In the removal stage, every
thread reads the seam and changes only the pixels of its own rows. So within each stage no two threads
touch the same memory with a write. The coordination is only needed *between* stages:

- after energy, because the cost table reads energy values of other threads' rows;
- after backtracking, because every thread reads the seam that thread 0 wrote;
- after removal, because the next energy stage reads one row of each neighbour. Without this barrier, a
  thread could read a neighbour's row before or after the seam was removed from it, and every later seam
  could change. Our tests confirm this (section 6).

## 4. Two ways to share the cost table

### Design A: row by row

Each thread owns a range of columns. All threads calculate their part of one row and then wait for each
other at a barrier, because the cells at the edge of a range need a neighbour's cells from the row
above. An image with 1080 rows needs 1080 barriers for every seam.

### Design B: triangles

The rows are grouped into strips. In each strip, a thread starts with a wide piece of the top row and
makes it one column narrower on both sides in each row below. The result is a triangle that points
down. It never needs a cell from another triangle, so a thread can finish a whole triangle without
waiting.

```
 strip    \ 1111 /\ 1111 /\ 1111 /     round 1: triangles pointing down, all in parallel
           \ 11 / 2\ 11 / 2\ 11 /      barrier
            \  / 22 \  / 22 \  /       round 2: the gaps between them, all in parallel
             \/ 2222 \/ 2222 \/        barrier
```

After round 1, the gaps have everything they need and can also be filled in parallel. That makes two
barriers per strip, however high the strip is.

**Choosing the strip height.** A higher strip needs fewer barriers, but its triangles are wider, so fewer
of them fit next to each other. If there are fewer triangles than threads, some threads have nothing to
do. Our automatic setting makes the strip just high enough for one triangle per thread:
`strip = width / (2 * threads)`, rounded up. Section 8 tests this choice.

**Keeping the work even.** The first and the last gap are cut in half by the image edges. Thread 0 takes
both halves, so every thread gets about the same amount of work.

### Two kinds of barrier

| | Sleeping | Spinning |
|---|---|---|
| How a thread waits | The operating system may put it to sleep | It keeps checking a counter in a loop |
| Advantage | The CPU is free for other programs | It continues almost immediately |
| Disadvantage | Waking up takes a long time | It uses a full CPU while waiting |
| Made with | `pthread_barrier_wait` | Our own code, C11 atomics |

## 5. Data ownership and API operations

All threads share one address space. The design rule is that **between two barriers, each memory location
is either written by exactly one thread or only read**. For that reason the program needs no mutex.

| Data | Written by | Read by | Protected by |
|---|---|---|---|
| Image pixels | The thread that owns the row | Neighbours read one row above and below | Barrier after removal |
| `energy` | The thread that owns the row | The thread that calculates the cell's cost | Barrier after energy |
| `cost` | The thread that owns the column range (A) or triangle (B) | Neighbouring threads | Barrier per row (A) or per round (B) |
| `seam` | Thread 0 | All threads | Barrier after backtracking |
| Current width | Each thread counts in its own copy | Only that thread | Not shared |

| Operation | What we use it for |
|---|---|
| `pthread_create`, `pthread_join` | Start all threads once and wait for them at the end. They are reused for every seam, because creating threads for each seam would cost time again and again. |
| `pthread_barrier_init`, `_wait`, `_destroy` | The sleeping barrier |
| `atomic_fetch_add` | Count arriving threads in the spinning barrier without losing one |
| `atomic_load` (acquire), `atomic_store` (release) | Let the waiting threads go. They also guarantee that everything written before the barrier is visible after it. |
| `sched_yield` | Give up the CPU after a long wait, which matters when there are more threads than CPUs |

**How the stages depend on each other.** For every seam, the energy rows of all threads feed the cost
table, the finished cost table gives one seam, and that seam tells every thread what to remove. The
smaller image is then the input for the next seam. One wrong cell can therefore change every later seam,
which is why a single missing barrier ruins the final image.

## 6. Correctness

All values are integers, so there is no rounding and no tolerance. Serial and parallel images must be
identical, byte for byte.

| Test | Cases |
|---|---|
| Serial against every possible seam | 600 random images of up to 7x6 pixels. The program must find the cheapest seam, and the leftmost one if several cost the same. |
| Normal input | 400x300 with 1, 2, 4 and 8 threads |
| Uneven partition | 1003x517 with 3 and 7 threads, 101x67 with 1 to 7 threads |
| Boundary cases | 1x1 image, one row, one column, carving down to a single column, more threads than rows, more threads than columns, more threads than CPUs |
| Ties | An image in a single colour, where every seam costs the same |
| Memory errors | The same tests with AddressSanitizer and UndefinedBehaviorSanitizer |
| Data races | The same tests with ThreadSanitizer |

Each parallel case runs with 8 versions: both designs, both barriers and several strip heights.
All 3115 checks of the single stages and all 342 checks of the programs pass.

**Do the tests notice mistakes?** We broke the parallel code in eight ways to find out:

| Deliberate mistake | Wrong image | Race reported |
|---|---|---|
| No barrier after energy | Yes | Yes |
| No barrier after each row (A) | Yes | Yes |
| No barrier between the triangle rounds (B) | Yes | Yes |
| No barrier after a strip (B) | Yes | Yes |
| No barrier after backtracking | Yes | Yes |
| No barrier after removal | Yes | Yes |
| Last gap at the right edge not filled (B) | Yes | No, it is not a race |
| Spinning barrier without release ordering | **No** | **Yes** |

The last row is the most interesting one. The images were correct because this type of CPU (x86) happens
to keep the order of writes by itself, but the program would still be wrong. Only ThreadSanitizer found
it. Correct output alone does not prove that a parallel program is correct.

## 7. Results and trends

Measured with `bench/bench.sh`, raw data in `bench/results.csv`, graphs drawn by `bench/plot.py`. We
compared the serial program with our best parallel version (design B, triangles, with the spinning
barrier and the automatic strip height). Every size had 100 seams removed, and every configuration ran
5 times. The runs were interleaved: run 1 of every configuration, then run 2 of every configuration, and
so on. **All 90 runs produced the same image as the serial program.**

Speedup = median serial time / median parallel time. The times include creating and joining the threads
and all waiting at barriers, but not opening the image.

| Size | Serial | 1 thread | 2 threads | 4 threads | 8 threads | 16 threads |
|---|---|---|---|---|---|---|
| 960x540 | 0.323 s | 0.309 s (1.04x) | 0.183 s (1.76x) | 0.134 s (2.41x) | **0.091 s (3.57x)** | 1.397 s (0.23x) |
| 1920x1080 | 1.203 s | 1.381 s (0.87x) | 0.815 s (1.48x) | 0.527 s (2.28x) | **0.383 s (3.14x)** | 1.257 s (0.96x) |
| 3840x2160 | 5.185 s | 5.550 s (0.93x) | 3.591 s (1.44x) | 2.046 s (2.53x) | **1.664 s (3.12x)** | 3.861 s (1.34x) |

![Speedup against threads](speedup.png)

![Time of each stage](stages.png)

### Trends

- **More threads help up to 8.** The speedup grows from about 1.5 with 2 threads to about 3.1–3.6 with 8
  threads, for every size. It stays far below the ideal line, and each doubling of the threads gains less
  than the one before.
- **One thread is a little slower than serial** at the two larger sizes (0.87x and 0.93x). The parallel
  program with one thread does the same work, but it also creates a thread and goes through the
  barriers of the triangle design. This is the cost of the parallel structure itself.
- **The stages do not scale equally** (graph of the stages, and the stage times at 8 threads). Energy is
  4.2–4.5 times as fast as serial at every size, but the cost table only 1.5–2.0 times. Removal reaches
  4.7x at the smallest size but only about 2x at the larger ones. So the cost table, which needs barriers
  inside the stage, limits the whole program, as section 8 explains. Backtracking is done by thread 0
  alone and does not get faster, but it takes less than 1% of the time.
- **The image size makes little difference to the speedup.** We expected larger images to scale better,
  because each barrier is paid for more work. With 8 threads, the smallest image was actually the best
  (3.57x), and 1920x1080 and 3840x2160 were about equal (3.14x and 3.12x). A likely reason is memory: the
  4K image and its two tables use about 90 MB, far more than the 16 MB L3 cache, so the threads share the
  memory bandwidth, while the small image's tables (about 4 MB) fit in the cache. We did not measure this
  directly.

### 16 threads

With 16 threads, the program becomes much slower than with 8, and at 960x540 even 4 times slower than
serial. Almost all of the extra time is in the cost table, which is the stage with the barriers. The
computer has 8 cores and 16 logical CPUs, and WSL and Windows run their own programs on the same CPUs.
With 16 threads there is no CPU left over, so whenever Windows interrupts one of our threads, all 15
others spin at the next barrier until it runs again. Spinning threads also take CPU time from the thread
they are waiting for. The smallest image suffers most, because it has the least work between two
barriers. Section 8 shows the same effect for both designs. **For this computer, 8 threads (one per core)
is the best choice.**

### Outliers

![Spread of the single runs](spread.png)

We kept all runs in the data. Runs that are more than 10% away from the median of their configuration
are listed by `bench/plot.py`. The most important ones:

- **Run 5 at 3840x2160:** all parallel configurations were much slower than in the other runs (8 threads:
  4.99 s instead of 1.4–2.1 s, 16 threads: 14.3 s), but the serial program in the same run was normal
  (5.07 s). This looks like another program using several CPUs during that run. One thread can still find
  a free CPU, but the parallel version waits at every barrier for its slowest thread. Because we use the
  median, this run does not change the result much.
- **16 threads:** the runs vary by a factor of 2 to 10 (at 960x540 from 0.30 s to 3.25 s). This is the
  same effect as described above.
- **Serial runs** vary by at most about 13%, and most parallel runs with up to 8 threads by less than 20%.

The speedup at 8 threads here (3.14x at 1920x1080) is a little lower than in section 8 (3.38x), which was
measured on another day with fewer runs. Both are medians of the same program, so the difference shows
how much the results depend on what else the computer is doing.

## 8. Design comparison and bottleneck

Measured with `bench/design_compare.sh`, raw data in `bench/design_compare.csv`. We removed 100 seams at
1920x1080 and 60 seams at 3840x2160. Every version ran three times, and the tables show medians.
Speedup is the median serial time (1.18 s and 2.95 s) divided by the median parallel time. The times
include creating the threads and all waiting, but not opening the image. All 186 runs gave the same image
as the serial program.

### Design A against design B

Speedup over serial, where below 1 means slower than serial:

| Version | 2 threads | 4 threads | 8 threads | 16 threads |
|---|---|---|---|---|
| **1920x1080** | | | | |
| A rows, sleeping | 0.26 | 0.13 | 0.06 | 0.03 |
| A rows, spinning | 1.51 | 1.99 | 2.55 | 0.12 |
| B triangles, sleeping | 1.58 | 1.77 | 1.75 | 0.75 |
| **B triangles, spinning** | 1.55 | 2.11 | **3.38** | 1.26 |
| **3840x2160** | | | | |
| A rows, sleeping | 0.46 | 0.25 | 0.13 | 0.07 |
| A rows, spinning | 1.53 | 2.08 | 3.16 | 0.19 |
| B triangles, sleeping | 1.55 | 2.04 | 2.91 | 2.20 |
| **B triangles, spinning** | 1.47 | 2.13 | **3.45** | 2.52 |

- **The best version is design B with the spinning barrier and 8 threads.** It is the default of our program.
- **Design A depends completely on a fast barrier.** With the sleeping barrier it is always slower than
  serial. With the spinning barrier it is close to design B up to 4 threads.
- **Design B is robust.** Even with the slow barrier it beats serial with up to 8 threads.
- **The gap between the designs is smaller for the larger image** (8 threads, spinning: B is 24% faster at
  1920x1080, but 9% at 3840x2160), because each row contains more work per barrier.

### The bottleneck: waiting, not calculating

In the serial program, one row of the cost table at 1920x1080 takes about 2 microseconds. This is what one
row costs in design A with the sleeping barrier:

| Threads | Time per row, including the barrier |
|---|---|
| 1 (serial) | 2 microseconds |
| 2 | 37 microseconds |
| 4 | 82 microseconds |
| 8 | 171 microseconds |
| 16 | 336 microseconds |

The calculation per thread gets smaller with more threads, but the time per row roughly doubles each time
the number of threads doubles. So almost all of this time is coordination: putting threads to sleep and
waking them up again. We removed this bottleneck in two independent ways:

1. **Fewer barriers.** With 8 threads, design B needs about 20 barriers per seam instead of 1080.
2. **Cheaper barriers.** The spinning barrier avoids sleeping and waking up.

**What limits the best version now?** With 8 threads at 1920x1080, energy is 4.3 times as fast as serial,
but the cost table only 2.0 times. Energy still takes 62% of the remaining time and the cost table 31%.
A likely reason for the weaker cost table is memory: energy is split by rows but the cost table by
columns, so each thread reads mostly values that another thread has just written. We did not measure this
separately.

### Choosing the strip height

Speedup of design B with 8 threads:

| Strip height | Triangles next to each other (1920 wide) | 1920x1080 sleeping | 1920x1080 spinning | 3840x2160 sleeping | 3840x2160 spinning |
|---|---|---|---|---|---|
| 8 | 120 | 0.24 | 2.98 | 0.48 | 2.92 |
| 16 | 60 | 0.44 | 2.76 | 0.83 | 2.85 |
| 32 | 30 | 0.82 | 3.44 | 1.37 | 3.07 |
| 64 | 15 | 1.32 | 3.42 | 2.04 | 3.18 |
| 128 | 8 | 1.83 | **3.53** | 2.50 | 3.23 |
| 256 | 4 | **2.16** | 3.12 | **2.96** | 3.41 |
| 512 | 2 | 2.14 | 2.68 | 2.89 | 3.23 |
| Automatic | 8 | 1.75 | 3.38 | 2.91 | **3.45** |

We could not tell in advance which height is best, so we measured it.

- **With the spinning barrier, one triangle per thread is a good rule.** The automatic setting (120 rows at
  1920 wide, 240 at 3840 wide) is within about 4% of the best height for both sizes, so we kept it.
- **With the sleeping barrier, it pays to leave threads idle.** At 1920x1080, strips of 256 rows give work
  to only 4 of the 8 threads, but they are still faster than strips of 128 rows, because they need half
  as many barriers.

### The price of spinning

At 3840x2160 with 8 threads, the spinning version finished in 0.98 s and used 6.5 s of CPU time over all
threads. The sleeping version finished in 1.15 s and used 5.4 s. Spinning is about 15% faster but uses
about 22% more CPU time. On a computer that has nothing else to do this is a good trade. On a shared
server or a laptop on battery, the sleeping barrier with design B may be the better choice. (These two times
are for the whole program, median of 5 runs, including generating the image.)

### Outlier: 16 threads

With 16 threads, design A with the spinning barrier drops from 2.55 to 0.12. Its runs also vary a lot,
from 8.0 s to 12.0 s. Design B gets slower too, but far less.

The computer has 8 cores and 16 logical CPUs, so 16 threads leave nothing free for Windows and other
programs. Our explanation is that whenever one of our threads is interrupted, all others must wait for it
at the next barrier. With 16 threads, design A has about 30 times as many barriers as design B, so it is hit
far more often. Letting waiting threads give up their CPU earlier did not help when we tried it, which fits
this explanation, because the interruption comes from outside our program.

## 9. Hardware

All timings, both in section 7 (`bench/results.csv`) and in section 8 (`bench/design_compare.csv`), were
measured on the same laptop.

| Part | Details |
|---|---|
| Computer | ASUS TUF Gaming A15 (FA507NUR) laptop |
| CPU | AMD Ryzen 7 7435HS, 8 cores, 2 threads per core, 16 logical CPUs, base clock 3.1 GHz |
| Caches | L1 data 32 KiB per core, L2 512 KiB per core (4 MiB in total), L3 16 MiB shared |
| Memory | 16 GB in the laptop. WSL was given 5.8 GiB. |
| Operating system | Windows 11 Home, with Ubuntu 24.04.3 LTS on WSL 2 (Linux kernel 6.18.33.2-microsoft-standard-WSL2) |
| CPUs visible in Linux | 16 (`nproc`), after setting `processors=16` in `.wslconfig` |
| Compiler | gcc 13.3.0, with `-O2 -march=native -pthread` |

The programs ran inside WSL 2, which is a virtual machine. Windows and its programs kept running at the same
time on the same CPUs, which matters for the results with 16 threads (sections 7 and 8).

## 10. Contributions

We split the project into ten tasks and tracked them as issues in our GitHub repository. Each member was
responsible for the stages, measurements and report sections below. The help we had from an AI assistant
is listed in section 11.

| Member | Responsible for |
|---|---|
| **Muaz Nadeem (2023322)**, Member A | Understanding and explaining the energy, removal and image code (issue 1). The final timings script `bench/bench.sh` (issue 2) and the graphs script `bench/plot.py` (issue 3). The test on a real photo (issue 4). Report sections 1, 3 and 9 (issue 5) and section 7, results and trends (issue 6). |
| **Yawar Kamal (2023763)**, Member B | Understanding and explaining the cost table, designs A and B, and the barriers (issue 7). Report sections 2, 4, 5, 6 and 8, the design comparison and the bottleneck (issue 8). |
| **Both** | Names, contributions and credits in the report (issue 9). Explaining our parts to each other, checking the report against the assignment, and handing in the ZIP (issue 10). |

## 11. Reused material

| Source | What we used |
|---|---|
| S. Avidan, A. Shamir, "Seam carving for content-aware image resizing", ACM Transactions on Graphics 26(3), 2007. https://doi.org/10.1145/1276377.1276390 | The algorithm |
| S. Westrick, "Parallel Seam Carving", 2020. https://shwestrick.github.io/2020/07/29/seam-carve.html | The idea of design B. The original is written in Parallel ML, ours in C with pthreads. |
| B. G. Omotoso, "Parallelizing A Content-Aware Image Resizing with OpenSHMEM", MSc thesis, Middle Tennessee State University, 2020. https://jewlscholar.mtsu.edu/bitstreams/8af54999-3317-4970-b6c8-7ee8deb70fcd/download | The idea of design A |
| B. Barney, "POSIX Threads Programming", Lawrence Livermore National Laboratory. https://hpc-tutorials.llnl.gov/posix/ | pthreads reference |
| `pthread_barrier_wait` manual page. https://man7.org/linux/man-pages/man3/pthread_barrier_wait.3p.html | pthreads reference |
| S. Barrett, `stb_image.h` v2.34 and `stb_image_write.h` v1.19 (MIT or public domain). https://github.com/nothings/stb | Reading and writing image files, code unchanged |
| G. Dawson, "St Mary's Lighthouse at high tide", CC0 (public domain). https://commons.wikimedia.org/wiki/File:St_Mary%27s_Lighthouse_at_high_tide.jpg | The test photo in section 1 |
| matplotlib (BSD-style licence). https://matplotlib.org | Drawing the graphs in section 7 |
| Pillow (MIT-CMU licence). https://python-pillow.org | Putting the three photos of section 1 side by side |
| Claude, an AI assistant by Anthropic | Topic search, plan, source code, tests, both benchmark scripts (`bench/design_compare.sh`, `bench/bench.sh`), the graph script (`bench/plot.py`), choosing and processing the test photo, running the measurements, and drafts of sections 1, 2, 3, 4, 5, 6, 7, 8 and 9. **TODO (both):** adjust this to the course's rule on AI tools. |

## 12. Complex computing problem

| Requirement | Where we address it |
|---|---|
| 1 Conflicting requirements | Section 4: strip height against idle threads, and fast spinning against free CPU time. Measured in section 8. |
| 2 Depth of analysis | Sections 4 and 8: design A against design B |
| 3 Depth of knowledge | Section 5: data ownership, dependencies and API operations |
| 8 Interdependence | Section 5: how the four stages depend on each other |
| 9 Requirement identification | Section 8: barrier type and strip height are chosen by measuring |
