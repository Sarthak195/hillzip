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

## 5. Agent-written briefs for sub-agents

The exact prompts the main agent gave its sub-agents, in full, are in [`prompts/agents/`](prompts/agents/), one file per brief. From round 1 on, the briefs are generated by a workflow script from the jobs I approved. The script and each round's inputs are in [`prompts/workflows/`](prompts/workflows/). Each entry states the model tier and what came back. All of it was written by the agent, not by me.

| Brief | Tier | Outcome |
|---|---|---|
| [01-research.md](prompts/agents/01-research.md): state of the art, corpora, baselines | Sonnet | Report with sources: zstd vs OpenZL, Silesia/enwik numbers, prior LLM-evolved compressors |
| [02-seed.md](prompts/agents/02-seed.md): write the from-scratch seed compressor hz v0 | Sonnet | 55,508,642 bytes on Silesia (ratio 3.82), 3.66 MB/s compress, 107 MB/s decompress. Round-trip and malformed-input checks passed; the main agent re-ran the score itself. |
| [r1-M3-faster-decoder.md](prompts/agents/r1-M3-faster-decoder.md): the M3 sub-agent's own report on its job (faster max decoder, same bytes) | Sonnet | d 101.4 to 130.7 MB/s, stream unchanged. Its three questions for me were asked by the main agent after the round (section 3b) |
| [workflows/round.js](prompts/workflows/round.js) + [round-01.args.json](prompts/workflows/round-01.args.json): the round workflow script that generated every round-1 brief (proposers and integrators) from the approved jobs | Sonnet for all round-1 agents | See section 3b, "Round 1 results" |
