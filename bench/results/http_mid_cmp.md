# gort/http-mid against Go, Rust and Java 25 (three heap limits)

## Latest figures (2027-01-02, with Blood)

Median requests per second (min-max) over HTTP/1.1 keep-alive, 64 connections, all three routes driven by the repo's four-thread load generator; servers on cores 0-3, four workers, median of 5.
Reproduce with `bench/run_http_mid_cmp.sh [reps] [tag]`. Method, sources and caveats: [`full_comparison.md`](full_comparison.md); output: [`http_mid_cmp_blood.md`](http_mid_cmp_blood.md).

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

## Earlier runs (history, superseded by the table above)

These compare versions of gortc with each other. `/health` and `/kv/a` were driven by `ab -k` (HTTP/1.0, one thread), and there was no Blood server, so they do not compare with the latest figures.

Same routes in every server (`/`, `/health`, `/kv/:key` GET/PUT/DELETE), same clients, servers on cores 0-3 with four workers, clients on cores 8-15, five interleaved runs, 3 s warm-up, medians.
Java 25.0.4 is the JDK's `com.sun.net.httpserver` with a virtual thread per request, `-XX:ActiveProcessorCount=4` and `-Xmx256m`, `-Xmx512m` or `-Xmx1g`. Go is `net/http` with `GOMAXPROCS=4`.
Rust is hyper + Tokio (four worker threads, one shared listener). Gort is `gort/http-mid` built by gortc `-O2`. Three runs of the same script on three versions of gortc, newest first (raw data in the `.txt` files):
`pool` = `views` plus a thread-local size-class pool (32 B to 16 KB) for string data and array runs (malloc calls per request 37 -> 2, throughput within noise: 882k -> 898k); `views` = typed chunk arenas, array headers (and slice headers) pooled, per-thread live counters, thread-local exception slot; `after` = typed chunk arenas and the thread-local exception slot only; `before` = gortc without any of that.

## gortc with pooling (`pool`: array headers pooled, and string data and array runs from a size-class pool)

Median requests per second (min-max); servers on cores 0-3, four workers.

| client / route | Gort | Go | Rust | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|
| `ab -k -c 64` /health | 257700 (255163-259355) | 270847 (269876-274169) | 263897 (262457-265602) | 235204 (233409-237486) | 234679 (234037-237902) | 236829 (231399-240934) |
| `ab -k -c 64` /kv/a | 259433 (255932-262273) | 273103 (268746-276111) | 263867 (261766-264863) | 250846 (249801-253078) | 249234 (246381-252053) | 250475 (243251-250824) |
| 4-thread loadgen, GET / | 897571 (896179-898033) | 537862 (536381-540431) | 813450 (805086-816557) | 500946 (492875-504928) | 498477 (497338-499250) | 497189 (496147-500203) |
| p50 / p99 latency, loadgen (us) | 74 / 92 | 88 / 496 | 77 / 132 | 123 / 191 | 124 / 183 | 124 / 183 |
| peak resident memory (MB, median) | 3 | 18 | 5 | 263 | 419 | 725 |

Runs dropped because the server was dead when the client started: 

## Array headers pooled, string and array data on malloc (`views`)

Median requests per second (min-max); servers on cores 0-3, four workers.

| client / route | Gort | Go | Rust | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|
| `ab -k -c 64` /health | 260439 (255452-266496) | 271062 (269531-272812) | 261475 (259791-262910) | 235684 (231709-236341) | 235449 (230925-238694) | 234475 (231384-235855) |
| `ab -k -c 64` /kv/a | 260369 (252405-265670) | 272544 (268459-273799) | 261460 (260739-262819) | 244762 (242738-248537) | 245619 (241751-249310) | 247301 (247097-249326) |
| 4-thread loadgen, GET / | 881711 (880648-883874) | 535799 (533046-540281) | 817417 (816086-818181) | 494191 (488740-499682) | 500834 (496341-502937) | 495530 (489223-498952) |
| p50 / p99 latency, loadgen (us) | 74 / 93 | 88 / 499 | 76 / 131 | 124 / 183 | 124 / 161 | 124 / 182 |
| peak resident memory (MB, median) | 3 | 17 | 5 | 264 | 415 | 726 |

Runs dropped because the server was dead when the client started: 

## Typed arenas only (`after`)

Median requests per second (min-max); servers on cores 0-3, four workers.

| client / route | Gort | Go | Rust | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|
| `ab -k -c 64` /health | 262738 (256572-264888) | 266096 (264954-271578) | 259063 (256656-262096) | 231785 (229440-237934) | 230145 (228708-238101) | 236022 (232082-236888) |
| `ab -k -c 64` /kv/a | 269740 (258114-272470) | 268564 (266610-271840) | 260127 (258397-263341) | 246008 (241914-249451) | 246376 (240069-248920) | 244539 (239517-250640) |
| 4-thread loadgen, GET / | 596481 (595140-599674) | 533033 (522005-535998) | 804757 (803273-811362) | 488269 (485047-496738) | 496554 (486800-498851) | 493398 (483843-496182) |
| p50 / p99 latency, loadgen (us) | 106 / 142 | 89 / 504 | 77 / 136 | 124 / 196 | 125 / 187 | 125 / 184 |
| peak resident memory (MB, median) | 3 | 18 | 5 | 265 | 418 | 722 |

Runs dropped because the server was dead when the client started: 

## gortc before arenas (`before`)

Median requests per second (min-max); servers on cores 0-3, four workers.

| client / route | Gort | Go | Rust | Java 256m | Java 512m | Java 1g |
|---|---|---|---|---|---|---|
| `ab -k -c 64` /health | 254660 (252201-257119) | 271373 (270382-272763) | 260530 (259052-263482) | 235064 (227107-239378) | 232269 (231662-237161) | 237820 (234823-243438) |
| `ab -k -c 64` /kv/a | 254001 (253395-254607) | 273138 (272040-274609) | 263116 (262546-263341) | 247009 (243760-253445) | 246974 (243967-251518) | 246538 (242834-250370) |
| 4-thread loadgen, GET / | 589467 (588071-590863) | 537081 (534084-539916) | 815352 (811908-819700) | 494596 (492013-497832) | 496526 (494483-508693) | 496984 (494225-501937) |
| p50 / p99 latency, loadgen (us) | 110 / 146 | 88 / 503 | 77 / 132 | 124 / 193 | 124 / 184 | 124 / 183 |
| peak resident memory (MB, median) | 0 | 16 | 5 | 262 | 411 | 726 |

Runs dropped because the server was dead when the client started: Gort 3

## Reading (of the earlier runs)

* **Throughput.** On the multi-threaded client (`GET /`): Gort 882k, Rust 817k, Go 536k, Java 494-501k requests/s. Gort is 8% ahead of hyper+Tokio, 65% ahead of Go and 76-78% ahead of Java at every heap size.
  `ab` is one thread and caps near 270k, so its rows say only that nothing is slower than the client. Gort went 589k (before) -> 596k (arenas) -> 882k (array headers pooled).
* **Latency.** p99 on the loadgen: Gort 93 us, Rust 131, Java 161-183, Go 499. p50: Gort 74, Rust 76, Go 88, Java 124.
* **Memory (peak resident, median).** Gort 3 MB, Rust 5 MB, Go 17 MB, Java 264 MB at `-Xmx256m`, 415 MB at 512m, 726 MB at 1g. The JVM grows its heap into whatever it is allowed, so the limit moves its footprint and not its
  throughput: the three Java columns are within 2% of each other on every row, including at 256 MB.
* **Where the gain came from.** Allocations per request (malloc + calloc + realloc, counted with an `LD_PRELOAD` shim, `GET /health`, ab's three default headers): 86 (6.4 KB) before, 37 (2.9 KB) with array headers pooled.
  By call site, the 86 were: array slice headers about 50 (`parseHead` 16, route matching 18, reader and pipeline loop about 15), string concatenations in `renderHead` 13, the rest runs and small strings.
  The typed arenas alone moved the server only 1%; pooling the 88-byte array header (every `a[i..j]` allocates one) and counting live objects per thread instead of with one shared atomic moved it 48%.
  The shared atomic was a contended cache line: with 50 slices per request, every worker hit it about 100 times per request.
* **Bugs this run found.** `gort_exc`, the exception in flight, was one global shared by all worker threads; when a load run ended and several workers took an `IoError` at once they overwrote each other's slot and the server died
  with `null value used` in about half the runs (the `before` table drops those runs; 3 of 5 for Gort). Fixed by making it thread-local (0 deaths in 12 trials afterwards, none since).

## Caveats (of the earlier runs)

Go, Rust and Java implement only the benchmarked routes, not the other `http-mid` routes, bodies, uploads, streaming or JSON, so they do less work per request than `http-mid`; that favours them. Rust uses one shared listener with
work stealing, gortc one `SO_REUSEPORT` listener per worker. Four client threads may cap Rust's 817k and Gort's 882k. Peak memory is `VmHWM` of the server process after the runs of that server, so it includes the warm-up.
`http-mid`'s own functional suite (`gort/http-mid/test.sh`, 139 checks) and gortc's test suite (174 programs under ASan and UBSan) pass on this version. One machine, CPU governor `powersave`.
