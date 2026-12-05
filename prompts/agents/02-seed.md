# Brief 02: seed compressor hz v0 (agent-written)

- **Written by:** the main agent (Claude Opus). Not my words.
- **Given to:** a general-purpose sub-agent, Sonnet tier, high effort, run in the background.
- **When:** 2026-12-05, after the VM, corpora and scoring harness were up.
- **What came back:**
  - The seed: `src/` with `rc.h` (range coder), `mf.c` (hash-chain match finder), `lz.c` (model, parser, decoder) and `main.c` (CLI). It now lives in `max/src/`.
  - Score: 55,508,642 bytes on Silesia (ratio 3.82), 3.66 MB/s compress, 107 MB/s decompress. The main agent re-ran `bench/score` itself and got the same size.
  - Malformed-input checks: 200 random byte flips and 100 truncations, with no crashes.

## Prompt (verbatim)

```
Write the seed version (v0) of "hillzip", a lossless general-purpose compressor in C, in the git repo C:\Users\Sarthak\Documents\hillzip (branch main, already has Makefile, bench/, README.md). Context: this is a take-home for a startup. The CTO claims an agent can "hill climb a much better compression algorithm" than brotli/zstd. Your seed is the starting point. Later agent rounds will each improve one part, so clean modular structure matters more than squeezing ratio now. The repo's README and git history are all prior work. Nothing in src/ exists yet.

Hard requirements (the scoring harness enforces them):
- C (gnu11), libc and libm only, single-threaded, no SIMD intrinsics needed. Built by the existing Makefile: `gcc -O2 -march=native` over src/*.c into build/hz. Target is the bench VM, aarch64 Neoverse-V2 Ubuntu 24.04 with gcc 13. Code must also compile warning-free under -Wall -Wextra on x86-64.
- CLI: `hz c` reads all of stdin and writes the compressed stream to stdout. `hz d` does the reverse. Exit non-zero with a message on stderr on bad args, bad input or truncated input. No file names are ever passed.
- The output must be self-contained. Store the original size in a header. No external or embedded dictionaries.
- Inputs range from 0 bytes up to 1 GB. Handle empty input, and 1-byte and short inputs, correctly.
- Decoder hygiene: never read or write out of bounds on malformed input. Check match distance <= bytes produced so far, output <= declared size, and input exhaustion. Return an error rather than crash.
- Must pass the harness: run `bench/score` from the repo root, in Git Bash. It ships the tree to the VM over ssh (alias hzb is set up), builds, round-trips all 12 Silesia corpus files byte-exactly, and prints JSON. It needs .ok == true. That means roundtrip_ok, decode >= 50 MB/s and compress >= 1 MB/s, both in CPU time over the whole 211.9 MB corpus. The stripped binary must be <= 1 MiB. The local Windows machine has NO C compiler and no jq, so do all builds and tests through bench/score, or over `ssh hzb` in /work/<your-own-dir>. Parse JSON locally with python. Do not touch /srv on the VM. Do not run sudo. Do not modify bench/ or the Makefile beyond adding flags.

Design for v0 (an LZMA-flavoured design, written from scratch, not copied from any codebase):
- Range coder: adaptive binary range coder with 12-bit probabilities and shift-5 adaptation, carry-less or LZMA-style carry handling, and bit-tree helpers. Put it in src/rc.h, with static inline functions.
- Match finder: hash chains (or binary tree) over a window covering the whole input, up to 64 MiB, with a configurable chain depth. Use lazy matching: check pos+1 before committing. Put it in src/mf.c / src/mf.h.
- LZ symbols, coded in src/lz.c:
  - an is-match flag, with context = state (last few symbol kinds) x low position bits;
  - literals coded bit-by-bit with an order-1 context (high bits of the previous byte);
  - match length via short/mid/long bit-trees;
  - distance via slot (log2 bucket) bit-tree plus direct low bits;
  - at least one repeat-offset ("rep0") symbol.
  Keep model sizes and contexts in a small param struct so future agents can tune them.
- src/main.c: CLI, I/O, header (magic "HZ" + version byte + u64 original size).
- A short comment at the top of each file says what it does. No essays.

Done means:
1. bench/score prints .ok == true. Report total_out (compressed bytes for 211,938,580 input bytes), c_mbps and d_mbps.
2. A tiny self-check: round-trip empty, 1-byte, 1 MB of zeros and 1 MB of random bytes through the binary on the VM. Also confirm `hz d` on a truncated or garbage stream exits non-zero without crashing.
3. Commit locally on main with explicit paths (git add src/... never -A), a conventional message such as "feat(seed): hz v0 LZ77 + binary range coder". Do not push. Commit after each working step so a crash means resume, not redo.
4. Write climb/journal.jsonl with exactly one line: {"iter":0,"commit":"<sha>","total_out":N,"c_mbps":x,"d_mbps":y,"change":"seed v0: <one-line design>","kept":true}.

For reference, these baselines are expected on this corpus (published lzbench numbers; our VM's own baselines are being measured separately): zstd -22 about 52.3 MB, brotli -11 about 50.4 MB, xz -9 about 48.8 MB, gzip -9 about 67.6 MB. A reasonable v0 lands around 52-60 MB. Do not spend long tuning, because the climb will do that. Correctness and clean structure come first.

Return a short structured result: score JSON summary (ok, total_out, ratio, c_mbps, d_mbps, bin_bytes, and the per-file out sizes), commit sha, the self-check results, and any known limitation in one line each.
```
