# ctrl32 eval RP: RP2350B with an ESP32-C6-MINI-1U radio module. Run in this folder: python3 rp.py
BOARD_NAME = 'ctrl32 eval RP'
exec(open('draw.py').read())
import glob
for f in sorted(glob.glob('b[0-9]*.py')): exec(open(f).read())
exec(open('chips.py').read())

HD = {'D0': 'IO1', 'D1': 'IO0', 'D2': 'IO2', 'D3': 'IO3', 'D4': 'IO6', 'D5': 'IO7', 'D6': 'IO11', 'D7': 'IO12', 'D8': 'IO13', 'D9': 'IO14',
      'D10': 'IO29', 'D11': 'IO27', 'D12': 'IO28', 'D13': 'IO26', 'D22': 'IO30', 'D23': 'IO31', 'D24': 'IO32', 'D25': 'IO33'}
HD.update({'D%d' % (28 + i): 'IO%d' % (34 + i) for i in range(6)}); HD.update({'A%d' % (4 + i): 'IO%d' % (40 + i) for i in range(4)})
J3MAP, J4MAP = header_maps(HD, usbhs=('USB_DP', 'USB_DM'), swd=('SWDIO', 'SWCLK'))

def block_mcu(cx=140, cy=-150):
    V = '+3V3'; G = 'GND'; C = '+1V1'
    gp = {4: 'SDA', 5: 'SCL', 8: 'RS485_TX', 9: 'RS485_RX', 10: 'RS485_DE', 16: 'ETH_MISO', 17: 'ETH_CS', 18: 'ETH_SCK', 19: 'ETH_MOSI',
          20: 'ETH_INT', 21: 'C6_CS', 22: 'C6_HS', 23: 'C6_EN', 24: 'CAN_TX', 25: 'CAN_RX', 44: 'C6_RX', 45: 'C6_TX', 46: 'C6_BOOT', 47: 'LED_USER'}
    for g in (0, 1, 2, 3, 6, 7, 11, 12, 13, 14) + tuple(range(26, 44)): gp[g] = 'IO%d' % g
    nets = {RPPIN[g]: n for g, n in gp.items()}
    nets.update({30: 'XIN', 31: 'XOUT', 35: 'RESET', 33: 'SWCLK', 34: 'SWDIO', 66: 'USB_DM_CHIP', 67: 'USB_DP_CHIP', 75: 'FLASH_CS', 71: 'FLASH_CLK',
                 72: 'FLASH_D0', 74: 'FLASH_D1', 73: 'FLASH_D2', 70: 'FLASH_D3', 61: 'VREG_AVDD', 63: 'VREG_LX', 65: C, 10: C, 32: C, 51: C,
                 62: G, 81: G})
    for n in (5, 15, 24, 29, 41, 50, 60, 76, 69, 68, 59, 64): nets[n] = V
    p, (x0, x1, y0, y1) = chip('RP2350B', 'U1', cx, cy, 'RP2350B', nets, wired=(30, 31, 66, 67, 58), nc=(RPPIN[15],),
                               manufacturer='Raspberry Pi', mpn='RP2350B')
    xtal(p['30'], p['31'], 'Q12MHz', '12MHz', '15pF', '1k', sref='R', netn='XIN', netp='XOUT_X', chipp='XOUT')
    series(p['66'], 'U1', 66, 'USB_DM_CHIP', 'USB_DM', '27R', side=-1)
    series(p['67'], 'U1', 67, 'USB_DP_CHIP', 'USB_DP', '27R', side=-1, off=4)
    led(p['58'], 'U1', 58)
    bx = x1 + 34
    bank(bx, cy + 22, V, ['4.7uF'] + ['100nF'] * 12)
    bank(bx, cy + 14, C, ['4.7uF', '100nF', '100nF', '100nF'])
    bank(bx, cy + 6, 'VREG_AVDD', ['4.7uF'])
    link(bx, cy - 2, V, 'VREG_AVDD', '33R')
    link(bx, cy - 8, 'VREG_LX', C, '3.3uH', sym='L')
    buttons(cx - 30, y0 - 12, reset_cap='NC')
    link(cx + 10, y0 - 22, 'BOOT', 'FLASH_CS', '1k')
    flash(cx + 50, y0 - 16, 'U10', V, ['FLASH_CS', 'FLASH_CLK', 'FLASH_D0', 'FLASH_D1', 'FLASH_D2', 'FLASH_D3'])
    # radio module: on the SPI bus of the Ethernet chip, with its own chip select and a handshake line;
    # its serial port and boot pin go to the processor, which can load its firmware
    mx, my = cx + 110, y0 - 30
    mn = {3: V, 8: 'C6_EN', 15: 'ETH_SCK', 16: 'ETH_MOSI', 5: 'ETH_MISO', 6: 'C6_CS', 9: 'C6_HS', 23: 'C6_BOOT', 30: 'C6_RX', 31: 'C6_TX'}
    for n in [1, 2, 11, 14] + list(range(36, 54)): mn[n] = G
    chip('ESP32-C6-MINI-1U', 'U11', mx, my, 'ESP32-C6-MINI-1U', mn, nc=(10, 12, 13, 17, 18, 19, 20, 22, 24, 25, 26, 27, 28, 29, 4, 7, 21, 32, 33, 34, 35),
         manufacturer='Espressif', mpn='ESP32-C6-MINI-1U-N4')
    bank(mx + 30, my + 14, V, ['10uF 16V', '100nF'])
    pull(mx - 40, my + 14, 'C6_EN', '10k')

block_power(0, 0)
for name in ['block_usb', 'block_mcu', 'block_eth', 'block_can', 'block_rs485', 'block_i2c', 'block_headers']: globals()[name]()
finish('rp', 'ctrl32 eval RP')
