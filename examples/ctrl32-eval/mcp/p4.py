# ctrl32 eval P4: ESP32-P4NRW32. Run in this folder: python3 p4.py
BOARD_NAME = 'ctrl32 eval P4'
exec(open('draw.py').read())
import glob
for f in sorted(glob.glob('b[0-9]*.py')): exec(open(f).read())
exec(open('chips.py').read())

HD = {'D0': 'IO38', 'D1': 'IO37', 'D2': 'IO20', 'D3': 'IO21', 'D4': 'IO22', 'D5': 'IO23', 'D6': 'IO26', 'D7': 'IO27', 'D8': 'IO32', 'D9': 'IO33',
      'D10': 'IO50', 'D11': 'IO51', 'D12': 'IO52', 'D13': 'IO53', 'D22': 'IO2', 'D23': 'IO3', 'D24': 'IO4', 'D25': 'IO5'}
HD.update({'D%d' % (28 + i): 'IO%d' % (9 + i) for i in range(6)}); HD.update({'A%d' % (4 + i): 'IO%d' % (16 + i) for i in range(4)})
J3MAP, J4MAP = header_maps(HD, usbhs=('USBHS_DP', 'USBHS_DM'))

def block_mcu(cx=140, cy=-160):
    V = '+3V3'; G = 'GND'; C = '+1V1'
    gp = {7: 'SDA', 8: 'SCL', 39: 'ETH_SCK', 40: 'ETH_MOSI', 41: 'ETH_MISO', 42: 'ETH_CS', 43: 'ETH_INT', 44: 'CAN_TX', 45: 'CAN_RX', 46: 'RS485_TX',
          47: 'RS485_RX', 48: 'RS485_DE', 24: 'USB_DM', 25: 'USB_DP', 28: 'LED_USER', 35: 'BOOT', 37: 'U0TXD', 38: 'IO38'}
    for g in (2, 3, 4, 5) + tuple(range(9, 15)) + tuple(range(16, 24)) + (26, 27, 32, 33, 50, 51, 52, 53): gp[g] = 'IO%d' % g
    nets = {P4PIN[g]: n for g, n in gp.items()}
    nets.update({99: 'XTAL_N', 100: 'XTAL_P_CHIP', 103: 'RESET', 27: 'FLASH_CS', 32: 'FLASH_CLK', 33: 'FLASH_D', 28: 'FLASH_Q', 29: 'FLASH_WP',
                 31: 'FLASH_HD', 50: 'USBHS_DP', 49: 'USBHS_DM', 78: 'FB_DCDC', 79: 'EN_DCDC', 26: C, 54: C, 76: C, 91: C, 71: 'VDD_FLASH',
                 30: 'VDD_FLASH', 72: 'VDD_PSRAM', 59: 'VDD_PSRAM', 67: 'VDD_PSRAM', 73: 'VDD_MIPI', 41: 'VDD_MIPI', 74: 'VDD_LDO4', 105: G})
    for n in (9, 21, 62, 85, 96, 51, 75, 77, 101, 102): nets[n] = V
    unused = [P4PIN[g] for g in (0, 1, 6, 15, 29, 30, 31, 34, 36, 49, 54)] + list(range(34, 41)) + list(range(42, 49))
    p, (x0, x1, y0, y1) = chip('ESP32-P4', 'U1', cx, cy, 'ESP32-P4NRW32', nets, wired=(99, 100, 69, 57), nc=unused,
                               manufacturer='Espressif', mpn='ESP32-P4NRW32')
    xtal(p['99'], p['100'], 'Q40MHz', '40MHz 10pF', '10pF', '0R', sref='R')
    series(p['69'], 'U1', 69, 'U0TXD', 'IO37', '499R')
    led(p['57'], 'U1', 57)
    bx = x1 + 40
    bank(bx, cy + 36, V, ['10uF 16V', '10uF 16V'] + ['100nF'] * 10)
    bank(bx, cy + 28, C, ['10uF 16V', '100nF', '100nF', '100nF', '100nF'])
    bank(bx, cy + 20, 'VDD_FLASH', ['1uF', '100nF']); bank(bx + 22, cy + 20, 'VDD_PSRAM', ['1uF', '100nF', '100nF'])
    bank(bx, cy + 12, 'VDD_MIPI', ['1uF']); bank(bx + 22, cy + 12, 'VDD_LDO4', ['1uF'])
    # core supply 1.1 V: the chip switches the converter on and trims it through its feedback
    dx, dy = bx + 12, cy - 6
    chip('TLV62569', 'U11', dx, dy, 'TLV62569', {4: V, 1: 'EN_DCDC', 3: 'DCDC_SW', 5: 'FB_DCDC', 2: G}, manufacturer='Texas Instruments', mpn='TLV62569DBVR')
    link(bx, cy - 16, 'DCDC_SW', C, '2.2uH', sym='L')
    link(bx, cy - 22, C, 'FB_DCDC', '100k'); pull(bx + 24, cy - 22, 'FB_DCDC', '120k', up=False)
    buttons(cx - 30, y0 - 12, boot_pull='10k')
    flash(cx + 50, y0 - 16, 'U10', 'VDD_FLASH', ['FLASH_CS', 'FLASH_CLK', 'FLASH_D', 'FLASH_Q', 'FLASH_WP', 'FLASH_HD'])

block_power(0, 0)
for name in ['block_usb', 'block_mcu', 'block_eth', 'block_can', 'block_rs485', 'block_i2c', 'block_headers']: globals()[name]()
finish('p4', 'ctrl32 eval P4')
