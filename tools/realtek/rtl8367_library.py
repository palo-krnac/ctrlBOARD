#!/usr/bin/env python3
"""Ethernet switch controllers (fab_ETH_SW): land pattern, symbol and simple 3D model drawn from the datasheet.

    python3 tools/realtek/rtl8367_library.py <ctrlboard-cli> [output.ctrllib]

EPC_GEN3D (or tools/ipm/gen3d) builds the STEP model; without it the footprint has none.

  RTL8367RB-CG  Realtek  LQFP-128 E-PAD 14 x 14 mm, 0.4 mm  RTL8367RB datasheet Rev. 1.0 (9 June 2011),
                                                            Table 1 (pin assignments), section 13 (mechanical)
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'epc'))
from epc_library import write_library  # noqa: E402

G = 2540000          # the schematic grid, nm
CHAR = 1.27 * 0.72   # mm a letter of a pin name takes, roughly
SOURCE = 'ctrlLIBRARY, fab_ETH_SW'
DATASHEET = 'https://file.elecfans.com/web2/M00/72/DB/pYYBAGNUvAKAOjMXABIoLdzifOI547.pdf'

# RTL8367RB, Table 1: pin number, name, type as the datasheet gives it (AP analog supply, P digital supply,
# AG/G ground, AI/O analog in/out, AO analog out, I input, O output, I/O, PU internal pull-up, IS Schmitt input).
# Pin 118 is PLLGND0 in Table 1 and PLLVDDL0 in Table 13: Table 1 is taken (pin 116 is PLLVDDL0 already).
RTL8367RB = """
1 AVDDH AP|2 P3MDIAP AI/O|3 P3MDIAN AI/O|4 P3MDIBP AI/O|5 P3MDIBN AI/O|6 AVDDL AP|7 P3MDICP AI/O|8 P3MDICN AI/O
9 P3MDIDP AI/O|10 P3MDIDN AI/O|11 AVDDH AP|12 AGND AG|13 MDIREF AO|14 AVDDL AP|15 RTT1 AO|16 RTT2 AO|17 AVDDH AP
18 DVDDIO P|19 INTERRUPT OPU|20 DIS_LPD/BUZZER I/OPU|21 DVDDL P|22 RESERVED IPU|23 AVDDH AP|24 P4MDIAP AI/O
25 P4MDIAN AI/O|26 P4MDIBP AI/O|27 P4MDIBN AI/O|28 AVDDL AP|29 P4MDICP AI/O|30 P4MDICN AI/O|31 P4MDIDP AI/O
32 P4MDIDN AI/O|33 AVDDH AP|34 PLLVDDL1 AP|35 RESERVED AO|36 AVDDH AP|37 RESERVED AO|38 RESERVED AO|39 DVDDIO_2 P
40 E2_CRS/M2M_CRS/RESERVED I|41 E2_DO3/RG2_TXD3/M2M_TXD3/M2P_RXD3 I/O|42 E2_DO2/RG2_TXD2/M2M_TXD2/M2P_RXD2 I/O
43 E2_DO1/RG2_TXD1/M2M_TXD1/M2P_RXD1 O|44 E2_DO0/RG2_TXD0/M2M_TXD0/M2P_RXD0 O|45 E2_DOEN/RG2_TXCTL/M2M_TXEN/M2P_RXDV I/O
46 E2_GOCLK/RG2_TXCLK/M2M_TXCLK/M2P_RXCLK I/O|47 E2_DICLK/RG2_RXCLK/M2M_RXCLK/M2P_TXCLK I/O
48 E2_DIDV/RG2_RXCTL/M2M_RXDV/M2P_TXEN I|49 E2_DI0/RG2_RXD0/M2M_RXD0/M2P_TXD0 I/O|50 E2_DI1/RG2_RXD1/M2M_RXD1/M2P_TXD1 I/O
51 E2_DI2/RG2_RXD2/M2M_RXD2/M2P_TXD2 I/O|52 E2_DI3/RG2_RXD3/M2M_RXD3/M2P_TXD3 I/O|53 DVDDL P|54 DVDDIO_2 P|55 DVDDIO_1 P
56 E1_CRS/M1M_CRS I|57 E1_DO3/RG1_TXD3/M1M_TXD3/M1P_RXD3 O|58 E1_DO2/RG1_TXD2/M1M_TXD2/M1P_RXD2 O
59 E1_DO1/RG1_TXD1/M1M_TXD1/M1P_RXD1 O|60 E1_DO0/RG1_TXD0/M1M_TXD0/M1P_RXD0 O|61 E1_DOEN/RG1_TXCTL/M1M_TXEN/M1P_RXDV O
62 E1_GOCLK/RG1_TXCLK/M1M_TXCLK/M1P_RXCLK I/O|63 E1_DICLK/RG1_RXCLK/M1M_RXCLK/M1P_TXCLK I/O
64 E1_DIDV/RG1_RXCTL/M1M_RXDV/M1P_TXEN I|65 E1_DI0/RG1_RXD0/M1M_RXD0/M1P_TXD0 I|66 E1_DI1/RG1_RXD1/M1M_RXD1/M1P_TXD1 I
67 E1_DI2/RG1_RXD2/M1M_RXD2/M1P_TXD2 I|68 E1_DI3/RG1_RXD3/M1M_RXD3/M1P_TXD3 I|69 DVDDIO_1 P|70 DVDDIO_0 P|71 DVDDL P
72 P4LED2/DIS_SPIS I/OPU|73 P4LED0/EEPROM_MOD I/OPU|74 P4LED1 I/OPU|75 P3LED1 I/OPU|76 P3LED2/RESERVED I/OPU|77 P3LED0/RESERVED I/OPU
78 P2LED2/DIS_8051 I/OPU|79 P2LED0/DISAUTOLOAD I/OPU|80 P2LED1 I/OPU|81 P1LED2/RESERVED I/OPU|82 P1LED0/RESERVED I/OPU|83 P1LED1 I/OPU
84 P0LED2/EN_PHY I/OPU|85 P0LED1/LED_DA I/OPU|86 P0LED0/LED_CK/SMI_SEL I/OPU|87 DVDDL P|88 AVDDH AP|89 XTALO AO|90 XTALI AI
91 nRESET IS|92 SPIS_CSI I|93 SPIS_CK/SCK/MMD_MDC I/OPU|94 SPIS_DI/SDA/MMD_MDIO I/OPU|95 SPIS_DO O|96 AVDDH AP
97 P0MDIAP AI/O|98 P0MDIAN AI/O|99 P0MDIBP AI/O|100 P0MDIBN AI/O|101 AVDDL AP|102 P0MDICP AI/O|103 P0MDICN AI/O
104 P0MDIDP AI/O|105 P0MDIDN AI/O|106 AVDDH AP|107 P1MDIAP AI/O|108 P1MDIAN AI/O|109 P1MDIBP AI/O|110 P1MDIBN AI/O
111 AVDDL AP|112 P1MDICP AI/O|113 P1MDICN AI/O|114 P1MDIDP AI/O|115 P1MDIDN AI/O|116 PLLVDDL0 AP|117 ATESTCK0 AO
118 PLLGND0 AG|119 AVDDH AP|120 P2MDIAP AI/O|121 P2MDIAN AI/O|122 P2MDIBP AI/O|123 P2MDIBN AI/O|124 AVDDL AP
125 P2MDICP AI/O|126 P2MDICN AI/O|127 P2MDIDP AI/O|128 P2MDIDN AI/O|129 GND G
"""


def pins_of(table):
    out = []
    for entry in re.split(r'[|\n]', table.strip()):
        entry = entry.strip()
        if entry:
            number, name, kind = entry.split()
            out.append((number, name, kind))
    numbers = [int(n) for n, _, _ in out]
    assert numbers == list(range(1, 130)), 'every pin of the 128 and the exposed pad, once'
    return out


def kind(name, datasheet_type):
    """The electrical type in the program's words."""
    if name.startswith('RESERVED') or name in ('RTT1', 'RTT2'):
        # Reserved for internal use, left floating (Table 12): RTT1 and RTT2 too.
        return 'no_connect' if datasheet_type in ('AO', 'O') else 'passive'
    if datasheet_type in ('AP', 'P', 'AG', 'G'):
        return 'power_in'
    if 'MDI' in name and datasheet_type == 'AI/O':
        return 'passive'          # the pairs to the magnetics
    return {'I': 'input', 'IS': 'input', 'IPU': 'input', 'AI': 'input', 'O': 'output', 'OPU': 'output', 'AO': 'output',
            'I/O': 'bidirectional', 'I/OPU': 'bidirectional', 'AI/O': 'bidirectional'}.get(datasheet_type, 'passive')


def footprint(folder, steps, gen3d):
    """LQFP-128 with the exposed pad, in KiCad's form (Y down, top view). MS-026: body 14 x 14 mm, 16 x 16 over the
    lead tips, 0.4 mm pitch, leads 0.18 mm (0.13-0.23) wide and 0.60 mm (0.45-0.75) long, exposed pad 5.5 mm
    (5.0-6.0). Land pattern as KiCad's LQFP-128_14x14mm_P0.4mm: pads 1.525 x 0.25 centred 7.6625 mm off the middle."""
    os.makedirs(folder, exist_ok=True)
    name = 'LQFP-128-1EP_14x14mm_P0.4mm_EP5.5x5.5mm'
    pads, leads = [], []

    def pad(number, x, y, w, h):
        pads.append(f'  (pad "{number}" smd roundrect (at {x:.4f} {y:.4f}) (size {w} {h}) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25))')

    c, first = 7.6625, -6.2   # 32 pins a side: from -6.2 to +6.2
    for k in range(32):
        t = first + k * 0.4
        pad(1 + k, -c, t, 1.525, 0.25); leads.append((-7.5, t, 1.0, 0.18))       # left, down
        pad(33 + k, t, c, 0.25, 1.525); leads.append((t, 7.5, 0.18, 1.0))        # bottom, to the right
        pad(65 + k, c, -t, 1.525, 0.25); leads.append((7.5, -t, 1.0, 0.18))      # right, up
        pad(97 + k, -t, -c, 0.25, 1.525); leads.append((-t, -7.5, 0.18, 1.0))    # top, to the left
    # The exposed pad (pin 129, GND): soldered whole; its paste 0.6 mm smaller all round (about 60 % of the
    # area), so the part does not float on it.
    pads.append('  (pad "129" smd rect (at 0 0) (size 5.5 5.5) (layers "F.Cu" "F.Paste" "F.Mask") (solder_paste_margin -0.6) (zone_connect 2))')
    for x in (-1.8, -0.6, 0.6, 1.8):
        for y in (-1.8, -0.6, 0.6, 1.8):
            pads.append(f'  (pad "129" thru_hole circle (at {x} {y}) (size 0.6 0.6) (drill 0.3) (layers "*.Cu") (zone_connect 2))')
    silk = []
    s, e = 7.1, 6.5   # the body outline beside the pads: a corner piece at each corner, pin 1 marked by a line
    for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        silk.append(((sx * s, sy * s), (sx * e, sy * s)))
        silk.append(((sx * s, sy * s), (sx * s, sy * e)))
    silk.append(((-7.1, -6.5), (-8.425, -6.5)))
    text = [f'(footprint "{name}" (version 20240108) (generator "ctrlboard-realtek") (layer "F.Cu")',
            '  (descr "LQFP-128 E-PAD 14 x 14 x 1.6 mm, 0.4 mm pitch, exposed pad 5.5 x 5.5 mm (Realtek RTL8367RB), MS-026")',
            '  (attr smd)',
            '  (fp_text reference "REF**" (at 0 -9.4) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
            f'  (fp_text value "{name}" (at 0 9.4) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
            '  (fp_poly (pts (xy -6 -7) (xy 7 -7) (xy 7 7) (xy -7 7) (xy -7 -6)) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
            '  (fp_rect (start -8.68 -8.68) (end 8.68 8.68) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))']
    text += [f'  (fp_line (start {a[0]} {a[1]}) (end {b[0]} {b[1]}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))' for a, b in silk]
    text += pads
    text.append(f'  (model "{name}.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))')
    text.append(')')
    with open(os.path.join(folder, name + '.kicad_mod'), 'w') as f:
        f.write('\n'.join(text) + '\n')
    if gen3d and os.path.exists(gen3d):
        spec = os.path.join(folder, name + '.gen')
        lines = ['body 0 0 14 14 0.1 1.5', 'mark -6.0 -6.0 0.4 1.5', 'pin 0 0 5.5 5.5 0 0.1']
        lines += [f'pin {x} {y} {w} {h} 0 0.15' for x, y, w, h in leads]
        with open(spec, 'w') as f:
            f.write('\n'.join(lines) + '\n')
        subprocess.run([gen3d, spec, os.path.join(steps, name + '.step'), name], stdout=subprocess.DEVNULL, check=True)
    return name


def natural(name):
    return [int(s) if s.isdigit() else s for s in re.split(r'(\d+)', name)]


def unit(left, right, title, number, out):
    """A box with the groups of the left and right column (a free row between groups), its title at the top."""
    def wide(column):
        names = [n for g in column for _, n, _ in g]
        return max([len(n) for n in names] or [0]) * CHAR
    inner = max(wide(left) + wide(right) + (5.08 if left and right else 2.54), len(title) * CHAR * 1.3 + 5.08, 20.32)
    half = -(-inner / 2 // 2.54) * 2.54 * 1e6
    rows = lambda column: sum(len(g) for g in column) + max(0, len(column) - 1)
    height = max(rows(left), rows(right)) + 2
    top = (height // 2 + 1) * G
    bottom = top - (height + 1) * G
    out['graphics'].append({'filled': False, 'rect': [-half, top, half, bottom], 'unit': number})
    out['graphics'].append({'at': [0, top - G], 'size': 1270000, 'text': title, 'unit': number})
    for column, side in ((left, -1), (right, 1)):
        y = top - 2 * G
        for i, g in enumerate(column):
            if i:
                y -= G
            for number_, name, kind_ in g:
                out['pins'].append({'angle': 0 if side < 0 else 180, 'at': [side * (half + G), y], 'length': G, 'name': name,
                                    'number': number_, 'type': kind_, 'unit': number})
                y -= G


def symbol(name, footprint_name, pins):
    """One unit for each of the five PHY ports, one for each of the two MAC ports (RGMII/MII), one for the LEDs,
    one for clock, reset and management, one for the supplies."""
    s = {'name': name, 'value': name, 'prefix': 'U', 'footprint': footprint_name, 'pins': [], 'graphics': [], 'fields': {}}
    entries = [(n, nm, kind(nm, t)) for n, nm, t in pins]
    by = lambda test: [e for e in entries if test(e[1])]
    used = set()

    def take(test):
        got = [e for e in by(test) if e[0] not in used]
        used.update(e[0] for e in got)
        return got
    number = 1
    for port in range(5):
        mdi = take(lambda n, p=port: n.startswith(f'P{p}MDI'))
        mdi.sort(key=lambda e: natural(e[1]))
        unit([mdi], [], f'PORT {port} (PHY)', number, s)
        number += 1
    for mac in (1, 2):
        group = take(lambda n, m=mac: n.startswith(f'E{m}_'))
        outs = sorted([e for e in group if '_DO' in e[1].split('/')[0] or 'GOCLK' in e[1]], key=lambda e: natural(e[1]))
        ins = sorted([e for e in group if e not in outs], key=lambda e: natural(e[1]))
        unit([ins], [outs], f'EXT {mac} (RGMII/MII)', number, s)
        number += 1
    leds = sorted(take(lambda n: re.match(r'P\dLED', n) is not None), key=lambda e: natural(e[1]))
    unit([leds[:8]], [leds[8:]], 'LED, STRAPS', number, s)
    number += 1
    supplies = sorted(take(lambda n: n.startswith(('AVDD', 'DVDD', 'PLLVDD'))), key=lambda e: natural(e[1]))
    grounds = sorted(take(lambda n: 'GND' in n), key=lambda e: natural(e[1]))
    rest = sorted([e for e in entries if e[0] not in used], key=lambda e: natural(e[1]))
    reserved = [e for e in rest if e[1].startswith('RESERVED')]
    system = [e for e in rest if not e[1].startswith('RESERVED')]
    unit([system], [reserved], 'SYSTEM, MANAGEMENT', number, s)
    number += 1
    unit([supplies], [grounds], 'POWER', number, s)
    s['units'] = number
    assert len(s['pins']) == 129
    return s


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    cli = sys.argv[1]
    output = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, '..', '..', 'libraries', 'ctrlLIBRARY', 'fab_ETH_SW.ctrllib')
    gen3d = os.environ.get('EPC_GEN3D', os.path.join(HERE, '..', 'ipm', 'gen3d'))
    pins = pins_of(RTL8367RB)
    with tempfile.TemporaryDirectory() as work:
        steps, kicad = os.path.join(work, 'step'), os.path.join(work, 'kicad')
        os.makedirs(steps)
        fp = footprint(kicad, steps, gen3d)
        raw = os.path.join(work, 'raw.ctrllib')
        subprocess.run([cli, 'convert-kicad', kicad, '--models', steps, '-o', raw], check=True, stdout=subprocess.DEVNULL)
        lib = json.load(open(raw))
        sym = symbol('RTL8367RB', fp, pins)
        sym['fields'] = {
            'description': 'Layer 2 managed 5+2-port 10/100/1000M Ethernet switch: 5 Gigabit PHYs, 2 extension ports '
                           '(RGMII/MII/RMII), 8051, 2K-entry MAC table, VLAN, QoS, IEEE 802.3az',
            'manufacturer': 'Realtek Semiconductor', 'mpn': 'RTL8367RB-CG', 'datasheet': DATASHEET,
            'Package': 'LQFP-128 E-PAD 14 x 14 mm, 0.4 mm pitch, exposed pad GND',
            'Supply': 'AVDDH, DVDDIO 3.3 V (3.135-3.465); DVDDIO_1, DVDDIO_2 3.3 V or 2.5 V for the extension ports; '
                      'DVDDL, AVDDL, PLLVDDL0/1 1.0 V (0.95-1.05) (Table 37)',
            'Clock': 'XTALI/XTALO 25 MHz +/-50 ppm crystal or oscillator (Table 11)',
            'Pin note': 'Pin 118 is PLLGND0 in Table 1 of the datasheet and PLLVDDL0 in Table 13; Table 1 is used here',
            'Design note': 'Exposed pad to ground with vias; MDI pairs 100 ohm differential to the magnetics; '
                           '2.49 kohm 1 % from MDIREF to GND; RTT1, RTT2, ATESTCK0 and RESERVED 35, 37, 38 '
                           'floating; pin 40 (E2_CRS/RESERVED) to GND through 1 kohm; P1LED0 (82) and P3LED0 (77) '
                           'to GND through 4.7 kohm; LED pins are also straps read at reset (Tables 3, 8)',
            'source': SOURCE, 'Case': fp, 'license': 'GPL-3.0 (drawn by ctrlBOARD from the datasheet)'}
        lib['symbols'] = [sym]
        for f in lib['footprints']:
            f.setdefault('fields', {})['source'] = SOURCE
        write_library(lib, output)
        models = raw[:-len('.ctrllib')] + '.ctrlmodels'
        if os.path.exists(models):
            shutil.copy(models, output[:-len('.ctrllib')] + '.ctrlmodels')
    print(f'symbols: {len(lib["symbols"])}, footprints: {len(lib["footprints"])}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
