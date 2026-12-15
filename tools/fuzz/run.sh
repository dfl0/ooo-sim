#!/bin/sh
# Usage: tools/fuzz/run.sh [Project 1 part2 folder]
# Builds the check program, then runs fuzz.py. With a Project 1 folder, also
# builds that simulator (into out/, without touching the folder) and compares it.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../..
out=$here/out
mkdir -p "$out"

gcc -std=c11 -g -O1 -fsanitize=address,undefined -I"$root" -o "$out/check" "$here/check.c" \
    "$root/cpu.c" "$root/cpu_driver.c" "$root/cpu_view.c" "$root/file_parser.c" \
    "$root/isa.c" "$root/checkpoint.c" "$root/predictor.c"

if [ -n "$1" ]; then
    p1=$(cd "$1" && pwd)
    gcc -std=gnu11 -O2 -DVERSION=2.0 -DENABLE_DEBUG_MESSAGES=0 -I"$p1/include" \
        -o "$out/apex_p1" "$p1/src/main.c" "$p1/src/apex_cpu.c" "$p1/src/file_parser.c"
    exec python3 "$here/fuzz.py" "$out/check" "$out/programs" --p1 "$out/apex_p1"
fi
exec python3 "$here/fuzz.py" "$out/check" "$out/programs"
