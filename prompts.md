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

Around that question I also asked a side question with `/btw` (14:32 IST; see the note after my last prompt):
> /btw why is quota 12 core

The record's answer is in the agent's question above: GCP caps the project at 12 vCPUs in total and Axion VMs at 8 per region.

Before the agent acted on that answer, I changed it:
> only use 3 4 core vms, honor the 12 core limit

The agent requested no quota increase. It shrank the bench VM from 8 to 4 cores and added two 4-core clones of its disk. The first clone is in Delhi: GCP also caps Axion VMs at 8 vCPUs per region, and the 8-core bench VM still filled Mumbai's 8 at the time. After the shrink, the second clone fit in Mumbai. Before scoring on them, the agent timed our two tracks, xz and brotli on each VM against the 8-core reference (section 4, rows 29 to 31).

**Me (after the paca results were in):**
> try to start wrap up

Round 3 was approved but had not started. The agent asked:

| Question | Options | My answer |
|---|---|---|
| You asked to start wrapping up. Round 3 (10 jobs) is approved but has not launched. With today's code, max beats xz -9e on size (3.8% on Silesia, only 0.1% on held-out) and on both speeds. Fast beats brotli -11 on both speeds but is 3.9% BIGGER on Silesia (1.2% on held-out), so fast's size goal is not met. What should happen before the write-up? | Wrap up now (Recommended): Skip round 3. The final code is today's code, and fast's size goal is reported as missed. Still to do: the fresh-data benchmark, README, prompts.md, then stop the VMs. About 1.5 hours. / One fast-track round first: Run only the 4 approved fast jobs (FL filters, DEC decoder, F2R context literals, PR parser) at the current speed floors, to try to close fast's 3.9% size gap. Adds about 2 hours; round 2 took 1 hour to climb plus 40 minutes to check. / Full round 3 first: Run all 10 approved jobs as planned, then wrap up. Adds about 2.5 to 3 hours. | **Full round 3 first** |
| Which data should back the final claim? The held-out files were never readable by agents, but the list of them was, and the main agent used held-out results once to diagnose a regression. | Fresh set, picked now (Recommended): About 100 MB no agent or decision has touched, checksummed before any codec runs: 50 MB of Wikipedia from enwik9 (after enwik8; brotli's authors used Wikipedia), a MinGW-w64 toolchain package (they used Mingw) and a slice of Linux kernel source. Plus Canterbury per file, their 2015 method, labelled not blind. / Canterbury per file only: Answers 'brotli's own dataset' directly, scored their way (geometric mean over the 11 files). No fresh set; not blind, because the same bytes are in held-out. / No new data: Report Silesia and held-out only, with the caveats written out. | **Fresh set, picked now (Recommended)** |

**Me (while the agent was preparing round 3):**
> Submission is 8 pm today

Run as planned, round 3 needed 2.5 to 3 hours plus the checks, which would have ended too close to 20:00. The agent kept all ten jobs and time-boxed them (decision 38). It built the fresh set before any code ran on it (decision 37), with each part 50 MB, so the set is 150 MB, not the "about 100 MB" its option said.

**Me (after interrupting the agent and switching the main session to Opus 5.5 at maximum effort):**
> resume working

**Me (while round 3's integrators ran):**
> try formulating and designing the github repo as well rn
> current status of project?

The agent reported the round's status and proposed a repo design (name, description, topics and a README outline), then asked:

| Question | Options | My answer |
|---|---|---|
| Who should be able to see the hillzip GitHub repo (account Sarthak195)? | Public (Recommended): Anyone with the link can read it; simplest to submit as a take-home link. / Private, invite reviewers: Only you and people you add as collaborators can see it; you send invites to Runable. | **Public (Recommended)** |
| What should be pushed to the hillzip repo? The climb/*.jsonl journals cite commits on the 29 climb/* job branches. | main + climb/* (Recommended): All 30 branches: reviewers can open any job's branch and check the commits the journals cite. / main only: One clean branch; the cited job commits that were merged are still in main's history, the rejected ones are not. | **main + climb/* (Recommended)** |
| Which license should the repo carry? | MIT (Recommended): Short permissive license; anyone can reuse the code with attribution. / No license: All rights reserved by default; people can read it but not legally reuse it. | **No license** |

**Me (while the final checks ran):**
> try to finish off faster, also current benchmarkresults?

With everything committed, the agent asked (my email address is elided here):

| Question | Options | My answer |
|---|---|---|
| Everything is committed (README with the final results, prompts.md, results). Publish now? This creates the public repo Sarthak195/hillzip and pushes main plus the 29 climb/* branches. Note: all 146 commits carry your git email [elided], which becomes publicly visible. Hiding it would mean rewriting every commit, which changes the commit IDs that the climb journals cite. | Publish now (Recommended): Create the public repo, push main + climb/*, set description and topics, then stop the 3 VMs (stop only, no deletes). / I'll review first: Nothing is pushed yet; you read README.md and prompts.md locally and tell me when to publish. | **I'll review first** |

**Me (while reviewing):**
> final verdict?

> tables?

> so, all in all explain the final result to make it easier to understand

The agent answered each in the chat. Its verdict: max is a real result (about xz -9e's size while faster than xz both ways on Silesia and the blind set); fast beats brotli -11 only on the corpus it was tuned on; the process and the paca bug are the strongest parts. It then showed the result tables (the README's) and a plain-language summary.

**Me:**
> publish

The plan the agent had stated: create the public repo, push main and the 29 climb/* branches, set the description and topics, then stop the three VMs (stop only, nothing deleted).

**Me (after the repo was published):**
> what was the comparison against paca

The agent answered with paca's sizes on all four data sets, its speeds and its robustness results, and pushed a correction to the README: paca stores a CRC32C of the original data but never checks it.

**Me:**
> I wanted to beat paca, can we do that

The agent answered that beating paca -9 on size and both speeds was out of reach before 20:00: max's bit-by-bit decoder is about 4 times slower by design, and round 3's own data showed that fast's versions that decode as fast as paca were bigger than paca. It asked:

| Question | Options | My answer |
|---|---|---|
| Beating paca -9 on size AND both speeds isn't reachable before 20:00 (max decodes 4.4x slower by design; fast would need 2.3x faster packing and 24% faster unpacking without growing). What should I do with the remaining time? | Add a 'vs paca' section (Recommended): About 10 minutes: an honest README paragraph: max beats paca on size on every data set and never corrupted data; paca wins on speed. Push it. / Try one round aimed at paca: Restart the 3 VMs, run a 60-minute round on fast (faster packing and unpacking at paca's size), merge by about 19:15. Silesia-only result (the blind set is used up); it may not land. / Leave it as is: No changes; the repo stays as published. | **Try one round aimed at paca** |

While round 4 was being set up, I asked on the side (17:53 IST):
> /btw do we beat brotli at everything atleast?

The record's answer is in the README's Results: on Silesia fast beats brotli -11 on size and both speeds; on the blind set it is faster both ways but bigger.

After round 4 and its checks (section 3b), the agent asked before pushing again:

| Question | Options | My answer |
|---|---|---|
| Round 4 is committed locally: fast is now smaller than paca -9 and decompresses faster, on Silesia and on the blind set (paca still compresses 1.4-1.8x faster). The secret scan of the new commits is clean. Push the update to github.com/Sarthak195/hillzip (12 new commits on main plus the 5 climb/r4-* branches), then stop the 3 VMs? | Push and stop VMs (Recommended): Update the public repo with round 4, then turn the VMs' update timers back on and stop them (stop only, nothing deleted). / Push, keep VMs running: Update the public repo; the 3 VMs stay up for more work. / Don't push: Keep round 4 local only; the public repo stays at the earlier version. | **Push and stop VMs (Recommended)** |

**Me (after the round-4 push):**
> push to github

Everything was already on GitHub (all 35 branches matched), so the agent logged this message and pushed that commit.

**Me (after that push, 40 minutes before the deadline):**
> add in more datasets to test all, and retest the proposed algos, might get a different result now, maybe paca doesnt corrupts files now, try to mimic paca's dataset too

The agent asked no questions, given the time left, and ran one more measurement pass on the three VMs with no code change (section 3b, "Extra data sets"). The pass covered:
- paca's newest upstream commit, built the same way as the old one, on the blind MinGW slice;
- the data paca benchmarks itself on: Silesia, enwik8, and the corpus its own `corpora/build_corpus.py` builds;
- the held-out folder, head to head;
- three new 50 MB slices cut like the blind set, at other offsets.

While that pass ran, I asked two more side questions (19:09 and 19:15 IST):
> /btw tell me why paca failed once

> /btw current comparison wrt brotli

The README answers both: "paca -9 corrupted the MinGW slice without an error" (in "Blind set, per file") and the Results and "More data sets" sections.

**Me (during the same pass):**
> add in all 3 btw questions in prompts.md

Claude Code answers a `/btw` question beside the main conversation, so the agent doing the work never saw these questions, and they are not in the session transcript. The agent found them in Claude Code's local prompt history: four from this session, not three, plus an empty `/btw` at 19:18. It logged all four above, each where it was asked, with its time. Their answers were not in the transcript either, so only the questions are logged, each with a pointer to where the record answers it.

After the pass, the agent asked before pushing:

| Question | Options | My answer |
|---|---|---|
| Extra-data pass and the /btw log are committed locally as 417068f (README section 'More data sets, after round 4', results/x/, bench/x/, prompts.md with the 4 /btw questions and decisions 48-52). Secret scan is clean and all 3 VMs are stopped. Push this commit to github.com/Sarthak195/hillzip main? | Push now (recommended) / I'll review first | **Push now** |

**Me (22:46 IST, after the submission deadline):**
> paca seems to have an update, check that

The agent found paca's commit d49c133 ("PACA v4: 100% 4-Arena Pareto Sweep"), pushed at 19:35 IST, minutes after the extra-data pass had tested 93e6b64. v4 adds levels -1 to -10 and four new engines, and its README puts paca -10 at 43,872,026 bytes on Silesia, 4.9% under max. The agent started a read-only review of the v4 code (section 5) and tried to restart the three VMs, but Claude Code's permission check blocked the restart. It asked:

| Question | Options | My answer |
|---|---|---|
| paca pushed v4 (d49c133, 19:35 IST, after our last check of 93e6b64). It adds levels -1 to -10 and claims paca -10 is about 5% smaller than our max on Silesia. A read-only code review is running now. Measuring it needs the 3 stopped bench VMs, and my attempt to start them was blocked by the permission check. What should I do? | Full check on VMs (Recommended): Start the 3 VMs (start only, nothing deleted), build v4 as hzext, and benchmark levels -1/-8/-9/-10 against hz-max, hz-fast, xz -9e and brotli -11 on Silesia, held-out, enwik8, the blind set and the new slices. Then recheck the MinGW corruption, sanitizer-fuzz the new decoders, and stop the VMs. About 1.5 to 2 hours. / Benchmarks only, no fuzz: Same VM benchmarks and MinGW recheck, without the sanitizer fuzz of the new decoders. About 1 hour. / Code review only: Don't touch the VMs. Report what the static review finds (integrity checks, MinGW bug cause, Linux build/JIT, fairness) and v4's own published numbers. | **Full check on VMs (Recommended)** |

After the check (section 3b, "paca v4 check"), the agent asked before pushing:

| Question | Options | My answer |
|---|---|---|
| The paca v4 check is committed locally as 2 commits on main (5ab867f, dca6d86): a new README section 'paca v4, pushed after the submission', results/v4/, bench/v4/, prompts.md with your prompt and decisions 53-61, and a dated JIT correction in results/paca/NOTES.md. The secret scan is clean, and all 3 VMs are stopped (not deleted). Push to github.com/Sarthak195/hillzip? | Push now (Recommended): Log this question and your answer in prompts.md, commit, then push main to the public repo. The public README then shows that v4 -10 beats max on size, and the one-line cause of paca's MinGW bug. / I'll review first: Leave the commits local. You read the README section and results/v4/summary.md, then tell me what to change or to push. / Don't push: Keep the v4 check local only. The public repo stays at the pre-v4 version. | **Push now (Recommended)** |

**Me (6 Dec, after the v4 check was pushed):**
> raise multiple issues in paca regarding this along with process to recreate those issues

The agent checked that paca had no newer commit and no open issues, then wrote one script (bench/issues/verify-repros.sh) to run every proposed reproduction from a fresh clone, as hzext, before posting. Starting the VM was blocked by the permission check again, so it asked:

| Question | Options | My answer |
|---|---|---|
| Before posting the paca issues, can I start the bench VM hillzip-bench (stopped now) to run each issue's reproduction steps exactly as written? It would build from a fresh clone of runablehq/paca at d49c133 as user hzext. That takes about 30 to 45 min, and I stop the VM afterwards (stop, not delete). The issues: (1) x86 filter corrupts output and can hang the encoder, (2) the decoder never checks the original-data CRC, (3) the default gcc build fails on Linux aarch64, (4) UBSan reports on valid input, (5) the holdout gain comes almost all from two generated files, (6) make test-c always prints PASS. | Start, verify, stop (Recommended): Start hillzip-bench, run bench/issues/verify-repros.sh as hzext, stop the VM, then post issues whose steps were confirmed / Post without re-running: Skip the VM and post using the evidence we already have; the steps as written in the issues would not have been run end to end | **Start, verify, stop (Recommended)** |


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

**Round 3 results**, verified by the main agent re-running the trusted scorer on `main` on the integrators' VMs (raw JSON in `results/r3/`). Speeds are compress / decompress in MB/s, single-thread CPU time:

| Track | Corpus | After round 2 | After round 3 | Competitor | Verdict |
|---|---|---|---|---|---|
| max | Silesia (climbed on) | 46,612,419 B, 3.49 / 112.8 | **46,108,996 B, 2.77 / 109.3** (hzb) | xz -9e: 48,456,004 B, gates 2.28 / 100 | 4.8% smaller than xz, clears both gates |
| max | Held-out (sizes only) | 39,908,209 B | 39,566,796 B | xz -9e: 39,952,992 B | 0.97% smaller, on 14 of 15 files (E.coli is 0.1% bigger) |
| fast | Silesia | 51,508,211 B, 2.00 / 429.8 | **48,560,452 B, 1.46 / 402.3** (hzb3) | brotli -11: 49,564,563 B, gates 0.67 / 376.1 | 2.0% smaller than brotli, clears both gates |
| fast | Held-out (sizes only) | 41,706,633 B | 40,999,790 B | brotli -11: 41,220,541 B | 0.54% smaller in total, only because enwik8 is 2.2% smaller; bigger on the other 14 files |

What the agents did (their own claims, from their branches; the integrators re-scored every claim before merging):
- **FL** (fast: port max's filters) gave -4.3% alone (51,508,211 to 49,304,461 bytes), enough on its own to put fast under brotli -11's 49,564,563. The gains are on the x86 code and the two 16-bit images (mr -22%, x-ray -24%, ooffice -14%); decoding got about 0.3% slower.
- **PR** (fast: a parser that prices the real context-selected codes) gave -1.54%, three times the planners' estimate, at 14% slower compression. Decoding measured 5.6% slower, although only the encoder changed: the parser now picks a different mix of tokens.
- **DEC** (fast: faster decoder, same bytes) made decoding 15.6% faster (429.8 to 497.0 MB/s) by decoding sequences in chunks of 128 and prefetching match sources. Its profile showed the serial chain of table lookups is most of the time; the output write, the CRC and page faults are under 10%.
- **F2R** (fast: context-modelled literals, parked in round 2) reached -0.98% but decoded at 345 to 371 MB/s, under the 376 gate. Its lite variant (at most 4 tables) gave -0.61% at 384.5 MB/s.
- **M9** (max: literal context chosen per file from a menu) gave -0.82%, with decoding 4% slower (over its 3% budget, well above the gate).
- **M8** (max: per-file tuning of the context bits and adaptation speeds) gave -0.53%, with compression 7% slower and decoding unchanged.
- **M7** (max: deeper match search) gave only -0.10% (search depth 32 to 128), against the planners' 0.4%. Length-2 matches made files bigger, and a two-state parser would not fit the compress budget.
- **M10** (max, the bold bet: split the stream, then mix literal predictors) found no decode speed in the split: batched and pipelined decoders were 3 to 15% slower, because the processor already overlaps the two dependency chains. Under its own rule it stopped before the mixer and advised against merging. It is the round's honest negative result.
- **X2** fixed all 8 review findings, one commit each, with output unchanged.
- **X3** stores incompressible chunks raw in both tracks: 1 MiB of random data now compresses to 1,048,602 bytes in max (was 1,064,320) and 1,048,595 in fast. Its first version cost Silesia 5,085 bytes, because a chunk stored raw does not train the model; only chunks that coding expands by more than 1.25% are now stored, and Silesia is unchanged.

What the integrators merged:
- **max** (Opus, all runs on hzb): M9 and M8 by hand (46,180,479 B), then M7's depth knob, swept: 128 gave 46,126,406, 192 gave 46,118,684, 256 gave 46,114,655, 512 gave 46,108,996 (kept, compression 2.79 MB/s) and 2048 gave 46,121,434. X3 was ported by hand onto the new header and all six max commits of X2 were kept, each at +0 bytes. M10 was not merged. The integrator noted that M8 and M9 overlap: M8 alone saved 246 KB, but only 48 KB on top of M9.
- **fast** (Sonnet, all runs on hzb3): in the suggested order DEC, FL, F2R's lite variant (49,126,590 B), PR (48,560,452 B), then X3 and X2 at +0 bytes, with X2's filter fixes ported to fast's new filter code. F2R's full variant decoded at 367.6 MB/s on top of DEC and FL, under the 376.1 gate. The integrator also fixed a bug that FL brought in: the encoder wrote a 16-byte stream for empty input, which the decoder rejected as trailing data, so empty input did not round-trip (commit 9778ac8).
- The first fast integration stopped at its first step: hzb3 measured main's decoding at 400.5 and 397.8 MB/s, 6.8 to 7.5% under the reference. Two minutes later the main agent measured 420.7 and 433.1 there. It added a retry rule (commit ac0d3a8) and relaunched (decision 43).

The main agent's checks:
- **Scope:** nothing outside `max/`, `fast/` and the climb journals changed during integration. The integrators' own commits are ports of approved jobs (X2 and X3 onto the merged code, M7's depth sweep, F2R's lite variant) plus the empty-input fix.
- **Fuzzing:** 4,320 corrupted streams each for max, max on its portable C paths and fast, under AddressSanitizer and UndefinedBehaviorSanitizer. Every case ended in a clean accept (exit 0, after the CRC32C check: 77, 77 and 20 cases) or a clean reject (exit 1), with no crash, sanitizer report or hang. A planted heap overflow, the positive control, was caught each time. The first final run stopped at that control, because the check accepted only ASan's exit code and GCC's UBSan object-size check catches the overflow first; the agent fixed the check and re-ran the fuzz (`results/r3/fuzz.txt`, `bench/final/README.md`).
- **Portability:** ARM and x86-64 builds write byte-identical streams for 9 inputs per track (including empty, 1-byte and random data) and decode each other's output (`results/r3/cross-arch.txt`).
- **Incompressible data:** 1 MiB of random bytes now gives 1,048,596 B in fast (stored raw) and 1,056,833 B in max (+0.79%). M8's tuned adaptation brought max's expansion on random data under X3's 1.25% trigger, so max rarely stores chunks raw.

**Final benchmark**, run once on `main` after the integration (decision 39; tables in the README, raw rows in `results/final/`). The blind set, 150 MB measured with all five codecs interleaved file by file:

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s |
|---|---:|---:|---:|---:|---:|
| hz max | 15,951,634 | +3.03% | -0.05% | 2.65 | 198.4 |
| hz fast | 17,076,490 | +10.30% | +7.00% | 1.38 | 551.8 |
| xz -9e | 15,482,124 | 0 | -2.99% | 2.36 | 172.5 |
| brotli -11 | 15,959,881 | +3.09% | 0 | 0.73 | 656.9 |
| paca -9 | 19,333,387 | +24.88% | +21.14% | 4.32 | 615.2 |

- **max** beats xz on both speeds but is 3.0% bigger: 0.9% smaller on the Wikipedia slice, 1.7% bigger on the Linux source slice and 5.1% bigger on the MinGW package.
- **fast** compresses 1.9 times faster than brotli but is 7.0% bigger and decompresses 16% slower.
- **paca -9** failed its round trip on the MinGW package. Both steps exited 0, but 100 bytes of the output differ from the input, the first at byte 349,380, and a separate re-run reproduced it. paca checks a CRC32C of the compressed stream; it also stores a CRC32C of the original data but never checks it (`codec/paca_codec.c:1180`, see `results/paca/NOTES.md`), so nothing reported the error. This is paca built from commit 7253b5b with clang and a local patch (decision 26).
- **Canterbury**, scored as brotli's authors did (geometric mean of the per-file ratios): brotli 4.394, max 4.326, xz 4.216, fast 4.124, paca 3.830. max is the smallest in total bytes.
- **Silesia**, with all five codecs interleaved file by file: max 46,108,996 B (4.8% smaller than xz) at 2.92 / 112.4, against xz's 2.36 / 97.5; fast 48,560,452 B (2.0% smaller than brotli) at 1.54 / 395.5, against brotli's 0.66 / 359.2; paca -9 48,882,035 B at 3.48 / 490.5.

The tracks beat their targets on the data they climbed on, and on fresh data they keep the speed wins but not the size wins. The agent told me this as measured, and no code changed after it. Two errors in the agent's own scripts surfaced during the run (a deploy step that held its ssh session open, and the fuzz control above); both are described in `bench/final/README.md`.

**Round 4** (2026-12-05, after the repo was published), aimed at paca -9 on Silesia. The target is paca -9 as measured on hzb3, plus the usual 3%: smaller than 48,882,035 bytes, compressing at 3.47 MB/s or faster and decompressing at 494 MB/s or faster. fast was at 48,560,452 bytes, 1.46 / 402 MB/s, so it had a 0.66% size margin to spend on speed. The agent asked:

| Question | Options | My answer |
|---|---|---|
| Round 4 (fast track only, aimed at paca -9: smaller than 48,882,035 B, pack >= 3.47 MB/s, unpack >= 494 MB/s; fast is now 48,560,452 B at 1.46 / 402). Proposers run until 18:45, the integrator merges by 19:25. Which jobs should run? | P1 Faster packing: Make the encoder 2x+ faster (fewer parser passes, shallower search, cheaper filter detection) while staying under paca's size; report the speed/size curve. / P2 Faster unpacking: Profile-led decoder speed-up toward 494 MB/s: the context-literal tables and PR's token mix cost decode speed (DEC alone hit 497). / P3 Decode-cost-aware parser: Price decode time as well as bits: prefer fewer, longer sequences, spending the 0.6% size margin under paca on unpacking speed. / P4 Bigger blocks: Try 256 KiB and 512 KiB blocks: fewer table builds and headers per byte, which can help size and both speeds. (several allowed) | **All four** |

The usual acceptance rule only rewards smaller output, so the agent made the rule settable per round (commit bbad08f) and gave round 4 its own: a change counts only if the output stays under paca's size and it raises one speed without lowering the other (decode at least 3% faster with compression at most 3% slower, or compression at least 5% faster with decoding at most 2% slower), or makes the output smaller with both speeds held within 2%. The restarted VMs came back with new IP addresses, two of them swapped, so ssh warned that a host key had changed; the agent checked that each VM presented exactly the keys stored for its old address before updating the ssh settings. It also switched the VMs' update timers off again for the round.

**Round 4 results**, all scores on hzb3 (raw JSON in `results/r4/`). Speeds are compress / decompress in MB/s:

| | Bytes | Speeds | Against paca -9 (48,882,035 B, 3.37 / 480 on hzb3) |
|---|---:|---|---|
| fast before round 4 | 48,560,452 | 1.48 / 404 | smaller; 2.3 times slower to compress; 16% slower to decompress |
| **fast after round 4** (integrator; main agent's re-score: 2.43 / 590) | **48,760,783** | **2.42 / 589** | **0.25% smaller and 23% faster to decompress; 28% slower to compress** |

What the agents did:
- **P2** (faster unpacking) took decoding from 402 to 582 MB/s with identical output and no format change. Huge-page-backed input and output buffers removed most first-touch page faults, which were about a third of the decoder's CPU time. The literal bit reader now stays in registers, empty literal runs are skipped, and the 16-bit inverse filter is faster. It also dropped the unused-table bookkeeping from the sequence loop: a malformed stream whose context selects an unused table now decodes to bounds-checked garbage that the CRC32C rejects. This undoes the stricter check that X2 added for review finding 4.
- **P1** (faster packing) took compression from 1.46 to 2.43 MB/s for 0.41% more bytes: 2 parser passes instead of 3, match-finder depth 32 and nice length 128 (from 48 and 256), prefetching in the match finder, and a full literal-plan search only every 8th block. The binary-tree match finder is about 60% of encoding time and bound by computation, so 3.47 MB/s needs a cheaper match finder (hash chains, or searching fewer positions), not settings.
- **P3** (decode-cost-aware parser) raised decoding by about 7.7% alone for 0.43% more bytes. On top of P2 and P1, the setting that stayed under paca's size gained only 3% in decoding and slowed compression, so it failed the rule.
- **P4** (bigger blocks) did not help: sizes were flat or worse and decoding was not faster; only compression got faster (5% at 256 KiB). Not merged.

The integrator merged P2, then P1, and left out P3 and P4. Its own notes: of paca's three numbers, fast now beats size and decompression speed, not compression speed.

The main agent's checks: its re-score of main on hzb3 matched (48,760,783 B, 2.43 / 590). With fast, paca -9 and brotli -11 interleaved file by file (`results/r4/summary.md`): on Silesia, fast is 0.25% smaller than paca at 2.60 / 583 against paca's 3.53 / 495; on the blind set, measured a second time, fast is 10.8% smaller than paca at 2.47 / 863 against 4.46 / 622, and 8.0% bigger than brotli (0.74 / 672). So fast beats paca on size and decompression speed, not on compression speed; against brotli it now decompresses 28% faster on the blind set, where round 3's fast was 16% slower. The fuzz of the new decoder (4,320 corrupted streams under ASan and UBSan) ended every case in a clean accept after the CRC32C check or a clean reject, with no crash, sanitizer report or hang, and the x86-64 build writes byte-identical streams for all 9 inputs. Scope: nothing outside `fast/` and the climb journal changed, and the integrator made no commits of its own.

**Extra data sets** (after round 4, at my request in section 3). No code changed and no sub-agent ran. The main agent ran this pass itself on the three VMs (`bench/x/`), with one compress run and three decompress runs per codec and file. What it found (`results/x/summary.md`; tables in the README's "More data sets, after round 4"):
- paca's newest commit, 93e6b64, writes the same bytes as 7253b5b on every file both builds finished. It still corrupts the blind MinGW slice: exit code 0 both ways, 100 bytes differ.
- On paca's own corpus, paca is 12 to 15% smaller than max and 16 to 19% smaller than xz -9e and brotli -11, from its CSV and float-tensor files.
- On enwik8 and the held-out folder, max is the smallest of the five codecs. fast beats brotli -11 on enwik8 but not on the held-out folder.
- On three new 50 MB slices cut like the blind set, max is smaller than xz -9e on all three, 3.3% in total (on the blind set it was 3.0% bigger). fast is 1.0% bigger than brotli -11 (8.0% on the blind set).
- Neither paca build finished compressing the new MinGW slice. They were stopped after 400 s and 155 s of CPU; paca needs 5 to 20 s for 50 MB elsewhere.

**paca v4 check** (after the submission deadline, at my request in section 3). No hillzip code changed. The agent ran four things at once: a read-only review of the v4 code, a build of v4 on all three VMs, the benchmarks, and then a fuzz (`bench/v4/`, `results/v4/`; tables in the README's "paca v4, pushed after the submission").
- **Review** (`prompts/workflows/paca-v4-review.js`, section 5). It had 7 readers, 2 skeptics for each finding that mattered and a judge on split votes. 8 findings were confirmed, among them: no paca level checks the decoded data against its stored CRC32C; -9 runs the same encoder source as the commits tested before; on paca's published holdout, 99.5% of -10's lead over xz -6 comes from two generated files. The judge cap (4) left 6 findings unresolved, and the script logged them. The most important unresolved one was the reviewers' explanation of the MinGW corruption: the x86 filter's skip test at `codec/paca_transforms.c:724` is the reverse of the LZMA SDK's. Three independent simulations by the reviewers reproduced both the wrong bytes and the endless loop.
- **Build.** paca's default `make` fails on Linux with gcc 13, at the Apple-only `tbl.16b` syntax in the new Turbo assembly. `make all CC=clang` builds with no warnings and round-trips a sample at all ten levels. The review also showed that the JIT has been compiled in on Linux since 93e6b64, which corrects a line in `results/paca/NOTES.md` (correction added there).
- **Benchmarks.** v4 -10 is smaller than max on Silesia (4.85%), the held-out folder (3.85%), the blind set (6.39%) and two of the new slices (1.28%). It is bigger on the MinGW slice at 100 MB (2.2%), and max decompresses 1.1 to 3.0 times faster. fast is smaller than -8 on those four data sets, and -8 decompresses 7 to 19% faster. v4 -9 is byte for byte the old -9.
- **Root cause, tested.** v4 -9, and the new -6 and -8, decode the blind MinGW slice wrong with exit code 0 and never finish compressing the MinGW slice at 100 MB. A diagnostic build with only line 724 flipped to the LZMA test round-trips both slices at all three levels and compresses the 100 MB slice in 3 to 26 s. That build is never benchmarked (decision 58).
- **Fuzz.** Two rounds, 51,000 corrupted streams over levels 1, 6, 8, 9 and 10 (24,000 with paca's checksums recomputed so they reach the block decoders). No AddressSanitizer report, crash or hang, through the normal build and through an ASan build of paca's portable C path for -1, -6 and -8. UBSan: misaligned struct accesses and one null-pointer offset on valid streams, nothing new on corrupted ones. Round 1 had two gaps that round 2 closed (decision 60): the checksum repair did not know Turbo frames, and the UBSan build could not decode valid -6, -8 and -9 streams. The agent found the second one only when it read round 1's warnings afterwards: the harness had warned and carried on.
- **Mistakes on the way, none of which changed a measurement.** Two scripts the agent patched with Python on Windows reached the VMs with Windows line endings, so the first launch measured nothing; the agent caught it in the logs and relaunched. The cleanup before the relaunch killed its own shell (its `pkill -f` pattern matched its own command line). That left a done marker from the failed launch, so the stall watchdog exited and the fuzz jobs started waiting early. The fuzz waits on the same exclusive lock as the benchmarks, so nothing overlapped, and the watchdog was restarted before the MinGW slice ran.

**Issues raised on paca** (6 Dec, at my request in section 3: "raise multiple issues in paca regarding this along with process to recreate those issues"). Posted from my GitHub account as runablehq/paca #1 to #6, after the agent re-ran every reproduction on hillzip-bench from a fresh clone at d49c133, as hzext (`bench/issues/`, `results/issues/`). The VM was stopped afterwards.
- **Re-running the steps as written changed the issues.** The x86 filter bug affects levels -3 to -9, not only -6, -8 and -9: -3, -4, -5 and -7 had never been tested. The hang does not need the 50 MB slice: its first 1 MiB is enough (prefix bisection), and no single file from the package hangs on its own, because the filter uses the block's position in the input. The fuzz's one null-pointer report did not reproduce on the input the agent re-checked (the first 1 MiB of the MinGW tar). The fuzz's valid set also had Silesia excerpts and random bytes, and the report was never traced to one input, so the UBSan issue leaves it out.
- **The one-line fix would break old archives.** A follow-up run cross-decoded streams between the unpatched and the fixed build. For x86 input, each decoder reads the other's streams wrong (27 to 1,274 bytes), still with exit 0; other input gives identical streams. So issue #1 proposes a new transform id or format version instead of the bare flip.
- **The six issues.**
  - #1: x86 filter skip test reversed, giving wrong output with exit 0 and an encoder that never finishes.
  - #2: `paca d` never checks the stored CRC32C of the original data.
  - #3: the default gcc build fails on Linux aarch64; the same error appears in paca's own CI.
  - #4: UBSan reports misaligned access, from 64-byte-aligned structs allocated with `calloc`.
  - #5: 99.5% of -10's holdout gain over xz -6 comes from two generated files (a reporting suggestion).
  - #6: `make test-c` prints PASS even when the round trip fails.
- **How they were written** (`prompts/workflows/paca-issues.js`, section 5).
  - A drafter per issue, working from `results/issues/facts.md` and the VM logs.
  - Then a fact checker and a maintainer-view reviewer per draft.
  - An Opus judge on each draft with a blocking problem (all six had one).
  - One fix round, then one consistency pass over all six.
  - The agent then checked every line reference and CI claim itself and applied the consistency fixes.
  - The issues name no other project, link nothing in this repo and contain no personal details.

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
| 37 | The final claim rests on a fresh, blind set: bytes 500,000,000 to 549,999,999 of enwik9 (Wikipedia; enwik8 is its first 100 MB), the same byte range of the uncompressed Linux 6.12 source tar, and the first 50,000,000 bytes of the uncompressed MinGW-w64 gcc 16.2.0 package from MSYS2, plus the 11 Canterbury files measured one by one. The agent fixed these rules in a script (`bench/fresh-vm.sh`) and recorded SHA-256 checksums of the sources and the slices before any codec ran on them. The files are root-only on the VMs and identical on all three | Me (a fresh set); agent (the sources and slices) | No agent or decision has touched these bytes. The brotli authors used Wikipedia and Mingw data. Canterbury per file is their 2015 method; it is not blind, because the held-out set holds the same files joined into one |
| 38 | Round 3 kept all ten approved jobs but was time-boxed for the 20:00 submission. Each job had 40 minutes and had to stop by 17:05. All ten ran at once, as two workflow runs of five, because one workflow runs at most six agents. The two integrators then ran at the same time, max measuring only on hzb and fast only on hzb3, each with its own time limit and a rule to stop if its VM measured main's code more than 6% slow | Agent | As planned, the jobs would have run in two waves and the integrators one after the other: about 2.5 to 3 hours plus the checks, leaving no time for the blind benchmark and the write-up |
| 39 | No code changes after the blind-set results are seen: they are reported as measured, once | Agent | Otherwise the set would stop being blind |
| 40 | Round 3 is the last climbing round, although both tracks gained more than the 0.5% that decision 24 set as the bar for another round | Me ("try to start wrap up", then "Full round 3 first") | The submission deadline |
| 41 | Round 3, max: the integrator merged M9, M8, M7 (match-finder depth 512, the best of 128 to 2048 that kept compression above 2.40 MB/s), X3 and all six max commits of X2, and left out M10 | Agent (round-3 max integrator) | 46,612,419 to 46,108,996 bytes (-1.08%); M10 was bigger and no faster |
| 42 | Round 3, fast: the integrator merged DEC, FL, F2R's lite variant, PR, X3 and X2 (porting X2's filter fixes to fast's new filter code), left out F2R's full variant, and fixed a bug that FL brought in: empty input did not round-trip | Agent (round-3 fast integrator) | 51,508,211 to 48,560,452 bytes (-5.72%); full F2R decoded at 367.6 MB/s on top of DEC and FL, under the 376.1 gate. The bug fix is outside the approved jobs but repairs one of them |
| 43 | Each track integrated in its own run, and an integrator scores main up to 4 times, 90 s apart, before it decides its VM is measuring slow | Agent | A track whose jobs were done need not wait for the other. The first fast integration stopped when hzb3 measured main 6.8 to 7.5% slow; two minutes later the agent measured it within 2% |
| 44 | GitHub: a public repo, with main and all 29 climb/* branches, and no license | Me | See section 3 |
| 45 | One more round, round 4, aimed at paca -9 on Silesia: fast track only, all four offered jobs, time-boxed to the submission | Me ("I wanted to beat paca", then the round-4 jobs) | See sections 3 and 3b |
| 46 | Round 4's acceptance rule: stay under paca's size; raise one speed without lowering the other, or get smaller with both speeds held | Agent | The usual rule only rewards smaller output, and this round trades the size margin under paca for speed |
| 47 | Round 4, fast: the integrator merged P2 and P1 and left out P3 and P4 | Agent (round-4 fast integrator) | 48,760,783 bytes at 2.42 / 589 MB/s on hzb3: smaller than paca -9 and 23% faster to decompress, 28% slower to compress |
| 48 | One more measurement pass after round 4, on more data: paca's own data sets (Silesia, enwik8, the output of its corpus builder), the held-out folder head to head, and three new slices at other offsets | Me (the request), agent (the data sets) | See sections 3 and 3b |
| 49 | Build paca's newest commit (93e6b64, pushed on 2026-12-05) with only `-D_GNU_SOURCE` added, as for the old build | Agent | Without the flag, `-std=c11` on glibc hides `posix_memalign` and the build stops; anything more would be our patch, not paca |
| 50 | In this pass, one compress run and three decompress runs per codec and file, against three and five in the main tables | Agent | To finish before 20:00. Sizes are exact; speeds are rougher |
| 51 | Run paca's corpus builder one domain at a time, as `hzext` | Agent | Its binaries domain needs macOS libraries and failed on Linux, and its HTML domain found no manuals and wrote an empty file. The other five domains built |
| 52 | Log all four `/btw` side questions, each where it was asked | Me ("all 3 btw questions"), agent (it found four) | The questions came from Claude Code's prompt history, since `/btw` keeps them out of the transcript |
| 53 | Check paca v4 (d49c133) on the VMs: code review, build, benchmarks on seven data sets, the MinGW slices again, and a fuzz of the new decoders | Me ("paca seems to have an update, check that", then "Full check on VMs") | See sections 3 and 3b |
| 54 | Build v4 with `make all CC=clang` and nothing else | Agent | paca's default `make` (gcc 13) fails on the Turbo assembly's Apple-only syntax; clang builds it with no warnings and was also the choice for the old builds (decision 26) |
| 55 | Measure v4 at -1, -6, -8, -9 and -10 against max, fast, xz -9e and brotli -11, with the 7253b5b -9 build in the same Silesia run | Agent | -10 is v4's smallest level, -8 is the one paca pitches against zstd -19, -9 is the default, and -6 and -1 cover the fast end. The old -9 in the same run shows whether v4 changed -9's speed |
| 56 | Stop the VMs' maintenance timers for this run with `systemctl stop`, not `disable` | Agent | A stop lasts until the next boot, so stopping the VMs afterwards switches them back on and there is nothing to undo |
| 57 | Stop any paca v4 compression after 600 s, and after 300 s on the MinGW slice at 100 MB | Agent | The older builds never finished compressing that slice, and a stall must not block the rest of a VM's queue |
| 58 | Test the review's explanation with a diagnostic build that flips only line 724, and never benchmark it | Agent | A one-line change is the smallest test that tells "this line" from "something else". The patched build is not paca, so none of its numbers are in the comparison tables |
| 59 | Fuzz round 1: levels 1, 6, 8, 9 and 10, 300 cases per family, seed and level, an ASan build of paca's portable C path for -1, -6 and -8, and a tenth seed from the blind MinGW slice | Agent | ASan cannot see inside paca's hand-written assembly or its JIT code, so the portable build puts the same decoders through ASan in C |
| 60 | One fix round for the fuzz: CRC repair for Turbo frames, and `-fno-sanitize=function` in the UBSan build | Agent | Round 1's repair only knew the PACA frame, so -1 got no repaired cases. clang's function-type check made the UBSan build fail to decode valid -6, -8 and -9 streams (paca's JIT copies compiled code), which hid those levels from UBSan |
| 61 | Keep "Against paca" as measured against -9, put v4 in its own README section, and point to it from the summary paragraph | Agent | The earlier comparison is still correct for -9; v4 -10 changes which codec is smallest, so the summary now says so |
| 62 | Raise six issues on paca, each with copy-paste reproduction steps | Me ("raise multiple issues in paca regarding this along with process to recreate those issues") | See section 3b, "Issues raised on paca" |
| 63 | Re-run every reproduction from a fresh clone on a VM before posting | Agent, VM start approved by me ("Start, verify, stop") | A public issue whose steps do not reproduce wastes the maintainers' time. The re-run widened #1 to levels -3 to -9 and left out a sanitizer finding it could not reproduce from a public input |
| 64 | Propose a versioned fix for the x86 filter, not the one-line flip | Agent | Cross-decoding showed the flip silently breaks existing x86 archives |
| 65 | Keep the issues self-contained: no link to this repo, no other project named | Agent | Privacy default for outside services; the steps need nothing from this repo |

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
| [round-03.args.json](prompts/workflows/round-03.args.json): the round-3 jobs as I approved them, with the agent's speed budgets and merge-order notes for the integrators | Opus for M10 and the max integrator; Sonnet for the rest | Ran as two propose-only runs of five jobs ([A](prompts/workflows/round-03-propose-A.args.json), [B](prompts/workflows/round-03-propose-B.args.json)), then one integration run per track ([fast](prompts/workflows/round-03-integrate-fast.args.json), [max](prompts/workflows/round-03-integrate-max.args.json)); these add only the time limits, the VM pins and the jobs' results to the approved file. See section 3b, "Round 3 results" |
| [brotli-datasets.js](prompts/workflows/brotli-datasets.js): which data sets brotli's own authors benchmarked on, each claim checked against its source and each data set's availability | Sonnet for all 33 agents (4 researchers, 28 verifiers, 1 synthesis) | `results/brotli-datasets.json`; the answer is in section 3 |
| [paca-review.js](prompts/workflows/paca-review.js): read runablehq/paca subsystem by subsystem, 2 skeptics per concern, a judge on split votes or high-severity concerns, then a report and a VM test plan | Sonnet for 7 readers, 24 skeptics and the synthesis; Opus for 11 judges (a quarter of the agents, more than the one-in-five the agent aims for; the judge cap was set too high) | `results/paca/review.json`; summary in section 3 |
| [review-multivm-scorer.js](prompts/workflows/review-multivm-scorer.js): before round 3, a review of the three-VM scorer, its install script and the round prompts by two reviewers with different lenses (concurrency and failure modes; trust boundary and agent instructions) | Sonnet for both | 12 distinct findings, all fixed or mitigated in one round (decision 35, with its known limits). The most serious: uncommitted scorer changes would have been invisible to the agents' worktrees |
| [final-inside-compressors.md](prompts/agents/final-inside-compressors.md): read both tracks' code and draft the README's "Inside the compressors" section, each claim with a file and line | Sonnet | Draft checked by the main agent against the code before use |
| [round-04.args.json](prompts/workflows/round-04.args.json) with [round.js](prompts/workflows/round.js) at bbad08f: round 4, four fast jobs aimed at paca -9 with the round's own acceptance rule | Sonnet for all five agents | See section 3b, "Round 4" |
| [paca-v4-review.js](prompts/workflows/paca-v4-review.js): read-only review of paca v4 (integrity checks, the MinGW corruption, Linux build and JIT, benchmark fairness, decoder safety, v4's own numbers), 2 skeptics per finding that mattered (at most 3 per reader), a judge on split votes or high-severity findings (at most 4), then a synthesis with a VM test plan | Opus for 2 readers (MinGW root cause; JIT and Turbo safety) and the 4 judges, 6 of 46 agents; Sonnet for the other 5 readers, all 34 skeptics and the synthesis | `results/v4/review.json`: 8 findings confirmed, 6 left unresolved at the judge cap (logged by the script). The unresolved explanation of the MinGW corruption was then confirmed on a VM (section 3b) |
| [paca-issues.js](prompts/workflows/paca-issues.js): six GitHub issues for runablehq/paca. A drafter per issue worked from `results/issues/facts.md` and the VM logs. Each draft then got a fact checker and a maintainer-view reviewer, an Opus judge when a reviewer raised a blocking problem, and one fix round. A final consistency pass covered all six. | Opus for the 6 judges (6 of 31 agents; every draft had at least one blocking problem). Sonnet for the 6 drafters, 12 reviewers, 6 fixers and the consistency pass | `results/issues/workflow-result.json`. The judges upheld every blocking problem, most of them claims that went beyond the logs (an unlogged '100% CPU', a script presented as run when it was assembled). The main agent then checked the line references and CI claims, applied the 5 consistency fixes and posted the issues as #1 to #6 |
