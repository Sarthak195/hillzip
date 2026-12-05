#!/bin/bash
# Stops any paca compression running longer than LIMIT seconds (default 150) on this VM until the chain is done, and logs
# what it stopped. Added during the run on hzb3: paca -9 was still compressing the MinGW slice at 100 MB after 6 minutes
# of CPU, where it needs 5 to 20 s on the other 50 MB slices.
LIMIT=${LIMIT:-150}; LOG=~/cmp4/x-paca-killed.txt
while [ ! -f ~/cmp4/x-chain.done ]; do
  ps -eo pid=,etimes=,args= | awk -v l=$LIMIT '$2 > l && ($3 ~ /\/paca$/ || $3 ~ /\/pacanew$/) && $5 == "c"' | while read -r pid et cmd; do
    echo "$(date -u +%FT%TZ) stopped pid $pid after ${et}s: $cmd" >> $LOG; sudo kill -9 $pid
  done
  sleep 5
done
