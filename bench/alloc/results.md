# Gort's allocator against malloc/free from glibc, jemalloc and mimalloc

Produced by `python3 bench/alloc/run.py 7` on one AMD Ryzen 9 9950X3D with glibc 2.41, jemalloc 5.3.0 and mimalloc 3.0.1 (Debian packages),
all at their default settings. The single-threaded rows are pinned to one core; the threaded and random-size rows are a C harness (`harness.c`)
that calls the runtime's allocator, not a Gort program. Peak memory is `VmHWM`, so it includes what each library sets aside at start.
Run on 2027-01-02. "One thread makes, another drops" is not pinned and depends on where the two threads land: Gort takes 17 ms on two cores of one
chiplet and about 125 ms across chiplets, so its row is not a ranking.

### Time, ms (`cc -O1`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 138 | 164 | 166 | 181 |
| request, one block | 139 | 165 | 167 | 181 |
| temporaries, in order | 55 | 66 | 61 | 83 |
| temporaries, out of order | 55 | 66 | 61 | 82 |
| objects only | 8 | 10 | 8 | 18 |
| replace one value | 57 | 66 | 61 | 68 |
| keep output, temporaries | 27 | 35 | 33 | 41 |
| grow one array | 18 | 15 | 13 | 13 |
| build a list, drop it | 21 | 30 | 28 | 24 |
| hold a list to block end | 21 | 29 | 28 | 24 |
| two phases | 15 | 20 | 14 | 12 |
| recursion | 17 | 21 | 20 | 18 |
| each thread its own, 1 thread | 6 | 21 | 29 | 23 |
| each thread its own, 8 threads | 7 | 22 | 32 | 24 |
| one thread makes, another drops | 36 | 263 | 142 | 139 |
| random churn, sizes to 256 B | 55 | 96 | 58 | 103 |
| random churn, sizes to 16 KB | 2051 | 2519 | 2090 | 2092 |

### Peak resident memory, MB (`cc -O1`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 7.9 | 1.9 |
| request, one block | 1.5 | 1.5 | 7.9 | 1.9 |
| temporaries, in order | 1.5 | 1.5 | 7.9 | 1.8 |
| temporaries, out of order | 1.5 | 1.5 | 7.9 | 1.9 |
| objects only | 1.5 | 1.5 | 7.9 | 1.8 |
| replace one value | 1.5 | 1.4 | 7.9 | 1.8 |
| keep output, temporaries | 25.3 | 25.2 | 46.8 | 37.9 |
| grow one array | 49.4 | 49.3 | 72.8 | 71.7 |
| build a list, drop it | 3.4 | 3.6 | 8.2 | 4.5 |
| hold a list to block end | 3.3 | 3.5 | 8.2 | 5.3 |
| two phases | 45.0 | 35.0 | 45.9 | 33.5 |
| recursion | 1.5 | 1.4 | 8.0 | 1.9 |
| each thread its own, 1 thread | 1.9 | 1.8 | 8.1 | 2.2 |
| each thread its own, 8 threads | 2.7 | 1.9 | 40.2 | 4.2 |
| one thread makes, another drops | 2.2 | 1.9 | 12.2 | 2.2 |
| random churn, sizes to 256 B | 19.7 | 16.5 | 21.7 | 19.4 |
| random churn, sizes to 16 KB | 1058.0 | 798.2 | 1022.3 | 949.5 |

### Time, ms (`cc -O2`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 145 | 161 | 159 | 173 |
| request, one block | 141 | 161 | 158 | 173 |
| temporaries, in order | 57 | 65 | 61 | 82 |
| temporaries, out of order | 56 | 65 | 59 | 82 |
| objects only | 4 | 10 | 8 | 18 |
| replace one value | 56 | 65 | 60 | 68 |
| keep output, temporaries | 28 | 34 | 32 | 41 |
| grow one array | 18 | 11 | 10 | 10 |
| build a list, drop it | 21 | 26 | 27 | 23 |
| hold a list to block end | 21 | 27 | 27 | 23 |
| two phases | 16 | 20 | 14 | 12 |
| recursion | 17 | 21 | 20 | 18 |
| each thread its own, 1 thread | 6 | 21 | 30 | 22 |
| each thread its own, 8 threads | 7 | 21 | 23 | 23 |
| one thread makes, another drops | 31 | 291 | 150 | 134 |
| random churn, sizes to 256 B | 59 | 93 | 55 | 101 |
| random churn, sizes to 16 KB | 2052 | 2508 | 2087 | 2089 |

### Peak resident memory, MB (`cc -O2`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 7.9 | 1.9 |
| request, one block | 1.5 | 1.5 | 7.9 | 1.9 |
| temporaries, in order | 1.5 | 1.5 | 7.9 | 1.8 |
| temporaries, out of order | 1.5 | 1.4 | 7.9 | 1.8 |
| objects only | 1.5 | 1.4 | 7.9 | 1.8 |
| replace one value | 1.5 | 1.4 | 7.9 | 1.8 |
| keep output, temporaries | 25.4 | 25.2 | 46.8 | 38.2 |
| grow one array | 49.3 | 49.3 | 72.7 | 70.9 |
| build a list, drop it | 3.3 | 3.6 | 8.2 | 4.7 |
| hold a list to block end | 3.4 | 3.6 | 8.2 | 4.9 |
| two phases | 45.0 | 35.0 | 45.9 | 33.8 |
| recursion | 1.5 | 1.5 | 7.9 | 1.9 |
| each thread its own, 1 thread | 1.9 | 1.8 | 8.2 | 2.2 |
| each thread its own, 8 threads | 2.7 | 1.9 | 40.2 | 2.3 |
| one thread makes, another drops | 2.2 | 1.9 | 12.2 | 2.3 |
| random churn, sizes to 256 B | 19.7 | 16.4 | 21.7 | 19.1 |
| random churn, sizes to 16 KB | 1058.0 | 798.2 | 1024.9 | 949.4 |
