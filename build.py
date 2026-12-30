#!/usr/bin/env python3
"""Build recipes from ports.list in parallel.
  build.py            every recipe without a good build
  build.py A B ...    just these, again
Each try gets new directories build/work/<try>/ and build/out/<try>/. The try
that last succeeded is recorded in build/good.json."""
import json, os, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

TOP = Path(__file__).resolve().parent
GOOD = TOP / 'build/good.json'
good = json.loads(GOOD.read_text()) if GOOD.exists() else {}
ports = [l.split()[0] for l in (TOP / 'ports.list').read_text().splitlines() if l and l[0] != '#']
want = sys.argv[1:] or [p for p in ports if p not in good]
TRY = time.strftime('%m%d-%H%M%S')
LOG = TOP / 'build/log'
JOBS = os.environ.get('JOBS', '4')


def build(p):
    if not (TOP / 'build/src' / p / '.fetched').exists():
        return p, 'NOT FETCHED', 0, ''
    log, t = LOG / f'{p}.build', time.time()
    with open(log, 'w') as f:
        try:
            r = subprocess.run(['make', '-f', 'shim.mk', f'P={p}', f'TRY={TRY}', f'PARALLEL_JOBS={JOBS}'], cwd=TOP,
                               stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, timeout=540).returncode
        except subprocess.TimeoutExpired:
            r = 'timeout'
    bundles = sorted(b.name for b in (TOP / f'build/out/{TRY}/{p}/usr').glob('**/lv2/*.lv2'))
    if r == 0 and bundles:
        return p, 'ok', time.time() - t, ' '.join(bundles)
    lines = log.read_text(errors='replace').splitlines()
    err = [l for l in lines if any(k in l for k in ('error:', 'Error:', 'rror ', 'No such file', 'not found', 'FAILED', 'undefined'))]
    return p, f'FAIL({r})', time.time() - t, ' | '.join(x[:230] for x in (err[:3] or lines[-3:]))


with ThreadPoolExecutor(10) as ex:
    for p, st, dt, info in ex.map(build, want):
        if st == 'ok':
            good[p] = TRY
        else:
            good.pop(p, None)
            print(f'{p}: {st} {dt:.0f}s  {info}')
GOOD.write_text(json.dumps(good, indent=1, sort_keys=True))
print(f'try {TRY}: good now {len(good)} of {len(ports)}')
