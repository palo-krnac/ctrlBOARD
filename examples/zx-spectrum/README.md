# ZX Spectrum

## The original Issue Two board (1982)

`zx-spectrum-issue-2.ctrlboard` is the board of the Sinclair ZX Spectrum 48K, "ISSUE TWO": 213.9 x 130.5 mm, 206 footprints in
their original places, the silkscreen with the logo and the contacts of the bus. V. Messina redrew it in KiCad
([efa/ZXSpectrumDocs](https://github.com/efa/ZXSpectrumDocs), commit 51f32f3); the script
[tools/zx/issue2_example.py](../../tools/zx/issue2_example.py) brings it over to ctrlEDA.

![ZX Spectrum Issue Two](zx-spectrum-issue-2.jpg)

- **It has no tracks and no schematic**, and neither has the source: it is the placement of the parts and the silkscreen, not
  something to manufacture from.
- **References** are filled in where the service papers give them: IC1 ULA, IC2 Z80A, IC3 and IC4 74LS157, IC5 ROM, IC6 to
  IC13 4116, IC14 LM1889N, IC15 to IC22 4532, TR3 ZTX313, TR4 ZTX650, TR5 ZTX213, the regulator 7805. Other values are missing.
- **3D models:** 195 parts have one, from the libraries of KiCad 10; some only come near the original part (modulator, coil,
  sockets).
- **The rule check** reports the bus contacts at the edge (where they belong), parts standing close together and places where
  two footprints share the same holes.

Licence: GNU GPL v2 ([LICENSE-GPL-2.0.txt](LICENSE-GPL-2.0.txt)), © 2026 V. Messina. Sinclair and ZX Spectrum are trademarks of
their owners.

## Sizif-512, a modern clone

[Sizif-512](https://github.com/UzixLS/zx-sizif-512) by Eugene Lozovoy is a clone of the ZX Spectrum on a 213 x 65 mm board for
the original 48K case with the rubber keyboard: a real Z80 processor, 512 KB of RAM, AY-3-8910 sound and the logic in an Altera
EPM1270 CPLD (modes Spectrum 48, 128, +3e and Pentagon), a microSD card, PAL and RGB video, the connector of the original bus.

`sizif-512.ctrlboard` is revision E1 (commit 799039d, 29 November 2026), brought over from KiCad 6 by
[tools/zx/sizif_example.py](../../tools/zx/sizif_example.py).

![Sizif-512](sizif-512.jpg)

- **Transfer:** 193 footprints, 2 layers, 4,491 tracks, 538 vias, a schematic with 329 symbols. 947 pins of the schematic are
  on the same net as on the board, none on another; 6 pins of the schematic are not on the board.
- **3D models:** 159 parts have original models of KiCad 10. Without one are holes, logos and test points, and parts with no
  model in KiCad or in the project: TO-92S transistors, jack, mini-DIN and RCA connectors, the card holder J16, the trimmers
  RV1 and C43, the coil L1.
- **The rule check** reports 7 errors and 6 warnings that the original design has already: narrow rings on the pads of U1
  (0.087 mm), overlapping holes of connectors in the same place (J9 with J10, J16 with the mounting hole H4) and parts standing
  close together. What the author marked as checked in KiCad is marked here too. Pin 2 and the heat sink of the regulator U2
  are joined by the part itself.
- **The firmware** (CPLD, ROM) is in the original project, not here.

Licence: the design is under the MIT licence, © 2020 Eugene Lozovoy ([LICENSE-MIT.txt](LICENSE-MIT.txt)). The file is the same
design converted to the format of ctrlEDA. The 3D models are from the libraries of KiCad: CC-BY-SA 4.0 with the design
exception.
