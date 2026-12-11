# Full comparison: Gort, Goose, Rust, Go, C++ and Java 25

Current gortc, rerun after the last commit (typed chunk arenas, array-header pool, size-class pool for string data and array runs, `region struct`). One machine, servers and programs pinned to cores, medians. Reproduce with `bench/goose/others/run_all.sh` (binary-trees) and `bench/run_http_mid_cmp.sh` (HTTP).

## Binary-trees, depth 17 (one core, median of 7, output identical for every variant)

Each node its own object (the like-for-like group for Gort's counted `ref`):

| Language | Time | Peak memory |
|---|---|---|
| Java 25 objects, -Xmx256m / 512m / 1g | 80 / 100 / 90 ms | 129 / 200 / 335 MB |
| **Gort, counted `ref` per node** | **130 ms** | **19.3 MB** |
| C++ new/delete | 240 ms | 19.6 MB |
| Rust `Box` | 260 ms | 17.8 MB |
| Go pointers (GC) | 660 ms | 20.7 MB |

Whole tree released at once (arena or region):

| Language | Time | Peak memory |
|---|---|---|
| Goose (bump pool) | 20 ms | 8.1 MB |
| C++ vector arena | 40 ms | 11.0 MB |
| Rust Vec arena | 40 ms | 7.9 MB |
| **Gort, `region struct`** | **50 ms** | **10.3 MB** |
| Go slice arena | 60 ms | 17.7 MB |
| Java int arrays, -Xmx256m | 90 ms | 62 MB |

A region struct is the closest Gort comes to the arena rows while keeping counted handles and safe sharing out of the region: it is 2.6x faster than its own counted `ref`, within 10 ms of the C++ and Rust vector arenas, and 2.5x behind Goose.
`time` reports 10 ms steps and includes process and JVM start-up, so differences of 10 ms are noise.

## HTTP server, `gort/http-mid` against Go, Rust and Java 25 (four workers, 4-thread loadgen, `GET /`)

| | Gort | Rust | Go | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|
| requests/s | 897k | 818k | 538k | 500k | 497k | 494k |
| p50 / p99 latency (us) | 71 / 96 | 76 / 132 | 88 / 498 | 123 / 184 | 124 / 181 | 124 / 184 |
| peak memory (MB) | 3 | 5 | 16 | 261 | 416 | 730 |

Rerun on the final tree (`http_mid_cmp_final.md`): five interleaved runs, no run dropped. The `ab` rows are a single-threaded client ceiling near 270k and do not separate the servers (Gort 257k, Go 273k, Rust 263k, Java 235-239k on `/health`). Earlier runs are in `http_mid_cmp.md`.

## Caveats

- Go, Rust and Java implement only the benchmarked HTTP routes, which favours them against `http-mid`'s full feature set.
- The C++, Rust and Goose binary-trees are Goose's own sources (depth set to 17); the Go and Java ones are new. The Gort arena and region rows free a whole tree by contract: nothing outside may point into it and its type has no destructor.
- Java's young generation is a bump allocator, which is why its object version beats malloc-per-node code, at 130-335 MB.
