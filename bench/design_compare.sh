#!/bin/bash
# Compares the design choices of the cost table stage (Member B):
#   part 1: design A (rows) and B (triangles), each with both barriers
#   part 2: strip heights for design B
# Writes one line per run to a CSV file. Takes about 10 minutes.
#
# Usage: bench/design_compare.sh [OUTPUT.csv]
set -e
out=${1:-bench/design_compare.csv}
runs=3
inputs=("1920x1080 100" "3840x2160 60") # size and number of seams

make >/dev/null
echo "run,size,seams,version,threads,energy,cost,backtrack,removal,total,checksum" >"$out"

# measure RUN SIZE SEAMS PROGRAM [ARGUMENTS...]: one run, one CSV line
measure() {
    local run=$1 size=$2 seams=$3 program=$4
    shift 4
    "build/$program" "gen:$size" - "$seams" "$@" |
        awk -v start="$run,$size,$seams" '
            { key = $1; $1 = ""; sub(/^ +/, ""); sub(/ s$/, ""); value[key] = $0 }
            END { print start "," value["version"] "," value["threads"] "," value["energy"] "," \
                        value["cost"] "," value["backtrack"] "," value["removal"] "," \
                        value["total"] "," value["checksum"] }' >>"$out"
}

# Every version runs once before any version runs again. If the computer slows
# down for a while, that then hits all versions and not just one of them.
for run in $(seq $runs); do
    for input in "${inputs[@]}"; do
        set -- $input
        echo "run $run of $runs, $1" >&2
        measure $run $1 $2 seam_serial
        for threads in 2 4 8 16; do
            for version in "rows sleep" "rows spin" "triangles sleep" "triangles spin"; do
                measure $run $1 $2 seam_parallel $threads $version
            done
        done
        for strip in 8 16 32 64 128 256 512; do
            for barrier in sleep spin; do
                measure $run $1 $2 seam_parallel 8 triangles $barrier $strip
            done
        done
    done
done

# All versions must have produced the same image for the same input.
different=$(tail -n +2 "$out" | cut -d, -f2,11 | sort -u | wc -l)
if [ "$different" != "${#inputs[@]}" ]; then
    echo "error: not all versions produced the same image, see $out" >&2
    exit 1
fi
echo "done: $out (all images identical)" >&2
