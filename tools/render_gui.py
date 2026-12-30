#!/usr/bin/env python3
"""Draw pedals as mod-ui shows them (its own modgui.js, in headless Chromium).
    render_gui.py HOST            browser pictures for our plain pedals, into art/
    render_gui.py HOST DIR URI... full-size pictures of any installed plugins, into DIR
Reads HOST's mod-ui only. Adapted from LoopPad_Unified's basic-modgui/render.py."""
import io, json, mimetypes, sys, urllib.parse, urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image
from playwright.sync_api import sync_playwright
T = Path(__file__).resolve().parent.parent
HTML = sorted((T.parent.parent / 'LoopPad_Unified/Buildroot/build/output/build').glob('mod-ui-*/html'))[0]
HOST = 'http://%s:8888' % sys.argv[1]
src = (T.parent.parent / 'LoopPad_Unified/tools/modplugins/basic-modgui/render.py').read_text()
ns = {}
exec(src[src.index('PAGE = """'):src.index('def html_dir')], ns)      # page and draw script, verbatim
M = 20

def get(path):
    with urllib.request.urlopen(HOST + path, timeout=30) as r:
        return r.read(), r.headers.get('Content-Type')

def serve(route):
    u = urllib.parse.urlparse(route.request.url)
    if u.path == '/':
        return route.fulfill(body=ns['PAGE'], content_type='text/html')
    f = HTML / urllib.parse.unquote(u.path).lstrip('/')
    if f.is_file():
        return route.fulfill(body=f.read_bytes(), content_type=mimetypes.guess_type(str(f))[0] or 'application/octet-stream')
    try:
        b, c = get(u.path + ('?' + u.query if u.query else ''))
        route.fulfill(body=b, content_type=c or 'application/octet-stream')
    except Exception:
        route.fulfill(status=404, body='')

plain = {k: v for b in json.loads((T / 'build/bundles.json').read_text()) for k, v in b['drawn'].items()}
out, uris = (Path(sys.argv[2]), sys.argv[3:]) if len(sys.argv) > 2 else (T / 'art', list(plain))
out.mkdir(exist_ok=True)
with ThreadPoolExecutor(6) as ex:
    fx = dict(zip(uris, ex.map(lambda u: json.loads(get('/effect/get?uri=' + urllib.parse.quote(u, safe=''))[0]), uris)))
errs = []
with sync_playwright() as p:
    br = p.chromium.launch()
    pg = br.new_page(viewport={'width': 1800, 'height': 1400})
    pg.route('**/*', serve)
    pg.on('pageerror', lambda e: errs.append(str(e)))
    pg.goto('http://looppad.invalid/')
    for u in uris:
        n0 = len(errs)
        try:
            fx[u].setdefault('renderedVersion', '1')
            pg.evaluate(ns['DRAW'], fx[u])
            box = pg.locator('#pedalboard-dashboard > .mod-pedal > .mod-pedal').first.bounding_box()
            pg.wait_for_load_state('networkidle')
            im = Image.open(io.BytesIO(pg.screenshot(omit_background=True, clip={'x': box['x'] - M, 'y': box['y'], 'width': box['width'] + 2 * M, 'height': box['height']})))
            slug = plain[u]['slug'] if u in plain else ''.join(c if c.isalnum() else '-' for c in u.split('//')[-1])
            if im.getextrema()[-1][1] == 0:
                print('EMPTY', u)
            im.save(out / f'screenshot-{slug}.png', optimize=True)
            if len(sys.argv) <= 2:
                im.thumbnail((64, 64), Image.LANCZOS); im.save(out / f'thumbnail-{slug}.png', optimize=True)
        except Exception as e:
            print('FAILED', u, str(e).splitlines()[0][:150])
        if len(errs) > n0:
            print('page error', u, errs[-1][:150])
    br.close()
print(len(uris), 'drawn into', out)
