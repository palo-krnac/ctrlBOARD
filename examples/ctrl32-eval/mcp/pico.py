# ctrl32 eval PICO: schematic. Run in this folder: python3 pico.py
BOARD_NAME = 'ctrl32 eval PICO'
exec(open('draw.py').read())
import glob
for f in sorted(glob.glob('b[0-9]*.py')): exec(open(f).read())
exec(open('chips.py').read())

J3MAP, J4MAP = header_maps({'A4': 'IO36', 'A5': 'IO37', 'A6': 'IO38', 'A7': 'IO39', 'D0': 'IO3', 'D1': 'IO1', 'D2': 'IO4', 'D3': 'IO15',
                            'D4': 'IO20', 'D5': 'IO7', 'D6': 'IO8', 'D7': 'IO32', 'D8': 'IO33'})

def block_mcu(cx=140, cy=-140):
    V = '+3V3'; G = 'GND'
    nets = {9: 'RESET', 5: 'IO36', 6: 'IO37', 7: 'IO38', 8: 'IO39', 10: 'RS485_RX', 11: 'ETH_INT', 12: 'IO32', 13: 'IO33', 14: 'CAN_TX',
            15: 'CAN_RX', 16: 'RS485_TX', 17: 'ETH_SCK', 18: 'RS485_DE', 20: 'ETH_MOSI', 21: 'IO15', 2: 'RF_CHIP', 22: 'LED_USER',
            23: 'BOOT', 24: 'IO4', 27: 'IO20', 32: 'IO7', 33: 'IO8', 34: 'ETH_CS', 38: 'ETH_MISO', 39: 'SCL', 40: 'IO3', 41: 'IO1', 42: 'SDA',
            1: V, 43: V, 46: V, 3: V, 4: V, 19: V, 37: V, 26: 'VDD_SDIO', 49: G}
    p, (x0, x1, y0, y1) = chip('ESP32-PICO-V3-02', 'U1', cx, cy, 'ESP32-PICO-V3-02', nets, wired=(2, 22),
                               nc=(28, 29, 30, 31, 25, 35, 36, 44, 45, 47, 48), manufacturer='Espressif', mpn='ESP32-PICO-V3-02')
    antenna(p['2']); led(p['22'], 'U1', 22)
    bank(x1 + 30, cy + 8, V, ['10uF 16V', '100nF', '100nF', '100nF', '100nF'])
    bank(x1 + 30, cy, 'VDD_SDIO', ['1uF'])
    buttons(cx - 30, y0 - 12)
    pull(cx + 10, y0 - 12, 'RS485_DE', '10k', up=False)       # low at power-up: MTDI must be 0, and the driver stays off
    # USB to serial converter with the two transistors that put the chip into download mode
    ux, uy = cx + 40, y0 - 28
    u, _ = chip('CH343P', 'U10', ux, uy, 'CH343P', {7: 'USB_DP', 8: 'USB_DM', 9: 'VBUS', 4: 'CH_TXD', 5: 'IO1', 12: 'DTR', 13: 'RTS',
                3: 'VBUS', 1: V, 6: 'CH343_V3', 2: G, 17: G}, wired=(4,), nc=(15, 14, 11, 16, 10), manufacturer='WCH', mpn='CH343P')
    series(u['4'], 'U10', 4, 'CH_TXD', 'IO3', '1k')
    bank(ux + 30, uy + 12, 'CH343_V3', ['100nF']); bank(ux + 30, uy + 20, 'VBUS', ['1uF'])
    for i, (ref, base, emit, coll) in enumerate((('Q1', 'DTR', 'RTS', 'RESET'), ('Q2', 'RTS', 'DTR', 'BOOT'))):
        qx, qy = ux + 12 + 26 * i, uy - 18
        q = place('BC846B-7-F', ref, qx, qy, value='BC846B')
        for pin, net in (('2', emit), ('3', coll)):
            a = q[pin]; dx, dy = a[0] - qx, a[1] - qy
            e = (a[0] + (2 if dx > 0 else -2), a[1]) if abs(dx) >= abs(dy) else (a[0], a[1] + (2 if dy > 0 else -2))
            seg(a, e); lab(e, net); N(net, f'{ref}.{pin}')
        b = q['1']; s = 1 if b[0] > qx else -1
        if s < 0:
            _, r = hpart('R', '10k', (b[0] - 5, b[1]), base, f'{ref}_B'); seg(r, b); a = (b[0] - 5 - 3, b[1]); seg((b[0] - 5, b[1]), a); lab(a, base)
        else:
            seg(b, (b[0] + 2, b[1])); _, r = hpart('R', '10k', (b[0] + 2, b[1]), f'{ref}_B', base); seg(r, (r[0] + 2, r[1])); lab((r[0] + 2, r[1]), base)
        N(f'{ref}_B', f'{ref}.1')

block_power(0, 0)
for name in ['block_usb', 'block_mcu', 'block_eth', 'block_can', 'block_rs485', 'block_i2c', 'block_headers']: globals()[name]()
finish('pico', 'ctrl32 eval PICO')
