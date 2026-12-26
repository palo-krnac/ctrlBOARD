# Knižnice ctrlBOARD

K programu je pribalených len zopár knižníc, aby ostal malý. Väčšie knižnice výrobcov sú **balíky knižníc**: sťahujú a inštalujú sa samostatne.

Každá súčiastka nesie polia: výrobca, objednávacie číslo, odkaz na datasheet, parametre, licencia, zdroj. Polia sa dajú pridávať a meniť.

## Pribalené k programu

Program načíta všetky súbory `.ctrllib` z priečinka `libraries` vedľa seba (alebo z priečinka v premennej `CTRLBOARD_LIBRARIES`).

| Knižnica | Obsah | Licencia |
| --- | --- | --- |
| základná (v programe, bez súboru) | čipové súčiastky 0402 až 2512, SOT, SOIC, TSSOP, QFN, kolíkové lišty, montážne otvory, testovací bod; symboly R, C, L, D, LED, GND, napájanie, konektory | CC0-1.0, vlastná práca ctrlBOARD |
| `Basic/` | puzdrá základnej knižnice s 3D modelmi z knižnice KiCadu | modely CC-BY-SA 4.0 s výnimkou pre návrhy, pozri `Basic/LICENSE_KiCad_models.md` |
| `ctrlLIBRARY/` | vlastná knižnica autora programu: 809 puzdier a 1 156 symbolov podľa druhu (`fab_C`, `fab_CON`, `fab_ESP`, `fab_U`, `fab_WE`, `fab_ENCLOSURE`...), 665 puzdier s 3D modelom; `fab_IPM` – výkonové moduly IPM (Fuji Electric Small IPM X: 23 typov, 4 puzdrá; Mitsubishi DIPIPM: 77 typov, 7 puzdier; s 3D modelmi výrobcov; Silan: 104 typov, 16 puzdier, časť s vygenerovanými 3D modelmi); `fab_EPC` – tranzistory eGaN a ePower Stage EPC (123 súčiastok, 60 puzdier, 3D a SPICE modely EPC); `fab_GaN_DRV` – budiče tranzistorov GaN (TI LMG1210, onsemi NCP51810, ST STDRIVEG600) s puzdrami podľa katalógových listov | pozri poznámku pod tabuľkou |
| `ctrlLIBRARY/oh_*` | súčiastky otvorených projektov z `examples/`, ktoré ostatné knižnice nemajú – puzdrá, značky a 3D modely: `oh_STMBL` (servoménič STMBL: 43 puzdier, 23 s 3D, 32 značiek), `oh_OpenDrone` (OpenESC-20x20, OpenESC-30x30, OpenFC-Lite: 42/38/36), `oh_VESC` (VESC 4.12: 23/18/20), `oh_HADES` (HADES FCS: 33/22/28). 3D modely sú vlastné modely projektov a originálne modely KiCadu 10, žiadne náhradné kvádre. Vyrába ich `tools/oh/oh_libraries.py`. | licencia pôvodného projektu (pole `license` pri každej súčiastke): STMBL GPL-3.0, OpenDrone CERN-OHL-S-2.0, VESC CC-BY-SA-4.0, HADES BSD-3-Clause; štandardné 3D modely KiCadu CC-BY-SA 4.0 s výnimkou pre návrhy (`Basic/LICENSE_KiCad_models.md`) |
| `ctrlLIBRARY/fab_STM32_*` | mikrokontroléry STM32 z knižníc KiCadu 10: 2 820 značiek v knižnici pre každú radu (`fab_STM32_C0`, `F0`, `F1`, `F2`, `F3`, `F4`, `F7`, `G0`, `G4`, `H5`, `H7`, `L0`, `L1`, `L4`, `L5`, `MP1`, `U0`, `U5`, `WB`, `WL`) a 117 puzdier (LQFP, QFN, BGA, WLCSP…) v `fab_STM32_packages`, všetky s 3D modelom – originálnym z KiCadu, kde ho KiCad nemá (BGA, WLCSP od ST), z rozmerov puzdra a plôšok. Vyrába ich `tools/stm32/stm32_libraries.py`. | CC-BY-SA 4.0 s výnimkou pre návrhy (knižnice KiCadu) |
| `ctrlLIBRARY/fab_NXP_MCX` | mikrokontroléry NXP MCX: MCX N947, N946, N547, N546, N537, N536, N527, N526, N247 a ich typy T (aj N557T, N556T) vo VFBGA184 9×9 mm a HLQFP100 (…VKLT), MCX N236, N235 (VFBGA184, HLQFP100), MCX A345, A346, A355, A356, A365, A366 (WFBGA169 7×7 mm, LQFP144, LQFP100, LQFP64) a MCX A153, A152, A143, A142 (HVQFN32, HVQFN48, LQFP64) – 78 vlastných značiek nakreslených z tabuliek vývodov katalógových listov NXP (MCXNP184M150F70, MCXNTP184M170F70, MCXN23x, MCXAP144M240F60; MCX A15x z ECAD značky MCXA153), mená vývodov s funkciami ALT a analógovými funkciami, po častiach (porty P0 … P5, systém/USB/analóg, napájanie), MCX A15x v jednej časti; puzdrá s 3D modelom (stopa VFBGA184 z mapy guličiek NXP, WFBGA169 nakreslená z rozmerov NXP, HLQFP100 s termálnou plôškou ako vývod 0 = VSS). Chýbajú WLCSP123 a HDQFP172 rady MCX N a stopa HVQFN32 (SOT617-29) – čakajú na výkresy NXP. Vyrábajú ju `tools/nxp/mcx_pinouts.py` a `tools/nxp/mcx_libraries.py`. | značky a stopy BGA184 a WFBGA169 ctrlBOARD (GPL-3.0); stopy a modely KiCadu CC-BY-SA 4.0 s výnimkou pre návrhy |
| `ctrlLIBRARY/fab_ETH_SW` | radiče ethernetových prepínačov: Realtek RTL8367RB-CG (5+2 porty 10/100/1000, 5 PHY) – značka v 10 častiach z tabuľky vývodov katalógového listu, puzdro LQFP-128 E-PAD 14 × 14 mm s plôškou zospodu a priechodmi, 3D model z rozmerov. Vyrába ju `tools/realtek/rtl8367_library.py`. | ctrlBOARD (GPL-3.0), nakreslené podľa katalógového listu Realtek |
| `Enclosures/Hammond_1551V` | vetrané krabičky Hammond 1551V: 7 veľkostí (1551V1 až V4, V11 až V13) v čiernej, sivej a bielej, 21 značiek a 21 puzdier. Puzdro nesie na Edge.Cuts najväčšiu dosku, ktorá sa zmestí, diery pre samorezné skrutky #2 a originálny 3D model výrobcu (základňa aj kryt). Vyrába ju `tools/hammond/hammond_library.py`. | značky a puzdrá ctrlBOARD (GPL-3.0) podľa výkresov; 3D modely sú vlastníctvom Hammond Manufacturing („All rights reserved“), pozri poznámku pod tabuľkou |
| `Enclosures/apra_Rail_DB` | krabičky na DIN lištu apra Rail DB: 7 šírok (1, 2, 3, 4, 6, 9 a 12 modulov) v 8 vyhotoveniach (zatvorené alebo otvorené pre čelný panel, vetrané, pre svorky), 56 puzdier a 56 značiek, k tomu 14 značiek čelných panelov. Každá krabička má 10 miest pre dosky (PCB1 až PCB6 z katalógu). Polohy dosiek a dier na skrutky sú odčítané z originálnych modelov. Vyrába ju `tools/apra/rail_library.py`. | rozmery z katalógu apra-norm, ctrlBOARD (GPL-3.0); 3D modely sú originály © apra-norm Elektromechanik GmbH. Kde originál nie je, model je zjednodušený a píše to pole `license` |
| `Espressif/` | moduly, čipy a vývojové dosky Espressif s 3D modelmi | CC-BY-SA 4.0 s výnimkou pre návrhy, pozri `Espressif/LICENSE.md` |

**ctrlLIBRARY** je pracovná knižnica zozbieraná pri vlastných projektoch a prevedená z formátu KiCad. Obsahuje aj súčiastky a 3D modely prevzaté od výrobcov (napríklad Würth Elektronik v `fab_WE` a `fab_CON`, Espressif v `fab_ESP`), ktoré ostávajú vlastníctvom výrobcov a platia pre ne ich licenčné podmienky. Polia licencie a pôvodu pri jednotlivých súčiastkach ešte nie sú doplnené; knižnica sa bude upravovať. `fab_EPC` obsahuje puzdrá, značky, 3D modely a modely SPICE firmy EPC (Efficient Power Conversion) z jej knižníc pre Altium a KiCad a zo stránky Device Models; EPC si na ne vyhradzuje autorské práva a výslovné povolenie ich ďalej šíriť na svojej stránke neuvádza. `fab_GaN_DRV` obsahuje model PSpice LMG1210 od Texas Instruments (SNOM677), ktorý ostáva vlastníctvom TI („all rights reserved“). `Enclosures/Hammond_1551V` obsahuje 3D modely krabičiek zo stránky hammfg.com, ktoré ostávajú vlastníctvom firmy Hammond Manufacturing; výslovné povolenie ich ďalej šíriť na svojej stránke neuvádza a licencia GPL sa na ne nevzťahuje.

## Balíky knižníc

| Balík | Obsah | Licencia |
| --- | --- | --- |
| Würth Elektronik | súčiastky Würth Elektronik podľa druhu (kondenzátory, cievky, konektory, LED, transformátory...) s 3D modelmi | licenčné podmienky Würth Elektronik eiSos, súbor `License_Terms_WE_KiCad_library.pdf` v balíku |

Balík nainštaluješ v programe: **Súbor → Balíky knižníc…** Program načíta zoznam balíkov z repozitára [ctrlBOARD-libraries](https://github.com/palo-krnac/ctrlBOARD-libraries), súbory stiahne, overí kontrolným súčtom SHA-256 a uloží do podpriečinka v priečinku mojich knižníc; knižnice sa hneď načítajú. Tým istým oknom sa balík aktualizuje a odstráni.

Balíky vyrába postup „Packs“ v GitHub Actions repozitára ctrlBOARD-libraries z knižnice výrobcu pre KiCad. Postup „Library packs“ v tomto repozitári vyrába ten istý balík ako zip a inštalátor pre Windows na ručnú inštaláciu.

Priečinok mojich knižníc otvorí v programe Súbor → Priečinok mojich knižníc. Sú v ňom nainštalované balíky aj tvoja vlastná knižnica `own.ctrllib`.

## 3D modely

Modely knižnice sú v súbore `.ctrlmodels` vedľa jej súboru `.ctrllib`. Súbor je úsporný a model sa z neho číta, až keď súčiastku položíš na dosku, takže ani knižnica s tisíckami súčiastok nespomaľuje štart. Doska si použité modely nesie v sebe a otvorí sa aj bez knižnice.

## Pôvod a úpravy

Knižnice Espressif a Würth Elektronik **nie sú pôvodné súbory výrobcov**. Sú prevedené z ich knižníc pre KiCad do formátu ctrlBOARD programom `ctrlboard-cli convert-kicad`:

- Espressif: https://github.com/espressif/kicad-libraries
- Würth Elektronik: https://github.com/WurthElektronik/KiCad-Library — pôvodné modely poskytla Würth Elektronik eiSos GmbH & Co. KG a ostávajú jej vlastníctvom.

Pri prevode sa prenesú vývody a plôšky, kresba symbolov, parametre súčiastok a 3D modely zo súborov STEP (prevedené na trojuholníky). Neprenesie sa potlač puzdier. Každá prevedená súčiastka má v poli `modified` poznámku, že ide o prevedený, nie pôvodný model, a v poliach `license` a `source` licenciu a zdroj.

Údaje overuj podľa datasheetu výrobcu. Knižnice sú poskytované bez záruky.

## Obnovenie

Treba `ctrlboard-cli` zostavený s Open CASCADE.

```
tools/import_vendor_libraries.sh <ctrlboard-cli> espressif <priečinok espressif/kicad-libraries> libraries/Espressif
tools/import_vendor_libraries.sh <ctrlboard-cli> wurth <priečinok WurthElektronik/KiCad-Library> <výstupný priečinok balíka>
ctrlboard-cli basic-models <priečinok so STEP z kicad-packages3D> -o libraries/Basic/Basic_3D.ctrllib
```
