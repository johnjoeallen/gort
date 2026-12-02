<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/logo-dark.svg">
    <img alt="Gort" src="docs/assets/logo-light.svg" height="200">
  </picture>
</p>

# Gort

**A small compiled language for network servers: C++-style value types, Go-style embedding, reference counting built into the language, and no garbage collector.**

Gort is a design for a small, statically typed language for network servers and services. Types are plain values, as in C++: a struct is stored inline and copied by value. Reuse is by composition, as in Go: a struct embeds other structs with `with` (their fields and functions are promoted) and satisfies interfaces with `:`, with no class inheritance. Sharing is explicit and counted: `Ref<T>`, `Array<T>` and `String` are language elements with built-in reference counts, so there is no tracing garbage collector and cleanup is deterministic. Concurrency is plain blocking-style code on virtual threads, and the compiler checks that shared mutable state is only touched inside a `sync` block. It compiles to C, through a compiler written in Rust (`gortc/`) that is still partial.

*Gort is also a small town in County Galway, in the west of Ireland. The name comes from the Irish word for a field.*

> [!NOTE]
> **Status.** Exploratory. `gortc/` is a working but incomplete compiler: it parses, type-checks and checks sharing (`sync`, counted or scope-owned objects, `extern` declarations), and emits C that `cc` builds into an executable. The `gort/` samples (`http-mini`, `http-mid`, `redis`) type-check against the runtime declarations; the servers that actually run are still the hand-written C in `c/generated/`, kept honest by tests and benchmarks. `sync` blocks are real (a lock in the object header, with a POSIX runtime in `gortc/rt/`), and the may-park effect is inferred; resumable frames are not generated yet, so virtual-thread parking is not compiled end to end. What is built and what is plan is tracked in [the compiler page](docs/architecture/compiler.md).

## What this is

A record of how the design got where it is: what was measured, what was decided and why, and what turned out to be wrong. Each step started as a question and ended as a number or a rule.

[Start the journey](docs/journey/index.md) · [Decisions so far](docs/decisions.md) · [The full design](gort-design.md) · [The docs site](https://johnjoeallen.github.io/gort/)

## The design in six lines

1. Plain values carry no reference-count header; a `Ref<T>` is a counted handle to an object made by `new`, and `WeakRef<T>` breaks cycles.
2. Lifetimes are inferred, not written.
3. Shared state is accessed only inside `sync` blocks, which name each object as `reads` (shared with other readers) or `writes` (exclusive); entering one may park the virtual thread.
4. Nothing is hidden except virtual threads and parking: no implicit buffering, batching or retry.
5. Every unbounded input has a declared limit, enforced before the data is held.
6. Errors are exceptions declared with `throws`; cleanup never parks and never throws.

## The compiler

```
cd gortc && cargo build --release
gortc run   FILE.gort...            # build and run
gortc build -o OUT FILE.gort...     # compile to an executable (needs cc)
gortc emit  FILE.gort...            # print the generated C
gortc check FILE.gort...            # type-check and sharing-check only
cargo test                          # every program under gortc/tests/, under ASan and UBSan
```

Useful flags: `--notes` (which `new` objects are counted, and why), `--effects` (functions that may park), `--sanitize`, `--keep-c`, `--link FILE.c` (the C side of `extern` declarations). The accepted subset, the rules it enforces and the tests are described in [`gortc/README.md`](gortc/README.md); the roadmap is in [docs/architecture/compiler.md](docs/architecture/compiler.md). Test programs are in `gortc/tests/`: `ok` (output checked), `err` (must be rejected), `trap` (must fail at run time), `warn`, `infer`, `aspect`.

## The repository

```
gort-design.md     the design specification
gortc/               the compiler (Rust): lexer, parser, sema, sharing analysis, aspect weaving, C emitter; tests in tests/
gort/                Gort source only
  runtime/             the runtime's interface and the parts writable in Gort
  http-mini/ http-mid/ smaller HTTP samples that type-check under gortc
  feed/                feed-service sample and its benchmark
  http/                HTTP library and server.gort; styles/{cpp,java,mixed}/server.gort are the same server in three syntax styles
  redis/               mini-redis library and server.gort
  experiments/         handler classification study (older syntax)
c/                   C only
  runtime/             hand-written runtime: scheduler, buffers, I/O, sockets, locks (rt*.h)
  generated/           hand-written stand-ins for compiler output: http/, redis/ (each has server.c)
bench/               everything that measures or tests
  http/  redis/        build scripts, tests, load generators for each server
  c/ rust/ go/ java/   micro-benchmarks and comparators
  results/             recorded measurements and write-ups
tools/               gort2html.py (render a .gort file as HTML), camel.py (rename snake_case identifiers)
```

Naming: Gort identifiers (functions, methods, fields, parameters, locals) are camelCase; constants stay UPPER_CASE. The C may use underscores.
To run a server's tests: `cd bench/http && ./build.sh && ./run_tests.sh` (same for `bench/redis`).
