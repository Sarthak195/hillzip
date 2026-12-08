"""Build prompts/workflows/round-08.args.json: round 8, turbo speed (jobs A, B, C, D1, D2) and a new track turbo1 (turbo -1,
aimed at zstd -1, job L1).
usage: python make-round-08-args.py <base_commit> <plan8.json> <out.json>
Inputs: bench/tracks.env (TURBO_* and TURBO1_* gates), results/r5/stats-final7-*.jsonl (turbo and zstd -3, same method),
results/r5/stats-gateszstd-*.jsonl (zstd -1 per Silesia file), bench/r6/base6-turbo.json and base6-turbo1.json (c6 references),
climb/turbo.jsonl (turbo's last score-all), plan8.json (the read-only planning workflow's analysis, used for its numbers).
Owner decisions (2026-12-08, this session): encoder jobs A, B, C; decoder jobs D1, D2 (not E, not the ratio job F); rule
"Priced size budget"; and "Add a turbo -1 job now" (a quicker encoder aimed at zstd -1, same format and decoder)."""
import collections, glob, json, re, sys

base, plan_p, out = sys.argv[1:4]
env = dict(re.findall(r'(TURBO1?_\w+)=(\S+?);?\s', open('bench/tracks.env').read() + ' '))
LINE, CF, DF = int(env['TURBO_LINE']), float(env['TURBO_CFLOOR']), float(env['TURBO_DFLOOR'])
L1LINE, L1CF, L1DF = int(env['TURBO1_LINE']), float(env['TURBO1_CFLOOR']), float(env['TURBO1_DFLOOR'])
assert (LINE, CF, DF) == (66481121, 248.54, 744.3) and (L1LINE, L1CF, L1DF) == (73239638, 458.95, 840.7)

last = [json.loads(l) for l in open('climb/turbo.jsonl') if l.strip()][-1]
assert last['id'] == 'merge' and last['total_out'] == 65870262
T = (last['total_out'], round(last['c_mbps'], 1), round(last['d_mbps'], 1))
BUDGET = int(T[0] * 1.003)

z1 = {}
for p in glob.glob('results/r5/stats-gateszstd-hzb*.jsonl'):
    for line in open(p):
        r = json.loads(line)
        if r['set'] == 'silesia' and r['who'] == 'zstd-1':
            z1[r['file']] = r['out']
assert sum(z1.values()) == L1LINE

# turbo and zstd -3 per Silesia file, same-method final7 run
agg = collections.defaultdict(lambda: [0, 0, 0.0, 0.0])
for p in glob.glob('results/r5/stats-final7-hzb*.jsonl'):
    for line in open(p):
        r = json.loads(line)
        if r['set'] == 'silesia' and r['who'] in ('hz-turbo', 'zstd-3') and r['ok']:
            g = agg[(r['who'], r['file'])]; g[0] += r['in']; g[1] = r['out']; g[2] += r['c']; g[3] += sum(r['d']) / len(r['d'])
files = sorted({f for _, f in agg})
tc = sum(agg[('hz-turbo', f)][2] for f in files); td = sum(agg[('hz-turbo', f)][3] for f in files)
PERFILE = '; '.join(f"{f}: turbo {agg[('hz-turbo', f)][1]:,} B vs zstd -3 {agg[('zstd-3', f)][1]:,} and zstd -1 {z1[f]:,}, turbo {agg[('hz-turbo', f)][0] / 1e6 / agg[('hz-turbo', f)][2]:.0f} / {agg[('hz-turbo', f)][0] / 1e6 / agg[('hz-turbo', f)][3]:.0f} MB/s, "
                    f"{100 * agg[('hz-turbo', f)][2] / tc:.0f}% of turbo's compress and {100 * agg[('hz-turbo', f)][3] / td:.0f}% of its decompress time" for f in files)


def c6tab(path, who):
    b = json.load(open(path))
    dom = collections.defaultdict(int)
    for k, v in b['files'].items():
        dom[k.rsplit('/', 1)[0]] += v['ref']
    return '\n'.join(f"{d}: {who} {dom[d]:,} bytes, {e['ref_c']:.0f} MB/s compress, {e['ref_d']:.0f} MB/s decompress" for d, e in sorted(b['domains'].items()))


C6Z3, C6Z1 = c6tab('bench/r6/base6-turbo.json', 'zstd -3'), c6tab('bench/r6/base6-turbo1.json', 'zstd -1')
plan = json.load(open(plan_p))
assert plan['menu']['jobs'] and len(plan['critiques']) == 2

QUOTE = "my main focus is having high compress and decompress speeds ... if u cant do much with compression ratio, focus on speed then"

GOAL = (f"Round 8 goal, approved by the owner: make turbo faster to compress AND decompress. The owner's words: \"my main focus is having high compress and decompress speeds\", and, since turbo's size lead is thin, \"if u cant do much with compression ratio, focus on speed then\". "
        f"turbo today (main {base}; score-all, the average of three VMs' fastest runs): Silesia {T[0]:,} bytes, compress {T[1]} MB/s, decompress {T[2]} MB/s. Its gates stay: Silesia smaller than {LINE:,} bytes (zstd -3), compress >= {CF}, decompress >= {DF} MB/s, and on the climb sample c6 no domain more than 1% bigger than zstd -3 and none below 95% of zstd -3's speed (bench/r6/base6-turbo.json). "
        "The c6 domain 'images' is the tightest: 1.0074 of zstd -3, about 12 KB from its 1% limit. A planning pass (four analysts and two reviewers, read-only) found that size has little room: at most 0.15 to 0.6% on Silesia for 2 to 3% of compress speed, so speed must come mainly from same-output implementation work. "
        f"Silesia per file (final7: 3 passes on 3 VMs; turbo bytes, compress / decompress MB/s, share of CPU): {PERFILE}. "
        "Literal-heavy files (x-ray, sao, dickens, mr, ooffice, reymont) are the slowest; dickens compresses slower than zstd -3 (0.985x). On c6 (files of 0.5 to 3.3 MB) each process start costs about 0.8 ms to compress and 1.0 ms to decompress. "
        "No profiler is installed on the VMs: time stages with clock_gettime in a build you do not commit (enc.c already has T_PROF timers). "
        "Everything runs single-threaded on aarch64 Neoverse-V2 (gcc 13, -O2 -march=native): NEON and the CRC32 instructions are available; keep a portable #else path and portable compiler flags (no -mcpu=...). Generic methods only: no rules keyed to file names, sizes or contents of particular files. "
        "Never read anything under C:/Users/Sarthak/Documents/hillzip/local/ except your own worktree, and on the VMs never use sudo or read /srv or /root: they hold the validation and test data. ")

AB = ("How speed is judged this round: same-VM A/B, because the gains sought (1 to 5%) are near the noise of single scores on different VMs. "
      "`HZ_HOST=<your VM> bench/ab turbo <treeA> <treeB> 3` builds and scores both trees alternately on one VM (A B B A A B), waiting for the VM's lock, and prints one JSON object: same_bytes, and speed ratios B/A (geometric means; above 1 = B faster) for Silesia (silesia.c, silesia.d), for c6 (sets.c6) and for each c6 domain (domains). "
      "Use the repository root C:/Users/Sarthak/Documents/hillzip (main) as A and your worktree as B: turbo/ on main does not change until this round's integration (ultra's wave 6b changes only ultra/). "
      "An A/A test measured noise of about 0.2 to 0.5% on Silesia and up to about 1% per c6 domain with one pair; three pairs take roughly 10 to 20 minutes while the other round (ultra, wave 6b) shares the VMs, so start one and keep working. Each bench/ab counts as one of your score runs; plain `bench/score turbo <tree>` stays available for quick size and gate checks. "
      "Same output means bench/ab's same_bytes is true AND the c6 and Silesia per-file sizes in its runs equal main's; for any encoder change, also compare a few /data/t6 files (compress with both builds on a VM under `flock -s /opt/hzbench`, then cmp). Commit after each item that pays, with its measured ratios in the commit message, so the integrator can take part of your branch. ")

RULE8 = (f"Priced size budget (owner's choice). (1) Gates: every candidate still beats zstd -3 on Silesia in score-all (total_out < {LINE:,}, c_mbps >= {CF}, d_mbps >= {DF}) with regress.domains and slow empty (c6 vs zstd -3; regress.files is informational). "
         "(2) A same-output change, or one that changes only the decoder, must gain at least 1% on the side it speeds up in `bench/ab <before> <after> 3` on one VM (silesia.c >= 1.01 for an encoder change, silesia.d >= 1.01 for a decoder change; a start-up or I/O change that leaves Silesia flat may count c6 instead: sets.c6.c or sets.c6.d >= 1.02), while neither Silesia ratio falls below 0.99 and no c6 domain ratio falls below 0.98 in either direction. "
         f"(3) A size-for-speed trade (only job B's phase 2): Silesia total_out <= {BUDGET:,} (today +0.3%) and still under {LINE:,}; every c6 domain within 1% of zstd -3 (regress.domains empty); and it must pay at the frontier rate on the side it moves: silesia.c - 1 >= 8 x (total_out_after / total_out_before - 1), with silesia.d >= 0.99. ")

DETAIL = {
    'A': ("Job A: start-up, I/O and build flags, with no change to the stream format or to any compressed byte. Items, each measured on its own with bench/ab and kept only if it pays: "
          "(1) link turbo statically (add -static to turbo/Makefile, as fast/ did in commit b636d9c: per-process start-up counts in every c6 score; keep the build working if a static libc is missing); "
          "(2) the compress side's CRC32C of the whole input (main.c runs hz_crc32c over the input before th_compress): compute it per 128 KB block inside th_compress's block loop while the block is hot, and combine the block CRCs with shift operators; this changes th_compress's signature in th.h (add an out-parameter); "
          "(3) crc.h: hz_crc_combine squares a matrix per call; use a precomputed table of x^(8*2^k) operators; "
          "(4) memory set-up: tbl_alloc maps and zeroes a 2 MiB huge-page region for about 768 KB of tables; for small inputs try a smaller or plain allocation (measure small c6 files and Silesia: the huge page helps big files); the compress output buffer can use the same huge-page mapping as the input; "
          "(5) anything else the phase timings show in start-up or I/O. Skip changes the CPU-time measurement cannot see (skipping free or munmap at exit only moves the work into the kernel's exit, which is still counted). "
          "Stay on the compress side of th.h and main.c: job D2 moves the decode side's CRC into the decoder and changes th_decompress and the CRC compare in main.c; keep your edits away from those lines. Report Silesia and c6 ratios separately for each item. Planning estimate: Silesia +1 to 2% compress, +2 to 3% decompress, more on c6."),
    'B': ("Job B: encoder parse speed (turbo/src/enc.c: parse, count and the indexing loops). Phase 0: a T_PROF build on dickens, webster, sao, x-ray, nci, mozilla and one c6 images file to split parse, literals, sequences and system time, with iteration counts; put the split in your summary. "
          f"Phase 1, same output (bench/ab same_bytes true): the parse is latency-bound on two dependent random table loads per position (t8 512 KB and t4 256 KB), so prefetch the next position's table slots and pipeline the hash computation; reuse the 8-byte match length when the 4- and 8-byte candidates are the same entry instead of a second count(); a NEON 16-byte compare in count(); unroll the in-match inserts for long matches; branch hints on rare paths. Commit each item that pays. "
          f"Phase 2, only after phase 1 is committed: size-for-speed trades, swept as -D macros and then made adaptive per block (for example a larger step or fewer in-match inserts on blocks that came out mostly literals, using the literal count signal the parser already has), under the rule's size budget: Silesia at most {BUDGET:,} bytes, every c6 domain within 1% of zstd -3 (check images first: about 12 KB of room), and compress gain at least 8 x the size growth. If phase 2 does not pay, leave your branch tip at phase 1's last commit. Planning estimate: phase 1 +2 to 4% compress."),
    'C': ("Job C: the encoder's entropy stage, same output (turbo/src/seq.c encode half from about line 93, turbo/src/lits.c encode half from about line 76, fse.c's fse_build_ct, util.c's huff_build). Phase 0: with T_PROF, check that literal and sequence encoding take at least about 8% of compress time on Silesia; if they take less, stop and report that (a small, honest result is fine). "
          "Items: 2 to 4 interleaved partial histograms merged at the end (avoids store-to-load stalls on repeated symbols); codes and counts in one pass; write each normalized table once instead of costing it and then writing it; skip the new-table attempt only when the reused table provably wins (the chosen table must not change); exact integer arithmetic where it gives identical results (prove identity with cmp on Silesia, c6 and some /data/t6 files); build only the FSE encode tables that are used. "
          "Do not reformat shared helpers or move code between the decode and encode halves of these files (job D1 edits the decode halves). Planning estimate: +0.5 to 1.5% compress."),
    'D1': ("Job D1: the decoder's sequence stage, with no change to the format or to the decoder's API (turbo/src/dec.c sequence execution, fse.c's fse_build_dt, seq.c's decode half including seqs_read_tables; not th.h or main.c, which job D2 changes). "
           "Phase 0: a phase-timer build (allocation and first touch, literal decode, the sequence stages, CRC, write) on Silesia and two c6 domains; put the shares in your summary, they tell everyone where decode time goes. "
           "Items: branch-free extra-bit reads in the SEQ macro (rb_get with n = 0 returns 0, so the extra-bits branches can go; issue the three table loads first; check the assembly for csel); copy 32 bytes unconditionally for literals, and for matches when the distance is at least 32, inside TH_SLACK = 64; build the FSE decode tables without the serial spread walk (fast/ did this in commit fa1d0ed: read it); cheaper table reading per block. "
           "The decoder must stay bounds-checked on malformed input (the post-round fuzz runs thousands of corrupted streams under ASan and UBSan). Planning estimate: +2 to 4% decompress."),
    'D2': ("Job D2: the decode side's CRC32C. Today main.c computes the CRC of the whole output after th_decompress returns, re-reading up to the whole file from memory. Compute it inside the decoder instead, per block right after the block's output is written (while it is in cache), and combine the block CRCs with shift operators, so main.c compares the result without a second pass. "
           "Every output byte must be covered exactly once: raw (stored) blocks, the final tail, very long matches. th_decompress gains a CRC out-parameter (turbo/src/th.h) and main.c compares it; keep a debug build that also runs the old full pass and asserts equality, and run it on all of Silesia and c6 before committing. "
           "Measure the CRC's share of decode time first (a phase-timer build). Job A changes the compress side of th.h and main.c and crc.h's combine function; keep your edits to the decode path (the integrator merges A before you). The decoder must stay bounds-checked. Planning estimate: +3 to 6% decompress."),
}

L1 = (f"Job L1: a new track, turbo1 ('turbo -1'), aimed at zstd -1: the owner chose to add it in this round. It is a second, quicker encoder for turbo's format: same stream magic \"HT\", same block syntax, so that turbo's decoder reads turbo1's streams unchanged. "
      f"Target: beat zstd -1 on Silesia on all three counts (smaller than {L1LINE:,} bytes, compress >= {L1CF} MB/s, decompress >= {L1DF} MB/s: zstd -1's own 3-pass, 3-VM speeds plus 3%) and on c6 no domain more than 1% bigger than zstd -1 and none below 95% of zstd -1's speed (bench/r6/base6-turbo1.json; `bench/score turbo1 <tree>` and `bench/score-all turbo1 <tree>` score it). "
      f"Setup: create turbo1/ in your worktree as a copy of turbo/ at main {base} (cp -r turbo turbo1, then commit), and change turbo1/ only; turbo/ stays untouched (other jobs change it this round). A copy scores today: Silesia {T[0]:,} bytes, compress about 275 MB/s, decompress about 990 MB/s: size and decompress already pass, compress needs about 1.65x overall. "
      f"zstd -1 per Silesia file: " + ', '.join(f"{k} {v:,}" for k, v in sorted(z1.items())) + ". "
      "Compress speed needed per file (zstd -1's speed over turbo's): x-ray 3.7x, dickens 1.85x, mr 1.87x, sao 1.78x, ooffice 1.70x, webster 1.68x, mozilla 1.47x, nci 1.22x (nci has only 0.6% size room). "
      f"c6 per domain:\n{C6Z1}\n"
      "Careful on c6: zstd -1 is as small as zstd -3 on records, tensors and tensors-q, and smaller than zstd -3 on tabular and genomic, so there the size room against zstd -1 is near zero and the speed must come from doing less work without losing matches (fast incompressible detection, cheaper table decisions), not from a weaker parser. "
      "Ideas: one small L1-resident hash table instead of two, no lazy step, a faster step-ahead on incompressible stretches, fewer in-match inserts, cheaper per-block entropy decisions (reuse the previous block's tables more, raw literals when coding saves little). The decoder may change only if turbo's decoder still reads the streams (keep the format); a decode-side speed-up belongs to turbo's own jobs. "
      "Report s = max(total_out / " + str(L1LINE) + ", " + str(L1CF) + " / c_mbps, " + str(L1DF) + " / d_mbps) per step (below 1 = the Silesia target is met), and the c6 domains in regress.domains or slow. Before finishing, check that turbo's decoder (main's turbo/build/hz d) decodes every Silesia file your build compressed, and cmp the results.")

HOSTS = {'A': 'hzb', 'B': 'hzb2', 'C': 'hzb3', 'D1': 'hzb', 'D2': 'hzb2', 'L1': 'hzb3'}
TITLES = {'A': 'Start-up, I/O and build flags', 'B': 'Encoder parse speed', 'C': 'Encoder entropy stage, same output',
          'D1': 'Decoder sequence stage', 'D2': 'CRC inside decode', 'L1': 'turbo -1: a quicker encoder aimed at zstd -1'}
jobs = []
for jid in ('L1', 'B', 'A', 'D2', 'D1', 'C'):  # longest and riskiest first
    if jid == 'L1':
        jobs.append({"id": jid, "track": "turbo1", "kind": "propose", "tier": "hard", "maxRuns": 14, "idea": TITLES[jid],
                     "detail": GOAL + L1 + f" Use HZ_HOST={HOSTS[jid]} for scores where a speed decides between variants."})
    else:
        jobs.append({"id": jid, "track": "turbo", "kind": "propose", "maxRuns": 12, "idea": TITLES[jid],
                     "detail": GOAL + AB + "Acceptance, exact (the integrator applies it): " + RULE8 + DETAIL[jid] + f" Your VM for bench/ab: HZ_HOST={HOSTS[jid]}."})

TRACKS = f"""Five tracks live side by side, each in its own directory with src/ and a Makefile that builds build/hz (CLI `hz c` / `hz d`, stdin to stdout). Speeds are single-thread CPU time; gates are the competitor's own speed averaged over the three 2-core VMs, plus 3%.
- turbo/: the speed codec (round 7). Beats zstd -3 on Silesia: smaller than {LINE:,} bytes, compress >= {CF} MB/s, decompress >= {DF} MB/s; on c6 no domain more than 1% bigger than zstd -3 or below 95% of its speed. Today (main {base}, score-all): {T[0]:,} bytes, c {T[1]}, d {T[2]}.
- turbo1/ (NEW in round 8, not on main yet): turbo -1, the same format with a quicker encoder. Must beat zstd -1: smaller than {L1LINE:,} bytes, compress >= {L1CF} MB/s, decompress >= {L1DF} MB/s, and the same c6 rule against zstd -1.
- ultra/, max/, fast/: not part of this round; do not touch them (ultra's wave 6b runs at the same time on the same VMs)."""

SCORING = ("It builds there and round-trips every file byte-exactly through the CLI, one fresh process per file and direction (so start-up cost counts): "
           "Silesia (the gate set: 12 files, 211,938,580 bytes, /data/climb) and the climb sample c6 (about 100 MB of training data in 11 domains, /data/c6/<domain>/<file>). "
           "It prints one JSON object: ok (round trip on every file AND Silesia's size line and two speed gates AND a baseline present), total_out, c_mbps, d_mbps (Silesia), "
           "sets, objective (raw: per c6 file its size over the reference's, geometric mean per domain, then over the domains), per_domain (bytes, the reference's bytes, c_mbps, d_mbps per domain, keys 'c6/<domain>'), "
           "regress (files: c6 files more than 0.5% bigger than the reference, informational; domains: c6 domains more than 1% bigger), slow (c6 domains below 95% of the reference's speed), missing, base, err, files[]. "
           "The reference is zstd -3 for turbo and zstd -1 for turbo1. bench/ab (above) compares two trees on one VM.")

args = {
    "round": 8,
    "userRequest": {
        "quote": QUOTE,
        "approved": "turbo round 8 for speed: jobs A (start-up and I/O), B (parser speed), C (entropy encode), D1 (decoder sequence stage) and D2 (CRC inside decode) under the 'Priced size budget' rule, plus a turbo -1 job (new track turbo1, aimed at zstd -1, same format and decoder). Not run: E (two-symbol Huffman) and F (ratio)",
        "when": "answers to the main agent's plan questions in this session, 2026-12-08",
    },
    "baseCommit": base,
    "vmCores": 2,
    "scoreMinutes": "1-20 (bench/ab with 3 pairs: 10 to 20)",
    "scoreAll": True,
    "vmNote": "the VMs are not equally fast and timings jitter by a few %, and ultra's wave 6b shares them this round; speed decisions use bench/ab on one VM (your brief names yours)",
    "tracksText": TRACKS,
    "scoringText": SCORING,
    "seedTarget": f"beat zstd -1: total_out < {L1LINE:,}, c_mbps >= {L1CF}, d_mbps >= {L1DF}, c6 regress.domains and slow empty",
    "best": {"turbo": {"commit": base, "total_out": T[0], "c_mbps": T[1], "d_mbps": T[2], "ok": True}},
    "jobs": jobs,
    "perfile": {"turbo": "Silesia: " + PERFILE + "\nc6 (zstd -3):\n" + C6Z3, "turbo1": "zstd -1 on Silesia: " + ', '.join(f"{k} {v:,}" for k, v in sorted(z1.items())) + "\nc6 (zstd -1):\n" + C6Z1},
    "tracks": ["turbo", "turbo1"],
    "integratorRuns": 12,
    "integratorTier": {"turbo": "standard", "turbo1": "standard"},
    "acceptRule": {
        "turbo": ("Use score-all for the gates and bench/ab for speed decisions. " + RULE8 +
                  "Apply it per addition: when you add a candidate to the merged tree, run `HZ_HOST=hzb3 bench/ab turbo <merged tree before> <merged tree after> 3` and the addition is kept only if it passes (2) or (3) for that candidate's kind, and score-all of the merged tree passes (1). "
                  "A candidate whose bench/ab shows same_bytes false is a size trade and is judged by (3). At the end run `HZ_HOST=hzb3 bench/ab turbo <main at the round start> <final merged tree> 3` and report its Silesia, c6 and per-domain ratios in notes; no c6 domain may end below 0.98 of the round start in either speed (if one does, drop the last addition that caused it). "
                  "Improved means at least one addition was kept."),
        "turbo1": (f"Use only score-all results (`bench/score-all turbo1 <tree>`). For a verified result V let s(V) = max(V.total_out / {L1LINE}, {L1CF} / V.c_mbps, {L1DF} / V.d_mbps). "
                   "V is complete when every file round-trips on every VM, s(V) < 1, V.regress.domains is empty and V.slow is empty (c6 against zstd -1), and main's turbo decoder (turbo/build/hz d, built from main) decodes V's Silesia streams to the original bytes (check with cmp). "
                   "Merge into main ONLY a complete candidate; if L1 is not complete, do not merge: return improved false and report s(V), the Silesia total, c and d, and the c6 domains in regress or slow."),
    },
    "integratorNotes": {
        "turbo": ("Merge order: A (start-up, I/O and build flags: it shifts every later baseline), C (encoder entropy, same output), D1 (decoder sequence stage), D2 (CRC inside decode: rebase over A's th.h and main.c), then B last (its phase-2 size trades are priced on the merged tree; re-check them there, and if they fail, take B's phase-1 commit only). "
                  "Jobs commit item by item with measured ratios in the messages: you may take part of a branch (git cherry-pick) when its later items fail. After D1 and D2, also run the decoder on a few truncated and bit-flipped streams (it must exit non-zero, never crash). Pin every bench/ab of yours to HZ_HOST=hzb3."),
        "turbo1": "L1 is the only candidate. Score it with score-all, check the decode by main's turbo decoder as the rule says, and merge only if complete.",
    },
    "plan": {"ratio_verdict": plan['menu']['ratio_verdict'][:600], "second_target": plan['menu']['second_target'][:400]},
}
json.dump(args, open(out, 'w', newline='\n'), indent=1)
print('jobs', [j['id'] for j in jobs], 'turbo', T, 'budget', BUDGET, 'turbo1 gates', L1LINE, L1CF, L1DF)
