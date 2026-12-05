#!/bin/bash
# Stops any paca v4 compression that runs longer than the limit in ~/cmp4/v4-limit (seconds, default 600) until this VM's
# chain is done, and logs what it stopped. paca 7253b5b and 93e6b64 never finished compressing the MinGW slice at
# 100 MB (bench/x), so a stall is expected there and must not block the rest of the chain.
LOG=~/cmp4/v4-paca-killed.txt
while [ ! -f ~/cmp4/v4-chain.done ]; do
  LIMIT=$(cat ~/cmp4/v4-limit 2>/dev/null || echo 600)
  ps -eo pid=,etimes=,args= | awk -v l=$LIMIT '$2 > l && $3 ~ /\/pacav4$/ && $5 == "c"' | while read -r pid et cmd; do
    echo "$(date -u +%FT%TZ) stopped pid $pid after ${et}s (limit $LIMIT): $cmd" >> $LOG; sudo kill -9 $pid
  done
  sleep 5
done
