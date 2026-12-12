# What the leak counter costs http-mid once it is per-thread

`GET /`, 4 workers (cores 0-3), repo 4-thread loadgen (cores 8-15), 9 interleaved runs, same http-mid built twice with the current gortc at -O2.

| Build | Requests/s (median) | Range | p99 |
|---|---|---|---|
| default (leak check compiled out) | 900,523 | 895,684-904,357 | 96 us |
| `--leak-check` (per-thread live count + exit check) | 896,368 | 894,112-901,417 | 97 us |

The difference is +0.5%, inside the run-to-run range. With the counter per-thread (see http_mid_ablation.md) it costs almost nothing; the cost
was the single shared atomic, which is gone. The leak check is still opt-in: `gortc --leak-check`, and every `--sanitize` build (so the test suite
still fails with exit 70 on a leak). Reproduce with `bench/run_http_mid_leakcheck.sh [reps]`.
