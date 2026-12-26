# inoSWITCH – a 5-port gigabit switch with the RTL8367RB

The lower board of a DIN-rail switch: the switch and the connectors. The upper board (supply up to 48 V, ESP32-C6, PoE)
connects through J6.

| File | What it is |
|---|---|
| `rtl8367rb-5port.ctrlboard` | the schematic, and the parts laid out below an empty 100 × 70 mm outline, 4 layers |
| `rtl8367rb-5port-schema.svg` | a picture of the schematic |
| `rtl8367rb-5port-bom.csv` | the BOM |

It is drawn by `tools/realtek/rtl8367_switch_example.py` through the MCP server of ctrlEDA:

    python3 tools/realtek/rtl8367_switch_example.py build/qt/cli/ctrleda-cli

## Circuit (after the RTL8367RB datasheet, tables 3, 8, 11, 37, 43, 50)

- **Ports:** 5 × WE 7499110124 (RJ45 with gigabit magnetics and two LEDs). The four pairs of each port go straight to the PHY
  (the 100 Ω termination is in the chip), centre taps through 100 nF to GND, the shield through 1 nF / 2 kV and 1 MΩ to GND.
- **Clock:** a 25 MHz crystal (12 pF) with 2 × 18 pF; MDIREF 2.49 kΩ 1 % to GND.
- **Control:** MDC/MDIO (MII management) and an interrupt to the upper board. DIS_SPIS high, SMI_SEL low; no EEPROM and no
  8051 (DISAUTOLOAD and DIS_8051 high); PHY on (EN_PHY high); loop detection on (DIS_LPD low). Pin 40 through 1 kΩ, P1LED0 and
  P3LED0 through 4.7 kΩ to GND.
- **LEDs:** green on LED1, yellow on LED2 of each port; these pins are pulled high, so they switch to ground (table 7);
  470 Ω from +3V3 to the anode.
- **Supply:** +5 V from the upper board; SY8089 to +3V3 (AVDDH through a ferrite bead, DVDDIO), AP3441 to +1V0 (up to 0.83 A:
  DVDDL; AVDDL and PLLVDDL through beads). 100 nF at every supply pin, 10 µF on every branch.
- **Reset:** RC 10 kΩ / 4.7 µF (47 ms; the datasheet asks for at least 10 ms after the voltages settle) and also from the
  upper board through J6 (open collector of the ESP32-C6).

J6: 1–2 +5V, 3–4 GND, 5 MDC, 6 MDIO, 7 nRESET, 8 INT.

The board is not placed and routed yet: the parts lie below the outline.
