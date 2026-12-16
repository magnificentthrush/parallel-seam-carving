"""Draws the three graphs of report section 7 from the CSV of bench/bench.sh.

    python bench/plot.py [bench/results.csv]

Writes report/speedup.png, report/stages.png and report/spread.png and prints
a table of medians. Needs matplotlib.
Speedup = median serial time / median parallel time, both for the same size.
"""
import csv
import statistics
import sys
from collections import defaultdict

import matplotlib

matplotlib.use("Agg")  # no window, only files
import matplotlib.pyplot as plt

STAGES = ["energy", "cost", "backtrack", "removal"]


def load(path):
    """Returns {(size, version, threads): [row, ...]} with numbers as floats."""
    runs = defaultdict(list)
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            for key in STAGES + ["total"]:
                row[key] = float(row[key])
            row["threads"] = int(row["threads"])
            runs[(row["size"], row["version"], row["threads"])].append(row)
    return runs


def pixels(size):
    w, h = size.split("x")
    return int(w) * int(h)


def median(rows, key):
    return statistics.median(r[key] for r in rows)


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "bench/results.csv"
    runs = load(path)
    sizes = sorted({k[0] for k in runs}, key=pixels)
    threads = sorted({k[2] for k in runs if k[1] != "serial"})
    parallel = [k[1] for k in runs if k[1] != "serial"][0]

    def serial(size):
        return runs[(size, "serial", 1)]

    def par(size, t):
        return runs[(size, parallel, t)]

    # Table of medians, printed for the report.
    print("| Size | Serial |" + "".join(f" {t} thr |" for t in threads))
    print("|---|---|" + "---|" * len(threads))
    for size in sizes:
        s = median(serial(size), "total")
        cells = "".join(f" {median(par(size, t), 'total'):.3f} s ({s / median(par(size, t), 'total'):.2f}x) |"
                        for t in threads)
        print(f"| {size} | {s:.3f} s |{cells}")

    # Graph 1: speedup against threads.
    fig, ax = plt.subplots(figsize=(6.5, 4.5))
    ax.plot(threads, threads, "k--", linewidth=1, label="ideal")
    for size in sizes:
        s = median(serial(size), "total")
        ax.plot(threads, [s / median(par(size, t), "total") for t in threads], "o-", label=size)
    ax.set_xscale("log", base=2)
    ax.set_xticks(threads, [str(t) for t in threads])
    ax.set_ylim(0, max(threads) + 1)
    ax.set_xlabel("threads")
    ax.set_ylabel("speedup over serial (median of runs)")
    ax.set_title("Speedup of the parallel version (triangles, spinning barrier)")
    ax.grid(alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig("report/speedup.png", dpi=150)

    # Graph 2: time of each stage, serial against every thread count, one panel per size.
    fig, axes = plt.subplots(1, len(sizes), figsize=(4 * len(sizes), 4.2))
    labels = ["serial"] + [f"{t} thr" for t in threads]
    for ax, size in zip(axes, sizes):
        groups = [serial(size)] + [par(size, t) for t in threads]
        bottom = [0.0] * len(groups)
        for stage in STAGES:
            heights = [median(g, stage) for g in groups]
            ax.bar(labels, heights, bottom=bottom, label=stage)
            bottom = [b + h for b, h in zip(bottom, heights)]
        ax.set_title(f"{size}, 100 seams")
        ax.set_ylabel("seconds (median)")
        ax.tick_params(axis="x", rotation=45)
        ax.grid(axis="y", alpha=0.3)
    axes[0].legend()
    fig.tight_layout()
    fig.savefig("report/stages.png", dpi=150)

    # Graph 3: every single run, relative to the median of its configuration.
    fig, ax = plt.subplots(figsize=(7, 4.5))
    configs = [("serial", 1)] + [(parallel, t) for t in threads]
    for i, size in enumerate(sizes):
        for j, (version, t) in enumerate(configs):
            rows = runs[(size, version, t)]
            m = median(rows, "total")
            x = j + (i - 1) * 0.22
            ys = [100 * (r["total"] / m - 1) for r in rows]
            ax.scatter([x] * len(ys), ys, s=18, color=f"C{i}", label=size if j == 0 else None)
    ax.axhline(0, color="k", linewidth=0.8)
    ax.set_xticks(range(len(configs)), ["serial"] + [f"{t} thr" for t in threads])
    ax.set_ylabel("difference from the median (%)")
    ax.set_title("Spread of the single runs")
    ax.grid(axis="y", alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig("report/spread.png", dpi=150)

    # Outliers: runs more than 10% away from their median.
    print("\nRuns more than 10% away from the median of their configuration:")
    for (size, version, t), rows in sorted(runs.items(), key=lambda kv: (pixels(kv[0][0]), kv[0][2])):
        m = median(rows, "total")
        for r in rows:
            if abs(r["total"] / m - 1) > 0.10:
                print(f"  {size} {version} {t} threads, run {r['run']}: {r['total']:.3f} s, median {m:.3f} s")

    # Stage speedups at 8 threads, for the text.
    print("\nStage speedup at 8 threads:")
    for size in sizes:
        parts = ", ".join(f"{st} {median(serial(size), st) / median(par(size, 8), st):.2f}x" for st in STAGES)
        print(f"  {size}: {parts}")
    print("\nwrote report/speedup.png, report/stages.png, report/spread.png")


if __name__ == "__main__":
    main()
