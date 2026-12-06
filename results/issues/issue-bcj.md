# x86 BCJ filter skip test is inverted: wrong output at -3 to -9, encoder runs past 60 s

## Summary

The skip test in the x86 BCJ filter ([`codec/paca_transforms.c:724`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_transforms.c#L724)) is the opposite of the one in xz's x86 filter. Two symptoms follow on x86-64 machine code:

1. At levels -3 to -9, a 64 KiB slice of MinGW `c++.exe` (and the whole file) decodes to wrong bytes. `paca c` and `paca d` both exit 0.
2. At levels -3 to -9, the encoder was still running after 60 s (and was killed) on the first 1 MiB of a package tar starting at byte 100,000,001. Levels -1, -2 and -10 were fine on all of these inputs.

On the inputs below, changing that one line to the xz test gives exact round trips at every level and the encoder finishes in under a second. The change alters the compressed stream for x86-filtered blocks, so it needs a format decision (see "Compatibility").

## Environment

Linux aarch64: GCP c4a-standard-4 (Neoverse-V2), Ubuntu 24.04.5 LTS, kernel 7.0.0-1018-gcp, gcc 13.3.0, clang 18.1.3, zstd from Ubuntu. Fresh clone of this repository at `d49c133aa4135e4f18faa2f7c0c2eee39333343d` (paca v4), built with `make CC=clang` (0 warnings).

Not tested: macOS, x86-64, Windows, and builds without NEON (non-aarch64 targets, `PORTABLE=1`). The bug is in portable C, so I expect the same behaviour there, but I did not check.

## Steps to reproduce

Run with bash from an empty directory. Needs git, make, clang, curl, zstd, tar, awk, cmp, sha256sum and GNU date. It builds the pinned commit, builds a copy with only line 724 changed, extracts the input, then runs three experiments. It downloads about 48 MB. Section 3 takes about 7 minutes on the unpatched build, because levels -3 to -9 run until the 60 s limit.

I ran the three sections separately on the VM with these commands. The block below was assembled from them and was not run as one script.

```sh
C=d49c133aa4135e4f18faa2f7c0c2eee39333343d
git clone -q https://github.com/runablehq/paca paca && git -C paca checkout -q $C
(cd paca && make -j4 CC=clang >/dev/null 2>&1)
git -C paca worktree add -q --detach ../paca-fix $C
sed -i '724s/(b != 0x00u \&\& b != 0xFFu)/(b == 0x00u || b == 0xFFu)/' paca-fix/codec/paca_transforms.c
(cd paca-fix && make -j4 CC=clang >/dev/null 2>&1)
P=$PWD/paca/codec/paca; PF=$PWD/paca-fix/codec/paca

URL=https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst; PKG=${URL##*/}
curl -sSfLO "$URL"
zstd -dcq "$PKG" | tar -x mingw64/bin/c++.exe
cp mingw64/bin/c++.exe cxx.exe
tail -c +246981 mingw64/bin/c++.exe | head -c 65536 > w64k
sha256sum "$PKG" cxx.exe w64k

echo "== 1. corruption, unpatched build"
for l in 6 8 9; do
  "$P" -$l c < w64k > w64k.paca && "$P" d < w64k.paca > w64k.out
  echo "level $l: exit $?, $(cmp -l w64k w64k.out | wc -l) bytes differ"
done

echo "== 2. every level, both inputs (paca = unpatched, paca-fix = line 724 changed)"
for B in "$P" "$PF"; do
  L=${B%/codec/paca}; L=${L##*/}
  for l in 1 2 3 4 5 6 7 8 9 10; do
    for f in w64k cxx.exe; do
      "$B" -$l c < $f > $f.p; "$B" d < $f.p > $f.o
      echo "$L -$l $f: d_exit=$? differing_bytes=$(cmp -l $f $f.o | wc -l)"
    done
  done
done

echo "== 3. hang: first 1 MiB of the tar at byte 100,000,001, 60 s limit"
zstd -dcq "$PKG" | tail -c +100000001 | head -c 1048576 > hang.bin
sha256sum hang.bin
for B in "$P" "$PF"; do
  L=${B%/codec/paca}; L=${L##*/}
  echo "$L"
  for l in 1 2 3 4 5 6 7 8 9 10; do
    s=$(date +%s.%N); timeout 60 "$B" -$l c < hang.bin > h.p; c=$?; e=$(date +%s.%N)
    if [ $c = 124 ]; then echo "  -$l: still running at 60 s (killed)"
    else "$B" d < h.p > h.o
      echo "  -$l: c_exit=$c d_exit=$? $(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f", b-a}') s, $(cmp -l hang.bin h.o | wc -l) bytes differ"
    fi
  done
done
```

If the URL no longer serves this package (48,119,238 bytes), check the sha256 below and fetch the same package from the MSYS2 archive.

Checksums of the inputs:

```
a804b652af7176620c99906e9e58d90f8447838a4489b6cedc451ad8492de201  mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst
0f36486da5c5e1222441926cf0b8068575e59d09c2c8f9605e389748f3f2f413  c++.exe (3,303,828 bytes)
bd5e510014af05fba79ee069c3599a769f912c58c29929d5090b1666903a09ed  w64k
e9d64f447e7a303da186d6094dfd700dad0485f51233a77b231d4d9d07ff5626  hang.bin
```

## Expected

Every level round-trips byte for byte, and the encoder finishes.

## Actual

### Wrong output with exit code 0

Output of section 1 (unpatched build):

```
level 6: exit 0, 3 bytes differ
level 8: exit 0, 3 bytes differ
level 9: exit 0, 3 bytes differ
```

At -9 the differing bytes are (`cmp -l`: 1-based offset, original octal, decoded octal):

```
32768  51  54
32769 272  72
32770   0   1
```

Summary of the section 2 output. Decoded bytes wrong after a round trip, exit codes 0 in every run:

| Level | w64k (65,536 bytes) | whole c++.exe (3,303,828 bytes) |
|---|---|---|
| -1, -2 | 0 | 0 |
| -3 to -9 | 3 | 11 (first at byte 279,748) |
| -10 | 0 | 0 |

With only line 724 changed, every level from -1 to -10 gives 0 wrong bytes on both inputs. At -9 the packed size changes from 31,070 to 31,055 bytes (w64k) and from 1,438,120 to 1,437,287 bytes (c++.exe).

### Encoder still running after 60 s

Unpatched, first 1 MiB of the slice, 60 s limit: -1, -2 and -10 finish in 0.0 to 0.5 s and round-trip. -3, -4, -5, -6, -7, -8 and -9 are all still running at 60 s (killed). With line 724 changed, every level finishes in 0.0 to 0.4 s and round-trips exactly.

This was first seen on a larger slice, `zstd -dc PKG | tail -c +100000001 | head -c 50000000` (sha256 `c67bbe83c76660aa5c6b7567e173ce6871a2ae8f670bb999f6c93a81e8949142`). There, unpatched `-9 c` was killed by `timeout 300` (exit 124). With line 724 changed it compresses and decodes exactly in 3.1 s (-6), 24.4 s (-8) and 25.3 s (-9). The 1 MiB prefix above is the smallest one that hangs when tried in 1 MiB steps.

Extracting the 16 tar members of 64 KiB or more that overlap that range and compressing each alone at -9 did not hang (0.0 to 21.8 s each). The filter's base address is the block's byte offset from the start of the input ([`codec/paca_codec.c:668`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L668) and [`:1035`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1035)), so the trigger may depend on where the bytes sit in the input. I did not pin this down further.

## Cause

paca skips a CALL/JMP candidate when the protected byte is not 0x00 or 0xFF ([`paca_transforms.c:724`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_transforms.c#L724)):

```c
if (!kMaskToAllowed[mask] || (b != 0x00u && b != 0xFFu)) {
```

xz skips when it is 0x00 or 0xFF. Its conversion condition is ([`x86.c#L234-L237`](https://github.com/tukaani-project/xz/blob/59fe283691c0d18793e3aad43cdf45ea700a3972/src/liblzma/simple/x86.c#L234-L237), indentation changed):

```c
if (x86_test_msbyte(buffer[i + 4]) && (prev_mask == 0
        || (prev_mask <= 4 && prev_mask != 3
            && !x86_test_msbyte(buffer[
                i + 1 + (prev_mask >> 1)])))) {
```

The protected byte must not satisfy `x86_test_msbyte`. xz tracks `prev_mask` with the opposite bit order to paca, so the index expression differs, but the rule is the same: skip when the protected byte is 0x00 or 0xFF. xz's own comment explains why ([`x86.c#L54-L59`](https://github.com/tukaani-project/xz/blob/59fe283691c0d18793e3aad43cdf45ea700a3972/src/liblzma/simple/x86.c#L54-L59)):

```
(2) It only works if the original input byte isn't 0x00 or 0xFF.

Due to (1), conversion must be skipped if there is more than one
protected byte (prev_mask has more than one bit set). These skips
can protect bytes that are 0x00 or 0xFF, so due to (2), conversion
must be skipped if the protected byte is 0x00 or 0xFF:
```

The extra step that keeps the protected byte away from 0x00/0xFF assumes the byte is not 0x00/0xFF in the source. The retry loop at [`paca_transforms.c:737-745`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_transforms.c#L737-L745) relies on the same assumption. With the inverted test that assumption can fail.

I believe this explains both symptoms. The same function runs on both sides (`encoding` flag), and the protected byte it reads can differ between the encoder's input and the decoder's input, so the two sides can make different decisions; and the retry loop may not terminate when the assumption fails. The evidence is the one-line experiment above, which removes both symptoms on these inputs. I have no backtrace (gdb was not installed on the test machine), so I have not confirmed that the encoder is spinning in this loop.

## Suggested fix

Use the xz condition: skip when the protected byte is 0x00 or 0xFF. The experiment used:

```c
if (!kMaskToAllowed[mask] || (b == 0x00u || b == 0xFFu)) {
```

### Compatibility

The change alters the compressed stream for blocks that get the x86 filter, so a plain one-line fix would make existing archives decode wrongly, and still with exit 0. Measured with the unpatched and the changed build (all exit codes 0, levels as listed):

| Input, level | Streams identical | Changed decoder on old stream | Old decoder on new stream |
|---|---|---|---|
| w64k, -3 / -6 / -8 / -9 | no | 27 bytes wrong | 24 bytes wrong |
| c++.exe, -3 / -9 | no | 1,111 bytes wrong | 1,271 bytes wrong |
| c++.exe, -6 / -8 | no | 1,115 bytes wrong | 1,274 bytes wrong |
| paca `README.md`, `seq 1 300000`, -3 / -6 / -8 / -9 | yes | 0 | 0 |

The two inputs without x86-filtered blocks gave identical streams. Both x86 inputs already decode wrongly with the current code (3 and 11 bytes); with the changed decoder the same streams give 27 and about 1,100 wrong bytes. I did not test an x86-filtered stream that round-trips with the current code, but the much larger differences suggest that such streams would also decode wrongly with a changed decoder. Cross-decoding was not run at -4, -5, -7 or -10.

Suggestion: give the corrected filter a new transform id (today `PACA_TRANS_X86_BCJ = 3`, [`paca_internal.h:174`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_internal.h#L174)) or bump the format version. The encoder would write only the new id. The decoder would keep the current code for id 3 so that existing streams decode as before. That retained decoder would also keep the retry loop at lines 737-745 on the decode side.

### Regression test

Compress `w64k` (sha256 above) at one or more levels from -3 to -9, decode, and compare with the input. On the unpatched build this fails at every one of those levels (3 bytes differ). A second case with `hang.bin` (1 MiB, sha256 above) at -3 to -9 with a time limit would cover the hang. Both inputs are cut from the MSYS2 package linked above, so a test may prefer to download them or to build a smaller synthetic input with the same property. I have not tried the latter.

## Notes

- The filter is gated to level 3 and above: `det_x86 = ... (level >= 3) && ...` at [`paca_codec.c:598`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L598) (`paca_compress_fast`, used for levels 3 to 6 and 8) and at [`paca_codec.c:957`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L957) (`paca_compress_v3`, used for levels 7 and 9). This matches the results: -1 and -2 were exact.
- `paca_compress_ultra` (-10) calls `paca_compress_v3(..., 9)` in several places (for example [`paca_codec.c:1406`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1406), [`:1443`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1443), [`:1507`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1507)). For tar or x86 input, -10 first tries Ultra-LZ with its own BCJ ([`paca_codec.c:1437`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1437)) and reaches the filter in question only through the v3 fallback (`:1443`). -10 was exact on every input above, but I did not observe which path those inputs took, so it may be affected on other inputs.
- {{crc}} describes why `paca d` does not report the wrong output.

