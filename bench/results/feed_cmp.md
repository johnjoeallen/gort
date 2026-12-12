feed server (twelve-dollar-server challenge API), 65,000 users, 60 s ramp + 120 s hold, 3 interleaved runs each, server on one core / 2 GB / 65,535 fds

| gortc | passes | req/s | p95 ms | p99 ms | server CPU % | us/req | peak MB |
|---|---|---|---|---|---|---|---|
| before the arena work (6b25c71) | 3/3 | 6880 | 0.74 | 3.60 | 15.5 | 22.5 | 568 |
| current | 3/3 | 6883 | 0.74 | 3.60 | 14.6 | 21.2 | 566 |
