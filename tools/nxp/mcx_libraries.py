#!/usr/bin/env python3
"""The library of NXP's MCX microcontrollers (fab_NXP_MCX): symbols drawn here from the pin tables of NXP's datasheets
(tools/nxp/mcx_pinouts.json, made by mcx_pinouts.py) and of NXP's KiCad symbols (MCX A153), and their packages
with 3D models.

    python3 tools/nxp/mcx_libraries.py <ctrlboard-cli> <NXP ECAD folder> <kicad-footprints> <models cache>

<NXP ECAD folder>: the unpacked "MCX ECAD Symbols" of NXP's community (MCXA.kicad_sym, MCXN.kicad_sym,
MCXN.pretty/BGA184_0P5_9X9_SM.kicad_mod), https://community.nxp.com/t5/MCX-Microcontrollers-Knowledge/
ECAD-Schematic-Symbols-for-MCX-A153-and-MCX-N947/ta-p/1805022

- MCX N94x/N55x/N54x/N53x/N52x/N24x and their T parts (MCXNP184M150F70 Rev. 9, MCXNTP184M170F70 Rev. 2.0): the
  VFBGA184 has one pinout for all, the HLQFP100 one for the N94x and one for the rest. VFBGA184 (SOT2172-1, 98ASA01888D,
  9 x 9 mm, 0.5 mm): the footprint is drawn here from the ball map of NXP's footprint, its 3D model made from it
  (gen_packages.py). HLQFP100 (98ASA02131D; the parts ...VKLT, which replace ...VNLT): KiCad's footprint of the
  LQFP100 with an exposed pad, the pad numbered 0 as the datasheet does, VSS.
- MCX N235/N236 (MCXN23x Rev. 3): VFBGA184 and HLQFP100 as above, their own pinout (the spreadsheet attached to the
  datasheet).
- MCX A345/346/355/356/365/366 (MCXAP144M240F60 Rev. 6): LQFP144 (20 x 20 mm), LQFP100 (14 x 14 mm), LQFP64
  (10 x 10 mm) from KiCad's footprints and models; WFBGA169 (98ASA02230D, 7 x 7 x 0.8 mm, 0.5 mm, a full 13 x 13 grid)
  drawn here, its model made by gen_packages.py. The LQFP100 and LQFP64 of the A36x and of the A34x/A35x differ.
- MCX A15x/A14x (datasheet MCXAP64M96FS3): MCXA153, A152, A143, A142 share the pinout of each package (NXP's
  symbols of the MCXA153). HVQFN48 (SOT619-28) and LQFP64 (SOT1699-1): KiCad's footprints and models. HVQFN32
  (SOT617-29): the footprint waits for NXP's drawing of the package (size of the exposed pad); the symbols name it.
- Not drawn: the WLCSP123 and HDQFP172 packages of the MCX N (their footprints need NXP's drawings 98ASA02243D and
  98ASA01107D), so the MCXN246 (WLCSP123 only) is missing.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.join(HERE, '..', '..')
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(REPO, 'tools', 'stm32'))
import gen_packages  # noqa: E402

MODELS = 'https://raw.githubusercontent.com/deepin-community/kicad-packages3d/53e881c42ba93fdd041b9d1e5dc495a0f5214457/'
SOURCE = 'drawn by ctrlBOARD from the pin table of NXP\'s MCX ECAD symbols and datasheet'
KICAD_LICENSE = 'CC-BY-SA-4.0 with the KiCad library exception for designs'
DS_N = 'https://www.nxp.com/docs/en/data-sheet/MCXNP184M150F70.pdf'
DS_NT = 'https://www.nxp.com/docs/en/data-sheet/MCXNTP184M170F70.pdf'
DS_N23 = 'https://www.nxp.com/docs/en/data-sheet/MCXN23x.pdf'
DS_A3 = 'https://www.nxp.com/docs/en/data-sheet/MCXAP144M240F60.pdf'
DS_A = 'https://www.nxp.com/docs/en/data-sheet/MCXAP64M96FS3.pdf'
PINOUTS = os.path.join(HERE, 'mcx_pinouts.json')

BGA = 'NXP_VFBGA-184_9x9mm_Layout17x17_P0.5mm'
HLQFP = 'NXP_HLQFP-100-1EP_14x14mm_P0.5mm_EP6.9x6.9mm'
QFN48 = 'VQFN-48-1EP_7x7mm_P0.5mm_EP4.2x4.2mm'
LQFP64 = 'LQFP-64_10x10mm_P0.5mm'
QFN32 = 'NXP_HVQFN-32-1EP_5x5mm_P0.5mm_SOT617-29'
LQFP100 = 'LQFP-100_14x14mm_P0.5mm'
LQFP144 = 'LQFP-144_20x20mm_P0.5mm'
WBGA = 'NXP_WFBGA-169_7x7mm_Layout13x13_P0.5mm'

# Part: (flash kB, SRAM kB, cores, what it has, pinout of its HLQFP100, its packages); from the tables "Ordering
# information" and "Feature comparison" of the datasheets.
N_PARTS = {
    'MCXN947': (2048, 512, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 2x CAN FD', 'N94', 'DK'),
    'MCXN946': (1024, 352, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 2x CAN FD', 'N94', 'DK'),
    'MCXN547': (2048, 512, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 1x CAN FD', 'N5', 'DK'),
    'MCXN546': (1024, 352, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 1x CAN FD', 'N5', 'DK'),
    'MCXN537': (2048, 512, 2, 'NPU, PowerQuad, USB HS, 1x CAN FD', 'N5', 'DK'),
    'MCXN536': (1024, 352, 2, 'NPU, PowerQuad, USB HS, 1x CAN FD', 'N5', 'DK'),
    'MCXN527': (2048, 512, 2, 'PowerQuad, USB HS + FS', 'N5', 'DK'),
    'MCXN526': (1024, 352, 2, 'PowerQuad, USB HS + FS', 'N5', 'DK'),
    'MCXN247': (2048, 512, 1, 'USB HS, Ethernet, 2x CAN FD', 'N5', 'DK'),
}
NT_PARTS = {
    'MCXN947T': (2048, 512, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 2x CAN FD', 'N94', 'DK'),
    'MCXN946T': (1024, 352, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 2x CAN FD', 'N94', 'DK'),
    'MCXN557T': (2048, 512, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 1x CAN FD', 'N5', 'D'),
    'MCXN556T': (1024, 512, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 1x CAN FD', 'N5', 'D'),
    'MCXN547T': (2048, 512, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 1x CAN FD', 'N5', 'DK'),
    'MCXN546T': (1024, 352, 2, 'NPU, PowerQuad, USB HS + FS, Ethernet, 1x CAN FD', 'N5', 'DK'),
    'MCXN537T': (2048, 512, 2, 'NPU, PowerQuad, USB HS, 1x CAN FD', 'N5', 'DK'),
    'MCXN536T': (1024, 352, 2, 'NPU, PowerQuad, USB HS, 1x CAN FD', 'N5', 'DK'),
    'MCXN527T': (2048, 512, 2, 'PowerQuad, USB HS + FS', 'N5', 'DK'),
    'MCXN526T': (1024, 352, 2, 'PowerQuad, USB HS + FS', 'N5', 'DK'),
    'MCXN247T': (2048, 512, 1, 'USB HS, Ethernet, 2x CAN FD', 'N5', 'DK'),
}
N23_PARTS = {'MCXN236': (1024, 352), 'MCXN235': (512, 192)}
# Part: (MHz, flash kB, SRAM kB)
A3_PARTS = {'MCXA345': (180, 512, 128), 'MCXA346': (180, 1024, 256), 'MCXA355': (240, 512, 128),
            'MCXA356': (240, 1024, 256), 'MCXA365': (240, 512, 128), 'MCXA366': (240, 1024, 256)}
A_PARTS = {'MCXA153': (128, 32, 96), 'MCXA152': (64, 16, 96), 'MCXA143': (128, 32, 48), 'MCXA142': (64, 16, 48)}
N_PACKAGES = {'D': ('VDFT', 'VFBGA184 9x9 mm 0.5 mm', BGA), 'K': ('VKLT', 'HLQFP100 14x14 mm 0.5 mm', HLQFP)}
A3_PACKAGES = {'VPN': ('WFBGA169', 'WFBGA169 7x7 mm 0.5 mm', WBGA), 'VLQ': ('LQFP144', 'LQFP144 20x20 mm 0.5 mm', LQFP144),
               'VLL': ('LQFP100', 'LQFP100 14x14 mm 0.5 mm', LQFP100), 'VLH': ('LQFP64', 'LQFP64 10x10 mm 0.5 mm', LQFP64)}
A_PACKAGES = {'VFM': ('HVQFN32 5x5 mm', QFN32), 'VFT': ('HVQFN48 7x7 mm', QFN48), 'VLH': ('LQFP64 10x10 mm', LQFP64)}
ROWS = 'ABCDEFGHJKLMNPRTUVWY'  # the rows of a ball grid, without I, O, Q, S, X, Z


def wfbga_footprint():
    """WFBGA169 of the MCX A3x: 7 x 7 x 0.8 mm, a full 13 x 13 grid of 0.5 mm, ball A1 at the top left (98ASA02230D);
    pads of 0.25 mm, NSMD, as KiCad's footprints of 0.5 mm grids have them."""
    out = [f'(footprint "{WBGA}"', '\t(version 20240108)', '\t(generator "ctrlBOARD")', '\t(layer "F.Cu")',
           '\t(descr "WFBGA169, 7 x 7 x 0.8 mm body, 0.5 mm pitch, full 13 x 13 grid (NXP 98ASA02230D, MCX A34x/A35x/A36x)")',
           '\t(tags "BGA 169 0.5 WFBGA NXP MCX A34x A35x A36x")',
           '\t(property "Reference" "REF**" (at 0 -4.6 0) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
           f'\t(property "Value" "{WBGA}" (at 0 4.6 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
           '\t(attr smd)']
    h = 3.5
    fab = [(-h + 0.7, -h), (h, -h), (h, h), (-h, h), (-h, -h + 0.7)]
    for a, b in zip(fab, fab[1:] + fab[:1]):
        out.append(f'\t(fp_line (start {a[0]} {a[1]}) (end {b[0]} {b[1]}) (stroke (width 0.1) (type solid)) (layer "F.Fab"))')
    t = h + 0.11
    for a, b in (((-t, -t + 0.7), (-t, t)), ((-t, t), (t, t)), ((t, t), (t, -t)), ((t, -t), (-t + 0.7, -t)), ((-t, -t + 0.4), (-t + 0.4, -t))):
        out.append(f'\t(fp_line (start {a[0]:.2f} {a[1]:.2f}) (end {b[0]:.2f} {b[1]:.2f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))')
    out.append('\t(fp_rect (start -4.5 -4.5) (end 4.5 4.5) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))')
    out.append('\t(fp_text user "${REFERENCE}" (at 0 0 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))')
    for r in range(13):
        for c in range(13):
            x, y = (c - 6) * 0.5, (r - 6) * 0.5
            out.append(f'\t(pad "{ROWS[r]}{c + 1}" smd circle (at {x:g} {y:g}) (size 0.25 0.25) (layers "F.Cu" "F.Paste" "F.Mask"))')
    out.append(f'\t(model "{WBGA}.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))')
    out.append(')')
    return '\n'.join(out) + '\n'


def bga_footprint(nxp):
    """NXP's ball map (its coordinates carry 0.01 µm noise) on a clean 0.5 mm grid, with the outlines of the body."""
    text = open(nxp, encoding='utf-8').read()
    balls = re.findall(r'\(pad "(\w+)" smd circle \(at ([-\d.]+) ([-\d.]+)\) \(size ([\d.]+)', text)
    if len(balls) != 184:
        raise SystemExit(f'{nxp}: {len(balls)} balls, 184 expected')
    out = [f'(footprint "{BGA}"', '\t(version 20240108)', '\t(generator "ctrlBOARD")', '\t(layer "F.Cu")',
           '\t(descr "VFBGA184, 9 x 9 x 0.86 mm body, 0.5 mm pitch, 17 x 17 grid with 105 balls removed (NXP SOT2172-1, 98ASA01888D); '
           'ball map of NXP\'s MCX N947 footprint")', '\t(tags "BGA 184 0.5 VFBGA NXP MCX N94x N54x")',
           '\t(property "Reference" "REF**" (at 0 -5.6 0) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
           f'\t(property "Value" "{BGA}" (at 0 5.6 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
           '\t(attr smd)']
    h = 4.5
    # Fabrication outline with the A1 corner cut, silkscreen just outside the body, courtyard 1 mm round it.
    fab = [(-h + 1, -h), (h, -h), (h, h), (-h, h), (-h, -h + 1)]
    for a, b in zip(fab, fab[1:] + fab[:1]):
        out.append(f'\t(fp_line (start {a[0]} {a[1]}) (end {b[0]} {b[1]}) (stroke (width 0.1) (type solid)) (layer "F.Fab"))')
    s = h + 0.11
    for a, b in (((-s, -s + 1), (-s, s)), ((-s, s), (s, s)), ((s, s), (s, -s)), ((s, -s), (-s + 1, -s)), ((-s, -s + 0.5), (-s + 0.5, -s))):
        out.append(f'\t(fp_line (start {a[0]:.2f} {a[1]:.2f}) (end {b[0]:.2f} {b[1]:.2f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))')
    out.append('\t(fp_rect (start -5.5 -5.5) (end 5.5 5.5) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))')
    out.append('\t(fp_text user "${REFERENCE}" (at 0 0 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))')
    for name, x, y, size in balls:
        x, y = round(float(x) * 2) / 2, round(float(y) * 2) / 2
        out.append(f'\t(pad "{name}" smd circle (at {x:g} {y:g}) (size {float(size):.3f} {float(size):.3f}) (layers "F.Cu" "F.Paste" "F.Mask"))')
    out.append(f'\t(model "{BGA}.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))')
    out.append(')')
    return '\n'.join(out) + '\n'


G = 2540000  # grid of the pins, 2.54 mm
CHAR = 0.8  # mm a letter of the pin names takes (1.27 mm font)


def pin_table(symbol):
    """[(number, name)] of a symbol of NXP, the names as the datasheet writes them."""
    pins = [(p['number'], re.sub(r'^PIO(\d+_\d+)', r'P\1', p['name'])) for p in symbol['pins']]
    pins = [(n, 'VSS' if name == 'EP' else name) for n, name in pins]  # the exposed pad of the HVQFN is its ground
    if symbol['name'].endswith('VNLT') and not any(n == '0' for n, _ in pins):
        pins.append(('0', 'VSS'))  # "HLQFP package pin 0 is the thermal pad on the bottom of the package"
    # NXP numbers the supply balls of the BGA (VSS_1 ... VSS_18); they are VSS, VDD_P2 ... in the datasheet.
    count = {}
    for _, name in pins:
        base = re.sub(r'_\d+$', '', name)
        count[base] = count.get(base, 0) + 1
    out = []
    for n, name in pins:
        base = re.sub(r'_\d+$', '', name)
        if base != name and base.startswith(('VDD', 'VSS')) and count[base] > 1:
            name = base
        out.append((n, name))
    return out


def port(name):
    m = re.match(r'P(\d+)_(\d+)(?:/|$)', name)
    return (int(m.group(1)), int(m.group(2))) if m else None


def kind(name):
    first = name.split('/')[0]
    if first == 'NC':
        return 'no_connect'
    if port(name):
        return 'bidirectional'
    if first.startswith(('VDD', 'VSS', 'VREFH', 'VREFL', 'VBAT')):
        return 'power_in'
    if first.upper() == 'RESET_B':
        return 'input'
    if first.startswith(('USB', 'XTAL', 'EXTAL')) and not first.endswith('VBUS'):
        return 'bidirectional'
    return 'passive'


def order(pins):
    def key(p):
        q = port(p[1])
        return (q or (999, 0), [int(s) if s.isdigit() else s for s in re.split(r'(\d+)', p[1])])
    return sorted(pins, key=key)


def groups(pins):
    """Supplies, grounds, the other pins without a port, and the ports one by one."""
    supply = order([p for p in pins if kind(p[1]) == 'power_in' and not p[1].startswith(('VSS', 'VREFL'))])
    ground = order([p for p in pins if p[1].startswith(('VSS', 'VREFL'))])
    other = order([p for p in pins if not port(p[1]) and kind(p[1]) != 'power_in'])
    ports = {}
    for p in order([p for p in pins if port(p[1])]):
        ports.setdefault(port(p[1])[0], []).append(p)
    return supply, ground, other, [ports[k] for k in sorted(ports)]


def rows(column):
    return sum(len(g) for g in column) + max(0, len(column) - 1)


def unit(left, right, title, number, out):
    """A box with the groups of the left and right column (a free row between groups), its title at the top."""
    def wide(column):
        names = [name for g in column for _, name in g]
        return max([len(n) for n in names] or [0]) * CHAR
    inner = wide(left) + wide(right) + (5.08 if left and right else 2.54)
    inner = max(inner, len(title) * CHAR * 1.3 + 5.08, 20.32)
    half = -(-inner / 2 // 2.54) * 2.54 * 1e6
    height = max(rows(left), rows(right)) + 2  # the title row and a free row at the bottom
    top = (height // 2 + 1) * G
    bottom = top - (height + 1) * G
    out['graphics'].append({'filled': False, 'rect': [-half, top, half, bottom], **({'unit': number} if number else {})})
    out['graphics'].append({'at': [0, top - G], 'size': 1270000, 'text': title, **({'unit': number} if number else {})})
    for column, side in ((left, -1), (right, 1)):
        y = top - 2 * G
        for i, g in enumerate(column):
            if i:
                y -= G
            for n, name in g:
                pin = {'angle': 0 if side < 0 else 180, 'at': [side * (half + G), y], 'length': G,
                       'name': name, 'number': n, 'type': kind(name)}
                if number:
                    pin['unit'] = number
                out['pins'].append(pin)
                y -= G


def draw(name, pins, units):
    """A symbol of our own from the pin table: with units, one per port, one of the other pins and one of the
    supplies; without, ports on the left (and the right, when they are many), supplies at the top right, grounds
    at the bottom right."""
    s = {'name': name, 'value': name, 'prefix': 'U', 'pins': [], 'graphics': []}
    supply, ground, other, ports = groups(pins)
    if units:
        number = 1
        for g in ports:
            unit([g], [], f'P{port(g[0][1])[0]}', number, s)
            number += 1
        analog = [p for p in other if p[1].startswith('ANA')]
        unconnected = [p for p in other if kind(p[1]) == 'no_connect']
        rest = [p for p in other if not p[1].startswith('ANA') and kind(p[1]) != 'no_connect']
        unit([g for g in (rest, unconnected) if g], [analog] if analog else [], 'SYSTEM, USB, ANALOG', number, s)
        unit([supply], [ground], 'POWER', number + 1, s)
        s['units'] = number + 1
    else:
        total = sum(len(g) for g in ports)
        left, right = [], []
        for g in ports:
            (left if sum(len(x) for x in left) + len(g) / 2 <= total / 2 or not left else right).append(g)
        right = [supply] + ([other] if other else []) + right + [ground]
        unit(left, right, name, 0, s)
    return s


def fetch(cache, path):
    target = os.path.join(cache, os.path.basename(path))
    if not os.path.exists(target):
        with urllib.request.urlopen(MODELS + path, timeout=120) as r:
            data = r.read()
        with open(target, 'wb') as f:
            f.write(data)


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    cli, nxp, footprints, cache = sys.argv[1:5]
    os.makedirs(cache, exist_ok=True)
    out = os.path.join(REPO, 'libraries', 'ctrlLIBRARY', 'fab_NXP_MCX.ctrllib')
    with tempfile.TemporaryDirectory() as work:
        pretty = os.path.join(work, 'mcx.pretty')
        made = os.path.join(work, 'made')
        os.makedirs(pretty)
        os.makedirs(made)
        with open(os.path.join(pretty, BGA + '.kicad_mod'), 'w', encoding='utf-8') as f:
            f.write(bga_footprint(os.path.join(nxp, 'MCXN.pretty', 'BGA184_0P5_9X9_SM.kicad_mod')))
        # VFBGA184 is 0.86 mm high on the board with its balls (SOT2172-1).
        stand = gen_packages.BALL[0.5] * 0.8
        gen_packages.HEIGHT['VFBGA'] = 0.86 - stand
        gen_packages.write_step(gen_packages.model(os.path.join(pretty, BGA + '.kicad_mod')), os.path.join(made, BGA + '.step'), BGA)
        # HLQFP100: KiCad's footprint of SOT2229-1 with the thermal pad as pin 0; the body is the LQFP100's.
        text = open(os.path.join(footprints, 'Package_QFP.pretty', 'LQFP-100-1EP_14x14mm_P0.5mm_EP6.9x6.9mm.kicad_mod'), encoding='utf-8').read()
        text = text.replace('"LQFP-100-1EP_14x14mm_P0.5mm_EP6.9x6.9mm"', f'"{HLQFP}"').replace('(pad "101"', '(pad "0"')
        text = re.sub(r'Package_QFP\.3dshapes/LQFP-100-1EP_14x14mm_P0\.5mm_EP6\.9x6\.9mm\.step', 'Package_QFP.3dshapes/LQFP-100_14x14mm_P0.5mm.step', text)
        open(os.path.join(pretty, HLQFP + '.kicad_mod'), 'w', encoding='utf-8').write(text)
        fetch(cache, 'Package_QFP.3dshapes/LQFP-100_14x14mm_P0.5mm.step')
        # HVQFN48 (SOT619-28): KiCad's footprint of it; KiCad's model of the same body (its exposed pad 4.1 mm).
        text = open(os.path.join(footprints, 'Package_DFN_QFN.pretty', QFN48 + '.kicad_mod'), encoding='utf-8').read()
        text = text.replace(f'Package_DFN_QFN.3dshapes/{QFN48}.step', 'Package_DFN_QFN.3dshapes/VQFN-48-1EP_7x7mm_P0.5mm_EP4.1x4.1mm.step')
        open(os.path.join(pretty, QFN48 + '.kicad_mod'), 'w', encoding='utf-8').write(text)
        fetch(cache, 'Package_DFN_QFN.3dshapes/VQFN-48-1EP_7x7mm_P0.5mm_EP4.1x4.1mm.step')
        for name in (LQFP64, LQFP100, LQFP144):
            shutil.copy(os.path.join(footprints, 'Package_QFP.pretty', name + '.kicad_mod'), pretty)
            fetch(cache, f'Package_QFP.3dshapes/{name}.step')
        # WFBGA169 (98ASA02230D): 0.8 mm high on the board with its balls.
        with open(os.path.join(pretty, WBGA + '.kicad_mod'), 'w', encoding='utf-8') as f:
            f.write(wfbga_footprint())
        gen_packages.HEIGHT['WFBGA'] = 0.8 - stand
        gen_packages.write_step(gen_packages.model(os.path.join(pretty, WBGA + '.kicad_mod')), os.path.join(made, WBGA + '.step'), WBGA)

        raw = os.path.join(work, 'raw.ctrllib')
        subprocess.run([cli, 'convert-kicad', os.path.join(nxp, 'MCXN.kicad_sym'), os.path.join(nxp, 'MCXA.kicad_sym'), pretty,
                        '-o', raw, '--models', cache, '--models', made, '--field', 'manufacturer=NXP'],
                       check=True, stdout=subprocess.DEVNULL)
        lib = json.load(open(raw, encoding='utf-8'))
        shutil.copy(raw[:-len('.ctrllib')] + '.ctrlmodels', out[:-len('.ctrllib')] + '.ctrlmodels')

    for fp in lib['footprints']:
        fields = fp.setdefault('fields', {})
        fields.pop('manufacturer', None)
        if fp['name'] == BGA:
            fields.update({'license': 'GPL-3.0 (ctrlBOARD); ball map from NXP', 'source': 'NXP MCX N947 ECAD footprint, NXP SOT2172-1'})
        elif fp['name'] == WBGA:
            fields.update({'license': 'GPL-3.0 (ctrlBOARD)', 'source': 'NXP MCXAP144M240F60 (WFBGA169 7 x 7 x 0.8 mm, 0.5 mm, 13 x 13), 98ASA02230D'})
        else:
            fields.update({'license': KICAD_LICENSE, 'source': 'KiCad 10 libraries (kicad-footprints, kicad-packages3d)'})
    balls = {p['name'] for fp in lib['footprints'] if fp['name'] == BGA for p in fp['pads']}
    pinouts = json.load(open(PINOUTS, encoding='utf-8'))

    def sheet(family, key, footprint):
        """[(number, name)] of a table of mcx_pinouts.json; every pad of the footprint has its pin, and no more."""
        pins = [(n, name) for n, name in pinouts[family]['tables'][key]]
        pads = {p['name'] for fp in lib['footprints'] if fp['name'] == footprint for p in fp['pads'] if p['name']}
        if {n for n, _ in pins} != pads:
            raise SystemExit(f'{family} {key}: the pins {sorted({n for n, _ in pins} ^ pads)} and the pads of {footprint} differ')
        return pins

    symbols = []

    def add(name, pins, footprint, datasheet, description, keywords, source):
        s = draw(name, pins, units=True)
        s['footprint'] = footprint
        s['fields'] = {'manufacturer': 'NXP', 'datasheet': datasheet, 'description': description, 'keywords': keywords,
                       'source': source}
        symbols.append(s)

    for parts, datasheet, mhz in ((N_PARTS, DS_N, '150 MHz'), (NT_PARTS, DS_NT, '150 MHz (170 MHz at 0 to 105 °C)')):
        for part, (flash, ram, cores, has, hlqfp, packages) in parts.items():
            for p in packages:
                suffix, package, footprint = N_PACKAGES[p]
                key = 'VFBGA184' if p == 'D' else 'HLQFP100-' + hlqfp
                core = 'dual Arm Cortex-M33' if cores == 2 else 'Arm Cortex-M33'
                add(part + suffix, sheet('MCXN', key, footprint), footprint, datasheet,
                    f'NXP MCX {part[3:]}, {core} {mhz}, {flash} KB flash, {ram} KB SRAM, {has}, {package}',
                    'NXP MCX N MCXN94x MCXN5xx MCXN24x Cortex-M33 ' + package.split()[0],
                    f'drawn by ctrlBOARD from the pin table of {pinouts["MCXN"]["source"]}')
    for part, (flash, ram) in N23_PARTS.items():
        for p in 'DK':
            suffix, package, footprint = N_PACKAGES[p]
            add(part + suffix, sheet('MCXN23', package.split()[0], footprint), footprint, DS_N23,
                f'NXP MCX {part[3:]}, Arm Cortex-M33 150 MHz, {flash} KB flash, {ram} KB SRAM, USB HS, 2x CAN FD, {package}',
                'NXP MCX N MCXN23x Cortex-M33 ' + package.split()[0],
                f'drawn by ctrlBOARD from the pin table of {pinouts["MCXN23"]["source"]}')
    for part, (mhz, flash, ram) in A3_PARTS.items():
        for suffix, (key, package, footprint) in A3_PACKAGES.items():
            if key in ('LQFP100', 'LQFP64'):
                key += '-A36' if part.startswith('MCXA36') else '-A34'
            add(part + suffix, sheet('MCXA3', key, footprint), footprint, DS_A3,
                f'NXP MCX {part[3:]}, Arm Cortex-M33 {mhz} MHz, {flash} KB flash, {ram} KB SRAM, {package}',
                'NXP MCX A MCXA34x MCXA35x MCXA36x Cortex-M33 ' + package.split()[0],
                f'drawn by ctrlBOARD from the pin table of {pinouts["MCXA3"]["source"]}')
    # NXP's symbols give the pin tables of the MCX A15x/A14x: number and name of every pin.
    tables = {s['name']: pin_table(s) for s in lib['symbols']}
    for part, (flash, ram, mhz) in A_PARTS.items():
        for suffix, (package, footprint) in A_PACKAGES.items():
            s = draw(part + suffix, tables['MCXA153' + suffix], units=False)
            s['footprint'] = footprint
            note = '' if part == 'MCXA153' else '; pin functions as MCXA153'
            s['fields'] = {'manufacturer': 'NXP', 'datasheet': DS_A,
                           'description': f'NXP MCX {part[3:]}, Arm Cortex-M33 {mhz} MHz, {flash} KB flash, {ram} KB SRAM, USB FS, {package}{note}',
                           'keywords': 'NXP MCX A MCXA14x MCXA15x Cortex-M33 ' + package.split()[0],
                           'source': SOURCE + ' (MCXA153' + suffix + ')'}
            symbols.append(s)
    if len(balls) != 184:
        raise SystemExit(f'{BGA}: {len(balls)} balls')
    lib['symbols'] = symbols
    with open(out, 'w', encoding='utf-8') as f:
        json.dump(lib, f, ensure_ascii=False, separators=(',', ':'))
    print(f'fab_NXP_MCX: {len(symbols)} symbols, {len(lib["footprints"])} footprints, '
          f'{sum(1 for f in lib["footprints"] if f.get("model"))} with 3D')
    return 0


if __name__ == '__main__':
    sys.exit(main())
