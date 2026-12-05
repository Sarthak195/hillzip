#!/bin/bash
# Runs ON the bench VM. Sizes of xz -9e with each of its own filters, per file, so
# hz's automatic filters can be compared with what xz reaches when the right filter is
# picked by hand for every file (an oracle choice that favours xz). Sizes only.
# usage: bash xzfilters-vm.sh <corpus_dir>   (the held-out corpus needs sudo)
set -uo pipefail
for f in "$1"/*; do for v in plain x86 arm64 delta1 delta2 delta4 delta8; do echo "$f $v"; done; done |
xargs -P 4 -n 2 bash -c '
f=$0; v=$1
case $v in
  plain) o="-9e" ;; x86) o="--x86 --lzma2=preset=9e" ;; arm64) o="--arm64 --lzma2=preset=9e" ;;
  delta*) o="--delta=dist=${v#delta} --lzma2=preset=9e" ;;
esac
s=$(/opt/base/bin/xz -T1 -c $o < "$f" | wc -c)
echo "{\"file\":\"$(basename "$f")\",\"variant\":\"$v\",\"out\":$s}"'
