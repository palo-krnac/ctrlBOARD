#!/usr/bin/env python3
"""3D models (STEP) of the BGA, WLCSP and QFN packages that KiCad's library draws without one: the body as the
datasheet's outline gives it (moulded body on its substrate, or the bare silicon of a WLCSP) and a solder ball on
every pad of the footprint (a terminal on every pad of a QFN), placed by the footprint itself.

    python3 tools/stm32/gen_packages.py <footprint.kicad_mod>... -o <folder>

The size of the body comes from the footprint's name (14x14mm) or its fabrication outline; the heights are the
nominal ones of the package families (JEDEC MO-275 for LFBGA/TFBGA/UFBGA, ST's WLCSP 0.6 mm with its balls).
Written as planar faces (FACE_SURFACE bounded by POLY_LOOP), which every STEP reader takes.
"""
import math
import os
import re
import sys

# Family: (height of the body above the board without the balls, its moulded part, ball diameter by pitch)
HEIGHT = {'LFBGA': 1.4, 'TFBGA': 1.1, 'UFBGA': 0.55, 'VFBGA': 0.85, 'WLCSP': 0.38}
BALL = {0.8: 0.40, 0.65: 0.33, 0.5: 0.30, 0.4: 0.25, 0.35: 0.21}


def pads(text):
    out = []
    for m in re.finditer(r'\(pad\s+("[^"]*"|\S+)\s+(\w+)\s+(\w+)\s+\(at\s+(-?[\d.]+)\s+(-?[\d.]+)[^)]*\)\s+\(size\s+([\d.]+)\s+([\d.]+)', text):
        layers = re.search(r'\(layers([^)]*)\)', text[m.end():m.end() + 400])
        if layers and 'Cu' not in layers.group(1):
            continue
        out.append((m.group(1).strip('"'), float(m.group(4)), -float(m.group(5)), float(m.group(6)), float(m.group(7)), m.group(3)))
    return out


def fab(text):
    """The box of the fabrication outline, or of the courtyard shrunk by its usual 0.25 mm."""
    for layer, shrink in (('F.Fab', 0), ('F.CrtYd', 0.25)):
        xs, ys = [], []
        starts = [m.start() for m in re.finditer(r'\((?:fp_line|fp_rect|fp_poly)\b', text)]
        for i, a in enumerate(starts):
            chunk = text[a:starts[i + 1] if i + 1 < len(starts) else len(text)]
            chunk = chunk[:chunk.find('(pad ')] if '(pad ' in chunk else chunk
            if f'"{layer}"' not in chunk and f'layer {layer})' not in chunk:
                continue
            for p in re.finditer(r'\((?:start|end|xy)\s+(-?[\d.]+)\s+(-?[\d.]+)\s*\)', chunk):
                xs.append(float(p.group(1)))
                ys.append(-float(p.group(2)))
        if xs:
            return (min(xs) + shrink, max(xs) - shrink, min(ys) + shrink, max(ys) - shrink)
    return None


class Mesh:
    def __init__(self):
        self.parts = {}  # colour -> triangles

    def tri(self, colour, a, b, c):
        self.parts.setdefault(colour, []).append((a, b, c))

    def quad(self, colour, a, b, c, d):
        self.tri(colour, a, b, c)
        self.tri(colour, a, c, d)

    def box(self, colour, x0, x1, y0, y1, z0, z1, top=None):
        p = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
        self.quad(colour, p[0], p[3], p[2], p[1])
        self.quad(top or colour, p[4], p[5], p[6], p[7])
        for a, b in ((0, 1), (1, 2), (2, 3), (3, 0)):
            self.quad(colour, p[a], p[b], p[b + 4], p[a + 4])

    def sphere(self, colour, cx, cy, cz, r, around=10, up=6):
        ring = []
        for j in range(up + 1):
            t = math.pi * j / up
            ring.append([(cx + r * math.sin(t) * math.cos(2 * math.pi * i / around), cy + r * math.sin(t) * math.sin(2 * math.pi * i / around),
                          cz - r * math.cos(t)) for i in range(around)])
        for j in range(up):
            for i in range(around):
                a, b = ring[j][i], ring[j][(i + 1) % around]
                c, d = ring[j + 1][(i + 1) % around], ring[j + 1][i]
                if j == 0:
                    self.tri(colour, a, c, d)
                elif j == up - 1:
                    self.tri(colour, a, b, c)
                else:
                    self.quad(colour, a, b, c, d)


def write_step(mesh, path, name):
    ents = []

    def e(s):
        ents.append(s)
        return len(ents)

    def num(v):
        s = f'{v:.6f}'.rstrip('0')
        return '0.' if s in ('-0.', '0.') else s

    u1 = e('( LENGTH_UNIT() NAMED_UNIT(*) SI_UNIT(.MILLI.,.METRE.) )')
    u2 = e('( NAMED_UNIT(*) PLANE_ANGLE_UNIT() SI_UNIT($,.RADIAN.) )')
    u3 = e('( NAMED_UNIT(*) SI_UNIT($,.STERADIAN.) SOLID_ANGLE_UNIT() )')
    unc = e(f"UNCERTAINTY_MEASURE_WITH_UNIT(LENGTH_MEASURE(1.E-07),#{u1},'distance_accuracy_value','confusion accuracy')")
    ctx = e(f"( GEOMETRIC_REPRESENTATION_CONTEXT(3) GLOBAL_UNCERTAINTY_ASSIGNED_CONTEXT((#{unc})) GLOBAL_UNIT_ASSIGNED_CONTEXT((#{u1},#{u2},#{u3})) "
            "REPRESENTATION_CONTEXT('Context #1','3D Context with UNIT and UNCERTAINTY') )")
    o = e("CARTESIAN_POINT('',(0.,0.,0.))")
    dz = e("DIRECTION('',(0.,0.,1.))")
    dx = e("DIRECTION('',(1.,0.,0.))")
    ax0 = e(f"AXIS2_PLACEMENT_3D('',#{o},#{dz},#{dx})")
    points, models, styles = {}, [], []

    def point(p):
        key = tuple(round(v, 6) for v in p)
        if key not in points:
            points[key] = e(f"CARTESIAN_POINT('',({num(key[0])},{num(key[1])},{num(key[2])}))")
        return points[key]

    for colour, tris in mesh.parts.items():
        faces = []
        for a, b, c in tris:
            ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
            wx, wy, wz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
            nx, ny, nz = uy * wz - uz * wy, uz * wx - ux * wz, ux * wy - uy * wx
            n = math.sqrt(nx * nx + ny * ny + nz * nz)
            u = math.sqrt(ux * ux + uy * uy + uz * uz)
            if n < 1e-12 or u < 1e-9:
                continue
            pa, pb, pc = point(a), point(b), point(c)
            if len({pa, pb, pc}) < 3:
                continue
            nd = e(f"DIRECTION('',({num(nx / n)},{num(ny / n)},{num(nz / n)}))")
            rd = e(f"DIRECTION('',({num(ux / u)},{num(uy / u)},{num(uz / u)}))")
            pl = e(f"PLANE('',#{e(f'AXIS2_PLACEMENT_3D({chr(39)}{chr(39)},#{pa},#{nd},#{rd})')})")
            loop = e(f"POLY_LOOP('',(#{pa},#{pb},#{pc}))")
            bound = e(f"FACE_OUTER_BOUND('',#{loop},.T.)")
            faces.append(e(f"FACE_SURFACE('',(#{bound}),#{pl},.T.)"))
        shell = e("OPEN_SHELL('',(%s))" % ','.join(f'#{f}' for f in faces))
        model = e(f"SHELL_BASED_SURFACE_MODEL('',(#{shell}))")
        models.append(model)
        r, g, b = ((colour >> 16) & 255) / 255, ((colour >> 8) & 255) / 255, (colour & 255) / 255
        c = e(f"COLOUR_RGB('',{num(r)},{num(g)},{num(b)})")
        f1 = e(f"FILL_AREA_STYLE_COLOUR('',#{c})")
        f2 = e(f"FILL_AREA_STYLE('',(#{f1}))")
        f3 = e(f"SURFACE_STYLE_FILL_AREA(#{f2})")
        f4 = e(f"SURFACE_SIDE_STYLE('',(#{f3}))")
        f5 = e(f"SURFACE_STYLE_USAGE(.BOTH.,#{f4})")
        f6 = e(f"PRESENTATION_STYLE_ASSIGNMENT((#{f5}))")
        styles.append(e(f"STYLED_ITEM('color',(#{f6}),#{model})"))
    rep = e("SHAPE_REPRESENTATION('%s',(%s,#%d),#%d)" % (name, ','.join(f'#{m}' for m in models), ax0, ctx))
    app = e("APPLICATION_CONTEXT('core data for automotive mechanical design processes')")
    e(f"APPLICATION_PROTOCOL_DEFINITION('international standard','automotive_design',2000,#{app})")
    pc = e(f"PRODUCT_CONTEXT('',#{app},'mechanical')")
    prod = e(f"PRODUCT('{name}','{name}','',(#{pc}))")
    pdf = e(f"PRODUCT_DEFINITION_FORMATION('','',#{prod})")
    pdc = e(f"PRODUCT_DEFINITION_CONTEXT('part definition',#{app},'design')")
    pd = e(f"PRODUCT_DEFINITION('design','',#{pdf},#{pdc})")
    pds = e(f"PRODUCT_DEFINITION_SHAPE('','',#{pd})")
    e(f"SHAPE_DEFINITION_REPRESENTATION(#{pds},#{rep})")
    e("MECHANICAL_DESIGN_GEOMETRIC_PRESENTATION_REPRESENTATION('',(%s),#%d)" % (','.join(f'#{s}' for s in styles), ctx))
    with open(path, 'w') as f:
        f.write("ISO-10303-21;\nHEADER;\nFILE_DESCRIPTION(('ctrlBOARD package model'),'2;1');\n")
        f.write(f"FILE_NAME('{os.path.basename(path)}','2026-12-14T00:00:00',('ctrlBOARD'),('ctrlBOARD'),'ctrlBOARD gen_packages.py','ctrlBOARD','');\n")
        f.write("FILE_SCHEMA(('AUTOMOTIVE_DESIGN { 1 0 10303 214 1 1 1 1 }'));\nENDSEC;\nDATA;\n")
        for i, s in enumerate(ents):
            f.write(f'#{i + 1}={s};\n')
        f.write('ENDSEC;\nEND-ISO-10303-21;\n')


def model(path):
    text = open(path, encoding='utf-8').read()
    name = os.path.basename(path)[:-len('.kicad_mod')]
    ps = pads(text)
    if not ps:
        return None
    family = next((k for k in HEIGHT if k in name), None)
    size = re.search(r'_(\d+(?:\.\d+)?)x(\d+(?:\.\d+)?)mm', name)
    outline = fab(text)
    if size:
        w, h = float(size.group(1)), float(size.group(2))
        cx = (outline[0] + outline[1]) / 2 if outline else 0
        cy = (outline[2] + outline[3]) / 2 if outline else 0
        x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2
    elif outline:
        x0, x1, y0, y1 = outline
    else:
        return None
    m = Mesh()
    pitch = re.search(r'_P(\d+(?:\.\d+)?)mm', name)
    pitch = float(pitch.group(1)) if pitch else 0.5
    if family:
        ball = BALL.get(min(BALL, key=lambda p: abs(p - pitch)))
        stand = ball * 0.8  # a reflowed ball is lower than round
        if family == 'WLCSP':
            m.box(0x2b2b30, x0, x1, y0, y1, stand, stand + HEIGHT[family], top=0x3a3a42)
        else:
            m.box(0x3d5a3d, x0, x1, y0, y1, stand, stand + 0.26)  # substrate
            m.box(0x262626, x0 + 0.05, x1 - 0.05, y0 + 0.05, y1 - 0.05, stand + 0.26, stand + HEIGHT[family], top=0x2e2e2e)
        for _, x, y, *_ in ps:
            m.sphere(0xc9cdd2, x, y, stand / 2, ball / 2)
        top = stand + HEIGHT[family]
    else:
        # QFN: the moulded body on its terminals; the exposed pad and the leads at the edge.
        height = 0.9 if '_4x4mm' in name or '_5x5mm' in name or 'x' in name else 0.85
        m.box(0x262626, x0, x1, y0, y1, 0.02, height, top=0x2e2e2e)
        for _, x, y, w, h, shape in ps:
            m.box(0xc9cdd2, x - w / 2 * 0.9, x + w / 2 * 0.9, y - h / 2 * 0.9, y + h / 2 * 0.9, 0, 0.03)
        top = height
    # The mark of pad 1 (A1): a dent in the corner nearest it.
    first = next((p for p in ps if p[0] in ('1', 'A1')), ps[0])
    mx = x0 + 0.12 * (x1 - x0) if first[1] < (x0 + x1) / 2 else x1 - 0.12 * (x1 - x0)
    my = y0 + 0.12 * (y1 - y0) if first[2] < (y0 + y1) / 2 else y1 - 0.12 * (y1 - y0)
    r = min(x1 - x0, y1 - y0) * 0.05
    ring = [(mx + r * math.cos(2 * math.pi * i / 16), my + r * math.sin(2 * math.pi * i / 16), top + 0.002) for i in range(16)]
    for i in range(16):
        m.tri(0x8a8a8a, (mx, my, top + 0.002), ring[i], ring[(i + 1) % 16])
    return m


def main():
    if '-o' not in sys.argv:
        print(__doc__)
        return 2
    out = sys.argv[sys.argv.index('-o') + 1]
    os.makedirs(out, exist_ok=True)
    files = [a for a in sys.argv[1:] if a.endswith('.kicad_mod')]
    made = 0
    for path in files:
        name = os.path.basename(path)[:-len('.kicad_mod')]
        mesh = model(path)
        if mesh:
            write_step(mesh, os.path.join(out, name + '.step'), name)
            made += 1
        else:
            print('no model for', name)
    print('models:', made)
    return 0


if __name__ == '__main__':
    sys.exit(main())
