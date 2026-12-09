# Čo ešte treba spraviť

Jeden zoznam všetkého, čo v ctrlBOARDe chýba, je rozrobené, obmedzené alebo neoverené – aj spätne, zo všetkých
predošlých etáp. Zdroje: špecifikácia (plán, „Ďalej“, „Chýba“, známe obmedzenia), zoznam zmien, porovnanie
s KiCadom, poznámky k doske ctrl32 eval a obmedzenia hlásené pri odovzdávaní jednotlivých zmien.

**Ako sa s ním pracuje**

- Každý bod má značku (napr. `R-03`), aby sa naň dalo odkázať v zadaní, v zmene aj v správe.
- Veľkosť: **M** malé (hodiny), **S** stredné (deň až dva), **V** veľké (viac dní, treba rozdeliť).
- Keď sa bod dokončí celý, riadok sa vymaže a zmena sa zapíše do `CHANGELOG.md`. Keď sa dokončí len sčasti,
  riadok sa prepíše na to, čo ostáva.
- Nové obmedzenie, ktoré vznikne pri práci, sa sem zapíše v tej istej zmene.
- Poradie veľkých funkcií podľa porovnania s KiCadom je v [SPECIFIKACIA.md](SPECIFIKACIA.md), kapitola 10a.

Stav k 9. 12. 2026.

## Schéma

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| S-02 | M | Názvy a čísla vývodov: posúvať ich (teraz sa dajú len skryť, v okne vlastností súčiastky); voľba v editore knižnice. |
| S-07 | M | Kresby na liste: obrázky a tabuľky; kruh a oblúk myšou (kruh je zatiaľ len cez `sch_draw` a import); hrúbka, štýl a výplň čiary (všetko sa kreslí čiarkovane). |
| S-08 | M | Zbernica: skupinové zbernice `MENO{A B C}` a aliasy zberníc z KiCadu; šikmý vstup do zbernice ako vlastný nástroj. |
| S-09 | M | Opakovaný list: len medzi rámčekmi toho istého listu (ten istý súbor KiCadu pod rôznymi listami sú stále kópie); vývody rámčekov sa nesynchronizujú; v strome listov nie je vidno, ktorý list opakuje ktorý; premenovanie rámčeka zruší väzbu. |
| S-12 | M | Hľadanie: aj v ostatných poliach súčiastky (MPN, výrobca) a v púzdrach; hľadanie súčiastky na doske (Ctrl+F na doske). |
| S-13 | M | Prenos z dosky do schémy: aj polia (MPN, výrobca) a „neosádzať“; premenovanie sa spozná len keď je jednoznačné (jediná súčiastka s tou hodnotou a púzdrom). |
| S-17 | V | Simulácia SPICE: spustiť simulátor (ngspice) z programu, priebehy, sondy, knižnica modelov. Zatiaľ je len export netlistu (overený testom, nie simulátorom). |
| S-18 | M | Varianty osadenia: v schéme a v 3D nevidno, čo sa vo variante neosádza; polia (MPN) sa vo variante meniť nedajú, len hodnota. |

## Doska – kreslenie a úpravy

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| D-01 | M | Plôška mnohouholník: rohy sa dajú zadať cez MCP a import, v editore knižnice sa nedajú upravovať myšou ani v tabuľke; vlastný tvar z KiCadu zložený z viacerých prvkov sa prevezme ako jeho najväčší mnohouholník; vydutá plôška sa v 3D vyplní nepresne. |
| D-02 | M | Zaoblený obdĺžnik otočený inak než o násobok 90° sa počíta ako ovál okolo neho (širší najviac o pätinu kratšej strany); obyčajný obdĺžnik je už presný. |
| D-04 | M | Výrezy v doske: kresliť a mazať ich myšou v okne (zatiaľ `cutout_add`/`cutout_remove` a import); výrez v exporte STEP dosky. |
| D-05 | M | Kresby a texty dosky: kresliť ich myšou (teraz cez okno so súradnicami, potom sa dajú ťahať); mnohouholník a oblúk v okne; písmo iné než čiarové. |
| D-06 | M | Kontrola potlače cez plôšky nezahŕňa texty púzdier (označenia, hodnoty); výrobca ich pri plôškach orezáva. |
| D-07 | M | Zakázané oblasti: zákaz aj pre súčiastky; okno vlastností oblasti (vrstva, rohy) – nakreslená platí na všetkých vrstvách. |
| D-09 | V | Skladba vrstiev (stackup), slepé, vnorené a mikro prekovy; prekov má jeden rozmer z pravidiel. |
| D-10 | S | Oblasti s vlastnými pravidlami; vlastné pravidlá textom. |
| D-11 | M | Skupiny prvkov. Zamknutý spoj sa v okne líši len farbou výberu; autorouter zamknuté spoje nikdy neodstraňoval a neodstraňuje. |
| D-12 | M | Kóta na vrstve je kresba: nesleduje to, čo meria, a jej časti sa hýbu jednotlivo (chýbajú skupiny, D-11); zadáva sa súradnicami, nie kliknutím na dva body. |
| D-13 | S | Rozliata meď: hladký okraj výplne (teraz jemne zúbkovaný, skladá sa z vodorovných pásov). |
| D-15 | M | Palce a mily: aj v oknách vlastností, v pravidlách a v mriežke (zatiaľ len poloha kurzora v stavovom riadku). |
| D-16 | S | Automatické rozmiestnenie súčiastok; rozmiestnenie, ktoré necháva kanály pre spoje. |

## Router

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| R-01 | V | Interaktívny router: odtláčanie cudzích spojov nabok (teraz ich len obchádza). |
| R-02 | S | Zúženie spoja pri plôške (neck-down), aby sa dalo vyjsť z puzdier s jemným rastrom. |
| R-03 | M | Interaktívny router: zmerať a zrýchliť na veľkej doske. |
| R-04 | V | Diferenciálne páry: obe polovice viesť spolu jedným ťahom, kontrola medzery v páre. |
| R-05 | S | Dorovnanie dĺžok: meander s 45° rohmi alebo oblúkmi, cez viac úsekov; skupiny sietí rovnakej dĺžky. |
| R-06 | V | Riadená impedancia (šírka a medzera zo skladby vrstiev). |
| R-07 | V | Autorouter: vyjednávané preťaženie naplno pre veľmi husté dosky. |
| R-08 | S | Autorouter: striktné uhly 45°, odstránenie drobných zalomení pri plôškach. |
| R-09 | V | Autorouter: vyvedenie z BGA a jemných puzdier (fanout); únik z QFN 0,4 mm prekovmi mimo plôšok. |
| R-10 | S | Autorouter: prekov sa nesmie položiť tak blízko iného, že stena medzi otvormi je tenšia ako pravidlo. |
| R-11 | S | Autorouter: lepšie využiť vnútorné vrstvy pre signály tam, kde je rozliata meď. |
| R-12 | S | Autorouter: rýchlosť – priebežná aktualizácia mriežky, viac vlákien. |
| R-13 | S | Autorouter beží v hlavnom vlákne: okno počas neho nereaguje. Spustiť na pozadí s priebehom. |
| R-14 | S | Voliteľne externý router cez súbory DSN/SES. |

## Kontrola pravidiel

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| C-02 | S | Kontrola dvorov presným obrysom (teraz obdĺžnik okolo dvora). |
| C-03 | S | Kontrola masky a pasty (mostíky masky, pasta mimo plôšky). |
| C-04 | M | Profily výrobcov: sú JLCPCB a PCBWay (bezpečné hodnoty pre 1 oz meď); ďalší výrobcovia, hrubšia meď a profily podľa počtu vrstiev. |
| C-05 | M | Kontrola kusovníka: okrem chýbajúceho MPN aj výrobca, dodávateľ a rovnaké MPN pri rôznych hodnotách. Kontrola MPN je predvolene vypnutá. |

## Knižnice

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| K-01 | S | Editor puzdier: kresliť myšou priamo v kresbe, upravovať rohy mnohouholníka. |
| K-02 | M | Balík Würth Elektronik zostaviť znova: kresby puzdier, zaoblené plôšky, typy vývodov, jednotky. |
| K-03 | M | Presun súčiastky medzi kategóriami ťahaním; náhľad 3D modelu priamo v editore knižnice. |
| K-04 | S | Sprievodca puzdrami: puzdro z rozmerov (SOIC, QFN, konektor…). |
| K-05 | M | Rozmery plôšok základnej knižnice sú typické; overiť podľa datasheetov. |
| K-06 | S | Inštalácia balíka knižníc priamo z programu (stiahnutie a rozbalenie). |
| K-07 | M | Pribalené knižnice sa pri štarte čítajú celé (asi 3 sekundy); čítať až pri použití. |

## Výstupy

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| V-01 | M | Kusovník: export XLSX, šablóny pre výrobcov a dodávateľov. |
| V-02 | S | Kusovník: ceny a dostupnosť od dodávateľov. |
| V-03 | M | Osadzovanie: referenčné značky (fiducials) v osadzovacích súboroch; korekcia otočenia je len poľom súčiastky `placement_rotation`, nie tabuľkou podľa púzdra. |
| V-04 | S | Panel (viac dosiek na jednom prírezu); priamy formát pre vlastný softvér osadzovacieho automatu. |
| V-06 | M | Zväčšenie masky a zmenšenie pasty sú v pravidlách dosky; chýba nastavenie pre jednotlivé púzdro a plôšku. |
| V-07 | S | IPC-2581, ODB++, DXF. |
| V-08 | S | Prehliadač Gerberov; kalkulačky (šírka spoja, impedancia). |

## 3D

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| T-01 | S | Pohľad zospodu dosky (sklon teraz končí pri pohľade zboku). |
| T-02 | M | Samostatné 3D okno: klávesové skratky príkazov. |
| T-03 | S | Export osadenej dosky do STEP (pre ctrl3D); obrys dosky a montážne otvory z ctrl3D. |
| T-04 | S | Kóty, ktoré držia hodnotu aj pri ďalších zmenách; kóty k plôškam, otvorom a hranám modelu. |
| T-05 | M | Krabička: veko a otvory v stenách. |
| T-06 | S | Kontrola kolízií presným tvarom (teraz kváder okolo modelu; doska ako obdĺžnik okolo obrysu). |
| T-07 | V | Plátno a 3D kreslené grafickou kartou (teraz procesor; veľké dosky a modely budú pomalé). |

## Import

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| I-01 | S | Import KiCadu: 3D modely puzdier. |
| I-02 | M | Import KiCadu: vyplnené tvary v medi mimo puzdier. |
| I-03 | M | Import KiCadu: vyskúšať na vlastných projektoch (zatiaľ štyri ukážkové projekty KiCadu). |
| I-04 | V | Import z Eagle a Altium. |

## Okno programu

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| O-01 | M | Overiť na Windows zmenu šírky bočných panelov. |
| O-02 | M | Nastavenia: vzhľad a jazyk presunúť do okna Nastavenia (teraz Zobraziť → Vzhľad). |
| O-03 | M | Skratky nástrojov schémy z ľavej lišty (P, Q, T, Shift+B) sa v nastaveniach nedajú zmeniť. |
| O-04 | M | Hotové predvoľby skratiek pre ľudí zvyknutých na iné programy. |
| O-05 | S | Ďalšie jazyky (preložená je len slovenčina). |
| O-06 | S | Inštalátory pre Linux a macOS (je len Windows). |
| O-07 | S | Všetko z 8. 12. 2026 ručne preklikať myšou; overené je testami a snímkami okna. |
| O-08 | S | Správca doplnkov. |

## Projekt ctrl32 eval

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| E-01 | V | Doska S3: prepojiť (autorouter spojil 195 z 278 spojov); 171 prekrytí dvorov a 19 potlačí cez plôšku prebrať s výrobcom. |
| E-02 | V | Dosky PICO, RP, S31, P4: rozmiestnenie a prepojenie (sú len schémy). |
| E-03 | V | Nosná doska ctrl32. |
| E-04 | M | P4: overiť delič DCDC 100k/120k, FB_DCDC a EN_DCDC, vývod 54 VDD_HP_1 na 1,1 V. |
| E-05 | M | S31: overiť voľnosť GPIO. RP: zdieľanie MISO s C6. PICO je NRND. |
| E-06 | M | Flash WSON 6×5 a cievky 0402 sú predbežné; vybrať podľa miesta a prúdu. |
| E-07 | M | THVD1420 znesie na zbernici ±16 V (pôvodný THVD2410 ±70 V); tolerancia a záťaž kryštálov; objednávacie číslo ADS1115IRUGR. |
| E-08 | M | Určiť meraním: prispôsobenie antén a záťažové kondenzátory kryštálov. |
