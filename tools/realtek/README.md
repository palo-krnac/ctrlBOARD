# fab_ETH_SW – Ethernet switch controllers

`rtl8367_library.py` draws the footprint (a KiCad .kicad_mod converted by `ctrleda-cli convert-kicad`), a simple 3D model
(through `tools/ipm/gen3d`, its path in `EPC_GEN3D`) and the symbol:

    EPC_GEN3D=/path/gen3d python3 tools/realtek/rtl8367_library.py build/qt/cli/ctrleda-cli

| Part | Manufacturer | Package | Source |
|---|---|---|---|
| RTL8367RB-CG | Realtek | LQFP-128 E-PAD 14 × 14 mm, pitch 0.4 mm, pad 5.5 × 5.5 mm (GND, pin 129) | RTL8367RB datasheet Rev. 1.0 (9 June 2011): table 1 (pins), chapter 13 (dimensions), tables 11, 37 |

- The symbol has 10 units: 5 PHY ports (MDI pairs), 2 extension ports (RGMII/MII), LED and configuration pins, system and
  management (crystal, reset, SPI/SMI, interrupt, reserved), supply.
- Pin 118 is PLLGND0 in table 1 and PLLVDDL0 in table 13; table 1 is used (pin 116 is PLLVDDL0). Verify it against the Realtek
  reference schematic.
- Pin pads as LQFP-128_14x14mm_P0.4mm of KiCad (1.525 × 0.25 mm, centre 7.6625 mm from the middle), the bottom pad 5.5 mm with
  16 vias of 0.3 mm, paste 0.6 mm smaller all around.
- Supply (table 37): AVDDH and DVDDIO 3.3 V; DVDDIO_1 and DVDDIO_2 3.3 V or 2.5 V; DVDDL, AVDDL, PLLVDDL 1.0 V. Crystal
  25 MHz ±50 ppm; MDIREF 2.49 kΩ 1 % to GND; RTT1, RTT2, ATESTCK0 and RESERVED 35, 37, 38 not connected; pin 40 through 1 kΩ
  and P1LED0 (82), P3LED0 (77) through 4.7 kΩ to GND (tables 3, 8).
