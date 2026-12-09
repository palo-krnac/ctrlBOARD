# What each pin of the symbols of ctrl32 eval is, for the check of the schematic (input, output,
# power_in ...). Used by defs.py when a symbol is defined, and by retype.py for boards made earlier.
import re

# Pins named one by one, per chip. What is not named here goes by the rules below.
CHIPS = {
    'LMR51610': {'VIN': 'power_in', 'EN': 'input', 'CB': 'passive', 'SW': 'power_out', 'FB': 'input', 'GND': 'power_in'},
    'TLV62569': {'VIN': 'power_in', 'EN': 'input', 'SW': 'power_out', 'FB': 'input', 'GND': 'power_in'},
    'TCAN3414': {'TXD': 'input', 'RXD': 'output', 'STB': 'input', 'SHDN': 'input', 'CANH': 'bidirectional', 'CANL': 'bidirectional'},
    'THVD2410': {'D': 'input', 'R': 'output', 'DE': 'input', '~RE': 'input', 'A': 'bidirectional', 'B': 'bidirectional'},
    'RV-3028-C7': {'SDA': 'bidirectional', 'SCL': 'input', 'INT': 'open_collector', 'EVI': 'input', 'CLKOUT': 'output', 'VBACKUP': 'power_in'},
    'MB85RC64TA': {'SDA': 'bidirectional', 'SCL': 'input', 'WP': 'input', 'A0': 'input', 'A1': 'input', 'A2': 'input'},
    'ADS1115': {'SDA': 'bidirectional', 'SCL': 'input', 'ADDR': 'input', 'ALERT': 'open_collector',
                'AIN0': 'input', 'AIN1': 'input', 'AIN2': 'input', 'AIN3': 'input'},
    'USBLC6-2SC6': {'IO1': 'passive', 'IO2': 'passive', 'VBUS': 'passive', 'GND': 'passive'},
    'W25Q128JV': {'~CS': 'input', 'CLK': 'input', 'DI/IO0': 'bidirectional', 'DO/IO1': 'bidirectional',
                  '~WP/IO2': 'bidirectional', '~HOLD/IO3': 'bidirectional'},
    'CH343P': {'UD+': 'bidirectional', 'UD-': 'bidirectional', 'TXD': 'output', 'RXD': 'input', '~DTR': 'output', '~RTS': 'output',
               '~CTS': 'input', '~DSR': 'input', '~DCD': 'input', '~RI': 'input', '~ACT': 'output',
               'VBUS': 'input', 'VDD5': 'power_in', 'VIO': 'power_in', 'V3': 'power_out'},
    'CH390H': {'SCS': 'input', 'SCK': 'input', 'SDI': 'input', 'SDO': 'output', 'INT': 'output', 'RSTB': 'input', 'XI': 'input',
               'XO': 'output', 'EEDIO': 'bidirectional', 'EECK': 'output', 'EECS': 'output', 'WOL': 'output',
               'LED1SPD': 'output', 'LED2ACT': 'output', 'MDIRN': 'bidirectional', 'MDIRP': 'bidirectional',
               'MDITN': 'bidirectional', 'MDITP': 'bidirectional', 'RSVD': 'passive', 'VDDK': 'power_out'},
    'RP2350B': {'XIN': 'input', 'XOUT': 'output', 'RUN': 'input', 'SWCLK': 'input', 'VREG_LX': 'power_out', 'VREG_FB': 'input',
                'VREG_PGND': 'power_in'},
    'ESP32-P4': {'EN_DCDC': 'output', 'FB_DCDC': 'input', 'CSI_REXT': 'passive', 'DSI_REXT': 'passive'},
    'ESP32-S31': {'VREF_ADC': 'passive', 'VREF_TOUCH': 'passive', 'ANT': 'passive'},
}

GROUND = re.compile(r'^(A|D|P)?(GND|VSS)\w*$|^EP$|^PAD$')
SUPPLY = re.compile(r'^(A|D|IO|QSPI_IO)?V(DD|CC|IN|BAT|BUS)\w*$|^\w*_?[AV]VDD\w*$|^3V3$|^VCCA$|^USB_OTP_VDD$|^VIO$')
RESET = re.compile(r'^(EN|CHIP_PU|RESET|RUN)$')


def pin_type(symbol, pin, prefix='U'):
    """The type of the pin `pin` (its name) of the symbol named `symbol`; prefix is that of its references."""
    if prefix != 'U':
        return 'passive'  # resistors, capacitors, diodes, connectors, crystals, switches, transistors
    named = CHIPS.get(symbol, {})
    if pin in named:
        return named[pin]
    parts = pin.split('/')
    if pin == 'NC':
        return 'no_connect'
    if any(GROUND.match(part) for part in parts):
        return 'power_in'
    if any(SUPPLY.match(part) for part in parts):
        return 'power_in'
    if any(RESET.match(part) for part in parts):
        return 'input'
    if pin in ('LNA_IN', 'XTAL_P', 'XTAL_N') or pin.startswith('LNA_IN'):
        return 'passive'
    if re.match(r'^(I3[4-9]|SENSOR_\w+/I3\d)$', pin):
        return 'input'  # ESP32: GPIO34 to 39 are inputs only
    return 'bidirectional'  # GPIO and whatever a processor may drive either way
