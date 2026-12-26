# Fonts that come with the program

The `.ttf` and `.otf` files of this folder are built into the program and offered in Appearance without being installed in
the system.

The default font of drawings is **osifont**, a technical font to ISO 3098 (the international counterpart of TGL 0-17 and
DIN 6776). It has every letter of the languages of the program (č, ď, ľ, ť …) and Ω, µ, ±, °, arrows. **TGL 31034-1** (a
narrow technical font to TGL 31034) and its wider cut **TGL 31034-2** can be chosen too.

- `osifont.ttf` – © Zefram Cochrane and contributors, <https://github.com/hikikomori82/osifont>, GNU GPL 3 with the GPL
  font exception. Unchanged.
- `TGL_31034-1.ttf`, `TGL_31034-2.ttf` – © 2009 Peter Wiegel,
  [Creative Commons Attribution 3.0 Germany](http://creativecommons.org/licenses/by/3.0/de/). Unchanged.

The TGL fonts have no č, ď, ĺ, ľ, ň, ŕ, ť and Ω; those are drawn with a sans-serif font instead.

Fonts can also be added without building the program: into the folder `fonts` beside it.

## Stroke fonts

Texts of drawings and of the silkscreen are drawn with strokes of a pen. Their data are in `core/src/StrokeFontData.inc`,
made by `tools/stroke_fonts.py`:

- **osifont** – the centre lines of the letters of `osifont.ttf` (each letter drawn large, thinned to a line one point wide
  and turned into a few straight pieces). Licence as osifont: GNU GPL 3 with the font exception.
- **newstroke** – the stroke font of KiCad (© 2010 Vladimir Uryvaev, CC0), from `common/newstroke_font.cpp` of the KiCad
  sources, without Chinese, Japanese and Korean characters.

```
python3 tools/stroke_fonts.py --osifont app/resources/fonts/osifont.ttf \
    --newstroke <kicad>/common/newstroke_font.cpp -o core/src/StrokeFontData.inc --sheet sheet.png
```
