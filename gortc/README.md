# gortc

The Gort compiler: a Rust front end (lexer, parser, name resolution and type checking, lowering to a typed tree), a sharing
and effect analysis, and a C emitter. It compiles Gort to one C file and runs it through `cc`. It is partial: the memory
model, exceptions, generics, `sync`, `extern` and aspects work; resumable frames and a compiled scheduler do not exist yet.
The roadmap and the state of each feature are in [`docs/architecture/compiler.md`](../docs/architecture/compiler.md).

```
cargo build --release
gortc run   [--notes] [--sanitize] FILE.gort...     # build and run
gortc build -o OUT [--sanitize] [--keep-c] FILE...  # compile to an executable
gortc emit  FILE.gort...                            # print the generated C
gortc check FILE.gort...                            # type-check and sharing-check only; no `main` needed
cargo test                                          # every program under tests/, under ASan and UBSan
```

Other flags: `--effects` (functions that may park), `--instances` (generic instances), `--owns` and `--infer-owns` (fields that
could be declared `owns`), `--atomic-refs` (give every `ref` object the shared layout, to measure both ways), `--link FILE.c`
(compile and link the C side of `extern` declarations, for example `rt/posix.c`).

`--notes` prints, for each `let a = new T {..}`, whether `a` is **scope-owned** (a bare body in the C frame) or
**counted** (a `Ref<T>` from allocation) and which line made it counted (D18 item 5), and lists each aspect-woven join point.

## What it compiles

Packages (several files and folders, `import`), `const`, top-level `let`, `fn`, `struct` and `enum` (any payload) with fields,
defaults, inline functions, `static fn`, `cleanup()`, out-of-line `fn T::name`, generic structs and enums (monomorphised).
Types: `bool`, the integer types, `f64`, `String`, `Duration`/`Instant`, structs (values),
`Ref<T>`, `ref`/`shared` kinds, `Array<T>` (growable, views by slicing), optionals, function types, `Map<K,V>` (written in
`src/prelude.gort`). Statements: `let`/`var`, assignment, `if`, `while`, `for (x in ..)`, `loop`, labeled `break`/`continue`,
`return`, `throw`, `try`/`catch` with `throws`, `switch`, `sync (reads ..; writes ..) { }`. Expressions: slices, ternary, `as`,
`new`, `secured { }`, `heap { }` and `stack { }` blocks with `reveal` (D21, `src/secure.rs`), anonymous functions (captures only to `extern` functions), unit literals (`2.s`, `16.kb`), `json.parse<T>`. `main` may
take a config struct read from `--name=value`. `extern fn`, `extern struct`, `extern sync struct`, `extern impl` and
`extern let` are checked and emitted as C prototypes; `parks` marks a function that may wait. Aspects (`aspect`, `@around`,
`@before`, `@after`, ...) are woven before typing (`src/weave.rs`, D19).

Not yet: interfaces and `with` embedding, generic functions, `WeakRef`, `spawn` and resumable frames (so virtual-thread parking is not compiled end
to end), flow narrowing of optionals (a checked unwrap stands in), separate compilation (`.smod`), and the FFI memory model
([plan](../docs/architecture/ffi-memory-model.md)). Unsupported features are rejected with a message that says so.

## What it enforces

- **Values and handles.** A struct without `Ref` is a value, copied field by field; handle fields take a count and the
  copy drops it. `Ref<T> = Point` needs an explicit `new`.
- **Counted or scope-owned, per `new` site.** Decided from the function's own text (any conversion to a `Ref` on any path
  makes the site counted). Nothing moves after allocation.
- **Deterministic drops.** Locals drop in reverse order on every exit path (`return`, `break`, `continue`, scope end).
  Temporaries die at the end of their statement, or of the operand of `&&`/`||` they belong to. Arguments are copies the
  callee owns.
- **Sharing.** A mutable field of an object other than a provably local one is touched only inside a `sync` block (`src/share.rs`); a `ref` object needs none. The may-park effect is inferred (`--effects`) and `fn[nopark]` and `cleanup()` are checked against it.
- **No copy of a value with `cleanup()`** (it would run twice), directly or inline.
- `let` bindings and parameters are immutable, including fields of a struct value.
- Integer arithmetic wraps to its type, `i8` to `u16` included (C would compute those as `int`).
- Bounds, division by zero and assertions trap with exit code 101. A run that ends with a counted object live fails with
  exit code 70: the generated `main` checks it.

## Layout

| File | Role |
|---|---|
| `src/lexer.rs`, `src/parser.rs`, `src/ast.rs` | source to syntax tree. Statements end at `;`, `}` or a line break |
| `src/weave.rs` | aspect weaving on the syntax tree, before typing |
| `src/sema.rs`, `src/hir.rs` | resolution, types, conversions as explicit nodes, the counted/scope-owned decision, effects |
| `src/secure.rs` | what a `secured { }`, `heap { }` or `stack { }` block may not keep outside it, and which need no teardown |
| `src/share.rs` | sharing analysis: which accesses need a `sync` block, `owns` inference |
| `src/prelude.gort` | library types written in Gort (`Map`, `Range`, ...) |
| `src/codegen.rs` | ownership-aware C emission |
| `src/gort_rt0.h` | the runtime the C uses; embedded in every output |
| `rt/posix.c` | POSIX runtime for `--link`: scheduler workers, epoll, locks |
| `tests/{ok,err,trap,warn,infer}`, `tests/aspect/{ok,err}` | programs with expected output, rejections, traps, warnings, inference results |

`gort_rt0.h` reaches a counted object's control block only through `GORT_CTL`, `gort_new`, `gort_retain`,
`gort_release_last` and `gort_free` when it is an `extern` struct (a 16-byte header before the body). An ordinary struct lives in a typed
chunk, with its count entry apart from its body, in one of two layouts with their own C handle types. A `shared` object (`G_T_h`) has a
16-byte entry with an atomic count and the lock. A `ref` object (`G_T_h_p`) has a 4-byte count and nothing else. That count sticks at
4,294,967,295: such an object is never freed, its `cleanup()` does not run, and the program prints a warning once.
