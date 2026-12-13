#!/usr/bin/env python3
"""Builds the IPM library (libraries/ctrlLIBRARY/fab_IPM): footprints, symbols and 3D models of
intelligent power modules, from the data below and the makers' STEP models.

    tools/ipm/ipm_library.py <ctrlboard-cli> <folder with the STEP files> [<output .ctrllib>] [--private]

Mitsubishi Electric passes its CAD data (3D models included) on only with its consent; the author of
ctrlBOARD has it for this library. A package marked model_shared=False keeps its model out of the library
unless --private is given (a library one keeps for oneself).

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
                datasheet=f'https://americas.fujielectric.com/wp-content/uploads/2026/06/{part}.pdf',
                page=f'https://products.fujielectric.com/en/semiconductor/detail/{part}/')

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

def pin_list(pkg):
    """(number, x, y, drill, pad) for every pad; a terminal on two legs has two pads of one number."""
    pins = pkg['pins']
    if isinstance(pins, dict):
        return [(k,) + tuple(v) for k, v in sorted(pins.items())]
    return sorted(pins, key=lambda p: (p[0], p[1]))

def footprint(name, pkg):
    w, h = pkg['body']
    pads = pin_list(pkg)
    xs = [p[1] for p in pads]
    ys = [p[2] for p in pads]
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
    first = pads[0][0]
    fx, fy = pads[0][1], pads[0][2]
    sy = fy + (1.8 if fy > 0 else -1.8)
    out.append(f'  (fp_line (start {fx - 0.6:.3f} {sy:.3f}) (end {fx + 0.6:.3f} {sy:.3f}) (stroke (width 0.25) (type solid)) (layer "F.SilkS"))')
    for k, x, y, drill, (pw, ph) in pads:
        shape = 'rect' if k == first else ('circle' if abs(pw - ph) < 1e-6 else 'oval')
        # A pair of sizes is a slot (the maker's oblong hole), along the pad's x and y.
        hole = f'(drill oval {drill[0]:.3f} {drill[1]:.3f})' if isinstance(drill, tuple) else f'(drill {drill:.3f})'
        out.append(f'  (pad {q(k)} thru_hole {shape} (at {x:.3f} {y:.3f}) (size {pw:.3f} {ph:.3f}) {hole} (layers "*.Cu" "*.Mask"))')
    cx, cy = pkg['centre']
    if pkg.get('pins_down'):
        # The model stands as it is mounted (pins towards -z): only moved, its pin stop onto the board.
        out.append(f'  (model {q(pkg["step"])} (offset (xyz {-cx:.3f} {-cy:.3f} {-pkg["shoulder"]:.3f})) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))')
    else:
        out.append(f'  (model {q(pkg["step"])} (offset (xyz {-cx:.3f} {cy:.3f} {pkg["shoulder"]:.3f})) (scale (xyz 1 1 1)) (rotate (xyz 180 0 0)))')
    out.append(')')
    return '\n'.join(out) + '\n'

# ---- roles of pins ----------------------------------------------------------------------------------
# The drawing works on what a pin does, whatever the maker calls it.
ROLE_NAMES = {
    # Fuji
    'VB(U)': 'VB:U', 'VB(V)': 'VB:V', 'VB(W)': 'VB:W', 'VS(U)': 'VS:U', 'VS(V)': 'VS:V', 'VS(W)': 'VS:W',
    'IN(HU)': 'INH:U', 'IN(HV)': 'INH:V', 'IN(HW)': 'INH:W', 'IN(LU)': 'INL:U', 'IN(LV)': 'INL:V', 'IN(LW)': 'INL:W',
    'VCCH': 'VCCH', 'VCCH(U)': 'VCCH:U', 'VCCH(V)': 'VCCH:V', 'VCCH(W)': 'VCCH:W', 'VCCL': 'VCCL', 'COM': 'COM',
    'N(U)': 'N:U', 'N(V)': 'N:V', 'N(W)': 'N:W',
    # Mitsubishi
    'VUFB': 'VB:U', 'VVFB': 'VB:V', 'VWFB': 'VB:W', 'VUFS': 'VS:U', 'VVFS': 'VS:V', 'VWFS': 'VS:W',
    'UP': 'INH:U', 'VP': 'INH:V', 'WP': 'INH:W', 'UN': 'INL:U', 'VN': 'INL:V', 'WN': 'INL:W',
    'VP1': 'VCCH', 'VN1': 'VCCL', 'VNC': 'COM', 'NU': 'N:U', 'NV': 'N:V', 'NW': 'N:W',
    # both
    'P': 'P', 'U': 'OUT:U', 'V': 'OUT:V', 'W': 'OUT:W',
    # converter and brake (DIPIPM+)
    'R': 'AC:R', 'S': 'AC:S', 'T': 'AC:T', 'P1': 'P1', 'N1': 'N1', 'B': 'BRAKE', 'N(B)': 'NB',
}
RIGHT_ROLES = ('P', 'OUT:', 'N:', 'AC:', 'P1', 'N1', 'BRAKE', 'NB')

def roles_of(functions):
    """number -> role; three high-side supplies become one per phase, by the phase pin just before each."""
    roles = {k: ROLE_NAMES.get(name, 'OTHER') for k, (name, kind, side) in functions.items()}
    vcch = sorted(k for k in roles if roles[k] == 'VCCH')
    if len(vcch) == 3:
        for k in vcch:
            before = [n for n in sorted(roles) if n < k and roles[n].split(':')[0] in ('VB', 'VS', 'INH') and ':' in roles[n]]
            roles[k] = 'VCCH:' + roles[before[-1]].split(':')[1]
    for k, (name, kind, side) in functions.items():
        if kind == 'no_connect':
            roles[k] = 'NC'
    return roles

def symbol(part):
    """The module's inside drawn as the maker draws it in the datasheet ("Terminal assign and Internal
    circuit"): the control pins on the left in the order of their numbers into the gate drivers (one HVIC
    or one per phase, and the LVIC), the bootstrap diodes from the high-side supply to VB, the six power
    switches with their free-wheeling diodes as a staircase of three half bridges, on the right P, U, V,
    W and the three N emitters; a converter bridge and a brake switch below when the module has them."""
    pkg = part['package']
    functions = FUNCTIONS[pkg]
    roles = roles_of(functions)
    mosfet = part.get('switch') == 'mosfet'
    G = 2.54
    by_role = {}
    for k, r in roles.items():
        by_role.setdefault(r, []).append(k)
    control = sorted(k for k, r in roles.items() if not r.startswith(RIGHT_ROLES) and r != 'NC')
    converter = 'AC:R' in by_role
    brake = 'BRAKE' in by_role
    # A brake has its own driver, fed by the control pins before the first high-side pin (DIPIPM+).
    first_high = min(k for k, r in roles.items() if r.split(':')[0] in ('VB', 'VS', 'INH'))
    brake_pins = [k for k in control if k < first_high] if brake else []
    control = [k for k in control if k not in brake_pins]
    inner_nc = [k for k in by_role.get('NC', []) if control[0] < k < control[-1]]
    left = sorted(control + inner_nc)
    # As in the datasheet: one row per pin number, a missing number leaves its row empty.
    row_of = {k: k - left[0] for k in left}
    # Low side first (DIP-27, SPM27): the maker draws the numbers upwards, the high side at the top.
    first_inl = min((k for k, r in roles.items() if r.startswith('INL:')), default=None)
    first_inh = min((k for k, r in roles.items() if r.startswith('INH:')), default=None)
    if first_inl is not None and first_inh is not None and first_inl < first_inh:
        row_of = {k: left[-1] - k for k in left}
    def row(role, n=0):
        return row_of[sorted(by_role[role])[n]]
    phases = ['U', 'V', 'W']
    per_phase = 'VCCH:U' in by_role
    hv_kinds = ('VB', 'VS', 'INH')
    # High-side drivers: one box for all three, or one per phase.
    coms = sorted(row_of[k] for k in by_role.get('COM', []) if k in row_of)
    def through_com(last):
        """A driver box ends with the ground pin that follows it right away, as the maker draws it."""
        after = [r for r in coms if r > last]
        return after[0] if after and after[0] - last <= 2 else last
    if per_phase:
        groups = {ph: [row_of[k] for k, r in roles.items() if k in row_of and r.split(':')[0] in hv_kinds + ('VCCH',) and r.endswith(':' + ph)]
                  for ph in phases}
        starts = {ph: min(groups[ph]) for ph in phases}
        phases = sorted(phases, key=lambda ph: starts[ph])   # top to bottom as the pins come
        ends = {ph: starts[phases[i + 1]] - 1 for i, ph in enumerate(phases[:-1])}
        ends[phases[-1]] = through_com(max(groups[phases[-1]]))
        hv_boxes = [(starts[ph], ends[ph]) for ph in phases]
        ins = {ph: row(f'INH:{ph}') for ph in phases}
        ho = ins
        vs = {ph: ins[ph] + 1 if ins[ph] + 1 <= ends[ph] or ins[ph] == starts[ph] else ins[ph] - 1 for ph in phases}
        hv_first, hv_last = starts[phases[0]], ends[phases[-1]]
    else:
        hv_rows = [row_of[k] for k, r in roles.items() if k in row_of and (r.split(':')[0] in hv_kinds or r == 'VCCH')]
        hv_first = min(hv_rows)
        hv_last = max(through_com(max(hv_rows)), hv_first + 5)
        hv_boxes = [(hv_first, hv_last)]
        ho = {ph: hv_first + 2 * i for i, ph in enumerate(phases)}
        vs = {ph: hv_first + 2 * i + 1 for i, ph in enumerate(phases)}
    lv_start = hv_last + 1
    lv_end = max(row_of.values())
    above = [r for r in row_of.values() if r < hv_first]      # control pins before the high side (DIPIPM+)
    last = phases[-1]
    out_first = max(vs[last] + 1, ho[last] + 2)                 # below the last high-side switch
    first_low = max(lv_start + 1, out_first + 4)
    low = {ph: first_low + 2 * i for i, ph in enumerate(phases)}
    out_row = {ph: out_first + i for i, ph in enumerate(phases)}
    n_row = {ph: low[last] + 2 + i for i, ph in enumerate(phases)}
    lv_end = max(lv_end, low[last] + 1)
    bottom_row = max(n_row[last], lv_end)
    outer_nc = len(by_role.get('NC', [])) - len(inner_nc)
    Y0 = round(((bottom_row + 1) * G) / 2 / G) * G
    y = lambda r: Y0 - r * G

    L = -38.1
    names_end = L + 10.16
    bx0, bx1 = L + 20.32, L + 33.02
    col = {ph: bx1 + 10.16 * (i + 1) for i, ph in enumerate(phases)}
    R = bx1 + 45.72
    T, B = y(-2 - outer_nc if outer_nc else -2), y(bottom_row + 1)
    g = []
    def line(*pts, w=0.254):
        g.append('      (polyline (pts ' + ' '.join(f'(xy {px:.2f} {py:.2f})' for px, py in pts) + f') (stroke (width {w}) (type default)) (fill (type none)))')
    def poly(*pts, fill='outline'):
        g.append('      (polyline (pts ' + ' '.join(f'(xy {px:.2f} {py:.2f})' for px, py in pts) + f') (stroke (width 0.254) (type default)) (fill (type {fill})))')
    def rect(x0, y0, x1, y1):
        g.append(f'      (rectangle (start {x0:.2f} {y0:.2f}) (end {x1:.2f} {y1:.2f}) (stroke (width 0.254) (type default)) (fill (type background)))')
    def dot(px, py):
        g.append(f'      (circle (center {px:.2f} {py:.2f}) (radius 0.4) (stroke (width 0) (type default)) (fill (type outline)))')
    STROKES = {
        'H': [[(0, 0), (0, 6)], [(4, 0), (4, 6)], [(0, 3), (4, 3)]],
        'V': [[(0, 6), (2, 0), (4, 6)]],
        'I': [[(2, 0), (2, 6)], [(1, 0), (3, 0)], [(1, 6), (3, 6)]],
        'C': [[(4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0), (3, 0), (4, 1)]],
        'L': [[(0, 6), (0, 0), (4, 0)]],
        'U': [[(0, 6), (0, 1), (1, 0), (3, 0), (4, 1), (4, 6)]],
        'W': [[(0, 6), (1, 0), (2, 4), (3, 0), (4, 6)]],
        'P': [[(0, 0), (0, 6), (3, 6), (4, 5), (4, 4), (3, 3), (0, 3)]],
        ' ': [],
    }
    def text(t, cx, cy, size=1.6):
        k = size / 6
        x0 = cx - (len(t) * 6 * k - 2 * k) / 2
        for n, ch in enumerate(t):
            for stroke in STROKES[ch]:
                line(*[(x0 + n * 6 * k + px * k, cy - 3 * k + py * k) for px, py in stroke], w=0.2)

    def switch(c, gy, diode=True):
        """Gate at the left at height gy, collector/drain (c, gy + 2.54), emitter/source (c, gy - 2.54)."""
        line((c - 3.05, gy - 1.27), (c - 3.05, gy + 1.27))
        if mosfet:
            for a, b in ((-1.9, -0.9), (-0.5, 0.5), (0.9, 1.9)):
                line((c - 2.4, gy + a), (c - 2.4, gy + b), w=0.508)
            line((c - 2.4, gy + 1.4), (c, gy + 1.4), (c, gy + 2.54))
            line((c - 2.4, gy - 1.4), (c, gy - 1.4), (c, gy - 2.54))
            line((c - 2.4, gy), (c, gy), (c, gy - 1.4))
            poly((c - 2.3, gy), (c - 1.5, gy + 0.4), (c - 1.5, gy - 0.4))
        else:
            line((c - 2.4, gy - 1.9), (c - 2.4, gy + 1.9), w=0.508)
            line((c - 2.4, gy + 0.76), (c, gy + 1.52), (c, gy + 2.54))
            line((c - 2.4, gy - 0.76), (c, gy - 1.52), (c, gy - 2.54))
            poly((c - 0.45, gy - 1.0), (c, gy - 1.52), (c - 0.8, gy - 1.62))
        if diode:
            line((c, gy + 2.03), (c + 2.54, gy + 2.03), (c + 2.54, gy + 0.76))
            poly((c + 1.78, gy - 0.76), (c + 3.3, gy - 0.76), (c + 2.54, gy + 0.76), (c + 1.78, gy - 0.76))
            line((c + 1.78, gy + 0.76), (c + 3.3, gy + 0.76))
            line((c + 2.54, gy - 0.76), (c + 2.54, gy - 2.03), (c, gy - 2.03))
            dot(c, gy + 2.03)
            dot(c, gy - 2.03)

    def diode_up(x, ya, yc):
        """A diode from the anode at ya to the cathode at yc on the line x."""
        d = 1 if yc > ya else -1
        m = (ya + yc) / 2
        h = min(0.6, abs(yc - ya) / 4)
        line((x, ya), (x, m - d * h))
        poly((x - 0.76, m - d * h), (x + 0.76, m - d * h), (x, m + d * h), (x - 0.76, m - d * h))
        line((x - 0.76, m + d * h), (x + 0.76, m + d * h))
        line((x, m + d * h), (x, yc))

    def bootstrap(x, ya, yc):
        """Bootstrap diode with its resistor from the supply (anode, ya) to VB (cathode, yc), upright."""
        d = 1 if yc > ya else -1
        m = (ya + yc) / 2
        if abs(yc - ya) < 4.5:            # neighbouring pins: the diode alone, as the maker draws it there
            diode_up(x, ya, yc)
            dot(x, ya)
            dot(x, yc)
            return
        line((x, ya), (x, m - d * 1.6))
        g.append(f'      (rectangle (start {x - 0.4:.2f} {m - d * 1.6:.2f}) (end {x + 0.4:.2f} {m - d * 0.4:.2f}) (stroke (width 0.2) (type default)) (fill (type none)))')
        line((x, m - d * 0.4), (x, m - d * 0.2))
        poly((x - 0.6, m - d * 0.2), (x + 0.6, m - d * 0.2), (x, m + d * 0.9), (x - 0.6, m - d * 0.2))
        line((x - 0.6, m + d * 0.9), (x + 0.6, m + d * 0.9))
        line((x, m + d * 0.9), (x, yc))
        dot(x, ya)
        dot(x, yc)

    # Control pins: a line from the names into their driver.
    for k, r in row_of.items():
        if k not in inner_nc:
            line((names_end, y(r)), (bx0, y(r)))
    if above:
        hv_boxes[0] = (min(above), hv_boxes[0][1])
    for r0, r1 in hv_boxes:
        rect(bx0, y(r0) + G / 2, bx1, y(r1) - G / 2)
        text('HVIC', (bx0 + bx1) / 2, (y(r0) + y(r1)) / 2)
    rect(bx0, y(lv_start) + G / 2, bx1, y(lv_end) - G / 2)
    text('LVIC', (bx0 + bx1) / 2, (y(lv_start) + y(lv_end)) / 2)
    # Bootstrap diodes from the high-side supply to each VB.
    for i, ph in enumerate(phases):
        if per_phase:
            supply = row(f'VCCH:{ph}')
        else:
            supplies = [row_of[k] for k in by_role['VCCH'] if k in row_of]
            supply = min(supplies, key=lambda r: abs(r - (hv_first + hv_last) / 2))
        bootstrap(L + 12.7 + (0 if per_phase else i * 2.54), y(supply), y(row(f'VB:{ph}')))
    # Half bridges.
    for ph in phases:
        c = col[ph]
        switch(c, y(ho[ph]))
        switch(c, y(low[ph]))
        line((bx1, y(ho[ph])), (c - 3.05, y(ho[ph])))          # HO
        line((bx1, y(vs[ph])), (c, y(vs[ph])))                  # VS, from the emitter
        line((bx1, y(low[ph])), (c - 3.05, y(low[ph])))        # LO
        line((c, y(-1)), (c, y(ho[ph]) + 2.54))                 # collector to the P rail
        line((c, y(vs[ph])), (c, y(low[ph]) + 2.54))            # output node
        line((c, y(out_row[ph])), (R - 6.35, y(out_row[ph])))
        line((c, y(low[ph]) - 2.54), (c, y(n_row[ph])), (R - 6.35, y(n_row[ph])))
        dot(c, y(vs[ph]))
        dot(c, y(out_row[ph]))
        dot(c, y(-1))
    line((col[phases[0]], y(-1)), (R - 6.35, y(-1)))

    pins = []
    for k in left:
        name, kind, _ = functions[k]
        pins.append((k, name, kind, L - 5.08, y(row_of[k]), 0))
    def put(role, r):
        for k in by_role.get(role, []):
            pins.append((k, functions[k][0], functions[k][1], R + 5.08, y(r), 180))
    put('P', -1)
    for ph in phases:
        put(f'OUT:{ph}', out_row[ph])
        put(f'N:{ph}', n_row[ph])
    for i, k in enumerate(sorted(k for k in by_role.get('NC', []) if k not in inner_nc)):
        pins.append((k, functions[k][0], functions[k][1], R + 5.08, y(-2 - i), 180))

    units = [(g[:], pins[:], T, B, L, R)]

    # Converter: its own unit, R S T in on the left, P1 and N1 out on the right, three diode legs between.
    if converter:
        g.clear(); pins.clear()
        ox = units[-1][5] + 30.48                              # beside the block before it
        cl, cr = ox, ox + 30.48
        legs = [ox + 10.16, ox + 15.24, ox + 20.32]
        top, bot = 0, 6
        for i, ac in enumerate(('AC:R', 'AC:S', 'AC:T')):
            c, mid = legs[i], 2 + i
            diode_up(c, y(mid), y(top))
            diode_up(c, y(bot), y(mid))
            for r in (mid, top, bot):
                dot(c, y(r))
            line((cl + 5.08, y(mid)), (c, y(mid)))
            for k in by_role[ac]:
                pins.append((k, functions[k][0], functions[k][1], cl - 5.08, y(mid), 0))
        line((legs[0], y(top)), (cr - 5.08, y(top)))
        line((legs[0], y(bot)), (cr - 5.08, y(bot)))
        for role, r in (('P1', top), ('N1', bot)):
            for k in by_role[role]:
                pins.append((k, functions[k][0], functions[k][1], cr + 5.08, y(r), 180))
        units.append((g[:], pins[:], y(top - 1), y(bot + 1), cl, cr))
    # Brake: its own unit, the driver's pins on the left, B (with its diode to P) and N(B) on the right.
    if brake:
        g.clear(); pins.clear()
        ox = units[-1][5] + 30.48
        bl, br = ox, ox + 38.1
        rows = {k: k - brake_pins[0] for k in brake_pins}
        gate = max(rows.values()) + 1
        d0, d1 = bl + 10.16, bl + 20.32
        rect(d0, y(-1) + G / 2, d1, y(gate) - G / 2)
        text('LVIC', (d0 + d1) / 2, (y(-1) + y(gate)) / 2)
        for k, r in rows.items():
            line((bl + 5.08, y(r)), (d0, y(r)))
            pins.append((k, functions[k][0], functions[k][1], bl - 5.08, y(r), 0))
        c = bl + 25.4
        switch(c, y(gate), diode=False)
        line((d1, y(gate)), (c - 3.05, y(gate)))
        node, low_end = gate - 2, gate + 2
        line((c, y(gate) + 2.54), (c, y(node)), (br - 5.08, y(node)))
        line((c, y(gate) - 2.54), (c, y(low_end)), (br - 5.08, y(low_end)))
        dot(c, y(node))
        diode_up(c, y(node), y(node - 3))                       # free-wheeling diode from B to P
        line((c, y(node - 3)), (c + 2.54, y(node - 3)))
        text('P', c + 4.2, y(node - 3))
        for role, r in (('BRAKE', node), ('NB', low_end)):
            for k in by_role[role]:
                pins.append((k, functions[k][0], functions[k][1], br + 5.08, y(r), 180))
        units.append((g[:], pins[:], y(node - 4), y(low_end + 1), bl, br))

    out = [f'  (symbol {q(part["name"])} (in_bom yes) (on_board yes)']
    props = [('Reference', 'U'), ('Value', part['name']), ('Footprint', FOOTPRINT_OF.get(pkg, pkg)), ('Datasheet', part['datasheet']),
             ('Description', part['description']), ('Manufacturer', part['maker']), ('MPN', part['name']),
             ('Voltage', f'{part["volts"]} V'), ('Current', f'{part["amps"]} A'), ('Product page', part['page'])]
    for n, (key, value) in enumerate(props):
        hide = ' hide' if n >= 2 else ''
        py = T + 2.54 if key == 'Reference' else (B - 2.54 if key == 'Value' else 0)
        out.append(f'    (property {q(key)} {q(value)} (at {L:.2f} {py:.2f} 0) (effects (font (size 1.27 1.27)) (justify left){hide}))')
    def pin_lines(unit_pins):
        return [f'      (pin {kind} line (at {px:.2f} {py:.2f} {angle}) (length 5.08) (name {q(name)} (effects (font (size 1.27 1.27)))) (number {q(k)} (effects (font (size 1.27 1.27)))))'
                for k, name, kind, px, py, angle in unit_pins]
    def frame(ut, ub, ul, ur):
        return f'      (rectangle (start {ul:.2f} {ut:.2f}) (end {ur:.2f} {ub:.2f}) (stroke (width 0.254) (type default)) (fill (type background)))'
    if len(units) == 1:
        ug, upins, ut, ub, ul, ur = units[0]
        out.append(f'    (symbol {q(part["name"] + "_0_1")}')
        out.append(frame(ut, ub, ul, ur))
        out.extend(ug)
        out.append('    )')
        out.append(f'    (symbol {q(part["name"] + "_1_1")}')
        out.extend(pin_lines(upins))
        out.append('    )')
    else:
        # One unit per block: the inverter, the converter, the brake.
        for n, (ug, upins, ut, ub, ul, ur) in enumerate(units, 1):
            out.append(f'    (symbol {q(part["name"] + f"_{n}_1")}')
            out.append(frame(ut, ub, ul, ur))
            out.extend(ug)
            out.extend(pin_lines(upins))
            out.append('    )')
    out.append('  )')
    return '\n'.join(out)

def large_dipipm_pins():
    """Large DIPIPM (79 x 31 mm), measured on the maker's model PSS75SA2FT and its datasheet (Fig. 9, PCB
    through-hole pattern: 23 control pins in holes of 1.35 mm, 7 x 5.08 + 15 x 2.54 from the end next to the
    right mounting hole, 0.86 mm beyond it; power pins 7 x 10 mm in slots of 2.85 x 1.35 mm). Pin 1 (UP) is at the right end of the control row,
    the numbers run to the left; the numbers skipped (2, 5, 8, 11, 17, 20) are leads cut off inside a pair."""
    pins = {}
    order = [1, 3, 4, 6, 7, 9, 10, 12, 13, 14, 15, 16, 18, 19, 21, 22, 23, 24, 25, 26, 27, 28, 29]
    steps = [2.54, 5.08, 2.54, 5.08, 2.54, 5.08, 2.54, 5.08, 2.54, 2.54, 5.08, 2.54, 5.08, 5.08, 2.54, 2.54, 2.54, 2.54, 2.54, 2.54, 2.54, 2.54]
    x = 35.86
    for i, k in enumerate(order):
        pins[k] = (x, -18.099, 1.35, (1.9, 2.4))
        if i < len(steps):
            x -= steps[i]
    for i, k in enumerate(range(34, 41)):   # NW at the left, P at the right
        pins[k] = (-35.0 + 10.0 * i, 18.099, (2.85, 1.35), (4.0, 2.4))   # slots as the datasheet asks
    return pins

def super_mini_pins():
    """Super Mini DIPIPM (38 x 24 mm), measured on the maker's model PSS15S92F6-AG; numbers checked against
    the maker's KiCad data. Control pins 2-17 left to right on the upper side, power pins 18 (NW) at the
    right to 25 (NC) at the left on the lower side."""
    pins = {}
    xs = [-14.226, -10.670, -7.114, -3.558] + [-1.779 + 1.779 * i for i in range(12)]
    for k, x in zip(range(2, 18), xs):
        pins[k] = (round(x, 3), -14.702, 1.0, (1.4, 2.0))
    for k, x in zip(range(18, 26), [17.789, 15.249, 12.709, 7.629, 2.549, -2.531, -7.611, -17.771]):
        pins[k] = (x, 14.702, 1.0, (2.0, 2.4))
    return pins

def mini_b_pins():
    """Mini DIPIPM TYPE-B (52.5 x 31 mm), measured on the maker's model PSS20S71F6; numbers checked against
    the maker's KiCad data. Control pins 1-28 left to right in pairs (the skipped numbers are cut leads),
    power pins 31 (NW) at the right to 38 (NC) at the left."""
    pins = {}
    xs = [-25.04, -23.26, -18.94, -17.16, -12.84, -11.06, -6.74, -4.96, -0.64, 1.14, 5.46, 7.24] + [10.80 + 1.78 * i for i in range(9)]
    for k, x in zip([1, 3, 4, 6, 7, 9, 10, 12, 13, 15, 16, 18, 20, 21, 22, 23, 24, 25, 26, 27, 28], xs):
        pins[k] = (round(x, 3), -17.95, 1.0, (1.4, 2.0))
    # The power pins from the maker's package model of Mini DIPIPM Ver.7, where they stand straight.
    for k, x in zip(range(31, 39), [24.63, 21.33, 18.03, 11.43, 3.81, -3.81, -11.43, -19.05]):
        pins[k] = (x, 17.95, 1.3, (2.2, 2.6))
    return pins

def dipipm_plus_pins():
    """DIPIPM+ (85 x 34 mm), measured on the maker's package model. Lower side left to right: P1, N1, N(B)
    every 8 mm, then the control pins 4-25 (in groups; the gaps are 3.556 mm); upper side right to left:
    NW, NV, NU every 3 mm, then W, V, U, P, B, T, S, R every 8 mm."""
    pins = {}
    xs = [1.916, 9.916, 17.916, 24.496, 26.274, 28.052, 31.608, 33.386, 36.942, 38.720, 42.276, 44.054] + [47.610 + 1.778 * i for i in range(13)]
    cx, cy = 31.216, -63.58
    for k, x in zip(range(1, 26), xs):
        big = k <= 3
        pins[k] = (round(x - cx, 3), round(-43.88 - cy, 3), 1.5 if big else 1.1, (2.6, 3.0) if big else (1.4, 2.2))
    for k, x in zip(range(26, 37), [71.916, 68.916, 65.916, 57.916, 49.916, 41.916, 33.916, 25.916, 17.916, 9.916, 1.916]):
        big = k >= 29
        pins[k] = (round(x - cx, 3), round(-83.28 - cy, 3), 1.5 if big else 1.1, (2.6, 3.0) if big else (2.0, 2.6))
    return pins

def compact_pins():
    """Compact DIPIPM (35.6 x 24.4 mm), measured on the maker's package model. The control pins 1-19 stand
    in two staggered columns on one long side (1.27 mm apart along it), the bootstrap pairs 1-6 first;
    the power pins 20 (NW) to 26 (P) on the other side. 27 (VNC) and 28 (VP1) are not led out."""
    pins = {}
    cx, cy = 12.2, 17.8
    ys = [34.375, 33.105, 28.405, 27.135, 22.435, 21.165] + [16.465 - 1.27 * i for i in range(13)]
    for k, y in zip(range(1, 20), ys):
        x = -1.964 if k % 2 else -3.765
        pins[k] = (round(x - cx, 3), round(y - cy, 3), 0.8, (1.4, 1.4))
    for k, y in zip(range(20, 27), [1.7, 5.2, 8.7, 14.8, 20.9, 27.0, 33.4]):
        pins[k] = (round(26.363 - cx, 3), round(y - cy, 3), 1.1, (2.0, 2.4))
    return pins

def large_dipipm_plus_pins():
    """Large DIPIPM+ (114.5 x 43 mm), measured on the maker's package model. The big terminals stand on two
    legs each: one pad per leg, both with the terminal's number. Lower side left to right: P1, N1, 3 (NC),
    then the control pins 4-30 (20 is not led out); upper side right to left: NW, NV, NU on one leg each,
    then W, V, U, P, 38 (NC, one leg), T, S, R."""
    pins = []
    cx, cy = 243.19, -307.9
    lower, upper = -283.6 - cy, -332.2 - cy
    def at(x):
        return round(x - cx, 3)
    leg = ((2.0, 1.1), (2.6, 2.0))   # slot and pad of a leg 1.5 x 0.7 mm
    for k, (a, b) in ((1, (190.98, 193.78)), (2, (204.88, 207.68))):
        pins += [(k, at(a), lower) + leg, (k, at(b), lower) + leg]
    pins.append((3, at(212.6), lower) + leg)
    xs = [221.15, 222.93, 224.71, 232.31, 234.09, 235.86, 243.46, 245.24, 247.02, 254.62, 256.4, 258.18,
          265.78, 267.55, 269.33, 271.11] + [274.67 + 1.778 * i for i in range(10)]
    for k, x in zip([n for n in range(4, 31) if n != 20], xs):
        pins.append((k, at(x), lower, 1.0, (1.4, 2.0)))
    for k, x in ((31, 296.82), (32, 292.92), (33, 289.02)):
        pins.append((k, at(x), upper, (2.4, 1.1), (3.0, 2.0)))
    for k, (a, b) in ((34, (276.27, 279.07)), (35, (263.67, 266.47)), (36, (251.07, 253.87)), (37, (238.47, 241.27)),
                      (39, (214.32 + 0.75, 217.12 + 0.75)), (40, (201.72 + 0.75, 204.52 + 0.75)), (41, (189.12 + 0.75, 191.92 + 0.75))):
        pins += [(k, at(a), upper) + leg, (k, at(b), upper) + leg]
    pins.append((38, at(228.17), upper) + leg)
    return pins

PACKAGES.update({
    'Mitsubishi_LargeDIPIPMPlus': dict(pins=large_dipipm_plus_pins(), body=(114.5, 43.0), holes=[],
                                       step='Large-DIPIPM+.stp', centre=(243.19, -307.9), shoulder=135.5,
                                       doc='Mitsubishi Electric Large DIPIPM+ (package model Large-DIPIPM+)'),
    'Mitsubishi_CompactDIPIPM': dict(pins=compact_pins(), body=(24.4, 35.6), holes=[],
                                     step='Compact-DIPIPM.stp', centre=(12.2, 17.8), shoulder=6.6,
                                     doc='Mitsubishi Electric Compact DIPIPM (package model Compact-DIPIPM)'),
    'Mitsubishi_SLIMDIP': dict(pins=p641_pins(), body=(32.8, 18.8), holes=[],
                               step='SLIMDIP-NORMAL.stp', centre=(0.0, 1.78), shoulder=5.3,
                               doc='Mitsubishi Electric SLIMDIP (package model SLIMDIP-NORMAL); the same pins as Fuji P641'),
    'Mitsubishi_DIPIPMPlus': dict(pins=dipipm_plus_pins(), body=(84.5, 34.0), holes=[],
                                  step='DIPIPM+.stp', centre=(31.216, -63.58), shoulder=22.28,
                                  doc='Mitsubishi Electric DIPIPM+ (package model DIPIPM+)'),
    'Mitsubishi_SuperMiniDIPIPM': dict(pins=super_mini_pins(), body=(38.0, 24.0), holes=[],
                                       step='PSS15S92F6-AG.stp', centre=(0.0, 0.0), shoulder=-8.79, pins_down=True,
                                       doc='Mitsubishi Electric Super Mini DIPIPM Ver.6 / Ver.7 (model PSS15S92F6-AG)'),
    'Mitsubishi_MiniDIPIPM_B': dict(pins=mini_b_pins(), body=(52.5, 31.0), holes=[],
                                    step='PSS20S71F6.stp', centre=(0.0, 0.0), shoulder=-1.35, pins_down=True,
                                    doc='Mitsubishi Electric Mini DIPIPM TYPE-B Ver.6 / Ver.7, 600 V and 1200 V (model PSS20S71F6)'),
    'Mitsubishi_LargeDIPIPM': dict(pins=large_dipipm_pins(), body=(79.0, 31.0), holes=[(-35.0, 2.8, 4.5), (35.0, 2.8, 4.5)],
                                   step='PSS75SA2FT.stp', centre=(0.0, 0.0), shoulder=-4.64, pins_down=True,
                                   doc='Mitsubishi Electric Large DIPIPM Ver.6 / Ver.4 (datasheet PSS75SA2FT, Fig. 9 and 10)'),
})

# ---- Mitsubishi Electric DIPIPM ---------------------------------------------------------------------
# Pin names as in the datasheets: VxFB / VxFS bootstrap supply and its reference, UP VP WP and UN VN WN the
# inputs, VP1 / VN1 the 15 V supplies, VNC the control ground, FO fault output, CFO fault pulse width
# capacitor, CIN short-circuit sense input, VOT temperature output, NU NV NW the low-side emitters.
def mel(table):
    kinds = {'VUFB': 'passive', 'VVFB': 'passive', 'VWFB': 'passive', 'VUFS': 'passive', 'VVFS': 'passive', 'VWFS': 'passive',
             'UP': 'input', 'VP': 'input', 'WP': 'input', 'UN': 'input', 'VN': 'input', 'WN': 'input', 'AIN': 'input',
             'VP1': 'power_in', 'VN1': 'power_in', 'VNC': 'power_in', 'VPC': 'power_in', 'FO': 'open_collector', 'CFO': 'passive',
             'CIN': 'input', 'VOT': 'output', 'VSC': 'passive', 'VUSC': 'passive', 'VVSC': 'passive', 'VWSC': 'passive',
             'NU': 'passive', 'NV': 'passive', 'NW': 'passive', 'N(B)': 'passive', 'B': 'passive', 'P': 'power_in', 'P1': 'power_out',
             'N1': 'power_out', 'U': 'power_out', 'V': 'power_out', 'W': 'power_out', 'R': 'power_in', 'S': 'power_in', 'T': 'power_in',
             'NC': 'no_connect'}
    out = {}
    for k, name in table.items():
        side = 'R' if ROLE_NAMES.get(name, '').startswith(RIGHT_ROLES) or name == 'NC' else 'L'
        out[k] = (name, kinds[name], side)
    return out

def numbered(names, first=1, skip=()):
    out, k = {}, first
    for name in names.split():
        while k in skip:
            k += 1
        out[k] = name
        k += 1
    return out

SUPER_MINI = numbered('VUFB VVFB VWFB UP VP WP VP1 VNC UN VN WN VN1 FO CIN VNC VOT NW NV NU W V U P NC', first=2)
SUPER_MINI_E6 = {**SUPER_MINI, 17: 'NC'}
SLIMDIP = numbered('VUFS VUFB VVFS VVFB VWFS VWFB UP VP WP VP1 VNC UN VN WN VN1 FO CIN VNC VOT NW NV NU W V U P', first=2)
COMPACT = numbered('VUFS VUFB VVFS VVFB VWFS VWFB UP VP WP VP1 VNC UN VN WN VN1 FO CIN VNC VOT NW NV NU W V U P')  # 27, 28 not led out
MINI_CONTROL = {1: 'VUFS', 3: 'VUFB', 4: 'VP1', 6: 'UP', 7: 'VVFS', 9: 'VVFB', 10: 'VP1', 12: 'VP', 13: 'VWFS', 15: 'VWFB',
                16: 'VP1', 18: 'WP', 20: 'VOT', 21: 'UN', 22: 'VN', 23: 'WN', 24: 'FO', 25: 'CFO', 26: 'CIN', 27: 'VNC', 28: 'VN1'}
MINI_A = {**MINI_CONTROL, **numbered('P U V W NU NV NW', first=31)}
MINI_B = {**MINI_CONTROL, **numbered('NW NV NU W V U P NC', first=31)}
LARGE = {1: 'UP', 3: 'VP1', 4: 'VUFB', 6: 'VUFS', 7: 'VP', 9: 'VP1', 10: 'VVFB', 12: 'VVFS', 13: 'WP', 14: 'VP1', 15: 'VPC',
         16: 'VWFB', 18: 'VWFS', 19: 'VSC', 21: 'VN1', 22: 'VNC', 23: 'VOT', 24: 'CIN', 25: 'CFO', 26: 'FO', 27: 'UN', 28: 'VN',
         29: 'WN', 34: 'NW', 35: 'NV', 36: 'NU', 37: 'W', 38: 'V', 39: 'U', 40: 'P'}
DIPIPM_PLUS_CIB = numbered('P1 N1 N(B) VNC AIN VP1 VUFB VUFS VVFB VVFS VWFB VWFS UP VP WP VP1 UN VN WN FO VOT CIN CFO VN1 VNC '
                           'NW NV NU W V U P B T S R')
DIPIPM_PLUS_CI = {k: ('NC' if k in (3, 5, 33) else v) for k, v in DIPIPM_PLUS_CIB.items()}
LARGE_PLUS = {k: v for k, v in numbered('P1 N1 NC VNC NC VP1 VUSC VUFB VUFS VVSC VVFB VVFS VWSC VWFB VWFS VP1 UP VP WP VSC UN VN WN VOT VN1 '
                                         'FO CFO CIN VSC VNC NW NV NU W V U P NC T S R').items() if k != 20}  # 20 (a dummy VSC) is not led out

FUNCTIONS.update({
    'Mitsubishi_SuperMiniDIPIPM': mel(SUPER_MINI), 'Mitsubishi_SuperMiniDIPIPM_E6': mel(SUPER_MINI_E6),
    'Mitsubishi_SLIMDIP': mel(SLIMDIP), 'Mitsubishi_CompactDIPIPM': mel(COMPACT),
    'Mitsubishi_MiniDIPIPM_A': mel(MINI_A), 'Mitsubishi_MiniDIPIPM_B': mel(MINI_B),
    'Mitsubishi_LargeDIPIPM': mel(LARGE), 'Mitsubishi_DIPIPMPlus_CIB': mel(DIPIPM_PLUS_CIB),
    'Mitsubishi_DIPIPMPlus_CI': mel(DIPIPM_PLUS_CI), 'Mitsubishi_LargeDIPIPMPlus': mel(LARGE_PLUS),
})
# The E6 Super Mini differs only in pin 17; both use one footprint.
FOOTPRINT_OF = {'Mitsubishi_SuperMiniDIPIPM_E6': 'Mitsubishi_SuperMiniDIPIPM',
                'Mitsubishi_DIPIPMPlus_CIB': 'Mitsubishi_DIPIPMPlus', 'Mitsubishi_DIPIPMPlus_CI': 'Mitsubishi_DIPIPMPlus'}

MEL_DATASHEETS = 'https://www.mitsubishielectric.com/semiconductors/powerdevices/datasheets/dipipm/'
MEL_SERIES = 'https://www.mitsubishielectric.com/semiconductors/powerdevices/products/ipm-dipipm/'

def mitsubishi(part, package, volts, amps, series, folder, what, switch='igbt', sheet=None):
    return dict(name=part, package=package, maker='Mitsubishi Electric', volts=volts, amps=amps, switch=switch,
                description=f'{what} {volts} V {amps} A, {series}',
                datasheet=MEL_DATASHEETS + folder + '/' + (sheet or part.lower()) + '_e.pdf',
                page=MEL_SERIES + {'Super Mini DIPIPM': 'super_mini_dipipm', 'SiC Super Mini DIPIPM': 'sic_super_mini_dipipm',
                                   'SLIMDIP': 'slimdip', 'SiC SLIMDIP': 'sic_slimdip', 'Compact DIPIPM': 'compact_dipipm',
                                   'Mini DIPIPM': 'mini_dipipm', 'Large DIPIPM': 'large_dipipm', 'DIPIPM+': 'dipipm_plus',
                                   'Large DIPIPM+': 'dipipm_plus'}[series.split(' Ver')[0]] + '/')

INV = 'IPM 3-phase inverter'
MEL_PARTS = []
for a in (5, 10, 15, 20, 30, 35):
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}S92F6', 'Mitsubishi_SuperMiniDIPIPM', 600, a, 'Super Mini DIPIPM Ver.6', 's-mini/ver6', INV + ', temperature output (VOT)', sheet=f'pss{a:02d}s92e(f)6-ag'))
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}S92E6', 'Mitsubishi_SuperMiniDIPIPM_E6', 600, a, 'Super Mini DIPIPM Ver.6', 's-mini/ver6', INV + ', overheat protection (OT)', sheet=f'pss{a:02d}s92e(f)6-ag'))
for a in (15, 20, 30, 40):
    MEL_PARTS.append(mitsubishi(f'PSS{a}S93F6', 'Mitsubishi_SuperMiniDIPIPM', 600, a, 'Super Mini DIPIPM Ver.7', 's-mini/ver7', INV + ', temperature output (VOT)', sheet=f'pss{a}s93e(f)6-ag'))
    MEL_PARTS.append(mitsubishi(f'PSS{a}S93E6', 'Mitsubishi_SuperMiniDIPIPM_E6', 600, a, 'Super Mini DIPIPM Ver.7', 's-mini/ver7', INV + ', overheat protection (OT)', sheet=f'pss{a}s93e(f)6-ag'))
for a in (15, 25):
    MEL_PARTS.append(mitsubishi(f'PSF{a}S92F6', 'Mitsubishi_SuperMiniDIPIPM', 600, a, 'SiC Super Mini DIPIPM', 's-mini/ver6', INV + ', full SiC MOSFET', switch='mosfet'))
for t, a, note in (('S', 5, 'OT'), ('M', 10, 'OT'), ('L', 15, 'VOT'), ('W', 15, 'RC-IGBT, OT'), ('X', 20, 'RC-IGBT, OT'), ('Z', 30, 'OT')):
    MEL_PARTS.append(mitsubishi(f'SLIMDIP-{t}', 'Mitsubishi_SLIMDIP', 600, a, 'SLIMDIP', 'slimdip', f'{INV}, {note}'))
MEL_PARTS.append(mitsubishi('PSF15SG1G6', 'Mitsubishi_SLIMDIP', 600, 15, 'SiC SLIMDIP', 'slimdip', INV + ', full SiC MOSFET', switch='mosfet'))
MEL_PARTS.append(mitsubishi('PSH15SG1G6', 'Mitsubishi_SLIMDIP', 600, 15, 'SiC SLIMDIP', 'slimdip', INV + ', hybrid SiC MOSFET + RC-IGBT'))
for a in (30, 50):
    MEL_PARTS.append(mitsubishi(f'PSS{a}SF1F6', 'Mitsubishi_CompactDIPIPM', 600, a, 'Compact DIPIPM', 'compactdipipm', INV + ', RC-IGBT'))
for a in (5, 10, 15, 20):
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}S51F6', 'Mitsubishi_MiniDIPIPM_A', 600, a, 'Mini DIPIPM Ver.6', 'mini/ver6', INV))
for a in (20, 30, 50):
    MEL_PARTS.append(mitsubishi(f'PSS{a}S71F6', 'Mitsubishi_MiniDIPIPM_B', 600, a, 'Mini DIPIPM Ver.6', 'mini/ver6', INV))
    MEL_PARTS.append(mitsubishi(f'PSS{a}S73F6', 'Mitsubishi_MiniDIPIPM_B', 600, a, 'Mini DIPIPM Ver.7', 'mini/ver7', INV))
for a in (5, 10):
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}S72FT', 'Mitsubishi_MiniDIPIPM_B', 1200, a, 'Mini DIPIPM Ver.6', 'mini/ver6', INV))
for a in (5, 10, 15, 25):
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}S73FT', 'Mitsubishi_MiniDIPIPM_B', 1200, a, 'Mini DIPIPM Ver.7', 'mini/ver7', INV))
for a in (50, 75):
    MEL_PARTS.append(mitsubishi(f'PSS{a}SA2F6', 'Mitsubishi_LargeDIPIPM', 600, a, 'Large DIPIPM Ver.6', 'large/ver6', INV))
for a in (5, 10, 15, 25, 35, 50, 75):
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}SA2FT', 'Mitsubishi_LargeDIPIPM', 1200, a, 'Large DIPIPM Ver.6', 'large/ver6', INV))
for part, v, a in (('PS21A79', 600, 50), ('PS21A7A', 600, 75), ('PS22A72', 1200, 5), ('PS22A73', 1200, 10), ('PS22A74', 1200, 15),
                   ('PS22A76', 1200, 25), ('PS22A78-E', 1200, 50), ('PS22A79', 1200, 75)):
    MEL_PARTS.append(mitsubishi(part, 'Mitsubishi_LargeDIPIPM', v, a, 'Large DIPIPM Ver.4', 'large/ver4', INV))
CIB = 'IPM converter + inverter + brake (CIB)'
CI = 'IPM converter + inverter (CI)'
MEL_PARTS.append(mitsubishi('PSS50MC1F6', 'Mitsubishi_DIPIPMPlus_CIB', 600, 50, 'DIPIPM+', 'dipipmplus', CIB))
MEL_PARTS.append(mitsubishi('PSS50NC1F6', 'Mitsubishi_DIPIPMPlus_CI', 600, 50, 'DIPIPM+', 'dipipmplus', CI))
for a in (5, 10, 15, 25, 35):
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}MC1FT', 'Mitsubishi_DIPIPMPlus_CIB', 1200, a, 'DIPIPM+', 'dipipmplus', CIB))
    MEL_PARTS.append(mitsubishi(f'PSS{a:02d}NC1FT', 'Mitsubishi_DIPIPMPlus_CI', 1200, a, 'DIPIPM+', 'dipipmplus', CI))
for a in (35, 50, 75, 100):
    MEL_PARTS.append(mitsubishi(f'PSS{a}NE1CT', 'Mitsubishi_LargeDIPIPMPlus', 1200, a, 'Large DIPIPM+', 'dipipmplus', CI))
PARTS.extend(MEL_PARTS)

# ---- Silan (Hangzhou Silan Microelectronics) -----------------------------------------------------
# Pin names as in Silan's datasheets ("brief datasheets", sections 管脚排列图 and 封装外形图). Silan's
# packages follow known ones: DIP-29A is Mitsubishi's Mini DIPIPM TYPE-B, SDIP-26 is SLIMDIP; for the
# others the footprint is drawn from Silan's outline drawing and a simple model is generated from it
# (tools/ipm/gen3d.cpp).
ROLE_NAMES.update({
    'VBU': 'VB:U', 'VBV': 'VB:V', 'VBW': 'VB:W', 'VSU': 'VS:U', 'VSV': 'VS:V', 'VSW': 'VS:W',
    'INUH': 'INH:U', 'INVH': 'INH:V', 'INWH': 'INH:W', 'INUL': 'INL:U', 'INVL': 'INL:V', 'INWL': 'INL:W',
    'COM1': 'COM', 'COM2': 'COM',
})

def silan(table):
    out = {}
    for k, name in table.items():
        role = ROLE_NAMES.get(name, '')
        side = 'R' if role.startswith(RIGHT_ROLES) or name == 'NC' else 'L'
        kind = ('no_connect' if name == 'NC' else 'power_out' if role.startswith('OUT:') else
                'power_in' if role in ('P', 'VCCH', 'VCCL', 'COM') or role.startswith('VCCH:') else
                'input' if role.startswith(('INH:', 'INL:')) or name in ('CSC',) else
                'open_collector' if name.startswith('VFO') else 'output' if name == 'VOT' else 'passive')
        out[k] = (name, kind, side)
    return out

SILAN_DIP24 = {**numbered('VBU VBV VBW INUH INVH INWH VCCH COM1 INUL INVL INWL VCCL VFO CSC COM2 VOT', first=2),
               **numbered('NW NV NU W V U P NC', first=18)}
SILAN_SDIP26 = numbered('VSU VBU VSV VBV VSW VBW INUH INVH INWH VCCH COM1 INUL INVL INWL VCCL VFO CSC COM2 VOT '
                        'NW NV NU W V U P', first=2)
def silan_dip27(pin7):
    return numbered(f'VCCL COM INUL INVL INWL VFO {pin7} CSC INUH VCCH VBU VSU INVH VCCH VBV VSV INWH VCCH VBW VSW '
                    'NU NV NW U V W P')
SILAN_DIP29 = numbered('VSU VBU VCCH INUH VSV VBV VCCH INVH VSW VBW VCCH INWH VOT INUL INVL INWL VFO CFO CSC COM VCCL '
                       'NW NV NU W V U P NC')
FUNCTIONS.update({
    'Silan_DIP-24HL': silan(SILAN_DIP24), 'Silan_SDIP-26': silan(SILAN_SDIP26), 'Silan_DIP-29A': silan(SILAN_DIP29),
    'Silan_DIP-27H_VTS': silan(silan_dip27('VTS')), 'Silan_DIP-27H_CFOD': silan(silan_dip27('CFOD')),
    'Silan_DIP-27H_VTH': silan(silan_dip27('VTH')),
})
FOOTPRINT_OF.update({'Silan_DIP-27H_VTS': 'Silan_DIP-27H', 'Silan_DIP-27H_CFOD': 'Silan_DIP-27H', 'Silan_DIP-27H_VTH': 'Silan_DIP-27H'})

def silan_dip24_pins():
    """DIP-24HL (38 x 24 mm, the body of Mitsubishi's Super Mini DIPIPM) from Silan's outline drawing:
    control pins on a 1.778 mm grid of 21 places, 35.56 mm wide, pin 1 (two short cut leads, not led out)
    at the right; pins 2-4 every second place, 5-17 in a row up to the left end. Power pins 18-25 on a
    2.54 mm grid from the left. Rows 28.8 mm apart."""
    pins = {}
    for k, slot in zip(range(2, 18), [3, 5, 7] + list(range(8, 21))):
        pins[k] = (round(17.78 - 1.778 * slot, 3), -14.4, 1.0, (1.4, 2.0))
    for k, slot in zip(range(18, 26), [0, 1, 2, 4, 6, 8, 10, 14]):
        pins[k] = (round(-17.78 + 2.54 * slot, 3), 14.4, 1.0, (2.0, 2.4))
    return pins

def silan_dip27_pins():
    """DIP-27H (44 x 26.8 mm, like onsemi's SPM27) from Silan's outline drawing: control pins 20 (left) to 1
    (right) at pitches B 2.05, C 2.531, A 1.778 (BCACBCACBCA, a free place, then A), measured from the
    package centre (-19.694 ... +20.447); power pins P W V U every 7.62 mm from the left, NW NV NU every
    4.0 mm at the right (-19.24 ... +19.24). Rows 27.9 mm apart."""
    A, B, C = 1.778, 2.05, 2.531
    steps = [B, C, A, C, B, C, A, C, B, C, A, 2 * A, A, A, A, A, A, A]   # from pin 20 to pin 2... and 1
    x = -19.694
    pins = {20: (x, -13.95, 1.0, (1.3, 2.0))}
    for k, step in zip(range(19, 0, -1), steps + [A]):
        x += step
        pins[k] = (round(x, 3), -13.95, 1.0, (1.3 if k >= 9 and step < 1.9 else 1.4, 2.0))
    for k, x in zip(range(21, 28), [19.24, 15.24, 11.24, 3.62, -4.0, -11.62, -19.24]):
        pins[k] = (x, 13.95, 1.2, (2.4, 3.0))
    return pins

def silan_dip29_pins():
    """DIP-29A: Mitsubishi's Mini DIPIPM TYPE-B, numbered 1-29 without gaps."""
    b = mini_b_pins()
    order = sorted(k for k in b if k < 30) + sorted(k for k in b if k > 30)
    return {n: b[k] for n, k in enumerate(order, 1)}

def silan_sdip26_pins():
    return p641_pins()

def gen_model(pkg, pins, body, height, lead, tip=3.5, mark=None):
    """A simple model: body (w, h) of `height`, its bottom `lead - tip` above the board, and every pin a
    0.5 mm lead from the body down to `tip` below the board top, with a stub from the body edge."""
    w, h = body
    z0 = lead - tip
    lines = [f'body 0 0 {w} {h} {z0} {z0 + height}']
    for k, (x, y, drill, pad) in sorted(pins.items()):
        lw = 0.5 if (drill if not isinstance(drill, tuple) else drill[0]) <= 1.0 else 0.8
        mid = z0 + height / 2
        lines.append(f'pin {x} {y} {lw} 0.4 {-tip} {mid + 0.2}')
        edge = h / 2 * (1 if y > 0 else -1)
        lines.append(f'pin {x} {(y + edge) / 2} {lw} {abs(y - edge) + 0.4} {mid - 0.2} {mid + 0.2}')
    if mark:
        lines.append(f'mark {mark[0]} {mark[1]} 0.6 {z0 + height}')
    return '\n'.join(lines) + '\n'

PACKAGES.update({
    'Silan_DIP-24HL': dict(pins=silan_dip24_pins(), body=(38.0, 24.0), holes=[(-19.0, 0.0, 3.2), (19.0, 0.0, 3.2)],
                           step='Silan_DIP-24HL.stp', centre=(0.0, 0.0), shoulder=0.0, pins_down=True,
                           gen=dict(height=3.5, lead=14.0, tip=5.5, mark=(16.0, -10.0)),
                           doc='Silan DIP-24HL (Silan outline drawing; generated model)'),
    'Silan_DIP-27H': dict(pins=silan_dip27_pins(), body=(44.0, 26.8), holes=[(-20.35, 0.0, 3.3), (20.35, 0.0, 3.3)],
                          step='Silan_DIP-27H.stp', centre=(0.0, 0.0), shoulder=0.0, pins_down=True,
                          gen=dict(height=5.5, lead=7.9, tip=3.5, mark=(18.0, -10.0)),
                          doc='Silan DIP-27H (Silan outline drawing, like onsemi SPM27; generated model)'),
    'Silan_DIP-29A': dict(pins=silan_dip29_pins(), body=(52.5, 31.0), holes=[],
                          step='PSS20S71F6.stp', centre=(0.0, 0.0), shoulder=-1.35, pins_down=True,
                          doc='Silan DIP-29A (the package of Mitsubishi Mini DIPIPM TYPE-B; its model)'),
    'Silan_SDIP-26': dict(pins=silan_sdip26_pins(), body=(32.8, 18.8), holes=[],
                          step='SLIMDIP-NORMAL.stp', centre=(0.0, 1.78), shoulder=5.3,
                          doc='Silan SDIP-26A/C/D (the package of SLIMDIP; its model)'),
})

SILAN_PAGE = 'https://www.silan.com.cn/index.php/product/details/{}.html'
def silan_part(name, package, volts, amps, page, datasheet, what='IPM 3-phase inverter', switch='igbt'):
    return dict(name=name, package=package, maker='Silan', volts=volts, amps=amps, switch=switch,
                description=f'{what} {volts} V {amps} A, Silan {package.split("_")[1]}',
                datasheet=datasheet, page=SILAN_PAGE.format(page))

def silan_parts():
    """From tools/ipm/silan_parts.tsv: name, package, volts, amps, Silan page id, datasheet URL."""
    parts = []
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'silan_parts.tsv')) as f:
        for line in f:
            if line.strip() and not line.startswith('#'):
                name, package, volts, amps, page, url, *rest = line.rstrip('\n').split('\t')
                parts.append(silan_part(name, package, int(volts), int(amps), page, url,
                                        switch='mosfet' if rest and rest[0] == 'mosfet' else 'igbt'))
    return parts
PARTS.extend(silan_parts())

def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    own = '--private' in sys.argv
    args = [a for a in sys.argv[1:] if a != '--private']
    cli, models = args[0], args[1]
    output = args[2] if len(args) > 2 else os.path.join(os.path.dirname(__file__), '..', '..', 'libraries', 'ctrlLIBRARY', 'fab_IPM.ctrllib')
    with tempfile.TemporaryDirectory() as work:
        # Models whose maker forbids passing them on stay out of the shared library: the footprint names
        # the model, and only a build with --private (for one's own use) puts it in.
        shared = os.path.join(work, 'models')
        os.makedirs(shared)
        gen3d = os.environ.get('IPM_GEN3D', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'gen3d'))
        for name, pkg in PACKAGES.items():
            if 'gen' in pkg and os.path.exists(gen3d):
                spec = os.path.join(work, name + '.g')
                with open(spec, 'w') as f:
                    f.write(gen_model(name, pkg['pins'], pkg['body'], **pkg['gen']))
                subprocess.run([gen3d, spec, os.path.join(models, pkg['step']), name], stdout=subprocess.DEVNULL, check=True)
        for pkg in PACKAGES.values():
            source = os.path.join(models, pkg['step'])
            target = os.path.join(shared, pkg['step'])
            if os.path.exists(source) and not os.path.exists(target) and (own or pkg.get('model_shared', True)):
                os.symlink(os.path.abspath(source), target)
        pretty = os.path.join(work, 'IPM.pretty')
        os.makedirs(pretty)
        for name, pkg in PACKAGES.items():
            with open(os.path.join(pretty, name + '.kicad_mod'), 'w') as f:
                f.write(footprint(name, pkg))
        with open(os.path.join(work, 'IPM.kicad_sym'), 'w') as f:
            f.write('(kicad_symbol_lib (version 20231120) (generator "ctrlboard-ipm")\n')
            ready = [p for p in PARTS if FOOTPRINT_OF.get(p['package'], p['package']) in PACKAGES or os.environ.get('IPM_PREVIEW')]
            f.write('\n'.join(symbol(p) for p in ready))
            f.write('\n)\n')
        return subprocess.call([cli, 'convert-kicad', pretty, os.path.join(work, 'IPM.kicad_sym'), '-o', os.path.abspath(output),
                                '--models', shared, '--field', 'source=ctrlLIBRARY, fab_IPM'])

if __name__ == '__main__':
    sys.exit(main())
