export const meta = {
  name: 'paca-v4-static-check',
  description: 'Read-only review of upstream paca v4 (d49c133): integrity checks, the MinGW silent corruption, Linux build/JIT, fairness, decoder safety; adversarially verified; plus a VM test plan',
  phases: [
    { title: 'Read', detail: '7 readers, one focus each, read-only' },
    { title: 'Verify', detail: '2 skeptics per finding that matters, HARD judge on split or high severity' },
    { title: 'Synthesize', detail: 'answers, verified findings, VM test plan, README impact' },
  ],
}

const CHEAP = { model: 'sonnet', effort: 'medium' }
const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }

const REPO = 'C:/Users/Sarthak/AppData/Local/Temp/claude/s/548196222269/scratchpad/paca-src/repo'
const HZ = 'C:/Users/Sarthak/Documents/hillzip'

const CONTEXT = `
CONTEXT (facts, do not re-derive):
- paca is Runable's open-source compressor (github.com/runablehq/paca, MIT). A local clone is at ${REPO}, checked out at d49c133 ("PACA v4: 100% 4-Arena Pareto Sweep", pushed 2026-12-05 14:05 UTC). Earlier commits in the same clone: 93e6b64 (portability, tested by us), 7253b5b (v3, tested by us). Use git -C "${REPO}" log/show/diff to compare (e.g. git -C "${REPO}" diff 93e6b64 d49c133 -- codec/paca_codec.c).
- v4 adds levels -1..-10: -1 PACA-Turbo (codec/paca_turbo.c, codec/paca_turbo_arm64.S), -2..-6 PACA-Fast (codec/paca_fast_*.c, JIT decoder codec/paca_fast_jit.c), -8 PACA-Fast-DP, -7/-9 the v3 archival path (codec/paca_codec.c etc.), -10/--max PACA-Ultra (codec/paca_ultra_bwt.c, codec/paca_ultra_lz.c, R-D competition with v3-9). Claims and numbers: README.md and codec/PACA_V4_REPORT.md; raw results codec/*_v4_results.json.
- We (the hillzip project, ${HZ}, read-only for you) already tested paca 7253b5b and 93e6b64 on Linux ARM64 (GCP Axion Neoverse-V2, Ubuntu 24.04, clang 18): see ${HZ}/results/paca/NOTES.md, ${HZ}/results/paca/review.json (earlier static review), ${HZ}/results/x/summary.md. Established there:
  * paca checked a CRC32C of the compressed stream before decoding, and stored a CRC32C of the original data but never checked it (7253b5b codec/paca_codec.c:1180).
  * paca -9 SILENTLY CORRUPTED a 50 MB blind slice: the first 50,000,000 bytes of the tar inside the MSYS2 package mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst (Windows x86-64 PE executables/DLLs and COFF .a archives). Compress and decompress both exited 0; the output differs from the input in exactly 100 bytes, the first at byte offset 349,380. 7253b5b and 93e6b64 write identical bytes and fail identically. Our other codecs round-trip that file.
  * paca -9 (both builds) also never finished compressing another 50 MB MinGW slice (same tar, bytes 100,000,000..150,000,000): stopped after 155-400 s CPU where 50 MB normally takes 5-20 s.
  * 7253b5b needed a local patch to build on Linux (macOS-only includes in compiler/arm64_emit.c); 93e6b64 built with clang plus only -D_GNU_SOURCE (-std=c11 on glibc hides posix_memalign). The Apple-only JIT was off on Linux in those builds.
  * Our benchmark harness runs the CLI from stdin to stdout: "paca -N c < in > out" and "paca d < in > out", and measures user+sys CPU time of the whole process (fastest of N).
- Our own numbers for comparison (Silesia, 12 files, 211,938,580 bytes): hz-max 46,108,996 B; hz-fast 48,760,783 B (2.42 MB/s compress, 589 MB/s decompress); paca -9 (7253b5b) 48,882,035 B (3.37 / 480 MB/s on our VM); xz -9e 48,456,004 B; brotli -11 49,564,563 B.

RULES:
- Read-only. Do NOT build, compile, or execute any paca code, Makefile, script or binary on this machine (third-party code runs only on isolated VMs). Reading files, git log/show/diff/grep, and running your own small python (python -I) over paca's JSON result files is fine.
- Do not modify anything under ${HZ} or the clone.
- Every claim needs file:line evidence from d49c133 (say which commit if citing an older one). If you cannot confirm something from the code, say "unconfirmed" rather than guessing.
- No em-dashes in your output.
`

const FINDINGS_SCHEMA = {
  type: 'object',
  properties: {
    area: { type: 'string' },
    summary: { type: 'string', description: '3-6 sentences: what you found in this area' },
    answers: {
      type: 'array',
      items: {
        type: 'object',
        properties: {
          question: { type: 'string' },
          answer: { type: 'string' },
          evidence: { type: 'array', items: { type: 'string' } },
        },
        required: ['question', 'answer', 'evidence'],
      },
    },
    findings: {
      type: 'array',
      description: 'Concrete, checkable claims. Put every claim we might state publicly here with publish=true.',
      items: {
        type: 'object',
        properties: {
          id: { type: 'string' },
          title: { type: 'string' },
          severity: { type: 'string', enum: ['high', 'medium', 'low', 'info'] },
          publish: { type: 'boolean' },
          claim: { type: 'string' },
          evidence: { type: 'array', items: { type: 'string' } },
          vm_test: { type: 'string', description: 'How to confirm or reproduce on a Linux ARM64 VM, or empty' },
        },
        required: ['id', 'title', 'severity', 'publish', 'claim', 'evidence', 'vm_test'],
      },
    },
  },
  required: ['area', 'summary', 'answers', 'findings'],
}

const READERS = [
  {
    key: 'integrity', tier: STANDARD,
    prompt: `Focus: data integrity and the CLI in paca v4.
Questions:
1. For EACH level path (-1 Turbo, -2..-6 Fast, -7/-9 v3 archival, -8 Fast-DP, -10 Ultra incl. each of its sub-engines): which checksums are written, and which are VERIFIED on decode? Specifically: is the CRC32C of the ORIGINAL (decoded) data now checked anywhere (in 7253b5b it was stored but never checked at codec/paca_codec.c:1180)? Quote the exact code. What does "paca d" do and return on a mismatch (exit code, output written or not)?
2. The README says "Every level produces a framed, CRC32C-verified PACA bitstream" and "PACA_ERROR on corruption". Is that a check of the compressed stream, the decoded output, or both? Per level.
3. CLI (codec/paca_cli.c): how are -10 and --max parsed; are levels 1..10 all reachable; does stdin->stdout work for c and d ("paca -N c < in > out", "paca d < in > out"); exit codes on error.
4. Does the v4 format change mean old (7253b5b/93e6b64) -9 streams still decode, and does v4 -9 write the same bytes as 93e6b64 -9? Look at the diff of the v3 path (git diff 93e6b64 d49c133 -- codec/paca_codec.c codec/paca_lz.c codec/paca_internal.h codec/paca_transforms.c).`,
  },
  {
    key: 'mingw', tier: HARD,
    prompt: `Focus: the silent corruption of the MinGW slice by paca -9 (see CONTEXT), and the compression stall on another MinGW slice.
Hypothesis to test, not to assume: 100 differing bytes, sparse, in a tar of x86-64 PE binaries, looks like a non-invertible branch-call-jump (BCJ / E8-E9 / 0F8x) filter or another reversible transform that is not exactly reversible (stride/struct/VAL_DICT, columnar, tensor, img2d predictor) applied by the v3 -9 path. Read the -9 path's transforms and their inverses (codec/paca_transforms.c, codec/paca_struct.c, codec/paca_columnar.c, codec/paca_tensor.c, codec/paca_img2d.c, codec/paca_codec.c) and find the most likely code that makes decode(encode(x)) != x while both exit 0. Check exact invertibility conditions (e.g. a BCJ decoder whose condition reads bytes the encoder already rewrote; overlapping matches; tail handling at block edges; 32-bit wrap; buffer-boundary carries between blocks; filters chosen per block with a detector that differs between encode and decode).
Then: (a) did d49c133 change any of that code (git diff 93e6b64 d49c133 on those files)? (b) Does -10 (Ultra) route PE/x86 data through the same or a new filter ("exact-bijective x86 E8/E9+0F8x" in codec/paca_ultra_lz.c) and is THAT exactly invertible? (c) Likely cause of the compression stall (an O(n^2) or pathological match-finder/parser path on long runs of zeros or repeated structures?) with file:line.
Rank candidate causes with confidence, and give a concrete VM experiment to confirm each (e.g. cut a 1 MB window around byte 349,380 and round-trip it; tar --block-number to name the member at that offset; a env/flag to disable a transform if one exists).`,
  },
  {
    key: 'platform', tier: STANDARD,
    prompt: `Focus: building and running v4 on Linux ARM64 (Ubuntu 24.04, clang 18 and gcc 13, Neoverse-V2), which is where we will benchmark it.
Questions:
1. Does "make -j" (top-level Makefile and codec/Makefile) build the CLI on Linux aarch64 as published, with gcc (cc) and with clang? Any flags needed (e.g. -D_GNU_SOURCE for posix_memalign under -std=c11)? What does the CI (.github/workflows/ci.yml, ubuntu-24.04-arm job) actually build and test, and with which compiler and flags?
2. Is the ARM64 Micro-JIT now enabled on Linux aarch64 (in 93e6b64 it was Apple-only, codec/paca_tans.c:6-10)? For both the v3 tANS JIT and the new Fast JIT (codec/paca_fast_jit.c): the preprocessor guards, mmap/mprotect use (is memory ever writable and executable at once?), cache flush (__builtin___clear_cache), and the fallback if mmap PROT_EXEC fails. Does the Turbo assembly (codec/paca_turbo_arm64.S) assemble as ELF and get used on Linux?
3. Which code path will each level take on Linux aarch64 at runtime (NEON, JIT, asm, portable C)?
4. Threads: do any levels use multiple threads (pthread, OpenMP, "16-chain parallel LF")? Our harness counts user+sys CPU, so say which.
5. Memory: rough peak memory of -10 and -8 compress and decompress on a 50-100 MB input (we have 16 GB VMs).
6. Exact build command you would recommend for a fair, minimal-change build, and what to grep in the build log to confirm JIT/asm are compiled in.`,
  },
  {
    key: 'fairness', tier: STANDARD,
    prompt: `Focus: benchmark fairness and overfitting in v4.
Questions:
1. "Zero hardcoded domain dictionaries": search the code for embedded dictionaries, word lists, large static tables or trained models (grep for large initialised arrays, string tables, "dict", "xwrt", "words", "model"). For XWRT ("100%-learned"), what is the dictionary learned from: the input at compress time (and stored in the stream), or something built into the binary?
2. Special cases aimed at specific benchmark files: e.g. the DEC Alpha COFF filter (Silesia's "mozilla" file is tarred Tru64 UNIX, i.e. DEC Alpha, executables), detectors keyed on file names, sizes, magic values or hashes of Silesia/enwik8 files, per-file tuned parameters. Quote each with file:line and say which Silesia/enwik8 file it would match.
3. How were the four arenas measured (arena/bench.py: in-process vs CLI, threads, which timing, warmup, Apple M4 only)? How are "Local Train" and "Blind Holdout" built (corpora/build_corpus.py): are they generated by the same code from the same sources, and could the holdout have influenced tuning (commit history, reports)?
4. Anything in the reports (codec/PACA_V4_REPORT.md, speed_lab/SPEED_REPORT.md, turbo_lab/TURBO_REPORT.md) that contradicts the README's claims or our results in ${HZ}/results/paca/NOTES.md (e.g. the round-trip claims "100% SHA-256 bit-exact" vs our MinGW corruption, which they never tested).`,
  },
  {
    key: 'jit-turbo-safety', tier: HARD,
    prompt: `Focus: memory safety and code-generation safety of the new FAST decoders when fed MALFORMED streams: the Fast/Fast-DP JIT decoder (codec/paca_fast_jit.c, codec/paca_fast_lz.c decode side), and Turbo (codec/paca_turbo_arm64.S and codec/paca_turbo.c decode side).
Note first: any malformed stream must pass paca's stream CRC32C before decoding (an attacker can recompute it, so treat the CRC as no protection).
Questions:
1. Does any JIT-emitted machine code depend on bytes from the compressed stream (table contents, immediates, branch targets, instruction selection)? Could a crafted stream make the JIT emit attacker-chosen instructions or jump outside the emitted region? Quote the emitter.
2. Are W^X rules respected (never writable and executable at once)?
3. In the JIT'd loop, the asm and the C fallbacks: are literal lengths, match lengths, offsets (offset 0, offset > bytes produced so far), and output-end bounds checked before every copy/read? Any wild read/write reachable from a forged header (sizes, counts, table descriptions)? Integer overflow in size math?
4. Give each concern a severity and a concrete fuzz target (level, which header field or block to mutate) for an AddressSanitizer run on the VM. Note: ASan cannot see inside JIT code or hand-written asm, so say which concerns need the portable C path to be fuzzed instead and how to force it (build flag or define).`,
  },
  {
    key: 'ultra-safety', tier: STANDARD,
    prompt: `Focus: memory safety of the new ULTRA decoders on MALFORMED streams: codec/paca_ultra_bwt.c (XWRT dictionary decode, inverse BWT with the primary index and 16-chain LF, binary-S3 rANS) and codec/paca_ultra_lz.c (LZ decode, matchByte, inverse x86 E8/E9/0F8x and DEC Alpha filters), plus how codec/paca_codec.c dispatches -10 blocks.
Note: a malformed stream must pass paca's stream CRC32C first, but an attacker can recompute it.
Questions: are the BWT primary index, LF chain starts, symbol counts (sum must equal block size), rANS state/renormalisation reads, XWRT word indices, and LZ offsets/lengths all bounds-checked? Any allocation sized from an unchecked header field (a forged huge size)? Integer overflows in size math? Infinite loops (hang) on crafted input? Give each concern a severity, file:line, and a concrete fuzz target (which field to mutate) for an AddressSanitizer + UBSan run on the VM.`,
  },
  {
    key: 'claims-vs-us', tier: CHEAP,
    prompt: `Focus: what v4's own published numbers imply for our comparison. Use python -I (your own short script, kept outside the clone) over codec/silesia_v4_results.json, codec/enwik8_v4_results.json and codec/arena_v4_results.json; do all arithmetic in the script, not in your head.
1. For Silesia (sum over the 12 files) and enwik8: compressed BYTES per paca v4 level they report (at least -1, -6, -8, -9, -10), plus their compress and decompress MB/s. State the JSON field you used and whether totals match the README's bpb (bpb = 8*bytes/input_bytes).
2. Compare with ours (CONTEXT numbers, and enwik8 from ${HZ}/results/x/x-enwik8.jsonl, fields who/out/in): which paca v4 level is smaller than hz-max, which is smaller than hz-fast, by how much in percent. Their speeds are from an Apple M4 in-process; ours are Neoverse-V2 CLI CPU time, so speeds are NOT comparable; only flag them.
3. Does v4 -9 report the same Silesia bytes as 7253b5b's 48,882,035?
4. Per-file Silesia bytes for -10 vs hz-max: our per-file rows for max are in ${HZ}/results/r3 or ${HZ}/results/x (find the jsonl with who=="hz-max" or similar; say which file you used; if none has per-file max rows, say so).
Put every number you'd want published as a finding with publish=true, with the JSON path as evidence.`,
  },
]

const VERDICT_SCHEMA = {
  type: 'object',
  properties: {
    refuted: { type: 'boolean' },
    confidence: { type: 'string', enum: ['low', 'medium', 'high'] },
    corrected_claim: { type: 'string', description: 'If partly right, the claim as the code supports it; else empty' },
    reasoning: { type: 'string' },
    evidence: { type: 'array', items: { type: 'string' } },
  },
  required: ['refuted', 'confidence', 'corrected_claim', 'reasoning', 'evidence'],
}

const JUDGE_SCHEMA = {
  type: 'object',
  properties: {
    real: { type: 'boolean' },
    final_claim: { type: 'string' },
    severity: { type: 'string', enum: ['high', 'medium', 'low', 'info'] },
    reasoning: { type: 'string' },
    evidence: { type: 'array', items: { type: 'string' } },
  },
  required: ['real', 'final_claim', 'severity', 'reasoning', 'evidence'],
}

const PER_READER_CAP = 3
const MAX_JUDGES = 4
let judgesUsed = 0
const SEV = { high: 0, medium: 1, low: 2, info: 3 }

function pickForVerify(r, key) {
  if (!r || !r.findings) return { pick: [], dropped: [] }
  const eligible = r.findings
    .filter(f => f.severity === 'high' || f.severity === 'medium' || f.publish)
    .sort((a, b) => SEV[a.severity] - SEV[b.severity])
  const pick = eligible.slice(0, PER_READER_CAP)
  const dropped = eligible.slice(PER_READER_CAP)
  if (dropped.length) log(`${key}: ${dropped.length} eligible finding(s) not verified (cap ${PER_READER_CAP}): ${dropped.map(f => f.id).join(', ')}`)
  return { pick, dropped }
}

function skepticPrompt(f, key, n) {
  return `${CONTEXT}
You are skeptic #${n} for a finding from the "${key}" reader of paca v4. Try to REFUTE it by reading the code yourself (start from the cited evidence, then look for checks, guards or callers the reader missed). If the evidence does not support the claim as stated, refuted=true. If it is partly right, refuted=false and give corrected_claim. Be concrete: file:line.

Finding ${f.id} [${f.severity}${f.publish ? ', would be published' : ''}]: ${f.title}
Claim: ${f.claim}
Evidence given: ${(f.evidence || []).join('; ')}`
}

phase('Read')
const results = await pipeline(
  READERS,
  rd => agent(`${CONTEXT}\n${rd.prompt}`, { ...rd.tier, label: `read:${rd.key}`, phase: 'Read', schema: FINDINGS_SCHEMA }),
  async (r, rd) => {
    if (!r) return null
    if (rd.key === 'claims-vs-us') return { reader: rd.key, report: r, verified: [], notVerified: r.findings || [] }
    const { pick, dropped } = pickForVerify(r, rd.key)
    const verified = await parallel(pick.map(f => async () => {
      const votes = (await parallel([1, 2].map(n => () =>
        agent(skepticPrompt(f, rd.key, n), { ...STANDARD, label: `skeptic${n}:${f.id}`, phase: 'Verify', schema: VERDICT_SCHEMA })
      ))).filter(Boolean)
      const upheld = votes.filter(v => !v.refuted).length
      const split = votes.length === 2 && upheld === 1
      const needJudge = split || (f.severity === 'high' && upheld >= 1)
      let judge = null
      if (needJudge) {
        if (judgesUsed < MAX_JUDGES) {
          judgesUsed++
          judge = await agent(`${CONTEXT}
You are the final judge for a disputed or high-severity finding about paca v4. Read the code yourself; decide whether the finding is real and state the final claim exactly as the code supports it.

Finding ${f.id} [${f.severity}] from reader "${rd.key}": ${f.title}
Claim: ${f.claim}
Reader evidence: ${(f.evidence || []).join('; ')}
Skeptic verdicts: ${JSON.stringify(votes)}`, { ...HARD, label: `judge:${f.id}`, phase: 'Verify', schema: JUDGE_SCHEMA })
        } else {
          log(`judge cap ${MAX_JUDGES} reached: ${f.id} left unresolved`)
        }
      }
      let status
      if (judge) status = judge.real ? 'confirmed-by-judge' : 'refuted-by-judge'
      else if (needJudge) status = 'unresolved'
      else if (votes.length === 0) status = 'unverified'
      else status = upheld === votes.length ? 'confirmed' : 'refuted'
      return { finding: f, votes, judge, status }
    }))
    return { reader: rd.key, report: r, verified: verified.filter(Boolean), notVerified: dropped.concat((r.findings || []).filter(f => !(f.severity === 'high' || f.severity === 'medium' || f.publish))) }
  },
)

phase('Synthesize')
const all = results.filter(Boolean)
const SYNTH_SCHEMA = {
  type: 'object',
  properties: {
    headline: { type: 'string', description: '2-4 sentences: what v4 changes for our comparison' },
    key_answers: {
      type: 'array',
      items: { type: 'object', properties: { question: { type: 'string' }, answer: { type: 'string' }, status: { type: 'string' }, evidence: { type: 'array', items: { type: 'string' } } }, required: ['question', 'answer', 'status', 'evidence'] },
    },
    confirmed_findings: {
      type: 'array',
      items: { type: 'object', properties: { id: { type: 'string' }, severity: { type: 'string' }, claim: { type: 'string' }, evidence: { type: 'array', items: { type: 'string' } } }, required: ['id', 'severity', 'claim', 'evidence'] },
    },
    refuted_or_unresolved: { type: 'array', items: { type: 'string' } },
    vm_test_plan: {
      type: 'object',
      properties: {
        build: { type: 'string' },
        levels_to_benchmark: { type: 'array', items: { type: 'string' } },
        datasets: { type: 'array', items: { type: 'string' } },
        mingw_checks: { type: 'array', items: { type: 'string' } },
        fuzz_targets: { type: 'array', items: { type: 'string' } },
        watchdog_seconds: { type: 'string' },
        risks: { type: 'array', items: { type: 'string' } },
      },
      required: ['build', 'levels_to_benchmark', 'datasets', 'mingw_checks', 'fuzz_targets', 'watchdog_seconds', 'risks'],
    },
    readme_impact: { type: 'array', items: { type: 'string' }, description: 'Which statements in our README/NOTES become stale or need re-measuring, and why' },
  },
  required: ['headline', 'key_answers', 'confirmed_findings', 'refuted_or_unresolved', 'vm_test_plan', 'readme_impact'],
}

const synth = await agent(`${CONTEXT}
You are writing the synthesis of a read-only review of paca v4 (d49c133). Below are 7 reader reports and the adversarial verification of their key findings (status: confirmed, refuted, confirmed-by-judge, refuted-by-judge, unresolved, unverified). Use ONLY confirmed or judge-confirmed findings as facts; mark everything else as unverified in key_answers.status. Where a skeptic gave a corrected_claim and the finding was upheld, use the corrected claim. Our hillzip README is at ${HZ}/README.md and NOTES at ${HZ}/results/paca/NOTES.md (read them to fill readme_impact). The VM plan must fit our setup: three 4-core c4a VMs (Neoverse-V2, 16 GB), third-party code only as the unprivileged user hzext, our CLI harness (stdin to stdout, user+sys CPU, round-trip compared byte for byte), data sets already on the VMs: Silesia (/data/climb), held-out (/srv/ho/all, includes enwik8), blind set (/srv/fresh: wiki-enwik9-at500M, linux-6.12-tar-at500M, mingw-w64-gcc-tar-first50M), new slices (/srv/x), paca's own corpus (built by corpora/build_corpus.py).

REPORTS AND VERDICTS:
${JSON.stringify(all, null, 1)}`, { ...STANDARD, label: 'synthesis', phase: 'Synthesize', schema: SYNTH_SCHEMA })

return { synth, judgesUsed, raw: all }
