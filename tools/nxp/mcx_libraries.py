#!/usr/bin/env python3
"""The library of NXP's MCX microcontrollers (fab_NXP_MCX): the symbols NXP publishes for KiCad (MCX A153, MCX N947),
the parts of the same families with the same pinout made from them, and their packages with 3D models.

    python3 tools/nxp/mcx_libraries.py <ctrlboard-cli> <NXP ECAD folder> <kicad-footprints> <models cache>

<NXP ECAD folder>: the unpacked "MCX ECAD Symbols" of NXP's community (MCXA.kicad_sym, MCXN.kicad_sym,
MCXN.pretty/BGA184_0P5_9X9_SM.kicad_mod), https://community.nxp.com/t5/MCX-Microcontrollers-Knowledge/
ECAD-Schematic-Symbols-for-MCX-A153-and-MCX-N947/ta-p/1805022

- MCX N94x/N54x (datasheet MCXNx4xDS): MCXN947, N946, N547, N546 share the pinout of each package; NXP's symbols of
  the MCXN947 serve all four. VFBGA184 (SOT2172-1, 9 x 9 mm, 0.5 mm): the footprint is drawn here from the ball map
  of NXP's footprint, its 3D model made from it (gen_packages.py). HLQFP100 (SOT2229-1): KiCad's footprint of that
  package, its thermal pad numbered 0 as the datasheet does ("HLQFP package pin 0 is the thermal pad"), VSS.
- MCX A15x/A14x (datasheet MCXAP64M96FS3): MCXA153, A152, A143, A142 share the pinout of each package.
  HVQFN48 (SOT619-28) and LQFP64 (SOT1699-1): KiCad's footprints and models. HVQFN32 (SOT617-29): the footprint
  waits for NXP's drawing of the package (size of the exposed pad); the symbols name it already.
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
NXP_LICENSE = 'NXP ECAD data (community.nxp.com, MCX ECAD Schematic Symbols)'
KICAD_LICENSE = 'CC-BY-SA-4.0 with the KiCad library exception for designs'
DS_N = 'https://www.nxp.com/docs/en/data-sheet/MCXNx4xDS.pdf'
DS_A = 'https://www.nxp.com/docs/en/data-sheet/MCXAP64M96FS3.pdf'

BGA = 'NXP_VFBGA-184_9x9mm_Layout17x17_P0.5mm'
HLQFP = 'NXP_HLQFP-100-1EP_14x14mm_P0.5mm_EP6.9x6.9mm'
QFN48 = 'VQFN-48-1EP_7x7mm_P0.5mm_EP4.2x4.2mm'
LQFP64 = 'LQFP-64_10x10mm_P0.5mm'
QFN32 = 'NXP_HVQFN-32-1EP_5x5mm_P0.5mm_SOT617-29'

# Part: (flash kB, SRAM kB, what it has); from NXP's fact sheets MCXNFS and MCXAFS.
N_PARTS = {
    'MCXN947': (2048, 512, 'NPU, PLC, USB HS, 2x 12b + 1x 14b DAC, 3 op amps, 2x CAN FD'),
    'MCXN946': (1024, 352, 'NPU, USB HS, 2x 12b + 1x 14b DAC, 3 op amps, 2x CAN FD'),
    'MCXN547': (2048, 512, 'NPU, USB HS, 1x 12b DAC, 1x CAN FD'),
    'MCXN546': (1024, 352, 'NPU, USB HS, 1x 12b DAC, 1x CAN FD'),
}
A_PARTS = {'MCXA153': (128, 32, 96), 'MCXA152': (64, 16, 96), 'MCXA143': (128, 32, 48), 'MCXA142': (64, 16, 48)}
N_PACKAGES = {'VDFT': ('VFBGA184 9x9 mm 0.5 mm', BGA), 'VNLT': ('HLQFP100 14x14 mm 0.5 mm', HLQFP)}
A_PACKAGES = {'VFM': ('HVQFN32 5x5 mm', QFN32), 'VFT': ('HVQFN48 7x7 mm', QFN48), 'VLH': ('LQFP64 10x10 mm', LQFP64)}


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
        shutil.copy(os.path.join(footprints, 'Package_QFP.pretty', LQFP64 + '.kicad_mod'), pretty)
        fetch(cache, f'Package_QFP.3dshapes/{LQFP64}.step')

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
        else:
            fields.update({'license': KICAD_LICENSE, 'source': 'KiCad 10 libraries (kicad-footprints, kicad-packages3D)'})
    by_name = {s['name']: s for s in lib['symbols']}
    symbols = []

    # MCX N: the HLQFP symbol gives the kinds of the pins; NXP's BGA symbol draws them all passive.
    nlqfp = by_name['MCXN947VNLT']
    # NXP names the ports PIO1_8 in the HLQFP symbol and P1_8 in the BGA one; the datasheet says P1_8.
    for p in nlqfp['pins']:
        p['name'] = re.sub(r'^PIO(\d+_\d+)', r'P\1', p['name'])
    kinds = {p['name'].split('/')[0]: p['type'] for p in nlqfp['pins']}
    for s in lib['symbols']:
        for p in s['pins']:
            first = p['name'].split('/')[0]
            base = re.sub(r'_\d+$', '', first)
            if re.match(r'P\d+_\d+$', first):
                p['type'] = kinds.get(first, 'bidirectional') if s is not nlqfp else p['type']
            elif base.startswith(('VDD', 'VSS', 'VREF', 'VBAT')):
                p['type'] = 'power_in'
            elif first == 'EP':
                p['name'], p['type'] = 'VSS', 'power_in'  # the exposed pad is the ground of the HVQFN
            elif first == 'RESET_b':
                p['type'] = 'input'
            elif first in kinds and s['name'] == 'MCXN947VDFT':
                p['type'] = kinds[first]
    # Thermal pad of the HLQFP100: pin 0, VSS, beside the VSS pin 33.
    vss = next(p for p in nlqfp['pins'] if p['number'] == '33')
    pad = dict(vss)
    taken = {tuple(p['at']) for p in nlqfp['pins'] if p.get('unit') == vss.get('unit')}
    rect = next(g['rect'] for g in nlqfp['graphics'] if 'rect' in g and g.get('unit') == vss.get('unit'))
    low, high = min(rect[1], rect[3]) + 2540000, max(rect[1], rect[3]) - 2540000
    y = next(vss['at'][1] + 2540000 * k for k in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14)
             if low <= vss['at'][1] + 2540000 * k <= high and (vss['at'][0], vss['at'][1] + 2540000 * k) not in taken)
    pad.update({'number': '0', 'name': 'VSS', 'type': 'power_in', 'at': [vss['at'][0], y]})
    nlqfp['pins'].append(pad)

    for part, (flash, ram, has) in N_PARTS.items():
        for suffix, (package, footprint) in N_PACKAGES.items():
            s = json.loads(json.dumps(by_name['MCXN947' + suffix]))
            s['name'] = s['value'] = part + suffix
            s['footprint'] = footprint
            note = '' if part == 'MCXN947' else '; pins drawn as MCXN947: functions the part lacks are not available'
            s['fields'] = {'manufacturer': 'NXP', 'datasheet': DS_N,
                           'description': f'NXP MCX {part[3:]}, dual Arm Cortex-M33 150 MHz, {flash} KB flash, {ram} KB SRAM, {has}, {package}{note}',
                           'keywords': 'NXP MCX N MCXN94x MCXN54x Cortex-M33 ' + package.split()[0],
                           'license': NXP_LICENSE, 'source': 'NXP MCXN.kicad_sym (MCXN947' + suffix + ')'}
            symbols.append(s)
    for part, (flash, ram, mhz) in A_PARTS.items():
        for suffix, (package, footprint) in A_PACKAGES.items():
            s = json.loads(json.dumps(by_name['MCXA153' + suffix]))
            s['name'] = s['value'] = part + suffix
            s['footprint'] = footprint
            note = '' if part == 'MCXA153' else '; pins drawn as MCXA153'
            s['fields'] = {'manufacturer': 'NXP', 'datasheet': DS_A,
                           'description': f'NXP MCX {part[3:]}, Arm Cortex-M33 {mhz} MHz, {flash} KB flash, {ram} KB SRAM, USB FS, {package}{note}',
                           'keywords': 'NXP MCX A MCXA14x MCXA15x Cortex-M33 ' + package.split()[0],
                           'license': NXP_LICENSE, 'source': 'NXP MCXA.kicad_sym (MCXA153' + suffix + ')'}
            symbols.append(s)
    lib['symbols'] = symbols
    with open(out, 'w', encoding='utf-8') as f:
        json.dump(lib, f, ensure_ascii=False, separators=(',', ':'))
    print(f'fab_NXP_MCX: {len(symbols)} symbols, {len(lib["footprints"])} footprints, '
          f'{sum(1 for f in lib["footprints"] if f.get("model"))} with 3D')
    return 0


if __name__ == '__main__':
    sys.exit(main())
