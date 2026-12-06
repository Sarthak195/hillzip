"""Build prompts/workflows/round-05.args.json from the 2-core gate run (results/r5/gates2c-summary.json + raw rows).
usage: python make_r5_args.py <summary.json> <base_commit> <out.json> <rows.jsonl>..."""
import json, math, sys, collections

summ = json.load(open(sys.argv[1]))['silesia']
base = sys.argv[2]
out = sys.argv[3]
rows = [json.loads(l) for p in sys.argv[4:] for l in open(p) if l.strip()]


def up(x, d):
    f = 10 ** d
    return math.ceil(x * f) / f


avg = lambda w, k: summ[w][k][0]
G = {
    'max': (up(avg('xz-9e', 'c') * 1.03, 2), up(avg('xz-9e', 'd') * 1.03, 1)),
    'fast': (up(avg('brotli-11', 'c') * 1.03, 2), up(avg('brotli-11', 'd') * 1.03, 1)),
    'ultra': (up(avg('pv4-10', 'c') * 1.03, 2), up(avg('pv4-10', 'd') * 1.03, 1)),
    'p9': (up(avg('pv4-9', 'c') * 1.03, 2), up(avg('pv4-9', 'd') * 1.03, 1)),
    'p8': (up(avg('pv4-8', 'c') * 1.03, 2), up(avg('pv4-8', 'd') * 1.03, 1)),
}
M = (round(avg('hz-max', 'c'), 3), round(avg('hz-max', 'd'), 1))
F = (round(avg('hz-fast', 'c'), 3), round(avg('hz-fast', 'd'), 1))
P10 = (round(avg('pv4-10', 'c'), 3), round(avg('pv4-10', 'd'), 1))
P9 = (round(avg('pv4-9', 'c'), 3), round(avg('pv4-9', 'd'), 1))
P8 = (round(avg('pv4-8', 'c'), 3), round(avg('pv4-8', 'd'), 1))
XZ = (round(avg('xz-9e', 'c'), 3), round(avg('xz-9e', 'd'), 1))
BR = (round(avg('brotli-11', 'c'), 3), round(avg('brotli-11', 'd'), 1))

# per-file: bytes and average speeds (MB/s of CPU time over all runs on all VMs)
pf = collections.defaultdict(lambda: {'out': None, 'in': 0, 'c': [], 'd': []})
for r in rows:
    if r['set'] != 'silesia' or r['stopped']:
        continue
    e = pf[(r['who'], r['file'])]
    e['out'] = r['out']; e['in'] = r['in']; e['c'].append(r['c']); e['d'] += r['d']
files = sorted({r['file'] for r in rows}, key=lambda f: -next(r['in'] for r in rows if r['file'] == f))


def cell(w, f):
    e = pf[(w, f)]
    c = e['in'] / 1e6 / (sum(e['c']) / len(e['c'])); d = e['in'] / 1e6 / (sum(e['d']) / len(e['d']))
    return f"{e['out']:,} ({c:.2f}, {d:.0f})"


head = 'file: {} (compress MB/s, decompress MB/s; averages over 3 passes on each of the 3 VMs)\n'
perfile = {
    'ultra': head.format('ultra (= max today) bytes | paca -10 bytes') + '\n'.join(f"{f}: {cell('hz-max', f)} | {cell('pv4-10', f)}" for f in files),
    'fast': head.format('fast bytes | paca -9 bytes | paca -8 bytes') + '\n'.join(f"{f}: {cell('hz-fast', f)} | {cell('pv4-9', f)} | {cell('pv4-8', f)}" for f in files),
    'max': head.format('max bytes | paca -10 bytes | xz -9e bytes') + '\n'.join(f"{f}: {cell('hz-max', f)} | {cell('pv4-10', f)} | {cell('xz-9e', f)}" for f in files),
}

tracks_text = f"""Three tracks live side by side, each in its own directory with src/ and a Makefile that builds build/hz. Speeds are single-thread CPU time over the whole corpus; every gate is the competitor's own speed, averaged over the three VMs (re-measured this round on the 2-core VMs, 3 passes per VM), plus 3%.
- max/: LZ77 + adaptive binary range coder. Goal: beat xz -9e: smaller than 48,456,004 bytes on Silesia, compress >= {G['max'][0]} MB/s, decompress >= {G['max'][1]} MB/s.
- ultra/: NEW this round. It starts as an exact copy of max/ (only its stream magic differs: "HU"). Goal: beat paca -10, the strongest level of paca (Runable's own compressor, github.com/runablehq/paca, v4 d49c133): smaller than 43,872,026 bytes on Silesia (paca -10's size; ultra starts at 46,108,996, so 4.85% must go), compress >= {G['ultra'][0]} MB/s, decompress >= {G['ultra'][1]} MB/s. ultra may spend decode speed for size down to that gate; it does not have to beat xz's speeds.
- fast/: brotli/zstd-class design (Huffman literals, FSE sequences, optimal parse). Goal: beat brotli -11: smaller than 49,564,563 bytes, compress >= {G['fast'][0]} MB/s, decompress >= {G['fast'][1]} MB/s. This round fast also aims at paca -9 (see your job)."""

FASTGOAL = (f"This round's goal for fast, approved by the owner: beat paca -9 on Silesia on all three counts. paca -9, averaged over the three 2-core VMs: 48,882,035 bytes, compress {P9[0]} MB/s, decompress {P9[1]} MB/s; with the usual 3% margin the target is total_out < 48,882,035, c_mbps >= {G['p9'][0]} and d_mbps >= {G['p9'][1]}. "
            f"fast today: 48,760,783 bytes at c {F[0]} and d {F[1]} (same measurement), so it is already smaller (by 0.25%) and decodes faster; it compresses about {100 * (G['p9'][0] / F[0] - 1):.0f}% too slowly. A stretch goal is paca -8's decode speed ({P8[1]} MB/s, gate {G['p8'][1]}); fast is already 4.3% smaller than paca -8 on Silesia. "
            "The integrator keeps a change only if total_out stays under 48,882,035 and it raises decode speed by at least 3% (compress not more than 3% slower), or compress speed by at least 5% (decode not more than 2% slower), or makes the output smaller with both speeds held within 2%. The brotli gates still apply (ok must stay true). ")
ULTRAGOAL = (f"This round's goal for ultra, approved by the owner: beat paca -10 on Silesia on all three counts: total_out < 43,872,026, c_mbps >= {G['ultra'][0]}, d_mbps >= {G['ultra'][1]} (paca -10 averaged over the three 2-core VMs: compress {P10[0]} MB/s, decompress {P10[1]} MB/s, plus 3%). "
             f"ultra today is max's code: 46,108,996 bytes, c {M[0]}, d {M[1]}, so it has decode speed to spend and 2,236,970 bytes (4.85%) to find. paca -10's lead comes mostly from text (webster, dickens, reymont: about 1.84 MB of the gap; its engine uses a word-replacement transform plus BWT), then sao (0.58 MB), osdb (0.41 MB) and nci (0.14 MB); ultra already wins on mozilla, samba, mr, ooffice and xml. Generic methods only: a held-out set and a blind set you cannot see check that the gain carries over. "
             "Several jobs work on ultra at the same time and will be combined, so keep your change focused and say in your summary how much decode speed it costs. ")

jobs = [
    {"id": "U1", "track": "ultra", "kind": "propose", "tier": "hard", "maxRuns": 8, "idea": "BWT text mode",
     "detail": ULTRAGOAL + "Add a BWT block mode to ultra for text-like data, chosen per block by a trial against the existing LZ path (keep whichever codes smaller). Encoder: Burrows-Wheeler transform by suffix sorting, with a construction that stays fast on adversarial input (long runs, periodic data), for example SA-IS or a divsufsort-style algorithm, written yourself in C; blocks large enough to pay off on text (try 8 to 64 MiB; the VMs have 8 GB). Code the BWT output with a model fit for it, for example MTF plus run lengths with binary adaptive contexts (bzip2/bsc QLFC style) or direct adaptive coding of the BWT output with ultra's range coder (ultra/src/rc.h, 16-bit contexts with adaptive shifts). Decoder: inverse BWT (the LF-mapping walk is cache-miss bound; measure, and consider a combined table or a two-symbols-per-step walk), fully bounds-checked: a forged primary index, counts or lengths must never read or write out of bounds. Check the decode gate: about 30% of Silesia is text, so BWT blocks decoding at roughly 40 MB/s still fit if the rest stays near today's speed. Report total_out, c_mbps, d_mbps for each variant you scored and per-file bytes."},
    {"id": "U2", "track": "ultra", "kind": "propose", "maxRuns": 8, "idea": "Word transform for text",
     "detail": ULTRAGOAL + "Add a reversible word-level transform for text to ultra, applied before LZ when a trial on the block or file shows it wins (XWRT/WRT style). Parse the input into words (runs of letters), build a dictionary of the most frequent words from the input itself, store it compactly in the stream (sorted and front-coded, for example), and replace each dictionary word by a short code (one to three bytes, taken from byte values the text does not use or behind an escape), with capital-letter flags so that 'The' and 'the' share an entry. The LZ parser and the range coder then see shorter, more regular data; re-tune what needs it (the encoder already picks lc/lp from a menu per file). Decoding is a table lookup per code and should cost little decode speed. It must be safe and lossless on any input, including binary data that uses all 256 byte values (then the transform stays off), and the decoder must stay bounds-checked against a forged dictionary or codes. Report total_out, c_mbps, d_mbps per variant and per-file bytes."},
    {"id": "U3", "track": "ultra", "kind": "propose", "maxRuns": 8, "idea": "Structured-data transform",
     "detail": ULTRAGOAL + "Add transforms for structured data to ultra, chosen per block by trial like the existing filters in ultra/src/filter.c (x86 BCJ; byte planes plus delta, strides 1 to 8; 16-bit sample prediction). (a) Fixed-length records: find a record length L (say 2 to 1024 bytes) from how often bytes repeat at distance L, then transpose the block into L columns (byte i of every record together), optionally with a per-column delta or XOR against the previous record, and let LZ and the coder run on the columns. (b) Floating point: for 32- and 64-bit floats, split sign/exponent/mantissa bytes into planes (with delta where it helps). (c) Delimited text (CSV/TSV and similar): split fields into columns by delimiter position. The targets on Silesia are sao (a binary star catalogue: paca 3,807,096 bytes against ultra's 4,387,366), osdb (database records: 2,334,167 against 2,747,839) and x-ray; on data you cannot see, generated CSV and float-tensor files are where paca is strongest. Keep the decision cheap, keep the decoder bounds-checked, and store what the decoder needs in the filter side data. Report total_out, c_mbps, d_mbps per variant and per-file bytes."},
    {"id": "U4", "track": "ultra", "kind": "propose", "maxRuns": 8, "idea": "Order-2 mixed literal model",
     "detail": ULTRAGOAL + "Improve ultra's literal coding. Today a literal is coded bit by bit under one context: the top lc bits of the previous byte plus lp position bits (chosen per file from a menu), and after a match it is coded against the byte at rep0 (ultra/src/lz.c, ultra/src/litctx.h, ultra/src/rc.h). Add a second, higher-order context, for example a hashed order-2 or order-3 context of the previous bytes in a large table (try 2^20 to 2^24 entries), and mix the two predictions per bit: logistic mixing with weights selected by a small context, as in lpaq or lzma-cm, or a secondary estimation stage (SSE/APM) on top of today's probability. This costs decode time per literal bit, and ultra has room for that: its decode gate is far below today's speed. Sweep the main knobs (context order, table size, mixer contexts, learning rate) and report size and decode speed for each, plus per-file bytes for the best."},
    {"id": "F1", "track": "fast", "kind": "propose", "maxRuns": 8, "idea": "Lockstep match finder",
     "detail": FASTGOAL + "Port max's 8-lane lockstep binary-tree match finder to fast. max/src/mf.c got it in round 2 (job M4): it raised max's compression speed by 44% with byte-identical output. fast's finder (fast/src/mf.c, mf.h) is a binary tree over 3- and 4-byte hashes, depth 32, nice length 128, 64 MiB window, used by the optimal parser in fast/src/parse.c. Bring the same technique over (read max's version and the climb journal line for M4 first), aiming for identical or nearly identical output and a much faster encoder; then measure whether the freed time lets a deeper search or longer nice length win bytes back at the same speed. Report total_out, c_mbps, d_mbps for each variant."},
    {"id": "F2", "track": "fast", "kind": "propose", "maxRuns": 8, "idea": "Encoder stage cuts",
     "detail": FASTGOAL + "Make fast's encoder faster by cutting its biggest stage costs. perf is blocked on the VMs, so time the stages yourself (clock_gettime around the filter trial, the match finder, each parser pass, the literal-plan search, the FSE/Huffman table builds and the entropy coding, printed to stderr in a build you do not commit). Round 4 (job P1) already went from 3 parse passes to 2 and to match depth 32. Candidates now: decide filters on a sample of each block instead of a full trial compression; one DP pass priced with the previous block's real tables instead of two passes; skip or shrink the literal-plan search when the last plan still fits; cheaper price tables. Measure each knob's size and speed and keep the best point under the size line; report the curve in your summary."},
    {"id": "F3", "track": "fast", "kind": "propose", "maxRuns": 8, "idea": "Win back size",
     "detail": FASTGOAL + "Find size gains in fast that cost no speed, to widen the margin under paca -9's 48,882,035 bytes that the speed jobs will spend (fast is only 0.25% under it; round 4's speed-ups cost 0.41%). Ideas: price the DP's choices with the actual FSE and Huffman code lengths more exactly (literal-table costs, match-length and offset codes), add rep-match candidates at each position (rep1 and rep2 with their lengths), better block-level table reuse decisions, or a smarter literal plan. Every change must keep compress and decode speed within 2% of today's. Report total_out, c_mbps, d_mbps for each variant and per-file bytes."},
    {"id": "F4", "track": "fast", "kind": "propose", "maxRuns": 8, "idea": "Faster decode vs paca -8",
     "detail": FASTGOAL + f"Raise fast's decode speed so it also beats paca -8 (decode {P8[1]} MB/s; gate {G['p8'][1]}) while total_out stays under 48,882,035 and compression speed stays within 3%. Round 4 (job P2) already added huge-page buffers, a register-resident literal bit reader and chunked sequence decoding. perf is blocked on the VMs, so time the decode stages yourself (literal decode with the context tables, FSE sequence decode, match copy, table builds, CRC32C, output) in a build you do not commit, then speed up the dominant ones: for example two symbols per table lookup, fewer table builds, wider copies, or a layout change. A format change is fine if the decoder stays bounds-checked. Report total_out, c_mbps, d_mbps for each variant."},
]

args = {
    "round": 5,
    "baseCommit": base,
    "vmCores": 2,
    "scoreMinutes": "1.5-4",
    "scoreAll": True,
    "vmNote": "the VMs are not equally fast: hzb2 measures every codec 8 to 13% faster than hzb and hzb3 (the 2-core gate run), and timings jitter by a few %, so a single bench/score lands on whichever VM is free. When a speed is close to a gate or decides between two variants, score it pinned to a slower VM (HZ_HOST=hzb3 bench/score ...) or compare variants on the same VM",
    "tracksText": tracks_text,
    "best": {
        "max": {"commit": base, "total_out": 46108996, "c_mbps": M[0], "d_mbps": M[1], "ok": True},
        "ultra": {"commit": base, "total_out": 46108996, "c_mbps": M[0], "d_mbps": M[1], "ok": True},
        "fast": {"commit": base, "total_out": 48760783, "c_mbps": F[0], "d_mbps": F[1], "ok": True},
    },
    "jobs": jobs,
    "perfile": perfile,
    "tracks": ["ultra", "fast"],
    "journalOf": {"ultra": "max"},
    "port": {"from": "ultra", "to": "max", "note": f"max keeps its own goal and gates (beat xz -9e: decode >= {G['max'][1]} MB/s, compress >= {G['max'][0]} MB/s, averages over the VMs), so a port that pushes max below either gate is not kept, however much smaller it is; BWT decoding is probably too slow for max, so try it last. Apply the acceptance rule exactly as written."},
    "integratorRuns": 10,
    "integratorTier": {"ultra": "hard", "fast": "standard", "max": "standard"},
    "acceptRule": {
        "fast": f"A verified result V improves on X when V.ok is true, V.total_out < 48882035, and one of these holds:\n- V.d_mbps >= 1.03 * X.d_mbps and V.c_mbps >= 0.97 * X.c_mbps;\n- V.c_mbps >= 1.05 * X.c_mbps and V.d_mbps >= 0.98 * X.d_mbps;\n- V.total_out < X.total_out and V.c_mbps >= 0.98 * X.c_mbps and V.d_mbps >= 0.98 * X.d_mbps.\nIf X.ok is false, any ok V under the size line improves on it. paca -9's targets: c_mbps >= {G['p9'][0]}, d_mbps >= {G['p9'][1]} (and paca -8's decode {G['p8'][1]} as a stretch). In notes, say for the final candidate which of paca -9's three numbers it beats.",
    },
    "integratorNotes": {
        "ultra": f"The jobs spend one decode budget (gate {G['ultra'][1]} MB/s average) and several target text. Suggested order: start from the best verified improver; then add U3 (structured data: different files) and U2 (word transform: cheap to decode); then U4 (literal model: costs decode speed on every file); then U1 (BWT) last. U2 and U1 both target text: paca -10 itself runs a word transform before BWT, so if both verify, try the word transform feeding the BWT path as well as the LZ path. Re-check the decode gate after every addition. Report the per-file bytes of the final candidate against paca -10's.",
        "fast": "Several jobs spend the same 0.25% size margin. Suggested order: F3 (size) first if it verifies, then F1 (match finder), then F2 (stage cuts), then F4 (decoder). Re-check the size line after every addition. Among combinations that pass the rule, prefer the one that beats more of paca -9's three numbers; if equal, the one with the higher min(c_mbps / paca -9 target c, d_mbps / paca -9 target d).",
    },
    "gates": {k: {"c_mbps": v[0], "d_mbps": v[1]} for k, v in G.items()},
    "measured_2core": {"hz-max": M, "hz-fast": F, "pv4-10": P10, "pv4-9": P9, "pv4-8": P8, "xz-9e": XZ, "brotli-11": BR},
}
json.dump(args, open(out, 'w', newline='\n'), indent=1)
print(json.dumps({k: v for k, v in args['gates'].items()}), M, F)
