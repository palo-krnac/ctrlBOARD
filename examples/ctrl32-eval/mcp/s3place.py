"""Places the small parts of the S3 board: buttons, LEDs and the antenna matching on top,
everything else on the bottom, each as near as it gets to what it is connected to."""
import os, sys, json, math, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mcp import M

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', 'ctrl32-eval-s3.ctrlboard')
OUT = sys.argv[2] if len(sys.argv) > 2 else SRC
W, H = 43.18, 22.82
BAND = {'back': (5.65, 17.15), 'front': (4.75, 18.1)}   # between the header rows; on the bottom their plastic takes more
GAP = 0.02                    # between the rooms of two parts
POWER = {'GND', '+3V3', 'VBUS', 'VIN', 'VBAT'}

raw = json.load(open(SRC))
local = {}                    # reference -> half extents of the courtyard, unturned
for f in raw['footprints']:
    xs, ys = [], []
    for g in f.get('graphics', []):
        if 'CrtYd' in g.get('layer', ''):
            if 'line' in g:
                xs += [g['line'][0], g['line'][2]]; ys += [g['line'][1], g['line'][3]]
            for p in g.get('polygon', []):
                xs.append(p[0]); ys.append(p[1])
    if not xs:
        raise SystemExit(f['reference'] + ' has no courtyard')
    local[f['reference']] = (max(abs(min(xs)), abs(max(xs))) / 1e6, max(abs(min(ys)), abs(max(ys))) / 1e6)
sch = {s['reference']: (s['at'][0] / 1e6, s['at'][1] / 1e6) for s in raw['schematic']['symbols']}

m = M()
m.call('board_open', path=SRC)
# The chips that talk over two wires go to the bottom, to leave the top to what must be reached and seen;
# the crystal of the processor moves up to keep out of its room.
BELOW = ['U8', 'U5', 'U7', 'U6']
m.call('footprint_update', reference='Y1', x=25.75, y=16.45)
for i, ref in enumerate(BELOW):
    m.call('footprint_update', reference=ref, x=5 + 8 * i, y=-60, side='front')
def parts():
    fl = m.call('footprint_list')
    return {f['reference']: f for f in (fl if isinstance(fl, list) else fl['footprints'])}
P = parts()

def room(ref, x, y, rot):
    hx, hy = local[ref]
    if int(rot) % 180:
        hx, hy = hy, hx
    return (x - hx, y - hy, x + hx, y + hy)

placed = {ref for ref, f in P.items() if 0 <= f['at'][0] <= W and 0 <= f['at'][1] <= H}
taken = {'front': [], 'back': []}
for ref in placed:
    f = P[ref]
    if f['footprint'].startswith('PinHeader'):
        continue              # in the header rows, outside the band parts go into
    taken[f['side']].append((ref, room(ref, f['at'][0], f['at'][1], f['rotation'])))
# The legs of the USB socket go through the board.
for f in raw['footprints']:
    if f['reference'] == 'J1':
        for p, q in zip(f['pads'], P['J1']['pads']):
            if p.get('drill'):
                r = max(p['size']) / 2e6 + 0.25
                taken['back'].append(('J1', (q['at'][0] - r, q['at'][1] - r, q['at'][0] + r, q['at'][1] + r)))

def free(box, side):
    if box[0] < 0.4 or box[2] > W - 0.4 or box[1] < BAND[side][0] or box[3] > BAND[side][1]:
        return False
    for _, other in taken[side]:
        if box[0] < other[2] + GAP and other[0] < box[2] + GAP and box[1] < other[3] + GAP and other[1] < box[3] + GAP:
            return False
    return True

OFFSETS = sorted(((dx * 0.1, dy * 0.1) for dx in range(-220, 221) for dy in range(-125, 126)), key=lambda o: o[0] ** 2 + o[1] ** 2)

def put(ref, side, tx, ty, rotations=(0, 90)):
    ty = min(max(ty, BAND[side][0]), BAND[side][1]); tx = min(max(tx, 0.5), W - 0.5)
    for dx, dy in OFFSETS:
        for rot in rotations:
            box = room(ref, tx + dx, ty + dy, rot)
            if free(box, side):
                x, y = round(tx + dx, 2), round(ty + dy, 2)
                m.call('footprint_update', reference=ref, x=x, y=y, rotation=rot, side=side)
                taken[side].append((ref, box)); placed.add(ref)
                return math.hypot(dx, dy)
    raise SystemExit('no room for ' + ref)

def pads_of(net, among):
    return [p['at'] for r in among for p in P[r]['pads'] if p.get('net') == net]

def target(ref, among):
    """Where the part wants to be: at the pads it shares a signal with; a part that only sits on
    supply rails goes to the chip it is drawn beside in the schematic."""
    f = P[ref]
    nets = [p.get('net') for p in f['pads'] if p.get('net')]
    points = [at for n in nets if n not in POWER for at in pads_of(n, among - {ref})]
    if points:
        return sum(p[0] for p in points) / len(points), sum(p[1] for p in points) / len(points)
    if ref not in sch:
        return None
    chips = [r for r in among if r in sch and r[0] in 'UJYL' and not P[r]['footprint'].startswith(('PinHeader', 'L_0402'))]
    if not chips:
        return None
    chip = min(chips, key=lambda r: math.hypot(sch[r][0] - sch[ref][0], sch[r][1] - sch[ref][1]))
    rails = [at for n in nets if n != 'GND' for p in P[chip]['pads'] if p.get('net') == n for at in [p['at']]]
    if rails:
        # the pin of that rail which has the fewest parts near it yet
        return min(rails, key=lambda at: sum(1 for _, b in taken['back'] if abs((b[0] + b[2]) / 2 - at[0]) < 1.2 and abs((b[1] + b[3]) / 2 - at[1]) < 1.2))
    return tuple(P[chip]['at'])

# ---- on top: what a hand or an eye must reach, and the antenna path --------------------
TOP = [('SW1', 30.4, 16.4, (0, 90)), ('SW2', 35.0, 6.9, (0, 90))]
for ref, x, y, rots in TOP:
    put(ref, 'front', x, y, rots)
u1 = pads_of('Net-(C17-1)', {'U1'})[0]; j5 = pads_of('Net-(C18-1)', {'J5'})[0]
put('C17', 'front', u1[0] + 1.6, u1[1] + 0.3)
put('L3', 'front', (u1[0] + j5[0]) / 2, 9.5)
put('C18', 'front', j5[0] - 1.6, j5[1] + 1.5)
put('LED1', 'front', 14.6, 16.9); put('R5', 'front', 14.6, 15.0)
put('LED2', 'front', 33.0, 10.4); put('R10', 'front', 35.0, 10.4)
P = parts()

# ---- the rest on the bottom, the ones tied to placed parts first -----------------------
todo = [r for r in P if r not in placed]
moved = []
while todo:
    best = None
    for ref in todo:
        t = target(ref, placed)
        if t is None:
            continue
        nets = {p.get('net') for p in P[ref]['pads']}
        rank = (0 if ref in BELOW else 1 if nets <= POWER else 2, -max(local[ref]))   # chips, then supply capacitors, the larger first
        if best is None or rank < best[0]:
            best = (rank, ref, t)
    if best is None:
        raise SystemExit('nothing to hold on to: ' + ' '.join(todo))
    _, ref, (tx, ty) = best
    moved.append((ref, round(put(ref, 'back', tx, ty), 1)))
    todo.remove(ref)
    P = parts()

m.call('board_save', path=OUT)
print('placed', len(moved), 'on the bottom; farthest from where they wanted to be:', sorted(moved, key=lambda t: -t[1])[:12])
drc = m.call('drc_check')
kinds = collections.Counter(v['type'] for v in drc['violations'])
print(kinds)
for v in drc['violations']:
    if v['type'] in ('short', 'clearance', 'courtyard_overlap', 'outside_board', 'edge_clearance', 'hole_clearance'):
        print(' ', v['type'], v['message'])
m.call('render_3d', path=os.path.join(HERE, '..', 'ctrl32-eval-s3-top.png'), yaw=0, pitch=90, width=1800, height=1000)
m.call('render_3d', path=os.path.join(HERE, '..', 'ctrl32-eval-s3-3d.png'), yaw=-30, pitch=45, width=1800, height=1100)
