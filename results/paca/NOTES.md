# paca on the bench VMs: how it was built, run and tested

Runable's own compressor, tested on the same machines and with the same harness as our two tracks.

- **Source.** https://github.com/runablehq/paca at commit `7253b5bda5db3e5f94dc1084a1b47e88c60945b4` ("PACA v3: ARM64 Micro-JIT & Parallel Algebraic Compression Architecture"), MIT license. It was cloned into a folder outside this repo. No paca code is in hillzip.
- **Machines and harness.** GCP Axion VMs (Neoverse-V2, Ubuntu 24.04, clang 18.1.3), all cloned from one disk image. The build and the first runs used the 8-core bench VM. The results below come from 4-core clones, one run per corpus with all seven codecs interleaved file by file. The harness is the one our tracks use for head-to-heads: `bench/compare-multi-vm.sh`, CLI from stdin to stdout, user+sys CPU time of the whole process, fastest of 3 compress and 5 decompress runs. Every output is compared byte for byte with the input.
- **Only speeds from one run are compared.** In the first paca run, our own unchanged binaries timed 5 to 7% slower on held-out data than in the round-2 run on the same VM, and the 4-core VMs differ from each other by up to about 6%. `silesia.jsonl` and `heldout.jsonl` hold that first run (our tracks and paca only); `baselines-*.jsonl` are the xz and brotli rows of the round-2 runs. The `all7-*.jsonl` files replace both.
- **It does not build on Linux as published.** `make all` stops at `compiler/arm64_emit.c:4` with `libkern/OSCacheControl.h: No such file or directory`. The local change in [`arm64_emit-linux.patch`](arm64_emit-linux.patch) does three things:
  - guards the macOS-only includes;
  - adds a `clock_gettime` fallback for `paca_now_ns`;
  - defines `MAP_JIT` as 0 where it is missing.

  The codec only uses the JIT under `__APPLE__ && __aarch64__` (`codec/paca_tans.c:6-10`), so on Linux paca runs its plain-C tANS decode loops plus its NEON code. Its published speeds are from an Apple M4 with the JIT, measured in-process.

  Correction (after the submission, from the v4 review in `results/v4/`): this holds for 7253b5b only. From 93e6b64 on, the JIT is compiled in on Linux ARM64 as well (`compiler/arm64_emit.h:8-14`), so the 93e6b64 runs in `results/x/` may have used it. Whether it ran there is unknown, because the code falls back to plain C without saying so. The v4 build in `results/v4/` has the JIT linked in.
- **Compiler.** paca's Makefile uses `cc`, which is gcc 13 on this VM. With clang the build also needs `-D_GNU_SOURCE`, because `posix_memalign` is otherwise undeclared under `-std=c11`. The build used here is `make -j8 all CC=clang CPU_FLAGS="-mcpu=native -D_GNU_SOURCE"`. On five Silesia files (mozilla, webster, x-ray, sao, dickens), compression speed was the same with either compiler. Decompression with clang was:
  - 13% faster in total at -9, and 19% faster at -6;
  - faster on mozilla, webster and dickens;
  - 3 to 10% slower on sao and x-ray.

  So the head-to-heads use the clang build.
- **The encoder output depends on the compiler.** mozilla at -9 was 15,815,191 bytes with gcc and 15,815,192 bytes with clang; the other four files were identical. paca's optimal parser uses floating-point costs.
- **Separate user.** Every paca run, meaning both head-to-heads and the fuzz, ran as a separate VM user without sudo. The held-out copy sat in that user's private home only while it was in use.
- **Malformed-input test.** [`bench/fuzz-paca-vm.sh`](../../bench/fuzz-paca-vm.sh) builds the paca CLI twice with clang, once with AddressSanitizer and once with UndefinedBehaviorSanitizer in recover mode. It compresses 9 seeds at -9 and -6, and for each seed and level runs two families of 600 cases (21,600 in all):
  - **raw:** the same 6 mutation kinds as our own fuzz;
  - **fix:** mutations inside the blocks, or a forged original size, after which paca's header and payload CRC32C are recomputed, so the stream reaches the block decoders.

  Before the cases run, a positive control must pass: the same ASan flags must catch a planted heap overflow (exit 99). An earlier run silently skipped the CRC repair (see prompts.md, decision 32); its numbers are discarded.

  paca checks a CRC32C of the whole compressed stream before it decodes anything. It does not check a CRC of the decoded output. So "WRONG" in the fix family (exit 0 with different output) is expected by design, and only sanitizer reports, signals and hangs count as bugs there.
- **Code review.** [`review.json`](review.json) is the output of `prompts/workflows/paca-review.js`:
  - 7 readers;
  - 2 skeptics per concern;
  - an Opus judge on split votes or high-severity concerns.

  Its static memory-safety suspicions came from single readers and were not verified by the panel. They stay unverified unless the fuzz reproduces them.

## Results

### Silesia (12 files, 211,938,580 bytes)

One run on the Mumbai 4-core VM; per-file rows in [`all7-silesia.jsonl`](all7-silesia.jsonl).

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 46,612,419 | -3.80% | -5.96% | 3.559 | 113.3 | all 12 files |
| hz-fast | 51,508,211 | +6.30% | +3.92% | 2.055 | 424.8 | all 12 files |
| paca-9 | 48,882,035 | +0.88% | -1.38% | 3.366 | 479.5 | all 12 files |
| paca-6 | 53,318,755 | +10.04% | +7.57% | 19.594 | 512.5 | all 12 files |
| paca-3 | 63,310,630 | +30.66% | +27.73% | 47.916 | 563.0 | all 12 files |
| xz-9e | 48,456,004 | +0.00% | -2.24% | 2.227 | 95.4 | all 12 files |
| brotli-11 | 49,564,563 | +2.29% | +0.00% | 0.649 | 355.9 | all 12 files |

### Held-out (15 files, 160,544,790 bytes)

One run on the Delhi 4-core VM; per-file rows in [`all7-heldout.jsonl`](all7-heldout.jsonl).

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 39,908,209 | -0.11% | -3.18% | 2.732 | 108.8 | all 15 files |
| hz-fast | 41,706,633 | +4.39% | +1.18% | 1.622 | 358.4 | all 15 files |
| paca-9 | 40,176,342 | +0.56% | -2.53% | 2.340 | 343.9 | all 15 files |
| paca-6 | 47,127,680 | +17.96% | +14.33% | 24.727 | 387.2 | all 15 files |
| paca-3 | 56,718,312 | +41.96% | +37.60% | 80.910 | 469.6 | all 15 files |
| xz-9e | 39,952,992 | +0.00% | -3.08% | 1.821 | 96.8 | all 15 files |
| brotli-11 | 41,220,541 | +3.17% | +0.00% | 0.623 | 349.1 | all 15 files |

### What the tables say

- **paca -9 is close to "xz's size at brotli's speed".** It is 0.9% (Silesia) and 0.6% (held-out) bigger than xz -9e, and decompresses 5.0 and 3.6 times faster than xz. Against brotli -11 it is 1.4% and 2.5% smaller and compresses 5.2 and 3.8 times faster. It decompresses 35% faster than brotli on Silesia and 1.5% slower on held-out.
- **paca -9 beats our fast track** on size (5.1% and 3.7% smaller) and compression speed (1.6 and 1.4 times faster). It decompresses 13% faster on Silesia and 4% slower on held-out.
- **Our max track is smaller than paca -9** by 4.6% on Silesia and 0.7% on held-out. paca -9 decompresses 4.2 and 3.2 times faster than max.
- **Large English text is fast's decode weak spot.** Against brotli, fast decodes webster at 0.87x, nci at 0.89x and enwik8 at 0.89x (0.83x in the round-2 run). Fast is ahead on almost every other file, so its held-out total moves around brotli's: 3% slower in the round-2 run on the 8-core VM, 2.7% faster in this one.
- **Fairness notes.** paca was developed on Silesia and enwik8, and our tracks were climbed on Silesia, so neither Silesia total is blind. Our decoders also check a CRC32C of the decoded data; paca does not (below). The check is cheap: CRC32C runs at about 18.7 GB/s on these VMs (11 ms of CPU for Silesia's 212 MB), about 2% of fast's decode time. paca runs here without its Apple-only JIT.

- **Precision.** Speed differences under about 6% are within today's spread between runs and VMs (see "Only speeds from one run are compared" above). On held-out, paca -9 decoding 1.5% slower than brotli and 4% slower than fast, and fast decoding 2.7% faster than brotli, are ties at this precision.

### Malformed input (21,600 cases)

Full report in [`fuzz.txt`](fuzz.txt), from the run with the positive control.

- The positive control passed: the same ASan flags caught a planted heap overflow.
- **raw** (10,800): all rejected by paca's frame and checksum checks, except 23 that decoded to the original (truncations at the full length and forged fields that already held the forged value).
- **fix** (10,800): 9,201 reached the block decoders. 6,081 were rejected by a block decoder, 92 decoded to the original and 3,028 decoded to wrong output with exit 0. The wrong outputs are expected: paca stores a CRC32C of the original data but never checks it (`codec/paca_codec.c:1180`), so damage that gets past the stream checksum goes undetected. Our two tracks check the original data's CRC32C when decoding.
- **No AddressSanitizer report, crash or hang** in any of the 21,600 cases.
- **UndefinedBehaviorSanitizer** on valid streams: misaligned accesses to structs in many places (for example `codec/paca_codec.c:130-143`, the decoder's reuse caches) and one non-zero offset applied to a null pointer (`codec/paca_lz.c:2520`). The malformed cases hit no further UB sites. On these ARM64 VMs they caused no fault or wrong output, but they are undefined behavior in C.
- The review's four static memory-safety suspicions (a ~4 GiB memset through an integer wrap, and three over-reads) were not reproduced. They remain unverified: random mutation cannot rule them out.
