# EPC – knižnica `fab_EPC`

Tranzistory eGaN FET a integrované obvody (ePower Stage) firmy EPC – Efficient Power Conversion
(https://epc-co.com). Knižnicu vyrába `epc_library.py` z toho, čo EPC dáva na stiahnutie:

```
python3 tools/epc/epc_library.py build/qt/cli/ctrlboard-cli <priečinok so stiahnutými súbormi>
```

Priečinok obsahuje:

| podpriečinok | odkiaľ |
|---|---|
| `altium/` | `EPC Altium Library.zip` (EPC_2026_Q4a.PcbLib, .SchLib) zo stránky Device Models |
| `kicad/` | `EPC-KiCad-Library.zip` (KiFootprints, KiSymbols, Ki3DModels) – staršie vydanie (2024) |
| `STEP/` | STEP modely zo stránky Device Models a zo stránok súčiastok (D1057, D1123, D1189, D1222 …) |
| `models/` | modely: `spice-files/PSPICE`, `TSPICE`, `LTSPICE`, `spectre-files`, `models/thermal`, `models/plecs` |

Údaje zo stránok súčiastok (parametre, katalógový list, odkazy modelov) sú v `epc_web.json` a `epc_models.json`
(stav z 13. 12. 2026); novšie sa dajú dať do priečinka ako `info.json` a `models.json`.

## Čo knižnica obsahuje

- **Puzdrá** z knižnice Altium (najnovšie plôšky; plôšky definované maskou – otvory masky a šablóny, ktoré EPC
  kreslí zvlášť, sú vrstvy masky a pasty puzdra), kde Altium puzdro nemá, z knižnice KiCad. 3D model je STEP
  súbor EPC podľa mena puzdra (`D0386T3` → `D0386.step`); model nakreslený od rohu je posunutý pod plôšky.
- **Značky** z knižnice Altium, inak z KiCadu. Súčiastky, ktoré nie sú v žiadnej knižnici, ale majú rovnaký
  čip, plôšky a čísla vývodov ako iná (overené podľa ich katalógového listu), majú jej značku a puzdro:
  rad-hard EPC7001–EPC7020, EPC2934C, EPC23108–EPC23111 (pole `Land pattern`).
- **Polia**: popis, výrobca, MPN, stav (Active, Preferred, Engr, NDO …), konfigurácia, VDS, VGS max,
  RDS(on) max, ID, pulzný prúd, QG, QGS, QGD, QOSS, puzdro (rozmery), kód puzdra EPC, Digi-Key, katalógový
  list, stránka súčiastky.
- **Modely**: odkazy na PSPICE, TSPICE, LTspice, Spectre, tepelný model a PLECS (len tie, ktoré na stránke
  EPC naozaj sú). PSpice model je v poli `spice_lib` celý: súčiastka sa dá simulovať v ngspice
  (`spice_model`, `spice_pins`; `spice_dialect = pspice` – ngspice ho číta v režime PSpice). Súčiastka
  s viac tranzistormi (polmost, dvojitý) má okolo modelov Q1, Q2 … vlastný podobvod.
- **Tepelné údaje** z tepelného modelu: `RthJB`, `RthJC` a Fosterove siete `Thermal Foster JB/JC`
  (dvojice R [K/W], C [J/K]) – pre výpočty strát a teploty.
- **Poznámky EPC** ku každej súčiastke a puzdru: `Assembly guide` (Appnote_GaNassembly.pdf) a `Design
  guide` (Using_GaN_r4.pdf) s krátkym výťahom (`Assembly note`, `Design note`).

## Čo chýba

- EPC33110 (3-fázový ePower Stage, QFN 6,5 x 6, vzorky) – tvar plôšok z katalógového listu ešte nie je
  nakreslený; EPC33111 nemá na stránke ani katalógový list.
- EPC2090, EPC2091, EPC2092 sú čipy s medenými stĺpikmi na puzdrenie, nie na dosku (píše to ich katalógový
  list) – v knižnici nie sú.
- Integrované obvody (EPC2152, EPC21601, EPC21603, EPC21701, EPC23101 …) majú behaviorálne modely len
  ako odkaz (zip pre LTspice / PSpice), nie v poli `spice_lib`.

Súbory EPC (puzdrá, značky, 3D modely, SPICE modely) ostávajú vlastníctvom EPC; stránka EPC neuvádza
povolenie ich ďalej šíriť – pozri poznámku v `libraries/README.md`.
