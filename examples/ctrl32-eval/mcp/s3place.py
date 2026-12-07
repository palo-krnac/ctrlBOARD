"""ctrl32 eval S3: every part on the top side. The big parts stand where they are told to; the rest
is set down one by one where its wires are shortest, and moved again until nothing gets better."""
import sys, json, math, collections, random
import numpy as np
import os
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from mcp import M

SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', 'ctrl32-eval-s3.ctrlboard')
OUT = sys.argv[2] if len(sys.argv) > 2 else SRC
MARGIN = float(sys.argv[3]) if len(sys.argv) > 3 else 0.075   # around the pads and the body of every part
PASSES = 8
W, H = 43.18, 22.82
Y0, Y1 = 4.75, 18.1          # between the header rows
X0, X1 = 0.4, W - 0.4
RES = 0.025
LATTICE = int(sys.argv[4]) if len(sys.argv) > 4 else 17   # parts stand on a lattice of this many cells, so that they line up in rows
POWER = {'GND', '+3V3', 'VBUS', 'VIN', 'VBAT'}
WEIGHT = collections.defaultdict(lambda: 1.0)
WEIGHT.update({'Net-(C19-1)': 4, 'Net-(C20-1)': 4, 'Net-(C23-1)': 4, 'Net-(C24-1)': 4, 'Net-(C17-1)': 6, 'Net-(C18-1)': 6,
               'Net-(C3-2)': 3, 'Net-(C3-1)': 3, 'Net-(C1-1)': 2, 'USB_DP': 2, 'USB_DM': 2})
FIXED = {'J1': (3.5, 11.41, 270), 'U1': (27.6, 11.0, 180), 'U2': (17.6, 13.0, 0), 'J5': (41.0, 7.0, 0), 'J6': (40.8, 14.6, 90)}
SEED = {'U3': (10.5, 7.0, 0), 'L1': (11.5, 12.5, 90), 'Y2': (17.0, 17.0, 0), 'Y1': (29.0, 5.9, 0), 'U4': (33.5, 16.5, 0), 'U5': (37.0, 17.0, 0),
        'U8': (14.0, 6.0, 0), 'U6': (22.5, 6.0, 0), 'U7': (23.0, 16.9, 0), 'U9': (9.0, 16.5, 0), 'D1': (37.5, 6.0, 0), 'SW1': (33.5, 13.0, 0), 'SW2': (35.5, 6.0, 0)}

raw = json.load(open(SRC))
m = M(); m.call('board_open', path=SRC)
def listed():
    return {f['reference']: f for f in m.call('footprint_list')['footprints']}
for ref, (x, y, r) in {**FIXED}.items():
    m.call('footprint_update', reference=ref, x=x, y=y, rotation=r, side='front')
P = listed()
rawf = {f['reference']: f for f in raw['footprints']}
sch = {s['reference']: (s['at'][0] / 1e6, s['at'][1] / 1e6) for s in raw['schematic']['symbols']}

# how a footprint's own coordinates turn into the board's
def turn(lx, ly, rot, conv):
    a = math.radians(rot); c, s = math.cos(a), math.sin(a)
    return [(lx * c - ly * s, lx * s + ly * c), (lx * c + ly * s, -lx * s + ly * c)][conv]
def fits(conv):
    worst = 0
    for ref in ('J1', 'U1'):
        f = P[ref]
        for p, q in zip(rawf[ref]['pads'], f['pads']):
            dx, dy = turn(p['at'][0] / 1e6, p['at'][1] / 1e6, f['rotation'], conv)
            worst = max(worst, abs(f['at'][0] + dx - q['at'][0]), abs(f['at'][1] + dy - q['at'][1]))
    return worst
CONV = min((0, 1), key=fits); assert fits(CONV) < 0.01, fits(CONV)

class Part: pass
parts = {}
for ref, f in P.items():
    p = Part(); p.ref = ref; p.name = f['footprint']; p.header = p.name.startswith('PinHeader')
    hx = hy = 0; p.pads = []
    for q, lst in zip(rawf[ref]['pads'], f['pads']):
        sx, sy = (q.get('size') or [0, 0]); lx, ly = q['at'][0] / 1e6, q['at'][1] / 1e6
        hx = max(hx, abs(lx) + sx / 2e6); hy = max(hy, abs(ly) + sy / 2e6)
        p.pads.append((lx, ly, lst.get('net') or ''))
    size = (f.get('model') or {}).get('size')
    if size:
        hx = max(hx, size[0] / 2); hy = max(hy, size[1] / 2)
    p.hx, p.hy = hx + MARGIN, hy + MARGIN
    p.x, p.y, p.rot = f['at'][0], f['at'][1], int(round(f['rotation'])) % 360
    p.on = p.header or ref in FIXED
    p.nets = {n for _, _, n in p.pads if n}
    parts[ref] = p
def pad_xy(p, x=None, y=None, rot=None):
    x = p.x if x is None else x; y = p.y if y is None else y; rot = p.rot if rot is None else rot
    out = []
    for lx, ly, n in p.pads:
        dx, dy = turn(lx, ly, rot, CONV); out.append((x + dx, y + dy, n))
    return out
def half(p, rot):
    return (p.hy, p.hx) if rot % 180 else (p.hx, p.hy)

# ---- the board as a grid of taken cells ------------------------------------------------
NX, NY = int(round((X1 - X0) / RES)), int(round((Y1 - Y0) / RES))
grid = np.zeros((NY, NX), dtype=np.int16)
def cells(x, y, hx, hy):
    return (max(0, int(math.floor((x - hx - X0) / RES + 1e-6))), min(NX, int(math.ceil((x + hx - X0) / RES - 1e-6))),
            max(0, int(math.floor((y - hy - Y0) / RES + 1e-6))), min(NY, int(math.ceil((y + hy - Y0) / RES - 1e-6))))
def mark(p, d):
    hx, hy = half(p, p.rot); a, b, c, e = cells(p.x, p.y, hx, hy); grid[c:e, a:b] += d
for p in parts.values():
    if p.on and not p.header:
        mark(p, 1)
XS = X0 + (np.arange(NX) + 0.5) * RES; YS = Y0 + (np.arange(NY) + 0.5) * RES
def free_map(hx, hy):
    """True where a part of this half size may have its middle."""
    S = np.zeros((NY + 1, NX + 1), dtype=np.int32); S[1:, 1:] = np.cumsum(np.cumsum(grid > 0, axis=0), axis=1)
    kx, ky = int(math.ceil(hx / RES - 1e-6)), int(math.ceil(hy / RES - 1e-6))
    ok = np.zeros((NY, NX), dtype=bool)
    if 2 * kx > NX or 2 * ky > NY:
        return ok
    ys = np.arange(ky, NY - ky + 1); xs = np.arange(kx, NX - kx + 1)   # middles on cell corners
    box = S[np.ix_(ys + ky, xs + kx)] - S[np.ix_(ys - ky, xs + kx)] - S[np.ix_(ys + ky, xs - kx)] + S[np.ix_(ys - ky, xs - kx)]
    ok[np.ix_(ys[:-1], xs[:-1])] = (box == 0)[:-1, :-1]
    return ok
GX = X0 + np.arange(NX) * RES; GY = Y0 + np.arange(NY) * RES            # middles sit on cell corners

# ---- which rail pin a part that only sits on supply rails belongs to -------------------
chips = [r for r, p in parts.items() if r[0] in 'UJ' and not p.header and len(p.pads) > 3]
rail_of = {}
count = collections.Counter()
for ref, p in sorted(parts.items()):
    if p.header or not p.nets or not p.nets <= POWER or ref not in sch or len(p.pads) != 2:
        continue
    rails = p.nets - {'GND'}
    if not rails:
        continue
    cands = [c for c in chips if c in sch and parts[c].nets & rails]
    if not cands:
        continue
    chip = min(cands, key=lambda c: math.hypot(sch[c][0] - sch[ref][0], sch[c][1] - sch[ref][1]))
    pins = [i for i, (_, _, n) in enumerate(parts[chip].pads) if n in rails]
    pin = min(pins, key=lambda i: count[(chip, i)]); count[(chip, pin)] += 1
    rail_of[ref] = (chip, pin)

def cost_map(p, rot):
    """What it costs to have the middle of the part at each grid point."""
    total = np.zeros((NY, NX), dtype=np.float32)
    for lx, ly, n in p.pads:
        if not n or n == 'GND':
            continue
        dx, dy = turn(lx, ly, rot, CONV)
        if n in POWER:
            if p.ref not in rail_of:
                continue
            chip, pin = rail_of[p.ref]
            if not parts[chip].on:
                continue
            tx, ty, _ = pad_xy(parts[chip])[pin]
            total += 1.5 * (np.abs(GX + dx - tx)[None, :] + np.abs(GY + dy - ty)[:, None])
            continue
        others = [o for o in parts.values() if o.on and o is not p and n in o.nets]
        if not others:
            continue
        lead = max(others, key=lambda o: len(o.pads))
        if len(lead.pads) > len(p.pads) and len(lead.pads) > 2:
            others = [lead]        # a small part goes to the pin of the chip, not just anywhere along the wire
        pts = [(x, y) for o in others for x, y, nn in pad_xy(o) if nn == n]
        ax, bx = min(q[0] for q in pts), max(q[0] for q in pts); ay, by = min(q[1] for q in pts), max(q[1] for q in pts)
        px, py = GX + dx, GY + dy
        total += WEIGHT[n] * (np.maximum(0, np.maximum(ax - px, px - bx))[None, :] + np.maximum(0, np.maximum(ay - py, py - by))[:, None])
    return total

def best_place(p, seed=None):
    rots = (0, 90, 180, 270) if len(p.pads) > 1 else (0,)
    best = None
    for rot in rots:
        hx, hy = half(p, rot); ok = free_map(hx, hy)
        if not ok.any():
            continue
        c = cost_map(p, rot)
        if seed:
            c = c + 0.4 * (np.abs(GX - seed[0])[None, :] + np.abs(GY - seed[1])[:, None])
        c = c + 0.01 * rot / 90
        c[~ok] = np.inf
        if LATTICE > 1 and len(p.pads) == 2:
            keep = np.zeros_like(ok); keep[::LATTICE, ::LATTICE] = True
            if np.isfinite(c[keep]).any():
                c[~keep] = np.inf
            else:
                c = c + 1000          # off the lattice only when nothing on it is free
        i = np.unravel_index(np.argmin(c), c.shape)
        if best is None or c[i] < best[0]:
            best = (float(c[i]), float(GX[i[1]]), float(GY[i[0]]), rot)
    return best

def set_down(p, seed=None):
    b = best_place(p, seed)
    if b is None:
        return None
    _, p.x, p.y, p.rot = b; p.on = True; mark(p, 1)
    return b[0]

def wires():
    nets = collections.defaultdict(list)
    for p in parts.values():
        if p.on:
            for x, y, n in pad_xy(p):
                if n and n not in POWER:
                    nets[n].append((x, y))
    return sum(max(q[0] for q in v) - min(q[0] for q in v) + max(q[1] for q in v) - min(q[1] for q in v) for v in nets.values())

# ---- first the seeded ones, then the rest: the most tied down first --------------------
NOROOM = []
for ref, (x, y, r) in SEED.items():
    if set_down(parts[ref], (x, y)) is None:
        NOROOM.append(ref)
todo = [r for r, p in parts.items() if not p.on and r not in NOROOM]
while todo:
    def held(r):
        p = parts[r]
        ties = sum(1 for n in p.nets - POWER for o in parts.values() if o.on and n in o.nets)
        if r in rail_of and parts[rail_of[r][0]].on:
            ties += 1
        return (max(p.hx, p.hy) > 1.0, ties > 0, max(p.hx, p.hy), ties)
    ref = max(todo, key=held); todo.remove(ref)
    if set_down(parts[ref]) is None:
        NOROOM.append(ref)
print('first round: wires %.0f mm, without room: %s' % (wires(), NOROOM))

random.seed(1)
movable = [r for r, p in parts.items() if p.on and not p.header and r not in FIXED]
for n in range(PASSES):
    random.shuffle(movable); changed = 0
    for ref in movable + NOROOM:
        p = parts[ref]
        was = (p.x, p.y, p.rot, p.on)
        if p.on:
            mark(p, -1); p.on = False
        if set_down(p) is None:
            continue
        if ref in NOROOM:
            NOROOM.remove(ref)
        if (p.x, p.y, p.rot) != was[:3]:
            changed += 1
    print('pass %d: moved %d, wires %.0f mm, without room: %s' % (n + 1, changed, wires(), NOROOM))
    if not changed:
        break

for ref, p in parts.items():
    if p.header or ref in FIXED:
        continue
    if p.on:
        m.call('footprint_update', reference=ref, x=round(p.x, 3), y=round(p.y, 3), rotation=p.rot, side='front')
m.call('board_save', path=OUT)
# The board is too dense for names beside the parts: they stay on the assembly drawing (F.Fab),
# and the two short lines of the small two-pad footprints go as well.
board = json.load(open(OUT))
for f in board['footprints']:
    small = len(f['pads']) == 2
    f['graphics'] = [g for g in f['graphics'] if not (g.get('layer') == 'F.SilkS' and ('text' in g or small))]
json.dump(board, open(OUT, 'w'))
m.call('board_open', path=OUT); m.call('board_save', path=OUT)
drc = m.call('drc_check')
kinds = collections.Counter(v['type'] for v in drc['violations'])
print(dict(kinds))
for v in drc['violations']:
    if v['type'] in ('short', 'clearance', 'outside_board', 'edge_clearance', 'hole_clearance'):
        print(' ', v['type'], v['message'])
m.call('render_3d', path=OUT.replace('.ctrlboard', '-top.png'), yaw=0, pitch=90, width=1800, height=1000)
m.call('render_3d', path=OUT.replace('.ctrlboard', '-3d.png'), yaw=-30, pitch=45, width=1400, height=900)
m.call('render_schematic_svg', path=OUT.replace('.ctrlboard', '-schema.svg'))
m.call('export_bom', path=OUT.replace('.ctrlboard', '-bom.csv'))
