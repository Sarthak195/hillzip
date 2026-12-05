"""bench/x/x-summary.py, except that a compression the watchdog stopped (no output, round trip failed) is shown as
"stopped" and left out of its codec's totals and speeds. Summarize the runs: python v4-summary.py <v4-*.jsonl>... One section per file of results (per tag):
totals per codec (bytes, against xz -9e and brotli -11 when both ran, CPU MB/s, round trip), then bytes per file."""
import collections, json, os, sys
for p in sys.argv[1:]:
    rows = [json.loads(l) for l in open(p) if l.strip()]
    stopped = {(r['who'], r['file']) for r in rows if r['out'] == 0 and not r['ok'] and r['in'] > 0}
    allrows = rows; rows = [r for r in rows if (r['who'], r['file']) not in stopped]
    if not rows:
        print(f"\n### {os.path.basename(p)}: no rows"); continue
    order = list(dict.fromkeys(r['who'] for r in allrows))
    agg = collections.defaultdict(lambda: [0, 0, 0.0, 0.0, 0, 0])
    for r in rows:
        a = agg[r['who']]; a[0] += r['in']; a[1] += r['out']; a[2] += max(r['c_cpu'], 0); a[3] += max(r['d_cpu'], 0); a[4] += r['ok']; a[5] += 1
    both = 'xz-9e' in agg and 'brotli-11' in agg
    files = sorted({r['file'] for r in allrows}, key=lambda f: -max(r['in'] for r in allrows if r['file'] == f))
    print(f"\n### {os.path.basename(p)}: {len(files)} files, {sum(x['in'] for x in allrows if x['who'] == order[0]):,} input bytes\n")
    print('| Codec | Bytes |' + (' vs xz -9e | vs brotli -11 |' if both else '') + ' Compress MB/s | Decompress MB/s | Round trip |')
    print('|---|---:|' + ('---:|---:|' if both else '') + '---:|---:|---|')
    for k in order:
        if k not in agg:
            print(f"| {k} | stopped on every file | | | | | |" if both else f"| {k} | stopped on every file | | | |"); continue
        i, o, c, d, ok, n = agg[k]
        vs = f" {100 * (o / agg['xz-9e'][1] - 1):+.2f}% | {100 * (o / agg['brotli-11'][1] - 1):+.2f}% |" if both else ''
        rt = f"all {n} files" if ok == n else f"FAILED on {n - ok} of {n}: " + ', '.join(r['file'] for r in rows if r['who'] == k and not r['ok'])
        print(f"| {k} | {o:,} |{vs} {i / 1e6 / c if c else 0:.2f} | {i / 1e6 / d if d else 0:.0f} | {rt} |")
    if len(files) > 1 or True:
        print('\n| File | Bytes in | ' + ' | '.join(order) + ' |\n|---|---:|' + '---:|' * len(order))
        for f in files:
            cells = []
            for k in order:
                r = next((x for x in allrows if x['file'] == f and x['who'] == k), None)
                cells.append('n/a' if r is None else 'stopped' if (k, f) in stopped else f"{r['out']:,}" + ('' if r['ok'] else ' (BROKEN)'))
            print(f"| {f} | {next(x['in'] for x in allrows if x['file'] == f):,} | " + ' | '.join(cells) + ' |')
