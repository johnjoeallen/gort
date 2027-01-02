# Gort's allocator against malloc/free from glibc, jemalloc and mimalloc

Produced by `python3 bench/alloc/run.py 7` on one AMD Ryzen 9 9950X3D with glibc 2.41, jemalloc 5.3.0 and mimalloc 3.0.1 (Debian packages),
all at their default settings. The single-threaded rows are pinned to one core; the threaded and random-size rows are a C harness (`harness.c`)
that calls the runtime's allocator, not a Gort program. Peak memory is `VmHWM`, so it includes what each library sets aside at start.
Run on 2027-01-02. "One thread makes, another drops" is not pinned and depends on where the two threads land: Gort takes 17 ms on two cores of one
chiplet and about 125 ms across chiplets, so its row is not a ranking.

### Time, ms (`cc -O1`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 141 | 166 | 167 | 181 |
| request, one block | 134 | 165 | 166 | 180 |
| temporaries, in order | 55 | 66 | 61 | 83 |
| temporaries, out of order | 55 | 66 | 61 | 82 |
| objects only | 8 | 10 | 8 | 18 |
| replace one value | 57 | 64 | 61 | 69 |
| keep output, temporaries | 27 | 34 | 33 | 41 |
| grow one array | 29 | 40 | 39 | 39 |
| build a list, drop it | 21 | 30 | 28 | 24 |
| hold a list to block end | 21 | 29 | 28 | 24 |
| two phases | 15 | 20 | 14 | 12 |
| recursion | 17 | 21 | 20 | 18 |
| each thread its own, 1 thread | 6 | 21 | 29 | 22 |
| each thread its own, 8 threads | 7 | 22 | 32 | 24 |
| one thread makes, another drops | 65 | 266 | 142 | 130 |
| random churn, sizes to 256 B | 55 | 97 | 58 | 103 |
| random churn, sizes to 16 KB | 2050 | 2522 | 2086 | 2091 |

### Peak resident memory, MB (`cc -O1`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 7.9 | 1.9 |
| request, one block | 1.5 | 1.5 | 7.9 | 3.8 |
| temporaries, in order | 1.5 | 1.5 | 7.9 | 1.9 |
| temporaries, out of order | 1.5 | 1.4 | 7.9 | 1.8 |
| objects only | 1.4 | 1.4 | 8.0 | 1.8 |
| replace one value | 1.4 | 1.4 | 7.9 | 1.8 |
| keep output, temporaries | 25.3 | 25.3 | 46.6 | 37.9 |
| grow one array | 49.2 | 49.3 | 72.8 | 70.7 |
| build a list, drop it | 3.3 | 3.6 | 8.2 | 3.7 |
| hold a list to block end | 3.4 | 3.6 | 8.2 | 5.3 |
| two phases | 44.9 | 35.0 | 46.0 | 34.3 |
| recursion | 1.5 | 1.5 | 7.9 | 1.8 |
| each thread its own, 1 thread | 1.9 | 1.8 | 8.2 | 4.2 |
| each thread its own, 8 threads | 2.8 | 1.9 | 40.2 | 2.3 |
| one thread makes, another drops | 2.2 | 1.8 | 12.2 | 2.2 |
| random churn, sizes to 256 B | 19.7 | 16.5 | 21.7 | 19.3 |
| random churn, sizes to 16 KB | 1058.0 | 798.2 | 1025.3 | 948.6 |

### Time, ms (`cc -O2`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 140 | 161 | 158 | 173 |
| request, one block | 141 | 161 | 158 | 173 |
| temporaries, in order | 57 | 65 | 61 | 83 |
| temporaries, out of order | 56 | 65 | 59 | 82 |
| objects only | 4 | 10 | 8 | 18 |
| replace one value | 56 | 65 | 60 | 68 |
| keep output, temporaries | 28 | 34 | 32 | 41 |
| grow one array | 36 | 37 | 36 | 35 |
| build a list, drop it | 21 | 26 | 27 | 23 |
| hold a list to block end | 21 | 27 | 27 | 23 |
| two phases | 15 | 20 | 14 | 12 |
| recursion | 17 | 21 | 20 | 18 |
| each thread its own, 1 thread | 6 | 20 | 30 | 22 |
| each thread its own, 8 threads | 7 | 22 | 19 | 23 |
| one thread makes, another drops | 18 | 268 | 143 | 119 |
| random churn, sizes to 256 B | 59 | 93 | 55 | 101 |
| random churn, sizes to 16 KB | 2059 | 2503 | 2088 | 2096 |

### Peak resident memory, MB (`cc -O2`, median of 7)

| Workload | Gort | glibc | jemalloc | mimalloc |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 7.9 | 1.9 |
| request, one block | 1.5 | 1.4 | 7.9 | 1.9 |
| temporaries, in order | 1.5 | 1.4 | 7.9 | 1.9 |
| temporaries, out of order | 1.5 | 1.4 | 7.9 | 1.8 |
| objects only | 1.5 | 1.4 | 7.9 | 1.8 |
| replace one value | 1.5 | 1.5 | 7.9 | 1.9 |
| keep output, temporaries | 25.2 | 25.2 | 46.8 | 38.2 |
| grow one array | 49.2 | 49.3 | 72.8 | 70.6 |
| build a list, drop it | 3.4 | 3.6 | 8.2 | 4.4 |
| hold a list to block end | 3.4 | 3.6 | 8.2 | 4.7 |
| two phases | 44.9 | 35.0 | 45.9 | 33.9 |
| recursion | 1.5 | 1.5 | 7.9 | 1.8 |
| each thread its own, 1 thread | 2.0 | 1.8 | 8.2 | 2.2 |
| each thread its own, 8 threads | 2.6 | 1.9 | 40.2 | 2.3 |
| one thread makes, another drops | 2.2 | 1.9 | 12.2 | 2.3 |
| random churn, sizes to 256 B | 19.7 | 16.5 | 21.7 | 18.3 |
| random churn, sizes to 16 KB | 1058.0 | 798.2 | 1024.9 | 949.1 |
