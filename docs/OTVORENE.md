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

Stav k 8. 12. 2026.

## Schéma

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| S-01 | M | Texty súčiastky (označenie, hodnota) otáčať; teraz sa dajú len posunúť a skryť. |
| S-02 | M | Posúvať názvy a čísla vývodov. |
| S-03 | M | Prepnúť jednotku súčiastky v okne vlastností (teraz sa len ukazuje). |
| S-04 | S | Editor knižnice: jednotky značky upravovať oddelene (teraz sa kreslia cez seba). |
| S-05 | M | `symbol_define` cez MCP: značka s jednotkami. |
| S-06 | S | Globálny názov siete ako vlastný prvok (teraz je to pri importe malá napájacia značka). |
| S-07 | S | Kresby na liste mimo zapojenia: čiary, rámy, obrázky, textové polia (aj pri importe z KiCadu). |
| S-08 | S | Zbernica: rozklad na siete menom `D[0..7]`, zbernice cez vývody listu. Teraz je zbernica len kresba. |
| S-09 | S | Ten istý list použitý viackrát ako jeden list (import ho načíta ako dve kópie). |
| S-10 | M | Rámček listu: zmena veľkosti myšou, kopírovanie rámčekov. |
| S-11 | M | Rohová pečiatka: logo ako obrázok. |
| S-12 | S | Hľadanie a nahrádzanie (označenia, hodnoty, siete). |
| S-13 | S | Prenos zmien z dosky späť do schémy. |
| S-14 | M | Tlač schémy (PDF je). |
| S-15 | M | Oblúky v značkách sa kreslia ako krátke úsečky. |
| S-16 | M | Značky uložené v príkladoch ctrl32 eval nemajú typy vývodov. |
| S-17 | V | Simulácia SPICE. |
| S-18 | S | Varianty osadenia (ktoré súčiastky sa v ktorom variante osádzajú). |

## Doska – kreslenie a úpravy

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| D-01 | S | Plôšky: skosený obdĺžnik, lichobežník, vlastný tvar (pri importe sa stanú obdĺžnikom). |
| D-02 | M | Obdĺžniková plôška otočená inak než o násobok 90° sa počíta ako kruh okolo nej. |
| D-03 | M | SMD plôška na opačnej strane vlastného puzdra (okrajový konektor) sa pri importe vynechá. |
| D-04 | S | Výrezy v doske: teraz sa len nakreslia na Edge.Cuts; nevyrežú sa v kresbe, 3D, výrobe ani kontrole. |
| D-05 | S | Kresby a texty dosky mimo puzdier kresliť a upravovať v okne (teraz sa dajú len doviezť). |
| D-06 | M | Kontrola potlače cez plôšky nezahŕňa kresby dosky ani texty potlače. |
| D-07 | M | Zakázané oblasti: kresliť myšou ako mnohouholník, mazať po jednej, zákaz aj pre súčiastky. |
| D-08 | M | Slzy (teardrops) sa po zmene spojov neobnovia samy. |
| D-09 | V | Skladba vrstiev (stackup), slepé, vnorené a mikro prekovy; prekov má jeden rozmer z pravidiel. |
| D-10 | S | Oblasti s vlastnými pravidlami; vlastné pravidlá textom. |
| D-11 | M | Skupiny; zamknutie spojov a prekovov (súčiastky sa zamknúť dajú). |
| D-12 | S | Kóty v 2D na vrstvách dosky (kóty sú len v 3D). |
| D-13 | S | Rozliata meď: hladký okraj výplne (teraz jemne zúbkovaný, skladá sa z vodorovných pásov). |
| D-14 | M | Prekovy sú vo výrobných súboroch vždy zakryté maskou; nastaviteľné odkrytie. |
| D-15 | M | Jednotky v okne: palce a mily popri milimetroch. |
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
| C-01 | M | Zoznam vylúčených nálezov (nález označený ako „v poriadku“ sa viac nehlási). |
| C-02 | S | Kontrola dvorov presným obrysom (teraz obdĺžnik okolo dvora). |
| C-03 | S | Kontrola masky a pasty (mostíky masky, pasta mimo plôšky). |
| C-04 | M | Hotové profily pravidiel výrobcov dosiek (JLCPCB a ďalší). |
| C-05 | M | Kontrola chýbajúcich MPN a ďalších polí kusovníka. |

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
| V-03 | M | Osadzovanie: korekcia otočenia podľa puzdra, referenčné značky (fiducials). |
| V-04 | S | Panel (viac dosiek na jednom prírezu); priamy formát pre vlastný softvér osadzovacieho automatu. |
| V-05 | M | Netlist IPC-D-356 na elektrický test; ZIP pripravený pre výrobcu. |
| V-06 | M | Nastaviteľné zväčšenie masky a zmenšenie pasty. |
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
