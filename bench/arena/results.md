# Arena blocks: time and peak memory

Produced by `python3 bench/arena/run.py 7` on one AMD Ryzen 9 9950X3D, pinned to one core, single-threaded. gortc's default is `cc -O1`.
Times of the 30-40 ms rows move by several ms between runs. Peak memory is `VmHWM`. All modes gave the same result and ran the same number of cleanups.

### Time, ms, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 190 | 212 | 192 | 213 |
| request, one block | 190 | 208 | 186 | 207 |
| temporaries, in order | 84 | 92 | 85 | 93 |
| temporaries, out of order | 84 | 93 | 85 | 93 |
| objects only | 4 | 5 | 7 | 5 |
| replace one value | 84 | 93 | 143 | 92 |
| keep output, temporaries | 38 | 41 | 77 | 40 |
| grow one array | 29 | 37 | 37 | 37 |
| build a list, drop it | 32 | 35 | 30 | 35 |
| hold a list to block end | 32 | 28 | 27 | 29 |
| two phases | 20 | 23 | 23 | 22 |
| recursion | 30 | 34 | 51 | 34 |

### Peak resident memory, MB, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.7 | 1.6 | 1.8 |
| request, one block | 1.6 | 1.7 | 1.6 | 1.8 |
| temporaries, in order | 1.6 | 1.7 | 1.6 | 1.8 |
| temporaries, out of order | 1.6 | 1.7 | 1.7 | 1.7 |
| objects only | 1.6 | 1.6 | 1.7 | 1.7 |
| replace one value | 1.6 | 1.7 | 345.2 | 1.7 |
| keep output, temporaries | 25.5 | 25.5 | 239.6 | 33.8 |
| grow one array | 49.3 | 49.2 | 65.1 | 65.7 |
| build a list, drop it | 4.2 | 4.1 | 4.7 | 4.1 |
| hold a list to block end | 4.2 | 3.5 | 4.1 | 3.5 |
| two phases | 51.2 | 50.5 | 68.9 | 50.5 |
| recursion | 1.6 | 1.6 | 121.7 | 1.8 |

### Time, ms, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 190 | 210 | 194 | 213 |
| request, one block | 191 | 206 | 188 | 207 |
| temporaries, in order | 85 | 93 | 88 | 93 |
| temporaries, out of order | 85 | 95 | 87 | 92 |
| objects only | 4 | 7 | 8 | 7 |
| replace one value | 85 | 95 | 145 | 94 |
| keep output, temporaries | 38 | 42 | 77 | 42 |
| grow one array | 29 | 37 | 37 | 37 |
| build a list, drop it | 33 | 36 | 31 | 37 |
| hold a list to block end | 32 | 36 | 31 | 37 |
| two phases | 20 | 22 | 23 | 22 |
| recursion | 31 | 34 | 53 | 34 |

### Peak resident memory, MB, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.7 | 1.7 | 1.8 |
| request, one block | 1.7 | 1.6 | 1.7 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.6 | 1.8 |
| temporaries, out of order | 1.6 | 1.6 | 1.7 | 1.8 |
| objects only | 1.6 | 1.6 | 1.6 | 1.7 |
| replace one value | 1.7 | 1.6 | 345.2 | 1.8 |
| keep output, temporaries | 25.5 | 25.5 | 239.6 | 33.7 |
| grow one array | 49.3 | 49.3 | 65.3 | 65.7 |
| build a list, drop it | 4.1 | 4.1 | 4.8 | 4.1 |
| hold a list to block end | 4.1 | 4.1 | 4.8 | 4.2 |
| two phases | 51.2 | 50.5 | 68.8 | 50.5 |
| recursion | 1.6 | 1.7 | 121.7 | 1.7 |

### Time, ms, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 187 | 203 | 169 | 205 |
| request, one block | 186 | 201 | 166 | 202 |
| temporaries, in order | 84 | 90 | 76 | 90 |
| temporaries, out of order | 84 | 90 | 77 | 90 |
| objects only | 1 | 5 | 6 | 5 |
| replace one value | 84 | 91 | 138 | 90 |
| keep output, temporaries | 38 | 41 | 73 | 40 |
| grow one array | 37 | 41 | 37 | 41 |
| build a list, drop it | 31 | 33 | 27 | 33 |
| hold a list to block end | 31 | 26 | 24 | 27 |
| two phases | 20 | 21 | 22 | 21 |
| recursion | 29 | 32 | 49 | 32 |

### Peak resident memory, MB, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.6 | 1.6 | 1.8 |
| request, one block | 1.7 | 1.7 | 1.6 | 1.8 |
| temporaries, in order | 1.7 | 1.7 | 1.7 | 1.8 |
| temporaries, out of order | 1.7 | 1.6 | 1.6 | 1.8 |
| objects only | 1.7 | 1.6 | 1.6 | 1.7 |
| replace one value | 1.6 | 1.6 | 345.2 | 1.8 |
| keep output, temporaries | 25.5 | 25.5 | 239.6 | 33.8 |
| grow one array | 49.4 | 49.2 | 65.1 | 65.7 |
| build a list, drop it | 4.2 | 4.1 | 4.7 | 4.1 |
| hold a list to block end | 4.2 | 3.5 | 4.1 | 3.5 |
| two phases | 51.2 | 50.5 | 68.9 | 50.5 |
| recursion | 1.6 | 1.6 | 121.7 | 1.8 |

### Time, ms, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 189 | 204 | 170 | 206 |
| request, one block | 188 | 201 | 167 | 202 |
| temporaries, in order | 85 | 92 | 79 | 92 |
| temporaries, out of order | 85 | 92 | 80 | 92 |
| objects only | 4 | 6 | 8 | 6 |
| replace one value | 85 | 91 | 141 | 91 |
| keep output, temporaries | 38 | 41 | 74 | 41 |
| grow one array | 37 | 44 | 41 | 41 |
| build a list, drop it | 32 | 33 | 28 | 34 |
| hold a list to block end | 32 | 33 | 28 | 34 |
| two phases | 20 | 21 | 23 | 21 |
| recursion | 30 | 32 | 50 | 32 |

### Peak resident memory, MB, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.6 | 1.6 | 1.7 | 1.8 |
| request, one block | 1.7 | 1.7 | 1.7 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.6 | 1.8 |
| temporaries, out of order | 1.6 | 1.7 | 1.6 | 1.8 |
| objects only | 1.7 | 1.7 | 1.7 | 1.7 |
| replace one value | 1.6 | 1.7 | 345.2 | 1.8 |
| keep output, temporaries | 25.5 | 25.5 | 239.7 | 33.8 |
| grow one array | 49.3 | 49.3 | 65.1 | 65.7 |
| build a list, drop it | 4.1 | 4.1 | 4.8 | 4.1 |
| hold a list to block end | 4.1 | 4.1 | 4.7 | 4.1 |
| two phases | 51.2 | 50.5 | 68.9 | 50.6 |
| recursion | 1.6 | 1.6 | 121.8 | 1.8 |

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
