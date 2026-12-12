#!/bin/bash
# Which runtime change made gort/http-mid faster? Builds http-mid against five versions of the C runtime (bench/ablation/gort_rt0_V*.h) and runs the
# repo's 4-thread loadgen (GET /) against each, interleaved, on cores 0-3 (server, four workers) and 8-15 (client).
#   V0  typed chunk arenas only (strings, arrays and extern structs count live objects in one shared atomic)
#   V1  V3 minus the array-header pool: per-thread live count only
#   V2  V3 with the shared atomic count back: array-header pool only
#   V3  V0 + array-header pool + per-thread live count
#   V4  V3 + size-class pool for string data and array runs (the current runtime)
# The compiler is built in a scratch copy of gortc, so nothing under gortc/ is touched.
# usage: run_http_mid_ablation.sh [reps]
set -e
D=$(cd "$(dirname "$0")" && pwd); R=${1:-7}; T=${TMPDIR:-$HOME/tmp/claude}/ablate; mkdir -p "$T"; OUT="$D/results/http_mid_ablation.txt"; : > "$OUT"
W="$T/gortc_copy"; rm -rf "$W"; mkdir -p "$W"
cp -r "$D/../gortc/src" "$D/../gortc/rt" "$D/../gortc/Cargo.toml" "$W/"; [ -f "$D/../gortc/Cargo.lock" ] && cp "$D/../gortc/Cargo.lock" "$W/"
for v in V0 V1 V2 V3 V4; do
    cp "$D/ablation/gort_rt0_$v.h" "$W/src/gort_rt0.h"
    (cd "$W" && cargo build --release -q && GORTC_OPT=-O2 ./target/release/gortc build --link rt/posix.c -o "$T/mid_$v" "$D"/../gort/runtime/*.gort "$D"/../gort/http-mid/*.gort)
done
PORT=18400
for rep in $(seq $R); do for v in V0 V1 V2 V3 V4; do
    PORT=$((PORT+1)); taskset -c 0-3 "$T/mid_$v" --port=$PORT --workers=4 >/dev/null 2>&1 & pid=$!; sleep 1.5
    curl -s -X PUT -d value "http://127.0.0.1:$PORT/kv/a" >/dev/null
    "$D/http/loadgen" conns=64 active=64 threads=4 cpu0=8 seconds=3 host=1 port=$PORT >/dev/null
    l=$("$D/http/loadgen" conns=64 active=64 threads=4 cpu0=8 seconds=4 host=1 port=$PORT | tail -1)
    echo "$v $(echo $l | grep -o 'rps=[0-9]*' | cut -d= -f2) $(echo $l | grep -o 'p99=[0-9]*' | cut -d= -f2)" >> "$OUT"
    kill $pid 2>/dev/null; wait $pid 2>/dev/null; sleep 0.5
done; done
python3 - "$OUT" <<'PY'
import sys,statistics as st,collections
d=collections.defaultdict(list)
for l in open(sys.argv[1]):
    v,r,p=l.split(); d[v].append((int(r),int(p)))
b=st.median(x[0] for x in d['V0'])
for v in ['V0','V1','V2','V3','V4']:
    r=[x[0] for x in d[v]]; print(f"{v}  median {st.median(r):8.0f}  ({min(r)}-{max(r)})  p99 {st.median(x[1] for x in d[v]):4.0f} us  vs V0 {100*(st.median(r)/b-1):+5.1f}%  n={len(r)}")
PY
