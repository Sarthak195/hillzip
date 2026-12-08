"""Build prompts/workflows/round-09a.args.json: round 9, wave 9a (ultra U9-1, U9-2; max M9-1, M9-2; turbo T9-1, T9-2, F9).
usage: python make-round-09-args.py <base_commit> <scoreall-ultra.json> <scoreall-max.json> <out.json>
  scoreall-*.json: bench/score-all of main's ultra / max against the installed (ratcheted) base6 files.
Owner decisions (2026-12-08, this session, answers to the main agent's questions after "ok, start on agent ideas"):
ultra/max jobs U9-1 (stronger BWT coder), U9-2 (MRI volumes), M9-1 (numeric arrays to max), M9-2 (typed CSV to max);
turbo jobs T9-1 (literal decode), T9-2 (hidden copy calls), L9-1 (turbo -1 size; it runs in wave 9b, after the fold);
the BWT coder keeps today's rule ("Keep today's rule"); turbo -1 is folded into turbo as one program ("Fold into one
program", job F9). Not chosen: T9-3 (parser short matches)."""
import json, re, sys

base, su_p, sm_p, out = sys.argv[1:5]
su, sm = json.load(open(su_p)), json.load(open(sm_p))
for s, n in ((su, 'ultra'), (sm, 'max')):
    assert s.get('ok') and s.get('objective'), f'{n}: {s.get("err")}'
    assert not any((s.get('regress') or {}).values()) and not s.get('slow'), f'{n} is not clean against its baseline'
U = (su['total_out'], round(su['c_mbps'], 3), round(su['d_mbps'], 2), round(su['objective']['raw'], 5))
M = (sm['total_out'], round(sm['c_mbps'], 3), round(sm['d_mbps'], 2), round(sm['objective']['raw'], 5))
SIL = 211938580
ud, ug = SIL / 1e6 / U[2], SIL / 1e6 / 70.2
md, mg = SIL / 1e6 / M[2], SIL / 1e6 / 99.2
last = [json.loads(l) for l in open('climb/turbo.jsonl') if l.strip()][-1]
T = (last['total_out'], round(last['c_mbps'], 1), round(last['d_mbps'], 1))
env = dict(re.findall(r'(TURBO1?_\w+)=(\S+?);?\s', open('bench/tracks.env').read() + ' '))
LINE, CF, DF = int(env['TURBO_LINE']), float(env['TURBO_CFLOOR']), float(env['TURBO_DFLOOR'])
L1LINE, L1CF, L1DF = int(env['TURBO1_LINE']), float(env['TURBO1_CFLOOR']), float(env['TURBO1_DFLOOR'])
BUDGET = int(T[0] * 1.003)
R8 = json.load(open('prompts/workflows/round-08.args.json'))

COMMON = ("Generic methods only: no rules keyed to file names, sizes or contents of particular Silesia, c6 or t6 files. The c6 sample (/data/c6/<domain>/) and the training set (/data/t6/<domain>/, spec bench/r6/train-spec.json) are readable on every VM for experiments. "
          "Sets you cannot see (validation sets and a frozen test set) judge whether a gain carries over. Never read anything under C:/Users/Sarthak/Documents/hillzip/local/ except your own worktree, and on the VMs never use sudo or read /srv or /root. "
          "Everything runs single-threaded on aarch64 Neoverse-V2 (gcc 13, -march=native): keep a portable #else path. If you change a track's bitstream, bump that track's HZ_VERSION (ultra is at 7, max at 5) once on your branch. ")

GOAL_U = (f"Round 9 goal for ultra (owner-approved, from wave 6b's agent ideas): keep improving ultra against paca -10 across the 11 domains without breaking a decode-speed floor. ultra today (main {base}, score-all): Silesia {U[0]:,} bytes, c {U[1]} MB/s, d {U[2]} MB/s, c6 objective.raw {U[3]}. "
          f"Silesia decode takes about {ud:.2f} s of CPU and the gate (70.2 MB/s) allows {ug:.2f} s, so about {ug - ud:.2f} s is left for this round's ultra jobs together. "
          "Each c6 domain has a speed floor: min(0.95 x today's ultra, 1.03 x paca -10) on that domain (score-all's slow), and the owner chose to keep it. " + COMMON)
GOAL_M = (f"Round 9 goal for max (owner-approved): bring two of ultra's wave 6b coders to max, which beats xz -9e (Silesia smaller than 48,456,004 bytes, compress >= 2.33 MB/s, decompress >= 99.2 MB/s). max today (main {base}, score-all): Silesia {M[0]:,} bytes, c {M[1]}, d {M[2]}, c6 objective.raw {M[3]} (per file against paca -10, as ultra's). "
          f"Silesia decode takes about {md:.2f} s and the gate allows {mg:.2f} s: only about {mg - md:.2f} s of decode slack, so decode cost decides what fits. "
          "max has no container mode byte, static back end or typed coders yet (max/src: no sbe.c, num.c, csvt.c); ultra's container (ultra/src/main.c, the comment at the top: a mode byte after the transform descriptions; 3 = typed CSV, 4 = byte planes, 5 = numeric array) is the model. "
          "Both max jobs need a mode byte and ultra's static back end (ultra/src/sbe.c, sbe.h): add them the same way as ultra does, with ultra's mode numbers, so the two jobs merge cleanly (the other job does the same). " + COMMON)
TURBO_GOAL = (f"Round 9 goal for turbo (owner-approved): more speed, format unchanged, under the same 'Priced size budget' rule as round 8. turbo today (main {base}; score-all): Silesia {T[0]:,} bytes, compress {T[1]} MB/s, decompress {T[2]} MB/s; gates: Silesia smaller than {LINE:,} (zstd -3), compress >= {CF}, decompress >= {DF}, and on c6 no domain more than 1% bigger than zstd -3 or below 95% of its speed. "
              "Speed is judged by same-VM A/B: `HZ_HOST=<your VM> bench/ab turbo <treeA> <treeB> 3` (A = the repository root C:/Users/Sarthak/Documents/hillzip, which holds main; B = your worktree) prints same_bytes and speed ratios B/A for Silesia, c6 and each c6 domain; noise is about 0.2 to 0.5% on Silesia and about 1% per domain per pair. It waits for the VM's lock; other rounds share the VMs. Commit after each item that pays, with its measured ratios in the message. " + COMMON)
RULE8 = (f"Priced size budget. (1) Gates: every candidate still beats zstd -3 on Silesia in score-all (total_out < {LINE:,}, c_mbps >= {CF}, d_mbps >= {DF}) with regress.domains and slow empty. "
         "(2) A same-output change, or one that changes only the decoder, must gain at least 1% on the side it speeds up in `bench/ab <before> <after> 3` on one VM (silesia.c >= 1.01 for an encoder change, silesia.d >= 1.01 for a decoder change; a start-up, build or I/O change that leaves Silesia flat may count c6 instead: sets.c6.c or sets.c6.d >= 1.02), while neither Silesia ratio falls below 0.99 and no c6 domain ratio falls below 0.98 in either direction. "
         f"(3) A size-for-speed trade: Silesia total_out <= {BUDGET:,} (+0.3%) and under the line, every c6 domain within 1% of zstd -3, and silesia.c - 1 >= 8 x (size growth) with silesia.d >= 0.99. ")

jobs = [
    {"id": "U9-1", "track": "ultra", "kind": "propose", "tier": "hard", "maxRuns": 10, "idea": "Stronger BWT coder within today's decode floors",
     "detail": GOAL_U + "Wave 6b's job U6-3 measured stronger coders for ultra's BWT output (ultra/src/bwt.c) on one VM, against about 20 ns per BWT byte for today's coder (decode is bound by mispredicted bit branches and instruction count): a Huffman-shaped tree plus an order-0 input plus a per-(previous symbol, node) SSE stage gave -260 KB on Silesia's five BWT files (-2.0%) for +3 to +6 ns per byte (osdb +15), about +0.45 s of Silesia decode; logistic averaging -0.5% for +3.2 ns; count-based counters +6.7 ns; a QLFC-style rank/run coder was larger and +26 ns; branchless and lookahead decoding were slower. Only its counter initialization (no decode cost) was merged (climb/ultra.jsonl, round 6b). "
     "Over about +1 ns per byte, the coder trips the c6 'small' domain's decode floor (3 of its 5 files go BWT). The owner chose to keep today's floors. So make the strong coder a second BWT coding the block chooser can pick per block (choose_block in ultra/src/main.c prices each block's bytes plus a price per modelled decode second): measure the strong coder's decode cost per byte on the bench core, add it to the chooser's decode model, and let the price decide, so it is used only where its saving is worth its decode time and every floor holds. Do not key the choice on block size or anything else that tunes to Silesia; the price must decide. Report Silesia bytes per BWT file, Silesia decode seconds, and the c6 text, structured and small domains (bytes and decode MB/s against their floors)."},
    {"id": "U9-2", "track": "ultra", "kind": "propose", "maxRuns": 8, "idea": "Per-slice value dictionary for volumes in the numeric-array coder",
     "detail": GOAL_U + "Wave 6b's numeric-array coder (ultra/src/num.c, container mode 5; job U6-6 in climb/ultra.jsonl) codes 16-bit image regions with a two-stage NLMS predictor and a value dictionary for scaled sample sets. Its author noted that some MRI volumes (for example the training set's ds000228 NIfTI volume in /data/t6/images) stay on the generic coder because their value sets change from slice to slice, and that a per-slice value dictionary would help them. Add it, generically (detected from the data), and let the existing slice trial decide when it pays. Report the c6 and t6 images domains (bytes, decode MB/s against the floor), Silesia mr and x-ray, and the decode-time cost."},
    {"id": "M9-1", "track": "max", "kind": "propose", "maxRuns": 10, "idea": "Port ultra's numeric-array coder (U6-6) to max",
     "detail": GOAL_M + "Port ultra's numeric-array coder (ultra/src/num.c, num.h, and sbe.c's context-coded stream sbe_mc; wave 6b job U6-6, merged in ultra at 3e2bbd3) to max: 16-bit image regions (two-stage NLMS prediction, value dictionary, log-bucket symbols) and fp32/fp16/bf16/fp64 arrays, with the same slice trial so the generic coder runs whenever the numeric result is not clearly better. In ultra it took Silesia mr from 2,044,105 to 1,584,515 bytes and x-ray from 3,684,002 to 3,502,843, for about +0.06 s of decode in total (mr +0.10 s, x-ray -0.04 s). "
     f"max has about {mg - md:.2f} s of decode slack: its author noted that dropping the 16-tap second stage (mode 4 of num.c, used only on mr) saves about 0.08 s of mr decode for about 40 KB on mr, so measure both and keep what fits under max's gate with margin. Report Silesia mr and x-ray bytes and decode seconds, max's Silesia total and c/d, and the c6 images and tensors domains."},
    {"id": "M9-2", "track": "max", "kind": "propose", "maxRuns": 8, "idea": "Port ultra's typed CSV coder (U6-7) to max",
     "detail": GOAL_M + "Port ultra's typed CSV coder (ultra/src/csvt.c, csvt.h: container mode 3, with byte planes in mode 4 on the static back end; wave 6b job U6-7, merged in ultra at 3e2bbd3) to max. In ultra it made the c6 'tabular' domain 0.499 of paca -10 (from 0.673), the t6 tabular domain 24 to 35% smaller, and c6 'small' smaller (a zipcode CSV), with Silesia byte-identical (no Silesia file takes it). Keep its sample estimate and slice trial, and the encoder's re-decode check. Report c6 tabular and small (bytes, c and d against the floors), and that Silesia is unchanged."},
    {"id": "T9-1", "track": "turbo", "kind": "propose", "maxRuns": 12, "idea": "Faster Huffman literal decode",
     "detail": TURBO_GOAL + "Acceptance, exact: " + RULE8 + "turbo's literal decode (turbo/src/lits.c, decode half: one Huffman table per block, 4 interleaved streams, codes up to 11 bits) takes about 16% of Silesia decode time and about 28% on c6 images and x-ray (round 8's phase timings, climb/turbo.jsonl). Make it faster without changing the format: for example wider refills, more symbols per refill, a table layout with fewer dependent loads, decoding the 4 streams in lockstep with fewer branches, and the tail handled once per block. A two-symbol table only pays for short codes (round 8's review: x-ray, sao and ooffice literals average 6.5 to 7.5 bits), so measure before relying on it. Use HZ_HOST=hzb2 for bench/ab. The decoder must stay bounds-checked on malformed input."},
    {"id": "T9-2", "track": "turbo", "kind": "propose", "maxRuns": 8, "idea": "Hidden copy calls and build flags",
     "detail": TURBO_GOAL + "Acceptance, exact: " + RULE8 + "Round 8's turbo -1 job found that Ubuntu's default _FORTIFY_SOURCE turned literal copies into __memcpy_chk calls and that gcc turned a 16-byte copy loop into a memcpy call per sequence; removing both (-U_FORTIFY_SOURCE in the Makefile, straight-line copies the compiler cannot turn into calls) sped turbo -1 up (turbo1/ commits 423edf5 and e57e110 on main). Check turbo's hot loops the same way (objdump -d build/hz on a VM, look for calls to memcpy, memmove, memset and *_chk in the decoder's sequence and literal loops and the encoder's parse loop) and remove every call that costs time. Use HZ_HOST=hzb for bench/ab."},
    {"id": "F9", "track": "turbo", "kind": "propose", "tier": "hard", "maxRuns": 12, "idea": "Fold turbo -1 into turbo as compression level 1",
     "detail": TURBO_GOAL + "The owner chose to fold turbo -1 (track turbo1, directory turbo1/: a copy of turbo made in round 8 with a quicker encoder aimed at zstd -1, same stream format, decoded by turbo's decoder) into turbo as one program, so speed-ups no longer have to be ported between two copies. "
     "Result wanted: turbo/ builds one `hz` with `hz c` (today's turbo encoder, the default), `hz c -1` (turbo1's encoder) and `hz d` (one decoder for both); turbo1/ is deleted on your branch. One decoder: turbo's (turbo1's decoder copy goes). Encoder: bring turbo1's parser and its encode-side differences (its entropy-table reuse thresholds and caches, its output streaming, its CRC kernel where it differs) into turbo/ as the level-1 path, parameterized or in separate files (for example enc1.c), so that later changes to either level stay easy to apply. turbo1's own history is in climb/turbo1.jsonl and its commits on main (git log -- turbo1/). "
     f"Exact requirements, checked by the integrator: (a) `hz c` output is byte-identical to main's turbo on Silesia, c6 and some /data/t6 files, and `hz c -1` output is byte-identical to main's turbo1 (compare on a VM under `flock -s /opt/hzbench`, cmp); (b) speed: `bench/ab turbo <main> <your tree> 3` shows Silesia c and d >= 0.99 and no c6 domain below 0.98; and `bench/ab turbo1 <main> <your tree> 3` (the harness scores track turbo1 from turbo/ as `hz c -1` when a tree has no turbo1/src, and from turbo1/ when it does, so main is scored from turbo1/ and your tree from turbo/) shows the same limits; (c) `bench/score-all turbo1 <your tree>` still beats zstd -1 (Silesia smaller than {L1LINE:,} bytes, compress >= {L1CF}, decompress >= {L1DF}, c6 regress.domains and slow empty) and `bench/score-all turbo <your tree>` still beats zstd -3. "
     "Keep the merge of later jobs simple: the turbo jobs T9-1 (literal decode, lits.c decode half) and T9-2 (build flags and copy loops) run at the same time and are merged before you, so keep your edits to the decoder minimal. Use HZ_HOST=hzb3 for bench/ab."},
]

TRACKS = f"""Tracks, each in its own directory with src/ and a Makefile that builds build/hz (CLI `hz c` / `hz d`, stdin to stdout). Speeds are single-thread CPU time; gates are the competitor's own speed averaged over the three 2-core VMs, plus 3%.
- ultra/: beats paca -10 on Silesia (smaller than 43,872,026 bytes, compress >= 2.60, decompress >= 70.2 MB/s) and is judged per c6 domain against paca -10. Today: {U[0]:,} bytes, c {U[1]}, d {U[2]}, objective.raw {U[3]}.
- max/: beats xz -9e (smaller than 48,456,004 bytes, compress >= 2.33, decompress >= 99.2). Today: {M[0]:,} bytes, c {M[1]}, d {M[2]}, objective.raw {M[3]}.
- turbo/: beats zstd -3 (smaller than {LINE:,} bytes, compress >= {CF}, decompress >= {DF}). Today: {T[0]:,} bytes, c {T[1]}, d {T[2]}.
- turbo1/: turbo -1, beats zstd -1 (smaller than {L1LINE:,} bytes, compress >= {L1CF}, decompress >= {L1DF}); job F9 folds it into turbo/ as level 1 this round.
- fast/: not part of this round."""

SCORING = ("It builds there and round-trips every file byte-exactly through the CLI, one fresh process per file and direction: Silesia (12 files, 211,938,580 bytes, /data/climb) and the c6 sample (about 101 MB in 11 domains, /data/c6/<domain>/<file>). "
           "It prints one JSON object: ok (round trip on every file AND Silesia's size line and two speed gates AND a baseline present), total_out, c_mbps, d_mbps (Silesia), sets, objective (raw: per c6 file its size over the reference's, geometric mean per domain, then over the domains; lower is better), per_domain (bytes, reference bytes, c_mbps, d_mbps; keys 'c6/<domain>'), "
           "regress (files more than 0.5% and domains more than 1% bigger than the incumbent: main at this round's start for ultra and max, zstd -3 for turbo, zstd -1 for turbo1), slow (domains below their speed floor), missing, base, err, files[]. References: paca -10 for ultra and max, zstd -3 for turbo, zstd -1 for turbo1.")

ACC_UM = ("Use only score-all results. A verified result V improves on X when ALL of these hold: V.ok is true; V.total_out < {line}; V.regress.files and V.regress.domains are empty; V.slow is empty; and ONE of: "
          "(a) V.objective.raw <= X.objective.raw - 0.001 and V.total_out <= 1.001 * X.total_out; (b) V.total_out < X.total_out and V.objective.raw <= X.objective.raw + 0.0005; "
          "(c) V.total_out <= X.total_out and V.objective.raw <= X.objective.raw and (V.c_mbps >= 1.05 * X.c_mbps or V.d_mbps >= 1.05 * X.d_mbps). regress and slow compare against main at this round's start (the installed baseline). In notes, report the final Silesia total, c, d, objective and per-domain bytes against paca -10.")

args = {
    "round": 9,
    "roundTag": "9a",
    "userRequest": {
        "quote": "ok, start on agent ideas",
        "approved": "round 9 from the agents' ideas: ultra U9-1 (stronger BWT coder, keeping today's decode floors: the owner chose 'Keep today's rule') and U9-2 (MRI volumes); max M9-1 (numeric arrays from ultra) and M9-2 (typed CSV from ultra); turbo T9-1 (literal decode) and T9-2 (hidden copy calls); turbo -1 folded into turbo as one program (the owner chose 'Fold into one program', job F9); L9-1 (turbo -1 size) runs in wave 9b after the fold. Not chosen: T9-3",
        "when": "answers to the main agent's plan questions in this session, 2026-12-08 evening",
    },
    "baseCommit": base,
    "vmCores": 2,
    "scoreMinutes": "1-25 (ultra and max score-all about 10; bench/ab about 10 to 20)",
    "scoreAll": True,
    "vmNote": "the VMs are not equally fast and timings jitter by a few %; three tracks share them this round. For a speed decision between two variants use one VM (HZ_HOST=...) or bench/ab",
    "tracksText": TRACKS,
    "scoringText": SCORING,
    "best": {"ultra": {"commit": base, "total_out": U[0], "c_mbps": U[1], "d_mbps": U[2], "ok": True, "objective": U[3]},
             "max": {"commit": base, "total_out": M[0], "c_mbps": M[1], "d_mbps": M[2], "ok": True, "objective": M[3]},
             "turbo": {"commit": base, "total_out": T[0], "c_mbps": T[1], "d_mbps": T[2], "ok": True}},
    "jobs": jobs,
    "perfile": {"ultra": "see your own first score of main (files[] and per_domain)", "max": "see your own first score of main (files[] and per_domain)",
                "turbo": "At round 8's start (turbo has since become about 14% faster to compress and 8% faster to decompress on Silesia, bytes within 0.04%; your own first score of main gives today's per-file numbers):\n" + R8['perfile']['turbo']},
    "tracks": ["ultra", "max", "turbo"],
    "integratorRuns": 12,
    "integratorTier": {"ultra": "standard", "max": "standard", "turbo": "standard"},
    "extraReturn": " Also return objective (objective.raw of that score, if any) and regress (JSON of its regress and slow fields).",
    "acceptRule": {
        "ultra": ACC_UM.format(line=43872026),
        "max": ACC_UM.format(line=48456004),
        "turbo": ("Use score-all for the gates and bench/ab for speed decisions. " + RULE8 +
                  "Apply it per addition: when you add a candidate to the merged tree, run `HZ_HOST=hzb3 bench/ab turbo <merged tree before> <merged tree after> 3`; T9-1 and T9-2 are judged by (2) or (3). "
                  "F9 (the fold) is judged by its own requirements instead of a speed gain: on the merged tree, `hz c` must stay byte-identical to the tree before it and `hz c -1` byte-identical to main's turbo1 (cmp on Silesia, c6 and a few /data/t6 files); bench/ab turbo before/after and bench/ab turbo1 <main> <after> must show Silesia c and d >= 0.99 and no c6 domain below 0.98 (for turbo1, the level-1 path gains T9-1's and T9-2's decoder and build changes, so faster is expected); score-all turbo and score-all turbo1 of the merged tree must still beat zstd -3 and zstd -1 respectively; turbo1/ is deleted in the same merge. "
                  "At the end run `HZ_HOST=hzb3 bench/ab turbo <main at the round start> <final> 3` and, if F9 merged, `HZ_HOST=hzb3 bench/ab turbo1 <main at the round start> <final> 3`, and report both in notes. Improved means at least one addition was kept."),
    },
    "integratorNotes": {
        "ultra": "Merge U9-2 first (numeric arrays, small), then U9-1 (BWT coder and the chooser's decode model). Re-check slow after each: the decode floors bind.",
        "max": "M9-1 and M9-2 both add a container mode byte and ultra's static back end (sbe.c): keep one copy, ultra's mode numbers (3 typed CSV, 4 byte planes, 5 numeric array), and one HZ_VERSION bump for max (to 6). Merge M9-1 first; check Silesia's decode gate after each (max has little slack).",
        "turbo": "Merge order: T9-2 (build flags and copies), T9-1 (literal decode), then F9 (the fold) last, rebased onto the merged tree: re-check its byte identity at both levels there. After the merge, turbo1/ must be gone from main and bench/score turbo1 <main> must score turbo/ at level 1. After T9-1 and after F9, also run the decoder on a few truncated and bit-flipped streams (exit non-zero, never crash).",
    },
}
json.dump(args, open(out, 'w', newline='\n'), indent=1)
print('jobs', [j['id'] for j in jobs], 'ultra', U, 'max', M, 'turbo', T, f'ultra slack {ug - ud:.3f} s, max slack {mg - md:.3f} s, budget {BUDGET}')
