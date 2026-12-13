#!/usr/bin/env python3
"""Gate drivers for GaN transistors (fab_GaN_DRV): land patterns, symbols and simple 3D models drawn from the
manufacturers' datasheets.

    python3 tools/gandrv/gandrv_library.py <ctrlboard-cli> [output.ctrllib]

EPC_GEN3D (or tools/ipm/gen3d) builds the STEP models; without it the footprints have none.

  LMG1210      Texas Instruments  WQFN-19 RVR0019A 4 x 3 mm   SNOSD12D, pages 23-25
  NCP51810     onsemi             QFN15 4 x 4 mm, case 485FN  98AON81104G
  STDRIVEG600  STMicroelectronics SO-16 3.9 x 9.9 mm          DS13548 Rev 1, page 21

uP1966E (uPI, sold by EPC) is in fab_EPC; uP1969 comes once its datasheet is at hand.
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'epc'))
from epc_library import box_symbol, write_library  # noqa: E402

DESIGN_NOTE = ('GaN gate: keep the gate loop and the power loop short and apart, the driver next to the transistor; '
               'bootstrap and supply capacitors right at the pins; return path on the first inner layer')

# name: (pin numbers by name, as the datasheet's pin table gives them)
LMG1210_PINS = {'1': 'NC', '2': 'VIN', '3': 'VSS', '4': 'VDD', '5': 'DHL', '6': 'DLH', '7': 'VSS', '8': 'LO', '9': 'HS',
                '10': 'HO', '11': 'NC', '12': 'HB', '13': 'HS', '14': 'NC1', '15': 'NC', '16': 'HS', '17': 'BST',
                '18': 'EN/HI', '19': 'PWM/LI', '20': 'VSS', '21': 'HS'}
NCP51810_PINS = {'1': 'VDDH', '2': 'HOSRC', '3': 'HOSNK', '4': 'SW', '5': 'VDDL', '6': 'LOSRC', '7': 'LOSNK', '8': 'PGND',
                 '9': 'DT', '10': 'SGND', '11': 'LIN', '12': 'HIN', '13': 'EN', '14': 'VDD', '15': 'VBST'}
STDRIVEG600_PINS = {'1': 'LIN', '2': 'SD/OD', '3': 'HIN', '4': 'VCC', '5': 'PVCC', '6': 'NC', '7': 'SGND', '8': 'NC',
                    '9': 'PGND', '10': 'LOFF', '11': 'LON', '12': 'NC', '13': 'OUT', '14': 'HOFF', '15': 'HON', '16': 'BOOT'}


def footprints(folder, steps, gen3d):
    """The land patterns in KiCad's form (Y down, top view), each with its model."""
    os.makedirs(folder, exist_ok=True)

    def model(name, lines):
        if not gen3d or not os.path.exists(gen3d):
            return
        spec = os.path.join(folder, name + '.gen')
        with open(spec, 'w') as f:
            f.write('\n'.join(lines) + '\n')
        subprocess.run([gen3d, spec, os.path.join(steps, name + '.step'), name], stdout=subprocess.DEVNULL, check=True)

    def write(name, descr, pads, body, courtyard, pin1):
        w, h = body
        cw, ch = courtyard
        sx, sy = w / 2 + 0.1, h / 2 + 0.1
        silk = [f'  (fp_line (start {a[0]:.3f} {a[1]:.3f}) (end {b[0]:.3f} {b[1]:.3f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))'
                for a, b in (((-sx, -sy), (-sx + 0.3, -sy)), ((sx, -sy), (sx - 0.3, -sy)), ((sx, -sy), (sx, -sy + 0.3)),
                             ((-sx, sy), (-sx + 0.3, sy)), ((-sx, sy), (-sx, sy - 0.3)), ((sx, sy), (sx - 0.3, sy)), ((sx, sy), (sx, sy - 0.3)))]
        text = [f'(footprint "{name}" (version 20240108) (generator "ctrlboard-gandrv") (layer "F.Cu")',
                f'  (descr "{descr}")', '  (attr smd)',
                f'  (fp_text reference "REF**" (at 0 {-ch / 2 - 0.6:.3f}) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))',
                f'  (fp_text value "{name}" (at 0 {ch / 2 + 0.6:.3f}) (layer "F.Fab") (effects (font (size 0.8 0.8) (thickness 0.12))))',
                f'  (fp_rect (start {-w / 2:.4f} {-h / 2:.4f}) (end {w / 2:.4f} {h / 2:.4f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
                f'  (fp_rect (start {-cw / 2:.4f} {-ch / 2:.4f}) (end {cw / 2:.4f} {ch / 2:.4f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
                f'  (fp_circle (center {pin1[0]:.3f} {pin1[1]:.3f}) (end {pin1[0] + 0.1:.3f} {pin1[1]:.3f}) (stroke (width 0.12) (type solid)) (fill solid) (layer "F.SilkS"))']
        text += silk + pads
        text.append(f'  (model "{name}.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))')
        text.append(')')
        with open(os.path.join(folder, name + '.kicad_mod'), 'w') as f:
            f.write('\n'.join(text) + '\n')

    def pad(number, x, y, w, h, extra='', shape='roundrect (roundrect_rratio 0.2)'):
        return f'  (pad "{number}" smd {shape} (at {x:.4f} {y:.4f}) (size {w} {h}) (layers "F.Cu" "F.Paste" "F.Mask"){extra})'

    # LMG1210, RVR0019A (example board layout, page 24): side pads 0.6 x 0.25 at +-1.9, top and bottom rows at
    # +-1.4, 0.5 apart; thermal pads 1.2 x 1.7 (VSS, centre -0.75) and 0.75 x 1.7 (HS, centre +0.975),
    # printed 83 % (0.125 mm stencil).
    pads, pins3d = [], []
    for k in range(1, 6):                       # 1..5 down the left side
        pads.append(pad(k, -1.9, -1.0 + (k - 1) * 0.5, 0.6, 0.25)); pins3d.append((-1.9, -1.0 + (k - 1) * 0.5, 0.6, 0.25))
    for k, x in zip(range(6, 11), (-1.25, -0.75, -0.25, 0.75, 1.25)):   # 6..10 along the bottom
        pads.append(pad(k, x, 1.4, 0.25, 0.6)); pins3d.append((x, 1.4, 0.25, 0.6))
    for k in range(11, 16):                     # 11..15 up the right side
        pads.append(pad(k, 1.9, 1.0 - (k - 11) * 0.5, 0.6, 0.25)); pins3d.append((1.9, 1.0 - (k - 11) * 0.5, 0.6, 0.25))
    for k, x in zip(range(16, 20), (1.25, -0.25, -0.75, -1.25)):        # 16..19 along the top, right to left
        pads.append(pad(k, x, -1.4, 0.25, 0.6)); pins3d.append((x, -1.4, 0.25, 0.6))
    pads.append(pad(20, -0.75, 0, 1.2, 1.7, ' (solder_paste_margin -0.045)', 'rect'))
    pads.append(pad(21, 0.975, 0, 0.75, 1.7, ' (solder_paste_margin -0.04)', 'rect'))
    write('WQFN-19_4x3mm_P0.5mm_TI_RVR', 'TI RVR0019A WQFN-19 4 x 3 x 0.8 mm, two thermal pads (LMG1210), land pattern of the datasheet',
          pads, (4.0, 3.0), (4.8, 3.8), (-2.35, -1.55))
    model('WQFN-19_4x3mm_P0.5mm_TI_RVR', ['body 0 0 4.0 3.0 0.02 0.75', 'mark -1.5 -1.0 0.12 0.75'] +
          [f'pin {x} {y} {w * 0.6} {h * 0.6} 0 0.02' for x, y, w, h in pins3d] +
          ['pin -0.75 0 1.2 1.7 0 0.02', 'pin 0.975 0 0.75 1.7 0 0.02'])

    # NCP51810, case 485FN (recommended mounting footprint): pads 0.75 x 0.32, 4.60 over the outer ends, 0.5 apart.
    c = 2.3 - 0.375
    pads, pins3d = [], []
    places = ([(k, -c, -1.0 + (k - 1) * 0.5, 'h') for k in range(1, 5)] +
              [(k, -0.5 + (k - 5) * 0.5, c, 'v') for k in range(5, 9)] +
              [(k, c, 1.0 - (k - 9) * 0.5, 'h') for k in range(9, 14)] +
              [(14, 1.0, -c, 'v'), (15, -1.0, -c, 'v')])
    for k, x, y, o in places:
        w, h = (0.75, 0.32) if o == 'h' else (0.32, 0.75)
        pads.append(pad(k, x, y, w, h, shape='rect'))
        pins3d.append((x + (0.05 if x > 0 else -0.05) * (o == 'h'), y + (0.05 if y > 0 else -0.05) * (o == 'v'),
                       0.4 if o == 'h' else 0.25, 0.25 if o == 'h' else 0.4))
    write('QFN-15_4x4mm_P0.5mm_onsemi_485FN', 'onsemi QFN15 4 x 4 x 0.85 mm, case 485FN (NCP51810), recommended mounting footprint',
          pads, (4.0, 4.0), (5.2, 5.2), (-2.45, -1.6))
    model('QFN-15_4x4mm_P0.5mm_onsemi_485FN', ['body 0 0 4.0 4.0 0.02 0.85', 'mark -1.5 -1.5 0.15 0.85'] +
          [f'pin {x} {y} {w} {h} 0 0.02' for x, y, w, h in pins3d])

    # STDRIVEG600, SO-16 (suggested land pattern): pads 1.25 x 0.55 between 4.1 and 6.6, 1.27 apart.
    pads, pins3d = [], []
    for k in range(1, 17):
        left = k <= 8
        y = (-4.445 + (k - 1) * 1.27) if left else (4.445 - (k - 9) * 1.27)
        x = -2.675 if left else 2.675
        pads.append(pad(k, x, y, 1.25, 0.55, shape='roundrect (roundrect_rratio 0.25)'))
        pins3d.append((x, y))
    write('SOIC-16_3.9x9.9mm_P1.27mm_ST', 'ST SO-16 3.9 x 9.9 x 1.75 mm (STDRIVEG600), suggested land pattern of the datasheet',
          pads, (3.9, 9.9), (7.2, 10.4), (-3.5, -4.9))
    model('SOIC-16_3.9x9.9mm_P1.27mm_ST', ['body 0 0 3.9 9.9 0.1 1.6', 'mark -1.2 -4.2 0.25 1.6'] +
          [f'pin {(x / abs(x)) * 2.45} {y} 1.1 0.42 0 0.22' for x, y in pins3d] +
          [f'pin {(x / abs(x)) * 2.0} {y} 0.25 0.42 0.22 0.85' for x, y in pins3d])


def symbol(name, pins, left, right, footprint):
    kind = lambda n: ('no_connect' if n.startswith('NC') else
                      'input' if n in ('PWM/LI', 'EN/HI', 'DHL', 'DLH', 'LIN', 'HIN', 'EN', 'DT', 'SD/OD') else
                      'output' if n in ('HO', 'LO', 'HOSRC', 'HOSNK', 'LOSRC', 'LOSNK', 'HON', 'HOFF', 'LON', 'LOFF', 'VDDH', 'VDDL') else
                      'power_in')
    numbers = lambda n: [k for k, v in pins.items() if v == n]
    # Every pin its own row: one name on several pins (VSS, HS, NC) shows all their numbers.
    rows = lambda names: [([k], n, kind(n)) for n in names for k in numbers(n)]
    sym = box_symbol(name, rows(left), rows(right), footprint)
    if name == 'STDRIVEG600':
        for p in sym['pins']:
            if p['name'] == 'SD/OD':
                p['type'] = 'bidirectional'
    return sym


PARTS = [
    ('LMG1210', LMG1210_PINS, ['PWM/LI', 'EN/HI', 'DHL', 'DLH', 'VIN', 'VDD', 'VSS', 'NC', 'NC1'],
     ['HB', 'HO', 'HS', 'BST', 'LO'], 'WQFN-19_4x3mm_P0.5mm_TI_RVR',
     {'description': '200 V half-bridge driver for GaN FETs, 1.5/3 A, 50 MHz, adjustable dead time, internal 5 V LDO',
      'manufacturer': 'Texas Instruments', 'Voltage': '200 V', 'Drive current': '1.5 A source / 3 A sink',
      'Supply': 'VIN 6-18 V (internal LDO to 5 V) or VDD 5 V', 'Package': 'WQFN-19 4 x 3 x 0.8 mm (RVR)',
      'Product page': 'https://www.ti.com/product/LMG1210', 'datasheet': 'https://www.ti.com/lit/gpn/lmg1210',
      'PSPICE model': 'https://www.ti.com/lit/zip/snom677',
      # TI's model (C) TI, all rights reserved: not copied here. Paste LMG1210_TRANS.lib of the zip into the
      # field spice_lib and the part simulates (checked in ngspice: PWM mode, LO and HO 5 V, VDD 5.0 V from VIN 12 V).
      'spice_model': 'LMG1210', 'spice_dialect': 'pspice',
      'spice_pins': '12 10 19 9 13 16 14 21 20 2 8 5 6 4 3 7 18 1 11 15 17',
      'Model note': 'Download the PSPICE model (SNOM677), paste LMG1210_TRANS.lib into the field spice_lib',
      'Layout note': 'Both thermal pads soldered (VSS and HS), vias 0.2 mm in them optional; HO-LO capacitance < 1 pF, keep HS copper small'}),
    ('NCP51810', NCP51810_PINS, ['HIN', 'LIN', 'EN', 'DT', 'VDD', 'SGND'],
     ['VBST', 'VDDH', 'HOSRC', 'HOSNK', 'SW', 'VDDL', 'LOSRC', 'LOSNK', 'PGND'], 'QFN-15_4x4mm_P0.5mm_onsemi_485FN',
     {'description': '150 V half-bridge driver for GaN HEMT, 1/2 A, regulated 5.2 V gate rails, programmable dead time',
      'manufacturer': 'onsemi', 'mpn': 'NCP51810AMNTWG', 'Voltage': '150 V', 'Drive current': '1 A source / 2 A sink',
      'Supply': 'VDD 12 V (UVLO 8.5/8 V)', 'Package': 'QFN15 4 x 4 x 0.85 mm (case 485FN)',
      'Product page': 'https://www.onsemi.com/products/power-management/gate-drivers/ncp51810',
      'datasheet': 'https://www.onsemi.com/download/data-sheet/pdf/ncp51810-d.pdf',
      'Layout note': 'CVDD > 100 nF ceramic at VDD-SGND; VDDH and VDDL capacitors at their pins; separate source/sink resistors per output'}),
    ('STDRIVEG600', STDRIVEG600_PINS, ['HIN', 'LIN', 'SD/OD', 'VCC', 'PVCC', 'SGND', 'NC'],
     ['BOOT', 'HON', 'HOFF', 'OUT', 'LON', 'LOFF', 'PGND'], 'SOIC-16_3.9x9.9mm_P1.27mm_ST',
     {'description': '600 V half-bridge driver for GaN and Si FETs, 5.5/6 A at 15 V, separate on/off outputs, interlock, SD/OD',
      'manufacturer': 'STMicroelectronics', 'Voltage': '600 V (bus up to 500 V)',
      'Drive current': '1.3/2.4 A at 6 V, 5.5/6 A at 15 V (source/sink)', 'Supply': 'VCC, PVCC 5-20 V',
      'Package': 'SO-16 3.9 x 9.9 mm', 'Product page': 'https://www.st.com/en/power-management/stdriveg600.html',
      'datasheet': 'https://www.st.com/resource/en/datasheet/stdriveg600.pdf',
      'Layout note': 'Gate return high side to OUT, low side to PGND, on their own traces from the transistor source (Kelvin if it has one)'}),
]


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    cli = sys.argv[1]
    output = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, '..', '..', 'libraries', 'ctrlLIBRARY', 'fab_GaN_DRV.ctrllib')
    gen3d = os.environ.get('EPC_GEN3D', os.path.join(HERE, '..', 'ipm', 'gen3d'))
    with tempfile.TemporaryDirectory() as work:
        steps, kicad = os.path.join(work, 'step'), os.path.join(work, 'kicad')
        os.makedirs(steps)
        footprints(kicad, steps, gen3d)
        raw = os.path.join(work, 'raw.ctrllib')
        subprocess.run([cli, 'convert-kicad', kicad, '--models', steps, '-o', raw], check=True, stdout=subprocess.DEVNULL)
        lib = json.load(open(raw))
        lib['symbols'] = []
        for name, pins, left, right, fp, fields in PARTS:
            sym = symbol(name, pins, left, right, fp)
            sym['fields'] = dict(fields)
            sym['fields'].setdefault('mpn', name)
            sym['fields'].update({'source': 'ctrlLIBRARY, fab_GaN_DRV', 'Case': fp, 'Design note': DESIGN_NOTE})
            lib['symbols'].append(sym)
        for f in lib['footprints']:
            f.setdefault('fields', {})['source'] = 'ctrlLIBRARY, fab_GaN_DRV'
        write_library(lib, output)
        models = raw[:-len('.ctrllib')] + '.ctrlmodels'
        if os.path.exists(models):
            import shutil
            shutil.copy(models, output[:-len('.ctrllib')] + '.ctrlmodels')
    print(f'symbols: {len(lib["symbols"])}, footprints: {len(lib["footprints"])}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
