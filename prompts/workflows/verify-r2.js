export const meta = {
  name: 'hillzip-verify-plan-r2',
  description: 'Adversarial review of round-2 code (decoder safety, generic-only, integrator scope, portability) plus independent round-3 job menus',
  phases: [
    { title: 'Review', detail: 'five finders, one per dimension' },
    { title: 'Verify', detail: 'two skeptics per finding with different lenses; HARD judge on split votes or high severity' },
    { title: 'Plan', detail: 'two independent planners per track draft round-3 jobs (analysis only, no code changes)' },
  ],
}

const CHEAP = { model: 'sonnet', effort: 'medium' }
const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }
const A = args
const MAX_VERIFY = 15

const FINDINGS = {
  type: 'object',
  properties: {
    findings: {
      type: 'array',
      items: {
        type: 'object',
        properties: {
          title: { type: 'string' }, file: { type: 'string' }, line: { type: 'number' },
          severity: { type: 'string', enum: ['high', 'medium', 'low'] }, category: { type: 'string' },
          claim: { type: 'string' }, trigger: { type: 'string' }, evidence: { type: 'string' },
        },
        required: ['title', 'file', 'line', 'severity', 'category', 'claim', 'trigger', 'evidence'],
      },
    },
    checked: { type: 'string' },
  },
  required: ['findings', 'checked'],
}
const VERDICT = {
  type: 'object',
  properties: {
    verdict: { type: 'string', enum: ['real', 'refuted', 'uncertain'] },
    severity: { type: 'string', enum: ['high', 'medium', 'low', 'none'] },
    reasoning: { type: 'string' }, repro: { type: 'string' },
  },
  required: ['verdict', 'severity', 'reasoning', 'repro'],
}
const PLAN = {
  type: 'object',
  properties: {
    track: { type: 'string' },
    jobs: {
      type: 'array',
      items: {
        type: 'object',
        properties: {
          title: { type: 'string' }, what: { type: 'string' }, why: { type: 'string' },
          est_size_gain_pct: { type: 'number' }, speed_cost: { type: 'string' }, risk: { type: 'string' },
          owns_files: { type: 'string' }, conflicts: { type: 'string' },
        },
        required: ['title', 'what', 'why', 'est_size_gain_pct', 'speed_cost', 'risk', 'owns_files', 'conflicts'],
      },
    },
    top_pick: { type: 'string' }, notes: { type: 'string' },
  },
  required: ['track', 'jobs', 'top_pick', 'notes'],
}

const COMMON_R = `Context: hillzip is a lossless compressor built by a supervised agent hill-climb (a take-home project). Two tracks live in one repo:
- max/: LZ77 + adaptive binary range coder (LZMA-like). Stream: 15-byte header ("HZ", version byte 3, u64 LE original size, u32 LE CRC32C of the original data), then a u32 LE filter side-data length, the side bytes, then the range-coded LZ body. See max/src/main.c and hz.h.
- fast/: LZ77 + canonical Huffman literals in 4 streams + FSE/tANS sequence coding, in 128 KiB blocks. Stream: 15-byte header ("HF", version byte 1, u64 LE size, u32 LE CRC32C), then the blocks. See fast/src/main.c, hf.h, dec.c, fse.h.
Round 2 merged these owner-approved jobs into main:
- max: M6 reversible pre-filters (x86 BCJ on E8/E9, a zigzag 16-bit sample filter with left, stereo-lag and median-edge 2D predictors in byte planes, a byte-lane delta for strides 3/4/6/8) chosen per 256 KiB block and signalled in the side data (new filter.c/filter.h, hook in main.c); M4 faster encoder (lockstep bt4 match finder, NEON length-run relaxation in the optimal parser with a scalar #else path; stream byte-identical); M5 16-bit probability contexts with a use-count adaptation ladder (rc.h, lz.c; decode side changed); X1 CRC32C of the original data (crc.h, main.c).
- fast: F1 optimal parser with a binary-tree match finder (encoder only: parse.c, mf.c, mf.h); F3 FSE/tANS sequence coding with context-selected tables and new/reuse/RLE/unused table modes (new fse.c/fse.h, seqenc.c, dec.c, hf.h); X1 CRC32C (crc.h, main.c).
Repo: C:/Users/Sarthak/Documents/hillzip (git; use Git Bash). Before the round: 0243f2e. After: 69b70df. Start from \`git -C C:/Users/Sarthak/Documents/hillzip diff 0243f2e 69b70df -- max/ fast/\`. Do not modify the repo in any way (no edits, commits, branches, worktrees or checkouts). Do not open results/, prompts.md or prompts/: they hold held-out data and the owner's notes, which must stay unseen, and you do not need them.
Bench VM for experiments: ssh alias hzb (aarch64 Neoverse-V2, Ubuntu 24.04, gcc 13 with ASan and UBSan; x86_64-linux-gnu-gcc and qemu-x86_64 are installed). Copy the code there with \`git -C C:/Users/Sarthak/Documents/hillzip archive 69b70df max fast | ssh hzb "mkdir -p /work/<dir> && tar -xf - -C /work/<dir>"\`, using a unique <dir> such as rv-<your label>. Build with \`make -C max\` or \`make -C fast\` (output build/hz), or by hand with your own flags, for example -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all. Sample inputs: /data/climb/<file> (Silesia: dickens mozilla mr nci ooffice osdb reymont samba sao webster x-ray xml); cut a few hundred KB with head -c. On the VM: use only your /work/<dir>, prefix runs with \`nice -n 19\`, keep each run under 2 minutes, never use sudo, never touch /srv or /opt, and remove your dir when done. The laptop has no C compiler and no jq: parse with python.
Rules the code had to meet: the decoder is bounds-checked on malformed input (never crashes, never reads or writes out of bounds, no undefined behaviour, exits 1 with a message); single-threaded C gnu11 with libc and libm only; NEON, inline asm and CRC intrinsics only with a portable #else path; generic only (no constants, tables or detection tuned to specific corpus files).
Already done by the main agent: the round-1 decoders passed 2,100 ASan/UBSan fuzz cases (byte flips, truncation, garbage bodies, forged sizes). It is now re-running a larger fuzz on the round-2 code, plus x86-64 cross builds and cross-architecture round trips. Your value is what random fuzzing misses: specific code paths reasoned end to end, with a crafted input when you suspect a bug.
Report only real problems you can point to (file:line and a concrete trigger); no style comments. Severity: high = memory-unsafe, crash, hang or wrong output on some input, or a broken project rule; medium = a robustness or portability defect with a narrow trigger; low = minor. In "checked", list briefly what you examined and found sound, so coverage is visible.`

const jobsList = A.jobs.map(j => `${j.id} (${j.track}): ${j.idea}`).join('\n')

const DIMS = [
  {
    key: 'max-decoder', tier: HARD,
    prompt: `${COMMON_R}
Your dimension: memory safety and robustness of the MAX decoder on malformed input. Read every decode-side line changed in 0243f2e..69b70df under max/src (filter.c/filter.h inverse filters and side-data parsing, main.c header and CRC handling, rc.h and lz.c decode-side changes from M5) and the unchanged code they call. Check: every length, count, mode, stride, width, block size and offset read from the side data or the body is validated before use; integer overflow in size arithmetic (side length versus input length, per-block sizes, block count times block size); allocation from forged sizes; loops that might not terminate on garbage; division or modulo by a stream-controlled zero; shifts by >= the type width; reads of uninitialised memory; inverse filters on blocks shorter than their stride or row width, or on the last partial block; that the CRC check cannot be bypassed. For each suspected bug, try to trigger it on the VM with an ASan/UBSan build and a crafted stream (make a real stream with \`hz c\`, then patch bytes with python), and report what happened.`,
  },
  {
    key: 'fast-decoder', tier: HARD,
    prompt: `${COMMON_R}
Your dimension: memory safety and robustness of the FAST decoder on malformed input. Read every decode-side line changed in 0243f2e..69b70df under fast/src (fse.c/fse.h table construction and decoding, dec.c sequence section, table modes, hf.h, main.c header and CRC) and the unchanged code they call. Check: FSE tables built from untrusted normalized counts (counts summing to exactly 1 << tableLog, tableLog bounds, alphabet-size bounds, low-probability symbols, the spread step and table overflow); table modes (reuse when no previous table exists, for example in the first block or after an RLE or unused mode; RLE symbol range; unused streams that are still read); context-selected table indices staying in range; the backward bitstream (reads past its start, initial state reads, zero-length streams, all four interleaved streams); sequence execution (offset <= bytes produced, match and literal lengths within the output and within the decoded literals, rep offsets before any match); decode state carried across blocks being poisoned by a malformed earlier block; the CRC check order. For each suspected bug, try to trigger it on the VM with an ASan/UBSan build and a crafted stream (make a real stream with \`hz c\`, then patch bytes with python), and report what happened.`,
  },
  {
    key: 'generic-only', tier: STANDARD,
    prompt: `${COMMON_R}
Your dimension: the generic-only rule. The held-out corpus that checks generalisation contains no images or audio, so tuning of M6's sample and image filters to Silesia files would go unnoticed there; this review is the check. Read all new code in 0243f2e..69b70df (above all max/src/filter.c, and also the context choices in fast/src/seqenc.c and dec.c, the counter ladder in max/src/rc.h, and parser constants in fast/src/parse.c) and list every numeric constant, candidate list, threshold, width, stride or magic value. For each, decide whether it is generic (a standard choice, or a value searched over a broad range from data statistics) or plausibly tuned to specific Silesia files. Silesia facts (bytes and content): dickens 10192446 English text; mozilla 51220480 tar of executables; mr 9970564 16-bit MRI image data; nci 33553445 chemical database text; ooffice 6152192 an x86 DLL; osdb 10085684 a MySQL database; reymont 6627202 Polish text; samba 21606400 tar of source code and binaries; sao 7251944 star catalogue of 28-byte binary records; webster 41458703 dictionary in HTML; x-ray 8474240 a 12-bit X-ray image stored as 16-bit samples; xml 5345280 tar of XML files. Red flags: a row-width list that holds exactly the widths of mr or x-ray and little else; a stride that only one file uses; a threshold that exists to switch one file on; detection by size, name or magic string. Use \`git log -p climb/r2-M6\` (and the other round-2 branches) to see how constants were chosen. You may measure on the VM, for example how a filter's detection behaves on other 16-bit data you synthesise. Report each suspicious constant as a finding with what would make it generic; list the generic ones under "checked".`,
  },
  {
    key: 'integrator-scope', tier: STANDARD,
    prompt: `${COMMON_R}
Your dimension: did the two integrator agents stay within scope? The owner approved exactly these jobs:
${jobsList}
Integrators may merge or cherry-pick approved branches, port an approved job onto the merged base, and resolve conflicts so that approved jobs work together, including small fixes needed for them to combine correctly. They may not add ideas of their own (new heuristics, tuning, features), however small. Integrator branches: climb/r2-max-merge (merged into main as d2249d5) and climb/r2-fast-merge (merged as c3bf4df); climb/r2-fast-merge-f2 is an unmerged attempt. Proposer branches: climb/r2-M4, climb/r2-M5, climb/r2-M6, climb/r2-X1, climb/r2-F1, climb/r2-F2, climb/r2-F3. Check:
(1) every non-merge commit on the merge branches that is not on a proposer branch (known so far: fd84a5e and 0f10e8e on max, 7e0dfc8 on fast, 00f6f78 on the f2 attempt);
(2) every merge commit on the merge branches for content present in neither parent ("evil merges"): use \`git show --cc <merge>\` and compare \`git diff <merge>^1 <merge>\` with the second parent's own changes. The fast integrator reported adding "table-state save/restore around trial encodes" so that F1 and F3 combine; find where that change went and judge it;
(3) that main's max/ equals climb/r2-max-merge's and main's fast/ equals climb/r2-fast-merge's.
Classify every change that is not a plain merge as a combination fix (allowed), a port (allowed) or a new idea (not allowed). Report the new ideas as findings; summarise everything else under "checked" with commit ids.`,
  },
  {
    key: 'portability-ub', tier: STANDARD,
    prompt: `${COMMON_R}
Your dimension: portability, undefined behaviour and determinism in all code changed in 0243f2e..69b70df (encoder and decoder, both tracks). Check: every NEON, inline asm and __crc32c* use has a portable #else path computing exactly the same result (M4's NEON length-run relaxation and its scalar path must give the same parse, or output differs by architecture; the CRC32C table fallback must match the hardware instructions, reflected polynomial 0x82F63B78); unaligned loads and stores done through pointer casts instead of memcpy; strict aliasing; shifts by >= the width or of negative values; __builtin_clz/ctz on zero; signed overflow; int or u32 truncation of sizes for inputs over 2 or 4 GiB (inputs up to 1 GB must work; larger ones must fail cleanly rather than corrupt); endianness (say whether the format assumes a little-endian host, and whether a big-endian host would silently write incompatible streams); reads of uninitialised memory in the encoder that could make output differ between runs or architectures; reliance on compiler-specific behaviour. The main agent is already running x86-64 cross builds and cross-architecture round trips, so concentrate on paths a round trip on two architectures would not reveal.`,
  },
]

function verifyPrompt(f, k) {
  const lens = k === 0
    ? 'Lens: read the code path end to end (callers, callees, every check on the way) and decide whether the claimed behaviour can actually happen.'
    : 'Lens: test it empirically. For decoder-safety or portability claims, build on the VM and try to trigger it (ASan/UBSan build, crafted input, or the x86-64 cross build under qemu). For scope or generic-only claims, check the git history and the exact constants against the facts given.'
  return `${COMMON_R}
You are verifying one finding from a code review of round 2. Try to refute it: show that the path cannot be reached, that an existing check prevents it, or that the claimed effect does not happen. A reproduction or a cited check beats an argument. If you cannot decide either way, answer "uncertain".
${lens}
Finding (JSON): ${JSON.stringify(f)}
Return: verdict (real, refuted or uncertain); severity if real (high, medium or low; "none" if refuted); reasoning (at most 5 sentences, citing file:line); repro (what you ran and what happened, or "none").`
}

function judgePrompt(f, votes) {
  return `${COMMON_R}
You are the final judge for one finding from a code review of round 2: its two verifiers disagreed, or it is high severity. Decide on evidence: read the code yourself and, if it concerns malformed input or portability, try to reproduce it on the VM.
Finding (JSON): ${JSON.stringify(f)}
Verifier verdicts (JSON): ${JSON.stringify(votes)}
Return: verdict (real, refuted or uncertain); severity; reasoning (at most 6 sentences, citing file:line); repro.`
}

const PLAN_COMMON = `You are planning round 3 of a supervised agent hill-climb for hillzip, a lossless compressor written for a take-home whose brief says: an agent can hill-climb a much better compression algorithm, because the blocker to better compression is the amount of specialised code needed to squeeze out the last bits. The owner approves each round's jobs; your output is a menu of candidate jobs for one track, which the main agent will present to the owner. Do not change any code, do not run anything on the bench VM, and do not open results/, prompts.md or prompts/ (they hold held-out data and the owner's notes, which must stay unseen). Read the code at main (69b70df) in C:/Users/Sarthak/Documents/hillzip (Git Bash), the climb journals climb/max.jsonl and climb/fast.jsonl, and the git log of the climb/r1-* and climb/r2-* branches.
Both tracks are measured on Silesia (12 files, 211,938,580 bytes) by a trusted scorer using single-thread CPU time. A job scores ok only if every file round-trips byte-exactly and both speed gates hold.
- max: LZ77 + adaptive binary range coder (LZMA-like: optimal parser, bt4 match finder, matched literals, rep matches, short rep, 16-bit counters with a fast-start ladder) plus M6 pre-filters and a CRC32C. Now 46,612,419 bytes (xz -9e: 48,456,004); compress 3.50 MB/s (gate 2.28, so about 50% headroom); decompress 112.6 MB/s (gate 100, about 12% headroom).
- fast: LZ77 with a whole-file window, optimal parser (F1), canonical Huffman literals in 4 streams, FSE sequences with context-selected tables (F3), 128 KiB blocks, CRC32C. Now 51,508,211 bytes (brotli -11: 49,564,563, so 3.9% bigger; zstd -19: 52,910,457); compress 1.95 MB/s (gate 0.67); decompress 407 MB/s (gate 376, about 8% headroom; zstd -19 decodes at about 700 MB/s, brotli -11 at 365).
Per-file now on Silesia (bytes):
${A.perfile.max}

${A.perfile.fast}

${A.perfile.fast_vs_zstd}
What round 2 learned (the agents' reports; sizes verified by re-scoring):
- M4: the encoder got 43% faster at identical bytes; the remaining compress cost is match-finder cache misses.
- M5: 16-bit counters with a fast-start ladder gained only 0.045%; any single adaptation rate loses 0.4-0.9% on mozilla and samba, while faster rates gain up to 0.5% on text.
- M6: filters gave -3.4% (ooffice with x86 BCJ; mr and x-ray with 16-bit predictors). Dead ends: byte-plane transposition hurt sao by 8%; 0F 8x jump BCJ and E8-only BCJ lost on ooffice; mozilla gained nothing from x86 BCJ (the agent reported it is not x86 code; a BSR filter gained 0.16%); osdb has variable-length records, so no stride.
- F1: optimal parsing gave -10.5% and has converged (deeper search, more passes, bigger hashes and other block sizes each moved total_out by 0.3% or less); its prices are still Huffman-based, while sequences now use FSE.
- F2: context-modelled literals (2 to 8 Huffman tables chosen by the previous byte) gave -1.5% alone and -0.7% on top of F1+F3, but decode fell to 379 MB/s, and below the 376 gate once the checksum was added; it is parked on branch climb/r2-fast-merge-f2.
- F3: FSE with context tables gave -3.65%; table headers cost about 0.4%; it suggested bigger blocks (HF_BLOCK_LOG 17 to 18 or 19, which needs a wider literal-length alphabet).
- Integrators: max has compress headroom to spend but little decode headroom; fast needs a faster decode path before F2 fits.
Constraints for jobs: measurable on Silesia with the scorer; generic only (no tuning to specific files); decoder bounds-checked on malformed input; single-threaded C; NEON allowed with a portable path. Jobs in one round run in parallel on separate branches and are merged afterwards, so give each job the files it owns and name the jobs it would conflict with. Calibrate estimates: round-2 estimates were often 2-5x too optimistic (M5 estimated 0.5-1% and got 0.045%; F2 estimated 2-4% and got 1.5%), so justify each number from the per-file gaps, the code and the journals.
Return: track; jobs (at most 6, best first: title, what, why, est_size_gain_pct as a number, speed_cost, risk, owns_files, conflicts); top_pick; notes (at most 4 sentences).`

const PLANNERS = [
  { key: 'max-gain', track: 'max', lens: 'Lens: the largest calibrated size gains reachable within the gates in one round, including jobs that buy speed headroom when a model gain needs it.' },
  { key: 'max-bold', track: 'max', lens: 'Lens: think like the authors of xz, zstd and brotli and of context-mixing compressors. Which structural change would move this track most, even if it takes a whole round? Include at least one bold job and at least one cheap, near-certain win.' },
  { key: 'fast-gain', track: 'fast', lens: 'Lens: the largest calibrated size gains reachable within the gates in one round, including jobs that buy decode headroom so parked gains (F2) fit.' },
  { key: 'fast-bold', track: 'fast', lens: 'Lens: think like the authors of zstd and brotli. Which structural change would close the 3.9% gap to brotli -11 while keeping decode above the gate? Also consider the stretch goal: xz -9e size (48,456,004 bytes) at brotli -11 decode speed (>= 365 MB/s). Include at least one bold job and at least one cheap, near-certain win.' },
]

phase('Review')
const planP = parallel(PLANNERS.map(p => () =>
  agent(`${PLAN_COMMON}\nYour track: ${p.track}. ${p.lens}`, { ...STANDARD, label: `plan:${p.key}`, phase: 'Plan', schema: PLAN })
    .then(r => r && { ...r, planner: p.key })))
const reviews = await parallel(DIMS.map(d => () =>
  agent(d.prompt, { ...d.tier, label: `review:${d.key}`, phase: 'Review', schema: FINDINGS })
    .then(r => r && { ...r, dim: d.key })))

const coverage = reviews.filter(Boolean).map(r => ({ dim: r.dim, checked: r.checked, n: r.findings.length }))
const failedDims = DIMS.map(d => d.key).filter(k => !reviews.find(r => r && r.dim === k))
if (failedDims.length) log(`No result from review dimensions: ${failedDims.join(', ')}`)
const rank = { high: 0, medium: 1, low: 2 }
const seen = new Set()
const all = []
for (const r of reviews.filter(Boolean)) {
  for (const f of r.findings) {
    const key = `${f.file}:${f.line}:${f.category}`
    if (seen.has(key)) continue
    seen.add(key)
    all.push({ ...f, dim: r.dim })
  }
}
all.sort((a, b) => rank[a.severity] - rank[b.severity])
const toVerify = all.slice(0, MAX_VERIFY)
const dropped = all.slice(MAX_VERIFY)
log(`${all.length} findings after dedup; verifying ${toVerify.length}${dropped.length ? `; NOT verified (cap ${MAX_VERIFY}): ${dropped.map(f => `${f.severity} ${f.file}:${f.line}`).join(', ')}` : ''}`)

phase('Verify')
const verified = await parallel(toVerify.map((f, i) => async () => {
  const votes = (await parallel([0, 1].map(k => () =>
    agent(verifyPrompt(f, k), { ...STANDARD, label: `verify:${i}:${k === 0 ? 'read' : 'test'}`, phase: 'Verify', schema: VERDICT })))).filter(Boolean)
  const real = votes.filter(v => v.verdict === 'real').length
  const refuted = votes.filter(v => v.verdict === 'refuted').length
  let final = votes.length === 2 && real === 2 ? 'real' : votes.length === 2 && refuted === 2 ? 'refuted' : 'split'
  let judge = null
  if (final === 'split' || (f.severity === 'high' && real >= 1)) {
    judge = await agent(judgePrompt(f, votes), { ...HARD, label: `judge:${i}`, phase: 'Verify', schema: VERDICT })
    if (judge) final = judge.verdict
  }
  return { ...f, votes, judge, final }
}))

const plans = (await planP).filter(Boolean)
const confirmed = verified.filter(Boolean).filter(v => v.final === 'real')
log(`confirmed ${confirmed.length} of ${toVerify.length} verified findings; ${plans.length} plans`)
return { confirmed, verified: verified.filter(Boolean), dropped, coverage, failedDims, plans }
