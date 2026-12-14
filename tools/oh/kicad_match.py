"""Finding a footprint of KiCad's standard library with the same pads as a footprint of a project, to give the
project's footprint the 3D model of the standard one, placed on it.

The standard footprints come from a checkout of KiCad's footprint library (kicad-footprints, the .pretty
folders); a footprint matches when it has as many pads and every pad lies, after turning the footprint by a
multiple of 90° and moving it, within a tolerance of the pad of the same number (pads without numbers: of the
nearest pad)."""

import glob
import math
import os
import re

PAD = re.compile(r'\(pad\s+("[^"]*"|[^\s()]+)\s+(\w+)\s+\w+\s+\(at\s+(-?[\d.]+)\s+(-?[\d.]+)(?:\s+-?[\d.]+)?\s*\)\s+'
                 r'\(size\s+([\d.]+)\s+([\d.]+)\s*\)')
MODEL = re.compile(r'\(model\s+"?([^"\s()]+)"?\s*(.*?)\n\s*\)\s*(?=\(|\)|$)', re.S)
XYZ = r'\(%s\s+\(xyz\s+(-?[\d.e+-]+)\s+(-?[\d.e+-]+)\s+(-?[\d.e+-]+)\s*\)'


def pads(text):
    """The pads of a footprint: (number, x, y, w, h, kind), number '' when the pad has none; kind smd,
    thru_hole or np_thru_hole."""
    out = []
    for m in PAD.finditer(text):
        # Only pads on copper: KiCad draws paste openings of big pads as pads of their own.
        layers = re.search(r'\(layers([^)]*)\)', text[m.end():m.end() + 400])
        if layers and 'Cu' not in layers.group(1):
            continue
        number = m.group(1).strip('"')
        kind = 'smd' if m.group(2) in ('smd', 'connect') else m.group(2)
        out.append((number, float(m.group(3)), float(m.group(4)), float(m.group(5)), float(m.group(6)), kind))
    return out


def model_of(text):
    """The first 3D model of a footprint: (file name without folder, offset xyz, rotate xyz)."""
    m = re.search(r'\(model\s+"?([^"\s()]+)', text)
    if not m:
        return None
    rest = text[m.end():m.end() + 400]
    off = re.search(XYZ % 'offset', rest)
    rot = re.search(XYZ % 'rotate', rest)
    return (os.path.basename(m.group(1)),
            tuple(float(v) for v in off.groups()) if off else (0.0, 0.0, 0.0),
            tuple(float(v) for v in rot.groups()) if rot else (0.0, 0.0, 0.0))


def turn(x, y, deg):
    """A point of the board (y down) turned counter-clockwise as seen from above."""
    a = math.radians(deg)
    return x * math.cos(a) + y * math.sin(a), -x * math.sin(a) + y * math.cos(a)


def centre(ps):
    xs = [p[1] for p in ps]
    ys = [p[2] for p in ps]
    return (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2


class Index:
    def __init__(self, root, models):
        """root: a checkout of kicad-footprints; models: names (lower case, no extension) of the STEP files
        there are."""
        self.by_count = {}
        for path in glob.glob(os.path.join(root, '*.pretty', '*.kicad_mod')):
            text = open(path, encoding='utf-8', errors='replace').read()
            model = model_of(text)
            if not model or os.path.splitext(model[0])[0].lower() not in models:
                continue
            ps = pads(text)
            if not ps:
                continue
            name = os.path.basename(path)[:-len('.kicad_mod')]
            self.by_count.setdefault(len(ps), []).append((name, ps, model))

    def match(self, text, hints, tolerance=0.25, loose=False, by_name=True):
        """The best standard footprint for a footprint's text among those whose names start with one of
        `hints`: (name, model file, rotation of the model about z, offset of the model xyz as KiCad writes it),
        or None. Pads must be of the same kind and of a similar size (within a factor of 1.6 each way), unless
        `loose` (a footprint already known to be that part, e.g. a surface-mount variant of a pin header)."""
        mine = pads(text)
        if len(mine) < 2 or not hints:
            return None
        mine_once = {n for n in {p[0] for p in mine} if n and sum(1 for q in mine if q[0] == n) == 1} if by_name else set()
        best = None
        for count in (len(mine), len(mine) + 1, len(mine) - 1):
            for name, theirs, model in self.by_count.get(count, []):
                if not any(name.lower().startswith(h.lower()) for h in hints):
                    continue
                theirs_once = {n for n in {p[0] for p in theirs} if n and sum(1 for q in theirs if q[0] == n) == 1} if by_name else set()
                # Pads told apart by the same name on both sides (e.g. 1..8 of a connector whose mounting pads
                # are named differently) are matched by name, the others to the nearest pad.
                common = mine_once & theirs_once
                if count > len(mine) and by_name and len(common) != len(mine):
                    continue  # one pad more on theirs: where every pad of mine has its namesake, or by position
                for deg in (0, 90, 180, 270):
                    t = [(p[0], *turn(p[1], p[2], deg), *((p[4], p[3]) if deg % 180 else (p[3], p[4])), p[5])
                         for p in theirs]
                    if len(common) >= 2:
                        ca2 = centre([p for p in mine if p[0] in common])
                        cb = centre([p for p in t if p[0] in common])
                    else:
                        ca2, cb = centre(mine), centre(t)
                    dx, dy = ca2[0] - cb[0], ca2[1] - cb[1]
                    placed = [(p[0], p[1] + dx, p[2] + dy, p[3], p[4], p[5]) for p in t]
                    used = set()
                    worst, size = 0.0, 0.0
                    ok = True
                    # One pad fewer on theirs: the largest of mine (an exposed pad they draw without) has no match.
                    largest = max(mine, key=lambda p: p[3] * p[4]) if count < len(mine) else None
                    for p in sorted((p for p in mine if p is not largest), key=lambda p: p[0] not in common):
                        if p[0] in common:
                            i = next(i for i, q in enumerate(placed) if q[0] == p[0])
                        else:
                            free = [i for i, q in enumerate(placed) if i not in used and q[0] not in common]
                            if not free:
                                ok = False
                                break
                            i = min(free, key=lambda i: (placed[i][1] - p[1]) ** 2 + (placed[i][2] - p[2]) ** 2)
                        used.add(i)
                        q = placed[i][1:]
                        d = math.hypot(q[0] - p[1], q[1] - p[2])
                        worst = max(worst, d)
                        a, b = sorted((p[3], p[4])), sorted((q[2], q[3]))
                        if worst > tolerance or (not loose and (q[4] != p[5] or not all(1 / 1.6 <= x / y <= 1.6 for x, y in zip(a, b)))):
                            ok = False
                            break
                        size += abs(math.sqrt(q[2] * q[3]) - math.sqrt(p[3] * p[4]))
                    if not ok:
                        continue
                    hint = next(i for i, h in enumerate(hints) if name.lower().startswith(h.lower()))
                    key = (hint, count != len(mine), round(worst, 2), size, len(name))
                    if best is None or key < best[0]:
                        best = (key, name, model, deg, dx, dy)
        if not best and by_name:
            # Pads numbered another way (crystals: makers number the corners differently): by position alone.
            hit = self.match(text, hints, tolerance, loose, False)
            if hit or not loose:
                return hit
            # A footprint known to be the part, drawn with another land pattern (pads further out or in):
            # turned so that every pad of the same name lies on the same side of the middle.
            return self.match_sides(mine, hints)
        if not best:
            return None
        _, name, (file, off, rot), deg, dx, dy = best
        # The model's own offset (KiCad: y up) turned with the footprint, then moved like its pads.
        ox, oy = turn(off[0], -off[1], deg)
        # KiCad turns a model clockwise for a positive angle: a turn of the pads counter-clockwise is subtracted.
        return name, file, rot[2] - deg, (round(ox + dx, 4), round(-(oy + dy), 4), off[2])


    def match_sides(self, mine, hints):
        names = {p[0]: p for p in mine if p[0] and sum(1 for q in mine if q[0] == p[0]) == 1}
        if len(names) < 3:
            return None
        ca = centre(mine)
        for count in (len(mine), len(mine) + 1):
            for name, theirs, model in self.by_count.get(count, []):
                if not any(name.lower().startswith(h.lower()) for h in hints):
                    continue
                for deg in (0, 90, 180, 270):
                    t = {p[0]: turn(p[1], p[2], deg) for p in theirs if p[0] in names}
                    if len(t) != len(names):
                        continue
                    cb = centre([(n, x, y) for n, (x, y) in t.items()])
                    side = lambda v: 0 if abs(v) < 0.2 else (1 if v > 0 else -1)
                    if all(side(names[n][1] - ca[0]) == side(x - cb[0]) and side(names[n][2] - ca[1]) == side(y - cb[1])
                           for n, (x, y) in t.items()):
                        file, off, rot = model
                        dx, dy = ca[0] - cb[0], ca[1] - cb[1]
                        ox, oy = turn(off[0], -off[1], deg)
                        return name, file, rot[2] - deg, (round(ox + dx, 4), round(-(oy + dy), 4), off[2])
        return None
