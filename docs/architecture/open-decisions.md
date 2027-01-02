# Open decisions

Each item gives the alternatives, the trade-off and a recommended direction. A recommendation is not a decision: it is what to build first and test.

## D1. Where continuation lowering happens

- **At module compile.** Every function is lowered to the Level-0 convention; the module's C and object are final. *Pros:* fast incremental builds, no IR needed to link, predictable. *Cons:* no cross-module frame fusion.
- **At application link.** Modules ship IR only; lowering runs on the whole program. *Pros:* best optimisation. *Cons:* slow links, requires IR from every dependency, weak caching.
- **Both (recommended).** Lower at module compile. In optimised mode, re-lower only chains whose inlining or fusion changes them, using retained Tier C IR.

Recommendation: both, with module compile authoritative. Release a first compiler that does only module-level lowering.

## D2. Locals whose address a callee holds, and the lazy shape

The `lazy` strategy copies locals into a frame only on a park, which moves them. A pointer to a moved local dangles. With no borrow type (D18) the case is a raw pointer to a stack local; a `Ref<T>` is not affected, because it owns a count on a slot that never moves. See [suspension](suspension.md#locals-whose-address-a-callee-holds).

- **Frame-resident locals; the function uses eager frames** (recommended). Correct; loses the lazy saving for functions with address-held-across-park locals.
- **Pin the local's storage in the task arena.** The local is in the arena from the start, not the stack. Cheaper than a full frame; one more arena operation.
- **Forbid passing a local's address across a park.** Simple; too restrictive (`conn.recv(buf)`).

Recommendation: the first, then measure how many hot functions it affects. The toy benchmarks did not include this.

## D3. The minimum IR for cross-module optimisation

Alternatives: (a) full typed IR for all functions; (b) IR for functions under a size threshold and generic ones only; (c) author-marked inlinable functions only.

Recommendation: ship (b) by default as Tier B plus a size-limited Tier C, with the full IR as an option for libraries that want fusion. Measure size against build gain before deciding the default. Minimum requirements on any IR: explicit ownership operations, call-site effects, park points, cleanup scopes, source-independent.

## D4. Representing effects in public interfaces

Alternatives: (a) infer everything and export it (current plan); (b) require the author to declare the effect of public functions; (c) infer, and let the author optionally assert it.

(b) reintroduces colouring. (a) alone lets an implementation change ripple silently through dependants. Recommendation: (c) - an optional `[nopark]` assertion (see [suspension 1.1](suspension.md#11-attributes-yield-noyield-nopark)), plus tooling that prints the contract diff between versions, and a version policy that treats widening as breaking. Open: whether the attribute form should also replace the existing `parks` modifier (`extern fn[parks]`) and `extern blocking` (`extern fn[blocking]`) for consistency, and whether to allow `parks` on non-extern functions as a "may park" promise for stability.

## D5. Recursion and dynamic dispatch

Recursion: SCC fixed point; per-activation frames; depth-counter fallback to frames on the fast path (see suspension). Dispatch: declared bound, default `May`. Open: the depth limit, and recursion through interfaces where the bound is the only information. Recommendation as written on those pages; test with a recursive-descent parser handler and a visitor over a tree.

## D6. Generics: monomorphisation or shared code

Monomorphised: exact frames and effects, requires Tier B IR, code growth. Shared with dictionaries: no IR dependence, slower, hard to give generic frames a layout. Recommendation: monomorphise; revisit if code size hurts.

## D7. Can frame fusion work across separately compiled modules

It can only when the callee's IR is present (Tier C) at link time. It cannot at module compile. If the callee's module ships A+B only, fusion simply does not happen across it. Alternative: export a *fixed* frame layout for chosen functions so callers can embed them without IR. This freezes the layout (breaking ABI to change). Recommendation: fusion at link time from IR only; no fixed layouts. Measure the benefit before building it: the toy numbers suggest about a nanosecond per call.

## D8. Debugging, stack traces and profiling

A parked task's native stack is gone; the logical stack is the frame chain. Fusion, lazy frames and inlining make logical frames not correspond to physical ones.

- **Park-point tables in every module** (recommended): `(frame type, state) -> chain of logical frames with source locations`, as DWARF-style inline info. Tooling walks the frame chain for parked tasks, and the native stack plus the chain for running ones.
- Profilers sample the native stack and append the chain. Needs a runtime hook.
- Alternative: no maps; stack traces show only physical frames. Cheap, poor for diagnosing the "may park" chain which principle 10 demands tooling show.

## D9. Dynamic module loading and whole-program optimisation

Aggressive devirtualisation and fusion assume a closed world; plugins break it. Alternatives: no dynamic loading; open interfaces declared in build configuration; a runtime flag that turns off closed-world assumptions entirely. Recommendation: no dynamic loading in the first compiler; keep bound-based dispatch so it can be added with open interfaces declared in configuration.

## D10. Blocking FFI

Offload pool, dedicated thread, or run on worker. See the table in [dispatch](dispatch-and-ffi.md#blocking-foreign-calls). Recommendation: nonblocking where possible; `extern blocking` offload by default; watchdog diagnostics.

## D11. Versioning module compatibility and native caches

Format, ABI, contract hashes, cache keys as in [modules](modules.md#4-versioning-and-compatibility). Open: whether the compatibility policy is enforced by the compiler (refuse a minor-version consumer of a major-breaking producer) or only reported; how long caches live; reproducible builds and cache portability across machines.

## D12. Cancellation as a non-exception

Recommended: not in `throws`, not catchable, runs cleanups. Alternative: a catchable exception that must be rethrown. Interacts with the exception model (spec 10.7), and with child-vthread scopes.

## D13. Runaway non-parking code

**Decided by the author:** the compiler inserts slice checks only in functions marked `[yield]`, or in a type (`struct Parser[yield]`) or, once packages exist, a package whose default is `[yield]`. The innermost level wins: function, then type, then package. `[noyield]` overrides an enclosing default; `[nopark]` asserts that nothing parks. With no attribute nothing is inserted. Mechanism and rules: [suspension 1.1](suspension.md#11-attributes-yield-noyield-nopark). Loops add no effect by default, so the library-tagging burden an earlier default-on design carried is gone.

The price is that unmarked CPU-bound code can stall a worker and cannot be cancelled. Mitigations, all Direction: loop warnings with an advisory `loops` class in the module summary ([suspension 1.3](suspension.md#13-loop-warnings)), a watchdog diagnostic that reports a worker making no progress past a threshold and names the function it is in (it reports and does not interrupt), and the type-level (later package-level) default for CPU-heavy code. Open: the package notion itself, and whether the attribute spelling should be unified between functions and types.

Still open:

- **Overhead of a check** in a `[yield]` loop. Unmeasured; strip-mining and small-bound elision are expected to keep it low. Benchmark B13.
- **Slice unit.** An iteration counter (cheap, not time) against a timestamp or a flag set from another thread. Recommendation: counter, sized in iterations per check block; the watchdog flag later.
- **Lambdas** inheriting the enclosing function's setting.
- **Default revisited.** Whether checks should become the default later, once B13 and a real compiler show the cost and the ripple. The earlier design made them the default and was reversed before any implementation.
- **Interaction with the lazy shape.** A check is a park point inside a loop, so the loop's live values must be spillable; a loop with locals whose address a callee holds falls under [D2](#d2-locals-whose-address-a-callee-holds-and-the-lazy-shape) too.

## D14. Packages and imports

*Direction, following the Java folder convention; the details are open.* Every sample `.gort` file starts with `package name`.

- **Rule used in the samples.** A package is a folder. Its name is the folder path under the source root (`gort/`) with dots for slashes, so `gort/redis/` is `redis` and `gort/http/styles/cpp/` is `http.styles.cpp`. Every file in the folder starts with the same `package` line, and the compiler rejects a file whose package line does not match its folder. A package compiles to one `.smod` named after it. Declarations are visible across the files of a package with no import. `import other` names another package, so `import redis.types` inside `redis` is gone and `import runtime.leaves` became `import runtime`.
- **Package default.** `[yield]`, `[noyield]` or `[nopark]` is written on the package line, `package[yield] imaging`, and repeated on that line in every file of the folder. All files must state the identical line; a file that differs or omits it is an error. There is no special file. Alternatives: the attribute in one file only (hidden action at a distance, and one file becomes special), a `package-info`-style file (rejected), or in a build manifest (the setting is no longer visible in source). Recommendation: repeat it, since the repetition is a few tokens and keeps the setting visible wherever the code is read. Open: the compiler could instead infer the line from the folder and only require the attribute to be repeated.
- **Style variants.** `http/styles/{cpp,java,mixed}/server.gort` are now separate packages (`http.styles.cpp`, ...), each of one file, which `import http` and `import runtime`. They are alternatives and not compiled together.
- **Import granularity.** Whole package (used here), or named symbols (`import runtime.Conn`). Whole package is simpler; symbol imports give the contract hashes in `.smod` a natural unit, and they are already per symbol there. Recommendation: whole package at the source level.
- **Visibility.** What a package exports to others, and how encapsulated `sync` code (spec 7.2) is protected from being bypassed. Not specified yet.
- **Nesting.** Dots mean folder nesting. Whether a nested package can see its parent's declarations (Java: it cannot) is undecided; recommendation: it cannot.
- **Versions.** The `.smod` carries the package version ([modules](modules.md)); how a source tree states which version of an imported package it expects.

## D15. Growable arrays, relocation and stable references

*Direction, proposed by the author and not yet prototyped beyond the HTTP buffers.* A growable array can move its backing store when it grows. The rule that keeps every reference safe is that **no reference into a growable container is a raw address**.

- **Handle.** A growable container (`T[]`, string builder, map storage) is a small header that never moves: `{ptr, len, cap}` plus, when the container is shared, its lock word. Only the backing store behind `ptr` moves; growing updates `ptr` in place. This is the shape `Ref<T>` already has (an individually allocated object that stays put).
- **Interior references are `(handle, offset)`.** `&v[3]`, a slice, an iterator and a stored cursor name the container and a position. They cannot dangle, so `let r = &v[0]; v.push(x); use(r)` is legal and correct. This is the offsets rule of the HTTP prototype (a `Request` is a pair of offsets), applied by the compiler instead of the programmer.
- **Deref window.** The raw address exists only inside a window in which the compiler has loaded `ptr` and nothing can move the store.
    - *Shared container:* the window is the `sync` block (spec 7.3, R1 and R4). Growing needs `writes`; a reader holding the object under `reads` therefore excludes a grow.
    - *Unshared container:* no lock (R6). The window ends at any call whose mutation summary says it may grow the container, and at every park point. After that the compiler reloads `ptr`. Calls through interfaces, function values or foreign code are treated as may-grow.
- **Only growable containers get a handle (superseded in part by [D17](#d17-moving-objects-between-chunks-split-control-blocks-and-weak-promotion)).** Plain structs and objects were to be referenced directly, since indirection would cost locality and an allocation per object for no safety gain. D17 gives every `new T` object a never-moving control block anyway (it carries the counts), and proposes that the body behind it may move for memory reclamation, so the cost argument changes to one extra load.
- **Effect on D2.** No raw array address is frame-resident across a park (a locked window cannot span one, and an unlocked window ends at the park), so pointers into growable arrays do not force an eager frame. Borrows of other locals are still [D2](#d2-locals-whose-address-a-callee-holds-and-the-lazy-shape).
- **Contract.** The mutation summary in the `.smod` (modules.md, "Access and escape summaries") gains a `may-grow` bit per container parameter, so a caller can end its deref window exactly. Widening it is a breaking change.

Costs and open points:

- **One dependent load** of `ptr` per access outside a hoisted window. *Measured, micro-benchmark only* ([`handle.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/handle.md), B14): reloading on every access is not visible at `-O2` and equals a raw pointer when hoisted. At `-O3` a window that ends every iteration costs vectorisation (about 0.14 to 0.23 ns/element in L1), and a may-grow call in the loop costs the call (0.7 to 0.9 ns), not the reload. A second run with realistic bodies and a lock around every variant ([`handle_real.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/handle_real.md)) gives a typical loss of 1 to 3% (0.01 to 0.3 ns per element) over a raw pointer for bodies that do work, individual configurations up to about 10%, and up to +28% only for an almost-empty body with no lock (0.25 ns); the noise floor is up to 19% in a few cells because gcc compiled two identical loops differently. One machine, single thread, uncontended locks, synthetic windows, A third run, a mixed request on the C runtime with a lock-protected cache, a simulated database wait and growable-buffer rendering ([`mixed.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/mixed.md), B12), found the handle build within noise of a raw pointer in work per request, throughput and latency (0.5 to 3% run-to-run spread; worst case +2.1% for the pessimistic reload-at-every-access build). So what remains open is how often real windows end, which needs a compiler.
- **FFI.** C needs a stable address. An `extern` call takes a *pinned* pointer: the container is excluded from growing for the call. A library that retains the pointer needs a non-moving allocation (a fixed-capacity array or a dedicated virtual region), declared in the binding contract (spec 5.2).
- **Large arrays.** A dedicated virtual-address reservation grows in place, so its `ptr` never changes and its handle test is free. Whether to use one is the older question in [open questions](../open-questions.md); it becomes an optimisation under this rule, not a correctness requirement.
- **Precision of the may-grow summary.** A coarse summary ends windows too often. Start per container parameter; refine only if B-series results show it matters.
- **Stable identity beyond arrays.** For objects that other objects point to (graph nodes), use `Ref<T>`: it never moves.

## D16. Composition and interfaces instead of inheritance

*Direction, proposed by the author; no prototype.* A struct is built from other structs and interfaces. There is no class inheritance.

```
struct Dog: Animal with Body {
    fn name(): String { return "dog" }
}
```

- **`: Animal`** lists interfaces (the colon reads as in `x: T` and a generic bound `T: Animal`: Dog satisfies Animal). The struct must provide every function the interface requires. An interface may give default functions (behaviour, no data), so it can share code without sharing fields. A struct converts to any interface it implements. This is the only subtyping.
- **`with Body`** lists structs. Each is stored inline in the new struct, as a field, and its fields and functions are promoted, so `dog.feed(1.0)` forwards to the `Body`. Promotion is shorthand for writing the forwarding functions: no new type relation and no layout prefix rule, so no slicing. A plain field `body: Body` is not embedded and promotes nothing. Both parts are optional (`struct Dog: Animal`, `struct Dog with Body`, `struct Dog: Animal, Named with Body, Tail`). No keyword is reserved for it (`is` is left free for a possible type test).
- **No open recursion.** A function of `Body` that calls `feed` calls `Body.feed`, never a `Dog` override. Dynamic dispatch exists only at an interface call. A `Dog` function with the same name as a promoted one hides it for callers of `Dog` and does not change what `Body` does internally.
- **Why not class inheritance.** Open recursion turns every self-call into a dynamic call, and calls through interfaces compile against a declared effect bound (default may-park). That would degrade the may-park inference, the `[nopark]` and lock-body checks, and the access summaries the sharing rules use, program-wide. It is also where fragile-base-class bugs come from.
- **Fallback if examples need it:** a `sealed` single-inheritance base with `override`, where the compiler sees the whole hierarchy and can keep the effect precise.

Open points: the name of the inline field (`dog.body`?); clashes when two incorporated structs promote the same name (compile error until the author disambiguates); whether `with` may name an interface-typed field; `cleanup()` order (fields in reverse order of declaration, incorporated structs in the same order); how interface access modes (sharing, `sync`) are stated; and whether `: Animal` can be declared outside the struct (as Go and Rust allow) or only in its header.

## D17. Moving objects between chunks: split control blocks, and weak promotion

*Status: the split control block and the moving of bodies between chunks are **rejected for counted objects** by [D18](#d18-memory-model-values-handles-chunks-arrays-scopes-and-c-interop); the measurements below are the evidence. `weak.promote()` returning `Ref<T>?` stays.* *Direction, proposed by the author; unmeasured.* The finding that motivates it: long-lived objects scattered through shared chunks pin memory (Measured, [`group2.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/group2.md): 6 to 11x retained after a burst). Per-type arenas separate types, not lifetimes, so a type that mixes short and long lifetimes still pins chunks. Chunked arenas already let a type arena grow without moving anything; this decision is about shrinking.

- **Split.** The control block (strong and weak counts, metadata, a pointer to the body as `{chunk, offset}`) lives in one fixed-size control-block arena shared by all types, and never moves. `Ref<T>` and `WeakRef<T>` point at it. The body (the fields) stays in the type's chunked arena and may be moved to another chunk by copying it and updating the one pointer in the control block. No `Ref` or `WeakRef` changes, and counting never touches the body.
- **Lifetimes.** When the strong count reaches zero the body is destroyed (`cleanup()` runs) and its slot freed. The control block stays until the weak count is also zero. Today's layout (spec 3.3) keeps the whole slot until then, so a dead object with a lingering `WeakRef` pins its full size; after the split it pins only the control block (about 32 bytes). A `WeakRef` that is never dropped, for example in a long-lived cache, pins that block until its holder drops the entry; holders should drop an entry when promotion fails.
- **Weak promotion returns `Ref<T>?`** (null if the object is gone). Expiry is an expected result the caller must handle, as in Java's `WeakReference.get()`, Rust's `Weak::upgrade` and C++'s `weak_ptr::lock`. Both ways of keeping the data fail identically, because the object is already destroyed at strong zero, so holding the bytes would not avoid the failure. There is no implicit promotion and no `ExpiredReference` (spec 3.1).
- **When a move is safe.** An unshared object: between turns of its owning worker (scheduling is cooperative, so no raw address is live there). A shared mutable object: under `writes`, which excludes the `reads` holders. A shared immutable object: after a grace period, once every worker has passed a park or yield. An object passed to FFI is pinned (as in D15). A pointer held in a frame across a park (D2) holds a raw body address: either it blocks the move or it is stored as `(control block, offset)`.
- **A visible service, not magic (principle 10).** Compaction is a runtime service with a stated policy (evacuate chunks below an occupancy threshold), a bounded step per pass, and statistics. Whether it is on is a per-type choice.

Costs and open points:

- **One extra load** (`control block` then `body`) per dereference outside a hoisted window; B14 measured about 0 to 3% for such a load in realistic bodies, but not on pointer-heavy object graphs.
- **`new` becomes two allocations** (control block and body), which could roughly double its 5 to 10 ns. Types that do not opt in could keep the combined slot of 3.3; two layouts cost compiler complexity.
- **Allocation epoch in the control block (Direction).** The slot header has a 32-bit allocation epoch, packed into `meta` beside the worker index so the header does not grow and the layout is the same in every build. It is filled in only when age tracking is on (`--track-age`, implied by `--debug`), from a global epoch counter that a ticker advances (no clock read in `new`); otherwise it is 0, meaning unknown. Because release builds leave it empty, nothing in the runtime may depend on it: it is for age histograms and finding leaks. With D18 nothing moves, so there is no mover to use it.
- **Tiny objects** (about 16 bytes or less) gain little: the control block is a large fraction of the body. They could live inline in the control block.
- **Generations may become unnecessary** for object arenas: a `Ref` points at the control block, so validity comes from the counts, and the chunk-epoch fix for decommit (`group2.md`, section 7) would apply only to the control-block arena. Check before relying on it.
- **Measured, micro-benchmark only** ([`split.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/split.md), B15; single thread, hand-written C):
    - *Time (loss).* `new` is 9 to 45% slower, a free 58 to 135% slower, a free-plus-allocate pair about 2x. A dereference through the control block is 13 to 97% slower for independent reads and **75 to 174% slower on a pointer chase** (two cache lines in two arenas). This is much more than the D15 header (0 to 3%), which sits next to its array.
    - *Memory (gain).* Dead objects held by a `WeakRef`: 157 MB falls to 50 MB (64 B bodies), 263 MB to 25 MB (256 B). After a burst leaving 1% scattered survivors: 44 MB with moving, 70 MB with page release only, 157 MB with nothing. At 10% survivors only moving helps (64 MB against 157 MB).
    - *Memory (cost).* A live object is 96 B against 80 B for a 64 B body (+22% on a full heap), and the control blocks of scattered survivors stay pinned (about 24 B each), which is the floor of the 44 MB.
    - *When it pays.* Not when objects die roughly in allocation order (nothing is retained and the split is pure cost); for types with mixed lifetimes and for long-lived `WeakRef`s.
- **Measured, a whole service** ([`service_split.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/service_split.md), the mixed-request service with a cache of `Ref<User>` objects):
    - *Time (loss).* Work per request +4 to +12% with one worker and +6 to +27% with four; throughput -2 to -10% (one worker) and -16 to -21% (four) where requests are served from the cache; no difference where the service waits on its database. With four workers the longer critical section (a second dependent miss inside `sync`) raises failed lock attempts per request from 3.9 to 7.0.
    - *Memory.* Steady state is 14 to 17% larger. After 90% of the cache is evicted at random and traffic narrows, only moving returns memory: 44 MB resident at the end against 54 MB for the combined layout and 63 MB for the split without the mover.
    - *Moving while the service runs.* Readers exist only inside `sync`, so a move takes `writes` on the cache lock for one chunk at a time (longest hold 48 us); no grace period or epoch tracking is needed. 54,000 bodies cost 48 ms of mover CPU and about 7% of the workers' throughput while it ran.
- **Measured, sharded locks and clone-on-hit** ([`b12_ref.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/b12_ref.md), the same service with 16 cache locks and a hit that clones the `Ref` and reads the body after leaving the lock):
    - *Time (loss).* Most of the four-worker loss above came from the single lock. With 16 locks the split costs +4 to +10% work per request over the combined layout (one worker: +7 to +10%) and 0 to -8% throughput; failed lock attempts per request fall from 6.3 to 0.15. The remaining cost is the second dependent cache miss per hit (about 35 ns).
    - *Clone-on-hit* is not measurably slower for the combined layout and 0 to 1.5% cheaper for the split (a shorter critical section). With half the requests on 1,000 hot users the atomic count updates cost about 5 ns per request.
    - *Moving with clones.* A move takes every shard lock and skips a chunk if any of its objects has `strong > 1` or is held by a request alone. The flush scenario still ends at 49 MB resident against 63 MB (split without the mover) and 54 MB (combined); 1 of 330 chunks was skipped, because a request holds its clone only across a non-parking render. A Ref held across a park (D2) would pin chunks far more often: not measured.
- **Measured, a Ref held across a park and Refs held for good** ([`hold.md`](https://github.com/johnjoeallen/gort/blob/main/bench/results/hold.md)):
    - *Held across a park* (100 us to 10 ms after every hit): no cost in steady state, and the mover recovers the same memory (35 MB resident at the end against 63 MB without it) while wasting up to about 78% of its attempts on pinned chunks.
    - *Held for good* (a Ref stored somewhere long-lived): with 0.1% of hits keeping their Ref the mover recovers 9 MB instead of 14 MB (54 MB at the end, against 49 MB without stashing and 63 MB with no mover), and at 1% nothing, because a scattered pin blocks its whole chunk. The mover is all-or-nothing per chunk; moving only the unpinned bodies was not tried.
    - *For D2.* A Ref held across a park needs no special rule for moving; a stored Ref is the case that defeats it.
- **Consequence for the direction.** Page-level release of free pages costs nothing at dereference and gets most of the gain at 1% survivors, so it comes first. The split is opt-in per type (the fixed combined slot stays the default), aimed at mixed-lifetime types and `WeakRef` targets. Not measured: moving only the unpinned bodies of a pinned chunk, concentrated (rather than random) long-lived Refs, mutable shared objects, a single very hot object, and a service with real sockets.


## D18. Memory model: values, handles, chunks, arrays, scopes and C interop

*Direction, decided by the author in a design review of the memory-model concept (`Gort Memory Model: Concept`) and the discussion after it. Items marked **Open** are not decided. Costs are from the B15 and B12 runs unless stated; nothing here is implemented. This section was consolidated from decisions first recorded one at a time; where it differs from an earlier wording, this text wins (a control block on every `new` object; a field is a scalar, a handle or an inline struct value; no language-level hoisting).*

**1. Values and handles.**

- A **scalar** is a plain value: integers, floats, `bool`, `Duration`, `Instant` and the like.
- A **handle** is a counted reference: `Ref<T>`, `WeakRef<T>`, `String`, `Array<T>`. **Every handle owns a count.** A copy or a pass increments it; a drop (scope exit, reassignment, container removal) decrements it. There is no count-less reference that can be named or stored, and no `T&`; the one unnamed exception is a method's receiver place (item 1, struct values). A `Ref<T>` always keeps its slot alive, so it cannot dangle, and a slot never moves, so a `Ref` needs no frame-residency rule across a park. The cost is one increment and one decrement per pass or copy (non-atomic when unshared, item 7); unmeasured.
- **A field is a scalar, a handle or a struct value (decided; reverses the earlier "scalar or handle" rule).** A field whose type is a struct and is not wrapped in `Ref` is stored **inline** in its container: `Line { a: Point, b: Point }` is one body holding both points, with no separate allocation, control block or pointer chase. A field written `Ref<Point>` is a handle to a separate counted object with its own identity. The programmer chooses by what is written, as for locals and parameters. Inline nested values make the container's body (and so its chunk unit) larger, they have no identity of their own (no `Ref` can name `line.a`; `Ref<Point> p = line.a` is a copy into a new object), and they are locked with their owner (a write to `line.a.x` needs the block of the owner, as for an array element). Which fields should stay `Ref` is a per-field choice: a field that other holders share, or that has identity, is a `Ref`; a part that the container exclusively owns is inline. Library containers (`Map`, `OrderedSet`) and `String` and `Array` are handles, so `Store.entries` stays a `Ref<Map<...>>`.
- A **counted object** has its counts and metadata in a **control block that is not inline in the chunk**: an object chunk has a control section ahead of its bodies (item 11), and `Array` runs live in a different kind of chunk (item 3), so a header inside each body is not needed and runs stay flat. A `new` that is never converted to a `Ref` is a **bare body** in a chunk of its type; one that may be converted is allocated with its control block (item 5). The body never moves. **Where the control block lives is open (item 11);** the working decision is a control section in the same chunk, ahead of the body section, so a `Ref` stays a direct address and runs stay flat.
- A **struct body without a control block** exists in four places only: as the body of a counted object, as an inline field of another struct body, as an element of an `Array<S>` run (item 3), and as a local on the stack. `a[i]` of an `Array<Customer>` is a `Customer`, not a `Ref<Customer>`, and no `Ref` can name one element. An `Array<Ref<Customer>>` is a run of handles to separately allocated objects that happen to be `Customer`.
- **Struct values (decided; direction from the author, the two marked *recommended* are the model's proposals).** `Ref<>` and `Array<>` are language elements, not library generics, so the compiler knows what an `Array<Point>` is. A struct with no `Ref` around it is a **value**: it can be a local, a parameter, a return, an `Array<S>` element or the body of a counted object, and it is **passed and assigned by value**.
    - `Point` to `Point` copies the body. `Ref<Point>` to `Point` copies the body out. `Point` to `Ref<Point>` allocates a new counted object and copies the body in; this should require an explicit `new` so the allocation is visible (*recommended*).
    - The copy is **field by field and recursive through inline values**, generated by the compiler: scalars are copied, each handle field (at any inline depth) is copied and takes a count, and dropping the copy releases it; the objects behind handles are not copied. A value cannot contain itself by value, so the copy is finite; cycles go through a handle. A struct with many handle fields is costly to copy, so large ones should be passed as `Ref<T>`; the last use of a local may be moved without count operations (an optimisation).
    - Copying out of a shared object reads every field, so it follows sharing.md R1 (`sync` if any field is mutable). `a[i]` is a **place**, not a copy: `a[i].x = 3` writes in the array, and a copy is made only when it is assigned to a local (`let q = a[i]`; changing `q` does not change the array).
    - **`==` on values compares state (decided).** Two struct values are equal when their fields are equal, recursively through inline values; this is also what makes a value usable as a `Map` key (equality and hash are derived). `==` on `Ref<T>` compares identity. Open points are in item 11: how a handle field inside a value compares, how floats compare, and the syntax for comparing the bodies behind two `Ref`s.
    - **A method's `self` is a place** (the body itself), so one method serves `Ref<Point>`, `Array<Point>` and `Array<Ref<Point>>` callers with the same call syntax: `r.move(1)`, `a[i].move(1)`, `b[i].move(1)`. `self` cannot be named as a type, stored, returned or captured; every conversion to something storable (`Ref<Point> q = self`, `return self`) is a copy. This is the only borrow in the language and it is call-scoped. Ordinary parameters stay semantic copies; the compiler may pass them by pointer when the callee never writes them, which is not observable.
    - Mutating `self` needs the same block as any write: the lock of the `Ref` for a `Ref<Point>`, the lock of the array for an element of `Array<Point>` (an element has no identity of its own).
    - **Validity of `self`:** a `Ref` receiver is held by the caller's count; a fixed or bounded array's run never moves; a **growable** array's element is **pinned** for the call (a pin count in the control block, growing a pinned array throws), and the compiler omits the pin when the summaries show the callee cannot reach that array (*recommended*, open to the author).

**2. Chunks and arenas.**

- **Per-type arenas of chunks. A chunk is a single type** (the type of its arena) and holds only payload: no header, no boundary tags, no free-list links in freed blocks. Everything that manages a chunk is **external**: a descriptor (base, size, live count, free-space map) in a table that never moves, found from an address by masking it to the chunk's aligned base. The free-space map is a bitmap whose unit is the type's own size; a run of `n` adjacent elements is `n` adjacent free bits, found by a word-at-a-time run search. The size of a block is not stored in the chunk: an object's is its type's, an array's is `cap` in its control block.
- **No object or array body moves between chunks, and the arena never moves.** This rejects D17's split control block and its mover. What D17 measured is the reason: the split cost +4 to +10% work per request with sharded locks (+6 to +27% with one lock), made a steady-state service 14 to 17% larger, and a pointer chase through two cache lines 75 to 174% slower; it recovered memory only after a burst. Returning memory to the OS is left to page-level release of free pages. The cost accepted: a dead object that a `WeakRef` still names keeps its whole slot until the weak count reaches zero (INV-8).
- **Arrays larger than a chunk** get a dedicated oversize chunk. A bounded or fixed-length array gets exactly its run; a growable one gets its run plus headroom (size undecided). An oversize chunk holds one array and is returned whole. Arrays are never split across chunks.
- **Open:** a summary level over the bitmap so a run search does not scan a full chunk; the cost of the extra cache line an allocate or free touches (unmeasured); the hot and cold split of the control block from the body (unmeasured).

**3. Arrays.**

- **There are no bare native arrays; every array is an `Array`.** An array's control block (counts, absolute pointer to the elements, `len`, `cap`) lives outside the object arenas, in a slab of control blocks that never moves. There is **one control block layout** for every array. The elements are a **contiguous run** in an **array chunk** of the element type, a different chunk format from an object chunk (bodies only, no control section, slot count in the header; decided). A run that is large, or does not fit the free space of the current array chunk, gets its own chunk of the right size. The control block stays external because elements move when an array grows. Elements carry no per-element control block (a control block per element was rejected: 16 bytes each, 17x for `u8`, 5x for `i32`, no SIMD). An array of handles releases them when it is dropped or an element is removed.
- **Three declarations:**
    - `Array<type[size]> x = new Array<type>` is **bounded**: capacity `size`, length 0; you can add up to `size` elements and no more. Its run is allocated up front and never moves.
    - `Array<type> x = new type[size]` is **fixed length**: length `size`, elements set to the type's default value. Its run never moves.
    - `Array<type[]> x = new Array<type>` is **growable**. When it outgrows its run it is reallocated to a larger run (a whole number of blocks; block size undecided), copied, and the control block's pointer is updated; no `Ref` to the array changes. This is the only movement of payload between chunks, and the program caused it. A growable array is never chained: its elements are always one contiguous run.
    - `Array<> x = new type[size]` infers the element type. `size` is any runtime value, not a compile-time constant. A fixed-length array and a bounded array are the same type to a callee.
- **Bounds checks apply to every array**; an index outside `0..len`, or adding past a bounded array's capacity, is a **runtime exception**.
- The array type is written `Array<u8>`; `u8[]` in earlier examples was migrated to it, and array literals (`[]`) and constructors (`Row[]`, `T?[](n)`) are not yet migrated.
- **Open:** whether an array handle is counted and shared by reference or an owned value; whether a growable array converts to a fixed one without a copy (a "frozen" array); the block-size policy; whether array blocks are ever compacted; what a slice `buf[..n]` is (a view with its own control block that counts the parent, or a copy as for a `String` substring); the cost of a stack buffer being an `Array` rather than a raw buffer (B17).

**4. `String`.** `String` is a language type that behaves like an **immutable `Ref<Array<u8>>`**: it is reference counted and its bytes never change, so copying or passing one is a count operation, reading one needs no `sync` block, and it can be shared across workers freely. It is written `String`. A byte array is not a string. A string literal `"..."` is stored in a **permanent block**, and a `String` is created that refers to it; that `String` is counted like any other, but its count reaching zero does **not** free the permanent block. A **substring is a copy** out of the parent: new bytes, no count on the parent, so a small substring never keeps a large parent alive. **Open:** the permanent-block layout and how the `String`'s control block marks it as not freeable.

**5. `new`, locals and scope exit.**

- Simple locals (scalars, struct bodies) live on the data stack and are reclaimed at scope exit (spec 4.1). A local that owns counts (any handle) **releases them when it is cleaned up**: every exit path (return, error, exception, cancellation) runs the drop in reverse order of declaration.
- **A `new` is either scope-owned or counted, decided statically at the site (decided; replaces the lazy promotion in an earlier draft).** The compiler looks at every use of the value in the function. If the value is **ever converted to a `Ref` on any path**, the site allocates a **counted object** at once and the scope holds it in an injected `Ref`; in the generated code the plain variable simply is that `Ref`. Otherwise the site is **scope-owned**: a bare body with no control block and no counts, freed at scope exit on every exit path. Field access, a method call (`self` is a place, item 1) and copying it out as a value are not conversions.
    - **Conversions:** assignment to a `Ref<X>`, passing it to a `Ref<X>` parameter, returning it as `Ref<X>`, storing it into longer-lived storage, capturing it, converting it to an interface value, `spawn`.
    - In `Ref<X> x = new X(...)` the explicit `Ref` takes the place of the injected one. In `a = new X(...)` followed by `Ref<X> x = a`, `a` is the injected `Ref` and `x` a copy (count 2); both are locals and drop at scope exit, so the object does not outlive the scope. `return a` where the return type is `Ref<X>` moves the injected `Ref` out, so the object outlives the scope. An object outlives its scope exactly when some other holder still has a count at exit.
- **The decision is local to the function.** It depends only on the function's own text and on parameter and return types in signatures, not on any escape summary, so it works across separately compiled modules. It is **conservative**: a conversion on a rarely taken branch makes the site counted for every execution. The compiler should report "counted because of line N" so the cost is visible, and the programmer can always write the `Ref` explicitly.
- **Mechanics.** A scope-owned object is a bare body in a stack frame (small, fixed size) or in a chunk, with nothing reserved for a header. A counted object is allocated with its control block at the site; where the control block lives is open (item 11). The cleanup list is a static drop sequence with no runtime state, because each loop iteration is its own scope.
- **An object in a stack frame can never be named by a `Ref`** (decided): only scope-owned sites are placed in a frame, and a site that may be converted is counted from allocation.
- The concept's frame-exit promotion (copy a payload that something else still holds into a shared chunk) is **rejected**: it needs a payload move, so a wrong inference cannot be repaired afterwards. The static decision above moves nothing: a wrong guess costs a control block, never a dangling pointer.

**6. Escape direction.**

- Passing a local down to a callee, including as an out parameter, does not make it escape: the callee is shorter-lived. A `Ref` argument still takes and releases a count.
- Storing a value into storage the caller supplied does escape: that storage is longer-lived.
- A callee that stores a new object into a container it was passed allocates the object shared, without knowing whether the container is local. Shared is always safe.
- A value that flows to a return, or into a parameter's contents, is allocated shared up front.
- A shared or longer-lived object never holds a reference to a local (the concept's INV-7): a store of a local into one is rejected, or the local is published first (sharing.md R5).

**7. Counts.** Counts on an unshared object may be non-atomic. They are atomic when the object's type is shared: sharedness is fixed at construction and selects the layout at compile time (sharing.md R5, R6), so there is no flag and no conversion. Spec Phase 1 starts with atomic counts everywhere; this is the later optimisation. The saving is unmeasured.

**8. Access and pointers.**

- **Shared objects:** a dereference is allowed only inside a `sync` block, which cannot contain a parking call (sharing.md R1, R4). No exceptions.
- **Unshared objects** need no block for access, and **there is no language-level hoisting (decided).** Every access goes through the `Ref`, field or container: `a.b.c` is a load per hop. A call that removes an object from its container is therefore safe, because the next access sees the container's new state and nothing caches the old address. The injected `Ref` that earlier drafts used for a hoisted dereference through a container or field is gone, with the borrow rules it needed.
- **An optimisation, not a rule:** the compiler may keep a pointer in a register over a stretch of code where it proves no call can drop the object, grow its array or park. This is invisible to the program and needs no `Ref`. An `Array<T[]>` base pointer is reloaded after a call that may grow it (the D15 may-grow summary); a park does not invalidate a pointer into an unshared container, because no other virtual thread can reach it.
- **`deref()` is unsafe.** It yields a raw pointer that the checker does not track: it can dangle after a drop, a reassignment, a may-grow call or a park, and the program is responsible. `deref()` may be called only inside an **`unsafe` block**; there is **no `unsafe` function**. It is **not allowed on a shared object outside `sync`**, even inside `unsafe`.
- **Exception: a raw pointer to a stack local across a park.** Under the lazy frame shape the park moves the local into a frame, so the pointer dangles. That is [D2](#d2-locals-whose-address-a-callee-holds-and-the-lazy-shape): the function uses an eager frame, or the local is pinned in the task arena. A `Ref` is not affected.

**9. Dispatch.** Gort has no virtual dispatch on struct functions, no inheritance and no open recursion (D16); a call is dynamic only at an interface call or a function value. A direct call has an exact escape and effect summary. An interface or function-value call takes the join of its possible targets' summaries, or a conservative summary (arguments escape, bound may-park) when the target set is not known (separate compilation, dynamic loading, D5, D9). **Open:** whether the compiler may join over every implementation it can see in one application link (closed world), or always uses the conservative summary.

**10. Passing data to C.**

- **Everything passed to C is a copy in standard dynamic storage, of a C-compatible type (decided).** The Gort object itself is never handed to C. The copy comes from a dedicated allocator over the normal C runtime heap (`malloc`) and is **freed at the end of the enclosing scope** unless a `retained` parameter took it. The types that cross are C-compatible only: scalars, C-layout structs of them, raw pointers and sizes. A `Ref`, `Array`, `String`, `WeakRef` or any other handle cannot be a parameter or a field of a C-visible struct; the compiler converts at the call (a `String` to a NUL-terminated `char *` copy; an `Array<T>` of scalars to a copy of its block) or rejects the call.
- **No size is passed with an array's block.** If the C function takes a length, the developer passes it (`c_crc32(buf, buf.len())`).
- **`retained` (decided).** An `extern` parameter may be declared `retained`: C keeps the pointer after the call. That buffer is not freed at scope exit; C owns it, and the program releases it through the library's API.
- The copy does **not** make the call safe. C can write past the end of what it was given and cause a memory error. The `extern` declaration is a promise, as it is for parking (sharing.md R8), and the call is in an unsafe context. This keeps C-visible memory out of the arenas and lets C-side `free` conventions work.
- **Open:** the cost of the copy and the C-heap allocation per call against pinning (unmeasured; a small-buffer fast path is possible); how an `extern` declaration states the size of a buffer it takes, so a bounds check can be placed on the Gort side.

**11. Open, in one list.**

- **Equality of values (item 1).** A handle field inside a value: compare by identity (same object) or by the state behind it? Recommended: identity, except `String`, which compares by content because it is immutable. Floats: `NaN != NaN` would make a value unequal to itself, so compare bitwise or define it. Syntax for comparing the bodies behind two `Ref`s.
- **Struct values (item 1).** Decided: parameters and returns of struct type are values passed by copy, so `Command`, `Scan`, `Line` and `Payload` stay as written. Still open: whether `Point` to `Ref<Point>` always needs an explicit `new`; the growable-array pin; a lint for a local copy that is mutated and then dropped; whether a value method may be declared to take a copy of `self` instead of the place.
- **Locking.** Whether `sync (reads store)` covers the objects the `Store` holds by `Ref`, or each mutable object has its own lock and is named in its own block. This is the largest open item for the programmer; the `sharing.md` examples assume the second (`sync(m)`).
- **Where a counted object's control block lives: in the chunk, as a control section ahead of the body section (D), as the working decision; measurement pending (B18).** A chunk is one allocation, one type: `[chunk header][control section: N entries][body section: N slots]`. N is fixed per type, so the body section starts at a per-type constant offset. A `Ref` stays a **direct address of the body** (no extra load per dereference). The control entry is found by arithmetic: mask the address to the aligned chunk base, `index = (addr - base - body_offset) / size` (a shift or a reciprocal multiply), `entry = base + control_offset + index * entry_size`. Bodies stay contiguous because the entries are a separate section, so `Array` runs are flat as before; an array's entry is indexed by the first slot of its run. The two halves are one allocation, released together. The entry holds the strong count, the weak count and flags, about 8 bytes, with the lock word out of line (waiters in a table keyed by address; sizing still to decide). **No per-slot generation (decided): a slot is not reused while its weak count is above zero.** The body is destroyed when the strong count reaches zero, but the slot and its entry stay reserved until the last `WeakRef` is gone, so a `WeakRef` needs only a strong-count check to promote. Cost: a long-lived `WeakRef` pins a slot (a body-sized hole), and count operations touch a second cache line and pay the index arithmetic. Scope-owned bare bodies are not allocated in these chunks (frames, or chunks without a control section), so they waste no entries. This replaces the earlier external-slab layout (B, a control block per object with a body pointer), which cost one extra load per dereference (the B15 pointer-chase cost, 75 to 174% slower in that microbenchmark); B and a separate parallel control chunk (C) are the fallbacks. **Not final until measured (B18).**
- **Chunk size and runs (decided).** A chunk starts at **64 KB**; a dynamic size later is invisible to the programmer. A **large run, or a run that does not fit the free space of the current chunk, gets its own chunk of an appropriate size**. The **chunk header holds the slot count**. A **growable array that outgrows its run allocates a larger chunk** and reallocates in blocks. **Decided:** mask-to-base works because a `Ref` only ever points into a standard 64 KB chunk and own-size chunks hold only array runs (there is no `T&`; an element copied into a `Ref` is a new counted object). **Open:** **Decided:** array chunks are a different format from object chunks (no control section, so no per-element waste, which would be 8x for `Array<u8>`), and an array's control block stays external in the slab because its elements move when it grows. This supersedes items 2 and 3 where they say a chunk holds arrays and objects together or that there are no special array chunks. **No per-array header (decided):** a header before each run would misalign the elements (alignment, SIMD) and would not be a whole number of slots in the free bitmap; a run's size is already `cap` in its external control block. Bookkeeping is per chunk, not per array. **Per-chunk bookkeeping (decided): one small chunk header at the base, padded to the maximum alignment (64 bytes), the same format for object chunks and array chunks;** it holds the kind, slot count, live count and the free bitmap, and the external descriptor table of item 2 is not used. **Small arrays (decided): one shared array chunk per element type;** a run is found by a bitmap run search, and a new array chunk is added when no run fits (fragmentation is the cost, to be measured). **Growth (decided):** when a growable array outgrows its run it allocates a larger run, copies, updates the pointer in its control block and **frees the old run at once**; growing a pinned array throws (item 1), so no method holds a reference into the old run. **Bitmap size:** it grows with the slot count (1 bit per element, 8 KB for 1-byte elements in 64 KB), so the header is 64 bytes plus the bitmap and the first body slot follows, aligned; still one format.
- Counted against owned array handles; frozen conversion; block-size policy; compaction; slices; stack buffers (item 3).
- Permanent-block layout (item 4).
- Closed-world dispatch join (item 9); C buffer sizes and the copy cost (item 10).
- Summary level, descriptor cache line, hot and cold header split (item 2).

**12. To measure.** Non-atomic against atomic counts on a shared-nothing path; a plain per-access load against a count-and-load (B14, B16); readers dereferencing while another thread assigns `Ref`s (false sharing), with the counts on a separate cache line from the body as a switchable layout; stack against arena placement for short-lived `new` objects; the copy cost of a value with handle fields at depth, and inline nesting against a `Ref` field for the Redis and HTTP structs (B17); fixed `Array<T>` run allocation against a general allocator; the cost of two allocations per array. The extra load of an external control block against a direct address, with no mover (B18). See B16, B17 and B18 in [benchmarks](benchmarks.md).

## D19. Aspects: compile-time weaving

*Direction. First slice built in `gortc/src/weave.rs` (a syntax-tree rewrite before type checking; tests in `gortc/tests/aspect`): annotations, `aspect`, the five advice kinds, `<R>` bound per target by substitution, `@order` among `@around` advice, glob and annotation pointcuts, `--notes`. Not built: real generic targets, `@order` across kinds, out-of-line methods, `@inside`; an `@after` that follows a throwing `@afterReturning` runs twice.* Cross-cutting behaviour is written once as an `aspect` and woven into function and method executions by `gortc`. The spec is section 9a of `gort-design.md`.

```
aspect Tracing {
    @around(@http.traced)
    fn trace<R>(jp: JoinPoint<R>): R throws Exception {
        let t = Instant.now()
        let r = jp.proceed()
        log.info(jp.name + " took " + (Instant.now() - t))
        return r
    }
}

@http.traced fn handle(req: Request): Response throws Exception { ... }
```

Woven shape (what the compiler emits; a direct call, no indirection):

```
Response http_handle(Request req) {            // the woven entry point
    gort_instant t = tracing_trace_before(&jp_handle);
    Response r = http_handle__orig(req);       // proceed()
    tracing_trace_after(&jp_handle, t);
    return r;
}
```

- **Weaving, not proxies.** A proxy (decorator struct per interface) covers only interface calls and puts an indirect call on the hot path. Weaving covers plain functions, and an unadvised function is byte-for-byte unchanged.
- **Pointcuts are fully qualified.** `@around(@http.traced)` names the annotation by its package path, so a pointcut resolves the same way from any file and a bare `@traced` can never match a different package's annotation. Globs are qualified too (`http.*`).
- **Advice is generic in the result type.** An `@around` advice declares `<R>` and takes `JoinPoint<R>`, returning `R`; it never fixes the intercepted function's return type. The weaver instantiates the advice once per matched target (`R = Response`, `R = i64`, `R = unit` for a function returning nothing), which fits C generation and keeps the woven call direct. A bound (`<R: Ref<Resp>>`) narrows what the advice can match, and a matched target that violates the bound is a compile error at the weave site. `@before`, `@after` and `@afterReturning` return nothing and need no type parameter (`@afterReturning` receives the result as `R`).
- **Generic targets.** Advice on a generic function is woven per monomorphisation: each instantiation of the target gets its own wrapper, and the advice's `R` is bound from that instantiation's concrete result type (`@http.traced fn first<T>(xs: List<T>): T` woven at `T = i64` gives `R = i64`). Nothing is woven for an instantiation that is never built, so an unused generic target costs nothing. `--notes` lists each woven instantiation separately.
- **Not a pointcut language.** AspectJ-style expressions are a large design and checking surface. v1 matches by fully qualified annotation or a package/name glob, which is enough for handlers.
- **Where it runs in the compiler.** After name resolution and typing, before `compute_effects` and `share.rs`, so the effect, `throws`, `sync` and borrow checks all see the woven code. Weaving never bypasses a check.
- **Effects.** A function's effect is the union of its own and its advice's. Advice that may park is rejected on `fn[nopark]` targets; advice on `cleanup()` must neither park nor throw.
- **`throws`.** Advice must declare what it throws. `@afterThrowing` observes; only `@around` may swallow, and only if the result type allows.
- **Borrows.** Arguments are lent to advice under the existing borrow rule. Advice that keeps an argument takes a counted handle or is rejected.
- **`sync`.** Advice wraps the whole call, outside the target's own `sync` body, so advice never parks under a lock. An `@inside` variant is deferred.
- **Visibility.** `gortc --notes` lists each woven join point and the advice applied to it (principle 10).

Open: advice on functions in other packages (the `.smod` must mark a function advised, and adding advice changes its contract hash and effect summary: see [modules](modules.md)); advice on `extern` calls; field join points; whether `proceed()` must be called exactly once (a lint is proposed).

## D20. Region types: a one-type arena that is freed whole

*Status: scope syntax, trap on a cross-region store and no strings or arrays in v1 are decided; slices 1 to 3 are built (parser, closed-type and by-value checks, the `region { }` block, the region runtime in `gort_rt0.h`, codegen of holds and uncounted internal fields, the same-region check, tests); a region may hold objects of several region struct types, which the one-type rule did not need; borrowed reads without a hold are built (`elide_region_holds` in `sema.rs`: a never-reassigned, non-escaping local that is a field read of a borrowed parameter or of another such local takes and releases no hold; `bintrees` 70 -> 55 ms). `http-mid` has no use for region structs today: a request allocates one or two struct objects and about 35 arrays and strings, which v1 region structs cannot hold. Prototype: `bench/goose/bintrees_region.c` (hand-written C): `bintrees` 140 ms -> 70 ms with the holds gortc emits today, 40 ms when borrowed reads take no hold (C++ and Rust vector arenas: 40 ms; Goose: 20 ms). Not built in gortc.*

**Problem.** A counted `ref` per node pays a count update on every copy and a release-and-free per node when a structure dies. For a structure that is built, used and dropped as a whole (a tree, a parse result, a request's data) that is most of its cost. D18's per-type chunks cut the allocation; they cannot free a structure in one step, because any node may be held from elsewhere and may have a destructor.

**Idea.** A *region type* is a struct declared `region struct`. Its objects live in a *region*: a set of 64 KB-aligned, payload-only chunks that belong to one region value. Fields that point at the same type are **internal refs and are uncounted**. The region keeps **one count of the holds that are not such fields** (locals, results, parameters kept past a call, fields of other types). The hold that takes the count to 0 frees the region: its chunk list is spliced onto a cache in O(1); nothing walks the nodes. This is safe only because nothing in a region can be reached except through a counted hold or from inside, and nothing is destructed.

**Declaration and use (proposal).**
```
region struct Node { l: ref Node?, r: ref Node?, v: i64 }     // fields: scalars and refs to Node only
fn treeCheck(depth: usize): i64 {
    region {                                         // makes a region for Node; `new Node` inside (dynamic extent) allocates in it
        ref Node root = make(depth)                  // a counted hold on the region
        return check(root)
    }                                                // scope exit releases the hold; the last hold frees the region
}
```
`make` and `check` are unchanged. The handle type is `ref Node` as now; whether a handle is a region handle is a property of the *type*, fixed at declaration (as sharedness is in D18), so no runtime flag exists.

**Rules the compiler enforces** (all in `sema.rs` / `share.rs`; errors unless stated).
1. **Closed types.** A region struct has no `cleanup()`, no `WeakRef`, no `String`, `Array` or other handle field, and no field of a `shared`, `sync` or `extern` type. Its fields are scalars, value structs of scalars, and refs to itself. (v1; arrays and strings need destructors, which defeat the O(1) free.)
2. **One thread.** A region handle is always `ref`: `Ref<Node>` and `shared Node` are errors, a region struct is not used by value (`Node` as a parameter, field, local or array element is an error: write `ref Node`), and the existing plain-ref rule already stops a `ref` going to a spawned closure. `sync` on a region object is accepted and takes no lock, as for any `ref`.
3. **Internal refs do not escape uncounted.** (A code generation property, not a sema error: reading a field into a local is a counted hold by construction.) A field read yields a counted hold when it is bound to a local, passed as an argument that is kept, returned, captured, or stored anywhere that is not a field of the same region type. The internal form cannot be written as a type. Reading a field to lend it straight on (`check(n.l)`) or to test it takes no hold if the value does not outlive the statement (this is the 70 -> 40 ms difference; it reuses `escapes()` / the borrowed table).
4. **Stores into a field.** `n.l = x` and `new Node { l: x }` need `x` to be in the same region as `n`. A static type cannot prove it, so the generated store compares the two chunk headers' region pointers (mask the address, load, compare) and traps on a mismatch with a message naming both sites. A later version may copy `x` into the right region instead.
5. **Conversions.** A region handle does not convert to or from `Ref<T>` / `shared` handles; `Array<Node>` of a region type is not allowed in v1.
6. **`new` needs a region.** A `new Node` executed with no region scope in its dynamic extent traps (compile-time warning where the call graph shows it). The scope is `region { }`; a function may declare `region fn` to say it needs a caller's region (noted by `--notes`).
7. **Exceptions.** Holds are released on unwinding like any local; a region survives an exception for as long as a hold does.

**Mechanics.**
- *Layout:* a chunk is `[16 B header {region*, next}][4095 nodes of the type's size]`, 64 KB-aligned; the handle is the body address; no per-object count, no lock word. A run of n bodies in a chunk is a plain `T[n]` for C.
- *Hold:* `region_of(h) = ((Chunk*)(h & ~0xFFFF))->region`; a hold is `region->count++`, a release is `if (--region->count == 0) region_free(region)`.
- *Free:* splice `head..tail` onto a thread-local chunk cache. The leak counter at exit counts live regions, not objects. ASan builds poison freed chunks.
- *Size:* bodies larger than the chunk are rejected (a region type is small by design); one region per `region { }` scope, growing by chunks.
- *Codegen:* a new `Share::Region` for handles to region types; `hty` picks the handle type, `retain_fn`/release sites call `region_hold`/`region_release`; field loads/stores of a region struct use the internal form; `compute_needh` is unaffected (no locks).

**Costs and limits.** A single stray hold keeps a whole region alive (retention, not unsafety). Nothing is reclaimed inside a live region, so a region type that is mutated for a long time (an LRU list, a map with deletes) grows until the region dies: use a counted `ref` for those. The compiler cannot detect growth; a debug build may warn past a size.

**v2 direction: region-ness as a handle kind, not a type keyword.** Suggested by the user. The struct is declared once, with no `region` keyword, and the compiler emits two C definitions of it: the counted one (`G_Node`, handle = count entry) and a region one (handle = body address, internal refs uncounted). Region is a third handle kind beside `ref` and `shared`, written `region Node`, in the same place as the existing layout choice (D18 item 5, docs/sharing.md R5/R6):
- `region Node x = new Node { .. }` takes its layout from the declared type, as `ref T x = new T { .. }` does, and needs a `region { }` block (rule 6).
- Assigning, comparing or passing between `region Node` and `ref Node` / `shared Node` is a compile error, as `ref` against `shared` is today. Converting is an explicit deep copy, if wanted.
- The closed-type rules (rule 1) apply when the type is used as a region type: a `Node` with a `String` field is an ordinary `ref` type and is rejected only where `region Node` is written.
- A self-reference needs a notation for "the same layout as the object holding it": `l: ref Node?` cannot mean both a counted ref and an internal one. `any` already means "the layout of the parameter" and is the candidate. Each function that handles a region value is compiled once per layout, as `any` parameters are today (`tests/ok/any_layout.gort`); a struct and its methods are instantiated per layout like a generic.
- Benefit: the same struct serves both uses (tests, libraries) and the choice is made where the object is created and held, which matches how `ref` and `shared` work. Cost: struct and method instantiation per layout and the self-reference notation; about twice the work of the keyword form, by estimate. `region struct` would stay as shorthand for "only the region layout exists", so v1's checks, runtime and codegen carry over unchanged.

**Alternatives considered.**
- *Keep per-object counts and add an arena sum.* The sum reaches 0 only after the cascade has visited every node, so it saves only the per-node free. Rejected for the bulk path (the outside-holds count is the same information once internal edges are excluded, and cheaper to keep).
- *Scope-only regions with no count* (the compiler proves no handle escapes). Smaller runtime, but needs region-polymorphic functions and rejects any structure that is returned; the count makes escape safe instead of illegal.
- *Joining regions on a store from another region.* O(chunks) to relink; deferred.

**Decided.** The ambient `region { }` block is the scope syntax for v1 (`new Node in r` is deferred). A store across regions traps (copying is deferred). No strings, arrays or other handles in a region struct in v1.

**Open.** Whether `region fn` is needed or the dynamic rule is enough; arrays and strings inside a region (needs per-region destructor lists, which gives up the O(1) free for those types); weak refs from outside (a hold on the region).

**Plan.**
| Slice | Work | Estimate |
|---|---|---|
| 1 | `region struct` and the `region { }` block in the parser and AST; `Share::Region`; the closed-type check (rule 1) | 1 day |
| 2 | Rules 2, 3, 5: sharedness, internal-ref escape, conversions, using `escapes()` and the borrowed table; diagnostics | 2 days |
| 3 | Runtime (region, chunks, cache) and codegen (holds, internal stores, the same-region check, scope exit, leak check) | 3 days |
| 4 | Tests (`tests/ok`, `tests/err`, ASan), `bintrees` and `http-mid` request-data benchmarks, docs | 1-2 days |

## D21. Secured blocks: confined allocation, wiped on exit

*Status: v1 is built in gortc (`secured { }` and `reveal(x)`; `src/secure.rs`, the arena in `gort_rt0.h`, `tests/ok/secured*.gort`, `tests/err/secured_*.gort`, `tests/err/reveal_*.gort`). The sections up to "v1 as built" are the proposal; where they differ, that section is what the compiler does.*

**Problem.** Keys, passwords and the strings built from them stay in freed heap memory until something else overwrites it, and any code can keep a handle to them. A program needs a way to say that what it allocates while handling a secret does not survive the handling.

**Idea.** A `secured { }` block has a private arena for every allocation made in its dynamic extent. No handle to anything in it can leave the block, and the arena is zeroed on every exit path.

```
var ok = false
secured {
    let key = loadKey(path)          // allocated in the block's private arena
    let msg = prefix + user          // so is this concatenation
    ok = verify(key, msg, sig)       // a bool may leave
}                                    // arena zeroed here
```

**Guarantee.** No heap memory allocated by Gort in the block survives it unwiped. The limits are listed below.

**Against D20.** A region keeps itself alive while any hold remains. A secured block must instead reject an escape at compile time, so that the wipe at the closing brace always happens. Handles to arena objects therefore need no count that could delay it.

**Rules the compiler would enforce.**
1. **One private arena for everything:** objects, arrays, array headers and strings. No size-class pool or free list is shared with the rest of the program. Literals are permanent and are not treated as secrets.
2. **No handle made inside outlives the block.** It cannot be returned, stored outside, captured by `spawn` or carried out in an exception.
3. **Outer state is read-only inside.** Scalars can be assigned out. Anything larger goes through an explicit `reveal(x)`, which copies it out, so every exit of data can be searched for.
4. **Callees are covered.** Each function has an inferred "confinable" effect, like may-park: it stores no handle into a global or cache, does not `spawn`, and calls no C that keeps a pointer. Function types and interfaces declare it, as `fn[nopark]` does.
5. **C functions may only borrow.** In terms of the [FFI memory model](ffi-memory-model.md) contracts, `borrows` is allowed; `takes`, `retains`, `escapes` and `async` are rejected. A NUL-terminated or marshalling copy comes from the arena. Gort cannot check that C keeps this promise (C strings and arrays are plain bytes to it).

**What the runtime must do.**
- Wipe with `explicit_bzero` or `memset_explicit`: the C compiler may delete a plain `memset` before a free.
- Keep every intermediate copy in the arena. Array growth leaves the old run behind, which is fine there. The JSON parser in `gort_rt0.h` uses its own `malloc`/`realloc` scratch buffer and would have to be routed to the arena and wiped.
- Track the current arena per vthread, not per OS thread, so that a block can park.
- Wipe on unwinding as on a normal exit. A trap ends the process without unwinding, so it needs its own handling or an explicit exclusion.

**Not promised.**
- **Stack and registers:** scalars and inline structs live there. Scrubbing the stack on exit is possible, but C gives no firm guarantee about spilled copies.
- **Data from outside:** a secret already held in an outer `String` is not erased. It has to be read inside the block.
- **Copies beyond Gort:** kernel buffers, a C library's own buffers, swap and core dumps. `mlock` and `MADV_DONTDUMP` on the arena cover the last two for arena memory.
- **Deliberate leaks:** code can copy a secret out one scalar at a time. The block protects against accidents and leftover memory, not against a hostile author.

**Alternatives.**
- *A secret string type wiped on release.* Smaller, but concatenation, parsing and callee temporaries still make ordinary copies.
- *Reuse D20 regions and wipe when the last hold goes.* A stray hold delays the wipe without limit, and regions hold no strings or arrays.
- *Zero every freed block everywhere.* No language change, but every program pays for it and nothing stops a handle being kept.

**v1 as built.**
- *Syntax:* `secured { }`; `reveal(x)` takes a `String` or an array of plain values and returns a copy made outside the arena.
- *Arena:* found at run time through a per-vthread current arena, so functions are not compiled twice. All arena memory comes from one reserved range, so every free path tells it apart by address. Memory dropped inside a block is used again there (see "Heap in heap" below). Units are `mlock`ed (best effort) and excluded from core dumps. Programs with no `secured` block compile none of this.
- *Escape rule:* no handle is stored into anything declared or made outside the block, except a `reveal(..)` result or a literal assigned directly; a handle cannot be returned. Appending to, growing, `copyFrom` into or removing from an outer array are rejected. Writing a scalar is allowed anywhere. "Outside" is found by merging object graphs (each variable stands for everything reachable from it), with a summary per function for callees. It is coarse: a local object that was given an outer object cannot be appended to afterwards.
- *Callees:* inferred. A call through a function value is rejected (no function type syntax for it yet), so `spawn` and callbacks are too. A `cleanup()` of a type made in the block is checked like any callee; the `cleanup()` of an outside object that dies inside the block runs with the arena set aside.
- *C:* there are no FFI contracts yet. A C function may be lent a `String`, a plain array and its own receiver; `ref` arguments, function values, arrays of handles, and any handle given to a method of a generic `extern` type (a container) are rejected. A C function that keeps a `String` or array it was lent is **not** detected, and after the block it holds wiped or reused memory: this is a memory-safety error, not only a missed wipe.
- *Exceptions:* one not caught inside passes through the edge of the block like through any other: the arena is wiped, and the enclosing `try` or the caller takes it, under the usual `throws` rules (NullValue included). If the exception object is in the arena, it is first copied out, field by field, so what was passed to it survives the wipe. This makes its fields an exit for data without a `reveal`, so the compiler warns for each `String` or array field that may carry data made inside the block, through callees too. Only a `reveal(..)`, a literal, or a place rooted in something from before the block is taken as not made inside; a local alias of an outside value is warned about. What the runtime or C raises itself is not followed; a `JsonError` message holds fixed text and a byte offset, not the input. A field may be what `reveal` takes, a plain value, or an optional of either; an exception with any other field, or with a `cleanup()`, must be caught inside. `throws Exception` therefore needs every exception in the program to qualify.
- *Nesting and regions:* each nested block has its own arena. The current region is set aside, so a `region struct` inside needs its own `region { }` inside, also in callees.

**Not done.** Stack scrubbing; wiping on a trap (the process ends and the kernel reclaims the pages).

**Found on the way.** D20's current region was per OS thread, so a `region` block that parked could allocate into another vthread's region and trap. The scheduler now saves and restores it for each vthread (`tests/ok/region_park.gort`). A secured arena needs the same treatment.

### Heap in heap: a full allocator per block, `heap { }` and `stack { }`

*Status: built on the `heap-in-heap` branch (`gort_rt0.h`, `src/secure.rs`, `tests/ok/heap.gort`, `arena_reuse.gort`, `stack.gort`, `heap_in_secured_wipe.gort`). This replaces "nothing is reused inside a block" above.*

**Idea.** The private arena is a heap of its own inside the process heap: it has its own free lists, and leaving the block discards the whole heap in one operation instead of dismantling it object by object. Without the wipe, the same heap is useful on its own.

**Reuse.** Each arena has free lists for the size classes (32 B to 64 KB), array headers and each object type. Anything larger takes 64 KB units of its own and gives them back when dropped, as does a region's chunk. Only the arena of the running block reuses memory; a drop that reaches an enclosing block's arena waits for that block to end. A `secured` arena does not zero on each drop: it zeroes everything once, when the block is left, so a dropped secret stays in the arena until then (unless its memory is reused). The one exception is a large piece given back to the unit pool mid-block, which is zeroed as it goes, because the end of the block no longer reaches it.

**No teardown.** A block is *self-contained* when everything it can hold a handle to was made in its own arena (or is a literal) and dropping it does nothing but drop. Its locals are then not released when it is left. This is decided per block at compile time, not per object, because the escape analysis does not follow `String`s. A block is **not** self-contained if it, or a function it calls, mentions a handle from before the block or in a global, uses `reveal` to copy out of this block, makes a type with a `cleanup()` or a region, calls a function value, or calls C that returns a handle other than an array. Blocks that are not keep their drops, which is always correct. The leak check counts live objects per arena and subtracts them at a skipped teardown.

**`heap { }`.** The same confinement rules and the same arena, with no wipe and no `mlock`. Each thread keeps up to 64 units for its next block, so entering one takes no lock. A `heap` block inside a `secured` one, lexically or through a call, is wiped. `reveal(x)` now copies one arena out (to the enclosing block, or the ordinary heap when there is none), so an inner block cannot put data straight into unwiped memory past an outer `secured` one. There is no leak warning for exceptions leaving a `heap` block.

**`stack { }`.** The same rules as `heap`, but the drop of a piece of memory does nothing: an allocation only moves a pointer, and Strings are not even counted. Objects and arrays still count, so `cleanup()` runs when the last handle goes and an array can grow again once a view of it is gone.

*Frees are assumed to be out of order unless the compiler proves otherwise.* The proof it has is per loop: if the condition and body of a loop keep no handle outside one iteration (the rule of an arena block, applied to the body), then everything an iteration allocated is dead when the next begins, and the pointer is moved back there, whatever order the drops came in. The loop may be in any function the block calls; outside a `stack` arena the mark does nothing. Three things stop a rewind at run time: a region open around the loop (it may hold a chunk taken in the iteration), a `reveal` that has copied into the arena since the loop began, and more than 8 object types in the arena. Leaving a loop by `break`, `return` or an exception does not rewind. Recursion and straight-line code are not covered: their memory waits for the end of the block.

A program with a `stack` block pays a range test on every String retain and release, and a test per iteration in the loops that are marked.

**Cleanups.** An object with a `cleanup()` keeps the block's drops, and so does anything that holds it, however indirectly: the rule is applied where the object with the `cleanup()` is *made*, in the block or in a function it calls (`tests/ok/stack.gort`).

**Measured** (one machine, `cc` as gortc invokes it; small programs written for this, not the repo's benchmarks):

| Case | before | after |
|---|---|---|
| `secured` loop making 3 M temporary strings: peak memory | 282 MB | 1.4 MB |
| same: time | 145 ms | 89 ms |
| leaving a `secured` block holding a 20k-node list | 128 us | 13 us |
| request-like `secured` block (12 structs, a few dozen strings) | 3.0 us | 1.6 us (mostly from not calling `mlock` again on a unit already locked) |
| same request: ordinary heap against `heap { }` | 0.94 us | 1.05 us (**slower**) |
| building and dropping a 20k-node list: ordinary heap against `heap { }` | 609 us | 590 us |

After the per-drop zeroing was removed and `stack { }` added (a later run, so compare within this table):

| Case | ordinary | `heap` | `stack` | `secured` |
|---|---|---|---|---|
| request-like block, per request | 0.97 us | 1.05 us | 1.09 us | 1.72 us |
| 3 M temporary strings: peak memory | | 1.9 MB | 142 MB | 1.9 MB |
| same: time | | 87 ms | 111 ms | 85 ms |

With the wipe at block end switched off in the generated C, `secured` took 1.04 us, the same as `heap`. So the cost of `secured` here is the final wipe, which zeroes each 64 KB unit whole however little of it was used. **Wiping only what was written** (done since that table): each unit records how far its block wrote, typed chunks are wiped up to the entries and bodies handed out, and anything not tracked is wiped whole. `secured` went from 1.73 us to 1.08 us per request, the same as `heap`. `tests/ok/wipe_all.gort` searches the arena for a marker after each kind of write.

**Where the `heap` gap is** (`perf stat`, per request): the ordinary loop runs 24,148 instructions in 5,332 cycles, `heap` 27,703 in 5,840. Removing the arena lookups (an experiment valid only with one arena) saves 1,231 of the 3,555 extra instructions but only 59 of the 508 extra cycles, so finding the arena is about an eighth of the gap in time. The rest is spread over the arena's allocate and free path and has not been broken down.

**`stack { }` as built now** (this replaces the `stack` rows above). Mean of 7 runs:

| Workload | ordinary | `heap` | `stack` |
|---|---|---|---|
| request-like block, per request | 0.94 us | 1.07 us | 0.93 us |
| 3 M strings `"item " + str(i)`, dropped out of order: time, peak | 84 ms, 1.9 MB | | 82 ms, 2.0 MB |
| the same dropped in order | 83 ms, 2.1 MB | | 82 ms, 1.9 MB |

An earlier version moved the pointer back when the newest allocation was freed: 1.06 us on the request, and 142 MB on the out-of-order strings.

**Inline arena paths** (this replaces the arena timings above; full matrix in `bench/arena/results.md`). The earlier gap was mostly the implementation: an arena looked up each type's chunk with a function call on every `new` and drop, where the ordinary heap has an inline free list, and a `stack` loop saved and restored the arena's state through a function on every iteration. A type now remembers its slot, the hit is one inline comparison, and a rewind that took no new unit only restores pointers. On 300 M short-lived objects:

| | ordinary | `heap` before | `heap` | `stack` before | `stack` |
|---|---|---|---|---|---|
| time | 400 ms | 1,031 ms | 519 ms | 1,465 ms | 679 ms |
| instructions per object | 27 | 122 | 65 | 182 | 93 |

The arenas still run a test at run time for whether they are in one, and `stack` still calls its drop, which finds that there is nothing to free.

**Plain String counts** (this replaces the timings above for anything that makes Strings). `heap` and `secured` were still 5 to 9% slower than the ordinary heap on most String-heavy workloads, which is the wrong way round for memory that is discarded in one step. The reason was the count, not the allocator: a String's count is atomic because any thread may hold one, and an arena's Strings paid for that too. They need not: nothing made in a block can be stored outside it, and a block may not `spawn`, call a function value or give C something to keep, itself or through a callee, so only the vthread in the block counts them. Their counts are now plain. The one assumption is the existing rule 5: C that is lent a String does not keep it or pass it to another thread. `tests/err/heap_spawn_callee.gort` holds the compiler to its half.

Two other ideas were measured and dropped. Making every drop in a `heap` block do nothing is a little faster in a short block (198 against 203 ms) but twice as slow in a long one, and 1.3 GB instead of 2 MB: reusing memory that is still in the cache beats moving on to new pages. Doing that only for the first 512 KB and reusing after gained next to nothing.

Before and after, in ms (`cc -O1`, median of 5; integers are also formatted without `snprintf` after, which helps every column and is most of the change):

| Workload | ordinary | `heap` | `secured` | `stack` |
|---|---|---|---|---|
| 200k requests, a block around each | 205 -> 135 | 214 -> 123 | 211 -> 128 | 187 -> 119 |
| the same in one block | 202 -> 134 | 209 -> 116 | 211 -> 122 | 183 -> 114 |
| 3M joined strings, dropped out of order | 87 -> 56 | 95 -> 46 | 95 -> 44 | 88 -> 40 |
| replace one value | 88 -> 56 | 95 -> 45 | 94 -> 47 | 144 -> 96 |

Appending 20M bytes to one array was still slower in an arena (37 against 29 ms at `-O1`), but not because of the arena: the ordinary heap took 40 ms at `-O2`, and the same `-O1` program sometimes 37. Each append was a call that called `memcpy` for one element. It is now inline while there is room: 11 to 18 ms in every mode at `-O1` and `-O2`, and which mode gets which end of that range changes between runs. An arena also no longer clears an array run over 64 KB before the array fills it (0.7 ms of the 37).

**Memory and fragmentation.**

- *`heap` and `secured`:* sizes are rounded to powers of two from 32 B to 64 KB (up to half of a piece unused), and a freed piece serves only its own size class or object type. The ordinary allocator rounds the same way and never returns its 64 KB chunks.
- *`stack`:* rounds only to 16 bytes and has no free lists. A rewound loop stays at the size of one iteration; anything else stays until the block ends, so a long loop that keeps something (appending to a list, say) keeps every temporary too and can reach the 4 GiB range and trap.
- *All arenas:* everything goes back at block end, so no fragmentation outlives the block. A thread keeps up to 64 single units (4 MB) for its next block and does not return them to the system.
- *Waste inside an arena:* each object type takes a 64 KB unit of address space however few objects it has, a piece over 64 KB is rounded up to whole units, and the end of a unit is left when the next request does not fit. Only pages that are written take physical memory.
