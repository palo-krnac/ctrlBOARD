# ctrl32 eval

Five processor boards (ESP32-PICO, ESP32-S3, ESP32-S31, ESP32-P4, RP2350) in the Arduino Nano XL Link format – 43 × 23 mm, four
layers – and a common ctrl32 carrier board. Every board has Ethernet (CH390H), CAN, RS-485, FRAM, RTC, ADS1115 and a 6 – 60 V
supply.

![ctrl32 eval S3, placement](ctrl32-eval-s3-3d.png)

| File | Content |
|---|---|
| [SPECIFICATION.md](SPECIFICATION.md) | specification: header pins, GPIO assignment, parts, carrier board |
| `ctrl32-eval-s3.ctrlboard` | board S3: the schematic (96 parts, 86 nets) and all parts placed on the top side |
| [ctrl32-eval-s3-schema.svg](ctrl32-eval-s3-schema.svg) | schematic of board S3 |
| [ctrl32-eval-s3-bom.csv](ctrl32-eval-s3-bom.csv) | BOM |
| `ctrl32-eval-s3-3d.png`, `ctrl32-eval-s3-top.png` | pictures of the 3D view |
| `ctrl32-eval-pico.ctrlboard`, `-rp`, `-s31`, `-p4` | schematics of the other four boards (not placed), each with a picture `-schema.svg` and a BOM `-bom.csv` |
| `mcp/` | the scripts that drew the schematics and entered board S3 through MCP |

![Schematic of board S3](ctrl32-eval-s3-schema.svg)

State of board S3 (7 December 2026):

- the schematic is drawn with wires by blocks: supply, USB-C, processor with antenna and crystal, Ethernet, CAN, RS-485, I²C (RTC,
  FRAM, ADS1115, Qwiic) and headers; net labels join only the blocks
- after drawing, the script compares the nets the program read from the schematic with the intended circuit: all 86 agree
- the pins of all circuits are checked against the datasheets
- every part has a STEP 3D model except two solder jumpers, which are only pads. The RTC model is the package C7 of Micro Crystal
  (from the KiCad library), the Qwiic model is from JST
- footprints have a silkscreen, a body outline and a courtyard; the drivers, FRAM, buttons and jumpers are KiCad footprints
- the board is single-sided: all 96 parts are on top between the headers, the bottom carries only the pin headers. To make it fit,
  seven parts have a smaller package: the RS-485 driver THVD1420DRLR (SOT-583), ADS1115IRUGR (X2QFN-10), USBLC6-2P6 (SOT-666),
  the diodes PMEG6010CEJ (SOD-323F) and both crystals 2.0 × 1.6 mm. Resistors and capacitors stayed 0402
- the parts stand close: 0.075 mm around the pads and body of each, so at least 0.15 mm between neighbours. The pads do not touch
  and the 0.1 mm clearance rule holds, but courtyards overlap (the check reports 171 courtyard overlaps and 19 silkscreens over a
  pad); discuss it with the assembler
- a script does the placement: large parts have given places, the others look one by one for the place with the shortest
  connections to their pins. Small parts sit on a 0.425 mm grid, so they are in rows; references are not on the silkscreen (the
  board is too dense), only on the assembly drawing
- there are no tracks yet. At this density the autorouter connects 39 of 86 nets (195 of 278 connections) with rules of
  0.1/0.127 mm and a 0.4/0.2 mm via, so the unfinished result is not in the file
- to verify before production: the THVD1420 stands ±16 V on the bus (the original THVD2410 ±70 V), protected only by the TVS D11;
  the 40 MHz crystal needs the tolerance the ESP32-S3 asks for (±10 ppm), and the load capacitance of the 25 MHz crystal
  (C20885028) is not verified; ADS1115IRUGR has no LCSC number yet

## Schematics of the boards PICO, RP, S31 and P4 (7 December 2026)

The common blocks (supply, USB-C, Ethernet, CAN, RS-485, I²C, headers) are those of board S3; the surroundings of the processor
are new. The script compares the nets with the intended circuit after drawing, and they agree on all four (PICO 78 nets, RP 106,
S31 106, P4 104). Unused pins are marked "not connected".

| Board | Around the processor |
|---|---|
| PICO (ESP32-PICO-V3-02) | USB converter CH343P with two transistors for automatic programming, antenna, buttons; the crystal is in the package |
| RP (RP2350B) | 12 MHz crystal, flash W25Q128, 1.1 V core supply with a 3.3 µH inductor, module ESP32-C6-MINI-1U on the SPI shared with the CH390H |
| S31 (ESP32-S31NRV16) | 40 MHz crystal, flash W25Q128 on VDD_SPI, PSRAM from VDD_LDO_1P8, antenna, USB through 22 Ω resistors |
| P4 (ESP32-P4NRW32) | 40 MHz crystal, flash, 1.1 V core converter (TLV62569), outputs of the internal regulators for flash, PSRAM and MIPI |

Pin numbers: ESP32-PICO-V3-02, ESP32-S31 and ESP32-P4 from the datasheets and the Espressif KiCad library, RP2350B, CH343P,
W25Q128JV and TLV62569 from the KiCad symbol library.

To verify before the boards are drawn:

- **P4**: the feedback divider of the 1.1 V converter (100 kΩ / 120 kΩ), the connection of FB_DCDC and EN_DCDC and the voltages of
  VDDO_3/VDDO_4 follow the datasheet, not the Espressif reference schematic, which could not be opened. Pin 54 is VDD_HP_1 in the
  datasheet and not connected in the Espressif library; it is on 1.1 V
- **S31**: a new chip; the GPIO assignment to CAN, UART and SPI assumes that they can be chosen freely; the flash lines have no zero
  resistors, which Espressif recommends
- **RP**: whether the C6 module releases MISO when it is not selected (SPI shared with the CH390H); CAN runs through PIO (can2040)
- **PICO**: the chip is marked "not recommended for new designs" (NRND)
- packages: the flash is WSON 6 × 5 mm and the inductors 0402 for now; choose them by room and current when placing. The antenna
  matching and the load capacitors of the crystals must be found by measuring
- the GPIO assignment is in the scripts `pico.py`, `rp.py`, `s31.py` and `p4.py` (table `HD` for the headers, `gp` for the inner nets)

Scripts in `mcp/`: `python3 pico.py` (`rp.py`, `s31.py`, `p4.py`) draws the schematic of that board; `python3 s3draw.py` draws the
S3 schematic and builds the board, `python3 s3small.py` swaps seven parts for smaller packages (the folder with footprints and STEP
models in the variable `SMALL_PARTS`), `python3 s3place.py` places the parts. They need `ctrleda-cli` (variable `CTRLEDA_CLI`), the
libraries of the program (`CTRLEDA_LIBRARIES`), KiCad footprints (`KICAD_FOOTPRINTS`), KiCad packages3D models (`KICAD_3D`) and the
library KiCad-Library (`CTRL_LIBRARY`).

Values still to be found by measuring or computing: antenna matching (C17, L3, C18), load capacitors of the 40 MHz crystal (C19,
C20), the inductor L2.

The board has not been made yet and cannot be made in this state.
