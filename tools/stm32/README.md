# STM32 libraries (fab_STM32_*)

`stm32_libraries.py` turns the STM32 microcontrollers of the KiCad 10 libraries into libraries of ctrlEDA:

    python3 tools/stm32/stm32_libraries.py build/dev/cli/ctrleda-cli <kicad-symbols> <kicad-footprints> <model cache>

- `<kicad-symbols>`, `<kicad-footprints>`: clones of the KiCad 10 libraries (for example
  github.com/deepin-community/kicad-symbols, kicad-footprints). The symbols of KiCad 10 are folders
  `MCU_ST_STM32*.kicad_symdir` with one file per symbol; derived symbols (`extends`) get the pins of their parent
  (`ctrleda-cli convert-kicad` reads the folder as one library).
- Every series has its own library with symbols only: `fab_STM32_C0`, `F0` … `H7`, `L0` … `U5`, `WB`, `WL`, `MP1`.
- The footprints of all series are in one library, `fab_STM32_packages`, with 3D models: the original models of KiCad 10
  (kicad-packages3d 10.0.0), and for packages KiCad has no model of (most BGA and WLCSP of ST, a few QFN) a model from the
  dimensions of the package and the pads of its footprint (`gen_packages.py`): a body from the name of the package or its
  outline, a ball (BGA, WLCSP) or a terminal (QFN) on every pad, the mark of pin 1 / A1 in the corner.
- Licence: CC-BY-SA 4.0 with the design exception (KiCad libraries); the ST datasheets are in the field `datasheet`.
