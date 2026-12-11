#!/bin/bash
t() { l=$1; shift; ms=(); kb=(); for i in 1 2 3 4 5 6 7; do o=$( { /usr/bin/time -f "%e %M" taskset -c 2 "$@" >/dev/null; } 2>&1 | tail -1 ); ms+=($(python3 -c "print(int(float('${o% *}')*1000))")); kb+=(${o#* }); done
  python3 - "$l" "${ms[*]}" "${kb[*]}" <<'PY'
import sys,statistics as s
m=sorted(map(int,sys.argv[2].split())); k=sorted(map(int,sys.argv[3].split()))
print(f"{sys.argv[1]:36s} {s.median(m):5.0f} ms ({m[0]}-{m[-1]})  {s.median(k)/1024:5.1f} MB")
PY
}
T=/home/jallen/tmp/claude/bt_all
t "region, local holds counted" $T/region
t "region, borrowed reads uncounted" $T/region_b
t "Gort (gortc now)" /home/jallen/tmp/claude/goosecmp/gort_bt
t "Goose" /home/jallen/tmp/claude/goosecmp/goose_bt
t "C++ vector arena" $T/cpp_vec
