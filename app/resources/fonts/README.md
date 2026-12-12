# Písma pribalené k programu

Súbory `.ttf` a `.otf` v tomto priečinku sa pri zostavení pribalia do programu a sú dostupné v nastavení Vzhľad bez inštalácie do systému.

Predvolené písmo výkresov je **osifont** – technické písmo podľa normy ISO 3098 (medzinárodná obdoba TGL 0-17
a DIN 6776), ktoré má všetky písmená jazykov programu (č, ď, ľ, ť …) aj Ω, µ, ±, °, šípky. Na výber ostávajú
**TGL 31034-1** (úzke technické písmo podľa normy TGL 31034) a jeho širší rez **TGL 31034-2**.

- `osifont.ttf` – © Zefram Cochrane a prispievatelia, <https://github.com/hikikomori82/osifont>, licencia
  GNU GPL 3 s výnimkou pre písma (GPL font exception). Súbor je pribalený bez zmeny.

- `TGL_31034-1.ttf`, `TGL_31034-2.ttf` – © 2009 Peter Wiegel, licencia
  [Creative Commons Uvedenie autora 3.0 Nemecko](http://creativecommons.org/licenses/by/3.0/de/).
  Súbory sú pribalené bez zmeny.

Písma TGL nemajú znaky č, ď, ĺ, ľ, ň, ŕ, ť a Ω; tie sa nimi kreslia náhradným bezpätkovým písmom.

Písma sa dajú pridať aj bez zostavenia: do priečinka `fonts` vedľa programu.

## Čiarové písmo

Texty výkresov a potlače sa kreslia čiarami pera. Ich dáta sú v `core/src/StrokeFontData.inc`; robí ich
`tools/stroke_fonts.py`:

- **osifont** – stredové čiary písmen `osifont.ttf` (každé písmeno vykreslené veľké, stenčené na čiaru
  široké jeden bod a prevedené na niekoľko rovných úsekov). Licencia ako osifont: GNU GPL 3 s výnimkou pre písma.
- **newstroke** – čiarové písmo KiCadu (© 2010 Vladimir Uryvaev, CC0), zo súboru `common/newstroke_font.cpp`
  zdrojov KiCadu, bez čínskych, japonských a kórejských znakov.

```
python3 tools/stroke_fonts.py --osifont app/resources/fonts/osifont.ttf \
    --newstroke <kicad>/common/newstroke_font.cpp -o core/src/StrokeFontData.inc --sheet hárok.png
```
