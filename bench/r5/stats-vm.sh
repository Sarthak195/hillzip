#!/bin/bash
# Runs ON a bench VM as the bench user (who has sudo); started detached by bench/r5/stats-run.sh, which has put the hz
# trees in ~/r5/trees/<name>/ and this folder's scripts in ~/r5/. Copies the data sets and paca v4 (d49c133, clang
# build) into a fresh hzext folder, runs stats-inner.sh there as hzext under the exclusive scoring lock (so no score
# or ad-hoc work runs at the same time), copies the JSON lines back and removes the folder.
# usage: bash stats-vm.sh <tag> <set_name=dir>...   env: CODECS (required), PASSES=3, RD=3, TMO=600
# Output: ~/r5/stats-<tag>.jsonl and .err, then ~/r5/stats-<tag>.done
set -u
TAG=$1; shift; D=~/r5; cd $D || exit 1; rm -f stats-$TAG.done
: "${CODECS:?set CODECS}"
H=$(sudo -u hzext mktemp -d /home/hzext/r5.XXXX); echo "workdir $H"
for a in "$@"; do   # set_name=path[,path...]: each path a folder (all its files) or one file
  n=${a%%=*}; sudo mkdir -p "$H/data/$n"
  IFS=, read -r -a PS <<< "${a#*=}"
  for p in "${PS[@]}"; do
    if sudo test -d "$p"; then sudo bash -c "cp -a '$p'/. '$H/data/$n/'"; else sudo cp -a "$p" "$H/data/$n/"; fi
  done
done
sudo cp -r $D/trees "$H/trees"; sudo cp $D/stats-inner.sh "$H/"
sudo cp /home/hzext/ext-paca/paca-v4-clang/codec/paca "$H/pacav4"; sudo chown -R hzext:hzext "$H"
sudo -u hzext bash -c "cd $H && flock /opt/hzbench env VM=$(hostname) TAG=$TAG CODECS='$CODECS' PASSES=${PASSES:-3} RD=${RD:-3} TMO=${TMO:-600} bash stats-inner.sh $H/data > out.jsonl 2> out.err"; rc=$?
sudo cp "$H/out.jsonl" "$D/stats-$TAG.jsonl"; sudo cp "$H/out.err" "$D/stats-$TAG.err"
sudo chown "$(id -un):$(id -gn)" $D/stats-$TAG.jsonl $D/stats-$TAG.err
sudo rm -rf "$H"; echo "stats-$TAG rows $(wc -l < $D/stats-$TAG.jsonl), exit $rc"
[ $rc = 0 ] && touch $D/stats-$TAG.done || touch $D/stats-$TAG.failed   # stats-fetch.sh copies only .done runs
