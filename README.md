# hillzip

hillzip is four lossless compressors that AI agents wrote and then improved in a hill-climb I steered round by round. Each one, called a *track*, is aimed at an established codec and has to beat it on all three counts at once: smaller output, faster compression and faster decompression.

| Track | Target | Design |
|---|---|---|
| **ultra** | `paca -10`, the strongest level of [paca](https://github.com/runablehq/paca), Runable's own compressor | max plus a BWT mode for text chosen per block, and coders for typed records and executables |
| **max** | `xz -9e` | LZ77 with an optimal parse and an adaptive binary range coder |
| **fast** | `paca -9`, paca's default level, and `brotli -11` | Huffman literals and FSE sequences with an optimal parse, zstd-style |
| **turbo** | `zstd -3` | Huffman literals and FSE sequences, simplified from fast's, behind a one-pass greedy parser, built for speed |

hillzip is my answer to Runable's "How I use AI" take-home, which began with this Slack message:

> but interestingly I think you can just hill climb a much better compression algorithm using neon now

The record of how it was built is half the deliverable. [`prompts.md`](prompts.md) holds every prompt I typed in rounds 1 to 4 and the paca checks (verbatim, typos included), every question the agent asked me with my answer, the round plans I approved, and a decision log that says who decided what. From round 5 on, each round's plan is a file in `prompts/workflows/`, and the plans written after round 6a also record the request of mine they serve and what I approved.

> **Please note:** hillzip is an experiment, not a library. Each compressor reads its whole input into memory (no streaming, inputs under 4 GiB, one thread), and the stream format changed every round. Rounds 1 to 5 climbed on one corpus, Silesia, and rounds 6 and 7 on Silesia plus a 101 MB sample of a new training set. Off Silesia, fast's lead shrinks or flips, and ultra still loses on generated tables and tensors (see [Off Silesia](#off-silesia)).

Contents: [Scoreboard](#scoreboard-silesia), [Quick start](#quick-start), [How I used AI](#how-i-used-ai), [How it was built](#how-it-was-built), [Results in detail](#results-in-detail), [Inside the compressors](#inside-the-compressors), [What keeps the numbers honest](#what-keeps-the-numbers-honest), [paca's bugs](#paca-bugs-found-and-fixes-offered), [Reproduce](#reproduce-the-measurements), [Repository structure](#repository-structure), [Earlier results](#earlier-results), [Limits](#limits).

## Scoreboard (Silesia)

Silesia is the standard mixed corpus (12 files, 212 MB: text, XML, source code, executables, databases and images) and the one every round climbed on. These numbers are from after round 7, on three Google Cloud ARM VMs (`c4a-standard-2`, Neoverse-V2, 2 cores each), timed in CPU time. Bits per byte (bpb) is 8 x compressed bytes / input bytes, the unit paca's README uses. Speeds are MB of input per CPU second on one core.

| Track | Target | Size, bpb | Compress, MB/s | Decompress, MB/s |
|---|---|---:|---:|---:|
| **ultra** | paca -10 | **1.616** vs 1.656 (2.4% smaller) | **3.46** vs 2.52 (1.37x) | **86.3** vs 67.9 (1.27x) |
| **max** | xz -9e | **1.701** vs 1.829 (7.0% smaller) | **3.21** vs 2.25 (1.43x) | **105.3** vs 96.1 (1.10x) |
| **fast** | paca -9 | **1.841** vs 1.845 (0.25% smaller) | **3.56** vs 3.40 (1.05x) | **793.4** vs 495.8 (1.60x) |
| **fast** | brotli -11 | **1.841** vs 1.871 (1.6% smaller) | **3.56** vs 0.65 (5.47x) | **793.4** vs 353.7 (2.24x) |
| **turbo** | zstd -3 | **2.486** vs 2.509 (0.9% smaller) | **278.6** vs 240.6 (1.16x) | **978.3** vs 726.9 (1.35x) |

On Silesia every track beats its target on all three counts, and ultra is the smallest of the codecs measured: 42,800,762 bytes against paca -10's 43,872,026 (1.656 bpb, the Silesia figure paca's README reports for -10). turbo is the fastest of the codecs in this table, both ways.

The numbers come from three runs on the same three VMs, each labelled here because speeds from different runs can differ by a few percent:

- **turbo, fast and zstd -3:** one run on 7 December, after round 7. Every file ran alone, 3 passes per VM and 3 decompress runs per pass, so each speed averages 9 compress and 27 decompress samples.
- **paca -10, paca -9, xz -9e and brotli -11:** the same kind of run on 6 December, after round 5. These codecs have not changed since.
- **ultra and max:** the trusted scorer on 7 December, after round 6a. It times each file's fastest run on each VM and averages the three VMs. For round 5's ultra, two scorer runs gave 3.15 and 3.19 MB/s to compress and 81.5 and 82.3 to decompress, against the final run's averages of 3.17 and 81.5, so expect differences of 1 to 2% between the two methods (about 4% for turbo's decompression).

One run that measures every codec together is planned once the current rounds finish.

### Off Silesia

Seven more data sets, 482 MB that no round climbed on ([the data sets](#the-data-sets)), show how much carries over. The table counts, out of those seven, the data sets on which each track beats its target. Sizes are today's code (a size does not depend on the run). Speeds come from the runs named in the last column:

| Track vs target | Smaller | Compresses faster | Decompresses faster | Speeds measured |
|---|---|---|---|---|
| ultra vs paca -10 | 5 of 7 | 1 of 7 | 5 of 7 | 6 December, round 5's ultra |
| max vs xz -9e | 7 of 7 | 3 of 7 | 4 of 7 | 6 December, round 5's max |
| fast vs paca -9 | 0 of 5 (paca -9 failed on the other 2) | 2 of 5 | 5 of 5 | fast 7 December (the rebuilt Mac files 8 December), paca 6 December |
| fast vs brotli -11 | 1 of 7 (enwik8) | 7 of 7 | 7 of 7 | fast 7 December (the rebuilt Mac files 8 December), brotli 6 December |
| turbo vs zstd -3 | 7 of 7 | 7 of 7 | 7 of 7 | both in one run on 7 December (the rebuilt Mac files 8 December) |

- **ultra beats paca -10 on most data, but not on generated tables and tensors.** ultra is smaller on enwik8, paca's other real-data arena (by 1.2%), on the held-out folder (9.1%), the blind set (5.4%), the new slices (7.7%) and the MinGW slice (5.7%). It is bigger on paca's Train and Holdout arenas (2.4% and 4.0%).
  - On the two arenas the whole gap is two generated files, a CSV table and a tensor dump. Of the other ten files ultra is smaller on nine; the tenth, the Holdout JSON file, is 0.1% bigger.
  - Round 6a made the difference on the blind set, where round 5's ultra was 6.7% bigger than paca -10: the Wikipedia slice went from 14% bigger than paca's to 4.1% smaller, and the MinGW package from 10% bigger to 1.0% smaller. ultra's Linux source is less than half paca's size.
  - In the 6 December run, paca -10 compressed plain text much faster: 10.0 MB/s on enwik8 against round 5's ultra at 1.9. Today's ultra compressed enwik8 at 7.0 MB/s in the 8 December size run (one pass on one VM, so not comparable with those averages), and that run suggests the compress count above is now nearer 3 of 7.
- **max holds up best.** It is smaller than xz -9e on all seven, by 4.0 to 10.1%. Round 6a's executable filters turned the blind set from 2.9% bigger to 4.0% smaller.
- **fast's lead is the one that depends on Silesia.** It is smaller than paca -9 only on Silesia, and smaller than brotli -11 only on Silesia and enwik8. Against brotli -11 it compresses 4.3 to 6.0 times as fast and decompresses 1.7 to 2.1 times as fast on each of the seven.
- **turbo's lead holds on all seven.** It is smaller than zstd -3 on all seven (by 0.2 to 23%), compresses 1.08 to 1.34 times and decompresses 1.21 to 1.50 times as fast.
- **paca -8 and -9 lose data.** Both decoded the blind MinGW slice to wrong output with exit code 0, and both stalled on the MinGW slice at 100 MB (killed at the harness's 300 s limit). paca -10 round-tripped every file, and so did every hillzip track in every run. The cause is a reversed test in paca's x86 filter ([below](#paca-bugs-found-and-fixes-offered)).

## Quick start

```sh
git clone https://github.com/Sarthak195/hillzip
cd hillzip/ultra && make            # or max/, fast/, turbo/
./build/hz c < input > input.hz     # compress: stdin to stdout
./build/hz d < input.hz > input.out # decompress, then check the CRC32C
cmp input input.out                 # prints nothing if the round trip is exact
```

Which one: on Silesia, ultra writes the smallest output (1.616 bpb) but decodes slowest (86.3 MB/s), max is in between (1.701 bpb, 105.3 MB/s), and fast decodes at 793.4 MB/s for 1.841 bpb; those three compress Silesia at 3.2 to 3.6 MB/s. turbo is for speed: it compresses at 278.6 MB/s and decompresses at 978.3 MB/s, for 2.486 bpb.

> **Platform support:** plain C (gnu11) for a little-endian POSIX system, libc and libm only, built with gcc (gcc 13 on the bench VMs). On aarch64, ultra, max and fast use NEON and a little inline assembly, and all four use the CRC32 instructions. Elsewhere they use portable C paths: an x86-64 build (cross-compiled with gcc -O2 and run under qemu on the ARM VMs) wrote byte-identical streams on every file tested. The Makefiles build with `-march=native`, so build on the machine that runs it.

Every stream stores the input's size and a CRC32C of the original data; `hz d` checks it and exits with code 1 on a mismatch.

## How I used AI

I worked with one main agent, Claude Opus in Claude Code. It ran sub-agents for planning, coding, merging and review, mostly Sonnet, with Opus for the hardest jobs. My part was to set the goals and the limits, choose what ran, and question the results:

- **The goal.** I would not fix a size target (*"i cant stick to a target"*) and asked for *"best of both world- good speed and low time and greater compression"*. That became two tracks (a third, ultra, came in round 5, and a fourth, turbo, in round 7), each gated on its competitor's own measured speeds, so no candidate can win on size by being slower (decisions 7 and 9 in `prompts.md`).
- **Every round's plan.** Planner sub-agents proposed jobs from the per-file gaps against the competitor; I picked which ran (decisions 10, 13, 18 and 23). When an integrator added an idea nobody approved, I decided whether to keep it (decision 17).
- **Questions that changed the work.** *"have we tested against the dataset used by brotli themselves"* led to a research workflow on brotli's own benchmark data, then to Canterbury measured file by file. *"test it against ours https://github.com/runablehq/paca"* led to a code review, head-to-heads and a sanitizer fuzz of Runable's own compressor, and *"I wanted to beat paca, can we do that"* led to round 4, which made fast smaller than paca and faster to decompress. After the deadline, *"paca seems to have an update, check that"* led to the v4 review, benchmarks and fuzz, and to the one-line cause of paca's MinGW corruption.
- **The final test.** When I asked to wrap up (*"try to start wrap up"*), I chose one more full round and then a fresh blind test set over reusing the held-out data. That set is what showed that the climb overfit Silesia (see [Earlier results](#earlier-results)).
- **Round 5, after the submission.** *"try working on making hz better than paca, run up all 3 vms ... to find average, max, and min values too"* led to round 5. From the agent's options I chose a new third track, ultra, aimed at paca -10, rather than spending max's speed lead, so max stays the xz-beater. I also picked all eight jobs (four ultra ideas, including BWT and a word transform, and four fast jobs aimed at paca -9, three for speed and one for size), and set *"make the 3 vms 2 core, dont make more vms"*. *"have we tried on paca's test set?"* led to checking our copy of paca's benchmark corpus against its published checksums and rebuilding the domains that differed.
- **Round 6, a bigger data set.** *"can we make something better than ultra?, maybe have a larger dataset to make our model for?"* led to a 614 MB training set in 11 domains (text, source tarballs, structured data, CSV tables, records, small files, float and quantized model weights, images, genomes and executables) and a frozen test set that no agent can read, kept for one final score. Every score now also measures a 101 MB sample of the training set, domain by domain. From the agent's options I chose eight ultra jobs, the full training set, no new size-only track (so every track still has to win on all three counts), and a per-domain speed rule.
- **Round 7, a fourth codec.** After round 6a I wrote *"I thought that a new 4th codec would be built"* and *"my main focus is having high compress and decompress speeds"*. I asked for measurements first: a speed map of 36 codec levels on Silesia (lz4, zstd, gzip, brotli, xz, paca and hz). From it I picked zstd -3 as the new track's target, approved all three jobs (a fork of fast, a fresh design, and fast's decoder alone) and the rule: beat zstd -3 on Silesia, and on every domain of the sample stay within 1% of its size and above 95% of its speed.
- **Checking the claims.** A side note after round 6a showed that ultra's Silesia gain came mostly from one file and that two of its jobs never ran: their agents saw only my latest message, a status question, and would not start without an approval. Every brief now opens with the request and approval it serves. Of three regressions from round 6a that the agent traced to their jobs, I had the two fixes that cost no speed merged and left the third (one source tarball, 10.8% bigger) as a known limit, because its fix cost 17% of ultra's compression speed.
- **paca's bugs.** *"can we raise some PRs to fix these issues?"* led to a fix for each of the five code bugs we had reported to paca, each in its own pull request; I chose to open all five ([below](#paca-bugs-found-and-fixes-offered)).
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

The agent wrote a plain seed (LZ77 plus a binary range coder), then the climb ran in seven rounds of 3 to 10 parallel jobs. Silesia bytes, then compress / decompress in MB/s, from the trusted scorer after each round:

| | ultra | max | fast | turbo |
|---|---|---|---|---|
| Seed | | 55,508,642 (3.36 / 101.4) | | |
| Round 1 | | 48,280,261 (2.44 / 115.2) | 59,567,107 (3.66 / 561.7), a new seed | |
| Round 2 | | 46,612,419 (3.49 / 112.8) | 51,508,211 (2.00 / 429.8) | |
| Round 3 | | 46,108,996 (2.77 / 109.3) | 48,560,452 (1.46 / 402.3) | |
| Round 4 | | (no max jobs) | 48,760,783 (2.43 / 590.4), aimed at paca -9 | |
| Round 5 (2-core VMs) | started as a copy of max: 46,108,996 (2.86 / 110.6) | 46,108,996 (2.86 / 110.6) before the round | 48,760,783 (2.47 / 575.2) before the round | |
| Round 5 result | 43,300,873 (3.15 / 81.5) | 45,058,932 (3.15 / 103.8) | 48,761,595 (3.50 / 712.7) | |
| Round 6a (Silesia plus the 11-domain sample), with its two fixes | **42,800,762 (3.46 / 86.3)** | **45,058,907 (3.21 / 105.3)** | (no fast jobs) | |
| Round 7 | (no ultra jobs) | (no max jobs) | **48,761,595 (3.56 / 800.9)**, decoder only | **65,870,262 (276.8 / 1014.3)**, a new track |
| Target, 4-core VMs (rounds 1 to 4) | | xz -9e: 48,456,004 (2.21 / 97.1) | brotli -11: 49,564,563 (0.65 / 365.1) | |
| Target, 2-core VMs (rounds 5 to 7) | paca -10: 43,872,026 (2.52 / 68.1) | xz -9e: 48,456,004 (2.25 / 96.2) | paca -9: 48,882,035 (3.39 / 500.1) | zstd -3: 66,481,121 (241.3 / 722.6) |

Round 5 moved to three 2-core VMs, so its speeds are not comparable with the rows above it: every number from round 5 on, the targets included, was measured there and is the average over the three VMs. The track rows come from the trusted scorer (`bench/score-all`), which keeps each file's fastest run; the Scoreboard's runs average every run instead, so the speeds differ slightly (turbo, the fastest codec here, decompresses Silesia at 1014.3 MB/s in this table and 978.3 in the Scoreboard). The target rows are the gate measurements (`results/r5/stats-gates2c-*` and `stats-gateszstd-*`, every run averaged), which differ from the Scoreboard's by up to about 1%. The sizes are the same.

What each round kept (job names as in `prompts.md` for rounds 1 to 4; later rounds' are in `prompts/workflows/round-*.args.json` and `climb/*.jsonl`):

- **Round 1.** max: optimal parsing (M1), literals coded against the byte at the last match distance (M2), a faster decoder (M3). fast: a new zstd-style seed (F0).
- **Round 2.** max: faster compression (M4), smarter probability adaptation (M5), filters for x86 code and 16-bit samples (M6), a CRC32C (X1). fast: optimal parsing (F1), tANS for lengths and offsets (F3), a CRC32C (X1).
- **Round 3.** max: per-file literal contexts (M9), per-file model tuning (M8), a deeper match search (M7), stored chunks for incompressible data (X3), the review's fixes (X2). fast: a faster decoder (DEC), max's filters (FL), context-selected literal tables (F2R, lite variant), a parser priced with the real codes (PR), stored blocks (X3), the review's fixes (X2).
- **Round 4**, after the first publish, aimed at paca -9. fast: a faster decoder with the same output (P2) and a faster encoder for 0.4% more bytes (P1).
- **Round 5**, after the submission, aimed at paca -10 (new track ultra) and paca -9 (fast). ultra: a BWT mode for text (U1), filters for records, numeric arrays and delimited text (U3), a word transform for text that no BWT block covers (U2). max: U3 and U2 ported from ultra; BWT decoded too slowly for max's gate. fast: encoder stage cuts with 8 interleaved tree walks (F2), 2D predictors for 16-bit images (F3), decoder speed-ups (F4). Not kept: an order-2/3 literal model for ultra (U4: on top of BWT it saved 47 KB and pushed compression below the gate) and a second lockstep match finder for fast (F1, the same idea as F2 but slower in the merge).
- **Round 6a**, aimed at ultra against paca -10 across 11 kinds of data. ultra: a coder for typed records on a static rANS back end (U6-5), a faster encoder (U6-1), finer x86 and new ARM64 filters for executables, which also undid a MinGW regression from round 5 (U6-4), and a block chooser that weighs each block's decode time (U6-2). max: U6-4 ported. Two jobs, a stronger BWT coder (U6-3) and typed CSV columns (U6-7), did not run (see [How I used AI](#how-i-used-ai)); they run again in wave 6b, a second wave of round 6 started on 8 December, together with float tensors and 16-bit images (U6-6). After the round, two regression fixes that cost no speed.
- **Round 7**, a new track, turbo, aimed at zstd -3. turbo: a fork of fast with a one-pass greedy parser over two tagged hash tables (T1). Not kept: a fresh design (T2) that beat zstd -3 on Silesia but was over 1% bigger on two domains (images and records) and too slow on nine. fast: decoder speed-ups with the same output (T3), 11.7% faster on Silesia.

Jobs that did not pay are kept too: `climb/*.jsonl` has every candidate with its claimed and verified numbers, including round 3's bold bet M10, which found no speed in splitting the stream and stopped by its own rule.

## What keeps the numbers honest

- **The scorer is not the candidate's.** `bench/score` ships only a track's `src/` and `Makefile` to a bench VM. A root-owned scorer there builds it, round-trips all 12 Silesia files byte for byte through the command line, and times them in CPU time, so a candidate cannot change how it is measured. A candidate counts only if it also clears the speed gates: the competitor's own speeds plus 3%. From round 6 the scorer also round-trips the 63 files of the training sample and reports each domain's size and speeds against the reference codec, so a gain on Silesia that loses a domain shows up.
- **The test data is not the agents'.** The held-out and blind sets are readable only by root on the VMs, and agents were told never to look. Decision 36 in `prompts.md` records what agents could still learn about the held-out set, which is why the final claim rests on the blind set. Round 6 added a frozen test set: root-only, checked for content shared with the training data (files that shared too much were replaced), and not scored yet. It is kept for one measurement after the last code change, and its file list stays out of the repository until then.
- **Claims are re-measured.** Integrators re-score every job's claim on one fixed VM before merging, and the main agent re-scores `main` after every round. From round 5 every score ran on all three VMs at once and counted as their average (`bench/score-all`), because one VM was faster than the other two for every codec: by 5 to 16% on compression and 2 to 7% on decompression of Silesia.
- **Agents never edit the record.** Sub-agents may not touch `bench/`, `results/`, `prompts.md` or `prompts/`; `bench/check-round.sh` checks this after every round, together with the list of everything each integrator added.

## Results in detail

The tables in this section, up to [Since round 5](#since-round-5), are the final measurement of 6 December, after round 5: eight codecs on eight data sets, 694 MB in all. ultra, max and fast have changed since, and turbo is new; [Since round 5](#since-round-5) has their newer numbers. Every file ran alone, timed in CPU time, 3 passes on each of three Google Cloud ARM VMs with 2 cores each, and 3 decompress runs per pass. So every speed is an average of 9 compress and 27 decompress samples, in MB of input per CPU second on one core. Every hz track round-tripped every file in every run. paca's README scores paca on four test corpora it calls arenas: Silesia, enwik8, and two sets of seven small files, Train and Holdout. Silesia and enwik8 here are paca's exact files; most files of Train and Holdout had to be rebuilt (see [The data sets](#the-data-sets) and [Limits](#limits)).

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

### Silesia, all eight codecs

Bits per byte = 8 x compressed bytes / input bytes, as paca's README reports it. Speeds: average, then (minimum to maximum) over the 9 or 27 samples. Bold: smallest.

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | **43,300,873** | 1.634 | 3.17 (3.06 to 3.29) | 81.5 (78.9 to 83.9) |  |
| hz max | 45,058,932 | 1.701 | 3.19 (3.05 to 3.34) | 103.7 (100.9 to 106.4) |  |
| hz fast | 48,761,595 | 1.841 | 3.53 (3.35 to 3.72) | 693.5 (666.6 to 723.3) |  |
| paca -10 | 43,872,026 | 1.656 | 2.52 (2.42 to 2.61) | 67.9 (65.6 to 69.7) |  |
| paca -9 | 48,882,035 | 1.845 | 3.40 (3.15 to 3.66) | 495.8 (463.7 to 525.1) |  |
| paca -8 | 50,928,725 | 1.922 | 2.50 (2.27 to 2.72) | 699.0 (656.1 to 745.6) |  |
| xz -9e | 48,456,004 | 1.829 | 2.25 (2.06 to 2.48) | 96.1 (92.8 to 100.0) |  |
| brotli -11 | 49,564,563 | 1.871 | 0.65 (0.63 to 0.68) | 353.7 (331.3 to 373.8) |  |

### Every data set: bytes

Bold: the best in each row among the codecs that round-tripped every file of the set. Where hz ultra and hz max are within a few bytes (the blind set, the new slices, the MinGW slice: ultra coded those files as max does), treat the bold as a tie. "wrong output" and "stalled" are paca's failures on the MinGW files (above).

| Data set | hz ultra | hz max | hz fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | **43,300,873** | 45,058,932 | 48,761,595 | 43,872,026 | 48,882,035 | 50,928,725 | 48,456,004 | 49,564,563 |
| enwik8 (paca arena) | **22,427,954** | 23,251,874 | 25,324,081 | 22,691,012 | 24,911,168 | 26,931,591 | 24,831,648 | 25,742,001 |
| paca's Train arena, rebuilt | 3,005,778 | 3,015,029 | 3,420,634 | **2,823,611** | 2,875,301 | 2,961,404 | 3,291,552 | 3,313,373 |
| paca's Holdout arena, rebuilt | 3,178,705 | 3,178,698 | 3,615,117 | **3,011,453** | 3,061,850 | 3,161,344 | 3,483,912 | 3,498,163 |
| Held-out folder without enwik8 | **14,716,304** | 14,744,005 | 16,039,416 | 15,351,560 | 15,265,174 | 17,342,599 | 15,121,344 | 15,478,540 |
| Blind set (3 slices of 50 MB) | 15,931,028 | 15,931,025 | 16,913,564 | **14,931,886** | wrong output | wrong output | 15,482,124 | 15,959,881 |
| New slices (2 of 50 MB) | 16,808,533 | **16,808,531** | 18,633,944 | 17,628,046 | 18,272,404 | 19,445,600 | 18,072,652 | 18,317,530 |
| MinGW slice at 100 MB | 12,466,770 | **12,466,769** | 13,831,859 | 12,714,531 | stalled | stalled | 13,258,184 | 13,640,483 |

### Each track against its target, per data set

Size: difference in compressed bytes; negative means the hz track is smaller. c = compression speed and d = decompression speed, each the hz speed divided by the other codec's (above 1 means hz is faster). paca -8 is shown for comparison; it is not one of the targets.

| Data set | hz ultra vs paca -10 | hz fast vs paca -9 | hz fast vs paca -8 | hz max vs xz -9e | hz fast vs brotli -11 |
|---|---|---|---|---|---|
| Silesia (paca arena; the climb ran on it) | -1.30%, c 1.26x, d 1.20x | -0.25%, c 1.04x, d 1.40x | -4.26%, c 1.41x, d 0.99x | -7.01%, c 1.42x, d 1.08x | -1.62%, c 5.41x, d 1.96x |
| enwik8 (paca arena) | -1.16%, c 0.19x, d 1.19x | +1.66%, c 1.31x, d 2.00x | -5.97%, c 1.80x, d 1.09x | -6.36%, c 3.25x, d 0.89x | -1.62%, c 4.23x, d 1.89x |
| paca's Train arena, rebuilt | +6.45%, c 0.45x, d 0.66x | +18.97%, c 0.92x, d 1.00x | +15.51%, c 1.05x, d 0.79x | -8.40%, c 0.39x, d 1.16x | +3.24%, c 5.69x, d 1.68x |
| paca's Holdout arena, rebuilt | +5.55%, c 0.48x, d 0.88x | +18.07%, c 0.84x, d 1.05x | +14.35%, c 0.96x, d 0.81x | -8.76%, c 0.48x, d 1.19x | +3.34%, c 5.48x, d 1.74x |
| Held-out folder without enwik8 | -4.14%, c 0.97x, d 1.19x | +5.07%, c 1.27x, d 1.51x | -7.51%, c 1.40x, d 1.01x | -2.50%, c 0.90x, d 0.99x | +3.62%, c 5.93x, d 1.72x |
| Blind set (3 slices of 50 MB) | +6.69%, c 0.98x, d 2.45x | paca -9: wrong output | paca -8: wrong output | +2.90%, c 1.28x, d 1.04x | +5.98%, c 4.55x, d 1.48x |
| New slices (2 of 50 MB) | -4.65%, c 0.31x, d 2.42x | +1.98%, c 0.98x, d 1.82x | -4.17%, c 1.72x, d 1.05x | -6.99%, c 2.37x, d 0.88x | +1.73%, c 4.70x, d 1.61x |
| MinGW slice at 100 MB | -1.95%, c 2.17x, d 1.08x | paca -9: stalled | paca -8: stalled | -5.97%, c 1.00x, d 1.12x | +1.40%, c 5.93x, d 1.76x |

<details>
<summary>Compression and decompression speed on every data set</summary>

### Every data set: compression speed (MB/s, average)

| Data set | hz ultra | hz max | hz fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | 3.17 | 3.19 | **3.53** | 2.52 | 3.40 | 2.50 | 2.25 | 0.65 |
| enwik8 (paca arena) | 1.91 | 4.12 | 2.42 | **10.04** | 1.84 | 1.34 | 1.27 | 0.57 |
| paca's Train arena, rebuilt | 0.88 | 1.41 | 4.78 | 1.97 | **5.18** | 4.56 | 3.58 | 0.84 |
| paca's Holdout arena, rebuilt | 0.95 | 1.56 | 4.33 | 2.00 | **5.17** | 4.50 | 3.27 | 0.79 |
| Held-out folder without enwik8 | 1.98 | 2.56 | **3.71** | 2.03 | 2.93 | 2.66 | 2.83 | 0.63 |
| Blind set (3 slices of 50 MB) | 2.91 | 3.01 | **3.32** | 2.96 | wrong output | wrong output | 2.36 | 0.73 |
| New slices (2 of 50 MB) | 3.55 | 4.53 | 3.23 | **11.49** | 3.28 | 1.88 | 1.92 | 0.69 |
| MinGW slice at 100 MB | 2.80 | 2.93 | **3.13** | 1.29 | stalled | stalled | 2.94 | 0.53 |

### Every data set: decompression speed (MB/s, average)

| Data set | hz ultra | hz max | hz fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | 81.5 | 103.7 | 693.5 | 67.9 | 495.8 | **699.0** | 96.1 | 353.7 |
| enwik8 (paca arena) | 47.9 | 84.0 | **647.7** | 40.0 | 323.8 | 594.5 | 94.2 | 342.7 |
| paca's Train arena, rebuilt | 80.3 | 81.6 | 376.9 | 121.1 | 375.8 | **475.1** | 70.4 | 224.9 |
| paca's Holdout arena, rebuilt | 81.4 | 81.5 | 386.1 | 92.7 | 367.1 | **476.5** | 68.5 | 221.3 |
| Held-out folder without enwik8 | 82.1 | 87.3 | **505.5** | 69.2 | 334.4 | 498.3 | 87.9 | 294.0 |
| Blind set (3 slices of 50 MB) | 180.5 | 180.3 | **964.1** | 73.6 | wrong output | wrong output | 173.5 | 650.3 |
| New slices (2 of 50 MB) | 107.8 | 107.8 | **747.0** | 44.6 | 410.3 | 713.7 | 122.4 | 465.1 |
| MinGW slice at 100 MB | 94.4 | 94.3 | **528.8** | 87.1 | stalled | stalled | 83.9 | 299.6 |

</details>

Every table with minimum and maximum speeds is in [`results/r5/final.md`](results/r5/final.md), and the per-VM averages and every file's bytes are in [`results/r5/final-detail.md`](results/r5/final-detail.md). The raw rows (one per codec, file, pass and VM) are `results/r5/stats-final5-*.jsonl` and `results/r5/stats-arena5-*.jsonl`, and `bench/r5/final-table.py` turns them into these tables.

### Since round 5

Round 6a changed ultra and max, round 7 sped up fast's decoder (same output) and added turbo. A size does not depend on the run, so this table gives every codec's bytes for today's code: ultra and max from a one-pass size run on 8 December (`results/r5/stats-val8-*` and `stats-valmac8-*`; their Silesia row from the 7 December scorer, `results/r6/scoreall-fb453e7-*.json`), turbo and zstd -3 from the 7 December run plus the two rebuilt Mac arena files on 8 December (`stats-final7-*`, `stats-macz8-*`), the rest as above. Bold: the smallest among the codecs that round-tripped every file (ultra and max differ by one byte on the MinGW slice).

| Data set | hz ultra | hz max | hz fast | hz turbo | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 | zstd -3 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | **42,800,762** | 45,058,907 | 48,761,595 | 65,870,262 | 43,872,026 | 48,882,035 | 50,928,725 | 48,456,004 | 49,564,563 | 66,481,121 |
| enwik8 (paca arena) | **22,427,954** | 23,251,874 | 25,324,081 | 34,783,848 | 22,691,012 | 24,911,168 | 26,931,591 | 24,831,648 | 25,742,001 | 35,576,008 |
| paca's Train arena, rebuilt | 2,892,672 | 2,960,382 | 3,420,634 | 3,895,559 | **2,823,611** | 2,875,301 | 2,961,404 | 3,291,552 | 3,313,373 | 3,945,317 |
| paca's Holdout arena, rebuilt | 3,131,013 | 3,140,090 | 3,615,117 | 4,178,541 | **3,011,453** | 3,061,850 | 3,161,344 | 3,483,912 | 3,498,163 | 4,188,009 |
| Held-out folder without enwik8 | **13,962,177** | 14,001,780 | 16,039,416 | 20,352,578 | 15,351,560 | 15,265,174 | 17,342,599 | 15,121,344 | 15,478,540 | 20,593,107 |
| Blind set (3 slices of 50 MB) | **14,129,720** | 14,865,291 | 16,913,564 | 22,951,750 | 14,931,886 | wrong output | wrong output | 15,482,124 | 15,959,881 | 29,902,938 |
| New slices (2 of 50 MB) | **16,261,969** | 16,808,531 | 18,633,944 | 25,171,187 | 17,628,046 | 18,272,404 | 19,445,600 | 18,072,652 | 18,317,530 | 26,115,204 |
| MinGW slice at 100 MB | 11,992,389 | **11,992,388** | 13,831,859 | 20,377,505 | 12,714,531 | stalled | stalled | 13,258,184 | 13,640,483 | 20,543,138 |

**turbo against zstd -3 on every data set**, both measured in one run on 7 December (every file alone, 3 passes on each of the three VMs, 3 decompress runs per pass); the two rebuilt Mac files of each paca arena were measured the same way on 8 December. Speeds are averages in MB/s.

| Data set | turbo bytes | zstd -3 bytes | Size | Compress, turbo vs zstd -3 | Decompress, turbo vs zstd -3 |
|---|---:|---:|---:|---|---|
| Silesia (paca arena; the climb ran on it) | 65,870,262 | 66,481,121 | -0.92% | 278.6 vs 240.6 (1.16x) | 978.3 vs 726.9 (1.35x) |
| enwik8 (paca arena) | 34,783,848 | 35,576,008 | -2.23% | 207.8 vs 184.8 (1.12x) | 857.1 vs 649.1 (1.32x) |
| paca's Train arena, rebuilt | 3,895,559 | 3,945,317 | -1.26% | 232.4 vs 215.3 (1.08x) | 649.1 vs 437.7 (1.48x) |
| paca's Holdout arena, rebuilt | 4,178,541 | 4,188,009 | -0.23% | 248.6 vs 216.3 (1.15x) | 661.9 vs 440.7 (1.50x) |
| Held-out folder without enwik8 | 20,352,578 | 20,593,107 | -1.17% | 259.4 vs 220.6 (1.18x) | 835.1 vs 606.7 (1.38x) |
| Blind set (3 slices of 50 MB) | 22,951,750 | 29,902,938 | -23.25% | 513.7 vs 383.8 (1.34x) | 1358.8 vs 979.5 (1.39x) |
| New slices (2 of 50 MB) | 25,171,187 | 26,115,204 | -3.61% | 278.1 vs 237.2 (1.17x) | 994.1 vs 756.0 (1.31x) |
| MinGW slice at 100 MB | 20,377,505 | 20,543,138 | -0.81% | 283.6 vs 240.5 (1.18x) | 890.8 vs 735.2 (1.21x) |

In the same 7 December run fast decoded every data set 8 to 14% faster than in the 6 December run, with the same bytes (Silesia 793.4 MB/s against 693.5).

### The 11-domain training data (rounds 6 and 7)

Round 6 built a training set of 95 files (614 MB) in 11 domains from public sources, each file's source and licence listed in `bench/r6/train-spec.json`, and a 101 MB sample of it (63 slices) that every score since measures beside Silesia. Both are seen by the climb, so they show breadth, not generalization; the frozen test set will show that. The table is measured on the sample: ultra's column by the trusted scorer on 7 December (`results/r6/scoreall-fb453e7-ultra.json`), turbo's in the 7 December run.

| Domain | What the training set holds | ultra vs paca -10, size | turbo vs zstd -3: size, compress, decompress |
|---|---|---:|---|
| exe | 17 builds of four programs (Neovim, GitHub CLI, ripgrep, ShellCheck) for Linux, macOS and Windows, x86-64 and ARM64 | -7.3% | -0.5%, 1.13x, 1.38x |
| genomic | FASTA: yeast, fruit fly, M. tuberculosis and B. subtilis genomes; human proteins | -9.1% | -5.3%, 1.07x, 1.43x |
| images | FITS solar images, NIfTI MRI volumes, DICOM CT slices | -3.9% | +0.7%, 1.10x, 1.45x |
| records | FITS tables (SDSS quasars, Legacy Surveys) and a dBase file (TIGER roads) | -14.9% | -0.3%, 1.29x, 1.60x |
| small | JavaScript, TypeScript, WebAssembly, SQL, SQLite, JSON, CSV, HTML and dictionary files | -3.0% | -2.7%, 1.04x, 1.40x |
| source | source tarballs of PostgreSQL, Go, Ruby and Perl | -6.0% | -2.3%, 1.17x, 1.37x |
| structured | GeoJSON, TEI XML (Greek and Latin texts), JSON | -1.9% | -3.0%, 1.04x, 1.42x |
| tabular | CSV: airline on-time records, COVID data, bike-share trips | -32.7% | -6.0%, 1.03x, 1.53x |
| tensors | model weights in FP32, BF16 and FP16 (GPT-2, Qwen2.5, BLOOM, ResNet-50) | -10.5% | +0.0%, 1.10x, 1.47x |
| tensors-q | 4-bit quantized model weights | -3.6% | -0.0%, 1.09x, 1.52x |
| text | Europarl (German, English), C4 web text, News Crawl (French, Hindi) | -2.5% | -2.5%, 1.04x, 1.42x |
| All 11 | | -8.1% | -1.6% |

ultra's round 6 objective, the geometric mean over the domains of each file's size against paca -10's, went from 0.936 (round 5's code) to 0.913 (the unclipped objective.raw). On the full 614 MB training set turbo is 1.75% smaller than zstd -3 in total and at most 0.09% bigger in a domain (images); it compresses 0.996 to 1.34 times as fast as zstd -3 (only the structured domain is slower, by 0.4%) and decompresses 1.37 to 1.52 times as fast.

## Inside the compressors

### ultra

ultra began round 5 as a copy of max, so it shares max's filters, LZ path and range coder (below). What it adds:

- **Container.** Magic "HU", version 6, u64 size, CRC32C, filter description, word-transform description, then a mode byte: one LZ stream; blocks of up to 64 MiB, each LZ or BWT; or (round 6a) typed records.
- **Block choice.** Each block is tried both ways, LZ and BWT: a block of 2 MiB or more on a 1 MiB sample from its middle, a smaller one whole (blocks under 4 KiB stay LZ). Since round 6a the choice weighs bytes against modelled decode time (bytes plus a fixed price per second of decode time, lower for text, from decode-time models fitted on the bench core), so BWT is taken only where its smaller output is worth its slower decoder.
- **Typed records** (round 6a). Tables of fixed-length records are split into typed fields by a dynamic program; each field is coded as byte planes, a delta, a log bucket plus raw bits, or a dictionary index, on a static two-state rANS back end, and kept only if it beats the generic path on a sample.
- **Executables** (round 6a; max has these too). ARM64 branch and address filters (BL, ADRP) next to x86's, x86-64 RIP-relative operands, and every filter's verdict on a sample confirmed on the whole block, so a filter that hides far matches is not taken.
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
- **Parser.** Per block, a price-based DP with a small penalty per sequence and per literal, so it prefers fewer, longer sequences that decode faster. A second pass, priced with the first pass's real code costs, runs only when those costs come out at least 3% below the DP's estimate. The smaller result wins.
- **Sequences.** FSE (tANS) with four interleaved states (literal length, match length, offset, low 3 bits of far offsets) in one backward bitstream. Tables are context-selected, log 5 to 8 (at most 7 for lengths) so they stay in L1, and reusable across blocks.
- **Literals.** One Huffman table (codes up to 11 bits, 4 streams), or up to 4 context tables (up to 9 bits) picked by the previous byte, if 1.5% smaller. The full search for a context plan runs every 8th block; the others refit the last plan.
- **Decode loop.** 128 sequences at a time, with prefetched match sources, 16-byte wild copies (32 bytes per step for long far matches) and the literal bit reader kept in registers. Table entries carry the next table's context bits, so picking a table needs no compares, and the 16-bit image filter decodes four rows at once. On Linux, big input and output buffers use huge pages, which removes most first-touch page faults. Round 7 made decoding about 12% faster with the same output: a static build (start-up counts in every process), the input file mapped instead of copied, the CRC32C in three interleaved chains, FSE tables built without the serial spread walk, and the 16-bit image filters inverted with NEON in four row lanes.
- **Stored mode.** A block is stored raw if coding saves under 32 bytes.

### turbo

turbo began round 7 as a fork of fast, with a new encoder built for speed and a simpler decoder.

- **Container.** Magic "HT", u64 size, CRC32C, then blocks of up to 128 KiB with a 64 MiB window. A block is stored raw when coding does not pay.
- **Parser.** One greedy pass over two hash tables, one keyed on 8 bytes and one on a shorter prefix. Each entry carries 6 bits of the bytes at its position, so most false candidates are rejected without touching the data. Repeat offsets are checked first; a one-byte lazy step catches a better match starting next; the step between probes grows on stretches without matches; a few positions at each end of a match are indexed.
- **Literals.** One Huffman table per block (or the previous block's), 4 interleaved streams; raw or run-length when that is smaller.
- **Sequences.** Literal-length, match-length and offset codes as three interleaved FSE states in one backward bitstream; each table is new, the previous block's, or a single repeated symbol.
- **Decoder.** Bounds-checked. Per block, literals are decoded into a buffer and the sequences are then executed with wild copies into slack space; the input is mapped and big buffers use huge pages.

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

Then `bench/score max .` (or `fast`, `ultra`, `turbo`) from the checkout scores a tree on one VM, `bench/score-all ultra .` scores it on all three and averages, and `bench/ab turbo <treeA> <treeB>` times two trees against each other on one VM, alternating A B B A. Round 5's final tables come from `bench/r5/`: `stats-run.sh` starts the same run on every VM (every file alone, 3 passes, 3 decompress runs each), `stats-fetch.sh` collects it, and `final-table.py` makes the tables; `post-run.sh` runs the fuzz and portability checks. `bench/final/` holds the first submission's final run (its scripts, and `final-summary.py`, which made its tables) and the round 4 checks (`r4-run.sh`, `r4-summary.py`).

## Repository structure

```text
hillzip/
├── ultra/, max/, fast/, turbo/   # the four compressors: src/ and a Makefile that builds build/hz
├── bench/                # the harness: scorers, speed gates (tracks.env), data-set builders, fuzz and x86-64 checks
│   ├── r5/               # round 5 on: multi-VM stats runs and final-table.py
│   ├── r6/               # round 6: training-set spec and builder, sample, overlap check, per-domain baselines
│   ├── final/            # the first submission's final run and the round 4 checks
│   ├── x/, v4/           # more data sets after round 4; the paca v4 check
│   └── issues/, prs/     # reproductions for the paca issues; tests of the fix PRs
├── climb/                # one JSON line per candidate per round: claimed and verified numbers, kept or not
├── prompts.md            # my prompts, the agent's questions and my answers, the decision log
├── prompts/              # agent-written briefs (agents/), workflow scripts and round plans (workflows/)
└── results/              # raw measurements per round and the paca checks; README.md indexes them, r5/ has the final tables
```

## Earlier results

Rounds 1 to 4, the first submission's blind test and the paca checks that followed are in [`results/README.md`](results/README.md), under their old headings: "Against paca", "More data sets, after round 4", "paca v4, pushed after the submission" and "Blind set, per file" (the sections `prompts.md` cites), then "Silesia", "Canterbury, scored the way brotli's authors scored it" and "Held-out set, sizes only". They ran on the earlier 4-core VMs with the code of that time, so for current numbers use the tables above.

The most important of them is the blind test. After round 3, the last round planned before the deadline, the five codecs of that time (max, fast, xz -9e, brotli -11 and paca -9) ran once on 150 MB that no agent or decision had touched: 50 MB slices of Wikipedia (enwik9), the Linux 6.12 source tar and a MinGW-w64 gcc package. It showed that the climb overfit Silesia. max came out 3.0% bigger than xz -9e, though faster both ways, and fast 7.0% bigger than brotli -11, compressing faster but decompressing 16% slower. That result is reported as measured, and no code changed because of it (decision 39 in `prompts.md`).

Brotli's own benchmark, asked about in How I used AI, is there too. Scored the way brotli's authors scored it (the geometric mean of the per-file compression ratios on the 11 Canterbury files), brotli -11 wins with 4.394 against max's 4.326 (round 3 code), though max writes the fewest bytes in total (483,335 against 490,662).

## Limits

- **Tuned on Silesia.** Rounds 1 to 5 climbed on Silesia alone, rounds 6 and 7 on Silesia plus the 101 MB training sample. The other data sets show how much carries over; see [Off Silesia](#off-silesia) and [Results in detail](#results-in-detail).
- **Rounds 4 to 7 came after the blind run.** They were planned after the blind results were in, so the blind-set numbers of the current code are a later measurement, not a blind one. The frozen test set of round 6 is the next blind measurement.
- **One known regression.** Round 6a made ultra 10.8% bigger on one training file, an 8 MiB slice of the Perl 5.40.0 source tarball (1,518,657 bytes against 1,370,369 before): its block chooser samples 1 MiB from the middle of a block and misses repeats farther apart. The fix found then cost 17% of ultra's Silesia compression speed, so it was not merged; wave 6b, running since 8 December, tries a cheaper one.
- **turbo's size lead is thin.** It is 0.9% smaller than zstd -3 on Silesia, and on the training sample's images it is 0.7% bigger (its rule allows 1%). Round 8, running since 8 December, aims at speed rather than size for that reason, and adds a quicker variant aimed at zstd -1.
- **paca's Train and Holdout arenas are rebuilt.** paca's corpus builder collects most files from its author's Mac. Of the 7 files per split, only the generated CSV and tensor files are byte-identical to paca's published checksums. Prose, source code and JSON come from the same builder run on Linux, and the HTML and Mac binary files follow its recipe on Homebrew's public macOS packages. Silesia and enwik8 are paca's exact files.
- **One check traded for speed.** Round 4's decoder speed-up removed a check added in round 3: a malformed fast stream that selects an unused table now decodes to garbage within bounds, which the checksum then rejects.
- **Some earlier measurements were run once.** In the earlier results, each speed on the extra data sets and in the paca v4 check comes from one compress run. Round 5's tables use 9 compress and 27 decompress samples per codec and data set.
- **Speeds come from cloud VMs.** In round 5 one of the three 2-core VMs was faster than the other two for every codec (by 5 to 16% on compression and 2 to 7% on decompression of Silesia), which is why the tables average all three and give the range. Earlier, two 4-core VMs differed by up to about 6% and one drifted 5 to 7% between runs. Compare numbers within one table only; where a table combines runs (the Scoreboard, Off Silesia), each source is labelled.
- **Whole-file compressors.** They read the whole input into memory: no streaming, inputs under 4 GiB, one thread.
- **No stable format.** The stream formats changed every round.
- **Robustness is tested, not proven.** The decoders are bounds-checked and survived thousands of corrupted streams under AddressSanitizer and UndefinedBehaviorSanitizer (5,280 per track in round 5, plus a review of every new decoder path by agents told to find a forged input that breaks it; 9,120 per changed track in rounds 6a and 7, seeded with training files too), but no long-running coverage-guided fuzzer was run.

*This README was written by the main agent from the measurements in `results/`. The decisions it describes are mine: rounds 1 to 4 and the paca checks are logged in `prompts.md`, and from round 5 each round's approved plan is a `prompts/workflows/round-*.args.json` file, the later ones with my request and approval written in.*
