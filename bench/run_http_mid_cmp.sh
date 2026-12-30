#!/bin/bash
# gort/http-mid (gortc, -O2) against the same routes in Go net/http, Rust hyper+Tokio, Blood pkg/http and Java 25 (JDK httpserver, virtual threads) at three heap limits
# (-Xmx256m, 512m, 1g), all driven by the same clients: ApacheBench (keep-alive, 64 connections) and the repo's multi-threaded loadgen (GET /).
# Servers on cores 0-3 (four workers), clients on cores 8-15. Records throughput, latency and the server's peak resident memory (VmHWM).
# Needs `blood` (and a `clang` 16+) on PATH for the Blood server.
# usage: run_http_mid_cmp.sh [reps] [tag]   writes results/http_mid_cmp_<tag>.{txt,md}   (tag defaults to "now")
D=$(cd "$(dirname "$0")" && pwd); R=${1:-5}; TAG=${2:-now}; BIN=${TMPDIR:-$HOME/tmp/claude}/http_mid_cmp; mkdir -p "$BIN"
GC="$D/../gortc/target/release/gortc"; (cd "$D/../gortc" && cargo build --release -q) || exit 1
export GORTC_OPT=-O2
"$GC" build --link "$D/../gortc/rt/posix.c" -o "$BIN/gort" $D/../gort/runtime/*.gort $D/../gort/http-mid/*.gort 2>/dev/null || exit 1
(cd "$D/httpmid/go" && go build -o "$BIN/go" .) || exit 1
(cd "$D/httpmid/java" && javac -d "$BIN/javaout" HttpMid.java) || exit 1
(cd "$D/httpmid/rust" && cargo build --release -q --offline && cp target/release/httpmid_rs "$BIN/rust") || exit 1
(cd "$D/httpmid/blood" && blood pkg fetch >/dev/null && blood build httpmid.main --release -o "$BIN/blood") || exit 1
names=(gort go rust blood java256m java512m java1g)
cmdline() { case $1 in
  gort) echo "$BIN/gort --port=$2 --workers=4";; go) echo "$BIN/go --port=$2 --workers=4";; rust) echo "$BIN/rust port=$2 workers=4";; blood) echo "$BIN/blood $2 4";;
  java256m) echo "java -XX:ActiveProcessorCount=4 -Xmx256m -cp $BIN/javaout HttpMid --port=$2";;
  java512m) echo "java -XX:ActiveProcessorCount=4 -Xmx512m -cp $BIN/javaout HttpMid --port=$2";;
  java1g)   echo "java -XX:ActiveProcessorCount=4 -Xmx1g -cp $BIN/javaout HttpMid --port=$2";; esac; }
OUT="$D/results/http_mid_cmp_$TAG.txt"; : > "$OUT"; : > "$BIN/failures.log"; PORT=18130; n=${#names[@]}
for rep in $(seq "$R"); do
  for i in $(seq 0 $((n-1))); do
    b=${names[$(( (i + rep) % n ))]}
    PORT=$((PORT+1))   # a fresh port per start
    taskset -c 0-3 $(cmdline $b $PORT) >/dev/null 2>&1 & pid=$!; sleep 1.5
    curl -s -X PUT -d value "http://127.0.0.1:$PORT/kv/a" >/dev/null      # before any load (a PUT right after a load run crashed gortc's server: see the results note)
    "$D/http/loadgen" conns=64 active=64 threads=4 cpu0=8 seconds=3 host=1 port=$PORT >/dev/null    # warm-up (the JIT for Java; the same for all)
    for path in health kv/a; do
      for try in 1 2; do
        taskset -c 8-15 timeout 60 ab -k -c 64 -n 300000 -q "http://127.0.0.1:$PORT/$path" > "$BIN/ab.out" 2>&1
        r=$(awk '/Requests per second/ {print $4}' "$BIN/ab.out"); [ -n "$r" ] && break
        { echo "== $b /$path try $try (alive: $(kill -0 $pid 2>/dev/null && echo yes || echo no))"; tail -3 "$BIN/ab.out"; } >> "$BIN/failures.log"; sleep 1
      done
      echo "$b /$path ${r:-0}" >> "$OUT"
    done
    l=$("$D/http/loadgen" conns=64 active=64 threads=4 cpu0=8 seconds=4 host=1 port=$PORT | tail -1)
    echo "$b loadgen $(echo $l | grep -o 'rps=[0-9]*' | cut -d= -f2) $(echo $l | grep -o 'p50=[0-9]*' | cut -d= -f2) $(echo $l | grep -o 'p99=[0-9]*' | cut -d= -f2)" >> "$OUT"
    echo "$b rss $(awk '/VmHWM/ {print $2}' /proc/$pid/status 2>/dev/null || echo 0)" >> "$OUT"
    kill $pid 2>/dev/null; wait $pid 2>/dev/null; sleep 0.5
  done
done
python3 - "$OUT" > "$D/results/http_mid_cmp_$TAG.md" <<'PY'
import sys, statistics as st, collections
names = ["gort", "go", "rust", "blood", "java256m", "java512m", "java1g"]
lab = {"gort": "Gort", "go": "Go", "rust": "Rust", "blood": "Blood", "java256m": "Java 256m", "java512m": "Java 512m", "java1g": "Java 1g"}
d = collections.defaultdict(list); lat = collections.defaultdict(list); rss = collections.defaultdict(list); dead = collections.defaultdict(int)
for l in open(sys.argv[1]):
    f = l.split(); b, p = f[0], f[1]
    if p == "rss": rss[b].append(float(f[2])); continue
    if float(f[2]) == 0: dead[b] += 1; continue
    d[(b, p)].append(float(f[2]))
    if p == "loadgen": lat[b].append((float(f[3]), float(f[4])))
print("Median requests per second (min-max); servers on cores 0-3, four workers.\n")
print("| client / route | " + " | ".join(lab[b] for b in names) + " |\n|---|" + "---|" * len(names))
for p, t in [("/health", "`ab -k -c 64` /health"), ("/kv/a", "`ab -k -c 64` /kv/a"), ("loadgen", "4-thread loadgen, GET /")]:
    print(f"| {t} | " + " | ".join(f"{st.median(d[(b,p)]):.0f} ({min(d[(b,p)]):.0f}-{max(d[(b,p)]):.0f})" if d[(b,p)] else "-" for b in names) + " |")
print("| p50 / p99 latency, loadgen (us) | " + " | ".join(f"{st.median(x[0] for x in lat[b]):.0f} / {st.median(x[1] for x in lat[b]):.0f}" if lat[b] else "-" for b in names) + " |")
print("| peak resident memory (MB, median) | " + " | ".join(f"{st.median(rss[b])/1024:.0f}" if rss[b] else "-" for b in names) + " |")
print("\nRuns dropped because the server was dead when the client started: " + ", ".join(f"{lab[b]} {dead[b]//3}" for b in names if dead[b]))
PY
cat "$D/results/http_mid_cmp_$TAG.md"
