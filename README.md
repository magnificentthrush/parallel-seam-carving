# Parallel seam carving

Makes a photo narrower without squashing the important things in it.
See `PROJECT_PLAN.md` for the design and who does what.

**Status:** the code, tests, timings, graphs, test photo and drafts of all report sections are done.
Still open: rewriting the AI drafts in your own words (issue 8), contributions and the AI rule
(issue 9), and handing in (issue 10). `docs/STUDY_NOTES.md` helps with issues 1 and 7.

![Original, plain resize, seam carving](report/serial_demo.png)

*Left: original. Middle: plain resize. Right: our seam carving at the same width.*

## Build and run

Use Linux or Ubuntu on WSL, with `gcc` and `make`.

```bash
make
build/seam_serial photo.jpg narrower.png 200
build/seam_parallel photo.jpg narrower.png 200 8
build/seam_parallel photo.jpg narrower.png 200 8 rows sleep   # another design and barrier
```

| Argument | Meaning |
|---|---|
| Input | A PNG, JPG or BMP file, or `gen:1920x1080` for a generated scene, or `flat:64x64` for a single colour |
| Output | PNG file to write, or `-` to write nothing (use this for timing) |
| Seams | How many pixels narrower the image should become |
| Threads | Parallel program only: 1 to 256 |
| Design (optional) | `triangles` (default) or `rows` |
| Barrier (optional) | `spin` (default) or `sleep` |
| Strip (optional) | Rows per strip for triangles: `auto` (default) or a number |

Both programs print the time of each stage and a **checksum** of the final image.
Serial and parallel must print the same checksum for the same input.
Times do not include opening or saving the file. Parallel times do include creating the
threads and waiting at barriers.

Phone photos taken upright may load sideways, because the rotation tag in the file is ignored.

## Test

```bash
make test        # all tests
make test-asan   # the same tests, plus memory error checks
make test-tsan   # the same tests, plus a data race check (takes about 7 minutes)
```

| Test | What it checks |
|---|---|
| `tests/test_stages.c` | Tries every possible seam on 600 tiny images and confirms we pick the cheapest, leftmost one. Also checks that uneven pieces give the same answer as one whole. |
| `tests/run_tests.sh` | Compares the parallel PNG with the serial PNG byte for byte, with 1 to 40 threads, both designs, both barriers and several strip heights: even, uneven, tiny and all-tied images. Also boundary sizes, bad input, and saving and loading again. |

## Code map

| File | Stage |
|---|---|
| `src/seam.h` | Shared types and functions. Start here. |
| `src/energy.c` | 1. Score how noticeable each pixel is |
| `src/dp.c` | 2. Fill the cost table, and 3. walk back up to find the seam |
| `src/remove.c` | 4. Delete the seam |
| `src/image.c` | Open, generate, save and checksum images |
| `src/common.c` | Timer, working memory, and splitting work into ranges |
| `src/job.c` | Argument checks and the printed report, shared by both programs |
| `src/main_serial.c` | The serial program |
| `src/main_parallel.c` | The pthreads program, with designs A and B |
| `src/barrier.c` | The sleeping and the spinning barrier |
| `bench/design_compare.sh` | Measures the design choices, about 10 minutes. Results: `bench/design_compare.csv` |
| `bench/bench.sh` | Final timings, serial against the best version, a few minutes. Results: `bench/results.csv` |
| `bench/plot.py` | Draws the graphs of report section 7 from `bench/results.csv` (needs matplotlib) |
| `report/report.md` | The report. Edit this file. |
| `report/report.docx` | The report as a Word file with the GIKI title page. Rebuild after editing `report.md`: `node report/build_docx.js` (needs the `docx` npm package) |
| `docs/STUDY_NOTES.md` | Answers to the questions in issues 1 and 7, to check against the code |

To hand in, commit everything and run `make zip`. It packs the last commit into
`parallel-seam-carving.zip`.

## Reused material

- `third_party/stb_image.h` (v2.34) and `third_party/stb_image_write.h` (v1.19) by Sean Barrett,
  MIT or public domain, unchanged. From https://github.com/nothings/stb at commit
  `21866938dc8288aec83f31bb02e655a0d3847cd7`. Licence: `third_party/stb_LICENSE.txt`.
- The algorithm is from Avidan and Shamir (2007). `report/report.md` section 11 has the full list,
  including the use of an AI assistant.
