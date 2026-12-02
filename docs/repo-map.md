# Repository map

```
gort-design.md     the design specification
gortc/               the compiler (Rust): src/ (lexer, parser, sema, share, weave, codegen, prelude.gort, gort_rt0.h), rt/posix.c, tests/{ok,err,trap,warn,infer,aspect}
gort/                Gort source only; every file starts with `package folder.path` (runtime, http, http.styles.cpp, redis, experiments, feed)
  runtime/             runtime interface and the parts writable in Gort
  http-mini/ http-mid/ smaller HTTP samples that type-check (and run, with rt/posix.c) under gortc
  feed/                feed-service sample and its benchmark
  http/                HTTP library (store.gort holds the process-wide state the handlers use) and server.gort; styles/{cpp,java,mixed}/server.gort are the same server in three syntax styles
  redis/               mini-redis library and server.gort
  experiments/         handler classification study
c/
  runtime/             hand-written runtime (rt*.h)
  generated/           hand-written stand-ins for compiler output: http/, redis/
bench/
  http/  redis/        build scripts, tests, load generators
  c/ rust/ go/ java/   micro-benchmarks and comparators
  results/             recorded measurements
tools/               gort2html.py, camel.py
docs/                this site; docs/architecture/ holds compilation, suspension and module design
```

Build the compiler with `cd gortc && cargo build --release`; `cargo test` runs its test programs. Run a server's tests with `cd bench/http && ./build.sh && ./run_tests.sh`, and the same in `bench/redis`.
