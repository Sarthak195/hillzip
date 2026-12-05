# Brief: draft the README's "Inside the compressors" section

Model: Sonnet (effort high), one background sub-agent, read-only. Written by the main agent on 2026-12-05 while the final checks ran. The exact prompt follows.

---

You are drafting one README section for a git repo of two lossless compressors. Read-only task: do not edit, create, commit or build anything in the repo; do not run git commands that change state (no checkout, no stash). Plain `git log`, `git show`, `git grep` and reading files are fine.

Repo: C:/Users/Sarthak/Documents/hillzip (Git Bash available). Branch main, commit 31aefde. Two tracks, each a standalone C program (gnu11, libc and libm only) that reads stdin and writes stdout: `max/` (aims at smaller output than xz -9e while being faster) and `fast/` (aims at smaller output than brotli -11 with faster decoding). Sources are in max/src and fast/src with a Makefile in each track. Commit subjects (`git log --format='%h %s' main -- max` and `-- fast`) summarize what each round added. Ignore results/, prompts.md, prompts/, bench/ and climb/: you only need the code.

Write the section "## Inside the compressors" with two subsections, "### max" and "### fast". For each, 5 to 8 bullets. Each bullet names one concrete mechanism as the code implements it today, with its real parameters taken from the code (for example window size, match finder type and depth, how literals and matches are modelled, entropy coder, adaptation, filters for executables/images/audio, stored mode for incompressible data, checksum, container header). Then one short closing paragraph (2 to 3 sentences) on why max is smaller but slower to decode and fast is faster to decode, grounded in the coders each uses.

Rules:
- Every number and claim must come from the code at main. If the code and a commit message disagree, follow the code. If you cannot confirm something, leave it out.
- Plain words for a technical reader, no marketing, no em-dash characters (use commas, colons or parentheses). At most 380 words for the whole section.
- Return two parts: (1) the markdown section, ready to paste; (2) a list "Evidence" with one line per factual claim: the claim in a few words and the file:line that shows it. Keep the whole answer under 900 words.
