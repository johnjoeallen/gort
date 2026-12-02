# FFI memory model: plan

Status: **plan only**. Branch `ffi-memory-model`. Nothing here is implemented. Syntax is proposed and marked **Open** where it should be settled against the grammar before coding.

Related: [D18](open-decisions.md#d18-memory-model-values-handles-chunks-arrays-scopes-and-c-interop) (everything passed to C is a copy), [dispatch-and-ffi](dispatch-and-ffi.md) (effects, blocking, callbacks), spec 5.2, manual sections on `extern` arrays and `sync`.

## 0. Where the code is today

| Area | State | Where |
|---|---|---|
| `extern fn`, `extern parks fn`, `extern let`, `extern struct`, `extern sync struct`, `extern impl`, `reads`/`writes` on extern methods | exist; no per-parameter contract | `parser.rs:124-156`, `ast.rs:190-271` |
| Array parameter to `extern fn` | passed as `(void* data, len)`, **borrowed** with a count held to end of statement | `codegen.rs:1888-1894` |
| Array result from `extern fn` | `gort_xarr`; pointer compared with argument blocks to decide alias, view or copy-and-free | manual, `codegen.rs:239` |
| Element types allowed across | numbers, `bool`, plain structs of them; checked in sema | `err/extern_array_*.gort` |
| Strings, `Ref` and other handles to C | copied or rejected per D18, not uniformly checked against a declared contract | D18 item "everything passed to C is a copy" |
| Foreign memory | none at language level; C-side allocations only reach Gort through the `gort_xarr` copy | – |
| Share analysis (local vs shared, `sync` lock modes) | exists and is the right base for borrow checks | `share.rs` |

Consequences: today the *borrow* case is implicit and universal for arrays, and the *ownership* case does not exist. The work is to make both explicit, add the missing domain (foreign memory), and make the checker reject anything the contract does not cover.

## 1. Specification (what the language guarantees)

### 1.1 Invariants

- **I1.** Only the Gort memory manager destroys a Gort allocation. No contract can make C responsible for freeing one; the compiler has no form that says so.
- **I2.** Two domains, distinguished by **static type**, with no runtime flag on managed objects (consistent with sharedness as a compile-time type property): managed (`Ref`, `Array`, `String`, plain structs) and foreign (`Foreign<T>`, `ForeignArray<T>`, `CPtr`, see 1.3).
- **I3.** A call to an `extern` is accepted only if every pointer-carrying parameter, and the result, has a contract (1.2). Missing or insufficient contract is a compile error, not a warning.
- **I4.** Conversions between domains are explicit in the contract or in a wrapper; the compiler never silently deep-copies.

### 1.2 Extern contract (proposed syntax)

Contracts attach to parameters with a small fixed vocabulary in brackets before the type. Defaults are chosen so the existing array bindings keep compiling (**Open**: whether defaults are accepted at all in "strict" packages; see phase 1).

```
extern fn crc32(data: [reads] Array<u8>): u32                         // borrow, read-only, no escape
extern fn fill(buf: [writes] Array<u8>, n: usize): i32                // borrow, mutates in place
extern fn sendBuf(fd: i32, buf: [takes free=libc] Array<u8>): i32     // C owns a malloc'd copy
extern fn submit(job: [takes free=jobFree on=ok] Array<u8>): i32 on 0 // takes only if result == 0
extern fn attach(h: [retains release=detachCb] Ref<Conn>)             // phase 5
extern fn mk(): [owned free=free] ForeignPtr<Hdr>                     // returned foreign pointer
```

| Attribute | Meaning | Checked how |
|---|---|---|
| `reads` / `writes` | access kind during the call | `writes` on an immutable or `reads`-locked object is an error; shared objects need the matching `sync` mode (`share.rs`) |
| *(default for a managed pointer)* `borrows` | valid only for the call; C must not free, realloc, retain or return-alias it beyond the declared result form | no escape in Gort; trust boundary for C (section 7) |
| `bounds=len(p)` / `bounds=n:param` / `bounds=const N` | accessible element count; default for arrays is the paired length | codegen emits the length argument; checker verifies the named parameter exists and has integer type |
| `takes free=<dealloc>` | ownership of a **foreign copy** passes to C; `<dealloc>` names the pairing allocator (1.4) | allocator/dealloc pairing check; Gort's original unaffected |
| `takes ... on=<cond>` | conditional transfer: copy is C's iff the return value satisfies `<cond>` (`ok` = 0, `nonneg`, `nonnull`, `nonzero`); otherwise Gort frees it | codegen branches on result; both paths accounted in the static state (2.4) |
| `retains release=<fn>` | C keeps the pointer past the call; Gort holds a count until `<fn>` is called (phase 5) | see section 5 |
| `async` | access may continue after return (implies `retains`) | rejected unless `retains` protocol is complete |
| `escapes` | pointer may be stored or returned | on a managed pointer, only legal with `retains`; otherwise error |
| `frees` / `reallocs` | C may free or reallocate | **legal only on foreign pointer parameters**; on a managed pointer always an error |
| `align=N` | required alignment | checked against the type's layout |

Result contracts: `owned free=<dealloc>` (caller owns a foreign allocation), `borrowed from=<param>` (result points into an argument; subsumes the existing `gort_xarr` alias detection, which then becomes a static decision instead of a runtime pointer comparison, **Open**), `static` (never freed), `copy-in` (existing behaviour: C-allocated, copied into a managed array and freed).

### 1.3 Foreign domain types

- `Foreign<T>`: a uniquely owned pointer to a C-layout `T` (a plain struct of scalars, nested `Foreign` fields, and `CPtr`). Affine: moved, not copied.
- `ForeignArray<T>`: pointer plus length, uniquely owned.
- `CPtr` / `CPtr<T>`: an unowned, untracked pointer (what C hands back and Gort must not free). Not dereferenceable except in `unsafe`.
- `layout struct` (**Open** keyword): a struct declared C-compatible. The compiler verifies it: fields are scalars, `layout` structs, `Foreign<T>`, or `CPtr`; no handles, `cleanup()`, enums with payload or optionals. Size and alignment are computed by sema and asserted in the emitted C with `_Static_assert(sizeof(...))`, which also catches drift from the C header.

`unsafe` is the only escape (existing `unsafe` block); inside it a `CPtr` can be dereferenced or cast. It is spelled out in every use and does not change the checking of anything outside the block.

### 1.4 Allocators

```
extern allocator libc { alloc = malloc, realloc = realloc, free = free, aligned = aligned_alloc }
extern allocator pg   { alloc = palloc, free = pfree }          // library-specific, no realloc
```

An allocator is a named record of C symbols. `free=` in a contract must name an allocator (or a function declared as that allocator's free). `Foreign<T>` carries its allocator in its **type** (`Foreign<Hdr, libc>`), so passing a `pg` pointer where `free=libc` is declared is a type error. Aligned allocation uses `aligned` and requires the matching free; if an allocator has no `aligned`, an over-aligned type is an error.

### 1.5 Standard library surface

`ffi.alloc<T>(a)`, `ffi.allocArray<T>(a, n)`, `ffi.fromArray(a, arr)` (copy managed to foreign), `ffi.toArray(fp)` (copy foreign to managed, consuming or borrowing form), `ffi.free(fp)` (consumes), `ffi.release(fp)` as scope cleanup, `ffi.leak(fp): CPtr` (explicit, in `unsafe`). Field access on `Foreign<T>` is ordinary dot syntax; nested pointer fields store a moved `Foreign<U>`, which makes the parent responsible for it (see 2.3).

## 2. Semantic analysis

New pass `ffi.rs` between type check and share analysis (needs types; feeds codegen). Facts per extern signature are stored in `hir::FnDecl` next to `borrowed`, `parks`, `mode`.

### 2.1 Call-site checks (rules R1–R9 map to spec section 9)

- **R1 No direct transfer.** A managed value in a `takes`, `frees`, `reallocs` or `escapes` position without the copy form is an error. `takes` on a managed argument means "copy to foreign and transfer the copy".
- **R2 Copy eligibility.** Auto-copy requires the argument type to be flat: `Array<scalar>`, `String` (NUL-terminated variant chosen by contract `cstr`), `layout` struct. A struct with a handle, nested array, `Foreign`, `CPtr` or `cleanup()` field is an error naming the offending field path. No deep-copy mechanism exists; the message points to wrappers (section 4).
- **R3 Mutability.** `writes` on immutable data, or on a `reads`-locked region, is an error. `reads`/`writes` on shared objects must be dominated by the matching `sync`; the existing `extern_needs_sync` rules extend to arrays and handles with contracts.
- **R4 Borrow window.** A borrow argument's pointer is valid for exactly the call; the generated code holds it (count, or nothing if the share analysis proves a stable owner, reusing `handle_stable()`).
- **R5 No escape from borrow.** A borrowed result (`borrowed from=p`) may not be stored in a field, returned, or captured by a closure that outlives the statement unless first copied (`copy-in` form) or the source is proven to outlive it. Reuses the borrow-escape machinery behind `err/borrow_escapes.gort`.
- **R6 Allocator pairing.** `free=A` requires the transferred or released value's type to carry allocator `A`.
- **R7 Use after transfer / double free.** Dataflow over `Foreign<T>` locals with states `Live | Moved | Freed | MaybeMoved`. Any use of a non-`Live` value, any second free, any exit with a `Live` value that has no cleanup are errors. A `Live` value at scope exit is freed automatically (scope cleanup), so leak is not a state to reject; `MaybeMoved` at a join is an error unless both paths are resolved by a conditional-transfer branch (2.4).
- **R8 Undeclared effects.** Any extern with pointer-typed parameter or result lacking a contract is an error in every package (no warning tier). Scalar-only externs need nothing.
- **R9 Unsafe visibility.** `unsafe` blocks touching `CPtr` are reported by `--effects`-style listing (`--unsafe`), so they can be audited.

### 2.2 `takes` on a managed argument

Type-check yields a hidden temp `Foreign<T, A>` produced by `ffi.fromArray`; the call moves it; the original is untouched and keeps its count behaviour.

### 2.3 Foreign ownership of nested values

Storing a `Foreign<U>` into a field of `Foreign<T>` moves it (parent owns). Freeing the parent without a `layout` destructor frees only the parent: nested ownership must be released by the wrapper. For structs with owned children, `ffi.free` requires a **release function** declared with the type (`layout struct Msg releases msgRelease`), or the compiler rejects an automatic scope free of that type and requires an explicit `ffi.freeWith`. **Open**: whether to synthesise child frees automatically (cheap, since the fields are statically known).

### 2.4 Conditional transfer

`takes on=ok` generates `r = f(copy,...); if (r != 0) free_A(copy);` and the checker treats `copy` as `Moved` on the success edge and `Freed` on the failure edge. The user never sees the copy in the managed-argument form; it exists only for foreign values the user passes explicitly, where `Foreign` locals follow the same edge rule: after `if (submit(fp) == 0) {...} else {...}` `fp` is `Moved` in the first and `Live` (still owned by Gort) in the second.

### 2.5 Concurrency and `parks`/`blocking`

- A borrow across a `blocking` call (pool-thread hop) needs the argument to stay valid and unlocked-for-moves during the park: arguments become frame-resident and carry a count for the park, as noted in dispatch-and-ffi. A `reads`/`writes` lock held by the caller is kept for the duration, so a blocking call with a `writes` contract on a shared object holds that object's lock while parked. **Open**: a diagnostic warning for long holds; not a safety issue.
- `async`/`retains` cross-thread callbacks: section 5.

## 3. Code generation

| Mechanism | Generated C |
|---|---|
| Borrow `reads`/`writes` array | `f((void*)h->data, h->len)` as now; a count taken only if the owner is not proven stable; lock `sync` taken by the existing codegen when shared |
| Borrow struct (`layout`) | `f(&h->body)` after an alignment/size `_Static_assert` |
| `takes` flat array | `T *c = A_alloc(n*sizeof(T)); memcpy(c, h->data, n*sizeof(T)); r = f(c, n);` plus `if (r cond) A_free(c);` for conditional |
| `String` to `cstr` | `char *c = A_alloc(len+1); memcpy; c[len]=0;` (same as D18 today) |
| `Foreign<T,A>` local | plain `T *`; scope-exit cleanup `if (p) A_free(p);` generated from the R7 state: removed when state is statically `Moved`, guarded by a null-on-move store when `MaybeMoved` was resolved dynamically |
| `ForeignArray<T>` | `struct { T *p; size_t n; }` |
| Move | the source variable is set to `NULL` only if its state at a later join needs a runtime guard; otherwise no store |
| `owned free=A` result | `Foreign<T,A> r = f(...)`; scope cleanup as above; a null result of a non-optional contract throws or traps (**Open**) |
| `copy-in` result | existing `gort_xarr` path |
| `borrowed from=p` result | view of `p` computed statically; the runtime pointer-range check is retained only for `gort_xarr` bindings that predate contracts |
| `retains` | section 5 |

No new runtime metadata on managed objects. Foreign pointers are plain C pointers.

### Examples (declaration and generated C)

```
extern allocator libc { alloc = malloc, free = free, aligned = aligned_alloc }
extern fn writeOwned(fd: i32, buf: [takes free=libc on=nonneg, cstr=false] Array<u8>): i64
```
```c
int64_t g_writeOwned_call(int32_t fd, gort_arr_u8 *buf) {
    uint8_t *c = malloc(buf->len);            /* checked: size/alignment of u8 */
    memcpy(c, buf->data, buf->len);
    int64_t r = writeOwned(fd, c, buf->len);
    if (r < 0) free(c);                        /* conditional transfer */
    return r;
}
```
```
layout struct Hdr { magic: u32, len: u32 }
extern fn parse(h: [reads] Hdr): i32            // borrow of a layout struct
```
```c
_Static_assert(sizeof(G_Hdr)==8 && _Alignof(G_Hdr)==4, "Hdr layout");
parse(&h->body);                               /* no copy */
```

## 4. Wrappers: complex construction

```
layout struct Node { v: i32, next: Foreign<Node, libc>? }
extern fn listSubmit(head: [takes free=listFree] Foreign<Node, libc>): i32

fn submitAll(xs: Array<i32>): bool {
    var head: Foreign<Node, libc>? = null
    for i in xs.len-1 .. 0 {                   // build back to front
        n = ffi.alloc<Node>(libc)
        n.v = xs[i]
        n.next = move head                       // parent owns child; `head` is Moved
        head = n
    }
    return listSubmit(head!) == 0               // Moved on success; scope cleanup frees on failure
}
```
The same R7 dataflow validates this: `n` moved into `head`, `head` moved into the call, on failure the original is freed by `listFree` semantics (declared). Returned foreign structures are converted by `ffi.toArray`/a hand-written reader and then released with their `free=` function. Callback-bearing structs (function pointers) are `CPtr` fields set in `unsafe`, with a documented contract (section 5.3).

## 5. Retained managed references (phase 5, may be cut)

Goal: C keeps a Gort pointer after the call and the API guarantees a point at which it has finished with it (a completion or destructor callback, or an unregister call that waits out in-flight uses). That release point comes **from the C API, not from Gort**.

### 5.1 Two layers

- **Unsafe layer (the primitive).** `unsafe ffi.retain(ref): RetainToken` takes an extra strong count before the call and yields an opaque token; `unsafe ffi.unref(token)` drops it. The extra count keeps the object alive even after the last ordinary Gort reference leaves scope. `unref` is unsafe because calling it early or twice frees memory C still uses or touches freed memory. Only a binding wrapper may call either; the wrapper states the API's guarantee in a comment the audit listing (`--unsafe`) prints.
- **Safe layer (the contract).** The binding author writes the wrapper once; callers see an ordinary function. For the common shape, `retains release=<fn>` is sugar for the wrapper: the call site retains, passes the token as the C `void *ud`, and the exported `<fn>` (called by C exactly once) performs the `unref`. Callers cannot reach the token.

The token is affine inside the wrapper (same move rules as `Foreign`, R7): a second `unref`, a use after `unref`, or a path out of the wrapper that neither passes the token to C nor unrefs it is a compile error. That catches the double-release and leak cases on the Gort side; whether C calls the release once is the trust boundary.

### 5.2 Preconditions the compiler checks

- The target is a counted type. A scope-owned bare body is auto-promoted with the existing warning (existing borrow auto-promotion); `retain` of a promoted object is allowed.
- A release function or unref site exists with the right signature, and the token reaches C only through a `retains` parameter or `ud`-style `CPtr` argument.
- Access C makes after return is `reads`-only unless the type is `extern sync` or the contract declares a lock protocol (`locks=<fn>`). Unshared types cannot be accessed from foreign threads; the checker rejects `async` on them.
- Callbacks on foreign threads may call only `Never`, non-`sync` functions (existing callback rule); the release function uses an atomic decrement on shared types.
- Reject, as errors, when no release point exists, when the type is unshared but accessed asynchronously, or when a callback must park.

### 5.3 Worked cases (the prototype set)

| Library | C contract | Binding |
|---|---|---|
| libcurl `CURLOPT_COPYPOSTFIELDS` | libcurl copies the body | safe `reads` borrow; caller may release its buffer at once |
| libcurl `CURLOPT_POSTFIELDS` | libcurl keeps the pointer until the transfer ends | wrapper retains; unref at the easy-handle cleanup or after `curl_easy_perform` returns |
| SQLite `sqlite3_bind_blob(..., SQLITE_TRANSIENT)` | SQLite copies | borrow, `reads` |
| SQLite `sqlite3_bind_blob(..., destructor)` | SQLite retains and calls `destructor(p)` when done | `retains release=<exported unref fn>` |
| SQLite `SQLITE_STATIC` | caller guarantees lifetime until the statement finishes | **not** offered as a safe binding; only via the unsafe layer with the lifetime stated by the wrapper |

## 6. Test plan

Tests live in the existing harness (`gortc/tests/{ok,err,trap,warn}`, run by `tests/run.rs`; C-side fixtures beside them).

Positive (`ok/`): `ffi_borrow_read`, `ffi_borrow_write_shared_sync`, `ffi_take_copy_array`, `ffi_take_cstr`, `ffi_take_conditional_success`, `ffi_take_conditional_failure` (checks the copy is freed, via a counting allocator in the C fixture), `ffi_layout_struct`, `ffi_alloc_free_scope`, `ffi_nested_build_and_submit`, `ffi_aligned_alloc`, `ffi_custom_allocator_pair`, `ffi_toarray_from_owned_result`, `ffi_borrowed_result_view`.

Negative (`err/`): `ffi_no_contract`, `ffi_takes_managed_direct`, `ffi_frees_on_managed`, `ffi_copy_struct_with_ref`, `ffi_copy_struct_with_array_field`, `ffi_write_to_immutable`, `ffi_write_shared_no_sync`, `ffi_borrow_escapes_to_field`, `ffi_borrow_returned`, `ffi_use_after_move`, `ffi_double_free`, `ffi_alloc_dealloc_mismatch`, `ffi_maybe_moved_at_join`, `ffi_retain_unshared`, `ffi_retain_no_release`, `ffi_unref_twice`, `ffi_unref_after_release`, `ffi_retain_token_leaks`, `ffi_retain_outside_unsafe`, `ffi_async_without_retains`, `ffi_unsafe_not_marked`. Each has an expected message substring, as the existing harness does.

Positive retention tests: `ffi_retain_release_callback`, `ffi_retain_outlives_last_ref` (the last Gort reference is dropped before the callback fires; the counting fixture checks the object is freed exactly once, after it).

Prototype programs (phase 6; they demonstrate the model rather than test one rule): the shared counter (write `sync` covers read-modify-write; a read snapshot of an integer outlives the block; a copied reference needs `sync` again; a lock-dependent reference cannot leave the block; access outside `sync` is a compile error), a curl binding (copy case, then retained `POSTFIELDS`), and a SQLite binding (transient, destructor, and statement lifetime). Bindings may be drafted from headers and docs, but review and tests are driven by the documented ownership, error and cleanup paths.

Trap/run: `trap/ffi_null_owned_result`, a leak check that runs the generated C under a counting allocator and asserts balance for every `ok` test, plus ASan/UBSan for the fixtures.

## 7. Trust boundary (to be documented in spec 5.2 and the manual)

The compiler enforces only the Gort side. It **cannot** detect that C code: frees or reallocates a borrowed pointer; keeps a pointer beyond a borrow; reads or writes beyond `bounds`; violates `reads` (writes) or locks; uses the wrong deallocator internally; calls back on a foreign thread into non-`Never` code; or lies about conditional transfer. A wrong contract is memory-unsafe exactly as a wrong `unsafe` block is. Mitigations that exist: contracts are machine-readable and reviewable in one place; `--unsafe` and a contract listing for audit; debug builds (optional) may poison the borrow, run ASan, and wrap allocations in guard pages; the standard-library bindings are the only contracts shipped as trusted.

Remaining limitations: nested pointer layouts are not verifiable by Gort; the `takes`-on-success convention covers return-value conditions only (not out-parameters, **Open**); `Foreign` is affine but C aliasing of its pointer after transfer is invisible; allocator mismatch inside C is invisible.

## 8. Phases

| Phase | Deliverable | Notes |
|---|---|---|
| 0 | This plan, spec 5.2 rewrite, decisions D19 draft; settle syntax **Opens** against `parser.rs` | docs only |
| 1 | Parameter attribute syntax; contracts in `ast`/`hir`; R3, R8 for existing array and handle externs; all existing `extern` bindings in `gort/` annotated; defaults fixed so current tests pass | no codegen change besides carrying the data |
| 2 | `layout struct` verification; `takes` on flat arrays and `cstr`; allocator declarations and pairing (R1, R2, R6); conditional transfer for managed arguments | codegen copy path; counting allocator fixture |
| 3 | `Foreign<T,A>`, `ForeignArray`, `ffi` stdlib, R7 dataflow, scope cleanup, `owned` results | new `ffi.rs` pass; wrappers become possible |
| 4 | `borrowed from=` statically; replace runtime `gort_xarr` range check where contracted; R5 escape rule on foreign results; `--unsafe` audit listing | removes runtime check cost |
| 5 | unsafe `ffi.retain`/`ffi.unref` with affine tokens; `retains release=` sugar; `async` and foreign-thread rules; likely restricted to shared types | may be cut |
| 6 | Port `gort/redis` and `gort/http` bindings to the contracts; curl and SQLite prototype bindings; counter demo against its Rust `Arc<RwLock>` equivalent; ASan/leak CI over `ok/` | proof on real libraries |

Open items to resolve before phase 1: attribute spelling vs placement (before the type vs after the parameter list), whether `layout struct` is a keyword or an attribute, default contract for existing bindings, and whether child frees are synthesised (2.3).
