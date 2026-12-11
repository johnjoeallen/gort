#!/bin/bash
# time <label> <cmd...>: five runs, median wall ms and median peak RSS KB
T=/home/jallen/tmp/claude/bt_all
t() { l=$1; shift; ms=(); kb=(); for i in 1 2 3 4 5; do o=$( { /usr/bin/time -f "%e %M" taskset -c 2 "$@" >/dev/null; } 2>&1 | tail -1 ); ms+=($(python3 -c "print(int(float('${o% *}')*1000))")); kb+=(${o#* }); done
  python3 - "$l" "${ms[*]}" "${kb[*]}" <<'PY'
import sys,statistics as s
m=sorted(map(int,sys.argv[2].split())); k=sorted(map(int,sys.argv[3].split()))
print(f"{sys.argv[1]:34s} {s.median(m):6.0f} ms ({m[0]}-{m[-1]})  {s.median(k)/1024:6.1f} MB")
PY
}
t "Goose (pool)" /home/jallen/tmp/claude/goosecmp/goose_bt
t "Gort (gortc, arenas)" /home/jallen/tmp/claude/goosecmp/gort_bt
t "C++ new/delete" $T/cpp_new
t "C++ vector arena" $T/cpp_vec
t "Rust Box" $T/rust_box
t "Rust Vec arena" $T/rust_arena
t "Go pointers (GC)" $T/go_ptr
t "Go slice arena" $T/go_arena
for h in 256m 512m 1g; do
  t "Java 25 objects -Xmx$h" java -XX:ActiveProcessorCount=1 -Xmx$h -cp $T/java BinTrees obj
  t "Java 25 int arrays -Xmx$h" java -XX:ActiveProcessorCount=1 -Xmx$h -cp $T/java BinTrees arena
done
