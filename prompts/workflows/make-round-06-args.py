"""Build prompts/workflows/round-06a.args.json (round 6, first wave) from the round 6 baselines.
usage: python make-round-06-args.py <base_commit> <scoreall-ultra.json> <scoreall-max.json> <out.json>
  scoreall-*.json: bench/score-all of main's ultra / max with the default extra set (c6) and the installed base6 files.
Every number in the briefs below comes from those inputs or from local/r6/diag-sizes.txt (a root-side size run of
2026-12-07: ultra/max variants on the MinGW slices and ultra with BWT forced on nci and two Wikipedia slices)."""
import json, sys

base, su_p, sm_p, out = sys.argv[1:5]
su = json.load(open(su_p)); sm = json.load(open(sm_p))
for s, n in ((su, 'ultra'), (sm, 'max')):
    assert s.get('ok') and s.get('objective'), f'{n} score-all is not ok or has no objective: {s.get("err")}'

U = (su['total_out'], round(su['c_mbps'], 3), round(su['d_mbps'], 2), round(su['objective']['raw'], 5))
M = (sm['total_out'], round(sm['c_mbps'], 3), round(sm['d_mbps'], 2), round(sm['objective']['raw'], 5))
dom = su['base'].get('domains') or {}


def table(s):
    rows = ['domain: files, ultra bytes | paca -10 bytes (total ratio, geomean of per-file ratios) | ultra c/d MB/s | paca -10 c/d MB/s']
    for k, v in sorted(s['per_domain'].items()):
        d = dom.get(k, {})
        rows.append(f"{k}: {v['files']} files, {v['out']:,} | {v['ref']:,} ({v['out'] / v['ref']:.3f}, {v['raw']:.3f}) | "
                    f"{v['c_mbps']:.2f}/{v['d_mbps']:.1f} | {d.get('ref_c', 0):.2f}/{d.get('ref_d', 0):.1f}")
    return '\n'.join(rows)


sil = {f['file']: f['out'] for f in su['files'] if f.get('set', 'silesia') == 'silesia'}

SCORING = ("It builds there and round-trips every file of two sets byte-exactly through the CLI (`hz c` / `hz d`, stdin to stdout, one file at a time): "
           "Silesia (the gate set: 12 files, 211,938,580 bytes, /data/climb) and the climb sample c6 (about 100 MB of the round 6 training data in 11 domains, /data/c6/<domain>/<file>). "
           "It prints one JSON object: ok (round trip on every file AND Silesia's two speed gates AND a baseline present), total_out, c_mbps, d_mbps (all three for Silesia only, as before), "
           "sets (per-set totals and speeds), objective (raw: per c6 file its size divided by paca -10's size, geometric mean per domain, then an equal-weight geometric mean over the domains; lower is better; score: the same with each file's ratio clipped below at 0.85, for reporting only), "
           "per_domain (bytes, paca -10's bytes, ratios, c_mbps, d_mbps per domain, keys 'c6/<domain>'), regress (c6 files more than 0.5% bigger, or domains more than 1% bigger, than today's code, in raw bytes), "
           "slow (domains whose compress or decompress speed fell below their floor: min(0.95 x today's speed, 1.03 x paca -10's speed on that domain)), missing, base, err, files[] (rows carry set and domain).")

TRACKS = f"""Three tracks live side by side, each in its own directory with src/ and a Makefile that builds build/hz. Speeds are single-thread CPU time; Silesia's gates are the competitor's own speed averaged over the three 2-core VMs, plus 3%.
- ultra/: beats paca -10 (Runable's paca v4 d49c133, strongest level) on Silesia on all three counts: smaller than 43,872,026 bytes, compress >= 2.60 MB/s, decompress >= 70.2 MB/s. Today (main {base}, score-all average of the three VMs): Silesia {U[0]:,} bytes, c {U[1]} MB/s, d {U[2]} MB/s; c6 objective.raw {U[3]}.
- max/: beats xz -9e: smaller than 48,456,004 bytes, compress >= 2.33 MB/s, decompress >= 99.2 MB/s. Today: {M[0]:,} bytes, c {M[1]}, d {M[2]}; c6 objective.raw {M[3]}.
- fast/: not part of this round."""

GOAL = (f"Round 6 goal for ultra, approved by the owner: make ultra better against paca -10 across many kinds of data, not only Silesia. Every round so far climbed on Silesia alone. On sets you cannot see, paca -10 is still smaller on generated CSV tables (by up to 61%), synthetic float tensors, a JSON file, a Windows GCC package and one Wikipedia slice; on the new training sample c6, ultra is already at or below paca -10 in every domain (total ratio from 0.67 on tabular to 1.00 on exe, see the table). The aim is to make ultra smaller across all of them while Silesia's gates hold. "
        "This round each score also measures c6, about 100 MB of new training data in 11 domains (text, source, structured, tabular, records, small, tensors, tensors-q, images, genomic, exe), world-readable on every VM under /data/c6/<domain>/; the full training set (about 614 MB, same domains) is under /data/t6/<domain>/ and its spec (sources, licences) is bench/r6/train-spec.json. Read and experiment on those files freely. "
        "A change is kept only if Silesia's gates hold, regress and slow are empty, and the objective or Silesia's total improves (the integrator's rule is exact). The binding limit is decode time on Silesia: ultra decodes it in about 2.60 s of CPU and the gate allows about 3.02 s, so roughly 0.4 s is left for every job together. "
        "Several jobs change ultra at the same time and will be combined: keep your change focused and report its cost in Silesia decode seconds and per domain. Generic methods only: no rules keyed to file names, sizes or contents of particular c6/t6 files. Sets you cannot see (the earlier held-out, blind and slice sets, now validation, and a new frozen test set) judge whether a gain carries over. "
        "Never read anything under C:/Users/Sarthak/Documents/hillzip/local/ except your own worktree and local/pr/paca, and on the VMs never use sudo or read /srv or /root: they hold the validation and test data. ")

jobs = [
    {"id": "U6-1", "track": "ultra", "kind": "propose", "maxRuns": 10, "idea": "Compress-time housekeeping",
     "detail": GOAL + "Make ultra's encoder faster without changing its output where possible, to free compress time for the other jobs and lift the slow domains (ultra compresses paca-style small files and tensors at under 1 MB/s). First time the stages yourself (clock_gettime around wrt_encode, filter_encode and its trials, choose_block and its sample trials, tune_params, choose_litctx, lz_encode, bwt; print to stderr in a build you do not commit) on a few c6 and Silesia files. Then: (a) run the word transform only when no block ends up BWT (main.c runs wrt_encode before the block choice and throws it away when BWT wins; keep a copy of the input, since filter_encode rewrites it in place); (b) make the LZ-vs-BWT sample trial cheap (no per-file tune, depth 32, fixed literal context) while keeping its decisions; (c) for inputs under 2 MiB the sample is the whole input, so reuse the trial's LZ stream instead of coding twice; (d) skip choose_litctx inside the depth-4 trial_size calls of filter.c and wrt.c; (e) an adaptive match-finder depth cap (stop after N nodes with no longer match) in place of the fixed 512, measured for size. Keep Silesia's total within +0.05% (17 KB) and the objective within +0.0005; report c_mbps on Silesia and per domain for each step."},
    {"id": "U6-2", "track": "ultra", "kind": "propose", "maxRuns": 10, "idea": "Block chooser with a decode-time budget",
     "detail": GOAL + "Rebuild ultra's LZ-vs-BWT block choice (ultra/src/main.c: choose_block, bwt_excess, BWT_LAMBDA 1.5e6 bytes per second of extra decode time, T_LZ_* and T_BWT_* decode-time constants fitted on Silesia). Measured facts (root-side size run on sets you cannot see; ultra main vs the same code compiled with BWT forced on every block): Silesia nci 1,442,783 bytes (LZ) vs 1,245,699 (BWT, -13.7%); a 50 MB Wikipedia XML slice 4,617,281 vs 3,881,707 (-15.9%); another 10,679,214 vs 10,132,650 (-5.1%); paca -10 sits between the two on each. So the choice, not the BWT coder, loses these bytes: the fixed lambda and a decode model that under-predicts LZ decode time on non-Silesia data (by 35 to 42% on those slices) keep them on LZ. Build: (a) a per-file greedy allocation that picks BWT blocks by bytes saved per extra decode second while the file's modelled decode speed stays above a floor (start near 75 MB/s per file; Silesia's average must stay >= 70.2 with margin, and no c6 domain may land in slow); (b) a decode-time model re-fitted on more data (time LZ and BWT decode of many blocks of c6/t6 and Silesia on a VM, or measure the sample's decode directly); (c) a more robust sample (start, middle and end, or 4 MiB) instead of one 1 MiB middle sample; (d) compare against LZ of the word-transformed data when the transform applies. Moving nci to BWT alone costs about 0.29 s of the ~0.4 s Silesia decode slack, so the budget logic must be explicit. Report per-file block choices and decode seconds on Silesia and per domain."},
    {"id": "U6-3", "track": "ultra", "kind": "propose", "tier": "hard", "maxRuns": 10, "idea": "Stronger BWT post-coder",
     "detail": GOAL + "Replace ultra's coding of the BWT output (ultra/src/bwt.c, bw_code: each symbol through a binary tree under two averaged order-1 counters plus a run flag) with a stronger coder in the style of libbsc's QLFC or a light M03: rank or MTF tokens with runs collapsed into one token (exponent plus mantissa for rank and run length), probabilities from 3 to 4 inputs (per-symbol, per-state, a recent-rank average, run length) mixed by a small logistic mixer plus one SSE stage, dual-rate counters, parameters tuned per file by the encoder. Keep the multi-chain inverse walk. Decode time is the constraint: the BWT blocks on Silesia (dickens, webster, reymont, osdb: 12,434,769 bytes today) take about 1.25 s of decode (about 18 ns per byte), and the whole Silesia slack is about 0.42 s, i.e. +6 ns per BWT byte uses all of it. So your FIRST step is a standalone decode-cost measurement of the candidate coder on dickens and webster (ns per byte) before any compression tuning; stop a design that cannot stay within about +4 ns per byte. The ceiling on those four files is bsc-m03's 11,634,745 bytes (-6.4%); a realistic target is -0.3 to -0.55 MB on Silesia and a proportional gain on c6 text. Report size and decode ns per byte per variant."},
    {"id": "U6-4", "track": "ultra", "kind": "propose", "maxRuns": 10, "idea": "Executable filters: fix the round 5 regression, finer BCJ, ARM64 BCJ",
     "detail": GOAL + "Measured fact (root-side size run on sets you cannot see): on a 50 MB slice of a Windows x86-64 GCC package (PE executables in a tar), max before round 5's structured-data filters (U3) gave 10,479,402 bytes, with them 10,807,758 (+3.1%), and with the word transform added 10,807,762: the round 5 filters (fixed-length records, numeric deltas, delimited-text columns in ultra/src/filter.c, shared by max and ultra) fire on executable code and lose 328 KB; a second slice of the same package lost 22.8 KB. Fix that: keep the U3 filters from hurting machine code (gate them on content, compare against BCJ or no filter on the same block, or tighten their acceptance), without losing what they win on structured data (Silesia sao, osdb, x-ray; c6 records, tabular, tensors). Then: gate x86 BCJ more finely (per 8 KiB slice by call/prologue density), re-test x86 0F 8x conditional-jump conversion under the finer gate, and add ARM64 BCJ (BL/B and ADRP address conversion, gated per 16 KiB). c6 and t6 'exe' hold x86-64 and arm64 ELF, Windows PE (x86-64 and arm64) and arm64 Mach-O files. Silesia mozilla, ooffice and samba must not get bigger. Report per-domain bytes (exe especially) and Silesia per file."},
    {"id": "U6-5", "track": "ultra", "kind": "propose", "maxRuns": 10, "idea": "Typed record coder with a static planar back end",
     "detail": GOAL + f"ultra's worst Silesia file against paca -10 is sao (a binary star catalogue of fixed-length records: ultra {sil.get('sao', 0):,} bytes vs paca -10 3,807,096, and paca decodes it at about 730 MB/s against ultra's 47). paca codes such data with typed per-field operations (paca's source, MIT licence, is checked out read-only at C:/Users/Sarthak/Documents/hillzip/local/pr/paca; codec/paca_struct.c around lines 658-690 is the reference: read it for ideas, write your own code, copy none): detect the record stride without the current 9-byte minimum, then choose per field (byte range of the record) a typed op by a small DP: multi-byte field delta with carry, zigzag, a log-bucket symbol plus raw extra bits, a small value dictionary, or plain byte planes. Code the resulting streams with a NEW static planar back end (per-block static tables: tANS or static range coding, no LZ), which decodes at hundreds of MB/s, so the job also FREES Silesia decode time (sao alone takes about 0.155 s of decode today). Put the back end in its own source file with a small API (encode/decode a byte plane or symbol stream with given alphabet), since other jobs may reuse it later. Targets: Silesia sao (osdb too if it fits), c6 and t6 'records' (FITS binary tables and other fixed-record data). Leave x-ray and float tensors to a later job. Keep detection cheap and the decoder bounds-checked. Report sao bytes and decode speed, Silesia total and decode seconds, per-domain bytes."},
    {"id": "U6-7", "track": "ultra", "kind": "propose", "maxRuns": 10, "idea": "Typed CSV columns",
     "detail": GOAL + "Extend ultra's delimited-text filter (FM_CSV in ultra/src/filter.c, which today only transposes the text into columns) into typed columns: parse integer and decimal columns into zigzag deltas (fixed width or with a separate length/scale stream), keyed on an earlier column when that predicts better; turn low-cardinality string columns into dictionary indices; leave free-text columns as text; route irregular rows (wrong field count, quotes) to a side stream. All streams still go through ultra's own coder (on real CSV ultra already beats paca -10's columnar codec: airport-codes, 11.7% smaller), unless a static back end clearly wins. paca's CSV path (MIT licence, read-only at C:/Users/Sarthak/Documents/hillzip/local/pr/paca, under codec/) may be read for ideas; write your own code and copy none. Targets: c6 and t6 'tabular' (real CSV: airline on-time records, bike-share trips, a COVID data table) and the CSV-like parts of 'small'; on data you cannot see, paca -10 is 31 to 61% smaller on generated CSV tables. Real tables must not get bigger. Report per-domain bytes and decode speed."},
]

args = {
    "round": 6,
    "baseCommit": base,
    "vmCores": 2,
    "scoreMinutes": "3-6",
    "scoreAll": True,
    "vmNote": "the VMs are not equally fast (hzb2 measures 5 to 16% faster on compression than hzb and hzb3) and timings jitter by a few %, so a single bench/score lands on whichever VM is free; when a speed decides between two variants, compare them on the same VM (HZ_HOST=hzb3 bench/score ...)",
    "tracksText": TRACKS,
    "scoringText": SCORING,
    "perFileNote": 'per_file (Silesia only: "file:bytes" for its 12 files, comma-separated)',
    "integPerFileNote": 'per_file (Silesia only: "file:bytes" for its 12 files, comma-separated); in notes, also give per_domain bytes vs paca -10 for c6',
    "extraReturn": " Also return objective (objective.raw of that score) and regress (JSON of its regress and slow fields).",
    "best": {
        "ultra": {"commit": base, "total_out": U[0], "c_mbps": U[1], "d_mbps": U[2], "ok": True, "objective": U[3]},
        "max": {"commit": base, "total_out": M[0], "c_mbps": M[1], "d_mbps": M[2], "ok": True, "objective": M[3]},
    },
    "jobs": jobs,
    "perfile": {"ultra": "Silesia, ultra bytes: " + ', '.join(f"{k} {v:,}" for k, v in sorted(sil.items())) + "\nc6 per domain (score-all of main):\n" + table(su)},
    "tracks": ["ultra"],
    "port": {"from": "ultra", "to": "max", "only": ["U6-1", "U6-4"],
             "note": "Port only U6-1 (encoder speed) and U6-4 (executable filters): max shares filter.c and the encoder layout with ultra. max keeps its own goal and gates (beat xz -9e: decode >= 99.2 MB/s, compress >= 2.33 MB/s, averages over the VMs) and its own baseline (base6-max.json: today's max sizes and speeds per c6 domain). Apply max's acceptance rule exactly."},
    "integratorRuns": 12,
    "integratorTier": {"ultra": "hard", "max": "standard"},
    "acceptRule": {
        "ultra": ("Use only score-all results. A verified result V improves on X when ALL of these hold: V.ok is true; V.total_out < 43872026; V.regress.files and V.regress.domains are empty; V.slow is empty (score-all's slow, from the speeds averaged over the VMs); and ONE of:\n"
                  "- (a) V.objective.raw <= X.objective.raw - 0.001 and V.total_out <= 1.001 * X.total_out;\n"
                  "- (b) V.total_out < X.total_out and V.objective.raw <= X.objective.raw + 0.0005;\n"
                  "- (c) V.total_out <= X.total_out and V.objective.raw <= X.objective.raw and (V.c_mbps >= 1.05 * X.c_mbps or V.d_mbps >= 1.05 * X.d_mbps);\n"
                  "- (d) a decode-speed enabler: V.total_out <= 1.0001 * X.total_out, V.objective.raw <= X.objective.raw + 0.0002 and V.d_mbps >= 1.10 * X.d_mbps.\n"
                  "regress and slow compare against main at the start of the round (the installed baseline), not against X. In notes, report the final candidate's Silesia total, c, d, objective, and its per-domain bytes against paca -10."),
        "max": ("Use only score-all results. A verified result V improves on X when ALL of these hold: V.ok is true; V.total_out < 48456004; V.regress.files and V.regress.domains are empty; V.slow is empty; and ONE of: (a) V.objective.raw <= X.objective.raw - 0.001 and V.total_out <= 1.001 * X.total_out; (b) V.total_out < X.total_out and V.objective.raw <= X.objective.raw + 0.0005; (c) V.total_out <= X.total_out and V.objective.raw <= X.objective.raw and (V.c_mbps >= 1.05 * X.c_mbps or V.d_mbps >= 1.05 * X.d_mbps)."),
    },
    "integratorNotes": {
        "ultra": ("The jobs spend one Silesia decode budget (about 0.42 s of slack below the 70.2 MB/s gate) and some target the same files. Merge order: U6-1 (encoder speed, frees compress time), U6-4 (executable filters), U6-5 (typed records: its static back end should FREE decode time on sao), U6-7 (typed CSV), then U6-3 (BWT coder: costs decode time on every BWT block) and U6-2 (more BWT blocks: costs decode time per block moved) last. "
                  "If U6-3 and U6-2 do not both fit the decode budget, keep the combination that saves more Silesia-plus-c6 bytes per decode second, and say what was left out. U6-2's chooser and U6-3's coder interact (a stronger coder makes more blocks worth moving): after merging both, re-check the chooser's floor. Re-check the gates, regress and slow after every addition.")},
    "measured": {"ultra": U, "max": M},
}
json.dump(args, open(out, 'w', newline='\n'), indent=1)
print('ultra', U, 'max', M, 'jobs', [j['id'] for j in jobs])
