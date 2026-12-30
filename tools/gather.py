#!/usr/bin/env python3
"""Collect the good builds into one LV2 tree and gate every bundle.
Writes build/stage/<time>/, points ./lv2 at it, writes build/bundles.json."""
import json, re, shutil, subprocess, sys, time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import rdflib
from rdflib.namespace import RDF, RDFS
sys.path.insert(0, str(Path(__file__).resolve().parent))
import basic_gui

TOP = Path(__file__).resolve().parent.parent
B = TOP / 'build'
LV2 = rdflib.Namespace('http://lv2plug.in/ns/lv2core#')
GUI = rdflib.Namespace('http://moddevices.com/ns/modgui#')
DATA = [B / 'lv2-data/plugins-fixed', B / 'lv2-data/plugins'] if (B / 'lv2-data').exists() else \
       [TOP / 'build-mpb/lv2-data/plugins-fixed', TOP / 'build-mpb/lv2-data/plugins']
ROOTFS = TOP.parent.parent / 'LoopPad_Unified/Buildroot/build/output/target'
READELF, STRIP = B / 'host/bin/aarch64-ports-readelf', B / 'host/bin/aarch64-ports-strip'
OVERLAY = {'guitarix', 'distrho-ports-v6'}      # recipes whose MOD data is applied here
BRAND = {'airwindows': 'Airwindows', 'ams-lv2-labs': 'AMS', 'rkrlv2': 'Rakarrack', 'beatslash-lv2-labs': 'BeatSlash'}
# MOD data kept under another recipe or bundle name
EXTRA = {'TAL-Reverb-2.lv2': TOP / 'build-mpb/plugins/package/tal-reverb/mod-tal-Reverb-2.lv2'}
SKIP_SO = re.compile(r'_ui\.so$|-ui\.so$')


def load(ttls):
    g = rdflib.Graph()
    bad = []
    for t in ttls:
        try:
            g.parse(t, format='turtle')
        except Exception as e:
            bad.append(f'{t.name}: {str(e).splitlines()[0][:90]}')
    return g, bad


def ports(g):
    out = {}
    for u in set(g.subjects(LV2['port'], None)):
        d = {}
        for p in g.objects(u, LV2['port']):
            i, s = g.value(p, LV2['index']), g.value(p, LV2['symbol'])
            if i is not None:
                ty = {str(t).split('#')[-1] for t in g.objects(p, RDF.type)}
                d[int(i)] = (str(s), 'in' if 'InputPort' in ty else 'out', next((k for k in ('AudioPort', 'ControlPort', 'CVPort', 'AtomPort') if k in ty), '?'))
        out[str(u)] = d
    return out


def shape(d):
    return {i: v[1:] for i, v in d.items()}


def gate(args):
    b, recipe, work = args
    drawn = basic_gui.bundle(b, BRAND.get(recipe, ''))
    r = {'bundle': b.name, 'recipe': recipe, 'problems': [], 'uris': [], 'drawn': drawn}
    P = r['problems']
    g, bad = load(b.glob('*.ttl'))
    P += bad
    man, _ = load([b / 'manifest.ttl']) if (b / 'manifest.ttl').exists() else (rdflib.Graph(), P.append('no manifest'))
    plugs = {str(s) for s in man.subjects(RDF.type, LV2.Plugin)}
    mine = ports(g)
    for u in sorted(plugs):
        ref = rdflib.URIRef(u)
        so = g.value(ref, LV2.binary)
        gui = g.value(ref, GUI.gui)
        kinds = [v[2] for v in mine.get(u, {}).values()]
        info = {'uri': u, 'ports': len(kinds), 'audio': kinds.count('AudioPort'), 'cv': kinds.count('CVPort'), 'gui': False}
        sop = b / str(so).split('/')[-1] if so else None
        if not sop or not sop.exists():
            P.append(f'{u}: binary missing ({so})')
        if not mine.get(u):
            P.append(f'{u}: no ports in TTL')
        if gui is not None:
            files = [g.value(gui, GUI[k]) for k in ('iconTemplate', 'stylesheet', 'screenshot', 'thumbnail', 'resourcesDirectory')]
            miss = [str(f).split(b.name + '/')[-1] for f in files if f is not None and not Path(str(f).replace('file://', '')).exists()]
            info['gui'] = files[0] is not None and not [m for m in miss if 'icon' in m]
            if miss:
                info['gui_missing'] = miss
        r['uris'].append(info)
    libs = {'libc.so.6'}
    for so in b.glob('*.so'):
        h = subprocess.run([READELF, '-hd', so], capture_output=True, text=True).stdout
        if 'AArch64' not in h:
            P.append(f'{so.name}: not aarch64')
        need = re.findall(r'NEEDED.*\[(.*?)\]', h)
        for n in need:
            if not (ROOTFS / 'usr/lib' / n).exists() and not (ROOTFS / 'lib' / n).exists():
                P.append(f'{so.name}: needs {n}')
        libs |= set(need)
    r['libs'] = sorted(libs)
    # port drift: compare with TTL the build itself made or upstream ships
    if work:
        for t in work.rglob('*.ttl'):
            if t.name == 'manifest.ttl' or 'modgui' in t.name or 'preset' in t.name.lower():
                continue
            txt = t.read_text(errors='replace')
            if not any(u in txt for u in plugs) and '@prefix' not in txt:
                continue
            gg, e = load([t])
            for u, d in ports(gg).items():
                if u in mine and d and shape(d) != shape(mine[u]):
                    diff = [i for i in set(d) | set(mine[u]) if d.get(i) != mine[u].get(i)]
                    P.append(f'PORTS {u}: differs from {t.relative_to(work)} at {len(diff)} of {len(d)} ports, e.g. {diff[0]}: ttl {mine[u].get(diff[0])} vs {d.get(diff[0])}')
    return r


def main():
    good = json.loads((B / 'good.json').read_text())
    order = [l.split()[0] for l in (TOP / 'ports.list').read_text().splitlines() if l and l[0] != '#']
    stage = B / 'stage' / time.strftime('%m%d-%H%M%S')
    stage.mkdir(parents=True)
    jobs = []
    for p in order:
        if p not in good:
            continue
        out, work = B / f'out/{good[p]}/{p}', B / f'work/{good[p]}/{p}'
        for src in sorted(out.glob('**/lv2/*.lv2')):
            dst = stage / src.name
            if dst.exists() or not (src / 'manifest.ttl').exists() or not list(src.glob('*.so')):
                if not dst.exists():
                    print(f'skip {p}/{src.name}: no manifest or binary')
                continue
            shutil.copytree(src, dst, ignore=lambda d, n: [x for x in n if SKIP_SO.search(x) or x.endswith(('.pdf', '~'))])
            if p in OVERLAY:
                for d in DATA:
                    if (d / src.name).exists():
                        a, c = ports(load(dst.glob('*.ttl'))[0]), ports(load((d / src.name).glob('*.ttl'))[0])
                        if any(a.get(u) and shape(a[u]) != shape(v) for u, v in c.items() if v) or not (set(a) & set(c) or not a):
                            print(f'MOD data for {src.name} does not match the build, kept upstream TTL')
                        else:
                            shutil.copytree(d / src.name, dst, dirs_exist_ok=True)
                        break
            if src.name in EXTRA:
                shutil.copytree(EXTRA[src.name], dst, dirs_exist_ok=True)
            # mod-ui only shows CV jacks typed mod:CVPort; keep the standard type as well
            for f in dst.glob('*.ttl'):
                s = f.read_text(errors='surrogateescape')
                if 'lv2:CVPort' in s and 'mod:CVPort' not in s:
                    f.write_text(s.replace('lv2:CVPort', 'lv2:CVPort, <http://moddevices.com/ns/mod#CVPort>'), errors='surrogateescape')
            for so in dst.glob('*.so'):
                subprocess.run([STRIP, '--strip-unneeded', so], check=True)
            jobs.append((dst, p, work))
    with ProcessPoolExecutor(24) as ex:
        res = list(ex.map(gate, jobs))
    (B / 'bundles.json').write_text(json.dumps(res, indent=1))
    link = TOP / 'lv2'
    if link.is_symlink():
        link.unlink()
    link.symlink_to(stage.relative_to(TOP))
    n = sum(len(r['uris']) for r in res)
    print(f'{len(res)} bundles, {n} plugins, {sum(1 for r in res for u in r["uris"] if u["gui"])} with a pedal UI ({sum(len(r["drawn"]) for r in res)} drawn here), stage {stage}')
    libs = {}
    for r in res:
        for l in r['libs']:
            libs[l] = libs.get(l, 0) + 1
    print('libs:', libs)
    for r in res:
        for x in r['problems'][:4]:
            print(f'  {r["recipe"]}/{r["bundle"]}: {x[:260]}')


if __name__ == '__main__':
    main()
