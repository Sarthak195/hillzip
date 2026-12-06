"""Rebuild paca's web.html and binary.macho domains (corpora/build_corpus.py, build_web_html and build_binaries) from
Homebrew's public macOS arm64 bottles unpacked under <cellar>, as if they were installed in /opt/homebrew/Cellar.
usage: python -I bench/r5/pacamac-build.py <cellar> <out_dir>   (writes <out_dir>/{train,holdout}/{web.html,binary.macho})"""
import hashlib, os, sys
from pathlib import Path

cellar, out = Path(sys.argv[1]), Path(sys.argv[2])
TARGET = 2 * 1024 * 1024
MAC = '/opt/homebrew/Cellar'
splits = {'train': {'libpq', 'pcre2', 'readline', 'zstd'}, 'holdout': {'openssl@3', 'gettext', 'libunistring', 'lame'}}
dylib = {'train': ('glib', 'libgio-2.0'), 'holdout': ('gnutls', 'libgnutls')}

for split, pkgs in splits.items():
    files = []
    for pkg_dir in sorted(cellar.iterdir()):
        if pkg_dir.name not in pkgs:
            continue
        for dp, _, fn in os.walk(pkg_dir):
            for f in sorted(fn):
                p = Path(dp) / f
                if f.endswith('.html') and not p.is_symlink() and 4096 <= p.stat().st_size <= 250_000:
                    files.append((MAC + '/' + p.relative_to(cellar).as_posix(), p))
    files.sort(key=lambda t: hashlib.sha256(t[0].encode()).hexdigest())
    buf, n = bytearray(), 0
    for _, p in files:
        if len(buf) >= TARGET:
            break
        buf += p.read_bytes() + b'\n'
        n += 1
    (out / split).mkdir(parents=True, exist_ok=True)
    (out / split / 'web.html').write_bytes(bytes(buf[:TARGET]))
    pkg, prefix = dylib[split]
    hit = None
    for dp, dn, fn in os.walk(cellar / pkg):
        dn.sort()
        for f in sorted(fn):
            p = Path(dp) / f
            if f.startswith(prefix) and f.endswith('.dylib') and not p.is_symlink():
                hit = hit or p
    data = hit.read_bytes()
    assert data[:4] in (b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe'), f'{hit} is not Mach-O'
    (out / split / 'binary.macho').write_bytes(data)
    print(split, 'web.html', min(len(buf), TARGET), 'bytes from', n, 'of', len(files), 'html files;',
          'binary.macho', len(data), 'bytes from', hit.relative_to(cellar).as_posix())
