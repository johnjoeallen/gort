# Full comparison: Gort, Goose, Blood, Rust, Go, C++ and Java 25

Current gortc, rerun after the last commit (typed chunk arenas, array-header pool, size-class pool for string data and array runs, `region struct`). One machine, servers and programs pinned to cores, medians. [Blood](https://github.com/anomalyco/blood) 0.0.28 (pre-alpha, clang 19, default release build: overflow checks on, CPU `x86-64-v3`) was added on 2026-12-30, and both tables were rerun then with gortc at `a85b0b2`; the other languages' binary-trees binaries are the earlier builds. Reproduce with `bench/goose/others/blood/build.sh` then `bench/goose/others/run_all.sh` (binary-trees) and `bench/run_http_mid_cmp.sh` (HTTP).

## Binary-trees, depth 17 (one core, median of 7, output identical for every variant)

Each node its own object (the like-for-like group for Gort's counted `ref`):

| Language | Time | Peak memory | Source |
|---|---|---|---|
| Java 25 objects, -Xmx256m / 512m / 1g | 80 / 90 / 90 ms | 129 / 200 / 335 MB | [BinTrees.java](../goose/others/java/BinTrees.java) (`obj`) |
| **Gort, counted `ref` per node** | **140 ms** | **19.4 MB** | [bintrees.gort](../goose/bintrees.gort) |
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
| **Gort, `region struct`** | **50 ms** | **10.4 MB** | [bintrees_region.gort](../goose/bintrees_region.gort) |
| Blood `Vec` arena | 50 ms | 7.6 MB | [bintrees_arena.blood](../goose/others/blood/bintrees_arena.blood) |
| Go slice arena | 60 ms | 17.6 MB | [go_arena/main.go](../goose/others/go_arena/main.go) |
| Java int arrays, -Xmx256m | 90 ms | 62 MB | [BinTrees.java](../goose/others/java/BinTrees.java) (`arena`) |

A region struct is the closest Gort comes to the arena rows while keeping counted handles and safe sharing out of the region: it is 2.8x faster than its own counted `ref`, within 10 ms of the C++ and Rust vector arenas, and 2.5x behind Goose.
`time` reports 10 ms steps and includes process and JVM start-up, so differences of 10 ms are noise.

Blood's `Box` version is within 10 ms of Gort's counted `ref` and uses half the memory of the other one-object-per-node programs (I have not looked into why).

## fib(42), naive recursion (one core, median of 5, in-process time)

| Goose | Gort | Blood |
|---|---|---|
| 1 ms | 212 ms | 711 ms |

Blood checks arithmetic for overflow by default; with `@overflow(wrap)` on `fib` it takes about 456 ms (three runs). I did not look into the rest of the gap. Goose's 1 ms is an inlining effect, explained in [`goose.md`](goose.md). Source: [fib.blood](../goose/others/blood/fib.blood).


## HTTP server, `gort/http-mid` against Go, Rust, Blood and Java 25 (four workers, median of 5)

| client / route | Gort | Go | Rust | Blood | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|---|
| `ab -k -c 64` /health | 246385 (235058-250385) | 250987 (249505-252793) | 243734 (241657-244271) | 49522 (49255-49865) | 219834 (215361-221415) | 220164 (216854-223724) | 220171 (216888-221862) |
| `ab -k -c 64` /kv/a | 239981 (233887-249557) | 253474 (251406-254736) | 245453 (240946-246056) | 49210 (49149-49938) | 228822 (227603-229883) | 229265 (227902-232975) | 230030 (228283-232697) |
| 4-thread loadgen, GET / | 832368 (831328-835994) | 512516 (505976-516039) | 759611 (756785-761144) | 1014569 (1012067-1015082) | 474900 (470726-479641) | 475186 (470907-479841) | 472442 (462480-475002) |
| p50 / p99 latency, loadgen (us) | 76 / 103 | 93 / 521 | 82 / 142 | 58 / 140 | 129 / 196 | 130 / 194 | 131 / 194 |
| peak resident memory (MB, median) | 3 | 17 | 5 | 3 | 261 | 413 | 727 |

Sources: Gort [`gort/http-mid`](../../gort/http-mid/) (built by gortc), Go [`main.go`](../httpmid/go/main.go), Rust (hyper + Tokio) [`main.rs`](../httpmid/rust/src/main.rs), Blood (`pkg/http`) [`main.blood`](../httpmid/blood/main.blood), Java 25 [`HttpMid.java`](../httpmid/java/HttpMid.java); load generator [`loadgen.c`](../http/loadgen.c); driver [`run_http_mid_cmp.sh`](../run_http_mid_cmp.sh). Full output: [`http_mid_cmp_blood.md`](http_mid_cmp_blood.md).

**Blood's `ab` rows are not comparable.** `ab -k` speaks HTTP/1.0, and Blood's server does not keep an HTTP/1.0 connection open when asked, so those rows time a new connection for every request. The loadgen row uses keep-alive on every server. For the other servers the `ab` rows are a single-threaded client ceiling and do not separate them.

The Blood server uses the package's low-level `Handler` with one reactor per worker, and a mutex around the map because Blood's standard library has no read-write lock (`GET /` takes no lock). It listens on `127.0.0.1` only.

## Other sources

- Hand-written C prototypes of the arena layouts that preceded the compiler work: [`bintrees_arena.c`](../goose/bintrees_arena.c) (handle = count entry, separate arrays) and [`bintrees_region.c`](../goose/bintrees_region.c) (the region layout: 50 ms in gortc against 40 ms for this prototype with borrowed reads uncounted).
- Binary-trees driver: [`others/run_all.sh`](../goose/others/run_all.sh). Goose itself: [aardappel/goose](https://github.com/aardappel/goose) at commit `6259e6b`.
- Design of the region struct: D20 in [`open-decisions.md`](../../docs/architecture/open-decisions.md).

## Caveats

- Go, Rust, Blood and Java implement only the benchmarked HTTP routes, which favours them against `http-mid`'s full feature set.
- The C++, Rust and Goose binary-trees are Goose's own sources (depth set to 17); the Go, Java and Blood ones are new. The Gort arena and region rows free a whole tree by contract: nothing outside may point into it and its type has no destructor.
- Java's young generation is a bump allocator, which is why its object version beats malloc-per-node code, at 130-335 MB.
