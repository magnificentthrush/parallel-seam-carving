#!/bin/bash
# Final timings: serial against the best parallel version (design B, triangles,
# with the spinning barrier, which is the default of seam_parallel).
#   sizes:   960x540, 1920x1080, 3840x2160, 100 seams each
#   threads: 1, 2, 4, 8 and 16
#   runs:    5 of everything
# Writes one line per run to a CSV file and checks that every parallel run
# printed the same checksum as the serial run of the same size.
#
# Usage: bench/bench.sh [OUTPUT.csv]
set -e
out=${1:-bench/results.csv}
runs=5
seams=100
sizes="960x540 1920x1080 3840x2160"
thread_counts="1 2 4 8 16"

make >/dev/null
echo "run,size,seams,version,threads,energy,cost,backtrack,removal,total,checksum" >"$out"

# run_once RUN SIZE PROGRAM [ARGUMENTS...]: one run, appended as one CSV line.
# The programs print lines like "energy 0.123 s"; we keep the value after the name.
run_once() {
    local run=$1 size=$2 program=$3
    shift 3
    "build/$program" "gen:$size" - "$seams" "$@" |
        awk -v start="$run,$size,$seams" '
            { name = $1; $1 = ""; sub(/^ +/, ""); sub(/ s$/, ""); v[name] = $0 }
            END { print start "," v["version"] "," v["threads"] "," v["energy"] "," v["cost"] "," \
                        v["backtrack"] "," v["removal"] "," v["total"] "," v["checksum"] }' >>"$out"
}

# The outer loop is over runs, so a slow moment of the computer hits all
# configurations a little instead of all runs of one configuration.
for run in $(seq $runs); do
    for size in $sizes; do
        echo "run $run of $runs, $size" >&2
        run_once $run $size seam_serial
        for threads in $thread_counts; do
            run_once $run $size seam_parallel $threads
        done
    done
done

# Each size must have exactly one checksum over all its runs.
bad=0
for size in $sizes; do
    n=$(awk -F, -v s="$size" '$2 == s { print $11 }' "$out" | sort -u | wc -l)
    if [ "$n" != 1 ]; then
        echo "error: $size gave $n different images" >&2
        bad=1
    fi
done
[ $bad = 0 ] || exit 1
echo "done: $out ($(($(wc -l <"$out") - 1)) runs, all images identical to serial)" >&2
