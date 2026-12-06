#!/bin/bash
# Re-test PRs runablehq/paca#9 (gcc tbl syntax) and #11 (make test-c) from fresh clones of the pushed fork branches,
# against an unpatched clone of d49c133. Run as hzext on an aarch64 PR VM: ssh hzp3 "sudo -u hzext -H bash -s" < this
set -u
W=~/pr/retest; rm -rf "$W"; mkdir -p "$W"; cd "$W" || exit 1
IN=~/pr/in; BASE=~/pr/base/codec/paca
clone() { git clone -q --branch "$1" https://github.com/Sarthak195/paca "$2" && echo "$2: $(git -C "$2" log -1 --format='%h %s' | cut -c1-70)"; }

echo "== #9 gcc: fresh clones of upstream d49c133 and fork fix/gcc-tbl"
git clone -q https://github.com/runablehq/paca up && git -C up checkout -q d49c133
clone fix/gcc-tbl gcc
(cd up && make -j2 > g.log 2>&1; echo "base  make (gcc): exit $? tbl-errors $(grep -c 'unknown mnemonic' g.log)")
(cd gcc && make -j2 > g.log 2>&1; echo "patch make (gcc): exit $? warnings $(grep -c 'warning:' g.log) errors $(grep -c 'error:' g.log)")
cp -r gcc gccclang && (cd gccclang && make clean > /dev/null 2>&1; make -j2 CC=clang > c.log 2>&1; echo "patch make CC=clang: exit $? warnings $(grep -c 'warning:' c.log)")
words() { objdump -d "$1" | awk -F'\t' '/^ *[0-9a-f]+:\t/ {print $2}' | tr -d ' '; }
echo "objdump words: base-clang $(words ~/pr/base/codec/paca_turbo_arm64.o | md5sum | cut -c1-8)  patch-gcc $(words gcc/codec/paca_turbo_arm64.o | md5sum | cut -c1-8)  patch-clang $(words gccclang/codec/paca_turbo_arm64.o | md5sum | cut -c1-8)  count $(words gcc/codec/paca_turbo_arm64.o | wc -l)"
G=$W/gcc/codec/paca
for f in readme.md cxx.exe tar50M; do
  timeout 120 "$G" -1 c $IN/$f g.p; timeout 120 "$BASE" -1 c $IN/$f b.p; timeout 120 "$G" d g.p g.o; d=$?
  echo "gcc -1 $f: stream==base-clang $(cmp -s g.p b.p && echo yes || echo NO) d=$d exact=$(cmp -s $IN/$f g.o && echo yes || echo NO)"
done
for l in 1 2 3 4 5 6 7 8 9 10; do timeout 120 "$G" -$l c $IN/readme.md r.p; timeout 120 "$G" d r.p r.o; printf -- "-%s:%s " $l "$(cmp -s $IN/readme.md r.o && echo ok || echo BAD)"; done; echo "(gcc build, readme.md all levels)"
(cd gcc && make test-c 2>&1 | tail -1)

echo "== #11 test-c: fork fix/test-c-exit vs upstream d49c133"
clone fix/test-c-exit tc
(cd tc && make -j2 CC=clang > b.log 2>&1; echo "build exit $?")
for T in up tc; do
  ( cd $T
    [ -x codec/paca ] || cp ../tc/codec/paca codec/paca  # up/ was built with gcc above and failed; reuse the same binary
    cp codec/paca codec/paca.real
    out=$(make test-c 2>&1); echo "$T real binary:      exit $?  $(echo "$out" | grep -E 'PASS|FAIL' | tr -s ' ')"
    printf '#!/bin/sh\nfor last; do :; done\necho garbage > "$last"\n' > codec/paca; chmod +x codec/paca
    out=$(make test-c 2>&1); echo "$T garbage stand-in: exit $?  $(echo "$out" | grep -E 'PASS|FAIL' | tr -s ' ')"
    printf '#!/bin/sh\nexit 1\n' > codec/paca
    out=$(make test-c 2>&1); echo "$T exit-1 stand-in:  exit $?  $(echo "$out" | grep -E 'PASS|FAIL' | tr -s ' ')"
    printf '#!/bin/sh\nfor last; do :; done\nfor a; do [ -f "$a" ] && [ "$a" != "$last" ] && cp "$a" "$last"; done; exit 0\n' > codec/paca
    out=$(make test-c 2>&1); echo "$T copy-all stand-in: exit $?  $(echo "$out" | grep -E 'PASS|FAIL' | tr -s ' ')"
    mv codec/paca.real codec/paca )
done
(cd tc && make test > t.log 2>&1; echo "tc make test: exit $? $(grep -cE 'PASS|OK' t.log) pass lines, $(grep -c FAIL t.log) FAIL lines")
ls -d /tmp/tmp.* 2>/dev/null | wc -l | xargs echo "leftover /tmp/tmp.* dirs:"
echo RETEST_DONE
