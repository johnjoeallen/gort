# Gort's allocator against malloc/free from glibc, jemalloc and mimalloc

Produced by `python3 bench/alloc/run.py 7` on one AMD Ryzen 9 9950X3D with glibc 2.41, jemalloc 5.3.0 and mimalloc 3.0.1 (Debian packages),
all at their default settings. The single-threaded rows are pinned to one core; the threaded and random-size rows are a C harness (`harness.c`)
that calls the runtime's allocator, not a Gort program. Peak memory is `VmHWM`, so it includes what each library sets aside at start.

### Time, ms (`cc -O1`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 197 | 234 | 239 | 256 |
| request, one block | 197 | 235 | 242 | 258 |
| temporaries, in order | 87 | 100 | 97 | 117 |
| temporaries, out of order | 87 | 100 | 98 | 118 |
| objects only | 6 | 13 | 8 | 18 |
| replace one value | 88 | 101 | 98 | 106 |
| keep output, temporaries | 39 | 48 | 49 | 55 |
| grow one array | 30 | 37 | 36 | 35 |
| build a list, drop it | 34 | 42 | 42 | 38 |
| hold a list to block end | 34 | 42 | 43 | 38 |
| two phases | 22 | 25 | 20 | 18 |
| recursion | 31 | 37 | 36 | 34 |
| each thread its own, 1 thread | 6 | 21 | 31 | 22 |
| each thread its own, 8 threads | 7 | 22 | 33 | 24 |
| one thread makes, another drops | 20 | 268 | 141 | 128 |
| random churn, sizes to 256 B | 56 | 98 | 58 | 104 |
| random churn, sizes to 16 KB | 2279 | 2840 | 2285 | 2247 |

### Peak resident memory, MB (`cc -O1`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 1.7 | 1.6 | 8.1 | 2.0 |
| request, one block | 1.6 | 1.6 | 8.1 | 2.0 |
| temporaries, in order | 1.6 | 1.6 | 8.1 | 2.0 |
| temporaries, out of order | 1.7 | 1.6 | 8.1 | 2.0 |
| objects only | 1.6 | 1.6 | 8.1 | 2.0 |
| replace one value | 1.7 | 1.6 | 8.1 | 2.0 |
| keep output, temporaries | 25.6 | 25.4 | 46.8 | 38.5 |
| grow one array | 49.4 | 49.2 | 72.8 | 71.9 |
| build a list, drop it | 4.1 | 3.8 | 8.3 | 5.1 |
| hold a list to block end | 4.2 | 3.7 | 8.4 | 4.8 |
| two phases | 51.2 | 35.2 | 46.1 | 33.5 |
| recursion | 1.6 | 1.6 | 8.1 | 2.0 |
| each thread its own, 1 thread | 2.0 | 1.8 | 8.2 | 2.3 |
| each thread its own, 8 threads | 2.8 | 1.9 | 40.3 | 4.0 |
| one thread makes, another drops | 2.2 | 1.9 | 12.2 | 2.3 |
| random churn, sizes to 256 B | 19.7 | 16.5 | 21.8 | 18.3 |
| random churn, sizes to 16 KB | 1058.0 | 798.2 | 1020.5 | 949.4 |

### Time, ms (`cc -O2`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 204 | 224 | 226 | 242 |
| request, one block | 202 | 224 | 229 | 240 |
| temporaries, in order | 89 | 99 | 96 | 116 |
| temporaries, out of order | 89 | 99 | 96 | 117 |
| objects only | 2 | 10 | 8 | 18 |
| replace one value | 89 | 99 | 96 | 104 |
| keep output, temporaries | 40 | 46 | 45 | 52 |
| grow one array | 34 | 34 | 34 | 40 |
| build a list, drop it | 34 | 42 | 41 | 36 |
| hold a list to block end | 33 | 41 | 41 | 36 |
| two phases | 21 | 25 | 20 | 17 |
| recursion | 31 | 35 | 34 | 33 |
| each thread its own, 1 thread | 6 | 21 | 28 | 22 |
| each thread its own, 8 threads | 6 | 22 | 20 | 23 |
| one thread makes, another drops | 33 | 269 | 138 | 134 |
| random churn, sizes to 256 B | 60 | 94 | 55 | 101 |
| random churn, sizes to 16 KB | 2250 | 2824 | 2285 | 2247 |

### Peak resident memory, MB (`cc -O2`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 1.6 | 1.6 | 8.1 | 2.1 |
| request, one block | 1.7 | 1.6 | 8.1 | 3.9 |
| temporaries, in order | 1.7 | 1.6 | 8.1 | 2.0 |
| temporaries, out of order | 1.6 | 1.6 | 8.1 | 2.0 |
| objects only | 1.6 | 1.6 | 8.1 | 2.0 |
| replace one value | 1.6 | 1.6 | 8.1 | 2.0 |
| keep output, temporaries | 25.6 | 25.4 | 47.0 | 38.4 |
| grow one array | 49.3 | 49.1 | 72.8 | 72.4 |
| build a list, drop it | 4.1 | 3.8 | 8.4 | 5.0 |
| hold a list to block end | 4.1 | 3.7 | 8.4 | 5.3 |
| two phases | 51.2 | 35.2 | 46.1 | 33.6 |
| recursion | 1.6 | 1.6 | 8.1 | 2.0 |
| each thread its own, 1 thread | 1.9 | 1.8 | 8.2 | 2.2 |
| each thread its own, 8 threads | 2.8 | 1.9 | 40.2 | 2.3 |
| one thread makes, another drops | 2.2 | 1.9 | 12.3 | 2.3 |
| random churn, sizes to 256 B | 19.7 | 16.5 | 21.8 | 19.2 |
| random churn, sizes to 16 KB | 1058.0 | 798.2 | 1022.8 | 949.1 |
