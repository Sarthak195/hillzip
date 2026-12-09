# hillzip

hillzip is four lossless compressors that AI agents wrote and then improved in a hill-climb I steered round by round. Each is aimed at an established codec, and turbo at two, one per compression level; each such pairing is called a *track* (five in all). A compressor has to beat its target on all three counts at once: smaller output, faster compression and faster decompression.

| Track | Target | Design |
|---|---|---|
| **ultra** | `paca -10`, the strongest level of [paca](https://github.com/runablehq/paca), Runable's own compressor | max plus a BWT mode for text chosen per block, and coders for typed records and executables |
| **max** | `xz -9e` | LZ77 with an optimal parse and an adaptive binary range coder |
| **fast** | `paca -9`, paca's default level, and `brotli -11` | Huffman literals and FSE sequences with an optimal parse, zstd-style |
| **turbo** | `zstd -3` | Huffman literals and FSE sequences, simplified from fast's, behind a one-pass greedy parser, built for speed |
| **turbo -1** | `zstd -1` | turbo's level 1 (`hz c -1`): the same format and decoder behind a quicker, simpler one-pass encoder |

hillzip is my answer to Runable's "How I use AI" take-home, which began with this Slack message:

> but interestingly I think you can just hill climb a much better compression algorithm using neon now

The record of how it was built is half the deliverable. [`prompts.md`](prompts.md) holds a selection of my prompts from rounds 1 to 10 (verbatim, typos included; status checks and housekeeping left out), the questions the agent asked me with my answers, the round plans I approved, and a decision log for rounds 1 to 4 and the paca checks that says who decided what. Every round's full plan is a file in `prompts/workflows/`, and the plans written after round 6a also record the request of mine they serve and what I approved.

> **Please note:** hillzip is an experiment, not a library. Each compressor reads its whole input into memory (no streaming, inputs under 4 GiB, one thread), and the stream format changed every round. Rounds 1 to 5 climbed on one corpus, Silesia, and rounds 6 to 10 on Silesia plus a 101 MB sample of a new training set. Off Silesia, fast's lead shrinks or flips and ultra does not win everywhere (see [Off Silesia](#off-silesia)): it is bigger than paca -10 on one of the seven other data sets and compresses slower on four. On the frozen test set (13 domains, [below](#the-frozen-test-set)) ultra and max are smaller than their targets in every domain but beat them on all three counts in only 2 of 13, and fast beats paca -9 on all three in 3 of 12; only turbo and turbo -1 do so in most domains (11 and 12 of 13).

Contents: [Scoreboard](#scoreboard-silesia), [Quick start](#quick-start), [How I used AI](#how-i-used-ai), [How it was built](#how-it-was-built), [Results in detail](#results-in-detail), [Inside the compressors](#inside-the-compressors), [What keeps the numbers honest](#what-keeps-the-numbers-honest), [paca's bugs](#paca-bugs-found-and-fixes-offered), [Reproduce](#reproduce-the-measurements), [Repository structure](#repository-structure), [Earlier results](#earlier-results), [Limits](#limits).

## Scoreboard (Silesia)

Silesia is the standard mixed corpus (12 files, 212 MB: text, XML, source code, executables, databases and images) and the one every round climbed on. These numbers are from the final run after round 10 (9 December 2026, code at `main` 8bad0a5, tags final10 and arena10), on three Google Cloud ARM VMs (`c4a-standard-2`, Neoverse-V2, 2 cores each), timed in CPU time. Every codec ran in that one run, every file alone, 3 passes per VM and 3 decompress runs per pass, so each speed averages 9 compress and 27 decompress samples. Bits per byte (bpb) is 8 x compressed bytes / input bytes, the unit paca's README uses. Speeds are MB of input per CPU second on one core.

| Track | Target | Size, bpb | Compress, MB/s | Decompress, MB/s |
|---|---|---:|---:|---:|
| **ultra** | paca -10 | **1.591** vs 1.656 (3.9% smaller) | **3.54** vs 2.47 (1.43x) | **97.6** vs 67.2 (1.45x) |
| **max** | xz -9e | **1.678** vs 1.829 (8.2% smaller) | **3.15** vs 2.15 (1.47x) | **116.7** vs 94.7 (1.23x) |
| **fast** | paca -9 | **1.841** vs 1.845 (0.25% smaller) | **3.42** vs 3.26 (1.05x) | **782.3** vs 483.2 (1.62x) |
| **fast** | brotli -11 | **1.841** vs 1.871 (1.6% smaller) | **3.42** vs 0.64 (5.37x) | **782.3** vs 340.2 (2.30x) |
| **turbo** | zstd -3 | **2.487** vs 2.509 (0.9% smaller) | **315.9** vs 239.3 (1.32x) | **1052.5** vs 717.0 (1.47x) |
| **turbo -1** | zstd -1 | **2.628** vs 2.765 (4.9% smaller) | **484.0** vs 446.2 (1.08x) | **1093.7** vs 810.9 (1.35x) |

On Silesia every track beats its target on all three counts, and ultra is the smallest of the twelve codecs measured: 42,141,936 bytes against paca -10's 43,872,026 (1.656 bpb, the Silesia figure paca's README reports for -10). turbo -1 is the fastest of the twelve both ways (483.98 MB/s to compress, 1093.7 to decompress), ahead of zstd -1 and turbo; turbo decompresses second fastest (1052.5 MB/s) and compresses third (315.92, behind turbo -1 and zstd -1). Two of these leads are small next to the sample ranges in [Silesia, all codecs](#silesia-all-codecs): fast's 1.05x compression lead over paca -9 and turbo -1's 4% decompression lead over turbo (the ranges include VM-to-VM differences that hit both codecs alike, so read them as near ties). The sizes are exact.

All codecs in this table were timed in one run, so their speeds compare directly. Speeds from different runs can differ by a few percent, and the trusted scorer's numbers in [How it was built](#how-it-was-built) come from a different method (it times each file's fastest run on each VM and averages the three VMs): for round 10's ultra the scorer gave 3.53 MB/s to compress and 98.0 to decompress, against the final run's averages of 3.54 and 97.6, and for turbo's decompression the two differ by 4% (1096.9 against 1052.5), so expect differences of up to about 4% between the two methods (under 0.5% for ultra and max, but fast's compression reads 3.56 in the scorer's round 7 row against 3.42 here, and turbo's and turbo -1's decompression about 4% lower here).

### Off Silesia

Seven more data sets, 482 MB that no round climbed on ([the data sets](#the-data-sets)), show how much carries over. The table counts, out of those seven, the data sets on which each track beats its target. Sizes and speeds all come from the final run.

| Track vs target | Smaller | Compresses faster | Decompresses faster |
|---|---|---|---|
| ultra vs paca -10 | 6 of 7 | 3 of 7 | 6 of 7 |
| max vs xz -9e | 7 of 7 | 4 of 7 | 7 of 7 |
| fast vs paca -9 | 0 of 5 (paca -9 failed on the other 2) | 2 of 5 | 5 of 5 |
| fast vs brotli -11 | 1 of 7 (enwik8) | 7 of 7 | 7 of 7 |
| turbo vs zstd -3 | 7 of 7 | 7 of 7 | 7 of 7 |
| turbo -1 vs zstd -1 | 7 of 7 | 7 of 7 | 7 of 7 |

- **ultra beats paca -10 on six of the seven, and loses only on generated files.** It is smaller on enwik8, paca's other real-data arena (by 1.3%), on paca's Train arena (1.2%), the held-out folder (11.1%), the blind set (5.4%), the new slices (7.8%) and the MinGW slice (5.7%). It is 0.55% bigger on paca's Holdout arena.
  - On the two arenas what is left of the gap is two generated files, a CSV table and a tensor dump (`results/r10/final10-detail.md`). On Train ultra is smaller on six of the seven files and 6.5% bigger on the tensor dump (1,425,769 bytes against 1,338,722); its typed CSV coder (wave 6b) makes Train's table 19.5% smaller than paca -10's (256,729 against 319,049). On Holdout it is 9.3% bigger on the CSV table (217,898 against 199,436) and 6.4% bigger on the tensor dump (1,454,997 against 1,367,747), and smaller on the other five files.
  - Rounds 6a and 6b made the difference on the blind set (the figures after are the final run's), where round 5's ultra was 6.7% bigger than paca -10: the Wikipedia slice went from 14% bigger than paca's to 4.2% smaller, and the MinGW package from 10% bigger to 1.0% smaller. ultra's Linux source is less than half paca's size (505,984 bytes against 1,048,015).
  - ultra compresses faster than paca -10 on three of the seven (the held-out folder 1.02x, the blind set 1.07x, the MinGW slice 2.20x) and slower on the other four (enwik8 0.66x, Train 0.77x, Holdout 0.74x, the new slices 0.39x). paca -10 compresses enwik8 at 9.82 MB/s and the new slices at 11.02, against ultra's 6.52 and 4.30. ultra decompresses faster on six of the seven (1.01 to 2.00 times as fast), and slower only on the Train arena (0.81x).
- **max holds up best.** It is smaller than xz -9e on all seven, by 4.0 to 14.9%, and decompresses faster on all seven (1.02 to 1.42 times as fast); it compresses faster on four. Round 6a's executable filters turned the blind set from 2.9% bigger to 4.0% smaller.
- **fast's lead is the one that depends on Silesia.** It is smaller than paca -9 only on Silesia (by 0.25%), and smaller than brotli -11 only on Silesia and enwik8 (1.62% on both). It decompresses faster than paca -9 on all five data sets where paca -9 finished, but compresses faster on only two. Against brotli -11 it compresses 4.25 to 5.93 times as fast and decompresses 1.68 to 2.25 times as fast on each of the seven.
- **turbo's lead holds on all seven, at both levels.** turbo is smaller than zstd -3 on all seven (by 0.08 to 24.8%), compresses 1.29 to 1.54 times and decompresses 1.32 to 1.83 times as fast. turbo -1 is smaller than zstd -1 on all seven (by 1.5 to 22.4%), compresses 1.06 to 1.22 times and decompresses 1.23 to 1.69 times as fast.
- **paca -8 and -9 lose data.** Both decoded the blind MinGW slice to wrong output with exit code 0, both stalled on the MinGW slice at 100 MB (killed at the harness's 300 s limit), and both decoded part of the exe domain of the frozen test set to wrong output. paca -10 round-tripped every file, and so did every hillzip track in every run. The cause is a reversed test in paca's x86 filter ([below](#paca-bugs-found-and-fixes-offered)).

## Quick start

```sh
git clone https://github.com/Sarthak195/hillzip
cd hillzip/ultra && make            # or max/, fast/, turbo/
./build/hz c < input > input.hz     # compress: stdin to stdout (turbo also takes -1, its quicker level)
./build/hz d < input.hz > input.out # decompress, then check the CRC32C
cmp input input.out                 # prints nothing if the round trip is exact
```

Which one: on Silesia, ultra writes the smallest output (1.591 bpb) but decodes slowest (97.6 MB/s), max is in between (1.678 bpb, 116.7 MB/s), and fast decodes at 782.3 MB/s for 1.841 bpb; those three compress Silesia at 3.15 to 3.54 MB/s. turbo is for speed: it compresses at 315.9 MB/s and decompresses at 1052.5 MB/s, for 2.487 bpb, and `hz c -1` is faster still (484.0 and 1093.7 MB/s) for 2.628 bpb.


> **Platform support:** plain C (gnu11) for a little-endian POSIX system, libc and libm only, built with gcc (gcc 13 on the bench VMs). On aarch64, ultra, max and fast use NEON and a little inline assembly, and all four use the CRC32 instructions. Elsewhere they use portable C paths: an x86-64 build (cross-compiled with gcc -O2 and run under qemu on the ARM VMs) wrote byte-identical streams on every file tested (100 of 100 file and codec pairs after round 10, each stream also decoded by the other architecture's build, `results/r10/post/port.txt`). ultra and max build with `-ffp-contract=off`, because gcc fuses multiply-adds on aarch64 only and that made ultra's encoder differ by 2 bytes on one DNA file between the two architectures (found in round 9). The Makefiles build with `-march=native`, so build on the machine that runs it.

Every stream stores the input's size and a CRC32C of the original data; `hz d` checks it and exits with code 1 on a mismatch.

## How I used AI

I worked with one main agent, Claude Opus in Claude Code. It ran sub-agents for planning, coding, merging and review, mostly Sonnet, with Opus for the hardest jobs. My part was to set the goals and the limits, choose what ran, and question the results:

- **The goal.** I would not fix a size target (*"i cant stick to a target"*) and asked for *"best of both world- good speed and low time and greater compression"*. That became two tracks (a third, ultra, came in round 5, a fourth, turbo, in round 7, and turbo's level 1 as a fifth, aimed at zstd -1, in round 8), each gated on its competitor's own measured speeds, so no candidate can win on size by being slower (decisions 7 and 9 in `prompts.md`).
- **Every round's plan.** Planner sub-agents proposed jobs from the per-file gaps against the competitor; I picked which ran (decisions 10, 13, 18 and 23). When an integrator added an idea nobody approved, I decided whether to keep it (decision 17).
- **Questions that changed the work.** *"have we tested against the dataset used by brotli themselves"* led to a research workflow on brotli's own benchmark data, then to Canterbury measured file by file. *"test it against ours https://github.com/runablehq/paca"* led to a code review, head-to-heads and a sanitizer fuzz of Runable's own compressor, and *"I wanted to beat paca, can we do that"* led to round 4, which made fast smaller than paca and faster to decompress. After the deadline, *"paca seems to have an update, check that"* led to the v4 review, benchmarks and fuzz, and to the one-line cause of paca's MinGW corruption.
- **The final test.** When I asked to wrap up (*"try to start wrap up"*), I chose one more full round and then a fresh blind test set over reusing the held-out data. That set is what showed that the climb overfit Silesia (see [Earlier results](#earlier-results)).
- **Round 5, after the submission.** *"try working on making hz better than paca, run up all 3 vms ... to find average, max, and min values too"* led to round 5. From the agent's options I chose a new third track, ultra, aimed at paca -10, rather than spending max's speed lead, so max stays the xz-beater. I also picked all eight jobs (four ultra ideas, including BWT and a word transform, and four fast jobs aimed at paca -9, three for speed and one for size), and set *"make the 3 vms 2 core, dont make more vms"*. *"have we tried on paca's test set?"* led to checking our copy of paca's benchmark corpus against its published checksums and rebuilding the domains that differed.
- **Round 6, a bigger data set.** *"can we make something better than ultra?, maybe have a larger dataset to make our model for?"* led to a 614 MB training set in 11 domains (text, source tarballs, structured data, CSV tables, records, small files, float and quantized model weights, images, genomes and executables) and a frozen test set that no agent can read, kept for one final score. Every score now also measures a 101 MB sample of the training set, domain by domain. From the agent's options I chose eight ultra jobs, the full training set, no new size-only track (so every track still has to win on all three counts), and a per-domain speed rule.
- **Round 7, a fourth codec.** After round 6a I wrote *"I thought that a new 4th codec would be built"* and *"my main focus is having high compress and decompress speeds"*. I asked for measurements first: a speed map of 36 codec levels on Silesia (lz4, zstd, gzip, brotli, xz, paca and hz). From it I picked zstd -3 as the new track's target, approved all three jobs (a fork of fast, a fresh design, and fast's decoder alone) and the rule: beat zstd -3 on Silesia, and on every domain of the sample stay within 1% of its size and above 95% of its speed.
- **Checking the claims.** A side note after round 6a showed that ultra's Silesia gain came mostly from one file and that two of its jobs never ran: their agents saw only my latest message, a status question, and would not start without an approval. Every brief now opens with the request and approval it serves. Of three regressions from round 6a that the agent traced to their jobs, I had the two fixes that cost no speed merged and left the third (one source tarball, 10.8% bigger) as a known limit, because its fix cost 17% of ultra's compression speed; wave 6b later fixed it with a cheaper detector.
- **Rounds 8 to 10, speed over small size gains.** I had said *"if u cant do much with compression ratio, focus on speed then"*, and round 8 turned that into a priced rule for turbo: a size cost is allowed only when the speed it buys is worth at least 8 times as much in percent (one parser change cost 0.04% in size for 4.6% faster compression). In round 9 the agents' best idea for ultra, a stronger BWT coder, shrank Silesia by 0.32% but slowed decoding by about 10% (82.9 to 74.5 MB/s). I had it reverted (*"compression ratio doesnt seem to be that important of an incentive at that cost"*) and kept only the other ultra idea of that round, per-chunk value dictionaries for MRI volumes, as a feature for data the climb has not seen. For round 10 I chose pure decode-speed jobs for ultra and max (the output must stay byte for byte the same) and a rate for every track: a change's speed loss in percent may be at most 4 times its size gain in percent. The one round 10 job that traded format for size, turbo's byte lanes, met its size goal and missed two speed floors, and was not merged.
- **paca's bugs.** *"can we raise some PRs to fix these issues?"* led to a fix for each of the five code bugs we had reported to paca, each in its own pull request; I chose to open all five ([below](#paca-bugs-found-and-fixes-offered)).
- **Limits.** The machines (a Google Cloud ARM VM, later *"only use 3 4 core vms, honor the 12 core limit"*, and in round 5 three 2-core VMs) and a deadline I set myself (*"Submission is 8 pm today"*; Runable gave none).

The agent's part: it designed the harness (a trusted scorer the candidates cannot change, test data they cannot read), wrote the planner menus and the briefs, set the acceptance rule, and checked every round (scope, sanitizer fuzz, x86-64 portability, held-out data, review panels in which skeptic agents try to refute each finding). When it caught its own mistakes, such as a fuzz run that silently skipped a step, a lock that failed across users, or timings mixed from different runs, it logged them in `prompts.md` with the fix. The x86-64 check also caught a real portability bug in round 9 (see [How it was built](#how-it-was-built)).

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

The agent wrote a plain seed (LZ77 plus a binary range coder), then the climb ran in ten rounds of 1 to 10 parallel jobs (round 6 in two waves, 6a and 6b, and round 9 in 9a and 9b). Silesia bytes, then compress / decompress in MB/s, from the trusted scorer after each round:

| | ultra | max | fast | turbo | turbo -1 |
|---|---|---|---|---|---|
| Seed | | 55,508,642 (3.36 / 101.4) | | | |
| Round 1 | | 48,280,261 (2.44 / 115.2) | 59,567,107 (3.66 / 561.7), a new seed | | |
| Round 2 | | 46,612,419 (3.49 / 112.8) | 51,508,211 (2.00 / 429.8) | | |
| Round 3 | | 46,108,996 (2.77 / 109.3) | 48,560,452 (1.46 / 402.3) | | |
| Round 4 | | (no max jobs) | 48,760,783 (2.43 / 590.4), aimed at paca -9 | | |
| Round 5 (2-core VMs) | started as a copy of max: 46,108,996 (2.86 / 110.6) | 46,108,996 (2.86 / 110.6) before the round | 48,760,783 (2.47 / 575.2) before the round | | |
| Round 5 result | 43,300,873 (3.15 / 81.5) | 45,058,932 (3.15 / 103.8) | 48,761,595 (3.50 / 712.7) | | |
| Round 6a (Silesia plus the 11-domain sample), with its two fixes | 42,800,762 (3.46 / 86.3) | 45,058,907 (3.21 / 105.3) | (no fast jobs) | | |
| Round 7 | (no ultra jobs) | (no max jobs) | 48,761,595 (3.56 / 800.9), decoder only | 65,870,262 (276.8 / 1014.3), a new track | |
| Wave 6b and round 8 (8 Dec, in parallel) | 42,141,936 (3.62 / 83.2) | (no max jobs) | (no fast jobs) | 65,896,285 (317.9 / 1089.9) | 72,144,171 (489.0 / 1068.3), a new track |
| Round 9 (waves 9a and 9b) | 42,141,936 (3.63 / 82.9), after the owner's revert and merge | 44,461,195 (3.19 / 102.4) | (no fast jobs) | 65,896,285 (317.1 / 1096.9) | 69,621,086 (484.7 / 1136.9), now `hz c -1` of turbo |
| Round 10 | **42,141,936 (3.53 / 98.0)** | **44,461,195 (3.15 / 117.2)** | (no fast jobs) | (the byte-lanes job was not merged) | (not changed) |
| Target, 4-core VMs (rounds 1 to 4) | | xz -9e: 48,456,004 (2.21 / 97.1) | brotli -11: 49,564,563 (0.65 / 365.1) | | |
| Target, 2-core VMs (rounds 5 to 10) | paca -10: 43,872,026 (2.52 / 68.1) | xz -9e: 48,456,004 (2.25 / 96.2) | paca -9: 48,882,035 (3.39 / 500.1) | zstd -3: 66,481,121 (241.3 / 722.6) | zstd -1: 73,239,638 (445.6 / 816.2) |

Round 5 moved to three 2-core VMs, so its speeds are not comparable with the rows above it: every number from round 5 on, the targets included, was measured there and is the average over the three VMs. The track rows come from the trusted scorer (`bench/score-all`), which keeps each file's fastest run; the Scoreboard's runs average every run instead, so the speeds differ slightly (turbo decompresses Silesia at 1096.9 MB/s in this table and 1052.5 in the final run). The target rows are the gate measurements (`results/r5/stats-gates2c-*` and `stats-gateszstd-*`, every run averaged), which differ from the Scoreboard's by up to about 5% (xz -9e compression 2.25 against 2.15 MB/s, paca -9 compression 3.39 against 3.26; the zstd rows by under 1%). The sizes are the same. A row's numbers are the merged tree's: ultra and max in round 10 are after the ports between them, and round 9's ultra row is `results/r9/scoreall-63c5f3d-ultra.json` (also its `climb/ultra.jsonl` merge line) and its max row is the `climb/max.jsonl` merge line; `results/r9/scoreall-b2aa59b-max.json` is a later re-score of the same bytes (3.24 / 103.1).

What each round kept (job names as in `prompts.md` for rounds 1 to 4; later rounds' are in `prompts/workflows/round-*.args.json` and `climb/*.jsonl`):

- **Round 1.** max: optimal parsing (M1), literals coded against the byte at the last match distance (M2), a faster decoder (M3). fast: a new zstd-style seed (F0).
- **Round 2.** max: faster compression (M4), smarter probability adaptation (M5), filters for x86 code and 16-bit samples (M6), a CRC32C (X1). fast: optimal parsing (F1), tANS for lengths and offsets (F3), a CRC32C (X1).
- **Round 3.** max: per-file literal contexts (M9), per-file model tuning (M8), a deeper match search (M7), stored chunks for incompressible data (X3), the review's fixes (X2). fast: a faster decoder (DEC), max's filters (FL), context-selected literal tables (F2R, lite variant), a parser priced with the real codes (PR), stored blocks (X3), the review's fixes (X2).
- **Round 4**, after the first publish, aimed at paca -9. fast: a faster decoder with the same output (P2) and a faster encoder for 0.4% more bytes (P1).
- **Round 5**, after the submission, aimed at paca -10 (new track ultra) and paca -9 (fast). ultra: a BWT mode for text (U1), filters for records, numeric arrays and delimited text (U3), a word transform for text that no BWT block covers (U2). max: U3 and U2 ported from ultra; BWT decoded too slowly for max's gate. fast: encoder stage cuts with 8 interleaved tree walks (F2), 2D predictors for 16-bit images (F3), decoder speed-ups (F4). Not kept: an order-2/3 literal model for ultra (U4: on top of BWT it saved 47 KB and pushed compression below the gate) and a second lockstep match finder for fast (F1, the same idea as F2 but slower in the merge).
- **Round 6a**, aimed at ultra against paca -10 across 11 kinds of data. ultra: a coder for typed records on a static rANS back end (U6-5), a faster encoder (U6-1), finer x86 and new ARM64 filters for executables, which also undid a MinGW regression from round 5 (U6-4), and a block chooser that weighs each block's decode time (U6-2). max: U6-4 ported. Two jobs, a stronger BWT coder (U6-3) and typed CSV columns (U6-7), did not run (see [How I used AI](#how-i-used-ai)); they ran again in wave 6b (below), together with float tensors and 16-bit images (U6-6). After the round, two regression fixes that cost no speed.
- **Round 7**, a new track, turbo, aimed at zstd -3. turbo: a fork of fast with a one-pass greedy parser over two tagged hash tables (T1). Not kept: a fresh design (T2) that beat zstd -3 on Silesia but was over 1% bigger on two domains (images and records) and too slow on nine. fast: decoder speed-ups with the same output (T3), 11.7% faster on Silesia.
- **Round 6, wave 6b** (8 December), the second wave of round 6, for ultra. ultra: a numeric-array coder (U6-6, `ultra/src/num.c`, container mode 5), with 16-bit images predicted by a two-stage normalised-LMS filter and floats (FP32, FP16, BF16, FP64) split into exponent and sign symbols plus a raw mantissa, both on the static rANS back end (Silesia mr 2,044,105 to 1,584,515 bytes, x-ray 3,684,002 to 3,502,843); typed CSV columns (U6-7, `csvt.c`, container modes 3 and 4; the c6 tabular domain comes out at 0.499 of paca -10's size); a block chooser that prices LZ over the whole block when BWT looks ahead on the sample but the block is mixed (U6-9, which undid the Perl tarball regression: 1,518,657 back to 1,370,369 bytes, Silesia and c6 bytes unchanged); BWT counters started from the block's order-0 split (U6-3, -18,077 bytes on Silesia). Together: Silesia 42,800,762 to 42,141,936 bytes (-1.54%), the c6 objective 0.913 to 0.867, stream version 7. U6-3 was planned as a stronger BWT coder and ended as this small change.
- **Round 8** (8 December, in parallel with wave 6b), turbo for speed, under a priced size budget (a size cost has to buy at least 8 times as much compress speed in percent). turbo: start-up and I/O (A: static link, hash tables and output in one huge-page region, a CRC32C kernel that runs CRC32 instructions and carry-less multiplies side by side), encoder entropy coding (C), a decoder sequence stage with 8-byte FSE entries (D1) and a parser retune that traded 0.04% in size for 4.6% faster compression (B). Not kept: the output CRC inside the decoder loop (D2, below the 1% bar). Together, on the trusted scorer: compression 276.8 to 317.9 MB/s and decompression 1014.3 to 1089.9. A new track, turbo -1 (job L1, then a directory `turbo1/`), a quicker encoder for turbo's format aimed at zstd -1 (gates: 73,239,638 bytes, 458.95 MB/s to compress, 840.7 to decompress): 72,144,171 bytes. turbo's decoder and huge-page work were then ported into it (*"copy it over then"*).
- **Round 9** (8 December), from the agents' ideas. Wave 9a, ultra: a stronger BWT coder (U9-1, Silesia 42,141,936 to 42,008,066 bytes, -0.32%, but decoding 82.9 to 74.5 MB/s, about 10% slower; reverted at my request) and per-chunk value dictionaries in `num.c` (U9-2, stream version 9; no change on Silesia or c6, but -11% on a training-set MRI volume, merged as a feature for unseen data). max: ultra's numeric-array and typed-CSV coders ported in (M9-1, M9-2: 45,058,907 to 44,461,195 bytes, the c6 objective 0.952 to 0.899, `HZ_VERSION` 6). turbo: a faster literal decoder (T9-1) and turbo -1 folded into turbo as compression level 1 (F9: `hz c -1` is byte-identical to the old `turbo1/`, which was deleted). Not kept: T9-2, whose tip equalled main. Wave 9b: the level-1 encoder spent spare speed on size, mainly model weights (L9-1): 72,144,171 to 69,621,086 bytes (-3.5%), the c6 objective against zstd -1 0.989 to 0.968. The x86-64 check after wave 9b found ultra's encoder 2 bytes different on one c6 DNA file; gcc fuses multiply-adds on aarch64 only, which changed the encoder's float pricing. Fix: `-ffp-contract=off` in the ultra and max Makefiles (commit 25ecf38, merged in 9508e6a); the recheck matched 80 of 80.
- **Round 10** (9 December), decode speed. I chose pure decode-speed jobs with byte-identical output for ultra and max, the 4x rate for every track, and one format change for turbo. A read-only planning workflow had profiled each decoder on the VMs, with one skeptic per plan, before I approved six jobs. ultra: a dedicated BWT decode loop (U10-A), a NEON loop for the numeric image coder (U10-B) and big decoder buffers in huge pages (U10-C), then max's LZ decoder work ported in (M10-1, M10-2): decode 81.9 to 98.0 MB/s (+20%). max: a matched-literal decode that fetches ahead (M10-1) and faster word-transform and rANS-table stages (M10-2), then U10-B and U10-C ported in: 101.9 to 117.2 MB/s (+15%). Every stream stayed byte-identical (sha256 on Silesia, the c6 sample and training-set files), compression speed moved by at most 1.2% (ultra 3.57 to 3.53, max 3.16 to 3.15; these start from score-all at round 10's start, which reads a little differently from the round 9 rows above, 3.63 and 3.19), and after the round both decoders survived 9,120 corrupted streams each with exit codes 0 and 1 only. Not kept: turbo's byte lanes (T10-1, stream version 2): model-weight blocks split into 2 or 4 byte lanes with a Huffman table per lane. At level 0 it made Silesia 0.33% smaller and the c6 objective 0.981 to 0.971, but compression of model weights ran at 0.88 of the old speed against a floor of 0.93 and decompression at 0.96 against 0.97, and compression on the domains where lanes do not fire read 0.970 to 0.994 of main against a floor of 0.995 (partly jitter). It stays on the branch `climb/r10-T10-1`.

Jobs that did not pay are kept too: `climb/*.jsonl` has every candidate with its claimed and verified numbers, including round 3's bold bet M10, which found no speed in splitting the stream and stopped by its own rule.

## What keeps the numbers honest

- **The scorer is not the candidate's.** `bench/score` ships only a track's `src/` and `Makefile` to a bench VM. A root-owned scorer there builds it, round-trips all 12 Silesia files byte for byte through the command line, and times them in CPU time, so a candidate cannot change how it is measured. A candidate counts only if it also clears the speed gates: the competitor's own speeds plus 3%. From round 6 the scorer also round-trips the 63 files of the training sample and reports each domain's size and speeds against the reference codec, so a gain on Silesia that loses a domain shows up.
- **The test data is not the agents'.** The held-out and blind sets are readable only by root on the VMs, and agents were told never to look. Decision 36 in `prompts.md` records what agents could still learn about the held-out set, which is why the final claim rests on the blind set. Round 6 added a frozen test set: root-only, checked for content shared with the training data (files that shared too much were replaced), and scored once, in the final run after round 10 ([The frozen test set](#the-frozen-test-set)). Its spec stayed out of the repository until that run; it is now published, with each file's sha256, in [`bench/r6/test-spec.json`](bench/r6/test-spec.json).
- **Claims are re-measured.** Integrators re-score every job's claim on one fixed VM before merging, and the main agent re-scores `main` after every round. From round 5 every score ran on all three VMs at once and counted as their average (`bench/score-all`), because one VM was faster than the other two for every codec: by 5 to 16% on compression and 2 to 7% on decompression of Silesia.
- **Every round is checked after the merge.** The main agent fuzzes each changed decoder (9,120 truncated and bit-flipped streams per track, which must exit 0 or 1 and never crash under the sanitizers) and builds every track for x86-64, compares its streams byte for byte with the ARM output and decodes each architecture's streams with the other's build (`results/r6b/post/` to `results/r10/post/`). That check found the multiply-add difference of round 9.
- **Agents never edit the record.** Sub-agents may not touch `bench/`, `results/`, `prompts.md` or `prompts/`; `bench/check-round.sh` checks this after every round, together with the list of everything each integrator added.

## Results in detail

The tables in this section, up to [The frozen test set](#the-frozen-test-set), are the final measurement after round 10 (9 December 2026, code at `main` 8bad0a5, tags final10 and arena10; the whole run, which also scored the frozen test set, took 16:38 to 20:34 IST): twelve codecs (the four hz compressors with turbo at both levels, paca -8, -9 and -10, xz -9e, brotli -11, zstd -3 and zstd -1) on eight data sets, 694 MB in all. Round 5's own final run (6 December) is kept in `results/r5/final.md`. Every file ran alone, timed in CPU time, 3 passes on each of three Google Cloud ARM VMs with 2 cores each, and 3 decompress runs per pass. So every speed is an average of 9 compress and 27 decompress samples, in MB of input per CPU second on one core. Every hz track round-tripped every file in every run. paca's README scores paca on four test corpora it calls arenas: Silesia, enwik8, and two sets of seven small files, Train and Holdout. Silesia and enwik8 here are paca's exact files; most files of Train and Holdout had to be rebuilt (see [The data sets](#the-data-sets) and [Limits](#limits)).

### The data sets

| Data set | Files | Bytes | What it is | Seen by the climb? |
|---|---:|---:|---|---|
| Silesia | 12 | 211,938,580 | The standard mixed corpus; one of paca's four arenas (exact files) | Yes: every round climbed on it |
| enwik8 | 1 | 100,000,000 | The first 100 MB of English Wikipedia's XML; a paca arena (exact file) | No (held out) |
| paca's Train arena, rebuilt | 7 | 10,547,538 | paca's seven domains; the CSV and tensor files are paca's exact files, the other five are rebuilt (see Limits) | No |
| paca's Holdout arena, rebuilt | 7 | 10,867,793 | The same seven domains, holdout split | No |
| Held-out folder without enwik8 | 14 | 60,544,790 | The three large Canterbury files, the 11 Canterbury files as one file, six JavaScript and CSS files, a JSON file, a CSV, an ARM64 compiler binary, an HTML page | No (held out) |
| Blind set | 3 | 150,000,000 | 50 MB slices of enwik9, the Linux 6.12 source tar and a MinGW-w64 gcc package | No; first measured blind after round 3 |
| New slices | 2 | 100,000,000 | Two more 50 MB slices of enwik9 and the Linux tar | No |
| MinGW slice at 100 MB | 1 | 50,000,000 | A second 50 MB slice of the MinGW package | No |

### Silesia, all codecs

Bits per byte = 8 x compressed bytes / input bytes, as paca's README reports it. Speeds: average, then (minimum to maximum) over the 9 or 27 samples. Bold: smallest.

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | **42,141,936** | 1.591 | 3.54 (3.40 to 3.70) | 97.6 (95.0 to 100.9) |  |
| hz max | 44,461,195 | 1.678 | 3.15 (3.02 to 3.30) | 116.7 (113.4 to 120.9) |  |
| hz fast | 48,761,595 | 1.841 | 3.42 (3.27 to 3.63) | 782.3 (760.5 to 808.8) |  |
| hz turbo | 65,896,285 | 2.487 | 315.92 (313.69 to 318.76) | 1052.5 (1003.0 to 1129.0) |  |
| paca -10 | 43,872,026 | 1.656 | 2.47 (2.38 to 2.58) | 67.2 (65.6 to 69.1) |  |
| paca -9 | 48,882,035 | 1.845 | 3.26 (3.08 to 3.54) | 483.2 (458.2 to 519.5) |  |
| paca -8 | 50,928,725 | 1.922 | 2.36 (2.19 to 2.61) | 675.4 (630.9 to 737.6) |  |
| xz -9e | 48,456,004 | 1.829 | 2.15 (1.97 to 2.39) | 94.7 (91.6 to 99.4) |  |
| brotli -11 | 49,564,563 | 1.871 | 0.64 (0.62 to 0.67) | 340.2 (316.4 to 369.3) |  |
| zstd -3 | 66,481,121 | 2.509 | 239.31 (235.98 to 242.59) | 717.0 (678.8 to 767.2) |  |
| hz turbo -1 | 69,621,086 | 2.628 | 483.98 (480.84 to 487.11) | 1093.7 (1037.2 to 1171.5) |  |
| zstd -1 | 73,239,638 | 2.765 | 446.24 (442.04 to 450.13) | 810.9 (764.9 to 882.4) |  |

### Every data set: bytes

Bold: the best in each row among the codecs that round-tripped every file of the set. Where two codecs are within a few bytes, treat the bold as a tie (ultra and max write the same bytes on the MinGW slice). "wrong output" and "stalled" are paca's failures on the MinGW files (above).

| Data set | hz ultra | hz max | hz fast | hz turbo | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 | zstd -3 | hz turbo -1 | zstd -1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | **42,141,936** | 44,461,195 | 48,761,595 | 65,896,285 | 43,872,026 | 48,882,035 | 50,928,725 | 48,456,004 | 49,564,563 | 66,481,121 | 69,621,086 | 73,239,638 |
| enwik8 (paca arena) | **22,386,639** | 23,251,875 | 25,324,081 | 34,818,018 | 22,691,012 | 24,911,168 | 26,931,591 | 24,831,648 | 25,742,001 | 35,576,008 | 38,163,644 | 40,664,248 |
| paca's Train arena, rebuilt | **2,788,980** | 2,802,542 | 3,420,634 | 3,898,719 | 2,823,611 | 2,875,301 | 2,961,404 | 3,291,552 | 3,313,373 | 3,945,317 | 4,043,306 | 4,103,972 |
| paca's Holdout arena, rebuilt | 3,028,096 | 3,037,320 | 3,615,117 | 4,184,863 | **3,011,453** | 3,061,850 | 3,161,344 | 3,483,912 | 3,498,163 | 4,188,009 | 4,297,593 | 4,394,821 |
| Held-out folder without enwik8 | **13,651,139** | 13,718,564 | 16,039,416 | 20,368,716 | 15,351,560 | 15,265,174 | 17,342,599 | 15,121,344 | 15,478,540 | 20,593,107 | 21,324,151 | 22,208,939 |
| Blind set (3 slices of 50 MB) | **14,123,990** | 14,865,294 | 16,913,564 | 22,484,034 | 14,931,886 | wrong output | wrong output | 15,482,124 | 15,959,881 | 29,902,938 | 25,775,809 | 33,211,019 |
| New slices (2 of 50 MB) | **16,244,696** | 16,808,533 | 18,633,944 | 25,207,905 | 17,628,046 | 18,272,404 | 19,445,600 | 18,072,652 | 18,317,530 | 26,115,204 | 27,493,941 | 29,630,420 |
| MinGW slice at 100 MB | **11,992,389** | **11,992,389** | 13,831,859 | 19,879,494 | 12,714,531 | stalled | stalled | 13,258,184 | 13,640,483 | 20,543,138 | 21,851,509 | 23,162,129 |

### Each track against its target, per data set

Size: difference in compressed bytes; negative means the hz track is smaller. c = compression speed and d = decompression speed, each the hz speed divided by the other codec's (above 1 means hz is faster). paca -8 is shown for comparison; it is not one of the targets.

| Data set | hz ultra vs paca -10 | hz fast vs paca -9 | hz fast vs paca -8 | hz max vs xz -9e | hz fast vs brotli -11 | hz turbo vs zstd -3 | hz turbo -1 vs zstd -1 |
|---|---|---|---|---|---|---|---|
| Silesia (paca arena; the climb ran on it) | -3.94%, c 1.43x, d 1.45x | -0.25%, c 1.05x, d 1.62x | -4.26%, c 1.45x, d 1.16x | -8.24%, c 1.47x, d 1.23x | -1.62%, c 5.37x, d 2.30x | -0.88%, c 1.32x, d 1.47x | -4.94%, c 1.08x, d 1.35x |
| enwik8 (paca arena) | -1.34%, c 0.66x, d 1.45x | +1.66%, c 1.31x, d 2.22x | -5.97%, c 1.84x, d 1.23x | -6.36%, c 3.31x, d 1.02x | -1.62%, c 4.25x, d 2.25x | -2.13%, c 1.30x, d 1.49x | -6.15%, c 1.06x, d 1.30x |
| paca's Train arena, rebuilt | -1.23%, c 0.77x, d 0.81x | +18.97%, c 0.91x, d 1.08x | +15.51%, c 1.06x, d 0.86x | -14.86%, c 0.48x, d 1.42x | +3.24%, c 5.66x, d 1.79x | -1.18%, c 1.29x, d 1.83x | -1.48%, c 1.17x, d 1.69x |
| paca's Holdout arena, rebuilt | +0.55%, c 0.74x, d 1.01x | +18.07%, c 0.83x, d 1.13x | +14.35%, c 0.97x, d 0.88x | -12.82%, c 0.52x, d 1.39x | +3.34%, c 5.47x, d 1.87x | -0.08%, c 1.35x, d 1.81x | -2.21%, c 1.18x, d 1.68x |
| Held-out folder without enwik8 | -11.08%, c 1.02x, d 1.45x | +5.07%, c 1.27x, d 1.66x | -7.51%, c 1.41x, d 1.12x | -9.28%, c 0.82x, d 1.17x | +3.62%, c 5.89x, d 1.92x | -1.09%, c 1.35x, d 1.56x | -3.98%, c 1.12x, d 1.45x |
| Blind set (3 slices of 50 MB) | -5.41%, c 1.07x, d 2.00x | paca -9: wrong output | paca -8: wrong output | -3.98%, c 1.26x, d 1.20x | +5.98%, c 4.51x, d 1.68x | -24.81%, c 1.54x, d 1.54x | -22.39%, c 1.22x, d 1.40x |
| New slices (2 of 50 MB) | -7.85%, c 0.39x, d 1.99x | +1.98%, c 0.99x, d 2.06x | -4.17%, c 1.75x, d 1.20x | -6.99%, c 2.41x, d 1.02x | +1.73%, c 4.64x, d 1.90x | -3.47%, c 1.33x, d 1.43x | -7.21%, c 1.10x, d 1.30x |
| MinGW slice at 100 MB | -5.68%, c 2.20x, d 1.13x | paca -9: stalled | paca -8: stalled | -9.55%, c 1.02x, d 1.17x | +1.40%, c 5.93x, d 1.97x | -3.23%, c 1.37x, d 1.32x | -5.66%, c 1.07x, d 1.23x |

<details>
<summary>Compression and decompression speed on every data set</summary>

### Every data set: compression speed (MB/s, average)

| Data set | hz ultra | hz max | hz fast | hz turbo | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 | zstd -3 | hz turbo -1 | zstd -1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | 3.54 | 3.15 | 3.42 | 315.92 | 2.47 | 3.26 | 2.36 | 2.15 | 0.64 | 239.31 | **483.98** | 446.24 |
| enwik8 (paca arena) | 6.52 | 3.99 | 2.35 | 234.09 | 9.82 | 1.79 | 1.27 | 1.21 | 0.55 | 180.12 | **370.63** | 348.98 |
| paca's Train arena, rebuilt | 1.50 | 1.64 | 4.66 | 274.14 | 1.95 | 5.11 | 4.40 | 3.44 | 0.82 | 213.14 | **416.50** | 356.70 |
| paca's Holdout arena, rebuilt | 1.46 | 1.62 | 4.25 | 289.12 | 1.97 | 5.09 | 4.38 | 3.12 | 0.78 | 214.13 | **421.62** | 356.16 |
| Held-out folder without enwik8 | 2.03 | 2.20 | 3.61 | 294.94 | 1.99 | 2.84 | 2.55 | 2.68 | 0.61 | 218.71 | **433.91** | 387.04 |
| Blind set (3 slices of 50 MB) | 3.13 | 2.89 | 3.26 | 579.17 | 2.92 | wrong output | wrong output | 2.30 | 0.72 | 376.88 | **786.08** | 643.45 |
| New slices (2 of 50 MB) | 4.30 | 4.35 | 3.11 | 311.31 | 11.02 | 3.13 | 1.78 | 1.81 | 0.67 | 234.56 | **458.37** | 416.53 |
| MinGW slice at 100 MB | 2.77 | 2.82 | 3.05 | 323.46 | 1.26 | stalled | stalled | 2.78 | 0.51 | 235.26 | **482.15** | 448.64 |

### Every data set: decompression speed (MB/s, average)

| Data set | hz ultra | hz max | hz fast | hz turbo | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 | zstd -3 | hz turbo -1 | zstd -1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | 97.6 | 116.7 | 782.3 | 1052.5 | 67.2 | 483.2 | 675.4 | 94.7 | 340.2 | 717.0 | **1093.7** | 810.9 |
| enwik8 (paca arena) | 58.1 | 93.3 | 711.3 | 960.4 | 40.0 | 320.3 | 580.0 | 91.5 | 315.6 | 645.6 | **1019.5** | 784.5 |
| paca's Train arena, rebuilt | 97.1 | 99.3 | 398.3 | 774.1 | 120.3 | 369.0 | 463.1 | 70.1 | 222.8 | 423.4 | **793.1** | 470.4 |
| paca's Holdout arena, rebuilt | 93.0 | 94.8 | 409.8 | 770.9 | 92.4 | 362.2 | 467.1 | 68.3 | 218.6 | 424.9 | **790.6** | 471.1 |
| Held-out folder without enwik8 | 98.7 | 101.9 | 547.2 | 921.9 | 67.9 | 329.3 | 488.8 | 87.0 | 285.3 | 590.6 | **941.5** | 647.4 |
| Blind set (3 slices of 50 MB) | 147.1 | 206.5 | 1059.7 | **1498.7** | 73.4 | wrong output | wrong output | 172.3 | 630.0 | 976.0 | 1472.8 | 1053.1 |
| New slices (2 of 50 MB) | 88.3 | 121.7 | 819.1 | 1076.2 | 44.3 | 397.1 | 684.8 | 119.7 | 431.8 | 751.1 | **1122.2** | 862.5 |
| MinGW slice at 100 MB | 97.4 | 97.4 | 569.6 | 966.0 | 86.3 | stalled | stalled | 83.1 | 288.5 | 730.1 | **979.8** | 795.2 |

</details>

Every table with minimum and maximum speeds is in [`results/r10/final10.md`](results/r10/final10.md), and the per-VM averages and every file's bytes are in [`results/r10/final10-detail.md`](results/r10/final10-detail.md). The raw rows (one per codec, file, pass and VM) are `results/r5/stats-final10-*.jsonl` and `stats-arena10-*.jsonl` for the final run and `stats-test10-*.jsonl` for the frozen test set, and `bench/r5/final-table.py` turns them into these tables. Round 5's own final run is in [`results/r5/final.md`](results/r5/final.md) and `final-detail.md`.

### The 11-domain training data (rounds 6 to 10)

Round 6 built a training set of 95 files (614 MB) in 11 domains from public sources, each file's source and licence listed in `bench/r6/train-spec.json`, and a 101 MB sample of it (63 slices) that every score since measures beside Silesia. Both are seen by the climb, so they show breadth, not generalization; [the frozen test set](#the-frozen-test-set) shows that. The table is measured on the sample.

The table comes from score-all of `main` at the start of round 10 (9 December 2026, commit c6af045; `results/r10/scoreall-c6af045-{ultra,max,turbo,turbo1}.json`). Round 10 did not change any byte (ultra's and max's streams are byte-identical, turbo and turbo -1 were not changed), so the sizes hold for the final code; the speeds are the scorer's from that time. Size is each domain's total output against the reference codec's (negative = smaller). The speed ratios (compress, decompress) divide the scorer's per-domain speed by the reference's in `bench/r6/base6-turbo.json` and `base6-turbo1.json` (zstd -3 and zstd -1, measured by the same harness).

| Domain | What the training set holds | ultra vs paca -10, size | max vs paca -10, size | turbo vs zstd -3: size, compress, decompress | turbo -1 vs zstd -1: size, compress, decompress |
|---|---|---:|---:|---|---|
| exe | 17 builds of four programs (Neovim, GitHub CLI, ripgrep, ShellCheck) for Linux, macOS and Windows, x86-64 and ARM64 | -7.3% | -7.3% | -0.5%, 1.28x, 1.81x | -3.8%, 1.17x, 1.73x |
| genomic | FASTA: yeast, fruit fly, M. tuberculosis and B. subtilis genomes; human proteins | -9.1% | -1.3% | -5.1%, 1.23x, 2.01x | -10.0%, 1.20x, 1.83x |
| images | FITS solar images, NIfTI MRI volumes, DICOM CT slices | -19.7% | -19.6% | +0.5%, 1.25x, 1.87x | -0.9%, 1.28x, 1.83x |
| records | FITS tables (SDSS quasars, Legacy Surveys) and a dBase file (TIGER roads) | -14.9% | -3.0% | -0.2%, 1.47x, 1.93x | -0.7%, 1.17x, 1.71x |
| small | JavaScript, TypeScript, WebAssembly, SQL, SQLite, JSON, CSV, HTML and dictionary files | -10.2% | -4.9% | -2.2%, 1.20x, 1.90x | -2.3%, 1.13x, 1.69x |
| source | source tarballs of PostgreSQL, Go, Ruby and Perl | -6.0% | -6.0% | -1.9%, 1.33x, 1.90x | -2.2%, 1.20x, 1.75x |
| structured | GeoJSON, TEI XML (Greek and Latin texts), JSON | -2.1% | +8.5% | -2.7%, 1.21x, 1.93x | -6.4%, 1.17x, 1.75x |
| tabular | CSV: airline on-time records, COVID data, bike-share trips | -51.6% | -51.5% | -5.7%, 1.22x, 1.80x | -2.8%, 1.11x, 1.51x |
| tensors | model weights in FP32, BF16 and FP16 (GPT-2, Qwen2.5, BLOOM, ResNet-50) | -11.1% | -11.1% | +0.0%, 1.34x, 2.00x | +0.0%, 1.14x, 1.85x |
| tensors-q | 4-bit quantized model weights | -3.6% | -3.6% | -0.0%, 1.34x, 2.05x | +0.0%, 1.22x, 1.97x |
| text | Europarl (German, English), C4 web text, News Crawl (French, Hindi) | -2.9% | +3.5% | -2.2%, 1.21x, 1.96x | -8.9%, 1.14x, 1.79x |
| All 11 | | -11.5% | -8.5% | -1.5% | -3.6% |

ultra's round 6 objective, the geometric mean over the domains of each file's size against paca -10's (lower is better), went from 0.936 (round 5's code) to 0.913 (round 6a, the unclipped objective.raw) and to 0.867 in wave 6b (`results/r6b/scoreall-652640c-ultra.json`), where it has stayed: rounds 9 and 10 changed no c6 size by more than a byte. Most of wave 6b's gain is in two domains: tabular, now 0.499 of paca -10's size (typed CSV), and images, 0.807 (the numeric-array coder). max's objective went from 0.952 to 0.899 in round 9a, when it took over those coders (`results/r10/scoreall-c6af045-max.json`). turbo's, at the start of round 10, was 0.981 against zstd -3 at level 0 and 0.968 against zstd -1 at level 1 (`results/r10/scoreall-c6af045-turbo*.json`). On the sample as a whole turbo is 1.5% smaller than zstd -3 and at most 0.49% bigger in a domain (images, where its rule allows 1%), and it compresses 1.20 to 1.47 times and decompresses 1.80 to 2.05 times as fast; turbo -1 is 3.6% smaller than zstd -1 in total, never more than 0.003% bigger in a domain, compresses 1.11 to 1.28 times and decompresses 1.51 to 1.97 times as fast. The table gives each domain's total bytes; the objective is the geometric mean over files, which is why tabular reads 0.484 in the table and 0.499 in the objective.

### The frozen test set

Round 6 also set aside a frozen test set of 286 MB in 13 domains, built on 7 December 2026 from public sources that differ from the training data's: other models, other species, other wikis and other years. It is root-only on the VMs (directories mode 700, files mode 600) and the builder logs only domain and entry numbers, so no agent could read it, and its spec stayed out of this repository until the set was scored; [`bench/r6/test-spec.json`](bench/r6/test-spec.json) now lists every file with its source, licence, size and sha256, so anyone can rebuild it. Content shared with the training data was measured and the files that shared too much were replaced. It was scored once, in the final run after round 10 (tag test10: every codec, 3 passes on each of the three VMs and 3 decompress runs per pass, one data set per domain folder, the same method as the tables above), so it is the one measurement here that the climb cannot have tuned to. Once scored it is a validation set like the others: any further change would be tuned against it.

Size: negative = the hz track is smaller. Speed: hz speed / target speed (above 1 = hz is faster). Per-domain bytes and speeds of every codec are in `results/r10/test10.md`; paca -9 and -8 decoded part of the exe domain to wrong output, so they have no entry there.

| Domain | hz ultra vs paca -10 | hz fast vs paca -9 | hz fast vs paca -8 | hz max vs xz -9e | hz fast vs brotli -11 | hz turbo vs zstd -3 | hz turbo -1 vs zstd -1 |
|---|---|---|---|---|---|---|---|
| exe | -6.81%, c 1.04x, d 0.82x | paca -9: wrong output | paca -8: wrong output | -12.14%, c 0.49x, d 1.14x | -1.85%, c 6.08x, d 1.60x | -0.46%, c 1.28x, d 1.68x | -4.80%, c 1.11x, d 1.55x |
| genomic | -8.40%, c 0.66x, d 2.28x | -2.06%, c 0.34x, d 1.29x | +1.82%, c 1.88x, d 0.93x | -2.36%, c 1.13x, d 0.85x | +1.58%, c 5.43x, d 2.70x | -4.73%, c 1.39x, d 1.68x | -3.81%, c 1.01x, d 1.31x |
| images | -12.28%, c 0.20x, d 0.85x | +21.52%, c 0.64x, d 0.84x | +16.64%, c 0.57x, d 0.87x | -27.29%, c 1.36x, d 1.37x | -5.64%, c 5.12x, d 2.10x | +0.47%, c 1.42x, d 1.72x | -0.00%, c 1.17x, d 1.59x |
| incompressible | -1.38%, c 0.86x, d 1.99x | +0.39%, c 4.12x, d 1.65x | +0.36%, c 2.51x, d 1.59x | -1.79%, c 0.20x, d 0.91x | +0.10%, c 14.33x, d 4.48x | -0.27%, c 1.51x, d 1.69x | -0.30%, c 1.05x, d 1.50x |
| records | -12.92%, c 0.93x, d 7.63x | +1.54%, c 2.28x, d 1.44x | -0.75%, c 1.82x, d 1.31x | -3.41%, c 0.71x, d 1.36x | +1.20%, c 6.35x, d 4.13x | -0.04%, c 1.66x, d 1.54x | -0.59%, c 1.14x, d 1.46x |
| small | -10.37%, c 0.85x, d 1.18x | +0.15%, c 0.85x, d 1.33x | -5.00%, c 1.01x, d 1.04x | -7.00%, c 0.39x, d 1.08x | +7.44%, c 5.03x, d 1.35x | -1.13%, c 1.27x, d 1.81x | -2.53%, c 1.23x, d 1.67x |
| source | -5.84%, c 2.62x, d 2.00x | -1.42%, c 1.07x, d 1.74x | -4.24%, c 1.57x, d 1.15x | -2.43%, c 0.94x, d 1.28x | +5.46%, c 4.61x, d 1.66x | -3.55%, c 1.38x, d 1.58x | -10.46%, c 1.24x, d 1.50x |
| structured | -4.19%, c 0.18x, d 1.71x | +6.55%, c 0.70x, d 1.76x | -3.89%, c 1.49x, d 1.20x | -7.81%, c 1.06x, d 1.11x | +6.56%, c 5.36x, d 1.65x | -4.41%, c 1.45x, d 1.68x | -14.26%, c 1.23x, d 1.57x |
| tabular | -5.27%, c 0.56x, d 1.97x | -4.03%, c 0.61x, d 1.24x | -0.53%, c 1.96x, d 0.85x | -6.82%, c 1.43x, d 0.98x | +5.06%, c 5.21x, d 1.73x | -9.53%, c 1.09x, d 1.60x | -6.26%, c 1.15x, d 1.30x |
| tensors | -2.18%, c 0.70x, d 6.55x | +6.54%, c 3.52x, d 0.51x | +3.67%, c 1.95x, d 0.56x | -7.73%, c 0.60x, d 9.80x | -0.73%, c 14.57x, d 3.01x | -0.45%, c 1.28x, d 1.69x | +0.91%, c 1.28x, d 1.58x |
| tensors-q | -1.83%, c 1.88x, d 1.69x | -0.16%, c 6.36x, d 1.70x | -0.25%, c 3.79x, d 1.76x | -0.35%, c 0.27x, d 1.01x | -0.12%, c 13.86x, d 4.25x | -0.04%, c 1.31x, d 1.43x | -0.03%, c 1.14x, d 1.36x |
| text | -6.79%, c 0.44x, d 1.34x | -0.70%, c 0.86x, d 1.64x | -3.76%, c 1.59x, d 1.03x | -7.07%, c 0.55x, d 1.06x | +2.11%, c 5.07x, d 1.55x | -1.83%, c 1.25x, d 1.83x | -7.95%, c 1.12x, d 1.63x |
| unseen | -7.38%, c 1.74x, d 0.80x | -0.32%, c 2.65x, d 1.22x | -0.05%, c 1.75x, d 1.14x | -7.43%, c 0.53x, d 0.93x | -0.03%, c 9.39x, d 2.98x | +0.00%, c 1.44x, d 1.78x | -1.34%, c 1.06x, d 1.61x |

In how many of the 13 domains the hz track is smaller than its target, compresses faster, decompresses faster, and is all three at once:

| Track vs target | Domains | Smaller | Compresses faster | Decompresses faster | All three |
|---|---:|---:|---:|---:|---:|
| ultra vs paca -10 | 13 | 13 | 4 | 10 | 2 |
| max vs xz -9e | 13 | 13 | 4 | 9 | 2 |
| fast vs paca -9 | 12 | 6 | 6 | 10 | 3 |
| fast vs brotli -11 | 13 | 5 | 13 | 13 | 5 |
| turbo vs zstd -3 | 13 | 11 | 13 | 13 | 11 |
| turbo -1 vs zstd -1 | 13 | 12 | 13 | 13 | 12 |

**ultra and max** are smaller than their targets in all 13 domains, but they win all three counts in only 2 of them each (ultra: source, tensors-q; max: images, structured): they are slow to compress (ultra compresses 0.18 to 2.62 times as fast as paca -10, max 0.20 to 1.43 times as fast as xz -9e). **turbo and turbo -1** are faster both ways than zstd -3 and zstd -1 in all 13 domains (compress 1.09 to 1.66 and decompress 1.43 to 1.83 times as fast for turbo, 1.01 to 1.28 and 1.30 to 1.67 for turbo -1), and smaller in 11 and 12. turbo is 0.47% bigger than zstd -3 on images and 627 bytes (+0.00%) bigger on the unseen domain; turbo -1 is 0.91% bigger than zstd -1 on tensors and 45 bytes smaller on images. **fast** is smaller than brotli -11 in 5 domains, and faster both ways in all 13; against paca -9 (12 domains; it failed on the other one) it is smaller in 6 and faster to compress in 6.

## Inside the compressors

### ultra

ultra began round 5 as a copy of max, so it shares max's filters, LZ path and range coder (below). What it adds:

- **Container.** Magic "HU", version 9, u64 size, CRC32C, filter description, word-transform description, then a mode byte: 0 one LZ stream; 1 blocks of up to 64 MiB, each LZ or BWT; 2 typed records (round 6a); 3 typed delimited text and 4 byte planes on the static back end (wave 6b); 5 numeric arrays (wave 6b). Streams of older versions are refused, not misdecoded.
- **Block choice.** Each block is tried both ways, LZ and BWT: a block of 2 MiB or more on a 1 MiB sample from its middle, a smaller one whole (blocks under 4 KiB stay LZ). Since round 6a the choice weighs bytes against modelled decode time (bytes plus a fixed price per second of decode time, lower for text, from decode-time models fitted on the bench core), so BWT is taken only where its smaller output is worth its slower decoder. Since wave 6b a mixed block (a tar of unlike files: 32 windows of 32 KiB spread over the block differ a lot in match cost and in entropy) is not judged by its sample: when BWT leads on the sample estimate, LZ is priced over the whole block with a quick pass instead.
- **Typed records** (round 6a). Tables of fixed-length records are split into typed fields by a dynamic program; each field is coded as byte planes, a delta, a log bucket plus raw bits, or a dictionary index, on a static two-state rANS back end, and kept only if it beats the generic path on a sample.
- **Numeric arrays** (wave 6b, `num.c`; max has these too since round 9a). A region of the input that is an array of numbers is coded with predictors and context-coded static rANS tables instead of the generic path. 16-bit images (either byte order, signed or not, constant low bits removed) in rows of w samples are predicted by the median edge detector or by a normalised-LMS filter over the neighbours in this and the two rows above (10 or 14 taps, in integer arithmetic so the decoder follows the encoder exactly), optionally with a second LMS stage on the first's errors; the residual is a log bucket, coded under a context from the magnitudes of the neighbours' residuals, plus raw bits. Scaled or companded images first map their sample values to ranks in a value dictionary, one for the image or (round 9, ultra only) one per chunk of rows, which cut a training-set MRI volume by 11%. Float arrays (FP32, FP16, BF16, FP64) are coded as exponent and sign symbols with per-block tables plus a raw mantissa. On Silesia the MRI file went from 2,044,105 to 1,584,515 bytes and the X-ray from 3,684,002 to 3,502,843.
- **Typed CSV** (wave 6b, `csvt.c`, modes 3 and 4; max has it too since round 9a). A table of delimited rows with the same number of fields is split into columns, and each column takes its own form: text, a dictionary of distinct fields plus an index plane, numbers (integers, decimals, dates and times, numbers with a fixed prefix and suffix) stored as byte planes of the value, its delta, or its difference from a product, sum or difference of earlier columns, or identifiers of one hex template (UUIDs, hashes) packed to 4 bits a digit. A column that repeats what it showed the last time an earlier column had the same field costs one flag per row. The streams go through the generic path or, for byte planes, the static rANS back end, whichever is smaller, and the encoder checks its output with the decoder. On the c6 sample the tabular domain comes out at 0.499 of paca -10's size.
- **Executables** (round 6a; max has these too). ARM64 branch and address filters (BL, ADRP) next to x86's, x86-64 RIP-relative operands, and every filter's verdict on a sample confirmed on the whole block, so a filter that hides far matches is not taken.
- **BWT.** Suffix array by SA-IS, which stays linear on long runs and periodic data. The BWT output is coded directly with the binary range coder: a run flag, otherwise the symbol through a binary tree, each under two contexts whose probabilities are averaged. Each tree counter starts from the block's order-0 split (wave 6b). The decoder stores each symbol straight into its bucket (the symbol counts are in the stream) and walks the inverse transform in 32 independent chains, so their cache misses overlap; round 10 gave the symbol loop its own decoder (coder state in locals, a padded stream so there is one end test per symbol) and made each chain keep its row and output pointer together and prefetch its next entry.
- **Word transform.** Only for text with no BWT block, because this BWT coder does better on raw text. Frequent words (runs of letters; lower, Capitalized and UPPER share one entry) become 1- to 3-byte codes made from byte values the input never uses, so no escape is needed. The dictionary sits at the head of the transformed text, where LZ compresses it too.
- **Where the decode time goes.** Before round 10, on Silesia, BWT symbol decoding took about 34% of ultra's decode time, the BWT inverse walk 18%, the LZ decoder 35% and the numeric image coder 13% (the planners' profile, `prompts/workflows/round-10.args.json`). BWT blocks decode slower than LZ blocks, so ultra decodes slower than max. Its gate is paca -10's speed, not xz's.
- **Decode speed** (round 10, output unchanged byte for byte). Big decoder buffers (`hzmem.h`) are 2 MiB aligned and advised for transparent huge pages from 4 MiB, one populated mapping from 128 KiB, and the input is read into a buffer sized from `fstat` (U10-C); the BWT decoder above (U10-A); a NEON loop for the image coders' sample loop, with the scalar loop kept as the portable path (U10-B); and from max, the matched-literal decode and the word-transform and rANS-table stages (below).
- **Build.** `-ffp-contract=off`, so the encoder's float arithmetic gives the same bytes on aarch64 and x86-64.

### max

- **Container.** Magic "HZ", version 6, u64 size, CRC32C, filter description, word-transform description, then a mode byte (round 9a): 0 one range-coded LZ stream; 3 typed delimited text and 4 byte planes (ultra's `csvt.c` and static rANS back end, ported); 5 numeric arrays (ultra's `num.c`, ported, with the image predictor's second LMS stage limited to its 8-tap form). max has no BWT and no typed records.
- **Filters.** Per 256 KiB block, kept only if a trial compression wins: x86 BCJ, byte planes plus delta (strides 1 to 8), 16-bit sample prediction (mono, stereo, image edge predictor). Round 5 added fixed-length records (column delta against the previous record, columns no model compresses moved to the end of each record), 32- and 64-bit numeric deltas (integers, or floats mapped to ordered integers) split into byte planes, and delimited text split into one stream per column.
- **Word transform.** Round 5 added ultra's word transform for text (above).
- **Match finder and parser.** Binary tree over 3- and 4-byte hashes, depth 512, nice length 273, 64 MiB window. Optimal parse, 4096-node windows.
- **Symbols.** Flags coded under the last three symbol kinds. Four rep distances, a one-byte short rep, and literals after a match coded against the byte at rep0.
- **Literal contexts.** Default: top 5 bits of the previous byte plus 2 position bits. The encoder tries 12 context settings on a sample, switching for a 0.5% gain.
- **Entropy coder.** Binary range coder, 16-bit contexts (14-bit probability, 2-bit use count), shifts 2, 3, 4, 5 by use count. Per file, each of four model groups picks one of eight ladders.
- **Stored mode.** A 64 KiB chunk is stored raw if coding expands it by 1.25% or more.
- **Decode speed** (round 10, output unchanged byte for byte). The literal decoder fetches ahead: while the literal's bits agree with the byte at the match distance it branches, after the first disagreement it walks the tree branch-free with the next probabilities already loaded (M10-1); distance trees are unrolled per depth and the literal row is prefetched before the match flag. The word-transform decoder has a fast loop (fixed 32-byte word copies, four-byte followers, one dictionary array) and the rANS decode table packs to 4-byte entries when there are at most 64 symbols (M10-2). From ultra: big buffers in huge pages (U10-C) and the NEON image coder loop (U10-B).
- **Build.** `-ffp-contract=off`, as in ultra.

### fast

fast has not changed since round 7.

- **Container.** Magic "HF", version 3, u64 size, CRC32C, filter description (max's round 4 filters, plus a family of 2D predictors for 16-bit images), then blocks of up to 128 KiB.
- **Match finder.** Binary tree over 3- and 4-byte hashes, depth 32, nice length 128, 64 MiB window, three rep offsets. Eight positions' tree walks run interleaved, so their cache misses overlap (same output as one at a time).
- **Parser.** Per block, a price-based DP with a small penalty per sequence and per literal, so it prefers fewer, longer sequences that decode faster. A second pass, priced with the first pass's real code costs, runs only when those costs come out at least 3% below the DP's estimate. The smaller result wins.
- **Sequences.** FSE (tANS) with four interleaved states (literal length, match length, offset, low 3 bits of far offsets) in one backward bitstream. Tables are context-selected, log 5 to 8 (at most 7 for lengths) so they stay in L1, and reusable across blocks.
- **Literals.** One Huffman table (codes up to 11 bits, 4 streams), or up to 4 context tables (up to 9 bits) picked by the previous byte, if 1.5% smaller. The full search for a context plan runs every 8th block; the others refit the last plan.
- **Decode loop.** 128 sequences at a time, with prefetched match sources, 16-byte wild copies (32 bytes per step for long far matches) and the literal bit reader kept in registers. Table entries carry the next table's context bits, so picking a table needs no compares, and the 16-bit image filter decodes four rows at once. On Linux, big input and output buffers use huge pages, which removes most first-touch page faults. Round 7 made decoding about 12% faster with the same output: a static build (start-up counts in every process), the input file mapped instead of copied, the CRC32C in three interleaved chains, FSE tables built without the serial spread walk, and the 16-bit image filters inverted with NEON in four row lanes.
- **Stored mode.** A block is stored raw if coding saves under 32 bytes.

### turbo

turbo began round 7 as a fork of fast, with a new encoder built for speed and a simpler decoder.

- **Container.** Magic "HT", version 1, u64 size, CRC32C, then blocks of up to 128 KiB with a 64 MiB window. A block is stored raw when coding does not pay. One format and one decoder serve both levels.
- **Parser, level 0 (`hz c`).** One greedy pass over two hash tables, one keyed on 8 bytes and one on a shorter prefix. Each entry carries 6 bits of the bytes at its position, so most false candidates are rejected without touching the data. Repeat offsets are checked first; a one-byte lazy step catches a better match starting next; the step between probes grows on stretches without matches; a few positions at each end of a match are indexed. Round 8 retuned it: a short match must save more bits than a bar (T_SB 15) before it is taken, and a rejected short match skips one more byte, which cost 0.04% in size for 4.6% faster compression.
- **Parser, level 1 (`hz c -1`, aimed at zstd -1).** One small tagged hash table (2^17 entries of 4 bytes, a 4 MiB search window) searched two positions per round, with repeat-offset checks at the next two positions. The key is 4 bytes when the previous block's literals were cheap (DNA-like data), 8 in the middle and 7 when they were poorly compressible, and the previous block's literal and sequence tables are kept, without looking at a new one, while they code within 1/256 of the entropy. It began as a separate directory (`turbo1/`) in round 8 and is `enc1.c` of turbo since round 9.
- **Literals.** One Huffman table per block (or the previous block's), 4 interleaved streams; raw or run-length when that is smaller. The Huffman build uses a radix sort.
- **Sequences.** Literal-length, match-length and offset codes as three interleaved FSE states in one backward bitstream; each table is new, the previous block's, or a single repeated symbol.
- **Decoder.** Bounds-checked. Per block, literals are decoded into a buffer and the sequences are then executed with wild copies into slack space. Round 8 gave the sequence stage 8-byte FSE entries, a window-pointer refill and no state masks, and round 9 made the literal table entries `symbol << 8 | length`, so the shift count comes straight from the entry.
- **Start-up and I/O** (round 8). A static link when the toolchain can (no dynamic loader in each of the one-process-per-file runs); the input mapped; the hash table, per-block scratch and output buffer in one huge-page region, and decode buffers from 256 KB in huge pages; the CRC32C computed by a CRC32-instruction lane and a carry-less-multiply folding lane side by side.
- **Not merged.** A byte-lane format (round 10, T10-1, stream version 2) is on the branch `climb/r10-T10-1`; see [How it was built](#how-it-was-built).

ultra is smallest on text because a BWT block sorts every byte by what follows it, so a simple adaptive model sees long runs of the same symbol; the price is a decoder that walks the whole block through cache misses. max is smaller than fast because it codes every bit with an adaptive context under an optimal parse, but its decoder runs a serial multiply, compare and update per bit. fast sends per-block Huffman and FSE tables, so one lookup yields a symbol, interleaved streams overlap work, and nothing adapts while decoding.

## paca: bugs found and fixes offered

While benchmarking paca, the agent found that paca -9 decoded the blind MinGW slice to wrong output with exit code 0. paca v4 does the same at -6, -8 and -9, and none of those finishes compressing the MinGW slice at 100 MB in 300 s. The code review traced it to paca's x86 branch filter: `codec/paca_transforms.c:724` skips a call when the checked byte is *not* 0x00 or 0xFF, the reverse of the LZMA SDK filter it is modelled on. So the decoder skips calls the encoder converted, and the encoder's retry loop can cycle forever. paca stores a CRC32C of the original data but never checks it, so nothing reports the error. The full account is the section ["paca v4, pushed after the submission"](results/README.md#paca-v4-pushed-after-the-submission) in `results/README.md`.

Each bug's reproduction (#1 to #4 and #6) was re-run from a fresh clone before it was reported; #5 was computed from paca's own committed results file (`bench/issues/`, `results/issues/`). The pull requests come from the fork [Sarthak195/paca](https://github.com/Sarthak195/paca); their texts and test logs are in `results/prs/` and `bench/prs/`. All eleven were open on 7 December.

| Issue on runablehq/paca | Fix |
|---|---|
| [#1](https://github.com/runablehq/paca/issues/1): the x86 filter's skip test is inverted, so levels -3 to -9 give wrong output on x86-64 machine code, and the encoder can run past 60 s | [#7](https://github.com/runablehq/paca/pull/7): fix the test and write the corrected filter as a new filter id, so existing streams still decode as before |
| [#2](https://github.com/runablehq/paca/issues/2): `paca d` never checks the stored CRC32C of the original data, so wrong output exits 0 | [#8](https://github.com/runablehq/paca/pull/8): check it in `paca_decompress` |
| [#3](https://github.com/runablehq/paca/issues/3): the default gcc build fails on Linux aarch64, because GNU as rejects `tbl.16b` | [#9](https://github.com/runablehq/paca/pull/9): standard AArch64 `tbl` syntax |
| [#4](https://github.com/runablehq/paca/issues/4): UBSan reports misaligned accesses to 64-byte-aligned structs allocated with `calloc` | [#10](https://github.com/runablehq/paca/pull/10): an aligned allocator |
| [#5](https://github.com/runablehq/paca/issues/5): 99.5% of paca -10's saving against xz -6 on its Holdout arena comes from two generated files | None: a benchmark question, not a code bug |
| [#6](https://github.com/runablehq/paca/issues/6): `make test-c` exits 0 and prints PASS even when the round trip fails | [#11](https://github.com/runablehq/paca/pull/11): fail on errors, and add a corrupted-stream check |

## Reproduce the measurements

The bench VMs were Google Cloud `c4a-standard-4` (Axion, Neoverse-V2, rounds 1 to 4), then `c4a-standard-2` (from round 5), with Ubuntu 24.04 and gcc 13. On such a VM:

1. `bench/build-baselines-vm.sh` builds the competitors from source (xz 5.8.5, brotli 1.2.1, zstd, lz4) into `/opt/base/bin`.
2. `bench/corpora-vm.sh` fetches Silesia and the held-out set and writes SHA-256 manifests; `bench/fresh-vm.sh` builds the blind set and prints the SHA-256 of each file.
3. `bench/r6/data-run.sh start train bench/r6/train-spec.json` starts the build of the round 6 training set on every VM from its public sources, `data-run.sh check train --spec bench/r6/train-spec.json` checks that the bytes match on all of them, and `data-run.sh sample` runs `bench/r6/sample.py`, which cuts the 101 MB sample from it. `bench/r6/overlap.sh` measures how much of each test file's content also occurs in the training data or the older sets.
4. `bench/install-vm.sh`, run from the checkout, installs the trusted scorer in `/opt/hzbench`, with the per-domain references in `bench/r6/base6-<track>.json` (paca -10's sizes and speeds from `bench/r6/baseline.sh`, zstd's from `bench/r6/base-from-stats.py`).

Then `bench/score max .` (or `fast`, `ultra`, `turbo`, or `turbo1` for turbo's level 1, `hz c -1`, against zstd -1) from the checkout scores a tree on one VM, `bench/score-all ultra .` scores it on all three and averages, and `bench/ab turbo <treeA> <treeB>` times two trees against each other on one VM, alternating A B B A. Round 5's final tables come from `bench/r5/`: `stats-run.sh` starts the same run on every VM (every file alone, 3 passes, 3 decompress runs each), `stats-fetch.sh` collects it, and `final-table.py` makes the tables; `post-run.sh` runs the fuzz and portability checks. `bench/r10/final-run.sh` is the final run after round 10: the same sets, passes and method as round 5's, with turbo's level 1 (`hz-turbo@1`) and zstd -1 added, then paca's two Mac arena files, then the frozen test set with the same 3 passes per VM (the builder `bench/r6/data-run.sh start test <spec>` takes its spec as an argument, and the spec is not in the repository); `stats-fetch.sh` collects the rows of each tag into `results/r5/`. `bench/final/` holds the first submission's final run (its scripts, and `final-summary.py`, which made its tables) and the round 4 checks (`r4-run.sh`, `r4-summary.py`).

## Repository structure

```text
hillzip/
├── ultra/, max/, fast/, turbo/   # the four compressors: src/ and a Makefile that builds build/hz (turbo's level 1 is `hz c -1`)
├── bench/                # the harness: scorers, speed gates (tracks.env), data-set builders, fuzz and x86-64 checks
│   ├── r5/               # round 5 on: multi-VM stats runs and final-table.py
│   ├── r6/               # round 6: training-set spec and builder, sample, overlap check, per-domain baselines
│   ├── r10/              # round 10: final-run.sh, the final all-codec run and the frozen test set's single scoring
│   ├── ab, score-all     # same-VM A/B timing of two trees (round 8 on) and the three-VM scorer
│   ├── final/            # the first submission's final run and the round 4 checks
│   ├── x/, v4/           # more data sets after round 4; the paca v4 check
│   └── issues/, prs/     # reproductions for the paca issues; tests of the fix PRs
├── climb/                # one JSON line per candidate per round: claimed and verified numbers, kept or not (turbo1.jsonl is turbo's level 1, whose directory was folded into turbo/ in round 9)
├── prompts.md            # my prompts, the agent's questions and my answers, the decision log
├── prompts/              # agent-written briefs (agents/), workflow scripts and round plans (workflows/)
└── results/              # raw measurements per round (r1 to r10, with r6b and r9b for the waves: score-all runs and post checks) and the paca checks; README.md indexes them, r5/ has the final tables and rows
```

## Earlier results

Rounds 1 to 4, the first submission's blind test and the paca checks that followed are in [`results/README.md`](results/README.md), under their old headings: "Against paca", "More data sets, after round 4", "paca v4, pushed after the submission" and "Blind set, per file" (the sections `prompts.md` cites), then "Silesia", "Canterbury, scored the way brotli's authors scored it" and "Held-out set, sizes only". They ran on the earlier 4-core VMs with the code of that time, so for current numbers use the tables above.

The most important of them is the blind test. After round 3, the last round planned before the deadline, the five codecs of that time (max, fast, xz -9e, brotli -11 and paca -9) ran once on 150 MB that no agent or decision had touched: 50 MB slices of Wikipedia (enwik9), the Linux 6.12 source tar and a MinGW-w64 gcc package. It showed that the climb overfit Silesia. max came out 3.0% bigger than xz -9e, though faster both ways, and fast 7.0% bigger than brotli -11, compressing faster but decompressing 16% slower. That result is reported as measured, and no code changed because of it (decision 39 in `prompts.md`).

Brotli's own benchmark, asked about in How I used AI, is there too. Scored the way brotli's authors scored it (the geometric mean of the per-file compression ratios on the 11 Canterbury files), brotli -11 wins with 4.394 against max's 4.326 (round 3 code), though max writes the fewest bytes in total (483,335 against 490,662).

## Limits

- **Tuned on Silesia.** Rounds 1 to 5 climbed on Silesia alone, rounds 6 to 10 on Silesia plus the 101 MB training sample. The other data sets show how much carries over; see [Off Silesia](#off-silesia) and [Results in detail](#results-in-detail).
- **Rounds 4 to 10 came after the blind run.** They were planned after the blind results were in, so the blind-set numbers of the current code are a later measurement, not a blind one. The frozen test set of round 6 is the blind measurement of the final code, and it was scored once: nothing may now be tuned against it ([The frozen test set](#the-frozen-test-set)).
- **A regression fixed late.** Round 6a made ultra 10.8% bigger on one training file, an 8 MiB slice of the Perl 5.40.0 source tarball (1,518,657 bytes against 1,370,369 before), because its block chooser samples 1 MiB from the middle of a block and misses repeats farther apart. The first fix cost 17% of ultra's Silesia compression speed and was not merged; wave 6b's mixed-block detector fixed it at no cost in bytes elsewhere.
- **turbo's size lead is thin.** At level 0 it is 0.9% smaller than zstd -3 on Silesia, on the training sample's images it is 0.5% bigger (its rule allows 1%), and on model weights it is level with zstd -3 (at level 1, level with zstd -1). On the frozen test set turbo is 0.47% bigger than zstd -3 on images and level on the unseen domain, and turbo -1 is 0.91% bigger than zstd -1 on tensors. Byte lanes (T10-1) would have fixed the model weights, but they failed their speed floors and were not merged.
- **Speed is priced against size.** From round 8 the rules trade size for speed at fixed rates (8 to 1 for turbo in round 8 and wave 9a, 10 to 1 for compression and 20 to 1 for decompression for turbo -1 in wave 9b, then 4 to 1 for every track in round 10), so a gain in size that costs more speed than that is not taken: ultra's stronger BWT coder was reverted for that reason, and about 0.3% of Silesia is still on the table.
- **paca's Train and Holdout arenas are rebuilt.** paca's corpus builder collects most files from its author's Mac. Of the 7 files per split, only the generated CSV and tensor files are byte-identical to paca's published checksums. Prose, source code and JSON come from the same builder run on Linux, and the HTML and Mac binary files follow its recipe on Homebrew's public macOS packages. Silesia and enwik8 are paca's exact files.
- **One check traded for speed.** Round 4's decoder speed-up removed a check added in round 3: a malformed fast stream that selects an unused table now decodes to garbage within bounds, which the checksum then rejects.
- **Some earlier measurements were run once.** In the earlier results, each speed on the extra data sets and in the paca v4 check comes from one compress run. Round 5's tables use 9 compress and 27 decompress samples per codec and data set.
- **Speeds come from cloud VMs.** In round 5 one of the three 2-core VMs was faster than the other two for every codec (by 5 to 16% on compression and 2 to 7% on decompression of Silesia), which is why the tables average all three and give the range. Earlier, two 4-core VMs differed by up to about 6% and one drifted 5 to 7% between runs. Compare numbers within one table only; where a table combines sources (the scorer's numbers in How it was built, with the targets' from their own runs), each source is labelled.
- **Whole-file compressors.** They read the whole input into memory: no streaming, inputs under 4 GiB, one thread.
- **No stable format.** The stream formats changed every round.
- **Robustness is tested, not proven.** The decoders are bounds-checked and survived thousands of corrupted streams under AddressSanitizer and UndefinedBehaviorSanitizer (5,280 per track in round 5, plus a review of every new decoder path by agents told to find a forged input that breaks it; 9,120 per changed track in each round from 6a to 10, seeded with training files too, always with exit codes 0 and 1 only), but no long-running coverage-guided fuzzer was run.

*This README was written by the main agent from the measurements in `results/`. The decisions it describes are mine: the prompts and answers behind them are in `prompts.md` (rounds 1 to 10), and each round's approved plan is a `prompts/workflows/round-*.args.json` file, the later ones with my request and approval written in.*
