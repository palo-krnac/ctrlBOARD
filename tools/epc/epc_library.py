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
}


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
    # EPC2090, EPC2091 and EPC2092 are copper-pillar dies for packaging, not for a board (their datasheets say
    # so): they have no land pattern and stay out.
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
        subprocess.run([cli, 'convert-kicad', d('altium'), d('kicad', 'KiFootprints'), d('kicad', 'KiSymbols'),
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
        for part, (twin, renamed) in SAME_AS.items():
            if part in by_name or twin not in by_name or part not in info:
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
            f.update({'manufacturer': 'EPC', 'mpn': name, 'source': 'ctrlLIBRARY, fab_EPC', 'Case': case})
            if digikey:
                f['Digi-Key'] = digikey[0]
            page = info.get(name, {})
            f['Product page'] = f'{BASE}/epc/products/gan-fets-and-ics/{name.lower()}'
            ds = page.get('ds') or ''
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
            f['Assembly guide'] = ASSEMBLY
            f['Design guide'] = DESIGN
            f['Design note'] = DESIGN_NOTE
            used[name] = True
        write_library(lib, output)
        shutil.copy(models_file, output[:-len('.ctrllib')] + '.ctrlmodels')
    missing = sorted(p for p in info if p not in used and p not in ('EPC2090', 'EPC2091', 'EPC2092'))
    print(f'symbols: {len(lib["symbols"])}, footprints: {len(lib["footprints"])}, with a PSpice model for simulation: {simulated}')
    print('on the web but in neither library:', ' '.join(missing))
    return 0


if __name__ == '__main__':
    sys.exit(main())
