Median requests per second, `ab -k -c 64`, four workers, `-O2`.

| path | ref (plain) | --atomic-refs | plain / atomic |
|---|---|---|---|
| /health | 244252 | 249215 | 0.980 |
| /kv/a | 266221 | 270535 | 0.984 |
