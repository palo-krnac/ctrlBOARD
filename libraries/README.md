# ctrlEDA libraries

Only a few libraries come with the program, to keep it small. Larger libraries of manufacturers are **library packs**, downloaded and installed apart.

Every part carries fields: manufacturer, order number, link to the datasheet, parameters, licence, source. Fields can be added and changed.

## With the program

The program reads all `.ctrllib` files of the folder `libraries` beside it (or of the folder in the variable `CTRLEDA_LIBRARIES`).

| Library | Content | Licence |
| --- | --- | --- |
| basic (in the program, no file) | chip parts 0402 to 2512, SOT, SOIC, TSSOP, QFN, pin headers, mounting holes, a test point; symbols R, C, L, D, LED, GND, supply, connectors | CC0-1.0, own work of ctrlEDA |
| `Basic/` | the footprints of the basic library with 3D models from the KiCad library | models CC-BY-SA 4.0 with the design exception, see `Basic/LICENSE_KiCad_models.md` |
| `ctrlLIBRARY/` | the repository [ctrlEDA_library](https://github.com/ctrlEDA/ctrlEDA_library): over a hundred libraries named by kind as in KiCad (`STM32_MCU_F4`, `NXP_MCU_MCX_N`, `Regulator_Switching`, `Interface_CAN`, `Connector_USB`, `Package_SO`…) in packs: common parts, STM32, NXP MCX, power modules, GaN, open hardware projects, a selection of Würth Elektronik | of each pack, in its folder; see the README of that repository |
| `Espressif/` | Espressif modules, chips and development boards with 3D models | CC-BY-SA 4.0 with the design exception, see `Espressif/LICENSE.md` |

`ctrlLIBRARY` is a git submodule: `git clone --recurse-submodules`, or `git submodule update --init` in a clone that lacks them. It also holds parts and 3D models of manufacturers, which remain their property and stay under their licence terms; the licence files in the packs say which.

Enclosures do not come with the program. A library of enclosures (`.ctrllib` with its `.ctrlmodels`) put into the folder of your own libraries is read like any other, and **3D → Save the Enclosure with Its Connectors…** makes one.

## Library packs

| Pack | Content | Licence |
| --- | --- | --- |
| Würth Elektronik | parts of Würth Elektronik by kind (capacitors, inductors, connectors, LEDs, transformers...) with 3D models | licence terms of Würth Elektronik eiSos, the file `License_Terms_WE_KiCad_library.pdf` in the pack |
| the packs of `ctrlLIBRARY` | the newest state of what came with the program | see above |

Install a pack in the program: **File → Library Packs…** The program reads the list of packs from the repository [ctrlEDA_library](https://github.com/ctrlEDA/ctrlEDA_library), downloads the files, checks them with SHA-256 and puts them into a subfolder of the folder of your libraries; the libraries are read at once. The same window updates and removes a pack. It searches for a part in all packs, also in those not installed.

**Sources of your own** (the button Sources…): the address of another `index.json`, or a folder on the disk. A folder may be a copy of a repository of packs (`index.json` and `packs/<id>/`), or simply folders with `.ctrllib` and `.ctrlmodels`. Beside `index.json` lies `parts.json` with what the packs hold; `tools/make_parts.py` of ctrlEDA_library makes it.

The packs are made by the workflow "Packs" in GitHub Actions of the repository ctrlEDA_library from the manufacturer's KiCad library; the other packs lie there in the folder `packs`.  The workflow "Library packs" of this repository makes the same pack as a zip and a Windows installer for installing by hand.

File → My Libraries Folder opens the folder of your libraries. The installed packs are there, and your own library `own.ctrllib`.

## 3D models

The models of a library are in the file `.ctrlmodels` beside its `.ctrllib`. The file is compact, and a model is read from it only when the part is placed on the board, so a library with thousands of parts does not slow the start. A board carries the models it uses and opens without the library.

A pack installed without its models has two things there instead: `Name.ctrlfar`, a small JSON with the address, the size and the version (ETag) of the model file on the net, and the folder `Name.ctrlfar.d` with the list of the models and those already fetched, each under its place in the file. The program asks the server for just the bytes of the model a part needs, so the server has to know HTTP ranges; from one that does not the whole file is fetched when the pack is installed.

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
