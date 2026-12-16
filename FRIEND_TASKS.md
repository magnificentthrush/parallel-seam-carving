# Tasks for Member A

> **Update:** parts 2 and 3 (`bench/bench.sh`, `bench/plot.py`) and drafts of report sections 1, 3, 7
> and 9 were done by the AI assistant. What is left for you: understand the code (part 1, see
> `docs/STUDY_NOTES.md`), your own photo (issue 4), and checking and rewriting the drafts of your sections
> in your own words.

Member B's part (cost table, both designs, barriers, tests) is finished.
These parts are yours. Nothing here needs changes to the code in `src/`.

Each part is also a GitHub issue with the label `member-a`. Close the issue when the part is done. The order matters: 3 needs 2, and 5 needs 3.

## 1. Understand your part of the code

The code for your stages is already written, so read it until you can explain it without looking.

- [ ] `src/energy.c`: how a pixel gets its score, and what happens at the image edges
- [ ] `src/remove.c`: why it uses `memmove` and not `memcpy`
- [ ] `src/image.c` and `src/job.c`: opening, saving and the printed report
- [ ] `carve_as_member()` in `src/main_parallel.c`: how energy and removal are split by rows

Check yourself with these questions:

1. Energy reads pixels from rows owned by other threads. Why is that safe?
2. Why must all threads wait after removal, before the next energy stage?
3. What does `split_range()` do with 517 rows and 7 threads?

## 2. Write `bench/bench.sh`

It measures serial against our best parallel version for the final results.

- [ ] Sizes: `gen:960x540`, `gen:1920x1080`, `gen:3840x2160`
- [ ] Threads: 1, 2, 4, 8 and 16
- [ ] At least 5 runs of everything
- [ ] Output: one CSV line per run
- [ ] Check that every run prints the same checksum as serial

Commands to time (the default design is triangles with the spinning barrier):

```bash
build/seam_serial   gen:1920x1080 - 100
build/seam_parallel gen:1920x1080 - 100 8
```

`bench/design_compare.sh` is Member B's script. Use it to see how the output can be read, but write
your own. Close other programs and plug in the charger before the final run.

## 3. Write `bench/plot.py`

- [ ] Graph 1: speedup against threads, one line per image size, plus the ideal line
- [ ] Graph 2: time of each stage, serial against parallel
- [ ] Graph 3: the spread of the single runs, so that outliers are visible

Speedup = **median** serial time / **median** parallel time. Save the graphs in `report/`.

## 4. Try a real photo

- [ ] Use a photo you took yourself, so there is no licence problem
- [ ] Run serial and parallel, and confirm that the checksums match
- [ ] Put the before and after pictures in `report/`

## 5. Write your report sections

In `report/report.md`, fill in every place marked **TODO (Member A)**:

- [ ] Section 1: the problem, with your photo
- [ ] Section 3: energy and removal
- [ ] Section 7: results and trends
- [ ] Section 9: hardware

These questions help with section 7:

- How does the speedup change with more threads, and with larger images?
- What happens at 16 threads, and why might that be? The CPU has 8 cores and 16 logical CPUs.
- Which runs are outliers? Keep them in the data and mention them.

Commands for section 9:

```bash
lscpu | grep -E 'Model name|^CPU\(s\)|Thread|Core|L1d|L2|L3'
free -h | head -2
gcc --version | head -1
uname -r
```

## 6. Together with Member B

- [ ] Explain your parts to each other
- [ ] Section 10: write truthfully who did what
- [ ] Check the course's rule on AI tools, and describe the AI help in section 11 accordingly
- [ ] Unpack the ZIP in a new folder and run `make test` there before handing it in
