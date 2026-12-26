# IPM library (`libraries/ctrlLIBRARY/fab_IPM`)

`ipm_library.py` makes the library of IPM power modules: footprints, symbols (one for every type) and 3D models.

```
tools/ipm/ipm_library.py build/qt/cli/ctrleda-cli <folder with STEP models>
```

ctrleda-cli must be built with Open CASCADE. The STEP models are not kept in the repository; they are downloaded from the manufacturer:

| Manufacturer | Package | Model | Types |
| --- | --- | --- | --- |
| Fuji Electric | P633A | `6MBP15XSD060-50_P633A_3D-CAD_outline.stp` | 6MBP15/20/30/35XSD060-50, …XSF060-50 |
| Fuji Electric | P633C | `6MBP15XSJ065-50_P633C_3D-CAD_outline.STEP` | 6MBP15/20/30/35XSJ065-50, …XSK065-50 |
| Fuji Electric | P641 | `6MBP20XRVF065-50_P641_3D-CAD_outline.step` | 6MBP20/30/40XRVF065-50 |
| Fuji Electric | P642 | `6MBP50XTA065-50_P642_3D-CAD_outline.stp` | 6MBP50/75XTA065-50, …XTC065-50 |
| Mitsubishi Electric | Large DIPIPM | `PSS75SA2FT.stp` | PSS50/75SA2F6, PSS05–75SA2FT, PS21A79, PS21A7A, PS22A72–79 |
| Mitsubishi Electric | Super Mini DIPIPM | `PSS15S92F6-AG.stp` | PSS05–35S92E6/F6, PSS15–40S93E6/F6, PSF15/25S92F6 |
| Mitsubishi Electric | SLIMDIP | `SLIMDIP-NORMAL.stp` | SLIMDIP-S/M/L/W/X/Z, PSF15SG1G6, PSH15SG1G6 |
| Mitsubishi Electric | Compact DIPIPM | `Compact-DIPIPM.stp` | PSS30/50SF1F6 |
| Mitsubishi Electric | Mini DIPIPM TYPE-B | `PSS20S71F6.stp` | PSS20–50S71F6, PSS20–50S73F6, PSS05/10S72FT, PSS05–25S73FT |
| Mitsubishi Electric | DIPIPM+ | `DIPIPM+.stp` | PSS50MC1F6, PSS50NC1F6, PSS05–35MC1FT, PSS05–35NC1FT |
| Mitsubishi Electric | Large DIPIPM+ | `Large-DIPIPM+.stp` | PSS35/50/75/100NE1CT |

Fuji models: the page of the type on products.fujielectric.com → CAD data → Product outline (3D-CAD).
Mitsubishi models: library packages of the types (`LIB_<type>.zip`, folder `3D`) and package models from the Mitsubishi site (Design Support). Mitsubishi allows passing them on only with its consent, which the author has for this library. A package with `model_shared=False` gets its model only with `--private`.

Types without a package are left out of the library; `IPM_PREVIEW=1` makes them without a package, to look at the symbols.

## How the footprints are made

- The places of the pins are measured at the pin tips of the manufacturer's STEP models and compared with its package drawing. The build checks that every pad is below the tip of a pin of the model.
- Pin numbers and names come from the datasheets and application manuals (P633A: MT6M08855, P633C: MT6M16945, P641: datasheet 6MBP20XRVF065-50, P642: MT6M15234).
- The footprint is drawn from above with the module on the top side (pins down through the board, heat sink up). A module below the board with the heat sink down is placed on the bottom side.
- Holes: pins 0.6 × 0.4 mm → drill 1.0 mm; P641 control 0.4 × 0.4 → 0.8 mm; P642 control → 1.2 mm, power 1.6 × 0.7 → 2.1 mm. The holes recommended by Fuji (MT6M16534) could not be read from the text – compare them before production.
- Mitsubishi Large DIPIPM: holes after the datasheet (fig. 9): control Ø 1.35 mm, power oblong 2.85 × 1.35 mm.
- Mitsubishi Super Mini and Compact: the models have no pin stops, so the module is seated with the pins 3.5 mm below the surface of the board – compare with the drawing before production. Pin 1 (UP) is on the right, numbers go left; the missing numbers (2, 5, 8, 11, 17, 20) are cut pins inside pairs, not gaps.
- Modules with a rectifier and a brake have a symbol of several blocks (inverters, rectifier, brake).
- The mounting holes of the module are on F.Fab (circles) and are not drilled in the board.

## Silan

The Silan datasheets (with the pin table and the package drawing) are on silan.com.cn after e-mail verification; the list of types, packages and links is in `silan_parts.tsv`.

- DIP-29A is the Mitsubishi Mini DIPIPM TYPE-B package (numbers 1–29 without gaps), SDIP-26A/C/D is SLIMDIP; their footprints and models are used.
- The other packages (DIP-24HL, DIP-27H, DIP-25B/E, DIP-23E, SOP-23H, DIP-2VA/B/C, SOP-2V, SOP-30A, SOP-37H, DIP-Q25A, DIP-U33A, DIP-T46A) are drawn after the Silan drawings; the pitches of DIP-Q25A, DIP-U33A, DIP-T46A and SOP-37H are measured from the picture of the drawing (it has no dimension for every pin).
- Pin variants of one package have their own table (`Silan_DIP-27H_VTS/CFOD/VTH`, `Silan_DIP-23E_VTH/NC`, `Silan_DIP-2VC_NU/NC`, `Silan_SOP-37H_DAS/DBSA1`); the column `package` in `silan_parts.tsv` names the table, and the footprint follows from it.
- The 3D models of these packages are made by `gen3d` (a simple body and pins from the dimensions of the drawing, for SOP pins to the side):

```
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/ipm/gen3d.cpp -o tools/ipm/gen3d -lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKPrim -lTKTopAlgo -lTKBRep -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF
```

The script runs it itself (or the path in `IPM_GEN3D`) and writes the models into the folder with the models.
