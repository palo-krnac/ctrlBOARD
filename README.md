# ctrlBOARD

Bezplatný open-source program na návrh plošných spojov pre Windows, Linux a macOS. Dve veci má od prvého dňa v jadre: **autorouter** a **server MCP**, cez ktorý dosku kompletne ovláda AI agent (rozmiestnenie, siete, routing, kontrola pravidiel, výstupy).

Stav: **použiteľný program pred verziou 1.0**. Schéma aj s hierarchickými listami a simuláciou, doska s ručným ťahaním spojov, zväzkami, diferenciálnymi pármi a dorovnaním dĺžok, autorouter, rozliata meď, kontrola pravidiel, 3D pohľad, knižnice, výpočet prúdov a teploty dosky, import z KiCadu, Altia, EAGLE a EasyEDA, výstupy pre výrobu a server MCP. Formát súborov sa môže medzi verziami 0.x ešte zmeniť; staršie súbory program otvorí.

Špecifikácia a plán: [docs/SPECIFIKACIA.md](docs/SPECIFIKACIA.md)

Čo ešte treba spraviť: [docs/OTVORENE.md](docs/OTVORENE.md)

Príklady skutočných projektov: [examples/](examples/README.md) – sú aj v priečinku `examples` vedľa nainštalovaného programu.

## Štruktúra

| Priečinok | Čo obsahuje | Závisí od |
| --- | --- | --- |
| `libraries/` | Knižnice pribalené k programu: základná s 3D modelmi, ctrlLIBRARY a Espressif. Würth Elektronik je samostatný balík knižníc. | – |
| `core/` | Model dosky (vrstvy, siete, puzdrá, cesty, prekovy, rozliata meď, pravidlá), presné obrysy medi, prepojenosť; telesá, mechanické diely, kóty a kolízie; model schémy a výpočet jej sietí. Čisté C++20. | nič |
| `io/` | Súbory `.ctrlboard` a `.ctrllib` (JSON), import projektov z KiCadu, Altia, EAGLE a EasyEDA, DXF, SVG, 3D obraz a PNG, STL, Gerber a Excellon (zápis aj čítanie), ODB++, IPC-2581, Specctra, BOM, osadzovacie súbory, simulácia cez ngspice. | `core` |
| `step/` | Čítanie a zápis STEP (Open CASCADE), čítanie VRML, hľadanie 3D modelov. | `core`, Open CASCADE |
| `drc/` | Kontrola návrhových pravidiel. | `core` |
| `route/` | Autorouter. | `core` |
| `mcp/` | Server Model Context Protocol nad doskou. | všetko vyššie |
| `cli/` | `ctrlboard-cli`, nástroj bez okna, v ktorom beží MCP server. | `mcp` |
| `app/` | Desktopová aplikácia v Qt 6: plátno dosky, panely, MCP server nad otvorenou doskou. | všetko vyššie, Qt 6 |
| `tests/` | Jednotkové testy (Catch2). | všetko vyššie |

Vyššia vrstva volá len vrstvy pod sebou. Qt používa len `app/`.

## Zostavenie

### Jadro, MCP server a testy (bez Qt)

Stačí CMake 3.24+ a prekladač C++20 (Visual Studio 2022, GCC 13+, Clang 16+, Xcode 15+).

```
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

### Aplikácia

Navyše treba Qt 6 (moduly Widgets, Svg, Network). Na čítanie súborov STEP (3D modely súčiastok) treba Open CASCADE; keď ho CMake nenájde, program sa zostaví bez neho a modely už uložené v knižniciach a doskách zobrazuje ďalej.

```
cmake --preset qt -DCMAKE_PREFIX_PATH=<cesta k Qt, napr. C:/Qt/6.10.0/msvc2022_64>
cmake --build --preset qt
ctest --preset qt
```

Hotové balíky vyrába CI pri ručnom spustení (Actions → CI → Run workflow) a pri značke verzie; sú medzi artefaktmi behu, pri verzii aj vo vydaní:

- **Windows** – priečinok (zip) aj inštalátor `ctrlBOARD-<verzia>-windows-x64-setup.exe`.
- **Linux** – `ctrlBOARD-<verzia>-linux-x86_64.AppImage`: jeden súbor s Qt aj Open CASCADE; `chmod +x` a spustiť.
- **macOS** – `ctrlBOARD-<verzia>-macos-arm64.dmg`: ctrlBOARD.app pretiahnuť do Aplikácií. Nie je podpísaný účtom Apple, preto ho prvýkrát treba otvoriť pravým klikom → Otvoriť.

## Okno aplikácie

| Akcia | Ovládanie |
| --- | --- |
| Posun | pravé alebo stredné tlačidlo myši |
| Zoom | koliesko, bod pod kurzorom ostáva na mieste |
| Celá doska | Home |
| Výber | klik; S prepne na nástroj Výber |
| Presun súčiastky | ťahanie ľavým tlačidlom (mriežka 0,05 mm) |
| Otočiť o 90° | R |
| Preklopiť na druhú stranu | F |
| Zmazať | Delete |
| Kresliť cestu | X, potom klik na vývod, prekov alebo koniec cesty; V vloží prekov a prepne vrstvu; F dokončí zvyšok; Esc alebo pravé tlačidlo ukončí |
| Vložiť puzdro z knižnice | A |
| Polia súčiastky | tabuľka v paneli Vlastnosti; posledný prázdny riadok pridá pole, prázdny obsah ho zmaže |
| Autorouter | F9 |
| Kontrola pravidiel | F10 |
| Späť, znova | Ctrl+Z, Ctrl+Y alebo Ctrl+Shift+Z |
| 3D a späť do 2D | Alt+3 (alebo 3) a 2, alebo tlačidlo 3D |
| 3D: otáčanie pohľadu | ťahanie ľavým tlačidlom mimo súčiastok |
| 3D: presun súčiastky alebo dielu | ťahanie ľavým tlačidlom |
| Kóta | D, potom klik na prvú a na druhú vec (súčiastka, krabička, doska) pri hrane, od ktorej sa meria; so Shiftom výška. Dvojklik na kótu jej dá hodnotu a presunie súčiastku |
| Kontrola kolízií | F11 |

Klávesy sú predvolene ako v KiCade. Zmeniť sa dajú v nastaveniach; je tam aj predvoľba Altium Designer, EAGLE a pôvodné klávesy ctrlBOARD.

**3D** je tá istá doska, nie zvláštny prehliadač: tlačidlo prepne plátno, pohľad ostane na mieste. V ponuke 3D sa vkladá krabička na mieru doske alebo model STL (v 2D sa nezobrazujú a do výroby nejdú), pridávajú sa kóty medzi doskou, súčiastkami a dielmi a spúšťa sa kontrola kolízií. Súčiastka je v 3D jej model zo súboru STEP; priradíš ho vo Vlastnostiach alebo v editore knižníc. Súčiastka bez modelu sa v 3D nekreslí. „3D modely z knižnice“ doplní modely súčiastkam na starších doskách.

Záložka **Schéma** je editor schémy. Platia v nej tie isté klávesy ako na doske:

| Akcia | Ovládanie |
| --- | --- |
| Vložiť súčiastku | A, vyhľadanie v knižnici, potom klik pre každý kus; R otočí, Esc ukončí |
| Vodič | W alebo X; klik začne, ďalší klik urobí roh; skončí na vývode alebo vodiči, dvojklikom alebo Esc |
| Zbernica | B |
| Meno siete | L, potom klik na vodič alebo vývod |
| Presun | ťahanie; vodiče na vývodoch idú so súčiastkou |
| Otočiť, zrkadliť, zmazať | R, F, Delete |
| Upraviť súčiastku | dvojklik: označenie, hodnota, puzdro |
| Kontrola schémy | F10 |
| Preniesť na dosku | F8 |


Panely: Vrstvy (oko zobrazí alebo skryje vrstvu, vybraný riadok je vrstva, na ktorú sa kreslí), Siete (klik sieť zvýrazní), Vlastnosti vybranej súčiastky, Problémy (klik na problém ho ukáže na doske). Jazyk a farebná schéma sú v ponuke Zobrazenie.

Záložka **Knižnica** je editor puzdier a symbolov. Vľavo je zoznam s hľadaním (vlastné súčiastky sú tučné a prvé), v strede kresba, vpravo tabuľka plôšok alebo vývodov. Plôšku alebo vývod presunieš ťahaním alebo prepíšeš v tabuľke; „Plôšky vo vzore“ pridá rad, dva rady alebo štyri strany naraz, „Obdĺžnik zo zoznamu vývodov“ urobí symbol z textu. Uložené súčiastky idú do tvojej vlastnej knižnice (súbor `own.ctrllib` v údajoch programu); pribalené knižnice sa nemenia.

### AI agent nad otvorenou doskou

Aplikácia po spustení počúva na adrese zobrazenej v stavovom riadku, predvolene `http://127.0.0.1:8765/mcp` (len tento počítač). Agent, ktorý sa tam pripojí, pracuje priamo na doske otvorenej v okne: jeho úpravy sú hneď vidieť a dajú sa vrátiť cez Ctrl+Z.

Pustí sa len agent, ktorý pošle kľúč. Adresu, kľúč a hotový príkaz ukáže **Nástroje → AI agent (MCP)** alebo klik na adresu v stavovom riadku; dá sa tam urobiť aj nový kľúč (starý prestane platiť) a prístup vypnúť. Do Claude Code sa pridá takto:

```
claude mcp add --transport http ctrlboard http://127.0.0.1:8765/mcp --header "Authorization: Bearer KĽÚČ"
```

## Ovládanie cez MCP

Bez okna: `ctrlboard-cli mcp` spustí MCP server na štandardnom vstupe a výstupe, s vlastnou doskou v pamäti. Do klienta, ktorý spúšťa lokálne programy (napríklad Claude Desktop), sa pridá takto:

```json
{
  "mcpServers": {
    "ctrlboard": {
      "command": "C:/cesta/k/ctrlboard-cli.exe",
      "args": ["mcp"]
    }
  }
}
```

Dĺžky sú v milimetroch, X ide doprava, Y hore, uhly proti smeru hodinových ručičiek.

| Nástroj | Čo robí |
| --- | --- |
| `board_new`, `board_open`, `board_save`, `board_info` | Nová doska, otvorenie, uloženie, prehľad dosky a sietí. |
| `board_outline_set`, `screw_holes_add`, `edge_connector_add`, `footprint_to_edge` | Obrys dosky alebo výrez (obdĺžnik, kruh, mnohouholník, polomer rohov), diery na skrutky, hranový konektor (PCI Express x1 až x16 alebo vlastný) s jazýčkom v obryse, súčiastka k okraju dosky. |
| `kicad_project_import`, `altium_project_import`, `eagle_project_import`, `easyeda_project_import` | Celý projekt z iného programu, schéma aj doska; z EasyEDA Standard (.json, .zip) aj Pro (.epro, .epro2). |
| `power_rail_set`, `power_rail_list`, `part_heat_set`, `power_analyse` | Napájania a odber súčiastok; úbytok napätia, prúdová hustota a teplota dosky ako čísla, nálezy a obrázok. |
| `logo_add` | Logo z obrázka (PNG, JPEG, BMP, GIF, SVG) na potlač, masku alebo inú vrstvu. |
| `export_pins` | Piny mikrokontroléra zo schémy ako hlavičkový súbor `board.h` (Arduino, ESP-IDF, STM32 HAL, Pico SDK, AVR) alebo JSON. |
| `rules_set` | Pravidlá dosky: izolačné vzdialenosti, šírky, prekovy, limity výrobcu a váhy nálezov kontroly. |
| `net_class_set`, `net_class_remove` | Triedy sietí s vlastnou izolačnou vzdialenosťou, šírkou cesty a prekovom. |
| `library_import_kicad`, `library_open`, `library_save`, `library_list` | Knižnica puzdier: import z KiCadu, vlastný formát `.ctrllib`. |
| `library_categories`, `part_info` | Kategórie súčiastok, puzdier a 3D modelov; súčiastka ako celok (značka + puzdro + 3D model). |
| `footprint_define` | Vlastné puzdro zo zoznamu plôšok. |
| `footprint_place`, `footprint_update`, `footprint_remove`, `footprint_list` | Súčiastky na doske, vrátane hodnoty a polí pre kusovník; `locked` súčiastku zamkne. |
| `sch_annotate` | Očísluje súčiastky schémy: nové, alebo všetky znova zľava hore; puzdrá na doske idú s nimi. |
| `keepout_add`, `keepout_remove` | Oblasť, kde nesmie byť meď: rozliata meď sa jej vyhne, autorouter tam nič nepoloží, kontrola hlási spoje v nej. |
| `teardrops_add`, `teardrops_remove` | Slzy: rozšírenie medi tam, kde spoj končí v plôške alebo prekove. |
| `footprint_align`, `footprint_distribute`, `footprint_array` | Zarovnanie súčiastok podľa okraja alebo stredu, rovnomerné rozmiestnenie a pole kópií. |
| `symbol_list`, `symbol_define`, `symbol_import_kicad` | Symboly schémy: zabudované (R, C, L, D, LED, GND, PWR), obdĺžnikový symbol zo zoznamu vývodov, import z KiCadu. |
| `sch_place`, `sch_update`, `sch_remove` | Súčiastky v schéme. |
| `sch_wire`, `sch_wire_line`, `sch_label`, `sch_connect`, `sch_erase` | Vodiče a zbernice (`bus`), ich hrúbka, farba a druh čiary, návestia, spojenie vývodov menom siete, mazanie. |
| `sch_bus_alias` | Alias zbernice: meno pre skupinu signálov (`CTRL` = `EN PG`), platí pre celú schému. |
| `sch_text`, `sch_no_connect` | Poznámka na liste, značka nezapojeného vývodu. |
| `sch_sheet` | Pečiatka listu (názov, číslo, revízia, dátum, autor, firma), papier a rámik. |
| `sch_sheet_add`, `sch_sheet_enter`, `sch_sheet_remove` | Hierarchické listy: rámček s vývodmi pre ďalší list, prechod medzi listami, odstránenie. |
| `sch_info`, `render_schematic_svg` | Stav schémy (súčiastky, siete, problémy) a jej obrázok. |
| `sch_to_board` | Prenos schémy na dosku: nové súčiastky pod dosku, existujúce ostanú na mieste. |
| `net_connect`, `netlist_import_kicad` | Priradenie vývodov k sieti ručne, alebo súčiastky a siete naraz z netlistu KiCadu. |
| `zone_add`, `zone_remove` | Rozliata meď jednej siete na vrstve; po každej úprave sa rozleje znova. |
| `track_add`, `via_add`, `unroute` | Ručné cesty a prekovy, zmazanie ciest. |
| `autoroute` | Automatické prepojenie otvorených spojov. |
| `drc_check`, `airwires` | Kontrola pravidiel a zoznam chýbajúcich spojov. |
| `render_svg` | Obrázok dosky. |
| `mech_add`, `mech_update`, `mech_remove`, `mech_list` | Mechanické diely viditeľné len v 3D: kváder, krabička na mieru doske, model STL. |
| `dimension_add`, `dimension_set`, `dimension_remove`, `dimension_list` | Kóty medzi doskou, súčiastkami a dielmi; hodnota kóty presunie vec na jej konci. |
| `models_from_library` | Doplní 3D modely súčiastkam na doske z puzdier v knižnici. |
| `collisions_check` | Kolízie telies súčiastok, krabičky, modelov a dosky. |
| `render_3d` | 3D obrázok dosky v PNG, z ľubovoľného uhla. |
| `export_fabrication` | Všetko pre výrobu do jedného priečinka: Gerber, Excellon, kusovník, osadzovacie súbory. |
| `export_bom`, `export_placement` | Kusovník (CSV) a osadzovací súbor (CSV alebo formát `.pos` pre OpenPnP) jednotlivo. |
| `undo`, `redo` | Krok späť a dopredu. |

Tabuľka je výber; úplný zoznam (vyše 140 nástrojov) s popisom vstupov dáva server sám cez `tools/list`.

Obvyklý postup agenta: `board_new` → `library_import_kicad` → schéma (`sch_place`, `sch_connect`, `sch_info`, `sch_to_board`) alebo `netlist_import_kicad` (alebo `footprint_place` a `net_connect`) → `footprint_update` → `zone_add` pre GND a napájanie → `autoroute` → `drc_check` → `render_svg` → `export_fabrication`.

## Knižnice

ctrlBOARD má vlastný formát knižníc (`.ctrllib`: puzdrá aj symboly, jeden riadok na súčiastku). Každá súčiastka má polia, ktoré sa dajú pridávať: výrobca, objednávacie číslo, datasheet, parametre, licencia.

- **Základná knižnica** je priamo v programe: čipové súčiastky, SOT, SOIC, TSSOP, QFN, kolíkové lišty, montážne otvory.
- K programu je pribalená základná knižnica s 3D modelmi, **ctrlLIBRARY** (vlastná knižnica autora: 809 puzdier, 1 156 symbolov, 665 s 3D modelom) a **Espressif** (65 symbolov, 68 puzdier, 42 s 3D modelom).
- **Würth Elektronik** (približne 18 000 symbolov a 7 500 puzdier s 3D modelmi) je **balík knižníc**: inštaluje sa samostatne, inštalátorom pre Windows alebo rozbalením zipu do priečinka mojich knižníc (Súbor → Priečinok mojich knižníc). Balík vyrába postup „Library packs“ v GitHub Actions.
- Licencie a pôvod: [libraries/README.md](libraries/README.md).
- Ďalšie knižnice z KiCadu prevedie `ctrlboard-cli convert-kicad <priečinok> -o knižnica.ctrllib`.
- Hľadanie: `symbol_list` a `library_list` berú viac slov a hľadajú aj v parametroch (napríklad „0603 green“ alebo „WE-PD 10uH“).

## Vzhľad

Výkresy majú vlastné farby (medeno-oranžová a tyrkysová meď na bridlicovej doske, schéma v grafitovej a modrej) a technické písmo osifont podľa ISO 3098 (na výber aj TGL 31034). V okne sa oboje mení v Zobrazenie → Vzhľad, v obrázkoch cez MCP voľbami `colours` a `font`. Pôvodné farby sú dostupné ako „Classic“. Súbory písma patria do `app/resources/fonts/` alebo do priečinka `fonts` vedľa programu. Texty na doske môžu byť aj v písme kreslenom obrysmi: s programom ide DejaVu Sans (licencia Bitstream Vera, `core/fonts/LICENSE-DejaVu.txt`), čítané knižnicou stb_truetype (verejné vlastníctvo / MIT, `core/src/third_party/stb_truetype.h`). Rozliata meď sa počíta knižnicou Clipper2 (Boost Software License, `core/src/third_party/clipper2/LICENSE`).

## Výstupy pre výrobu

`export_fabrication` zapíše do priečinka:

- Gerber (RS-274X s atribútmi X2) pre každú medenú vrstvu, nespájkovaciu masku, pastu, potlač a obrys dosky
- vŕtanie Excellon, pokovené a nepokovené otvory zvlášť
- kusovník `-bom.csv`
- osadzovacie súbory: `-placement.csv` a `-top.pos`, `-bottom.pos` pre OpenPnP (File → Import Board → KiCAD .pos)

Ďalšie výstupy: ODB++ (`export_odb`), IPC-2581 (`export_ipc2581`), STEP (`export_step`), DXF (`export_dxf`), Specctra DSN pre cudzí autorouter (`export_dsn`), netlist SPICE (`export_spice`) a PDF z okna.

## Autorouter

- Ťahá na mriežke (predvolene 0,1 mm) v ôsmich smeroch, cez všetky medené vrstvy, s prekovmi.
- Všetko, čo pridá, dodrží izolačné vzdialenosti, šírky a odstup od okraja dosky. Kontrola DRC po routovaní vyjde čistá; overujú to testy.
- Ručne nakreslené cesty a prekovy nechá na mieste a nadviaže na ne.
- Keď spoj neprejde, pretiahne ho cez už hotové spoje, tie vytrhne a potiahne znova inou cestou.
- Cely, o ktoré sa spoje pobili, si pamätá a zdražuje ich, takže sa spoje postupne rozdelia na rôzne cesty.
- Po prepojení potiahne každý hotový spoj ešte raz so všetkými ostatnými na mieste a nechá si kratšiu cestu.
- Sieť s rozliatou meďou pripojí krátkou cestou a prekovom do medi pri každom vývode, ešte pred signálmi. Signály sa vrstve s cudzou rozliatou meďou vyhýbajú, aby ju nerozrezali.
- Montážne otvory obchádza.
- Spoj, ktorý sa prepojiť nepodarilo, vráti s dôvodom (ktorý vývod a prečo), aby sa dala posunúť súčiastka, pridať vrstva alebo upraviť pravidlo a skúsiť to znova.

## Licencia

GPL-3.0, pozri [LICENSE](LICENSE). Čo je v programe od iných a pod akou licenciou: [packaging/licenses/THIRD-PARTY.md](packaging/licenses/THIRD-PARTY.md); balíky to majú v priečinku `licenses`.
