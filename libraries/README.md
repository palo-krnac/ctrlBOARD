# ctrlEDA libraries

Only a few libraries come with the program, to keep it small. Larger libraries of manufacturers are **library packs**, downloaded and installed apart.

Every part carries fields: manufacturer, order number, link to the datasheet, parameters, licence, source. Fields can be added and changed.

## With the program

The program reads all `.ctrllib` files of the folder `libraries` beside it (or of the folder in the variable `CTRLEDA_LIBRARIES`).

| Library | Content | Licence |
| --- | --- | --- |
| basic (in the program, no file) | chip parts 0402 to 2512, SOT, SOIC, TSSOP, QFN, pin headers, mounting holes, a test point; symbols R, C, L, D, LED, GND, supply, connectors | CC0-1.0, own work of ctrlEDA |
| `Basic/` | the footprints of the basic library with 3D models from the KiCad library | models CC-BY-SA 4.0 with the design exception, see `Basic/LICENSE_KiCad_models.md` |
| `ctrlLIBRARY/` | the author's own library: 809 footprints and 1,156 symbols by kind (`fab_C`, `fab_CON`, `fab_ESP`, `fab_U`, `fab_WE`, `fab_ENCLOSURE`...), 665 footprints with a 3D model; `fab_IPM` – IPM power modules (Fuji Electric Small IPM X: 23 types, 4 packages; Mitsubishi DIPIPM: 77 types, 7 packages; with the manufacturers' 3D models; Silan: 104 types, 16 packages, some with generated 3D models); `fab_EPC` – eGaN transistors and ePower Stage of EPC (123 parts, 60 footprints, 3D and SPICE models of EPC); `fab_GaN_DRV` – GaN transistor drivers (TI LMG1210, onsemi NCP51810, ST STDRIVEG600) with footprints after the datasheets | see the note below the table |
| `ctrlLIBRARY/oh_*` | parts of the open projects in `examples/` that other libraries do not have – footprints, symbols and 3D models: `oh_STMBL` (servo drive STMBL: 43 footprints, 23 with 3D, 32 symbols), `oh_OpenDrone` (OpenESC-20x20, OpenESC-30x30, OpenFC-Lite: 42/38/36), `oh_VESC` (VESC 4.12: 23/18/20), `oh_HADES` (HADES FCS: 33/22/28). The 3D models are those of the projects and original models of KiCad 10, no placeholder blocks. Made by `tools/oh/oh_libraries.py`. | licence of the original project (field `license` of every part): STMBL GPL-3.0, OpenDrone CERN-OHL-S-2.0, VESC CC-BY-SA-4.0, HADES BSD-3-Clause; standard KiCad 3D models CC-BY-SA 4.0 with the design exception (`Basic/LICENSE_KiCad_models.md`) |
| `ctrlLIBRARY/fab_STM32_*` | STM32 microcontrollers from the KiCad 10 libraries: 2,820 symbols in a library for every series (`fab_STM32_C0`, `F0`, `F1`, `F2`, `F3`, `F4`, `F7`, `G0`, `G4`, `H5`, `H7`, `L0`, `L1`, `L4`, `L5`, `MP1`, `U0`, `U5`, `WB`, `WL`) and 117 footprints (LQFP, QFN, BGA, WLCSP…) in `fab_STM32_packages`, all with a 3D model – the original of KiCad, or, where KiCad has none (BGA, WLCSP of ST), one from the dimensions of the package and its pads. Made by `tools/stm32/stm32_libraries.py`. | CC-BY-SA 4.0 with the design exception (KiCad libraries) |
| `ctrlLIBRARY/fab_NXP_MCX` | NXP MCX microcontrollers: MCX N947, N946, N547, N546, N537, N536, N527, N526, N247 and their T types (N557T and N556T too) in VFBGA184 9×9 mm and HLQFP100 (…VKLT), MCX N236, N235 (VFBGA184, HLQFP100), MCX A345, A346, A355, A356, A365, A366 (WFBGA169 7×7 mm, LQFP144, LQFP100, LQFP64) and MCX A153, A152, A143, A142 (HVQFN32, HVQFN48, LQFP64) – 78 own symbols drawn from the pin tables of the NXP datasheets, pin names with ALT and analogue functions, in units (ports P0 … P5, system/USB/analogue, supply), MCX A15x in one unit; footprints with a 3D model. Missing: WLCSP123 and HDQFP172 of the MCX N series and the footprint HVQFN32 (SOT617-29), which wait for NXP drawings. Made by `tools/nxp/mcx_pinouts.py` and `tools/nxp/mcx_libraries.py`. | symbols and the footprints BGA184 and WFBGA169 ctrlEDA (GPL-3.0); KiCad footprints and models CC-BY-SA 4.0 with the design exception |
| `ctrlLIBRARY/fab_ETH_SW` | Ethernet switch controllers: Realtek RTL8367RB-CG (5+2 ports 10/100/1000, 5 PHY) – a symbol in 10 units from the pin table of the datasheet, the footprint LQFP-128 E-PAD 14 × 14 mm with a bottom pad and vias, a 3D model from dimensions. Made by `tools/realtek/rtl8367_library.py`. | ctrlEDA (GPL-3.0), drawn after the Realtek datasheet |
| `Enclosures/Hammond_1551V` | vented Hammond 1551V enclosures: 7 sizes (1551V1 to V4, V11 to V13) in black, grey and white, 21 symbols and 21 footprints. The footprint carries on Edge.Cuts the largest board that fits, holes for #2 self-tapping screws and the manufacturer's original 3D model (base and cover). Made by `tools/hammond/hammond_library.py`. | symbols and footprints ctrlEDA (GPL-3.0) after the drawings; the 3D models are the property of Hammond Manufacturing ("All rights reserved"), see the note below the table |
| `Enclosures/apra_Rail_DB` | DIN-rail enclosures apra Rail DB: 7 widths (1, 2, 3, 4, 6, 9 and 12 modules) in 8 versions (closed or open for a front panel, vented, for terminals), 56 footprints and 56 symbols, and 14 symbols of front panels. Every enclosure has 10 places for boards (PCB1 to PCB6 of the catalogue). The places of the boards and screw holes are read from the original models. Made by `tools/apra/rail_library.py`. | dimensions from the apra-norm catalogue, ctrlEDA (GPL-3.0); the 3D models are originals © apra-norm Elektromechanik GmbH. Where there is no original, the model is simplified and the field `license` says so |
| `Espressif/` | Espressif modules, chips and development boards with 3D models | CC-BY-SA 4.0 with the design exception, see `Espressif/LICENSE.md` |

**ctrlLIBRARY** is a working library collected in the author's projects and converted from the KiCad format. It also holds parts and 3D models taken from manufacturers (for example Würth Elektronik in `fab_WE` and `fab_CON`, Espressif in `fab_ESP`), which remain the property of the manufacturers and stay under their licence terms. The licence and source fields of single parts are not filled in yet. `fab_EPC` holds footprints, symbols, 3D models and SPICE models of EPC (Efficient Power Conversion) from its Altium and KiCad libraries and the page Device Models; EPC reserves the copyright and its site gives no express permission to pass them on. `fab_GaN_DRV` holds the PSpice model of the LMG1210 by Texas Instruments (SNOM677), which remains the property of TI ("all rights reserved"). `Enclosures/Hammond_1551V` holds 3D models from hammfg.com, which remain the property of Hammond Manufacturing; its site gives no express permission to pass them on, and the GPL does not apply to them.

## Library packs

| Pack | Content | Licence |
| --- | --- | --- |
| Würth Elektronik | parts of Würth Elektronik by kind (capacitors, inductors, connectors, LEDs, transformers...) with 3D models | licence terms of Würth Elektronik eiSos, the file `License_Terms_WE_KiCad_library.pdf` in the pack |

Install a pack in the program: **File → Library Packs…** The program reads the list of packs from the repository [ctrlEDA_library](https://github.com/ctrlEDA/ctrlEDA_library), downloads the files, checks them with SHA-256 and puts them into a subfolder of the folder of your libraries; the libraries are read at once. The same window updates and removes a pack.

The packs are made by the workflow "Packs" in GitHub Actions of the repository ctrlEDA_library from the manufacturer's KiCad library. The workflow "Library packs" of this repository makes the same pack as a zip and a Windows installer for installing by hand.

File → My Libraries Folder opens the folder of your libraries. The installed packs are there, and your own library `own.ctrllib`.

## 3D models

The models of a library are in the file `.ctrlmodels` beside its `.ctrllib`. The file is compact, and a model is read from it only when the part is placed on the board, so a library with thousands of parts does not slow the start. A board carries the models it uses and opens without the library.

## Origin and changes

The Espressif and Würth Elektronik libraries are **not the original files of the manufacturers**. They are converted from their KiCad libraries to the format of ctrlEDA with `ctrleda-cli convert-kicad`:

- Espressif: https://github.com/espressif/kicad-libraries
- Würth Elektronik: https://github.com/WurthElektronik/KiCad-Library — the original models were provided by Würth Elektronik eiSos GmbH & Co. KG and remain its property.

The conversion takes over pins and pads, the drawing of symbols, the parameters of parts and the 3D models of the STEP files (turned into triangles). The silkscreen of footprints is not taken over. Every converted part has a note in the field `modified` that it is a converted, not the original model, and the licence and source in the fields `license` and `source`.

Verify the data against the datasheet of the manufacturer. The libraries come without any warranty.

## Making them again

`ctrleda-cli` built with Open CASCADE is needed.

```
tools/import_vendor_libraries.sh <ctrleda-cli> espressif <folder espressif/kicad-libraries> libraries/Espressif
tools/import_vendor_libraries.sh <ctrleda-cli> wurth <folder WurthElektronik/KiCad-Library> <output folder of the pack>
ctrleda-cli basic-models <folder with STEP files of kicad-packages3D> -o libraries/Basic/Basic_3D.ctrllib
```
