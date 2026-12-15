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
| S-07 | M | Kresby na liste: obrázky a tabuľky sú (bez otáčania; bunky tabuľky bez zlúčenia a vlastného zarovnania). Mnohouholník sa kreslí myšou (nástroj v ľavej lište) aj cez MCP `sch_draw`; konce čiary a oblúka, rohy rámu a rohy mnohouholníka sa dajú ťahať jednotlivo; kruh sa hýbe len celý. Kresby sa otáčajú o štvrť otáčky a zrkadlia (R, zrkadlenie) na mieste; viac vybraných kresieb sa neotáča spolu ako celok, každá na svojom mieste. |
| S-09 | M | Opakovaný list: len medzi rámčekmi toho istého listu (ten istý súbor KiCadu pod rôznymi listami sú stále kópie). Vývody rámčekov sa zrovnávajú, rámček sa dá premenovať bez straty väzby a vývod odobrať (E na rámčeku, MCP `sch_sheet_rename`, `sch_sheet_pin_remove`). |
| S-12 | M | Hľadanie na doske nájde súčiastky, siete a ich prekovy, texty dosky a ostatné kresby (podľa druhu alebo vrstvy) a texty dosky vie nahradiť (MCP `board_find`, `board_replace_text`). Hodnoty a polia súčiastok sa na doske nenahrádzajú – menia sa v schéme; nahradenie v schéme nemení názov púzdra. Spoje sa nehľadajú (len cez svoju sieť). |
| S-13 | M | Prenos z dosky do schémy: premenovanie viacerých rovnakých súčiastok sa spozná podľa ich sietí; pole zmazané na doske v schéme ostane (bez evidencie zmien sa nedá odlíšiť od poľa pridaného v schéme). |
| S-17 | S | Simulácia SPICE: okno Simulovať (pracovný bod, DC, AC, prechodový dej) a MCP `sch_simulate` spúšťajú ngspice. Inštalátor pre Windows a AppImage ho pribalia (`spice/bin` vedľa programu, program ho hľadá najprv tam); na macOS `brew install ngspice` (hľadá sa aj v /opt/homebrew/bin). Pribalenie sa ukáže až pri značke verzie – overiť, že ide. Chýba: knižnica SPICE modelov súčiastok (zatiaľ len pole `spice_model`), sondy klikaním do schémy, viac grafov a kurzory na meranie, parametrické a Monte Carlo analýzy. Na Windows treba vyskúšať spustenie ngspice_con.exe. |

## Doska – kreslenie a úpravy

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| D-01 | M | Plôška mnohouholník: rohy sa píšu v tabuľke editora knižnice alebo ťahajú myšou (roh vybranej plôšky; pridať a odobrať roh ide len v tabuľke); vlastný tvar z KiCadu zložený z viacerých prvkov sa prevezme ako jeho najväčší mnohouholník; vydutá plôška sa v 3D vyplní nepresne. |
| D-05 | M | Kresby a texty dosky: myšou ide čiara, rám, kruh, kóta, oblúk (jeden prvok s koncami a polomerom) a mnohouholník, hrúbka čiary sa volí pred kreslením. Zostáva: písmo iné než čiarové; oblúky nakreslené v starších súboroch ostávajú skupinou čiar. |
| D-06 | M | Kontroly textov potlače sú predvolene vypnuté: text púzdra cez plôšku (`silk_text_over_pad`) a dva texty cez seba (`silk_text_overlap`). Príkaz Doska → Odsunúť texty z plôšok (MCP `silk_tidy`) odsunie texty púzdier z plôšok aj od seba navzájom; texty nakreslené priamo na doske a kresby potlače (čiary, obrysy) neodsúva ani sa im nevyhýba. |
| D-09 | V | Slepé a vnorené prekovy sú v jadre hotové (prekov s vrstvami od–do: súbor, spojitosť, DRC, výplne, Gerber, vŕtacie súbory po dvojiciach vrstiev, import z KiCadu, MCP `via_add from_layer/to_layer`, okno Prekov). Pri ručnom ťahaní spoja Shift+V položí prekov len na susednú vrstvu; v 2D má polovicu vo farbe každej z dvoch vrstiev. Chýba: prekov cez viac než jednu vrstvu naraz pri ťahaní (dá sa len v okne Prekov), autorouter (robí len priechodné), pravidlá, ktoré dvojice vrstiev výrobca dovolí (mikro prekov medzi susednými vrstvami má vlastný rozmer v pravidlách); v 3D sa nekreslí. V IPC-D-356 má slepý prekov prístup len zo svojej strany a vnorený sa vynecháva (či to tak tester chce, treba overiť u výrobcu); do Specctra DSN ide s meďou len na svojich vrstvách. Skladba vrstiev: 3D a STEP kreslia dosku ako jeden kus, vo výrobných podkladoch je len ako textový súbor (nie Gerber job `.gbrjob`), šírka spoja podľa impedancie je v R-06. |
| D-10 | S | Oblasti s vlastnými pravidlami: rozliata meď, autorouter aj ručné ťahanie dodržia širší odstup oblasti a užší využijú pri medi, ktorá leží v oblasti celá aj s okolím obvyklého odstupu (kontrola pravidiel to posudzuje rovnako). Oblasť môže mať vlastnú šírku nových spojov: spoj ťahaný rukou alebo cez MCP `track_add` sa na hrane oblasti rozdelí a vnútri má jej šírku. Chýba: autorouter šírku oblasti nepoužije; menší prekov v oblasti; vlastné pravidlá textom. |
| D-11 | M | Skupiny: sú pre súčiastky a pre kresby dosky; pri zoskupení súčiastok sa k skupine pridajú spoje a prekovy medzi nimi (celé v obdĺžniku okolo ich plôšok), pri ťahaní idú s ňou a celá vybraná skupina sa otáča a preklápa na druhú stranu ako jeden blok okolo vybranej súčiastky (MCP `footprint_group`, `group_move`, `group_rotate`, `group_flip`). Zostáva: spoje a prekovy sa do skupiny nedajú pridať ručne po jednom, oblasti do skupiny nejdú a skupina v skupine nie je. Zamknutý spoj sa v okne líši len farbou výberu. |
| D-12 | M | Kóta na vrstve sleduje súčiastku (plôšku alebo stred púzdra) a roh obrysu dosky alebo výrezu, na ktoré bol položený jej koniec; posunutá celá ostane na koncoch a zmení odstup čiary. Zostáva: koniec na prekove (prekov nemá stálu identitu), na spoji alebo na inej kresbe nedrží (ostane na mieste) a po otočení alebo zrkadlení kóty ako kresby sa sledovanie stráca. |
| D-16 | S | Automatické rozmiestnenie: konektory idú k okrajom, súčiastky smú byť otočené o 90° a presunuté na druhú stranu (voľby v ponuke Doska, MCP `rotate`, `both_sides`). Súčiastka, ktorá stojí cez okraj dosky (konektor na hrane), pri rozmiestnení všetkého ostane na mieste a ostatné sa jej vyhnú. Zostáva: neberie ohľad na kríženie spojov, otáča len o 90° a na doske PICO sa s lištami na okrajoch zmestí na hornú stranu len 21 z 88 súčiastok (s druhou stranou 58) – chce hustejšie ukladanie (menší kanál pri malých súčiastkach). |

## Router

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| R-01 | S | Odtláčanie pri ťahaní spoja je (cesty iných sietí sa ohnú okolo novej aj reťazovo, prekovy iných sietí ustúpia aj s cestami). Chýba: odtláčanie pri ťahaní diferenciálneho páru a pri dorovnaní dĺžky, ťahanie rohu cesty (drag len celého úseku), vyhladenie zbytočných zalomení po viacerých odtlačeniach, skúška na veľkej doske (rýchlosť). |
| R-02 | S | Zúženie spoja pri plôške: autorouter aj ručné ťahanie vyjdú z plôšky (alebo na ňu prídu) medzi tesnými susedmi najužším spojom z pravidiel a rozšíria sa hneď, ako je miesto. Zúženie nemá vlastnú šírku ani dĺžku v pravidlách (berie sa najužší spoj a najviac 3 mm) a pri ťahaní funguje len na rovnom úseku, nie pri obchádzaní prekážok. |
| R-03 | M | Interaktívny router: zmerať a zrýchliť na veľkej doske. |
| R-04 | S | Diferenciálne páry: automatické vedenie od plôšok k plôškam je (Doska → Viesť diferenciálny pár automaticky, MCP `diff_pair_autoroute`: okolo prekážok, zmena vrstvy dvoma prekovmi, vyrovnanie dĺžok). Chýba: ručné ťahanie páru jedným ťahom sa ešte nevyhýba prekážkam (to robí len automatické), prekovy páru len priechodné, nekontroluje sa, aká časť páru nejde vedľa seba vôbec. |
| R-05 | S | Dorovnanie dĺžok: meander má rohy pravé, zrezané pod 45° alebo zaoblené (štvrťkruh zo šiestich krátkych úsekov), skupina sietí sa dá zrovnať na najdlhšiu alebo na zadanú dĺžku a uložiť s doskou ako dĺžková skupina, ktorú stráži kontrola pravidiel; čo sa nezmestí do jedného úseku, rozdelí sa medzi viac úsekov siete (pri zrovnaní skupiny; `track_tune_length` skladá stále jeden úsek). Chýba: meander páru, ktorý by držal oba spoje pri sebe (rozdiel dĺžok v páre sa dorovná len meandrom na jednom zo spojov), a meander ťahaný myšou. |
| R-06 | V | Riadená impedancia: trieda sietí môže mať žiadanú impedanciu spoja aj diferenciálnu impedanciu páru; kontroly `impedance` a `diff_pair_gap` porovnajú šírku a medzeru so skladbou vrstiev; nový spoj dostane šírku a pár medzeru podľa vrstvy pri ručnom ťahaní aj cez MCP (`track_add`, `diff_pair_route`, `impedance_width`). Autorouter kladie spoje takej siete na každej vrstve v šírke, ktorú tam impedancia žiada. Chýba: koplanárne vedenie; autorouter nevedie páry spolu; vzorce páru sú bežné približné (IPC-2141), pre tesne viazané páry nepresné. |
| R-07 | V | Autorouter: vyjednávané preťaženie naplno pre veľmi husté dosky. Na STMBL 4.0 a 5.0 (2 vrstvy, ~430 súčiastok) spojí 224 z 230 a 230 z 243 sietí; nespojené sú najmä napájanie a siete pri U26, rozpočet vytrhnutí sa minie celý. Ladenie trestov (prechod cez inú sieť, história) výsledok nezlepšilo – chce to iný postup (PathFinder: všetky siete naraz s rastúcou cenou preplnenia). |
| R-08 | M | Autorouter: spoj prichádza k plôške mimo mriežky pod 45° alebo 90°; hotové spoje sa na konci vyrovnajú (schody a zbytočné zalomenia preč, nikdy dlhšie, mimo rozliatej medi iných sietí) a to isté robí Doska → Vyrovnať spoje (MCP `tracks_straighten`). Zostáva: vyrovnať aj cez prekovy (posunúť prekov) a zaobliť rohy. |
| R-09 | S | Fanout je (Doska → Vyviesť vybranú súčiastku s oknom volieb, MCP `fanout`): BGA psie kosti, QFN/QFP prekovy za plôškami v dvoch radoch, prekovy v plôškach (via-in-pad), mikroprekovy do susednej vrstvy, tepelné prekovy do plôšky pod telom. Autorouter pred ťahaním sám vyvedie každú BGA (psie kosti, a kde sa prekov nezmestí medzi guličky a doska má mikroprekovy, mikroprekov v každej guličke) a ťahá od slepých prekovov len po ich vrstvách. Výrobné podklady majú súbor `-via-notes.txt` s prekovmi v plôškach (vyplniť a zakryť) a mikroprekovmi (laserom). Chýba: vyvedenie vonkajších radov BGA cestami von pripravené dopredu (teraz ich ťahá autorouter ako ostatné), autorouter nekladie mikroprekovy sám (len vyvedenie). |
| R-11 | S | Autorouter: vrstve sa dá určiť smer spojov (vodorovne/zvislo) alebo napájanie (Nastavenie dosky → Vrstvy, MCP `rules_set layer_use`). Na doske S3 to zatiaľ nepomohlo (47 sietí oproti 48) – chce to doladiť cenu a vyskúšať na doske s hotovým rozmiestnením. |
| R-12 | S | Autorouter: rýchlosť – doska S3 trvá asi 14 s (z 24,5 s na tom istom stroji; výsledok je do bodky rovnaký): bunky zakryté plôškami, spojmi a prekovmi sa pamätajú, odstup siete sa nehľadá pre každú dvojicu znova a kontrola krátkych spojov pozerá len na meď v okolí. Na veľkých doskách dvakrát rýchlejší (STMBL 4.0: 380 s → 190 s, STMBL 5.0: 560 s → 260 s): bezvýchodné hľadanie voľnej cesty sa vzdá pri veľkej obchádzke, kým sa dá vytrhávať; spojitosť sa hľadá len pre smerovanú sieť; sieť sa najprv smeruje v okne okolo svojich plôšok. Zostáva: viac vlákien. |
| R-14 | S | Externý router: export Specctra DSN a import SES sú (Súbor, MCP `export_dsn`, `import_ses`), overené vlastnými testami a ručne napísanou reláciou – s FreeRoutingom ich treba vyskúšať naozaj. Chýba spustenie routera priamo z programu a odstup od okraja dosky ako vlastné pravidlo (ide spoločný väčší odstup). |

## Kontrola pravidiel

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| C-04 | M | Profily výrobcov: JLCPCB (2 a 4–6 vrstiev), PCBWay, Elecrow, Eurocircuits, AISLER (2 vrstvy HASL/ENIG, 4 vrstvy ENIG), všetko pre 35 µm meď. Elecrow a Eurocircuits neuvádzajú odstup medi od okraja (Elecrow ani masku) – tieto hodnoty sú opatrný odhad a treba ich u výrobcu overiť. Chýba hrubšia meď. |
| C-05 | M | Kontroly kusovníka (MPN, výrobca, číslo u dodávateľa) sú predvolene vypnuté; neoveruje sa, či MPN u dodávateľa existuje. |

## Odložené na kreslenie

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| P-01 | L | Nakresliť podľa schémy Waveshare RP2350-Touch-LCD-7: https://files.waveshare.com/wiki/RP2350-Touch-LCD-7/RP2350-Touch-LCD-7.pdf (odložené autorom, kresliť sa bude neskôr; PDF sa z pracovného priestoru nedá stiahnuť, treba ho priložiť alebo povoliť doménu files.waveshare.com). |

## Knižnice

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| K-01 | S | Editor puzdier a značiek: čiara, obdĺžnik, kruh, oblúk značky a mnohouholník (puzdra aj značky) sa kreslia myšou; kresba sa dá chytiť za čiaru a posunúť a koniec čiary alebo oblúka, roh obdĺžnika značky a roh mnohouholníka potiahnuť samostatne. Puzdro má oblúk ako vlastný prvok (tlačidlo „+ Oblúk“, aj myšou) a vybraný oblúk puzdra aj značky má na vrchole úchytku na zmenu vydutia. Zostáva: rohy mnohouholníka značky sa v tabuľke nepíšu (len myšou: ťahanie, Alt+klik na stranu roh pridá, Alt+klik na roh ho odoberie). |
| K-02 | M | Balík Würth Elektronik zostaviť znova: kresby puzdier, zaoblené plôšky, typy vývodov, jednotky. |
| K-03 | M | Presun súčiastky medzi kategóriami ťahaním v zozname knižnice je (pustí sa na názov kategórie alebo na súčiastku v nej; pribalená súčiastka sa tým stane vlastnou kópiou). Novú kategóriu ťahaním vytvoriť nejde (píše sa do poľa `category`) a ťahanie myšou je overené len cez jeho vnútornú funkciu, nie skutočným ťahaním. |
| K-04 | M | Sprievodca puzdrami: jeden rad, dva rady (aj s vynechanými miestami a nerovnakými stranami), štyri strany (aj nerovnaké) s plôškou pod telom a mriežka BGA. **Puzdrá podľa IPC-7351B sú hotové** (čipy, tantal, SOIC, SOP, QFP, SOJ, PLCC, SON, QFN; úrovne A/B/C; názvy podľa normy). Hotové aj SOT-23/SOT-223 a BGA z priemeru guľky. Chýba: DPAK/D2PAK (TO-252/263), SOD/MELF, zaoblené rohy plôšok (roundrect) ako voľba, a hotové rady rozmerov (JEDEC MS-012, MO-153…) na výber bez opisovania výkresu. |
| K-05 | M | Rozmery plôšok základnej knižnice sú typické; overiť podľa datasheetov. |
| K-07 | M | Knižnice sa čítajú vedľa okna (okno sa dá hneď používať) a viac súborov naraz, na všetkých jadrách: všetky pribalené knižnice vrátane STM32 a MCX (45 MB, 85 súborov) za 0,73 s namiesto 1,48 s na dvojjadrovom stroji; na bežnom počítači s 8 jadrami bude rozdiel väčší. Stále sa čítajú celé a držia v pamäti – čítať súčiastku až pri použití by chcelo index knižnice (názov, kategória, puzdro, popis) a zmenu všetkých miest, ktoré prechádzajú celú knižnicu. |
| K-08 | M | Knižnica výkonových modulov IPM (značka, puzdro, 3D): **Fuji Electric** Small IPM X (P633A, P633C, P641, P642 – 23 typov) je hotová v `fab_IPM`. Ďalej: **Mitsubishi** DIPIPM je hotový (77 typov, 7 puzdier). Chýba: Mini DIPIPM TYPE-A (PSS05–20S51F6 – treba model puzdra, napr. balík LIB_PSS10S51F6), SiC DIPPFC PSF30L92A6 (PFC, vlastná značka), varianty vývodov (krátke, cik-cak) ako samostatné puzdrá, a ďalšie rady mimo DIPIPM (SOPIPM, IGBT moduly). Super Mini a Compact nemajú v modeli doraz vývodov – výška nad doskou je odhad (vývody 3,5 mm pod povrch dosky). **Invsemi (Shenzhen Invsemi, rad XNS…)** – moduly zo stránky http://www.invsemi.com/en/product/IPM/ ; stránka ide len cez http a odtiaľto sa nedá otvoriť, treba datasheety PDF (a STEP, ak ich výrobca dá) vybraných typov. **Silan** – hotový (104 typov, 16 puzdier); puzdrá bez modelu iného výrobcu majú len jednoduchý vygenerovaný 3D model a rozmery niektorých (DIP-U33A, DIP-T46A, DIP-Q25A, SOP-37H) sú odmerané z obrázka výkresu – pred výrobou dosky overiť s katalógovým listom. **EPC** – hotové v `fab_EPC` (123 súčiastok, 60 puzdier, modely SPICE a tepelné údaje); chýba EPC33111 (bez katalógového listu), EPC2152 nemá model (port Vboot modelu nie je vývodom značky), EPC33110 má pastu celými plôškami (šablóna EPC je len obrázok). Budiče GaN iných výrobcov sú v `fab_GaN_DRV`: TI LMG1210, onsemi NCP51810, ST STDRIVEG600 (puzdrá podľa výkresov katalógových listov, jednoduché vygenerované 3D modely); chýba uP1969 (katalógový list je za formulárom uPI) NCP51810 a STDRIVEG600 model SPICE nemajú; model LMG1210 (TI) je v súčiastke, pri prudko spínanom HS s ideálnymi zdrojmi v ngspice nekonverguje. Výpočty (straty, teplota z Fosterových sietí) zatiaľ nie sú. Ďalej: **Invsemi**, **onsemi**. |
| K-09 | S | Knižnica NXP MCX (`fab_NXP_MCX`): MCX N94x/N54x (VFBGA184, HLQFP100) a A15x/A14x (HVQFN32, HVQFN48, LQFP64), vlastné značky z tabuliek vývodov NXP. Chýba: (1) stopa HVQFN32 MCXA (SOT617-29) – veľkosť exponovanej plôšky je len vo výkrese NXP (SOT617-29.pdf), značky ju už menujú; (2) ostatné rady MCX: A15x s CAN (A154/A155/A156), A14x (A144/A145/A146), A13x (A132/A133), A17x/A18x, A34x, MCXA153VLF (LQFP48), N23x (N235/N236), N24x/N52x/N53x, C (C04x/C14x/C24x/C44x), W (W71/W72), E, L – treba tabuľky vývodov (ECAD značky NXP, katalógové listy alebo export z MCUXpresso Config Tools); (3) MCX N946/N547/N546 majú mená vývodov MCXN947 – funkcie, ktoré nemajú (napr. NPU/PLC, OPAMP, druhý DAC a CAN pri N54x), sa z mena neodlíšia; (4) 3D model HLQFP100 je telo LQFP100 KiCadu (termálna plôška zospodu nie je kreslená), model HVQFN48 má exponovanú plôšku 4,1 mm (stopa 4,2 mm); (5) druhy analógových a USB vývodov sú pasívne/obojsmerné, nie podrobnejšie. |

## Výstupy

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| V-01 | M | Kusovník: šablóna je len pre JLCPCB (BOM a CPL); ďalší výrobcovia a dodávatelia. XLSX má tučnú hlavičku, šírky stĺpcov a filter; čísla sú bez formátu (meny, jednotky). |
| V-02 | S | Kusovník s cenami je (Súbor → Export → Cena súčiastok, MCP `offers_set`, `offers_list`, `bom_cost`): ponuky dodávateľov sa držia s doskou (cena podľa množstva, sklad, minimum, krok), každý riadok sa kúpi tam, kde stojí spolu najmenej – množstevné zľavy, minimum a krok, kúpi aj viac kusov, keď sú spolu lacnejšie; rezerva pre osadzovanie, kurzy mien. Ponuky z tabuľky (akýkoľvek dodávateľ) a z vyhľadávacieho API Mouseru s kľúčom používateľa. Aj z Farnellu, TME a DigiKey (účty používateľa). Chýba: LCSC (nemá verejné API), Octopart/Nexar; naostro overiť so skutočnými účtami; v MCP sa ceny pýtať nedajú (len `offers_set`); výber dodávateľa podľa celkovej objednávky (doprava, viac riadkov u jedného dodávateľa). |
| V-03 | M | Tabuľka otočení podľa púzdra: hotové tabuľky pre JLCPCB a iných nie sú, riadky si píše používateľ. |
| V-04 | S | Panel: je pre obdĺžnikovú dosku s drážkami V-cut (Súbor → Vytvoriť panel, MCP `board_panel`), súčiastky si v kópiách nechávajú označenie. Do okrajových pásov sa dajú pridať tri značky pre kamery (aj na spodnú stranu, ak má doska súčiastky tam) a štyri technologické otvory (voľby v okne panelu, MCP `fiducials`, `tooling_hole`); rozmery a polohy sú bežné hodnoty, nie podľa konkrétneho výrobcu – pred objednávkou ich treba porovnať s jeho požiadavkami. Chýba: panel s frézovanými mostíkmi (pre dosky iného tvaru), rôzne dosky na jednom paneli; priamy formát pre vlastný softvér osadzovacieho automatu. |
| V-07 | S | IPC-2581C je (súbor `-ipc2581.xml` pri výrobných súboroch, MCP `export_ipc2581`): vrstvy so stackom, obrys s výrezmi, puzdrá a súčiastky, siete, meď po sieťach, maska, pasta, potlač, otvory, drážky, kusovník; všetkých 12 ukážkových dosiek prejde schémou IPC-2581C (xmllint), v programe výrobcu ani v prehliadači IPC-2581 overené nie je. Chýba: ODB++, text potlače ako písmo (teraz ťahy), rozliata meď ako obrysy (teraz ťahy výplne), impedancie a materiály v stacku. DXF export je (obrys, výrezy, otvory, kresby; Súbor → Export DXF, MCP `export_dxf`) – overený len rozborom súboru, v CAD programe ho treba otvoriť. Import obrysu z DXF je (Súbor → Importovať obrys z DXF, MCP `import_dxf`): čiary, krivky s oblúkmi, oblúky a kružnice, jednotky podľa výkresu; splajny, elipsy a bloky nečíta a so súborom zo skutočného CAD programu ho treba vyskúšať. |
| V-08 | S | Prehliadač Gerberov je (Súbor → Prehliadač Gerberov: súbory tejto dosky alebo ľubovoľné Gerber a vŕtacie súbory); číta aj makrá clôn cudzích súborov (kruh, čiara, obdĺžnik, obrys, mnohouholník, tepelný kríž, premenné a výrazy) a clony tvaru mnohouholníka; nevie moiré, blokové clony a opakovanie (AB, SR) – tie spočíta ako nepochopené. Výrez vnútri makra sa kreslí ako výrez v celom obraze, nie len v clone. Meria sa v ňom dvoma klikmi (chytá sa na stredy plôšok, otvory, konce čiar, rohy plôch a na hrany plôšok, čiar a plôch). Kalkulačky: straty tranzistora v polmoste (vedenie, spínanie z nábojov hradla, výstupný náboj, mŕtvy čas, budenie hradla; teplota prechodu s RDS(on) rastúcim s ňou, ohrev podľa Fosterovej siete) z polí súčiastky (EPC) – odhady, nie simulácia; spätné zotavenie protiľahlej diódy (pole QRR); straty trojfázového meniča s IGBT alebo IPM (vedenie, spínanie, zotavenie, teploty puzdra a prechodov) – zatiaľ bez Fosterovej siete IGBT a bez hodnôt v knižnici fab_IPM (treba ich z katalógových listov). Chýba koplanárne vedenie (hrúbku medi berú zo skladby dosky, prekov vrták a hrúbku dosky z dosky). |

## 3D

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| T-02 | M | Samostatné 3D okno: skratky príkazov (otočiť, prevrátiť, zmazať, zamknúť, zoskupiť, zobraziť všetko, vlastnosti) pracujú s výberom v ňom – overené testom s nasimulovaným prepnutím okien, na Windows treba vyskúšať naozaj. Nástroje (spoj, kreslenie) v 3D okne nie sú. |
| T-03 | S | Export do STEP je (Súbor → Export STEP, MCP `export_step`): doska s výrezmi a otvormi ako teleso, súčiastky so skutočným tvarom svojich modelov (rovinné plochy z trojuholníkov, každý model raz ako diel, súčiastky ako výskyty v zostave pomenované označením, s farbami), krabička. Zostáva: plochy modelov sú trojuholníky, nie pôvodné zakrivené plochy výrobcu (knižnica drží siete; pôvodný STEP by sa dal vložiť, keď je na disku), meď a potlač; obrys dosky a montážne otvory z ctrl3D. |
| T-04 | S | Kóty, ktoré držia hodnotu aj pri ďalších zmenách; kóty k plôškam, otvorom a hranám modelu. |
| T-05 | S | Krabička: veko a obdĺžnikové otvory v stenách a vo veku (okno vlastností krabičky – kláves E – aj MCP). Otvor pre vybranú súčiastku (konektor, spínač) sa vyreže jedným príkazom do najbližšej steny podľa tela jej 3D modelu (3D → Otvor v krabičke pre vybranú súčiastku, MCP `mech_opening_for`). Zostáva: okrúhle otvory; otvor sa berie podľa kvádra okolo modelu, nie podľa jeho skutočného tvaru, a pri viacerých krabičkách sa berie prvá. |
| T-06 | S | Kontrola kolízií: doska sa berie skutočným obrysom a výrezmi; súčiastky a diely sú stále kvádre okolo modelu (presný tvar siete trojuholníkov len pri vložených modeloch). |
| T-07 | V | Plátno a 3D kreslené grafickou kartou (teraz procesor). Doska sa medzitým kreslí 30× rýchlejšie aj procesorom (STMBL 5.0: 3,5 s → 0,12 s na snímku na pomalom dvojjadrovom stroji): spojitosť medi sa hľadá zametaním namiesto porovnania každej dvojice, chýbajúce spoje a obrysy medi sa pamätajú, kým sa meď nezmení, kreslí sa len to, čo je v okne, a kontrola dvorov preskočí súčiastky, ktorých dvory sú ďaleko. Grafická karta by pomohla najmä pri ťahaní na veľkých doskách (obrysy sa vtedy robia znova pri každom pohybe). |

## Import

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| I-01 | M | Import KiCadu: 3D modely puzdier sa dajú z knižníc (puzdro rovnakého mena) a inak zo súborov STEP, ktoré puzdro menuje, z priečinka projektu a z priečinkov modelov KiCadu na počítači (premenné KICADx_3DMODEL_DIR, obvyklé miesta inštalácie); súčiastka na spodku sa otočí o 180° ako jej plôšky (zistené na importovaných doskách STMBL, VESC, OpenESC). Model VRML (.wrl) sa nahrádza súborom .step rovnakého mena; samotný VRML sa nečíta. Neoverené so skutočnou inštaláciou KiCadu (tu nie je). |
| I-02 | M | Import KiCadu: vyplnený tvar v medi mimo puzdier sa prevezme ako rozliata meď jeho obrysu – drží odstup od iných sietí, takže pri nich môže vyjsť menší než nakreslený. |
| I-03 | M | Import KiCadu: vyskúšať na vlastných projektoch (zatiaľ tri ukážkové projekty KiCadu; kontrola v nich nájde už len jednotky nálezov). Šírka písma je len približná. |
| I-04 | V | Import z EAGLE (XML) a Altium Designer (.PrjPcb/.SchDoc/.PcbDoc) je; overené na jednom projekte z každého. Chýba: v Altium výplne, oblasti a texty dosky, hierarchické symboly listov, obrázky, staršie súbory Protel/ASCII; v EAGLE zbernice ako zbernice (prídu ako čiary), frézovanie (Milling), vrstvy tRestrict/tKeepout ako zakázané oblasti, staršie binárne súbory EAGLE 5. |

## Okno programu

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| O-01 | M | Overiť na Windows zmenu šírky bočných panelov. |
| O-04 | M | Predvoľby skratiek KiCad, Altium a EAGLE menia len hlavné klávesy (otočenie, prevrátenie, zobraziť všetko, kontroly); nástroje, ktoré tu nemajú príkaz v ponuke, sa nimi nenastavia. |
| O-05 | S | Okno je preložené do slovenčiny, češtiny, nemčiny, poľštiny, španielčiny, francúzštiny, taliančiny a ukrajinčiny. Preklady okrem slovenčiny nevidel rodený hovoriaci: treba ich prejsť a opraviť odborné výrazy. Ďalšie jazyky podľa záujmu. |
| O-06 | M | Inštalátory pre Linux (AppImage) a macOS (.dmg) vyrába CI. Chýba: podpis a notarizácia pre macOS (treba účet Apple Developer), balík .dmg pre Intel Mac (runner je arm64), balíky .deb/.rpm a Flathub. |
| O-07 | S | Všetko z 8. 12. 2026 ručne preklikať myšou; overené je testami a snímkami okna. |
| O-08 | S | Správca doplnkov. |
| O-09 | M | Automatické ukladanie a obnova po páde sú pre dosku so schémou; okno knižnice a rámčekov ukladá hneď, kópie nepotrebuje. Cesty s diakritikou na Windows zaisťuje manifest UTF-8 – Windows 10 staršie než 1903 ho nepoznajú (tam ostáva kódová stránka systému). Obnovu po páde preklikať na Windows (O-07). |

## Projekt ctrl32 eval

| Značka | Veľ. | Čo treba |
| --- | --- | --- |
| E-01 | V | Doska S3: prepojiť. Overené 15. 12.: chýbajúce siete zlyhajú aj pri prechode cez iné siete – cesty blokujú plôšky (súčiastky 0,15 mm od seba), nie preplnenie spojmi; ani vyjednávanie (PathFinder, 30 kôl), ani viac vytrhávania, ani jemnejšia mriežka (0,05 mm: 56 z 86) to nevyriešia. Automatické rozmiestnenie na obe strany dá 56 z 86 a 7 súčiastkam miesto nenájde. Treba rozhodnúť: menej súčiastok, väčšia doska, súčiastky aj na spodku, alebo HDI (mikroprekovy, prekovy v plôškach). Súčasné rozmiestnenie (94 z 96 súčiastok na prednej strane, 171 prekrytí dvorov) sa prepojiť nedá: autorouter spojí 48 z 86 sietí a viac pokusov o preloženie nepomáha (skúšané 10×, 30× a 100× viac). Pokus z 11. 12. 2026, neuložený do príkladu: nové rozmiestnenie na obe strany (`autoplace all, both_sides, rotate, channel 0,15, grid 0,25`) bez prekrytí a skratov, GND na In1 a +3V3 na In2 ako rozliata meď → 57 z 86 sietí, 56 nespojených spojov namiesto 180. Rozhodnúť: osadenie z oboch strán a vnútorné napájacie vrstvy; zvyšok prepojiť ručne alebo po R-07. |
| E-02 | V | Dosky PICO, RP, S31, P4: rozmiestnenie a prepojenie (sú len schémy). |
| E-03 | V | Nosná doska ctrl32. |
| E-04 | M | P4: overiť delič DCDC 100k/120k, FB_DCDC a EN_DCDC, vývod 54 VDD_HP_1 na 1,1 V. |
| E-05 | M | S31: overiť voľnosť GPIO. RP: zdieľanie MISO s C6. PICO je NRND. |
| E-06 | M | Flash WSON 6×5 a cievky 0402 sú predbežné; vybrať podľa miesta a prúdu. |
| E-07 | M | THVD1420 znesie na zbernici ±16 V (pôvodný THVD2410 ±70 V); tolerancia a záťaž kryštálov; objednávacie číslo ADS1115IRUGR. |
| E-08 | M | Určiť meraním: prispôsobenie antén a záťažové kondenzátory kryštálov. |
