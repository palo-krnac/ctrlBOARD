# ctrl32 eval S31: ESP32-S31NRV16. Run in this folder: python3 s31.py
BOARD_NAME = 'ctrl32 eval S31'
exec(open('draw.py').read())
import glob
for f in sorted(glob.glob('b[0-9]*.py')): exec(open(f).read())
exec(open('chips.py').read())

HD = {'D0': 'IO59', 'D1': 'IO58', 'D10': 'IO46', 'D11': 'IO47', 'D12': 'IO48', 'D13': 'IO49', 'D22': 'IO50', 'D23': 'IO51', 'D24': 'IO52', 'D25': 'IO53',
      'D28': 'SDIO_D0', 'D29': 'SDIO_D1', 'D30': 'SDIO_D2', 'D31': 'SDIO_D3', 'D32': 'SDIO_CLK', 'D33': 'SDIO_CMD'}
HD.update({'D%d' % i: 'IO%d' % i for i in range(2, 10)}); HD.update({'A%d' % (4 + i): 'IO%d' % (42 + i) for i in range(4)})
J3MAP, J4MAP = header_maps(HD, usbhs=('USBOTG_DP', 'USBOTG_DM'))

def block_mcu(cx=140, cy=-155):
    V = '+3V3'; G = 'GND'
    gp = {12: 'ETH_SCK', 13: 'ETH_MOSI', 14: 'ETH_MISO', 15: 'ETH_CS', 16: 'ETH_INT', 17: 'CAN_TX', 18: 'CAN_RX', 19: 'RS485_TX', 35: 'RS485_RX',
          38: 'RS485_DE', 39: 'SDA', 40: 'SCL', 36: 'STRAP36', 61: 'BOOT', 59: 'IO59', 33: 'USB_DM_CHIP', 34: 'USB_DP_CHIP', 58: 'U0TXD'}
    for g in tuple(range(2, 10)) + tuple(range(42, 54)): gp[g] = 'IO%d' % g
    nets = {S31PIN[g]: n for g, n in gp.items()}
    nets.update({78: 'XTAL_N', 79: 'XTAL_P_CHIP', 4: 'RESET', 1: 'RF_CHIP', 27: 'SDIO_D0', 28: 'SDIO_D1', 29: 'SDIO_D2', 31: 'SDIO_D3', 32: 'SDIO_CLK',
                 33: 'SDIO_CMD', 36: 'FLASH_CS', 41: 'FLASH_CLK', 42: 'FLASH_D', 37: 'FLASH_Q', 38: 'FLASH_WP', 40: 'FLASH_HD', 44: 'USBOTG_DP',
                 45: 'USBOTG_DM', 72: 'LED_USER', 2: 'VDD3P3_RF', 3: 'VDD3P3_RF', 39: 'VDD_SPI', 35: '+1V8', 30: '+1V8', 34: '+1V8',
                 63: 'VREF_ADC', 18: 'VREF_TOUCH', 81: G})
    for n in (77, 80, 11, 54, 64, 43): nets[n] = V
    p, (x0, x1, y0, y1) = chip('ESP32-S31', 'U1', cx, cy, 'ESP32-S31NRV16', nets, wired=(78, 79, 1, 46, 47, 73, 72),
                               nc=(5, 6, 16, 17, 50, 69, 70, 71, 75), manufacturer='Espressif', mpn='ESP32-S31NRV16')
    xtal(p['78'], p['79'], 'Q40MHz', '40MHz 10pF', '10pF', '24nH')
    antenna(p['1'])
    series(p['46'], 'U1', 46, 'USB_DM_CHIP', 'USB_DM', '22R'); series(p['47'], 'U1', 47, 'USB_DP_CHIP', 'USB_DP', '22R', off=5)
    series(p['73'], 'U1', 73, 'U0TXD', 'IO58', '499R')
    led(p['72'], 'U1', 72)
    bx = x1 + 40
    bank(bx, cy + 30, V, ['10uF 16V', '1uF', '10nF', '1uF', '10nF', '100nF', '100nF', '100nF', '100nF'])
    bank(bx, cy + 22, 'VDD3P3_RF', ['10uF 16V', '1uF'])
    link(bx, cy + 15, V, 'VDD3P3_RF', '2.0nH', sym='L')
    bank(bx, cy + 8, '+1V8', ['1uF', '100nF', '1uF', '100nF'])
    bank(bx, cy, 'VDD_SPI', ['1uF', '100nF'])
    bank(bx, cy - 8, 'VREF_ADC', ['100nF']); bank(bx + 20, cy - 8, 'VREF_TOUCH', ['470nF'])
    buttons(cx - 30, y0 - 12, boot_pull='10k')
    pull(cx + 10, y0 - 12, 'STRAP36', '10k')                  # flash supply 3.3 V
    flash(cx + 50, y0 - 16, 'U10', 'VDD_SPI', ['FLASH_CS', 'FLASH_CLK', 'FLASH_D', 'FLASH_Q', 'FLASH_WP', 'FLASH_HD'])

block_power(0, 0)
for name in ['block_usb', 'block_mcu', 'block_eth', 'block_can', 'block_rs485', 'block_i2c', 'block_headers']: globals()[name]()
finish('s31', 'ctrl32 eval S31')
