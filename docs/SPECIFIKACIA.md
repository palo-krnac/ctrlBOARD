# ctrlBOARD: špecifikácia

Verzia dokumentu: 0.10 (december 2026). Dokument sa mení spolu s programom.

## 1. Cieľ

ctrlBOARD je bezplatný open-source program na návrh plošných spojov pre Windows, Linux a macOS. Od podobných programov sa líši dvoma vecami, ktoré sú v jadre od prvého dňa:

1. **Autorouter**, ktorý prepojí všetko, čo sa pri daných vrstvách a pravidlách prepojiť dá, a jeho výsledok vždy prejde kontrolou pravidiel.
2. **Server MCP**, cez ktorý AI agent ovláda program úplne: čo sa dá urobiť myšou, dá sa urobiť aj nástrojom MCP.

Program patrí do rodiny s ctrl3D (strojársky CAD) a zdieľa s ním technológiu, vzhľad a spôsob ovládania.

### Čo znamená „stopercentný“ autorouter

Žiadny router nevie prepojiť dosku, ktorá sa pri daných vrstvách, rozmiestnení a pravidlách fyzicky prepojiť nedá. Záväzok ctrlBOARD je preto tento:

- prepojí každý spoj, pre ktorý cesta existuje, aj za cenu vytrhnutia a nového ťahania iných spojov;
- nikdy nevyrobí chybu DRC;
- pri každom spoji, ktorý ostal, povie, ktorý vývod sa nepodarilo dosiahnuť a prečo, aby agent alebo človek vedel, čo zmeniť (posunúť súčiastku, pridať vrstvu, zúžiť cestu) a spustiť router znova.

## 2. Zásady

- **Open source, zadarmo.** Licencia GPL-3.0.
- **C++20, Qt 6, CMake**, rovnako ako ctrl3D. Jadro (model, router, DRC, MCP) Qt nepoužíva, takže beží aj bez okna a dá sa testovať samostatne.
- **Vrstvy.** Vyššia vrstva volá len vrstvy pod sebou: `core` → `io`, `drc`, `route` → `mcp` → `cli`, `app`.
- **Presnosť.** Všetky dĺžky sú celé nanometre. V rozhraní MCP a v okne sú milimetre (neskôr aj palce a mily).
- **Súradnice.** X doprava, Y hore, uhly proti smeru hodinových ručičiek. Zhoduje sa to s výrobnými súbormi aj s ctrl3D.
- **Jeden zdroj pravdy o medi.** DRC, prepojenosť aj router počítajú s tým istým zoznamom presných obrysov medi (`core/Copper.h`), takže sa nemôžu rozísť v tom, kde meď je.
- **Čitateľné súbory.** Doska aj knižnica sú textový JSON: dá sa porovnávať v Gite a číta ho aj iný program.
- **Jazyk.** Zdrojový kód a texty okna po anglicky; slovenčina a ďalšie európske jazyky ako preklady (rovnaký systém ako ctrl3D).
- **Ikony.** Tabler, čiernobiele.
- **Vzhľad výkresov.** Vlastná paleta, ktorou sa program odlišuje od iných, a technické písmo TGL 31034-1 ako predvolené; farby aj písmo sú nastaviteľné.

## 3. Model dosky

| Objekt | Vlastnosti |
| --- | --- |
| Doska | názov, počet medených vrstiev (1 až 32), obrys (uzavretý mnohouholník), pravidlá |
| Sieť | názov, voliteľná vlastná šírka cesty |
| Puzdro (súčiastka) | označenie, hodnota, názov v knižnici, poloha, otočenie, strana, „neosadzovať“, polia pre kusovník, vývody |
| Vývod | názov, typ (SMD, s otvorom, montážny otvor), tvar (kruh, obdĺžnik, ovál), poloha v puzdre, rozmer, otočenie, vŕtanie, sieť |
| Cesta | sieť, vrstva, začiatok, koniec, šírka |
| Prekov | sieť, poloha, priemer, vŕtanie; spája všetky vrstvy |
| Rozliata meď | sieť, vrstva, obrys (prázdny = celá doska), najmenšia šírka medi; výplň sa počíta |
| Pravidlá | izolačná vzdialenosť, šírka cesty, priemer a vŕtanie prekovu, odstup od okraja, najmenšia šírka a vŕtanie |

Pribudne (pozri plán): schéma, slepé a pochované prekovy, triedy sietí, diferenciálne páry, nespájkovacia maska, pasta, potlač, zakázané oblasti, 3D modely.

## 4. Knižnice

- ctrlBOARD má **vlastný formát knižníc** (`.ctrllib`): puzdrá aj symboly v jednom súbore, jedna súčiastka na riadok.
- **Polia súčiastky** sú voľné dvojice názov a obsah: výrobca, objednávacie číslo (mpn), dodávateľ, datasheet, popis, parametre, licencia, zdroj. Dajú sa pridávať v okne aj cez MCP. Nová súčiastka v schéme preberie polia svojho symbolu a nesie ich až do kusovníka.
- **Základná knižnica** vzniká v programe výpočtom a je vždy k dispozícii. Rozmery plôšok sú typické; treba ich overiť podľa datasheetu.
- **Knižnice výrobcov** sa prevádzajú z ich knižníc pre KiCad nástrojom `convert-kicad` s vyznačeným pôvodom, úpravou a licenciou v poliach každej súčiastky. K programu je pribalených len zopár knižníc (základná, Espressif), aby ostal malý; veľké knižnice sú **balíky knižníc**, ktoré sa sťahujú a inštalujú samostatne (inštalátor pre Windows, zip pre ostatné) do priečinka knižníc používateľa. Prvý balík: Würth Elektronik.
- **3D modely knižnice** sú v súbore `.ctrlmodels` vedľa knižnice: spoločné vrcholy, 16-bitové súradnice, farby po úsekoch. Model sa číta, až keď sa súčiastka položí na dosku.
- Z KiCadu sa prenesú vývody a plôšky, kresba symbolov, parametre, skryté vývody a zápis jedného vývodu pre viac plôšok. Pribudne potlač a obrys puzdier a 3D modely.
- Editor puzdier a symbolov sa bude ovládať podobne, ako sú používatelia zvyknutí z KiCadu.

Známe obmedzenia: pribalené knižnice sa pri štarte čítajú celé (asi 3 sekundy); zaoblené a vlastné tvary plôšok sa berú ako obdĺžniky.

## 5. Autorouter

### Teraz

- Mriežka (predvolene 0,1 mm), osem smerov, všetky medené vrstvy, prekovy cez celú dosku.
- Pre každú sieť sa do mriežky zapíšu prekážky zväčšené o izolačnú vzdialenosť a polovicu šírky cesty. Zväčšenie počíta aj s tým, že cesta medzi dvoma bodmi mriežky môže byť k prekážke o kúsok bližšie než v bodoch samotných, preto výsledok dodrží pravidlo presne.
- Hľadanie cesty A* od celého už prepojeného stromu siete k najbližšiemu neprepojenému ostrovu; cena zahŕňa dĺžku, zákruty a prekovy.
- Vývody a konce ručných ciest mimo mriežky sa pripoja krátkym úsekom, ktorý sa overí presným výpočtom.
- Prekov sa nedáva do SMD vývodu. Montážne otvory sú prekážka.
- Ručne nakreslené cesty a prekovy sa nemenia a router na ne nadväzuje.
- Poradie: najprv krátke spoje. Keď spoj neprejde, pretiahne sa cez hotové spoje tohto behu, tie sa vytrhnú a zaradia znova.
- **Pamäť sporných miest:** cela, cez ktorú sa jeden spoj pretlačil cez druhý, je odvtedy drahšia pre všetkých, takže sa spoje rozdelia na rôzne cesty.
- **Uhladenie:** po prepojení sa každý hotový spoj potiahne ešte raz so všetkými ostatnými na mieste; nová cesta sa nechá, len ak je kratšia alebo má menej prekovov.
- **Rozliata meď:** pred signálmi dostane každý vývod siete so zónou krátku cestu a prekov do medi. Signály sa ťahajú bez výplne a vrstva s cudzou zónou je pre ne drahšia. Potom sa meď rozleje okolo ciest a kusy medi aj zvyšné vývody sa pospájajú; ak sú zamurované signálmi, cesta sa pretlačí a tie signály sa potiahnu znova.
- Neprepojený spoj sa vráti s dôvodom.

Meranie na skúšobnej doske (dve puzdrá QFP-32 s rozstupom 0,8 mm, 20 súčiastok 0603, dva konektory, 44 sietí, 45 × 35 mm, 16 náhodných zapojení): na 2 vrstvách bez rozliatej medi aj s GND rozliatou na spodnej strane 16 zo 16 dosiek prepojených úplne, DRC čisté, 3 až 19 sekúnd. Na 4 vrstvách s GND a VCC na vnútorných vrstvách 4 zo 4.

### Ďalej

1. **Vyjednávané preťaženie naplno** (všetky siete sa ťahajú naraz a o sporné miesta „licitujú“). Pamäť sporných miest je prvý krok; na veľmi hustých doskách bude treba celú metódu.
2. **Tepelné mostíky** pri pripojení vývodov do rozliatej medi a hladký okraj výplne.
3. **Striktné uhly 45°** a odstránenie drobných zalomení pri vývodoch.
4. **Triedy sietí**: šírka, izolácia a prekov podľa triedy.
5. **Vyvedenie z BGA a jemných puzdier** (fanout), slepé a pochované prekovy.
6. **Diferenciálne páry**, dorovnanie dĺžok, riadená impedancia.
7. **Rýchlosť**: priebežná aktualizácia mriežky namiesto prepočtu pre každú sieť, viac vlákien.
8. **Interaktívny router** v okne: cesta pri ťahaní odtláča alebo obchádza ostatné.
9. Voliteľne externý router cez súbory DSN/SES.

## 5a. Schéma

- Schéma je súčasťou súboru dosky, takže jeden súbor drží celý návrh a jedna história krokov platí pre schému aj dosku.
- Súčiastka v schéme nesie vlastnú kópiu symbolu: schéma sa nezmení, keď sa zmení knižnica.
- Vývody sú na mriežke 2,54 mm; polohy sa prichytávajú na 1,27 mm, aby sa vývody, vodiče a návestia stretli presne.
- Siete: vývody, konce vodičov a návestia sa spájajú tam, kde sa dotýkajú. Koniec vodiča na inom vodiči je spoj, samotné kríženie nie. Rovnaké návestia a napájacie symboly s rovnakou hodnotou sú jedna sieť. Sieť sa volá podľa návestia alebo napájacieho symbolu, inak podľa vývodu („Net-(R1-2)“).
- Kontrola schémy: nepripojený vývod, dve mená na jednej sieti, vodič končiaci v prázdne, návestie mimo vodiča, zdvojené označenie, súčiastka bez puzdra.
- Prenos na dosku používa ten istý mechanizmus ako import netlistu: nové súčiastky sa odložia pod dosku, existujúce ostanú na mieste, z dosky sa nič nemaže.
- Agent nemusí kresliť vodiče: `sch_connect` spojí vývody menom siete. Vodiče sa dajú dokresliť pre čitateľnosť.

Známe obmedzenia: jeden list, žiadne zbernice ani hierarchia; súčiastka s viacerými jednotkami sa pri importe z KiCadu nakreslí ako jeden symbol; oblúky sa kreslia ako úsečky; schéma sa v okne zatiaľ len zobrazuje.

## 6. Kontrola pravidiel (DRC)

Teraz: izolačná vzdialenosť, skrat, odstup medi od okraja a od montážnych otvorov, meď mimo dosky, najmenšia šírka cesty, najmenšie vŕtanie prekovu, chýbajúce spoje.

Ďalej: otvor k otvoru, pokovený otvor k medi, prstenec prekovu, maska a pasta, potlač cez vývody, kolízie obrysov súčiastok, pravidlá podľa triedy siete a oblasti, hotové profily výrobcov dosiek.

## 7. MCP

- Server beží v `ctrlboard-cli mcp` (stdio, JSON-RPC 2.0) a priamo v otvorenej aplikácii (HTTP na 127.0.0.1, transport „streamable HTTP“), takže agent a človek pracujú na tej istej doske a majú spoločnú históriu krokov. Požiadavky z webových stránok aplikácia odmieta.
- Každá úprava ide cez tie isté vratné príkazy ako v okne. Úprava, ktorá zlyhá, nezmení nič.
- Chyby sú písané pre agenta: čo je zle a čo urobiť inak.
- Agent dosku aj vidí: `render_svg` vráti obrázok, `drc_check` a `airwires` štruktúrovaný stav.
- Zoznam nástrojov je v README. Pribudnú: triedy sietí, automatické rozmiestnenie.

## 8. Výstupy

### Kusovník (BOM)

Teraz: CSV, rovnaké súčiastky zoskupené (hodnota, puzdro, výrobca, MPN, dodávateľ, objednávacie číslo), označenia zoradené prirodzene (R2 pred R10), neosadzované súčiastky zvlášť s príznakom DNP.

Ďalej: varianty osadenia, kontrola chýbajúcich MPN, export XLSX, šablóny pre výrobcov a dodávateľov, ceny a dostupnosť od dodávateľov.

### Osadzovací automat

Teraz: CSV so stredom súčiastky v mm, otočením a stranou; a súbor `.pos` pre OpenPnP (File → Import Board → KiCAD .pos), horná a dolná strana zvlášť. Len osadzované SMD súčiastky.

Ďalej: korekcia otočenia podľa puzdra, referenčné značky (fiducials), panel, priamy formát pre vlastný riadiaci softvér osadzovacieho automatu.

### Výroba dosky

Teraz: Gerber (RS-274X s atribútmi X2) pre medené vrstvy, nespájkovaciu masku, pastu a obrys; vŕtanie Excellon, pokovené a nepokovené otvory zvlášť. Súbory sú overené nezávislým čítačom formátu Gerber.

Ďalej: potlač, netlist IPC-D-356 na elektrický test, ZIP pripravený pre výrobcu, nastaviteľné zväčšenie masky a zmenšenie pasty.

### 3D

Doska je v 3D tá istá doska ako v 2D, nie zvláštny prehliadač: jedno tlačidlo (klávesy 3 a 2) prepne plátno, pohľad ostane na tom istom mieste a v tej istej mierke. Pri pohľade presne zhora sa 3D obraz kryje s 2D.

Teraz:

- Doska vyzerá ako v skutočnosti: zelená maska, béžová hrana, pocínované plôšky.
- Súčiastka je jej 3D model zo súboru STEP, s farbami zo súboru. **Súčiastka bez modelu sa v 3D nekreslí** a nevstupuje do kontroly kolízií; nič sa nevymýšľa. Iné formáty modelov (WRL) sa nepoužívajú.
- STEP číta Open CASCADE. Model sa prevedie na trojuholníky a uloží do knižnice aj do dosky, takže doska sa otvorí aj tam, kde STEP súbor nie je.
- Modely majú základná knižnica (z knižnice KiCadu), Espressif a balík Würth Elektronik (zo súborov STEP výrobcov).
- Mechanické diely, ktoré sa v 2D nezobrazujú a nejdú do výrobných podkladov: kváder, krabička na mieru doske (vanička otvorená zhora) a model zo súboru STEP alebo STL. Dajú sa spriehľadniť.
- Kóty medzi doskou, súčiastkami a dielmi v osiach X, Y a Z, od stredu, od hrany alebo od vnútra steny krabičky. Kóta vždy ukazuje skutočnú vzdialenosť; keď dostane hodnotu, presunie vec na svojom konci. Doska sa nehýbe nikdy.
- Kontrola kolízií: telesá súčiastok navzájom, so stenami a dnom krabičky, s trojuholníkmi modelu STL; doska, ktorá sa do krabičky nezmestí.
- Obraz kreslí program sám, bod po bode, bez grafickej karty: okno, MCP a testy dostanú rovnaký obraz na každom počítači. Agent dostane obrázok PNG.

Ďalej: kóty, ktoré držia hodnotu aj pri ďalších zmenách, veko krabičky a otvory v stenách, STEP osadenej dosky pre ctrl3D, obrys dosky a montážne otvory z ctrl3D.

## 9. Aplikácia (Qt 6)

- Jedno okno: plátno dosky, po stranách ukotviteľné panely (vlastnosti vybraného objektu, vrstvy, siete, chyby DRC).
- Vlastnosti sa menia priamo v paneli, bez dialógov.
- Prepínanie 2D a 3D v tom istom okne.
- Plátno kreslené grafickou kartou; 3D náhľad, nastavenia, farebné schémy, skratky a preklady spoločné s ctrl3D.
- Klávesové skratky nastaviteľné, s hotovými predvoľbami pre ľudí zvyknutých na iné programy.
- Inštalátory pre Windows, Linux a macOS.

## 10. Plán

| Míľnik | Obsah |
| --- | --- |
| **M0** (hotové) | Jadro, súbory, import puzdier z KiCadu, autorouter s vytrhávaním, DRC, MCP, SVG, BOM, osadzovací súbor, testy, CI. |
| **M1** (rozpracované) | Hotové: Gerber, Excellon, import netlistu z KiCadu, výstup pre OpenPnP, rozliata meď, pamäť sporných miest a uhladenie v routeri. Ostáva: triedy sietí, tepelné mostíky, potlač. |
| **M2** (rozpracované) | Hotové: okno s plátnom a panelmi, výber a presun súčiastok, ručné kreslenie ciest, MCP nad otvorenou doskou, balík a inštalátor pre Windows. Ostáva: plátno kreslené grafickou kartou, interaktívny router, autorouter na pozadí, okno nastavení so skratkami, ostatné jazyky. |
| **M3** (rozpracované) | Hotové: model schémy, výpočet sietí a kontrola, zabudované symboly a symbol zo zoznamu vývodov, import symbolov z KiCadu, prenos na dosku, celé cez MCP, kreslenie myšou v okne. Ostáva: viac listov, zbernice, prenos zmien z dosky späť do schémy, súčiastky s viacerými jednotkami. |
| **M4** (rozpracované) | Hotové: 3D pohľad v tom istom plátne, telesá súčiastok, krabička a modely STL, kóty, ktoré presúvajú súčiastky, kontrola kolízií, celé cez MCP. Ostáva: editor puzdier, skutočné modely súčiastok, STEP, kóty kliknutím na hrany. |
| **M5** | Diferenciálne páry, dĺžky, BGA, automatické rozmiestnenie. |

### Požiadavky zo 7. 12. 2026 (poradie práce)

Zatiaľ nič z tohto nie je hotové, pokiaľ to nie je výslovne napísané.

1. **Puzdrá so všetkými vrstvami ako v KiCade** – rozpracované.
   Hotové: puzdro nesie kresby na vrstvách F/B SilkS, Fab, CrtYd, Adhes, Paste, Mask a Dwgs, Cmts, Eco1, Eco2,
   Edge.Cuts, Margin (čiary, kružnice, oblúky, mnohouholníky, texty s `${REFERENCE}` a `${VALUE}`); načítajú sa
   z `.kicad_mod`, ukladajú do knižnice aj do dosky, kreslia sa v okne dosky, v obrázku SVG a potlač aj v 3D;
   potlač ide do Gerberu (`F_SilkS`, `B_SilkS`); pribalené knižnice Basic, Espressif a ctrlLIBRARY kresby majú
   (príkaz `ctrlboard-cli footprint-graphics`); cez MCP sa dajú zadať v `footprint_define`.
   Doplnené: úprava kresieb v editore puzdier (tabuľka + kresba, tlačidlo Dvor), zapínanie vrstiev v paneli
   Vrstvy, texty potlače v 3D a v Gerberi (vlastné čiarové písmo), kontrola dvorov v DRC.
   Chýba: kreslenie myšou priamo v kresbe puzdra, úprava rohov mnohouholníka, kresby v balíku Würth
   (treba ho znovu zostaviť).
2. **Plnohodnotný editor schémy** – zvislý panel nástrojov vľavo ako v KiCade (výber, súčiastka,
   napájacia značka, vodič, zbernica, menovka, spoj, text, nezapojený vývod), výber oknom, kopírovanie,
   pravouhlé vodiče pri posune. **Hotové.** Zbernica je zatiaľ len kresba: signály sa do nej nezapájajú
   menom `D[0..7]`, to príde s hierarchickými listami.
3. **Rámik schémy a editor rámika** – rohová pečiatka s poliami (názov, číslo, revízia, dátum, autor),
   vlastné rámiky. **Hotové**: okno List a rámik (tlačidlo v paneli schémy), rámiky ako súbory `.ctrlframe`
   v priečinku používateľa, papier A5–A0, zóny. Chýba: logo ako obrázok, číslovanie listov (príde s bodom 4).
4. **Hierarchické listy** – list v liste, vývody listu, viac listov v projekte. **Hotové**: rámček listu
   s vývodmi, ľubovoľná hĺbka, siete cez listy, číslovanie listov v pečiatke. Chýba: zmena veľkosti rámčeka
   myšou, ten istý list použitý viackrát, zbernice cez vývody listu, kopírovanie rámčekov.
5. **Nastavenie dosky a pravidlá** – všetky pravidlá na jednom mieste (medzery, šírky, prekovy, otvory,
   okraj, triedy spojov), úplná kontrola DRC so zoznamom hlásení a ich závažnosťou.
   **Hotové**: okno Nastavenie dosky (pravidlá, triedy sietí, váhy nálezov), 15 druhov nálezov so závažnosťou.
   Chýba: pravidlá pre dvojice (diferenčné páry, dĺžky), zoznam vylúčených nálezov, kontrola dvora presným
   obrysom (teraz obdĺžnik okolo dvora), texty potlače cez vývody.
6. **Knižnica súčiastok** – súčiastka = schematická značka + puzdro + 3D model; kategórie súčiastok,
   kategórie puzdier a kategórie 3D modelov; cesty ku knižniciam v nastavení relatívne k inštalácii.
   **Hotové**: strom kategórií pre značky, puzdrá a 3D modely, zoskupenie aj podľa knižnice, kontrola
   súčiastky ako celku, priečinky knižníc relatívne k inštalácii. Chýba: náhľad 3D modelu priamo v knižnici,
   presun súčiastky medzi kategóriami ťahaním.
7. Vzhľad schémy: vodič zelený (hotové), skupina vodičov modrá (hotové),
   značky GND v jednej rovine, rezistory európske, cievky oblúčikmi (hotové).
8. Inštalátory sa nezostavujú pri každej zmene, len na vyžiadanie alebo pri značke verzie (hotové).

## 10a. Porovnanie s funkciami KiCadu (7. 12. 2026)

Všetko rozrobené, obmedzené a neoverené je v jednom zozname: [OTVORENE.md](OTVORENE.md).

Zoznam toho, čo má KiCad (editor schém, editor dosiek, knižnice, výstupy), a stav v ctrlBOARDe. Chýbajúce veci sa
dopĺňajú v poradí uvedenom pod tabuľkou. Stav je odhad podľa toho, čo je v programe k tomuto dňu; nie je to výsledok
testu funkciu po funkcii.

| Oblasť | Funkcia KiCadu | ctrlBOARD |
| --- | --- | --- |
| Schéma | vodiče, menovky, napájacie značky, značky nezapojené, poznámky | má |
| Schéma | hierarchické listy, rám listu s rohovou pečiatkou, editor rámov | má |
| Schéma | zbernice | kreslenie má; rozklad zbernice na siete chýba |
| Schéma | kontrola elektrických pravidiel (ERC) s typmi vývodov | má (od 8. 12. 2026): dva výstupy na sieti, napájací vstup bez zdroja, vstupy bez budiča, zapojený vývod „nezapojený“. Typy majú značky dovezené z KiCadu aj knižnice dodané s programom (1 119 značiek) a základné značky R, C, L, D; značky v starších súboroch dosiek ich nemajú |
| Schéma | súčiastky s viacerými jednotkami (hradlá, operačné zosilňovače) | má (od 8. 12. 2026) |
| Schéma | automatické číslovanie označení | má (od 8. 12. 2026): nové súčiastky alebo všetky znova, puzdrá na doske idú s nimi |
| Schéma | hľadanie a nahrádzanie | chýba |
| Schéma | prenos zmien z dosky späť do schémy | chýba |
| Schéma | simulácia SPICE | chýba |
| Schéma | tlač a PDF | PDF má (všetky listy a doska v jednom súbore, od 8. 12. 2026); tlač chýba |
| Doska | ručné kreslenie spojov, prekovy, rozliata meď | má |
| Doska | interaktívny router, ktorý odtláča spoje (push and shove) | chýba |
| Doska | autorouter | má (KiCad nemá) |
| Doska | diferenciálne páry, ladenie dĺžok | chýba |
| Doska | tepelné mostíky, slzy pri plôškach (teardrops) | má (od 8. 12. 2026); slzy sa po zmene spojov pridávajú znova ručne |
| Doska | zakázané oblasti | má pre meď (od 8. 12. 2026), zadané ako obdĺžnik alebo cez MCP mnohouholník; kreslenie myšou a zákaz súčiastok chýba |
| Doska | oblasti s vlastnými pravidlami | chýba |
| Doska | triedy sietí, nastavenie dosky, kontrola pravidiel | má (15 druhov kontrol); vlastné pravidlá textom chýbajú |
| Doska | skladba vrstiev, slepé a zapustené prekovy, mikroprekovy | len hrúbka dosky a priechodné prekovy |
| Doska | výber viacerých súčiastok, zarovnanie, rovnomerné rozmiestnenie, pole, zamknutie | má (od 8. 12. 2026) |
| Doska | skupiny, zamknutie spojov a prekovov | chýba |
| Doska | kóty a kresby na vrstvách dosky | čiastočne (kóty v 3D, kresby v puzdrách) |
| Knižnice | editor značiek a puzdier, kategórie, 3D modely STEP | má |
| Knižnice | sprievodca puzdrami (generátor z rozmerov) | chýba |
| 3D | pohľad s modelmi, kontrola kolízií | má |
| 3D | export dosky do STEP | chýba |
| Výstupy | Gerber, vŕtanie, osadzovací súbor, zoznam súčiastok | má |
| Výstupy | IPC-2581, ODB++, DXF | chýba |
| Import | puzdrá, značky a netlist z KiCadu | má |
| Import | celé projekty KiCadu (.kicad_sch, .kicad_pcb) | má (od 8. 12. 2026; všetky vrstvy; bez 3D modelov a vyplnených tvarov v medi, výrezy v doske len nakreslené) |
| Import | Eagle, Altium | chýba |
| Nástroje | prehliadač Gerberov, kalkulačky, správca doplnkov | chýba |
| Automatizácia | skripty v Pythone | namiesto nich MCP |

Poradie dopĺňania: ~~1. zarovnanie, pole a zamknutie súčiastok~~ (hotové); ~~2. PDF schémy a dosky~~ (hotové); ~~3. tepelné mostíky a slzy~~ (hotové);
~~4. zakázané oblasti~~ (hotové pre meď); ~~5. ERC s typmi vývodov a automatické číslovanie~~ (hotové); ~~6. súčiastky s viacerými jednotkami~~ (hotové);
~~7. import projektov KiCadu~~ (hotové); 8. interaktívny router (obchádzanie hotové, odtláčanie ostáva); 9. diferenciálne páry a dĺžky (dĺžky sietí, rozpoznanie párov, kontrola rozdielu a meander hotové; spoločné vedenie páru ostáva); 10. skladba vrstiev a slepé prekovy;
11. export STEP; 12. IPC-2581 a ODB++; 13. simulácia.

## 11. Známe obmedzenia

- Prekovy sú len cez celú dosku a majú jeden rozmer z pravidiel.
- Obdĺžnikový vývod otočený inak než o násobok 90° sa počíta ako kruh okolo neho (bezpečné, ale zaberá viac miesta). Zaoblený obdĺžnik sa počíta ako obdĺžnik.
- Rozliata meď sa na vývody pripája naplno, bez tepelných mostíkov, a jej okraj je jemne zúbkovaný (skladá sa z vodorovných pásov).
- Router prepočíta mriežku pre každú sieť, takže na veľkých doskách je pomalý.
- Z KiCadu sa zatiaľ importujú len vývody puzdier a netlist; potlač, symboly a 3D modely nie.
- Výrobné súbory nemajú potlač a prekovy sú vždy zakryté maskou.
- Okno kreslí dosku procesorom, nie grafickou kartou; na veľmi veľkých doskách bude pomalé.
- Autorouter spustený z okna alebo cez MCP beží v hlavnom vlákne: okno počas neho nereaguje.
- Ručne kreslená cesta nekontroluje pravidlá počas kreslenia; chyby ukáže až Kontrola pravidiel.
- Kontrola kolízií berie súčiastku ako kváder okolo jej modelu, nie presný tvar.
- Balík knižníc sa načíta pri štarte programu; inštalácia balíka priamo z programu (stiahnutie a rozbalenie) zatiaľ nie je.
- Doska sa pri kontrole kolízií berie ako obdĺžnik okolo obrysu.
- Kóta hodnotu nedrží: po ďalšom presune ukáže novú vzdialenosť. Kótuje sa k hranám a stredom vecí, nie k jednotlivým plôškam, otvorom či hranám modelu.
- 3D obraz počíta procesor: pri veľkých modeloch STL (státisíce trojuholníkov) bude otáčanie pomalé.
- Pri presune súčiastky v schéme sa vodiče natiahnu šikmo, neprekreslia sa do pravých uhlov. Výber je po jednom kuse, bez výberu oknom a bez kopírovania.
- Preložená je len slovenčina.

## Čo ukázala doska ctrl32 eval S3 (7. 12. 2026)

Hustá štvorvrstvová doska 43 × 23 mm s 96 súčiastkami je pre autorouter zatiaľ priveľa: pri súčiastkach
na oboch stranách prepojí 215 z 278 spojení, pri jednostrannej doske (všetko hore, natesno) 195 z 278.
Treba doplniť:

- prekov sa nesmie položiť tak blízko iného, že stena medzi otvormi je tenšia ako pravidlo (kontrola to už hlási)
- únik z puzdier QFN s rozstupom 0,4 mm krátkymi úsekmi a prekovmi mimo plôšok
- lepšie využitie vnútorných vrstiev pre signály tam, kde je rozlievaná meď
- rozmiestnenie, ktoré necháva kanály pre spoje (teraz ide len po dvoroch)

