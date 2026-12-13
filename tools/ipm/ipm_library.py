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
    """The module's inside drawn as the maker draws it in the datasheet ("Terminal assign and Internal
    circuit"): the control pins on the left in the order of their numbers into the gate drivers (one HVIC
    or one per phase, and the LVIC), the bootstrap diodes from the high-side supply to VB, the six IGBTs
    with their free-wheeling diodes as a staircase of three half bridges, and on the right P, U, V, W and
    the three N emitters."""
    pkg = part['package']
    functions = FUNCTIONS[pkg]
    G = 2.54
    by_name = {}
    for k, (name, kind, side) in functions.items():
        by_name.setdefault(name, []).append(k)
    left = sorted(k for k, (name, kind, side) in functions.items() if side == 'L' or name.startswith(('VB(', 'VS(')) or kind == 'no_connect')
    left = [k for k in left if functions[k][2] == 'L' or functions[k][0].startswith(('VB(', 'VS('))]
    # As in the datasheet: one row per pin number, a missing number leaves its row empty.
    row_of = {k: k - left[0] for k in left}
    def row(name, n=0):
        return row_of[by_name[name][n]]
    phases = ['U', 'V', 'W']
    per_phase_vcc = 'VCCH(U)' in by_name
    # High-side drivers: one box for all three, or one per phase.
    first_com = min(row_of[k] for k in by_name['COM'])
    if per_phase_vcc:
        starts = {ph: row(f'IN(H{ph})') for ph in phases}
        ends = {'U': starts['V'] - 1, 'V': starts['W'] - 1, 'W': max(row('VS(W)'), first_com)}
        hv_boxes = [(starts[ph], ends[ph]) for ph in phases]
        ho = {ph: starts[ph] for ph in phases}
        vs = {ph: starts[ph] + 1 for ph in phases}
        lv_start = ends['W'] + 1
    else:
        hv_boxes = [(0, first_com)]
        ho = {ph: 2 * i for i, ph in enumerate(phases)}
        vs = {ph: 2 * i + 1 for i, ph in enumerate(phases)}
        lv_start = first_com + 1
    lv_end = max(row_of.values())
    first_low = max(lv_start + 1, vs['W'] + 5)
    low = {ph: first_low + 2 * i for i, ph in enumerate(phases)}
    out_row = {ph: vs['W'] + 1 + i for i, ph in enumerate(phases)}
    lv_end = max(lv_end, low['W'] + 1)
    n_row = {ph: low['W'] + 2 + i for i, ph in enumerate(phases)}
    bottom_row = max(n_row['W'], max(row_of.values()))
    has_nc = any(kind == 'no_connect' for (_, kind, _) in functions.values())
    Y0 = round(((bottom_row + 1) * G) / 2 / G) * G       # rows centred on the origin, on the grid
    y = lambda r: Y0 - r * G

    L = -38.1
    names_end = L + 10.16                 # pin names are written inside up to here
    bx0, bx1 = L + 20.32, L + 33.02       # driver boxes
    col = {'U': bx1 + 10.16, 'V': bx1 + 20.32, 'W': bx1 + 30.48}
    R = bx1 + 45.72
    T, B = y(-3 if has_nc else -2), y(bottom_row + 1)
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
        ' ': [],
    }
    def text(t, cx, cy, size=1.6):
        k = size / 6
        x0 = cx - (len(t) * 6 * k - 2 * k) / 2
        for n, ch in enumerate(t):
            for stroke in STROKES[ch]:
                line(*[(x0 + n * 6 * k + px * k, cy - 3 * k + py * k) for px, py in stroke], w=0.2)

    def igbt(c, gy):
        """Gate at the left at height gy, collector (c, gy + 2.54), emitter (c, gy - 2.54), diode beside."""
        line((c - 3.05, gy - 1.27), (c - 3.05, gy + 1.27))
        line((c - 2.4, gy - 1.9), (c - 2.4, gy + 1.9), w=0.508)
        line((c - 2.4, gy + 0.76), (c, gy + 1.52), (c, gy + 2.54))
        line((c - 2.4, gy - 0.76), (c, gy - 1.52), (c, gy - 2.54))
        poly((c - 0.45, gy - 1.0), (c, gy - 1.52), (c - 0.8, gy - 1.62))
        line((c, gy + 2.03), (c + 2.54, gy + 2.03), (c + 2.54, gy + 0.76))
        poly((c + 1.78, gy - 0.76), (c + 3.3, gy - 0.76), (c + 2.54, gy + 0.76), (c + 1.78, gy - 0.76))
        line((c + 1.78, gy + 0.76), (c + 3.3, gy + 0.76))
        line((c + 2.54, gy - 0.76), (c + 2.54, gy - 2.03), (c, gy - 2.03))
        dot(c, gy + 2.03)
        dot(c, gy - 2.03)

    def bootstrap(x, ya, yc):
        """Bootstrap diode with its resistor from the supply (anode, ya) to VB (cathode, yc), upright."""
        d = 1 if yc > ya else -1
        m = (ya + yc) / 2
        # resistor 0.8 x 1.4 then diode 1.1 high, centred between the two rows
        line((x, ya), (x, m - d * 1.6))
        g.append(f'      (rectangle (start {x - 0.4:.2f} {m - d * 1.6:.2f}) (end {x + 0.4:.2f} {m - d * 0.4:.2f}) (stroke (width 0.2) (type default)) (fill (type none)))')
        line((x, m - d * 0.4), (x, m - d * 0.2))
        poly((x - 0.6, m - d * 0.2), (x + 0.6, m - d * 0.2), (x, m + d * 0.9), (x - 0.6, m - d * 0.2))
        line((x - 0.6, m + d * 0.9), (x + 0.6, m + d * 0.9))
        line((x, m + d * 0.9), (x, yc))
        dot(x, ya)
        dot(x, yc)

    # Control pins: a line from the names into their driver.
    for r in row_of.values():
        line((names_end, y(r)), (bx0, y(r)))
    for r0, r1 in hv_boxes:
        rect(bx0, y(r0) + G / 2, bx1, y(r1) - G / 2)
        text('HVIC', (bx0 + bx1) / 2, (y(r0) + y(r1)) / 2)
    rect(bx0, y(lv_start) + G / 2, bx1, y(lv_end) - G / 2)
    text('LVIC', (bx0 + bx1) / 2, (y(lv_start) + y(lv_end)) / 2)
    # Bootstrap diodes from the high-side supply to each VB.
    for i, ph in enumerate(phases):
        supply = row(f'VCCH({ph})') if per_phase_vcc else row('VCCH')
        bootstrap(L + 12.7 + (0 if per_phase_vcc else i * 2.54), y(supply), y(row(f'VB({ph})')))
    # Half bridges.
    for ph in phases:
        c = col[ph]
        igbt(c, y(ho[ph]))
        igbt(c, y(low[ph]))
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
    line((col['U'], y(-1)), (R - 6.35, y(-1)))

    pins = []
    for k in left:
        name, kind, _ = functions[k]
        pins.append((k, name, kind, L - 5.08, y(row_of[k]), 0))
    def put(name, r):
        for k in by_name.get(name, []):
            pins.append((k, name, functions[k][1], R + 5.08, y(r), 180))
    put('P', -1)
    for ph in phases:
        put(ph, out_row[ph])
        put(f'N({ph})', n_row[ph])
    for k, (name, kind, side) in functions.items():
        if kind == 'no_connect':
            pins.append((k, name, kind, R + 5.08, y(-2), 180))

    out = [f'  (symbol {q(part["name"])} (in_bom yes) (on_board yes)']
    props = [('Reference', 'U'), ('Value', part['name']), ('Footprint', pkg), ('Datasheet', part['datasheet']),
             ('Description', part['description']), ('Manufacturer', part['maker']), ('MPN', part['name']),
             ('Voltage', f'{part["volts"]} V'), ('Current', f'{part["amps"]} A'), ('Product page', part['page'])]
    for n, (key, value) in enumerate(props):
        hide = ' hide' if n >= 2 else ''
        py = T + 2.54 if key == 'Reference' else (B - 2.54 if key == 'Value' else 0)
        out.append(f'    (property {q(key)} {q(value)} (at {L:.2f} {py:.2f} 0) (effects (font (size 1.27 1.27)) (justify left){hide}))')
    out.append(f'    (symbol {q(part["name"] + "_0_1")}')
    out.append(f'      (rectangle (start {L:.2f} {T:.2f}) (end {R:.2f} {B:.2f}) (stroke (width 0.254) (type default)) (fill (type background)))')
    out.extend(g)
    out.append('    )')
    out.append(f'    (symbol {q(part["name"] + "_1_1")}')
    for k, name, kind, px, py, angle in pins:
        out.append(f'      (pin {kind} line (at {px:.2f} {py:.2f} {angle}) (length 5.08) (name {q(name)} (effects (font (size 1.27 1.27)))) (number {q(k)} (effects (font (size 1.27 1.27)))))')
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
