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
| S-02 | M | Názvy a čísla vývodov: posun je spoločný pre celú značku (ako v KiCade), jednotlivý názov sa posunúť nedá; názvy mimo tela (odsadenie 0 v KiCade) sa kreslia vnútri. |
| S-07 | M | Kresby na liste: obrázky a tabuľky; mnohouholník; farba čiary (je farba poznámok); rohy nakreslenej kresby sa nedajú ťahať jednotlivo. |
| S-08 | M | Zbernica: šikmý vstup do zbernice ako vlastný nástroj; alias zbernice z KiCadu sa pri importe rozpíše na signály (v programe sa alias pomenovať nedá). |
| S-09 | M | Opakovaný list: len medzi rámčekmi toho istého listu (ten istý súbor KiCadu pod rôznymi listami sú stále kópie); vývody rámčekov sa nesynchronizujú; premenovanie rámčeka zruší väzbu. |
| S-12 | M | Hľadanie na doske nájde súčiastky, siete a texty dosky; kresby bez textu a prekovy nie, nahradiť sa na doske nedá. Nahradenie v schéme nemení názov púzdra. |
| S-13 | M | Prenos z dosky do schémy: premenovanie sa spozná len keď je jednoznačné (jediná súčiastka s tou hodnotou a púzdrom); pole zmazané na doske v schéme ostane. |
| S-17 | V | Simulácia SPICE: spustiť simulátor (ngspice) z programu, priebehy, sondy, knižnica modelov. Zatiaľ je len export netlistu (overený testom, nie simulátorom). |
| S-18 | M | Varianty osadenia: v okne variantov sa dá meniť len hodnota a MPN (ostatné polia cez MCP `variant_set fields`); zobrazený variant sa prepína len v okne variantov (jeho meno je v titulku okna). |

## Doska – kreslenie a úpravy

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| D-01 | M | Plôška mnohouholník: rohy sa píšu v tabuľke editora knižnice, myšou sa ťahať nedajú; vlastný tvar z KiCadu zložený z viacerých prvkov sa prevezme ako jeho najväčší mnohouholník; vydutá plôška sa v 3D vyplní nepresne. |
| D-04 | M | Výrez v doske: chýba v exporte STEP dosky; rohy nakresleného výrezu sa nedajú upravovať (len zmazať a nakresliť znova). |
| D-05 | M | Kresby a texty dosky: myšou ide čiara, rám, kruh, kóta, oblúk (uloží sa ako skupina krátkych čiar) a mnohouholník, hrúbka čiary sa volí pred kreslením. Zostáva: písmo iné než čiarové, oblúk ako jeden prvok (so stredom a polomerom). |
| D-06 | M | Kontrola textov púzdier cez plôšky (`silk_text_over_pad`) je predvolene vypnutá a berie čiary písma, nie hrúbku podľa výrobcu; texty sa samy neodsúvajú. |
| D-07 | S | Zakázaná oblasť pre súčiastky sa pri ťahaní súčiastky do nej zvýrazní; rohy sa v okne vlastností zadávajú číslami, myšou sa ťahať nedajú. |
| D-09 | V | Skladba vrstiev (stackup), slepé, vnorené a mikro prekovy; prekov má jeden rozmer z pravidiel. |
| D-10 | S | Oblasti s vlastnými pravidlami: autorouter a rozliata meď dodržia širší odstup oblasti, užší nevyužijú; rohy sa po nakreslení nedajú upravovať; vlastné pravidlá textom. |
| D-11 | M | Skupiny: sú pre súčiastky a pre kresby dosky; spoje, prekovy a oblasti do skupiny nejdú a skupina v skupine nie je. Zamknutý spoj sa v okne líši len farbou výberu. |
| D-12 | M | Kóta na vrstve je skupina kresieb: hýbe a maže sa celá a pri kreslení sa chytá na rohy obrysu, stredy a rohy plôšok a prekovy, ale nesleduje to, čo meria (po posune súčiastky ostane stará hodnota). |
| D-15 | M | Palce a mily: okná vlastností, pravidlá dosky, okná kót, kresieb, rozliatej medi, krabičky a vzoru plôšok ich ukazujú; mriežka, tabuľky editora knižnice a tabuľky rohov sú stále v mm. |
| D-16 | S | Automatické rozmiestnenie: konektory idú k okrajom, súčiastky smú byť otočené o 90° a presunuté na druhú stranu (voľby v ponuke Doska, MCP `rotate`, `both_sides`). Zostáva: neberie ohľad na kríženie spojov, otáča len o 90° a na doske PICO sa s lištami na okrajoch zmestí na hornú stranu len 21 z 88 súčiastok (s druhou stranou 58) – chce hustejšie ukladanie (menší kanál pri malých súčiastkach). |

## Router

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| R-01 | V | Interaktívny router: odtláčanie cudzích spojov nabok (teraz ich len obchádza). |
| R-02 | S | Zúženie spoja pri plôške: autorouter vyjde z plôšky medzi tesnými susedmi najužším spojom z pravidiel; ručné ťahanie spoja to nevie a zúženie nemá vlastnú šírku ani dĺžku v pravidlách. |
| R-03 | M | Interaktívny router: zmerať a zrýchliť na veľkej doske. |
| R-04 | V | Diferenciálne páry: obe polovice viesť spolu jedným ťahom, kontrola medzery v páre. |
| R-05 | S | Dorovnanie dĺžok: meander má rohy 45° a skupina sietí sa dá zrovnať na najdlhšiu (Doska → Zrovnať dĺžky sietí, MCP `nets_match_length`). Chýbajú oblúky, meander cez viac úsekov a trvalé skupiny s kontrolou v pravidlách. |
| R-06 | V | Riadená impedancia (šírka a medzera zo skladby vrstiev). |
| R-07 | V | Autorouter: vyjednávané preťaženie naplno pre veľmi husté dosky. |
| R-08 | S | Autorouter: spoj prichádza k plôške mimo mriežky už pod 45° alebo 90°; ostávajú drobné schodíky na ceste a zbytočné zalomenia tesne pri plôškach. |
| R-09 | V | Autorouter: vyvedenie z BGA a jemných puzdier (fanout); únik z QFN 0,4 mm prekovmi mimo plôšok. |
| R-11 | S | Autorouter: vrstve sa dá určiť smer spojov (vodorovne/zvislo) alebo napájanie (Nastavenie dosky → Vrstvy, MCP `rules_set layer_use`). Na doske S3 to zatiaľ nepomohlo (47 sietí oproti 48) – chce to doladiť cenu a vyskúšať na doske s hotovým rozmiestnením. |
| R-12 | S | Autorouter: rýchlosť – doska S3 trvá 35 s (z 50 s); zvyšok času je hľadanie cesty a stavanie mriežky pre každú sieť odznova (priebežná aktualizácia mriežky, viac vlákien). |
| R-14 | S | Voliteľne externý router cez súbory DSN/SES. |

## Kontrola pravidiel

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| C-03 | M | Kontrola pasty: pomer plôch je podľa tvaru plôšky a kontroluje sa aj pomer strán (`paste_aspect`) a pasta mimo plôšky (`paste_outside`, predvolene vypnutá). Zostáva: hranice 0,66 a 1,5 sú pevné, nedajú sa nastaviť v pravidlách. |
| C-04 | M | Profily výrobcov: JLCPCB, PCBWay a AISLER (2 vrstvy HASL a ENIG) pre 35 µm meď; ďalší výrobcovia, hrubšia meď a profily podľa počtu vrstiev. |
| C-05 | M | Kontroly kusovníka (MPN, výrobca, číslo u dodávateľa) sú predvolene vypnuté; neoveruje sa, či MPN u dodávateľa existuje. |

## Knižnice

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| K-01 | S | Editor puzdier a značiek: čiara, obdĺžnik a kruh sa kreslia myšou; hotová kresba sa myšou nedá chytiť a posunúť (len v tabuľke), oblúk, mnohouholník a jeho rohy myšou nejdú. |
| K-02 | M | Balík Würth Elektronik zostaviť znova: kresby puzdier, zaoblené plôšky, typy vývodov, jednotky. |
| K-03 | M | Presun súčiastky medzi kategóriami ťahaním (kategória sa mení poľom `category`). |
| K-04 | S | Sprievodca puzdrami: puzdro z rozmerov pre jeden rad, dva rady (aj s vynechanými miestami a nerovnakými stranami – SOT-23-5, SOT-223) a štyri strany s plôškou pod telom. Chýbajú hotové rady rozmerov podľa noriem (IPC-7351) a BGA. |
| K-05 | M | Rozmery plôšok základnej knižnice sú typické; overiť podľa datasheetov. |
| K-06 | S | Inštalácia balíka knižníc priamo z programu (stiahnutie a rozbalenie). |
| K-07 | M | Pribalené knižnice sa pri štarte čítajú celé (asi 3 sekundy); čítať až pri použití. |

## Výstupy

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| V-01 | M | Kusovník: šablóna je len pre JLCPCB (BOM a CPL); ďalší výrobcovia a dodávatelia. XLSX má tučnú hlavičku, šírky stĺpcov a filter; čísla sú bez formátu (meny, jednotky). |
| V-02 | S | Kusovník: ceny a dostupnosť od dodávateľov. |
| V-03 | M | Tabuľka otočení podľa púzdra: hotové tabuľky pre JLCPCB a iných nie sú, riadky si píše používateľ. |
| V-04 | S | Panel: je pre obdĺžnikovú dosku s drážkami V-cut (Súbor → Vytvoriť panel, MCP `board_panel`), súčiastky si v kópiách nechávajú označenie. Chýba: panel s frézovanými mostíkmi (pre dosky iného tvaru), značky a otvory v okrajových pásoch, rôzne dosky na jednom paneli; priamy formát pre vlastný softvér osadzovacieho automatu. |
| V-06 | M | Maska a pasta pre jednotlivú plôšku: 3D pohľad otvory masky nekreslí (maska je všade zelená až po plôšku); na plátne sú po zapnutí vrstiev F.Mask/F.Paste. |
| V-07 | S | IPC-2581, ODB++. DXF export je (obrys, výrezy, otvory, kresby; Súbor → Export DXF, MCP `export_dxf`) – overený len rozborom súboru, v CAD programe ho treba otvoriť; import DXF (obrys dosky z výkresu) chýba. |
| V-08 | S | Kalkulačky: sú šírka spoja podľa prúdu (IPC-2221) a impedancia (microstrip, stripline, pár) v ponuke Doska. Zostáva: prehliadač Gerberov, prúd prekovu, koplanárne vedenie a prevzatie hrúbok zo zloženia dosky. |

## 3D

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| T-02 | M | Samostatné 3D okno: skratky príkazov (otočiť, prevrátiť, zmazať, zamknúť, zoskupiť, zobraziť všetko, vlastnosti) pracujú s výberom v ňom – overené testom s nasimulovaným prepnutím okien, na Windows treba vyskúšať naozaj. Nástroje (spoj, kreslenie) v 3D okne nie sú. |
| T-03 | S | Export osadenej dosky do STEP (pre ctrl3D); obrys dosky a montážne otvory z ctrl3D. |
| T-04 | S | Kóty, ktoré držia hodnotu aj pri ďalších zmenách; kóty k plôškam, otvorom a hranám modelu. |
| T-05 | S | Krabička: veko a obdĺžnikové otvory v stenách a vo veku (okno vlastností krabičky – kláves E – aj MCP). Zostáva: okrúhle otvory a otvor podľa konektora na doske jedným klikom. |
| T-06 | S | Kontrola kolízií presným tvarom (teraz kváder okolo modelu; doska ako obdĺžnik okolo obrysu). |
| T-07 | V | Plátno a 3D kreslené grafickou kartou (teraz procesor; veľké dosky a modely budú pomalé). |

## Import

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| I-01 | S | Import KiCadu: 3D modely puzdier. |
| I-02 | M | Import KiCadu: vyplnený tvar v medi mimo puzdier sa prevezme ako rozliata meď jeho obrysu – drží odstup od iných sietí, takže pri nich môže vyjsť menší než nakreslený. |
| I-03 | M | Import KiCadu: vyskúšať na vlastných projektoch (zatiaľ tri ukážkové projekty KiCadu; kontrola v nich nájde už len jednotky nálezov). Zarovnanie textu hore/dole (`justify top/bottom`) sa nepreberá; šírka písma je len približná. |
| I-04 | V | Import z Eagle a Altium. |

## Okno programu

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| O-01 | M | Overiť na Windows zmenu šírky bočných panelov. |
| O-04 | M | Predvoľby skratiek KiCad, Altium a EAGLE menia len hlavné klávesy (otočenie, prevrátenie, zobraziť všetko, kontroly); nástroje, ktoré tu nemajú príkaz v ponuke, sa nimi nenastavia. |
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
