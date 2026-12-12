#!/bin/bash
P=/home/jallen/tmp/claude/feedprof; F=/home/jallen/git/gort/gort/feed
export SQLITE_PATH=$P/db.db JWT_SECRET=twelve-dollar-challenge HOST=0.0.0.0 PORT=3000 PROF_OUT=$P/prof.txt
LD_PRELOAD=$P/prof.so taskset -c 2 bash -c 'ulimit -n 65535; exec '$F'/bin/feed --port=3000 --db=$SQLITE_PATH --secret=$JWT_SECRET' > $P/server.log 2>&1 &
for _ in $(seq 30); do curl -sf -m 1 http://127.0.0.1:3000/health >/dev/null && break; sleep 1; done
SP=$(pgrep -x feed | head -1); echo "server pid $SP"
node $F/bench/loadmp.mjs 65000 60 90 http://127.0.0.1:3000 $SP 4-15,20-31 | tail -1 > $P/load.json
kill -USR1 $SP; sleep 1; kill $SP; echo done
