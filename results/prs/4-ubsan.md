Fixes #4.

Several heap structs have `PACA_ALIGN(64)` or `PACA_ALIGN(32)` members, so their types require that alignment, but they were allocated with plain `malloc` or `calloc` (16-byte alignment on glibc). This change allocates them with an aligned allocator. Compressed streams are unchanged.

## Change

- `pf_aligned_calloc` and `pf_aligned_free` move from [`paca_fast_mf.c`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_fast_mf.c#L50-L69) into `paca_internal.h` as `static inline`, so one definition serves every file.
- They are now used for `paca_lz_reuse_t`, `pf_reuse_t`, the tANS cache structs, the Ultra `ul_mod_t` (including the `mod_bak` copies) and `ub_xwrt_dict_t` in the BWT path, with a matching `pf_aligned_free` at every free site.
- `ub_xwrt_dict_t` is not named in #4, and UBSan did not flag it even on base. I found it while auditing for the same pattern. A scratch print showed its address at mod 32 = 16 before the change and 0 after.

## Compatibility

No format or API change. Compressed streams are byte-identical to base.

## Testing

Linux aarch64, GCP c4a-standard-2 (Neoverse-V2), Ubuntu 24.04, gcc 13.3.0, clang 18.1.3.

- UBSan build (`clang -fsanitize=undefined -fno-sanitize=function -g`), 5 inputs, levels -1 to -10, compress and decompress: 9106 "runtime error" reports on base, 1 patched. Round-trip results and exit codes match base in all 50 runs.
- The one remaining report is `paca_lz.c:2526:55` (non-zero offset applied to a null pointer), on a stream that already fails to round trip on base (#1). It is not addressed here.
- Normal clang build, 4 inputs at 5 levels: 20 of 20 compressed streams are byte-identical to base.
- Speed on the first 50 MB of the MinGW package tar (from #1) is within 1% of base at -3, -6, -9 and -10, for example compress at -10 42.421 s vs 42.441 s (best of 3) and decompress at -10 0.4134 s vs 0.4149 s (best of 7).
- gcc 13.3 `-c` on the touched files gives the same warning counts as base. `make test-c` and `verify_all.sh --no-build --fuzz-cases 16` pass (Rust and Go skipped, not installed).

To check by hand: build with `make CC="clang -fsanitize=undefined -fno-sanitize=function -g"`, then run `paca -3 c` and `paca d` on README.md. Base prints about 80 reports each; this branch prints none.

## Not tested

macOS, x86-64, and the Windows `_aligned_malloc` path (MSVC, MinGW) were not built or run. No regression test is added, because the only existing place for one is the Makefile test recipes.

## Notes

- `codec/Makefile` uses `-std=c11`, where glibc does not declare `posix_memalign`. That makefile already fails on base in 2 translation units, and the helper now sits in a shared header. The root Makefile and CMake use gnu11 and are fine.
- `paca_mf.c` keeps its own `mf_aligned_calloc` without a `_WIN32` branch. I left it alone to keep this change scoped.
- The `mod_bak` copies now zero memory that the following `memcpy` overwrites. I saw no measurable cost.
