#!/usr/bin/env python3
"""Libraries of the open hardware projects in examples/ (oh_*): the footprints and symbols those projects use
that the libraries of ctrlBOARD do not have, with their 3D models.

    python3 tools/oh/oh_libraries.py <ctrlboard-cli> <sources> <examples> [models-cache]

<sources> holds the clones of the projects (layout in GROUPS below), <examples> the imported boards
(examples/stmbl, examples/drony). Footprints come from the projects' own .pretty folders, else from the
boards in their .kicad_pcb (turned back to 0°, a part on the bottom flipped back to the top); symbols from the
imported schematics. 3D models: the projects' own STEP files, and the STEP files of KiCad's standard models
(github.com/KiCad/kicad-packages3D), found by name (older names too) and fetched once into the models cache.
"""
import glob
import json
import os
import re
import subprocess
import sys
import tempfile
import urllib.request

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

KICAD_MODELS = 'https://raw.githubusercontent.com/KiCad/kicad-packages3D/master/'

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
    'stmbl:Pin_Header_Angled_1x04': 'PinHeader_1x04_P2.54mm_Horizontal', 'Socket_Strip_Straight_1x04': 'PinSocket_1x04_P2.54mm_Vertical',
    'Socket_Strip_Angled_2x06': 'PinSocket_2x06_P2.54mm_Horizontal', 'pinhead-1X03': 'PinHeader_1x03_P2.54mm_Vertical',
    'SMA_Standard': 'D_SMA', 'SMA_Handsoldering': 'D_SMA', 'do214ac': 'D_SMA', 'SOIC-8-N': 'SOIC-8_3.9x4.9mm_P1.27mm',
    'LED-0603': 'LED_0603_1608Metric', 'c_2220': 'C_2220_5650Metric', 'lqfp64_pad_mod': 'LQFP-64_10x10mm_P0.5mm',
}


# Parts no STEP file is found for, drawn as a body box with its pads (tools/ipm/gen3d, path in EPC_GEN3D):
# the height of the body in mm. The body is the footprint's outline on F.Fab.
GENERATED = {
    'Diodes_PowerDI3333-8': 0.8, 'PDFN-8L_L6.0-W5.0-P1.27': 1.0, 'JST_SM08B-SRSS-TB': 2.9,
    'CONN-SMD_SM06B-SRSS-TB-LF-SN': 2.9, 'CONN-SMD_SM03B-SRSS-TB-LF-SN-P': 2.9, 'CONN-SMD_4P-P1.00_SM04B-SRSS-TB-LF-SN': 2.9,
    'CONN-TH_SM08B-SRSS-TB-LF-SN': 2.9, 'IND-SMD_L1.6-W0.8_FTC160865SR47MBCA': 0.8, 'SMD_INDUCTOR_32x25': 2.0,
    'Crystal_SMD_0503_4Pads': 1.0, 'SOIC-7': 1.75, 'LED-0805-SIDE': 0.8, 'inductor_smd_8x5mm': 4.0, 'WSLP2726': 0.6,
    'Crystal_5x3mm': 1.0, 'TSSOP-56-PP': 1.1, 'D2PAK-7-GDS': 4.4, 'SOIC-8-W': 2.0, 'c_tant_B': 1.9,
}


def generated_model(content, height, target, gen3d):
    """A box on the footprint's F.Fab outline (or its pads' extent) and its SMD pads, as STEP."""
    xs, ys = [], []
    for m in re.finditer(r'\((?:fp_line|fp_rect)\s+\(start\s+(-?[\d.]+)\s+(-?[\d.]+)\)\s+\(end\s+(-?[\d.]+)\s+(-?[\d.]+)\)[^()]*(?:\([^()]*\)[^()]*)*?\(layer\s+"?F\.Fab"?\)', content):
        xs += [float(m.group(1)), float(m.group(3))]
        ys += [float(m.group(2)), float(m.group(4))]
    pads = [(float(m.group(1)), float(m.group(2)), float(m.group(4)), float(m.group(5)), m.group(3))
            for m in re.finditer(r'\(pad\s+"?[^"\s]*"?\s+(?:smd|thru_hole)\s+\w+\s+\(at\s+(-?[\d.]+)\s+(-?[\d.]+)(?:\s+(-?[\d.]+))?\)\s+\(size\s+([\d.]+)\s+([\d.]+)\)', content)]
    if not xs and pads:
        for x, y, w, h, a in pads:
            xs += [x - w / 2, x + w / 2]
            ys += [y - h / 2, y + h / 2]
    if not xs:
        return False
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    lines = [f'body {(x0 + x1) / 2:.4f} {(y0 + y1) / 2:.4f} {x1 - x0:.4f} {y1 - y0:.4f} 0.05 {height}',
             f'mark {x0 + 0.15 * (x1 - x0):.4f} {y0 + 0.15 * (y1 - y0):.4f} {min(0.3, 0.08 * (x1 - x0)):.3f} {height}']
    for x, y, w, h, a in pads:
        if a and abs(float(a)) % 180 == 90:
            w, h = h, w
        lines.append(f'pin {x:.4f} {y:.4f} {w * 0.9:.4f} {h * 0.9:.4f} 0 0.05')
    spec = target + '.gen'
    with open(spec, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    subprocess.run([gen3d, spec, target, os.path.basename(target)[:-5]], stdout=subprocess.DEVNULL, check=True)
    return os.path.exists(target)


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
    gen3d = os.environ.get('EPC_GEN3D', os.path.join(HERE, '..', 'ipm', 'gen3d'))
    cache = sys.argv[4] if len(sys.argv) > 4 else os.path.join(tempfile.gettempdir(), 'kicad-models')
    os.makedirs(cache, exist_ok=True)
    # The names of KiCad's standard models: kicad-packages3D-files.txt beside this script (git ls-tree of the
    # repository, .step files only).
    index = {}
    for line in open(os.path.join(HERE, 'kicad-packages3D-files.txt')):
        line = line.strip()
        index.setdefault(os.path.splitext(os.path.basename(line))[0].lower(), line)
    repo = os.path.join(HERE, '..', '..')
    have_fp, have_sym = library_names([os.path.join(repo, 'libraries')], 'oh_')
    taken_fp, taken_sym = set(), set()
    for name, (source, licence, projects) in GROUPS.items():
        with tempfile.TemporaryDirectory() as work:
            mods, steps = os.path.join(work, 'mods'), os.path.join(work, 'steps')
            os.makedirs(mods)
            os.makedirs(steps)
            symbols, used, wrote = {}, set(), {}
            for board, pcb, folders in projects:
                data = json.load(open(os.path.join(examples, board)))
                used |= {f['name'] for f in data['footprints'] if f.get('name')}
                board_symbols(data['schematic'], symbols)
                # The projects' own footprints and 3D models.
                pretty = {}
                for folder in folders:
                    for mod in glob.glob(os.path.join(sources, folder, '**', '*.pretty', '*.kicad_mod'), recursive=True):
                        pretty.setdefault(os.path.basename(mod)[:-len('.kicad_mod')], mod)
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
                for fp in used:
                    if not fp or fp in have_fp or fp in taken_fp or fp in wrote:
                        continue
                    if fp in pretty:
                        content = open(pretty[fp], encoding='utf-8', errors='replace').read()
                    elif fp in instances:
                        content = instances[fp][0]
                    else:
                        continue
                    wrote[fp] = content
            for fp, content in wrote.items():
                # Its 3D model: a STEP file of the project by the name the footprint gives (a .wrl's STEP
                # twin), else KiCad's standard model by that name, by the footprint's name, or by their newer names.
                named = [os.path.splitext(os.path.basename(p))[0] for p in model_files(content)]
                step = next((os.path.join(steps, n + e) for n in named + [fp] for e in ('.step', '.stp', '.STEP')
                             if os.path.exists(os.path.join(steps, n + e))), None)
                if not step:
                    step = find_standard([c for n in named + [fp] for c in candidates(n)], index, cache)
                    if step and not os.path.exists(os.path.join(steps, os.path.basename(step))):
                        os.symlink(step, os.path.join(steps, os.path.basename(step)))
                if not step and fp in GENERATED and gen3d and os.path.exists(gen3d):
                    target = os.path.join(steps, re.sub(r'[^\w.+-]', '_', fp) + '_box.step')
                    if generated_model(content, GENERATED[fp], target, gen3d):
                        step = target
                if step:
                    found = os.path.basename(step)
                    if named:
                        content = re.sub(r'(\(model\s+)"?[^"\s()]+"?', lambda m: m.group(1) + json.dumps(found), content, count=1)
                    else:
                        content = content.rstrip().rstrip(')') + f'\n  (model {json.dumps(found)} (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))\n)\n'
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
    return 0


if __name__ == '__main__':
    sys.exit(main())
