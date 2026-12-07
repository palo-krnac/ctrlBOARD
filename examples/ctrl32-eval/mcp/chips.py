# Symbols of the processors and their companions, and helpers that draw the circuit around a processor.
# Pin numbers: ESP32-PICO-V3-02, ESP32-S31, ESP32-P4 and ESP32-C6-MINI-1U from the Espressif KiCad library
# and datasheets; RP2350B, CH343P, W25Q128JV and TLV62569 from the KiCad symbol library.
def SS(name, fp, left, right, top, bottom, prefix='U'):
    S(name, fp, [(n, nm, 'left') for n, nm in left] + [(n, nm, 'right') for n, nm in right]
      + [(n, nm, 'top') for n, nm in top] + [(n, nm, 'bottom') for n, nm in bottom], prefix)

SS('ESP32-PICO-V3-02', 'QFN-48-1EP_7x7mm_ESP32_PICO',
   [(9, 'EN'), (5, 'SENSOR_VP/I36'), (6, 'SENSOR_CAPP/I37'), (7, 'SENSOR_CAPN/I38'), (8, 'SENSOR_VN/I39'), (10, 'I34'), (11, 'I35'),
    (12, 'IO32'), (13, 'IO33'), (14, 'IO25'), (15, 'IO26'), (16, 'IO27'), (17, 'MTMS/IO14'), (18, 'MTDI/IO12'), (20, 'MTCK/IO13'),
    (21, 'MTDO/IO15'), (2, 'LNA_IN')],
   [(22, 'IO2'), (23, 'IO0'), (24, 'IO4'), (27, 'IO20'), (28, 'SD2/IO9'), (29, 'SD3/IO10'), (30, 'CMD/IO11'), (31, 'CLK/IO6'),
    (32, 'SD0/IO7'), (33, 'SD1/IO8'), (34, 'IO5'), (38, 'IO19'), (39, 'IO22'), (40, 'U0RXD/IO3'), (41, 'U0TXD/IO1'), (42, 'IO21'),
    (25, 'NC'), (35, 'NC'), (36, 'NC'), (44, 'NC'), (45, 'NC'), (47, 'NC'), (48, 'NC')],
   [(1, 'VDDA'), (43, 'VDDA'), (46, 'VDDA'), (3, 'VDDA3P3'), (4, 'VDDA3P3'), (19, 'VDD3P3_RTC'), (37, 'VDD3P3_CPU'), (26, 'VDD_SDIO')],
   [(49, 'GND')])

SS('CH343P', 'WCH_QFN-16-1EP_3x3mm_P0.5mm_EP1.8x1.8mm',
   [(7, 'UD+'), (8, 'UD-'), (9, 'VBUS')],
   [(4, 'TXD'), (5, 'RXD'), (12, '~DTR'), (13, '~RTS'), (15, '~CTS'), (14, '~DSR'), (11, '~DCD'), (16, '~RI'), (10, '~ACT')],
   [(3, 'VDD5'), (1, 'VIO'), (6, 'V3')], [(2, 'GND'), (17, 'EP')])

SS('W25Q128JV', 'WSON-8-1EP_6x5mm_P1.27mm_EP3.4x4.3mm',
   [(1, '~CS'), (6, 'CLK'), (5, 'DI/IO0'), (2, 'DO/IO1'), (3, '~WP/IO2'), (7, '~HOLD/IO3')], [], [(8, 'VCC')], [(4, 'GND'), (9, 'EP')])

SS('TLV62569', 'SOT-23-5', [(4, 'VIN'), (1, 'EN')], [(3, 'SW'), (5, 'FB')], [], [(2, 'GND')])

_g = lambda pairs: [(pin, 'GPIO%d' % g) for g, pin in pairs]
RPPIN = {0: 77, 1: 78, 2: 79, 3: 80, 4: 1, 5: 2, 6: 3, 7: 4, 8: 6, 9: 7, 10: 8, 11: 9, 12: 11, 13: 12, 14: 13, 15: 14, 16: 16, 17: 17,
         18: 18, 19: 19, 20: 20, 21: 21, 22: 22, 23: 23, 24: 25, 25: 26, 26: 27, 27: 28, 28: 36, 29: 37, 30: 38, 31: 39, 32: 40, 33: 42,
         34: 43, 35: 44, 36: 45, 37: 46, 38: 47, 39: 48, 40: 49, 41: 52, 42: 53, 43: 54, 44: 55, 45: 56, 46: 57, 47: 58}
SS('RP2350B', 'QFN-80-1EP_10x10mm_P0.4mm_EP3.4x3.4mm',
   [(30, 'XIN'), (31, 'XOUT'), (35, 'RUN'), (33, 'SWCLK'), (34, 'SWDIO'), (66, 'USB_DM'), (67, 'USB_DP'),
    (75, '~QSPI_SS'), (71, 'QSPI_SCLK'), (72, 'QSPI_SD0'), (74, 'QSPI_SD1'), (73, 'QSPI_SD2'), (70, 'QSPI_SD3')]
   + _g((g, RPPIN[g]) for g in range(0, 16)),
   [(RPPIN[g], 'GPIO%d' % g + ('/ADC%d' % (g - 40) if g >= 40 else '')) for g in range(16, 48)],
   [(n, 'IOVDD') for n in (5, 15, 24, 29, 41, 50, 60, 76)] + [(69, 'QSPI_IOVDD'), (68, 'USB_OTP_VDD'), (59, 'ADC_AVDD'), (64, 'VREG_VIN'),
    (61, 'VREG_AVDD'), (63, 'VREG_LX'), (65, 'VREG_FB'), (10, 'DVDD'), (32, 'DVDD'), (51, 'DVDD')],
   [(62, 'VREG_PGND'), (81, 'GND')])

SS('ESP32-C6-MINI-1U', 'ESP32-C6-MINI-1U',
   [(8, 'EN'), (15, 'MTCK/GPIO6'), (16, 'MTDO/GPIO7'), (5, 'GPIO2'), (6, 'GPIO3'), (9, 'MTMS/GPIO4'), (23, 'GPIO9'), (30, 'U0RXD/GPIO17'),
    (31, 'U0TXD/GPIO16')],
   [(10, 'MTDI/GPIO5'), (12, 'GPIO0'), (13, 'GPIO1'), (17, 'GPIO12/USB_D-'), (18, 'GPIO13/USB_D+'), (19, 'GPIO14'), (20, 'GPIO15'),
    (22, 'GPIO8'), (24, 'GPIO18'), (25, 'GPIO19'), (26, 'GPIO20'), (27, 'GPIO21'), (28, 'GPIO22'), (29, 'GPIO23'),
    (4, 'NC'), (7, 'NC'), (21, 'NC'), (32, 'NC'), (33, 'NC'), (34, 'NC'), (35, 'NC')],
   [(3, '3V3')], [(n, 'GND') for n in [1, 2, 11, 14] + list(range(36, 54))])

S31PIN = dict([(g, 5 + g) for g in range(0, 6)] + [(g, 6 + g) for g in range(6, 12)] + [(g, 7 + g) for g in range(12, 20)]
              + [(33, 46), (34, 47)] + [(g, 13 + g) for g in range(35, 41)] + [(g, 13 + g) for g in range(42, 50)]
              + [(g, 15 + g) for g in range(50, 54)] + [(58, 73), (59, 74), (60, 75), (61, 76)])
SS('ESP32-S31', 'QFN-80-1EP_8x8mm_P0.35mm_EP6.5x6.5mm',
   [(78, 'XTAL_N'), (79, 'XTAL_P'), (4, 'CHIP_PU')] + _g((g, S31PIN[g]) for g in range(0, 20))
   + [(27, 'SDIO_DATA0'), (28, 'SDIO_DATA1'), (29, 'SDIO_DATA2'), (31, 'SDIO_DATA3'), (32, 'SDIO_CLK'), (33, 'SDIO_CMD'), (1, 'ANT')],
   [(36, 'SPICS'), (41, 'SPICLK'), (42, 'SPID'), (37, 'SPIQ'), (38, 'SPIWP'), (40, 'SPIHD'), (44, 'USB_DP'), (45, 'USB_DM')]
   + _g((g, S31PIN[g]) for g in list(range(33, 41)) + list(range(42, 54)))
   + [(69, 'MTDO'), (70, 'MTCK'), (71, 'MTDI'), (72, 'MTMS')] + _g((g, S31PIN[g]) for g in range(58, 62)),
   [(77, 'VDDA1'), (80, 'VDDA2'), (11, 'VDDPST_1'), (54, 'VDDPST_3'), (64, 'VDDPST_4'), (43, 'VCCA/VDDPST_2'), (2, 'VDDA3'), (3, 'VDDA4'),
    (39, 'VDD_SPI'), (35, 'VDD_LDO_1P8'), (30, 'VDD_PSRAM_1P8_1'), (34, 'VDD_PSRAM_1P8_2'), (63, 'VREF_ADC'), (18, 'VREF_TOUCH')],
   [(81, 'GND')])

P4PIN = dict([(0, 104)] + [(g, g) for g in range(1, 9)] + [(g, g + 1) for g in range(9, 20)] + [(g, g + 2) for g in range(20, 24)]
             + [(24, 52), (25, 53), (26, 55), (27, 56), (28, 57), (29, 58), (30, 60), (31, 61), (32, 63), (33, 64), (34, 65), (35, 66),
                (36, 68), (37, 69), (38, 70)] + [(g, g + 41) for g in range(39, 44)] + [(g, g + 42) for g in range(44, 49)]
             + [(g, g + 43) for g in range(49, 53)] + [(53, 97), (54, 98)])
SS('ESP32-P4', 'ESP32-P4',
   [(99, 'XTAL_N'), (100, 'XTAL_P'), (103, 'CHIP_PU')] + _g((g, P4PIN[g]) for g in range(0, 24))
   + [(27, 'FLASH_CS'), (32, 'FLASH_CK'), (33, 'FLASH_D'), (28, 'FLASH_Q'), (29, 'FLASH_WP'), (31, 'FLASH_HOLD')],
   [(50, 'USB_DP'), (49, 'USB_DM')] + _g((g, P4PIN[g]) for g in range(24, 55)) + [(78, 'FB_DCDC'), (79, 'EN_DCDC'),
    (34, 'DSI_REXT'), (35, 'DSI_DATAP1'), (36, 'DSI_DATAN1'), (37, 'DSI_CLKN'), (38, 'DSI_CLKP'), (39, 'DSI_DATAP0'), (40, 'DSI_DATAN0'),
    (42, 'CSI_DATAN0'), (43, 'CSI_DATAP0'), (44, 'CSI_CLKP'), (45, 'CSI_CLKN'), (46, 'CSI_DATAN1'), (47, 'CSI_DATAP1'), (48, 'CSI_REXT')],
   [(9, 'VDD_LP'), (21, 'VDD_IO_0'), (62, 'VDD_IO_4'), (85, 'VDD_IO_5'), (96, 'VDD_IO_6'), (51, 'VDD_USBPHY'), (75, 'VDD_LDO'),
    (77, 'VDD_DCDCC'), (101, 'VDD_ANA'), (102, 'VDD_BAT'), (26, 'VDD_HP_0'), (54, 'VDD_HP_1'), (76, 'VDD_HP_2'), (91, 'VDD_HP_3'),
    (71, 'VDDO_FLASH'), (30, 'VDD_FLASHIO'), (72, 'VDDO_PSRAM'), (59, 'VDD_PSRAM_0'), (67, 'VDD_PSRAM_1'), (73, 'VDDO_3'),
    (41, 'VDD_MIPI_DPHY'), (74, 'VDDO_4')],
   [(105, 'GND')])

# ---- drawing around a chip ---------------------------------------------------------------
def chip(sym, ref, cx, cy, value, nets, wired=(), nc=(), **fields):
    """Places the chip. Pins on the sides get a stub with the name of their net, pins on top a power
    symbol, pins below a ground symbol. `wired` pins are left for the caller to wire by hand."""
    p = place(sym, ref, cx, cy, value=value, **fields)
    xs = [q[0] for q in p.values()]; ys = [q[1] for q in p.values()]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    glevel(None)
    tops = sorted((int(n) for n in nets if p[str(n)][1] == y1 and p[str(n)][0] not in (x0, x1)), key=lambda n: p[str(n)][0])
    for num, net in nets.items():
        q = p[str(num)]
        if num in wired:
            N(net, f'{ref}.{num}'); continue
        if q[0] == x0: stub(ref, p, num, -2, net)
        elif q[0] == x1: stub(ref, p, num, 2, net)
        elif q[1] == y1:
            e = (q[0], q[1] + 2 + 2 * (tops.index(num) % 3)); seg(q, e); pwr(e, net); N(net, f'{ref}.{num}')
        else:
            gnd(q); N(net, f'{ref}.{num}')
    if nc:
        m.call('sch_no_connect', pins=[f'{ref}.{n}' for n in nc])
    return p, (x0, x1, y0, y1)

def bank(x, y, net, values, fp=None):
    """A supply rail with its capacitors to ground."""
    glevel(y - 5)
    pwr((x, y), net); rail(y, [x] + [x + 4 + 5 * i for i in range(len(values))])
    for i, v in enumerate(values):
        shunt('C', v, (x + 4 + 5 * i, y), net, 'C_0805' if v.startswith('10uF') and fp is None else fp)
    glevel(None)

def antenna(q, chipnet='RF_CHIP'):
    """From the pin at q to the left: capacitor, coil, capacitor, antenna connector."""
    x, y = q
    glevel(None)
    seg(q, (x - 16, y)); x -= 16
    shunt('C', 'NC (pF)', (x, y), chipnet); seg((x, y), (x - 3, y))
    _, r = hpart('L', '0R (nH)', (x - 6, y), 'RF_ANT', chipnet); assert r == (x - 3, y), r
    seg((x - 6, y), (x - 9, y)); shunt('C', 'NC (pF)', (x - 9, y), 'RF_ANT'); seg((x - 9, y), (x - 13, y))
    j = place('UFL', 'J5', x - 17, y, value='U.FL', mirror=True); assert j['1'] == (x - 13, y), j
    N('RF_ANT', 'J5.1'); N('GND', 'J5.2'); gnd(j['2'])

def xtal(qn, qp, sym, value, cap, series, sref='L', netn='XTAL_N', netp='XTAL_P', chipp='XTAL_P_CHIP'):
    """Crystal to the left of two neighbouring pins: qn above qp. The lower pin has a part in series."""
    assert qn[0] == qp[0] and qn[1] == qp[1] + 1, (qn, qp)
    x, y = qp
    glevel(y - 5)
    xl = x - 21
    seg(qp, (xl + 3, y)); _, r = hpart(sref, series, (xl, y), netp, chipp); assert r == (xl + 3, y), r
    seg((xl, y), (xl - 3, y)); shunt('C', cap, (xl - 3, y), netp); seg((xl - 3, y), (xl - 7, y))
    c = place(sym, 'Y1', xl - 7, y + 1.5, rot=270, value=value)
    top = max(('1', '3'), key=lambda k: c[k][1]); bot = min(('1', '3'), key=lambda k: c[k][1])
    assert c[bot] == (xl - 7, y) and c[top] == (xl - 7, y + 3), c
    N(netp, f'Y1.{bot}'); N(netn, f'Y1.{top}'); N('GND', 'Y1.2', 'Y1.4'); gnd(c['2'])
    path(qn, (x - 2, y + 1), (x - 2, y + 3), (xl - 7, y + 3)); seg((xl - 7, y + 3), (xl - 12, y + 3)); shunt('C', cap, (xl - 12, y + 3), netn)
    glevel(None)

def buttons(bx, by, boot_pull=None, reset_cap='1uF', boot_net='BOOT'):
    G = 'GND'; V = '+3V3'
    glevel(by - 3)
    lab((bx, by), 'RESET'); rail(by, [bx, bx + 4, bx + 10, bx + 14])
    vpart('R', '10k', (bx + 4, by + 3), V, 'RESET'); pwr((bx + 4, by + 3)); shunt('C', reset_cap, (bx + 10, by), 'RESET')
    s = place('SW_PUSH', 'SW1', bx + 17, by, value='RESET'); assert s['1'] == (bx + 14, by), s
    N('RESET', 'SW1.1'); N(G, 'SW1.2'); seg(s['2'], (bx + 22, by)); gnd((bx + 22, by))
    by -= 10; glevel(by - 3)
    lab((bx, by), boot_net); rail(by, [bx, bx + 4, bx + 10, bx + 14])
    if boot_pull:
        vpart('R', boot_pull, (bx + 4, by + 3), V, boot_net); pwr((bx + 4, by + 3))
    shunt('C', 'NC', (bx + 10, by), boot_net)
    s = place('SW_PUSH', 'SW2', bx + 17, by, value='BOOT'); N(boot_net, 'SW2.1'); N(G, 'SW2.2'); seg(s['2'], (bx + 22, by)); gnd((bx + 22, by))
    glevel(None)

def led(q, ref, num, colour='oranzova', r='470R'):
    """User LED from the pin at q to the right."""
    N('LED_USER', f'{ref}.{num}'); seg(q, (q[0] + 2, q[1])); _, e = hpart('R', r, (q[0] + 2, q[1]), 'LED_USER', 'LED_USER_A')
    seg(e, (e[0] + 5, e[1])); _, k = hpart('LED', colour, (e[0] + 5, e[1]), 'LED_USER_A', 'GND', rot=180); seg(k, (k[0] + 3, k[1])); gnd((k[0] + 3, k[1]))

def series(q, ref, num, chipnet, net, value, side=1, off=0):
    """A resistor in series with the pin at q, then the name of the net. `off` moves it further from the pin."""
    N(chipnet, f'{ref}.{num}')
    d = 2 + off
    if side > 0:
        seg(q, (q[0] + d, q[1])); _, e = hpart('R', value, (q[0] + d, q[1]), chipnet, net); seg(e, (e[0] + 2, e[1])); lab((e[0] + 2, e[1]), net)
    else:
        seg(q, (q[0] - d, q[1])); _, e = hpart('R', value, (q[0] - d - 3, q[1]), net, chipnet); assert e == (q[0] - d, q[1]), e
        a = (q[0] - d - 3 - 2 - round(len(net) * 0.55), q[1]); seg((q[0] - d - 3, q[1]), a); lab(a, net)

def link(x, y, neta, netb, value, sym='R', fp=None):
    """A part between two named nets."""
    lab((x, y), neta); seg((x, y), (x + 3, y)); _, e = hpart(sym, value, (x + 3, y), neta, netb, fp); seg(e, (e[0] + 3, e[1])); lab((e[0] + 3, e[1]), netb)

def pull(x, y, net, value, up=True):
    """A resistor from a named net to the supply or to ground."""
    glevel(None)
    lab((x, y), net); seg((x, y), (x + 4, y))
    if up:
        vpart('R', value, (x + 4, y + 3), '+3V3', net); pwr((x + 4, y + 3))
    else:
        shunt('R', value, (x + 4, y), net)

def flash(x, y, ref, vnet, nets):
    """Serial flash: nets = CS, CLK, DI(IO0), DO(IO1), WP(IO2), HOLD(IO3)."""
    p = place('W25Q128JV', ref, x, y, value='W25Q128JVPIQ 16MB', manufacturer='Winbond', mpn='W25Q128JVPIQ')
    for num, net in zip((1, 6, 5, 2, 3, 7), nets): stub(ref, p, num, -2, net)
    glevel(None)
    N(vnet, f'{ref}.8'); v = p['8']; seg(v, (v[0], v[1] + 2)); pwr((v[0], v[1] + 2), vnet)
    N('GND', f'{ref}.4', f'{ref}.9'); gnd(p['4']); gnd(p['9'])

def header_maps(d, usbhs=None, usbfs=None, swd=None):
    """The two header tables from what each Arduino position carries: d = {'D2': 'IO4', 'A4': 'IO36', ...}."""
    G = 'GND'; V = '+3V3'
    j3pos = {1: 'D13', 7: 'A0', 9: 'A1', 11: 'A2', 13: 'A3', 15: 'A4', 17: 'A5', 19: 'A6', 21: 'A7',
             6: 'D22', 8: 'D23', 10: 'D24', 12: 'D25', 14: 'D26', 16: 'D27', 18: 'D28', 20: 'D29', 22: 'D30', 24: 'D31', 28: 'D32', 30: 'D33'}
    j4pos = {2: 'D12', 4: 'D11', 6: 'D10', 8: 'D9', 10: 'D8', 12: 'D7', 14: 'D6', 16: 'D5', 18: 'D4', 20: 'D3', 22: 'D2', 28: 'D0', 30: 'D1'}
    d = dict({'A0': 'AIN0', 'A1': 'AIN1', 'A2': 'AIN2', 'A3': 'AIN3', 'D26': 'SDA', 'D27': 'SCL'}, **d)
    j3 = {3: V, 23: 'VBUS', 27: G, 29: 'VIN'}; j4 = {5: G, 7: 'ETH_TX_P', 9: 'ETH_TX_N', 11: G, 13: 'ETH_RX_P', 15: 'ETH_RX_N', 17: G,
          19: 'LED_ACT', 21: 'VBAT', 23: 'CANH', 25: 'CANL', 27: 'RS485_A', 29: 'RS485_B', 24: G, 26: 'RESET'}
    for n, name in j3pos.items():
        if name in d: j3[n] = d[name]
    for n, name in j4pos.items():
        if name in d: j4[n] = d[name]
    if usbhs: j4[1], j4[3] = usbhs
    if usbfs: j3[2], j3[4] = usbfs
    if swd: j3[25], j3[26] = swd
    return j3, j4

def finish(short, title):
    """Checks the nets, fills in the title block and saves the board file, the picture and the parts list."""
    import os
    bad = check()
    out = os.path.normpath(os.path.join(os.getcwd(), '..', 'ctrl32-eval-' + short))
    import re
    loose = [re.search(r'[A-Za-z#]+[0-9]+\.[A-Za-z0-9]+', x['message']).group(0) for x in m.call('sch_info')['problems'] if x['type'] == 'unconnected_pin']
    if loose:
        m.call('sch_no_connect', pins=loose)        # header positions and chip pins this board does not use
    print('marked as not connected:', len(loose))
    m.call('sch_sheet', title=title, number='CTRL32-EVAL-' + short.upper(), revision='0.1', date='2026-12-07', author='Pavol Krnáč',
           company='ctrl32', frame='ctrlBOARD full')
    m.call('board_save', path=out + '.ctrlboard')
    m.call('render_schematic_svg', path=out + '-schema.svg')
    m.call('export_bom', path=out + '-bom.csv')
    if bad: raise SystemExit('schematic nets are wrong')
