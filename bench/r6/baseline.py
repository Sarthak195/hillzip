#!/usr/bin/env python3
"""Round 6 reference sizes. python3 standard library only. Three parts, used by baseline.sh and baseline-vm.sh:

  baseline.py split --hosts h1 h2 .. --out DIR       (laptop) stdin: set<TAB>dir<TAB>rel<TAB>size lines; writes
                                                      DIR/assign-<host>.tsv, balanced by bytes (largest first onto the
                                                      emptiest VM)
  baseline.py work --assign F --data DIR --trees DIR --tracks t1,t2 --paca BIN --rev SHA --vm NAME   (VM, as hzext, inside
                                                      the exclusive scoring lock) prints one JSON row per file:
        {vm, set, file, in, ref, ref_who, ref_c, ref_err, inc: {track: bytes|null}, inc_err: {track: msg}, rev}
      ref: the size of paca v4 -10 (`paca -10 c` then `paca d`, stdin to stdout), counted only if it round-trips
      (cmp) and finishes within 1800 s (wall clock, enforced by cputime); otherwise xz -9e -T1 (checked the same way)
      and ref_who says which one ('pv4-10' or 'xz-9e'). inc: the track built from <trees>/<track> (git archive of
      the chosen ref), each file compressed once with `hz c`, then `hz d` and cmp; null if it fails.
  baseline.py merge --rows F... --out-dir bench/r6 --extra-out PATH   (laptop) merges the rows of all VMs, checks the file
      set against --expected (optional), writes <out-dir>/base6-<track>.json for the non-secret sets (c6 and t6)
      as {"made": date, "inc_commit": sha, "files": {"<set>/<domain>/<file>": {"ref","ref_who","inc"}}} and every other
      set (test6, /srv sets) to PATH (a template with {track}, or PATH.<track>.json), never into bench/. Exit 1 if
      any file lacks a verified ref or inc (the entry is left out and listed). A "domains" key already in the file
      (written by speeds) is kept.
  baseline.py speeds ROWS.jsonl... --track T [--inc-scoreall F] [--set c6] [--out-dir D]   (laptop) per-domain speed
      reference: stats rows (bench/r5/stats-run.sh format: vm, pass, set, who, file, in, out, c, d [list], ok) of a run over
      a FLAT data dir whose set folders are named <set>__<domain> (stats-inner.sh does not recurse into domain folders).
      For who 'pv4-10' (paca -10): ref_c = sum(in)/sum(c), ref_d = sum(in)/sum(mean(d)) in MB/s (1e6 bytes) over all VMs
      and passes (only rows with ok true and positive times). inc_c/inc_d: from --inc-scoreall (score-all JSON, per_domain
      [<set>/]domain with c_mbps and d_mbps) else from the rows of who 'hz-<track>'. Merged into
      <out-dir>/base6-<track>.json as "domains": {"<set>/<domain>": {ref_c, ref_d, inc_c, inc_d, ...}}; "files" untouched."""
import argparse, glob, json, os, statistics, subprocess, sys, tempfile, time

CT = '/opt/hzbench/cputime'
TMO = 1800
PUBLIC = {'c6', 't6'}


def split(a):
    rows = [l.rstrip('\n').split('\t') for l in sys.stdin if l.strip()]
    rows.sort(key=lambda r: (-int(r[3]), r[0], r[2]))
    load = {h: 0 for h in a.hosts}
    out = {h: [] for h in a.hosts}
    for r in rows:
        h = min(a.hosts, key=lambda x: (load[x], x))
        load[h] += int(r[3]); out[h].append(r)
    os.makedirs(a.out, exist_ok=True)
    for h in a.hosts:
        with open(os.path.join(a.out, f'assign-{h}.tsv'), 'w') as f:
            for r in out[h]:
                f.write('\t'.join(r) + '\n')
    for h in a.hosts:
        print(f'{h}: {len(out[h])} files, {load[h] / 1e6:.1f} MB', file=sys.stderr)


def run_ct(inp, outp, cmd):
    """cputime: returns (cpu_seconds or None, exit status)."""
    r = subprocess.run([CT, inp, outp, '1', '0', str(TMO)] + cmd, capture_output=True, text=True)
    try:
        t, _, st = r.stdout.split()
        return float(t), int(st)
    except Exception:
        return None, -1


def roundtrip(comp, decomp, f, work):
    """-> (size, cpu_s, err). size only if it round-trips."""
    z, o = os.path.join(work, 'z'), os.path.join(work, 'o')
    for p in (z, o):
        if os.path.exists(p):
            os.unlink(p)
    t, st = run_ct(f, z, comp)
    if st != 0:
        return None, t, ('timeout (> %d s)' % TMO) if st == 142 else f'compress exit {st}'
    size = os.path.getsize(z)
    t2, st2 = run_ct(z, o, decomp)
    if st2 != 0:
        return None, t, f'decompress exit {st2}'
    r = subprocess.run(['cmp', '-s', f, o])
    if r.returncode != 0:
        return None, t, 'round trip differs'
    return size, t, None


def work(a):
    tracks = [t for t in a.tracks.split(',') if t]
    hz = {}
    for t in tracks:
        d = os.path.join(a.trees, t)
        subprocess.run(['make', '-s', 'clean'], cwd=d, capture_output=True)
        r = subprocess.run(['make', '-s'], cwd=d, capture_output=True, text=True)
        b = os.path.join(d, 'build', 'hz')
        if r.returncode or not os.path.exists(b):
            print(f'build of {t} failed: {r.stderr[-500:]}', file=sys.stderr); sys.exit(1)
        hz[t] = b
    work_dir = tempfile.mkdtemp(prefix='r6b.', dir=a.tmp)
    try:
        for line in open(a.assign):
            s, d, rel, sz = line.rstrip('\n').split('\t')
            f = os.path.join(a.data, s, rel)
            row = {'vm': a.vm, 'set': s, 'file': rel, 'in': os.path.getsize(f), 'ref': None, 'ref_who': None, 'ref_c': None,
                   'ref_err': None, 'inc': {}, 'inc_err': {}, 'rev': a.rev}
            size, t, err = roundtrip([a.paca, '-10', 'c'], [a.paca, 'd'], f, work_dir)
            if size is not None:
                row.update(ref=size, ref_who='pv4-10', ref_c=t)
            else:
                row['ref_err'] = 'paca: ' + str(err)
                size, t, err2 = roundtrip(['/opt/base/bin/xz', '-9e', '-T1', '-c'], ['/opt/base/bin/xz', '-d', '-T1', '-c'], f, work_dir)
                if size is not None:
                    row.update(ref=size, ref_who='xz-9e', ref_c=t)
                else:
                    row['ref_err'] += '; xz: ' + str(err2)
            for tr in tracks:
                size, t, err = roundtrip([hz[tr], 'c'], [hz[tr], 'd'], f, work_dir)
                row['inc'][tr] = size
                if size is None:
                    row['inc_err'][tr] = err
            print(json.dumps(row), flush=True)
    finally:
        subprocess.run(['rm', '-rf', work_dir])


def write_json(path, doc):
    with open(path, 'w', newline='\n') as f:       # LF on Windows too
        json.dump(doc, f, indent=1)
        f.write('\n')


def merge(a):
    rows = {}
    for p in a.rows:
        for line in open(p):
            if line.strip():
                r = json.loads(line)
                rows[(r['set'], r['file'])] = r
    problems = []
    if a.expected:
        for line in open(a.expected):
            s, _, rel, _ = line.rstrip('\n').split('\t')[:4]
            if (s, rel) not in rows:
                problems.append(f'{s}/{rel}: no row (VM did not finish it)')
    tracks = sorted({t for r in rows.values() for t in r['inc']})
    revs = {r['rev'] for r in rows.values()}
    if len(revs) > 1:
        problems.append(f'rows come from different git refs: {sorted(revs)}')
    rev = sorted(revs)[0] if revs else ''
    made = time.strftime('%Y-%m-%d')
    extra = a.extra_out
    for tr in tracks:
        pub, priv = {}, {}
        for (s, rel), r in sorted(rows.items()):
            key = f'{s}/{rel}'
            if r['ref'] is None:
                problems.append(f'{key}: no ref ({r["ref_err"]})'); continue
            if r['inc'].get(tr) is None:
                problems.append(f'{key}: {tr} {r["inc_err"].get(tr)}'); continue
            (pub if s in PUBLIC else priv)[key] = {'ref': r['ref'], 'ref_who': r['ref_who'], 'inc': r['inc'][tr]}
        if pub:
            p = os.path.join(a.out_dir, f'base6-{tr}.json')
            doc = {'made': made, 'inc_commit': rev, 'files': pub}
            if os.path.exists(p):
                try:
                    old = json.load(open(p))
                    if isinstance(old.get('domains'), dict):
                        doc['domains'] = old['domains']
                except ValueError:
                    pass
            write_json(p, doc)
            print(f'wrote {p}: {len(pub)} files')
        if priv:
            p = extra.replace('{track}', tr) if '{track}' in extra else f'{extra}.{tr}.json'
            os.makedirs(os.path.dirname(os.path.abspath(p)), exist_ok=True)
            write_json(p, {'made': made, 'inc_commit': rev, 'files': priv})
            print(f'wrote {p}: {len(priv)} files (not for bench/)')
    who = {}
    for r in rows.values():
        who[r['ref_who']] = who.get(r['ref_who'], 0) + 1
    print(f'rows {len(rows)}, ref from: {who}')
    for p in problems:
        print('PROBLEM', p, file=sys.stderr)
    sys.exit(1 if problems else 0)


def speeds(a):
    """Per-domain speed reference from stats rows; see the module doc."""
    paths = []
    for g in a.rows:
        hit = sorted(glob.glob(g)) or ([g] if os.path.exists(g) else [])
        if not hit:
            print(f'no file matches {g}', file=sys.stderr); sys.exit(2)
        paths += hit
    paths = list(dict.fromkeys(os.path.abspath(x) for x in paths))      # a file named by two globs counts once
    acc = {}        # (domain, who) -> [bytes in, c seconds, d seconds, rows, {vms}]
    skipped = {'other set': 0, 'not ok': 0, 'bad time': 0}
    want = {'pv4-10', 'hz-' + a.track}
    for p in paths:
        for line in open(p):
            if not line.strip():
                continue
            r = json.loads(line)
            if r.get('who') not in want:
                continue
            pre = a.set + '__'
            if not str(r.get('set', '')).startswith(pre):
                skipped['other set'] += 1; continue
            dom = r['set'][len(pre):]
            c, d = r.get('c'), r.get('d') or []
            if not r.get('ok') or r.get('stopped'):
                skipped['not ok'] += 1; continue
            if not isinstance(c, (int, float)) or c <= 0 or not d or any(not isinstance(x, (int, float)) or x <= 0 for x in d):
                skipped['bad time'] += 1; continue
            e = acc.setdefault((dom, r['who']), [0, 0.0, 0.0, 0, set()])
            e[0] += r['in']; e[1] += c; e[2] += statistics.mean(d); e[3] += 1; e[4].add(r.get('vm'))
    doms = {}
    for (dom, who), (n, ct, dt, rows, vms) in sorted(acc.items()):
        k = 'ref' if who == 'pv4-10' else 'inc'
        x = doms.setdefault(f'{a.set}/{dom}', {})
        x[k + '_c'] = round(n / 1e6 / ct, 3); x[k + '_d'] = round(n / 1e6 / dt, 3)
        if k == 'ref':
            x['ref_bytes'] = n; x['ref_rows'] = rows; x['ref_vms'] = len(vms)
    if a.inc_scoreall:
        sa = json.load(open(a.inc_scoreall))
        used = 0
        for key, v in (sa.get('per_domain') or {}).items():
            full = key if '/' in key else f'{a.set}/{key}'
            if not isinstance(v, dict) or not isinstance(v.get('c_mbps'), (int, float)) or not isinstance(v.get('d_mbps'), (int, float)):
                continue
            if full not in doms:
                print(f'note: score-all domain {full} has no paca -10 rows, skipped', file=sys.stderr); continue
            doms[full]['inc_c'] = round(v['c_mbps'], 3); doms[full]['inc_d'] = round(v['d_mbps'], 3); used += 1
        if not used:
            print('warning: --inc-scoreall has no per_domain entry with c_mbps and d_mbps (inc_c/inc_d come from the stats rows, if any)', file=sys.stderr)
    problems = [f'{k}: no paca -10 rows' for k, v in doms.items() if 'ref_c' not in v]
    if not any('ref_c' in v for v in doms.values()):
        problems.append('no usable pv4-10 rows (who pv4-10, ok, set %s__<domain>)' % a.set)
    for k in [k for k, v in doms.items() if 'ref_c' not in v]:
        del doms[k]
    print(f'{len(doms)} domains; skipped rows: {skipped}')
    print(f'{"domain":24} {"ref_c":>9} {"ref_d":>9} {"inc_c":>9} {"inc_d":>9}  rows VMs')
    for k, v in sorted(doms.items()):
        f = lambda x: '%9.3f' % v[x] if x in v else '%9s' % '-'
        print(f'{k:24} {f("ref_c")} {f("ref_d")} {f("inc_c")} {f("inc_d")}  {v["ref_rows"]:4d} {v["ref_vms"]}')
    if doms:
        p = os.path.join(a.out_dir, f'base6-{a.track}.json')
        doc = {}
        if os.path.exists(p):
            doc = json.load(open(p))
        else:
            print(f'note: {p} did not exist; created with empty "files" (run baseline.sh fetch for them)', file=sys.stderr)
            doc = {'made': time.strftime('%Y-%m-%d'), 'files': {}}
        old = doc.get('domains') if isinstance(doc.get('domains'), dict) else {}
        old.update(doms); doc['domains'] = old
        write_json(p, doc)
        print(f'wrote {p}: domains {len(doms)}')
    for q in problems:
        print('PROBLEM', q, file=sys.stderr)
    sys.exit(1 if problems else 0)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('split'); s.add_argument('--hosts', nargs='+', required=True); s.add_argument('--out', required=True)
    w = sub.add_parser('work')
    for k in ('assign', 'data', 'trees', 'tracks', 'paca', 'rev', 'vm'):
        w.add_argument('--' + k, required=True)
    w.add_argument('--tmp', default=None)
    m = sub.add_parser('merge'); m.add_argument('--rows', nargs='+', required=True); m.add_argument('--out-dir', required=True)
    m.add_argument('--extra-out', required=True); m.add_argument('--expected')
    v = sub.add_parser('speeds'); v.add_argument('rows', nargs='+'); v.add_argument('--track', required=True)
    v.add_argument('--inc-scoreall'); v.add_argument('--set', default='c6'); v.add_argument('--out-dir', default=os.path.dirname(os.path.abspath(__file__)))
    a = ap.parse_args()
    {'split': split, 'work': work, 'merge': merge, 'speeds': speeds}[a.cmd](a)


if __name__ == '__main__':
    main()
