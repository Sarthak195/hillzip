Fixes #2.

`paca_decompress` now computes CRC32C over the decoded output and returns `PACA_ERROR` when it differs from the value in the frame header. Before, the field was parsed but never compared, so a length-preserving decode error gave exit status 0 from `paca d`.

## Change

- `codec/paca_codec.c`, `paca_decompress`, v3 path: the trailing `(void)hdr.orig_crc32;` ([base](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1860)) becomes a comparison of `paca_crc32c(dst, orig_size)` with `hdr.orig_crc32`.
- Same file, Ultra branch: the same comparison after the existing length check ([base](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1635)).
- `bindings/python/test_paca.py`: new `test_original_crc_mismatch_rejection`. It flips the stored CRC, re-signs the header CRC and expects `PacaError` at -3, -9 and -10. It fails on base and passes here.

`paca d` already exits 1 on `PACA_ERROR`, so `codec/paca_cli.c` is unchanged.

## Compatibility

- Format: unchanged. No encoder changed. Every v3 and Ultra writer already stores the CRC32C of the input.
- Streams whose stored CRC does not match the decoded output are now rejected. This includes streams that decode wrongly today because of #1 (x86 BCJ data at -3 to -9). They exit 1 instead of writing wrong data, which stays visible until #1 is fixed.
- Level -1 (PTB5) has no original-data CRC and is not changed. A check there needs a new Turbo frame field, so it is out of scope. The README's "CRC32C-verified" wording therefore still does not hold for -1; this PR does not change the README.
- Cost: one extra read of the output. On the build below, decode time rose 0 to 4% (first 50 MB of the MinGW package tar from #1, output to /dev/null, best of 5, with the #1 fix in both trees): -1 0.0%, -3 +3.6%, -6 +4.2%, -9 +2.9%, -10 +0.9%. A `PORTABLE=1` build uses the software CRC32C and was not measured, so the cost there may be higher.

## Testing

Linux aarch64, GCP c4a-standard-2 (Neoverse-V2), Ubuntu 24.04, gcc 13.3.0 and clang 18.1.3; built with clang.

- `make test-c` passes, `make test-cpp` 74 passed 0 failed, `make test-python` 9 tests OK.
- `scripts/verify_all.sh --no-build --fuzz-cases 16`: all checks passed.
- Repro (a) from #2, -3 to -9: base exits 0 with wrong output, this change exits 1.
- Repro (b) from #2 (stored CRC flipped, header re-signed; paca's README.md at -2, -3, -6, -8, -9, -10 and a 3 MB slice of the package tar at -3, -9, -10): base exits 0, this change exits 1.
- Valid small inputs (including empty and 1 byte) at -1 to -10: exit 0, streams byte-identical to base.
- With the #1 fix in both trees, the first 50 MB of the package tar at -1 to -10 and a 50 MB multi-block input round-trip with exit 0.
- 228 streams from older encoders (7253b5b, 93e6b64): none that base decoded correctly was rejected. 28 that base decodes wrongly were rejected.

## Not tested

- macOS, x86-64, Windows/MSVC and gcc builds. Only clang on aarch64 was run.
- Rust and Go bindings (toolchains not installed).
- The lab directories have their own copies of `paca_decompress`; not changed.
- The new test flips the stored CRC on single-block v3 and Ultra input only. Wrong-output and multi-block cases were checked by the command-line runs above, not in the suite.
