# STMBL – servoménič

[STMBL](https://github.com/rene-dev/stmbl) je otvorený servoménič na prestavbu CNC strojov a robotov: priemyselné
AC a DC servomotory do 320 V a 1–2 kW, STM32F4 (riadenie) a STM32F3 (výkonová časť), spätná väzba z rezolvera,
enkodéra či Sin/Cos. Obe dosky sú prenesené z KiCadu príkazom `ctrlboard-cli import-kicad` – schéma so všetkými
listami aj doska; 3D modely sú z knižníc ctrlBOARD, aj z `oh_STMBL`, kam išli súčiastky projektu, ktoré iné knižnice nemali (4.0: 386 súčiastok s modelom, 47 bez – logá, testovacie body, prepojky a puzdrá, ku ktorým model nie je).

| Súbor | Zdroj | Formát KiCad | Schéma | Doska |
|---|---|---|---|---|
| `stmbl-4.0.ctrlboard` | [rene-dev/stmbl](https://github.com/rene-dev/stmbl), `hw/kicad/v4.0`, commit 9590cb3 (2022-03-22) | KiCad 5 (.sch + cache .lib) | 14 listov, 650 súčiastok | 433 puzdier, 2 vrstvy |
| `stmbl-5.0-jstjst.ctrlboard` | fork [jstjst/stmbl](https://github.com/jstjst/stmbl), `hw/kicad/v5.0`, commit 6944ced (2025-01-07) | KiCad 6+ | 14 listov | 435 puzdier, 2 vrstvy |

Kontrola prenosu: všetky vývody súčiastok schémy (4.0: 1173, 5.0: 1207) sú na tom istom spoji ako na doske.

![STMBL 4.0](stmbl-4.0.jpg)
![STMBL 5.0 (jstjst)](stmbl-5.0-jstjst.jpg)

## Licencia

STMBL je pod licenciou GNU GPL v3 ([LICENSE-GPL-3.0.txt](LICENSE-GPL-3.0.txt)), fork jstjst tiež. Súbory tu sú
tie isté návrhy, len prevedené do formátu ctrlBOARD (13. 12. 2026); obsah návrhu nie je zmenený. 16. 12. 2026 boli
zakázané oblasti doplnené o to, čo podľa zdrojového súboru KiCadu naozaj zakazujú (niektoré púšťajú spoje).
