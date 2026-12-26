# Third-party software in ctrlEDA

ctrlEDA is distributed under GPL-3.0 (the file `LICENSE`). Source code: <https://github.com/ctrlEDA/ctrlEDA>

| Part | Licence | Text | Source |
| --- | --- | --- | --- |
| Qt 6 (Widgets, Svg, Network, Pdf, OpenGL) – shipped as shared libraries that can be replaced | LGPL-3.0 | `LGPL-3.0.txt` | <https://code.qt.io> |
| Open CASCADE Technology – reading and writing STEP, shipped as shared libraries | LGPL-2.1 with the Open CASCADE exception | `LGPL-2.1.txt` | <https://dev.opencascade.org> |
| Clipper2 – copper pours | Boost Software License 1.0 | `Clipper2-BSL.txt` | <https://github.com/AngusJohnson/Clipper2> |
| nlohmann/json – files and MCP | MIT | `nlohmann-json-MIT.txt` | <https://github.com/nlohmann/json> |
| stb_truetype – font outlines | public domain or MIT | in the head of `stb_truetype.h` | <https://github.com/nothings/stb> |
| stb_image – reading PNG, JPEG, BMP and GIF pictures | public domain or MIT | at the end of `stb_image.h` | <https://github.com/nothings/stb> |
| nanosvg – reading SVG pictures (Mikko Mononen) | zlib | in the head of `nanosvg.h` | <https://github.com/memononen/nanosvg> |
| DejaVu Sans – font of texts on the board | Bitstream Vera and Arev | `LICENSE-DejaVu.txt` | <https://dejavu-fonts.github.io> |
| osifont – font of drawings | GPL-3.0 with a font exception | `LICENSE` | <https://github.com/hikikomori82/osifont> |
| TGL 31034-1 and 31034-2 – fonts, © 2009 Peter Wiegel, unchanged | CC BY 3.0 DE | <https://creativecommons.org/licenses/by/3.0/de/> | – |
| ngspice – simulation, a separate program in the folder `spice` (in the Windows and Linux packages, where it could be added) | mostly BSD (3 clauses) | – | <https://ngspice.sourceforge.io> |

Part libraries have their own licences, see `libraries/README.md`.
