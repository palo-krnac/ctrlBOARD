# NXP MCX library (fab_NXP_MCX)

    python3 tools/nxp/mcx_pinouts.py <folder with datasheets>
    python3 tools/nxp/mcx_libraries.py build/dev/cli/ctrleda-cli <NXP ECAD> <kicad-footprints> <model cache>

- `mcx_pinouts.py` reads the pin tables of the NXP datasheets into `mcx_pinouts.json` (kept in the repository, so the library
  can be made without the PDFs): MCXNP184M150F70 (Rev. 9) and MCXNTP184M170F70 (Rev. 2.0), whose tables must agree,
  MCXAP144M240F60 (Rev. 6), MCXN23x (Rev. 3, attached table MCXN23x_pinout.xlsx). The name of a pin is the names of the table
  (several on one pin of the package, "P4_0/ANA_0") followed by the functions ALT1 … ALTn and the analogue functions, as the
  NXP symbols write them. The script checks the number of pins of every package, for N23x the ball map too (sheet VFBGA184).
- `<NXP ECAD>`: the unpacked package "MCX ECAD Symbols" from the NXP forum (MCXA.kicad_sym, MCXN.kicad_sym,
  MCXN.pretty/BGA184_0P5_9X9_SM.kicad_mod) – the ball map of VFBGA184 and the pin tables of MCX A15x/A14x.
- The script draws the symbols itself: in units (ports P0 … P5, system/USB/analogue, supply), MCX A15x/A14x in one unit. Nothing
  is taken from the NXP drawing. Every pin of the table must have a pad of the footprint and the other way round.
- MCX N94x/N55x/N54x/N53x/N52x/N24x and their T types: one VFBGA184 layout for all, one HLQFP100 for N94x and another for the
  rest. The HLQFP100 types are …VKLT (they replaced …VNLT). VFBGA184 (SOT2172-1): the footprint from the NXP ball map on a
  0.5 mm grid, the 3D model from dimensions (`tools/stm32/gen_packages.py`). HLQFP100: the KiCad footprint, the thermal pad is
  pin 0 (VSS).
- MCX N235/N236: VFBGA184 and HLQFP100 with their own pin layout.
- MCX A345/346/355/356/365/366: LQFP144, LQFP100, LQFP64 from KiCad footprints and models, WFBGA169 (7 × 7 × 0.8 mm, 0.5 mm, full
  13 × 13 grid) drawn by the script, the model from `gen_packages.py`. LQFP100 and LQFP64 differ between A36x and A34x/A35x.
- MCX A15x/A14x (MCXAP64M96FS3): MCXA153, A152, A143, A142. HVQFN48 (SOT619-28) and LQFP64 (SOT1699-1) from KiCad footprints and
  models. HVQFN32 (SOT617-29) waits for the NXP drawing.
- Missing: the packages WLCSP123 and HDQFP172 of the MCX N series (their footprints need the NXP drawings 98ASA02243D and
  98ASA01107D), hence also MCXN246 (WLCSP123 only); MCX E, whose datasheet has no pin table (it is in the IOMUX of the reference
  manual); further series (A15x with CAN, A14x, A13x, A17x/A18x, C, W, L).
