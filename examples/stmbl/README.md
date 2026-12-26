# STMBL – a servo drive

[STMBL](https://github.com/rene-dev/stmbl) is an open servo drive for rebuilding CNC machines and robots: industrial AC and DC
servo motors up to 320 V and 1–2 kW, STM32F4 (control) and STM32F3 (power stage), feedback from a resolver, an encoder or
Sin/Cos. Both boards are brought over from KiCad with `ctrleda-cli import-kicad`: the schematic with all its sheets and the
board. The 3D models come from the libraries of ctrlEDA, including `oh_STMBL`, which holds the parts of the project that other
libraries did not have (4.0: 386 parts with a model, 47 without – logos, test points, jumpers and footprints that have none).

| File | Source | KiCad format | Schematic | Board |
|---|---|---|---|---|
| `stmbl-4.0.ctrlboard` | [rene-dev/stmbl](https://github.com/rene-dev/stmbl), `hw/kicad/v4.0`, commit 9590cb3 (2022-03-22) | KiCad 5 (.sch + cache .lib) | 14 sheets, 650 parts | 433 footprints, 2 layers |
| `stmbl-5.0-jstjst.ctrlboard` | the fork [jstjst/stmbl](https://github.com/jstjst/stmbl), `hw/kicad/v5.0`, commit 6944ced (2025-01-07) | KiCad 6+ | 14 sheets | 435 footprints, 2 layers |

Check of the transfer: all pins of the parts of the schematic (4.0: 1173, 5.0: 1207) are on the same net as on the board.

![STMBL 4.0](stmbl-4.0.jpg)
![STMBL 5.0 (jstjst)](stmbl-5.0-jstjst.jpg)

## Licence

STMBL is under GNU GPL v3 ([LICENSE-GPL-3.0.txt](LICENSE-GPL-3.0.txt)), and so is the jstjst fork. The files here are the same
designs, only converted to the format of ctrlEDA (13 December 2026). On 16 December 2026 the keepout areas were completed with
what the KiCad source file really forbids (some let tracks through).
