# Audit podľa KiCadu (18. 12. 2026)

Cieľ: nájsť drobnosti, pre ktoré sa s programom nedá plynulo pracovať, a porovnať ich s tým, čo KiCad
riešil vo svojich verziách.

## Ako sa robil

1. **Zmeny KiCadu.** Prešli sme poznámky k verziám 7.0.1, 8.0.1, 9 a 10.0.0 – 10.0.9 (kicad.org) a celú
   históriu zdrojového kódu z GitHubu (KiCad/kicad-source-mirror, 61 986 commitov). Z toho 15 330 opráv
   („Fixes …“) sme roztriedili podľa oblasti:

   | Oblasť | Opráv | Oblasť | Opráv |
   | --- | ---: | --- | ---: |
   | footprinty, pady | 1437 | trasy, router | 553 |
   | symboly, piny | 1268 | meď, výplne | 519 |
   | vlastnosti, dialógy | 1124 | knižnice | 496 |
   | ukladanie, načítanie | 1120 | 3D | 471 |
   | texty, polia | 1107 | kopírovanie, vkladanie | 446 |
   | výstupy (plot, Gerber) | 751 | DRC / ERC | 444 |
   | výber | 747 | návestia, siete | 430 |
   | výkon | 657 | otáčanie, zrkadlenie | 367 |
   | ťahanie, presun | 600 | prichytávanie, mriežka | 366 |
   | pády | 584 | drôty, spoje | 189 |

   Najviac práce je teda v bežnom kreslení: výber, presun, texty polí, vlastnosti – presne tam, kde
   vznikajú „malé problémiky“.

2. **Skutočná práca s programom.** Program sme spustili na virtuálnej obrazovke so správcom okien a
   ovládali ho myšou a klávesnicou ako človek: schéma R–C–GND, footprinty, F8 na dosku, presun, trasa,
   uloženie; potom príklad ctrl32-eval-s3 (výber, ťahanie, späť, posun, priblíženie, trasa).

## Nájdené a opravené

| # | Problém | Oprava |
| --- | --- | --- |
| 1 | „R“ + Enter vo výbere súčiastky položil konektor, nie rezistor | Výsledky sa radia ako v KiCade (presný názov, hodnota, začiatok názvu); Enter berie najlepší; šípky hore/dole idú zoznamom aj z poľa hľadania |
| 2 | Súčiastka bez hodnoty v knižnici mala prázdnu hodnotu | Hodnota = názov symbolu (Conn_01x04), ako v KiCade |
| 3 | Panel Vlastnosti pri „Nič nie je vybrané“ ukazoval polia s číslami poslednej veci | Bez výberu sú polia prázdne |
| 4 | Po otočení R/C ležali texty R1 a hodnota cez pin | Ležiaca dvojpinová súčiastka má texty nad sebou, v strede |
| 5 | Drôt šiel najprv vodorovne aj keď myš išla dole – cez súčiastku, skrat | Prvý úsek drôtu ide tým smerom, ktorým sa myš pohla (ako KiCad); medzerník/lomítko to stále prepne |
| 6 | Nebolo vidno nepripojený drôt ani pin (GND bol o krok vedľa a vyzeral pripojený) | Štvorček na voľnom konci drôtu, krúžok na nepripojenom pine (len na obrazovke) |
| 7 | Vložené (Ctrl+V, Ctrl+D) sa položilo hneď | Vložené visí na kurzore, klik ho položí, R otočí, Esc vráti; M zdvihne vybrané a presúva ho |
| 8 | Footprint v okne súčiastky: pre R ponúkal najprv C_* | Najprv footprinty jej druhu s rovnakým počtom padov, písanie hľadá kdekoľvek v názve |
| 9 | Generické R, C, L, D, LED nemali footprint – na dosku sa nedostali | Začínajú s 0603 svojho druhu (dá sa zmeniť) |
| 10 | Čipové footprinty základnej knižnice boli len pady | Majú obrys tela (Fab), potlač, courtyard; D a LED aj bodku pinu 1 |
| 11 | Preplnená doska bola celá ružová (prekryté courtyardy stále vyplnené) | Ako v KiCade len počas presunu a len pri presúvaných dieloch; zvyšok hlási kontrola pravidiel |
| 12 | Vybraná súčiastka na doske skoro neviditeľná (tenká čiara) | Pady zosvetlené, rámik hrubší, plocha jemne podfarbená |
| 13 | Ukladanie/export sa otváral v priečinku programu (na Windows Program Files – nedá sa zapísať) | Vedľa otvorenej dosky, inak kde sa naposledy ukladalo, inak Dokumenty |
| 14 | Rámik výkresu bez čísel a písmen okolo | Štandardný rámik má čísla stĺpcov hore a dole, písmená riadkov po stranách (každých 50 mm), ako KiCad |

## Prechod všetkých 2431 opráv bežného kreslenia (docs/kicad-opravy.csv)

Z 15 330 opráv sme vybrali 2431, ktoré sa týkajú každodennej práce (výber, vkladanie, prichytávanie,
otáčanie, presun, drôty, ťahanie, návestia, späť/znova, číslovanie). Každá má v tabuľke riadok: čo KiCad
opravil, čo sme overili v ctrlBOARD a výsledok. Opravy KiCadu, ktoré riešia to isté správanie, sme
zlúčili do jednej kontroly (spolu 87 kontrol). Čísla sú po doplnení panelu pre viac súčiastok, odkazov listov a výberu ciest; aliasy zberníc boli pôvodne chybne vedené ako chýbajúce, ctrlBOARD ich má.

| Výsledok | Opráv KiCadu | Kontrol |
| --- | ---: | ---: |
| netýka sa ctrlBOARD (vnútorný kód, dialógy, ktoré nemáme) | 827 | – |
| v ctrlBOARD už bolo správne (overené testom alebo ručne) | 810 | 49 |
| v ctrlBOARD chybné alebo chýbalo – opravené, s testom | 794 | 38 |
| chýba, zatiaľ otvorené | 0 | 0 |

Drobnosti, ktoré pri opravených kontrolách ešte zostávajú (sú v docs/OTVORENE.md): otáčanie tabuliek v schéme,
zrkadlenie ciest a priechodov s blokom na doske, Move Corner To.

Každá oprava má automatický test (jadro, Qt alebo UI test), okrem tých, kde to riadok výslovne hovorí.
Na Windows overené ručne nie je – testy bežia na Linuxe (offscreen a virtuálna obrazovka).

## Ešte otvorené (z porovnania s KiCadom)

Vyriešené neskôr: návestie po zadaní mena visí na kurzore; nové súčiastky po F8 visia na kurzore ako skupina;
púzdra SOT, SOIC, TSSOP, QFN a lišty majú telo, potlač a courtyard; mená sietí sú veľké ako označenia.


- **Klávesy.** Predvolené klávesy nie sú KiCadove: F = prispôsobiť (v KiCade Home), B = prevrátiť (v
  KiCade F). Predvoľba „KiCad“ v nastaveniach to prepne. Treba rozhodnúť, či má byť KiCad predvolený.
- Ďalšie oblasti z tabuľky vyššie (texty polí, skupiny pri späť/znova, vkladanie s anotáciou,
  hierarchické piny) prejsť rovnakým spôsobom – myšou, nie len testami.
