# Per-key coalescing cache in Java, Go, Rust and Gort

A design comparison, not a deliverable that has to build. The same cache is written four ways (A: hand-rolled, standard library only), three ways with a library (B), and once more in Gort with a speculative locking head.

**What was compiled.** Only these, and only to check they compile, never run:

- `java/Cache.java`: `javac` (JDK 25 here), clean.
- `go/cache.go`: `go vet` (Go 1.24), clean.
- `rust/src/lib.rs`: `rustc --crate-type lib`, clean. I removed the `pub mod with_moka;` line for that check, because that file needs moka and tokio.

**Not compiled and not run:** `CaffeineCache.java`, `cache_lib.go`, `with_moka.rs`, both Gort files (`gortc` was not run), and every behaviour claim. Nothing here has been tested, including the bypass path and the failure path.

## Claim markers

Every table cell ends with a marker:

- **[code]**: visible in the code in this folder.
- **[docs]**: stated in the Gort docs I read (`docs/sharing.md`, `gort-design.md` 6 and 7, `gort/runtime/*.gort`, `docs/architecture/suspension.md`, `docs/journey/06-locks.md`, D18).
- **[assumed]**: my recollection of a library or language, an unresolved Gort design decision, or something I invented. For libraries I did not re-read their docs in this session, so every library fact is [assumed].

Gort notes: the docs write explicit heads (`sync (reads store)`), while the task asked for bare `sync { }` and `mutate { }` with the footprint inferred. The bare form is assumption A1 in `gort/cache_bucketed.gort`. D18 "Locking" (does a lock cover what its object points to?) is open, so every Gort row that depends on it is [assumed].

## Table 1: hand-rolled (variant A)

| | Java (`Cache.java`) | Go (`cache.go`) | Rust (`lib.rs`) | Gort (`cache_bucketed.gort`) |
|---|---|---|---|---|
| Lines of code (non-blank, non-comment) | 115 [code] | 137 [code] | 123 [code] | 144, plus about 20 lines of assumptions in the header [code] |
| Lock-to-data link | By convention: `ways` sits next to `lock`, nothing ties them [code] | By convention: `mu` sits next to `ways` [code] | Enforced: `RwLock<[Entry;4]>` owns the data, no guard means no access [code] | Enforced by the compiler: R1 requires a block naming the owner of a mutable field. For bare blocks and for the Slot, [assumed] (A1, A2, D18) |
| Forgot the lock | Race at run time; the compiler is silent [code] | Race at run time; `go test -race` would find it if a test existed [assumed] | Compile error: the data cannot be reached [code] | Compile error "needs a block" (R1) [docs]. Whether bare blocks keep this is [assumed] |
| Write under a read lock | Not a compile error. A write lock requested while holding the read lock deadlocks [assumed] | Not a compile error; a data race [assumed] | Compile error: a read guard only derefs shared [assumed, std API, not tested here] | Compile error `needs writes b, but it is listed under reads` (R4) [docs]. With inferred footprints this becomes "the footprint is widened", [assumed] |
| I/O or parking while holding a lock | Runs. Nothing stops `loader.load` inside the block [code] | Runs [code] | Runs [code] | Compile error: a `sync` body may not park, no `sleep`, no loader call (suspension 1.2) [docs] |
| Lock released on every exit path | By hand with `try/finally`, three times (hit check, join-or-start, `runLoad`); forgetting one is possible [code] | `defer` in `hit` and `joinOrStart`; `runLoad` uses a plain `Unlock` with no panic possible between [code] | Yes: guard `Drop`, also on unwind. A poisoned lock makes the next `unwrap()` panic [code] | Yes: released on every exit path including throws, by the compiler [docs] |
| Join primitive | `CountDownLatch` [code] | `close(chan struct{})` [code] | `Mutex<Option<Result>>` + `Condvar`, `while` loop [code] | `Flag` (sticky, extern) + `waitAny(flag.wakeup())`. `Flag` has no `wait()` [docs] (assumption A3) |
| Loader unit | Virtual thread, `Thread.startVirtualThread` [code] | Goroutine [code] | OS thread, `std::thread::Builder::spawn`. std has no cheaper unit [code] | vthread via `spawn runLoad(...)` [code] |
| Failure in the loader | `catch (Throwable)` in `runLoad`, error stored, waiters throw. Waiters can hang only if `startVirtualThread` itself throws, which is not handled [code] | `recover()` turns a panic into an error. Without it a goroutine panic crashes the process. Waiters cannot hang [code] | `catch_unwind` turns a panic into `Err`. A failed thread spawn is also completed as a failure, so waiters cannot hang [code] | `DbError` and any `Exception` are caught and reported. A trap is not catchable, and a cancelled loader leaves waiters hanging (A9) [assumed] |
| Sharing / ownership ceremony | None: the GC owns everything [code] | None: pointers into the bucket array [code] | Heavy: `Arc<Cache>` and `self: &Arc<Self>`, `Arc<Pending>` per entry, clones of the cache, key and pending for the thread, `Arc<Loader>` [code] | `Ref` copies (counted). No separate wrapper type. `spawn` is the publishing point (R5) [docs] |
| Had to be assumed | Nothing language-level | Nothing language-level | An RNG: std has none, so I wrote a splitmix counter [code] | A1 to A10 in the file header: bare blocks, per-object locks, `Flag` wait, write-once array elements, `hash`/`randBelow`, fixed-array syntax and others [assumed] |

## Table 2: library version (variant B)

| | Java (`CaffeineCache.java`) | Go (`cache_lib.go`) | Rust (`with_moka.rs`) |
|---|---|---|---|
| Library | Caffeine `AsyncLoadingCache` [code] | `x/sync/singleflight` + `hashicorp/golang-lru/v2/expirable`. Chosen over otter v2 because I did not verify that otter's loading `Get` coalesces or where it runs the loader [code] | moka `future::Cache` + tokio `spawn_blocking`. Not `sync::Cache`, whose init closure would run on the caller [code] |
| Lines of code | 23 [code] | 45 [code] | 21 [code] |
| Per-key coalescing | Yes: one `CompletableFuture` per key in the map [assumed] | Yes: `DoChan` merges calls per key. A re-check inside the singleflight closure closes the gap between the first miss and the call starting [code] | Yes: `try_get_with` shares one init future per key [assumed] |
| Bound and eviction | `maximumSize`, Window TinyLFU [assumed] | LRU of fixed size [assumed] | `max_capacity`, TinyLFU admission plus LRU. Enforcement is asynchronous and approximate, and a new entry can be refused admission [assumed] |
| TTL | `expireAfterWrite`; for async entries it starts when the future completes [assumed] | Fixed from `Add`, which runs when the load finishes [code] | `time_to_live`, from insertion [assumed] |
| Stale-while-refreshing | Supported (`refreshAfterWrite`), not configured here [assumed] | Not supported [assumed] | Not supported [assumed] |
| Where the loader runs | The configured executor, here virtual threads [code] | A goroutine created by `DoChan` [assumed] | A tokio blocking-pool thread, but the init future is polled in the first caller's task [code] |
| Failure for waiters | Future completes exceptionally for all, nothing cached [assumed] | Every waiter on that load gets the same error, nothing cached [code] | Every waiter gets `Arc<E>`, nothing cached [assumed] |
| Known caveats | The sync `LoadingCache` runs the loader inside a hash-map bin lock; the async cache avoids that [assumed] | `expirable.LRU` has one mutex, and a hit updates recency, so hits on different keys serialise [assumed]. A panic in a `DoChan` function crashes the process, so `safeLoad` recovers it [assumed]. A detached context is needed or the first caller's cancel fails everyone [code] | If the first caller's future is dropped, another waiter must take over the init [assumed]. Two runtimes' worth of concepts (tokio and moka) [code] |

## Table 3: A against B within each language

| | What the library saves you | What it hides |
|---|---|---|
| Java | The bucket array, three lock sections, victim choice, the latch and the result slot: 115 lines became 23. Eviction quality (W-TinyLFU) [code, assumed] | Which thread loads and when, the exact moment expiry is checked, and the memory cost of the future per entry. No per-bucket control, no pinning of loading ways [assumed] |
| Go | Everything in `cache.go` except the loader wrapper. The detached context and the in-closure re-check are the parts you still write [code] | Single mutex on hits, a hidden goroutine in `DoChan`, and the crash-on-panic rule. You trade your four-way sets for a global LRU [assumed] |
| Rust | All `Arc`, `Condvar` and thread plumbing: 123 lines became 21 [code] | An async runtime requirement, approximate capacity, admission that can drop a fresh entry, and the first-caller-polls-init behaviour [assumed] |
| Gort | Nothing: there is no library (the task says so) [code] | Not applicable. The file is the only version, and it exists to test the language rules rather than to save code [code] |

## Table 4: Gort checklist (`cache_bucketed.gort`)

Source is the Gort doc rules plus my assumptions. None of this was checked by `gortc`.

| # | Block | Where | Inferred footprint | Why it is needed | Never parks | No nesting |
|---|---|---|---|---|---|---|
| G1 | `sync` | `Cache.get` step 1, hit check | reads `b` | `b.ways` is mutable and `b` is incoming (R1) [docs]. A read suffices (R4) [docs]. Per-object lock [assumed, D18] | Yes: calls only `findWay` (`[nopark]`) and `Instant.now()` (plain extern) [code] | Yes [code] |
| G2 | `mutate` | `Cache.get` step 2, join-or-start | writes `b` | Stores into `b.ways`; also calls `findWay` and `pickVictim`, which read `b`, allowed under writes (R4) [docs, assumed for the inference] | Yes: `[nopark]` callees, `new` is done before the block, `randBelow` is a plain extern [code] | Yes [code] |
| G3 | `sync` | `Cache.get` step 4, read the result | reads `pending.slot` | `Slot` fields are written after construction, so they are mutable and need a block on the Slot, not on the Pending (R1) [docs]. `pending.slot` is a write-once field, so that hop has no block [docs]. Separate lock for the Slot [assumed, D18] | Yes: three field copies [code] | Yes [code] |
| G4 | `mutate` | `runLoad`, write the result slot | writes `pending.slot` | Same object as G3, written once before `done.set()` [code]. Needs its own block if per-object locks hold [assumed, D18] | Yes [code] | Yes: runs before G5, not inside it [code] |
| G5 | `mutate` | `runLoad`, update the bucket | writes `b` | Finds the way by identity, stores or frees it, clears the pending marker [code]. Mutable `b.ways` on an incoming object (R1) [docs] | Yes: a loop to 4 with no calls [code] | Yes [code] |

Accesses that need no block, and why:

| Access | Reason | Status |
|---|---|---|
| `cache.buckets[i]` in `get` | I assume the array is write-once because the Cache creator fills it while local and nothing reassigns an element (A4) | [assumed]. The docs state the write-once rule for fields only |
| `pending.done.set()` and `pending.done.wakeup()` | `Flag` is `extern`, so it synchronises itself (R8) | [docs] |
| `Pending.Pending()` and the loop in `Cache.Cache(...)` | Objects are local until published (R2). `Pending.Pending()` returns a fresh object | [docs] |
| `cache.ttl`, `pending.slot` (the hop), `pending.done` | Write-once fields (R3) | [docs] |
| `found`, `value`, `failed`, `message`, `pending`, `started` | Plain locals assigned inside blocks. Locals are never shared | [code] |

Rule checks, whole file:

| Rule | Result | Status |
|---|---|---|
| `spawn` target throws nothing | `runLoad` catches `DbError` and `Exception`. Traps are not covered (A10) | [code, assumed] |
| Reentrancy | None: no block calls a function that contains a block | [code] |
| No loader call, `wait()` or `sleep` in a block | `loadFromDb` and `waitAny` are only outside blocks | [code] |
| Depends on an unresolved decision (D18 Locking) | G3 and G4, the separate Slot lock. The other three blocks hold either way | [assumed] |

## What this does not show

- **Performance or contention.** No benchmark was run. Whether four ways per bucket beat a global LRU under load is untested; see `docs/architecture/contention.md` in the repo for the Gort side.
- **Behavioural equivalence.** The hand-rolled caches use random four-way replacement and the libraries use TinyLFU or LRU, so hit rates differ. Only the seven rules in the brief are shared.
- **Correctness.** Nothing was tested. Reading it by eye, the bypass path, the expired-entry reuse and the failure path are the places I would test first.
- **Gort as it will be.** `gortc` implements explicit heads and R1 to R4 only. `fresh`, the shared flag, write-once inference across modules and per-object locks are not implemented, and bare blocks may never exist. `cache_dependent.gort` is a proposal I made up: its head, `[lookup]`, `Map.sampleKeys` and the eviction vthread are not in any doc, and it is not covered by Table 4. It is complete as a sketch (get, loader, result read, eviction with a `dead` flag and retry), but its lock order (index then slot) and whether the dependent head counts as nesting are unproven.
- **Cancellation and shutdown** of loader threads in any language.
