#!/usr/bin/env python3
"""The example of a 5-port gigabit switch around the Realtek RTL8367RB, drawn through the MCP server.

Writes examples/inoswitch/rtl8367rb-5port.ctrlboard (schematic, and the parts parked below an empty
board outline to be placed by hand), its schematic as SVG and its bill of materials.

    python3 tools/realtek/rtl8367_switch_example.py build/qt/cli/ctrlboard-cli

The circuit, from the datasheet of the RTL8367RB (Tables 3, 8, 11, 37, 43, 50):
- 5 x WE 7499110124 (RJ45 with gigabit magnetics and two LEDs); the four pairs of each port straight to
  the PHY (100 ohm termination inside the chip); centre taps to GND through 100 nF.
- 25 MHz crystal (12 pF) with 2 x 18 pF; 2.49 kohm 1 % from MDIREF to GND.
- Management over MDC/MDIO (MII management): DIS_SPIS pulled up, SMI_SEL pulled down; EEPROM autoload
  and the 8051 off (DISAUTOLOAD and DIS_8051 pulled up); PHYs on (EN_PHY pulled up); loop detection on
  (DIS_LPD pulled down). Pin 40 to GND through 1 kohm, P1LED0 and P3LED0 through 4.7 kohm.
- LEDs: green on LED1, yellow on LED2 of every port; those pins pulled up, so they drive low (Table 7);
  470 ohm from +3V3 to each anode.
- +5 V from the upper board: SY8089 to +3V3 (AVDDH through a bead, DVDDIO), AP3441 to +1V0 (up to
  0.83 A: DVDDL; AVDDL and PLLVDDL through beads). Reset held low 47 ms after power by RC, and driven by the
  upper board (ESP32-C6) as well, with MDC, MDIO and the interrupt, over an 8-pin header.
"""
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIBS = ROOT / 'libraries' / 'ctrlLIBRARY'
OUT = ROOT / 'examples' / 'inoswitch'


class Mcp:
    def __init__(self, cli):
        env = dict(os.environ, CTRLBOARD_LIBRARIES='none')
        self.p = subprocess.Popen([cli, 'mcp'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, env=env)
        self.n = 0
        self.request('initialize', {'protocolVersion': '2024-11-05', 'capabilities': {}, 'clientInfo': {'name': 'example', 'version': '1'}})
        self.p.stdin.write(json.dumps({'jsonrpc': '2.0', 'method': 'notifications/initialized'}) + '\n')
        self.p.stdin.flush()

    def request(self, method, params):
        self.n += 1
        self.p.stdin.write(json.dumps({'jsonrpc': '2.0', 'id': self.n, 'method': method, 'params': params}) + '\n')
        self.p.stdin.flush()
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise SystemExit('the MCP server stopped')
            answer = json.loads(line)
            if answer.get('id') == self.n:
                return answer

    def __call__(self, tool, **args):
        answer = self.request('tools/call', {'name': tool, 'arguments': args})
        if 'error' in answer:
            raise SystemExit(f'{tool}: {answer["error"]}')
        result = answer['result']
        text = ''.join(c.get('text', '') for c in result.get('content', []))
        if result.get('isError'):
            raise SystemExit(f'{tool} {args}: {text}')
        return text


def main(cli):
    mcp = Mcp(cli)
    for name in ('fab_ETH_SW', 'fab_CON', 'fab_U', 'fab_X', 'fab_L', 'fab_R', 'fab_C', 'fabrika_lib'):
        mcp('library_open', path=str(LIBS / f'{name}.ctrllib'))
    mcp('board_new', width=100, height=70, layers=4, name='inoSWITCH RTL8367RB 5-port gigabit')
    mcp('sch_sheet', title='inoSWITCH RTL8367RB', paper='auto', company='inovaea',
        comments=['Lower board: switch and connectors; the upper board (power, ESP32-C6, PoE) plugs into J6'])

    nets = {}          # net -> pins

    def join(net, *pins):
        nets.setdefault(net, []).extend(pins)

    rtl = json.loads(mcp('symbol_list', filter='RTL8367RB', limit=1))['symbols'][0]
    by_name = {}
    for pin in rtl['pins']:
        by_name.setdefault(pin['name'], []).append(pin['number'])

    def u1(name):
        return [f'U1.{n}' for n in by_name[name]]

    # The ten units of the switch: the five ports in a column, the rest beside them.
    columns = {1: (0, 0), 2: (0, -75), 3: (0, -150), 4: (0, -225), 5: (0, -300),
               6: (210, -175), 7: (210, -260), 8: (210, 0), 9: (210, -80), 10: (460, 0)}
    for unit, (x, y) in columns.items():
        mcp('sch_place', symbol='RTL8367RB', reference='U1', unit=unit, x=x, y=y)

    def part(symbol, reference, x, y, value=None, footprint=None, rotation=0, fields=None):
        args = dict(symbol=symbol, reference=reference, x=x, y=y, rotation=rotation)
        if value:
            args['value'] = value
        if footprint:
            args['footprint'] = footprint
        if fields:
            args['fields'] = fields
        mcp('sch_place', **args)

    counter = {'R': 0, 'C': 0}

    def r(value, x, y, a, b, footprint='R_0402', fields=None):
        counter['R'] += 1
        ref = f'R{counter["R"]}'
        part('R', ref, x, y, value, footprint, fields=fields)
        join(a, f'{ref}.1')
        join(b, f'{ref}.2')
        return ref

    def c(value, x, y, a, b='GND', footprint='C_0402'):
        counter['C'] += 1
        ref = f'C{counter["C"]}'
        part('C', ref, x, y, value, footprint)
        join(a, f'{ref}.1')
        join(b, f'{ref}.2')
        return ref

    # The ports: each RJ45 beside its unit, the pairs by name, the LEDs from +3V3 through 470 ohm.
    led1 = ['P0LED1/LED_DA', 'P1LED1', 'P2LED1', 'P3LED1', 'P4LED1']
    led2 = ['P0LED2/EN_PHY', 'P1LED2/RESERVED', 'P2LED2/DIS_8051', 'P3LED2/RESERVED', 'P4LED2/DIS_SPIS']
    for port in range(5):
        y = -75 * port
        jack = f'J{port + 1}'
        part('WE_7499110124', jack, 85, y, fields={'mpn': '7499110124', 'manufacturer': 'Wurth Elektronik'})
        for pair, (plus, minus) in enumerate((('1', '2'), ('3', '4'), ('7', '8'), ('9', '10'))):
            letter = 'ABCD'[pair]
            join(f'P{port}_MDI{letter}_P', *u1(f'P{port}MDI{letter}P'), f'{jack}.{plus}')
            join(f'P{port}_MDI{letter}_N', *u1(f'P{port}MDI{letter}N'), f'{jack}.{minus}')
        c('100n', 125, y + 15, f'P{port}_CT1')
        c('100n', 135, y + 15, f'P{port}_CT2')
        join(f'P{port}_CT1', f'{jack}.5')
        join(f'P{port}_CT2', f'{jack}.6')
        r('470', 125, y - 15, '+3V3', f'P{port}_LEDG_A')
        r('470', 135, y - 15, '+3V3', f'P{port}_LEDY_A')
        join(f'P{port}_LEDG_A', f'{jack}.13')
        join(f'P{port}_LEDY_A', f'{jack}.11')
        join(f'P{port}_LINK', f'{jack}.14', *u1(led1[port]))
        join(f'P{port}_ACT', f'{jack}.12', *u1(led2[port]))
        join('SHIELD', f'{jack}.S1', f'{jack}.S2')
        # LED1 and LED2 pulled up: they drive low, and the straps on LED2 read 1.
        r('4.7k', 150, y + 15, '+3V3', f'P{port}_LINK')
        r('4.7k', 160, y + 15, '+3V3', f'P{port}_ACT')
    # The shield to ground through 1 nF / 2 kV and 1 Mohm.
    c('1n 2kV', 150, -15, 'SHIELD', footprint='C_1206')
    r('1M', 160, -15, 'SHIELD', 'GND', footprint='R_0805')

    # The straps that are not LEDs in use.
    sx, sy = 300, 0
    r('4.7k', sx, sy, 'SMI_SEL', 'GND')                 # MII management on MDC/MDIO
    join('SMI_SEL', *u1('P0LED0/LED_CK/SMI_SEL'))
    r('4.7k', sx + 12, sy, 'P1LED0', 'GND')             # must be pulled low
    join('P1LED0', *u1('P1LED0/RESERVED'))
    r('4.7k', sx + 24, sy, 'P3LED0', 'GND')             # must be pulled low
    join('P3LED0', *u1('P3LED0/RESERVED'))
    r('4.7k', sx + 36, sy, '+3V3', 'DISAUTOLOAD')       # no EEPROM to load
    join('DISAUTOLOAD', *u1('P2LED0/DISAUTOLOAD'))
    r('4.7k', sx + 48, sy, 'DIS_LPD', 'GND')            # loop detection on
    join('DIS_LPD', *u1('DIS_LPD/BUZZER'))
    r('1k', sx + 60, sy, 'E2_CRS', 'GND')               # pin 40: 1 kohm to GND
    join('E2_CRS', *u1('E2_CRS/M2M_CRS/RESERVED'))
    mcp('sch_text', text='Straps read at reset: MII management,', x=sx - 4, y=sy + 16, size=1.6)
    mcp('sch_text', text='no EEPROM, no 8051, PHYs on', x=sx - 4, y=sy + 13, size=1.6)

    # System: crystal, reference resistor, reset, management to the header.
    part('Q25Mhz', 'Y1', 310, -60, value='25MHz 12pF')
    join('XTALI', 'Y1.1', *u1('XTALI'))
    join('XTALO', 'Y1.3', *u1('XTALO'))
    join('GND', 'Y1.2', 'Y1.4')
    c('18p', 300, -75, 'XTALI')
    c('18p', 320, -75, 'XTALO')
    r('2.49k 1%', 340, -60, 'MDIREF', 'GND', fields={'tolerance': '1%'})
    join('MDIREF', *u1('MDIREF'))
    r('10k', 355, -60, '+3V3', 'NRESET')
    c('4.7u', 367, -60, 'NRESET', footprint='C_0603')
    join('NRESET', *u1('nRESET'))
    r('4.7k', 380, -60, '+3V3', 'MDIO')
    join('MDC', *u1('SPIS_CK/SCK/MMD_MDC'))
    join('MDIO', *u1('SPIS_DI/SDA/MMD_MDIO'))
    join('INT', *u1('INTERRUPT'))
    part('61900811121', 'J6', 330, -110, value='to the upper board', fields={'mpn': '61900811121', 'manufacturer': 'Wurth Elektronik'})
    join('+5V', 'J6.1', 'J6.2')
    join('GND', 'J6.3', 'J6.4')
    join('MDC', 'J6.5')
    join('MDIO', 'J6.6')
    join('NRESET', 'J6.7')
    join('INT', 'J6.8')
    mcp('sch_text', text='J6: 1-2 +5V, 3-4 GND, 5 MDC, 6 MDIO, 7 nRESET (open drain from the ESP32-C6), 8 INT', x=300, y=-125, size=1.6)

    # Power: +5V -> +3V3 (SY8089) and +1V0 (AP3441), beads to the analogue and PLL supplies.
    px, py = 560, 0
    part('SY8089AAAC', 'U2', px, py, fields={'mpn': 'SY8089AAAC', 'manufacturer': 'Silergy'})
    join('+5V', 'U2.4', 'U2.1')
    join('GND', 'U2.2')
    join('SW3V3', 'U2.3')
    join('FB3V3', 'U2.5')
    part('L', 'L1', px + 20, py, value='2.2u', footprint='L_Changjiang_FXL0630')
    join('SW3V3', 'L1.1')
    join('+3V3', 'L1.2')
    c('10u', px - 30, py, '+5V', footprint='C_0805')
    c('22u', px + 35, py, '+3V3', footprint='C_0805')
    r('100k', px + 47, py, '+3V3', 'FB3V3')             # 0.6 V x (1 + 100 / 22.1) = 3.31 V
    r('22.1k 1%', px + 59, py, 'FB3V3', 'GND')
    part('AP3441SHE-7B', 'U3', px, py - 40, fields={'mpn': 'AP3441SHE-7B', 'manufacturer': 'Diodes Incorporated'})
    join('+5V', 'U3.3', 'U3.7')
    join('GND', 'U3.4', 'U3.8', 'U3.9')
    join('SW1V0', 'U3.6')
    join('FB1V0', 'U3.1')
    mcp('sch_no_connect', pins=['U3.2', 'U3.5'])
    part('L', 'L2', px + 20, py - 40, value='1u', footprint='L_Changjiang_FXL0630')
    join('SW1V0', 'L2.1')
    join('+1V0', 'L2.2')
    c('10u', px - 30, py - 40, '+5V', footprint='C_0805')
    c('22u', px + 35, py - 40, '+1V0', footprint='C_0805')
    c('22u', px + 47, py - 40, '+1V0', footprint='C_0805')
    r('20k 1%', px + 59, py - 40, '+1V0', 'FB1V0')      # 0.6 V x (1 + 20 / 30) = 1.00 V
    r('30k 1%', px + 71, py - 40, 'FB1V0', 'GND')
    for ref, source, target, x in (('FB1', '+3V3', 'AVDDH', px - 20), ('FB2', '+1V0', 'AVDDL', px + 15), ('FB3', '+1V0', 'PLLVDDL', px + 50)):
        part('BLM15PX600SN1B', ref, x, py - 80)
        join(source, f'{ref}.1')
        join(target, f'{ref}.2')

    # The supply pins of the chip, a 100 nF at each, and bulk on every rail.
    supplies = {'AVDDH': ['AVDDH'], '+3V3': ['DVDDIO', 'DVDDIO_0', 'DVDDIO_1', 'DVDDIO_2'], '+1V0': ['DVDDL'],
                'AVDDL': ['AVDDL'], 'PLLVDDL': ['PLLVDDL0', 'PLLVDDL1'], 'GND': ['AGND', 'GND', 'PLLGND0']}
    row = py - 110
    for net, names in supplies.items():
        pins = [p for name in names for p in u1(name)]
        join(net, *pins)
        if net == 'GND':
            continue
        x = px - 30
        for _ in pins:
            c('100n', x, row, net)
            x += 10
        c('10u', x, row, net, footprint='C_0805')
        mcp('sch_text', text=f'{net}: 100 nF at each pin, 10 uF', x=px - 34, y=row + 12, size=1.6)
        row -= 25

    # Everything left open on purpose: the extension ports, test and reserved pins, SPI slave, LED0 of port 4.
    used = {p for pins in nets.values() for p in pins}
    open_pins = [f'U1.{p["number"]}' for p in rtl['pins'] if f'U1.{p["number"]}' not in used]
    for net, pins in nets.items():
        mcp('sch_connect', net=net, pins=pins)
    mcp('sch_no_connect', pins=open_pins)

    info = json.loads(mcp('sch_info'))
    problems = info.get('problems', [])
    mcp('sch_to_board')
    OUT.mkdir(parents=True, exist_ok=True)
    mcp('board_save', path=str(OUT / 'rtl8367rb-5port.ctrlboard'))
    mcp('render_schematic_svg', path=str(OUT / 'rtl8367rb-5port-schema.svg'))
    mcp('export_bom', path=str(OUT / 'rtl8367rb-5port-bom.csv'))
    print('parts:', len(info.get('parts', [])), 'nets:', len(nets), 'left open:', len(open_pins))
    for problem in problems:
        print('problem:', problem)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
