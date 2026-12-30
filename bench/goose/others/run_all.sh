#!/bin/bash
T=/home/jallen/tmp/claude/bt_all
t() { l=$1; shift; ms=(); kb=(); for i in 1 2 3 4 5 6 7; do o=$( { /usr/bin/time -f "%e %M" taskset -c 2 "$@" >/dev/null; } 2>&1 | tail -1 ); ms+=($(python3 -c "print(int(float('${o% *}')*1000))")); kb+=(${o#* }); done
  python3 - "$l" "${ms[*]}" "${kb[*]}" <<'PY'
import sys,statistics as s
m=sorted(map(int,sys.argv[2].split())); k=sorted(map(int,sys.argv[3].split()))
print(f"{sys.argv[1]:38s} {s.median(m):5.0f} ms  {s.median(k)/1024:6.1f} MB")
PY
}
t "Goose pool" /home/jallen/tmp/claude/goosecmp/goose_bt
t "C++ vector arena" $T/cpp_vec
t "Rust Vec arena" $T/rust_arena
t "Gort region struct" $T/gort_region
t "Go slice arena" $T/go_arena
t "Blood Vec arena" $T/blood_arena
t "Java int arrays -Xmx256m" java -XX:ActiveProcessorCount=1 -Xmx256m -cp $T/java BinTrees arena
t "Java objects -Xmx256m" java -XX:ActiveProcessorCount=1 -Xmx256m -cp $T/java BinTrees obj
t "Java objects -Xmx512m" java -XX:ActiveProcessorCount=1 -Xmx512m -cp $T/java BinTrees obj
t "Java objects -Xmx1g" java -XX:ActiveProcessorCount=1 -Xmx1g -cp $T/java BinTrees obj
t "Gort counted ref" $T/gort_counted
t "C++ new/delete" $T/cpp_new
t "Rust Box" $T/rust_box
t "Blood Box" $T/blood_box
t "Go pointers (GC)" $T/go_ptr
