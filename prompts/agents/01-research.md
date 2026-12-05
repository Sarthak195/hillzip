# Brief 01: research (agent-written)

- **Written by:** the main agent (Claude Opus). Not my words.
- **Given to:** a general-purpose sub-agent, Sonnet tier, high effort, run in the background.
- **When:** 2026-12-05, right after the brief was read from the post's image.
- **What came back:** a sourced report:
  - "The one from facebook" is most likely Zstandard. Meta's OpenZL wins only on structured data.
  - Silesia, enwik8/9 and Canterbury download links and sizes.
  - Published Silesia numbers: brotli -11 about 50.4 MB, zstd -22 about 52.3 MB, xz -9 about 48.8 MB.
  - Prior LLM-evolved compressors: MinEvolve, AgentGC and "The Case for Synthesized Data Compression". They score candidates on ratio, with a hard round-trip gate.

## Prompt (verbatim)

```
Research brief for a take-home project. Return a concise structured report (under 900 words), every factual claim with a source URL. Today is 2026-12-05.

Context: a startup CTO posted a Slack screenshot as a public "side quest": someone shared github.com/google/brotli ("better than gzip apparently"); the CTO replied "it is. there is one from facebook that's even far better. but interestingly I think you can just hill climb a much better compression algorithm using neon now, because the biggest blocker to having better compression is simply the amount of JIT-style code you have to write for squeezing the last bit, and agent can do it so you can come up with much more novel compression algorithms." The candidate must build a novel lossless compressor via agent-driven hill-climbing and show it beats the baselines. We have NOT built anything yet. A web search already found "Gemini 4 Neon" (Google coding-agent model, launched 2026-11-18); "neon" could alternatively mean ARM NEON SIMD; the user will confirm which.

Answer these:
1. "The one from facebook that's even far better": is it Zstandard, or Meta's OpenZL (format-aware compression framework, announced ~Oct 2025)? Give OpenZL's current status (repo, license, latest release, what data it wins on, published benchmark numbers vs zstd/xz), and zstd's latest version.
2. Standard lossless benchmark corpora and their exact download URLs and sizes: Silesia corpus, enwik8/enwik9, Canterbury/large, and any web-content corpus (HTML/JS/CSS/JSON) relevant to brotli's HTTP use case. Note licensing for redistributing them.
3. Published reference numbers on Silesia (total compressed size, compress and decompress MB/s) for: gzip -9, brotli -11 (and large-window), zstd -19 and --ultra -22 (and --long), xz -9e, and strong slow compressors (lzma, zpaq, paq8px, cmix, nncp) for ratio context. A table from a reputable benchmark (e.g., lzbench, Matt Mahoney's LTCB for enwik, squash) is ideal.
4. Prior work on LLM/agent-driven discovery or hill-climbing of compression algorithms (e.g., AlphaEvolve or OpenEvolve-style evolutionary coding, "LLM-discovered compressors", program synthesis for compression, 2024-2026). What did they achieve and how did they score candidates?
5. The most promising technique families for a compressor that beats brotli -11 and zstd -19 on ratio while decoding at a practical speed (say >= 50 MB/s): e.g., better entropy coding (ANS/tANS, adaptive binary arithmetic coding as in LZMA), optimal parsing, repeat-offset modeling, context-mixing-lite, format-aware/structure-aware transforms, preprocessing filters (BCJ, delta, text transforms like those in brotli's static dictionary). Name which ones beat which baseline on which data, with sources.
Keep it factual; mark anything you could not verify as UNVERIFIED.
```
