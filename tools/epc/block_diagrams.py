"""Symbols drawn as the manufacturers' block diagrams: the pins where the datasheet has them and, inside the
body, the blocks of the diagram (inputs, logic, level shifters, drivers, output transistors, regulators).

Coordinates are in steps of the schematic grid (2.54 mm) from the top left corner of the body, Y down; the
pins end on the grid, what is drawn inside may lie between."""

G = 2540000
TEXT = 1000000           # the letters of a block's name, 1 mm


class Diagram:
    def __init__(self, width, height):
        self.w, self.h = width, height
        self.graphics = []

    def p(self, x, y):
        return [round((x - self.w / 2) * G), round((self.h / 2 - y) * G)]

    def line(self, *points):
        for a, b in zip(points, points[1:]):
            self.graphics.append({'line': self.p(*a) + self.p(*b)})

    def box(self, x1, y1, x2, y2, *label):
        a, b = self.p(x1, y1), self.p(x2, y2)
        self.graphics.append({'rect': [a[0], a[1], b[0], b[1]], 'filled': False})
        if label:
            middle = (y1 + y2) / 2
            for i, words in enumerate(label):
                self.text((x1 + x2) / 2, middle + (i - (len(label) - 1) / 2) * 0.5, words)

    def text(self, x, y, words, size=TEXT):
        self.graphics.append({'text': words, 'at': self.p(x, y), 'size': size})

    def dot(self, x, y):
        self.graphics.append({'circle': self.p(x, y) + [380000], 'filled': True})

    def polygon(self, points, filled=False):
        flat = [v for pt in points for v in self.p(*pt)]
        self.graphics.append({'polygon': flat, 'filled': filled})

    def buffer(self, x, y, w=1.2, h=1.0, schmitt=False, invert=False):
        """A triangle pointing right from x; gives the end of its output."""
        tip = x + w - (0.2 if invert else 0)
        self.polygon([(x, y - h / 2), (tip, y), (x, y + h / 2)])
        if invert:
            self.graphics.append({'circle': self.p(tip + 0.1, y) + [round(0.1 * G)], 'filled': False})
        if schmitt:
            a, s = x + 0.15 * w, 0.12
            self.line((a, y + s), (a + 0.25 * w, y + s), (a + 0.25 * w, y - s), (a + 0.4 * w, y - s))
            self.line((a + 0.12 * w, y + s), (a + 0.12 * w, y - s), (a + 0.3 * w, y - s))
        return (x + w, y)

    def and_gate(self, x, y, w=1.2, h=1.0):
        """Inputs at y - h/4 and y + h/4 on x; gives the output."""
        half = w / 2
        self.line((x + half, y - h / 2), (x, y - h / 2), (x, y + h / 2), (x + half, y + h / 2))
        self.graphics.append({'arc': self.p(x + half, y - h / 2) + self.p(x + half, y + h / 2) + [round(h / 2 * G)]})
        return (x + half + h / 2, y)

    def fet(self, gx, gy, h, mirror=False):
        """An N-channel transistor, its gate lead from (gx, gy); drain h above the gate, source h below, both
        on the line 0.8 to the right (to the left when mirrored). Gives (drain, source)."""
        m = (lambda x: 2 * gx - x) if mirror else (lambda x: x)
        plate, channel, leg = gx + 0.25, gx + 0.45, gx + 0.8
        self.line((m(gx), gy), (m(plate), gy))
        self.line((m(plate), gy - 0.35), (m(plate), gy + 0.35))
        self.line((m(channel), gy - 0.45), (m(channel), gy + 0.45))
        self.line((m(channel), gy - 0.3), (m(leg), gy - 0.3), (m(leg), gy - h))
        self.line((m(channel), gy + 0.3), (m(leg), gy + 0.3), (m(leg), gy + h))
        self.polygon([(m(channel), gy + 0.3), (m(channel + 0.2), gy + 0.2), (m(channel + 0.2), gy + 0.4)], filled=True)
        return (m(leg), gy - h), (m(leg), gy + h)

    def diode(self, x1, y, x2):
        """Anode at x1, cathode at x2, on one line."""
        mid = (x1 + x2) / 2
        self.line((x1, y), (mid - 0.3, y))
        self.polygon([(mid - 0.3, y - 0.3), (mid + 0.3, y), (mid - 0.3, y + 0.3)])
        self.line((mid + 0.3, y - 0.3), (mid + 0.3, y + 0.3))
        self.line((mid + 0.3, y), (x2, y))

    def resistor(self, x, y1, y2):
        """Upright, from y1 to y2."""
        a, b = y1 + (y2 - y1) * 0.2, y2 - (y2 - y1) * 0.2
        self.line((x, y1), (x, a))
        points, n = [(x, a)], 6
        for i in range(1, n):
            points.append((x + (0.2 if i % 2 else -0.2), a + (b - a) * i / n))
        points.append((x, b))
        self.line(*points)
        self.line((x, b), (x, y2))

    def ground(self, x, y):
        self.line((x - 0.4, y), (x + 0.4, y))
        self.line((x - 0.25, y + 0.15), (x + 0.25, y + 0.15))
        self.line((x - 0.1, y + 0.3), (x + 0.1, y + 0.3))


def lmg1210(d):
    """SNOSD12D, 7.2 Functional Block Diagram."""
    d.line((0, 2), (6, 2))
    d.box(6, 1.25, 9.25, 2.75, 'LDO')
    d.line((9.25, 2), (11.75, 2))
    d.dot(10.25, 2)
    d.line((10.25, 2), (10.25, 6), (24, 6))                       # VDD
    # The bootstrap switch with its 1 kOhm across, from VDD to BST.
    d.line((11.75, 2), (11.75, 0.75))
    d.line((11.75, 0.75), (12.0, 0.75))
    d.line((12.0, 0.75), (12.15, 0.6), (12.35, 0.9), (12.55, 0.6), (12.75, 0.9), (12.95, 0.6), (13.1, 0.75), (13.5, 0.75))
    d.text(12.55, 0.25, '1k', 800000)
    d.line((11.75, 2), (11.75, 2.5), (12.1, 2.5))
    d.line((12.1, 2.5), (12.95, 2.1))
    d.line((12.95, 2.5), (13.5, 2.5), (13.5, 0.75))
    d.dot(13.5, 1.5)
    d.line((13.5, 1.5), (14, 1.5), (14, 0))                        # BST
    # Inputs.
    d.line((0, 6), (2.5, 6))
    out = d.buffer(2.5, 6, schmitt=True)
    d.line(out, (5.75, 6), (5.75, 7.75), (9.25, 7.75))
    d.line((0, 8), (2.5, 8))
    out = d.buffer(2.5, 8, schmitt=True)
    d.line(out, (5, 8), (5, 8.5), (9.25, 8.5))
    d.box(9.25, 7.25, 12.75, 9.25, 'Dead time')
    d.line((10, 15), (10, 9.25))                                   # DHL
    d.line((12, 15), (12, 9.25))                                   # DLH
    d.text(16.5, 12.5, 'DHL, DLH: R to VSS sets the dead time', 800000)
    # High side: level shift over the isolation, the driver between HB and HS.
    d.line((11, 7.25), (11, 3), (15.5, 3))
    out = d.buffer(15.5, 3, w=1.0, h=0.8)
    d.line(out, (16.9, 3))
    d.line((16.9, 2.6), (16.9, 3.4))
    d.line((17.1, 2.6), (17.1, 3.4))
    d.line((17.1, 3), (17.3, 3))
    out = d.buffer(17.3, 3, w=1.0, h=0.8)
    d.line(out, (19, 3))
    d.dot(19, 3)
    d.line((19, 2.5), (19, 3.5))
    d.line((19, 2.5), (19.6, 2.5))
    d.line((19, 3.5), (19.6, 3.5))
    (top, ho) = d.fet(19.6, 2.5, 0.5)
    (_, hs) = d.fet(19.6, 3.5, 0.5)
    d.line(top, (top[0], 1), (24, 1))                               # HB
    d.line(ho, (24, 3))
    d.dot(*ho)
    d.line(hs, (24, 4))
    # Low side: delay matching, the driver between VDD and VSS.
    d.line((12.75, 8.25), (15.75, 8.25))
    d.box(15.75, 7.5, 18.25, 9.0, 'Delay', 'match')
    d.line((18.25, 8.25), (19, 8.25))
    d.dot(19, 8.25)
    d.line((19, 7.25), (19, 8.75))
    d.line((19, 7.25), (19.6, 7.25))
    d.line((19, 8.75), (19.6, 8.75))
    (top, lo) = d.fet(19.6, 7.25, 0.75)
    (_, vss) = d.fet(19.6, 8.75, 0.75)
    d.line(top, (top[0], 6))
    d.dot(top[0], 6)
    d.line(lo, (24, 8))
    d.dot(*lo)
    d.line(vss, (vss[0], 10), (24, 10))
    d.box(3, 12, 6.25, 13.75, 'UVLO', 'OTP')


def ncp51810(d):
    """NCP51810 datasheet, Figure 2 Internal Block Diagram."""
    d.line((0, 2), (16, 2))                                        # VBST
    d.box(16, 1.25, 19, 2.75, 'VDDH', 'regulator')
    d.line((19, 2), (24, 2))
    d.box(16.25, 3.25, 18.75, 4.5, 'VDDH UVLO')
    d.box(3.25, 4.25, 6.75, 5.75, 'VDD UVLO', '8.5/8 V')
    d.line((0, 5), (3.25, 5))
    d.dot(2.25, 5)
    d.line((2.25, 5), (2.25, 3.25), (13, 3.25), (13, 8), (13.5, 8))   # VDD to the low-side regulator
    d.box(3.25, 6.5, 6.75, 13, 'Schmitt input', 'shoot-through', 'prevention', 'cycle-by-cycle', 'shutdown', 'dead time')
    for y in (7, 8, 9, 10):                                        # EN HIN LIN DT
        d.line((0, y), (3.25, y))
    d.line((0, 13), (5, 13))                                       # SGND
    d.line((5, 13), (5, 13.75))
    d.ground(5, 13.75)
    d.line((6.75, 7.25), (8.5, 7.25), (8.5, 5.875), (9.5, 5.875))
    d.box(9.5, 5.25, 12.5, 6.5, 'HO level', 'shifter')
    d.line((12.5, 5.875), (13.75, 5.875))
    d.box(13.75, 5.25, 15.5, 6.75, 'S  R', 'Q')
    d.line((15.5, 6.25), (16.5, 6.25))
    out = d.and_gate(16.5, 6)
    d.line((17.5, 4.5), (17.5, 5.25), (16.25, 5.25), (16.25, 5.75), (16.5, 5.75))
    d.line(out, (19.5, 6))
    d.box(19.5, 2.25, 20.75, 6.75, 'DRV')
    d.line((20.75, 2.5), (21.3, 2.5))
    d.line((20.75, 5.5), (21.3, 5.5))
    (top, src) = d.fet(21.3, 2.5, 0.5)
    (snk, sw) = d.fet(21.3, 5.5, 0.5)
    d.dot(*top)
    d.line(src, (24, 3))
    d.line(snk, (24, 5))
    d.line(sw, (24, 6))
    # Low side.
    d.box(13.5, 7.5, 16.5, 8.75, 'VDDL reg.')
    d.line((16.5, 8), (24, 8))
    d.box(13.5, 9.75, 16.5, 11, 'VDDL UVLO')
    d.line((6.75, 12.5), (9.5, 12.5))
    d.box(9.5, 11.875, 12.5, 13.125, 'LO level', 'shifter')
    d.line((12.5, 12.5), (13.5, 12.5))
    d.box(13.5, 12, 16.25, 13, 'Delay')
    d.line((16.25, 12.75), (16.5, 12.75))
    out = d.and_gate(16.5, 12.5)
    d.line((16.5, 10.375), (17.0, 10.375), (17.0, 11.75), (16.25, 11.75), (16.25, 12.25), (16.5, 12.25))
    d.line(out, (19.5, 12.5))
    d.box(19.5, 8.75, 20.75, 13.25, 'DRV')
    d.line((20.75, 9), (21.3, 9))
    d.line((20.75, 12), (21.3, 12))
    (top, src) = d.fet(21.3, 9, 1)
    (snk, gnd) = d.fet(21.3, 12, 1)
    d.dot(*top)
    d.line(src, (24, 10))
    d.line(snk, (24, 11))
    d.line(gnd, (24, 13))


def stdriveg600(d):
    """DS13548, Figure 1 STDRIVEG600 block diagram."""
    d.line((0, 1), (12, 1))
    d.diode(12, 1, 14.5)                                           # the bootstrap diode, VCC to BOOT
    d.line((14.5, 1), (19.5, 1), (19.5, 2), (24, 2))
    d.dot(8.5, 1)
    d.line((8.5, 1), (8.5, 2.5))
    d.dot(1, 1)
    d.line((1, 1), (1, 3.25), (1.5, 3.25))
    d.box(1.5, 2.75, 4.75, 3.75, 'VCC UVLO')
    d.line((4.75, 3.25), (6.25, 3.25))
    d.box(6.25, 2.5, 10.75, 19, 'Logic,', 'interlocking,', 'overtemp')
    for y in (7, 10):                                              # LIN HIN
        d.line((0, y), (2.5, y))
        out = d.buffer(2.5, y, schmitt=True)
        d.line(out, (6.25, y))
    d.line((0, 16), (3.2, 16))                                     # SD/OD
    d.dot(1.5, 16)
    d.line((1.5, 16), (1.5, 13), (2.5, 13))
    out = d.buffer(2.5, 13, schmitt=True)
    d.line(out, (6.25, 13))
    (drain, source) = d.fet(4.0, 17.5, 0.75, mirror=True)
    d.line(drain, (3.2, 16))
    d.line((6.25, 17.5), (4.0, 17.5))
    d.line(source, (3.2, 20))
    d.line((0, 20), (8.5, 20), (8.5, 19))                          # SGND
    d.dot(3.2, 20)
    # High side.
    d.line((10.75, 7.375), (11.25, 7.375))
    d.box(11.25, 6.75, 15, 8, 'Level shifter')
    d.line((15, 7.375), (18.75, 7.375))
    d.box(15.5, 3.75, 17.75, 5.5, 'Vbo', 'UVLO')
    d.line((17.75, 4.625), (18.75, 4.625))
    d.box(18.75, 3.25, 20.5, 9.25, 'Driver')
    d.line((20.5, 4), (21, 4))
    d.line((20.5, 8.5), (21, 8.5))
    (boot, hon) = d.fet(21, 4, 2)
    (hoff, out) = d.fet(21, 8.5, 1.5)
    d.dot(*boot)
    d.line(hon, (24, 6))
    d.line(hoff, (24, 7))
    d.line(out, (24, 10))
    # Low side.
    d.line((10.75, 15.625), (11.25, 15.625))
    d.box(11.25, 15, 15, 16.25, 'Level shifter')
    d.line((15, 15.625), (18.75, 15.625))
    d.box(18.75, 13.5, 20.5, 19, 'Driver')
    d.line((19.6, 13), (24, 13))                                   # PVCC
    d.line((19.6, 13), (19.6, 13.5))
    d.line((20.5, 14.5), (21, 14.5))
    d.line((20.5, 18.5), (21, 18.5))
    (pvcc, lon) = d.fet(21, 14.5, 1.5)
    (loff, pgnd) = d.fet(21, 18.5, 1.5)
    d.dot(*pvcc)
    d.line(lon, (24, 16))
    d.line(loff, (24, 17))
    d.line(pgnd, (24, 20))
    d.dot(22.75, 17)
    d.dot(22.75, 20)
    d.resistor(22.75, 17, 20)


def up1966e(d):
    """uP1966E datasheet, Functional Block Diagram."""
    d.line((0, 4), (2, 4))
    out = d.buffer(2, 4, schmitt=True)
    d.line(out, (6.2, 4))
    hi = d.and_gate(6.2, 4.25)
    d.line((0, 13), (2, 13))
    out = d.buffer(2, 13, schmitt=True)
    d.line(out, (4.5, 13), (4.5, 12.75), (6.2, 12.75))
    lo = d.and_gate(6.2, 13)
    d.box(7.0, 8.5, 9.25, 10, 'VCC', 'POR')
    d.line((7.0, 9.25), (5.5, 9.25), (5.5, 4.5), (6.2, 4.5))
    d.dot(5.5, 9.25)
    d.line((5.5, 9.25), (5.5, 13.25), (6.2, 13.25))
    d.line(hi, (8.5, 4.25))
    d.box(8.5, 3.75, 10.5, 5.0, 'Level', 'shift')
    d.box(8.5, 2.25, 10.5, 3.5, 'BOOT', 'POR')
    d.box(8.5, 0.25, 10.5, 2.0, 'Voltage', 'clamp')
    d.line((10.5, 1), (10.75, 1))
    d.diode(10.75, 1, 12.0)
    d.line((12.0, 1), (16, 1))                                     # BOOT
    d.line((10.5, 4.375), (11.25, 4.375))
    d.dot(11.25, 4.375)
    d.line((11.25, 2.5), (11.25, 6.5))
    d.line((11.25, 2.5), (11.75, 2.5))
    d.line((11.25, 6.5), (11.75, 6.5))
    (boot, ugh) = d.fet(11.75, 2.5, 1.5)
    (ugl, phase) = d.fet(11.75, 6.5, 1.5)
    d.dot(*boot)
    d.line(ugh, (16, 4))
    d.line(ugl, (16, 5))
    d.line(phase, (16, 8))
    d.line((16, 9), (9.25, 9))                                     # VCC
    d.line(lo, (9.0, 13))
    out = d.buffer(9.0, 13, w=1.2, invert=True)
    d.line(out, (11.25, 13))
    d.dot(11.25, 13)
    d.line((11.25, 10.5), (11.25, 15))
    d.line((11.25, 10.5), (11.75, 10.5))
    d.line((11.25, 15), (11.75, 15))
    (vcc, lgh) = d.fet(11.75, 10.5, 1.5)
    (lgl, gnd) = d.fet(11.75, 15, 2)
    d.dot(*vcc)
    d.line(lgh, (16, 12))
    d.line(lgl, (16, 13))
    d.line(gnd, (16, 17))


def epc33110(d):
    """EPC33110 datasheet, Figure 6 (one phase), drawn for each of the three."""
    d.line((0, 1), (3, 1))
    d.box(3, 0.5, 8, 1.5, 'Standby')
    d.line((0, 3), (3, 3))
    d.box(3, 2.25, 8, 17.25, 'Logic', 'POR', 'cross-over', 'LDO')
    d.line((26, 1), (24.5, 1), (24.5, 13.5))                        # VIN
    d.line((22, 6.5), (22, 18))                                    # GND
    for k in range(3):
        o = 5 * k
        d.line((0, 5 + o), (3, 5 + o))
        d.line((0, 6 + o), (3, 6 + o))
        d.line((8, 4.25 + o), (10.5, 4.25 + o))
        d.box(10.5, 3.75 + o, 14.25, 4.75 + o, 'Level shift')
        d.line((14.25, 4.25 + o), (16.5, 4.25 + o))
        out = d.buffer(16.5, 4.25 + o, w=1.5, h=1.0)
        d.line(out, (20, 4.25 + o))
        d.line((26, 3 + o), (17.25, 3 + o), (17.25, 3.875 + o))      # VBOOTx to the high-side driver
        d.line((8, 5.75 + o), (10.5, 5.75 + o))
        d.box(10.5, 5.25 + o, 14.25, 6.25 + o, 'Delay match')
        d.line((14.25, 5.75 + o), (16.5, 5.75 + o))
        out = d.buffer(16.5, 5.75 + o, w=1.5, h=1.0)
        d.line(out, (20, 5.75 + o))
        (vin, sw) = d.fet(20, 4.25 + o, 0.75)
        (_, gnd) = d.fet(20, 5.75 + o, 0.75)
        d.line(vin, (24.5, vin[1]))
        if k < 2:
            d.dot(24.5, vin[1])
        d.line(sw, (26, sw[1]))
        d.dot(*sw)
        d.line(gnd, (22, gnd[1]))
        if k > 0:
            d.dot(22, gnd[1])
        d.text(12.4, 7.0 + o, f'phase {k + 1}', 800000)


# name: (width, height, pins (name, side, place), drawing)
DIAGRAMS = {
    'LMG1210': (24, 15, [('VIN', 'L', 2), ('EN/HI', 'L', 6), ('PWM/LI', 'L', 8), ('BST', 'T', 14),
                         ('HB', 'R', 1), ('HO', 'R', 3), ('HS', 'R', 4), ('VDD', 'R', 6), ('LO', 'R', 8), ('VSS', 'R', 10),
                         ('DHL', 'B', 10), ('DLH', 'B', 12), ('NC', 'X', 4), ('NC1', 'X', 4)], lmg1210),
    'NCP51810': (24, 15, [('VBST', 'L', 2), ('VDD', 'L', 5), ('EN', 'L', 7), ('HIN', 'L', 8), ('LIN', 'L', 9), ('DT', 'L', 10),
                          ('SGND', 'L', 13), ('VDDH', 'R', 2), ('HOSRC', 'R', 3), ('HOSNK', 'R', 5), ('SW', 'R', 6),
                          ('VDDL', 'R', 8), ('LOSRC', 'R', 10), ('LOSNK', 'R', 11), ('PGND', 'R', 13)], ncp51810),
    'STDRIVEG600': (24, 21, [('VCC', 'L', 1), ('LIN', 'L', 7), ('HIN', 'L', 10), ('SD/OD', 'L', 16), ('SGND', 'L', 20),
                             ('BOOT', 'R', 2), ('HON', 'R', 6), ('HOFF', 'R', 7), ('OUT', 'R', 10), ('PVCC', 'R', 13),
                             ('LON', 'R', 16), ('LOFF', 'R', 17), ('PGND', 'R', 20), ('NC', 'X', 4)], stdriveg600),
    'uP1966E': (16, 18, [('HI', 'L', 4), ('LI', 'L', 13), ('BOOT', 'R', 1), ('UGH', 'R', 4), ('UGL', 'R', 5), ('PHASE', 'R', 8),
                         ('VCC', 'R', 9), ('LGH', 'R', 12), ('LGL', 'R', 13), ('GND', 'R', 17), ('NC', 'X', 4)], up1966e),
    'EPC33110': (26, 18, [('VDRV', 'L', 1), ('SD/STB', 'L', 3), ('HSIN1', 'L', 5), ('LSIN1', 'L', 6), ('HSIN2', 'L', 10),
                          ('LSIN2', 'L', 11), ('HSIN3', 'L', 15), ('LSIN3', 'L', 16), ('VDD1', 'T', 16), ('VDD2', 'T', 18),
                          ('VDD3', 'T', 20), ('VIN', 'R', 1), ('VBOOT1', 'R', 3), ('SW1', 'R', 5), ('VBOOT2', 'R', 8),
                          ('SW2', 'R', 10), ('VBOOT3', 'R', 13), ('SW3', 'R', 15), ('GND', 'B', 22)], epc33110),
}


def drawn_symbol(name, footprint, pins, kind):
    """The symbol of `name`: pins by number {number: pin name}, kind(pin name) its electrical type."""
    from epc_library import placed_symbol
    width, height, layout, draw = DIAGRAMS[name]
    numbers = lambda n: sorted((str(k) for k, v in pins.items() if v == n), key=lambda s: (len(s), s))
    placed = [(n, numbers(n), side, place, kind(n)) for n, side, place in layout]
    given = sorted(k for _, ks, _, _, _ in placed for k in ks)
    assert given == sorted(str(k) for k in pins), (name, given)
    sym = placed_symbol(name, footprint, width, height, placed)
    d = Diagram(width, height)
    draw(d)
    sym['graphics'] += d.graphics
    # The names stand over the pin lines, outside the body, which holds the drawing.
    sym['pin_name_offset'] = 0
    return sym
