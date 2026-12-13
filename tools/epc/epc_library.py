#!/usr/bin/env python3
"""EPC eGaN FETs and ICs as the ctrlBOARD library fab_EPC.

EPC gives its parts for Altium (EPC_<year>_<quarter>.PcbLib / .SchLib, the newest), for KiCad (an older
release) and as STEP models; the parameters, the datasheets and the simulation models (PSpice, TSpice,
LTspice, Spectre, thermal models, PLECS) are on its web pages. This script puts them together:

  python3 tools/epc/epc_library.py <ctrlboard-cli> <downloads> [<output.ctrllib>]

<downloads> holds what was taken from epc-co.com (see README.md):
  altium/   the Altium library (PcbLib and SchLib)
  kicad/    the KiCad library (KiFootprints, KiSymbols, Ki3DModels)
  STEP/     STEP models of the device-models page and the product pages
  models/   spice-files/PSPICE, TSPICE, LTSPICE, spectre-files, models/thermal, models/plecs
  info.json, models.json   the product pages: parameters, datasheet, links of the models (else the
                            copies epc_web.json and epc_models.json beside this script are used)

The footprints and symbols come from the Altium library where it has them (the newest land patterns,
solder-mask-defined pads with the openings EPC draws), else from KiCad. Every part gets its parameters,
the links of its datasheet, product page and models, the PSpice model itself for simulation (fields
spice_lib, spice_model, spice_pins, spice_dialect), the thermal resistances and Foster networks of its
thermal model, and EPC's assembly and design notes.
"""
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
BASE = 'https://epc-co.com'
ASSEMBLY = 'https://epc-co.com/epc/portals/0/epc/documents/product-training/Appnote_GaNassembly.pdf'
DESIGN = 'https://epc-co.com/epc/portals/0/epc/documents/product-training/Using_GaN_r4.pdf'
ASSEMBLY_NOTE = ('Solder-mask-defined pads (mask openings smaller than the copper, as drawn); laser-cut stainless '
                 'stencil 100 um; SAC305 paste type 3 or 4; ENIG finish, no HASL; clean the flux, underfill where '
                 'moisture is expected (EPC assembly note)')
DESIGN_NOTE = ('Gate drive 5 V (+-0.25 V), VGS max +6 V / -4 V; driver pull-up/pull-down 1-3 ohm; dead time <= 20 ns; '
               'keep gate and power loops apart and short, return path on the first inner layer (EPC: Using GaN)')


# Parts that are in neither of EPC's libraries but have the die, land pattern and pad numbers of one that is
# (checked against their datasheets: size, pitch, which pad is gate, drain and source): the symbol of that
# part, with the pins some of them name otherwise.
SAME_AS = {
    'EPC7001': ('EPC2015C', {}), 'EPC7004': ('EPC2001C', {}),          # LGA 4.1 x 1.6, D0188
    'EPC7002': ('EPC2014C', {}), 'EPC7003': ('EPC2007C', {}),          # LGA 1.7 x 1.1, D0199
    'EPC7007': ('EPC2010C', {}),                                       # LGA 3.6 x 1.6, D0309
    'EPC7014': ('EPC2036', {}),                                        # BGA 0.9 x 0.9, D0353
    'EPC7018': ('EPC2024', {}), 'EPC7019': ('EPC2024', {}),            # LGA 6.05 x 2.3, D0232
    'EPC7020': ('EPC2034C', {}), 'EPC2934C': ('EPC2034C', {}),         # BGA 4.6 x 2.6, D0386
    'EPC23108': ('EPC23102', {}), 'EPC23110': ('EPC23102', {}),        # QFN 3.5 x 5, D0727
    'EPC23109': ('EPC23102', {'1': 'PWM', '2': 'EN'}), 'EPC23111': ('EPC23102', {'1': 'PWM', '2': 'EN'}),
    'EPC2901C_55': ('EPC2001C', {}), 'EPC29215_55': ('EPC2215', {}),   # the same dies with 95Pb/5Sn solder
}

# Bare dies with copper pillars (EPC2090, EPC2091, EPC2092): for hybrid circuits and modules, not for a board
# (their datasheets say so). From the datasheet's solder bump view: columns of bumps from the left, each from
# the bottom, numbered on; the pad is the bump, the land pattern mirrors the bump view top to bottom.
def _die(size, bump, columns, gate=(1,)):
    pads, k = [], 1
    for x, ys in columns:
        for y in ys:
            pads.append((k, x / 1000, y / 1000))
            k += 1
    return dict(size=size, bump=bump, pads=pads, gate=gate)

_odd = lambda first, step, n: [first + step * i for i in range(n)]
DIES = {
    'EPC2090': _die((2.30, 1.45), (0.150, 0.180),
                    [(-997.5 + 285 * c, ([-560, 0, 280, 560] if c == 0 else _odd(-560, 280, 5)) if c % 2 == 0 else _odd(-420, 280, 4))
                     for c in range(8)]),
    'EPC2092': _die((3.725, 1.45), (0.150, 0.180),
                    [(-1710 + 285 * c, ([-560, 0, 280, 560] if c == 0 else _odd(-560, 280, 5)) if c % 2 == 0 else _odd(-420, 280, 4))
                     for c in range(13)]),
    'EPC2091': _die((3.23, 2.88), (0.150, 0.150),
                    [(-1425 + 285 * c, ([-1125] + _odd(-625, 250, 8) if c == 0 else _odd(-1125, 250, 10)) if c % 2 == 0 else _odd(-1250, 250, 11))
                     for c in range(11)]),
}
DIE_DRAIN = {  # which bumps are drain (the rest but the gate are source), as the datasheets list them
    'EPC2090': [(5, 8), (14, 17), (23, 26), (32, 35)],
    'EPC2091': [(10, 20), (31, 41), (52, 62), (73, 83), (94, 104)],
    'EPC2092': [(5, 8), (14, 17), (23, 26), (32, 35), (41, 44), (50, 53)],
}

# EPC33110 (3-phase ePower Stage, QFN 6 x 6.5 x 0.65 mm): the pads traced from the recommended land pattern of
# its datasheet (EPC33110_land.json, mm, y up), the pins from its pinout table.
EPC33110_PINS = {1: 'VDD2', 2: 'VIN', 3: 'SD/STB', 4: 'VDRV', 5: 'HSIN3', 6: 'LSIN3', 7: 'VDD3', 8: 'GND', 9: 'SW3', 10: 'VBOOT3',
                 11: 'SW2', 12: 'VBOOT2', 13: 'SW1', 14: 'VBOOT1', 15: 'HSIN1', 16: 'LSIN1', 17: 'VDD1', 18: 'HSIN2', 19: 'LSIN2',
                 20: 'VIN', 21: 'GND'}
# uP1966E (uPI Semiconductor, sold by EPC): dual GaN gate driver in WLCSP 1.6 x 1.6, 12 balls at 0.4 mm. Top
# view from the layout example of its datasheet: row D at the top, A at the bottom, column 4 at the left.
UP1966E_PINS = {'A1': 'LGL', 'A2': 'GND', 'A3': 'VCC', 'A4': 'LI', 'B1': 'LGH', 'B4': 'HI', 'C1': 'PHASE', 'C4': 'NC',
                'D1': 'UGL', 'D2': 'UGH', 'D3': 'BOOT', 'D4': 'PHASE'}


def extra_footprints(folder, steps, gen3d):
    """KiCad footprints (and simple STEP models) of what neither EPC library has: the bare dies, EPC33110 and
    the uP1966E driver. KiCad's Y runs down."""
    os.makedirs(folder, exist_ok=True)
    made = []

    def model(name, lines):
        if not gen3d or not os.path.exists(gen3d):
            return
        spec = os.path.join(folder, name + '.gen')
        with open(spec, 'w') as f:
            f.write('\n'.join(lines) + '\n')
        subprocess.run([gen3d, spec, os.path.join(steps, name + '.step'), name], stdout=subprocess.DEVNULL, check=True)

    def write(name, descr, pads, body, courtyard, extra=''):
        w, h = body
        cw, ch = courtyard
        text = [f'(footprint "{name}" (version 20240108) (generator "ctrlboard-epc") (layer "F.Cu")',
                f'  (descr "{descr}")', '  (attr smd)',
                f'  (fp_text reference "REF**" (at 0 {-ch / 2 - 0.6:.3f}) (layer "F.SilkS") (effects (font (size 0.5 0.5) (thickness 0.08))))',
                f'  (fp_text value "{name}" (at 0 {ch / 2 + 0.6:.3f}) (layer "F.Fab") (effects (font (size 0.5 0.5) (thickness 0.08))))',
                f'  (fp_rect (start {-w / 2:.4f} {-h / 2:.4f}) (end {w / 2:.4f} {h / 2:.4f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.Fab"))',
                f'  (fp_rect (start {-cw / 2:.4f} {-ch / 2:.4f}) (end {cw / 2:.4f} {ch / 2:.4f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))']
        text += pads
        if extra:
            text.append(extra)
        text.append(f'  (model "{name}.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))')
        text.append(')')
        with open(os.path.join(folder, name + '.kicad_mod'), 'w') as f:
            f.write('\n'.join(text) + '\n')
        made.append(name)

    # The dies: a pad as large as the bump, the mask open over it exactly, no paste (the pillar has its solder).
    for part, die in DIES.items():
        name = f'{part}_DIE'
        bw, bh = die['bump']
        pads = [f'  (pad "{k}" smd {"oval" if bw != bh else "circle"} (at {x:.4f} {y:.4f}) (size {bw} {bh}) (layers "F.Cu" "F.Mask") (solder_mask_margin 0))'
                for k, x, y in die['pads']]
        w, h = die['size']
        g = die['pads'][0]
        write(name, f'EPC {part} bare die with copper pillars, {w} x {h} mm, for hybrid circuits and modules (bump view of the datasheet mirrored)',
              pads, (w, h), (w + 0.2, h + 0.2),
              f'  (fp_circle (center {g[1] - bw:.4f} {g[2]:.4f}) (end {g[1] - bw + 0.04:.4f} {g[2]:.4f}) (stroke (width 0.05) (type solid)) (fill solid) (layer "F.Fab"))')
        model(name, [f'body 0 0 {w} {h} 0.088 0.606'] + [f'pin {x} {y} {bw} {bh} 0 0.088' for _, x, y in die['pads']] +
              [f'mark {g[1]} {g[2]} 0.08 0.606'])
    # EPC33110: the traced pads as polygons around their middles.
    land = json.load(open(os.path.join(HERE, 'EPC33110_land.json')))
    pads = []
    for k, pts in sorted(land.items(), key=lambda kv: int(kv[0])):
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
        poly = ' '.join(f'(xy {x - cx:.4f} {-(y - cy):.4f})' for x, y in pts)
        pads.append(f'  (pad "{k}" smd custom (at {cx:.4f} {-cy:.4f}) (size 0.2 0.2) (layers "F.Cu" "F.Paste" "F.Mask")'
                    f' (options (clearance outline) (anchor rect)) (primitives (gr_poly (pts {poly}) (width 0) (fill yes))))')
    write('EPC33110_QFN', 'EPC33110 QFN 6 x 6.5 x 0.65 mm, pads traced from the recommended land pattern of the datasheet',
          pads, (6.0, 6.5), (6.8, 7.3), '  (fp_circle (center -3.35 3.55) (end -3.29 3.55) (stroke (width 0.12) (type solid)) (fill solid) (layer "F.SilkS"))')
    model('EPC33110_QFN', ['body 0 0 6.0 6.5 0.02 0.65', 'mark -2.6 2.9 0.15 0.65'] +
          [f'pin {(min(p[0] for p in pts) + max(p[0] for p in pts)) / 2} {-(min(p[1] for p in pts) + max(p[1] for p in pts)) / 2} '
           f'{max(p[0] for p in pts) - min(p[0] for p in pts)} {max(p[1] for p in pts) - min(p[1] for p in pts)} 0 0.02'
           for pts in land.values()])
    # uP1966E: WLCSP 1.6 x 1.6, balls 0.225-0.305 mm, 0.4 mm apart.
    pads = []
    for ball in UP1966E_PINS:
        x = (2.5 - int(ball[1])) * 0.4
        y = -('ABCD'.index(ball[0]) - 1.5) * 0.4      # row A at the bottom: KiCad's Y runs down
        pads.append(f'  (pad "{ball}" smd circle (at {x:.3f} {y:.3f}) (size 0.25 0.25) (layers "F.Cu" "F.Paste" "F.Mask"))')
    write('WLCSP-12_1.6x1.6mm_P0.4mm', 'uPI WLCSP1.6x1.6-12B (uP1966E), balls 0.4 mm apart', pads, (1.6, 1.6), (2.0, 2.0),
          '  (fp_circle (center 0.95 0.95) (end 1.0 0.95) (stroke (width 0.1) (type solid)) (fill solid) (layer "F.SilkS"))')
    model('WLCSP-12_1.6x1.6mm_P0.4mm', ['body 0 0 1.6 1.6 0.2 0.6', 'mark 0.6 0.6 0.08 0.6'] +
          [f'pin {(2.5 - int(b[1])) * 0.4} {-("ABCD".index(b[0]) - 1.5) * 0.4} 0.27 0.27 0 0.2' for b in UP1966E_PINS])
    return made


def box_symbol(name, left, right, footprint, prefix='U'):
    """A plain box: pins on the left and on the right, numbers as given (several numbers of one name: the
    first drawn, the others on it unseen)."""
    G = 2540000
    rows = max(len(left), len(right))
    width = 15 * G
    top = (rows // 2) * G
    pins = []
    for side, items in ((0, left), (1, right)):
        for i, (numbers, pin, kind) in enumerate(items):
            y = top - i * G
            x = -width // 2 - 2 * G if side == 0 else width // 2 + 2 * G
            for k, number in enumerate(numbers):
                entry = {'angle': 0 if side == 0 else 180, 'at': [x, y], 'length': 2 * G, 'name': pin, 'number': str(number), 'type': kind}
                if k:
                    entry['hidden'] = True
                pins.append(entry)
    graphics = [{'rect': [-width // 2, top + G, width // 2, top - rows * G], 'filled': False}]
    return {'name': name, 'prefix': prefix, 'footprint': footprint, 'pins': pins, 'graphics': graphics, 'fields': {}}


def behavioral_model(zip_path, part, pins):
    """An IC's behavioral model from EPC's zip (LTspice or PSpice): the subcircuit whose name is the part's,
    its ports joined to the pins of the same name (VSS is the ground pin, VIN the input of a laser driver)."""
    import zipfile
    if not zip_path.lower().endswith('.zip'):
        texts = [open(zip_path, encoding='latin-1').read()] if os.path.exists(zip_path) else []
    else:
        try:
            archive = zipfile.ZipFile(zip_path)
        except (OSError, zipfile.BadZipFile):
            return None
        texts = [archive.read(m).decode('latin-1') for m in archive.namelist()
                 if m.lower().endswith(('.net', '.lib', '.cir')) and not m.lower().endswith('_sim.cir')]
    for text in texts:
        text = text.replace('\r\n', '\n').replace('\r', '\n')
        # LTspice writes where it drew each block after a lone $: not SPICE.
        text = re.sub(r'[ \t]\$(?:[ \t].*)?$', '', text, flags=re.M).strip() + '\n'
        for name, ports in re.findall(r'^\.subckt\s+(\S+)\s+([^\n]*)', text, re.M | re.I):
            if not name.lower().startswith(part.lower()):
                continue
            by_name = {}
            for number, pin in pins:
                by_name.setdefault(pin.lower(), number)
            aliases = {'vss': ['vss', 'gnd', 'pgnd', 'agnd'], 'vin': ['vin', 'in+'], 'lgout': ['lgout'], 'enb': ['enb', 'en'],
                       'gatein': ['g'], 'drain1': ['d1'], 'drain2': ['d2'], 'source': ['s'], 'sourcein': ['s']}
            order = []
            for port in ports.split():
                if '=' in port:
                    break
                number = next((by_name[a] for a in aliases.get(port.lower(), [port.lower()]) if a in by_name), None)
                if number is None:
                    return None
                order.append(number)
            return dict(spice_model=name, spice_pins=' '.join(order), spice_lib=text,
                        spice_dialect='ltspice' if 'ltspice' in zip_path.lower() else 'pspice')
    return None


def rds(cell):
    """The web table writes the sort key (the logarithm) before the value: '-0.43078295277223' + '0.65'."""
    for cut in range(1, len(cell)):
        head, tail = cell[:cut], cell[cut:]
        try:
            value = float(tail)
            if value > 0 and abs(math.log(value) - float(head)) < 1e-6:
                return tail
        except ValueError:
            continue
    return cell


def thermal(path):
    """RthJB, RthJC and the Foster networks of EPC's thermal model (a PDF); empty for pictures."""
    try:
        text = subprocess.run(['pdftotext', '-layout', path, '-'], capture_output=True, text=True).stdout
    except OSError:
        return {}
    out = {}
    jb = re.search(r'R.?J\s*B\s*=\s*([\d.]+)', text)
    jc = re.search(r'R.?J\s*C\s*=\s*([\d.]+)', text)
    if jb:
        out['RthJB'] = jb.group(1) + ' K/W'
    if jc:
        out['RthJC'] = jc.group(1) + ' K/W'
    values = re.findall(r'\b([RC])th(\d)\s+([\d.]+(?:E[+-]?\d+)?)', text)
    networks, current = [], {}
    for kind, k, value in values:
        if kind == 'R' and k == '1' and 'R1' in current:
            networks.append(current)
            current = {}
        current[kind + k] = value
    if current:
        networks.append(current)
    for name, net in zip(('Thermal Foster JB', 'Thermal Foster JC'), networks):
        pairs = []
        for i in range(1, 10):
            if f'R{i}' in net and f'C{i}' in net:
                pairs.append(f'{float(net[f"R{i}"]):g},{float(net[f"C{i}"]):g}')
        if pairs:
            out[name] = '; '.join(pairs)
    return out


def spice_model(text, part, pins):
    """The PSpice text of a part made usable from its symbol: the subcircuit and the pins it is joined at.
    A part of several transistors (Q1, Q2...) gets a subcircuit of its own around them."""
    text = text.replace('\r\n', '\n').replace('\r', '\n').strip() + '\n'
    subckts = re.findall(r'^\.subckt\s+(\S+)\s+([^\n]*)', text, re.M | re.I)
    if not subckts:
        return None
    by_name = {}
    for number, name in pins:
        by_name.setdefault(name, number)

    def first(*names):
        for n in names:
            if n in by_name:
                return by_name[n]
        return None

    if len(subckts) == 1:
        name, ports = subckts[0]
        ports = [p for p in ports.split() if '=' not in p and not p.startswith('.')][:3]
        if [p.lower() for p in ports] != ['gatein', 'drainin', 'sourcein']:
            return None
        g = first('G', 'G1')
        d = first('D', 'D1', 'D1a')
        s = first('S', 'S1', 'S1a', 'SG1')
        if not (g and d and s):
            return None
        return dict(spice_model=name, spice_pins=f'{g} {d} {s}', spice_lib=text)
    # Several transistors: Qk has Gk, Dk (Dka) and Sk (Ska, or the common S); EPC2111 names its nodes.
    nodes = {}
    instances = []
    special = {'EPC2111': {1: ('G1', 'VIN1', 'VSW1'), 2: ('G2', 'VSW1', 'GND1')}}
    for name, ports in subckts:
        m = re.search(r'Q(\d)$', name)
        if not m:
            return None
        k = int(m.group(1))
        if part in special:
            g, d, s = (by_name.get(n) for n in special[part][k])
        else:
            g = first(f'G{k}')
            d = first(f'D{k}', f'D{k}a')
            s = first(f'S{k}', f'S{k}a', f'SG{k}', 'S')
        if not (g and d and s):
            return None
        for pin in (g, d, s):
            nodes.setdefault(pin, f'p{pin}')
        instances.append(f'X{k} {nodes[g]} {nodes[d]} {nodes[s]} {name}')
    order = list(nodes)
    wrapper = f'.subckt {part} ' + ' '.join(nodes[p] for p in order) + '\n' + '\n'.join(instances) + f'\n.ends {part}\n'
    return dict(spice_model=part, spice_pins=' '.join(order), spice_lib=text + wrapper)


def write_library(lib, path):
    """In the program's own layout: one line for each footprint and each symbol."""
    item = lambda x: json.dumps(x, ensure_ascii=False, sort_keys=True, separators=(',', ':'))
    with open(path, 'w', encoding='utf-8') as out:
        out.write('{\n "format": "ctrlboard-library",\n "version": 1,\n "units": "nm",\n "footprints": [\n')
        out.write(',\n'.join('  ' + item(f) for f in lib['footprints']))
        out.write('\n ],\n "symbols": [\n')
        out.write(',\n'.join('  ' + item(s) for s in lib['symbols']))
        out.write('\n ]\n}\n')


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2

    cli, downloads = sys.argv[1], sys.argv[2]
    output = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, '..', '..', 'libraries', 'ctrlLIBRARY', 'fab_EPC.ctrllib')
    d = lambda *p: os.path.join(downloads, *p)
    # The product pages as read on 13 Dec 2026 (epc_web.json, epc_models.json beside this script), or newer ones.
    pick = lambda name, ours: d(name) if os.path.exists(d(name)) else os.path.join(HERE, ours)
    web = json.load(open(pick('info.json', 'epc_web.json')))
    info, web_table = web['info'], web['table']
    links = json.load(open(pick('models.json', 'epc_models.json')))

    with tempfile.TemporaryDirectory() as work:
        steps = os.path.join(work, 'step')
        os.makedirs(steps)
        for folder in (d('kicad', 'Ki3DModels'), d('STEP')):
            for f in os.listdir(folder):
                if f.lower().endswith('.step'):
                    shutil.copy(os.path.join(folder, f), os.path.join(steps, f))
        raw = os.path.join(work, 'raw.ctrllib')
        gen3d = os.environ.get('EPC_GEN3D', os.path.join(HERE, '..', 'ipm', 'gen3d'))
        extra = os.path.join(work, 'extra')
        extra_footprints(extra, steps, gen3d)
        subprocess.run([cli, 'convert-kicad', d('altium'), d('kicad', 'KiFootprints'), d('kicad', 'KiSymbols'), extra,
                        '--prefer-altium', '--models', steps, '-o', raw], check=True)
        lib = json.load(open(raw))
        models_file = raw[:-len('.ctrllib')] + '.ctrlmodels'

        table = {r[0]: r for r in web_table['rows']}
        head = web_table['head']
        files = set()
        for root, _, names in os.walk(d('models')):
            for n in names:
                files.add(os.path.relpath(os.path.join(root, n), d('models')).replace(os.sep, '/').lower())

        def present(url):
            """A link of the web page whose file was really there (EPC has some that lead nowhere)."""
            if not url:
                return ''
            path = url.split('/documents/')[-1].replace('%20', ' ').lower()
            return url if path in files else ''

        # The parts of the web that only have a twin in the libraries.
        by_name = {x['name']: x for x in lib['symbols']}
        # The bare dies: the drawing of a single transistor, its pins all the bumps (one of each kind seen).
        template = by_name.get('EPC2366')
        for part, die in DIES.items():
            if part in by_name or not template:
                continue
            sym = json.loads(json.dumps(template))
            sym['name'], sym['footprint'], sym['fields'] = part, f'{part}_DIE', {'description': f'bare die with copper pillars, {die["size"][0]} x {die["size"][1]} mm'}
            at = {p['name']: (p['at'], p['angle'], p['length']) for p in template['pins']}
            drains = {k for a, b in DIE_DRAIN[part] for k in range(a, b + 1)}
            pins, seen = [], set()
            for k, _, _ in die['pads']:
                role = 'G' if k in die['gate'] else 'D' if k in drains else 'S'
                place, angle, length = at[role]
                pin = {'angle': angle, 'at': place, 'length': length, 'name': role, 'number': str(k), 'type': 'passive'}
                if role in seen:
                    pin['hidden'] = True
                seen.add(role)
                pins.append(pin)
            sym['pins'] = pins
            lib['symbols'].append(sym)
        if 'EPC33110' not in by_name:
            names = EPC33110_PINS
            numbers = lambda pin: [k for k, v in names.items() if v == pin]
            left = [(numbers(n), n, 'input' if n.startswith(('HS', 'LS', 'SD')) else 'power_in')
                    for n in ('HSIN1', 'LSIN1', 'HSIN2', 'LSIN2', 'HSIN3', 'LSIN3', 'SD/STB', 'VDRV', 'VDD1', 'VDD2', 'VDD3')]
            right = [(numbers(n), n, 'power_in' if n in ('VIN', 'GND') else 'power_out' if n.startswith('SW') else 'passive')
                     for n in ('VIN', 'VBOOT1', 'SW1', 'VBOOT2', 'SW2', 'VBOOT3', 'SW3', 'GND')]
            sym = box_symbol('EPC33110', left, right, 'EPC33110_QFN')
            sym['fields'] = {'description': '3-phase ePower Stage, 100 V'}
            lib['symbols'].append(sym)
        if 'uP1966E' not in by_name:
            names = UP1966E_PINS
            numbers = lambda pin: [k for k, v in names.items() if v == pin]
            left = [(numbers(n), n, 'input' if n in ('HI', 'LI') else 'no_connect' if n == 'NC' else 'power_in') for n in ('HI', 'LI', 'VCC', 'GND', 'NC')]
            right = [(numbers(n), n, 'output' if n[1:3] == 'GH' or n[1:3] == 'GL' else 'passive') for n in ('BOOT', 'UGH', 'UGL', 'PHASE', 'LGH', 'LGL')]
            sym = box_symbol('uP1966E', left, right, 'WLCSP-12_1.6x1.6mm_P0.4mm')
            sym['fields'] = {'description': 'dual-channel half-bridge gate driver for GaN FETs (uPI Semiconductor)', 'manufacturer': 'uPI Semiconductor'}
            lib['symbols'].append(sym)
        by_name = {x['name']: x for x in lib['symbols']}
        for part, (twin, renamed) in SAME_AS.items():
            if part in by_name or twin not in by_name or (part not in info and part not in table):
                continue
            copy = json.loads(json.dumps(by_name[twin]))
            copy['name'] = part
            for pin in copy['pins']:
                pin['name'] = renamed.get(pin['number'], pin['name'])
            row = table.get(part)
            if row:
                cells = dict(zip(head, row))
                copy.setdefault('fields', {})['description'] = ' '.join(
                    x for x in (cells.get('VDSmax', '') + 'V', rds(next((v for k, v in cells.items() if k.startswith('MaxRDS')), '')) + 'mE',
                                cells.get('Configuration', '').replace('\u2122', '')) if x.strip())
            copy.setdefault('fields', {})['status'] = ''
            copy['fields']['Land pattern'] = f'as {twin} ({copy.get("footprint", "")}), checked against the {part} datasheet'
            lib['symbols'].append(copy)
        lib['symbols'].sort(key=lambda x: x['name'])

        used = {}
        for fp in lib['footprints']:
            fields = fp.setdefault('fields', {})
            fields.update({'source': 'ctrlLIBRARY, fab_EPC', 'manufacturer': 'EPC', 'Assembly guide': ASSEMBLY,
                           'Assembly note': ASSEMBLY_NOTE})
        simulated = 0
        for sym in lib['symbols']:
            name = sym['name']
            f = sym.setdefault('fields', {})
            keep = {k: v for k, v in f.items() if k in ('description', 'status', 'Land pattern') and v}
            digikey = [v for k, v in sorted(f.items()) if k.startswith('supplier part number') and v.endswith('-1-ND')]
            case = f.get('case') or sym.get('footprint', '')
            f.clear()
            f.update(keep)
            f.update({'manufacturer': 'uPI Semiconductor (sold by EPC)' if name.startswith('uP') else 'EPC', 'mpn': name,
                      'source': 'ctrlLIBRARY, fab_EPC', 'Case': case})
            if digikey:
                f['Digi-Key'] = digikey[0]
            page = info.get(name, {})
            f['Product page'] = f'{BASE}/epc/products/gan-fets-and-ics/{name.lower()}'
            # The datasheet the product page links (some pages were not read: then EPC's usual place).
            ds = links.get(name, {}).get('ds') or page.get('ds') or ''
            if not ds and (name in info or name in table):
                ds = f'/epc/documents/datasheets/{name}_datasheet.pdf'
            if ds:
                f['datasheet'] = ds if ds.startswith('http') else BASE + ds.replace(' ', '%20')
            # The status of the web page (Active, Preferred, Engr, NDO...), else that of the library.
            status = f.pop('status', '')
            row = table.get(name)
            if row:
                cells = dict(zip(head, row))
                cell = lambda start: next((v.strip() for k, v in cells.items() if k.startswith(start)), '')
                status = cell('Status') or status
                put = lambda label, value, unit='': f.__setitem__(label, value + unit) if value else None
                put('Configuration', cell('Configuration').replace('\u2122', ''))
                put('Voltage', cell('VDSmax'), ' V')
                put('VGS max', cell('VGSmax'), ' V')
                put('RDS(on) max', rds(cell('MaxRDS')), ' mOhm at VGS 5 V')
                put('Current', cell('ID ('), ' A')
                put('Pulsed current', cell('Pulsed ID'), ' A')
                for start, label in (('QGtyp', 'QG'), ('QGStyp', 'QGS'), ('QGDtyp', 'QGD'), ('QOSStyp', 'QOSS')):
                    put(label, cell(start), ' nC')
                put('Package', cell('Package'), ' mm')
            if status:
                f['Status'] = status
            m = links.get(name, {})
            for key, label in (('pspice', 'PSPICE model'), ('tspice', 'TSPICE model'), ('spectre', 'Spectre model'),
                               ('thermal', 'Thermal model'), ('plecs', 'PLECS model')):
                url = present(m.get(key, ''))
                if url:
                    f[label] = url
            lts = [present(u) for u in m.get('ltspice', [])]
            lts = [u for u in lts if u]
            if lts:
                f['LTspice model'] = lts[-1] if len(lts) > 1 else lts[0]
            if f.get('Thermal model'):
                f.update(thermal(d('models', f['Thermal model'].split('/documents/')[-1].replace('%20', ' '))))
            if f.get('PSPICE model'):
                path = d('models', f['PSPICE model'].split('/documents/')[-1].replace('%20', ' '))
                if path.lower().endswith('.net') and os.path.exists(path):
                    model = spice_model(open(path, encoding='latin-1').read(), name, [(p['number'], p['name']) for p in sym['pins']])
                    if model:
                        f.update(model)
                        f['spice_dialect'] = 'pspice'
                        simulated += 1
            if 'spice_lib' not in f:
                # An IC: the behavioral model of its own zip, for LTspice or PSpice.
                for url in [m.get('pspice', '')] + list(m.get('ltspice', [])):
                    if url and ('behavioral' in url.lower() or name.lower() in url.lower()) and present(url):
                        path = d('models', url.split('/documents/')[-1].replace('%20', ' '))
                        model = behavioral_model(path, name, [(p['number'], p['name']) for p in sym['pins']])
                        if model:
                            f.update(model)
                            simulated += 1
                            break
            f['Assembly guide'] = ASSEMBLY
            f['Design guide'] = DESIGN
            f['Design note'] = DESIGN_NOTE
            used[name] = True
        write_library(lib, output)
        shutil.copy(models_file, output[:-len('.ctrllib')] + '.ctrlmodels')
    missing = sorted(p for p in set(info) | set(table) if p not in used)
    print(f'symbols: {len(lib["symbols"])}, footprints: {len(lib["footprints"])}, with a PSpice model for simulation: {simulated}')
    print('on the web but in neither library:', ' '.join(missing))
    return 0


if __name__ == '__main__':
    sys.exit(main())
