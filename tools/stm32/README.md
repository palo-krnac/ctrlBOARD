# Knižnice STM32 (fab_STM32_*)

`stm32_libraries.py` prevedie mikrokontroléry STM32 z knižníc KiCadu 10 do knižníc ctrlBOARD:

    python3 tools/stm32/stm32_libraries.py build/dev/cli/ctrlboard-cli <kicad-symbols> <kicad-footprints> <cache modelov>

- `<kicad-symbols>`, `<kicad-footprints>`: klony knižníc KiCadu 10 (napr. github.com/deepin-community/kicad-symbols,
  kicad-footprints). Symboly KiCadu 10 sú priečinky `MCU_ST_STM32*.kicad_symdir` so súborom na symbol; odvodené
  symboly (`extends`) dostanú vývody rodiča (`ctrlboard-cli convert-kicad` číta priečinok ako jednu knižnicu).
- Každá rada má vlastnú knižnicu len so značkami: `fab_STM32_C0`, `F0` … `H7`, `L0` … `U5`, `WB`, `WL`, `MP1`.
- Puzdrá všetkých rád sú v jednej knižnici `fab_STM32_packages` s 3D modelmi: originálne modely KiCadu 10
  (kicad-packages3d 10.0.0), a pre puzdrá, ku ktorým KiCad model nemá (väčšina BGA a WLCSP od ST, niekoľko QFN),
  model z rozmerov puzdra a plôšok jeho stopy (`gen_packages.py`): telo podľa mena puzdra alebo jeho obrysu, na každej
  plôške gulička (BGA, WLCSP) alebo vývod (QFN), značka vývodu 1 / A1 v rohu.
- Licencia: CC-BY-SA 4.0 s výnimkou pre návrhy (knižnice KiCadu); katalógové listy ST sú v poli `datasheet`.
