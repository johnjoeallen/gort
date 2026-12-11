#!/bin/bash
# Gort against the Goose language (https://github.com/aardappel/goose) on two shared workloads: naive fib and binary-trees.
# usage: run_goose.sh [goose_checkout]   (default ~/tmp/claude/goose/src, built with cmake; fib.goose lives in the checkout's scratch dir)
D=$(dirname "$0"); GS=${1:-$HOME/tmp/claude/goose/src}; T=${TMPDIR:-$HOME/tmp/claude}/goosecmp; mkdir -p "$T"
GC="$D/../gortc/target/release/gortc"; (cd "$D/../gortc" && cargo build --release -q) || exit 1
export GORTC_OPT=-O2
"$GC" build -o "$T/gort_fib" "$D/goose/fib.gort" && "$GC" build -o "$T/gort_bt" "$D/goose/bintrees.gort" || exit 1
"$GS/build/goose" build -O2 -o "$T/goose_bt" "$GS/bench/goose/bintrees.goose" || exit 1
"$GS/build/goose" build -O2 -o "$T/goose_fib" "$D/goose/fib.goose" || exit 1
for i in 1 2 3; do echo "gort fib 42:  $(taskset -c 2 $T/gort_fib --n=42 | tr '\n' ' ')"; done
for i in 1 2 3; do echo "goose fib 42: $(taskset -c 2 $T/goose_fib 42 | tr '\n' ' ')"; done
for i in 1 2 3; do echo "gort bintrees:  $(taskset -c 2 $T/gort_bt | tail -1)"; done
for i in 1 2 3; do s=$(date +%s%N); taskset -c 2 $T/goose_bt >/dev/null; echo "goose bintrees: wall $(( ($(date +%s%N)-s)/1000000 )) ms"; done
/usr/bin/time -f "gort bintrees peak %M KB" taskset -c 2 $T/gort_bt >/dev/null
/usr/bin/time -f "goose bintrees peak %M KB" taskset -c 2 $T/goose_bt >/dev/null
