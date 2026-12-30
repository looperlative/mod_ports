#!/usr/bin/env python3
"""Guess each upstream's licence from its licence files -> build/licenses.json"""
import json, re
from pathlib import Path
T = Path(__file__).resolve().parent.parent
def kind(t):
    t = re.sub(r'\s+', ' ', t[:6000])
    v = lambda s: '3' if 'Version 3' in t or 'version 3' in t else '2' if 'Version 2' in t or 'version 2' in t else ''
    if 'AFFERO GENERAL PUBLIC' in t.upper(): return 'AGPL-3.0'
    if 'LESSER GENERAL PUBLIC' in t.upper()[:600]: return 'LGPL-' + (v(t) or '2.1')
    if 'GENERAL PUBLIC LICENSE' in t.upper(): return 'GPL-' + v(t)
    if 'Permission is hereby granted, free of charge' in t: return 'MIT'
    if 'Permission to use, copy, modify, and/or distribute' in t or 'Permission to use, copy, modify, and distribute' in t: return 'ISC'
    if 'Redistribution and use in source and binary' in t: return 'BSD'
    if 'Mozilla Public License' in t: return 'MPL-2.0'
    if 'Apache License' in t: return 'Apache-2.0'
    if 'unencumbered software released into the public domain' in t: return 'Unlicense'
    if 'CC0' in t: return 'CC0'
r = {}
for l in (T / 'ports.list').read_text().splitlines():
    if not l or l[0] == '#': continue
    p = l.split()[0]; d = T / 'build/src' / p; ks = {}
    fs = [f for pat in ('*', '*/*') for f in d.glob(pat) if f.is_file() and re.match(r'(licen[sc]e|copying|gpl|unlicense)', f.name, re.I) and not re.search(r'dpf|juce|libs?/|modgui', str(f.relative_to(d)), re.I)]
    for f in fs:
        k = kind(f.read_text(errors='replace'))
        if k: ks.setdefault(k, str(f.relative_to(d)))
    if not ks:
        n = {}
        for f in list(d.rglob('*.[ch]*'))[:400]:
            if re.search(r'dpf|juce|/libs?/', str(f), re.I): continue
            k = kind(f.read_text(errors='replace')) if f.suffix in ('.c', '.h', '.cc', '.cpp', '.hpp', '.cxx') else None
            if k: n[k] = n.get(k, 0) + 1
        ks = {k: 'source headers (%d files)' % c for k, c in n.items()}
    if not ks:
        for f in list(d.glob('*.ttl*')) + list(d.glob('**/*.ttl*'))[:200] + list(d.glob('README*')):
            m = re.search(r'doap:license\s+<([^>]+)>|licen[sc]ed? (?:under|as)[^\n]{0,60}|\bGPL\S*', f.read_text(errors='replace'), re.I)
            if m: ks[(m.group(1) or m.group(0)).strip()] = 'stated in ' + str(f.relative_to(d)); break
    r[p] = ks
(T / 'build/licenses.json').write_text(json.dumps(r, indent=1))
for p, k in r.items():
    if len(k) != 1 or 'stated' in str(k): print(p, k or 'NONE FOUND')
print(len(r))
