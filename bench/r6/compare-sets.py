#!/usr/bin/env python3
"""Round 6 post-round check: a track's new sizes against its old sizes and paca -10, per set and per file.

usage: compare-sets.py --track ultra --new ROWS.jsonl... [--old ROWS.jsonl...] [--base bench/r6/base6-<track>.json]
  --new   stats rows (bench/r5/stats-inner.sh format) of the new code: who hz-<track>
  --old   stats rows of the old code and of paca -10 (who hz-<track>, pv4-10), e.g. results/r5/stats-final5-*.jsonl
  --base  a round 6 baseline: its files "t6/<domain>/<file>" give old (inc) and paca -10 (ref) sizes for the rows of the
          sets t6__<domain>
Prints per set: files, old, new, change, paca -10, new/paca (total and geomean); then every file more than 0.5% bigger.
Exit 1 if a new row failed its round trip or has no old size.
"""
import argparse, collections, json, math, sys


def rows(paths):
    for p in paths:
        for line in open(p):
            line = line.strip()
            if line:
                yield json.loads(line)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--track', required=True)
    ap.add_argument('--new', nargs='+', required=True)
    ap.add_argument('--old', nargs='*', default=[])
    ap.add_argument('--base')
    a = ap.parse_args()
    who = 'hz-' + a.track
    old, ref, new, bad = {}, {}, {}, []
    for r in rows(a.old):
        k = (r['set'], r['file'])
        if r.get('ok') and r['who'] == who:
            old[k] = r['out']
        elif r.get('ok') and r['who'] == 'pv4-10':
            ref[k] = r['out']
    if a.base:
        for key, v in json.load(open(a.base))['files'].items():
            s, d, f = key.split('/', 2)
            if s == 't6':
                old[('t6__' + d, f)] = v['inc']; ref[('t6__' + d, f)] = v['ref']
    for r in rows(a.new):
        if r['who'] != who:
            continue
        k = (r['set'], r['file'])
        if not r.get('ok'):
            bad.append(f'{k}: not ok'); continue
        if k in new and new[k] != r['out']:
            bad.append(f'{k}: sizes differ between rows ({new[k]} vs {r["out"]})')
        new[k] = r['out']
    sets = collections.defaultdict(list)
    for k in sorted(new):
        if k not in old:
            bad.append(f'{k}: no old size'); continue
        sets[k[0]].append(k)
    print(f'{a.track}: set, files, old bytes, new bytes, change, paca -10 bytes, new/paca total, new/paca geomean')
    worse = []
    allr = []
    for s in sorted(sets):
        ks = sets[s]
        o = sum(old[k] for k in ks); n = sum(new[k] for k in ks)
        rk = [k for k in ks if k in ref]
        p = sum(ref[k] for k in rk)
        g = math.exp(sum(math.log(new[k] / ref[k]) for k in rk) / len(rk)) if rk else float('nan')
        allr += [new[k] / ref[k] for k in rk]
        pt = f'{p:>13,}  {n / p if len(rk) == len(ks) else float("nan"):.4f}  {g:.4f}' if rk else f'{"-":>13}'
        print(f'{s:<14} {len(ks):>3} {o:>13,} {n:>13,} {100 * (n - o) / o:+7.2f}%  {pt}')
        worse += [(k, old[k], new[k]) for k in ks if new[k] > 1.005 * old[k]]
    if allr:
        print(f'all files with a paca -10 size: {len(allr)}, geomean new/paca {math.exp(sum(map(math.log, allr)) / len(allr)):.4f}')
    print('files more than 0.5% bigger than before:' + ('' if worse else ' none'))
    for k, o, n in worse:
        print(f'  {k[0]}/{k[1]}: {o:,} -> {n:,} ({100 * (n - o) / o:+.2f}%)')
    for b in bad:
        print('PROBLEM', b)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
