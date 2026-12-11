# Full comparison: Gort, Goose, Rust, Go, C++ and Java 25

Current gortc, rerun after the last commit (typed chunk arenas, array-header pool, size-class pool for string data and array runs, `region struct`). One machine, servers and programs pinned to cores, medians. Reproduce with `bench/goose/others/run_all.sh` (binary-trees) and `bench/run_http_mid_cmp.sh` (HTTP).

## Binary-trees, depth 17 (one core, median of 7, output identical for every variant)

Each node its own object (the like-for-like group for Gort's counted `ref`):

| Language | Time | Peak memory | Source |
|---|---|---|---|
| Java 25 objects, -Xmx256m / 512m / 1g | 80 / 100 / 90 ms | 129 / 200 / 335 MB | [BinTrees.java](../goose/others/java/BinTrees.java) (`obj`) |
| **Gort, counted `ref` per node** | **130 ms** | **19.3 MB** | [bintrees.gort](../goose/bintrees.gort) |
| C++ new/delete | 240 ms | 19.6 MB | [bintrees.cpp](../goose/others/bintrees.cpp) (`VARIANT 0`), [Goose original](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/cpp/bintrees.cpp) |
| Rust `Box` | 260 ms | 17.8 MB | [bintrees_box.rs](../goose/others/bintrees_box.rs), [Goose original](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/rust/bintrees_box.rs) |
| Go pointers (GC) | 660 ms | 20.7 MB | [go_ptr/main.go](../goose/others/go_ptr/main.go) |

Whole tree released at once (arena or region):

| Language | Time | Peak memory | Source |
|---|---|---|---|
| Goose (bump pool) | 20 ms | 8.1 MB | [bintrees.goose](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/goose/bintrees.goose) |
| C++ vector arena | 40 ms | 11.0 MB | [bintrees.cpp](../goose/others/bintrees.cpp) (`VARIANT 1`) |
| Rust Vec arena | 40 ms | 7.9 MB | [bintrees_arena.rs](../goose/others/bintrees_arena.rs), [Goose original](https://github.com/aardappel/goose/blob/6259e6baa51f3f733e1f8fdcba9dd123259e9aea/bench/rust/bintrees_arena.rs) |
| **Gort, `region struct`** | **50 ms** | **10.3 MB** | [bintrees_region.gort](../goose/bintrees_region.gort) |
| Go slice arena | 60 ms | 17.7 MB | [go_arena/main.go](../goose/others/go_arena/main.go) |
| Java int arrays, -Xmx256m | 90 ms | 62 MB | [BinTrees.java](../goose/others/java/BinTrees.java) (`arena`) |

A region struct is the closest Gort comes to the arena rows while keeping counted handles and safe sharing out of the region: it is 2.6x faster than its own counted `ref`, within 10 ms of the C++ and Rust vector arenas, and 2.5x behind Goose.
`time` reports 10 ms steps and includes process and JVM start-up, so differences of 10 ms are noise.

## HTTP server, `gort/http-mid` against Go, Rust and Java 25 (four workers, 4-thread loadgen, `GET /`)

| | Gort | Rust | Go | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|
| requests/s | 897k | 818k | 538k | 500k | 497k | 494k |
| p50 / p99 latency (us) | 71 / 96 | 76 / 132 | 88 / 498 | 123 / 184 | 124 / 181 | 124 / 184 |
| peak memory (MB) | 3 | 5 | 16 | 261 | 416 | 730 |

Sources: Gort [`gort/http-mid`](../../gort/http-mid/) (built by gortc), Go [`main.go`](../httpmid/go/main.go), Rust (hyper + Tokio) [`main.rs`](../httpmid/rust/src/main.rs), Java 25 [`HttpMid.java`](../httpmid/java/HttpMid.java); load generator [`loadgen.c`](../http/loadgen.c); driver [`run_http_mid_cmp.sh`](../run_http_mid_cmp.sh).

Rerun on the final tree (`http_mid_cmp_final.md`): five interleaved runs, no run dropped. The `ab` rows are a single-threaded client ceiling near 270k and do not separate the servers (Gort 257k, Go 273k, Rust 263k, Java 235-239k on `/health`). Earlier runs are in `http_mid_cmp.md`.

## Other sources

- Hand-written C prototypes of the arena layouts that preceded the compiler work: [`bintrees_arena.c`](../goose/bintrees_arena.c) (handle = count entry, separate arrays) and [`bintrees_region.c`](../goose/bintrees_region.c) (the region layout: 50 ms in gortc against 40 ms for this prototype with borrowed reads uncounted).
- Binary-trees driver: [`others/run_all.sh`](../goose/others/run_all.sh). Goose itself: [aardappel/goose](https://github.com/aardappel/goose) at commit `6259e6b`.
- Design of the region struct: D20 in [`open-decisions.md`](../../docs/architecture/open-decisions.md).

## Caveats

- Go, Rust and Java implement only the benchmarked HTTP routes, which favours them against `http-mid`'s full feature set.
- The C++, Rust and Goose binary-trees are Goose's own sources (depth set to 17); the Go and Java ones are new. The Gort arena and region rows free a whole tree by contract: nothing outside may point into it and its type has no destructor.
- Java's young generation is a bump allocator, which is why its object version beats malloc-per-node code, at 130-335 MB.
