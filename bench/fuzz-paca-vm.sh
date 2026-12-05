#!/bin/bash
# Runs ON the bench VM as an unprivileged user. Malformed-input check for an external codec
# (runablehq/paca) with the same seeds and mutation kinds as fuzz-vm.sh, but format-agnostic
# offsets, plus a wrong-output check: a case that exits 0 must reproduce the original seed.
# Classes: reject (nonzero, clean), same (exit 0, identical output), WRONG (exit 0, different
# output), SANITIZER (98/99), SIGNAL (>=128), HANG (124). Findings go to ~/fuzz-findings/paca-*.
# usage: bash fuzz-paca-vm.sh <paca_source_tree> <cases_per_seed_and_level>
set -uo pipefail
P=$1; N=${2:-120}
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
[ -x "$P/codec/paca" ] || { echo "build $P first (make all)"; exit 1; }
cp "$P/codec/paca" "$W/paca"
(cd "$P" && clang -O1 -g -mcpu=native -std=c11 -fsanitize=address,undefined -fno-omit-frame-pointer \
   -fno-sanitize-recover=all -D_GNU_SOURCE -Icompiler -Icodec compiler/paca_ir.c compiler/arm64_emit.c \
   compiler/jit_compiler.c codec/*.c -lm -o "$W/paca-asan") 2> "$W/build.log" || { echo "asan build failed"; tail -20 "$W/build.log"; exit 1; }
head -c 1000000 /data/climb/xml > "$W/s1"; head -c 1000000 /data/climb/sao > "$W/s2"
head -c 1000000 /data/climb/mozilla > "$W/s3"; head -c 300000 /data/climb/x-ray > "$W/s4"
head -c 65536 /dev/urandom > "$W/s5"; head -c 200000 /dev/zero > "$W/s6"; printf 'a' > "$W/s7"
head -c 1000000 /data/climb/ooffice > "$W/s8"; head -c 1000000 /data/climb/mr > "$W/s9"
for s in "$W"/s?; do for L in 9 6; do
  "$W/paca" -$L c < "$s" > "$s.L$L.z" || { echo "compress failed on $s -$L"; exit 1; }
  "$W/paca-asan" d < "$s.L$L.z" | cmp -s - "$s" || echo "WARN: sanitized build does not round-trip $(basename $s) -$L"
done; done
python3 - "$W" "$N" <<'EOF'
import os, random, sys, struct
w, n = sys.argv[1], int(sys.argv[2]); random.seed(12345); k = 0
for z_name in sorted(f for f in os.listdir(w) if f.endswith('.z')):
    z = open(os.path.join(w, z_name), 'rb').read(); seed = z_name.split('.')[0]
    for i in range(n):
        b = bytearray(z); kind = i % 6
        if kind == 0 and len(b) > 0:            # random byte flips anywhere
            for _ in range(random.randint(1, 8)):
                p = random.randrange(len(b)); b[p] ^= random.randint(1, 255)
        elif kind == 1:                          # truncation
            b = b[:random.randrange(len(b) + 1)]
        elif kind == 2:                          # header prefix kept, garbage after it
            b = b[:random.randint(4, max(4, min(len(b), 64)))] + os.urandom(random.randint(0, 4096))
        elif kind == 3 and len(b) >= 8:          # forged u64 at a random offset in the first 64 bytes
            p = random.randrange(0, min(len(b), 64) - 7)
            b[p:p + 8] = struct.pack('<Q', random.choice([0, 1, len(z) * 2, 2**31, 2**40, 2**63 - 1, random.getrandbits(64)]))
        elif kind == 4 and len(b) > 0:           # flips in the first 96 bytes (headers, tables)
            for _ in range(random.randint(1, 4)):
                p = random.randrange(min(len(b), 96)); b[p] ^= random.randint(1, 255)
        elif len(b) >= 4:                        # forged u32 at a random offset in the first 64 bytes
            p = random.randrange(0, min(len(b), 64) - 3)
            b[p:p + 4] = struct.pack('<I', random.choice([0, 1, 4, 255, len(b), len(b) * 4, 2**31, 2**32 - 1, random.getrandbits(32)]))
        open(os.path.join(w, f'case{k:06d}.{seed}'), 'wb').write(b); k += 1
print(k, 'cases', file=sys.stderr)
EOF
export ASAN_OPTIONS=exitcode=99:detect_leaks=0:allocator_may_return_null=1 UBSAN_OPTIONS=halt_on_error=1:exitcode=98
mkdir -p ~/fuzz-findings
for c in "$W"/case*; do
  timeout 10 "$W/paca-asan" d < "$c" > "$W/out" 2> "$W/err"; e=$?
  case $e in
    0) if cmp -s "$W/out" "$W/${c##*.}"; then echo same; else echo WRONG; cp "$c" ~/fuzz-findings/paca-"$(basename "$c")"-wrong; fi ;;
    98|99) echo SANITIZER; cp "$c" ~/fuzz-findings/paca-"$(basename "$c")"-exit$e; head -c 800 "$W/err" > ~/fuzz-findings/paca-"$(basename "$c")"-exit$e.txt ;;
    124) echo HANG; cp "$c" ~/fuzz-findings/paca-"$(basename "$c")"-hang ;;
    *) if [ "$e" -ge 128 ]; then echo "SIGNAL"; cp "$c" ~/fuzz-findings/paca-"$(basename "$c")"-exit$e; else echo reject; fi ;;
  esac
done | sort | uniq -c | awk '{printf "%s: %s cases\n", $2, $1}'
