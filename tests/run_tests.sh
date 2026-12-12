#!/bin/bash
# Tests both programs: boundary cases, bad input, and parallel against serial.
# Usage: tests/run_tests.sh BUILD_FOLDER
build=${1:-build}
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
passed=0
failed=0

report() { # report DESCRIPTION OK(0 or 1)
    if [ "$2" = 1 ]; then
        passed=$((passed + 1))
    else
        failed=$((failed + 1))
        echo "FAIL: $1"
    fi
}

# good INPUT SEAMS EXPECTED_SIZE: must work and give that size
good() {
    local out ok=0
    out=$("$build/seam_serial" "$1" - "$2" 2>&1) &&
        echo "$out" | grep -q -- "-> $3\$" && ok=1
    report "$1 with $2 seams should give $3" $ok
}

# same INPUT SEAMS THREADS...: every parallel version must write the same file
# as serial, byte for byte, for each number of threads
all_versions=("rows sleep" "rows spin" "triangles sleep" "triangles spin"
              "triangles spin 1" "triangles spin 3" "triangles spin 16" "triangles spin 1000")
versions=("${all_versions[@]}")
same() {
    local input=$1 seams=$2 threads version ok
    shift 2
    "$build/seam_serial" "$input" "$temp/serial.png" "$seams" >/dev/null 2>&1 ||
        report "serial $input with $seams seams" 0
    for threads in "$@"; do
        for version in "${versions[@]}"; do
            rm -f "$temp/parallel.png"
            ok=0
            # $version is left unquoted on purpose: it holds several arguments.
            timeout 120 "$build/seam_parallel" "$input" "$temp/parallel.png" "$seams" "$threads" \
                $version >"$temp/log" 2>&1 &&
                cmp -s "$temp/serial.png" "$temp/parallel.png" && ok=1
            report "$input, $seams seams, $threads threads, $version: not the same as serial" $ok
            [ $ok = 1 ] || head -5 "$temp/log"
        done
    done
}

# bad ARGUMENTS...: must stop with a clear error (exit code 1 or 2), not crash
bad() { refused seam_serial "$@"; }
bad_parallel() { refused seam_parallel "$@"; }
refused() {
    local code ok=0 program=$1
    shift
    "$build/$program" "$@" >/dev/null 2>"$temp/err"
    code=$?
    { [ $code = 1 ] || [ $code = 2 ]; } && grep -qE '^(error|usage)' "$temp/err" && ok=1
    report "$program should refuse: $* (exit code $code)" $ok
}

good gen:400x300 50 350x300     # normal
good gen:101x67 40 61x67        # odd sizes
good gen:1x1 0 1x1              # smallest image
good gen:2x50 1 1x50            # down to one column
good gen:60x1 59 1x1            # one row, every possible seam removed
good gen:1x80 0 1x80            # one column
good flat:64x64 20 44x64        # every seam is a tie

bad                             # no arguments
bad gen:10x10 - 10              # as many seams as columns
bad gen:10x10 - -1
bad gen:10x10 - 3abc
bad gen:0x10 - 0
bad gen:10x10junk - 1
bad "$temp/missing.png" - 1
bad gen:10x10 "$temp/no/such/folder.png" 1

# Saving and loading again must not change the picture.
a=$("$build/seam_serial" gen:120x80 "$temp/a.png" 15 | grep checksum)
b=$("$build/seam_serial" "$temp/a.png" - 0 | grep checksum)
[ -n "$a" ] && [ "$a" = "$b" ] && ok=1 || ok=0
report "PNG saved and loaded again is identical" $ok

# The original file must never be overwritten.
bad "$temp/a.png" "$temp/a.png" 1

same gen:400x300 50 1 2 4 8       # normal: divides evenly
same gen:1003x517 10 3 7          # uneven: nothing divides evenly
same gen:101x67 100 1 2 3 5 7     # carved down to a single column
same gen:40x5 20 4 8 16           # more threads than rows
same gen:5x40 4 4 8 16            # more threads than columns
same gen:1x1 0 1 4                # smallest image, nothing to do
same gen:60x1 59 1 3              # one row
same gen:1x80 0 3                 # one column, no seams
same flat:97x64 30 1 3 4 7        # every seam is a tie

# Short and wide: without the barrier after the energy stage, only the top row
# can go wrong. The race check misses that on tall images but finds it here.
same gen:2001x4 20 2 4

same gen:50x30 10 40              # more threads than CPUs: spinning must not hang

# A timing mistake may show up only sometimes, so repeat one uneven case.
same gen:61x37 25 5 5 5 5 5 5 5 5 5 5

bad_parallel                      # no arguments
bad_parallel gen:10x10 - 2        # THREADS missing
bad_parallel gen:10x10 - 2 0
bad_parallel gen:10x10 - 2 -4
bad_parallel gen:10x10 - 2 257
bad_parallel gen:10x10 - 2 two
bad_parallel gen:10x10 - 10 2     # as many seams as columns
bad_parallel gen:10x10 - 2 2 circles
bad_parallel gen:10x10 - 2 2 rows nap
bad_parallel gen:10x10 - 2 2 rows spin 8          # rows have no strips
bad_parallel gen:10x10 - 2 2 triangles spin 0
bad_parallel gen:10x10 - 2 2 triangles spin 10001
bad_parallel gen:10x10 - 2 2 triangles spin 8 9   # too many arguments

echo "programs: $((passed + failed)) checks, $failed failed"
[ $failed = 0 ]
