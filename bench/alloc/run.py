#!/usr/bin/env python3
"""Gort's own allocator against glibc malloc/free: the same generated C, built as is and with -DGORT_LIBC_ALLOC.

    cargo build --release --manifest-path gortc/Cargo.toml
    python3 bench/alloc/run.py [runs]
"""
import importlib.util, os, statistics, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "../..")
GORTC = os.path.join(ROOT, "gortc/target/release/gortc")
spec = importlib.util.spec_from_file_location("arena", os.path.join(HERE, "../arena/run.py"))
arena = importlib.util.module_from_spec(spec)
spec.loader.exec_module(arena)

# -fno-builtin: otherwise gcc may delete a malloc and free pair altogether, and the loop would measure nothing
VARIANTS = {"gort": [], "malloc": ["-DGORT_LIBC_ALLOC", "-fno-builtin-malloc", "-fno-builtin-free", "-fno-builtin-calloc"]}
THREADED = [
    ("each thread its own, 1 thread", ["own", "1"]), ("each thread its own, 8 threads", ["own", "8"]),
    ("one thread makes, another drops", ["handoff"]),
    ("random churn, sizes to 256 B", ["churn", "256"]), ("random churn, sizes to 16 KB", ["churn", "16384"]),
]

def cc(cfile, exe, opt, extra, links=()):
    subprocess.run(["cc", opt, "-std=gnu11", "-fwrapv", "-w", *extra, cfile, *links, os.path.join(ROOT, "gortc/rt/posix.c"),
                    "-ffunction-sections", "-Wl,--gc-sections", "-o", exe, "-lpthread"], check=True)

def measure(cmd, runs, cpus):
    times, peaks = [], []
    for _ in range(runs):
        r = subprocess.run(cmd, capture_output=True, text=True, check=True, preexec_fn=lambda: os.sched_setaffinity(0, cpus))
        us, kb = r.stdout.split()[:2]
        times.append(int(us)); peaks.append(int(kb))
    return statistics.median(times) / 1000, statistics.median(peaks) / 1024

def main():
    runs = int(sys.argv[1]) if len(sys.argv) > 1 else 7
    all_cpus = os.sched_getaffinity(0)
    one = {sorted(all_cpus)[min(2, len(all_cpus) - 1)]}
    prelude = arena.PRELUDE
    for tag in ["@NODE@", "@FIELD@", "@ITEM@"]:
        prelude = prelude.replace(tag, "")
    with tempfile.TemporaryDirectory() as tmp:
        clock = os.path.join(tmp, "clock.c")
        open(clock, "w").write(arena.C)

        def emit(name, source):
            src = os.path.join(tmp, name + ".gort")
            open(src, "w").write(source)
            return subprocess.run([GORTC, "emit", src], capture_output=True, text=True, check=True).stdout

        programs = {}
        for w, (name, _, body) in enumerate(arena.WORKLOADS):
            programs[name] = os.path.join(tmp, f"w{w}.c")
            open(programs[name], "w").write(emit(f"w{w}", prelude + "fn main() {\n var sum: i64 = 0\n let t0 = nowUs()\n "
                                                 + body.replace("BLOCK", "") + '\n let us = nowUs() - t0\n println(str(us) + " " + str(peakKb()))\n}\n'))
        c = emit("item", "package t\nstruct Item { n: i64 }\nfn main() { ref Item g = new Item { n: 1 }\n println(g.n) }\n")
        assert c.count("\nint main(void) {") == 1
        harness = os.path.join(tmp, "harness.c")
        open(harness, "w").write(c.replace("\nint main(void) {", "\nstatic int gort_program_main(void) {") + open(os.path.join(HERE, "harness.c")).read())

        for opt in ["-O1", "-O2"]:
            rows = []
            for name, cfile in programs.items():
                row = []
                for v, extra in VARIANTS.items():
                    exe = os.path.join(tmp, "x_" + v)
                    cc(cfile, exe, opt, extra, [clock])
                    row.append(measure([exe], runs, one))
                rows.append((name, row))
            exes = {}
            for v, extra in VARIANTS.items():
                exes[v] = os.path.join(tmp, "h_" + v)
                cc(harness, exes[v], opt, extra)
            for name, args in THREADED:
                cpus = one if args[0] == "churn" or args == ["own", "1"] else all_cpus
                rows.append((name, [measure([exes[v], *args], runs, cpus) for v in VARIANTS]))
            print(f"\n### `cc {opt}`, median of {runs}\n")
            print("| Workload | Gort, ms | malloc, ms | Gort, MB | malloc, MB |\n|---|---|---|---|---|")
            for name, ((gt, gm), (mt, mm)) in rows:
                print(f"| {name} | {gt:.0f} | {mt:.0f} | {gm:.1f} | {mm:.1f} |")

if __name__ == "__main__":
    main()
