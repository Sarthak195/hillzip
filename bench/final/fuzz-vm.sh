#!/bin/bash
# Runs ON the bench VM. Malformed-input check for a track's decoder:
# builds the track with ASan+UBSan, compresses a few seed inputs with a normal
# build, then feeds the sanitized `hz d` thousands of corrupted streams
# (random byte flips, truncations, garbage after a header prefix, forged sizes,
# flips in the header and side data, forged side lengths).
# A clean decoder exits 0 or 1. Anything else is a finding: sanitizer report
# (98/99), signal (>=128) or hang (124). Findings are kept in ~/fuzz-findings.
# usage: bash fuzz-vm.sh <track_tree_with_Makefile> <cases_per_seed> [extra CFLAGS]
set -uo pipefail
T=$1; N=${2:-300}; XF=${3:-}
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
(cd "$T" && make -s clean >/dev/null && make -s CFLAGS="-O2 -march=native -std=gnu11 $XF") >&2 || { echo "normal build failed"; exit 1; }
cp "$T/build/hz" "$W/hz"
(cd "$T" && make -s clean >/dev/null && make -s CFLAGS="-O1 -g -march=native -std=gnu11 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all $XF") >&2 || { echo "asan build failed"; exit 1; }
cp "$T/build/hz" "$W/hz-asan"
head -c 1000000 /data/climb/xml > "$W/s1"; head -c 1000000 /data/climb/sao > "$W/s2"
head -c 1000000 /data/climb/mozilla > "$W/s3"; head -c 300000 /data/climb/x-ray > "$W/s4"
head -c 65536 /dev/urandom > "$W/s5"; head -c 200000 /dev/zero > "$W/s6"; printf 'a' > "$W/s7"
head -c 1000000 /data/climb/ooffice > "$W/s8"; head -c 1000000 /data/climb/mr > "$W/s9"   # x86 code and 16-bit samples: exercise the filters
for s in "$W"/s?; do "$W/hz" c < "$s" > "$s.z" || { echo "compress failed on $s"; exit 1; }
  "$W/hz-asan" d < "$s.z" | cmp -s - "$s" || echo "WARN: sanitized build does not round-trip $(basename $s)"; done
python3 - "$W" "$N" <<'EOF'
import os, random, sys, struct
w, n = sys.argv[1], int(sys.argv[2]); random.seed(12345); k = 0
for seed in sorted(f for f in os.listdir(w) if f.endswith('.z')):
    z = open(os.path.join(w, seed), 'rb').read()
    for i in range(n):
        b = bytearray(z); kind = i % 6
        if kind == 0 and len(b) > 0:            # random byte flips
            for _ in range(random.randint(1, 8)):
                p = random.randrange(len(b)); b[p] ^= random.randint(1, 255)
        elif kind == 1:                          # truncation
            b = b[:random.randrange(len(b) + 1)]
        elif kind == 2:                          # header prefix kept, garbage after it
            b = b[:random.randint(11, max(11, min(len(b), 64)))] + os.urandom(random.randint(0, 4096))
        elif kind == 3:                          # forged original size (u64 after 3-byte magic+version)
            if len(b) >= 11:
                v = random.choice([0, 1, len(z) * 2, 2**31, 2**40, 2**63 - 1, random.getrandbits(64)])
                b[3:11] = struct.pack('<Q', v)
        elif kind == 4 and len(b) > 0:          # flips in the header, side data and first body bytes
            for _ in range(random.randint(1, 4)):
                p = random.randrange(min(len(b), 96)); b[p] ^= random.randint(1, 255)
        elif len(b) >= 19:                       # forged u32 at offset 15 (max: side length; fast: first block bytes)
            v = random.choice([0, 1, 4, 255, len(b), len(b) * 4, 2**31, 2**32 - 1, random.getrandbits(32)])
            b[15:19] = struct.pack('<I', v)
        open(os.path.join(w, f'case{k:06d}'), 'wb').write(b); k += 1
print(k, file=sys.stderr)
EOF
export ASAN_OPTIONS=exitcode=99:detect_leaks=0:allocator_may_return_null=1 UBSAN_OPTIONS=halt_on_error=1:exitcode=98
# Positive control: the same sanitizer flags must catch a planted heap overflow, or a clean run proves nothing.
# GCC's UBSan object-size check (part of -fsanitize=undefined) sees malloc(4) and catches it first (exit 98); ASan exits 99.
printf '#include <stdlib.h>\nint main(int c, char **v) { (void)v; volatile char *p = malloc(4); return p[c + 4]; }\n' > "$W/ctl.c"
e=0; { gcc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all "$W/ctl.c" -o "$W/ctl" && "$W/ctl"; } 2> /dev/null || e=$?
case $e in 98|99) echo "positive control: planted heap overflow caught (exit $e)";; *) echo "positive control FAILED (exit $e)"; exit 1;; esac
mkdir -p ~/fuzz-findings
for c in "$W"/case*; do
  timeout 10 "$W/hz-asan" d < "$c" > /dev/null 2> "$W/err"; e=$?
  echo "$e"
  case $e in 0|1) ;; *) cp "$c" ~/fuzz-findings/"$(basename "$T")-$(basename "$c")-exit$e"; head -c 600 "$W/err" > ~/fuzz-findings/"$(basename "$T")-$(basename "$c")-exit$e.txt" ;; esac
done | sort | uniq -c | awk '{printf "exit %s: %s cases\n", $2, $1}'
