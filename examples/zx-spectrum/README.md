# ZX Spectrum – Sizif-512

[Sizif-512](https://github.com/UzixLS/zx-sizif-512) od Eugena Lozovoya je klon počítača ZX Spectrum na doske 213 x 65 mm
do pôvodnej krabice 48K s gumovou klávesnicou: skutočný procesor Z80, 512 KB RAM, zvuk AY-3-8910 a logika v CPLD Altera
EPM1270 (režimy Spectrum 48, 128, +3e a Pentagon), karta microSD, obraz PAL a RGB, konektor pôvodnej zbernice.

`sizif-512.ctrlboard` je revízia E1 (commit 799039d, 29. 11. 2026) prenesená z KiCad 6 skriptom
[tools/zx/sizif_example.py](../../tools/zx/sizif_example.py).

![Sizif-512](sizif-512.jpg)

- **Prenos:** 193 puzdier, 2 vrstvy, 4 491 spojov, 538 prechodov, schéma s 329 značkami. 947 vývodov schémy je na tom
  istom spoji ako na doske, žiadny na inom; 6 vývodov schémy na doske nie je.
- **3D modely:** 159 súčiastok má originálne modely KiCadu 10. Bez modelu sú diery, logá a testovacie body a súčiastky,
  ktorých model v KiCade ani v projekte nie je: tranzistory TO-92S, konektory jack, mini-DIN a cinch, držiak karty J16,
  trimre RV1 a C43, cievka L1.
- **Kontrola pravidiel** hlási 7 chýb a 6 upozornení, ktoré má už pôvodný návrh: úzke prstence plôšok U1 (0,087 mm),
  prekrývajúce sa diery konektorov na tom istom mieste (J9 s J10, J16 s upevňovacou dierou H4) a tesne stojace súčiastky. Čo autor
  v KiCade označil ako skontrolované, je tak označené aj tu. Vývod 2 a chladič stabilizátora U2 spája sám obvod.
- **Firmvér** (CPLD, ROM) je v pôvodnom projekte, tu nie je.

## Licencia

Návrh je pod licenciou MIT, © 2020 Eugene Lozovoy ([LICENSE-MIT.txt](LICENSE-MIT.txt)). Súbor je ten istý návrh prevedený do
formátu ctrlBOARD, obsah návrhu nie je zmenený. 3D modely sú z knižníc KiCadu: CC-BY-SA 4.0 s výnimkou pre návrhy.
