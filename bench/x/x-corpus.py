"""Run each build_* function of paca's corpora/build_corpus.py (93e6b64) on its own, so a domain that needs macOS
(SDK headers, Mach-O dylibs) fails alone instead of stopping the rest. usage: python3 x-corpus.py <build_corpus.py>"""
import importlib.util, sys
spec = importlib.util.spec_from_file_location('build_corpus', sys.argv[1]); m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
m.TRAIN_DIR.mkdir(parents=True, exist_ok=True); m.HOLDOUT_DIR.mkdir(parents=True, exist_ok=True)
for name in sorted(n for n in dir(m) if n.startswith('build_') and callable(getattr(m, n))):
    try:
        getattr(m, name)(); print('ok', name, flush=True)
    except Exception as e:
        print('FAILED', name, type(e).__name__, str(e)[:200], flush=True)
