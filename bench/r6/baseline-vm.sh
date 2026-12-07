#!/bin/bash
# Runs ON a bench VM as the bench user (who has sudo), detached, started by baseline.sh, which has put this folder's
# files in ~/r6/base-<tag>/: assign.tsv (set, dir, rel, size per line), trees/<track>/, baseline.py, REV.
# Copies the assigned files and paca v4 (d49c133, clang build) into a fresh hzext folder, runs baseline.py there as
# hzext under the EXCLUSIVE scoring lock (waits for it; nothing else measures meanwhile), copies the rows back and
# removes the folder. usage: bash baseline-vm.sh <tag> <tracks, comma separated>
# Output: ~/r6/base-<tag>/out.jsonl, then out.done (or out.failed).
set -u
TAG=$1; TRACKS=$2; D=~/r6/base-$TAG; cd "$D" || exit 1; rm -f out.done out.failed
H=$(sudo -u hzext mktemp -d /home/hzext/r6b.XXXX); echo "workdir $H"
while IFS=$'\t' read -r s dir rel size; do
  sudo mkdir -p "$H/data/$s/$(dirname "$rel")" && sudo cp "$dir/$rel" "$H/data/$s/$rel"
done < assign.tsv
sudo cp -r trees "$H/trees"; sudo cp baseline.py assign.tsv "$H/"
sudo cp /home/hzext/ext-paca/paca-v4-clang/codec/paca "$H/pacav4"; sudo chown -R hzext:hzext "$H"
sudo -u hzext bash -c "cd $H && flock /opt/hzbench python3 -I baseline.py work --assign assign.tsv --data $H/data --trees $H/trees \
  --tracks $TRACKS --paca $H/pacav4 --rev $(cat REV) --vm $(hostname) --tmp $H > out.jsonl 2> out.err"; rc=$?
sudo cp "$H/out.jsonl" "$D/out.jsonl"; sudo cp "$H/out.err" "$D/out.err"; sudo chown "$(id -un):$(id -gn)" out.jsonl out.err
sudo rm -rf "$H"
echo "rows $(wc -l < out.jsonl), exit $rc"
[ $rc = 0 ] && touch out.done || touch out.failed
