#!/usr/bin/env python3
"""apra Rail DB enclosures for the DIN rail (apra_Rail_DB): the boards that fit, where they go and a 3D model.

    python3 tools/apra/rail_library.py <ctrlboard-cli> <original3d> <rail3d> <folder of the originals> [output.ctrllib]

Sizes, board sizes and order numbers are those of the catalogue "Enclosure system apra Rail", edition 15, pages 36 to 38
(www.apra.de). The 3D models are those of apra-norm, 449-xxx-xx.stp anywhere in the folder; they also tell what the
catalogue does not: the slots of the holders the boards go into and the domes for the screws. An enclosure whose original
is not in the folder gets a simplified model drawn by rail3d, and its fields say so.
"""
import glob
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'epc'))
from epc_library import write_library  # noqa: E402

LIBRARY = 'apra_Rail_DB'
PAGE = 'https://www.apra.de/en/downloads/'
CATALOGUE = 'https://www.apra.de/wp-content/uploads/2026/10/rail_ausgabe_15_engl_klein.pdf'
HEIGHT, DEPTH = 90, 58
HOLE = 3.2   # for the screws of PCB1

# modules: width, the Y of PCB1 (the others are 0.6 less), the start of the order numbers, front panel light grey, transparent, its size
TYPES = {
    1: (18, 13.0, '449-310', ('449-310-11', '449-310-12'), '15.5 x 41.4 x 2.5 mm'),
    2: (36, 31.0, '449-320', ('449-320-01', '449-320-02'), '34 x 41.6 x 2.5 mm'),
    3: (53.5, 48.5, '449-330', ('449-330-01', '449-330-02'), '51.4 x 41.6 x 2.5 mm'),
    4: (72, 67.0, '449-340', ('449-340-01', '449-340-02'), '69.8 x 41.6 x 2.5 mm'),
    6: (107, 102.0, '449-360', ('449-360-11', '449-360-12'), '104.7 x 41.6 x 2.5 mm'),
    9: (160.6, 155.6, '449-370', ('449-370-11', '449-370-12'), '158.5 x 41.6 x 2.5 mm'),
    12: (211.8, 207.6, '449-380', ('449-380-11', '449-380-12'), '209.3 x 41.4 x 2.5 mm'),
}
# open for a front panel, ventilated, for terminals: the end of the order number for 1, 2, 3, 4, 6, 9 and 12 modules
VARIANTS = [
    ((0, 1, 1), ['55'] * 7), ((0, 1, 0), ['50'] * 7), ((0, 0, 1), ['45'] * 7), ((0, 0, 0), ['40'] * 7),
    ((1, 1, 1), ['65'] * 7), ((1, 1, 0), ['60'] * 7),
    ((1, 0, 1), ['05', '35', '15', '15', '05', '05', '05']), ((1, 0, 0), ['70', '30', '10', '10', '00', '00', '00']),
]


def nm(mm):
    return int(round(mm * 1e6))


def rectangle(w, h):
    return [[nm(-w / 2), nm(-h / 2)], [nm(w / 2), nm(-h / 2)], [nm(w / 2), nm(h / 2)], [nm(-w / 2), nm(h / 2)]]


BOARD = 1.6   # as thick as a board is unless told otherwise
# What every original says, the same in all of them: the slots of the holders for lying boards (their floor and height) and
# for standing ones (the middle and the width). The holders leave room for two more lying ones, on their uppermost ribs.
SLOTS = {(25.7, 2.0), (28.5, 2.0), (42.7, 2.0), (45.5, 2.0), (53.2, 1.5)}
STANDS = {(-11.0, 2.0), (0.0, 2.0), (11.0, 2.0)}


def places(width, y1, domes):
    """Where a board goes: its frame in that of the model (X along the rail, Y across it, Z away from it); Z = 0 is its top."""
    y = y1 - 0.6
    end = width / 2 - 2.0 - BOARD   # PCB6: between the wall and the ribs of the cover, its top facing inwards
    flat, up = dict(x=[1, 0, 0], y=[0, 1, 0]), [0, 0, 1]
    out = [
        dict(name='PCB1', size=(y1, 86.0), origin=[0, 0, 10.0 + BOARD], holes=domes, **flat),   # on the domes
        dict(name='PCB2', size=(y, 85.6), origin=[0, 0, 25.7 + BOARD], **flat),
        dict(name='PCB3 lower', size=(y, 56.6), origin=[0, 0, 28.5 + BOARD], **flat),
        dict(name='PCB3 upper', size=(y, 56.6), origin=[0, 0, 42.7 + BOARD], **flat),   # one slot higher the cover is in the way
        dict(name='PCB4', size=(y, 40.6), origin=[0, 0, 48.3 + BOARD], **flat),
    ]
    # Standing boards begin where PCB1 ends, their parts look towards -Y.
    out += [dict(name=f'PCB5 {n}', size=(y, 43.0), origin=[0, at - BOARD / 2, 11.6 + 43.0 / 2], x=[1, 0, 0], y=up) for n, at in (('a', 11.0), ('b', 0.0), ('c', -11.0))]
    out += [dict(name='PCB6 left', size=(58.2, 34.3), origin=[-end, 0, 11.6 + 34.3 / 2], x=[0, 1, 0], y=up),
            dict(name='PCB6 right', size=(58.2, 34.3), origin=[end, 0, 11.6 + 34.3 / 2], x=[0, -1, 0], y=up)]
    return out


def part_of(modules, width, y1, domes, order, panels, panel_size, kind, original):
    is_open, vents, terminals = kind
    words = ('open for a front panel' if is_open else 'closed', 'ventilated' if vents else 'not ventilated', 'for terminals' if terminals else 'standard')
    where = places(width, y1, domes)
    fields = {
        'category': 'Enclosures', 'manufacturer': 'apra-norm', 'mpn': order, 'source': LIBRARY, 'datasheet': CATALOGUE, 'web': PAGE,
        'license': '3D model (c) apra-norm Elektromechanik GmbH, the rest GPL-3.0' if original else 'GPL-3.0 (3D model drawn by ctrlBOARD from the catalogue of apra-norm)',
        'description': f'DIN rail enclosure apra Rail DB, {modules} module{"s" if modules > 1 else ""}, {width:g} x {HEIGHT} x {DEPTH} mm, ' + ', '.join(words),
        'Material': 'PC, UL 94 V-0; top RAL 7035 light grey, base RAL 7016 anthracite grey',
        'Boards': f'PCB1 {y1:g} x 86, PCB2 {y1 - 0.6:g} x 85.6, PCB3 {y1 - 0.6:g} x 56.6 (two), PCB4 {y1 - 0.6:g} x 40.6, PCB5 {y1 - 0.6:g} x 43 (three, standing), PCB6 58.2 x 34.3 mm (at both ends)',
        'Screws': 'PCB1 on domes 2.7 x 8 mm of the base; with a board 1.5 mm thick the screws are 6.5 to 9.5 mm long',
        'Design note': 'Lying boards go into slots 2 mm high, their floors 25.7, 28.5, 31.3, 42.7, 45.5 and 48.3 mm from the back; standing ones into slots at -11, 0 and 11 mm. PCB6 stands behind the ribs of the cover, instead of the holders'
                       + ('' if original else '. The 3D model is simplified: apra-norm offers no original of this type'),
    }
    if is_open:
        fields['Front panel'] = f'{panels[0]} light grey, {panels[1]} transparent, {panel_size}'
    name = 'apra_' + order
    first = where[0]['size']
    y = HEIGHT / 2
    graphics = [
        {'layer': 'Edge.Cuts', 'polygon': rectangle(*first), 'width': 50000},
        {'layer': 'F.Fab', 'polygon': rectangle(width, HEIGHT), 'width': 100000},
        {'at': [0, nm(y + 1.6)], 'layer': 'F.Fab', 'size': 1000000, 'text': '${REFERENCE}', 'width': 150000},
        {'at': [0, nm(-y - 1.6)], 'layer': 'F.Fab', 'size': 1000000, 'text': '${VALUE}', 'width': 150000},
    ]
    listed = [{'name': p['name'], 'rings': [rectangle(*p['size'])], 'holes': [[nm(x), nm(y), nm(HOLE)] for x, y in p.get('holes', [])], 'origin': p['origin'], 'x': p['x'], 'y': p['y']} for p in where]
    footprint = {'name': name, 'fields': fields, 'graphics': graphics, 'pads': [], 'model': name + '.step', 'places': listed}
    return footprint, symbol_of(order, fields, name)


def symbol_of(mpn, fields, footprint):
    g = 2540000
    symbol = {'name': mpn, 'value': mpn, 'prefix': 'MP', 'fields': fields, 'pins': [], 'units': 1,
              'graphics': [{'filled': True, 'rect': [-3 * g, g, 3 * g, -g], 'unit': 1}, {'filled': False, 'rect': [-5 * g // 2, -g // 4, 5 * g // 2, -g // 2], 'unit': 1}]}
    if footprint:
        symbol['footprint'] = footprint
    return symbol


def kicad_mod(name):
    """Only to have the model read by the converter: a footprint that names it."""
    return f'(footprint "{name}" (layer "F.Cu") (pad "" np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers "*.Cu")) (model "{name}.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0))))'


def measured(text):
    """What original3d tells of an enclosure: its domes, slots and stands."""
    said = {'dome': set(), 'slot': set(), 'stand': set()}
    for line in text.splitlines():
        word, *numbers = line.split() or ['']
        if word in said:
            said[word].add(tuple(round(float(n), 1) + 0.0 for n in numbers))
    return said


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    cli, original3d, rail3d, folder = (os.path.abspath(p) for p in sys.argv[1:5])
    output = sys.argv[5] if len(sys.argv) > 5 else os.path.join(HERE, '..', '..', 'libraries', 'Enclosures', LIBRARY + '.ctrllib')
    originals = {}
    for path in sorted(glob.glob(os.path.join(folder, '**', '449-3??-??.st*p'), recursive=True)):
        originals.setdefault(os.path.basename(path)[:10], path)
    library, drawn = {'footprints': [], 'symbols': []}, []
    with tempfile.TemporaryDirectory() as work:
        for i, (modules, (width, y1, start, panels, panel_size)) in enumerate(TYPES.items()):
            orders = [(kind, f'{start}-{ends[i]}') for kind, ends in VARIANTS]
            domes = None
            for kind, order in orders:
                if order not in originals:
                    continue
                made = subprocess.run([original3d, originals[order], os.path.join(work, 'apra_' + order + '.step'), order, str(width)], check=True, capture_output=True, text=True)
                said = measured(made.stdout)
                here = sorted((x, y) for x, y, z, _ in said['dome'] if z == 10.0)
                if said['slot'] != SLOTS or said['stand'] != STANDS or not here or (domes or here) != here:
                    raise SystemExit(f'{order}: not as the others: {said}')
                domes = here
            if domes is None:
                raise SystemExit(f'{start}: no original of this width, so no domes')
            for kind, order in orders:
                footprint, symbol = part_of(modules, width, y1, domes, order, panels, panel_size, kind, order in originals)
                library['footprints'].append(footprint)
                library['symbols'].append(symbol)
                if order not in originals:
                    drawn.append(order)
                    subprocess.run([rail3d, os.path.join(work, footprint['name'] + '.step'), order, str(width)] + [str(k) for k in kind], check=True, stdout=subprocess.DEVNULL)
                with open(os.path.join(work, footprint['name'] + '.kicad_mod'), 'w') as out:
                    out.write(kicad_mod(footprint['name']))
            # The front panels are ordered by themselves: symbols for the bill of materials.
            for number, colour in zip(panels, ('light grey RAL 7035', 'transparent')):
                library['symbols'].append(symbol_of(number, {
                    'category': 'Enclosures', 'manufacturer': 'apra-norm', 'mpn': number, 'source': LIBRARY, 'datasheet': CATALOGUE, 'web': PAGE,
                    'license': 'GPL-3.0', 'description': f'Front panel for apra Rail DB, {modules} module{"s" if modules > 1 else ""}, open types, {colour}, {panel_size}'}, None))
        raw = os.path.join(work, 'raw.ctrllib')
        subprocess.run([cli, 'convert-kicad', work, '--models', work, '-o', raw], check=True)
        shutil.copy(raw[:-len('.ctrllib')] + '.ctrlmodels', output[:-len('.ctrllib')] + '.ctrlmodels')
    write_library(library, output)
    print(len(library['footprints']), 'footprints,', len(library['symbols']), 'symbols; drawn, not original:', ' '.join(drawn) or 'none')
    return 0


if __name__ == '__main__':
    sys.exit(main())
