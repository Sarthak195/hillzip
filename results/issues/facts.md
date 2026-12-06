# Facts for the paca issues (checked 2026-12-06)

Target: https://github.com/runablehq/paca at commit d49c133aa4135e4f18faa2f7c0c2eee39333343d ("PACA v4", 2026-12-05
14:05 UTC). No newer commit, no issues and no pull requests existed when checked. Permalink form:
`https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/<path>#L<n>`.

Everything below marked VM was run by `bench/issues/verify-repros.sh` from a fresh `git clone` of the repo, as an
unprivileged user, on Linux aarch64: GCP c4a-standard-4 (Neoverse-V2), Ubuntu 24.04.5 LTS, kernel 7.0.0-1018-gcp,
gcc 13.3.0, clang 18.1.3, zstd from Ubuntu. The full output is `results/issues/repros.log`. Nothing was tested on
macOS, x86-64 or Windows.

## Input used by issues 1 and 2 (VM)

- Package: https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst
  (48,119,238 bytes, sha256 a804b652af7176620c99906e9e58d90f8447838a4489b6cedc451ad8492de201)
- `mingw64/bin/c++.exe` from it: 3,303,828 bytes, sha256 0f36486da5c5e1222441926cf0b8068575e59d09c2c8f9605e389748f3f2f413
- 64 KiB window: `tail -c +246981 mingw64/bin/c++.exe | head -c 65536 > w64k`,
  sha256 bd5e510014af05fba79ee069c3599a769f912c58c29929d5090b1666903a09ed

## Issue 1: x86 BCJ skip test inverted (VM + code)

- codec/paca_transforms.c:724 `if (!kMaskToAllowed[mask] || (b != 0x00u && b != 0xFFu)) {` skips a CALL/JMP
  candidate when the protected byte is NOT 0x00/0xFF. The LZMA SDK / xz x86 filter skips when it IS 0x00/0xFF.
  xz reference: https://github.com/tukaani-project/xz/blob/59fe283691c0d18793e3aad43cdf45ea700a3972/src/liblzma/simple/x86.c
  (comment block lines ~20-120 and the test at ~lines 234-237: convert only if `!x86_test_msbyte(protected byte)`).
  xz's comment: the protected-byte step "only works if the original input byte isn't 0x00 or 0xFF", so
  "conversion must be skipped if the protected byte is 0x00 or 0xFF".
- The same function is used for encoding and decoding (`int encoding` parameter), so the inverted test is applied on
  both sides, but the protected byte it reads can differ between the encoder's input and the decoder's input.
- The retry loop at codec/paca_transforms.c:737-745 (`for (;;)` with `src = dest ^ ...`) assumes the protected byte
  in src is not 0x00/0xFF; with the inverted test that assumption fails.
- VM, unpatched (`make CC=clang`), round trip via stdin/stdout, all exit codes 0:
  - w64k: levels -3, -4, -5, -6, -7, -8, -9 decode to wrong bytes (3 bytes differ, offsets 32768-32770 1-based;
    at -9: 32768 051->054, 32769 272->072, 32770 000->001 octal). Levels -1, -2, -10 are exact.
  - whole c++.exe: levels -3..-9 give 11 differing bytes, first at byte 279,748. -1, -2, -10 exact.
- VM, only line 724 flipped to `(b == 0x00u || b == 0xFFu)` (`git diff --stat`: 1 file, 1 line): every level -1..-10
  is exact on both inputs. Compressed sizes on x86 data change slightly (w64k -9: 31,070 -> 31,055 bytes; c++.exe -9:
  1,438,120 -> 1,437,287), so the filter output (the bitstream) changes. See the compatibility note below.
- Earlier runs (same commit, same binary build; results in the project's results/v4/): the first 50,000,000 bytes of
  the uncompressed package tar decode with 100 (-9), 91 (-8), 90 (-6) wrong bytes; the fixed build is exact.
- Encoder that never finishes (VM, repros.log section A2): the 50,000,000 bytes of the uncompressed package tar
  starting at byte 100,000,001 (`zstd -dc PKG | tail -c +100000001 | head -c 50000000 > at100M`, sha256
  c67bbe83c76660aa5c6b7567e173ce6871a2ae8f670bb999f6c93a81e8949142): unpatched `-9 c` was killed by `timeout 300`
  (exit 124, 100% CPU). The fixed build compresses it exactly in 3.1 s (-6), 24.4 s (-8), 25.3 s (-9). Earlier runs on
  the same commit also stalled at -8 and -6 (watchdog at 300 s). No single tar member reproduces it: each of the 16
  members of 64 KiB or more that overlap that range compresses alone at -9 in 0.0 to 21.8 s (cc1plus.exe 42 MB,
  lto1.exe 36 MB, ...). The filter's base address is the absolute block offset (paca_codec.c:668 and :1035 pass
  `(uint32_t)blk_off`; paca_transforms.c:776-784), so the trigger depends on where the bytes sit in the input.
- Small hang input (VM, more.log section A2): the first 1 MiB of that slice is enough:
  `zstd -dc PKG | tail -c +100000001 | head -c 1048576 > hang.bin`, sha256
  e9d64f447e7a303da186d6094dfd700dad0485f51233a77b231d4d9d07ff5626. Unpatched, with a 60 s limit: -1, -2 and -10
  finish in 0.0 to 0.5 s and round-trip; -3, -4, -5, -6, -7, -8 and -9 are all still running at 60 s (killed).
  Fixed build: every level -1..-10 finishes in 0.0 to 0.4 s and round-trips exactly. (gdb was not installed, so no
  backtrace; the evidence that the loop is in the filter is that the one-line change removes the hang.)
- Compatibility (VM, `results/issues/compat.log`, from `bench/issues/verify-compat.sh`): the fix changes the
  compressed stream only for input that gets the x86 filter. For paca's README.md and `seq 1 300000` the unpatched and
  fixed builds write identical streams at -3/-6/-8/-9 and decode each other's streams exactly. For w64k and c++.exe the
  streams differ, and cross-decoding goes wrong with exit 0: the fixed decoder on unpatched streams gives 27 wrong
  bytes (w64k) and 1,111 to 1,115 (c++.exe); the unpatched decoder on fixed streams gives 24 and 1,271 to 1,274.
  So a plain one-line fix would make existing x86-filtered archives decode wrongly (silently, see issue 2). A fix
  needs a way to tell the two filter variants apart (format version or flag) and should keep the old decode path for
  old streams.

## Issue 2: original-data CRC32C never checked (VM + code)

- Header: bytes 16..19 hold orig_crc32 (parse_and_validate_frame, codec/paca_codec.c:352), header CRC32C over bytes
  0..27 at 28..31 (checked, :338-339), payload CRC32C at 24..27 (checked).
- codec/paca_codec.c:1860 `(void)hdr.orig_crc32;` just before `return orig_size;` in paca_decompress (v3 path).
  The review also found the Ultra branch returns on a length match only (codec/paca_codec.c:1635); verify.
- codec/paca_cli.c:189-203: `paca d` checks only `dec_len == PACA_ERROR || dec_len != orig_len`.
- VM: for w64k at -6, -8 and -9 the stored field equals CRC32C(original) = b1a7e23d, and CRC32C of what `paca d`
  wrote is 7d40d57d; `paca d` exits 0. At -10 both are b1a7e23d (that level round-trips this input).
- VM: flipping all bits of the stored field (and re-signing the header CRC so the frame still parses) on a stream that
  round-trips (paca's own README.md at -6, -8, -9, -10): `paca d` exits 0 and writes the correct data, so the field is
  never read.
- `-1` writes a PTB5 frame (VM: magic `PTB5`) whose CRC covers header and payload only (codec/paca_turbo.c:89-93,
  per the review; verify); there is no original-data CRC at that level.
- paca README.md:41 "Every level produces a framed, CRC32C-verified PACA bitstream decoded automatically by `paca d`";
  README.md:96 "auto-detects any level, CRC32C verified". codec/PACA_V1_REPORT.md:125 (per the review) says orig_crc32
  is kept for offline audit tools; verify the wording before quoting.

## Issue 3: default gcc build fails on Linux aarch64 (VM + upstream CI)

- codec/paca_turbo_arm64.S lines 214, 304, 411, 574, 782, 872: `tbl.16b v0, { v0 }, v1` (Apple arrangement-suffix
  syntax). GNU as rejects it. Upstream CI run https://github.com/runablehq/paca/actions/runs/47529198965, job
  "Linux ARM64 (Make + CMake)", step "Build with Make":
  `codec/paca_turbo_arm64.S:214: Error: unknown mnemonic `tbl.16b' -- `tbl.16b v0,{v0},v1'` (x6) then
  `make: *** [Makefile:74: codec/paca_turbo_arm64.o] Error 1`.
- On Linux the top-level Makefile uses the default CC (cc = gcc) unless CC is given; on Darwin it switches to clang
  (Makefile:10-16). The .S is built only for PORTABLE=0 on arm64/aarch64 (Makefile:58-61).
- `make CC=clang` builds with 0 warnings (VM). LLVM accepts the Apple form on ELF.
- README.md:55 "PACA builds with **0 warnings** across ... Linux (ARM64 & x86-64)"; README.md:57 "Linux ARM64
  (`aarch64`): ... ELF ARM64 Turbo ASM".
- VM (repros.log section C): `make` (gcc 13.3) exits 2 with exactly the six errors above and
  `make: *** [Makefile:74: codec/paca_turbo_arm64.o] Error 1`.
- Proposed fix: `sed -i 's/tbl\.16b v0, { v0 }, v1/tbl v0.16b, { v0.16b }, v1.16b/' codec/paca_turbo_arm64.S`
  (6 lines). VM: gcc build then exits 0 with 21 warnings (more.log section C: 19 -Wmisleading-indentation in
  codec/paca_fast_lz.c at 612, 614, 616, 1058, 1062, 1066 and codec/paca_lz.c at 2052, 2056, 2060, 2066, 2418, 2424,
  2430, 2453, 2460, 2504, 2507, 2510, 2514; 1 -Wunused-but-set-variable at codec/paca_fast_lz.c:519; 1
  -Wunknown-pragmas for `#pragma STDC FP_CONTRACT` at codec/paca_tensor.c:2), clang build exits 0 with 0
  warnings. The gcc-built `-1` (Turbo) writes byte-identical streams to the unpatched clang build on w64k, README.md
  and c++.exe, and both patched builds decode the unpatched clang streams exactly. The gcc build round-trips
  README.md at every level -1..-10. Not tested on macOS.
- Same CI run, other jobs fail for other reasons (not investigated): Linux x86-64 `make: *** [Makefile:100: test-cpp]
  Segmentation fault`; Windows MSVC `codec\paca_mf.c(2352,23): error C2059: syntax error: '{'`.

## Issue 4: UBSan on valid input (VM)

- Build: `make CC="clang -fsanitize=undefined -fno-sanitize=function -g"` (CC is passed to the compiler/ sub-make and
  used for linking, so this links the runtime). Results in section D of repros.log; the complete list of distinct
  reports is in more.log section D.
- VM: every round trip of README.md, `seq 1 300000`, w64k and c++.exe at -3, -6, -8, -9, -10 prints 67 to 282
  "runtime error" reports per run (compress and decompress); -1 prints none. (w64k and c++.exe still fail the round
  trip at -3..-9 because of issue 1.) The reports are "member access within misaligned address ... for type
  'pf_reuse_t' / 'paca_lz_reuse_t' / 'paca_tans_o0_cache_t' ..., which requires 64 byte alignment" and "store to
  misaligned address ... for type 'bool'", at codec/paca_fast_lz.c:96-101 (pf_reuse_reset) and
  codec/paca_codec.c:212-225 (reuse_reset_valid), among others.
- Cause (code): the cache structs contain `PACA_ALIGN(64)` members (codec/paca_internal.h:623, 632, 642, 657-658), so
  the structs require 64-byte alignment, but they are allocated with plain `calloc` (codec/paca_codec.c:425-427 for
  paca_lz_reuse_t, :442-444 for pf_reuse_t), which on glibc guarantees 16 bytes. A compiler may use aligned vector
  loads/stores on such members; that is undefined behaviour and can fault on targets with alignment-checking vector
  instructions. Not observed to fault here. Possible fix: `aligned_alloc(64, size rounded up to 64)` or
  `posix_memalign` plus `memset`, with `_aligned_malloc` on MSVC (the project already has PACA_ALIGN for MSVC).
- Full list (more.log section D: README.md, `seq 1 300000` and w64k at every level -1..-10, compress and
  decompress): 591 distinct report lines, all misalignment: 494 "member access within misaligned address", 64
  "store to misaligned address", 33 "load of misaligned address". By file: paca_codec.c 186, paca_fast_lz.c 146,
  paca_ultra_lz.c 136, paca_lz.c 69, paca_tans.c 52, paca_img2d.c 2. Most frequent types: ul_mod_t and
  paca_lz_reuse_t (93 each), bool (70), paca_tans_o0_cache_t (57), pf_reuse_t (42), paca_tans_o1_cache_t (38),
  ul_cdf16_t (34), pf_seq_tans_cache_t (31), paca_img2d_reuse_t (20), paca_tans_gram_cache_t (16). The ul_* types are
  in the Ultra (-10) code; find their allocation sites before naming them.
- The null-pointer offset at codec/paca_lz.c:2526 seen once in an earlier fuzz run did not reproduce on the input
  re-checked (nullofs.log: the first 1 MiB of the tar at -3/-6/-8/-9/-10 gives no non-alignment report). That fuzz's
  valid streams also included heads of Silesia files, /dev/urandom bytes and zeros (bench/v4/fuzz-paca-v4-vm.sh:84-87),
  and the report was not traced to one of them. Leave it out of the issue.
- VM: the same build without `-fno-sanitize=function` cannot decode valid streams at -3, -6, -8, -9 (d_exit=1, round
  trip FAIL), probably because the function-type check reads a signature before the JIT-emitted code. So
  `-fno-sanitize=function` is needed for UBSan builds; worth a note in the issue.

## Issue 5: holdout result dominated by two generated files (paca's own JSON)

- Script: bench/issues/holdout_share.py, run on codec/arena_v4_results.json at d49c133 (reads JSON only). Output:

```
file                     raw      xz-6  brotli-11    paca-9   paca-10  -10 saves vs xz-6   share
binary.macho         2338368    692008     716871    707700    707700             -15692   -3.5%
prose.txt            2097152    502092     496388    509135    498107               3985    0.9%
source.code          2097152    340488     335044    353453    350400              -9912   -2.2%
structured.json      2097152    206840     197471    200447    188909              17931    4.0%
tabular.csv          2097152    383336     390678    199436    199436             183900   40.7%
tensors.bin          2097152   1633772    1648895   1367747   1367747             266025   58.8%
web.html             2097152    313204     305834    319370    307287               5917    1.3%

-10 saves 452154 bytes vs xz-6 on the holdout; 449925 of them (99.5%) come from tabular.csv and tensors.bin.

Without tabular.csv and tensors.bin (5 files, 10726976 bytes), bits per byte:
  paca-v4-10    2052403 bytes  1.5306 bpb
  paca-v4-9     2090105 bytes  1.5588 bpb
  xz-6          2054632 bytes  1.5323 bpb
  brotli-11     2051608 bytes  1.5301 bpb
  all 7 files: paca-v4-10    3619586 bytes  1.9406 bpb
  all 7 files: paca-v4-9     3657288 bytes  1.9608 bpb
  all 7 files: xz-6          4071740 bytes  2.1831 bpb
  all 7 files: brotli-11     4091181 bytes  2.1935 bpb

Only the files copied from real system files (binary.macho, prose.txt, source.code, web.html; 8629824 bytes):
  paca-v4-10    1863494 bytes  1.7275 bpb
  paca-v4-9     1889658 bytes  1.7517 bpb
  xz-6          1847792 bytes  1.7129 bpb
  brotli-11     1854137 bytes  1.7188 bpb
```

- corpora/build_corpus.py: tensors.bin from `_generate_tensors(seed, holdout)` using `random.Random(seed)`
  (lines 466-537; holdout seed 9871); tabular.csv from `_generate_tabular_holdout` using `random.Random(seed)`
  (lines 594-640). structured.json = real Botocore JSON plus a generated JSONL telemetry log (lines 266-369).
  binary.macho is a copied dylib (lines 448-459); prose.txt from man pages and docs (73+); source.code from the
  Python stdlib and SDK headers (180+); web.html from installed HTML manuals (380+).
- paca README.md:20 labels this arena "Blind Holdout (14.92 MB, 7 unseen domains)"; README.md:29 shows
  `paca -10` at 1.941 bpb "(-11.1%)" against xz -6 at 2.183.

## Issue 6: make test-c always prints PASS (VM + code)

- Makefile:87-95: the recipe is one shell line joined with `;`, so `cmp -s` failing does not stop it and the last
  command `echo "    PASS (C CLI round-trip)"` sets the exit status. The header says "Round-trip & corruption smoke
  test" but no corruption case is run. VM (repros.log section F): with `codec/paca` replaced by a two-line sh script
  that writes "garbage" to its last argument, `make test-c` prints `    PASS (C CLI round-trip)` and exits 0.
  The stand-in used: `printf '#!/bin/sh\nfor last; do :; done\necho garbage > "$last"\n' > codec/paca; chmod +x codec/paca`.
- Fix: end the recipe with `cmp -s ... || { echo "    FAIL (C CLI round-trip)"; rm -rf "$$tmp"; exit 1; }` or add
  `set -e` and `&&`; the same pattern may exist in other targets (check verify_all.sh and test-cpp).
