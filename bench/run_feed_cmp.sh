#!/bin/bash
# The $12-server-challenge feed server (gort/feed) built with the current gortc and with the pre-arena gortc (git 2312cb9^, in a worktree),
# probed alternately at the same user count with the local scoring procedure (server on one core, 2 GB, 65,535 descriptors; Node load generator).
# usage: run_feed_cmp.sh [users=65000] [reps=3] [ramp=60] [hold=120]     env: OLD=<worktree of 2312cb9^ with gort/feed/bin/feed built>
set -u
D=$(cd "$(dirname "$0")/.." && pwd); U=${1:-65000}; R=${2:-3}; RAMP=${3:-60}; HOLD=${4:-120}
T=${TMPDIR:-$HOME/tmp/claude}/feedcmp; OLD=${OLD:-$T/old}; export WORK=$T/work; mkdir -p "$WORK"; OUT="$D/bench/results/feed_cmp.txt"; : > "$OUT"
for rep in $(seq "$R"); do for v in old new; do
    S="$D/gort/feed"; [ $v = old ] && S="$OLD/gort/feed"
    line=$(bash "$S/bench/search.sh" probe "$U" "$RAMP" "$HOLD" 2>&1 | grep -E "PASS|FAIL" | tail -1)
    echo "$v $line" >> "$OUT"; echo "$v $line"
done; done
python3 - "$OUT" <<'PY'
import sys,json,statistics as st,collections
d=collections.defaultdict(list)
for l in open(sys.argv[1]):
    v,st_,js=l.split(None,2); j=json.loads(js); j['res']=st_; d[v].append(j)
for v in ('old','new'):
    x=d[v]; f=lambda k: st.median(i[k] for i in x)
    print(f"{v}: n={len(x)} pass={sum(i['res']=='PASS' for i in x)}  rps {f('rps'):.0f}  p95 {f('p95'):.2f} ms  p99 {f('p99'):.2f} ms  err {f('errPct'):.2f}%  cpu {f('serverCpuPct'):.1f}%  {f('usPerReq'):.1f} us/req  peak {f('serverPeakMB'):.0f} MB")
PY
