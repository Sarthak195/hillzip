# How this was built with AI (prompt log)

This file is the faithful record of how I (Sarthak) worked with an AI coding agent on this take-home.

- **My prompts** are copied verbatim, typos included.
- **Questions the agent asked me**, and my answers, are verbatim.
- **Briefs the agent wrote for its sub-agents** are included in full and marked as agent-written. They are not my words.
- **Decisions** list who made each one: me, the agent, or the agent after a review step.

Setup: Claude Code in a Windows terminal. The main agent is Claude Opus. Sub-agents are mostly the Sonnet tier, with Opus reserved for the hardest stages; that follows the tiering rules in my global agent instructions. "Ultracode" mode was on, which lets the main agent run multi-agent workflows. Builds and benchmarks run on a Google Cloud ARM VM.

---

## 1. The brief

**Me (2026-12-05):**
> I just finished my interview and am given a take home project
> https://x.com/saksham_sarda/status/2128888078395965801

**What the agent did:**
- x.com refuses automated fetches (HTTP 402). The post text through the fxtwitter API was only "side quest for anyone on the timelime."
- The real brief was the attached image. The agent downloaded and read it: a Slack thread in #random.

> **Shashwat:** github.com/google/brotli better than gzip apparently
> **saksham:** it is
> there is one from facebook that's even far better
> but interestingly I think you can just hill climb a much better compression algorithm using neon now
> because the biggest blocker to having better compression is simply the amount of JIT-style code you have to write for squeezing the last bit
> and agent can do it so you can come up with much more novel compression algorithms

The agent also researched the open terms:
- **"neon":** Google released *Gemini 4 Neon*, a coding-agent model, on 2026-11-18. ARM NEON is the SIMD instruction set on ARM CPUs. Either reading fits.
- **"the one from facebook":** most likely Zstandard; Meta's newer OpenZL is the other candidate.
- **The benchmarks** to measure against.

## 2. Clarifying questions the agent asked me

| Question (agent) | Options offered | My answer |
|---|---|---|
| What deadline were you given? | Within 24 hours / 2-3 days / No deadline stated | **No deadline stated** |
| Which "neon": Gemini 4 Neon (model) or ARM NEON (SIMD)? | Gemini 4 Neon / ARM NEON / Not sure | **Not sure** |
| Which agent should drive the hill-climbing loop? | Claude is fine / Must use Gemini Neon / Both, compare | **Claude (me) is fine** |
| No compiler on the laptop: where to build and benchmark? | WSL Ubuntu / MSYS2 gcc / Rust | **"I have added gcp free tier account"** (my own answer) |

## 3. Mid-course instructions from me

**Me:**
> make a new git repo for this and a new folder and new terminal there too,

The agent created this repo (`hillzip`), opened a terminal tab in it, and moved all project work here.

**Me (forwarding a note from a side agent, then my own words):**
> Here is a note offered by a side agent:
>
> > You should know · Making files smaller than brotli and zstd is easy if the compressor is allowed to be very slow, so "better" also has to cover speed.
> >
> > **A smaller file alone won't prove "better"**
> > * A compressor is judged on two things: **how small** it makes files, and **how fast** it packs and unpacks them.
> > * Some research compressors, such as cmix and paq, already make files much smaller than brotli or zstd. They are also far too slow for real use, so nobody treats them as replacements.
> > * brotli and zstd are popular because they are **small enough and also fast**. A take-home that only wins on size can be dismissed in one question.
> > * **Before the work starts, agree on a speed target** (for example, "unpacks at least 50 MB per second"). Then report size and speed side by side against brotli and zstd.
>
> i cant stick to a target, also i was thinking about something best of both world- good speed and low time and greater compression

**Me:**
> Also it is a "How I use AI" project, so i want u to actually keep in the circle, ask me questions and maintain a prompts.md, they will literally feed my repo to their agent to test my abilities

**Questions the agent asked me after that, and my answers:**

| Question (agent) | Options offered | My answer |
|---|---|---|
| How should "best of both worlds" be proven? "Beats X" = smaller than X **and** at least as fast as X at both packing and unpacking. | Two tracks (max beats xz, fast beats brotli) / Fast track only / Max track only | **Two tracks** |
| How do you want to steer the climb? | After every round / At milestones only / Approve each plan first | **Approve each plan first**: before each round the agent shows me the planned ideas and I edit or approve them |
| Add Gemini 4 Neon as a proposer next to Claude? | Later, if time / Yes, add it now / No, Claude only | **No, Claude only** |

**Me (while round 2 was running):**
> current status?

The agent answered from the workflow's progress journal and git, without interrupting the running agents.

**Me (after approving round 3, before it launched: forwarding a note from a side agent, then my own words):**
> Here is a note offered by a side agent:
>
> > Heads up · The climb keeps any smaller result that stays 3% faster than brotli, so fast's unpacking speed fell from 562 to 407 MB/s this round.
> >
> > **Fast track's speed lead is shrinking**
> > - **The rule we set:** a round keeps any change that makes files smaller, as long as speed stays above a floor. The floor is the competitor's own speed plus 3%.
> > - Nothing rewards staying well above that floor, so each round can trade speed for size until it's barely above it.
> > - **This round, fast's unpacking (decompression) speed fell from 562 to 407 MB/s.** That is the merging agent's measurement, not yet re-checked. The floor is 376, and brotli itself unpacks at 365.
> > - The first fast version had to unpack 1.3x faster than brotli (475 MB/s). Round 2 has already gone below that.
> > - If "good speed" should still be a clear win in the final result, **consider raising the speed floor before approving round 3**.
>
> have we tested against the dataset used by brotli themselves

The agent held round 3 and checked both points: a research workflow on brotli's own benchmark data, and the quiet head-to-head timing that was already running (see section 3b, "Round 2 results").

Its answer on brotli's own data: partly. The brotli authors' 2015 study used Canterbury (11 files, a geometric mean of per-file results), a crawl of 1,285 web pages that was never published, and enwik8. Our held-out set has enwik8, and Canterbury only as one concatenated file. Their 2019 journal paper reportedly used 1 GiB blocks of Mingw, Census and Wikipedia data (only the Mingw use is backed by quoted paper text). None of these are in our sets, and the exact blocks are not published. Silesia appears in none of their sources. The full table, with sources and download links, is in `results/brotli-datasets.json`.

**Me (while those checks ran):**
> go through this one, and test it against ours https://github.com/runablehq/paca

The agent cloned the repository into a separate folder outside this repo, had a review workflow read it, and built and timed it on the same VM with the same harness as our tracks. Its first timing attempt overlapped with a held-out run, because a finish marker left by an aborted first start let the next step begin early. The agent stopped both runs, discarded their numbers and reran everything from one sequential script.

Results, with all seven codecs in one run per corpus (`results/paca/NOTES.md`): paca -9 is within 0.9% of xz -9e's size on Silesia and 0.6% on held-out, and decompresses 3.6 to 5 times faster than xz. It beats our fast track on size (3.7 to 5.1% smaller) and on compression speed. Our max track is still the smallest of all seven codecs on both corpora (4.6% smaller than paca -9 on Silesia, 0.7% on held-out), but paca -9 decompresses 3 to 4 times faster than max. A malformed-input test of 21,600 cases, 9,201 of them past paca's checksums into its block decoders, found no memory error, crash or hang.

**Me (while paca was being timed):**
> u may also run up more VM's to reduce wait time, create another 8 core vm

GCP refused the second 8-core VM, and the agent asked:

| Question | Options | My answer |
|---|---|---|
| GCP caps this project at 12 vCPUs in total, and the bench VM already uses 8, so a second 8-core VM is refused by quota. I've started copying the bench VM's disk, which any second VM needs. How should I add capacity? | 4-core VM now (recommended) / Raise quota, then 8-core / Both / No second VM | **Raise quota, then 8-core** |

Before the agent acted on that answer, I changed it:
> only use 3 4 core vms, honor the 12 core limit

The agent requested no quota increase. It shrank the bench VM from 8 to 4 cores and added two 4-core clones of its disk. The first clone is in Delhi: GCP also caps Axion VMs at 8 vCPUs per region, and the 8-core bench VM still filled Mumbai's 8 at the time. After the shrink, the second clone fit in Mumbai. Before scoring on them, the agent timed our two tracks, xz and brotli on each VM against the 8-core reference (section 4, rows 29 to 31).

## 3b. Round plans I approved

Before each round the agent proposes concrete jobs from the per-file gaps against the competitors. I keep, drop, add or reword jobs, and only then does it launch.

**Round 1** (2026-12-05). The agent showed the seed versus xz file by file: 7.05 MB (14.6%) bigger overall, with the biggest gaps on webster, mozilla, x-ray and nci (42% bigger). It also warned that the seed clears xz's unpack-speed gate by only 1.4%. Jobs offered and my choices:

| Job | Track | What it tries | My decision |
|---|---|---|---|
| M1 Optimal parsing | max | Price-based optimal parsing plus deeper match search | **Run** |
| M2 Matched literals | max | LZMA-style literal coding using the byte at the last match distance, plus position bits | **Run** |
| M3 Faster decoder | max | Same output bytes, faster unpacking, to buy headroom for model gains | **Run** |
| F0 Fast-track seed | fast | New brotli/zstd-class design; must unpack at 1.3x brotli or more before the fast track climbs | **Run** |

| Question (agent) | Options offered | My answer |
|---|---|---|
| Which model should write F0, the fast-track seed? | Opus (recommended by the agent) / Sonnet | **Sonnet** |

**Round 1 results**, verified by the main agent re-running the trusted scorer on `main` (raw JSON in `results/r1/`). Speeds are compress / decompress in MB/s, single-thread CPU time:

| Track | Corpus | Before | After round 1 | Competitor | Verdict |
|---|---|---|---|---|---|
| max | Silesia (climbed on) | 55,508,642 B, 3.36 / 101.4 | **48,280,261 B, 2.44 / 115.2** | xz -9e: 48,456,004 B, 2.21 / 97.1 | Beats xz on all three (size by 0.36%) |
| max | Held-out (never seen) | 47,388,811 B, 1.97 / 94.7 | **39,920,384 B, 1.65 / 106.6** | xz -9e: 39,952,992 B, 1.59 / 90.9 | **Parity on size**: 0.08% smaller in total, but smaller on only 2 of 15 files (the ARM64 binary carries the whole margin). Faster on both speeds. |
| fast | Silesia | none | 59,567,107 B, 3.66 / 561.7 | brotli -11: 49,564,563 B, 0.65 / 365.1 | Faster on both, 20.2% bigger |
| fast | Held-out | none | 50,055,821 B, 2.02 / 424.2 | brotli -11: 41,220,541 B, 0.59 / 349.0 | Faster on both, 21.4% bigger |

What the agents did:
- **M1**, the optimal parser on a new binary-tree match finder, was the big win: -11.4% on its own.
- **M3** made the decoder 29% faster with byte-identical output. Most of that came from forcing conditional-select instructions on ARM with inline assembly; pure C reached only 105 MB/s.
- **M2**, matched literals, gained 1.5%, but alone it failed the decode gate. It fit once M3's speed-up was merged.
- **The integrator** then added a one-byte "short rep" that was not in my plan. Without it the merge (48,679,638 B) would not have beaten xz.
- **The fast seed** cleared its speed target (1.55x brotli's unpack speed) but starts 20% bigger.

The agents' integrator reported 2.59 / 117.5 for max, and the main agent's re-score is the number above. Sizes match exactly, but compress speed moved 6% between two runs of the same build. So the main agent re-timed max against xz on an idle VM: one job at a time, interleaved file by file, fastest of 3 compress and 5 decompress runs (`bench/compare-vm.sh`, raw data in `results/r1/compare-xz-*.jsonl`):

| Corpus | hz max | xz -9e | Speed margin |
|---|---|---|---|
| Silesia | 2.51 / 114.8 MB/s | 2.13 / 93.5 MB/s | +18% compress, +23% decompress; faster on 8/12 and 11/12 files |
| Held-out | 1.76 / 111.6 MB/s | 1.60 / 91.6 MB/s | +10% compress, +22% decompress; faster on 13/15 and 15/15 files |

The main agent also checked safety and portability itself (`results/r1/fuzz.txt`):
- **Fuzzing:** max (ARM assembly path), max (plain-C fallback) and fast were built with AddressSanitizer and UndefinedBehaviorSanitizer and fed 2,100 corrupted streams each: byte flips, truncations, garbage bodies and forged sizes. There were 0 crashes, 0 sanitizer reports and 0 hangs; every case decoded or failed cleanly.
- **Silent corruption:** 85 corrupted max streams and 218 corrupted fast streams decoded without an error. The format has no checksum yet; xz stores a CRC64.
- **Portability:** both tracks build warning-free for x86-64 and round-trip under qemu with identical compressed sizes.

The held-out per-file numbers have now been seen. Round 2 is planned from Silesia only, and a fresh, never-seen set will be fetched once for the final claim.

Correction: when it first reported round 1, the main agent told me the held-out result showed "no overfitting". After checking the per-file numbers it corrected this to "parity on size" (the table above) and told me so.

**After round 1, the agent asked me:**

| Question (agent) | Options offered | My answer |
|---|---|---|
| The merging agent added an idea I had not approved: a one-byte short rep. Without it max is 48.68 MB, above xz. Keep it? | Keep it, logged as unapproved / Revert it | **Keep it, logged as unapproved** |
| M3's decoder uses ARM inline assembly with a plain-C fallback; the agent fuzzed and round-tripped the fallback itself. Keep the asm? (131 vs 105 MB/s decode) | Keep asm + C fallback / Pure C only | **Keep asm + C fallback** |

**Round 2** (2026-12-05), planned from Silesia gaps only. Max is still behind xz on nci (+2.1%), xml (+1.2%) and samba (+0.4%). Fast is 20% bigger than brotli overall and 48% bigger on nci, the same parser weakness max had before M1.

| Job | Track | What it tries | My decision |
|---|---|---|---|
| M4 Faster compressor | max | Same output bytes, faster compression, to make room for deeper search | **Run** |
| M5 Smarter adaptation | max | Two-rate or state-dependent probability adaptation across the model | **Run** |
| M6 Format-aware filters | max | Detect x86 code and records/16-bit samples statistically; BCJ, delta, byte-plane transforms before LZ (xz with its own filters reported too) | **Run** |
| X1 Checksum, both tracks | both | CRC32C of the original data so corruption is detected, like xz's CRC64 | **Run** |
| F1 Optimal parsing | fast | Price-based parsing on a binary-tree match finder, priced by real Huffman costs | **Run** |
| F2 Context-modelled literals | fast | Several literal Huffman tables chosen by the previous byte's class | **Run** |
| F3 tANS for sequences | fast | Fractional-bit tANS instead of Huffman for length and offset codes | **Run** |

**Round 2 results**, verified by the main agent re-running the trusted scorer on `main` (raw JSON in `results/r2/`). Speeds are compress / decompress in MB/s, single-thread CPU time:

| Track | Corpus | After round 1 | After round 2 | Competitor | Verdict |
|---|---|---|---|---|---|
| max | Silesia (climbed on) | 48,280,261 B, 2.44 / 115.2 | **46,612,419 B, 3.49 / 112.8** | xz -9e: 48,456,004 B, 2.21 / 97.1 | 3.8% smaller than xz, faster on both |
| max | Silesia, xz given its best filter per file | | 46,612,419 B | xz -9e plus the best of its x86, ARM64 and delta filters, picked per file: 47,731,192 B | 2.3% smaller; smaller on 8 of 12 files (xz's x86 filter still wins on ooffice, by 0.4%) |
| max | Held-out | 39,920,384 B | 39,908,209 B | xz -9e: 39,952,992 B | **Still parity on size** (0.11% smaller, smaller on 4 of 15 files) |
| fast | Silesia | 59,567,107 B, 3.66 / 561.7 | **51,508,211 B, 2.00 / 429.8** | brotli -11: 49,564,563 B, 0.65 / 365.1 | 3.9% bigger than brotli; now smaller than zstd -19 (52.91 MB) and zstd -22 (52.38 MB) |
| fast | Held-out | 50,055,821 B | 41,706,633 B | brotli -11: 41,220,541 B | 1.2% bigger (smaller on 1 of 15 files) |

The main agent then re-timed both tracks against their competitors on the idle VM, with the same method as round 1: one job at a time, interleaved file by file, fastest of 3 compress and 5 decompress runs (`bench/compare-vm.sh`, raw data in `results/r2/compare-*.jsonl`):

| Pair | Corpus | Size, hz vs competitor | hz (compress / decompress) | Competitor | Speed margin |
|---|---|---|---|---|---|
| max vs xz -9e | Silesia | 46,612,419 vs 48,456,004 bytes (-3.8%); smaller on 9/12 files | 3.58 / 113.5 MB/s | 2.24 / 95.8 MB/s | +60% compress, +18% decompress; faster on 12/12 and 11/12 files |
| max vs xz -9e | Held-out | 39,908,209 vs 39,952,992 bytes (-0.11%); smaller on 4/15 files | 2.56 / 101.4 MB/s | 1.66 / 92.0 MB/s | +54% compress, +10% decompress; faster on 14/15 and 15/15 files |
| fast vs brotli -11 | Silesia | 51,508,211 vs 49,564,563 bytes (+3.9%); smaller on 0/12 files | 2.09 / 431.5 MB/s | 0.66 / 355.8 MB/s | 3.2x compress, +21% decompress; faster on 12/12 and 10/12 files |
| fast vs brotli -11 | Held-out | 41,706,633 vs 41,220,541 bytes (+1.2%); smaller on 1/15 files | 1.47 / 323.6 MB/s | 0.60 / 334.6 MB/s | 2.5x compress, but **3% slower to decompress in total**: faster on 14 of 15 files, slower on enwik8 (302 vs 364 MB/s), which is 62% of the held-out bytes |

Two speed findings. On held-out, max's decompress lead over xz shrank from 22% after round 1 to 10%, while on Silesia it only went from 23% to 18%. And fast does not beat brotli on held-out yet: it is 1.2% bigger and 3% slower to decompress in total.

One size finding matters more than the speeds: max's lead over xz is 3.8% on Silesia but only 0.11% on held-out, where max is smaller on just 4 of 15 files.

What the agents did:
- **M6** (filters) was the big win, about -3.4% in total. An x86 call/jump filter helps ooffice (14% smaller than after round 1); 16-bit sample predictors help the two medical images (mr 23% smaller, x-ray 15%). The filters switch on per 256 KiB block from data statistics.
- **M4** made compression 43% faster with byte-identical output (8 match-finder searches in lockstep, NEON in the parser).
- **M5** (new probability counters) gained only 0.045%, against its estimate of 0.5-1%.
- **X1** added a CRC32C of the original data: 4 bytes per file. The max integrator found that the first combination failed round trips, because the filters rewrite the buffer in place, and moved the checksum before the filters (a combination fix, which the rules allow).
- **F1** (optimal parser) gave -10.5% and **F3** (tANS for sequences) -3.65%. Together with X1, fast shrank 13.5%.
- **F2** (context-modelled literals) worked alone (-1.5%) but pushed decode below the gate once combined (-0.7% at 372.5 MB/s against the 376 gate), so the integrator left it out. It is parked on branch `climb/r2-fast-merge-f2`.

The main agent's own checks:
- **Scope:** nothing outside `max/`, `fast/` and the climb journals changed; `main` holds exactly the two merge branches; the integrators' own commits are the X1 port and its fix.
- **Rules on the VM:** 4 of 7 agents ran `ls /srv` despite the rule "never touch /srv". The permission checker blocked 3; the 4th saw only the folder name, because the held-out folder is readable by root only. No agent opened `results/` or this log. This is why the held-out set is protected by file permissions, not only by instructions.
- **Held-out:** round 2's max gains are content-specific. The filters target x86 code and 16-bit images, and the held-out set has neither, so max moved only 0.03% there. On E.coli (DNA), M5 alone made max 1.8% bigger, while M6's detection correctly stayed off. That diagnosis used the held-out files, so the held-out set is no longer clean: the final claim will use a fresh, never-seen set.
- **Fuzzing:** 4,320 corrupted streams for each of max, max with the plain-C path and fast, with sanitizers: 0 crashes, 0 sanitizer reports, 0 hangs. With the checksum, no corrupted stream decodes to wrong data any more (round 1: 85 + 218). Raw output: `results/r2/fuzz.txt`.
- **Portability:** ARM and x86-64 builds write byte-identical streams for 9 inputs per track (including empty, 1-byte and random data) and decode each other's output, so the NEON, CRC and assembly paths agree with their C fallbacks (`results/r2/cross-arch.txt`).
- **Incompressible data:** max expands random data by 1.5% (fast by 0.04%); xz stores such chunks raw.

**Independent review of round 2** (workflow `prompts/workflows/verify-r2.js`, output in `results/r2/review.json`). Five reviewer sub-agents covered decoder safety in each track, the generic-only rule, integrator scope, and portability and undefined behaviour. Each finding then went to two skeptic sub-agents, one reading the code and one building a test; a stronger judge was on call for split votes but was never needed. No high or medium problems. 8 low-severity findings were confirmed and 2 refuted:
- max accepts junk appended after a valid stream, and an empty stream with a nonzero filter-side length;
- fast: formal C undefined behaviour in the context-table indexing (GCC and Clang compile it as intended), and a context can select a table marked unused, which only the checksum catches;
- the image filter's row-width search stops at 4,096 samples, and a detected width is reused for up to 16 blocks, so a file holding two image widths keeps the first one (3.4% worse on a synthetic test);
- max's 8-lane match search switches off for inputs over 64 MiB (slower, still correct), and a 4 GiB input fails with a misleading "out of memory".

The integrator-scope reviewer confirmed that `main` equals the two merge branches. The generic-only reviewer found no constants tuned to Silesia and tested the filters on synthetic images, audio, float records, RGB and ELF binaries. Four planner sub-agents (per track, one asked for safe gains and one for bold bets) then drafted round-3 menus from Silesia data and the code only (`results/r2/round3-plans.json`).

**After round 2, the agent asked me:**

| Question (agent) | Options offered | My answer |
|---|---|---|
| Round 3, max track (46.61 MB, 3.8% smaller than xz; decompress 113 MB/s against the 100 gate; compress 3.5 MB/s against 2.28). Which jobs should run? The agent's pick: M7 + M8 + M9, with M10 as the bold bet. | M7 Deeper search / M8 Per-file model tuning / M9 Literal context menu / M10 Bold: split + mixer (several allowed) | **M7, M8, M9 and M10** |
| Round 3, fast track (51.51 MB, 3.9% bigger than brotli, smaller than zstd -19 and -22). Both fast planners estimate the four jobs together land at about 49.4-50.0 MB, near brotli's 49.56 MB but not certainly under it. Which jobs should run? | FL Port max's filters / DEC Faster decoder / F2R Re-land context literals / PR Price-faithful parser (several allowed; header diet + bigger blocks and brotli-style tANS literals named as extras via "Other") | **FL, DEC, F2R and PR** |
| The review found no high or medium problems and confirmed 8 low-severity ones; max also makes incompressible data 1.5% bigger. Which robustness jobs should round 3 include? | X2 Fix the 8 findings / X3 Store raw data raw / Neither this round (several allowed) | **X2, X3 and "Neither this round"**, all three ticked |
| Follow-up, because that answer contradicts itself: which did I mean? | Both in round 3 / Both later, before final / X2 now, X3 later | **Both in round 3** |
| How far should the climb go? Each round is about 1-1.5 hours of agent time plus about an hour of the main agent's checks. | Climb while it pays / Round 3, then finalize / Two more rounds | **Climb while it pays**: keep running rounds while a round gains at least 0.5% on a track, then finalize with a fresh test set, a quiet final benchmark and the README |

The agent's follow-up question said round 3 would then have "12 jobs in total". The correct count is 10 jobs, plus the 2 integrators.

**Round 3** (2026-12-05), planned from Silesia data, the review and the four planner menus. Max still trails xz on nci (+2.0%), xml (+0.8%) and samba (+0.4%); fast trails brotli on every file, most on osdb, xml, nci and mr (+5.9% to +6.8%).

| Job | Track | What it tries | My decision |
|---|---|---|---|
| M7 Deeper search | max | Spend spare compress speed: deeper match search, 2-byte matches, a parser that keeps 2 states per position | **Run** |
| M8 Per-file model tuning | max | Try model settings (context bits, adaptation speeds) on samples of each file and store the winner | **Run** |
| M9 Literal context menu | max | Brotli-style literal contexts from the previous 2 bytes, chosen per file | **Run** |
| M10 Bold: split + mixer | max | Split control and literal streams so the decoder runs faster, then spend that speed on mixing 2-3 literal predictors | **Run** |
| FL Port max's filters | fast | max's x86 and 16-bit filters in the fast track | **Run** |
| DEC Faster decoder | fast | Same bytes, profile-led decode speed-up | **Run** |
| F2R Re-land context literals | fast | The parked F2 plus literal prices that know the contexts | **Run** |
| PR Price-faithful parser | fast | The parser prices the real context-selected codes | **Run** |
| X2 Fix the 8 findings | both | The review's 8 low-severity issues | **Run** |
| X3 Store raw data raw | both | Store incompressible chunks uncompressed, as xz does | **Run** |

Offered but not chosen: header diet + bigger blocks and brotli-style tANS literals (fast). Not offered by the agent, which judged them smaller or riskier: more rep slots and free-in-decode control contexts, a sample-block coder for 16-bit images and dual-rate literal probabilities (max); a richer offset model and rep extensions (fast). All of them are in `results/r2/round3-plans.json`.

## 4. Decision log

| # | Decision | Made by | Why |
|---|---|---|---|
| 1 | Climb with Claude agents; keep the harness model-agnostic so another model (e.g. Gemini Neon) can be a proposer | Me | My answer in section 2 |
| 2 | Benchmark on a GCP **c4a-standard-8** (Google Axion, ARM Neoverse-V2, NEON + SVE), not my laptop | Me (GCP), agent (machine type) | "neon" was ambiguous. An ARM box covers the SIMD reading, and a dedicated VM gives quieter timings than a laptop running agents. |
| 3 | Climb corpus: **Silesia** (12 files, 211.9 MB, the standard benchmark) | Agent | It is mixed text, binaries, images and databases, and it is the corpus published tables use. |
| 4 | **Held-out corpus** the climbing agents never see: enwik8, Canterbury, JS/CSS/HTML/JSON web files, a CSV, an ARM64 binary | Agent | Hill-climbing overfits. Headline numbers must come from data the climb never touched. |
| 5 | Every candidate goes through one script (`bench/score`): build on the VM, byte-exact round-trip of every file, sizes and CPU-time speeds as JSON. Agents only relay its numbers. | Agent | An agent cannot report a number the script did not produce. |
| 6 | Started from a from-scratch seed (LZ77 + adaptive binary range coder), not a fork of an existing compressor | Agent | The climb should show the agent finding the gains, starting from a clean baseline. |
| 7 | Count speed, not only size, and use no invented target: gate each candidate on the competitors' own measured speeds | Me ("best of both worlds", no fixed target), agent plus a reviewer model (the gating rule) | A size-only win can be dismissed in one question. "Beats X" will mean smaller **and** at least as fast as X at both compressing and decompressing. |
| 8 | Harness fixes before any speed claim: microsecond CPU timer with repeats, baselines built from source with the same compiler and flags, a trusted copy of the scorer that candidates cannot edit | Agent, after the reviewer model found the flaws | The first harness had a 10 ms timer, floors that never reached the VM, and candidate-shipped scoring scripts. |
| 9 | Two tracks. **max**: from the current seed; must beat xz -9e on size and both speeds. **fast**: a new fast-decode seed; must beat brotli -11 on size and both speeds. Stretch: xz's size at brotli's speed. | Me | Agent proposed; I picked the two-track option |
| 10 | I approve each round's plan before it runs | Me | Keeps the direction of the search in my hands; the agents implement and measure |
| 11 | Claude agents only, no Gemini 4 Neon proposer | Me | Simpler; the harness stays model-agnostic |
| 12 | Gates from the from-source baselines (same timer as hz) plus a 3% noise margin: max must pack at 2.28 MB/s or faster and unpack at 100 MB/s or faster (xz 5.8.5 -9e: 2.21 / 97.1); fast must pack at 0.67 MB/s or faster and unpack at 376 MB/s or faster (brotli 1.2.1 -q11: 0.65 / 365) | Agent | Re-measuring with the microsecond timer showed the first 10 ms timer had overstated brotli's and zstd's unpack speed by 15-35% |
| 13 | Round 1 runs all four proposed jobs; F0 uses Sonnet, not the Opus the agent recommended | Me | See section 3b |
| 14 | Round 1, max track: the integrator sub-agent merged M1 (optimal parser) and M3 (fast decoder). It then **ported** M2 (matched literals, an approved job) onto M1's new parser, which counts as combining. M2 itself introduced the stream format change (HZ_VERSION 1, a 2-byte parameter prefix). The integrator also added one idea of its own that was **not in the plan I approved**: a one-byte "short rep" match (commit 9ba79ea). Result: 48,280,261 bytes (xz -9e: 48,456,004). Without the short rep the merge was 48,679,638 bytes, still bigger than xz. | Agent (round-1 integrator sub-agent, inside the workflow, no channel to me) | Each step was re-scored by `bench/score`. The main agent found the unapproved addition by listing the integrator's own commits, and asked me afterwards (section 3b) |
| 15 | Round 1, fast track: the integrator sub-agent merged F0 (the seed), the only candidate. Re-scored at 59,567,107 bytes, 3.67 MB/s pack, 566 MB/s unpack: clears both speed gates and the 475 MB/s seed target, but is 20% bigger than brotli -11 (49,564,563) | Agent (round-1 integrator sub-agent) | Per the approved plan |
| 16 | From round 2, sub-agents may not edit this log or `prompts/`. They return open questions in their result, and the main agent asks me and records the answers. Integrators may only combine approved jobs; their own ideas come back as suggestions for my next plan. | Agent | In round 1, sub-agents wrote rows here in my first-person voice and one integrator shipped an idea I had not approved. Both break this log's promise that my words are mine and my decisions are mine. |
| 17 | Keep the integrator's unapproved short rep, recorded as unapproved; keep the ARM inline assembly with its tested C fallback | Me | See section 3b |
| 18 | Round 2 runs all seven proposed jobs. X1 is a feature, not a size gain: integrators may merge it if it passes the gates and grows the output by at most 4 bytes per file | Me (jobs), agent (the X1 acceptance allowance) | A checksum always costs a few bytes, so the normal "smaller or faster" rule would reject it |
| 19 | Before launching round 2, the main agent found a bug in its own integrator brief (`git checkout <branch> -- <dir>` would have silently reverted the other merged jobs), fixed it (commit 0243f2e), launched the committed script and checked that the workflow tool's saved copy was byte-identical | Agent | The workflow tool only loads script files from its own working folder, so the script is passed inline and then compared |
| 20 | Round 2, max: the integrator merged M6, M4, M5 and X1, and moved the checksum before the in-place filters | Agent (round-2 max integrator) | All four re-scored ok; the move was needed for X1 and M6 to work together |
| 21 | Round 2, fast: the integrator merged F1, F3 and X1 and left F2 out | Agent (round-2 fast integrator) | F2 on top of F1+F3 was -0.7% but decoded at 379 MB/s, and at 372.5 MB/s with X1, below the 376 gate |
| 22 | After round 2, a review workflow (5 reviewers, 2 skeptics per finding, a judge on call for split votes) checked decoder safety, the generic-only rule, integrator scope and portability, and 4 planners drafted round-3 options from Silesia data only | Agent | Independent checks before I choose the next round |
| 23 | Round 3 runs all ten offered jobs: M7, M8, M9, M10, FL, DEC, F2R, PR, X2 and X3 | Me | See section 3b |
| 24 | Climb while it pays: keep running rounds while a round gains at least 0.5% on a track; then a fresh, never-seen test set, a quiet final benchmark and the README | Me | See section 3b |
| 25 | Round-3 rules added by the agent: (a) a decode-speed enabler may be kept if it is at most 0.01% bigger and at least 10% faster to decompress; (b) per-job speed budgets and a suggested merge order for the integrators; (c) Opus for M10 and the max integrator, Sonnet for the other ten agents; (d) sub-agents may not even open this log, `prompts/` or `results/` | Agent | (a) M10's stream split costs a few bytes of framing, and the old rule rejected any growth even for a 10% faster decoder; (b) ten jobs spend the same compress and decode headroom; (c) M10 is the hardest job, and the max merge combines three changes to the same literal model; (d) these files hold held-out numbers |
| 26 | To test paca, the agent built it from commit 7253b5b with a local patch, because it does not build on Linux as published: `compiler/arm64_emit.c` includes macOS-only headers. It used clang with `-D_GNU_SOURCE` rather than paca's default `cc` (gcc), because the clang build decompressed 13 to 19% faster in total on five Silesia files at the same compression speed. paca's Apple-only JIT is off on Linux, so it runs its plain-C decode loops | Agent | Give paca its fastest working Linux build. The patch and build notes are in `results/paca/` |
| 27 | Every run of paca code (both head-to-heads and the malformed-input test) runs as a separate VM user without sudo, and the held-out copy sits in that user's private home only while it is used | Agent | Third-party code never gets root rights, and the climbing agents' VM account cannot read held-out data |
| 28 | paca's malformed-input test adds a second family of cases that recompute paca's two checksums after each mutation | Agent | paca checks a CRC32C of the whole compressed stream before decoding, so plain mutations never reach its block decoders. The review found that paca's own corruption tests stop at that check too |
| 29 | Three 4-core VMs (c4a-standard-4), 12 vCPUs in all, which is the project's cap, and no quota increase. The bench VM shrank from 8 to 4 cores, and two clones of its disk were added, one in Delhi because GCP caps Axion VMs at 8 vCPUs per region | Me (three 4-core VMs within the 12-core cap), agent (placement) | My message in section 3 |
| 30 | `bench/score` measures on whichever VM is free and holds that VM alone while it measures, with an exclusive lock on the scorer's directory there. Agents' ad-hoc tests take the same lock shared, so they never run during a measurement | Agent | A measurement must not share its VM with another measurement or a build. A lock file in /tmp does not work across the two VM users, because Ubuntu blocks opening another user's file there |
| 31 | Each round's integrator does all its scoring on one fixed VM (the bench VM, the closest to the 8-core reference), and first re-scores main there to get the current best's speeds | Agent | The VMs differ by more than the 3% gate margin. Timing the round-2 code, xz -9e and brotli -11 on each against the 8-core reference: the Delhi VM was 2 to 6% faster and the Mumbai clone within 2.5%. The shrunk bench VM was 2 to 8% slower twice in a row, then within 2% after a stop and start, which lets GCP place it on another host. Comparisons on one machine keep the accept and reject decisions fair |
| 32 | paca's malformed-input test gained a positive control: the same sanitizer flags must catch a planted heap overflow, or the test stops. It also prints how many cases the checksum repair was applied to | Agent | The first run of the checksum-repairing family silently skipped the repair, because a shell check (`ls \| grep -q`) failed under pipefail. All 10,708 such cases that did not decode correctly were then rejected at the checksum, which is how the agent noticed. The rerun applied the repair to all 10,800 |
| 33 | paca's head-to-heads were rerun with all seven codecs in one run per corpus: our two tracks, paca at -9, -6 and -3, xz -9e and brotli -11 | Agent | In the first paca run, our own unchanged binaries timed 5 to 7% slower on held-out data than in the round-2 run on the same VM. Putting xz and brotli rows from the round-2 run next to paca's would have understated paca's speeds |
| 34 | The VMs' scheduled package downloads and upgrades, and their other maintenance timers, are off while the climb runs | Agent | An unattended upgrade could change the compiler or libc in the middle of a round, and a background job on a 4-core VM competes with a 4-job measurement. To be switched back on when the VMs are kept for anything else |
| 35 | Before round 3, the agent had two reviewers check the three-VM scorer and the round prompts, and fixed or mitigated all 12 distinct findings in one round: commit the scorer before launch; a wall-clock wait cap that returns a "busy" result (not a measurement) instead of letting a call hit the agents' 10-minute command limit; a clear error when no VM is reachable; the lock kept out of the candidate's processes; the integrator's fixed VM named in every step, with a rule to stop rather than switch VMs; the exact form for ad-hoc VM commands, capped at 2 minutes; and an install script that reports any VM it could not update. Known limits: a long ad-hoc command can still delay a measurement (it is capped at 2 minutes, not prevented); a measurement whose caller is killed runs on and holds its VM until it ends; waiting calls poll the VMs every 20 to 39 s | Agent | The scorer is what every claim rests on. The fixes were tested on a busy VM, an unreachable host and a real run |
| 36 | Before wrap-up, the agent checked who could have seen the held-out set. No climbing agent opened `bench/corpora-vm.sh`, which names the held-out files and their download URLs, or fetched a held-out file: they saw its name in directory listings only. Round-1 agents did read prompts.md, which then described the held-out set's make-up (enwik8, Canterbury, web files, a CSV, an ARM64 binary). Per-file held-out results (names, sizes and timings, not the data) sat in the VM account the agents use; no agent transcript mentions them, and they are now root-only | Agent | The held-out data stayed root-only throughout, but which files it holds was not secret, and it was used once to diagnose a regression. That is why the agent recommends a fresh test set for the final claim |

## 5. Agent-written briefs for sub-agents

The exact prompts the main agent gave its sub-agents, in full, are in [`prompts/agents/`](prompts/agents/), one file per brief. From round 1 on, the briefs are generated by a workflow script from the jobs I approved. The script and each round's inputs are in [`prompts/workflows/`](prompts/workflows/). Each entry states the model tier and what came back. All of it was written by the agent, not by me.

| Brief | Tier | Outcome |
|---|---|---|
| [01-research.md](prompts/agents/01-research.md): state of the art, corpora, baselines | Sonnet | Report with sources: zstd vs OpenZL, Silesia/enwik numbers, prior LLM-evolved compressors |
| [02-seed.md](prompts/agents/02-seed.md): write the from-scratch seed compressor hz v0 | Sonnet | 55,508,642 bytes on Silesia (ratio 3.82), 3.66 MB/s compress, 107 MB/s decompress. Round-trip and malformed-input checks passed; the main agent re-ran the score itself. |
| [r1-M3-faster-decoder.md](prompts/agents/r1-M3-faster-decoder.md): the M3 sub-agent's own report on its job (faster max decoder, same bytes) | Sonnet | d 101.4 to 130.7 MB/s, stream unchanged. Its three questions for me were asked by the main agent after the round (section 3b) |
| [workflows/round.js](prompts/workflows/round.js) + [round-01.args.json](prompts/workflows/round-01.args.json): the round workflow script that generates every round's briefs (proposers and integrators) from the approved jobs; its changes between rounds are in git history | Sonnet for all round-1 agents | See section 3b, "Round 1 results" |
| [round-02.args.json](prompts/workflows/round-02.args.json): the round-2 jobs as I approved them, with the per-file tables the agents saw | Sonnet for all round-2 agents | See section 3b, "Round 2 results" |
| [verify-r2.js](prompts/workflows/verify-r2.js) + [verify-r2.args.json](prompts/workflows/verify-r2.args.json): the round-2 review and the round-3 planners | Opus for the two decoder-safety reviewers and for the judge (never needed); Sonnet for the rest | 8 low-severity findings confirmed, 2 refuted, none high or medium; 4 planner menus (`results/r2/review.json`, `results/r2/round3-plans.json`) |
| [round-03.args.json](prompts/workflows/round-03.args.json): the round-3 jobs as I approved them, with the agent's speed budgets and merge-order notes for the integrators | Opus for M10 and the max integrator; Sonnet for the rest | Not launched yet: held after my questions in section 3 |
| [brotli-datasets.js](prompts/workflows/brotli-datasets.js): which data sets brotli's own authors benchmarked on, each claim checked against its source and each data set's availability | Sonnet for all 33 agents (4 researchers, 28 verifiers, 1 synthesis) | `results/brotli-datasets.json`; the answer is in section 3 |
| [paca-review.js](prompts/workflows/paca-review.js): read runablehq/paca subsystem by subsystem, 2 skeptics per concern, a judge on split votes or high-severity concerns, then a report and a VM test plan | Sonnet for 7 readers, 24 skeptics and the synthesis; Opus for 11 judges (a quarter of the agents, more than the one-in-five the agent aims for; the judge cap was set too high) | `results/paca/review.json`; summary in section 3 |
| [review-multivm-scorer.js](prompts/workflows/review-multivm-scorer.js): before round 3, a review of the three-VM scorer, its install script and the round prompts by two reviewers with different lenses (concurrency and failure modes; trust boundary and agent instructions) | Sonnet for both | 12 distinct findings, all fixed or mitigated in one round (decision 35, with its known limits). The most serious: uncommitted scorer changes would have been invisible to the agents' worktrees |
