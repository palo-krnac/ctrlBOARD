# Knižnice oh_* – súčiastky otvorených projektov z examples/

`oh_libraries.py` zoberie dosky príkladov (`examples/stmbl`, `examples/drony`) a pôvodné projekty KiCad a do
`libraries/ctrlLIBRARY/oh_*.ctrllib` zapíše puzdrá a značky, ktoré ostatné knižnice ctrlBOARD nemajú:

    KICAD_FOOTPRINTS=<kicad-footprints> python3 tools/oh/oh_libraries.py build/dev/cli/ctrlboard-cli <zdroje> examples [cache modelov]

`<zdroje>` je priečinok s klonmi projektov (`stmbl/src` = rene-dev/stmbl, `stmbl/fork` = jstjst/stmbl,
`drone/OpenESC_20X20`, `drone/OpenESC-30x30`, `drone/OpenFC-Lite`, `drone/bldc-hardware`, `drone/HadesFCS`).

- **Puzdrá** z priečinkov `.pretty` projektov, inak z dosky `.kicad_pcb` (otočené späť na 0°, súčiastka zo spodnej strany
  preklopená hore).
- **Značky** zo schém prenesených dosiek (napájacie značky nie).
- **3D modely**: STEP súbory projektov, inak originálne modely KiCadu 10 (kicad-packages3D 10.0.0 – zrkadlo
  github.com/deepin-community/kicad-packages3d, oficiálne je na GitLabe) podľa mena puzdra či modelu, aj starších mien
  (`C_0805` → `C_0805_2012Metric`, `_Pitch` → `_P`, tabuľka `SAME_AS`). Zoznam súborov je `kicad-packages3D-files.txt`
  (`git ls-tree`), modely sa stiahnu raz do cache.
- Puzdro pod vlastným menom projektu (napr. `SOT95P280X145-5N`, `c_tant_B`, `b4b-ph-kl`) dostane model štandardného puzdra
  KiCadu s rovnakými plôškami (`kicad_match.py`): rovnaký počet plôšok (alebo o jednu viac, napr. SOIC-8 pre SOIC-7),
  každá plôška toho istého čísla do 0,25 mm po otočení o násobok 90° a posunutí, rovnaký druh (SMD/THT) a podobná
  veľkosť; hľadá sa len medzi puzdrami rodiny podľa mena (tabuľka `FAMILIES` – LED, kryštál, cievka, SOIC, SOT-23,
  JST PH/SH, svorkovnice...). Model sa posunie a otočí tak, ako sedí na štandardnom puzdre. Na to treba klon knižnice
  puzdier KiCadu 10 (`KICAD_FOOTPRINTS`, napr. github.com/deepin-community/kicad-footprints).
- Náhradné kvádre sa už nerobia: kde originálny model nie je, puzdro ostane bez modelu.

Každá súčiastka má polia `source` a `license` pôvodného projektu.
