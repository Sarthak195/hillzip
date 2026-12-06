# hillzip

Three lossless compressors that AI agents wrote and then improved in a hill-climb that I steered round by round. It is my answer to Runable's "How I use AI" take-home, which began with this Slack message:

> but interestingly I think you can just hill climb a much better compression algorithm using neon now

Each track has one target and must beat it on all three counts: smaller output, faster compression and faster decompression.

| Track | Target | Design |
|---|---|---|
| **ultra** | `paca -10`, the strongest level of [paca](https://github.com/runablehq/paca), Runable's own compressor | max plus a BWT mode for text, chosen per block (added in round 5) |
| **max** | `xz -9e` | LZ77 with an optimal parse and an adaptive binary range coder |
| **fast** | `brotli -11` first; since round 4 also `paca -9`, paca's default level | Huffman literals and FSE sequences with an optimal parse, zstd-style |

<!-- R5-RESULTS -->

## Earlier results: rounds 1 to 4 and the paca v4 check

These are the measurements published with the first submission (rounds 1 to 3, then round 4) and the checks made after it. They ran on the earlier 4-core VMs with the code of that time; round 5 changed max and fast and added ultra, so for current numbers use the tables above.

The agents climbed on Silesia (12 files, 212 MB). The blind set is 150 MB that no agent or decision touched: 50 MB slices of Wikipedia (enwik9), the Linux 6.12 source tar and a MinGW-w64 gcc package. They were fixed and checksummed before any codec ran on them, and measured once after round 3, the last planned round. Each cell compares the track with its target on the same machine:

| | Silesia (climbed on, 212 MB) | Blind set (150 MB) |
|---|---|---|
| **max** vs xz -9e | **4.8% smaller**; compresses 23% faster; decompresses 15% faster | 3.0% bigger; compresses 12% faster; decompresses 15% faster |
| **fast** vs brotli -11 | **1.6% smaller**; compresses 3.9 times as fast; decompresses 1.6 times as fast | 8.0% bigger; compresses 3.3 times as fast; decompresses 28% faster |

fast's row is the code after round 4, which I asked for after the blind run to beat paca (below); its blind numbers are a second measurement. max did not change between the blind run and round 5.

**The climb overfit Silesia.** On Silesia both tracks beat their targets on all three counts. On the blind set both still compress and decompress faster than their targets, but neither is smaller. max beats xz on the Wikipedia slice (0.9% smaller) and loses on the Linux source (1.7% bigger) and the MinGW package (5.1% bigger). fast is bigger than brotli on all three files: round 3's fast, measured once, was 7.0% bigger in total and decompressed 16% slower; round 4's fast is 8.0% bigger and decompresses 28% faster. The first blind results are reported as measured, and no code changed because of them (decision 39 in [`prompts.md`](prompts.md)); round 4 aimed at paca's Silesia numbers.

### Against paca

After the first publish I asked for one more round aimed at paca -9, Runable's own compressor (round 4, decisions 45 to 47 in `prompts.md`). Then fast, paca -9 and brotli -11 ran together, file by file on one VM per file:

| | fast (after round 4) | paca -9 | brotli -11 |
|---|---|---|---|
| Silesia bytes | **48,760,783** | 48,882,035 | 49,564,563 |
| Silesia compress / decompress, MB/s | 2.60 / **583** | **3.53** / 495 | 0.67 / 365 |
| Blind set bytes | 17,242,646 | 19,333,387 (one file corrupted) | **15,959,881** |
| Blind set compress / decompress, MB/s | 2.47 / **863** | **4.46** / 622 | 0.74 / 672 |

**After round 4, fast beat paca on two of the three counts:** it is smaller (0.25% on Silesia, 10.8% on the blind set) and decompresses faster (18% and 39%), but paca compresses 1.4 to 1.8 times faster. Reaching paca's compression speed needed a cheaper encoder, which did not fit in the time left; round 5 did it (Results, above). max is smaller than paca on Silesia (5.7%) and the blind set (17.5%) but decompresses about 4 times slower; on paca's own corpus paca is smaller than both tracks (below). paca also corrupted the MinGW slice without an error, and its newest commit still does (below). paca v4, pushed after the deadline, adds a level -10 that is smaller than max on most data sets but decompresses up to 3 times slower. v4 still corrupts the MinGW slice, now at -6 and -8 too, and the cause is a reversed test in paca's x86 filter ("paca v4, pushed after the submission", below).

The record of how this was built is half the deliverable. [`prompts.md`](prompts.md) holds every prompt I typed (verbatim, typos included), every question the agent asked me with my answer, the round plans I approved, and a decision log that says who decided what.

### More data sets, after round 4

After round 4 I asked for more data sets and a re-test (decisions 48 to 52 in [`prompts.md`](prompts.md)). No code changed. Each VM ran every codec file by file as `hzext` under the scoring lock, with one compress run and three decompress runs per file (the tables above use three and five), so sizes are exact and speeds are rougher. The data:
- paca's own benchmark data: Silesia (in the tables above; here only paca's newest commit ran on it), enwik8, and the corpus its `corpora/build_corpus.py` builds. On Linux that is CSV, float tensors, source code, prose and JSON: its binaries domain needs macOS, and its HTML domain came out empty.
- The held-out folder, now head to head.
- Three new 50 MB slices, cut like the blind set at other offsets: Wikipedia at 900 MB, the Linux tar at 1,000 MB and the MinGW tar at 100 MB.

The scripts are in [`bench/x/`](bench/x/) and every row is in [`results/x/`](results/x/). "paca -9" is the 7253b5b build used everywhere above; paca's newest commit writes the same bytes on every file both builds finished. Bytes per data set, smallest in bold:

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

paca's authors pushed v4 (commit d49c133, "PACA v4: 100% 4-Arena Pareto Sweep") at 19:35 IST on 2026-12-05, after the deadline and after the checks above. It adds levels -1 to -10 and four new engines; -9 is still the default and runs the same encoder as before. At 22:46 I asked for it to be checked (section 3 of [`prompts.md`](prompts.md), decisions 53 to 61). The agent did four things:
- a read-only code review by a workflow of readers, skeptics and judges (`prompts/workflows/paca-v4-review.js`, `results/v4/review.json`);
- a build on the same VMs, as `hzext`, with `make all CC=clang` and no other change. paca's default `make` (gcc 13) fails on Linux because its new Turbo assembly uses Apple-only syntax (`tbl.16b`). This build runs paca's ARM64 JIT;
- every codec on seven data sets, file by file as in the section above;
- a malformed-input fuzz of all the new decoders.

Scripts are in [`bench/v4/`](bench/v4/), and every row is in [`results/v4/`](results/v4/) (`summary.md` has the per-file tables). There is one compress run and three decompress runs per file, so speeds are rougher than in the main tables. Bytes, smallest in bold:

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

## How I used AI

I worked with one main agent, Claude Opus in Claude Code. It ran sub-agents for planning, coding, merging and review, mostly Sonnet, with Opus for the hardest jobs. My part was to set the goals and the limits, choose what ran, and question the results:

- **The goal.** I would not fix a size target (*"i cant stick to a target"*) and asked for *"best of both world- good speed and low time and greater compression"*. That became two tracks (a third, ultra, came in round 5), each gated on its competitor's own measured speeds, so no candidate can win on size by being slower (decisions 7 and 9 in `prompts.md`).
- **Every round's plan.** Planner sub-agents proposed jobs from the per-file gaps against the competitor; I picked which ran (decisions 10, 13, 18 and 23). When an integrator added an idea nobody approved, I decided whether to keep it (decision 17).
- **Questions that changed the work.** *"have we tested against the dataset used by brotli themselves"* led to a research workflow on brotli's own benchmark data, then to Canterbury measured file by file. *"test it against ours https://github.com/runablehq/paca"* led to a code review, head-to-heads and a sanitizer fuzz of Runable's own compressor, and *"I wanted to beat paca, can we do that"* led to round 4, which made fast smaller than paca and faster to decompress. After the deadline, *"paca seems to have an update, check that"* led to the v4 review, benchmarks and fuzz, and to the one-line cause of paca's MinGW corruption.
- **The final test.** When I asked to wrap up (*"try to start wrap up"*), I chose one more full round and then a fresh blind test set over reusing the held-out data. That set is what showed the overfit above.
- **Round 5, after the submission.** *"try working on making hz better than paca, run up all 3 vms ... to find average, max, and min values too"* led to round 5. From the agent's options I chose a new third track, ultra, aimed at paca -10, rather than spending max's speed lead, so max stays the xz-beater. I also picked all eight jobs (four ultra ideas, including BWT and a word transform, and four fast speed jobs aimed at paca -9), and set *"make the 3 vms 2 core, dont make more vms"*. *"have we tried on paca's test set?"* led to checking our copy of paca's benchmark corpus against its published checksums and rebuilding the domains that differed.
- **Limits.** The machines (a Google Cloud ARM VM, later *"only use 3 4 core vms, honor the 12 core limit"*, and in round 5 three 2-core VMs) and the deadline (*"Submission is 8 pm today"*).

The agent's part: it designed the harness (a trusted scorer the candidates cannot change, test data they cannot read), wrote the planner menus and the briefs, set the acceptance rule, and checked every round (scope, sanitizer fuzz, x86-64 portability, held-out data, review panels in which skeptic agents try to refute each finding). When it caught its own mistakes, such as a fuzz run that silently skipped a step, a lock that failed across users, or timings mixed from different runs, it logged them in `prompts.md` with the fix.

## How it was built

```mermaid
flowchart LR
  G["Per-file gaps<br/>against the competitor"] --> P["Planner agents<br/>propose jobs"]
  P --> Q{"I choose<br/>the jobs"}
  Q --> J["One agent per job:<br/>own branch, trusted scorer"]
  J --> I["Integrator re-scores every claim<br/>and merges only what passes"]
  I --> C["Main agent checks: scope, fuzz,<br/>x86-64, held-out, review panel"]
  C --> G
```

The agent wrote a plain seed (LZ77 plus a binary range coder), then the climb ran in five rounds of 4 to 10 parallel jobs. Silesia bytes, then compress / decompress in MB/s, from the trusted scorer after each round:

| | ultra | max | fast |
|---|---|---|---|
| Seed | | 55,508,642 (3.36 / 101.4) | |
| Round 1 | | 48,280,261 (2.44 / 115.2) | 59,567,107 (3.66 / 561.7), a new seed |
| Round 2 | | 46,612,419 (3.49 / 112.8) | 51,508,211 (2.00 / 429.8) |
| Round 3 | | 46,108,996 (2.77 / 109.3) | 48,560,452 (1.46 / 402.3) |
| Round 4 | | (no max jobs) | 48,760,783 (2.43 / 590.4), aimed at paca -9 |
| Round 5 (2-core VMs) | started as a copy of max: 46,108,996 (2.86 / 110.6) | 46,108,996 (2.86 / 110.6) before the round | 48,760,783 (2.47 / 575.2) before the round |
| Round 5 result | **43,300,873 (3.15 / 81.5)** | **45,058,932 (3.15 / 103.8)** | **48,761,595 (3.50 / 712.7)** |
| Target, 4-core VMs (rounds 1 to 4) | | xz -9e: 48,456,004 (2.21 / 97.1) | brotli -11: 49,564,563 (0.65 / 365.1) |
| Target, 2-core VMs (round 5) | paca -10: 43,872,026 (2.52 / 68.1) | xz -9e: 48,456,004 (2.25 / 96.2) | paca -9: 48,882,035 (3.39 / 500.1) |

Round 5 moved to three 2-core VMs, so its speeds are not comparable with the rows above it: every round 5 number, the targets included, was measured again there and is the average over the three VMs.

What each round kept (job names as in `prompts.md`):

- **Round 1.** max: optimal parsing (M1), literals coded against the byte at the last match distance (M2), a faster decoder (M3). fast: a new zstd-style seed (F0).
- **Round 2.** max: faster compression (M4), smarter probability adaptation (M5), filters for x86 code and 16-bit samples (M6), a CRC32C (X1). fast: optimal parsing (F1), tANS for lengths and offsets (F3), a CRC32C (X1).
- **Round 3.** max: per-file literal contexts (M9), per-file model tuning (M8), a deeper match search (M7), stored chunks for incompressible data (X3), the review's fixes (X2). fast: a faster decoder (DEC), max's filters (FL), context-selected literal tables (F2R, lite variant), a parser priced with the real codes (PR), stored blocks (X3), the review's fixes (X2).
- **Round 4**, after the first publish, aimed at paca -9. fast: a faster decoder with the same output (P2) and a faster encoder for 0.4% more bytes (P1).
- **Round 5**, after the submission, aimed at paca -10 (new track ultra) and paca -9 (fast). ultra: a BWT mode for text (U1), filters for records, numeric arrays and delimited text (U3), a word transform for text that no BWT block covers (U2). max: U3 and U2 ported from ultra; BWT decoded too slowly for max's gate. fast: encoder stage cuts with 8 interleaved tree walks (F2), 2D predictors for 16-bit images (F3), decoder speed-ups (F4). Not kept: an order-2/3 literal model for ultra (U4: on top of BWT it saved 47 KB and pushed compression below the gate) and a second lockstep match finder for fast (F1, the same idea as F2 but slower in the merge).

Jobs that did not pay are kept too: `climb/*.jsonl` has every candidate with its claimed and verified numbers, including round 3's bold bet M10, which found no speed in splitting the stream and stopped by its own rule.

## What keeps the numbers honest

- **The scorer is not the candidate's.** `bench/score` ships only a track's `src/` and `Makefile` to a bench VM. A root-owned scorer there builds it, round-trips all 12 Silesia files byte for byte through the command line, and times them in CPU time, so a candidate cannot change how it is measured. A candidate counts only if it also clears the speed gates: the competitor's own speeds plus 3%.
- **The test data is not the agents'.** The held-out and blind sets are readable only by root on the VMs, and agents were told never to look. Decision 36 in `prompts.md` records what agents could still learn about the held-out set, which is why the final claim rests on the blind set.
- **Claims are re-measured.** Integrators re-score every job's claim on one fixed VM before merging, and the main agent re-scores `main` after every round. In round 5 every score ran on all three VMs at once and counted as their average (`bench/score-all`), because one VM measured 8 to 13% faster than the other two for every codec.
- **Agents never edit the record.** Sub-agents may not touch `bench/`, `results/`, `prompts.md` or `prompts/`; `bench/check-round.sh` checks this after every round, together with the list of everything each integrator added.

## Inside the compressors

### ultra

ultra began round 5 as a copy of max, so it shares max's filters, LZ path and range coder (below). What it adds:

- **Container.** Magic "HU", version 5, u64 size, CRC32C, filter description, word-transform description, then a mode byte: one LZ stream, or blocks of up to 64 MiB, each LZ or BWT.
- **Block choice.** Each block is tried on a 1 MiB sample both ways. BWT is kept only if it saves more than 1.5 MB per second of extra decode time, from a decode-time model measured on the bench core. On Silesia that picks dickens, webster, reymont and osdb.
- **BWT.** Suffix array by SA-IS, which stays linear on long runs and periodic data. The BWT output is coded directly with the binary range coder: a run flag, otherwise the symbol through a binary tree, each under two contexts whose probabilities are averaged. The decoder stores each symbol straight into its bucket (the symbol counts are in the stream) and walks the inverse transform in 32 independent chains, so their cache misses overlap.
- **Word transform.** Only for text with no BWT block, because this BWT coder does better on raw text. Frequent words (runs of letters; lower, Capitalized and UPPER share one entry) become 1- to 3-byte codes made from byte values the input never uses, so no escape is needed. The dictionary sits at the head of the transformed text, where LZ compresses it too.
- **Where the decode time goes.** BWT blocks decode at about 50 to 65 MB/s, so ultra decodes slower than max and xz. Its gate is paca -10's speed, not xz's.

### max

- **Container.** Magic "HZ", version 5, u64 size, CRC32C, filter description, word-transform description, range-coded body.
- **Filters.** Per 256 KiB block, kept only if a trial compression wins: x86 BCJ, byte planes plus delta (strides 1 to 8), 16-bit sample prediction (mono, stereo, image edge predictor). Round 5 added fixed-length records (column delta against the previous record, columns no model compresses moved to the end of each record), 32- and 64-bit numeric deltas (integers, or floats mapped to ordered integers) split into byte planes, and delimited text split into one stream per column.
- **Word transform.** Round 5 added ultra's word transform for text (above).
- **Match finder and parser.** Binary tree over 3- and 4-byte hashes, depth 512, nice length 273, 64 MiB window. Optimal parse, 4096-node windows.
- **Symbols.** Flags coded under the last three symbol kinds. Four rep distances, a one-byte short rep, and literals after a match coded against the byte at rep0.
- **Literal contexts.** Default: top 5 bits of the previous byte plus 2 position bits. The encoder tries 12 context settings on a sample, switching for a 0.5% gain.
- **Entropy coder.** Binary range coder, 16-bit contexts (14-bit probability, 2-bit use count), shifts 2, 3, 4, 5 by use count. Per file, each of four model groups picks one of eight ladders.
- **Stored mode.** A 64 KiB chunk is stored raw if coding expands it by 1.25% or more.

### fast

- **Container.** Magic "HF", version 3, u64 size, CRC32C, filter description (max's round 4 filters, plus a family of 2D predictors for 16-bit images), then blocks of up to 128 KiB.
- **Match finder.** Binary tree over 3- and 4-byte hashes, depth 32, nice length 128, 64 MiB window, three rep offsets. Eight positions' tree walks run interleaved, so their cache misses overlap (same output as one at a time).
- **Parser.** Per block, a price-based DP with a small penalty per sequence and per literal, so it prefers fewer, longer sequences that decode faster. A second pass, priced with the first pass's real code costs, runs only when those costs differ from the DP's estimate by more than 3%. The smaller result wins.
- **Sequences.** FSE (tANS) with four interleaved states (literal length, match length, offset, low 3 bits of far offsets) in one backward bitstream. Tables are context-selected, log 5 to 8 (at most 7 for lengths) so they stay in L1, and reusable across blocks.
- **Literals.** One Huffman table (codes up to 11 bits, 4 streams), or up to 4 context tables (up to 9 bits) picked by the previous byte, if 1.5% smaller. The full search for a context plan runs every 8th block; the others refit the last plan.
- **Decode loop.** 128 sequences at a time, with prefetched match sources, 16-byte wild copies (32 bytes per step for long far matches) and the literal bit reader kept in registers. Table entries carry the next table's context bits, so picking a table needs no compares, and the 16-bit image filter decodes four rows at once. On Linux, big input and output buffers use huge pages, which removes most first-touch page faults.
- **Stored mode.** A block is stored raw if coding saves under 32 bytes.

ultra is smallest on text because a BWT block sorts every byte by what follows it, so a simple adaptive model sees long runs of the same symbol; the price is a decoder that walks the whole block through cache misses. max is smaller than fast because it codes every bit with an adaptive context under an optimal parse, but its decoder runs a serial multiply, compare and update per bit. fast sends per-block Huffman and FSE tables, so one lookup yields a symbol, interleaved streams overlap work, and nothing adapts while decoding.

## Build and run

```sh
cd ultra && make      # or: cd max && make, cd fast && make
./build/hz c < input > input.hz
./build/hz d < input.hz > input.out
```

Plain C (gnu11), libc and libm only, built with gcc or clang. On aarch64 it uses NEON and the CRC32 instructions. Elsewhere it uses portable C paths, and an x86-64 build writes byte-identical streams. The Makefiles build with `-march=native`, so build on the machine that runs it.

## Reproduce the measurements

The bench VMs were Google Cloud `c4a-standard-4` (Axion, Neoverse-V2, rounds 1 to 4), then `c4a-standard-2` (round 5), with Ubuntu 24.04 and gcc 13. On such a VM:

1. `bench/build-baselines-vm.sh` builds the competitors from source (xz 5.8.5, brotli 1.2.1, zstd) into `/opt/base/bin`.
2. `bench/corpora-vm.sh` fetches Silesia and the held-out set; `bench/fresh-vm.sh` builds the blind set. Both write SHA-256 manifests.
3. `bench/install-vm.sh`, run from the checkout, installs the trusted scorer in `/opt/hzbench`.

Then `bench/score max .` (or `fast`, `ultra`) from the checkout scores a tree on one VM, and `bench/score-all ultra .` scores it on all three and averages. Round 5's final tables come from `bench/r5/`: `stats-run.sh` starts the same run on every VM (every file alone, 3 passes, 3 decompress runs each), `stats-fetch.sh` collects it, and `final-table.py` makes the tables; `post-run.sh` runs the fuzz and portability checks. `bench/final/` holds the scripts of the first submission's final run and `final-summary.py`, which made the tables of that run.

## Repository

- `ultra/`, `max/`, `fast/`: the three compressors.
- `bench/`: the harness. `score` is the client agents call; `score-vm.sh` and `cputime.c` are the trusted scorer; `tracks.env` holds the gates; `baselines-vm.sh` and `compare-multi-vm.sh` measure competitors and run serial head-to-heads; `fuzz-vm.sh` and `port-vm.sh` fuzz the decoders and check x86-64; `corpora-vm.sh` and `fresh-vm.sh` build the data sets; `check-round.sh` is the scope check; `score-all` scores on every VM; `final/` is the first submission's final run and `r5/` is round 5's.
- `climb/`: one JSON line per candidate per round, with claimed and verified size and speeds and whether it was kept.
- `prompts.md`, `prompts/`: my prompts, the agent's questions and my answers, the decision log, the agent-written briefs and the workflow scripts that generated them.
- `results/`: raw measurements per round, the paca study, the research on brotli's own benchmark data, the first submission's final run, and round 5's final tables (`results/r5/`).

## Limits

- **Tuned on Silesia.** Every round, round 5 included, climbed on Silesia alone. The other data sets show how much carries over; see Results.
- **Rounds 4 and 5 came after the blind run.** They were planned after the blind results were in, so the blind-set numbers of the current code are a later measurement, not a blind one.
- **paca's Train and Holdout arenas are rebuilt.** paca's corpus builder collects most files from its author's Mac. Of the 7 files per split, only the generated CSV and tensor files are byte-identical to paca's published checksums. Prose, source code and JSON come from the same builder run on Linux, and the HTML and Mac binary files follow its recipe on Homebrew's public macOS packages. Silesia and enwik8 are paca's exact files.
- **One check traded for speed.** Round 4's decoder speed-up removed a check added in round 3: a malformed fast stream that selects an unused table now decodes to garbage within bounds, which the checksum then rejects.
- **Some earlier measurements were run once.** In the earlier results, each speed on the extra data sets and in the paca v4 check comes from one compress run. Round 5's tables use 9 compress and 27 decompress samples per codec and data set.
- **Speeds come from cloud VMs.** In round 5 one of the three 2-core VMs measured 8 to 13% faster than the others for every codec, which is why the tables average all three and give the range. Earlier, two 4-core VMs differed by up to about 6% and one drifted 5 to 7% between runs. Compare numbers within one table only.
- **Whole-file compressors.** They read the whole input into memory: no streaming, inputs under 4 GiB, one thread.
- **No stable format.** The stream formats changed every round.
- **Robustness is tested, not proven.** The decoders are bounds-checked and survived thousands of corrupted streams under AddressSanitizer and UndefinedBehaviorSanitizer (in round 5: 5,280 per track, plus a review of every new decoder path by agents told to find a forged input that breaks it), but no long-running coverage-guided fuzzer was run.

*This README was written by the main agent from the measurements in `results/`. The decisions it describes are mine: rounds 1 to 4 and the paca checks are logged in `prompts.md`, and round 5's approved plan is `prompts/workflows/round-05.args.json`.*
