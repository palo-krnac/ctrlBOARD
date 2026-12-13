# Knižnice oh_* – súčiastky otvorených projektov z examples/

`oh_libraries.py` zoberie dosky príkladov (`examples/stmbl`, `examples/drony`) a pôvodné projekty KiCad a do
`libraries/ctrlLIBRARY/oh_*.ctrllib` zapíše puzdrá a značky, ktoré ostatné knižnice ctrlBOARD nemajú:

    python3 tools/oh/oh_libraries.py build/dev/cli/ctrlboard-cli <zdroje> examples [cache modelov]

`<zdroje>` je priečinok s klonmi projektov (`stmbl/src` = rene-dev/stmbl, `stmbl/fork` = jstjst/stmbl,
`drone/OpenESC_20X20`, `drone/OpenESC-30x30`, `drone/OpenFC-Lite`, `drone/bldc-hardware`, `drone/HadesFCS`).

- **Puzdrá** z priečinkov `.pretty` projektov, inak z dosky `.kicad_pcb` (otočené späť na 0°, súčiastka zo spodnej strany
  preklopená hore).
- **Značky** zo schém prenesených dosiek (napájacie značky nie).
- **3D modely**: STEP súbory projektov, inak štandardné modely KiCadu z github.com/KiCad/kicad-packages3D podľa mena
  puzdra či modelu, aj starších mien (`C_0805` → `C_0805_2012Metric`, `_Pitch` → `_P`, tabuľka `SAME_AS`).
  Zoznam súborov tej knižnice je `kicad-packages3D-files.txt` (`git ls-tree`), modely sa stiahnu raz do cache.
  Zrkadlo na GitHube je staršie ako knižnica KiCad na GitLabe, preto modely novších puzdier (napr. JST SH) chýbajú;
  pre puzdrá z tabuľky `GENERATED` vyrobí `tools/ipm/gen3d` (cesta v `EPC_GEN3D`) kváder podľa obrysu F.Fab s plôškami.

Každá súčiastka má polia `source` a `license` pôvodného projektu.
