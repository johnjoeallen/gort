# Full comparison: Gort, Goose, Blood, Rust, Go, C++ and Java 25

Current gortc, rerun after the last commit (typed chunk arenas, array-header pool, size-class pool for string data and array runs, `region struct`). One machine, servers and programs pinned to cores, medians. [Blood](https://github.com/anomalyco/blood) 0.0.28 (pre-alpha, clang 19, default release build: overflow checks on, CPU `x86-64-v3`) was added on 2026-12-30, and both tables were rerun then with gortc at `a85b0b2`; the other languages' binary-trees binaries are the earlier builds. The HTTP table was rerun in full on 2027-01-02 with gortc at `6812226`. The two Gort binary-trees rows were rerun on 2027-01-02 (built with `GORTC_OPT=-O2`) after `ref` objects got a 4-byte count and chunks came from contiguous blocks. Reproduce with `bench/goose/others/blood/build.sh` then `bench/goose/others/run_all.sh` (binary-trees) and `bench/run_http_mid_cmp.sh` (HTTP).

## Binary-trees, depth 17 (one core, median of 7, output identical for every variant)

Each node its own object (the like-for-like group for Gort's counted `ref`):

| Language | Time | Peak memory | Source |
|---|---|---|---|
| Java 25 objects, -Xmx256m / 512m / 1g | 80 / 90 / 90 ms | 129 / 200 / 335 MB | [BinTrees.java](../goose/others/java/BinTrees.java) (`obj`) |
| **Gort, counted `ref` per node** | **140 ms** | **11.4 MB** | [bintrees.gort](../goose/bintrees.gort) |
| Blood `Box` | 150 ms | 9.7 MB | [bintrees_box.blood](../goose/others/blood/bintrees_box.blood) |
| C++ new/delete | 230 ms | 19.5 MB | [bintrees.cpp](../goose/others/bintrees.cpp) (`VARIANT 0`), [Goose original](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/cpp/bintrees.cpp) |
| Rust `Box` | 260 ms | 17.8 MB | [bintrees_box.rs](../goose/others/bintrees_box.rs), [Goose original](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/rust/bintrees_box.rs) |
| Go pointers (GC) | 670 ms | 20.7 MB | [go_ptr/main.go](../goose/others/go_ptr/main.go) |

Whole tree released at once (arena or region):

| Language | Time | Peak memory | Source |
|---|---|---|---|
| Goose (bump pool) | 20 ms | 8.3 MB | [bintrees.goose](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/goose/bintrees.goose) |
| C++ vector arena | 40 ms | 11.0 MB | [bintrees.cpp](../goose/others/bintrees.cpp) (`VARIANT 1`) |
| Rust Vec arena | 40 ms | 8.1 MB | [bintrees_arena.rs](../goose/others/bintrees_arena.rs), [Goose original](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/rust/bintrees_arena.rs) |
| **Gort, `region struct`** | **50 ms** | **9.4 MB** | [bintrees_region.gort](../goose/bintrees_region.gort) |
| Blood `Vec` arena | 50 ms | 7.6 MB | [bintrees_arena.blood](../goose/others/blood/bintrees_arena.blood) |
| Go slice arena | 60 ms | 17.6 MB | [go_arena/main.go](../goose/others/go_arena/main.go) |
| Java int arrays, -Xmx256m | 90 ms | 62 MB | [BinTrees.java](../goose/others/java/BinTrees.java) (`arena`) |

A region struct is the closest Gort comes to the arena rows while keeping counted handles and safe sharing out of the region: it is 2.8x faster than its own counted `ref`, within 10 ms of the C++ and Rust vector arenas, and 2.5x behind Goose.
`time` reports 10 ms steps and includes process and JVM start-up, so differences of 10 ms are noise.

Blood's `Box` version is within 10 ms of Gort's counted `ref` and uses the least memory of the one-object-per-node programs: a `Box` has one owner and no count, and a node costs about 16 bytes, the size of its two pointers. Gort's node is the same 16 bytes and a 4-byte count. It was 19.4 MB when every object had a 16-byte count entry (8 MB of the peak's 524,287 nodes) and chunks came from `aligned_alloc`, whose bookkeeping cost up to two extra pages per 64 KB chunk (1.8 MB). The smaller count costs about 3% in time on this program (143 to 147 ms, median of 25), from the check that keeps a full count from wrapping.

## fib(42), naive recursion (one core, median of 5, in-process time)

| Goose | Gort | Blood |
|---|---|---|
| 1 ms | 212 ms | 711 ms |

Blood checks arithmetic for overflow by default; with `@overflow(wrap)` on `fib` it takes about 456 ms (three runs). I did not look into the rest of the gap. Goose's 1 ms is an inlining effect, explained in [`goose.md`](goose.md). Source: [fib.blood](../goose/others/blood/fib.blood).


## HTTP server, `gort/http-mid` against Go, Rust, Blood and Java 25 (four workers, median of 5)

| route | Gort | Go | Rust | Blood | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|---|
| GET /health | 841804 (839571-843902) | 515246 -39% (513579-517488) | 772261 -8% (770478-778455) | 909993 +8% (906464-913401) | 474228 -44% (461943-475865) | 475358 -44% (470203-476592) | 474807 -44% (463864-475633) |
| GET /kv/a | 782942 (781289-785665) | 511072 -35% (510650-511931) | 754295 -4% (750039-766065) | 887268 +13% (884744-888574) | 474159 -39% (469232-478496) | 470836 -40% (467977-474661) | 472905 -40% (468408-474712) |
| GET / | 866293 (859201-869559) | 521197 -40% (520780-521767) | 770357 -11% (768049-771860) | 919467 +6% (918104-922837) | 480147 -45% (472855-488122) | 479918 -45% (471768-485056) | 478386 -45% (475911-481668) |
| p50 / p99 latency, GET /health (us) | 75 / 113 | 92 +23% / 522 +362% | 81 +8% / 140 +24% | 69 -8% / 158 +40% | 130 +73% / 197 +74% | 130 +73% / 194 +72% | 131 +75% / 191 +69% |
| p50 / p99 latency, GET /kv/a (us) | 81 / 105 | 93 +15% / 524 +399% | 83 +2% / 143 +36% | 68 -16% / 166 +58% | 130 +60% / 193 +84% | 131 +62% / 195 +86% | 131 +62% / 192 +83% |
| p50 / p99 latency, GET / (us) | 71 / 94 | 91 +28% / 515 +448% | 81 +14% / 140 +49% | 69 -3% / 156 +66% | 128 +80% / 195 +107% | 129 +82% / 191 +103% | 129 +82% / 151 +61% |
| peak resident memory (MB, median) | 2 | 17 +582% | 5 +89% | 3 +12% | 256 +10209% | 409 +16369% | 718 +28820% |

Percentages are the difference from Gort: more is better for requests, less for latency and memory. The memory row is rounded to whole MB: Gort's median is 2.5 MB and Blood's 2.8.

All three routes are HTTP/1.1 keep-alive, 64 connections, from the same four-thread client. Earlier versions of this table used `ab -k` for `/health` and `/kv/a`, which speaks HTTP/1.0 and topped out near 250,000 requests per second on one thread.

Sources: Gort [`gort/http-mid`](../../gort/http-mid/) (built by gortc), Go [`main.go`](../httpmid/go/main.go), Rust (hyper + Tokio) [`main.rs`](../httpmid/rust/src/main.rs), Blood [`httpmid/blood`](../httpmid/blood/), Java 25 [`HttpMid.java`](../httpmid/java/HttpMid.java); load generator [`loadgen.c`](../http/loadgen.c); driver [`run_http_mid_cmp.sh`](../run_http_mid_cmp.sh). Full output: [`http_mid_cmp_blood.md`](http_mid_cmp_blood.md).

**The Blood server is a port of all of `http-mid`**, not only the benchmarked routes: the same parser, route table, handlers, request and write counters, uploads, ranges, streams, pipelining (`--sequential` too) and `--workers` with one pinned thread each. It passes `gort/http-mid/test.sh` as Gort does (139 checks, 122 with `--sequential`): `HTTPMID_BIN=<the Blood program> gort/http-mid/test.sh`. System calls are in a small C file ([`io.c`](../httpmid/blood/io.c)), as Gort's are in its runtime. It differs in two ways:

- Blood has no green threads, so a connection is a state machine on its worker's poll loop, where Gort gives it a vthread and may spawn one for a pipelined request. The load generator here sends one request at a time per connection, so nothing is spawned in Gort either.
- Blood's standard library has no read-write lock, so the shared maps and counters are behind mutexes.

Both servers take a lock and count every request, including `GET /`. The Go, Rust and Java servers do not count requests. An earlier Blood server on the `pkg/http` library, with only `/`, `/health` and `/kv` and no counter, reached 1.01 million requests per second on `GET /`.

## Other sources

- Hand-written C prototypes of the arena layouts that preceded the compiler work: [`bintrees_arena.c`](../goose/bintrees_arena.c) (handle = count entry, separate arrays) and [`bintrees_region.c`](../goose/bintrees_region.c) (the region layout: 50 ms in gortc against 40 ms for this prototype with borrowed reads uncounted).
- Binary-trees driver: [`others/run_all.sh`](../goose/others/run_all.sh). Goose itself: [aardappel/goose](https://github.com/aardappel/goose) at commit `6259e6b`.
- Design of the region struct: D20 in [`open-decisions.md`](../../docs/architecture/open-decisions.md).

## Caveats

- Go, Rust and Java implement only the benchmarked HTTP routes, which favours them against `http-mid`'s full feature set. Blood implements the full set.
- The C++, Rust and Goose binary-trees are Goose's own sources (depth set to 17); the Go, Java and Blood ones are new. The Gort arena and region rows free a whole tree by contract: nothing outside may point into it and its type has no destructor.
- Java's young generation is a bump allocator, which is why its object version beats malloc-per-node code, at 130-335 MB.
