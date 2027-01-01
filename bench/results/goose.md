# Gort against Goose (https://github.com/aardappel/goose)

Goose is a memory-safe systems language with no heap: values live on compiler-managed data stacks, freed by resetting a pointer. It compiles to C.
Run with `bench/run_goose.sh`. Sources: `bench/goose/{fib,bintrees}.gort` and `bench/goose/fib.goose`; Goose's own `bench/goose/bintrees.goose` is used unmodified.
Same machine as the other results (Ryzen 9 9950X3D, Linux 6.12, gcc 14.2), one core (`taskset -c 2`), `-O2` for both (`GORTC_OPT=-O2`, `goose -O2`), Goose at its current main.
Both programs print identical output. Times are in-process (fib) or whole-process wall (bintrees), best of several runs.

Latest figures (2026-12-30, the same as [`full_comparison.md`](full_comparison.md)):

| workload | Gort | Goose | Goose ahead by |
|---|---|---|---|
| fib(42), naive recursion | 212 ms | 1 ms | ~200x |
| binary-trees, depth 17, counted `ref` per node | 140 ms, 19.4 MB peak | 20 ms, 8.3 MB peak | 7x, 2.3x less memory |
| binary-trees, depth 17, `region struct` | 50 ms, 10.4 MB peak | 20 ms, 8.3 MB peak | 2.5x, 1.3x less memory |

The sections from "Arena prototypes" on are a record of the work as it happened, so their figures are those measured at each step, except the every-language table, which is current.

## Reading

* **binary-trees** is the allocation benchmark. Gort makes every node a counted `ref` object (a malloc and a count per node, freed one at a time);
  Goose builds each tree in a bump-pointer pool and frees it with one store. This is the largest gap and it is the design difference, not tuning:
  Gort's handles are individually allocated and counted. Goose's own README calls this "the purest measurement of what Goose's memory model deletes".
  gortc now allocates counted objects from typed chunk arenas (see the end of this file): 445 ms before, 141 ms after. What remains against Goose is the per-node
  retain and release traffic and freeing a tree node by node, where Goose frees a whole pool with one store.
* **fib** is not a language-speed result. Goose's README explains it: its optimizer inlines the base case into the recursive calls, which lets gcc (seeing a
  pure static function) inline the recursion several levels deep and merge the identical calls; Goose measures 12.9 ms (35x slower) with `-fno-ipa-pure-const`.
  Gort's C is the plain recursion, and gcc runs it as written (1.45 s at n=46). I tried adding `__attribute__((const))` to Gort's `g_fib` by hand: no change
  (214 ms), so the attribute alone is not enough; the base-case inlining is what exposes it. A compiler pass of that kind in gortc would close most of this gap,
  but it only helps recursive pure functions.
* Not measured: Goose's other 14 benchmarks (sum, interp, graph, lru, calc, ...), which need Gort versions written; and anything concurrent. Goose's
  workers are separate programs with no shared memory and no locks, so it has nothing to compare with `sync`, `shared` or the HTTP server work.

## Caveats
Two workloads out of Goose's sixteen, single machine, one core, small number of runs. The Gort programs were written for this comparison in the obvious style
(`ref Node` with optional children); a pool-based or array-of-values Gort version might narrow the bintrees gap, and I did not try one. Arenas are now in gortc (see below).

## Arena prototypes for the binary-trees gap (hand-patched C, not in gortc)

| variant | time | peak memory |
|---|---|---|
| gortc as is (`calloc`/`free` per node, atomic live counter) | 445 ms | 25.9 MB |
| A: per-size thread-local free lists, slots stay `[16-byte count \| body]` (patched emitted C) | 118 ms | 17.7 MB |
| B': handle IS the count entry; counts and bodies in separate arrays in a 64 KB-aligned chunk (`bench/goose/bintrees_arena.c`, hand-written, mirrors the emitted retains and releases) | 119 ms | 19.8 MB |
| Goose (bump pool, no counts) | 28 ms | 8.6 MB |

Both prototypes use a non-atomic live counter, so part of the 3.7x is the counter and not the allocator (not separated). Splitting the counts from the bodies costs nothing here:
the body address is computed from the handle with arithmetic and no memory read, and `check` reads only bodies through borrowed handles. The remaining 4x to Goose is the per-node
retain/release traffic and releasing the tree node by node; a pool freed in one step is what Goose does. A pointer-chase-heavy workload with many counted reads is not measured.

## Update: arenas are in gortc

gortc now allocates the objects of ordinary structs from per-type, per-thread chunk arenas (`gortc/src/gort_rt0.h`, "typed chunk arenas"; handle = address of the count entry, body found by arithmetic;
`extern` structs and borrowed `Ref` parameters are the two exceptions). The generated binary-trees runs in 141 ms (was 445) and 19.8 MB (was 25.9), against 119 ms for the hand-written C above, so the compiled
code is within 20% of the prototype. Other measurements on the new compiler: `gortc_refcount.md` (allocate-and-free of a `ref` object 10.3 ns -> 0.83 ns, the 1000-node list 14.7 ns -> 5.0 ns per node) and
`http_mid_cmp_before.md` / `http_mid_cmp_after.md` (the server throughput barely moves: 589k -> 596k requests/s on `GET /`, because a request there does not allocate many objects).

Update 2: array headers (and slice headers) now come from a thread-local slot pool and the live-object count is per thread. `bintrees` is unchanged (139-141 ms; it allocates no arrays), but `http-mid` went from
596k to 882k requests/s on `GET /` (see `http_mid_cmp.md`): every `a[i..j]` slice allocated a header, about 50 of the 86 allocations a request made.

## Binary-trees in every language (depth 17, identical output checked byte for byte)

Median of 7 wall-clock runs pinned to one core (`taskset -c 2`, `/usr/bin/time`, 10 ms resolution, so it includes process and JVM start-up), peak resident memory. gortc is the current build (typed arenas and array-header pool).
Sources are in `bench/goose/others/` (C++ and Rust are Goose's own, with the depth set to 17; Go and Java are new); Blood's are in `others/blood/`; `others/run_all.sh` runs them.

| Language / variant | Time | Peak memory |
|---|---|---|
| Goose (bump pool per tree) | 20 ms | 8.3 MB |
| C++ vector arena (index children) | 40 ms | 11.0 MB |
| Rust Vec arena (index children) | 40 ms | 8.1 MB |
| **Gort (`region struct`)** | **50 ms** | **10.4 MB** |
| Blood `Vec` arena | 50 ms | 7.6 MB |
| Go slice arena (index children) | 60 ms | 17.6 MB |
| Java 25 objects, -Xmx256m / 512m / 1g | 80 / 90 / 90 ms | 129 / 200 / 335 MB |
| Java 25 int arrays, -Xmx256m | 90 ms | 62 MB |
| **Gort (gortc, counted `ref` per node)** | **140 ms** | **19.4 MB** |
| Blood `Box` per node | 150 ms | 9.7 MB |
| C++ new/delete per node | 230 ms | 19.5 MB |
| Rust `Box` per node | 260 ms | 17.8 MB |
| Go pointer per node (GC) | 670 ms | 20.7 MB |

Gort's row is the like-for-like one for the per-node-allocation variants (C++ new/delete, Rust Box, Go pointers, Java objects): one heap object per node, freed when the tree goes. Against those Gort is faster than C++ and Rust and
far faster than Go. The arena rows free a whole tree by resetting a length, which is only valid when nothing outside the pool can point into it, no node has a destructor, and the pool is the unit being freed. Gort's handles are counted and shareable and
types can have `cleanup()`, so a tree's nodes cannot be released together without checking each one; the arena rows are a different contract, not a gap Gort can close with a scoped arena. Java's young generation is a bump allocator, which is why its object version beats malloc-per-node code, at 130-335 MB.

## Region arena prototype (hand-written C, `bench/goose/bintrees_region.c`; not in gortc)

One arena per tree, one type, 64 KB-aligned payload-only chunks of 16-byte nodes, bump allocation. Node fields are uncounted internal refs; the arena keeps one count of the holds that are not node fields; the hold that reaches 0 splices the
chunk list back onto a cache in O(1). A store into a node field checks same-arena (mask, compare). Output identical to every other variant; clean under ASan/UBSan; exit 0 (no arena left live). Median of 7 runs, one core.

| Variant | Time | Peak memory |
|---|---|---|
| Gort today (counted `ref` per node) | 140 ms | 19.3 MB |
| Region, local holds counted (as gortc emits them) | 70 ms | 10.3 MB |
| Region, borrowed reads uncounted | 40 ms | 10.3 MB |
| C++ / Rust vector arena | 40 ms | 11.1 / 8.1 MB |
| Goose | 20 ms | 8.3 MB |

The first region row mirrors gortc's traffic (`make` holds its two children and the result, `check` holds each child it loads); the second treats reads through a borrowed handle as uncounted. 2x from the region layout alone, 3.5x when borrowed reads are free.

## Region structs in gortc (D20 slices 1-3)

`bench/goose/bintrees_region.gort` is `bintrees.gort` with `region struct Node` and each tree built in its own `region { }` block. Output is identical to every other variant, it is clean under ASan and UBSan, and the leak check passes.
Median of 3 runs, one core:

| | Time | Peak memory |
|---|---|---|
| Gort, counted `ref` per node | 140 ms | 19.3 MB |
| **Gort, region struct** | **55 ms** | **10.3 MB** |
| hand-written C region prototype, local holds counted | 70 ms | 10.3 MB |
| hand-written C region prototype, borrowed reads uncounted | 40 ms | 10.3 MB |
| C++ / Rust vector arena | 40 ms | 11.1 / 8.1 MB |
| Goose | 20 ms | 8.5 MB |

gortc started at 70 ms, level with the hand-written prototype that counts local holds. Skipping the hold on a ref read out of a borrowed object's field (sema's `no_hold`, `elide_region_holds`) brought it to 55 ms. The remaining gap to the 40 ms prototype is the holds `make` takes on its children and its result, and the null checks (`gort_nn`) around each access.
