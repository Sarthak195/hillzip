#!/usr/bin/env python3
"""Move a round 6 baseline's incumbent (inc) to today's code, so the scorer's regress and slow compare a new wave
against main as it is now. The reference (ref, ref_c, ref_d) is left alone.

usage: ratchet.py BASE6.json --commit SHA (--scoreall SCOREALL.json | --stats-who WHO ROWS.jsonl...)
  --scoreall: a bench/score-all JSON of main with the c6 set: files[] rows {set: 'c6', domain, file, out} give each
              c6 file's inc bytes, per_domain['c6/<domain>'] {c_mbps, d_mbps} the domains' inc_c and inc_d.
  --stats-who: bench/r5/stats-inner.sh rows over flat c6__<domain> sets (who = WHO, e.g. hz-turbo): inc bytes per
              file, inc_c = sum(in)/sum(c) and inc_d = sum(in)/sum(mean of d runs) per domain, MB/s (1e6 bytes).
Only c6 entries change; t6 entries keep their old inc (the scorer reads c6 only), which 'made' records.
Exit 1, writing nothing, if a c6 file of the baseline gets no new size or a size row is not ok."""
import argparse, collections, datetime, json, sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('base')
    ap.add_argument('--commit', required=True)
    ap.add_argument('--scoreall')
    ap.add_argument('--stats-who')
    ap.add_argument('rows', nargs='*')
    a = ap.parse_args()
    if bool(a.scoreall) == bool(a.stats_who):
        ap.error('give exactly one of --scoreall and --stats-who')
    doc = json.load(open(a.base))
    size, speed, bad = {}, {}, []
    if a.scoreall:
        sa = json.load(open(a.scoreall))
        for f in sa['files']:
            if f.get('set') == 'c6':
                if not f.get('ok'):
                    bad.append(f"c6/{f['domain']}/{f['file']}: not ok")
                size[f"c6/{f['domain']}/{f['file']}"] = f['out']
        for k, v in sa['per_domain'].items():
            speed[k if k.startswith('c6/') else 'c6/' + k] = (round(v['c_mbps'], 3), round(v['d_mbps'], 3))
        src = f'score-all {a.scoreall.replace(chr(92), "/").split("/")[-1]}'
    else:
        g = collections.defaultdict(lambda: [0, 0.0, 0.0])
        for p in a.rows:
            for line in open(p):
                r = json.loads(line)
                if r['who'] != a.stats_who or not r['set'].startswith('c6__'):
                    continue
                key = 'c6/' + r['set'][4:] + '/' + r['file']
                if not r.get('ok'):
                    bad.append(f'{key}: not ok'); continue
                if size.setdefault(key, r['out']) != r['out']:
                    bad.append(f'{key}: size differs between rows')
                t = g['c6/' + r['set'][4:]]
                t[0] += r['in']; t[1] += r['c']; t[2] += sum(r['d']) / len(r['d'])
        speed = {d: (round(b / 1e6 / c, 3), round(b / 1e6 / dd, 3)) for d, (b, c, dd) in g.items()}
        src = f'stats rows of {a.stats_who} ({len(a.rows)} files)'
    c6 = [k for k in doc['files'] if k.startswith('c6/')]
    bad += [f'{k}: no new size' for k in c6 if k not in size]
    bad += [f'{d}: no new speed' for d in doc.get('domains', {}) if d.startswith('c6/') and d not in speed]
    if bad:
        print('\n'.join(bad), file=sys.stderr); return 1
    moved = sum(doc['files'][k].get('inc') != size[k] for k in c6)
    for k in c6:
        doc['files'][k]['inc'] = size[k]
    for d, e in doc.get('domains', {}).items():
        if d.startswith('c6/'):
            e['inc_c'], e['inc_d'] = speed[d]
    doc['inc_commit'] = a.commit
    doc['made'] = (doc.get('made', '') + f'; {datetime.date.today().isoformat()} c6 inc ratcheted to {a.commit} from {src}'
                   ' (t6 inc unchanged)')
    json.dump(doc, open(a.base, 'w', newline='\n'), indent=1)
    print(f'{a.base}: {len(c6)} c6 files ({moved} changed size), {sum(d.startswith("c6/") for d in doc.get("domains", {}))} domains')
    return 0


if __name__ == '__main__':
    sys.exit(main())
