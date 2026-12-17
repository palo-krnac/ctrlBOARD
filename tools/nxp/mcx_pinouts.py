#!/usr/bin/env python3
"""The pin tables of NXP's MCX microcontrollers, read from NXP's datasheets into tools/nxp/mcx_pinouts.json, which
mcx_libraries.py draws the symbols from.

    python3 tools/nxp/mcx_pinouts.py <folder with the datasheets>

The folder holds the datasheets as NXP publishes them (the file names may carry a prefix):
- MCXNP184M150F70.pdf (MCX N246/247/526/527/536/537/546/547/946/947, Rev. 9): table "pinmux" of chapter 7
- MCXNTP184M170F70.pdf (the same parts with T, Rev. 2.0): the same table; it must agree with the one above
- MCXAP144M240F60.pdf (MCX A345/346/355/356/365/366, Rev. 6): table "Pinmux" of chapter 7
- MCXN23x.pdf (MCX N235/N236): its attached MCXN23x_pinout.xlsx, sheet MCXN23x_Pinmux (needs pypdf and openpyxl)

Every pin gets the names of the table (several when the package joins them on one pin, "P4_0/ANA_0") and then its
functions: ALT1 ... ALTn of "Pinmux Assignment" and the ANALOG functions of "Alternate Functions", as NXP's own
symbols name the pins (P1_8/TRACE_DATA0/FC4_P0/...).
Needs pdftotext (poppler).
"""
import collections
import glob
import io
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'mcx_pinouts.json')

TOK = r'(?:[A-Z]{0,2}\d+(?:\s*,\s*[A-Z]{0,2}\d+)*,?|--|-)'
SKIP = re.compile(r'All information provided|Product data sheet|NXP Semiconductors|Table \d+\.|Pin Name|continued|'
                  r'Document feedback|^\s*\d+ / \d+\s*$|Mixed-signal|Highly integrated|MCX[AENT]')
PORT = re.compile(r'P\d+_\d+')


def text_of(pdf):
    return subprocess.run(['pdftotext', '-layout', pdf, '-'], check=True, capture_output=True).stdout.decode('utf-8')


def table(text, start, end, ncols):
    """[(name, [[numbers of column 1], ...], [functions])] of the rows of a pin table in the text of a datasheet."""
    lines = text.split('\n')
    s = next(i for i, l in enumerate(lines) if start in l)
    e = next(i for i in range(s, len(lines)) if end in lines[i])
    pat = re.compile(r'^ {0,6}([A-Z][A-Z0-9_/]*(?: /)?)\s+' + r'\s+'.join(['(' + TOK + ')'] * ncols) + r'(?=\s|$)')
    heads = [i for i in range(s, e) if pat.match(lines[i])] + [e]
    out = []
    for i, nxt in zip(heads, heads[1:]):
        m = pat.match(lines[i])
        name = m.group(1).replace(' ', '')
        texts = [m.group(k) for k in range(2, 2 + ncols)]
        starts = [m.start(k) for k in range(2, 2 + ncols)]
        # A name too long for its column goes on in the next lines ("VDD_LDO_SY" / "S"), beside the other columns
        # or alone; a list of balls too long for its column goes on below it ("G7,H7,J7," / ... "F5,F6,F8,F" / "9").
        j = i + 1
        while j < nxt and lines[j].strip():
            line = lines[j]
            tail = re.match(r' {0,6}([A-Z0-9_/]{1,6})\s{10,}\S', line)
            if tail:
                name += tail.group(1)
                j += 1
                continue
            frag = re.fullmatch(r'( *)(\S(?:.*\S)?)\s*', line)
            col = len(frag.group(1))
            if col <= 6 and re.fullmatch(r'[A-Z0-9_/]{1,12}', frag.group(2)):
                name += frag.group(2)
            elif re.fullmatch(r'[A-Z0-9,][A-Z0-9, ]*', frag.group(2)):
                k = min(range(ncols), key=lambda q: abs(starts[q] - col))
                texts[k] += frag.group(2).replace(' ', '')
            else:
                break
            j += 1
        cells = [[x for x in re.split(r'\s*,\s*', t) if x] if t not in ('--', '-') else [] for t in texts]
        # The functions: the Pinmux Assignment column (ALTn - NAME, a name can go on in the next line) and the
        # ANALOG functions of the Alternate Functions column; the columns move a little from page to page.
        alt0 = lines[i].find('ALT0')
        body = [l for l in lines[i:nxt] if not SKIP.search(l)]
        sides = [x.start() for l in body for x in [re.search(r'\b(ISP|ANALOG|VDD SYS)\b(?! *[a-z])', l)] if x]
        side = min(sides) - 1 if sides else None
        norm = lambda t: re.sub(r'\s*-\s*', ' - ', re.sub(r'\s+', ' ', t))  # noqa: E731
        cut = lambda seg: (re.match(r'\s*(\S(?:.*?\S)?)(?=\s{3,}|\s*$)', seg) or [None, ''])[1]  # noqa: E731
        # Only what starts in the column: a line with nothing there would give the next column's text.
        mux = ' '.join(cut(l[alt0 - 6:]) for l in body if alt0 > 0 and re.match(r'\s{0,10}\S', l[alt0 - 6:]))
        # A name broken in two lines ("USB1_VBUSVALID_E" / "XT") is one name.
        mux = re.sub(r'(ALT\d+ - [A-Za-z0-9_]+) ([A-Za-z0-9_]+)(?= ALT|$)', r'\1\2', norm(mux).strip())
        functions = [f for _, f in re.findall(r'ALT(\d+) - ([A-Za-z0-9_]+)', mux)]
        other = re.sub(r'([/_])\s+', r'\1', norm(' '.join(l[side - 4:] for l in body))) if side else ''
        for f in re.findall(r'ANALOG - ([A-Za-z0-9_/]+)', other.replace('ANALOG -  -', 'ANALOG -')):
            functions += [x for x in f.split('/') if x]
        out.append((name, cells, functions))
    return out


def pins(rows, k):
    """{number: name} of column k: the names of the table on the pin, then the functions of each."""
    names = collections.OrderedDict()
    funcs = collections.defaultdict(list)
    for name, cells, functions in rows:
        for n in cells[k]:
            names.setdefault(n, [])
            if name not in names[n]:
                names[n].append(name)
            for f in functions:
                if f not in funcs[n]:
                    funcs[n].append(f)
    out = {}
    for n, ns in names.items():
        ns = sorted(ns, key=lambda x: 0 if PORT.fullmatch(x) else 1)  # the port first: P4_0/ANA_0
        out[n] = '/'.join(ns + [f for f in funcs[n] if f not in ns and not f.startswith('ALT')])
    return out


def ordered(table_):
    def key(n):
        m = re.fullmatch(r'([A-Z]*)(\d+)', n)
        return (m.group(1), int(m.group(2))) if m else (n, 0)
    return [[n, table_[n]] for n in sorted(table_, key=key)]


def find(folder, name):
    hits = [p for p in glob.glob(os.path.join(folder, '*.pdf')) if os.path.basename(p).endswith(name)]
    if not hits:
        raise SystemExit(f'{name} is not in {folder}')
    return hits[0]


def mcx_n(folder):
    """MCX N24x/N52x/N53x/N54x/N94x and their T parts: one table, the HLQFP100 in two columns (N94; the rest)."""
    tables = []
    for name in ('MCXNP184M150F70.pdf', 'MCXNTP184M170F70.pdf'):
        rows = table(text_of(find(folder, name)), 'pinout table is also given below', 'Pinout Diagrams', 5)
        tables.append({'VFBGA184': pins(rows, 0), 'HLQFP100-N94': pins(rows, 3), 'HLQFP100-N5': pins(rows, 4)})
    if tables[0] != tables[1]:
        raise SystemExit('the pin tables of MCXNP184M150F70 and MCXNTP184M170F70 differ')
    t = tables[0]
    if len(t['VFBGA184']) != 184 or len(t['HLQFP100-N94']) != 101 or len(t['HLQFP100-N5']) != 101:
        raise SystemExit(f'MCX N: {[len(v) for v in t.values()]} pins, 184/101/101 expected')
    return {'source': 'NXP MCXNP184M150F70 Rev. 9 (7 October 2026) and MCXNTP184M170F70 Rev. 2.0, table pinmux',
            'tables': {k: ordered(v) for k, v in t.items()}}


def mcx_a3(folder):
    """MCX A34x/A35x/A36x: LQFP144 and WFBGA169 alike, the LQFP100 and LQFP64 of the A36x (with USB) apart."""
    rows = table(text_of(find(folder, 'MCXAP144M240F60.pdf')), 'pinout table is as given below', '7.2 MCX A345', 6)
    keys = ['LQFP144', 'WFBGA169', 'LQFP100-A36', 'LQFP100-A34', 'LQFP64-A36', 'LQFP64-A34']
    t = {k: pins(rows, i) for i, k in enumerate(keys)}
    want = {'LQFP144': 144, 'WFBGA169': 169, 'LQFP100-A36': 100, 'LQFP100-A34': 100, 'LQFP64-A36': 64, 'LQFP64-A34': 64}
    if any(len(t[k]) != want[k] for k in keys):
        raise SystemExit(f'MCX A3: {[len(t[k]) for k in keys]} pins, {list(want.values())} expected')
    return {'source': 'NXP MCXAP144M240F60 Rev. 6 (6 July 2026), table 49 Pinmux',
            'tables': {k: ordered(v) for k, v in t.items()}}


def mcx_n23(folder):
    """MCX N235/N236: the spreadsheet attached to the datasheet."""
    import openpyxl
    import pypdf
    pdf = find(folder, 'MCXN23x.pdf')
    files = [f for f in pypdf.PdfReader(pdf).attachment_list if str(f.name).endswith('.xlsx')]
    book = openpyxl.load_workbook(io.BytesIO(files[0].content), read_only=True)
    sheet = list(book['MCXN23x_Pinmux'].iter_rows(values_only=True))
    head = [str(h or '').replace('\n', '').strip() for h in sheet[0]]
    alt = [i for i, h in enumerate(head) if re.fullmatch(r'ALT\d+', h) and h != 'ALT0']
    analog = head.index('ANALOG')
    rows = []
    for r in sheet[1:]:
        name = str(r[1] or r[5] or '').strip()
        if not name:
            continue
        functions = [str(r[i]).strip() for i in alt if r[i] not in (None, 0, '0', '')]
        if r[analog] not in (None, 0, '0', ''):
            functions += [x for x in str(r[analog]).split('/') if x]
        cells = []
        for c, own in ((0, 1), (4, 5)):
            v = r[c] if r[own] else None
            cells.append([] if v in (None, '', '-', '--') else [x.strip() for x in str(v).split(',') if x.strip()])
        # The spreadsheet gives P4_7/ANA_7 as one name; the table rows give the names of the package one by one.
        rows.append((name.split('/')[0], cells, [x for x in name.split('/')[1:]] + functions))
    t = {'VFBGA184': pins(rows, 0), 'HLQFP100': pins(rows, 1)}
    # The ball map (sheet VFBGA184) names the balls the table leaves out: NC on the N23x.
    grid = list(book['VFBGA184'].iter_rows(values_only=True))
    for r in grid[1:18]:
        for i, v in enumerate(r[1:18], 1):
            if v in (None, 0):
                continue
            ball = f'{r[0]}{grid[0][i]}'
            if ball not in t['VFBGA184']:
                t['VFBGA184'][ball] = str(v)
            elif t['VFBGA184'][ball].split('/')[0] != str(v).split('/')[0]:
                raise SystemExit(f'MCX N23x: ball {ball} is {v} in the ball map, {t["VFBGA184"][ball]} in the table')
    if len(t['VFBGA184']) != 184:
        raise SystemExit(f'MCX N23x: {len(t["VFBGA184"])} balls, 184 expected')
    if len(t['HLQFP100']) != 101:
        raise SystemExit(f'MCX N23x: {len(t["HLQFP100"])} pins of the HLQFP100, 101 expected')
    return {'source': 'NXP MCXN23x datasheet, attached MCXN23x_pinout.xlsx (sheet MCXN23x_Pinmux)',
            'tables': {k: ordered(v) for k, v in t.items()}}


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    folder = sys.argv[1]
    out = {'MCXN': mcx_n(folder), 'MCXN23': mcx_n23(folder), 'MCXA3': mcx_a3(folder)}
    with open(OUT, 'w', encoding='utf-8') as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
        f.write('\n')
    for family, v in out.items():
        print(family, {k: len(t) for k, t in v['tables'].items()})
    return 0


if __name__ == '__main__':
    sys.exit(main())
