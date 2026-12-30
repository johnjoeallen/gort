#!/bin/bash
# Build the Blood benchmarks. usage: build.sh [out_dir]   (blood on PATH; it needs a `clang` 16+ on PATH too)
OUT=$(realpath -m "${1:-$HOME/tmp/claude/bt_all}"); mkdir -p "$OUT"; cd "$(dirname "$0")" || exit 1
for p in box arena fib; do blood build bench.$p.main --release -o "$OUT/blood_$p" || exit 1; done
