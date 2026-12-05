# Brief r1-M3: faster max decoder (agent-written)

- **Written by:** the workflow script and the main agent. Not my words, except the approval line quoted first.
- **Given to:** one worktree sub-agent (branch `climb/r1-M3`), 2026-12-05, round 1, track max.
- **My approval of the job (verbatim, from the round 1 plan):** "M3 Faster decoder: same output bytes, faster unpacking (fewer branches in bit decoding, no ring-buffer modulo, direct output writes, ARM NEON where it helps). Buys the speed headroom that M2 and later model gains need."
- **My standing instruction for this log (verbatim):** "Also it is a "How I use AI" project, so i want u to actually keep in the circle, ask me questions and maintain a prompts.md, they will literally feed my repo to their agent to test my abilities"
- **Questions the sub-agent asked me:** none. A worktree sub-agent has no channel to me while it runs, so open questions are listed at the end for the main agent to put to me.

## What the sub-agent was told (summary of the script-computed task)

Keep the compressed stream byte-identical (total_out must stay 55,508,642), make `hz d` faster, report c_mbps too. Gates: decode >= 100 MB/s, compress >= 2.28 MB/s. At most 6 `bench/score` runs. Generic changes only, bounds-checked decoder, no changes to `bench/`, explicit `git add` paths, no pushes, no em-dashes.

## What came back

| | main (cd06053) | M3 tip |
|---|---|---|
| total_out | 55,508,642 | 55,508,642 (identical, all 12 files) |
| d_mbps | 101.4 | 130.7 (+29%) |
| c_mbps | 3.36 | 3.31 (encoder untouched, timing jitter) |
| score runs used | | 2 of 6 |

What changed, in the order it was tried (local timing on the bench VM, decode only):

1. **Fast path (checked loop kept for the tail).** While >= 128 input bytes remain, the decoder skips the end-of-input check, keeps coder state in locals, uses a state-transition table and copies matches in 16-byte steps. Alone: about +2%.
2. **Branch-free bit decoding, naive.** Loses badly (82 MB/s): gcc turns the ternaries back into branches and the probability load sits in the dependency chain.
3. **Branch-free trees with the next probability fetched ahead** (load both children of the current node while the bit is being decided), written with masks: 108 MB/s. Literals and distance footers gain, flags and short trees do not, so each call site uses whichever won in measurement.
4. **Forced `csel` through aarch64 inline asm** (portable mask path in `#else`): 127 MB/s. This was the single biggest step. gcc 13 will not emit conditional selects here even with `__builtin_expect_with_probability`.
5. Distance slot tree and the equiprobable "direct" bits also branch-free: about 130 MB/s.

Tried and dropped (no gain or worse): `-O3` and other CFLAGS, branch-free refill, a second candidate for range/4096 to shorten the chain, table-driven probability updates. The decoder looks instruction-throughput bound now, not latency bound.

Safety: ASan+UBSan build fuzzed with 600 byte-flip, truncation and shrunk-size streams, no findings. No NEON intrinsics were needed.

## Questions for me (not yet answered)

1. Is inline aarch64 asm (with a portable C fallback) acceptable for the "generic C, NEON only with a portable path" rule, or must the gain be reachable in pure C? Pure C measured 105 MB/s, asm 131 MB/s.
2. The fast path requires 128 spare input bytes and reads input without end checks only inside that window. Is that bounds-check argument enough for the held-out malformed-input check, or do you want a stricter proof?
3. Decode speed now has about 30% headroom over the gate. Spend it on M2 (matched literals) first, or on a bigger model change?
