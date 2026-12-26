# Arena blocks: time and peak memory

Produced by `python3 bench/arena/run.py 7` on one AMD Ryzen 9 9950X3D, pinned to one core, single-threaded. gortc's default is `cc -O1`.
Times of the 30-40 ms rows move by several ms between runs. Peak memory is `VmHWM`. All modes gave the same result and ran the same number of cleanups.

### Time, ms, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 198 | 212 | 190 | 212 |
| request, one block | 198 | 207 | 182 | 207 |
| temporaries, in order | 87 | 93 | 84 | 93 |
| temporaries, out of order | 87 | 93 | 85 | 93 |
| objects only | 7 | 5 | 7 | 5 |
| replace one value | 87 | 94 | 145 | 94 |
| keep output, temporaries | 39 | 41 | 78 | 40 |
| grow one array | 37 | 37 | 37 | 37 |
| build a list, drop it | 34 | 35 | 31 | 35 |
| hold a list to block end | 34 | 28 | 27 | 29 |
| two phases | 21 | 22 | 23 | 21 |
| recursion | 31 | 34 | 52 | 34 |

### Peak resident memory, MB, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.6 | 1.6 | 1.7 | 1.8 |
| request, one block | 1.6 | 1.7 | 1.7 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.6 | 1.7 |
| temporaries, out of order | 1.6 | 1.7 | 1.7 | 1.7 |
| objects only | 1.7 | 1.6 | 1.6 | 1.7 |
| replace one value | 1.6 | 1.7 | 345.2 | 1.8 |
| keep output, temporaries | 25.6 | 25.6 | 239.7 | 33.8 |
| grow one array | 49.2 | 49.2 | 65.1 | 65.7 |
| build a list, drop it | 4.2 | 4.1 | 4.7 | 4.2 |
| hold a list to block end | 4.1 | 3.5 | 4.1 | 3.6 |
| two phases | 51.2 | 50.5 | 68.9 | 50.5 |
| recursion | 1.7 | 1.6 | 121.8 | 1.8 |

### Time, ms, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 199 | 212 | 192 | 213 |
| request, one block | 198 | 208 | 184 | 209 |
| temporaries, in order | 88 | 94 | 87 | 95 |
| temporaries, out of order | 89 | 95 | 87 | 95 |
| objects only | 8 | 7 | 8 | 7 |
| replace one value | 88 | 94 | 148 | 93 |
| keep output, temporaries | 39 | 41 | 79 | 41 |
| grow one array | 36 | 37 | 37 | 37 |
| build a list, drop it | 36 | 36 | 32 | 37 |
| hold a list to block end | 36 | 36 | 33 | 37 |
| two phases | 22 | 22 | 24 | 22 |
| recursion | 31 | 35 | 53 | 35 |

### Peak resident memory, MB, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.6 | 1.6 | 1.7 | 1.8 |
| request, one block | 1.7 | 1.7 | 1.6 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.7 | 1.8 |
| temporaries, out of order | 1.7 | 1.7 | 1.7 | 1.8 |
| objects only | 1.7 | 1.6 | 1.7 | 1.7 |
| replace one value | 1.7 | 1.7 | 345.2 | 1.8 |
| keep output, temporaries | 25.6 | 25.5 | 239.6 | 33.8 |
| grow one array | 49.3 | 49.3 | 65.3 | 65.7 |
| build a list, drop it | 4.1 | 4.1 | 4.7 | 4.1 |
| hold a list to block end | 4.1 | 4.1 | 4.7 | 4.2 |
| two phases | 51.2 | 50.5 | 68.8 | 50.5 |
| recursion | 1.6 | 1.6 | 121.7 | 1.8 |

### Time, ms, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 198 | 205 | 167 | 207 |
| request, one block | 199 | 203 | 164 | 202 |
| temporaries, in order | 89 | 90 | 79 | 90 |
| temporaries, out of order | 90 | 90 | 80 | 90 |
| objects only | 2 | 6 | 8 | 6 |
| replace one value | 88 | 90 | 140 | 91 |
| keep output, temporaries | 40 | 39 | 74 | 39 |
| grow one array | 40 | 41 | 41 | 37 |
| build a list, drop it | 33 | 33 | 28 | 33 |
| hold a list to block end | 33 | 26 | 25 | 27 |
| two phases | 20 | 21 | 22 | 21 |
| recursion | 31 | 33 | 50 | 33 |

### Peak resident memory, MB, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.7 | 1.7 | 1.8 |
| request, one block | 1.7 | 1.7 | 1.6 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.6 | 1.8 |
| temporaries, out of order | 1.6 | 1.6 | 1.7 | 1.8 |
| objects only | 1.6 | 1.6 | 1.6 | 1.7 |
| replace one value | 1.7 | 1.6 | 345.2 | 1.8 |
| keep output, temporaries | 25.6 | 25.5 | 239.7 | 33.8 |
| grow one array | 49.3 | 49.2 | 65.1 | 65.7 |
| build a list, drop it | 4.2 | 4.1 | 4.8 | 4.1 |
| hold a list to block end | 4.1 | 3.5 | 4.1 | 3.5 |
| two phases | 51.2 | 50.5 | 68.9 | 50.5 |
| recursion | 1.6 | 1.6 | 121.7 | 1.8 |

### Time, ms, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 200 | 206 | 170 | 207 |
| request, one block | 201 | 204 | 166 | 202 |
| temporaries, in order | 89 | 92 | 82 | 92 |
| temporaries, out of order | 91 | 92 | 82 | 91 |
| objects only | 3 | 7 | 9 | 7 |
| replace one value | 89 | 92 | 142 | 92 |
| keep output, temporaries | 40 | 40 | 75 | 40 |
| grow one array | 40 | 41 | 40 | 40 |
| build a list, drop it | 34 | 34 | 29 | 34 |
| hold a list to block end | 34 | 34 | 29 | 34 |
| two phases | 21 | 22 | 23 | 21 |
| recursion | 31 | 33 | 52 | 33 |

### Peak resident memory, MB, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.7 | 1.7 | 1.8 |
| request, one block | 1.6 | 1.6 | 1.6 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.6 | 1.8 |
| temporaries, out of order | 1.7 | 1.6 | 1.7 | 1.8 |
| objects only | 1.7 | 1.7 | 1.7 | 1.7 |
| replace one value | 1.6 | 1.7 | 345.2 | 1.8 |
| keep output, temporaries | 25.6 | 25.5 | 239.7 | 33.8 |
| grow one array | 49.2 | 49.2 | 65.0 | 65.7 |
| build a list, drop it | 4.2 | 4.1 | 4.7 | 4.1 |
| hold a list to block end | 4.1 | 4.1 | 4.8 | 4.1 |
| two phases | 51.2 | 50.5 | 68.9 | 50.5 |
| recursion | 1.6 | 1.6 | 121.7 | 1.8 |

- **request, block each:** 200k requests of about 100 allocations, a block around each.
- **request, one block:** the same 200k requests inside one block.
- **temporaries, in order:** 3M joined strings, each dropped in reverse order.
- **temporaries, out of order:** 3M joined strings `"item " + str(i)`.
- **objects only:** 3M short-lived objects.
- **replace one value:** 3M strings assigned to one variable outside the loop.
- **keep output, temporaries:** 1M lines built and appended to an array outside the loop.
- **grow one array:** 20M appends of one byte, after making one object.
- **build a list, drop it:** 50 blocks that each build a list of 20k nodes in a function, which drops it.
- **hold a list to block end:** 50 blocks that each keep a list of 20k nodes in a local until they are left.
- **two phases:** 200k short-named nodes dropped, then 200k long-named.
- **recursion:** a binary recursion of depth 20, a temporary string in each call.
