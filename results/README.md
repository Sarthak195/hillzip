# Results

Every measurement behind the [README](../README.md), and the results published before round 5. The last full run of every codec on every data set is round 5's: [`r5/final.md`](r5/final.md); later rounds' numbers are in the rows listed below, and the README labels which run each number comes from.

| Path | What it holds |
|---|---|
| [`r5/`](r5/) | Round 5. `final.md` (every table: 8 codecs x 8 data sets, average, minimum and maximum speeds), `final-detail.md` (per-VM averages and every file's bytes), the raw rows of the stats runs (`stats-final5-*.jsonl`, `stats-arena5-*.jsonl`), the 2-core gate measurements (`gates2c-summary.md`), the data checksums (`data-sha256.txt`), the round's re-scores (`rescore-*.json`) and the fuzz and x86-64 checks (`post/`) |
| `r5/stats-*.jsonl` after round 5 | Same row format, later runs: `val6a` and `train6a` (round 6a's ultra and max on the validation sets and the full training set, one pass), `speedmap` (36 codec levels on Silesia, one pass), `gateszstd` (zstd -1, -3 and -6 on Silesia and the training sample, 3 passes on 3 VMs: turbo's and turbo1's gates), `final7` (turbo, fast and zstd -3 on every data set, 3 passes on 3 VMs), `macz8` (the same three on the rebuilt Mac arena files), `val8` and `valmac8` (today's ultra and max sizes, one pass) |
| [`r6/`](r6/) | Round 6: paca -10 on the training sample (`stats-pacac6-*.jsonl`, the per-domain reference), the trusted scorer's results for ultra and max after round 6a (`scoreall-fb453e7-*.json`) and on the re-based baseline before wave 6b (`scoreall-52e0e0e-*.json`), and round 6a's fuzz of ultra and max (`post/`) |
| [`r7/`](r7/) | Round 7: fuzz of turbo and fast, and the x86-64 check of all four tracks (`post/`) |
| [`r8/`](r8/) | Round 8: fuzz of turbo and turbo -1 after the merge (3c1588e) and of turbo -1 after the port of turbo's speed-ups (`post/fuzz-turbo1-5d07a56*`) |
| [`r9/`](r9/) | Round 9a: the trusted scorer's results for ultra and max on main after the merge (`scoreall-b2aa59b-*.json`, the baselines after round 9a), fuzz of ultra (version 8), max (version 6), turbo and turbo -1 (now turbo's level 1, `hz c -1`), and the x86-64 check of all five tracks at b2aa59b (`post/`, 55 of 55). After the owner reverted U9-1 (0.3% smaller Silesia for about 10% slower decode) and merged U9-2: ultra's score on main 63c5f3d (`scoreall-63c5f3d-ultra.json`, stream version 9, the baseline from then on), its fuzz and the x86-64 check of all five tracks with both c6 DNA files (`post-final/`, 80 of 80) |
| [`r9b/`](r9b/) | Wave 9b: fuzz of turbo -1 (turbo's level 1) after L9-1's encoder change (6ffbd99, 9,120 cases, clean) and the x86-64 check of all five tracks with four extra c6 files (`post/port.txt`, 74 of 75: ultra's encoder gave 2 bytes more on x86-64 for yeast-r64-dna.fa, older than round 9 (652640c too), caused by gcc's fused multiply-add on aarch64; both streams decode on both architectures); after the fix (ultra and max built with `-ffp-contract=off`, 9508e6a) the check is 80 of 80 with both c6 DNA files (`post-fix/port.txt`) |
| [`r6b/`](r6b/) | Wave 6b: the trusted scorer's result for ultra on main after the merge (`scoreall-652640c-ultra.json`, the baseline for round 9), fuzz of ultra at stream version 7 (652640c) and the x86-64 check of all five tracks at 652640c (`post/port.txt`: same bytes on both architectures and each decodes the other's, 100 of 100 cases) |
| [`r1/`](r1/) to [`r4/`](r4/) | Rounds 1 to 4: scores, head-to-heads, fuzz and cross-arch logs |
| [`final/`](final/) | The first submission's final run, including the one blind measurement (`summary.md`) |
| [`paca/`](paca/) | The first paca study: code review, benchmarks and fuzz (`NOTES.md`) |
| [`x/`](x/) | More data sets, after round 4 (`summary.md`) |
| [`v4/`](v4/) | The paca v4 check: review, benchmarks, fuzz and the x86 filter fix test (`summary.md`) |
| [`issues/`](issues/) | The six issues raised on paca: texts and reproduction logs |
| [`prs/`](prs/) | The five fix pull requests opened on paca: texts, test logs and `posted.md` |
| `brotli-datasets.json` | The research on brotli's own benchmark data |
| `baselines-*.jsonl`, `baselines-versions.txt` | The first competitor measurements and the versions built |

## Earlier results: rounds 1 to 4 and the paca v4 check

These are the measurements published with the first submission (rounds 1 to 3, then round 4) and the checks made after it. They ran on the earlier 4-core VMs with the code of that time; round 5 changed max and fast and added ultra, so for current numbers use the [README's results](../README.md#results-in-detail).

The agents climbed on Silesia (12 files, 212 MB). The blind set is 150 MB that no agent or decision touched: 50 MB slices of Wikipedia (enwik9), the Linux 6.12 source tar and a MinGW-w64 gcc package. They were fixed and checksummed before any codec ran on them, and measured once after round 3, the last planned round. Each cell compares the track with its target on the same machine:

| | Silesia (climbed on, 212 MB) | Blind set (150 MB) |
|---|---|---|
| **max** vs xz -9e | **4.8% smaller**; compresses 23% faster; decompresses 15% faster | 3.0% bigger; compresses 12% faster; decompresses 15% faster |
| **fast** vs brotli -11 | **1.6% smaller**; compresses 3.9 times as fast; decompresses 1.6 times as fast | 8.0% bigger; compresses 3.3 times as fast; decompresses 28% faster |

fast's row is the code after round 4, which I asked for after the blind run to beat paca (below); its blind numbers are a second measurement. max did not change between the blind run and round 5.

**The climb overfit Silesia.** On Silesia both tracks beat their targets on all three counts. On the blind set both still compress and decompress faster than their targets, but neither is smaller. max beats xz on the Wikipedia slice (0.9% smaller) and loses on the Linux source (1.7% bigger) and the MinGW package (5.1% bigger). fast is bigger than brotli on all three files: round 3's fast, measured once, was 7.0% bigger in total and decompressed 16% slower; round 4's fast is 8.0% bigger and decompresses 28% faster. The first blind results are reported as measured, and no code changed because of them (decision 39 in [`prompts.md`](../prompts.md)); round 4 aimed at paca's Silesia numbers.

### Against paca

After the first publish I asked for one more round aimed at paca -9, Runable's own compressor (round 4, decisions 45 to 47 in [`prompts.md`](../prompts.md)). Then fast, paca -9 and brotli -11 ran together, file by file on one VM per file:

| | fast (after round 4) | paca -9 | brotli -11 |
|---|---|---|---|
| Silesia bytes | **48,760,783** | 48,882,035 | 49,564,563 |
| Silesia compress / decompress, MB/s | 2.60 / **583** | **3.53** / 495 | 0.67 / 365 |
| Blind set bytes | 17,242,646 | 19,333,387 (one file corrupted) | **15,959,881** |
| Blind set compress / decompress, MB/s | 2.47 / **863** | **4.46** / 622 | 0.74 / 672 |

**After round 4, fast beat paca on two of the three counts:** it is smaller (0.25% on Silesia, 10.8% on the blind set) and decompresses faster (18% and 39%), but paca compresses 1.4 to 1.8 times faster. Reaching paca's compression speed needed a cheaper encoder, which did not fit in the time left; round 5 did it (see the [README's results](../README.md#results-in-detail)). max is smaller than paca on Silesia (5.7%) and the blind set (17.5%) but decompresses about 4 times slower; on paca's own corpus paca is smaller than both tracks (below). paca also corrupted the MinGW slice without an error, and its newest commit still does (below). paca v4, pushed after the deadline, adds a level -10 that is smaller than max on most data sets but decompresses up to 3 times slower. v4 still corrupts the MinGW slice, now at -6 and -8 too, and the cause is a reversed test in paca's x86 filter ("paca v4, pushed after the submission", below).

### More data sets, after round 4

After round 4 I asked for more data sets and a re-test (decisions 48 to 52 in [`prompts.md`](../prompts.md)). No code changed. Each VM ran every codec file by file as `hzext` under the scoring lock, with one compress run and three decompress runs per file, so sizes are exact and speeds are rougher. The data:
- paca's own benchmark data: Silesia (in the tables above; here only paca's newest commit ran on it), enwik8, and the corpus its `corpora/build_corpus.py` builds. On Linux that is CSV, float tensors, source code, prose and JSON: its binaries domain needs macOS, and its HTML domain came out empty.
- The held-out folder, now head to head.
- Three new 50 MB slices, cut like the blind set at other offsets: Wikipedia at 900 MB, the Linux tar at 1,000 MB and the MinGW tar at 100 MB.

The scripts are in [`bench/x/`](../bench/x/) and every row is in [`results/x/`](x/). "paca -9" is the 7253b5b build used everywhere above; paca's newest commit writes the same bytes on every file both builds finished. Bytes per data set, smallest in bold:

| Data set | max | fast | paca -9 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|
| enwik8 (paca benchmarks on it; 100 MB) | **24,589,989** | 25,255,273 | 24,911,168 | 24,831,648 | 25,742,001 |
| paca's own corpus, train split (5 files, 6.4 MB) | 2,381,738 | 2,573,135 | **2,093,256** | 2,498,204 | 2,505,933 |
| paca's own corpus, holdout split (5 files, 6.4 MB) | 2,352,508 | 2,546,055 | **2,006,970** | 2,477,912 | 2,475,071 |
| Held-out folder without enwik8 (14 files, 61 MB) | **14,976,807** | 15,946,006 | 15,265,174 | 15,121,344 | 15,478,540 |
| Three new 50 MB slices, cut like the blind set at other offsets | **30,299,806** | 32,275,917 | did not finish mingw-w64-gcc-tar-at100M | 31,330,836 | 31,958,013 |

Compress / decompress, MB/s of CPU time (one compress run, best of three decompress runs):

| Data set | max | fast | paca -9 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|
| enwik8 (paca benchmarks on it; 100 MB) | 2.62 / 103 | 1.32 / 551 | 1.86 / 340 | 1.32 / 96 | 0.58 / 384 |
| paca's own corpus, train split (5 files, 6.4 MB) | 1.78 / 66 | 4.13 / 308 | 8.46 / 373 | 3.45 / 57 | 0.88 / 181 |
| paca's own corpus, holdout split (5 files, 6.4 MB) | 1.72 / 69 | 4.13 / 345 | 8.67 / 369 | 2.96 / 58 | 0.84 / 182 |
| Held-out folder without enwik8 (14 files, 61 MB) | 3.20 / 93 | 3.10 / 414 | 3.23 / 330 | 3.17 / 90 | 0.65 / 299 |
| Three new 50 MB slices, cut like the blind set at other offsets | 2.91 / 117 | 2.02 / 527 | n/a | 2.12 / 104 | 0.61 / 371 |

- **paca's newest commit changes nothing measured here.** Commit 93e6b64 was pushed on 2026-12-05 ("cross-OS/cross-arch portability"). It writes byte-identical output to 7253b5b on every file both builds finished, including Silesia (48,882,035 bytes) and the blind set. It still corrupts the blind MinGW slice: both builds exit with code 0 both ways, and the output differs from the input in 100 bytes, the first at byte 349,380.
- **On its own corpus, paca wins clearly.** It is 16 to 19% smaller than xz -9e and brotli -11, and 12 to 15% smaller than max. Nearly all of that comes from the CSV (29 to 48% smaller than xz) and the float tensors (17% smaller). On the source, prose and JSON files brotli is smallest.
- **enwik8, paca's other benchmark file.** max is smallest: 0.97% under xz -9e and 1.3% under paca. fast is 1.9% under brotli -11 but 1.4% over paca, and it decompresses fastest (551 MB/s against paca's 340).
- **The held-out folder** (14 files, enwik8 left out). max is again smallest: 0.96% under xz -9e and 1.9% under paca. Then come xz, paca and brotli. fast is 3.0% over brotli and 4.5% over paca, but decompresses fastest. paca is smallest on the ARM64 binary.
- **The three new slices.** max is smallest on all three, 3.3% under xz -9e in total; on the blind set it was 3.0% bigger. fast is bigger than brotli -11 on all three, but by 1.0% in total against 8.0% on the blind set; it compresses 3.3 times as fast and decompresses 42% faster. On the two slices paca finished, max is smaller than paca (1.7% and 3.3%) and fast is bigger (1.5% and 1.7%).
- **paca stalled on the new MinGW slice.** Neither build finished compressing it. The old one was stopped after 400 s of CPU and the new one after 155 s; paca compresses each of the other 50 MB slices in 5 to 20 s. A watchdog added during the run stopped them (`bench/x/x-paca-watchdog.sh`), so paca has no size for that file.

### paca v4, pushed after the submission

paca's authors pushed v4 (commit d49c133, "PACA v4: 100% 4-Arena Pareto Sweep") at 19:35 IST on 2026-12-05, after the deadline and after the checks above. It adds levels -1 to -10 and four new engines; -9 is still the default and runs the same encoder as before. At 22:46 I asked for it to be checked (section 3 of [`prompts.md`](../prompts.md), decisions 53 to 61). The agent did four things:
- a read-only code review by a workflow of readers, skeptics and judges (`prompts/workflows/paca-v4-review.js`, `results/v4/review.json`);
- a build on the same VMs, as `hzext`, with `make all CC=clang` and no other change. paca's default `make` (gcc 13) fails on Linux because its new Turbo assembly uses Apple-only syntax (`tbl.16b`). This build runs paca's ARM64 JIT;
- every codec on seven data sets, file by file as in the section above;
- a malformed-input fuzz of all the new decoders.

Scripts are in [`bench/v4/`](../bench/v4/), and every row is in [`results/v4/`](v4/) (`summary.md` has the per-file tables). There is one compress run and three decompress runs per file, so speeds are rougher than in the README's round 5 tables. Bytes, smallest in bold:

| Data set | max | fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Silesia (12 files, 212 MB) | 46,108,996 | 48,760,783 | **43,872,026** | 48,882,035 | 50,928,725 | 48,456,004 | 49,564,563 |
| Held-out folder (15 files with enwik8, 161 MB) | 39,566,796 | 41,201,279 | **38,042,572** | 40,176,342 | 44,274,190 | 39,952,992 | 41,220,541 |
| Blind set (3 slices, 150 MB) | 15,951,634 | 17,242,646 | **14,931,886** | corrupted one file | corrupted one file | 15,482,124 | 15,959,881 |
| Wikipedia and Linux slices at 900 / 1,000 MB | 17,855,837 | 18,566,714 | **17,628,046** | 18,272,404 | 19,445,600 | 18,072,652 | 18,317,530 |
| MinGW slice at 100 MB | **12,443,969** | 13,709,203 | 12,714,531 | stopped at 300 s | stopped at 300 s | 13,258,184 | 13,640,483 |
| paca's own corpus, train split | 2,381,738 | 2,573,135 | **2,070,856** | 2,093,256 | 2,124,336 | 2,498,204 | 2,505,933 |
| paca's own corpus, holdout split | 2,352,508 | 2,546,055 | **1,993,764** | 2,006,970 | 2,024,284 | 2,477,912 | 2,475,071 |

Compress / decompress, MB/s of CPU time:

| Data set | max | fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Silesia | 2.72 / 107 | 2.31 / 561 | 2.45 / 67 | 3.19 / 477 | 2.29 / 660 | 2.08 / 93 | 0.63 / 337 |
| Held-out folder | 2.90 / 104 | 1.78 / 492 | 4.28 / 48 | 2.35 / 355 | 1.87 / 586 | 1.80 / 97 | 0.62 / 349 |
| Blind set | 2.60 / 193 | 2.35 / 807 | 2.88 / 73 | n/a | n/a | 2.24 / 172 | 0.72 / 634 |
| Wikipedia and Linux slices | 2.96 / 135 | 1.84 / 632 | 11.29 / 45 | 3.13 / 403 | 1.80 / 705 | 1.83 / 121 | 0.68 / 439 |
| MinGW slice at 100 MB | 2.93 / 94 | 2.36 / 388 | 1.27 / 86 | n/a | n/a | 2.84 / 83 | 0.52 / 289 |

- **paca -10 is now smaller than max on most data.** It is 4.85% smaller on Silesia, 3.85% on the held-out folder, 6.39% on the blind set and 1.28% on the two slices. Over the five data sets that are not paca's own, -10 is 3.6% smaller than max, and max is 2.4% smaller than xz -9e. max decompresses 1.1 to 3.0 times faster than -10. max is still smaller on the MinGW slice at 100 MB (by 2.2%), on both Linux source slices (-10 is twice max's size on one), on 5 of the 12 Silesia files (mozilla, mr, ooffice, samba, xml) and on 8 of the 15 held-out files.
- **fast against v4.** fast is smaller than paca -8 (4.3 to 6.9%), the new level paca's README pitches against zstd -19, on Silesia, the held-out folder, the blind set and the two slices, at about the same compression speed; -8 decompresses 7 to 19% faster. On paca's own corpus -8 is smaller. Against -9, the level round 4 aimed at, nothing changed: v4 -9 writes the same bytes as 7253b5b at the same speeds (3.19 / 477 against 3.20 / 463 on Silesia in the same run), so the comparison in "Against paca" still holds.
- **The MinGW bug is still there in v4, now at more levels, and the cause is found.** -9, and the new Fast engine at -6 and -8, decode the blind MinGW slice to wrong output with exit code 0 (100, 90 and 91 bytes differ). None of them finishes compressing the MinGW slice at 100 MB in 300 s. -1 and -10 round-trip both slices. The first wrong byte is inside `mingw64/bin/c++.exe`, and a 64 KiB window around it is enough to reproduce the error (`results/v4/v4-detail.txt`). The code review traced it to paca's x86 branch filter. `codec/paca_transforms.c:724` skips a call when the checked byte is *not* 0x00 or 0xFF, the reverse of the LZMA SDK filter it is modelled on. So the decoder skips calls the encoder converted, and the encoder's retry loop can cycle forever. A build with only that test flipped round-trips both MinGW slices at -6, -8 and -9 and compresses the 100 MB slice in 3 to 26 s (`bench/v4/bcjfix-test.sh`, `results/v4/v4-bcjfix.txt`). The same test is in all three paca commits we tested. paca still never checks the stored CRC32C of the original data, so nothing reports the error.
- **Reported to paca (6 Dec).** Each reproduction was re-run from a fresh clone on a VM, then six issues were raised on [runablehq/paca](https://github.com/runablehq/paca/issues) (#1 to #6). The re-run sharpened the x86 filter bug. It hits every level from -3 to -9, and the first 1 MiB of the 100 MB slice is enough to hang the encoder. The plain one-line fix would make existing x86 archives decode wrong, so issue #1 proposes a versioned fix. The other issues: the unchecked CRC; the gcc build failure; the UBSan alignment reports; how the holdout result is reported; and a `make test-c` that always passes. Scripts and logs are in `bench/issues/` and `results/issues/`.
- **Malformed input.** 51,000 corrupted v4 streams over the five levels (two rounds; 24,000 of them with paca's checksums recomputed so they reach the block decoders) gave no AddressSanitizer report, crash or hang, through the normal build and, for -1, -6 and -8, an ASan build of paca's portable C path, which ASan can fully see (`results/v4/v4-fuzz-*.txt`, `bench/v4/fuzz-paca-v4-vm.sh`). UndefinedBehaviorSanitizer found only misaligned struct accesses and one null-pointer offset on valid streams, as in the older builds, and nothing new on corrupted ones. Many repaired cases decode to wrong output with exit code 0, which is expected: paca does not check the decoded data.
- **paca's own corpus and its holdout claim.** -10 wins on paca's corpus, as -9 did, from the generated CSV and float-tensor files. The review recomputed paca's published holdout arena: 99.5% of the bytes -10 saves against xz -6 there come from those two generated files. On the other five files -10 is level with xz -6 and brotli -11.

### Blind set, per file (the one blind measurement; fast as of round 3)

Bytes, then compress / decompress speed in MB/s. One VM per file, all five codecs interleaved on it:

| File | hz max | hz fast | xz -9e | brotli -11 | paca -9 |
|---|---:|---:|---:|---:|---:|
| Wikipedia, enwik9 bytes 500M to 550M | **4,966,253** (2.67 / 204) | 5,227,092 (1.17 / 565) | 5,012,216 (2.01 / 176) | 5,087,458 (0.69 / 705) | 5,031,880 (5.51 / 643) |
| Linux 6.12 source tar, same range | 505,979 (2.45 / 704) | 669,655 (1.76 / 1075) | **497,548** (2.27 / 449) | 609,163 (0.87 / 1631) | 1,000,699 (10.70 / 1117) |
| MinGW-w64 gcc 16.2.0 package, first 50 MB | 10,479,402 (2.88 / 114) | 11,179,743 (1.32 / 365) | **9,972,360** (3.02 / 105) | 10,263,260 (0.67 / 394) | 13,300,808 (2.38 / 412), **round trip failed** |
| **Total** (150,000,000 B) | 15,951,634 (2.65 / 198) | 17,076,490 (1.38 / 552) | **15,482,124** (2.36 / 173) | 15,959,881 (0.73 / 657) | 19,333,387 |

**paca -9 corrupted the MinGW slice without an error.** It compressed and decompressed it with exit code 0 both times, but the output differs from the input in 100 bytes, the first at byte 349,380. A separate re-run reproduced this (`bench/final/paca-mingw.sh`). paca checks a CRC32C of the compressed stream; it also stores a CRC32C of the original data but never checks it (`codec/paca_codec.c:1180`, see `results/paca/NOTES.md`), so nothing reported the error. This is paca at commit 7253b5b, built with clang and a local patch so it builds on Linux (decision 26). paca's newest commit, 93e6b64 (pushed on 2026-12-05), built with only `-D_GNU_SOURCE` added, writes the same bytes and fails the same way (`results/x/x-paca-detail.txt`). The cause, found after the submission, is a reversed test in paca's x86 branch filter; see "paca v4, pushed after the submission".

### Silesia

All 12 files, each on one VM with the five codecs interleaved on it (mozilla, dickens and x-ray on hzb; webster, osdb, mr and reymont on hzb2; the other five on hzb3). Speeds are totals over the files, so they mix the three VMs in the same way for every codec:

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s |
|---|---:|---:|---:|---:|---:|
| hz max | 46,108,996 | -4.84% | -6.97% | 2.92 | 112.4 |
| hz fast (round 3) | 48,560,452 | +0.22% | -2.03% | 1.54 | 395.5 |
| xz -9e | 48,456,004 | +0.00% | -2.24% | 2.36 | 97.5 |
| brotli -11 | 49,564,563 | +2.29% | +0.00% | 0.66 | 359.2 |
| paca -9 | 48,882,035 | +0.88% | -1.38% | 3.48 | 490.5 |

### Canterbury, scored the way brotli's authors scored it

Brotli's 2015 comparison used the 11 Canterbury files and the geometric mean of the per-file compression ratios. Canterbury is not blind: the held-out set holds the same files concatenated.

| Codec | Geometric mean ratio | Total bytes |
|---|---:|---:|
| brotli -11 | **4.394** | 490,662 |
| hz max | 4.326 | **483,335** |
| xz -9e | 4.216 | 493,080 |
| hz fast | 4.124 | 500,526 |
| paca -9 | 3.830 | 503,308 |

max is the smallest in total, but brotli wins brotli's own score: it is the smallest on 8 of the 11 files (the four plain-text files and the HTML, C, Lisp and man-page files). max is the smallest on the spreadsheet and the fax image, xz on the SPARC binary.

### Held-out set, sizes only

The head-to-head on this folder, with paca and speeds, is in "More data sets, after round 4" above.

15 files the climbing agents could never read: enwik8, Canterbury as one file, the three files of the large Canterbury corpus, a CSV, a JSON file, six JavaScript and CSS files, an HTML page and an ARM64 binary. It is not blind (its file list was readable, and it was used once to diagnose a regression), so it backs no claim on its own. Sizes of the final code, which round-trips every file:

- **max**: 39,566,796 B, 0.97% smaller than xz -9e (39,952,992 B) and smaller on 14 of the 15 files. After round 2 it was 0.11% smaller, on 4 files.
- **fast**: 40,999,790 B, 0.54% smaller than brotli -11 (41,220,541 B), but only because enwik8, most of the set's bytes, is 2.2% smaller. It is bigger on the other 14 files.
