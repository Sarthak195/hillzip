#!/usr/bin/env python3
"""Round 6 data builder. Runs ON a bench VM as root (python3 standard library only).

usage: data-build.py --spec SPEC.json --role train|test [--out-root DIR] [--src-root DIR] [--only NAME...]

SPEC.json is {"entries": [...]}; each entry has role ('train'|'test'), domain, name, url, url_check, download_bytes,
extract (POSIX shell reading the download at "$SRC" and writing one member to stdout), offset (multiple of 65536 or
0), length (0 = whole stream), expected_bytes, licence, licence_url, family, notes. Only entries of --role are built.

For each distinct URL: download once into --src-root (default /srv/r6src, mode 700) with
curl --fail -L --retry 3 -C - (resumable; a finished download is skipped), then for each entry run its extract
command (bash -o pipefail, SRC set), skip `offset` bytes, keep `length` bytes (0 = all) and write them to a temp
file that is renamed to <out-root>/<domain>/<name>. Defaults: --out-root /data/t6 (train; dirs 755, files 644) and
/srv/test6 (test; every directory 700, files 600), root-owned. A manifest goes to <out-root>.manifest.jsonl (mode
600 for test, 644 for train): role, domain, name, url, download_sha256, bytes, sha256, ok, err (plus offset, length,
expected_bytes). Idempotent: an output that exists with the right size is skipped (its manifest row is kept, or
rebuilt from the file), so a crash means resume, not redo. expected_bytes must match (mismatch = error row; the
run goes on). Free disk is checked before each download and extraction: below 3 GB free the run stops (exit 3).
url_check is informational, except that a 64-hex value is compared with the download's sha256.
For role test the log shows domain and entry number only (no file names or URLs) and an error class
(download, extract, stream-short, size-mismatch, empty-output, internal); the manifest row's err is that class too, and
the full error text goes to --err-file (default /root/r6/build-<role>.errors, mode 600), never to the log.
Each download takes an flock on '<download path>.lock', so a train and a test build running at once never write one
.part file together (the second waits, then finds the finished download). At the start and the end of a run stray
'*.tmp' files under out-root are deleted (except a name the spec or manifest lists), and at the end every file under
out-root that the manifest does not know is reported (never deleted). Exit: 0 all ok, 1 some error rows, 3 disk,
2 bad usage or spec, 4 internal error (test role)."""
import argparse, hashlib, json, os, re, shutil, signal, subprocess, sys, tempfile, time, traceback
try:
    import fcntl
except ImportError:         # not Linux: the builder only runs on the VMs, this keeps the file importable
    fcntl = None

MIN_FREE = int(float(os.environ.get('R6_MIN_FREE_GB', '3')) * 1024 ** 3)     # the env var is for tests
CHUNK = 1 << 20
SAFE = re.compile(r'^[a-z0-9._-]+$')


class DiskLow(Exception):
    pass


ERR_CLASSES = (('download:', 'download'), ('extract exit', 'extract'), ('stream ends', 'stream-short'),
               ('stream gave', 'stream-short'), ('size mismatch', 'size-mismatch'), ('empty output', 'empty-output'),
               ('internal', 'internal'))


def err_class(msg):
    for pre, cls in ERR_CLASSES:
        if msg.startswith(pre):
            return cls
    return 'other'


def free_bytes(path):
    s = os.statvfs(path)
    return s.f_bavail * s.f_frsize


def need_free(path, extra, what):
    f = free_bytes(path)
    if f - extra < MIN_FREE:
        raise DiskLow(f'DISK LOW before {what}: {f / 2**30:.1f} GB free on {path}, need {extra / 2**30:.1f} GB '
                      f'plus a {MIN_FREE / 2**30:.0f} GB reserve; stopping')


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while True:
            b = f.read(CHUNK)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


def mk_private_dir(path, mode):
    os.makedirs(path, exist_ok=True)
    os.chmod(path, mode)


def set_owner(path):
    if os.geteuid() == 0:
        os.chown(path, 0, 0)


class Builder:
    def __init__(self, a, entries):
        self.a, self.entries = a, entries
        self.test = a.role == 'test'
        self.dl = {}            # url -> (path, sha256, err)
        self.manifest_path = a.out_root.rstrip('/') + '.manifest.jsonl'
        self.old = {}
        if os.path.exists(self.manifest_path):
            for line in open(self.manifest_path):
                line = line.strip()
                if line:
                    r = json.loads(line)
                    self.old[(r['domain'], r['name'])] = r

    def say(self, msg):
        print(time.strftime('%H:%M:%S'), msg, flush=True)

    def label(self, i, e):
        return f'{e["domain"]}/#{i + 1}' if self.test else f'{e["domain"]}/{e["name"]}'

    def errlog(self, label, text):
        """Full error text for the test role: a root-only file, never the log."""
        try:
            os.makedirs(os.path.dirname(self.a.err_file), mode=0o700, exist_ok=True)
            fd = os.open(self.a.err_file, os.O_WRONLY | os.O_APPEND | os.O_CREAT, 0o600)
            with os.fdopen(fd, 'a') as f:
                f.write(f'{time.strftime("%Y-%m-%d %H:%M:%S")} {label} {text.replace(chr(10), " | ")}\n')
        except OSError:
            self.say('could not write the error file')

    def known_dl_sha(self, url):
        pre = hashlib.sha256(url.encode()).hexdigest()[:16] + '-'
        for f in sorted(os.listdir(self.a.src_root)) if os.path.isdir(self.a.src_root) else []:
            if f.startswith(pre) and f.endswith('.sha256'):
                return open(os.path.join(self.a.src_root, f)).read().strip()
        return ''

    # ---- download ----
    def download(self, i, e):
        url = e['url']
        if url in self.dl:
            return self.dl[url]
        key = hashlib.sha256(url.encode()).hexdigest()[:16]
        base = re.sub(r'[^A-Za-z0-9._-]', '_', os.path.basename(url.split('?')[0]) or 'download')[:60]
        path = os.path.join(self.a.src_root, f'{key}-{base}')
        with open(path + '.lock', 'a') as lk:      # one writer of <path>.part at a time, across processes
            if fcntl:
                fcntl.flock(lk, fcntl.LOCK_EX)
            return self.download_locked(i, e, url, path)

    def download_locked(self, i, e, url, path):
        side = path + '.sha256'
        want = int(e.get('download_bytes') or 0)
        res = None
        try:
            if not os.path.exists(path):
                part = path + '.part'
                have = os.path.getsize(part) if os.path.exists(part) else 0
                need_free(self.a.src_root, max(0, (want or 2 * 1024 ** 3) - have), f'download of {self.label(i, e)}')
                self.say(f'download {self.label(i, e)} ({want / 1e3:.0f} kB expected, {have / 1e3:.0f} kB already here)')
                for attempt in (0, 1):
                    cmd = ['curl', '--fail', '-L', '--retry', '3', '--retry-delay', '5', '-sS', '--connect-timeout', '30',
                           '--speed-limit', '10000', '--speed-time', '120', '-C', '-', '-o', part, url]
                    r = subprocess.run(cmd, stderr=subprocess.PIPE, text=True)
                    sz = os.path.getsize(part) if os.path.exists(part) else 0
                    if r.returncode == 0 or (r.returncode == 33 and want and sz == want):
                        break               # 33 with a full-size part: the server refused to resume a finished file
                    if r.returncode == 33 and attempt == 0:
                        os.path.exists(part) and os.unlink(part)     # server cannot resume: start over
                        continue
                    raise RuntimeError(f'curl exit {r.returncode}: {r.stderr.strip()[-300:]}')
                os.replace(part, path)
                if os.path.exists(side):
                    os.unlink(side)
            dsha = open(side).read().strip() if os.path.exists(side) else ''
            if not dsha:
                dsha = sha256_file(path)
                open(side, 'w').write(dsha + '\n')
            sz = os.path.getsize(path)
            chk = (e.get('url_check') or '').strip().lower()
            if re.fullmatch(r'[0-9a-f]{64}', chk) and chk != dsha:
                raise RuntimeError(f'url_check sha256 mismatch: download is {dsha}')
            res = (path, dsha, None)
        except DiskLow:
            raise
        except Exception as ex:
            res = (path, '', str(ex))
        self.dl[url] = res
        return res

    # ---- extract ----
    def extract(self, e, src, out):
        off, length = int(e.get('offset') or 0), int(e.get('length') or 0)
        env = dict(os.environ, SRC=src)
        errf = tempfile.TemporaryFile()
        p = subprocess.Popen(['bash', '-o', 'pipefail', '-c', e['extract']], stdout=subprocess.PIPE, stderr=errf,
                             env=env, stdin=subprocess.DEVNULL, start_new_session=True)
        h, got, skip, early = hashlib.sha256(), 0, off, False
        with open(out, 'wb') as fo:
            while True:
                if length and got >= length:
                    early = True
                    break
                b = p.stdout.read(CHUNK)
                if not b:
                    break
                if skip:
                    d = min(skip, len(b)); b = b[d:]; skip -= d
                    if not b:
                        continue
                if length and got + len(b) > length:
                    b = b[:length - got]
                fo.write(b); h.update(b); got += len(b)
        p.stdout.close()
        if early:
            try:
                os.killpg(p.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
        rc = p.wait()
        errf.seek(0); tail = errf.read()[-300:].decode('utf-8', 'replace').strip()
        errf.close()
        if not early and rc != 0:
            raise RuntimeError(f'extract exit {rc}: {tail}')
        if skip:
            raise RuntimeError(f'stream ends before offset {off}')
        if length and got != length:
            raise RuntimeError(f'stream gave {got} bytes after offset {off}, wanted {length}')
        return got, h.hexdigest()

    # ---- one entry ----
    @staticmethod
    def new_row(e):
        return {'role': e['role'], 'domain': e['domain'], 'name': e['name'], 'url': e['url'], 'download_sha256': '',
                'bytes': 0, 'sha256': '', 'ok': False, 'err': None, 'offset': int(e.get('offset') or 0),
                'length': int(e.get('length') or 0), 'expected_bytes': int(e.get('expected_bytes') or 0)}

    def do_entry(self, i, e):
        row = self.new_row(e)
        exp = row['expected_bytes'] or row['length']
        d = os.path.join(self.a.out_root, e['domain']); out = os.path.join(d, e['name'])
        old = self.old.get((e['domain'], e['name']))
        if os.path.isfile(out) and os.path.getsize(out) > 0:
            sz = os.path.getsize(out)
            same = bool(old and old.get('ok') and old.get('bytes') == sz and old.get('sha256') and old.get('url') == e['url']
                        and old.get('offset', row['offset']) == row['offset'] and old.get('length', row['length']) == row['length'])
            if same and (not exp or sz == exp):
                row.update(download_sha256=old.get('download_sha256', ''), bytes=sz, sha256=old['sha256'], ok=True)
                row['_skipped'] = True
                return row
            if exp and sz == exp:       # right size but no matching manifest row: take the hash from the file itself
                row.update(download_sha256=self.known_dl_sha(e['url']), bytes=sz, sha256=sha256_file(out), ok=True)
                row['_skipped'] = True
                return row
        path, dsha, err = self.download(i, e)
        row['download_sha256'] = dsha
        if err:
            row['err'] = 'download: ' + err
            return row
        need_free(self.a.out_root, max(exp, 64 * 1024 ** 2), f'extracting {self.label(i, e)}')
        mk_private_dir(d, 0o700 if self.test else 0o755); set_owner(d)
        tmp = out + '.tmp'
        try:
            got, sha = self.extract(e, path, tmp)
        except Exception as ex:
            row['err'] = str(ex)
            os.path.exists(tmp) and os.unlink(tmp)
            return row
        row['bytes'], row['sha256'] = got, sha
        if got == 0:
            row['err'] = 'empty output'
        elif row['expected_bytes'] and got != row['expected_bytes']:
            row['err'] = f'size mismatch: got {got}, expected {row["expected_bytes"]}'
        if row['err']:
            os.unlink(tmp)              # a wrong-size file must not be taken for a finished output next run
            return row
        os.chmod(tmp, 0o600 if self.test else 0o644); set_owner(tmp)
        os.replace(tmp, out)
        row['ok'] = True
        return row

    def write_manifest(self, rows):
        merged = dict(self.old)
        for r in rows:
            merged[(r['domain'], r['name'])] = {k: v for k, v in r.items() if not k.startswith('_')}
        fd, tmp = tempfile.mkstemp(dir=os.path.dirname(self.manifest_path) or '.', prefix='.manifest.')
        with os.fdopen(fd, 'w') as f:
            for k in sorted(merged):
                f.write(json.dumps(merged[k], sort_keys=True) + '\n')
        os.chmod(tmp, 0o600 if self.test else 0o644); set_owner(tmp)
        os.replace(tmp, self.manifest_path)

    def listed(self, rows=()):
        """(domain, name) keys the manifest (old rows plus this run's) or the spec lists."""
        return set(self.old) | {(r['domain'], r['name']) for r in rows} | {(e['domain'], e['name']) for e in self.entries}

    def walk_out(self):
        for dp, _, fns in os.walk(self.a.out_root):
            for f in sorted(fns):
                p = os.path.join(dp, f)
                parts = os.path.relpath(p, self.a.out_root).split(os.sep)
                yield p, (tuple(parts) if len(parts) == 2 else None)

    def clean_tmp(self):
        """Delete stray *.tmp files (an interrupted extraction) unless the spec or manifest lists that name."""
        keep, n = self.listed(), 0
        for p, key in list(self.walk_out()):
            if p.endswith('.tmp') and key not in keep:
                try:
                    os.unlink(p); n += 1
                except OSError:
                    pass
        if n:
            self.say(f'removed {n} stray .tmp file(s) under {self.a.out_root}')

    def report_unknown(self, rows):
        """Files on disk the manifest does not know are reported, never deleted. Returns their number."""
        merged = set(self.old) | {(r['domain'], r['name']) for r in rows}
        un = [p for p, key in self.walk_out() if key not in merged]
        if un:
            rel = [os.path.relpath(p, self.a.out_root) for p in un]
            if self.test:       # names stay out of the log
                per = {}
                for r_ in rel:
                    per[r_.split(os.sep)[0]] = per.get(r_.split(os.sep)[0], 0) + 1
                self.say(f'WARNING {len(un)} file(s) under the output folder are not in the manifest (per domain {per}); not deleted; names in {self.a.err_file}')
                self.errlog('unknown-files', ' '.join(rel))
            else:
                self.say(f'WARNING {len(un)} file(s) under {self.a.out_root} are not in the manifest (not deleted): ' + ', '.join(rel[:20]) + (' ...' if len(rel) > 20 else ''))
        return len(un)

    def run(self):
        a = self.a
        mk_private_dir(a.src_root, 0o700)
        os.makedirs(os.path.dirname(a.out_root.rstrip('/')) or '/', exist_ok=True)
        mk_private_dir(a.out_root, 0o700 if self.test else 0o755); set_owner(a.out_root)
        self.clean_tmp()
        rows, stop = [], None
        for i, e in enumerate(self.entries):
            if a.only and e['name'] not in a.only:
                continue
            t0 = time.time()
            try:
                r = self.do_entry(i, e)
            except DiskLow as ex:
                stop = str(ex); self.say(stop); break
            except Exception as ex:     # one bad entry must not end the run, nor put a path into a traceback in the log
                r = self.new_row(e); r['err'] = f'internal: {type(ex).__name__}: {ex}'
            if self.test and r['err']:
                self.errlog(self.label(i, e), r['err']); r['err'] = err_class(r['err'])
            rows.append(r)
            st = 'skip' if r.get('_skipped') else ('ok' if r['ok'] else 'ERROR')
            self.say(f'{st:5} {self.label(i, e)} {r["bytes"]} B {time.time() - t0:.0f}s' + (f'  {r["err"]}' if r['err'] else ''))
            self.write_manifest(rows)
        self.write_manifest(rows)
        self.clean_tmp()
        unknown = self.report_unknown(rows)
        n_ok = sum(1 for r in rows if r['ok']); n_skip = sum(1 for r in rows if r.get('_skipped'))
        n_err = len(rows) - n_ok
        self.say(f'SUMMARY role={a.role} entries={len(rows)} ok={n_ok} (skipped {n_skip}) errors={n_err} '
                 f'bytes={sum(r["bytes"] for r in rows if r["ok"])} unknown_files={unknown} manifest={"<root-only>" if self.test else self.manifest_path}'
                 + (f' STOPPED: {stop}' if stop else ''))
        if stop:
            return 3
        return 1 if n_err else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--spec', required=True)
    ap.add_argument('--role', required=True, choices=['train', 'test'])
    ap.add_argument('--out-root')
    ap.add_argument('--src-root', default='/srv/r6src')
    ap.add_argument('--only', nargs='+')
    ap.add_argument('--err-file', help='full error text of the test role (default /root/r6/build-<role>.errors, mode 600)')
    a = ap.parse_args()
    if not a.err_file:
        a.err_file = f'/root/r6/build-{a.role}.errors'
    if not a.out_root:
        a.out_root = '/data/t6' if a.role == 'train' else '/srv/test6'
    os.umask(0o077 if a.role == 'test' else 0o022)
    spec = json.load(open(a.spec))
    entries = [e for e in spec['entries'] if e['role'] == a.role]
    seen = set()
    for e in entries:
        for k in ('domain', 'name', 'url', 'extract'):
            if not e.get(k):
                sys.exit(f'spec entry without {k}')
        if not SAFE.match(e['domain']) or not SAFE.match(e['name']) or e['name'].startswith('.'):
            sys.exit('spec entry with a domain or name outside [a-z0-9._-]')
        if int(e.get('offset') or 0) % 65536:
            sys.exit('offset is not a multiple of 65536')
        if (e['domain'], e['name']) in seen:
            sys.exit('duplicate domain/name in the spec')
        seen.add((e['domain'], e['name']))
    if not entries:
        sys.exit(f'no {a.role} entries in the spec')
    b = Builder(a, entries)
    try:
        return b.run()
    except Exception:
        if a.role != 'test':
            raise
        b.errlog('run', traceback.format_exc())         # file names and URLs stay out of the log
        print('internal error; details in', a.err_file, flush=True)
        return 4


if __name__ == '__main__':
    sys.exit(main())
