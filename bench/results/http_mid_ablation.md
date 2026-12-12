# What made `gort/http-mid` faster: each runtime change on its own

None of these is a language feature. They are changes to the C runtime that gortc embeds (`gortc/src/gort_rt0.h`), so no Gort program changes.
Same machine and method as `http_mid_cmp.md`: server on cores 0-3 with four workers, the repo's 4-thread loadgen (`GET /`) on cores 8-15, seven interleaved runs per variant, a 3 s warm-up, medians.
The five runtimes are in `bench/ablation/`; `bench/run_http_mid_ablation.sh` builds `http-mid` against each in a scratch copy of gortc and runs them. Raw runs: `http_mid_ablation.txt`.

| | Runtime | Requests/s (min-max) | p99 | Against V0 |
|---|---|---|---|---|
| V0 | typed chunk arenas only; strings, arrays and extern structs count live objects in one shared atomic | 598,879 (593,977-601,953) | 146 us | baseline |
| V2 | V0 + array-header pool (shared atomic kept) | 620,476 (615,223-622,760) | 149 us | **+3.6%** |
| V1 | V0 + per-thread live count (no header pool) | 854,881 (849,988-862,439) | 100 us | **+42.7%** |
| V3 | V0 + both | 879,819 (872,030-881,315) | 93 us | +46.9% |
| V4 | V3 + size-class pool for string data and array runs (current) | 895,033 (885,251-899,013) | 97 us | +49.5% |

## Reading it

- **The per-thread live count is almost all of it: +42.7% alone.** Every string, array and slice header allocated or freed did a `lock`-prefixed add or subtract on one global counter that only the exit-time leak check reads. A request does about 50 of those, from four workers, so the counter's cache line bounced between cores on every request. Replacing it by a plain per-thread counter, summed at exit, removed the contention. This is more a defect fixed than an optimisation: the counter existed only to find leaks.
- **The array-header pool is small on its own: +3.6%.** With the shared counter still in place, the workers were waiting on the counter, so cheaper allocation barely showed. Once the counter is per-thread the pool adds another +2.9% (V1 to V3).
- **The size-class pool adds +1.7% (V3 to V4).** It takes `malloc` calls per request from 37 to 2 and is close to the noise band, so on this workload glibc's thread cache was already doing the job. It is worth having for allocation-heavy code, not for this server.
- **The parts do not add:** 3.6% + 42.7% is below the 46.9% measured together, because the contention hid the header pool's gain in V2.

Earlier I put the 48% gain on "the array-header pool and the per-thread count" together and explained it as counter contention without measuring it. This run measures it: the counter was the cause.

## Caveats

One machine, one workload (`GET /`), four workers. The loadgen's four threads may cap the V3 and V4 figures. V0's baseline here (599k) is the typed-arena build and sits a little above the 589-596k measured earlier on the pre-arena runtime. The variants were built by editing the header: V1 and V2 each undo one change of V3 by hand, so they are faithful to V3 but are not commits in the history.
