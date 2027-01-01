# A server-like mix of sizes: memory held, and the cost of allocating and freeing

Produced by `python3 bench/alloc/mixed.py 3` on one AMD Ryzen 9 9950X3D (32 threads), `cc -O1`, glibc 2.41, jemalloc 5.3.0, mimalloc 3.0.1, all at
default settings. The workload is `mixed.c`: C calling Gort's allocator, not a Gort program. "live" is the bytes asked for, including each
object's 16-byte count entry and each String and array header; the other columns are resident memory above what the process held at the start.

### Resident memory, MB, above the start; 1 thread (median of 3)

| Stage | live | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|---|
| cache filled | 76 | 93 | 81 | 87 | 93 |
| after phase 1 | 75 | 96 | 84 | 93 | 101 |
| after phase 2 | 193 | 265 | 205 | 227 | 257 |
| after phase 3 | 88 | 281 | 205 | 227 | 257 |
| after phase 4 | 151 | 315 | 205 | 239 | 263 |
| after phase 5 | 101 | 364 | 202 | 239 | 263 |
| after phase 6 | 184 | 395 | 210 | 307 | 347 |
| 90% evicted | 19 | 395 | 210 | 307 | 347 |
| 11 s later | 19 | 395 | 210 | 254 | 347 |
| filled again | 209 | 416 | 216 | 307 | 355 |

Time for the six phases, ms: Gort 868, glibc 1423, jemalloc 806, mimalloc 1000.

### Resident memory, MB, above the start; 8 threads (median of 3)

| Stage | live | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|---|
| cache filled | 75 | 95 | 81 | 107 | 127 |
| after phase 1 | 74 | 106 | 90 | 121 | 154 |
| after phase 2 | 192 | 277 | 217 | 260 | 324 |
| after phase 3 | 88 | 292 | 214 | 260 | 326 |
| after phase 4 | 148 | 329 | 214 | 273 | 381 |
| after phase 5 | 100 | 377 | 212 | 273 | 417 |
| after phase 6 | 182 | 413 | 223 | 338 | 511 |
| 90% evicted | 19 | 412 | 221 | 338 | 511 |
| 11 s later | 19 | 412 | 221 | 300 | 469 |
| filled again | 208 | 429 | 225 | 329 | 542 |

Time for the six phases, ms: Gort 234, glibc 435, jemalloc 265, mimalloc 331.

### Allocating and freeing, ns per item (1 thread, 1M items, freed in random order, median of 3)

| | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| allocate, new memory | 71 | 65 | 34 | 30 |
| free, first time | 27 | 141 | 35 | 30 |
| allocate, reused memory | 60 | 26 | 31 | 26 |
| free, again | 25 | 132 | 36 | 29 |

## Does it level off? The same mixes, 20 times over (one run each)

"One mix" is the second of the six, repeated. After the first round each phase is as long as above.

### Six mixes repeated, then one mix unchanging; 1 thread, MB

| Stage | Gort | glibc | jemalloc | mimalloc | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|---|---|---|---|
| | *six mixes* | | | | *one mix* | | | |
| round 1 | 395 | 210 | 307 | 348 | 300 | 236 | 267 | 297 |
| round 5 | 404 | 217 | 340 | 371 | 301 | 250 | 271 | 292 |
| round 20 | 406 | 225 | 321 | 369 | 303 | 259 | 259 | 293 |

Bytes in use: about 182 MB (six mixes) and 210 MB (one mix).

### The same, 8 threads, MB

| Stage | Gort | glibc | jemalloc | mimalloc | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|---|---|---|---|
| | *six mixes* | | | | *one mix* | | | |
| round 1 | 385 | 222 | 334 | 533 | 335 | 301 | 332 | 665 |
| round 5 | 434 | 241 | 404 | 735 | 345 | 329 | 358 | 961 |
| round 20 | 446 | 275 | 428 | 706 | 356 | 399 | 378 | 1325 |
