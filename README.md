# ctrlBOARD

Bezplatný open-source program na návrh plošných spojov pre Windows, Linux a macOS. Dve veci má od prvého dňa v jadre: **autorouter** a **server MCP**, cez ktorý dosku kompletne ovláda AI agent (rozmiestnenie, siete, routing, kontrola pravidiel, výstupy).

Stav: **M0, jadro bez okna**. Funguje model dosky, vlastný formát súborov a knižníc, jednorazový import puzdier z KiCadu, autorouter na ľubovoľný počet vrstiev s prekovmi a s vytrhnutím a novým ťahaním prekážajúcich spojov, rozliata meď (napríklad GND na celej vrstve), kontrola návrhových pravidiel (DRC), import netlistu zo schémy v KiCade, obrázok dosky v SVG a výstupy pre výrobu: Gerber, Excellon, kusovník (BOM) a osadzovací súbor (CSV aj formát pre OpenPnP). Všetko je dostupné cez MCP. Desktopová aplikácia v Qt 6 príde nad týmto jadrom.

Špecifikácia a plán: [docs/SPECIFIKACIA.md](docs/SPECIFIKACIA.md)

## Štruktúra

| Priečinok | Čo obsahuje | Závisí od |
| --- | --- | --- |
| `core/` | Model dosky (vrstvy, siete, puzdrá, cesty, prekovy, rozliata meď, pravidlá), presné obrysy medi, prepojenosť. Čisté C++20. | nič |
| `io/` | Súbory `.ctrlboard` a `.ctrllib` (JSON), import puzdier a netlistu z KiCadu, obrázok SVG, Gerber, Excellon, BOM, osadzovacie súbory. | `core` |
| `drc/` | Kontrola návrhových pravidiel. | `core` |
| `route/` | Autorouter. | `core` |
| `mcp/` | Server Model Context Protocol nad doskou. | všetko vyššie |
| `cli/` | `ctrlboard-cli`, nástroj bez okna, v ktorom beží MCP server. | `mcp` |
| `tests/` | Jednotkové testy (Catch2). | všetko vyššie |

Vyššia vrstva volá len vrstvy pod sebou. Žiadna z nich nepoužíva Qt.

## Zostavenie

Stačí CMake 3.24+ a prekladač C++20 (Visual Studio 2022, GCC 13+, Clang 16+, Xcode 15+).

```
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

## Ovládanie cez MCP

`ctrlboard-cli mcp` spustí MCP server na štandardnom vstupe a výstupe. Do klienta (napríklad Claude Desktop) sa pridá takto:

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
| `rules_set` | Návrhové pravidlá: izolačná vzdialenosť, šírka cesty, prekov, okraj dosky. |
| `library_import_kicad`, `library_open`, `library_save`, `library_list` | Knižnica puzdier: import z KiCadu, vlastný formát `.ctrllib`. |
| `footprint_place`, `footprint_update`, `footprint_remove`, `footprint_list` | Súčiastky na doske, vrátane hodnoty a polí pre kusovník. |
| `net_connect`, `netlist_import_kicad` | Priradenie vývodov k sieti ručne, alebo súčiastky a siete naraz z netlistu KiCadu. |
| `zone_add`, `zone_remove` | Rozliata meď jednej siete na vrstve; po každej úprave sa rozleje znova. |
| `track_add`, `via_add`, `unroute` | Ručné cesty a prekovy, zmazanie ciest. |
| `autoroute` | Automatické prepojenie otvorených spojov. |
| `drc_check`, `airwires` | Kontrola pravidiel a zoznam chýbajúcich spojov. |
| `render_svg` | Obrázok dosky. |
| `export_fabrication` | Všetko pre výrobu do jedného priečinka: Gerber, Excellon, kusovník, osadzovacie súbory. |
| `export_bom`, `export_placement` | Kusovník (CSV) a osadzovací súbor (CSV alebo formát `.pos` pre OpenPnP) jednotlivo. |
| `undo`, `redo` | Krok späť a dopredu. |

Obvyklý postup agenta: `board_new` → `library_import_kicad` → `netlist_import_kicad` (alebo `footprint_place` a `net_connect`) → `footprint_update` → `zone_add` pre GND a napájanie → `autoroute` → `drc_check` → `render_svg` → `export_fabrication`.

## Výstupy pre výrobu

`export_fabrication` zapíše do priečinka:

- Gerber (RS-274X s atribútmi X2) pre každú medenú vrstvu, nespájkovaciu masku, pastu a obrys dosky
- vŕtanie Excellon, pokovené a nepokovené otvory zvlášť
- kusovník `-bom.csv`
- osadzovacie súbory: `-placement.csv` a `-top.pos`, `-bottom.pos` pre OpenPnP (File → Import Board → KiCAD .pos)

Potlač sa zatiaľ nevytvára.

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

GPL-3.0, pozri [LICENSE](LICENSE).
