# EPC – library `fab_EPC`

eGaN FET transistors and integrated circuits (ePower Stage) of EPC – Efficient Power Conversion (https://epc-co.com). The
library is made by `epc_library.py` from what EPC offers for download:

```
python3 tools/epc/epc_library.py build/qt/cli/ctrleda-cli <folder with the downloaded files>
```

The folder holds:

| subfolder | from |
|---|---|
| `altium/` | `EPC Altium Library.zip` (EPC_2026_Q4a.PcbLib, .SchLib) from the page Device Models |
| `kicad/` | `EPC-KiCad-Library.zip` (KiFootprints, KiSymbols, Ki3DModels) – an older edition (2024) |
| `STEP/` | STEP models from the page Device Models and the pages of the parts (D1057, D1123, D1189, D1222 …) |
| `models/` | models: `spice-files/PSPICE`, `TSPICE`, `LTSPICE`, `spectre-files`, `models/thermal`, `models/plecs` |

The data of the part pages (parameters, datasheet, links of models) are in `epc_web.json` and `epc_models.json` (as of
13 December 2026); newer ones can be put into the folder as `info.json` and `models.json`.

## What the library holds

- **Footprints** from the Altium library (the newest pads; pads defined by the mask – the openings of mask and stencil that EPC
  draws apart are the mask and paste layers of the footprint), where Altium has none, from the KiCad library. The 3D model is
  the STEP file of EPC by the name of the package (`D0386T3` → `D0386.step`); a model drawn from a corner is moved below the
  pads.
- **Symbols** from the Altium library, otherwise from KiCad. Parts that are in no library but have the same chip, pads and pin
  numbers as another (checked in their datasheets) have its symbol and footprint: rad-hard EPC7001–EPC7020, EPC2934C,
  EPC23108–EPC23111 (field `Land pattern`).
- **Fields**: description, manufacturer, MPN, status (Active, Preferred, Engr, NDO …), configuration, VDS, VGS max, RDS(on) max,
  ID, pulsed current, QG, QGS, QGD, QOSS, package (dimensions), EPC package code, Digi-Key, datasheet, page of the part.
- **Models**: links to PSPICE, TSPICE, LTspice, Spectre, the thermal model and PLECS (only those that are really on the EPC
  page). The PSpice model is whole in the field `spice_lib`, so the part can be simulated in ngspice (`spice_model`,
  `spice_pins`; `spice_dialect = pspice` – ngspice reads it in its PSpice mode). A part with several transistors (half bridge,
  dual) has its own subcircuit around the models Q1, Q2 …
- **Thermal data** from the thermal model: `RthJB`, `RthJC` and the Foster networks `Thermal Foster JB/JC` (pairs R [K/W],
  C [J/K]) for computing losses and temperature.
- **EPC notes** for every part and footprint: `Assembly guide` (Appnote_GaNassembly.pdf) and `Design guide` (Using_GaN_r4.pdf)
  with a short extract (`Assembly note`, `Design note`).
- **What is not in the EPC libraries** the script makes itself (3D model through `tools/ipm/gen3d`, its path in `EPC_GEN3D`): the
  bare chips EPC2090, EPC2091, EPC2092 (copper pillars, for hybrid circuits and modules; pad = pillar after the pillar view of
  the datasheet, mirrored), EPC33110 (pads traced from the recommended land, `EPC33110_land.json`) and the driver uP1966E (uPI,
  WLCSP 1.6 x 1.6, 12 balls).
- Integrated circuits have the behavioural model of EPC (LTspice or PSpice) in the field `spice_lib`
  (`spice_dialect = ltspice` – ngspice reads it in its LTspice mode).

## What is missing

- EPC33111 has no datasheet on the page; EPC2152 has no model (the port Vboot of the model is not a pin of the symbol).
- EPC33110: paste on whole pads – the EPC stencil is only a picture in the datasheet.

The files of EPC (footprints, symbols, 3D models, SPICE models) remain the property of EPC; its site gives no permission to pass
them on – see the note in `libraries/README.md`.
