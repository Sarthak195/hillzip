#!/bin/bash
# Run as root (the held-out files are root-only): compressed size and round trip of the final code per held-out
# file. Sizes do not depend on the machine, so no timing is taken.
set -u
B=$1   # directory holding max-hz and fast-hz
for f in /srv/ho/all/*; do
  for t in max fast; do
    "$B/$t-hz" c < "$f" > /root/hzs.z; o=$(stat -c %s /root/hzs.z)
    ok=false; "$B/$t-hz" d < /root/hzs.z | cmp -s - "$f" && ok=true
    printf '{"who":"hz-%s","file":"%s","in":%s,"out":%s,"ok":%s}\n' "$t" "$(basename "$f")" "$(stat -c %s "$f")" "$o" "$ok"
  done
done
rm -f /root/hzs.z
