# Drones – motor controllers (ESC) and flight controllers (FC)

Well-known open designs of drone electronics, brought over from KiCad with `ctrleda-cli import-kicad`: the schematic with all
its sheets and the board. The 3D models come from the libraries of ctrlEDA, including `oh_OpenDrone`, `oh_VESC` and
`oh_HADES`, which hold the parts of these projects that other libraries did not have, with the projects' own 3D models and
original models of KiCad 10 (also for footprints under another name with the same pads as a standard KiCad footprint).
Without a model are logos, test points and pads, jumpers, the outline, and parts that have no original model (such as Molex
PicoBlade 53048 and Vishay WSLP2726).

## Motor controllers (ESC)

| File | What it is | Source | Licence |
|---|---|---|---|
| `openesc-20x20.ctrlboard` | OpenESC-20x20: 4-in-1 ESC for FPV drones, 20 × 20 mm, 2–6S, four AT32F421 (AM32 firmware), 6 layers; OSHWA certified (BE000028) | [incutec-hw/OpenESC_20X20](https://github.com/incutec-hw/OpenESC_20X20), commit 8232306 | CERN-OHL-S-2.0 |
| `openesc-30x30.ctrlboard` | OpenESC-30x30: the same with a 30.5 × 30.5 mm pattern | [incutec-hw/OpenESC-30x30](https://github.com/incutec-hw/OpenESC-30x30), commit d2d3953 | CERN-OHL-S-2.0 |
| `vesc-4.12.ctrlboard` | VESC 4.12 by Benjamin Vedder, the best known open BLDC motor controller (STM32F4, DRV8302), KiCad 4 | [vedderb/bldc-hardware](https://github.com/vedderb/bldc-hardware), commit f1c6501 | CC BY-SA 4.0 |

## Flight controllers (FC)

| File | What it is | Source | Licence |
|---|---|---|---|
| `openfc-lite.ctrlboard` | OpenFC-Lite: a Betaflight flight controller with the RP2354B, 30.5 × 30.5 mm, 3–6S, microSD, analogue OSD; OSHWA certified (BE000026) | [incutec-hw/OpenFC-Lite](https://github.com/incutec-hw/OpenFC-Lite), commit 34d0526 | CERN-OHL-S-2.0 |
| `hades.ctrlboard` | HADES FCS by Philip Salmony: two STM32 processors (flight control and navigation), sensors, KiCad 5 | [pms67/HadesFCS](https://github.com/pms67/HadesFCS), `Hardware/Hades`, commit ad6935d | BSD 3-Clause |

Check of the transfer: in none of the five is a pin of the schematic on another net than on the board (OpenESC-20x20: 540,
OpenESC-30x30: 546, VESC: 374, OpenFC-Lite: 414, HADES: 543 pins on the same net). A few parts of the schematic are missing on
the board in the original projects already (VESC 3 pins, OpenFC-Lite 2, in HADES the connectors FCC1, NAVC1, SWD1, SWD2…);
the cache library of HADES has no symbol TMP100, so that sensor is missing in the schematic.

![OpenESC-20x20](openesc-20x20.jpg)
![OpenESC-30x30](openesc-30x30.jpg)
![VESC 4.12](vesc-4.12.jpg)
![OpenFC-Lite](openfc-lite.jpg)
![HADES](hades.jpg)

## Licences

- OpenESC-20x20, OpenESC-30x30, OpenFC-Lite: © incutec / OpenDrone, CERN Open Hardware Licence v2 – Strongly Reciprocal
  ([LICENSE-CERN-OHL-S-2.0.txt](LICENSE-CERN-OHL-S-2.0.txt)). Source: the links in the tables above.
- VESC 4.12: © Benjamin Vedder, Creative Commons Attribution-ShareAlike 4.0 International
  (https://creativecommons.org/licenses/by-sa/4.0/).
- HADES FCS: © 2019 Philip Salmony, BSD 3-Clause ([LICENSE-HADES-BSD-3-Clause.txt](LICENSE-HADES-BSD-3-Clause.txt)).

Changes from the source: the designs are only converted to the format of ctrlEDA (13 December 2026) and given 3D models from
its libraries; the design itself (schematic, pads, tracks) is unchanged. On 16 December 2026 the keepout areas were completed
with what the KiCad source file really forbids (in these designs only copper pours).
