#!/bin/bash
ulimit -n 65535
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT" || exit 1

[ -f index.html ] || cp 1.baseline_basic/index.html . || exit 1
mkdir -p results
rm -f results/*.txt

declare -A BIN=(
  [baseline]="$ROOT/1.baseline_basic/build/baseline_basic"
  [epoll]="$ROOT/2.epoll_master/build/epoll_master"
  [uring]="$ROOT/3.io_uring_lord/build/io_uring"
)
ORDER=(baseline epoll uring)
RUNS=5

for s in "${ORDER[@]}"; do
  [ -x "${BIN[$s]}" ] || { echo "missing binary: ${BIN[$s]}"; exit 1; }
done
if ss -ltn | grep -q ':8082 '; then
  echo "port 8082 is busy, stop the other server first"
  exit 1
fi

for r in $(seq $RUNS); do
  for s in "${ORDER[@]}"; do
    out="results/${s}_run${r}.txt"
    taskset -c 2 "${BIN[$s]}" > /dev/null 2>&1 & PID=$!
    sleep 1

    if ! curl -s 127.0.0.1:8082/ | cmp -s - index.html; then
      echo "BAD reply: $s run $r" | tee "$out"
      kill $PID 2>/dev/null; wait $PID 2>/dev/null
      sleep 5
      continue
    fi

    taskset -c 4-7 wrk -t4 -c100 -d5s http://127.0.0.1:8082/ > /dev/null
    taskset -c 4-7 wrk -t4 -c100 -d30s --latency http://127.0.0.1:8082/ > "$out"

    if kill -0 $PID 2>/dev/null; then
      echo "fds: $(ls /proc/$PID/fd | wc -l)  rss_kb: $(awk '/VmRSS/{print $2}' /proc/$PID/status)" >> "$out"
    else
      echo "SERVER DIED" >> "$out"
    fi

    kill $PID 2>/dev/null; wait $PID 2>/dev/null
    echo "done: $s run $r"
    sleep 60
  done
done

echo "---- invalid runs ----"
for f in results/*.txt; do
  grep -qE "Socket errors|Non-2xx|SERVER DIED|BAD reply" "$f" && echo "INVALID $f"
done
echo "---- results ----"
grep -H -E "Requests/sec|99%|fds:" results/*.txt | tee results/summary.txt
