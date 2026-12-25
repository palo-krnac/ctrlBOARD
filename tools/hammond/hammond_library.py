#!/usr/bin/env python3
"""Hammond 1551V vented enclosures (fab_HAMMOND): the board that fits, its holes and a 3D model, from Hammond's drawings.

    python3 tools/hammond/hammond_library.py <ctrlboard-cli> <enclosure3d> [output.ctrllib]

Every figure below is written on the drawing of its type (hammfg.com/files/parts/pdf/<part>.pdf, REV 31.08.2023),
but for those marked "measured", which are taken from the picture. The STEP files of Hammond are not used.
"""
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'epc'))
from epc_library import write_library  # noqa: E402

SOURCE = 'ctrlLIBRARY, fab_HAMMOND'
PAGE = 'https://www.hammfg.com/electronics/small-case/plastic/1551v'
COLOURS = {'BK': ('black', (0.09, 0.09, 0.10)), 'GY': ('grey', (0.55, 0.56, 0.57)), 'WH': ('white', (0.93, 0.93, 0.91))}
BOARD = 1.6      # the board the model stands around
STANDOFF = 4.0   # above the inside floor
FLOOR = 2.5      # thickness of the base
TOTAL = 20.3
ROOM = 15.3      # from the inside floor to the ceiling
SCREW = 2.5      # hole for the #2 screw: written on the drawings of the round types, the same screw holds the others

# size: outside; r: corners outside; flat: the even part of the top; inner: room at the bottom and at the top of the cover.
# board, board_r: the largest board; side: (from the top edge, length, depth) of the notches left and right;
# bottom: (from the left edge, width, between them, depth) of the two at the lower edge. holes: spacing.
# slots: x, y, length, angle; punch: x, y, diameter; vents: on the upper and lower, and on the left and right wall.
SQUARE = {
    '1551V1': dict(size=(40, 40), r=6.0, flat=32.76, inner=(34.93, 33.96), board=(34, 34), board_r=3.5, side=(11, 12, 1.5), bottom=None,   # r, board_r measured
                   holes=(23, 23), slots=[(-7, 4, 8, 0), (6, 4, 8, 90)], punch=(0, -7, 11.09), vents=(6, 6)),
    '1551V2': dict(size=(80, 40), r=6.0, flat=32.76, inner=(34.93, 33.96), board=(74, 34), board_r=3.5, side=(11, 12, 1.5), bottom=None,   # r, board_r measured
                   holes=(58, 23), slots=[(-24.5, 0, 9, 0), (25.5, 0, 9, 90)], punch=(0, 0, 15), vents=(16, 6)),
    '1551V3': dict(size=(60, 60), r=10.0, flat=49.87, inner=(55.10, 54.06), board=(54, 54), board_r=7.0, side=(12.8, 12, 1.5), bottom=(9.65, 3.5, 27.75, 2.75),
                   holes=(29, 38), slots=[(0, 20, 9, 90), (0, -20, 9, 0)], punch=(0, 0, 15), vents=(8, 8)),
    '1551V4': dict(size=(80, 80), r=10.0, flat=69.87, inner=(75.10, 74.06), board=(74, 74), board_r=7.0, side=(14.05, 12, 1.5), bottom=(7.03, 3.5, 52.95, 2.73),   # r, board_r measured
                   holes=(49, 58), slots=[(0, 20, 9.09, 90), (0, -20, 9.09, 0)], punch=(0, 0, 15), vents=(12, 12)),
}
# notch: width and the diameter inside it, at the top and the bottom of the board; vents: how many on a side, degrees apart.
ROUND = {
    '1551V11': dict(size=45, flat=35.07, inner=(39.91, 39.06), board=39, notch=(10.61, 36.8), holes=20, slots=[(-12.01, 0, 8, 0), (11, 0, 8, 90)], punch=11, vents=(11, 12.0)),
    '1551V12': dict(size=60, flat=50.07, inner=(54.91, 54.06), board=54, notch=(11.21, 51.8), holes=30, slots=[(-18.01, 0, 8, 0), (18, 0, 8, 90)], punch=15, vents=(17, 8.6)),
    '1551V13': dict(size=80, flat=70.07, inner=(74.91, 74.06), board=73.5, notch=(15.13, 71.3), holes=45, slots=[(-22.01, 0, 8, 0), (22, 0, 8, 90)], punch=15, vents=(22, 6.7)),
}
VENT = 1.39
VENT_PITCH = 4.25
VENT_DEPTH = 3.86
VENT_DOWN = 14.75    # from the top of the cover


def nm(mm):
    return int(round(mm * 1e6))


def square_ring(t):
    """The largest board: its corner points in order, and the radius each corner has."""
    (w, h), r = t['board'], t['board_r']
    x, y = w / 2, h / 2
    top, length, depth = t['side']
    small = 0.5   # corners of the notches, measured
    a, b = y - top, y - top - length
    pts = [(-x, y, r), (x, y, r), (x, a, small), (x - depth, a, small), (x - depth, b, small), (x, b, small), (x, -y, r)]
    if t['bottom']:
        left, width, between, deep = t['bottom']
        n1 = -x + left
        n2 = n1 + width + between
        pts += [(n2 + width, -y, 0), (n2 + width, -y + deep, small), (n2, -y + deep, small), (n2, -y, 0),
                (n1 + width, -y, 0), (n1 + width, -y + deep, small), (n1, -y + deep, small), (n1, -y, 0)]
    return pts + [(-x, -y, r), (-x, b, small), (-x + depth, b, small), (-x + depth, a, small), (-x, a, small)]


def rounded(pts, step=5):
    """The corners rounded, as points: every `step` degrees at most."""
    ring = []
    for i, (px, py, r) in enumerate(pts):
        if not r:
            ring.append((px, py))
            continue
        ax, ay, _ = pts[i - 1]
        bx, by, _ = pts[(i + 1) % len(pts)]
        la, lb = math.hypot(ax - px, ay - py), math.hypot(bx - px, by - py)
        ua, ub = ((ax - px) / la, (ay - py) / la), ((bx - px) / lb, (by - py) / lb)
        cx, cy = px + (ua[0] + ub[0]) * r, py + (ua[1] + ub[1]) * r   # all corners are right angles
        start = math.atan2(py + ua[1] * r - cy, px + ua[0] * r - cx)
        end = math.atan2(py + ub[1] * r - cy, px + ub[0] * r - cx)
        sweep = (end - start + math.pi) % (2 * math.pi) - math.pi
        n = int(round(90 / step))
        ring += [(cx + r * math.cos(start + sweep * k / n), cy + r * math.sin(start + sweep * k / n)) for k in range(n + 1)]
    return ring


def round_ring(t):
    outer = t['board'] / 2
    width, inner = t['notch'][0] / 2, t['notch'][1] / 2
    big, small = math.asin(width / outer), math.asin(width / inner)

    def arc(r, start, end, n):
        return [(r * math.sin(start + (end - start) * k / n), r * math.cos(start + (end - start) * k / n)) for k in range(n + 1)]
    pi = math.pi
    return (arc(inner, -small, small, 12) + arc(outer, big, pi - big, 60) + arc(inner, pi - small, pi + small, 12) + arc(outer, pi + big, 2 * pi - big, 60))


def vents_of(name):
    out = []
    if name in SQUARE:
        t = SQUARE[name]
        w, h = t['size']
        across, along = t['vents']
        for count, wall, angles in ((across, h / 2, (90, 270)), (along, w / 2, (0, 180))):
            for k in range(count):
                shift = (k - (count - 1) / 2) * VENT_PITCH
                for angle in angles:
                    c, s = round(math.cos(math.radians(angle))), round(math.sin(math.radians(angle)))
                    out.append((wall * c - shift * s, wall * s + shift * c, angle))
    else:
        # The latches are above and below, where the board has its notches: no vents there.
        t = ROUND[name]
        count, step = t['vents']
        for side in (0, 180):
            for k in range(count):
                angle = side + (k - (count - 1) / 2) * step
                out.append((t['size'] / 2 * math.cos(math.radians(angle)), t['size'] / 2 * math.sin(math.radians(angle)), angle))
    return out


def holes_of(name):
    x, y = SQUARE[name]['holes'] if name in SQUARE else (ROUND[name]['holes'],) * 2
    return [(-x / 2, y / 2), (x / 2, y / 2), (-x / 2, -y / 2), (x / 2, -y / 2)]


def model_input(name, colour):
    floor = -BOARD - STANDOFF
    base = floor - FLOOR
    top = base + TOTAL
    slope = 1.2   # the walls lean in: measured
    if name in SQUARE:
        t = SQUARE[name]
        (w, h), r = t['size'], t['r']
        low, high = (w - (min(w, h) - t['inner'][0])), (w - (min(w, h) - t['inner'][1]))
        low_h, high_h = h - (min(w, h) - t['inner'][0]), h - (min(w, h) - t['inner'][1])
        inner = (low, low_h, r - 2.5, high, high_h, r - 3)
        punch = t['punch']
        flat = min(w, h) - slope - t['flat']
    else:
        t = ROUND[name]
        w = h = t['size']
        r = w / 2
        inner = (t['inner'][0], t['inner'][0], t['inner'][0] / 2, t['inner'][1], t['inner'][1], t['inner'][1] / 2)
        punch = (0, 0, t['punch'])
        flat = w - slope - t['flat']
    lines = [f'size {w} {h} {r}', f'top {w - slope} {h - slope} {r - slope / 2}', 'inner ' + ' '.join(f'{v:.4f}' for v in inner),
             f'levels {base:.4f} {floor:.4f} {floor:.4f} {floor + ROOM:.4f} {top:.4f}', f'edge {flat / 2:.4f}', 'colour %g %g %g' % colour,
             'punch %g %g %g' % punch]
    lines += [f'post {x} {y} 3.9 {STANDOFF} 1.8 5' for x, y in holes_of(name)]   # 1.8: measured
    lines += [f'slot {x} {y} {length} 4 {angle}' for x, y, length, angle in t['slots']]
    lines += [f'vent {x:.5f} {y:.5f} {angle:.4f} {VENT} {VENT_DEPTH} {top - VENT_DOWN:.4f}' for x, y, angle in vents_of(name)]
    return '\n'.join(lines) + '\n'


def outside(name):
    if name in SQUARE:
        (w, h), r = SQUARE[name]['size'], SQUARE[name]['r']
        return rounded([(-w / 2, h / 2, r), (w / 2, h / 2, r), (w / 2, -h / 2, r), (-w / 2, -h / 2, r)], 10)
    r = ROUND[name]['size'] / 2
    return [(r * math.cos(math.radians(a)), r * math.sin(math.radians(a))) for a in range(0, 360, 5)]


def part_of(name, code):
    word, _ = COLOURS[code]
    mpn = name + code
    if name in SQUARE:
        size = '%g x %g x 20 mm' % SQUARE[name]['size']
        board = '%g x %g mm' % SQUARE[name]['board']
    else:
        size = '%g mm round x 20 mm' % ROUND[name]['size']
        board = '%g mm round' % ROUND[name]['board']
    above = ROOM - STANDOFF - BOARD
    fields = {
        'category': 'Enclosures', 'manufacturer': 'Hammond Manufacturing', 'mpn': mpn, 'source': SOURCE,
        'datasheet': f'https://www.hammfg.com/files/parts/pdf/{name}BK.pdf', 'web': PAGE,
        'license': 'GPL-3.0 (drawn by ctrlBOARD from the drawing of Hammond Manufacturing)',
        'description': f'Vented snap-together ABS enclosure, {word}, {size}',
        'Largest board': board, 'Screws': '4x #2 x 3/16" self-tapping, Hammond 1553WTS100 (100 pieces), 0.25-0.30 Nm',
        'Room': f'{above:.1f} mm above a {BOARD} mm board, {STANDOFF:g} mm below it',
        'Design note': f'The 3D model stands around a board {BOARD} mm thick; it has no latches and no lettering',
    }
    footprint = 'Hammond_' + mpn
    ring = rounded(square_ring(SQUARE[name])) if name in SQUARE else round_ring(ROUND[name])
    y = (SQUARE[name]['size'][1] if name in SQUARE else ROUND[name]['size']) / 2
    graphics = [
        {'layer': 'Edge.Cuts', 'polygon': [[nm(px), nm(py)] for px, py in ring], 'width': 50000},
        {'layer': 'F.Fab', 'polygon': [[nm(px), nm(py)] for px, py in outside(name)], 'width': 100000},
        {'at': [0, nm(y + 1.6)], 'layer': 'F.Fab', 'size': 1000000, 'text': '${REFERENCE}', 'width': 150000},
        {'at': [0, nm(-y - 1.6)], 'layer': 'F.Fab', 'size': 1000000, 'text': '${VALUE}', 'width': 150000},
    ]
    graphics += [{'layer': 'B.Fab', 'circle': [nm(px), nm(py), nm(1.95)], 'width': 100000} for px, py in holes_of(name)]
    pads = [{'at': [nm(px), nm(py)], 'drill': nm(SCREW), 'name': '', 'shape': 'circle', 'size': [nm(SCREW), nm(SCREW)], 'type': 'mechanical'} for px, py in holes_of(name)]
    g = 2540000
    symbol = {
        'name': mpn, 'value': mpn, 'prefix': 'MP', 'footprint': footprint, 'fields': fields, 'pins': [], 'units': 1,
        'graphics': [{'filled': True, 'rect': [-3 * g, g, 3 * g, -g], 'unit': 1}, {'filled': False, 'rect': [-2.5 * g, -g // 4, 2.5 * g, -g // 2], 'unit': 1}],
    }
    symbol['graphics'][1]['rect'] = [int(v) for v in symbol['graphics'][1]['rect']]
    return {'name': footprint, 'fields': fields, 'graphics': graphics, 'pads': pads, 'model': footprint + '.step'}, symbol


def kicad_mod(name):
    """Only to have the model read by the converter: a footprint that names it."""
    return f'(footprint "{name}" (layer "F.Cu") (pad "" np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers "*.Cu")) (model "{name}.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0))))'


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    cli, gen3d = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    output = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, '..', '..', 'libraries', 'ctrlLIBRARY', 'fab_HAMMOND.ctrllib')
    library = {'footprints': [], 'symbols': []}
    with tempfile.TemporaryDirectory() as work:
        for name in list(SQUARE) + list(ROUND):
            for code, (_, colour) in COLOURS.items():
                footprint, symbol = part_of(name, code)
                library['footprints'].append(footprint)
                library['symbols'].append(symbol)
                text, step = os.path.join(work, 'in.txt'), os.path.join(work, footprint['name'] + '.step')
                with open(text, 'w') as out:
                    out.write(model_input(name, colour))
                subprocess.run([gen3d, text, step, name + code], check=True, stdout=subprocess.DEVNULL)
                with open(os.path.join(work, footprint['name'] + '.kicad_mod'), 'w') as out:
                    out.write(kicad_mod(footprint['name']))
        raw = os.path.join(work, 'raw.ctrllib')
        subprocess.run([cli, 'convert-kicad', work, '--models', work, '-o', raw], check=True)
        shutil.copy(raw[:-len('.ctrllib')] + '.ctrlmodels', output[:-len('.ctrllib')] + '.ctrlmodels')
    write_library(library, output)
    print(len(library['footprints']), 'footprints,', len(library['symbols']), 'symbols')
    return 0


if __name__ == '__main__':
    sys.exit(main())
