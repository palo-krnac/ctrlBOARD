#!/usr/bin/env python3
"""Makes the stroke fonts of ctrlBOARD: core/src/StrokeFontData.inc.

Two fonts are written, both as strokes of a pen, in thousandths of an em, y up, the base line at 0:

* osifont  - the ISO 3098 lettering of github.com/hikikomori82/osifont (GPL 3 with font exception).
             Its letters are outlines of a pen of one width; the middle line of each is found here:
             every letter is drawn large, thinned to a line one pixel wide, and that line followed
             and made into a few straight strokes.
* newstroke - KiCad's own stroke font (Vladimir Uryvaev, CC0; common/newstroke_font.cpp of KiCad,
             GPL 2 or later), read as it is, without the CJK ideographs. Scaled so that its capitals
             are as tall as those of osifont.

    python3 tools/stroke_fonts.py --osifont osifont.ttf --newstroke newstroke_font.cpp \
        -o core/src/StrokeFontData.inc [--sheet sheet.png]

Needs numpy, Pillow and scikit-image.
"""
import argparse
import math
import re
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from skimage.morphology import skeletonize
from scipy import ndimage

EM = 1000  # the units of the data: an em is 1000


# --- osifont: the middle lines of the outlines -----------------------------------------------------

def rdp(points, tolerance):
    """Douglas-Peucker: the fewest points within `tolerance` of the line."""
    if len(points) < 3:
        return points
    a, b = np.array(points[0], float), np.array(points[-1], float)
    ab = b - a
    length = np.hypot(*ab)
    best, index = -1.0, 0
    for i in range(1, len(points) - 1):
        p = np.array(points[i], float)
        if length == 0:
            d = np.hypot(*(p - a))
        else:
            d = abs(ab[0] * (p - a)[1] - ab[1] * (p - a)[0]) / length
        if d > best:
            best, index = d, i
    if best <= tolerance:
        return [points[0], points[-1]]
    return rdp(points[: index + 1], tolerance)[:-1] + rdp(points[index:], tolerance)


NEIGHBOURS = [(-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1)]


def trace(skeleton, radius):
    """The lines of a skeleton as runs of pixels (row, column), pruned of short spurs."""
    pixels = set(zip(*np.nonzero(skeleton)))

    def around(p):
        return [(p[0] + dr, p[1] + dc) for dr, dc in NEIGHBOURS if (p[0] + dr, p[1] + dc) in pixels]

    for _ in range(4):  # spurs: short branches off a joint, left by the thinning at corners and ends
        degree = {p: len(around(p)) for p in pixels}
        removed = False
        for p in [p for p in pixels if degree[p] == 1]:
            run, current, previous = [p], p, None
            while True:
                nxt = [q for q in around(current) if q != previous and q not in run]
                if len(nxt) != 1 or degree.get(nxt[0], 0) != 2:
                    joint = len(nxt) >= 1 and degree.get(nxt[0], 0) >= 3
                    break
                previous, current = current, nxt[0]
                run.append(current)
                if len(run) > 3 * radius:
                    joint = False
                    break
            if joint and len(run) < 1.2 * radius:
                pixels.difference_update(run)
                removed = True
        if not removed:
            break

    degree = {p: len(around(p)) for p in pixels}
    nodes = {p for p in pixels if degree[p] != 2}
    # Joints of several pixels next to each other are one joint.
    clusters, cluster_of = [], {}
    for p in [p for p in nodes if degree[p] >= 3]:
        if p in cluster_of:
            continue
        group, stack = [], [p]
        while stack:
            q = stack.pop()
            if q in cluster_of:
                continue
            cluster_of[q] = len(clusters)
            group.append(q)
            stack.extend(r for r in around(q) if r in nodes and degree[r] >= 3 and r not in cluster_of)
        clusters.append(group)
    centre = [tuple(np.mean(g, axis=0)) for g in clusters]

    def where(p):
        return centre[cluster_of[p]] if p in cluster_of else p

    runs, used, traced = [], set(), set()
    for start in nodes:
        for first in around(start):
            if first in cluster_of and start in cluster_of and cluster_of[first] == cluster_of[start]:
                continue
            edge = (start, first)
            if edge in used:
                continue
            run, previous, current = [start, first], start, first
            used.add((start, first))
            while current not in nodes:
                nxt = [q for q in around(current) if q != previous]
                if not nxt:
                    break
                previous, current = current, nxt[0]
                run.append(current)
            used.add((run[-1], run[-2]))
            # The same line reached from two pixels of one joint is kept once.
            key = frozenset(run[1:-1]) or frozenset((where(run[0]), where(run[-1])))
            if key in traced:
                continue
            traced.add(key)
            runs.append([where(run[0])] + run[1:-1] + [where(run[-1])])
    # Rings without a joint or an end: O, 0, D's bowl drawn alone.
    seen = {p for run in runs for p in run if isinstance(p[0], (int, np.integer))}
    for p in pixels - seen - nodes:
        if p in seen:
            continue
        ring, previous, current = [p], None, p
        while True:
            nxt = [q for q in around(current) if q != previous and q not in ring[1:]]
            if not nxt:
                break
            if previous is not None and p in nxt:
                break
            previous, current = current, nxt[0]
            if current == p:
                break
            ring.append(current)
        seen.update(ring)
        runs.append(ring + [p])
    return runs


def osifont_glyphs(path, sheet=None):
    size = 1000  # pixels to the em: a pixel is a unit of the data
    font = ImageFont.truetype(path, size)
    from fontTools.ttLib import TTFont
    codes = sorted(TTFont(path).getBestCmap().keys())
    glyphs = {}
    widths = []
    for code in codes:
        if code < 0x20 or (0x7F <= code < 0xA0):
            continue
        character = chr(code)
        advance = font.getlength(character)
        left, top, right, bottom = font.getbbox(character, anchor="ls")
        if right <= left or bottom <= top:
            glyphs[code] = (round(advance), [])
            continue
        margin = 20
        image = Image.new("L", (right - left + 2 * margin, bottom - top + 2 * margin), 0)
        ImageDraw.Draw(image).text((margin - left, margin - top), character, font=font, fill=255, anchor="ls")
        ink = np.array(image) > 127
        distance = ndimage.distance_transform_edt(ink)
        skeleton = skeletonize(ink)
        if skeleton.any():
            widths.append(float(np.median(distance[skeleton])))
        radius = max(4, int(np.median(distance[skeleton])) if skeleton.any() else 4)
        strokes = []
        labels, count = ndimage.label(ink, structure=np.ones((3, 3)))
        for part in range(1, count + 1):
            mine = skeleton & (labels == part)
            if mine.sum() < radius:  # a dot: the point in its middle
                rows, cols = np.nonzero(labels == part)
                cx, cy = cols.mean(), rows.mean()
                strokes.append([(cx - 1, cy), (cx + 1, cy)])   # drawn with a round pen: a dot
                continue
            for run in trace(mine, radius):
                points = [(c, r) for r, c in run]
                strokes.append(rdp(points, 2.5))
        # Into the units of the data: x from the origin of the letter, y up from the base line.
        out = []
        for stroke in strokes:
            pts = [[round(x - margin + left), round(-(y - margin + top))] for x, y in stroke]
            # A line that is nearly level or upright is made exactly so: the thinning leaves it a unit off.
            for i in range(len(pts) - 1):
                (x1, y1), (x2, y2) = pts[i], pts[i + 1]
                if abs(y2 - y1) <= 4 and abs(x2 - x1) > 30:
                    pts[i + 1][1] = y1
                elif abs(x2 - x1) <= 4 and abs(y2 - y1) > 30:
                    pts[i + 1][0] = x1
            pts = [tuple(p) for p in pts]
            cleaned = [pts[0]] + [p for i, p in enumerate(pts[1:], 1) if p != pts[i - 1]]
            if len(cleaned) == 1:
                cleaned.append(cleaned[0])
            out.append(cleaned)
        glyphs[code] = (round(advance), join_strokes(out))
    pen = 2 * float(np.median(widths))
    return glyphs, pen


def join_strokes(strokes):
    """Strokes that meet end to end, as one: fewer lifts of the pen."""
    strokes = [list(s) for s in strokes]
    joined = True
    while joined:
        joined = False
        for i in range(len(strokes)):
            for j in range(len(strokes)):
                if i == j or not strokes[i] or not strokes[j]:
                    continue
                a, b = strokes[i], strokes[j]
                if len(a) < 2 or len(b) < 2 or a[0] == a[-1] or b[0] == b[-1]:
                    continue
                ends = {p for p in (a[0], a[-1])} & {p for p in (b[0], b[-1])}
                if not ends:
                    continue
                p = ends.pop()
                shared = sum(1 for s in strokes if s and p in (s[0], s[-1]))
                if shared != 2:
                    continue  # a joint of three: kept as it is
                if a[-1] != p:
                    a.reverse()
                if b[0] != p:
                    b.reverse()
                strokes[i] = a + b[1:]
                strokes[j] = []
                joined = True
    return [s for s in strokes if s]


# --- newstroke: read as it is ------------------------------------------------------------------------

def newstroke_glyphs(path, cap_height):
    text = open(path, encoding="utf-8").read()
    body = text[text.index("newstroke_font[] =") :]
    body = body[: body.index("};")]
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    entries = re.findall(r'"((?:[^"\\]|\\.)*)"', body)
    entries = [bytes(e, "utf-8").decode("unicode_escape") for e in entries]
    raw = {}
    for index, entry in enumerate(entries):
        code = 0x20 + index
        if code >= 0x2600:  # up to the arrows, the signs of mathematics and of electronics; no CJK
            break
        if len(entry) < 2:
            continue
        left, right = ord(entry[0]) - ord("R"), ord(entry[1]) - ord("R")
        strokes, stroke = [], []
        i = 2
        while i + 1 < len(entry):
            if entry[i] == " " and entry[i + 1] == "R":
                if stroke:
                    strokes.append(stroke)
                stroke = []
            else:
                stroke.append((ord(entry[i]) - ord("R") - left, -(ord(entry[i + 1]) - ord("R") - 9)))
            i += 2
        if stroke:
            strokes.append(stroke)
        raw[code] = (right - left, strokes)
    # The capital H from its base line to its top: the scale to the capitals of osifont.
    h = raw[ord("H")][1]
    ys = [y for s in h for _, y in s]
    base, top = min(ys), max(ys)
    scale = cap_height / (top - base)
    glyphs = {}
    for code, (advance, strokes) in raw.items():
        out = [[(round(x * scale), round((y - base) * scale)) for x, y in s] for s in strokes]
        out = [s if len(s) > 1 else s * 2 for s in out]
        glyphs[code] = (round(advance * scale), out)
    return glyphs


# --- output ------------------------------------------------------------------------------------------

def write(path, fonts):
    with open(path, "w", encoding="utf-8") as f:
        f.write("// Made by tools/stroke_fonts.py - do not edit by hand.\n")
        f.write("// Each font: for each letter its code, its advance, the count of strokes, and for each stroke\n")
        f.write("// the count of points and the points, x then y, in thousandths of an em, y up from the base line.\n")
        f.write("// osifont: (c) Zefram Cochrane and contributors, github.com/hikikomori82/osifont,\n")
        f.write("//          GNU GPL 3 with font exception; the middle lines of its letters.\n")
        f.write("// newstroke: (c) 2010 Vladimir Uryvaev, KiCad's stroke font (CC0 / GPL 2 or later).\n\n")
        for name, (glyphs, cap, pen) in fonts.items():
            numbers = []
            for code in sorted(glyphs):
                advance, strokes = glyphs[code]
                numbers += [code, advance, len(strokes)]
                for s in strokes:
                    numbers.append(len(s))
                    for x, y in s:
                        numbers += [x, y]
            f.write(f"static const int k{name}Data[] = {{\n")
            for i in range(0, len(numbers), 24):
                f.write("    " + ", ".join(str(n) for n in numbers[i : i + 24]) + ",\n")
            f.write("};\n")
            f.write(f"static constexpr int k{name}CapHeight = {cap};   // thousandths of an em\n")
            f.write(f"static constexpr int k{name}Pen = {pen};         // the width of the pen it was drawn with\n\n")


def draw_sheet(path, fonts, sample):
    rows = []
    for name, (glyphs, cap, pen) in fonts.items():
        scale = float(__import__("os").environ.get("SHEET_SCALE", "0.06"))
        line_h = int(1400 * scale)
        width = 1800
        image = Image.new("RGB", (width, line_h * 12), "white")
        d = ImageDraw.Draw(image)
        x, y = 10, line_h
        for ch in sample:
            g = glyphs.get(ord(ch))
            if g is None:
                d.rectangle([x, y - 40, x + 30, y], outline="red")
                x += 40
                continue
            advance, strokes = g
            w = max(1, int(pen * scale))
            for s in strokes:
                pts = [(x + px * scale, y - py * scale) for px, py in s]
                d.line(pts, fill="black", width=w, joint="curve")
                for px, py in (pts[0], pts[-1]):   # the round ends of the pen
                    d.ellipse([px - w / 2, py - w / 2, px + w / 2, py + w / 2], fill="black")
            x += advance * scale
            if x > width - 80 or ch == "\n":
                x, y = 10, y + line_h
        rows.append(image)
    sheet = Image.new("RGB", (rows[0].width, sum(r.height for r in rows)), "white")
    top = 0
    for r in rows:
        sheet.paste(r, (0, top))
        top += r.height
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--osifont", required=True)
    parser.add_argument("--newstroke", required=True)
    parser.add_argument("-o", required=True)
    parser.add_argument("--sheet")
    args = parser.parse_args()
    osi, pen = osifont_glyphs(args.osifont)
    cap = round(1515 / 2048 * EM)  # the capital height of osifont, as its outlines stand
    # newstroke is brought to the height of osifont's capitals measured on their middle lines, so that the
    # two, drawn with their pens, stand as tall.
    ys = [y for run in osi[ord("H")][1] for _, y in run]
    news = newstroke_glyphs(args.newstroke, max(ys) - min(ys))
    fonts = {"Osifont": (osi, cap, round(pen)), "Newstroke": (news, cap, round((max(ys) - min(ys)) / 8))}
    write(args.o, fonts)
    if args.sheet:
        sample = ("ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz 0123456789 "
                  "áäčďéíĺľňóôŕšťúýž ÁÄČĎÉÍĹĽŇÓÔŔŠŤÚÝŽ ěřů ĚŘŮ ąęłńśźż öüß ΩµπΔ±°×÷≤≥√∞←→ "
                  "+-*/=<>()[]{}#%&@!?.,:;'\" R1 10k 100nF ±5% +3V3 GND U10 ESP32-S3 Číslo: Pavol Krnáč")
        draw_sheet(args.sheet, fonts, sample)
    for name, (glyphs, cap, pen) in fonts.items():
        print(name, len(glyphs), "letters, pen", pen, file=sys.stderr)


if __name__ == "__main__":
    main()
