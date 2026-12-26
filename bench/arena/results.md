# Arena blocks: time and peak memory

Produced by `python3 bench/arena/run.py 7` on one AMD Ryzen 9 9950X3D, pinned to one core, single-threaded. gortc's default is `cc -O1`.
Times of the 30-40 ms rows move by several ms between runs. Peak memory is `VmHWM`. All modes gave the same result and ran the same number of cleanups.

### Time, ms, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 189 | 214 | 193 | 215 |
| request, one block | 190 | 209 | 190 | 212 |
| temporaries, in order | 84 | 98 | 96 | 97 |
| temporaries, out of order | 84 | 98 | 96 | 97 |
| objects only | 4 | 11 | 14 | 11 |
| replace one value | 84 | 98 | 151 | 97 |
| keep output, temporaries | 38 | 43 | 80 | 42 |
| grow one array | 30 | 37 | 37 | 37 |
| build a list, drop it | 32 | 37 | 32 | 38 |
| hold a list to block end | 32 | 30 | 28 | 30 |
| two phases | 20 | 22 | 24 | 22 |
| recursion | 30 | 36 | 54 | 36 |

### Peak resident memory, MB, no cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.7 | 1.6 | 1.8 |
| request, one block | 1.7 | 1.6 | 1.6 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.7 | 1.8 |
| temporaries, out of order | 1.7 | 1.6 | 1.7 | 1.8 |
| objects only | 1.6 | 1.7 | 1.6 | 1.7 |
| replace one value | 1.6 | 1.6 | 345.2 | 1.8 |
| keep output, temporaries | 25.6 | 25.6 | 239.7 | 33.8 |
| grow one array | 49.3 | 49.2 | 65.1 | 65.7 |
| build a list, drop it | 4.1 | 4.1 | 4.8 | 4.1 |
| hold a list to block end | 4.1 | 3.5 | 4.1 | 3.5 |
| two phases | 51.3 | 50.5 | 68.8 | 50.5 |
| recursion | 1.6 | 1.6 | 121.7 | 1.8 |

### Time, ms, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 191 | 215 | 196 | 213 |
| request, one block | 191 | 211 | 192 | 212 |
| temporaries, in order | 85 | 99 | 98 | 100 |
| temporaries, out of order | 86 | 99 | 99 | 99 |
| objects only | 4 | 12 | 17 | 13 |
| replace one value | 85 | 99 | 153 | 99 |
| keep output, temporaries | 38 | 43 | 81 | 44 |
| grow one array | 37 | 37 | 37 | 37 |
| build a list, drop it | 33 | 38 | 33 | 39 |
| hold a list to block end | 32 | 38 | 33 | 39 |
| two phases | 21 | 23 | 24 | 23 |
| recursion | 31 | 37 | 54 | 37 |

### Peak resident memory, MB, with cleanup() (`cc -O1`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.7 | 1.6 | 1.8 |
| request, one block | 1.7 | 1.7 | 1.7 | 1.8 |
| temporaries, in order | 1.6 | 1.7 | 1.7 | 1.7 |
| temporaries, out of order | 1.6 | 1.7 | 1.7 | 1.8 |
| objects only | 1.6 | 1.7 | 1.7 | 1.7 |
| replace one value | 1.6 | 1.6 | 345.2 | 1.7 |
| keep output, temporaries | 25.5 | 25.4 | 239.8 | 33.8 |
| grow one array | 49.2 | 49.1 | 65.1 | 65.7 |
| build a list, drop it | 4.1 | 4.1 | 4.7 | 4.2 |
| hold a list to block end | 4.2 | 4.1 | 4.8 | 4.1 |
| two phases | 51.2 | 50.5 | 68.8 | 50.5 |
| recursion | 1.6 | 1.7 | 121.8 | 1.7 |

### Time, ms, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 188 | 206 | 172 | 207 |
| request, one block | 188 | 202 | 167 | 202 |
| temporaries, in order | 84 | 95 | 90 | 96 |
| temporaries, out of order | 85 | 95 | 91 | 95 |
| objects only | 1 | 10 | 13 | 10 |
| replace one value | 84 | 96 | 144 | 96 |
| keep output, temporaries | 38 | 42 | 76 | 41 |
| grow one array | 37 | 41 | 37 | 41 |
| build a list, drop it | 31 | 34 | 28 | 35 |
| hold a list to block end | 31 | 27 | 26 | 28 |
| two phases | 20 | 21 | 23 | 21 |
| recursion | 29 | 34 | 60 | 33 |

### Peak resident memory, MB, no cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.6 | 1.7 | 1.8 |
| request, one block | 1.7 | 1.7 | 1.6 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.7 | 1.8 |
| temporaries, out of order | 1.6 | 1.7 | 1.7 | 1.8 |
| objects only | 1.7 | 1.6 | 1.7 | 1.7 |
| replace one value | 1.7 | 1.6 | 345.2 | 1.8 |
| keep output, temporaries | 25.6 | 25.5 | 239.7 | 33.8 |
| grow one array | 49.2 | 49.3 | 65.1 | 65.7 |
| build a list, drop it | 4.1 | 4.1 | 4.8 | 4.1 |
| hold a list to block end | 4.1 | 3.5 | 4.1 | 3.5 |
| two phases | 51.2 | 50.5 | 68.8 | 50.5 |
| recursion | 1.6 | 1.6 | 121.7 | 1.8 |

### Time, ms, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 189 | 205 | 174 | 207 |
| request, one block | 189 | 204 | 168 | 203 |
| temporaries, in order | 85 | 102 | 91 | 99 |
| temporaries, out of order | 86 | 100 | 93 | 98 |
| objects only | 3 | 12 | 15 | 12 |
| replace one value | 85 | 101 | 147 | 102 |
| keep output, temporaries | 38 | 42 | 76 | 42 |
| grow one array | 37 | 41 | 41 | 41 |
| build a list, drop it | 32 | 35 | 30 | 35 |
| hold a list to block end | 32 | 35 | 30 | 36 |
| two phases | 21 | 23 | 24 | 23 |
| recursion | 30 | 35 | 52 | 35 |

### Peak resident memory, MB, with cleanup() (`cc -O2`, median of 7)

| Workload | ordinary | heap | stack | secured |
|---|---|---|---|---|
| request, block each | 1.7 | 1.7 | 1.7 | 1.7 |
| request, one block | 1.7 | 1.7 | 1.7 | 1.8 |
| temporaries, in order | 1.6 | 1.6 | 1.6 | 1.8 |
| temporaries, out of order | 1.7 | 1.7 | 1.6 | 1.8 |
| objects only | 1.6 | 1.7 | 1.6 | 1.7 |
| replace one value | 1.6 | 1.7 | 345.2 | 1.8 |
| keep output, temporaries | 25.5 | 25.4 | 239.7 | 33.8 |
| grow one array | 49.2 | 49.3 | 65.1 | 65.7 |
| build a list, drop it | 4.1 | 4.1 | 4.7 | 4.1 |
| hold a list to block end | 4.1 | 4.1 | 4.8 | 4.1 |
| two phases | 51.2 | 50.5 | 68.9 | 50.5 |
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
