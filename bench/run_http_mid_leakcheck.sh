#!/bin/bash
# What does the always-on leak counter cost gort/http-mid? Same http-mid, built twice with the current gortc: default (leak check compiled out)
# and --leak-check (per-thread live counting plus the exit check). Interleaved runs of the 4-thread loadgen (GET /), server on cores 0-3.
# usage: run_http_mid_leakcheck.sh [reps]
set -e
D=$(cd "$(dirname "$0")" && pwd); R=${1:-7}; T=${TMPDIR:-$HOME/tmp/claude}/leakcheck; mkdir -p "$T"; OUT="$D/results/http_mid_leakcheck.txt"; : > "$OUT"
GC="$D/../gortc/target/release/gortc"; (cd "$D/../gortc" && cargo build --release -q) || exit 1
SRC="$D/../gort/runtime/*.gort $D/../gort/http-mid/*.gort"
GORTC_OPT=-O2 $GC build --link "$D/../gortc/rt/posix.c" -o "$T/off" $SRC 2>/dev/null
GORTC_OPT=-O2 $GC build --leak-check --link "$D/../gortc/rt/posix.c" -o "$T/on" $SRC 2>/dev/null
PORT=18600
for rep in $(seq $R); do for v in off on; do
    PORT=$((PORT+1)); taskset -c 0-3 "$T/$v" --port=$PORT --workers=4 >/dev/null 2>&1 & pid=$!; sleep 1.5
    curl -s -X PUT -d value "http://127.0.0.1:$PORT/kv/a" >/dev/null
    "$D/http/loadgen" conns=64 active=64 threads=4 cpu0=8 seconds=3 host=1 port=$PORT >/dev/null
    l=$("$D/http/loadgen" conns=64 active=64 threads=4 cpu0=8 seconds=4 host=1 port=$PORT | tail -1)
    echo "$v $(echo $l | grep -o 'rps=[0-9]*' | cut -d= -f2) $(echo $l | grep -o 'p99=[0-9]*' | cut -d= -f2)" >> "$OUT"
    kill $pid 2>/dev/null; wait $pid 2>/dev/null || true; sleep 0.5
done; done
python3 - "$OUT" <<'PY'
import sys,statistics as st,collections
d=collections.defaultdict(list)
for l in open(sys.argv[1]):
    v,r,p=l.split(); d[v].append((int(r),int(p)))
b=st.median(x[0] for x in d['on'])
for v in ['on','off']:
    r=[x[0] for x in d[v]]; print(f"leak check {v:3}  median {st.median(r):8.0f}  ({min(r)}-{max(r)})  p99 {st.median(x[1] for x in d[v]):4.0f} us  vs on {100*(st.median(r)/b-1):+5.1f}%  n={len(r)}")
PY
