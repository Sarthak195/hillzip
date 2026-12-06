Fixes #1.

The x86 BCJ filter now skips a CALL/JMP candidate when the protected byte is 0x00 or 0xFF, as the LZMA SDK and xz do. Before, it skipped when the byte was not 0x00/0xFF, which gave wrong output with exit status 0 at -3 to -9 and could keep the encoder running indefinitely. The stream for x86-filtered blocks changes, so the corrected filter is written under a new transform id and the old test is kept for decoding only.

## Change

- `codec/paca_transforms.c`, `x86_bcj_lzma_exact`: the skip test ([base](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_transforms.c#L724)) is now `b == 0x00u || b == 0xFFu`. A `legacy` argument selects the old test; the new `paca_x86_bcj_inverse_legacy` uses it.
- Same function, retry loop ([base](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_transforms.c#L737-L745)): stops after two passes. The second pass leaves the complement of the protected byte in the tested byte, so a loop that ends does so within two passes. A third pass is reached only when the protected byte is 0x00/0xFF, which only the old test allows, and the loop then never ends.
- `codec/paca_internal.h`, transform enum ([base](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_internal.h#L174)): `PACA_TRANS_X86_BCJ` is now 5. Id 3 becomes `PACA_TRANS_X86_BCJ_LEGACY`, decode only.
- `codec/paca_codec.c`, `flush_bcj_run` and the two dispatch branches in `paca_decompress` ([base](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L1605)): id 3 goes to the legacy inverse. Encoders write id 5 through the enum.

## Compatibility

- New streams with an x86-filtered block (-3 to -9) use id 5. Decoders without this change reject them: `paca d` prints `decompression failed (corrupted payload or CRC mismatch)` and exits 1. The frame version is not bumped, so the header is accepted and the failure comes at the first id 5 block. Streams without such a block are byte-identical to before.
- -10: the Ultra-LZ frame has its own x86 transform, unchanged. For some inputs -10 falls back to the -9 codec, and those streams can use id 5.
- Id 3 streams decode exactly as before, including the wrong bytes the old encoder produced. This change cannot recover them.
- The two-pass cap changes output only where the old loop never ended. A legacy decode that would have hung now returns, with output that is not meaningful, and exit 0 unless the CRC check from the fix for #2 (a separate PR) rejects it. I found no stream written by the base encoder that hangs the decoder.

## Testing

Linux aarch64, GCP c4a-standard-2 (Neoverse-V2), Ubuntu 24.04, clang 18.1.3 (0 build warnings). Inputs are those of #1.

- Exact round trip at -1 to -10 on the 64 KiB window of MinGW `c++.exe`, the whole file and the 1 MiB hang input (0.0 to 0.5 s per level), and at -6, -8, -9 on the 50 MB slice from byte 100,000,001.
- Base streams of README.md, `seq 1 300000`, the window and `c++.exe` at -3, -6, -8, -9, -10 decode with the patched decoder to the bytes the base decoder gives.
- Base decoder on new window and `c++.exe` streams: exit 1 at -3, -6, -8, -9. The new -10 streams of those inputs were readable by the base decoder.
- Sizes at -9: `c++.exe` 1,438,120 to 1,437,287 bytes; first 50 MB of the package tar 13,300,808 to 13,269,828. Decode of that tar: 107 ms both (best of 7).
- Against xz 59fe283, 6,000,000 random E8/E9/00/FF-heavy buffers per build (NEON and scalar): no encoder or decoder difference, no hang. With versus without the cap, 24,000,000 cases per build: no difference where the uncapped loop ended; about 574,000 uncapped cases never ended, all legacy. The harness is not in this PR.
- `make test-c` and `scripts/verify_all.sh` pass. A gcc 13.3 build and a `PORTABLE=1` clang build round-trip the window and hang input with streams identical to the NEON clang build.

## Not tested

- macOS, x86-64, Windows/MSVC.
- No regression test is added, to avoid conflicts with the other open changes to the test files. I can add one as a follow-up.
