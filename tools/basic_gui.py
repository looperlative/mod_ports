#!/usr/bin/env python3
"""Plain pedal UIs for plugins that ship none, worked out from each plugin's own TTL.

    basic_gui.py LV2DIR           write the UIs (gather.py does this on every stage)
Browser pictures come from art/, made by render_gui.py.
"""
import json, re, sys, zlib
from pathlib import Path
import rdflib
from rdflib.namespace import RDF, RDFS
sys.path.insert(0, str(Path(__file__).resolve().parent))
import pedal_draw as draw

ART = Path(__file__).resolve().parent.parent / 'art'
LV2 = rdflib.Namespace('http://lv2plug.in/ns/lv2core#')
GUI = rdflib.Namespace('http://moddevices.com/ns/modgui#')
DOAP = rdflib.Namespace('http://usefulinc.com/ns/doap#')
FOAF = rdflib.Namespace('http://xmlns.com/foaf/0.1/')
UNITS = rdflib.Namespace('http://lv2plug.in/ns/extensions/units#')
PP = rdflib.Namespace('http://lv2plug.in/ns/ext/port-props#')
SYM = {'db': 'dB', 'hz': 'Hz', 'khz': 'kHz', 'ms': 'ms', 's': 's', 'pc': '%', 'bpm': 'BPM', 'semitone12TET': 'st', 'oct': 'oct', 'cent': 'ct', 'min': 'min'}
THEME = [('Distortion|Waveshaper|Amplifier', 'red'), ('Reverb', 'violet'), ('Delay', 'blue'), ('EQ|Filter', 'green'),
         ('Dynamics|Compressor|Limiter|Gate|Expander|Envelope', 'amber'), ('Chorus|Flanger|Phaser|Modulator', 'teal'),
         ('Pitch|Spectral', 'magenta'), ('Simulator', 'brown'), ('Spatial', 'indigo'), ('Generator|Instrument|Oscillator', 'indigo')]
COLS = 6
MOST = 48       # controls drawn on the pedal; mod-ui's settings window lists all of them


def tidy(s):
    s = re.sub(r'\s+', ' ', str(s).replace('_', ' ')).strip()
    return s[:1].upper() + s[1:]


def wrap(s):
    """Let long words break (zero-width spaces), so that labels do not run into each other."""
    s = re.sub(r'(?<=\w)([/-])(?=\w{4})', '\\1\u200b', s)
    return re.sub(r'[A-Za-z]{13,}', lambda m: re.sub(r'(?<=[a-z])(?=[A-Z])', '\u200b', m[0]) if re.search('[a-z][A-Z]', m[0]) else m[0][:9] + '\u200b' + m[0][9:], s)


def spec(g, u, bundle, brand):
    """Drawing spec for one plugin."""
    ctl, jacks = [], {'in': 0, 'out': 0}
    for p in sorted(g.objects(u, LV2.port), key=lambda p: int(g.value(p, LV2['index']) or 0)):
        ty = set(g.objects(p, RDF.type))
        side = 'in' if LV2.InputPort in ty else 'out'
        if LV2.ControlPort not in ty:
            jacks[side] += 1
            continue
        props = set(g.objects(p, LV2.portProperty))
        if side == 'out' or PP.notOnGUI in props or g.value(p, LV2.designation) in (LV2.enabled, LV2.latency, LV2.freeWheeling):
            continue
        if re.match(r'unused|lv2_port_\d', str(g.value(p, LV2.symbol)), re.I):
            continue
        num = lambda k, d: float(g.value(p, LV2[k]) if g.value(p, LV2[k]) is not None else d)
        lo, hi = num('minimum', 0), num('maximum', 1)
        c = {'symbol': str(g.value(p, LV2.symbol)), 'title': wrap(tidy(g.value(p, LV2.shortName) or g.value(p, LV2.name) or g.value(p, LV2.symbol)))}
        pts = sorted({(float(g.value(s, RDF.value)), tidy(g.value(s, RDFS.label))) for s in g.objects(p, LV2.scalePoint) if g.value(s, RDF.value) is not None})
        if LV2.toggled in props or (LV2.integer in props and (lo, hi) == (0, 1) and not pts):
            c['kind'] = 'switch'
        elif len(pts) > 1 and LV2.enumeration in props:
            c['kind'], c['options'] = 'menu', pts
        unit = g.value(p, UNITS.unit)
        # mod-ui prints the unit itself unless a custom unit has no units:render
        if isinstance(unit, rdflib.BNode) and g.value(unit, UNITS.render) is None:
            name = str(g.value(unit, UNITS.symbol) or '') if isinstance(unit, rdflib.BNode) else SYM.get(str(unit).split('#')[-1], '')
            if name and '%' not in name or name == '%':
                c['unit'] = name
        ctl.append(c)
    ctl = ctl[:MOST]
    # wide enough that no pedal is absurdly tall
    total = sum(2 if c.get('kind') == 'menu' else 1 for c in ctl)
    cols = max(3, COLS if total > 9 else 4 if total > 6 else 3, -(-total // 6))
    rows, used = [], cols
    for c in ctl:
        w = 2 if c.get('kind') == 'menu' else 1
        if used + w > cols:
            rows.append([]); used = 0
        rows[-1].append(c); used += w
    cls = ' '.join(str(t).split('#')[-1] for t in g.objects(u, RDF.type))
    theme = next((t for k, t in THEME if re.search(k, cls)), 'gray')
    name = tidy(g.value(u, DOAP.name) or bundle)
    return {'bundle': bundle, 'slug': re.sub(r'[^a-z0-9]+', '-', str(u).split('://')[-1].lower()).strip('-')[-48:].strip('-') + '-%04x' % (zlib.crc32(str(u).encode()) & 0xffff),
            'name': name, 'brand': brand, 'theme': theme, 'jacks': max(jacks.values()), 'rows': rows}


def graph(b):
    g = rdflib.Graph()
    for t in b.glob('*.ttl'):
        try:
            g.parse(t, format='turtle')
        except Exception:
            pass
    return g


def bundle(b, brand):
    """Give the plugins of bundle b that have no UI one. Returns {uri: spec}."""
    g = graph(b)
    man = rdflib.Graph().parse(b / 'manifest.ttl', format='turtle')
    todo = {}
    for u in man.subjects(RDF.type, LV2.Plugin):
        if g.value(u, GUI.gui) is None and g.value(u, LV2.port) is not None:
            who = g.value(u, DOAP.maintainer) or g.value(u, DOAP.developer)
            nm = g.value(who, FOAF.name) if who is not None else None
            todo[str(u)] = spec(g, u, b.name, brand or tidy(nm or ''))
    if not todo:
        return {}
    d = b / 'modgui'
    d.mkdir(exist_ok=True)
    ttl = [draw.MARK, '# Do not edit.', '@prefix modgui: <http://moddevices.com/ns/modgui#> .']
    for u, p in todo.items():
        draw.write(d / f"icon-{p['slug']}.html", draw.icon(p))
        draw.write(d / f"stylesheet-{p['slug']}.css", draw.stylesheet(p))
        t = draw.turtle(u, p)
        for pic in ('screenshot', 'thumbnail'):
            f = f"{pic}-{p['slug']}.png"
            if (ART / f).exists():
                (d / f).write_bytes((ART / f).read_bytes())
        ttl.append(t)
    draw.write(b / 'modgui-basic.ttl', '\n'.join(ttl))
    with open(b / 'manifest.ttl', 'a') as fh:
        fh.write('\n%s\n' % draw.MARK + ''.join('<%s>\n    <%s> <modgui-basic.ttl> .\n' % (u, draw.SEEALSO) for u in todo))
    return todo


if __name__ == '__main__':
    raise SystemExit(__doc__) if len(sys.argv) < 2 else None
