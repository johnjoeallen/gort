# Where the feed server's CPU goes at 65,000 users

One instrumented run: server on one core, 65,000 users, 60 s ramp + 90 s hold, 860,189 requests, 0% errors. An LD_PRELOAD shim (`bench/feedprof/prof.c`) times each libc and SQLite call; total CPU is user 16.1 s + system 5.9 s from getrusage.

| Where | CPU s | us/request | share |
|---|---:|---:|---:|
| sqlite3_step (the queries) | 8.62 | 10.03 | 39% |
| sqlite3 reset, bind, column reads | 1.96 | 2.27 | 9% |
| send | 3.75 | 4.36 | 17% |
| recv | 0.74 | 0.86 | 3% |
| accept4, close, epoll_ctl, setsockopt | 0.66 | 0.77 | 3% |
| everything else (Gort code, JSON in native.c, JWT, scheduler, shim timer overhead) | 6.33 | 7.36 | 29% |
| **total** | **22.06** | **25.64** | 100% |

Notes
- The shim adds two clock reads per call, about 84 million calls in this run, so the run costs 25.5 us/request against 21.2 without it. The overhead lands partly inside the timed rows (mostly the SQLite column reads, about 22 ns per call, most of it the timer) and partly in the last row. Read the shares as approximate.
- sqlite3_step is called 10.5 times per request on average (a `GET /feed` returns 20 rows, each with a correlated `count(*)` over likes), and costs about 950 ns per call.
- `send` is mostly kernel time. On loopback the sender also pays for the receiver's softirq work, so it is higher than on a real network card.
- user vs system CPU: 73% / 27%.
- Not profiled: the time inside Gort-compiled code, which is part of the last row. A sampling profiler needs `perf_event_paranoid` lowered; I left the kernel setting alone.
