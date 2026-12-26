# ZX Spectrum

## Pôvodná doska Issue Two (1982)

`zx-spectrum-issue-2.ctrlboard` je doska počítača Sinclair ZX Spectrum 48K, vydanie „ISSUE TWO“: 213,9 x 130,5 mm, 206
puzdier na pôvodných miestach, potlač s logom a kontakty zbernice. V KiCade ju prekreslil V. Messina
([efa/ZXSpectrumDocs](https://github.com/efa/ZXSpectrumDocs), commit 51f32f3), do ctrlBOARD ju prenáša skript
[tools/zx/issue2_example.py](../../tools/zx/issue2_example.py).

![ZX Spectrum Issue Two](zx-spectrum-issue-2.jpg)

- **Spoje ani schéma v nej nie sú**, ani v zdroji: je to rozmiestnenie súčiastok a potlač, nie podklad na výrobu.
- **Označenia** sú doplnené tam, kde ich uvádzajú servisné podklady: IC1 ULA, IC2 Z80A, IC3 a IC4 74LS157, IC5 ROM, IC6 až
  IC13 4116, IC14 LM1889N, IC15 až IC22 4532, TR3 ZTX313, TR4 ZTX650, TR5 ZTX213, stabilizátor 7805. Ostatné hodnoty chýbajú.
- **3D modely** má 195 súčiastok, z knižníc KiCadu 10; niektoré len približujú pôvodnú súčiastku (modulátor, cievka, zásuvky).
- **Kontrola pravidiel** hlási kontakty zbernice pri okraji (tam patria), tesne stojace súčiastky a miesta, kde sú dve puzdrá na
  tých istých dierach.

Licencia: GNU GPL v2 ([LICENSE-GPL-2.0.txt](LICENSE-GPL-2.0.txt)), © 2026 V. Messina. Sinclair a ZX Spectrum sú značky ich vlastníkov.

## Sizif-512, moderný klon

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

Licencia: návrh je pod licenciou MIT, © 2020 Eugene Lozovoy ([LICENSE-MIT.txt](LICENSE-MIT.txt)). Súbor je ten istý návrh prevedený do
formátu ctrlBOARD, obsah návrhu nie je zmenený. 3D modely sú z knižníc KiCadu: CC-BY-SA 4.0 s výnimkou pre návrhy.
