#!/bin/bash
SERVERS=(1.baseline_basic/build/baseline_basic 2.epoll_master/build/epoll_master 3.io_uring_lord/build/io_uring)
RUNS=5
for r in $(seq $RUNS); do
  for s in "${SERVERS[@]}"; do
    taskset -c 2 ./$s & PID=$!
    sleep 1
    curl -s localhost:8082/ | cmp - index.html || { echo "BAD $s"; kill $PID; continue; }
    taskset -c 4-7 wrk -t4 -c100 -d5s http://127.0.0.1:8082/ > /dev/null
    taskset -c 4-7 wrk -t4 -c100 -d30s --latency http://127.0.0.1:8082/ \
      > results/${s}_run${r}.txt
    kill $PID; wait $PID 2>/dev/null
    sleep 60
  done
done
grep -H "Requests/sec" results/*.txt
