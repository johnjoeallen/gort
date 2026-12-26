#!/usr/bin/env python3
"""Time and peak memory of one workload per shape of allocation, under the ordinary heap and each arena block (D21).

    cargo build --release --manifest-path gortc/Cargo.toml
    python3 bench/arena/run.py [runs]

`ordinary` is a program with no arena block at all, so it has none of the arena code compiled in."""
import os, statistics, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
GORTC = os.path.join(HERE, "../../gortc/target/release/gortc")
MODES = ["ordinary", "heap", "stack", "secured"]

PRELUDE = '''package t
extern fn nowUs(): i64
extern fn peakKb(): i64
extern fn cleaned()
extern fn cleanups(): i64
struct Node {
    name: String
    next: ref Node?
    @NODE@
}
struct Field {
    name: String
    value: String
    @FIELD@
}
struct Item {
    n: i64
    @ITEM@
}
fn handle(i: i64): i64 {
    var out = Array<u8>()
    var k = 0
    while (k < 12) {
        ref Field f = new Field { name: "header-" + str(k), value: "value " + str(i + k) }
        let line = f.name + ": " + f.value
        out.append(line.toBytes())
        k += 1
    }
    return out.length() as i64
}
fn list(n: i64, pad: String): i64 {
    ref Node head = new Node { name: pad + str(0), next: null }
    var i: i64 = 1
    while (i < n) { head = new Node { name: pad + str(i), next: head } ; i += 1 }
    return head.name.length() as i64
}
fn build(n: i64): ref Node {
    ref Node head = new Node { name: "n" + str(0), next: null }
    var i: i64 = 1
    while (i < n) { head = new Node { name: "n" + str(i), next: head } ; i += 1 }
    return head
}
fn walk(depth: i64): i64 {
    if (depth == 0) { return 0 }
    ref Item g = new Item { n: depth }
    let s = "node at " + str(g.n)
    return s.length() as i64 + walk(depth - 1) + walk(depth - 1)
}
'''

# name, what it does, the body of main: `BLOCK` is where the arena block goes
WORKLOADS = [
    ("request, block each", "200k requests of about 100 allocations, a block around each",
     "var i: i64 = 0\n while (i < 200000) { BLOCK { sum += handle(i) } ; i += 1 }"),
    ("request, one block", "the same 200k requests inside one block",
     "BLOCK { var i: i64 = 0\n while (i < 200000) { sum += handle(i) ; i += 1 } }"),
    ("temporaries, in order", "3M joined strings, each dropped in reverse order",
     'BLOCK { var i: i64 = 0\n while (i < 3000000) { ref Item g = new Item { n: i } ; let n = str(g.n) ; let s = "item " + n ; sum += s.length() as i64 ; i += 1 } }'),
    ("temporaries, out of order", '3M joined strings `"item " + str(i)`',
     'BLOCK { var i: i64 = 0\n while (i < 3000000) { ref Item g = new Item { n: i } ; let s = "item " + str(g.n) ; sum += s.length() as i64 ; i += 1 } }'),
    ("objects only", "3M short-lived objects",
     "BLOCK { var i: i64 = 0\n while (i < 3000000) { ref Item g = new Item { n: i } ; sum += g.n ; i += 1 } }"),
    ("replace one value", "3M strings assigned to one variable outside the loop",
     'BLOCK { var kept = ""\n var i: i64 = 0\n while (i < 3000000) { ref Item g = new Item { n: i } ; kept = "item " + str(g.n) ; i += 1 }\n sum += kept.length() as i64 }'),
    ("keep output, temporaries", "1M lines built and appended to an array outside the loop",
     'BLOCK { var out = Array<u8>()\n var i: i64 = 0\n while (i < 1000000) { ref Item g = new Item { n: i } ; let s = "item " + str(g.n) ; out.append(s.toBytes()) ; i += 1 }\n sum += out.length() as i64 }'),
    ("grow one array", "20M appends of one byte, after making one object",
     "BLOCK { ref Item g = new Item { n: 1 }\n sum += g.n\n var xs = Array<u8>()\n var i = 0\n while (i < 20000000) { xs.append(1 as u8) ; i += 1 }\n sum += xs.length() as i64 }"),
    ("build a list, drop it", "50 blocks that each build a list of 20k nodes in a function, which drops it",
     'var r = 0\n while (r < 50) { BLOCK { sum += list(20000, "n") } ; r += 1 }'),
    ("hold a list to block end", "50 blocks that each keep a list of 20k nodes in a local until they are left",
     'var r = 0\n while (r < 50) { BLOCK { ref Node head = build(20000)\n sum += head.name.length() as i64 } ; r += 1 }'),
    ("two phases", "200k short-named nodes dropped, then 200k long-named",
     'BLOCK { sum += list(200000, "a")\n sum += list(200000, "a-much-longer-name-than-before-so-it-needs-a-bigger-size-class-") }'),
    ("recursion", "a binary recursion of depth 20, a temporary string in each call",
     "BLOCK { sum += walk(20) }"),
]

C = '''#include <stdint.h>
#include <stdio.h>
#include <time.h>
int64_t gort_x_nowUs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000 + t.tv_nsec / 1000; }
/* VmHWM starts again at exec; getrusage's ru_maxrss would carry over the size of the process that started us */
int64_t gort_x_peakKb(void) {
    char line[256]; long kb = 0; FILE *f = fopen("/proc/self/status", "r");
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "VmHWM: %ld", &kb) == 1) break;
    if (f) fclose(f);
    return kb;
}
static volatile int64_t count;
void gort_x_cleaned(void) { count++; }
int64_t gort_x_cleanups(void) { return count; }
'''

def main():
    runs = int(sys.argv[1]) if len(sys.argv) > 1 else 7
    core = sorted(os.sched_getaffinity(0))[min(2, len(os.sched_getaffinity(0)) - 1)]
    with tempfile.TemporaryDirectory() as tmp:
        cfile = os.path.join(tmp, "clock.c")
        open(cfile, "w").write(C)
        for opt, cleanup in [(o, c) for o in ["-O1", "-O2"] for c in [False, True]]:
            results = {}
            prelude = PRELUDE
            for tag in ["@NODE@", "@FIELD@", "@ITEM@"]:
                prelude = prelude.replace(tag, "fn cleanup() { cleaned() }" if cleanup else "")
            label = "with cleanup()" if cleanup else "no cleanup()"
            for w, (name, _, body) in enumerate(WORKLOADS):
                sums = set()
                for mode in MODES:
                    block = "" if mode == "ordinary" else mode
                    src, exe = os.path.join(tmp, f"w{w}_{mode}.gort"), os.path.join(tmp, f"w{w}_{mode}{opt}{int(cleanup)}")
                    open(src, "w").write(prelude + "fn main() {\n var sum: i64 = 0\n let t0 = nowUs()\n " + body.replace("BLOCK", block)
                                         + '\n let us = nowUs() - t0\n println(str(us) + " " + str(peakKb()) + " " + str(sum) + "/" + str(cleanups()))\n}\n')
                    subprocess.run([GORTC, "build", src, "--link", cfile, "-o", exe], check=True, env={**os.environ, "GORTC_OPT": opt})
                    times, peaks = [], []
                    for _ in range(runs):
                        r = subprocess.run([exe], capture_output=True, text=True, preexec_fn=lambda: os.sched_setaffinity(0, {core}))
                        if r.returncode:
                            times = None
                            print(f"{name} / {mode}: exit {r.returncode}: {r.stderr.strip()}", file=sys.stderr)
                            break
                        us, kb, s = r.stdout.split()
                        times.append(int(us)); peaks.append(int(kb)); sums.add(s)
                    results[w, mode] = (statistics.median(times) / 1000, statistics.median(peaks) / 1024) if times else None
                assert len(sums) <= 1, f"{name}: the modes disagree: {sums}"
            for title, i, fmt in [("Time, ms", 0, "{:.0f}"), ("Peak resident memory, MB", 1, "{:.1f}")]:
                print(f"\n### {title}, {label} (`cc {opt}`, median of {runs})\n")
                print("| Workload | " + " | ".join(MODES) + " |\n|---|" + "---|" * len(MODES))
                for w, (name, _, _) in enumerate(WORKLOADS):
                    print(f"| {name} | " + " | ".join(fmt.format(results[w, m][i]) if results[w, m] else "failed" for m in MODES) + " |")
        print("\n" + "\n".join(f"- **{n}:** {d}." for n, d, _ in WORKLOADS))

if __name__ == "__main__":
    main()
