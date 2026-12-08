#!/bin/bash
# Runs ON the bench VM. Portability and determinism check for every track (env TRACKS, default "max fast ultra"):
# builds each track natively (aarch64, NEON/CRC/asm paths) and for x86-64 (portable
# paths, run under qemu-user), then per file: compress on both, compare the bytes
# (the encoder must not depend on the architecture), and decode each stream with the
# other architecture's binary (format and CRC paths must agree).
# usage: [TRACKS="max fast ultra"] bash port-vm.sh <dir holding the track dirs> <file>...
# Round 9 on: track turbo1 without a turbo1 dir is turbo's code compressing with `hz c -1` (turbo -1 folded into turbo).
set -uo pipefail
D=$1; shift; TRACKS=${TRACKS:-max fast ultra}
src() { if [ "$1" = turbo1 ] && [ ! -d "$D/turbo1" ] && [ -d "$D/turbo" ]; then echo turbo; else echo "$1"; fi; }
carg() { if [ "$(src "$1")" != "$1" ]; then echo -1; fi; }
for t in $TRACKS; do
  rm -rf "$D/arm-$t" "$D/x86-$t"; cp -r "$D/$(src $t)" "$D/arm-$t"; cp -r "$D/$(src $t)" "$D/x86-$t"
  make -s -C "$D/arm-$t" clean >/dev/null; make -s -C "$D/arm-$t" >&2 || { echo "$t: arm build failed"; exit 1; }
  make -s -C "$D/x86-$t" clean >/dev/null
  make -s -C "$D/x86-$t" CC=x86_64-linux-gnu-gcc CFLAGS="-O2 -std=gnu11 -Wall -Wextra -static" >&2 || { echo "$t: x86 build failed"; exit 1; }
done
one() {  # track file
  local t=$1 f=$2 n; n=$(basename "$f"); local w; w=$(mktemp -d); local a; a=$(carg "$t")
  "$D/arm-$t/build/hz" c $a < "$f" > "$w/a.z"; qemu-x86_64 "$D/x86-$t/build/hz" c $a < "$f" > "$w/x.z"
  local same=DIFFER; cmp -s "$w/a.z" "$w/x.z" && same=same
  local xd=FAIL ad=FAIL
  qemu-x86_64 "$D/x86-$t/build/hz" d < "$w/a.z" | cmp -s - "$f" && xd=ok
  "$D/arm-$t/build/hz" d < "$w/x.z" | cmp -s - "$f" && ad=ok
  echo "$t $n arm=$(stat -c %s "$w/a.z") x86=$(stat -c %s "$w/x.z") bytes:$same x86-decodes-arm:$xd arm-decodes-x86:$ad"
  rm -rf "$w"
}
export -f one src carg; export D TRACKS
for f in "$@"; do for t in $TRACKS; do echo "$t $f"; done; done | xargs -P 6 -n 2 bash -c 'one "$0" "$1"'
