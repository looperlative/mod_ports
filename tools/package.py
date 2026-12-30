#!/usr/bin/env python3
"""Make the packages for the LoopPad Pedal Collection from the finished bundles in lv2/.

    ../../PedalCollection/.venv/bin/python tools/package.py [bundle.lv2...]     (all by default)

Writes build/packages/<id>/, the metadata of every package in bundles/ (kept in git, as the collection
compares it with the package), and the collection's settings files in ../../PedalCollection/pedals/.

Differs from lv2/ in what may be published: every package carries its licence text, plugins without a known
licence are left out, and so are MOD's graphics (their repository states no licence) and models that may not
be shared freely. Gaps in the metadata (category, version, description) are filled in.
"""
import hashlib, json, os, re, shutil, subprocess, sys, tarfile, tempfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from urllib.parse import quote

T = Path(__file__).resolve().parent.parent
PC = T.parent.parent / 'PedalCollection'
sys.path[:0] = [str(PC), str(T / 'tools')]
import rdflib
from rdflib import BNode, Literal, RDF, RDFS, URIRef
import basic_gui, pictures, plugin
from plugin import DOAP, GUI, LV2, MOD
B = T / 'build'
REPO = 'https://github.com/looperlative/mod_ports'

BROKEN = {'gx_mbcompressor.lv2'}     # upstream's graphics lack the knob picture
PLAIN = BROKEN | {'cabsim-IR-loader.lv2'}      # made of MOD's shared artwork
GPL3 = 'GPL-3.0-only'
LICENCE = {r: l for l, rs in {
    'LGPL-3.0-or-later': 'abgate', 'LGPL-3.0-only': 'remaincalm-plugins',
    'MIT': 'transformant darvaza eurorack aether airwindows alo-labs loopor-labs nhe-taj-mahal nhe-taj-mahal-stereo regrader',
    'BSL-1.0': 'rezonateur stone-phaser-labs', 'BSD-3-Clause': 'chow-centaur ratatouille',
    '0BSD': 'bluesbreaker fatfrog harmonicexciter rumor', 'ISC': 'hvcc-arcade hvcc-freezer hvcc-wow mod-convolution-loader mod-cabsim-ir-loader',
    'WTFPL': 'shiru-plugins-labs', 'Apache-2.0': 'srmourasilva-plugins',
    'GPL-2.0-only': 'ams-lv2-labs artyfx artyfx-labs freaked rkrlv2 ykchorus-labs',
    'GPL-2.0-or-later': 'destroyfx melmatcheq die-plugins die-plugins-labs infamous-plugins infamous-plugins-labs oneknob-series oneknob-series-labs '
        'sooperlooper-lv2 string-machine-labs tap-lv2 tap-lv2-labs x42-fat1 x42-fil4 x42-tuna-lv2-labs x42-zconvo zam-plugins zam-plugins-labs',
    'GPL-3.0-or-later': 'nih-plug aidadsp-lv2 bolliedelay bolliedelayxt caps-lv2 caps-lv2-labs collisiondrive dragonfly-reverb guitarix master_me '
        'matk metaltone molot-lite-mono-lv2-labs quadrafuzz-labs schrammel-ojd tamgamp-labs wstd-dlay',
    # mod-pitchshifter and mrfreeze: upstream says "GPL" without a version
    GPL3: 'maim beatslash-lv2-labs chow-analogtapemodel deteriorate-lv2-labs neural-amp-modeler-lv2 shiro-plugins shiro-plugins-labs '
        'mod-pitchshifter mrfreeze-labs'}.items() for r in rs.split()}
NONE = 'Not stated by the author'      # no licence in the author's files or in DISTRHO-Ports
JUCE = {'TheFunction': NONE, 'ThePilgrim': NONE, 'Wolpertinger': NONE, 'Luftikus': 'MIT', 'Obxd': GPL3, 'SwankyAmp': GPL3, 'Temper': GPL3, 'vex': 'GPL-2.0-or-later', 'vitalium': 'GPL-3.0-or-later'}
LICENCE |= {l.split()[0]: 'GPL-3.0-or-later' for l in (T / 'ports.list').read_text().splitlines() if l.startswith('gx')}
UNVERSIONED = {'mod-pitchshifter', 'mrfreeze-labs'}

CLASS = {'Airwindows-' + n: c for c, ns in {'Limiter': 'ADClip7 Acceleration Acceleration2', 'Simulator': 'Channel8 Channel9 Interstage',
    'Mixer': 'Console7Buss Console7Cascade Console7Channel Console7Crunch PurestConsole2Buss PurestConsole2Channel PurestConsoleBuss PurestConsoleChannel',
    'Dynamics': 'DeBess', 'Distortion': 'Mackity Nikola Slew'}.items() for n in ns.split()}
CLASS |= {'CHOWTapeModel': 'Simulator', 'quadrafuzz': 'Distortion', 'rezonateur': 'Filter', 'rezonateur-stereo': 'Filter', '1bs_bitdrive': 'Distortion',
    'crushdmc': 'Distortion', 'beatslash': 'Utility', 'ZaMaximX2': 'Limiter', 'ZaMultiComp': 'Compressor', 'ZaMultiCompX2': 'Compressor',
    'ZamAutoSat': 'Distortion', 'ZamDelay': 'Delay', 'ZamDynamicEQ': 'EQ', 'ZamEQ2': 'EQ', 'ZamGEQ31': 'EQ', 'ZamGate': 'Gate', 'ZamGateX2': 'Gate',
    'ZamHeadX2': 'Spatial', 'ZamPhono': 'EQ', 'ZamTube': 'Simulator', 'envfollower': 'Dynamics',
    'capta': 'Utility', 'friza': 'Delay', 'panda': 'Compressor', 'vihda': 'Spatial', 'whaaa': 'Filter'}
CLASS |= {'TheFunction': 'Utility', 'ThePilgrim': 'Filter', 'Wolpertinger': 'Instrument'}
ABOUT = {
    'thefunction': 'Sets the gain, phase and panning of the left and right channels separately.',
    'thepilgrim': 'A one-knob filter: turn it down to remove highs, up to remove lows. Mix blends in the dry sound.',
    'tumbetoene.tuxfamily.org': 'A synthesizer with saw, square and triangle waves and a band filter. Play it over MIDI. It sounds lower than the key you play.',
    'edisdim': 'Turns mid/side audio back into left and right. The partner of MidSide.', 'midside': 'Turns left and right audio into mid and side. The partner of EdIsDim.',
    'beatrepeater_mono': 'Repeats a slice of the incoming beat, in time with the tempo.', 'beatrepeater_stereo': 'Repeats a slice of the incoming beat, in time with the tempo. Stereo.',
    'beatslicer_mono': 'Cuts the incoming beat into slices and plays them in another order.', 'beatslicer_stereo': 'Cuts the incoming beat into slices and plays them in another order. Stereo.',
    'AnalogTapeModel': 'A model of an analog tape machine: saturation, bias, loss, wow and flutter.',
    'downsampler_mono': 'Lowers the sample rate for a rough digital sound.', 'downsampler_stereo': 'Lowers the sample rate for a rough digital sound. Stereo.',
    'granulator_mono': 'Chops the sound into short grains and plays them back.', 'granulator_stereo': 'Chops the sound into short grains and plays them back. Stereo.',
    'luftikus': 'An equalizer with fixed half-octave style bands and a high boost, modelled on an analog EQ.', 'obxd.wordpress.com': 'A synthesizer inspired by the Oberheim OB-X. Play it over MIDI.',
    'SwankyAmp': 'A tube guitar amplifier simulation with cabinet.', 'TalDub3': 'A dub-style delay with filter and saturation in the feedback.',
    'TalFilter2': 'A filter whose movement follows a curve in time with the tempo.', 'TalFilter': 'A resonant filter that an LFO and the input level can move.',
    'tal-noisemaker': 'A virtual analog synthesizer with built-in effects. Play it over MIDI.', 'TalReverb3': 'A plate reverb with a simple tone control.',
    'TalReverb': 'A plate reverb.', 'tal-vocoder': 'A vintage-style vocoder with its own synthesizer. Send it a voice and MIDI notes.',
    'temper': 'A digital distortion whose filter and phase shift follow the signal.', 'distortion': 'A distortion with tone filters before and after it.',
    'distortion_shaper': 'A distortion with an adjustable curve.', 'flanger': 'A stereo flanger.', 'reverb': 'A stereo reverb with early reflections, diffusion and filters.',
    'tremolo': 'A stereo tremolo with an adjustable shape.', 'Vex': 'A three-layer waveform synthesizer with chorus, delay and reverb. Play it over MIDI.',
    'vitalium': 'A wavetable synthesizer based on Vital. Play it over MIDI.', 'Freakclip': 'A filtered clipping distortion.', 'loopor': 'A loop pedal with overdub and undo.',
    '_colwah_': 'A wah that can be swept by hand, by an LFO or by your playing.', '_livelooper_': 'A looper that records, overdubs and plays back at different speeds.',
    '_mbecho_': 'An echo with separate time and feedback for five frequency bands.', '_mbreverb_': 'A reverb with separate amounts for five frequency bands.',
    '_shimmizita_': 'A shimmer reverb: the tail is shifted up in pitch.', '_switched_tremolo_': 'A tremolo that can switch between shapes.',
    '_vibe_': 'A Uni-Vibe style chorus and vibrato. Stereo.', '_vibe_mono': 'A Uni-Vibe style chorus and vibrato.', '_zita_rev1_stereo': 'The Zita Rev1 hall reverb. Stereo.',
    'metal_amp': 'A high-gain guitar amplifier simulation.', 'metal_head': 'A high-gain guitar amplifier head simulation.', 'tubedelay': 'A delay with a tube stage in it.',
    'tuner': 'A guitar tuner.', '_bajatubedriver_': 'A simulation of the BaJa Tube Driver pedal.', '_osmu_': 'A fuzz in the style of the Os Mutantes sound.',
    '_sd1sim_': 'A simulation of the SD-1 overdrive.', 'HarmonicExciter': 'Adds upper harmonics to brighten a dull sound.',
    'AB-InputSelector': 'Chooses which of two inputs is heard.', 'AB-OutputSelector': 'Sends the signal to one of two outputs.',
    'ConvolutionReverb': 'A reverb that uses recordings of real rooms, with one main knob.', '1bs_bitdrive': 'Drives the sound into 1-bit audio.',
    'crushdmc': 'Crushes the sound like the sample channel of the NES game console.', 'tamgamp': 'A guitar tube amplifier simulation with many amplifier models.',
    'tamgamp_gx': 'A guitar tube amplifier simulation using the Guitarix amplifier models.', 'wstd_dlay': 'A dirty, tape-like delay.', 'ZamPhono': 'The record and playback equalization curves used for vinyl records.'}
SHOW = {'ams': 'AMS Modular Synth', 'rkr': 'Rakarrack Effects', 'beatslash': 'BeatSlash', 'deteriorate': 'Deteriorate', 'artyfx': 'ArtyFX', 'artyfx-bitta': 'ArtyFX Bitta', 'artyfx-bad': 'ArtyFX Extras'}
IMAGES = ('.png', '.html', '.svg', '.css', '.js', '.jpg', '.gif', '.ttf', '.woff')


def md5(p):
    return hashlib.md5(p.read_bytes()).hexdigest()


def upstream_files():
    """Hashes of every graphics file in the upstream sources, and where a bundle's own ones are."""
    seen, places = set(), {}
    for d, _, fs in os.walk(B / 'src'):
        for f in fs:
            p = Path(d, f)
            if f.endswith(IMAGES) and p.is_file():
                h = md5(p)
                seen.add(h)
                places.setdefault(f, []).append(p)
    return seen, places


def closure(g, node, seen=None):
    """Remove a node's statements and those of the blank nodes only it used."""
    for s, p, o in list(g.triples((node, None, None))):
        g.remove((s, p, o))
        if isinstance(o, BNode):
            closure(g, o)


class Ttl:
    """The top-level .ttl files of a bundle, changed only where needed."""
    def __init__(self, folder):
        self.dir, self.base = folder, 'file:///BUNDLE/'
        self.g = {}
        for f in sorted(folder.glob('*.ttl')):
            self.g[f] = rdflib.Graph().parse(f, format='turtle', publicID=self.base + quote(f.name))
        self.was = {f: len(g) for f, g in self.g.items()}
        self.dirty = set()

    def value(self, s, p):
        return next((o for g in self.g.values() for o in g.objects(s, p)), None)

    def drop(self, s, p):
        for f, g in self.g.items():
            for o in list(g.objects(s, p)):
                g.remove((s, p, o)); self.dirty.add(f)
                if isinstance(o, BNode):
                    closure(g, o)

    def home(self, s):
        return next((f for f, g in self.g.items() if (s, LV2.port, None) in g), self.dir / 'manifest.ttl')

    def set(self, s, p, o, home=None):
        self.drop(s, p)
        self.add(s, p, o)

    def add(self, s, p, o):
        f = self.home(s)
        self.g[f].add((s, p, o)); self.dirty.add(f)

    def save(self):
        for f in self.dirty:
            g = self.g[f]
            if not len(g):
                f.unlink(); continue
            for n, u in (('lv2', LV2), ('doap', DOAP), ('modgui', GUI), ('mod', MOD)):
                g.bind(n, u, replace=True)
            f.write_text(g.serialize(format='turtle').replace('<' + self.base, '<'))
            if self.base in f.read_text():
                raise SystemExit(f'{f}: absolute paths left')


def tail(u):
    return re.split(r'[/#:]', str(u).rstrip('/'))[-1]


def licence_text(recipe, bundle, name, spdx, commit, url):
    out = [f'{name}\nLicence: {spdx}\nSource:  {url}\n         commit {commit}\nBuild recipe and changes: {REPO}\n']
    if recipe in UNVERSIONED:
        out.append('Upstream states "GPL" without a version, which lets anyone choose a version (GPL version 3,\nsection 14). This package is distributed under version 3.\n')
    if recipe == 'distrho-ports-v6':
        out.append('This plugin includes the JUCE library, used here under the GPL version 3.\n')
    if spdx == NONE:
        out.append("The author's own source files state no licence, and neither does DISTRHO-Ports, which publishes them.\n"
                   "The licence texts below are for JUCE and the port; they are not a statement by the plugin's author.\n")
    src = B / 'src' / ('tal-reverb' if recipe == 'distrho-ports-v6' else recipe)
    texts = [] if recipe in UNVERSIONED | {'distrho-ports-v6'} else [p for pat in ('*', 'trunk/*') for p in sorted(src.glob(pat)) if p.is_file() and re.match(r'(licen[sc]e|copying|unlicense|artwork-licen|authors|credits)', p.name, re.I)]
    if (T / 'new' / recipe).is_dir():      # a source tree of many plugins: the build picked the right one
        texts = [T / 'lv2' / bundle / 'LICENSE']
    if recipe == 'maim':
        texts += [src / 'lib' / c / 'COPYING' for c in ('lame', 'blade', 'opus')]
    if recipe == 'distrho-ports-v6':
        texts = [src / 'doc/GPL.txt', B / 'src/guitarix/trunk/COPYING']
        if spdx == 'MIT':
            texts.insert(0, T / 'licences/luftikus.txt')
    if (T / 'licences' / f'{recipe}.txt').exists():     # upstream has it in its source files only
        texts.append(T / 'licences' / f'{recipe}.txt')
    have = ' '.join(re.sub(r'\s+', ' ', p.read_text(errors='replace')) for p in texts)
    need = {'GPL-3': ('Version 3, 29 June 2007', B / 'src/caps-lv2/COPYING'), 'GPL-2': ('Version 2, June 1991', B / 'src/tap-lv2/COPYING')}.get(spdx[:5])
    if need and need[0] not in have:
        texts.append(need[1])
    if spdx == '0BSD' and not texts:
        texts = [B / 'src/fatfrog/LICENSE']
    if not texts:
        raise SystemExit(f'{recipe}: no licence text')
    for p in texts:
        out.append(f'\n{"=" * 78}\n{p.name}{" of " + p.parent.name if "/lib/" in str(p) else ""}\n{"=" * 78}\n\n' + p.read_text(errors='replace'))
    return '\n'.join(out)


def prepare(job):
    info, drawn, commit, url, up, places = job
    name, recipe = info['bundle'], info['recipe']
    stem = name[:-4]
    d = B / 'publish' / name
    shutil.copytree(T / 'lv2' / name, d)
    notes = []
    if recipe == 'aidadsp-lv2':
        shutil.rmtree(d / 'models')
    if recipe == 'mod-cabsim-ir-loader':
        (d / 'forward-audio_AliceInBones.wav').unlink()     # its maker states no licence
    # error messages name source files by their place on the build computer; same length, so nothing moves
    home = (str(Path.home()) + '/').encode()
    neutral = b'/' + b'build'.ljust(len(home) - 2, b'_')[:len(home) - 2] + b'/'
    for so in d.rglob('*.so'):
        raw = so.read_bytes()
        if home in raw:
            so.write_bytes(raw.replace(home, neutral))
    # --- graphics
    mine = {s['slug'] for s in info['drawn'].values()}
    foreign = [p for p in d.rglob('*') if p.suffix in IMAGES and p.is_file() and md5(p) not in up and not any(s in p.name for s in mine) and p.name != 'manual.html']
    shots, design = [p for p in foreign if re.match(r'(screenshot|thumb)', p.name, re.I)], []
    for p in foreign:
        if p in shots:
            continue
        own = [q for q in places.get(p.name, []) if stem.lower().replace('_', '').replace('-', '') in str(q.parent).lower().replace('_', '').replace('-', '')]
        if own:
            shutil.copy(own[0], p)
        else:
            design.append(p)
    t = Ttl(d)
    man = t.g[d / 'manifest.ttl']
    uris = sorted(s for s in set(man.subjects(RDF.type, LV2.Plugin)) if t.value(s, LV2.port) is not None)
    # plugins that are described but not in this bundle
    for f, g in t.g.items():
        for s in set(g.subjects(RDF.type, LV2.Plugin)) - set(uris):
            closure(g, s); t.dirty.add(f)
    plain = bool(design) or name in PLAIN
    for f in d.glob('modgui/*.css') if name == 'gx_timray.lv2' else []:
        f.write_text(re.sub(r'.*/resources/switches/grid\.png.*\n', '', f.read_text()))      # not in upstream's files
    # a list without choices is a dead switch in mod-ui
    for f, g in t.g.items():
        for port in list(g.subjects(LV2.portProperty, LV2.enumeration)):
            if g.value(port, LV2.scalePoint) is None and (float(g.value(port, LV2.minimum) or 0), float(g.value(port, LV2.maximum) or 1)) == (0, 1):
                g.remove((port, LV2.portProperty, LV2.enumeration)); g.remove((port, LV2.portProperty, LV2.integer))
                g.add((port, LV2.portProperty, LV2.toggled)); t.dirty.add(f)
    if plain:
        for u in uris:
            t.drop(u, GUI.gui)
        for f, g in t.g.items():
            for s, _, o in list(g.triples((None, RDFS.seeAlso, None))):
                if str(o).startswith(t.base) and re.search(r'modgui', str(o)):
                    g.remove((s, RDFS.seeAlso, o)); t.dirty.add(f)
        for f in [f for f in t.g if 'modgui' in f.name]:
            t.g.pop(f); t.dirty.discard(f); f.unlink()
        shutil.rmtree(d / 'modgui', ignore_errors=True)
    # --- metadata
    spdx = JUCE.get(stem, 'GPL-2.0-or-later' if 'drow' in stem else 'GPL-2.0-only') if recipe == 'distrho-ports-v6' else LICENCE[recipe]
    lic = Literal(spdx) if spdx == NONE else URIRef('http://spdx.org/licenses/' + spdx)
    versions = {(str(t.value(u, LV2.minorVersion)), str(t.value(u, LV2.microVersion))) for u in uris}
    title = SHOW.get(stem) or str(t.value(uris[0], DOAP.name))
    for u in uris:
        for p in {t.value(u, LV2.project)} - {None}:
            t.drop(p, DOAP.license)
        t.set(u, DOAP.license, lic)
        if len(versions) > 1 or versions & {('None', 'None'), ('0', '0')}:
            t.set(u, LV2.minorVersion, Literal(0)); t.set(u, LV2.microVersion, Literal(1))
        kinds = [str(o).split('#')[-1] for g in t.g.values() for o in g.objects(u, RDF.type)]
        for old in [k for k in kinds if k in ('EnvelopePlugin', 'gatePlugin') or (stem, k) == ('ThePilgrim', 'PhaserPlugin')]:     # not categories mod-ui knows; the Pilgrim is a filter
            for f, g in t.g.items():
                for ns in (LV2, MOD):
                    if (u, RDF.type, ns[old]) in g:
                        g.remove((u, RDF.type, ns[old])); t.dirty.add(f)
            kinds.remove(old)
            if not [k for k in kinds if k.endswith('Plugin') and k != 'Plugin']:
                new = {'gatePlugin': 'GatePlugin', 'PhaserPlugin': 'FilterPlugin'}.get(old, 'DynamicsPlugin')
                t.add(u, RDF.type, LV2[new]); kinds.append(new)
        want = CLASS.get(tail(u)) or CLASS.get(stem)
        if want and not [k for k in kinds if k.endswith('Plugin') and k != 'Plugin']:
            t.add(u, RDF.type, LV2[want + 'Plugin'])
        about = ' '.join(str(t.value(u, RDFS.comment) or '').split())
        if tail(u) in ABOUT and (len(about) < 10 or about.startswith('v0.')) or not about:
            t.set(u, RDFS.comment, Literal(ABOUT.get(tail(u)) or f'{t.value(u, DOAP.name)}, one of the modules of {title}.'))
        if t.value(u, MOD.brand) is None or t.value(u, MOD.label) is None:
            gui = t.value(u, GUI.gui)
            who = t.value(u, DOAP.maintainer) or t.value(u, DOAP.developer) or (t.value(t.value(u, LV2.project), DOAP.maintainer) if t.value(u, LV2.project) else None)
            brand = (gui is not None and t.value(gui, GUI.brand)) or BRANDS.get(recipe) or (who is not None and t.value(who, plugin.FOAF.name)) or commit[2].split('/')[0]
            label = (gui is not None and t.value(gui, GUI.label)) or t.value(u, DOAP.name)
            if t.value(u, MOD.brand) is None: t.add(u, MOD.brand, Literal(str(brand)))
            if t.value(u, MOD.label) is None: t.add(u, MOD.label, Literal(str(label)))
    if recipe == 'aidadsp-lv2':
        for f, g in t.g.items():
            for s, p, o in list(g):
                if 'deer%20ink' in str(o):
                    g.remove((s, p, o)); t.dirty.add(f)
    if recipe == 'mod-cabsim-ir-loader':
        t.drop(uris[0], STATE.state)        # named the recording left out above
        t.set(uris[0], RDFS.comment, Literal(CABSIM))
    t.save()
    if plain:
        basic_gui.bundle(d, str(t.value(uris[0], MOD.brand)))
    (d / 'LICENSE').write_text(licence_text(recipe, name, title, spdx, commit[1], url))
    # --- pictures for the plugin browser: ours, taken from the real thing
    html = pictures.find_html([str(PC.parent / 'Rock5cUnified'), str(PC.parent / 'LoopPad_Unified')])
    try:
        fx = plugin.read_bundle(str(d))
    except Exception as e:
        return name, None, f'READ {e}', plain
    g = Ttl(d)
    for e in fx if (plain or shots) else []:
        gui = g.value(URIRef(e['uri']), GUI.gui)
        want = [(k, g.value(gui, GUI[k])) for k in ('screenshot', 'thumbnail')]
        want = [(k, d / str(o)[len(g.base):]) for k, o in want if o is not None]
        if not plain and not any(p in shots or not p.exists() for _, p in want):
            continue
        with tempfile.TemporaryDirectory() as tmp:
            try:
                pictures.take(e, html, tmp)
            except Exception as x:
                notes.append(f'{e["uri"]}: {x}')
                continue
            from PIL import Image
            for k, p in want:
                im = Image.open(tmp + '/pedal.png')
                im.thumbnail((64, 64) if k == 'thumbnail' else (im.width // 2, im.height // 2), Image.LANCZOS)
                p.parent.mkdir(exist_ok=True)
                im.save(p, optimize=True)
    show = {}
    if len(fx) > 2:
        names = [e['name'] for e in fx]
        show = {'name': SHOW[stem], 'label': SHOW[stem], 'comment': f'A set of {len(fx)} plugins: ' + ', '.join(names) + '.'}
    return name, {'id': re.sub(r'[^A-Za-z0-9_-]', '-', stem).lower(), 'version': fx[0]['version'], 'uris': [e['uri'] for e in fx], 'show': show, 'licence': spdx}, notes, plain


STATE = rdflib.Namespace('http://lv2plug.in/ns/ext/state#')
CABSIM = ('A speaker cabinet simulator that loads an impulse response (IR) file. It is silent until you choose one in the pedal\'s settings: '
          'put your files in the "Speaker Cabinets IRs" folder first. It uses about the first 40 ms of the file and converts other sample '
          'rates to 48 kHz, so trim any silence at the start.')
BRANDS = {'airwindows': 'Airwindows', 'ams-lv2-labs': 'AMS', 'rkrlv2': 'Rakarrack', 'beatslash-lv2-labs': 'BeatSlash', 'deteriorate-lv2-labs': 'Deteriorate',
          'guitarix': 'Guitarix', 'artyfx': 'OpenAV', 'artyfx-labs': 'OpenAV', 'aether': "Dougal Stewart", 'dragonfly-reverb': 'Dragonfly'}


def finish(good, some):
    for sub in (B / 'packages', T / 'bundles'):
        if some:
            for n, r in good.items():
                shutil.rmtree(sub / (r['id'] if sub.name == 'packages' else n), ignore_errors=True)
            continue
        if sub.exists():
            sub.rename(B / f'{sub.name}.{int(sub.stat().st_mtime)}')
        sub.mkdir()
    for n, r in good.items():
        (B / 'packages' / r['id']).mkdir()
        with tarfile.open(B / 'packages' / r['id'] / f'{r["id"]}-aarch64.tar.gz', 'w:gz', compresslevel=1) as tar:
            tar.add(B / 'publish' / n, n)
        (T / 'bundles' / n).mkdir()
        for f in list((B / 'publish' / n).glob('*.ttl')) + [B / 'publish' / n / 'LICENSE']:
            shutil.copy(f, T / 'bundles' / n)
        s = {'dir': 'mod_ports', 'tarball_dir': 'build/packages/' + r['id'], 'bundle_dir': 'bundles/' + n, 'boards': ['pi4', 'rock5c'],
             'min_collection': 1, 'repo': REPO, 'published_ref': 'origin/main'}
        if r['show']:
            s['show'] = r['show']
        (PC / 'pedals' / (r['id'] + '.json')).write_text(json.dumps(s, indent=2) + '\n')


def main():
    pins = {}
    for l in (T / 'ports.list').read_text().splitlines():
        if l and l[0] != '#':
            r, u, c, up = l.split()[:4]; pins[r] = (u, c, up)
    up, places = upstream_files()
    out = B / 'publish'
    if out.exists():
        out.rename(B / f'publish.{int(out.stat().st_mtime)}')
    out.mkdir()
    only = sys.argv[1:]
    todo = [b for b in json.loads((B / 'bundles.json').read_text()) if not only or b['bundle'] in only]
    jobs = [(b, None, pins[b['recipe']], re.sub(r'\.git$', '', pins[b['recipe']][0]), up, places) for b in todo]
    with ProcessPoolExecutor(14) as ex:
        res = list(ex.map(prepare, jobs))
    bad = 0
    for n, r, notes, plain in res:
        if notes:
            bad += 1; print('PROBLEM', n, notes)
    ids = [r['id'] for _, r, *_ in res if r]
    assert len(set(ids)) == len(ids), 'ids collide'
    if not bad:
        was = json.loads((B / 'publish.json').read_text()) if only else {}
        (B / 'publish.json').write_text(json.dumps(was | {n: r for n, r, *_ in res if r}, indent=1))
        finish({n: r for n, r, *_ in res}, bool(only))
    print(len(res), 'bundles,', sum(len(r['uris']) for _, r, *_ in res if r), 'plugins,', sum(p for *_, p in res), 'given a plain pedal,', bad, 'with a problem')


if __name__ == '__main__':
    main()
