#!/usr/bin/env python3
"""Libraries of the open hardware projects in examples/ (oh_*): the footprints and symbols those projects use
that the libraries of ctrlBOARD do not have, with their 3D models.

    KICAD_FOOTPRINTS=<kicad-footprints checkout> python3 tools/oh/oh_libraries.py <ctrlboard-cli> <sources> <examples> [models-cache]

<sources> holds the clones of the projects (layout in GROUPS below), <examples> the imported boards
(examples/stmbl, examples/drony). Footprints come from the projects' own .pretty folders, else from the
boards in their .kicad_pcb (turned back to 0°, a part on the bottom flipped back to the top); symbols from the
imported schematics. 3D models: the projects' own STEP files, and the original STEP files of KiCad's standard
models (KiCad 10), found by name (older names too) or by a standard footprint with the same pads, placed on the
footprint like on that one, and fetched once into the models cache.
"""
import glob
import json
import os
import re
import subprocess
import sys
import tempfile
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kicad_match  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))


def write_library(lib, path):
    """In the program's own layout: one line for each footprint and each symbol."""
    item = lambda x: json.dumps(x, ensure_ascii=False, sort_keys=True, separators=(',', ':'))
    with open(path, 'w', encoding='utf-8') as out:
        out.write('{\n "format": "ctrlboard-library",\n "version": 1,\n "units": "nm",\n "footprints": [\n')
        out.write(',\n'.join('  ' + item(f) for f in lib['footprints']))
        out.write('\n ],\n "symbols": [\n')
        out.write(',\n'.join('  ' + item(s) for s in lib['symbols']))
        out.write('\n ]\n}\n')

# KiCad 10 standard 3D models (kicad-packages3D 10.0.0, mirrored on GitHub by deepin-community).
KICAD_MODELS = 'https://raw.githubusercontent.com/deepin-community/kicad-packages3d/53e881c42ba93fdd041b9d1e5dc495a0f5214457/'

# library: (source note, license, [(board in examples, KiCad board, [project folders with .pretty / 3D])])
GROUPS = {
    'oh_STMBL': ('STMBL servo drive, github.com/rene-dev/stmbl and the fork github.com/jstjst/stmbl', 'GPL-3.0', [
        ('stmbl/stmbl-4.0.ctrlboard', 'stmbl/src/hw/kicad/v4.0/stmbl_4.0.kicad_pcb', ['stmbl/src/hw/kicad']),
        ('stmbl/stmbl-5.0-jstjst.ctrlboard', 'stmbl/fork/hw/kicad/v5.0/stmbl_5.0.kicad_pcb', ['stmbl/fork/hw/kicad']),
    ]),
    'oh_OpenDrone': ('OpenESC-20x20, OpenESC-30x30 and OpenFC-Lite, github.com/incutec-hw', 'CERN-OHL-S-2.0', [
        ('drony/openesc-20x20.ctrlboard', 'drone/OpenESC_20X20/hardware/4in1-mini.kicad_pcb', ['drone/OpenESC_20X20/hardware']),
        ('drony/openesc-30x30.ctrlboard', 'drone/OpenESC-30x30/hardware/4in1.kicad_pcb', ['drone/OpenESC-30x30/hardware']),
        ('drony/openfc-lite.ctrlboard', 'drone/OpenFC-Lite/hardware/OpenFC.kicad_pcb', ['drone/OpenFC-Lite/hardware']),
    ]),
    'oh_VESC': ('VESC 4.12, github.com/vedderb/bldc-hardware', 'CC-BY-SA-4.0', [
        ('drony/vesc-4.12.ctrlboard', 'drone/bldc-hardware/design/BLDC_4.kicad_pcb', ['drone/bldc-hardware/design']),
    ]),
    'oh_HADES': ('HADES FCS, github.com/pms67/HadesFCS', 'BSD-3-Clause', [
        ('drony/hades.ctrlboard', 'drone/HadesFCS/Hardware/Hades/Hades.kicad_pcb', ['drone/HadesFCS/Hardware/Hades']),
    ]),
}


# --- s-expressions, as text -------------------------------------------------------------------------------

def spans(text, heads):
    """(start, end) of the nodes at the top of the board (depth 1) whose head is one of `heads`."""
    out, depth, i, n = [], 0, 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            i += 1
            while i < n and text[i] != '"':
                i += 2 if text[i] == '\\' else 1
        elif c == '(':
            depth += 1
            if depth == 2:
                m = re.match(r'\(\s*([^\s()]+)', text[i:i + 40])
                if m and m.group(1) in heads:
                    start, d, j = i, 0, i
                    while j < n:
                        if text[j] == '"':
                            j += 1
                            while j < n and text[j] != '"':
                                j += 2 if text[j] == '\\' else 1
                        elif text[j] == '(':
                            d += 1
                        elif text[j] == ')':
                            d -= 1
                            if d == 0:
                                break
                        j += 1
                    out.append((start, j + 1))
                    i, depth = j + 1, 1
                    continue
        elif c == ')':
            depth -= 1
        i += 1
    return out


def footprint_name(node):
    m = re.match(r'\(\s*(?:footprint|module)\s+("(?:[^"\\]|\\.)*"|[^\s()]+)', node)
    name = m.group(1).strip('"') if m else ''
    return name.split(':')[-1]


def to_library(node):
    """A footprint of a board as a footprint of a library: at the origin, turned to 0°, on the top."""
    head = re.match(r'\(\s*(?:footprint|module)\s+("(?:[^"\\]|\\.)*"|[^\s()]+)', node)
    # Its own (at x y [angle]): the first (at ...) at the depth of the footprint.
    depth, i, own = 0, 0, None
    while i < len(node):
        if node[i] == '"':
            i += 1
            while i < len(node) and node[i] != '"':
                i += 2 if node[i] == '\\' else 1
        elif node[i] == '(':
            depth += 1
            if depth == 2 and node.startswith('(at ', i):
                end = node.index(')', i)
                own = (i, end + 1, node[i + 4:end].split())
                break
        elif node[i] == ')':
            depth -= 1
        i += 1
    turn = float(own[2][2]) if own and len(own[2]) > 2 else 0.0
    back = re.search(r'\(layer\s+"?B\.Cu"?\)', node[:400]) is not None
    body = node[:own[0]] + '(at 0 0)' + node[own[1]:] if own else node

    # Pads and texts carry the angle of the board: take the footprint's own away.
    def unturn(m):
        x, y = m.group(1), m.group(2)
        a = float(m.group(3)) if m.group(3) else 0.0
        a = (a - turn) % 360
        return f'(at {x} {y}' + (f' {a:g}' if abs(a) > 1e-9 else '') + ')'
    body = re.sub(r'\(at\s+(-?[\d.]+)\s+(-?[\d.]+)(?:\s+(-?[\d.]+))?\)', unturn, body)
    if back:
        # A part on the bottom is stored mirrored top to bottom, its layers on the back: turn it back over.
        body = re.sub(r'\((at|start|end|center|mid|xy)\s+(-?[\d.]+)\s+(-?[\d.]+)',
                      lambda m: f'({m.group(1)} {m.group(2)} {-float(m.group(3)):g}', body)
        body = re.sub(r'\(at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)', lambda m: f'(at {m.group(1)} {m.group(2)} {(-float(m.group(3))) % 360:g})', body)
        swap = {'F.': 'B.', 'B.': 'F.'}
        body = re.sub(r'\b([FB])\.(Cu|SilkS|Silkscreen|Mask|Paste|Fab|CrtYd|Courtyard|Adhes|Adhesive)\b',
                      lambda m: swap[m.group(1) + '.'] + m.group(2), body)
        body = re.sub(r'\s*\(justify[^()]*mirror[^()]*\)', '', body)
    body = re.sub(r'\(tstamp [^)]*\)|\(uuid [^)]*\)', '', body)
    name = footprint_name(node)
    body = body.replace(head.group(0), ('(footprint ' if node.lstrip().startswith('(footprint') else '(module ') + json.dumps(name), 1)
    return body, back


def model_files(node):
    return re.findall(r'\(model\s+"?([^"\s()]+)', node)


METRIC = {'0201': '0603', '0402': '1005', '0603': '1608', '0805': '2012', '1206': '3216', '1210': '3225',
          '1808': '4520', '1812': '4532', '2010': '5025', '2512': '6332'}


# Footprints of the projects drawn like a part of KiCad's standard library under an older or their own name
# (the same pads and origin): the standard model's name.
SAME_AS = {
    'Pin_Header_Straight_1x04': 'PinHeader_1x04_P2.54mm_Vertical', 'Pin_Header_Angled_1x02': 'PinHeader_1x02_P2.54mm_Horizontal',
    'stmbl:Pin_Header_Angled_1x04': 'PinHeader_1x04_P2.54mm_Horizontal', 'Pin_Header_Angled_1x04': 'PinHeader_1x04_P2.54mm_Horizontal', 'Socket_Strip_Straight_1x04': 'PinSocket_1x04_P2.54mm_Vertical',
    'Socket_Strip_Angled_2x06': 'PinSocket_2x06_P2.54mm_Horizontal', 'pinhead-1X03': 'PinHeader_1x03_P2.54mm_Vertical',
    'SMA_Standard': 'D_SMA', 'SMA_Handsoldering': 'D_SMA', 'do214ac': 'D_SMA', 'SOIC-8-N': 'SOIC-8_3.9x4.9mm_P1.27mm',
    'LED-0603': 'LED_0603_1608Metric', 'c_2220': 'C_2220_5650Metric', 'lqfp64_pad_mod': 'LQFP-64_10x10mm_P0.5mm',
}


def model_span(content):
    m = re.search(r'\(model\s', content)
    if not m:
        return None
    d, j = 0, m.start()
    while j < len(content):
        if content[j] == '"':
            j = content.index('"', j + 1)
        elif content[j] == '(':
            d += 1
        elif content[j] == ')':
            d -= 1
            if d == 0:
                return m.start(), j + 1
        j += 1
    return None


def same_pads(a, b):
    """True when two footprints have the same pads by name and place (within 0.05 mm)."""
    pa = sorted((p[0], round(p[1], 1), round(p[2], 1)) for p in kicad_match.pads(a))
    pb = sorted((p[0], round(p[1], 1), round(p[2], 1)) for p in kicad_match.pads(b))
    return pa == pb


def keep_place(content):
    """Offset (mm), turn about z and scale the footprint gives its model. A model of KiCad 4/5 placed with
    (at) in inches sits at the origin; the scale 0.3937 of an inch-based .wrl is 1 for a STEP file."""
    model = kicad_match.model_of(content)
    if not model:
        return (0.0, 0.0, 0.0), 0.0
    span = model_span(content)
    node = content[span[0]:span[1]] if span else ''
    scale = re.search(r'\(scale\s+\(xyz\s+(-?[\d.e+-]+)\s+(-?[\d.e+-]+)\s+(-?[\d.e+-]+)\s*\)', node)
    scale = tuple(float(v) for v in scale.groups()) if scale else (1.0, 1.0, 1.0)
    if all(abs(v - 0.3937) < 0.001 for v in scale):
        scale = (1.0, 1.0, 1.0)
    offset = (0.0, 0.0, 0.0) if re.search(r'\(at\s', node) else model[1]
    return offset, model[2][2], scale


def set_model(content, name, place):
    """The footprint with one 3D model: the STEP file `name`; place None keeps the footprint's own placement
    (the project's own model), else (offset xyz, turn about z[, scale xyz])."""
    span = model_span(content)
    if place is None and span:
        node = content[span[0]:span[1]]
        node = re.sub(r'(\(model\s+)"?[^"\s()]+"?', lambda m: m.group(1) + json.dumps(name), node, count=1)
        return content[:span[0]] + node + content[span[1]:]
    (x, y, z), r, *scale = place or ((0.0, 0.0, 0.0), 0.0)
    sx, sy, sz = scale[0] if scale else (1.0, 1.0, 1.0)
    node = (f'(model {json.dumps(name)} (offset (xyz {x:g} {y:g} {z:g})) (scale (xyz {sx:g} {sy:g} {sz:g})) '
            f'(rotate (xyz 0 0 {r % 360:g})))')
    # Remove every model the footprint has, then add the one.
    while span:
        content = content[:span[0]] + content[span[1]:]
        span = model_span(content)
    return content.rstrip().rstrip(')') + '\n  ' + node + '\n)\n'


# Footprints of the projects matched by their pads to a standard footprint of these families only (a pad
# pattern alone fits parts of many kinds): part of the project footprint's name (lower case) → name starts.
FAMILIES = (
    (('led',), ('LED_',)), (('crystal', 'xtal'), ('Crystal_SMD_',)), (('inductor', 'ind-smd'), ('L_',)),
    (('c_tant', 'tant'), ('CP_EIA',)), (('c_radial',), ('CP_Radial', 'C_Radial')), (('c_2220',), ('C_2220',)),
    (('soic', 'so-8'), ('SOIC-', 'SO-')), (('sot65p280', 'sot95p280', 'sot-23'), ('SOT-23', 'TSOT-23')),
    (('tssop',), ('HTSSOP', 'TSSOP'), 0.4), (('d2pak-7', 'to-263-7'), ('TO-263-7_TabPin4', 'TO-263-7'), 1.0), (('d2pak', 'to-263'), ('TO-263',), 1.0), (('picoblade', '53048'), ('Molex_PicoBlade',)),
    (('-ph-', 'b4b-ph', 'b7b-ph'), ('JST_PH_',)), (('sm0', 'srss'), ('JST_SH_',)),
    (('rm3.5', 'rm5.08'), ('TerminalBlock_',)), (('micro_jst',), ('JST_PH_', 'JST_ZH_')), (('rj45',), ('RJ45_',)),
    (('usb_micro', 'usb-ux60'), ('USB_Micro-B',)), (('tssop-56-pp',), ('HTSSOP-56', 'TSSOP-56'), 0.4), (('powerdi', 'pdfn', 'dfn'), ('Diodes_PowerDI', 'PDFN', 'DFN', 'TDSON')),
)


def hints(fp):
    """Name starts of the standard footprints a project footprint may be matched to by its pads, and how far
    (mm) a pad may lie from its match: further for a family whose makers draw their own land patterns."""
    n = fp.lower()
    for keys, out, *tolerance in FAMILIES:
        if any(k in n for k in keys):
            return out, (tolerance[0] if tolerance else 0.25)
    return (), 0.25


def candidates(name):
    """Names a model of KiCad's standard library may have for an older footprint or model name."""
    out = [name] + ([SAME_AS[name]] if name in SAME_AS else [])
    n = name.replace('_Pitch', '_P').replace('_HandSoldering', '').replace('_Handsoldering', '')
    out.append(n)
    m = re.match(r'^(C|R|L|LED|D|CP_Elec|Fuse)_(\d{4})$', n)
    if m and m.group(2) in METRIC:
        out.append(f'{m.group(1)}_{m.group(2)}_{METRIC[m.group(2)]}Metric')
    m = re.match(r'^SMD-(\d{4})', n)
    if m and m.group(1) in METRIC:
        out.append(f'C_{m.group(1)}_{METRIC[m.group(1)]}Metric')
    return out


def find_standard(names, index, cache):
    """The STEP file of KiCad's standard models (kicad-packages3D) for the first of the names it has; fetched
    once into the cache."""
    for name in names:
        path = index.get(name.lower())
        if not path:
            continue
        target = os.path.join(cache, os.path.basename(path))
        if os.path.exists(target):
            return target
        try:
            with urllib.request.urlopen(KICAD_MODELS + path, timeout=60) as r:
                data = r.read()
            with open(target, 'wb') as f:
                f.write(data)
            return target
        except Exception:
            continue
    return None


def library_names(roots, skip):
    footprints, symbols = set(), set()
    for root in roots:
        for f in glob.glob(os.path.join(root, '**', '*.ctrllib'), recursive=True):
            if os.path.basename(f).startswith(skip):
                continue
            lib = json.load(open(f))
            footprints |= {x['name'] for x in lib.get('footprints', [])}
            symbols |= {x['name'] for x in lib.get('symbols', [])}
    return footprints, symbols


def board_symbols(schematic, out):
    for s in schematic.get('symbols', []):
        d = s.get('symbol')
        if d and d.get('name'):
            out.setdefault(d['name'], d)
    for sheet in schematic.get('sheets', []):
        board_symbols(sheet.get('schematic', sheet), out)


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    cli, sources, examples = sys.argv[1:4]
    footprints = os.environ.get('KICAD_FOOTPRINTS')
    if not footprints or not os.path.isdir(footprints):
        print('KICAD_FOOTPRINTS: a checkout of KiCad 10 footprints (e.g. github.com/deepin-community/kicad-footprints)')
        return 2
    cache = sys.argv[4] if len(sys.argv) > 4 else os.path.join(tempfile.gettempdir(), 'kicad-models')
    os.makedirs(cache, exist_ok=True)
    # The names of KiCad's standard models: kicad-packages3D-files.txt beside this script (git ls-tree of the
    # repository, .step files only).
    index = {}
    for line in open(os.path.join(HERE, 'kicad-packages3D-files.txt')):
        line = line.strip()
        index.setdefault(os.path.splitext(os.path.basename(line))[0].lower(), line)
    matcher = kicad_match.Index(footprints, set(index))
    matched = {}
    repo = os.path.join(HERE, '..', '..')
    have_fp, have_sym = library_names([os.path.join(repo, 'libraries')], 'oh_')
    taken_fp, taken_sym = set(), set()
    for name, (source, licence, projects) in GROUPS.items():
        with tempfile.TemporaryDirectory() as work:
            mods, steps = os.path.join(work, 'mods'), os.path.join(work, 'steps')
            os.makedirs(mods)
            os.makedirs(steps)
            symbols, used, wrote = {}, set(), {}
            # Every drawing of a footprint in the projects (several libraries, the boards): to find the one
            # that places a STEP file the footprint chosen does not name (a .wrl in an older copy).
            others, placed_in = {}, {}
            for board, pcb, folders in projects:
                data = json.load(open(os.path.join(examples, board)))
                used |= {f['name'] for f in data['footprints'] if f.get('name')}
                board_symbols(data['schematic'], symbols)
                # The projects' own footprints and 3D models.
                pretty = {}
                for folder in folders:
                    for mod in glob.glob(os.path.join(sources, folder, '**', '*.pretty', '*.kicad_mod'), recursive=True):
                        pretty.setdefault(os.path.basename(mod)[:-len('.kicad_mod')], mod)
                        others.setdefault(os.path.basename(mod)[:-len('.kicad_mod')], []).append(mod)
                    for step in glob.glob(os.path.join(sources, folder, '**', '*.st*p'), recursive=True):
                        if step.lower().endswith(('.step', '.stp')):
                            target = os.path.join(steps, os.path.basename(step))
                            if not os.path.exists(target):
                                os.symlink(os.path.abspath(step), target)
                text = open(os.path.join(sources, pcb), encoding='utf-8', errors='replace').read()
                instances = {}
                for a, b in spans(text, ('footprint', 'module')):
                    node = text[a:b]
                    fp = footprint_name(node)
                    lib_node, back = to_library(node)
                    if fp not in instances or (instances[fp][1] and not back):
                        instances[fp] = (lib_node, back)
                    placed_in.setdefault(fp, []).append(lib_node)
                for fp in used:
                    if not fp or fp in have_fp or fp in taken_fp or fp in wrote:
                        continue
                    content = None
                    if fp in pretty:
                        content = open(pretty[fp], encoding='utf-8', errors='replace').read()
                        # A project may keep several footprints of one name (a breakout board's own library):
                        # the one the board was drawn with is the one whose pads it has.
                        if fp in instances and not same_pads(content, instances[fp][0]):
                            content = None
                    if content is None and fp in instances:
                        content = instances[fp][0]
                    if content is None:
                        continue
                    wrote[fp] = content
            for fp, content in wrote.items():
                # Its 3D model: a STEP file of the project by the name the footprint gives (a .wrl's STEP
                # twin), else KiCad's standard model by that name, by the footprint's name, or by their newer
                # names, else the model of a standard footprint with the same pads, placed like on it.
                named = [os.path.splitext(os.path.basename(p))[0] for p in model_files(content)]
                step = next((os.path.join(steps, n + e) for n in named + [fp] for e in ('.step', '.stp', '.STEP')
                             if os.path.exists(os.path.join(steps, n + e))), None)
                place = None
                if step and os.path.splitext(os.path.basename(step))[0] not in named:
                    # A STEP file of the project the footprint does not name: placed as by a drawing of the
                    # footprint that does (or at the origin): the .wrl's placement is for the .wrl.
                    place = ((0.0, 0.0, 0.0), 0.0)
                    texts = [open(m, encoding='utf-8', errors='replace').read() for m in others.get(fp, [])]
                    for text in texts + placed_in.get(fp, []):
                        if os.path.basename(step) in [os.path.basename(m) for m in model_files(text)] and same_pads(text, content):
                            place = keep_place(text)
                            break
                if not step:
                    step = find_standard([c for n in named + [fp] for c in candidates(n)], index, cache)
                    if step:
                        # Placed by the pads of KiCad's footprint of that name, when it has the same pads
                        # (an older footprint of the same part may lie turned).
                        hit = matcher.match(content, (os.path.splitext(os.path.basename(step))[0],), tolerance=0.4,
                                            loose=True)
                        # Without a fit, as on KiCad's footprint: an old footprint's placement was made for
                        # another model file (a .wrl turned or scaled its own way).
                        if hit:
                            place = (hit[3], hit[2])
                        elif os.path.splitext(os.path.basename(step))[0].lower() in [n.lower() for n in named]:
                            # The footprint names this very model: as it places it (some projects scale a near
                            # model to fit their part).
                            place = keep_place(content)
                        else:
                            place = ((0.0, 0.0, 0.0), 0.0)
                if not step:
                    family, tolerance = hints(fp)
                    hit = matcher.match(content, family, tolerance)
                    if hit:
                        step = find_standard([os.path.splitext(hit[1])[0]], index, cache)
                        if step:
                            place = (hit[3], hit[2])
                            matched[fp] = hit[0]
                if step and not os.path.exists(os.path.join(steps, os.path.basename(step))):
                    os.symlink(step, os.path.join(steps, os.path.basename(step)))
                if step:
                    content = set_model(content, os.path.basename(step), place)
                safe = re.sub(r'[^\w.+-]', '_', fp)
                with open(os.path.join(mods, safe + '.kicad_mod'), 'w', encoding='utf-8') as f:
                    f.write(content)
            raw = os.path.join(work, 'raw.ctrllib')
            subprocess.run([cli, 'convert-kicad', mods, '--models', steps, '-o', raw], check=True, stdout=subprocess.DEVNULL)
            lib = json.load(open(raw))
            for f in lib['footprints']:
                f.setdefault('fields', {}).update({'source': source, 'license': licence})
            picked = []
            for sym_name, sym in sorted(symbols.items()):
                if sym.get('power') or sym_name in have_sym or sym_name.split(':')[-1] in have_sym or sym_name in taken_sym:
                    continue
                sym = dict(sym)
                sym['fields'] = dict(sym.get('fields', {}))
                sym['fields'].update({'source': source, 'license': licence})
                picked.append(sym)
            lib['symbols'] = picked
            out = os.path.join(repo, 'libraries', 'ctrlLIBRARY', name + '.ctrllib')
            write_library(lib, out)
            models = raw[:-len('.ctrllib')] + '.ctrlmodels'
            if os.path.exists(models):
                import shutil
                shutil.copy(models, out[:-len('.ctrllib')] + '.ctrlmodels')
            with_model = sum(1 for f in lib['footprints'] if f.get('model'))
            taken_fp |= {f['name'] for f in lib['footprints']}
            taken_sym |= {s['name'] for s in picked}
            print(f'{name}: footprints {len(lib["footprints"])} (3D {with_model}), symbols {len(picked)}')
    for fp, std in sorted(matched.items()):
        print(f'  {fp}: 3D model of {std}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
