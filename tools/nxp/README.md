# Knižnica NXP MCX (fab_NXP_MCX)

    python3 tools/nxp/mcx_pinouts.py <priečinok s katalógovými listami>
    python3 tools/nxp/mcx_libraries.py build/dev/cli/ctrlboard-cli <ECAD NXP> <kicad-footprints> <cache modelov>

- `mcx_pinouts.py` číta tabuľky vývodov z katalógových listov NXP do `mcx_pinouts.json` (je v repozitári, knižnica sa
  dá vyrobiť aj bez PDF): MCXNP184M150F70 (Rev. 9) a MCXNTP184M170F70 (Rev. 2.0) – ich tabuľky sa musia zhodovať,
  MCXAP144M240F60 (Rev. 6), MCXN23x (Rev. 3, priložená tabuľka MCXN23x_pinout.xlsx). Meno vývodu = mená z tabuľky
  (na jednom vývode puzdra aj viac, „P4_0/ANA_0“) a za nimi funkcie ALT1 … ALTn a analógové funkcie, ako ich píšu
  značky NXP. Skript kontroluje počty vývodov každého puzdra; pri N23x aj mapu guličiek (hárok VFBGA184).
- `<ECAD NXP>`: rozbalený balík „MCX ECAD Symbols“ z fóra NXP (MCXA.kicad_sym, MCXN.kicad_sym,
  MCXN.pretty/BGA184_0P5_9X9_SM.kicad_mod) – mapa guličiek VFBGA184 a tabuľky vývodov MCX A15x/A14x.
- Značky kreslí skript sám: po častiach (porty P0 … P5, systém/USB/analóg, napájanie), MCX A15x/A14x v jednej časti.
  Z kresby NXP sa nepreberá nič. Každý vývod tabuľky musí mať plôšku stopy a naopak.
- MCX N94x/N55x/N54x/N53x/N52x/N24x a ich typy T: VFBGA184 jedno rozloženie pre všetky, HLQFP100 jedno pre N94x
  a druhé pre ostatné. Typy HLQFP100 sú …VKLT (nahradili …VNLT). VFBGA184 (SOT2172-1): stopa z mapy guličiek NXP na
  mriežke 0,5 mm, 3D model z rozmerov (`tools/stm32/gen_packages.py`). HLQFP100: stopa KiCadu, termálna plôška je
  vývod 0 (VSS).
- MCX N235/N236: VFBGA184 a HLQFP100, vlastné rozloženie vývodov.
- MCX A345/346/355/356/365/366: LQFP144, LQFP100, LQFP64 zo stôp a modelov KiCadu, WFBGA169 (7 × 7 × 0,8 mm, 0,5 mm,
  plná mriežka 13 × 13) kreslí skript, model z `gen_packages.py`. LQFP100 a LQFP64 majú A36x a A34x/A35x rozdielne.
- MCX A15x/A14x (MCXAP64M96FS3): MCXA153, A152, A143, A142. HVQFN48 (SOT619-28) a LQFP64 (SOT1699-1) zo stôp a modelov
  KiCadu. HVQFN32 (SOT617-29) čaká na výkres NXP.
- Nie sú: puzdrá WLCSP123 a HDQFP172 rady MCX N (stopy potrebujú výkresy NXP 98ASA02243D a 98ASA01107D), preto ani
  MCXN246 (len WLCSP123); MCX E – katalógový list nemá tabuľku vývodov (je v IOMUX k referenčnému manuálu); ďalšie rady
  (A15x s CAN, A14x, A13x, A17x/A18x, C, W, L).
