"""Summarize stats runs from several VMs: python bench/r5/stats-summary.py [--json out.json] <stats-*.jsonl>...

Every row is one codec on one file in one pass on one VM: one compress time and RD decompress times. For each data set
and codec, a compress sample is the whole set's input bytes over the summed compress CPU time of one pass on one VM,
and a decompress sample the same for one decompress run, so a codec gets VMs x passes compress samples and
VMs x passes x RD decompress samples. The tables give the average, minimum and maximum of those samples (MB/s of CPU
time, 1 MB = 1e6 bytes). A file on which a codec stopped (failed or timed out), did not round-trip, or has no row for
some VM and pass is left out of that codec's totals on that set and named in the round-trip column; "vs xz -9e" is
given only when both rows cover the same files. Sizes must be identical on every VM and pass; any difference is
reported."""
import collections, json, sys

args = sys.argv[1:]
jout = None
if args[:1] == ['--json']:
    jout, args = args[1], args[2:]
rows = [json.loads(l) for p in args for l in open(p) if l.strip()]
sets = list(dict.fromkeys(r['set'] for r in rows))
vms = sorted({r['vm'] for r in rows})
summary = {}


def stat(xs):
    return (sum(xs) / len(xs), min(xs), max(xs)) if xs else (0, 0, 0)


def fmt(a, digits):
    m, lo, hi = a
    f = f"{{:.{digits}f}}"
    return f"{f.format(m)} ({f.format(lo)} to {f.format(hi)})"


for s in sets:
    R = [r for r in rows if r['set'] == s]
    order = list(dict.fromkeys(r['who'] for r in R))
    files = sorted({r['file'] for r in R}, key=lambda f: -max(r['in'] for r in R if r['file'] == f))
    insize = {r['file']: r['in'] for r in R}
    print(f"\n### {s}: {len(files)} files, {sum(insize.values()):,} input bytes; VMs: {', '.join(vms)}\n")
    print('| Codec | Bytes | vs xz -9e | Compress MB/s, avg (min to max) | Decompress MB/s, avg (min to max) | Samples c / d | Round trip |')
    print('|---|---:|---:|---:|---:|---:|---|')
    res = {}
    for who in order:
        W = [r for r in R if r['who'] == who]
        stopped = sorted({r['file'] for r in W if r['stopped']})
        broken = sorted({r['file'] for r in W if not r['stopped'] and not r['ok']})
        runs = {(r['vm'], r['pass']) for r in W}   # every (VM, pass) this codec ran; each file needs a row in each
        missing = sorted(f for f in files if f not in stopped and len({(r['vm'], r['pass']) for r in W if r['file'] == f}) < len(runs))
        good = [f for f in files if f not in stopped and f not in broken and f not in missing]
        sizes = collections.defaultdict(set)
        for r in W:
            if not r['stopped']:
                sizes[r['file']].add(r['out'])
        varying = sorted(f for f, v in sizes.items() if len(v) > 1)
        out = sum(min(sizes[f]) for f in good if sizes[f])
        tin = sum(insize[f] for f in good)
        cs, ds = [], []
        per_vm = {}
        for vm in vms:
            vc, vd = [], []
            for p in sorted({r['pass'] for r in W if r['vm'] == vm}):
                P = {r['file']: r for r in W if r['vm'] == vm and r['pass'] == p and not r['stopped']}
                if not all(f in P for f in good) or not good:
                    continue
                vc.append(tin / 1e6 / max(sum(P[f]['c'] for f in good), 1e-9))
                for i in range(min(len(P[f]['d']) for f in good)):
                    vd.append(tin / 1e6 / max(sum(P[f]['d'][i] for f in good), 1e-9))
            per_vm[vm] = (stat(vc), stat(vd), len(vc), len(vd))
            cs += vc; ds += vd
        res[who] = dict(bytes=out, files=len(good), fileset=good, c=stat(cs), d=stat(ds), nc=len(cs), nd=len(ds),
                        stopped=stopped, broken=broken, missing=missing, varying=varying, per_vm=per_vm)
    xz = res.get('xz-9e')
    for who in order:
        a = res[who]
        vs = f"{100 * (a['bytes'] / xz['bytes'] - 1):+.2f}%" if xz and xz['fileset'] == a['fileset'] and xz['bytes'] else ''
        notes = [f"{k} on {', '.join(a[k])}" for k in ('stopped', 'broken', 'missing') if a[k]]
        rt = 'all files' if not notes else '; '.join(notes).replace('broken on', 'BROKEN on').replace('missing on', 'rows missing on')
        if notes:
            rt += ' (left out of this row)'
        if a['varying']:
            rt += f"; SIZE DIFFERS between runs on {', '.join(a['varying'])}"
        print(f"| {who} | {a['bytes']:,} | {vs} | {fmt(a['c'], 2)} | {fmt(a['d'], 1)} | {a['nc']} / {a['nd']} | {rt} |")
    print('\nAverage per VM, compress / decompress MB/s:\n')
    print('| Codec | ' + ' | '.join(vms) + ' |\n|---|' + '---:|' * len(vms))
    for who in order:
        pv = res[who]['per_vm']
        print(f"| {who} | " + ' | '.join(f"{pv[v][0][0]:.2f} / {pv[v][1][0]:.1f}" if pv[v][2] else 'n/a' for v in vms) + ' |')
    print('\n| File | Bytes in | ' + ' | '.join(order) + ' |\n|---|---:|' + '---:|' * len(order))
    for f in files:
        cells = []
        for who in order:
            rr = [r for r in R if r['who'] == who and r['file'] == f]
            if not rr:
                cells.append('n/a')
            elif any(r['stopped'] for r in rr):
                cells.append('stopped')
            else:
                cells.append(f"{rr[0]['out']:,}" + ('' if all(r['ok'] for r in rr) else ' (BROKEN)'))
        print(f"| {f} | {insize[f]:,} | " + ' | '.join(cells) + ' |')
    summary[s] = {w: {k: v for k, v in a.items() if k != 'per_vm'} | {'per_vm': {vm: {'c': x[0], 'd': x[1], 'nc': x[2], 'nd': x[3]} for vm, x in a['per_vm'].items()}}
                  for w, a in res.items()}
if jout:
    json.dump(summary, open(jout, 'w', newline='\n'), indent=1)
