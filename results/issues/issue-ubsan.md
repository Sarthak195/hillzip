# UBSan: misaligned accesses to 64-byte-aligned cache structs allocated with calloc

A UBSan build of paca prints "runtime error" reports on every round trip at -3, -6, -8, -9 and -10 on the inputs I tried (67 to 212 reports per run in the table below). All reports in the full list I collected are alignment reports (misaligned member access, load or store). The cache structs contain `PACA_ALIGN(64)` members, so the structs themselves need 64-byte alignment, but they are allocated with plain `calloc`. I saw no crash on aarch64. The concern is undefined behaviour that a compiler may turn into aligned vector accesses.

## Environment

Linux aarch64 only: GCP c4a-standard-4 (Neoverse-V2), Ubuntu 24.04.5 LTS, clang 18.1.3, fresh clone of this repo at d49c133aa4135e4f18faa2f7c0c2eee39333343d (paca v4). macOS, x86-64 and Windows were not tested.

## Steps to reproduce

Needs git, make, clang and coreutils (seq, cmp).

```sh
git clone -q https://github.com/runablehq/paca && git -C paca checkout -q d49c133aa4135e4f18faa2f7c0c2eee39333343d
(cd paca && make -j4 CC="clang -fsanitize=undefined -fno-sanitize=function -g" > build.log 2>&1; echo "ubsan build exit $?")
cp paca/README.md r.txt; seq 1 300000 > nums.txt
U=$PWD/paca/codec/paca
for f in r.txt nums.txt; do for l in 1 3 6 8 9 10; do
  "$U" -$l c < $f > u.p 2> u.c; "$U" d < u.p > u.o 2> u.d; ok=$(cmp -s $f u.o && echo ok || echo FAIL)
  echo "  $f -$l round trip $ok; compress: $(grep -c 'runtime error' u.c) reports; decompress: $(grep -c 'runtime error' u.d) reports"
done; done
```

## Expected

No UBSan reports on valid input at any level.

## Actual

Output on the test machine (counts may differ elsewhere):

```
ubsan build exit 0
  r.txt -1 round trip ok; compress: 0 reports; decompress: 0 reports
  r.txt -3 round trip ok; compress: 84 reports; decompress: 82 reports
  r.txt -6 round trip ok; compress: 87 reports; decompress: 82 reports
  r.txt -8 round trip ok; compress: 80 reports; decompress: 82 reports
  r.txt -9 round trip ok; compress: 144 reports; decompress: 75 reports
  r.txt -10 round trip ok; compress: 145 reports; decompress: 67 reports
  nums.txt -1 round trip ok; compress: 0 reports; decompress: 0 reports
  nums.txt -3 round trip ok; compress: 132 reports; decompress: 99 reports
  nums.txt -6 round trip ok; compress: 130 reports; decompress: 90 reports
  nums.txt -8 round trip ok; compress: 145 reports; decompress: 96 reports
  nums.txt -9 round trip ok; compress: 212 reports; decompress: 91 reports
  nums.txt -10 round trip ok; compress: 212 reports; decompress: 91 reports
```

Sample reports (README.md at -3; the first report from the compressor, then from the decompressor; addresses replaced by ADDR). These two lines were captured from a build without `-fno-sanitize=function` (see Notes). The build used in the steps reports the same two locations in its full list:

```
codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address ADDR for type 'pf_reuse_t', which requires 64 byte alignment
codec/paca_codec.c:212:8: runtime error: member access within misaligned address ADDR for type 'paca_lz_reuse_t', which requires 64 byte alignment
```

<details>
<summary>Summary of all distinct reports (README.md, seq 1 300000 and a 64 KiB slice of an x86-64 binary, levels -1 to -10, compress and decompress)</summary>

This list comes from a wider run than the steps above, with the same build. The 64 KiB slice and the aggregation script are not part of the steps. The pooled runs include the slice at -3 to -9, whose round trip fails for the reason described in {{bcj}}.

There were 591 distinct report lines, distinct by (compress or decompress, file:line:column, kind, type), with addresses removed. Without the compress/decompress field there are 497. All are alignment reports. The counts below are numbers of these lines:

- By kind: 494 "member access within misaligned address", 64 "store to misaligned address", 33 "load of misaligned address".
- By file: paca_codec.c 186, paca_fast_lz.c 146, paca_ultra_lz.c 136, paca_lz.c 69, paca_tans.c 52, paca_img2d.c 2.
- Most frequent types, with `const` variants counted separately: ul_mod_t 93, paca_lz_reuse_t 93, bool 70, paca_tans_o0_cache_t 57, pf_reuse_t 42, paca_tans_o1_cache_t 38, ul_cdf16_t 34, pf_seq_tans_cache_t 31, paca_img2d_reuse_t 20, paca_tans_gram_cache_t 16, paca_tans_o15_cache_t 4.
- Typical locations: the reset functions [`pf_reuse_reset`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_fast_lz.c#L94-L102) and [`reuse_reset_valid`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L211-L226), plus the Ultra (-10) model code in paca_ultra_lz.c.

</details>

## Cause

These types have `PACA_ALIGN(64)` members, so `alignof` is 64: [`paca_tans_o0_cache_t`, `paca_tans_o1_cache_t`, `paca_tans_o15_cache_t`, `paca_tans_gram_cache_t`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_internal.h#L623-L658) (and `paca_lz_reuse_t`, `paca_img2d_reuse_t`, which contain them), and [`pf_seq_tans_cache_t`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_fast.h#L53-L68) (and `pf_reuse_t`). `ul_cdf16_t` is declared with [`PACA_ALIGN(32)`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_ultra_lz.c#L166) and `ul_mod_t` contains it.

They are allocated with `calloc` (or `malloc`), which on this platform guarantees only 16-byte alignment. The list is not exhaustive:

- Encoder: [paca_codec.c:425-427](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L425-L427) (`paca_lz_reuse_t`) and [:442-444](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L442-L444) (`pf_reuse_t`).
- Decoder: [paca_codec.c:1639 and :1643](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1639-L1643) (`g_dec_reuse`, `g_dec_pf_reuse`).
- Ultra (`ul_mod_t`): [paca_ultra_lz.c:1479](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_ultra_lz.c#L1479) (encoder) and [:1563](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_ultra_lz.c#L1563) (decoder). The `mod_bak` copies at [:1312](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_ultra_lz.c#L1312) and [:1592](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_ultra_lz.c#L1592) are also `ul_mod_t`, allocated with plain `malloc`. I did not see reports from them.
- Same cache types, also via `calloc`: [paca_lz.c:116-122](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_lz.c#L116-L122) and [paca_fast_lz.c:211-213](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_fast_lz.c#L211-L213). I did not match these individually to reports.

Accessing an object at an address that does not meet its type's alignment is undefined behaviour in C. A compiler may emit aligned vector loads or stores for these members, for example aligned SSE or AVX moves on x86-64, which can fault. I did not test x86-64, and no fault was observed on aarch64.

## Suggested fix

Either allocate with the required alignment, or drop the alignment attribute from the struct members if it is not needed. This sketch was not compiled or run, and the portability of `aligned_alloc` is left to the maintainers (it needs macOS 10.15 or later, and the Windows CRT has none):

```c
static void *paca_alloc_zeroed(size_t align, size_t size) {
    size = (size + align - 1) & ~(align - 1);   /* sizeof is a multiple of alignof; this is harmless */
#if defined(_WIN32)
    void *p = _aligned_malloc(size, align);     /* release with _aligned_free */
#else
    void *p = aligned_alloc(align, size);       /* or posix_memalign */
#endif
    if (p) memset(p, 0, size);
    return p;
}
```

Use it with `align` 64 for the cache structs and 32 for `ul_mod_t` (including the `mod_bak` copies), and make sure every `free` of these buffers matches the allocator on Windows.

## Notes

- `-fno-sanitize=function` is needed. Without it (`CC="clang -fsanitize=undefined -g"`) the UBSan build could not decode valid streams: on README.md at -3, -6, -8 and -9 compression exited 0 but decompression exited 1 and the round trip failed. I did not find the exact cause; the JIT-emitted code is my guess. The two sample lines above come from that build (`grep -m1 'runtime error'` on the compressor and decompressor stderr). I did not check whether they are also the first reports in the build used in the steps.
- Level -1 printed no reports in any run I logged (README.md, `seq 1 300000`, a 64 KiB slice of an x86-64 binary, and the whole 3.3 MB binary it was cut from). Levels -2, -4, -5 and -7 were run for the full list, but its counts are pooled, so I cannot give a per-level result for them.
- Round trips of README.md and seq output are byte-exact under this build at the levels listed above (-1, -3, -6, -8, -9, -10), so the reports do not currently change results on aarch64.

