#!/bin/bash
# Runs ON a bench VM as an unprivileged user. Malformed-input check for paca v4 (runablehq/paca d49c133), adapted from
# bench/fuzz-paca-vm.sh: every level in LEVELS (default 1 6 8 9 10: Turbo, Fast, Fast-DP, v3, Ultra), a tenth seed
# from the blind MinGW slice when SEED_MINGW points to it, a frame with no block table (Ultra) also gets the fix family,
# and the levels in PORT (default 1 6 8) also go through an ASan build of the portable C path, because ASan cannot see
# inside paca's hand-written Turbo assembly or its JIT-generated decoders. Round 2 (after round 1's report): crcfix also
# repairs Turbo (-1, "PTB5") frames, whose CRC32C covers the 16 header bytes plus the payload and sits at bytes 16..19,
# so -1 gets the fix family too; and the UBSan build uses -fno-sanitize=function, because clang's function-type check
# made that build fail to decode valid -6/-8/-9 streams (paca's JIT copies compiled code), which hid those levels from
# UBSan in round 1. Two families of cases per seed and level:
#   raw: the same 6 mutation kinds as fuzz-vm.sh with format-agnostic offsets. PACA checks a CRC32C
#        of the whole compressed payload before any block decoder runs, so these mostly test that check.
#   fix: mutations inside the blocks (or a forged original size), then both PACA CRCs recomputed, so
#        the stream passes the frame checks and reaches the block decoders. PACA does not check a CRC
#        of the decoded output, so "WRONG" (exit 0, different output) is possible by design here.
# Every case runs through an ASan build (memory errors abort, exit 99) for its class:
#   same | WRONG | SANITIZER | SIGNAL (>=128) | HANG (124) |
#   reject-frame ("invalid or corrupted PACA stream": header, framing or CRC check) |
#   reject-block ("decompression failed": a block decoder refused it) | reject-other (e.g. out of memory)
# and through a UBSan build in recover mode, which only lists undefined-behaviour sites (it never aborts),
# first on the valid streams, then on the cases. Findings go to ~/fuzz-findings/paca-*.
# usage: bash fuzz-paca-v4-vm.sh <paca_source_tree> <cases_per_family_per_seed_and_level> ["levels"] ["portable levels"]
set -uo pipefail
P=$1; N=${2:-300}; LEVELS=${3:-"1 6 8 9 10"}; PORT=${4:-"1 6 8"}
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
[ -x "$P/codec/paca" ] || { echo "build $P first (make all)"; exit 1; }
cp "$P/codec/paca" "$W/paca"
# Same shape as paca's own Linux build (top-level Makefile): the JIT sources go into a static archive, -std=gnu11,
# -pthread, and on ARM64 the Turbo assembly, except in the portable build (-DPACA_PORTABLE_C=1: no NEON, asm or JIT).
build() { # <flags> <output> <with_asm 0|1>
  (cd "$P" && rm -rf "$W/jit" "$W/jit.a" "$W/turbo.o" && mkdir -p "$W/jit" \
     && for f in paca_ir arm64_emit jit_compiler; do clang $1 -c compiler/$f.c -o "$W/jit/$f.o" || exit 1; done \
     && ar rcs "$W/jit.a" "$W"/jit/*.o \
     && if [ "$3" = 1 ]; then clang $1 -Icompiler -Icodec -c codec/paca_turbo_arm64.S -o "$W/turbo.o" || exit 1; fi \
     && clang $1 -Icompiler -Icodec codec/*.c $( [ "$3" = 1 ] && echo "$W/turbo.o" ) "$W/jit.a" -lm -pthread -o "$2")
}
COMMON="-O1 -g -mcpu=native -std=gnu11 -fno-omit-frame-pointer"
build "$COMMON -fsanitize=address" "$W/paca-asan" 1 2> "$W/build.log" || { echo "asan build failed"; tail -20 "$W/build.log"; exit 1; }
build "$COMMON -fsanitize=address -DPACA_PORTABLE_C=1" "$W/paca-asan-port" 0 2> "$W/build.log" || { echo "portable asan build failed"; tail -20 "$W/build.log"; exit 1; }
build "$COMMON -fsanitize=undefined -fno-sanitize=function -fsanitize-recover=all" "$W/paca-ubsan" 1 2> "$W/build.log" || { echo "ubsan build failed"; tail -20 "$W/build.log"; exit 1; }
cat > "$W/crcfix.c" <<'CEOF'
/* Recompute PACA's payload CRC32C (bytes 24..27, over everything after the 32-byte header) and
   header CRC32C (bytes 28..31, over bytes 0..27) in place. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t T[256];
static uint32_t crc32c(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = T[(c ^ *p++) & 0xFFu] ^ (c >> 8);
    return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
int main(int argc, char **argv) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0x82F63B78u & (0u - (c & 1u)));
        T[i] = c;
    }
    for (int a = 1; a < argc; a++) {
        FILE *f = fopen(argv[a], "r+b");
        if (!f) return 1;
        fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
        uint8_t *b = malloc(n > 0 ? (size_t)n : 1u);
        if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) return 1;
        if (n >= 20 && b[0] == 'P' && b[1] == 'T' && b[2] == 'B' && b[3] == '5') {
            /* Turbo frame: CRC32C over header bytes 0..15, then the payload after byte 20, stored at 16..19. */
            uint32_t c = 0xFFFFFFFFu;
            for (size_t i = 0; i < 16; i++) c = T[(c ^ b[i]) & 0xFFu] ^ (c >> 8);
            for (size_t i = 20; i < (size_t)n; i++) c = T[(c ^ b[i]) & 0xFFu] ^ (c >> 8);
            put32(b + 16, ~c);
            rewind(f); fwrite(b, 1, 20, f);
        } else if (n >= 32) {
            put32(b + 24, crc32c(b + 32, (size_t)n - 32u));
            put32(b + 28, crc32c(b, 28));
            rewind(f); fwrite(b, 1, 32, f);
        }
        fclose(f); free(b);
    }
    return 0;
}
CEOF
clang -O2 -o "$W/crcfix" "$W/crcfix.c" || { echo "crcfix build failed"; exit 1; }
head -c 1000000 /data/climb/xml > "$W/s1"; head -c 1000000 /data/climb/sao > "$W/s2"
head -c 1000000 /data/climb/mozilla > "$W/s3"; head -c 300000 /data/climb/x-ray > "$W/s4"
head -c 65536 /dev/urandom > "$W/s5"; head -c 200000 /dev/zero > "$W/s6"; printf 'a' > "$W/s7"
head -c 1000000 /data/climb/ooffice > "$W/s8"; head -c 1000000 /data/climb/mr > "$W/s9"
[ -n "${SEED_MINGW:-}" ] && [ -r "$SEED_MINGW" ] && head -c 1048576 "$SEED_MINGW" > "$W/sm" && echo "seed sm: first 1 MiB of $SEED_MINGW"
export ASAN_OPTIONS=exitcode=99:detect_leaks=0:allocator_may_return_null=1 UBSAN_OPTIONS=print_stacktrace=0:halt_on_error=0
# Positive control: the same flags must catch a heap overflow with exit 99, or a clean run proves nothing.
printf '#include <stdlib.h>\nint main(int c, char **v) { (void)v; volatile char *p = malloc(4); return p[c + 4]; }\n' > "$W/ctl.c"
e=0; { clang $COMMON -fsanitize=address "$W/ctl.c" -o "$W/ctl" && "$W/ctl"; } 2> /dev/null || e=$?
[ "$e" = 99 ] && echo "ASan positive control: heap overflow caught (exit 99)" || { echo "ASan positive control FAILED (exit $e)"; exit 1; }
: > "$W/fixok"
for s in "$W"/s?; do for L in $LEVELS; do
  "$W/paca" -$L c < "$s" > "$s.L$L.z" || { echo "compress failed on $s -$L"; exit 1; }
  "$W/paca-asan" d < "$s.L$L.z" 2> "$W/err" | cmp -s - "$s" || { echo "WARN: ASan build does not round-trip $(basename $s) -$L"; head -c 600 "$W/err"; }
  case " $PORT " in *" $L "*) "$W/paca-asan-port" d < "$s.L$L.z" 2> "$W/err" | cmp -s - "$s" || { echo "WARN: portable ASan build does not round-trip $(basename $s) -$L"; head -c 600 "$W/err"; } ;; esac
  "$W/paca-ubsan" d < "$s.L$L.z" 2>> "$W/ub-valid.log" | cmp -s - "$s" || echo "WARN: UBSan build does not round-trip $(basename $s) -$L"
  cp "$s.L$L.z" "$W/check"; "$W/crcfix" "$W/check"; cmp -s "$W/check" "$s.L$L.z" && echo "$(basename $s).L$L.z" >> "$W/fixok" || echo "crcfix does NOT reproduce the CRCs of $(basename $s) -$L: no fix cases for it"
done; done
echo "crcfix reproduces the CRCs of $(wc -l < "$W/fixok") of $(ls "$W"/s?.L*.z | wc -l) valid streams"
echo "undefined behaviour on VALID streams (count, site):"
grep -h "runtime error" "$W/ub-valid.log" | sed 's/^.*codec\//codec\//; s/0x[0-9a-f]*/0xN/g; s/ -\{0,1\}[0-9][0-9]*/ N/g' | sort | uniq -c | sort -rn | tee "$W/ub-valid.sum"
sed 's/^ *[0-9]* //; s/: runtime error.*//' "$W/ub-valid.sum" | sort -u > "$W/ub-valid.sites"
python3 - "$W" "$N" <<'EOF'
import os, random, struct, sys
w, n = sys.argv[1], int(sys.argv[2])
fixok = set(open(os.path.join(w, 'fixok')).read().split())
random.seed(12345); k = 0
EDGE = [0, 1, 2, 4, 15, 16, 17, 255, 256, 65535, 65536, 2**24, 2**31 - 1, 2**31, 2**32 - 1]
def save(b, fam, lvl, seed):
    global k
    open(os.path.join(w, f'case{k:06d}.{fam}.{lvl}.{seed}'), 'wb').write(b); k += 1   # fam = family + kind, e.g. fix2
for z_name in sorted(f for f in os.listdir(w) if f.endswith('.z')):
    z = open(os.path.join(w, z_name), 'rb').read(); seed, lvl = z_name.split('.')[0], z_name.split('.')[1]
    for i in range(n):                           # raw family
        b = bytearray(z); kind = i % 6
        if kind == 0:                            # random byte flips anywhere
            for _ in range(random.randint(1, 8)):
                p = random.randrange(len(b)); b[p] ^= random.randint(1, 255)
        elif kind == 1:                          # truncation
            b = b[:random.randrange(len(b) + 1)]
        elif kind == 2:                          # header prefix kept, garbage after it
            b = b[:random.randint(4, max(4, min(len(b), 64)))] + os.urandom(random.randint(0, 4096))
        elif kind == 3 and len(b) >= 8:          # forged u64 at a random offset in the first 64 bytes
            p = random.randrange(0, min(len(b), 64) - 7)
            b[p:p + 8] = struct.pack('<Q', random.choice([0, 1, len(z) * 2, 2**31, 2**40, 2**63 - 1, random.getrandbits(64)]))
        elif kind == 4:                          # flips in the first 96 bytes (headers, tables)
            for _ in range(random.randint(1, 4)):
                p = random.randrange(min(len(b), 96)); b[p] ^= random.randint(1, 255)
        elif kind == 5 and len(b) >= 4:          # forged u32 at a random offset in the first 64 bytes
            p = random.randrange(0, min(len(b), 64) - 3)
            b[p:p + 4] = struct.pack('<I', random.choice([0, 1, 4, 255, len(b), len(b) * 4, 2**31, 2**32 - 1, random.getrandbits(32)]))
        save(b, f'raw{kind}', lvl, seed)
    turbo = z[:4] == b'PTB5'
    nb = 0 if turbo else struct.unpack_from('<I', z, 20)[0]
    body = 20 if turbo else 32 + 4 * nb
    if z_name not in fixok or len(z) <= body:
        continue
    if turbo:                                    # Turbo frame: one payload after the 20-byte header
        starts = [20]
    elif nb == 0:                                # Ultra frame: one payload after the header, no block table
        starts = [32]
    else:
        starts, p = [], body
        for j in range(nb):
            starts.append(p); p += struct.unpack_from('<I', z, 32 + 4 * j)[0]
    for i in range(n):                           # fix family: CRCs recomputed afterwards
        b = bytearray(z); kind = i % 4
        if kind == 0:                            # 1-8 byte flips anywhere in the blocks
            for _ in range(random.randint(1, 8)):
                q = random.randrange(body, len(b)); b[q] ^= random.randint(1, 255)
        elif kind == 1:                          # 1-4 flips in the first 48 bytes of one block
            s = random.choice(starts); e = min(len(b), s + 48)
            for _ in range(random.randint(1, 4)):
                q = random.randrange(s, e); b[q] ^= random.randint(1, 255)
        elif kind == 2:                          # a forged u16 or u32 in the first 64 bytes of one block
            s = random.choice(starts); e = min(len(b), s + 64)
            if e - s >= 4 and random.random() < 0.5:
                q = random.randrange(s, e - 3); b[q:q + 4] = struct.pack('<I', random.choice(EDGE))
            elif e - s >= 2:
                q = random.randrange(s, e - 1); b[q:q + 2] = struct.pack('<H', random.choice(EDGE) & 0xFFFF)
        else:                                    # forged original size in the header
            o = struct.unpack_from('<Q', z, 8)[0]
            b[8:16] = struct.pack('<Q', random.choice([o - 1, o + 1, max(1, o // 2), o * 2, o + 4096, 1, 2**32, 2**40, 2**63]))
        save(b, f'fix{kind}', lvl, seed)
print(k, 'cases', file=sys.stderr)
EOF
find "$W" -maxdepth 1 -name 'case*.fix*' -print0 | xargs -0 -r "$W/crcfix" || echo "WARN: crcfix failed" 
echo "crcfix applied to $(find "$W" -maxdepth 1 -name 'case*.fix*' | wc -l) fix cases" 
FD=~/fuzz-findings/run-$(date -u +%Y%m%d-%H%M%S); mkdir -p "$FD"; echo "findings in $FD" 
for c in "$W"/case*; do
  name=$(basename "$c"); fam=$(echo "$name" | cut -d. -f2); lvl=$(echo "$name" | cut -d. -f3); seed=${name##*.}
  for B in paca-asan paca-asan-port; do
  [ $B = paca-asan-port ] && case " $PORT " in *" ${lvl#L} "*) ;; *) continue ;; esac
  timeout 10 "$W/$B" d < "$c" > "$W/out" 2> "$W/err"; e=$?
  case $e in
    0) if cmp -s "$W/out" "$W/$seed"; then r=same; else r=WRONG; fi ;;
    99) r=SANITIZER ;;
    124) r=HANG ;;
    *) if [ "$e" -ge 128 ]; then r=SIGNAL
       elif grep -q "invalid or corrupted PACA stream" "$W/err"; then r=reject-frame
       elif grep -q "decompression failed" "$W/err"; then r=reject-block
       else r=reject-other; fi ;;
  esac
  case $r in
    SANITIZER|HANG|SIGNAL) cp "$c" "$FD/$B-$name-$r"; cp "$W/err" "$FD/$B-$name-$r.txt" ;;
    WRONG) case $fam in raw*) cp "$c" "$FD/$B-$name-$r" ;; esac ;;
  esac
  echo "$B $lvl ${fam%[0-9]} $r"
  done
  timeout 10 "$W/paca-ubsan" d < "$c" 2>&1 > /dev/null | grep -m 3 "runtime error" | sed "s/^.*codec\//codec\//; s/0x[0-9a-f]*/0xN/g; s/ -\{0,1\}[0-9][0-9]*/ N/g; s/^/$fam /" >> "$W/ub-cases.log"
done | sort | uniq -c | awk '{printf "%s %s %s %s: %s cases\n", $2, $3, $4, $5, $1}'
echo "distinct ASan reports (count, summary):"
cat "$FD"/*-SANITIZER.txt 2>/dev/null | grep -E "SUMMARY: " | sed 's/^.*SUMMARY: //' | sort | uniq -c | sort -rn | head -20
echo "undefined behaviour on MALFORMED cases at sites never hit by valid streams (count, family and site):"
awk 'NR == FNR { seen[$0] = 1; next } { site = $2; sub(/:$/, "", site); if (!(site in seen)) print }' "$W/ub-valid.sites" "$W/ub-cases.log" | sort | uniq -c | sort -rn | head -40
cp "$W/ub-valid.log" "$W/ub-cases.log" "$FD/" 2>/dev/null
