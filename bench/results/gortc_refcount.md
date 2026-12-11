Median picoseconds per iteration, gortc output, `-O2`, one thread pinned to one core.

| workload | ref | shared | ref built with --atomic-refs | shared / ref |
|---|---|---|---|---|
| store | 555 | 7235 | 7245 | 13.0x |
| sync | 542 | 7777 | 8500 | 14.3x |
| alloc | 825 | 4528 | 4523 | 5.5x |
| list | 4891 | 57317 | 27480 | 11.7x |
