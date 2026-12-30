#!/usr/bin/env python3
"""Add and remove every plugin in ./lv2 through the device's own mod-ui (and so the real mod-host).
    live-test.py HOST [uri...]      results in build/live-test.tsv
Changes only the pedalboard being edited; each plugin is removed again."""
import json, os, sys, time, urllib.parse, urllib.request
from pathlib import Path
B = Path(__file__).resolve().parent.parent / 'build'
host = 'http://%s:8888' % sys.argv[1]

def get(path, timeout=int(os.environ.get('WAIT', 20))):
    with urllib.request.urlopen(host + path, timeout=timeout) as r:
        return json.loads(r.read())

uris = sys.argv[2:] or [u['uri'] for b in json.loads((B / 'bundles.json').read_text()) for u in b['uris']]
want = {u['uri']: u for b in json.loads((B / 'bundles.json').read_text()) for u in b['uris']}
bad, out = 0, []
for n, u in enumerate(uris):
    inst, t0 = '/graph/t%d' % n, time.time()
    gui = ''
    try:
        d = get('/effect/add%s?uri=%s&x=100&y=100' % (inst, urllib.parse.quote(u, safe='')))
        v = 'ok' if isinstance(d, dict) and d.get('valid', True) else 'ADD-FAILED'
        if v == 'ok':
            for k in ('audio', 'cv'):
                n_ui = sum(len(x) for x in d['ports'][k].values())
                if u in want and n_ui != want[u][k]:
                    v = 'JACKS %s %d of %d' % (k, n_ui, want[u][k])
            gui = 'gui' if d.get('gui', {}).get('iconTemplate') else 'NO-GUI'
            time.sleep(.05)
            if get('/effect/remove' + inst) is not True:
                v = 'REMOVE-FAILED'
    except Exception as e:
        v = 'ERROR %s' % e
    out.append('%s\t%s\t%s\t%.2f' % (v, u, gui, time.time() - t0))
    if v != 'ok' or gui != 'gui':
        print(out[-1], flush=True); bad += 1
        if v.startswith('ERROR'):
            time.sleep(3)
(B / ('live-test.tsv' if len(sys.argv) < 3 else 'live-some.tsv')).write_text('\n'.join(out) + '\n')
print('%d plugins, %d with a problem' % (len(uris), bad))
