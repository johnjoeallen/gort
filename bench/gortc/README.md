# gortc: ref against shared in generated code

`refcount.gort` runs four workloads on `ref` (plain count, no lock) and `shared` (atomic count, reader-writer lock) objects, one thread.
`../run_gortc_refcount.sh [reps]` builds it twice with `gortc` (`GORTC_OPT=-O2`), once normally and once with `--atomic-refs`, which gives every
`ref` object the shared layout, and writes `../results/gortc_refcount.{txt,md}`. The table is in picoseconds per iteration.

| workload | what one iteration does |
|---|---|
| store | stores a handle into a struct field: one retain, one release of the old handle |
| sync | a `sync (writes x)` block that writes one field: a lock and an unlock for a shared object, nothing for a ref |
| alloc | `new` of a one-field object, then it goes out of scope |
| list | appends a node to a 1000-node list and walks it. The shared version needs a `sync` per node (the compiler requires it), so it also pays locks |

## Reading the result

- `--atomic-refs` makes the `ref` column equal the `shared` column in every workload that has no extra `sync` (store 7247 against 7239, alloc 4523
  against 4533), so the flag does what it says and any program can be measured both ways. It does not add `sync` blocks to source that has none, so
  the `list` row differs by exactly those locks (28.0 ns atomic counts only, 58.1 ns with the locks).
- The cost is the atomic read-modify-write: about 3.6 ns per retain or release here (7.2 ns for the pair). It is a per-core cost, not a contention
  cost. Nothing here has two threads touching one object, which is where a shared object gets much worse (see `rcmodel` and `docs/architecture/contention.md`).
- `alloc` and `list` on a `ref` pay for the smaller layout (a 4-byte count, free slots linked through the body): on the same day the compiler before it gave 1.1 ns and
  5.5 ns, against 1.7 ns and 6.5 ns now. The loop frees and reuses one slot, which is the worst case; binary-trees as a whole is about 3% slower and holds 41% less.
- A function argument that the callee only reads is lent without a count, so passing a handle costs nothing in either layout; `store` is the workload that
  shows the count traffic.

## Caveats

The CPU governor is `powersave` (the earlier rcmodel runs used `performance`), so absolute times are lower-clocked than they could be; the ratios are what to
read. One machine, one thread, `-O2` from gortc's C (no PGO, no LTO). The loops are written so that gcc cannot fold them away, which I checked by seeing
non-zero times; I did not read the assembly.
