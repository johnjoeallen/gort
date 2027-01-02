# Full comparison: Gort, Goose, Blood, Rust, Go, C++ and Java 25

Current gortc, rerun after the last commit (typed chunk arenas, array-header pool, size-class pool for string data and array runs, `region struct`). One machine, servers and programs pinned to cores, medians. [Blood](https://github.com/anomalyco/blood) 0.0.28 (pre-alpha, clang 19, default release build: overflow checks on, CPU `x86-64-v3`) was added on 2026-12-30, and both tables were rerun then with gortc at `a85b0b2`; the other languages' binary-trees binaries are the earlier builds. The HTTP table was rerun on 2027-01-01 with the full Blood port. The two Gort binary-trees rows were rerun on 2027-01-02 (built with `GORTC_OPT=-O2`) after `ref` objects got a 4-byte count and chunks came from contiguous blocks; the HTTP table was not rerun, since three alternating runs of the old and new compiler's server on `/kv/a` and `/` showed no measurable difference in throughput or memory. Reproduce with `bench/goose/others/blood/build.sh` then `bench/goose/others/run_all.sh` (binary-trees) and `bench/run_http_mid_cmp.sh` (HTTP).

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
| GET /health | 837603 (831431-844278) | 518544 -38% (517120-521876) | 784624 -6% (778359-790000) | 925361 +10% (920335-928318) | 477120 -43% (476196-482356) | 477961 -43% (473874-480587) | 471189 -44% (468263-480872) |
| GET /kv/a | 775150 (773593-778854) | 512931 -34% (510556-514195) | 774687 0% (769596-780961) | 897770 +16% (895603-903701) | 480106 -38% (473016-481131) | 476440 -39% (471243-482303) | 476413 -39% (470763-483023) |
| GET / | 859243 (854895-860239) | 523532 -39% (515799-524438) | 784611 -9% (769067-791782) | 930394 +8% (929275-933968) | 484652 -44% (483173-491763) | 486059 -43% (478458-493184) | 482737 -44% (478805-492424) |
| p50 / p99 latency, GET /health (us) | 76 / 94 | 91 +20% / 505 +437% | 79 +4% / 139 +48% | 68 -11% / 169 +80% | 128 +68% / 212 +126% | 129 +70% / 191 +103% | 130 +71% / 193 +105% |
| p50 / p99 latency, GET /kv/a (us) | 80 / 110 | 92 +15% / 517 +370% | 80 0% / 140 +27% | 64 -20% / 160 +45% | 128 +60% / 194 +76% | 129 +61% / 193 +75% | 130 +62% / 162 +47% |
| p50 / p99 latency, GET / (us) | 73 / 105 | 91 +25% / 503 +379% | 78 +7% / 139 +32% | 62 -15% / 162 +54% | 127 +74% / 192 +83% | 127 +74% / 163 +55% | 128 +75% / 154 +47% |
| peak resident memory (MB, median) | 3 | 17 +488% | 5 +62% | 3 -2% | 256 +8635% | 413 +13994% | 723 +24544% |

Percentages are the difference from Gort: more is better for requests, less for latency and memory.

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
