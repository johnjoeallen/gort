# Arena blocks: time and peak memory

Produced by `python3 bench/arena/run.py 7` on one AMD Ryzen 9 9950X3D, pinned to one core, single-threaded. gortc's default is `cc -O1`.
Run on 2027-01-02, with plain String counts in the arenas and integers formatted without `snprintf`. Some rows move by several ms between runs. Peak memory is `VmHWM`. All modes gave the same result and ran the same number of cleanups.

### Time, ms, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 135 | 123 | 118 | 129 |
| request, one block | 135 | 115 | 113 | 116 |
| temporaries, in order | 56 | 44 | 41 | 46 |
| temporaries, out of order | 56 | 45 | 41 | 46 |
| objects only | 7 | 7 | 8 | 7 |
| replace one value | 56 | 45 | 99 | 45 |
| keep output, temporaries | 27 | 25 | 61 | 24 |
| grow one array | 12 | 15 | 18 | 12 |
| build a list, drop it | 21 | 19 | 17 | 20 |
| hold a list to block end | 21 | 14 | 14 | 15 |
| two phases | 15 | 15 | 17 | 15 |
| recursion | 17 | 17 | 36 | 18 |

### Peak resident memory, MB, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.5 | 1.6 |
| request, one block | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, in order | 1.5 | 1.5 | 1.5 | 1.7 |
| temporaries, out of order | 1.5 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.6 |
| replace one value | 1.5 | 1.5 | 333.6 | 1.7 |
| keep output, temporaries | 25.2 | 25.3 | 235.5 | 33.6 |
| grow one array | 49.2 | 49.3 | 65.1 | 65.5 |
| build a list, drop it | 3.3 | 3.8 | 4.4 | 3.8 |
| hold a list to block end | 3.4 | 3.2 | 3.8 | 3.1 |
| two phases | 45.0 | 48.0 | 64.1 | 48.0 |
| recursion | 1.5 | 1.5 | 117.5 | 1.6 |

### Time, ms, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 139 | 125 | 120 | 132 |
| request, one block | 137 | 117 | 115 | 124 |
| temporaries, in order | 55 | 47 | 43 | 46 |
| temporaries, out of order | 55 | 46 | 43 | 47 |
| objects only | 7 | 8 | 9 | 7 |
| replace one value | 54 | 46 | 99 | 46 |
| keep output, temporaries | 27 | 25 | 62 | 25 |
| grow one array | 12 | 12 | 12 | 14 |
| build a list, drop it | 22 | 20 | 19 | 21 |
| hold a list to block end | 22 | 21 | 18 | 21 |
| two phases | 15 | 15 | 17 | 15 |
| recursion | 17 | 18 | 36 | 18 |

### Peak resident memory, MB, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.5 | 1.6 |
| request, one block | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, in order | 1.4 | 1.5 | 1.5 | 1.6 |
| temporaries, out of order | 1.5 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.6 |
| replace one value | 1.5 | 1.5 | 333.6 | 1.7 |
| keep output, temporaries | 25.3 | 25.3 | 235.6 | 33.7 |
| grow one array | 49.2 | 49.2 | 65.2 | 65.5 |
| build a list, drop it | 3.4 | 3.8 | 4.4 | 3.8 |
| hold a list to block end | 3.3 | 3.7 | 4.4 | 3.8 |
| two phases | 45.0 | 48.0 | 64.2 | 48.1 |
| recursion | 1.5 | 1.5 | 117.6 | 1.6 |

### Time, ms, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 140 | 123 | 110 | 123 |
| request, one block | 141 | 116 | 107 | 118 |
| temporaries, in order | 58 | 43 | 36 | 43 |
| temporaries, out of order | 59 | 43 | 36 | 43 |
| objects only | 4 | 6 | 6 | 6 |
| replace one value | 58 | 43 | 93 | 43 |
| keep output, temporaries | 28 | 24 | 58 | 24 |
| grow one array | 18 | 11 | 11 | 11 |
| build a list, drop it | 21 | 16 | 13 | 17 |
| hold a list to block end | 21 | 12 | 10 | 12 |
| two phases | 15 | 15 | 16 | 14 |
| recursion | 18 | 16 | 35 | 16 |

### Peak resident memory, MB, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.6 | 1.6 |
| request, one block | 1.5 | 1.6 | 1.5 | 1.6 |
| temporaries, in order | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, out of order | 1.4 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.5 |
| replace one value | 1.5 | 1.5 | 333.6 | 1.7 |
| keep output, temporaries | 25.3 | 25.2 | 235.5 | 33.6 |
| grow one array | 49.2 | 49.3 | 65.1 | 65.6 |
| build a list, drop it | 3.4 | 3.8 | 4.4 | 3.8 |
| hold a list to block end | 3.4 | 3.2 | 3.8 | 3.2 |
| two phases | 45.0 | 48.1 | 64.1 | 48.1 |
| recursion | 1.5 | 1.5 | 117.6 | 1.6 |

### Time, ms, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 141 | 125 | 110 | 122 |
| request, one block | 144 | 120 | 107 | 120 |
| temporaries, in order | 58 | 44 | 39 | 44 |
| temporaries, out of order | 58 | 44 | 38 | 44 |
| objects only | 4 | 7 | 8 | 7 |
| replace one value | 58 | 45 | 96 | 45 |
| keep output, temporaries | 28 | 25 | 59 | 24 |
| grow one array | 18 | 11 | 11 | 11 |
| build a list, drop it | 22 | 17 | 14 | 17 |
| hold a list to block end | 22 | 17 | 14 | 17 |
| two phases | 15 | 15 | 16 | 15 |
| recursion | 18 | 17 | 35 | 17 |

### Peak resident memory, MB, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.6 | 1.6 |
| request, one block | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, in order | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, out of order | 1.5 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.6 |
| replace one value | 1.5 | 1.5 | 333.6 | 1.7 |
| keep output, temporaries | 25.2 | 25.2 | 235.6 | 33.6 |
| grow one array | 49.2 | 49.3 | 65.3 | 65.6 |
| build a list, drop it | 3.3 | 3.8 | 4.4 | 3.8 |
| hold a list to block end | 3.4 | 3.8 | 4.4 | 3.8 |
| two phases | 45.0 | 48.1 | 64.1 | 48.1 |
| recursion | 1.5 | 1.5 | 117.6 | 1.7 |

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
