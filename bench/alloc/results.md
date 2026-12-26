# Gort's allocator against glibc malloc/free

Produced by `python3 bench/alloc/run.py 7` on one AMD Ryzen 9 9950X3D, glibc 2.41. The single-threaded rows are pinned to one core; the threaded
and random-size rows are a C harness (`harness.c`) that calls the runtime's allocator, not a Gort program. Peak memory is `VmHWM`.

### `cc -O1`, median of 7

| Workload | Gort, ms | malloc, ms | Gort, MB | malloc, MB |
|---|---|---|---|---|
| request, block each | 197 | 232 | 1.7 | 1.6 |
| request, one block | 197 | 235 | 1.6 | 1.6 |
| temporaries, in order | 88 | 100 | 1.6 | 1.7 |
| temporaries, out of order | 88 | 101 | 1.7 | 1.6 |
| objects only | 7 | 13 | 1.6 | 1.6 |
| replace one value | 87 | 100 | 1.6 | 1.6 |
| keep output, temporaries | 39 | 49 | 25.5 | 25.6 |
| grow one array | 29 | 36 | 49.3 | 49.2 |
| build a list, drop it | 34 | 42 | 4.2 | 3.7 |
| hold a list to block end | 34 | 42 | 4.2 | 3.7 |
| two phases | 21 | 25 | 51.2 | 35.2 |
| recursion | 31 | 36 | 1.6 | 1.7 |
| each thread its own, 1 thread | 6 | 21 | 1.9 | 1.8 |
| each thread its own, 8 threads | 7 | 22 | 2.9 | 1.8 |
| one thread makes, another drops | 30 | 264 | 2.2 | 1.9 |
| random churn, sizes to 256 B | 55 | 96 | 19.7 | 16.5 |
| random churn, sizes to 16 KB | 2083 | 2606 | 1058.0 | 798.3 |

### `cc -O2`, median of 7

| Workload | Gort, ms | malloc, ms | Gort, MB | malloc, MB |
|---|---|---|---|---|
| request, block each | 202 | 224 | 1.6 | 1.6 |
| request, one block | 203 | 224 | 1.7 | 1.6 |
| temporaries, in order | 89 | 99 | 1.6 | 1.6 |
| temporaries, out of order | 89 | 99 | 1.7 | 1.6 |
| objects only | 2 | 10 | 1.6 | 1.6 |
| replace one value | 89 | 99 | 1.6 | 1.6 |
| keep output, temporaries | 40 | 46 | 25.6 | 25.5 |
| grow one array | 40 | 40 | 49.4 | 49.2 |
| build a list, drop it | 33 | 41 | 4.1 | 3.8 |
| hold a list to block end | 33 | 41 | 4.2 | 3.7 |
| two phases | 20 | 25 | 51.2 | 35.2 |
| recursion | 31 | 35 | 1.7 | 1.6 |
| each thread its own, 1 thread | 6 | 21 | 2.0 | 1.8 |
| each thread its own, 8 threads | 6 | 21 | 2.8 | 1.9 |
| one thread makes, another drops | 41 | 268 | 2.3 | 1.9 |
| random churn, sizes to 256 B | 59 | 93 | 19.7 | 16.5 |
| random churn, sizes to 16 KB | 2093 | 2546 | 1058.0 | 798.2 |
