#!/usr/bin/env python3
"""Builds the IPM library (libraries/ctrlLIBRARY/fab_IPM): footprints, symbols and 3D models of
intelligent power modules, from the data below and the makers' STEP models.

    tools/ipm/ipm_library.py <ctrlboard-cli> <folder with the STEP files> [<output .ctrllib>]

Pin places were measured on the makers' STEP models (pin tips) and checked against their outline
drawings; pin numbers and names come from the datasheets and application manuals named per package.
Footprints are seen from the top with the module on the top side (pins down through the board); a
module mounted under the board with its heat sink below is placed on the back side.
"""
import os, subprocess, sys, tempfile

MM = 1.0

# ---- packages -------------------------------------------------------------------------------------
# Each pin: number -> (x, y) in mm in KiCad coordinates (y down), drill, pad (w, h).
# 'step': file name of the maker's model; 'centre': model point that becomes the footprint origin;
# 'shoulder': model z of the pin stop (the board rests there).

def p633_pins(top_y, bottom_y):
    pins = {}
    for k in [3, 5, 7] + list(range(9, 22)):
        pins[k] = (-17.78 + (21 - k) * 1.778, top_y, 1.0, (1.4, 2.0))
    for k in [22, 23, 24, 26, 28, 30, 32, 36]:
        pins[k] = (-17.78 + (k - 22) * 2.54, bottom_y, 1.0, (1.8, 2.2))
    return pins

def p641_pins():
    pins = {}
    # Two staggered rows of control pins, 2.3 mm apart in each row, numbered from the high-voltage end.
    xs = [12.5, 11.35, 7.9, 6.75, 3.3, 2.15, -1.3, -2.45, -3.6, -4.75, -5.9, -7.05, -8.2, -9.35, -10.5, -11.65, -12.8, -13.95, -15.1]
    for i, k in enumerate(range(2, 21)):
        x = xs[i]
        inner = abs(round((x - 12.5) / 1.15)) % 2 == 0   # on the row at 11.75 (model) = nearer the body
        pins[k] = (x - 0.4, 11.75 if inner else 14.75, 0.8, (1.5, 1.5))
    for i, k in enumerate(range(21, 28)):
        pins[k] = (-15.0 + 5.0 * i - 0.4, -11.75, 1.0, (2.0, 2.4))
    return pins

def p642_pins():
    pins = {}
    for k in [2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 16, 18, 19, 21] + list(range(23, 32)):
        pins[k] = (-35.86 + (k - 2) * 2.54, 18.101, 1.2, (1.9, 2.4))
    for i, k in enumerate(range(32, 39)):   # N(W) at the low-voltage end, P at the high-voltage end
        pins[k] = (35.0 - 10.0 * i, -18.101, 2.1, (3.4, 3.4))
    return pins

PACKAGES = {
    'Fuji_P633A': dict(pins=p633_pins(14.6, -14.6), body=(43.0, 26.0), holes=[(-17.5, 0, 3.2), (17.5, 0, 3.2)],
                       step='6MBP15XSD060-50_P633A_3D-CAD_outline.stp', centre=(-13.15, -2.35), shoulder=3.894,
                       doc='Fuji Electric Small IPM P633A (application manual MT6M08855)'),
    'Fuji_P633C': dict(pins=p633_pins(14.65, -14.65), body=(43.0, 26.0), holes=[(-17.5, 0, 3.2), (17.5, 0, 3.2)],
                       step='6MBP15XSJ065-50_P633C_3D-CAD_outline.STEP', centre=(-26.76, -0.395), shoulder=-1.548,
                       doc='Fuji Electric Small IPM P633C (application manual MT6M16945)'),
    'Fuji_P641': dict(pins=p641_pins(), body=(32.8, 18.8), holes=[],
                      step='6MBP20XRVF065-50_P641_3D-CAD_outline.step', centre=(0.4, 0.0), shoulder=5.448,
                      doc='Fuji Electric Small IPM P641 (datasheet 6MBP20XRVF065-50)'),
    'Fuji_P642': dict(pins=p642_pins(), body=(79.0, 31.0), holes=[(-35.0, -2.8, 4.5), (35.0, -2.8, 4.5)],
                      step='6MBP50XTA065-50_P642_3D-CAD_outline.stp', centre=(0.0, 1.0), shoulder=8.394,
                      doc='Fuji Electric Small IPM P642 (application manual MT6M15234)'),
}

# ---- pin functions ----------------------------------------------------------------------------------
# number: (name, type, side) - side L (logic) or R (power)
P633_FUNCTIONS = {
    9: ('IN(HU)', 'input', 'L'), 10: ('IN(HV)', 'input', 'L'), 11: ('IN(HW)', 'input', 'L'),
    14: ('IN(LU)', 'input', 'L'), 15: ('IN(LV)', 'input', 'L'), 16: ('IN(LW)', 'input', 'L'),
    18: ('VFO', 'open_collector', 'L'), 19: ('IS', 'input', 'L'), 21: ('TEMP', 'output', 'L'),
    12: ('VCCH', 'power_in', 'L'), 17: ('VCCL', 'power_in', 'L'), 13: ('COM', 'power_in', 'L'), 20: ('COM', 'passive', 'L'),
    32: ('P', 'power_in', 'R'), 3: ('VB(U)', 'passive', 'R'), 30: ('U', 'power_out', 'R'), 24: ('N(U)', 'passive', 'R'),
    5: ('VB(V)', 'passive', 'R'), 28: ('V', 'power_out', 'R'), 23: ('N(V)', 'passive', 'R'),
    7: ('VB(W)', 'passive', 'R'), 26: ('W', 'power_out', 'R'), 22: ('N(W)', 'passive', 'R'), 36: ('NC', 'no_connect', 'R'),
}
P641_FUNCTIONS = {
    8: ('IN(HU)', 'input', 'L'), 9: ('IN(HV)', 'input', 'L'), 10: ('IN(HW)', 'input', 'L'),
    13: ('IN(LU)', 'input', 'L'), 14: ('IN(LV)', 'input', 'L'), 15: ('IN(LW)', 'input', 'L'),
    17: ('VFO', 'open_collector', 'L'), 18: ('IS', 'input', 'L'), 20: ('TEMP', 'output', 'L'),
    11: ('VCCH', 'power_in', 'L'), 16: ('VCCL', 'power_in', 'L'), 12: ('COM', 'power_in', 'L'), 19: ('COM', 'passive', 'L'),
    27: ('P', 'power_in', 'R'), 3: ('VB(U)', 'passive', 'R'), 2: ('VS(U)', 'passive', 'R'), 26: ('U', 'power_out', 'R'), 23: ('N(U)', 'passive', 'R'),
    5: ('VB(V)', 'passive', 'R'), 4: ('VS(V)', 'passive', 'R'), 25: ('V', 'power_out', 'R'), 22: ('N(V)', 'passive', 'R'),
    7: ('VB(W)', 'passive', 'R'), 6: ('VS(W)', 'passive', 'R'), 24: ('W', 'power_out', 'R'), 21: ('N(W)', 'passive', 'R'),
}
P642_FUNCTIONS = {
    2: ('IN(HU)', 'input', 'L'), 8: ('IN(HV)', 'input', 'L'), 14: ('IN(HW)', 'input', 'L'),
    29: ('IN(LU)', 'input', 'L'), 30: ('IN(LV)', 'input', 'L'), 31: ('IN(LW)', 'input', 'L'),
    28: ('VFO', 'open_collector', 'L'), 27: ('CFO', 'passive', 'L'), 26: ('IS', 'input', 'L'), 25: ('TEMP', 'output', 'L'),
    3: ('VCCH(U)', 'power_in', 'L'), 9: ('VCCH(V)', 'power_in', 'L'), 15: ('VCCH(W)', 'power_in', 'L'),
    23: ('VCCL', 'power_in', 'L'), 21: ('VSC', 'passive', 'L'), 16: ('COM', 'power_in', 'L'), 24: ('COM', 'power_in', 'L'),
    38: ('P', 'power_in', 'R'), 5: ('VB(U)', 'passive', 'R'), 6: ('VS(U)', 'passive', 'R'), 37: ('U', 'power_out', 'R'), 34: ('N(U)', 'passive', 'R'),
    11: ('VB(V)', 'passive', 'R'), 12: ('VS(V)', 'passive', 'R'), 36: ('V', 'power_out', 'R'), 33: ('N(V)', 'passive', 'R'),
    18: ('VB(W)', 'passive', 'R'), 19: ('VS(W)', 'passive', 'R'), 35: ('W', 'power_out', 'R'), 32: ('N(W)', 'passive', 'R'),
}
FUNCTIONS = {'Fuji_P633A': P633_FUNCTIONS, 'Fuji_P633C': P633_FUNCTIONS, 'Fuji_P641': P641_FUNCTIONS, 'Fuji_P642': P642_FUNCTIONS}

# ---- parts ------------------------------------------------------------------------------------------
def fuji(part, package, volts, amps, toh):
    features = 'temperature output, self shutdown on overheating (TOH)' if toh else 'temperature output'
    return dict(name=part, package=package, maker='Fuji Electric', volts=volts, amps=amps,
                description=f'IPM 3-phase inverter {volts} V {amps} A, X series Small IPM, {package.split("_")[1]}, {features}',
                datasheet=f'https://products.fujielectric.com/en/semiconductor/detail/{part}/')

PARTS = []
for amps in (15, 20, 30, 35):
    PARTS.append(fuji(f'6MBP{amps}XSJ065-50', 'Fuji_P633C', 650, amps, False))
    PARTS.append(fuji(f'6MBP{amps}XSK065-50', 'Fuji_P633C', 650, amps, True))
for amps in (15, 20, 30, 35):
    PARTS.append(fuji(f'6MBP{amps}XSD060-50', 'Fuji_P633A', 600, amps, False))
    PARTS.append(fuji(f'6MBP{amps}XSF060-50', 'Fuji_P633A', 600, amps, True))
PARTS.append(fuji('6MBP20XRVF065-50', 'Fuji_P641', 650, 20, True))
PARTS.append(fuji('6MBP30XRVF065-50', 'Fuji_P641', 650, 30, False))
PARTS.append(fuji('6MBP40XRVF065-50', 'Fuji_P641', 650, 40, False))
for amps in (50, 75):
    PARTS.append(fuji(f'6MBP{amps}XTA065-50', 'Fuji_P642', 650, amps, False))
    PARTS.append(fuji(f'6MBP{amps}XTC065-50', 'Fuji_P642', 650, amps, True))

# ---- writers ----------------------------------------------------------------------------------------
def q(text):
    return '"' + str(text).replace('\\', '\\\\').replace('"', '\\"') + '"'

def footprint(name, pkg):
    w, h = pkg['body']
    xs = [p[0] for p in pkg['pins'].values()]
    ys = [p[1] for p in pkg['pins'].values()]
    out = [f'(footprint {q(name)} (version 20240108) (generator "ctrlboard-ipm")',
           '  (layer "F.Cu")',
           f'  (descr {q(pkg["doc"])})',
           '  (attr through_hole)',
           f'  (fp_text reference "REF**" (at 0 {-h/2 - 1.5:.3f}) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
           f'  (fp_text value {q(name)} (at 0 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
           f'  (fp_rect (start {-w/2:.3f} {-h/2:.3f}) (end {w/2:.3f} {h/2:.3f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
           f'  (fp_rect (start {-w/2 - 0.12:.3f} {-h/2 - 0.12:.3f}) (end {w/2 + 0.12:.3f} {h/2 + 0.12:.3f}) (stroke (width 0.12) (type solid)) (fill none) (layer "F.SilkS"))']
    cx0 = min(min(xs) - 1.5, -w / 2) - 0.5; cx1 = max(max(xs) + 1.5, w / 2) + 0.5
    cy0 = min(min(ys) - 1.5, -h / 2) - 0.5; cy1 = max(max(ys) + 1.5, h / 2) + 0.5
    out.append(f'  (fp_rect (start {cx0:.3f} {cy0:.3f}) (end {cx1:.3f} {cy1:.3f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))')
    for x, y, d in pkg['holes']:
        out.append(f'  (fp_circle (center {x:.3f} {y:.3f}) (end {x + d/2:.3f} {y:.3f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))')
    # Pin 1 mark: a short line on the silkscreen beside the lowest pin number.
    first = min(pkg['pins'])
    fx, fy = pkg['pins'][first][0], pkg['pins'][first][1]
    sy = fy + (1.8 if fy > 0 else -1.8)
    out.append(f'  (fp_line (start {fx - 0.6:.3f} {sy:.3f}) (end {fx + 0.6:.3f} {sy:.3f}) (stroke (width 0.25) (type solid)) (layer "F.SilkS"))')
    for k in sorted(pkg['pins']):
        x, y, drill, (pw, ph) = pkg['pins'][k]
        shape = 'rect' if k == first else ('circle' if abs(pw - ph) < 1e-6 else 'oval')
        out.append(f'  (pad {q(k)} thru_hole {shape} (at {x:.3f} {y:.3f}) (size {pw:.3f} {ph:.3f}) (drill {drill:.3f}) (layers "*.Cu" "*.Mask"))')
    cx, cy = pkg['centre']
    out.append(f'  (model {q(pkg["step"])} (offset (xyz {-cx:.3f} {cy:.3f} {pkg["shoulder"]:.3f})) (scale (xyz 1 1 1)) (rotate (xyz 180 0 0)))')
    out.append(')')
    return '\n'.join(out) + '\n'

def symbol(part):
    pkg = part['package']
    functions = FUNCTIONS[pkg]
    left = [k for k in functions if functions[k][2] == 'L']
    right = [k for k in functions if functions[k][2] == 'R']
    order = lambda ks: ks   # as listed: grouped by function
    rows = max(len(left), len(right))
    step = 2.54
    top = (rows - 1) * step / 2
    width = 15.24
    out = [f'  (symbol {q(part["name"])} (in_bom yes) (on_board yes)']
    props = [('Reference', 'U'), ('Value', part['name']), ('Footprint', pkg), ('Datasheet', part['datasheet']),
             ('Description', part['description']), ('Manufacturer', part['maker']), ('MPN', part['name']),
             ('Voltage', f'{part["volts"]} V'), ('Current', f'{part["amps"]} A')]
    for i, (key, value) in enumerate(props):
        hide = ' hide' if i >= 2 else ''
        y = top + 3.81 if key == 'Reference' else (-top - 3.81 if key == 'Value' else 0)
        out.append(f'    (property {q(key)} {q(value)} (at 0 {y:.2f} 0) (effects (font (size 1.27 1.27)){hide}))')
    out.append(f'    (symbol {q(part["name"] + "_0_1")}')
    out.append(f'      (rectangle (start {-width/2:.2f} {top + step:.2f}) (end {width/2:.2f} {-top - step:.2f}) (stroke (width 0.254) (type default)) (fill (type background)))')
    out.append('    )')
    out.append(f'    (symbol {q(part["name"] + "_1_1")}')
    for side, keys in (('L', order(left)), ('R', order(right))):
        for i, k in enumerate(keys):
            name, kind, _ = functions[k]
            y = top - i * step
            x = -width / 2 - 5.08 if side == 'L' else width / 2 + 5.08
            angle = 0 if side == 'L' else 180
            hidden = ' hide' if kind == 'no_connect' else ''
            out.append(f'      (pin {kind} line (at {x:.2f} {y:.2f} {angle}) (length 5.08){hidden} (name {q(name)} (effects (font (size 1.27 1.27)))) (number {q(k)} (effects (font (size 1.27 1.27)))))')
    out.append('    )')
    out.append('  )')
    return '\n'.join(out)

def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    cli, models = sys.argv[1], sys.argv[2]
    output = sys.argv[3] if len(sys.argv) > 3 else os.path.join(os.path.dirname(__file__), '..', '..', 'libraries', 'ctrlLIBRARY', 'fab_IPM.ctrllib')
    with tempfile.TemporaryDirectory() as work:
        pretty = os.path.join(work, 'IPM.pretty')
        os.makedirs(pretty)
        for name, pkg in PACKAGES.items():
            with open(os.path.join(pretty, name + '.kicad_mod'), 'w') as f:
                f.write(footprint(name, pkg))
        with open(os.path.join(work, 'IPM.kicad_sym'), 'w') as f:
            f.write('(kicad_symbol_lib (version 20231120) (generator "ctrlboard-ipm")\n')
            f.write('\n'.join(symbol(p) for p in PARTS))
            f.write('\n)\n')
        return subprocess.call([cli, 'convert-kicad', pretty, os.path.join(work, 'IPM.kicad_sym'), '-o', os.path.abspath(output),
                                '--models', models, '--field', 'source=ctrlLIBRARY, fab_IPM'])

if __name__ == '__main__':
    sys.exit(main())
