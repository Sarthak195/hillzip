# How this was built with AI (prompt log)

This file records how I (Sarthak) worked with an AI coding agent on this take-home. It is a selection, not every prompt: status checks, housekeeping and some other requests are left out.

- **My prompts** are copied verbatim, typos included.
- **Questions the agent asked me**, and my answers, are verbatim. From round 5 on (section 3c), the options are shown by their labels only. Every round's full plan is in [`prompts/workflows/`](prompts/workflows/).
- **Briefs the agent wrote for its sub-agents** are included in full and marked as agent-written. They are not my words.
- **Decisions** list who made each one: me, the agent, or the agent after a review step.
- **`/btw` side questions** are answered beside the main conversation, so they are not in the session transcript. They come from Claude Code's prompt history, and only the questions are logged.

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

Around that question I also asked a side question with `/btw` (14:32 IST):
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

**Me (while the agent was preparing round 3; a deadline I set myself, Runable gave none):**
> Submission is 8 pm today

Run as planned, round 3 needed 2.5 to 3 hours plus the checks, which would have ended too close to 20:00. The agent kept all ten jobs and time-boxed them (decision 38). It built the fresh set before any code ran on it (decision 37), with each part 50 MB, so the set is 150 MB, not the "about 100 MB" its option said.

**Me (while round 3's integrators ran):**
> try formulating and designing the github repo as well rn

The agent proposed a repo design (name, description, topics and a README outline), then asked:

| Question | Options | My answer |
|---|---|---|
| Who should be able to see the hillzip GitHub repo (account Sarthak195)? | Public (Recommended): Anyone with the link can read it; simplest to submit as a take-home link. / Private, invite reviewers: Only you and people you add as collaborators can see it; you send invites to Runable. | **Public (Recommended)** |
| What should be pushed to the hillzip repo? The climb/*.jsonl journals cite commits on the 29 climb/* job branches. | main + climb/* (Recommended): All 30 branches: reviewers can open any job's branch and check the commits the journals cite. / main only: One clean branch; the cited job commits that were merged are still in main's history, the rejected ones are not. | **main + climb/* (Recommended)** |
| Which license should the repo carry? | MIT (Recommended): Short permissive license; anyone can reuse the code with attribution. / No license: All rights reserved by default; people can read it but not legally reuse it. | **No license** |

With everything committed, the agent asked (my email address is elided here):

| Question | Options | My answer |
|---|---|---|
| Everything is committed (README with the final results, prompts.md, results). Publish now? This creates the public repo Sarthak195/hillzip and pushes main plus the 29 climb/* branches. Note: all 146 commits carry your git email [elided], which becomes publicly visible. Hiding it would mean rewriting every commit, which changes the commit IDs that the climb journals cite. | Publish now (Recommended): Create the public repo, push main + climb/*, set description and topics, then stop the 3 VMs (stop only, no deletes). / I'll review first: Nothing is pushed yet; you read README.md and prompts.md locally and tell me when to publish. | **I'll review first** |

**Me:**
> publish

The plan the agent had stated: create the public repo, push main and the 29 climb/* branches, set the description and topics, then stop the three VMs (stop only, nothing deleted).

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

**Me (after that push, 40 minutes before the deadline):**
> add in more datasets to test all, and retest the proposed algos, might get a different result now, maybe paca doesnt corrupts files now, try to mimic paca's dataset too

The agent asked no questions, given the time left, and ran one more measurement pass on the three VMs with no code change (section 3b, "Extra data sets"). The pass covered:
- paca's newest upstream commit, built the same way as the old one, on the blind MinGW slice;
- the data paca benchmarks itself on: Silesia, enwik8, and the corpus its own `corpora/build_corpus.py` builds;
- the held-out folder, head to head;
- three new 50 MB slices cut like the blind set, at other offsets.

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

**Round 1 results**, verified by the main agent re-running the trusted scorer on `main` (raw data in `results/r1/`):
- **max** reached 48,280,261 B, 0.36% under xz -9e's 48,456,004 B, and in a quiet re-time it was faster both ways (2.51 / 114.8 MB/s against 2.13 / 93.5). M1, the optimal parser, was the big win (-11.4% on its own); M3 made the decoder 29% faster with byte-identical output; M2 fit only once M3's speed-up was merged.
- **The integrator** added a one-byte "short rep" that was not in my plan. Without it the merge (48,679,638 B) would not have beaten xz.
- **fast**, the new seed, unpacked at 1.55x brotli's speed but started 20% bigger.
- **Held-out:** max was only at parity on size (smaller on 2 of 15 files). The agent first told me "no overfitting", then corrected it to "parity on size" after checking the per-file numbers.
- **Safety:** 2,100 corrupted streams per build under sanitizers gave no crash, sanitizer report or hang, but 85 max and 218 fast streams decoded without an error, because the format had no checksum yet (X1 in round 2 added one).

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

**Round 2 results**, verified the same way (raw data in `results/r2/`):
- **max:** 46,612,419 B, 3.8% smaller than xz -9e on Silesia and faster both ways, but only 0.11% smaller on held-out (on 4 of 15 files). M6's format-aware filters were the big win (about -3.4%); M5 gained only 0.045% against its 0.5-1% estimate.
- **fast:** 51,508,211 B, still 3.9% bigger than brotli -11 (but smaller than zstd -19 and -22). In the quiet head-to-head timing (`results/r2/compare-*.jsonl`) it was also 3% slower than brotli to decompress the held-out set in total. F2 worked alone but pushed decoding under the gate once combined, so the integrator left it out.
- **X1** added a CRC32C of the original data; with it no corrupted stream decodes to wrong data any more.
- **Rules:** 4 of 7 agents ran `ls /srv` despite the rule "never touch /srv". The held-out folder is root-only, so none saw more than its name. This is why the test data is protected by file permissions, not only by instructions.
- **Held-out:** the main agent used the held-out files once, to diagnose M5's 1.8% regression on E.coli, so the held-out set was no longer clean and the final claim would need a fresh set.
- **Review:** five reviewers, each finding checked by two skeptics (`results/r2/review.json`), found no high or medium problems and 8 low-severity ones. Four planners then drafted round 3's options from Silesia data only (`results/r2/round3-plans.json`).

**After round 2, the agent asked me:**

| Question (agent) | Options offered | My answer |
|---|---|---|
| Round 3, max track (46.61 MB, 3.8% smaller than xz; decompress 113 MB/s against the 100 gate; compress 3.5 MB/s against 2.28). Which jobs should run? The agent's pick: M7 + M8 + M9, with M10 as the bold bet. | M7 Deeper search / M8 Per-file model tuning / M9 Literal context menu / M10 Bold: split + mixer (several allowed) | **M7, M8, M9 and M10** |
| Round 3, fast track (51.51 MB, 3.9% bigger than brotli, smaller than zstd -19 and -22). Both fast planners estimate the four jobs together land at about 49.4-50.0 MB, near brotli's 49.56 MB but not certainly under it. Which jobs should run? | FL Port max's filters / DEC Faster decoder / F2R Re-land context literals / PR Price-faithful parser (several allowed; header diet + bigger blocks and brotli-style tANS literals named as extras via "Other") | **FL, DEC, F2R and PR** |
| The review found no high or medium problems and confirmed 8 low-severity ones; max also makes incompressible data 1.5% bigger. Which robustness jobs should round 3 include? | X2 Fix the 8 findings / X3 Store raw data raw / Neither this round (several allowed) | **X2, X3 and "Neither this round"**, all three ticked |
| Follow-up, because that answer contradicts itself: which did I mean? | Both in round 3 / Both later, before final / X2 now, X3 later | **Both in round 3** |
| How far should the climb go? Each round is about 1-1.5 hours of agent time plus about an hour of the main agent's checks. | Climb while it pays / Round 3, then finalize / Two more rounds | **Climb while it pays**: keep running rounds while a round gains at least 0.5% on a track, then finalize with a fresh test set, a quiet final benchmark and the README |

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

**Round 3 results**, verified the same way (raw data in `results/r3/` and `results/final/`):
- **max:** 46,108,996 B on Silesia, 4.8% smaller than xz -9e and clear of both speed gates. The integrator merged M9, M8, M7 (match-finder depth 512, the best of a sweep from 128 to 2048), X3 and X2. M10, the bold bet, found no decode speed in its split stream and advised against its own merge: the round's honest negative result.
- **fast:** 48,560,452 B, 2.0% smaller than brotli -11 and clear of both gates. The integrator merged DEC (decoding 15.6% faster), FL (-4.3%), F2R's lite variant, PR (-1.54%), X3 and X2, and fixed a bug FL brought in: empty input did not round-trip.
- **The blind test**, run once on `main` on 150 MB that no agent or decision had touched: max stayed faster than xz -9e both ways but came out 3.0% bigger; fast compressed 1.9 times faster than brotli -11 but was 7.0% bigger and decompressed 16% slower. The climb had overfit Silesia. The agent told me this as measured, and no code changed because of it (decision 39).
- **paca -9** failed its round trip on the blind MinGW slice: both steps exited 0, but 100 bytes of the output differ from the input. paca stores a CRC32C of the original data but never checks it, so nothing reported the error (`results/paca/NOTES.md`).
- **Two errors in the agent's own scripts** surfaced during the final run: a deploy step that held its ssh session open, and a fuzz positive control that accepted only AddressSanitizer's exit code (GCC's UBSan check caught the planted overflow first). Both were fixed and are described in `bench/final/README.md`.

**Round 4** (2026-12-05, after the repo was published), aimed at paca -9 on Silesia. The target is paca -9 as measured on hzb3, plus the usual 3%: smaller than 48,882,035 bytes, compressing at 3.47 MB/s or faster and decompressing at 494 MB/s or faster. fast was at 48,560,452 bytes, 1.46 / 402 MB/s, so it had a 0.66% size margin to spend on speed. The agent asked:

| Question | Options | My answer |
|---|---|---|
| Round 4 (fast track only, aimed at paca -9: smaller than 48,882,035 B, pack >= 3.47 MB/s, unpack >= 494 MB/s; fast is now 48,560,452 B at 1.46 / 402). Proposers run until 18:45, the integrator merges by 19:25. Which jobs should run? | P1 Faster packing: Make the encoder 2x+ faster (fewer parser passes, shallower search, cheaper filter detection) while staying under paca's size; report the speed/size curve. / P2 Faster unpacking: Profile-led decoder speed-up toward 494 MB/s: the context-literal tables and PR's token mix cost decode speed (DEC alone hit 497). / P3 Decode-cost-aware parser: Price decode time as well as bits: prefer fewer, longer sequences, spending the 0.6% size margin under paca on unpacking speed. / P4 Bigger blocks: Try 256 KiB and 512 KiB blocks: fewer table builds and headers per byte, which can help size and both speeds. (several allowed) | **All four** |

The usual acceptance rule only rewards smaller output, so the agent made the rule settable per round (commit bbad08f) and gave round 4 its own: stay under paca's size, and either raise one speed at a bounded cost to the other (decode at least 3% faster with compression at most 3% slower, or compression at least 5% faster with decoding at most 2% slower) or get smaller with both speeds held within 2% (decision 46).

**Round 4 results**, all on hzb3 (raw data in `results/r4/`): the integrator merged P2 (decoding 402 to 582 MB/s with identical output; huge-page buffers removed most first-touch page faults) and P1 (compression 1.46 to 2.43 MB/s for 0.41% more bytes), and left out P3 and P4. fast ended at 48,760,783 B: 0.25% smaller than paca -9 on Silesia and 23% faster to decompress, but 28% slower to compress. On the blind set, measured a second time, fast is 10.8% smaller than paca -9, and against brotli -11 it now decompresses 28% faster, where round 3's fast was 16% slower. The fuzz of the new decoder and the x86-64 check were clean.

**Extra data sets** (after round 4, at my request in section 3; no code changed; `results/x/summary.md`): paca's newest commit still corrupted the blind MinGW slice, and neither paca build finished compressing a new MinGW slice. On paca's own corpus paca was 12 to 15% smaller than max, from its CSV and float-tensor files. On enwik8 and the held-out folder max was the smallest of the five codecs, and on three new 50 MB slices it was 3.3% smaller than xz -9e in total.

**paca v4 check** (after the deadline, at my request in section 3; `bench/v4/`, `results/v4/`): a read-only review of the code (section 5), builds on all three VMs, benchmarks, and a fuzz of 51,000 corrupted streams. v4 -10 is smaller than max on Silesia (4.85%), the held-out folder (3.85%) and the blind set (6.39%), and max decompresses 1.1 to 3.0 times faster. The review's explanation of the MinGW corruption, a reversed skip test at `codec/paca_transforms.c:724`, was confirmed on a VM with a diagnostic build that flips only that line and is never benchmarked (decision 58). The fuzz found no AddressSanitizer report, crash or hang.

**Issues raised on paca** (6 Dec, at my request in section 3: "raise multiple issues in paca regarding this along with process to recreate those issues"). Posted from my GitHub account as runablehq/paca #1 to #6, after the agent re-ran every reproduction on a VM from a fresh clone (`bench/issues/`, `results/issues/`). The re-run widened #1 to levels -3 to -9, and a cross-decoding test showed that the one-line fix would break existing x86 archives, so #1 proposes a new transform id or format version instead. The six: #1 the x86 filter's skip test is reversed (wrong output with exit 0, or an encoder that never finishes); #2 `paca d` never checks the stored CRC32C of the original data; #3 the default gcc build fails on Linux aarch64; #4 UBSan reports misaligned access; #5 99.5% of -10's holdout gain over xz -6 comes from two generated files; #6 `make test-c` prints PASS even when the round trip fails. A workflow drafted them, with a fact checker and a maintainer-view reviewer per draft and an Opus judge on each draft with a blocking problem (section 5).

## 3c. Rounds 5 to 10, after the submission

Every round's plan is a file in [`prompts/workflows/`](prompts/workflows/) (`round-*.args.json`), and the plans written after round 6a also record the request of mine they serve and what I approved. Below are the prompts and answers that set each round's direction. Rounds 6b and 8 are not listed: their plans are `round-06b.args.json` and `round-08.args.json`. What the rounds produced, including what failed, is in [`README.md`](README.md) and [`results/`](results/); this section records only my steering.

### Round 5: a third track, aimed at paca -10

**Me (6 Dec):**
> try working on making hz better than paca, run up all 3 vms and more if u could to test and run up all tests on all vms to find average, max, and min values too

| Question (agent) | Options offered | My answer |
|---|---|---|
| Goal for the paca -10 fight. paca -10 is 4.85% smaller than max on Silesia (43.87 MB vs 46.11 MB) but decodes at 67 MB/s against max's 107. Its lead comes from text (XWRT + BWT), record/float data (sao, osdb) and CSV. max must decode at 100 MB/s or more to keep beating xz, which rules out BWT for max. Which goal should round 5 use? | New ultra track (Recommended) / Retarget max at paca -10 / Keep max's xz gates | **New ultra track (Recommended)** |
| Which max/ultra jobs should round 5 run? (Each one is a proposer in its own worktree, scored on the 3 VMs.) | Word transform for text / Structured-data transform / Order-2 mixed literal model / BWT text mode (several allowed) | **Word transform for text, Structured-data transform, Order-2 mixed literal model, BWT text mode** |
| Which fast jobs should round 5 run? fast already beats paca -9 on size (by 0.25%) and on decode (583 vs 495 MB/s), but compresses at 2.6 MB/s against paca's 3.5. It needs about 43% more encoder speed while keeping that 0.25% size margin. | Lockstep match finder / Encoder stage cuts / Win back size / Faster decode vs paca -8 (several allowed) | **Lockstep match finder, Encoder stage cuts, Win back size, Faster decode vs paca -8** |
| More VMs: the GCP project caps all regions together at 12 vCPUs, and the three 4-core bench VMs use all 12. To run more, Google has to raise the quota. New billing accounts are often refused or kept waiting for days, and each extra VM costs about $0.20 an hour. What should I do? | Stay with 3 VMs (Recommended) / Request 24 vCPUs too | **"make the 3 vms 2 core, dont make more vms"** (my own answer) |

**Me (6 Dec, after round 5):**
> have we tried on paca's test set? and give me a final table result of all important codecs on all params and prepare for final submission

The agent checked our copy of paca's benchmark corpus against its published checksums and rebuilt the domains that differed. The final tables are in `results/r5/final.md`.

**Me (7 Dec):**
> rewrite the readme on github, take inspiration from brotli and paca readme

### Round 6: a bigger data set

**Me (7 Dec):**
> can we make something better than ultra?, maybe have a larger dataset to make our model for?

| Question (agent) | Options offered | My answer |
|---|---|---|
| Which round 6 job bundle should run on ultra? (The binding limit is ultra's 0.42 s of spare decode time on Silesia. Estimates have already been cut by the reviewers and none is measured. U6-1 speed fixes and U6-4 MinGW fix would also be ported to max.) | B: fix + new coders (Recommended) / A: fix and calibrate / C: B + CSV + leftovers | **C: B + CSV + leftovers** |
| What data should round 6 climb and test on? (Today every round climbs on Silesia only, 212 MB. The plan: agents score on Silesia plus a sample of new data; the old off-Silesia sets become validation; a fresh test set is frozen, kept root-only on the VMs, and scored once at the end. Sources are public and checked for overlap with every existing set.) | Lite 300 MB + fresh test (Recommended) / Full 600 MB + fresh test / Fresh test set only | **Full 600 MB + fresh test** |
| Do you also want a size-only track (context mixing, lpaq-class) that ignores speed? It would be about 20% smaller than ultra on enwik8, but compresses and decompresses at about 1 MB/s, about 70x too slow to decode under the project's rule, so it would get its own scoreboard. | No, keep the rule (Recommended) / Yes, as a separate track / Later, after round 6 | **No, keep the rule (Recommended)** |
| Which speed rule should apply to data outside Silesia? (Today the gates are on Silesia only: ultra must compress >= 2.60 and decompress >= 70.2 MB/s there. paca -10 compresses much faster than ultra on text, CSV and tensors, so per-domain gates against paca would block most jobs.) | Silesia gates + no regressions (Recommended) / Per-domain gates vs paca -10 | **Silesia gates + no regressions (Recommended)** |
| Round 6's speed rule says no domain may get slower than today's ultra. But two approved jobs deliberately trade decode speed for size on text: U6-2 moves more text blocks to BWT, and U6-3 adds a stronger BWT coder. On the 50 MB Wikipedia slice, for example, decode would drop from about 163 MB/s to about 70 MB/s, which is still faster than paca -10's 68. How should the per-domain speed check work? | Allow slower down to paca (Recommended) / Never slower than today / Silesia gates only | **Allow slower down to paca (Recommended)** |

**Me (after round 6a, forwarding a note from a side agent with my replies written into it, then my own words):**
> Here is a note offered by a side agent:
>
> > Heads up · Ultra's 1.15% smaller result on the standard test files comes almost entirely from one file, and 7 of the 11 new data categories didn't change.
> >
> > **Round 6a's gain is narrow, not broad**
> > - **Silesia** (the standard test set): ultra dropped 500,111 bytes, and **492,564 of those (98%) came from one file, sao**, a star catalogue. The new record coder now handles that kind of fixed-size record data.
> > - **The new data sample**: only 4 of 11 categories got smaller: executables (-7%), records (-12%), DNA (-8%) and small files (-2%).
> > - **Unchanged**: text, source code, tables, JSON/XML, AI model weights and images.- why?
> > - The two jobs aimed at text and CSV tables never ran. CSV tables are where paca still beats ultra by up to 61%.- why did it not run?
> > - **Before you call ultra "better across the board"** in a README or a report, wait until those jobs run.
>
> I thought that a new 4th codec would be built

The two jobs had not run because their agents saw only my latest message, a status question, and would not start without an approval. Since then every brief opens with the request and approval it serves.

### Round 7: a fourth codec, built for speed

| Question (agent) | Options offered | My answer |
|---|---|---|
| Should round 6 build a new 4th codec next to fast, max and ultra? The candidate is a context-mixing codec: about 15 to 25% smaller than ultra (estimate from published lpaq-class results, not yet measured here), but about 1 MB/s to compress and decompress, so it cannot beat paca -10's speeds (2.6 / 70 MB/s). | CM codec, own target (Recommended) / CM codec, size only / No 4th codec | **"my main focus is having high compress and decompress speeds"** (my own answer) |
| What should the speed-focused 4th codec aim for? Today all three hillzip codecs compress at about 3.5 MB/s (fast decodes at 713 MB/s at 48.8 MB on Silesia; ultra decodes at 87 MB/s at 42.8 MB). Mainstream fast codecs compress 100+ MB/s. | Measure first, then pick / zstd/lz4 class / ultra size, fast compress / Faster existing codecs | **Measure first, then pick** |

The agent measured 36 codec levels on Silesia (lz4, zstd, gzip, brotli, xz, paca and hz), then asked:

| Question (agent) | Options offered | My answer |
|---|---|---|
| Which competitor should the new speed-focused 4th codec beat on size AND both speeds (Silesia, single-thread, gates re-measured on all 3 VMs plus 3% margin)? Measured on one VM: zstd -3 is 66.5 MB at 248 MB/s compress / 724 MB/s decompress; zstd -9 is 59.2 MB at 60 / 729; paca -6 is 55.4 MB at 23.5 / 682; paca -1 is 93.0 MB at 439 / 1,138. | zstd -3 (Recommended) / zstd -9 / paca -6 / paca -1 | **zstd -3 (Recommended)** |

Round 6a had also left three regressions on data its sample missed. The agent traced each to its job and fixed all three, then asked:

| Question (agent) | Options offered | My answer |
|---|---|---|
| The perl-tar fix for ultra restores a -9.8% size regression on one TRAIN source tarball, but makes ultra's Silesia compression 17% slower (3.50 to 2.91 MB/s; gate 2.60). The other two fixes are free. What should be merged? | Free fixes now (Recommended) / All three now | **Free fixes now (Recommended)** |

At the end of 7 Dec the agent's list of open items included this line (the agent's words):
> turbo's margin is thin: 0.9% smaller on Silesia. Another turbo round could widen it, or aim at a faster target such as zstd -1.

**Me (my reply, written on that line; it set round 8's direction):**
> if u cant do much with compression ratio, focus on speed then

### Round 9: pricing speed against size

On 8 Dec, round 9's U9-2 made an MRI volume in the training set smaller but changed nothing on the scored data. The agent asked:

| Question (agent) | Options offered | My answer |
|---|---|---|
| Round 9's U9-2 (ultra) was not merged because Silesia and the c6 sample come out byte-identical, so the rule sees no gain. It does make a training-set MRI volume 11% smaller at no decode cost, which may help on the sets we can't see. It also raises ultra's stream version to 9. Merge it? | Merge U9-2 (Recommended) / Leave it out | **Merge U9-2 (Recommended)** |

**Me (8 Dec, forwarding a note from a side agent, then my own words):**
> Here is a note offered by a side agent:
>
> > Heads up · Ultra's new text coder made Silesia only 0.3% smaller but slowed its decompression about 10%, with no gain on the 11-domain sample.
> >
> > **Ultra's round 9 gain cost 10% decode speed**
> > - Round 9 merged U9-1, the stronger text coder, into ultra.
> > - **Gain:** Silesia shrank by 133,870 bytes (0.3%). All of it came from two files, dickens and webster.
> > - **Cost:** ultra's Silesia decompress speed fell from about 82 to 73.9 MB/s. The gate (paca -10's speed) is 70.2, so only about 5% headroom is left.
> > - **The 11-domain sample score didn't move.** The coder was too slow for the per-domain speed floors, so it was never used there. That sample is the check that gains carry over to data the project wasn't tuned on.
> > - **Consider whether this trade is worth keeping** before the README refresh. Any future ultra idea that costs decode time is now blocked.
>
> NAHH, 0.3 pecent compression for 10% speed, nope, cant do that, compression ratio doesnt seem to be that important of an incentive at that cost

U9-1 was reverted. U9-2 stayed, because it cost no speed.

### Round 10 and the final run

The next morning the agent turned that answer into a rule:

| Question (agent) | Options offered | My answer |
|---|---|---|
| For ultra and max, how much speed may a size gain cost? The rule would be: a change's speed loss (%) may be at most N times its size gain (%), checked on Silesia and the 11-domain sample, compress and decode both. For reference, U9-1 was 33x (0.3% for 10%). Max's mode-4 predictor is about 27x (Silesia 0.1% smaller, decode 2.6% slower). Turbo's round 8 rule was 8x. | 8x, same as turbo (Recommended) / 4x / 2x / No speed loss | **4x** |

Round 10's ultra and max jobs aimed only at decoding speed, with byte-identical output, and turbo tried a new byte-lane format (plan: `prompts/workflows/round-10.args.json`). Then:

| Question (agent) | Options offered | My answer |
|---|---|---|
| How should the final numbers be produced before the push? Round 10 itself ends about 16:45 to 17:00 either way. | B: re-time changed codecs (Recommended) / A: no new timing run / C: full final run | **C: full final run** |
| Turbo's byte lanes (T10-1) hit every size goal but failed the speed floors you approved. Size: c6 model weights 9.6% smaller at both levels, objective 0.981 to 0.971 (level 0) and 0.968 to 0.945 (level 1), Silesia 0.33% and 1.82% smaller. Speed: compressing model weights ran at 0.88x of today against the 0.93x floor and decompressing at 0.96x against 0.97x. Lane-free domains compressed at 0.97x to 0.99x against 0.995x, maybe partly jitter. What should happen to it? | Leave it out (Recommended) / Merge anyway / Speed it up later | **Leave it out (Recommended)** |
| On Dec 7 you reserved the frozen test set (274 MB, 13 domains, never seen by any agent) for 'the one final run', and the README says it's unscored. Score it in tonight's final run? Without it, the final run is about 2 h 45 min (push about 21:00). | Yes, 1 pass (Recommended) / Yes, 3 passes / No, keep it unscored | **Yes, 1 pass (Recommended)** |

**Me (9 Dec, forwarding a note from a side agent, then my own words):**
> Here is a note offered by a side agent:
>
> > Heads up · The final timing run being set up copies round 5's data sets, which leave out the secret test set you reserved for it.
> >
> > **Final run may skip your reserved test set**
> > - In round 6 you had a fresh **test set** built: about 270 MB of files that no codec was ever tuned on, kept secret. You agreed it would be measured **only once, in the final run**.
> > - It's the honest check that the gains hold on new data. The README currently lists "test set unscored" as a known limit.
> > - The final-run command being prepared copies round 5's data sets (Silesia, the held-out and blind files, the paca files). The test set isn't one of them, and nobody has mentioned it this session.
> > - Including it would push the run past the 2 h 45 min estimate.
> > - **Tell the main agent whether to include it** before the run starts (after round 10 finishes).
>
> sure do that too, no time constraint

The note was out of date: the test set was already in the run, with the one pass I had chosen above. The agent read my "no time constraint" as three passes for it, like every other set (commit 9a9b7d2).

## 4. Decision log

Rows 1 to 65 cover rounds 1 to 4 and the paca checks; row 52, which logged the `/btw` side questions, is left out of this selection. From round 5 on, my decisions are the answers in section 3c.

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
