# Drony – regulátory motorov (ESC) a riadiace jednotky (FC)

Známe otvorené návrhy elektroniky dronov, prenesené z KiCadu príkazom `ctrlboard-cli import-kicad` – schéma so
všetkými listami aj doska. 3D modely sú z knižníc ctrlBOARD, aj z `oh_OpenDrone`, `oh_VESC` a `oh_HADES`, kam išli súčiastky projektov, ktoré
iné knižnice nemali – s vlastnými 3D modelmi projektov a originálnymi modelmi KiCadu 10 (aj pre puzdrá pod iným menom, ktoré
majú rovnaké plôšky ako štandardné puzdro KiCadu). Bez modelu ostali logá, testovacie body a plôšky, prepojky, obrys a
súčiastky, ku ktorým originálny model nie je (napr. Molex PicoBlade 53048, Vishay WSLP2726).

## Regulátory motorov (ESC)

| Súbor | Čo to je | Zdroj | Licencia |
|---|---|---|---|
| `openesc-20x20.ctrlboard` | OpenESC-20x20: 4-v-1 ESC pre FPV drony, 20 × 20 mm, 2–6S, štyri AT32F421 (firmvér AM32), 6 vrstiev; certifikované OSHWA (BE000028) | [incutec-hw/OpenESC_20X20](https://github.com/incutec-hw/OpenESC_20X20), commit 8232306 | CERN-OHL-S-2.0 |
| `openesc-30x30.ctrlboard` | OpenESC-30x30: to isté v rozstupe 30,5 × 30,5 mm | [incutec-hw/OpenESC-30x30](https://github.com/incutec-hw/OpenESC-30x30), commit d2d3953 | CERN-OHL-S-2.0 |
| `vesc-4.12.ctrlboard` | VESC 4.12 Benjamina Veddera – najznámejší otvorený regulátor BLDC motora (STM32F4, DRV8302), KiCad 4 | [vedderb/bldc-hardware](https://github.com/vedderb/bldc-hardware), commit f1c6501 | CC BY-SA 4.0 |

## Riadiace jednotky (FC)

| Súbor | Čo to je | Zdroj | Licencia |
|---|---|---|---|
| `openfc-lite.ctrlboard` | OpenFC-Lite: riadiaca jednotka Betaflight s RP2354B, 30,5 × 30,5 mm, 3–6S, microSD, analógové OSD; certifikovaná OSHWA (BE000026) | [incutec-hw/OpenFC-Lite](https://github.com/incutec-hw/OpenFC-Lite), commit 34d0526 | CERN-OHL-S-2.0 |
| `hades.ctrlboard` | HADES FCS Philipa Salmonyho: dva procesory STM32 (riadenie letu a navigácia), senzory, KiCad 5 | [pms67/HadesFCS](https://github.com/pms67/HadesFCS), `Hardware/Hades`, commit ad6935d | BSD 3-Clause |

Kontrola prenosu: pri všetkých piatich nie je žiadny vývod schémy na inom spoji ako na doske (OpenESC-20x20: 540,
OpenESC-30x30: 546, VESC: 374, OpenFC-Lite: 414, HADES: 543 vývodov na rovnakom spoji). Niekoľko súčiastok schémy na
doske chýba už v pôvodných projektoch (VESC 3 vývody, OpenFC-Lite 2, pri HADES konektory FCC1, NAVC1, SWD1, SWD2…);
cache knižnica HADES nemá značku TMP100, preto ten snímač v schéme chýba.

![OpenESC-20x20](openesc-20x20.jpg)
![OpenESC-30x30](openesc-30x30.jpg)
![VESC 4.12](vesc-4.12.jpg)
![OpenFC-Lite](openfc-lite.jpg)
![HADES](hades.jpg)

## Licencie

- OpenESC-20x20, OpenESC-30x30, OpenFC-Lite: © incutec / OpenDrone, CERN Open Hardware Licence v2 – Strongly
  Reciprocal ([LICENSE-CERN-OHL-S-2.0.txt](LICENSE-CERN-OHL-S-2.0.txt)). Zdroj: odkazy v tabuľkách vyššie.
- VESC 4.12: © Benjamin Vedder, Creative Commons Attribution-ShareAlike 4.0 International
  (https://creativecommons.org/licenses/by-sa/4.0/).
- HADES FCS: © 2019 Philip Salmony, BSD 3-Clause ([LICENSE-HADES-BSD-3-Clause.txt](LICENSE-HADES-BSD-3-Clause.txt)).

Zmena oproti zdroju: návrhy sú len prevedené do formátu ctrlBOARD (13. 12. 2026) a doplnené o 3D modely z knižníc
ctrlBOARD; obsah návrhu (schéma, plôšky, spoje) nie je zmenený. 16. 12. 2026 boli zakázané oblasti doplnené o to,
čo podľa zdrojového súboru KiCadu naozaj zakazujú (tie v týchto návrhoch zakazujú len rozliatu meď).
