#!/bin/bash
# Round 6 overlap check. Runs ON a bench VM as root (scoring lock taken SHARED and non-blocking, exit 75 = busy).
# Fingerprints (bench/r6/fp.c: 32-byte windows, rolling 64-bit hash, about 1 window in 256 kept) of the old reference
# groups, TRAIN and TEST, then for every file the share of its fingerprints found in each group, in two modes:
# 'plain' (bytes as they are) and 'ws' (ASCII whitespace dropped first, so re-wrapped text still matches).
#   old groups: silesia /data/climb, heldout /srv/ho, blind /srv/fresh, slices /srv/x, arenas /srv/pc, and the
#   full source streams enwik9 (enwik9.zip), linux (linux-6.12.tar.xz), mingw (the .pkg.tar.zst), canterbury
#   (cantrbry.tar.gz) from /srv/fresh-src.
#   Report 1 (OUT/train-vs-old.txt, also printed): every TRAIN file vs every old group.
#   Report 2 (OUT/test-report.txt, mode 600, NOT printed): every TEST file vs the old groups and vs TRAIN, and every
#   TRAIN file vs TEST. Only the number of flagged rows is printed for it.
# A '*' marks a share above 1% in any group. Only counts are printed, never file contents. A shared 32-byte
# window is cheap: license headers, tar padding, zero runs and boilerplate flag files that are not really copies,
# so read a flag as "look at this", not as proof. A file with few fingerprints (< 2000) has a noisy percentage.
# usage: overlap.sh [--train-root /data/t6] [--test-root /srv/test6] [--out /root/r6/overlap] [--rebuild-refs]
#   Files: OUT/fp (fingerprint files, root-only 700), OUT/*.txt. Memory: the references are about 16M fingerprints,
#   128 MB. Run time: a few minutes plus reading the sources once (about 5 GB).
set -uo pipefail
[ -n "${R6_LOCKED:-}" ] || exec env R6_LOCKED=1 flock -s -n -E 75 /opt/hzbench bash "$0" "$@"
HERE=$(cd "$(dirname "$0")" && pwd)
TRAIN=/data/t6; TEST=/srv/test6; OUT=/root/r6/overlap; REBUILD=0
while [ $# -gt 0 ]; do case $1 in
  --train-root) TRAIN=$2; shift 2;; --test-root) TEST=$2; shift 2;; --out) OUT=$2; shift 2;;
  --rebuild-refs) REBUILD=1; shift;; *) echo "bad arg $1" >&2; exit 2;; esac; done
umask 077; mkdir -p "$OUT/fp"; chmod 700 "$OUT" "$OUT/fp"
FP=$OUT/fp/fp
if [ ! -x "$FP" ] || [ "$HERE/fp.c" -nt "$FP" ]; then gcc -O2 -o "$FP" "$HERE/fp.c" || exit 1; REBUILD=1; fi
F=$OUT/fp

catdir() { find "$1" -type f 2>/dev/null | LC_ALL=C sort | xargs -r -d '
' cat; }
SRC=${R6_SRC:-/srv/fresh-src}      # R6_SRC and R6_GROUPS: for tests
shopt -s nullglob; MG=("$SRC"/mingw-w64-*.pkg.tar.zst); shopt -u nullglob; MINGW=${MG[0]:-}
# every reader gets an explicit file or '< /dev/null', so nothing can read this script's inherited stdin
declare -A STREAM=(
  [silesia]='catdir /data/climb'   [heldout]='catdir /srv/ho'   [blind]='catdir /srv/fresh'
  [slices]='catdir /srv/x'         [arenas]='catdir /srv/pc'
  [enwik9]="unzip -p '$SRC/enwik9.zip' < /dev/null"   [linux]="xz -dc '$SRC/linux-6.12.tar.xz' < /dev/null"
  [mingw]="/opt/base/bin/zstd -dcq '$MINGW' < /dev/null"   [canterbury]="tar -xzOf '$SRC/cantrbry.tar.gz' < /dev/null"
)
declare -A NEEDS=(   # what each group reads: a folder with files (d:) or a file (f:)
  [silesia]='d:/data/climb' [heldout]='d:/srv/ho' [blind]='d:/srv/fresh' [slices]='d:/srv/x' [arenas]='d:/srv/pc'
  [enwik9]="f:$SRC/enwik9.zip" [linux]="f:$SRC/linux-6.12.tar.xz" [mingw]="f:$MINGW" [canterbury]="f:$SRC/cantrbry.tar.gz"
)
OLD=(${R6_GROUPS:-silesia heldout blind slices arenas enwik9 linux mingw canterbury})   # R6_GROUPS: fewer groups, for tests
export -f catdir
is_built() { [ -s "$F/$1.bin" ] && [ -s "$F/$1.w.bin" ]; }
bad=()
for g in "${OLD[@]}"; do [ -n "${STREAM[$g]:-}" ] || bad+=("$g: unknown group"); done
[ ${#bad[@]} -eq 0 ] || { printf 'overlap: %s
' "${bad[@]}" >&2; exit 1; }
# fail early, before hours of fingerprinting: every input of a group that has to be built must exist
for g in "${OLD[@]}"; do
  if [ "$REBUILD" = 1 ] || ! is_built "$g"; then
    w=${NEEDS[$g]}; p=${w#?:}
    case $w in
      d:*) [ -n "$(find "$p" -type f -print -quit 2>/dev/null)" ] || bad+=("$g: no files under $p") ;;
      f:*) [ -n "$p" ] && [ -s "$p" ] || bad+=("$g: input missing or empty: ${p:-$SRC/mingw-w64-*.pkg.tar.zst (the glob matches nothing)}") ;;
    esac
  fi
done
[ ${#bad[@]} -eq 0 ] || { echo "overlap: reference inputs missing:" >&2; printf '  %s
' "${bad[@]}" >&2; exit 1; }
build_ref() { # name, stream command -> fp/<name>.bin and fp/<name>.w.bin
  local n=$1; shift
  if [ "$REBUILD" = 0 ] && is_built "$n"; then return; fi
  echo "fingerprinting group $n" >&2
  bash -c "$*" < /dev/null | "$FP" -o "$F/$n.bin" -W "$F/$n.w.bin" || { echo "group $n failed" >&2; rm -f "$F/$n.bin" "$F/$n.w.bin"; }
}
for g in "${OLD[@]}"; do build_ref "$g" "${STREAM[$g]}"; done
# every expected group must now have non-empty fingerprint files: a group left out would silently weaken the check
bad=(); for g in "${OLD[@]}"; do is_built "$g" || bad+=("$g"); done
[ ${#bad[@]} -eq 0 ] || { echo "overlap: reference group(s) missing or empty after the build: ${bad[*]}" >&2; exit 1; }

have_test=0; [ -d "$TEST" ] && [ -n "$(ls -A "$TEST" 2>/dev/null)" ] && have_test=1
[ -n "$(find "$TRAIN" -type f -print -quit 2>/dev/null)" ] || { echo "overlap: no TRAIN files under $TRAIN" >&2; exit 1; }
echo "fingerprinting TRAIN as a group" >&2
bash -c "catdir $TRAIN" < /dev/null | "$FP" -o "$F/train6.bin" -W "$F/train6.w.bin" && [ -s "$F/train6.bin" ] || { echo "overlap: fingerprinting TRAIN failed" >&2; exit 1; }
if [ $have_test = 1 ]; then
  echo "fingerprinting TEST as a group" >&2
  bash -c "catdir $TEST" < /dev/null | "$FP" -o "$F/test6.bin" -W "$F/test6.w.bin" && [ -s "$F/test6.bin" ] || { echo "overlap: fingerprinting TEST failed" >&2; exit 1; }
fi
REFS=("${OLD[@]}")

# rows: role<TAB>file<TAB>mode<TAB>n<TAB>found per group... (groups in the order of $2 list)
scan() { # outfile, role, root, extra group (optional), 'only' (optional: use just the extra group)
  local out=$1 role=$2 root=$3 extra=${4:-} g plain=() ws=() groups=()
  if [ "${5:-}" != only ]; then groups=("${REFS[@]}"); for g in "${REFS[@]}"; do plain+=("$F/$g.bin"); ws+=("$F/$g.w.bin"); done; fi
  if [ -n "$extra" ]; then groups+=("$extra"); plain+=("$F/$extra.bin"); ws+=("$F/$extra.w.bin"); fi
  echo "#groups ${groups[*]}" >> "$out"
  find "$root" -type f | LC_ALL=C sort | while read -r f; do
    rel=${f#"$root"/}
    echo -e "$role\t$rel\tplain\t$("$FP" match "${plain[@]}" < "$f" | tr ' ' '\t')" >> "$out"
    echo -e "$role\t$rel\tws\t$("$FP" match -w "${ws[@]}" < "$f" | tr ' ' '\t')" >> "$out"
  done
}
fmt() { # raw rows file -> table on stdout, flags count on stderr
python3 -I - "$1" <<'PY'
import sys
groups, rows = None, []
blocks = []
for line in open(sys.argv[1]):
    line = line.rstrip('\n')
    if line.startswith('#groups'):
        groups = line.split()[1:]; blocks.append([groups, []]); continue
    blocks[-1][1].append(line.split('\t'))
flags = 0
for groups, rs in blocks:
    for mode in ('plain', 'ws'):
        sel = [r for r in rs if r[2] == mode]
        if not sel: continue
        title = f'{sel[0][0]} files, {mode} mode (found / fingerprints, in % of the file\'s fingerprints; * = above 1%)'
        print(title)
        w = max(len(r[1]) for r in sel); w = min(max(w, 20), 60)
        print(f'{"file":{w}} {"fps":>9} ' + ' '.join(f'{g:>10}' for g in groups))
        for r in sel:
            try:
                n = int(r[3]); found = [int(x) for x in r[4:]]
                assert len(found) == len(groups)
            except Exception:
                print(f'{r[1]}: fp match failed'); flags += 1; continue
            cells, hit = [], False
            for c in found:
                p = 100.0 * c / n if n else 0.0
                star = p > 1.0; hit |= star
                cells.append(f'{p:9.2f}%' + ('*' if star else ' '))
            flags += hit
            name = r[1] if len(r[1]) <= w else '...' + r[1][-(w - 3):]
            print(f'{name:{w}} {n:9d} ' + ' '.join(cells) + ('  FLAG' if hit else '') + ('  (few fps)' if n < 2000 else ''))
        print()
print(f'flagged rows (file, mode): {flags}', file=sys.stderr)
PY
}

R1=$OUT/train-vs-old.raw; R2=$OUT/test-report.raw; rm -f "$R1" "$R2"
scan "$R1" TRAIN "$TRAIN"
fmt "$R1" > "$OUT/train-vs-old.txt" 2> "$OUT/.flags1"
cat "$OUT/train-vs-old.txt"; echo "REPORT 1: $(cat "$OUT/.flags1") -> $OUT/train-vs-old.txt"
if [ $have_test = 1 ]; then
  scan "$R2" TEST "$TEST" train6
  scan "$R2" TRAIN "$TRAIN" test6 only     # TRAIN files against TEST alone (the old groups are in report 1)
  fmt "$R2" > "$OUT/test-report.txt" 2> "$OUT/.flags2"
  chmod 600 "$OUT"/test-report.* "$R2"
  echo "REPORT 2 (involves TEST, root-only, not printed): $(cat "$OUT/.flags2") -> $OUT/test-report.txt"
else
  echo "no TEST files under $TEST: report 2 skipped"
fi
rm -f "$OUT"/.flags1 "$OUT"/.flags2 "$R1"
