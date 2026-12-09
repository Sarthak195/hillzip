"""Final tables of the round 5 stats runs (and of final8, which re-ran them after round 7 with turbo and zstd -3): python bench/r5/final-table.py <out_prefix> <stats-*.jsonl>...

Re-labels the rows, then runs stats-summary.py on them (same averages, minima and maxima) and writes:
  <out_prefix>-detail.md   stats-summary.py's full tables (per set: all codecs, per VM, per file)
  <out_prefix>.json        its JSON
  <out_prefix>.md          the final tables: one table per data set (bytes, bits per byte, compress and decompress MB/s
                           as avg (min to max)), then bytes and speeds side by side, then each track against its target.
Re-labelling: empty files are dropped (paca's corpus builder writes an empty web.html on Linux; the rebuilt one comes
from a second run with the same set name), and enwik8, one of paca's four arenas, is split out of the held-out folder."""
import json, os, subprocess, sys, tempfile

out, paths = sys.argv[1], sys.argv[2:]
rows = []
for p in paths:
    for line in open(p):
        if line.strip():
            r = json.loads(line)
            if r['in'] == 0:
                continue
            if r['set'] == 'heldout' and r['file'] == 'enwik8':
                r['set'] = 'enwik8'
            rows.append(r)

SETS = [  # set, label
    ('silesia', 'Silesia (paca arena; the climb ran on it)'),
    ('enwik8', 'enwik8 (paca arena)'),
    ('pacatrain', "paca's Train arena, rebuilt"),
    ('pacaholdout', "paca's Holdout arena, rebuilt"),
    ('heldout', 'Held-out folder without enwik8'),
    ('blind', 'Blind set (3 slices of 50 MB)'),
    ('newslices', 'New slices (2 of 50 MB)'),
    ('mingw100', 'MinGW slice at 100 MB'),
] + [(f'test6__{d}', f'Test set: {d}') for d in  # the frozen test set (round 10's final run, tag test10): one set per domain
     ('exe', 'genomic', 'images', 'incompressible', 'records', 'small', 'source', 'structured', 'tabular', 'tensors',
      'tensors-q', 'text', 'unseen')]
NAMES = {'hz-ultra': 'hz ultra', 'hz-max': 'hz max', 'hz-fast': 'hz fast', 'hz-turbo': 'hz turbo', 'pv4-10': 'paca -10',
         'pv4-9': 'paca -9', 'pv4-8': 'paca -8', 'xz-9e': 'xz -9e', 'brotli-11': 'brotli -11', 'zstd-19': 'zstd -19',
         'zstd-3': 'zstd -3', 'hz-turbo@1': 'hz turbo -1', 'zstd-1': 'zstd -1'}
ORDER = list(NAMES)
PAIRS = [('hz-ultra', 'pv4-10'), ('hz-fast', 'pv4-9'), ('hz-fast', 'pv4-8'), ('hz-max', 'xz-9e'), ('hz-fast', 'brotli-11'),
         ('hz-turbo', 'zstd-3'), ('hz-turbo@1', 'zstd-1')]

with tempfile.NamedTemporaryFile('w', suffix='.jsonl', delete=False) as t:
    t.write(''.join(json.dumps(r) + '\n' for r in rows))
here = os.path.dirname(os.path.abspath(__file__))
detail = subprocess.run([sys.executable, os.path.join(here, 'stats-summary.py'), '--json', out + '.json', t.name],
                        capture_output=True, text=True, check=True).stdout
os.unlink(t.name)
open(out + '-detail.md', 'w', newline='\n').write(detail)
S = json.load(open(out + '.json'))
insz = {}
for r in rows:
    insz.setdefault(r['set'], {})[r['file']] = r['in']

L = []
sets = [(s, lab) for s, lab in SETS if s in S]
vms = sorted({r['vm'] for r in rows})
L.append(f"Every file ran alone, timed in CPU time, {max(r['pass'] for r in rows)} passes on each of {len(vms)} VMs "
         f"({', '.join(vms)}): compress = all files of a set in one pass on one VM, decompress = one of 3 runs per pass. "
         "Speeds are MB/s (1e6 bytes) of input per CPU second: average, then (minimum to maximum) over those samples. "
         "Bits per byte = 8 x compressed / input bytes, as paca's README reports it. A codec that failed or timed out on "
         "a file is left out of that set's totals and noted.\n")


def cov(a):
    return not (a['stopped'] or a['broken'] or a['missing'])


def why(a):  # why a codec has no full total on a set
    return 'wrong output' if a['broken'] else 'stalled' if a['stopped'] else 'rows missing'


for s, lab in sets:
    tin = sum(insz[s].values())
    whos = [w for w in ORDER if w in S[s]]
    full = [w for w in whos if cov(S[s][w])]
    best = min((S[s][w]['bytes'] for w in full), default=None)
    L.append(f"\n### {lab}: {len(insz[s])} file{"s" if len(insz[s]) != 1 else ""}, {tin:,} bytes\n")
    L.append('| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |')
    L.append('|---|---:|---:|---:|---:|---|')
    for w in whos:
        a = S[s][w]
        note = '; '.join(f"{lbl} on {', '.join(a[k])}" for k, lbl in (('stopped', 'stalled'), ('broken', 'wrong output'),
                                                                     ('missing', 'rows missing')) if a[k])
        if not a['fileset']:
            L.append(f"| {NAMES[w]} | n/a | n/a | n/a | n/a | {note} |")
            continue
        b = f"{a['bytes']:,}"
        if cov(a) and a['bytes'] == best:
            b = f"**{b}**"
        if not cov(a):
            b += f" ({a['files']} of {len(insz[s])} files)"
            note += '; the other files only'
        bpb = 8 * a['bytes'] / sum(insz[s][f] for f in a['fileset'])
        c, d = a['c'], a['d']
        L.append(f"| {NAMES[w]} | {b} | {bpb:.3f} | {c[0]:.2f} ({c[1]:.2f} to {c[2]:.2f}) | "
                 f"{d[0]:.1f} ({d[1]:.1f} to {d[2]:.1f}) | {note} |")

for title, key, fmt in (('Bytes', 'bytes', '{:,}'), ('Compress MB/s, average', 'c', '{:.2f}'),
                        ('Decompress MB/s, average', 'd', '{:.1f}')):
    whos = [w for w in ORDER if any(w in S[s] for s, _ in sets)]
    L.append(f"\n### {title}, all data sets\n")
    L.append('| Data set | ' + ' | '.join(NAMES[w] for w in whos) + ' |')
    L.append('|---|' + '---:|' * len(whos))
    for s, lab in sets:
        full = [w for w in whos if w in S[s] and cov(S[s][w])]
        vals = {w: S[s][w][key] if key == 'bytes' else S[s][w][key][0] for w in full}
        top = (min if key == 'bytes' else max)(vals.values()) if vals else None
        cells = []
        for w in whos:
            if w not in S[s]:
                cells.append('')
            elif w not in full:
                cells.append(why(S[s][w]))
            else:
                v = fmt.format(vals[w])
                cells.append(f"**{v}**" if vals[w] == top else v)
        L.append(f"| {lab} | " + ' | '.join(cells) + ' |')

L.append('\n### Scorecard\n')
L.append('Silesia: size difference (negative = the hz track is smaller) and speed ratios (hz / target; above 1 = hz is '
         'faster). Other data sets: on how many of the data sets where both finished every file the hz track wins that count.\n')
L.append('| Track vs target | Silesia: size | Silesia: compress | Silesia: decompress | Other sets: smaller | '
         'Other sets: faster compress | Other sets: faster decompress |')
L.append('|---|---:|---:|---:|---:|---:|---:|')
for a, b in PAIRS:
    if 'silesia' not in S or a not in S['silesia'] or b not in S['silesia']:
        continue
    A, B = S['silesia'][a], S['silesia'][b]
    oth = [s for s, _ in sets if s != 'silesia' and a in S[s] and b in S[s] and cov(S[s][a]) and cov(S[s][b])]
    win = lambda f: sum(f(S[s][a], S[s][b]) for s in oth)
    L.append(f"| {NAMES[a]} vs {NAMES[b]} | {100 * (A['bytes'] / B['bytes'] - 1):+.2f}% | {A['c'][0] / B['c'][0]:.2f}x | "
             f"{A['d'][0] / B['d'][0]:.2f}x | {win(lambda x, y: x['bytes'] < y['bytes'])} of {len(oth)} | "
             f"{win(lambda x, y: x['c'][0] > y['c'][0])} of {len(oth)} | {win(lambda x, y: x['d'][0] > y['d'][0])} of {len(oth)} |")

L.append('\n### Each track against its target\n')
L.append('Size: negative = the hz track is smaller. Speed: hz speed / target speed (above 1 = hz is faster).\n')
L.append('| Data set | ' + ' | '.join(f"{NAMES[a]} vs {NAMES[b]}" for a, b in PAIRS) + ' |')
L.append('|---|' + '---|' * len(PAIRS))
for s, lab in sets:
    cells = []
    for a, b in PAIRS:
        A, B = S[s].get(a), S[s].get(b)
        if not A or not B or not cov(A) or not cov(B):
            cells.append('n/a' if not A or not B else '; '.join(f"{NAMES[x]}: {why(X)}" for x, X in ((a, A), (b, B)) if not cov(X)))
            continue
        cells.append(f"{100 * (A['bytes'] / B['bytes'] - 1):+.2f}%, c {A['c'][0] / B['c'][0]:.2f}x, d {A['d'][0] / B['d'][0]:.2f}x")
    L.append(f"| {lab} | " + ' | '.join(cells) + ' |')
open(out + '.md', 'w', newline='\n').write('\n'.join(L) + '\n')
print('\n'.join(L))
