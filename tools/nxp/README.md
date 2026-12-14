# Knižnica NXP MCX (fab_NXP_MCX)

    python3 tools/nxp/mcx_libraries.py build/dev/cli/ctrlboard-cli <ECAD NXP> <kicad-footprints> <cache modelov>

- `<ECAD NXP>`: rozbalený balík „MCX ECAD Symbols“ z fóra NXP (MCXA.kicad_sym, MCXN.kicad_sym,
  MCXN.pretty/BGA184_0P5_9X9_SM.kicad_mod).
- Značky kreslí skript sám z tabuľky vývodov (číslo a meno vývodu) zo značiek NXP: MCX N po častiach (port, systém/USB/
  analóg, napájanie), MCX A v jednej časti. Z kresby NXP sa nepreberá nič.
- MCX N94x/N54x (katalógový list MCXNx4xDS): MCXN947, N946, N547, N546 majú v každom puzdre rovnaké rozloženie vývodov. VFBGA184 (SOT2172-1): stopa z mapy guličiek NXP na mriežke 0,5 mm, 3D model
  z rozmerov (`tools/stm32/gen_packages.py`). HLQFP100 (SOT2229-1): stopa KiCadu, termálna plôška je vývod 0 (VSS).
- MCX A15x/A14x (MCXAP64M96FS3): MCXA153, A152, A143, A142. HVQFN48 (SOT619-28) a LQFP64 (SOT1699-1) zo stôp a modelov
  KiCadu. HVQFN32 (SOT617-29) čaká na výkres NXP.
- Ďalšie rady MCX (A15x s CAN, A14x, A17x/A18x, N23x, N24x/N5xx, C, W, E, L) potrebujú tabuľku vývodov od NXP.
