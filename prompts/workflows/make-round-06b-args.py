"""Build prompts/workflows/round-06b.args.json (round 6, second wave) from score-all runs of main after round 6a.
usage: python make-round-06b-args.py <base_commit> <scoreall-ultra.json> <scoreall-max.json> <out.json>
  scoreall-*.json: bench/score-all of main's ultra / max with the default extra set (c6) and the re-installed base6 files
  (incumbent sizes and speeds ratcheted to main after round 6a).
Round 6b runs the owner-approved jobs U6-3 and U6-7 again (in round 6a their agents did no work: the only user message
they could see was a status question), the approved job U6-6, and U6-9, a small job the owner approved on 2026-12-08 for
round 6a's perl tar regression. U6-8 waits until U6-3 has landed. paca -10's Silesia
per-file sizes come from results/r5/stats-final5-*.jsonl (round 5's final run, all rows round-tripped)."""
import glob, json, sys

base, su_p, sm_p, out = sys.argv[1:5]
su = json.load(open(su_p)); sm = json.load(open(sm_p))
for s, n in ((su, 'ultra'), (sm, 'max')):
    assert s.get('ok') and s.get('objective'), f'{n} score-all is not ok or has no objective: {s.get("err")}'
    assert not any((s.get('regress') or {}).values()) and not s.get('slow'), f'{n}: main is not clean against the installed baseline'

U = (su['total_out'], round(su['c_mbps'], 3), round(su['d_mbps'], 2), round(su['objective']['raw'], 5))
M = (sm['total_out'], round(sm['c_mbps'], 3), round(sm['d_mbps'], 2), round(sm['objective']['raw'], 5))
dom = su['base'].get('domains') or {}
SIL_BYTES, GATE_D = 211938580, 70.2
dec_s, gate_s = SIL_BYTES / 1e6 / U[2], SIL_BYTES / 1e6 / GATE_D
slack = gate_s - dec_s

pref = {}
for p in glob.glob('results/r5/stats-final5-*.jsonl'):
    for line in open(p):
        r = json.loads(line)
        if r['set'] == 'silesia' and r['who'] == 'pv4-10' and r.get('ok'):
            pref[r['file']] = r['out']
assert len(pref) == 12 and sum(pref.values()) == 43872026, 'paca -10 Silesia rows incomplete'
sil = {f['file']: f['out'] for f in su['files'] if f.get('set', 'silesia') == 'silesia'}
assert len(sil) == 12


def table(s):
    rows = ['domain: files, ultra bytes | paca -10 bytes (total ratio, geomean of per-file ratios) | ultra c/d MB/s | paca -10 c/d MB/s']
    for k, v in sorted(s['per_domain'].items()):
        d = dom.get(k, {})
        rows.append(f"{k}: {v['files']} files, {v['out']:,} | {v['ref']:,} ({v['out'] / v['ref']:.3f}, {v['raw']:.3f}) | "
                    f"{v['c_mbps']:.2f}/{v['d_mbps']:.1f} | {d.get('ref_c', 0):.2f}/{d.get('ref_d', 0):.1f}")
    return '\n'.join(rows)


pd = su['per_domain']
SCORING = ("It builds there and round-trips every file of two sets byte-exactly through the CLI (`hz c` / `hz d`, stdin to stdout, one file at a time): "
           "Silesia (the gate set: 12 files, 211,938,580 bytes, /data/climb) and the climb sample c6 (about 100 MB of the round 6 training data in 11 domains, /data/c6/<domain>/<file>). "
           "It prints one JSON object: ok (round trip on every file AND Silesia's two speed gates AND a baseline present), total_out, c_mbps, d_mbps (all three for Silesia only, as before), "
           "sets (per-set totals and speeds), objective (raw: per c6 file its size divided by paca -10's size, geometric mean per domain, then an equal-weight geometric mean over the domains; lower is better; score: the same with each file's ratio clipped below at 0.85, for reporting only), "
           "per_domain (bytes, paca -10's bytes, ratios, c_mbps, d_mbps per domain, keys 'c6/<domain>'), regress (c6 files more than 0.5% bigger, or domains more than 1% bigger, than today's code, in raw bytes), "
           "slow (domains whose compress or decompress speed fell below their floor: min(0.95 x today's speed, 1.03 x paca -10's speed on that domain)), missing, base, err, files[] (rows carry set and domain).")

TRACKS = f"""Three tracks live side by side, each in its own directory with src/ and a Makefile that builds build/hz. Speeds are single-thread CPU time; Silesia's gates are the competitor's own speed averaged over the three 2-core VMs, plus 3%.
- ultra/: beats paca -10 (Runable's paca v4 d49c133, strongest level) on Silesia on all three counts: smaller than 43,872,026 bytes, compress >= 2.60 MB/s, decompress >= 70.2 MB/s. Today (main {base}, after round 6a; score-all average of the three VMs): Silesia {U[0]:,} bytes, c {U[1]} MB/s, d {U[2]} MB/s; c6 objective.raw {U[3]}.
- max/: beats xz -9e: smaller than 48,456,004 bytes, compress >= 2.33 MB/s, decompress >= 99.2 MB/s. Today: {M[0]:,} bytes, c {M[1]}, d {M[2]}; c6 objective.raw {M[3]}. Not part of this wave.
- fast/: not part of this round."""

GOAL = (f"Round 6 goal for ultra, approved by the owner: make ultra better against paca -10 across many kinds of data, not only Silesia. Round 6a (the first wave) added a typed record coder on a static rANS back end (ultra/src/rec.c, ultra/src/sbe.c, container mode 2), finer x86 and new ARM64 BCJ filters, a decode-time LZ-vs-BWT block chooser and a faster encoder; ultra is now at or below paca -10 in every c6 domain (see the table). On sets you cannot see, paca -10 is still smaller on generated CSV tables and synthetic float tensors. "
        "Each score measures Silesia and c6, about 100 MB of training data in 11 domains (text, source, structured, tabular, records, small, tensors, tensors-q, images, genomic, exe), world-readable on every VM under /data/c6/<domain>/; the full training set (about 614 MB, same domains) is under /data/t6/<domain>/ and its spec (sources, licences) is bench/r6/train-spec.json. Read and experiment on those files freely. "
        f"A change is kept only if Silesia's gates hold, regress and slow are empty, and the objective or Silesia's total improves (the integrator's rule is exact; regress and slow now compare against main after round 6a). The binding limit is decode time on Silesia: ultra decodes it in about {dec_s:.2f} s of CPU and the gate allows about {gate_s:.2f} s, so roughly {slack:.2f} s is left for every job of this wave together. "
        "Several jobs change ultra at the same time and will be combined: keep your change focused and report its cost in Silesia decode seconds and per domain. Generic methods only: no rules keyed to file names, sizes or contents of particular c6/t6 files. Sets you cannot see (validation sets and a frozen test set) judge whether a gain carries over. "
        "Never read anything under C:/Users/Sarthak/Documents/hillzip/local/ except your own worktree and local/pr/paca, and on the VMs never use sudo or read /srv or /root: they hold the validation and test data. ")

SBE = "ultra/src/sbe.c (the static two-state rANS back end round 6a added for typed records; read its API in sbe.h or at the top of sbe.c, and reuse or extend it rather than writing a second one)"

jobs = [
    {"id": "U6-3", "track": "ultra", "kind": "propose", "tier": "hard", "maxRuns": 10, "idea": "Stronger BWT post-coder",
     "detail": GOAL + "Replace ultra's coding of the BWT output (ultra/src/bwt.c, bw_code: each symbol through a binary tree under two averaged order-1 counters plus a run flag) with a stronger coder in the style of libbsc's QLFC or a light M03: rank or MTF tokens with runs collapsed into one token (exponent plus mantissa for rank and run length), probabilities from 3 to 4 inputs (per-symbol, per-state, a recent-rank average, run length) mixed by a small logistic mixer plus one SSE stage, dual-rate counters, parameters tuned per file by the encoder. Keep the multi-chain inverse walk. "
     f"Decode time is the constraint. Silesia's BWT files today are dickens, webster, reymont and osdb, and since round 6a's chooser also xml (check the block choices yourself: {sil['dickens'] + sil['webster'] + sil['reymont'] + sil['osdb'] + sil['xml']:,} bytes of output for those five); the chooser in ultra/src/main.c (choose_block) prices BWT decode time with its own model, so a slower BWT decoder also changes which blocks go BWT: update that model's BWT term to your coder's measured cost. "
     f"Your FIRST step is a standalone decode-cost measurement of the candidate coder on dickens and webster (ns per byte, today's coder and yours, on one VM) before any compression tuning; the whole wave has about {slack:.2f} s of Silesia decode slack, so stop a design that costs more than about +4 ns per BWT byte. "
     f"The ceiling on dickens, webster, reymont and osdb is bsc-m03's 11,634,745 bytes (today {sil['dickens'] + sil['webster'] + sil['reymont'] + sil['osdb']:,}); paca -10 gives {pref['dickens'] + pref['webster'] + pref['reymont'] + pref['osdb']:,} on them. A realistic target is -0.3 to -0.55 MB on Silesia and a proportional gain on c6 text, structured and small. Report size and decode ns per byte per variant."},
    {"id": "U6-6", "track": "ultra", "kind": "propose", "maxRuns": 10, "idea": "Float tensor planes and 16-bit image residual coder",
     "detail": GOAL + f"Two related coders for numeric arrays, both on {SBE}. "
     "(1) Float tensors: detect FP32, BF16 and FP16 arrays (no file-format parsing keyed to particular files: detect from the byte statistics, as filter.c's ND filter does); sign-rotate each value so the exponent sits whole in one byte; split into byte planes (no delta for random-looking mantissa planes); add a zero mask where many weights are zero; try an optional 2-D affine predictor; choose the mode per 64 KiB from plane-entropy estimates; code the planes with static per-plane tables. "
     "(2) 16-bit images: keep ultra's S16_2D predictor (ultra/src/filter.c) but code each residual as a log bucket plus raw bits, with the bucket's context the magnitude class of the neighbour's or the previous residual. "
     f"Targets: c6 and t6 'tensors' (fp32, fp16 and bf16 model weights; c6/tensors today {pd['c6/tensors']['out']:,} bytes vs paca -10 {pd['c6/tensors']['ref']:,}, compress {pd['c6/tensors']['c_mbps']:.2f} MB/s) and 'images' (NIfTI MRI volumes, a FITS solar image, DICOM CT slices; c6/images {pd['c6/images']['out']:,} vs {pd['c6/images']['ref']:,}), Silesia x-ray ({sil['x-ray']:,} vs paca -10 {pref['x-ray']:,}) and mr ({sil['mr']:,} vs {pref['mr']:,}). Leave the quantized 'tensors-q' files alone unless a gain falls out. "
     "paca's tensor and 2-D image paths (MIT licence, read-only at C:/Users/Sarthak/Documents/hillzip/local/pr/paca, codec/paca_tensor.c and codec/paca_img2d.c) may be read for ideas; write your own code and copy none. A static back end decodes fast, so this job should also free Silesia decode time on x-ray and mr. Keep detection cheap and the decoder bounds-checked. Report per-domain bytes and speeds, Silesia x-ray and mr bytes and decode seconds."},
    {"id": "U6-7", "track": "ultra", "kind": "propose", "maxRuns": 10, "idea": "Typed CSV columns",
     "detail": GOAL + "Extend ultra's delimited-text filter (FM_CSV in ultra/src/filter.c, which today only transposes the text into columns) into typed columns: parse integer and decimal columns into zigzag deltas (fixed width or with a separate length/scale stream), keyed on an earlier column when that predicts better; turn low-cardinality string columns into dictionary indices; leave free-text columns as text; route irregular rows (wrong field count, quotes) to a side stream. "
     f"Code the streams with ultra's own coder, or with {SBE} where a static table clearly wins (on real CSV ultra's coder already beats paca -10's columnar codec). "
     "paca's CSV path (MIT licence, read-only at C:/Users/Sarthak/Documents/hillzip/local/pr/paca, under codec/) may be read for ideas; write your own code and copy none. "
     f"Targets: c6 and t6 'tabular' (real CSV: airline on-time records, bike-share trips, a COVID data table; c6/tabular today {pd['c6/tabular']['out']:,} bytes vs paca -10 {pd['c6/tabular']['ref']:,}) and the CSV-like parts of 'small'; on data you cannot see, paca -10 is 31 to 61% smaller on generated CSV tables. Real tables must not get bigger. Report per-domain bytes and decode speed."},
    {"id": "U6-9", "track": "ultra", "kind": "propose", "maxRuns": 8, "idea": "Block chooser that sees far repeats",
     "detail": GOAL + "Round 6a's decode-time block chooser (choose_block in ultra/src/main.c) estimates LZ against BWT on a 1 MiB sample from the middle of each block of 2 MiB or more. Repeats farther apart than the sample are invisible to it, so on a source tarball it picks BWT where LZ wins: the training file /data/t6/source/perl-5.40.0-a.tar (8 MiB) grew from 1,370,369 bytes (round 5's ultra, and max today: 1,370,368) to 1,518,657 (+10.8%). "
     "A fix that runs a quick LZ pass over the whole block exists on branch fix/r6a-regress (commits 8952606 and c0cc8fa; read them with git show) and restores the file, but it cut ultra's Silesia compress speed from about 3.50 to 2.91 MB/s, so it was not merged. "
     "Your job: the same correction at almost no cost. For example, a cheap far-repeat estimate over the whole block (hashes of sparse fixed-size chunks, counting chunks whose match lies outside the sample window) that decides when the sample's verdict cannot be trusted, then the quick LZ pass or a corrected estimate only for those blocks; or samples spread over the block instead of one middle window. Generic methods only, nothing keyed to tar headers or file names. "
     "Limits: Silesia's block choices must stay as they are unless a change is a gain (check them yourself), Silesia compress speed within 1% of today's, decode unchanged, regress and slow empty. Report perl-5.40.0-a.tar's bytes, the t6 'source' domain total (/data/t6/source, today's ultra against max), Silesia total and c/d, and the c6 objective."},
]

args = {
    "round": 6,
    "roundTag": "6b",
    "userRequest": {
        "quote": "can we make something better than ultra?, maybe have a larger dataset to make our model for?",
        "approved": "round 6 as bundle C: jobs U6-1 to U6-8 on ultra (U6-1 and U6-4 also ported to max), on the full 600 MB training set plus a fresh frozen test set, with Silesia's gates unchanged and no regressions elsewhere. The owner then held this second wave, and on 2026-12-08 released it (\"resume all work, try to parallelize\", then the answer \"Run 6b in parallel\": wave 6b now, beside turbo round 8, plus one small job for the perl tar regression). This second wave runs the approved jobs U6-3 and U6-7 again (in the first wave their agents did no work), the approved job U6-6, and the perl tar job U6-9",
        "when": "the round 6 plan: answers to the main agent's plan questions, 2026-12-07 around 14:00 IST; this wave: 2026-12-08",
    },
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
    "perfile": {"ultra": "Silesia, ultra bytes (paca -10): " + ', '.join(f"{k} {v:,} ({pref[k]:,})" for k, v in sorted(sil.items())) + "\nc6 per domain (score-all of main):\n" + table(su)},
    "tracks": ["ultra"],
    "integratorRuns": 10,
    "integratorTier": {"ultra": "hard"},
    "acceptRule": {
        "ultra": ("Use only score-all results. A verified result V improves on X when ALL of these hold: V.ok is true; V.total_out < 43872026; V.regress.files and V.regress.domains are empty; V.slow is empty (score-all's slow, from the speeds averaged over the VMs); and ONE of:\n"
                  "- (a) V.objective.raw <= X.objective.raw - 0.001 and V.total_out <= 1.001 * X.total_out;\n"
                  "- (b) V.total_out < X.total_out and V.objective.raw <= X.objective.raw + 0.0005;\n"
                  "- (c) V.total_out <= X.total_out and V.objective.raw <= X.objective.raw and (V.c_mbps >= 1.05 * X.c_mbps or V.d_mbps >= 1.05 * X.d_mbps);\n"
                  "- (d) a decode-speed enabler: V.total_out <= 1.0001 * X.total_out, V.objective.raw <= X.objective.raw + 0.0002 and V.d_mbps >= 1.10 * X.d_mbps;\n"
                  "- (e) U6-9 only, a regression fix: V.total_out <= X.total_out, V.objective.raw <= X.objective.raw + 0.0002, V.c_mbps >= 0.99 * X.c_mbps, V.d_mbps >= 0.99 * X.d_mbps, and on one VM (shared lock: flock -s /opt/hzbench) V's build compresses /data/t6/source/perl-5.40.0-a.tar to at most 1,400,000 bytes and round-trips it (cmp), where X's build gives more.\n"
                  "regress and slow compare against main at the start of this wave (the installed baseline), not against X. In notes, report the final candidate's Silesia total, c, d, objective, and its per-domain bytes against paca -10."),
    },
    "integratorNotes": {
        "ultra": (f"The jobs spend one Silesia decode budget (about {slack:.2f} s of slack below the 70.2 MB/s gate). Merge order: U6-6 (tensors and images on the static back end: should FREE decode time on x-ray and mr), U6-7 (typed CSV), U6-9 (far-repeat check in the block chooser), then U6-3 (BWT coder: costs decode time on every BWT block, and changes the chooser's BWT pricing) last. "
                  "U6-6 and U6-7 may both extend ultra/src/sbe.c or filter.c: resolve conflicts so both work. U6-9 and U6-3 both change choose_block in ultra/src/main.c: keep U6-9's far-repeat check when merging U6-3. After U6-3, re-check that the chooser's BWT decode model matches the merged coder and that perl-5.40.0-a.tar stays at most 1,400,000 bytes. Re-check the gates, regress and slow after every addition.")},
    "measured": {"ultra": U, "max": M},
}
json.dump(args, open(out, 'w', newline='\n'), indent=1)
print('ultra', U, 'max', M, f'decode {dec_s:.3f} s, gate {gate_s:.3f} s, slack {slack:.3f} s', 'jobs', [j['id'] for j in jobs])
