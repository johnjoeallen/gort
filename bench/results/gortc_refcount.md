Median picoseconds per iteration, gortc output, `-O2`, one thread pinned to one core.

| workload | ref | shared | ref built with --atomic-refs | shared / ref |
|---|---|---|---|---|
| store | 892 | 7239 | 7247 | 8.1x |
| sync | 542 | 7782 | 8508 | 14.4x |
| alloc | 1739 | 4533 | 4523 | 2.6x |
| list | 6506 | 58066 | 28027 | 8.9x |
