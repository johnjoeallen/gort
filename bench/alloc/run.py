#!/usr/bin/env python3
"""Gort's own allocator against malloc/free from glibc, jemalloc and mimalloc: the same generated C, built as is and with -DGORT_LIBC_ALLOC,
the latter run with each library preloaded. JEMALLOC_SO and MIMALLOC_SO name the libraries if they are not where Debian puts them; one that is
not found is left out.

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
ALLOCATORS = {"jemalloc": os.environ.get("JEMALLOC_SO", "/usr/lib/x86_64-linux-gnu/libjemalloc.so.2"),
              "mimalloc": os.environ.get("MIMALLOC_SO", "/usr/lib/x86_64-linux-gnu/libmimalloc.so.3")}

def columns():
    """Name of each column, the build it runs, and its environment."""
    cols = [("Gort", "gort", None), ("glibc", "malloc", None)]
    for name, so in ALLOCATORS.items():
        env = {**os.environ, "LD_PRELOAD": os.path.abspath(so)}
        # the loader only warns about a preload it cannot use, so look for it in a process's own map
        if os.path.exists(so) and name in subprocess.run(["cat", "/proc/self/maps"], capture_output=True, text=True, env=env).stdout:
            cols.append((name, "malloc", env))
        else:
            print(f"{name} not found at {so}: left out", file=sys.stderr)
    return cols

THREADED = [
    ("each thread its own, 1 thread", ["own", "1"]), ("each thread its own, 8 threads", ["own", "8"]),
    ("one thread makes, another drops", ["handoff"]),
    ("random churn, sizes to 256 B", ["churn", "256"]), ("random churn, sizes to 16 KB", ["churn", "16384"]),
]

def cc(cfile, exe, opt, extra, links=()):
    subprocess.run(["cc", opt, "-std=gnu11", "-fwrapv", "-w", *extra, cfile, *links, os.path.join(ROOT, "gortc/rt/posix.c"),
                    "-ffunction-sections", "-Wl,--gc-sections", "-o", exe, "-lpthread"], check=True)

def measure(cmd, runs, cpus, env=None):
    times, peaks = [], []
    for _ in range(runs):
        r = subprocess.run(cmd, capture_output=True, text=True, check=True, env=env, preexec_fn=lambda: os.sched_setaffinity(0, cpus))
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

        cols = columns()
        for opt in ["-O1", "-O2"]:
            def built(cfile, prefix, links=()):
                exes = {}
                for v, extra in VARIANTS.items():
                    exes[v] = os.path.join(tmp, prefix + v)
                    cc(cfile, exes[v], opt, extra, links)
                return exes

            def row(exes, args, cpus):
                return [measure([exes[v], *args], runs, cpus, env) for _, v, env in cols]

            rows = [(name, row(built(cfile, "x_", [clock]), [], one)) for name, cfile in programs.items()]
            exes = built(harness, "h_")
            for name, args in THREADED:
                rows.append((name, row(exes, args, one if args[0] == "churn" or args == ["own", "1"] else all_cpus)))
            for title, i, fmt in [("Time, ms", 0, "{:.0f}"), ("Peak resident memory, MB", 1, "{:.1f}")]:
                print(f"\n### {title} (`cc {opt}`, median of {runs})\n")
                print("| Workload | " + " | ".join(n for n, _, _ in cols) + " |\n|---|" + "---|" * len(cols))
                for name, r in rows:
                    print(f"| {name} | " + " | ".join(fmt.format(c[i]) for c in r) + " |")

if __name__ == "__main__":
    main()
