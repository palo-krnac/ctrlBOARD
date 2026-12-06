# Knižnice pribalené k ctrlBOARD

Program načíta všetky súbory `.ctrllib` z priečinka `libraries` vedľa seba (alebo z priečinka v premennej `CTRLBOARD_LIBRARIES`). Každá súčiastka nesie polia: výrobca, objednávacie číslo, odkaz na datasheet, parametre, licencia, zdroj. Polia sa dajú pridávať a meniť.

| Knižnica | Obsah | Licencia |
| --- | --- | --- |
| základná (v programe, bez súboru) | čipové súčiastky 0402 až 2512, SOT, SOIC, TSSOP, QFN, kolíkové lišty, montážne otvory, testovací bod; symboly R, C, L, D, LED, GND, napájanie, konektory | CC0-1.0, vlastná práca ctrlBOARD |
| `Espressif/` | moduly, čipy a vývojové dosky Espressif | CC-BY-SA 4.0 s výnimkou pre návrhy, pozri `Espressif/LICENSE.md` |
| `Wurth_Elektronik/` | súčiastky Würth Elektronik podľa druhu (kondenzátory, cievky, konektory, LED, transformátory...) | licenčné podmienky Würth Elektronik eiSos, pozri `Wurth_Elektronik/License_Terms_WE_KiCad_library.pdf` |

## Pôvod a úpravy

Knižnice Espressif a Würth Elektronik **nie sú pôvodné súbory výrobcov**. Sú prevedené z ich knižníc pre KiCad do formátu ctrlBOARD programom `ctrlboard-cli convert-kicad`:

- Espressif: https://github.com/espressif/kicad-libraries
- Würth Elektronik: https://github.com/WurthElektronik/KiCad-Library — pôvodné modely poskytla Würth Elektronik eiSos GmbH & Co. KG a ostávajú jej vlastníctvom.

Pri prevode sa prenesú vývody a plôšky, kresba symbolov a parametre súčiastok. Neprenesie sa potlač puzdier ani 3D modely. Každá prevedená súčiastka má v poli `modified` poznámku, že ide o prevedený, nie pôvodný model, a v poliach `license` a `source` licenciu a zdroj.

Údaje overuj podľa datasheetu výrobcu. Knižnice sú poskytované bez záruky.

## Obnovenie

```
tools/import_vendor_libraries.sh <ctrlboard-cli> <priečinok espressif/kicad-libraries> <priečinok WurthElektronik/KiCad-Library>
```

## Basic

`Basic/Basic_3D.ctrllib` sú puzdrá základnej knižnice ctrlBOARD s 3D modelmi. Modely sú prevedené zo súborov STEP knižnice KiCad (kicad-packages3D), licencia CC-BY-SA 4.0 s výnimkou pre návrhy, text je v `Basic/LICENSE_KiCad_models.md`. Súbor vyrába `ctrlboard-cli basic-models <priečinok so STEP> -o Basic_3D.ctrllib`.
