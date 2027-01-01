#!/usr/bin/env python3
"""Memory held against memory asked for, and the cost of allocating and freeing, on a server-like mix of sizes (mixed.c).

    cargo build --release --manifest-path gortc/Cargo.toml
    python3 bench/alloc/mixed.py [runs]
"""
import importlib.util, os, statistics, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("run", os.path.join(HERE, "run.py"))
run = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run)

STAGES = [("filled", "cache filled")] + [(f"phase{i}", f"after phase {i}") for i in range(1, 7)] + [
    ("evicted", "90% evicted"), ("idle", "11 s later"), ("refilled", "filled again")]

def main():
    runs = int(sys.argv[1]) if len(sys.argv) > 1 else 3
    cols = run.columns()
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "item.gort")
        open(src, "w").write('package t\nstruct Item { n: i64 }\nfn main() { ref Item g = new Item { n: 1 }\n var a = Array<u8>()\n println(str(g.n + a.length() as i64)) }\n')
        c = subprocess.run([run.GORTC, "emit", src], capture_output=True, text=True, check=True).stdout
        cfile = os.path.join(tmp, "mixed.c")
        open(cfile, "w").write(c.replace("\nint main(void) {", "\nstatic int gort_program_main(void) {") + open(os.path.join(HERE, "mixed.c")).read())
        exes = {}
        for v, extra in run.VARIANTS.items():
            exes[v] = os.path.join(tmp, v)
            run.cc(cfile, exes[v], "-O1", extra)

        for threads in [1, 8, 0]:
            results = {}
            for name, v, env in cols:
                seen = {}
                for _ in range(runs):
                    r = subprocess.run([exes[v], str(threads)], capture_output=True, text=True, check=True, env=env)
                    for line in r.stdout.splitlines():
                        key, a, b = line.split()
                        seen.setdefault(key, []).append((int(a), int(b)))
                results[name] = {k: (statistics.median(x for x, _ in vs), statistics.median(y for _, y in vs)) for k, vs in seen.items()}
            names = [n for n, _, _ in cols]
            head = "| " + " | ".join(names) + " |\n|---|" + "---|" * len(names)
            if threads == 0:
                print(f"\n### Allocating and freeing, ns per item (1 thread, 1M items, freed in random order, median of {runs})\n")
                print("| | " + head[2:] + "---|")
                for key, label in [("alloc0", "allocate, new memory"), ("free0", "free, first time"), ("alloc2", "allocate, reused memory"), ("free2", "free, again")]:
                    print(f"| {label} | " + " | ".join(f"{results[n][key][0]:.0f}" for n in names) + " |")
                continue
            title = f"{threads} thread" + ("s" if threads > 1 else "")
            print(f"\n### Resident memory, MB, above the start; {title} (median of {runs})\n")
            print("| Stage | live | " + head[2:] + "---|")
            for key, label in STAGES:
                live = results[names[0]][key][0] / 1024
                print(f"| {label} | {live:.0f} | " + " | ".join(f"{results[n][key][1] / 1024:.0f}" for n in names) + " |")
            print(f"\nTime for the six phases, ms: " + ", ".join(f"{n} {results[n]['churn_ms'][0]:.0f}" for n in names) + ".")

        # does memory level off when the same mixes come round again? 20 rounds of the six phases, and of one unchanging phase
        shown = [("filled", "cache filled")] + [(f"cycle{i}", f"round {i}") for i in (1, 2, 3, 5, 10, 15, 20)]
        for threads in [1, 8]:
            for label, extra in [("the six mixes, repeated", ["20"]), ("one mix, unchanging", ["20", "steady"])]:
                results = {}
                for name, v, env in cols:
                    out = subprocess.run([exes[v], str(threads), *extra], capture_output=True, text=True, check=True, env=env).stdout
                    results[name] = {l.split()[0]: (int(l.split()[1]), int(l.split()[2])) for l in out.splitlines()}
                names = [n for n, _, _ in cols]
                print(f"\n### Resident memory, MB; {label}; {threads} thread" + ("s" if threads > 1 else ""))
                print("\n| Stage | live | " + " | ".join(names) + " |\n|---|---|" + "---|" * len(names))
                for key, text in shown:
                    print(f"| {text} | {results[names[0]][key][0] / 1024:.0f} | " + " | ".join(f"{results[n][key][1] / 1024:.0f}" for n in names) + " |")

if __name__ == "__main__":
    main()
