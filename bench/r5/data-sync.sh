#!/bin/bash
# Laptop side: give every bench VM the same data sets for the round 5 stats runs, under the shared scoring lock.
# - /srv/x: the three 50 MB slices of the extra-data pass (bench/x/chain-x-hzb3.sh), cut from /srv/fresh-src on each
#   VM that lacks them, checked against hzb3's SHA-256 (results/r5/data-sha256.txt).
# - /srv/pc/{train,holdout}: paca's own corpus as bench/x/x-corpus.py built it on hzb2, copied to every VM.
# Both folders are root-only (700), like the held-out and blind sets.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"; mkdir -p results/r5
S=$(mktemp -d); trap 'rm -rf "$S"' EXIT
LOCK='flock -s -w 3600 /opt/hzbench'
ssh hzb2 "sudo -n tar -C /home/hzext/ext-paca/paca-new/corpora -cf - train holdout" > "$S/pc.tar"
for h in hzb hzb2 hzb3; do
  ssh "$h" "$LOCK sudo -n bash -c 'set -e; F=/srv/x; SRC=/srv/fresh-src; mkdir -p \$F; chmod 700 \$F
    [ -s \$F/wiki-enwik9-at900M ] || { unzip -p \$SRC/enwik9.zip enwik9 | tail -c +900000001 | head -c 50000000 > \$F/wiki-enwik9-at900M; }
    [ -s \$F/linux-6.12-tar-at1000M ] || { xz -dc \$SRC/linux-6.12.tar.xz | tail -c +1000000001 | head -c 50000000 > \$F/linux-6.12-tar-at1000M; }
    [ -s \$F/mingw-w64-gcc-tar-at100M ] || { /opt/base/bin/zstd -dcq \$SRC/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst | tail -c +100000001 | head -c 50000000 > \$F/mingw-w64-gcc-tar-at100M; }
    mkdir -p /srv/pc; chmod 700 /srv/pc; rm -rf /srv/pc/train /srv/pc/holdout; tar -xf - -C /srv/pc; chown -R root:root /srv/pc'" < "$S/pc.tar"
  ssh "$h" "sudo -n sh -c 'cd /srv && sha256sum x/* pc/train/* pc/holdout/*'" | sed "s#^#$h #"
done > "$S/sums"
awk '{print $2, $3}' "$S/sums" | sort | uniq -c | awk '$1 != 3 {bad=1; print "MISMATCH:", $0} END {exit bad}'
grep '^hzb3 ' "$S/sums" | cut -d' ' -f2- > results/r5/data-sha256.txt
echo "identical on all three VMs: $(wc -l < results/r5/data-sha256.txt) files"
