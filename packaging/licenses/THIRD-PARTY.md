# Čo je v ctrlBOARDe od iných / Third-party software

ctrlBOARD je šírený pod GPL-3.0 (súbor `LICENSE`). Zdrojový kód: <https://github.com/palo-krnac/ctrlBOARD>

| Časť | Licencia | Text | Zdroj |
| --- | --- | --- | --- |
| Qt 6 (Widgets, Svg, Network, Pdf, OpenGL) – pribalené ako dynamické knižnice, dajú sa vymeniť | LGPL-3.0 | `LGPL-3.0.txt` | <https://code.qt.io> |
| Open CASCADE Technology – čítanie a zápis STEP, pribalené ako dynamické knižnice | LGPL-2.1 s výnimkou Open CASCADE | `LGPL-2.1.txt` | <https://dev.opencascade.org> |
| Clipper2 – výpočet rozliatej medi | Boost Software License 1.0 | `Clipper2-BSL.txt` | <https://github.com/AngusJohnson/Clipper2> |
| nlohmann/json – súbory a MCP | MIT | `nlohmann-json-MIT.txt` | <https://github.com/nlohmann/json> |
| stb_truetype – obrysy písma | verejné vlastníctvo alebo MIT | v hlavičke súboru `stb_truetype.h` | <https://github.com/nothings/stb> |
| stb_image – čítanie obrázkov PNG, JPEG, BMP, GIF | verejné vlastníctvo alebo MIT | na konci súboru `stb_image.h` | <https://github.com/nothings/stb> |
| nanosvg – čítanie obrázkov SVG (Mikko Mononen) | zlib | v hlavičke súboru `nanosvg.h` | <https://github.com/memononen/nanosvg> |
| DejaVu Sans – písmo textov na doske | Bitstream Vera a Arev | `LICENSE-DejaVu.txt` | <https://dejavu-fonts.github.io> |
| osifont – písmo výkresov | GPL-3.0 s výnimkou pre písma | `LICENSE` | <https://github.com/hikikomori82/osifont> |
| TGL 31034-1 a 31034-2 – písma, © 2009 Peter Wiegel, bez zmeny | CC BY 3.0 DE | <https://creativecommons.org/licenses/by/3.0/de/> | – |
| ngspice – simulácia, samostatný program v priečinku `spice` (v balíkoch pre Windows a Linux, ak sa ho podarilo pribaliť) | prevažne BSD (3 body) | – | <https://ngspice.sourceforge.io> |

Knižnice súčiastok majú vlastné licencie, pozri `libraries/README.md`.
