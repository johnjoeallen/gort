# Arena blocks: time and peak memory

Produced by `python3 bench/arena/run.py 7` on one AMD Ryzen 9 9950X3D, pinned to one core, single-threaded. gortc's default is `cc -O1`.
Run on 2027-01-02, with plain String counts in the arenas and integers formatted without `snprintf`. Some rows move by several ms between runs. Peak memory is `VmHWM`. All modes gave the same result and ran the same number of cleanups.

### Time, ms, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 137 | 124 | 119 | 130 |
| request, one block | 134 | 116 | 114 | 122 |
| temporaries, in order | 56 | 45 | 40 | 45 |
| temporaries, out of order | 56 | 45 | 40 | 44 |
| objects only | 7 | 6 | 8 | 7 |
| replace one value | 56 | 45 | 97 | 47 |
| keep output, temporaries | 27 | 25 | 60 | 25 |
| grow one array | 29 | 37 | 37 | 37 |
| build a list, drop it | 21 | 19 | 17 | 19 |
| hold a list to block end | 21 | 15 | 14 | 15 |
| two phases | 15 | 15 | 17 | 15 |
| recursion | 17 | 17 | 36 | 17 |

### Peak resident memory, MB, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.6 | 1.6 |
| request, one block | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, in order | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, out of order | 1.5 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.5 |
| replace one value | 1.5 | 1.5 | 333.6 | 1.6 |
| keep output, temporaries | 25.2 | 25.3 | 235.6 | 33.6 |
| grow one array | 49.3 | 49.3 | 65.1 | 65.6 |
| build a list, drop it | 3.3 | 3.8 | 4.4 | 3.8 |
| hold a list to block end | 3.4 | 3.2 | 3.8 | 3.2 |
| two phases | 44.9 | 48.1 | 64.1 | 48.1 |
| recursion | 1.4 | 1.5 | 117.6 | 1.6 |

### Time, ms, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 138 | 127 | 122 | 134 |
| request, one block | 137 | 117 | 115 | 117 |
| temporaries, in order | 54 | 47 | 42 | 46 |
| temporaries, out of order | 55 | 46 | 41 | 47 |
| objects only | 8 | 8 | 9 | 8 |
| replace one value | 54 | 48 | 98 | 48 |
| keep output, temporaries | 27 | 25 | 62 | 26 |
| grow one array | 29 | 37 | 37 | 37 |
| build a list, drop it | 22 | 20 | 18 | 21 |
| hold a list to block end | 22 | 20 | 18 | 21 |
| two phases | 15 | 15 | 18 | 15 |
| recursion | 18 | 18 | 36 | 18 |

### Peak resident memory, MB, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.6 | 1.6 |
| request, one block | 1.5 | 1.5 | 1.6 | 1.6 |
| temporaries, in order | 1.4 | 1.5 | 1.5 | 1.6 |
| temporaries, out of order | 1.5 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.6 |
| replace one value | 1.4 | 1.5 | 333.6 | 1.7 |
| keep output, temporaries | 25.4 | 25.2 | 235.6 | 33.6 |
| grow one array | 49.3 | 49.3 | 65.2 | 65.5 |
| build a list, drop it | 3.4 | 3.8 | 4.4 | 3.8 |
| hold a list to block end | 3.4 | 3.8 | 4.4 | 3.8 |
| two phases | 45.0 | 48.1 | 64.1 | 48.1 |
| recursion | 1.5 | 1.5 | 117.6 | 1.6 |

### Time, ms, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 141 | 124 | 107 | 126 |
| request, one block | 141 | 119 | 103 | 119 |
| temporaries, in order | 58 | 44 | 36 | 43 |
| temporaries, out of order | 59 | 42 | 37 | 42 |
| objects only | 4 | 6 | 6 | 6 |
| replace one value | 58 | 43 | 92 | 44 |
| keep output, temporaries | 28 | 26 | 58 | 25 |
| grow one array | 37 | 41 | 41 | 41 |
| build a list, drop it | 21 | 16 | 14 | 17 |
| hold a list to block end | 21 | 12 | 10 | 12 |
| two phases | 15 | 15 | 16 | 14 |
| recursion | 18 | 16 | 34 | 16 |

### Peak resident memory, MB, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.5 | 1.6 |
| request, one block | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, in order | 1.4 | 1.5 | 1.5 | 1.6 |
| temporaries, out of order | 1.5 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.5 |
| replace one value | 1.4 | 1.5 | 333.6 | 1.6 |
| keep output, temporaries | 25.3 | 25.3 | 235.6 | 33.6 |
| grow one array | 49.2 | 49.2 | 65.1 | 65.5 |
| build a list, drop it | 3.4 | 3.8 | 4.4 | 3.8 |
| hold a list to block end | 3.4 | 3.2 | 3.8 | 3.2 |
| two phases | 45.0 | 48.0 | 64.1 | 48.0 |
| recursion | 1.5 | 1.5 | 117.5 | 1.6 |

### Time, ms, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 143 | 126 | 110 | 127 |
| request, one block | 141 | 121 | 105 | 122 |
| temporaries, in order | 59 | 44 | 39 | 44 |
| temporaries, out of order | 59 | 45 | 39 | 44 |
| objects only | 4 | 7 | 8 | 7 |
| replace one value | 59 | 45 | 96 | 45 |
| keep output, temporaries | 28 | 25 | 60 | 25 |
| grow one array | 37 | 41 | 39 | 40 |
| build a list, drop it | 22 | 17 | 14 | 18 |
| hold a list to block end | 22 | 17 | 14 | 17 |
| two phases | 16 | 15 | 16 | 15 |
| recursion | 19 | 17 | 35 | 17 |

### Peak resident memory, MB, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.5 | 1.5 | 1.5 | 1.6 |
| request, one block | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, in order | 1.5 | 1.5 | 1.5 | 1.6 |
| temporaries, out of order | 1.5 | 1.5 | 1.5 | 1.6 |
| objects only | 1.5 | 1.5 | 1.5 | 1.6 |
| replace one value | 1.5 | 1.5 | 333.6 | 1.7 |
| keep output, temporaries | 25.2 | 25.3 | 235.6 | 33.6 |
| grow one array | 49.2 | 49.3 | 65.1 | 65.6 |
| build a list, drop it | 3.4 | 3.8 | 4.5 | 3.8 |
| hold a list to block end | 3.4 | 3.8 | 4.4 | 3.8 |
| two phases | 45.0 | 48.1 | 64.1 | 48.1 |
| recursion | 1.5 | 1.5 | 117.6 | 1.6 |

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
