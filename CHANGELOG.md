# Zmeny vo vydaniach

Verzie sa číslujú MAJOR.MINOR.PATCH. Kým je program pred verziou 1.0, MINOR znamená nové funkcie a PATCH opravy; formát súborov sa môže medzi verziami MINOR zmeniť.

## Nevydané

### Nové meno: ctrlEDA
- **Program sa volal ctrlBOARD, odteraz je to ctrlEDA.** Repozitáre sú v organizácii [ctrlEDA](https://github.com/ctrlEDA): program v `ctrlEDA`, knižnice v `ctrlEDA_library`.
- **Súbory ostávajú:** dosky majú ďalej príponu `.ctrlboard` a knižnice `.ctrllib`, otvoria sa bez prevodu.
- **Pri prvom spustení** program prevezme nastavenia, vlastné súčiastky, balíky knižníc, doplnky aj kópie na obnovu. Projekty v priečinku `Dokumenty/ctrlBOARD` ostanú, kde sú.
- **Inštalátor pre Windows** nahradí starý program aj jeho odkazy.
- Premenné prostredia sa začínajú `CTRLEDA_` namiesto `CTRLBOARD_`, program pre príkazový riadok je `ctrleda-cli`. V agentovi (MCP) treba pridať server pod novým menom, adresa a kľúč ostávajú.

### Obrys dosky ako v KiCade
- **Čo je nakreslené na Edge.Cuts, je doska.** Vrstva vybraná v paneli Vrstvy platí aj pre kreslenie; doteraz sa napriek nej kreslilo na F.SilkS. Len čo sa čiary uzavrú, sú obrysom s rozmermi, ďalšie tvary vo vnútri sú výrezy. Platí to aj pre kresbu, ktorú na Edge.Cuts presuniete, vložíte alebo ju tam nakreslí agent.
- **Prvý nakreslený tvar nahradí predvolený obrys 100 x 80 mm** novej dosky. Doteraz sa menší tvar vo vnútri bral ako výrez. Tvar okolo súčiastok a spojov je vždy obrys.
- **Neuzavreté konce** sú označené červeným krúžkom a kontrola pravidiel povie, kde a aká veľká je medzera. Konce do 0,01 mm sa spoja samy.
- **Šikmá čiara** sa dá dotiahnuť na koniec inej čiary aj vtedy, keď leží na mriežke; predtým ju odtiahol uhol 45°.
- **Spraviť z výrezu obrys dosky**: v ponuke pravého tlačidla na výreze.
- **Nová doska** otvorí rovno dosku, neostane na úvodnej stránke.

### Tvar dosky z DXF a DWG
- **DWG** z AutoCADu R13 až po najnovšie (2018 a novšie verzie) sa číta priamo, bez ďalšieho programu. Staršie treba uložiť ako DXF.
- **Okno importu** s náhľadom: vrstvy výkresu, jednotka, umiestnenie, spojenie medzier a výsledný rozmer s počtom výrezov. Nájdete ho v ponuke obrysu dosky, v Súbor → Import a stačí aj pretiahnuť súbor do okna.
- **Číta aj** elipsy, krivky (spline), bloky vrátane opakovaných a zrkadlených a čiary nakreslené dvakrát.
- **Čiary na vrstvu**: výkres sa dá vložiť aj ako kresba, napríklad na Dwgs.User alebo potlač.

### Krabičky
- **Krabičky majú vlastnú knižnicu** `Enclosures` a vlastné okno (3D > Vložiť krabičku): hľadanie, náhľad v 3D, výber miesta pre dosku. Na druhej karte ostáva krabička podľa vlastných rozmerov.
- **Jedna krabička pre viac dosiek** (3D > Dosky v krabičke): krabička môže mať viac miest, ležiacich aj stojacich. Doska sa dá presunúť na iné miesto, pre ďalšie miesto sa vyrobí nová doska so správnym tvarom alebo sa vyberie hotový súbor. Ostatné dosky vidno v 3D aj so súčiastkami a Kontrola kolízií ich berie do úvahy. Keď sa zmenia, obnovia sa samy.
- **Knižnica apra Rail DB** (`Enclosures/apra_Rail_DB`): 56 krabičiek na DIN lištu s 1 až 12 modulmi, každá s 10 miestami pre dosky PCB1 až PCB6, a 14 čelných panelov do kusovníka. Rozmery sú z katalógu, 3D modely sú originály apra-norm a z nich sú odčítané aj polohy dosiek a dier na skrutky. Typy, ktorých originál chýba, majú zjednodušený model a píše sa to v ich poliach.
- **Karta sa dá vytrhnúť myšou** a pustiť na druhom monitore, kde sa otvorí vo vlastnom okne: doska, schéma, knižnica aj otvorené súbory. Rovnako sa dá vytiahnuť Schéma, Doska, 3D alebo Knižnica zo stromu projektu. Zavretím okna sa vráti späť.
- **Knižnica Hammond 1551V** (`Enclosures/Hammond_1551V`): všetkých 21 vetraných krabičiek, teda 7 veľkostí (40 x 40 až 80 x 80 mm, okrúhle 45, 60 a 80 mm) v čiernej, sivej a bielej. Každá má tvar najväčšej dosky s výrezmi pre západky, štyri diery na skrutky a originálny 3D model Hammond aj so západkami, stĺpikmi a nápismi vnútri.
- **3D sa otáča úplne dookola**: bez zarážky pri pohľade zhora a zdola. Posun a priblíženie fungujú aj pri pohľade zboku. Ťahanie po krabičke otáča pohľad, krabička sa už neposunie. V rohu 3D je lišta Pohľad (z rohu, zhora, zdola, spredu, zozadu, zľava, sprava), to isté je v ponuke 3D.
- **Rez v 3D**: dosku aj krabičku rozreže rovina naprieč X, Y alebo Z, posuvníkom alebo číslom v mm. Steny v reze sú plné, na doske vidno laminát a pokovené diery. Druhú stranu odoberie jedno tlačidlo.
- **Priehľadnosť v 3D**: zvlášť pre krabičku, súčiastky a dosku. Pri priehľadnej doske ostávajú spoje a plôšky viditeľné.
- `render_3d` (MCP): rez (`section_axis`, `section_at`, `section_flip`), priehľadnosť a pohľad z ktorejkoľvek strany.
- **STEP z Autodesk Inventor**: súbor, v ktorom vzťahom medzi dielmi chýba len názov, program odmietol ako poškodený. Teraz ho načíta.
- **Krabička dá doske tvar.** Vložte ju cez Vložiť puzdro alebo ju nakreslite v schéme: doska dostane jej obrys a diery a krabička sa zamkne. Obrys môžete potom zmenšiť; späť ho vráti „Obrys z označeného puzdra“ v ponuke pravého tlačidla. To funguje pri každom puzdre s tvarom dosky na Edge.Cuts.
- **V 3D je krabička priehľadná** a kontrola kolízií povie, či súčiastka narazí do steny alebo krytu. V kusovníku je, v súbore pre osadzovací automat nie.
- **Diery bez medi** majú na doske tenký okraj, predtým neboli vidieť.
- Opravené: cez priehľadné telesá v 3D presvital predošlý obraz dosky.

### Príklady ZX Spectrum
- **Pôvodná doska Sinclair Issue Two z roku 1982** (Súbor → Príklady): súčiastky na pôvodných miestach, potlač a 3D. Bez spojov a schémy, tie nemá ani zdroj.
- **Sizif-512**: moderný klon so skutočným Z80 do pôvodnej krabice 48K, schéma aj doska.

### Import z KiCadu
- **Závažnosti a výnimky kontroly** sa preberajú z projektu: čo autor označil ako skontrolované alebo ako upozornenie, je tak aj tu.
- **Viac 3D modelov jedného puzdra**, napríklad čip v pätici; doteraz sa bral len prvý.
- **Modely premenované v KiCade 10** (Male/Pins, Female/Socket, Kathode/Cathode) sa nájdu aj pre staršie projekty.
- **Tvary nakreslené naraz na medi aj v maske** (zlaté kontakty) sa už nestratia a v 3D sú holé.
- **Plochy na vrstvách User.1 a ďalších** prídu ako obrys, vyplnené zakrývali dosku.
- **Text s hodnotou uprostred** („3x${VALUE}“) sa na doske vypíše celý, aj s ostatnými poľami súčiastky.

### Kontrola a 3D
- **Spoj, ktorý končí vo vyliatej medi** svojej siete, sa už nehlási ako končiaci v ničom.
- **Odstup od dier bez medi** má rovnakú toleranciu ako KiCad (0,005 mm).
- **Plné tvary potlače** (logá, nápisy) sú v 3D plné, predtým mali len obrys.

### Balíky knižníc
- **Prevod veľkej knižnice s 3D modelmi** drží v pamäti len jeden model, nie všetky: tlmivky Würth potrebujú 0,5 GB namiesto vyše 5 GB. Na tom padal balík Würth Elektronik pri vydaní.

## 0.8.0 – 2026-12-25

### Schéma: siete a import z KiCadu
- **Závažná chyba opravená: úprava schémy mohla rozpojiť sieť.** Kde sa v jednom bode stretávali štyri vodiče, prvá úprava ich spojila do dvoch čiar, ktoré sa už len križovali. Týkalo sa to najmä schém z KiCadu. Schémy upravované staršou verziou skontrolujte (Kontrola schémy, F10).
- **Otočenie a zrkadlenie zapojenej súčiastky** už nespojí jej vodiče nakrátko. Vodiče idú s vývodmi, aj pri obvodoch s desiatkami vývodov: program ich nakreslí nanovo okolo značiek a cudzích vodičov, takže zapojenie ostane rovnaké. Len keď otočený vývod dopadne na cudzí vodič, ostanú vodiče na mieste a konce sú vyznačené.
- **Závažná chyba opravená: posunutie mohlo spojiť dve siete.** Keď sa pri ťahaní súčiastky, rámčeka listu alebo celého výberu dva vodiče zlomili na tom istom mieste, spojili sa. Vodiče sa teraz už počas ťahania vedú tak, aby zapojenie ostalo rovnaké. Vývod položený priamo na cudzí vodič sa s ním ďalej spojí.
- **Otočenie a zmena veľkosti rámčeka listu** berú vodiče so sebou.
- **Súčiastka odtiahnutá od vývodu, ktorého sa priamo dotýkala,** s ním ostane spojená vodičom.
- **Ponuka pravého tlačidla** na doske a v schéme: príkazy pre to, na čo sa kliklo, aj s klávesmi. Zo súčiastky na doske sa dá prejsť na jej značku v schéme a späť. Ťahanie pravým tlačidlom ďalej posúva pohľad.
- **O list vyššie** ide Alt+Backspace, ako v KiCade.
- **Označenia a hodnoty z KiCadu** majú pôvodnú veľkosť, natočenie a miesto, takže sa neprekrývajú. Pri otočení idú so súčiastkou. Výška písma sa dá nastaviť vo vlastnostiach súčiastky.
- **Poznámky** majú veľkosť ako v KiCade a môžu byť tučné a kurzívou.
- **Obrázky** zo schém KiCadu do verzie 7 majú správnu veľkosť; texty vo vnútri značiek sa už nestratia.
- Na napájacích značkách z KiCadu sa už neukazuje štvorček voľného konca.

### Editor značiek a puzdier
- **Nástroje sú pri obrázku**: vývody a plôšky sa kladú klikaním (P), čísla idú samy a R ich otočí ešte pred položením; čiara, obdĺžnik, kruh, oblúk, mnohouholník a text sa kreslia myšou a pri kreslení ich je vidno.
- **Výber viacerých vecí** rámom alebo so Shiftom; spolu sa posúvajú, otáčajú (R), zrkadlia (X, Y), kopírujú (Ctrl+D) a mažú. Dvojklik alebo E ide na riadok v tabuľke, pravé tlačidlo má ponuku a ťahaním posúva pohľad.
- **Neuložené zmeny sa nestratia**: pred otvorením inej súčiastky a pred zatvorením programu sa editor opýta.
- **Opravené:** oblúk značky vyklenutý na druhú stranu sa pri úprave v tabuľke zmenil na čiaru. Text v značke sa dá vybrať a prepísať.

### Ponuka Doska
- Bola dlhšia než obrazovka. Príkazy sú teraz v skupinách Súčiastky, Vedenie spojov, Rozliata meď, Zakázané oblasti a oblasti s pravidlami a Kresliť; klávesy sa nezmenili.

### Panel, kusovník a tlač
- **Panel** má živý náhľad a výsledný rozmer; keď sa nedá vyrobiť, hneď povie prečo. Polia, ktoré pre zvolené delenie nič nerobia, sú skryté. Zapísaný panel sa rovno otvorí.
- **Opravené:** rozliata meď všetkých kópií panela sa mohla kresliť na jednom mieste. Výrobné súbory boli správne.
- **Kusovník a ceny** (Súbor → Export, Doska → Súčiastky, strom projektu): výrobca, číslo výrobcu, LCSC a číslo dodávateľa sa píšu priamo do tabuľky, naraz pre všetky rovnaké súčiastky, na doske aj v schéme. Bunky sa dajú kopírovať do tabuľkového programu a späť, Ctrl+Z ich vráti. Dá sa ukázať len to, čomu číslo chýba, a vybrať variant osadenia. Uloží kusovník, kusovník pre JLCPCB alebo PCBWay a tabuľku s cenami. Účty dodávateľov sú schované, kým ich netreba.
- **Varianty osadenia**: hľadanie podľa označenia a hodnoty, zobrazenie len toho, čo sa líši od dosky, vynechanie viacerých vybraných súčiastok naraz a duplikovanie variantu.
- **Tlač a PDF** (Ctrl+P, aj na doske): náhľad stránok, listy schémy, celá doska, osadzovacie výkresy oboch strán a každá vrstva tak, ako sa vyrobí. Mierka 1:1 až 10:1, farebne alebo čierne na bielom, zadná strana pri pohľade zozadu. Predtým bola v PDF doska len na jednej stránke na čiernom pozadí a vytlačiť sa nedala.
- **`ctrlEDA --pdf súbor.pdf projekt`** berie aj projekty KiCadu, EAGLE, Altia a EasyEDA. Predtým pri nich čakal na zatvorenie okna s chybou.

### Ťahanie spojov na hustej doske
- **Meď je vidno**: počas ťahania spojov texty a obrysy súčiastok stíchnu (Nástroje → Pri ťahaní spojov stlmiť texty a obrysy). Pri výbere je stlmené to, čo patrí druhej strane dosky.
- **Spoj ide tak ďaleko k myši, ako sa dá**, tak ako v KiCade. Predtým bola na nedostupnom mieste len červená čiara cez prekážky. Nájde aj úzke medzery medzi spojmi.
- **Šírka nového spoja** z plôšky je taká, akou je nakreslená väčšina siete, keď sa od pravidiel líši.
- **Autorouter** skúsi siete bez cesty ešte raz na jemnejšej mriežke; jedna sieť na doske s rozliatou meďou trvá asi tretinu času. Dôvody, prečo sieť nevedie, sú v jazyku programu, tak isto pri ladení dĺžky a paneli.
- **Kvapky (teardrops) z KiCadu** sa pri importe kladú nanovo ako vlastné. Predtým bola každá samostatnou rozliatou plochou v zozname. Kvapky nie sú dlhšie ako 1 mm ani širšie ako 2 mm.

### Práca na skutočnom projekte
- **Projekty KiCadu, EAGLE, Altia a EasyEDA** sa otvoria aj dvojklikom („Otvoriť v programe“) a cez Súbor → Otvoriť. Predtým len cez Import alebo pretiahnutím.
- **Ponuka obnovenia práce** po páde príde pred otvorením projektu a neprepíše ho.
- **Panel Vlastnosti** ukáže vybranú súčiastku hneď navrchu; stav dosky a filter výberu sú tam, keď nie je vybraná.
- **Pri presune súčiastky** vidno čiary k miestam, kam patria jej spoje, aj na hotovej doske s malými plochami medi.
- **Texty na doske vyzerajú tak, ako sa vyrobia**: písmo, šírka a hrúbka písmen, zarovnanie aj zrkadlenie na zadnej strane. Predtým sa na obrazovke kreslili iným, užším písmom a vždy na stred. Poznámky, ktoré sa netlačia, sú kreslené tenko.
- **Text na dosku**: kliknete na miesto a píšete. Rámik vybraného textu sedí s písmenami.
- **Kóta a oblúk** sa pri kreslení ukazujú tak, ako budú vyzerať; kóta pri myši hovorí meranú dĺžku.
- **3D**: označenia súčiastok skrytých pod konektorom alebo na odvrátenej strane už nepresvitajú.
- **Celá doska** (Home) nezmenší dosku pre dlhý text vedľa nej.
- **Chyby pri otváraní a zápise súborov** sú v jazyku programu.

### Klávesy ako v KiCade
- **Predvolené klávesy sú z KiCadu**: F preklopí súčiastku (doteraz B), Home ukáže celú dosku alebo list (doteraz F), Alt+3 prepne 3D (3 funguje ďalej), B v schéme kreslí zbernicu. Počas kreslenia spoja F stále dokončí jeho zvyšok.
- Pôvodné klávesy vráti Nastavenia → Klávesové skratky → Skratky ako v… → ctrlEDA do 0.7. Klávesy, ktoré ste si zmenili sami, ostávajú.

### Od schémy po výrobu bez zaseknutia
Prešli sme celú cestu nového používateľa myšou – schéma, doska, spoje, meď, obrys, diery, knižnica, výrobné súbory – a opravili, čo na nej zlyhalo:
- **Odpor, kondenzátor, cievka, dióda a LED** z knižnice majú hneď puzdro 0603. Predtým nemali žiadne a po F8 ostala doska prázdna.
- **Súčiastky bez puzdra** program pred aktualizáciou dosky vymenuje a ponúkne puzdro 0603 alebo pokračovanie bez nich.
- **Kreslenie myšou** ukazuje tvar aj jeho rozmer počas ťahania – obrys, výrez, čiary a kóty na doske aj kresby v schéme. Predtým bolo vidno až výsledok.
- **Nálezy kontroly** dosky a schémy sú v jazyku programu; doteraz boli len po anglicky.
- **Rozliata meď** sa položí na vrstvu, kde jej sieť má plôšky. Ak ostane prázdna, program povie prečo.
- **Vložiť puzdro** na dosku: hľadanie podľa mena, kategórie, náhľad, voľné označenie a puzdro visí na kurzore.
- V lište svieti nástroj, s ktorým práve pracujete, nie šípka.
- Mriežka je lepšie viditeľná a pri každom priblížení rozumne hustá. **Znova** je Ctrl+Y aj Ctrl+Shift+Z.
- Strom projektu ukáže nové súbory v priečinku hneď po ich zapísaní.

### Schéma: hrúbky čiar a poznámky
- **Hrúbky čiar** (Schéma → Hrúbky čiar…): vodiče, zbernice, obrysy súčiastok, vývody, značky napájania a bodky spojov, každé zvlášť; tri sady na jeden klik (Tenké, Bežné, Hrubé). Zmena sa ukáže hneď na liste a platí aj pre tlač a PDF.
- **Jeden vodič inak ako ostatné**: vyberte ho (alebo viac naraz) a stlačte E – hrúbka, farba a druh čiary. MCP: `sch_wire_line`, `sch_wire` s `width`, `colour`, `stroke`.
- **Čiary súčiastok** majú v editore knižnice vlastnú hrúbku (stĺpec Šírka).
- Hrúbky, farby a druh čiar prídu aj z KiCadu, hrúbky a farby z Altia a hrúbky z EasyEDA; doteraz sa stratili.
- Čiary schémy sú na obrazovke ostré: vodorovné a zvislé ležia presne na bodoch a ani pri oddialení nie sú tenšie než jeden bod.
- **Poznámky na viac riadkov**: doteraz sa všetky riadky písali do jedného. Poznámky a rámiky s textom z KiCadu stoja tam, kde v KiCade.
- Kresby z KiCadu sú plné čiary, nie čiarkované, ak ich KiCad nemá čiarkované.

### Rýchlosť na veľkých doskách
- Prvé zobrazenie dosky s kvapkami pri plôškach: 31 s → 2 s (18 000 spojov, 24 plôch medi); každá ďalšia úprava 1,6 s → 0,1 s.
- Rozliata meď sa počíta na všetkých jadrách procesora naraz (na dvoch jadrách dvakrát rýchlejšie), kontrola pravidiel je dva- až trikrát rýchlejšia. Výsledky sú do bodky rovnaké.

### Opravené
- **Tlačidlá OK, Zrušiť, Zavrieť** a ponuky textových polí boli v nainštalovanom programe po anglicky; teraz sú v jazyku programu.
- Tlačidlá už nie sú užšie než ich text (okno Rozliata meď, List a rám, Rozmer a tvar dosky).
- Panel Vlastnosti ukáže počty celé a nedá sa posúvať do strany; panel Siete ukáže celé čísla a koniec mena siete.
- Okná Výpočty, Nastavenie dosky, List a rám, Varianty a Cena súčiastok sa zmestia na obrazovku notebooku a neorezávajú stĺpce.
- Import z EasyEDA Pro: texty v medi; čínske texty písmom, ktoré je v počítači (na doske aj v schéme).

### Kreslenie na doske
- **Lišta kreslenia** vpravo od dosky: obrys, výrez, čiara, obdĺžnik, kruh, oblúk, mnohouholník, text, kóta, diery na skrutky a hranový konektor. Pri kreslení na vrstvu sa hore vyberá vrstva a hrúbka čiary.
- **Obrys dosky** sa kreslí myšou ako obdĺžnik, kruh alebo vlastný tvar. Rohy sa dajú ťahať a obdĺžnik pritom ostáva obdĺžnikom (s Shift ide roh sám).
- **Rozmer** je pri kreslení napísaný pri myši. Číslo z klávesnice otvorí presné zadanie.
- **Šírka a výška dosky** sú napísané pri jej okrajoch (Zobrazenie → Rozmer dosky pri jej okrajoch).
- **Rozmer a tvar dosky** (Doska → Obrys dosky, dvojklik na obrys alebo E): šírka, výška, priemer, polomer rohov alebo tabuľka rohov. Rovnako sa upravuje výrez.
- **Čiary na vrstve Edge.Cuts**, ktoré sa uzavrú, sa stanú obrysom dosky alebo výrezom.
- **Výrezy** môžu byť obdĺžnikové a kruhové a dajú sa myšou posúvať.

### Diery a konektory na hrane
- **Diery na skrutky** M1,6 až M10 aj s vlastným priemerom: holé, s medeným krúžkom alebo s prekovmi v ňom, pripojené na sieť. Do rohov dosky naraz alebo jedna myšou.
- **Hranový konektor PCI Express** x1, x4, x8 a x16: kontakty s názvami signálov, jazýček s kľúčom vložený do obrysu, odkrytá maska a bez rozliatej medi okolo kontaktov. Značka pre schému je v knižnici.
- **Vlastný hranový konektor**: počet kontaktov, jedna alebo obe strany, rozteč, rozmery kontaktov a jazýčka, kľúč, názvy signálov. Uloží sa medzi vaše súčiastky.
- **Presunúť k okraju dosky** otočí konektor von a prisadí ho k najbližšiemu okraju.
- Hranové konektory a diery na skrutky nie sú v kusovníku ani v súboroch na osadenie.

### Prúdy v medi a teplota
- **Prúdy a teplo** (Doska → Prúdy a teplo): zadáte napájania a odber súčiastok a program vypočíta, koľko napätia sa stratí v spojoch, prekovoch a rozliatej medi, kade tečie najväčší prúd a ako sa doska zohreje.
- Úbytok napätia, prúdová hustota alebo teplota sa zobrazí ako farebná mapa priamo na doske. Pri myši je hodnota v tom mieste.
- **Nálezy** hovoria, čo je tenké a aká šírka alebo koľko prekovov by stačilo; kliknutie ukáže miesto na doske.
- Napájania sa dajú nájsť podľa názvov sietí. Teplo súčiastok vychádza z ich odberu a dá sa prepísať. Počíta sa s teplotou okolia aj s prúdiacim vzduchom.
- Výsledok sa uloží ako obrázok alebo tabuľka. MCP: `power_rail_set`, `power_rail_list`, `part_heat_set`, `power_analyse`.

### Logo z obrázka
- **Logo z obrázka** (Doska) položí PNG, JPEG, BMP, GIF alebo SVG na potlač, do nespájkovacej masky alebo na inú vrstvu; na zadnej strane zrkadlene.
- Upozorní na čiary tenšie, než výrobca vytlačí. MCP: `logo_add`.

### Piny pre firmvér
- **Piny pre firmvér (board.h)** (Súbor → Export) zapíše zo schémy, ktorý signál je na ktorom pine mikrokontroléra: pre Arduino, ESP-IDF, STM32 HAL, Pico SDK, AVR alebo ako JSON. MCP: `export_pins`.

### Import z EasyEDA
- **EasyEDA Standard**: schéma a doska z JSON súborov (`SCH_x.json` a `PCB_x.json` vedľa seba patria k sebe) alebo zo zálohy v ZIP.
- **EasyEDA Pro**: projekty `.epro`, `.zip` aj novšie `.epro2`. Pri viacerých doskách v projekte sa program spýta, ktorú chcete.
- Prídu všetky listy schémy, súčiastky s jednotkami, puzdrami a číslami LCSC, siete, obrys s výrezmi, vrstvy a ich skladba, spoje s oblúkmi, prekovy, rozliata meď, pravidlá aj pre jednotlivé siete a oblasti, skupiny rovnakej dĺžky, texty a obrázky na potlači.
- Súbor sa dá aj pretiahnuť do okna alebo otvoriť zo stromu projektu. MCP: `easyeda_project_import`, príkaz `ctrleda-cli import-project`.

## 0.7.0 – 2026-12-23

### Schéma a doska (docs/AUDIT-2026-12-23-C.md)
- **Aktualizovať zo schémy (F8)** vymení puzdro súčiastky, ktorej sa v schéme zmenilo; miesto, otočenie a strana ostanú.
- **Spoje, prekovy a rozliata meď** idú s plôškami, keď sa sieť v schéme premenuje alebo prečísluje. Predtým ostali na starej sieti ako skraty.
- **Premenovaná súčiastka** (R1 → R7) v schéme si na doske drží svoje miesto, tiež vo variantoch a kótach. Predtým sa pod dosku pridala nová a stará ostala.
- **Prečíslovanie** už nevyrobí na doske dve súčiastky s rovnakým označením a „nájsť a nahradiť“ dve v schéme.
- **Údaj zmazaný v schéme** (napríklad číslo dielu) zmizne aj z dosky, takže v kusovníku neostane starý diel. Údaje zadané na doske ostávajú.
- **Do schémy z dosky** sa už nedostanú poznámky a licencia puzdra z knižnice.
- **Zrušené ťahanie (Esc)** nechá krok „Znova“ použiteľný.
- **AI agent** počká, kým dotiahneš spoj alebo zavrieš okno; po 20 sekundách dostane správu, nech to skúsi znova. Predtým mohol zmeniť dosku uprostred ťahania a Esc vrátil jeho krok namiesto tvojho.

### Opravy po dvoch externých auditoch (docs/AUDIT-2026-12-23-B.md)
- **AI agent potrebuje kľúč.** Kto má agenta pripojeného k otvorenému programu, musí ho raz pridať znova: Nástroje → AI agent (MCP) ukáže adresu, kľúč a hotový príkaz. Tam sa dá urobiť aj nový kľúč a prístup vypnúť. `ctrleda-cli mcp` kľúč nepotrebuje.
- **Gerber:** plôšky so zaoblenými rohmi otočené pod šikmým uhlom mali ostré rohy (meď, maska aj pasta). Kto má takú dosku, nech výrobné súbory vytvorí znova.
- **Autorouter** drží odstup od dier, výrezov a zakázaných plôch aj na krátkom spoji od plôšky a po vyrovnaní spojov neostane rozliata meď pri spoji. Pri záverečnom vylepšovaní hľadá cestu s najmenej zalomeniami.
- **MCP:** argumenty sa overia podľa schémy nástroja, dĺžky nad 100 m sa odmietnu, chybné správy dostanú správnu odpoveď. Server má limity na veľkosť, čas a počet spojení.
- **Import** KiCadu, EAGLE, Altia a Specctra zmení dosku, až keď je celý súbor prečítaný a overený. Poškodené čísla, zle spárované značky a príliš veľké súbory odmietne s vysvetlením.
- **3D modely:** poškodený súbor modelov sa odmietne, trojuholníky bez plochy sa vynechajú.

### Audit celého programu (docs/AUDIT-2026-12-23.md)
- **Čísla v súboroch na Linuxe a macOS:** pod slovenským, českým či nemeckým systémom program čítal „0.25“ ako 0. Windows sa to netýkalo.
- **Neočakávaná chyba neukončí program:** ukáže sa okno a pracuje sa ďalej. Predtým napríklad export cez MCP do priečinka, kam sa nedá písať, zavrel celý program aj s neuloženou doskou. Keby program predsa len skončil, najprv uloží kópiu dosky a ponúkne ju pri ďalšom štarte.
- **Poškodené súbory** KiCadu, Altia, EAGLE, STEP, VRML, Gerber, Specctra aj vlastné sa odmietnu s vysvetlením, program pri nich nespadne ani nezamrzne.
- **MCP:** správy čítačky STEP už nekazia odpovede servera; stránka z internetu sa nevydá za tento počítač; ceny s vlastným kurzom meny sa počítajú správne; nezmyselné čísla sa odmietnu.
- **Simulácia:** príkazy ukryté v cudzom projekte sa do ngspice nedostanú.
- **Import KiCadu:** chýbajúci list ostane prázdny a zvyšok projektu sa načíta.
- **Príkazový riadok:** `import-project` berie aj projekty Altia a EAGLE.
- **Licencie** programu a všetkého, čo je v ňom, sú v každom balíku (priečinok `licenses`).

### Oblé vlnky na dorovnanie dĺžky
- Vlnky sú z oblúkov: na vrchu sa otočia polkruhom, a keď treba pridať len málo, je z nich mierna vlna. Predtým mali zrezané rohy a zaoblenie bolo z krátkych rovných úsekov.
- Platí to pre jeden spoj, diferenciálny pár (oba spoje idú okolo spoločných stredov), zväzok (M), zrovnanie skupiny sietí aj MCP, kde bolo predtým predvolené 45° alebo pravý uhol.
- Pri ladení myšou mení / rohy: zaoblené, 45°, pravé. Voľba sa pamätá aj pre okná.
- Kontrola páru meria súbeh aj na oblúkoch. Spoje s oblúkmi sa kreslia ako jeden tvar, bez svetlejších miest v ohyboch.

### Rýchle približovanie a posúvanie dosky aj schémy
- Doska aj schéma sa pri otáčaní kolieskom a posúvaní dokresľujú priebežne, nie až po zastavení. Kreslí sa len to, čo je v okne, na všetkých jadrách procesora naraz.
- Okno už nečaká na kreslenie na pozadí a počas pohybu neprechádza celú dosku pri každej snímke. Na veľkej doske s množstvom rozliatej medi trvá snímka 30 ms namiesto 240 ms.
- Schéma sa pri otočení kolieskom približuje plynulo ako doska.

### Ručné ťahanie spojov ako v KiCade
- Spoj ide vždy vodorovne, zvislo alebo pod 45°, dvoma úsekmi až po kurzor. K plôške sa už nepripojí šikmo pod ľubovoľným uhlom; na podlhovastú plôšku prichádza pozdĺž nej.
- Ktorý úsek ide prvý, určí pohyb myši; klávesa / ho prepne.
- Koniec spoja sa zarovnáva na posledný roh a na osi plôšok tej istej siete, s vodiacou čiarou. Ctrl vypne mriežku aj zarovnanie.
- Okolo ťahaného spoja je rám s izolačným odstupom, cieľová plôška je v rámčeku.
- Obchádzanie prekážok robí menej zalomení a na hustej doske je asi trikrát rýchlejšie. Nad prekážkou sa spoj zastaví čo najbližšie k nej.
- Spoj, ktorý by porušil pravidlá, je červený a nepoloží sa. Kto chce ťahať bez pravidiel, vypne v Nástrojoch „Obchádzať prekážky pri kreslení spoja“.
- Diferenciálny pár ide tiež dvoma úsekmi po kurzor a k plôškam prichádza kolmo na ich spojnicu.
- V položí prekov pod kurzor spolu so spojom k nemu.
- Spoj sa dá ukončiť aj na inom spoji tej istej siete. Plôšky na druhej strane dosky ho už nepriťahujú.
- Posúvaný hotový spoj sadá na mriežku a do osi plôšok a spojov svojej siete.

### Ťahanie viacerých spojov a pomôcky z Altia a Allegra
- **Viac spojov naraz** (Doska → Ťahať viac spojov naraz, Shift+X): rámikom sa vyberú plôšky, spoje sa zídu na rozstup podľa pravidiel, idú vedľa seba a pri cieľovej súčiastke sa rozídu na jej plôšky. V presunie celý zväzok s prekovmi na druhú stranu, B a Shift+B menia rozstup, / poradie úsekov. Keď sú plôšky v opačnom poradí a spoje by sa krížili, program to povie.
- Zväzok ide aj z viacerých radov plôšok za sebou (BGA): zadné spoje prejdú medzi prednými.
- **M** pri zväzku vyrovná na konci dĺžky všetkých sietí: rozostúpia sa len toľko, aby sa meandre zmestili.
- **H** vedie spoj alebo zväzok popri inom spoji či okraji dosky na odstup podľa pravidiel, okolo rohov aj oblúkov.
- **Kreslenie voľnou rukou:** podržte tlačidlo a nakreslite cestu; po pustení z nej vznikne spoj z rovných a 45° úsekov, ktorý obíde prekážky.
- **F** pri ťahaní dokončí spoj alebo celý zväzok sám; jeden spoj aj s prekovmi, ak na vrstve cesta nie je.
- **Stará cesta** sa odstráni, keď sieť nakreslíte nanovo (dá sa vypnúť v Nástrojoch). Cesta, na ktorej visí odbočka alebo plôška, ostane.
- **Shift+R** prepína odtláčanie, obchádzanie a ťahanie bez ohľadu na prekážky.
- **W** a **Shift+W** pri ťahaní menia šírku spoja; spoj začatý na konci iného preberie jeho šírku.
- Pri myši je okienko so sieťou, šírkou, dĺžkou a vzdialenosťou k plôške; pri skupine dĺžok aj dĺžka celej siete oproti cieľu.

### Projekty a 3D
- Oprava: súbory v strome projektu (obrázky, PDF, Gerbery a ďalšie) sa myšou nedali otvoriť, strom po kliknutí skočil na začiatok. Teraz sa súbor otvorí jedným kliknutím a strom ostane na mieste. Dosky sa otvárajú dvojklikom.
- V strome je zvýraznené to, čo je práve otvorené (doska, list schémy, 3D, knižnica alebo súbor), aj po prepnutí karty.
- Priečinky veľkého projektu sú na začiatku zbalené.
- 3D modely dosky z KiCadu sa hľadajú v celom stiahnutom projekte, aj pri iných revíziách, a berú sa aj súbory WRL. Súčiastka bez vlastného modelu dostane model rovnakého puzdra z knižnice. OLIMEX ESP32-POE Rev M2: model majú všetky skutočné súčiastky (126), bez modelu sú len logá a značky.
- Projekty skonvertované verziou 0.6.0 si modely doplnia pri najbližšom otvorení.
- Oprava balenia pre macOS: obraz disku pri 0.6.0 nevznikol, chýbala v ňom jedna knižnica.

## 0.6.0 – 2026-12-22

### Úvodná stránka, projekty a súbory na kartách
- Úvodná stránka je karta vedľa dosky, schémy a knižnice, nie okno nad programom. Dá sa zavrieť a znova otvoriť cez Súbor → Úvodná stránka.
- Stiahnutý projekt z KiCadu, EAGLE alebo Altia sa sám skonvertuje: z každej dosky v ňom vznikne súbor `.ctrlboard` vedľa originálu a otvorí sa najnovšia revízia. Nabudúce sa otvorí tá, na ktorej ste robili naposledy.
- Každý súbor projektu sa dvojklikom otvorí na vlastnej karte: PDF, obrázky, tabuľky (ODS, XLSX, CSV), dokumenty (ODT, DOCX, MD), texty a zdrojové kódy, 3D modely (STEP, STL, WRL) a Gerbery. Súbor iného druhu sa z karty otvorí v jeho vlastnom programe. Karta sa dá pravým tlačidlom presunúť do vlastného okna.
- Tlačidlo Importovať dosku… na úvodnej stránke.
- Nedávne dosky ukazujú aj dosky z priečinkov projektov, ktoré ste ešte neotvorili; dve rovnakého mena rozlíši priečinok.
- Oprava: odstránenie projektu zo zoznamu ho aj zavrie, keď je práve otvorený. Program sa opýta a na želanie presunie do koša aj jeho priečinok.

### Automatické rozmiestnenie
- Súčiastky sa po rozložení posúvajú, otáčajú a vymieňajú, kým sa spojenia skracujú a menej krížia. Na ukážke prepínača ubudla tretina krížení a autorouter spojí 93 sietí z 95 namiesto 85.
- Keď sa všetko nezmestí, súčiastky sa uložia hustejšie. Blokovací kondenzátor ide k napájaciemu vývodu obvodu.
- Na veľkej doske je rozmiestnenie desaťkrát rýchlejšie (STMBL 4.0: 35 s → 3 s).

### Pravidlá a impedancia
- Diferenciálny pár v triede s koplanárnou medzerou: impedancia a medzera páru sa počítajú aj so zemou rozliatou vedľa neho (kontrola, ťahanie, kalkulačka, MCP `impedance_width`).
- Autorouter je na doske s oblasťami s vlastnými pravidlami rýchlejší (skúšobná doska 50 s → 31 s, rovnaký výsledok).

## 0.5.0 – 2026-12-22

### Doska
- Mriežka sa dá prepnúť z rozbaľovacieho okna v hornom paneli, aj počas práce; vedľa je tlačidlo na jej zobrazenie.
- V hornom paneli sú ikony na zarovnanie súčiastok (ľavé, stredy, pravé, horné, dolné okraje) a ich rovnomerné rozloženie, ako v grafických programoch.
- Autorouter ukazuje percentá hotových spojov a sieť, na ktorej práve robí, a trasy kreslí priebežne, ako ich kladie. Stop zaberie do chvíle – aj počas napájania pinov na rozliatu meď a hľadania jednej cesty.

### Úvodná stránka a okná
- Pri každom spustení (keď sa neotvára konkrétny súbor) sa otvorí úvodná stránka: zoznam projektov z GitHubu uložených v programe na výber (dvojklik alebo Otvoriť; projekt, ktorý už nie je v počítači, sa pri otvorení stiahne znova), stiahnutie nového projektu podľa adresy, Nová doska a Otvoriť dosku. Projekt sa dá odstrániť zo zoznamu (priečinok na disku zostane). Znova sa otvorí cez Súbor > Úvodná stránka.
- Na úvodnej stránke je aj zoznam naposledy otvorených dosiek (do 10, príklady nie); dvojklik dosku otvorí.
- Priečinok, kam sa projekty sťahujú, sa nastaví na úvodnej stránke (Zmeniť...) alebo cez Súbor > Git > Priečinok pre stiahnuté projekty; používa ho aj okno Clone from Git.
- Schéma, doska, knižnica a 3D, ktoré boli pri zatvorení programu vo vlastných oknách, sa pri ďalšom spustení otvoria znova vo vlastných oknách tam, kde boli (aj na druhom monitore; ak monitor chýba, okno ostane na tom, ktorý je).

### Ťahanie spojov
- Dorovnanie dĺžky myšou skladá aj diferenciálny pár: oba spoje spolu, vedľa seba (Ctrl+klik len jeden). So zapnutým odtláčaním sa cudzie spoje a prekovy odsunú, aby bolo na vlny miesto. Čo sa nezmestí do jedného úseku páru, rozdelí sa medzi viac.
- Zúženie spoja pri tesných plôškach má v Nastavení dosky vlastnú šírku a najväčšiu dĺžku.
- Doska → Viesť externým routerom…: program zapíše návrh, spustí váš router (napríklad FreeRouting), ukáže jeho výpis a prevezme výsledok.
- Vyrovnať spoje posunie aj prekov, ktorý len spája dva spoje, keď je cesta cez iné miesto kratšia; robí to aj autorouter na konci. Oprava: vyrovnanie už nenarovná oblúkové spoje a spoje pri ňom nevypadnú zo skupiny.
- Oblúkový spoj sa ťahá myšou: za stred mení vydutie, za roh sa natiahne; pri odtláčaní ostane oblúkom. Ctrl+/ pri ťahaní (alebo Nástroje → Zaobľovať rohy pri ťahaní) robí z rohov oblúky.
- ODB++ a IPC-2581 píšu oblúkový spoj ako jeden oblúk. Spätné načítanie zo Specctra (SES) nepoloží druhýkrát spoje, ktoré na doske už sú.
- Pri ťahaní spoja klik na medenú vrstvu v paneli vrstiev položí prekov rovno na ňu, aj cez viac vrstiev naraz: najkratší slepý alebo vnorený prekov z pravidiel, ktorý spojí obe vrstvy, inak priechodný. To isté pri PgUp/PgDn, + a − a pri diferenciálnom páre. Backspace vráti aj takýto prekov.
- Dorovnanie dĺžky myšou (nová ikona v ľavej lište, Doska → Dorovnať dĺžku myšou): klik na spoj, pohyb myši určí, na ktorej strane a kde budú vlny meandra a aké vysoké môžu byť, druhý klik ich nechá, Esc zahodí; v stavovom riadku je dĺžka siete voči cieľu. Cieľ je dĺžka dĺžkovej skupiny siete, inak sa raz opýta (Shift+klik znova).
- Skutočné oblúkové spoje: spoj môže byť oblúk (jeden prvok, v súbore `bow`). Zaobliť rohy spojov kladie oblúky namiesto úsekov po 15°; v Gerberi je oblúk jeden kruhový ťah (G02/G03); dĺžka siete, DRC, výber myšou aj kreslenie idú po oblúku; zrkadlenie na druhú stranu oblúk otočí. Import z KiCadu berie oblúkové spoje ako oblúky (doska vme-wren: 1792 oblúkov). MCP `track_add` s `arc_middle` položí oblúk.

### Pravidlá a impedancia
- Koplanárne vedenie: trieda sietí má koplanárnu medzeru. Rozliata zem stojí presne v nej, šírka spoja a impedancia sa s ňou počítajú, kontrola nájde spoj bez zeme vedľa seba. Počíta s ním aj kalkulačka.
- Oblasť s vlastnými pravidlami: autorouter drží jej šírku spoja a oblasť má aj vlastný prekov.
- Odstupy medzi sieťami textom (Nastavenie dosky → Triedy sietí): `HV_* : GND = 2.5`, trieda ako `@MENO`; platia v kontrole, rozliatej medi aj pri vedení spojov.
- Kontrola textov potlače vytlačených cez čiaru alebo tvar potlače (predvolene vypnutá). Profily PCBWay pre meď 70 a 105 µm.

### Prehliadače
- Prehliadač Gerberov rozumie blokovým clonám, opakovaniu, moiré a otočeným, zrkadleným a zväčšeným clonám.
- Slepý prekov má v 3D otvor a meď len na strane, kde začína.

### Kreslenie na doske
- Kóta drží koniec aj na kresbe dosky (čiara, oblúk, kruh, mnohouholník) a na potlači púzdra; chytá sa aj krajných bodov kruhu. Skopírovaný spoj, prekov alebo kresba už neprevezme kótu originálu.
- Vstúpiť do skupiny (Úpravy, alebo Ctrl+dvojklik na púzdro skupiny): klik potom vyberie skupinu tesne vnútri alebo samotné púzdro a dá sa s ním pohnúť samým; otvorená skupina má modrý prerušovaný rámik. Nová skupina sa urobí vnútri otvorenej, Zrušiť skupinu vráti obsah do skupiny okolo. Esc (bez výberu) alebo dvojklik vedľa, prípadne Opustiť skupinu, vyjde. MCP: voľba `inside` pri nástrojoch skupín.
- Rozliata meď: mriežka sa dá otočiť (napr. 45°) a meď môže mať vlastný odstup od okraja dosky; v okne nastavení, v MCP `hatch_angle`, `edge_clearance` a z KiCadu.
- Kóta na prekove alebo spoji, ktorý autorouter vytrhne a položí znova, ho znova chytí; otočená alebo zrkadlená kóta ďalej meria svoje konce.
- Odsunúť texty z plôšok odsunie texty súčiastok aj z kresieb potlače: čiar, oblúkov, kruhov, mnohouholníkov a obrysov iných súčiastok i dosky.
- Do skupiny súčiastok patria aj oblasti: rozliata meď, zakázané oblasti a oblasti s vlastnými pravidlami. Pri zoskupení sa pridajú tie, čo ležia celé medzi súčiastkami; zakázaná oblasť a oblasť s pravidlami sa dá pridať (Úpravy → Pridať do skupiny…) aj vybrať (Zrušiť skupinu). Ťahanie, otočenie a preklopenie skupiny ich berie so sebou, meď sa rozleje znova na novom mieste. MCP `group_add_area`.
- Skupina v skupine: zoskupenie súčiastok, z ktorých niektoré už v skupine sú, urobí vonkajšiu skupinu okolo nich; klik na súčiastku vyberie celú vonkajšiu skupinu a ťahanie, otočenie aj preklopenie berie všetko vnútri. Zrušiť skupinu odstráni najprv vonkajšiu úroveň, vnútorné skupiny zostanú.
- Rozliata meď sa kreslí myšou (Doska → Nakresliť rozliatu meď): po uzavretí obrysu sa otvorí okno nastavení s kartami Všeobecné (meno, sieť, vrstva, priorita), Výplň (pripojenie plôšok, tepelné mostíky, najmenšia šírka, vlastný odstup, ostrovy, plná alebo mriežková výplň so šírkou a medzerou) a Obrys (celá doska alebo rohy v tabuľke). Zrušiť nový obrys zahodí. Rozliata meď sa vyberá klikom na okraj, dvojklik otvorí nastavenia, obrysy sú prerušované vo farbe vrstvy. Doska → Rozliate medi… ich ukáže v tabuľke (otvoriť, nová, odstrániť, vyššia a nižšia priorita, naliať znova). Prekrývajúce sa medi idú podľa priority. Import z KiCadu berie meno, prioritu, odstup a mriežkovú výplň. MCP `zone_set` a nové voľby `zone_add`.
- Kóta na vrstve drží koniec aj na spoji: posunutý spoj ju vezme so sebou, na oblúku ostane na rovnakom podiele dĺžky.

### Schéma
- Klik na vodič alebo názov siete v schéme rozsvieti sieť na doske a klik na spoj, prekov alebo rozliatu meď ju ukáže v schéme; klik na vývod označí plôšku a naopak (Úpravy → Ukazovať sieť v schéme aj na doske). Sonda simulácie sa dá vybrať aj klikom na vodič.
- Nájsť a nahradiť v schéme s voľbou Polia a púzdra mení aj názov púzdra.
- Knižnica SPICE modelov (diódy, LED, Zenerove diódy, tranzistory, MOSFETy, operačný zosilňovač): Schéma → SPICE model z knižnice…; poradie vývodov sa určí podľa ich mien.
- Simulácia viacerých behov: súčiastka cez rad hodnôt alebo Monte Carlo v tolerancii súčiastok; krivky všetkých behov v jednom grafe; pri Monte Carle je menovitá krivka hrubá, ostatné behy bledé okolo nej a pod myšou je aj najmenšia a najväčšia hodnota. MCP `sch_simulate` s `sweep` a `monte_carlo`, `sch_spice_model`.
- Bunky tabuľky sa dajú spojiť a rozdeliť (ikony nad bunkami v okne tabuľky) a ich text zarovnať vľavo, na stred alebo vpravo. Čiary medzi spojenými bunkami sa nekreslia. Import z KiCadu berie spojenie aj zarovnanie buniek. MCP `sch_table` s `merge` a `align`.
- Simulácia: napätia a prúdy majú každé svoj graf pod sebou (voľba Každá krivka vo vlastnom grafe), dva kurzory A a B (klik, Shift+klik alebo pravé tlačidlo) ukazujú hodnoty všetkých kriviek, ich rozdiel, Δ času a 1/Δ; Esc ich zruší.
- Sondy simulácie klikaním do schémy: v okne Simulovať tlačidlo Vybrať v schéme; kým je zapnuté, klik na názov siete pridá sieť, klik na súčiastku siete na jej vývodoch a pri zdroji napätia aj jeho prúd.

### Editor knižnice
- Mnohouholník sa prepísaním druhu v tabuľke kresieb zmení späť na čiaru, obdĺžnik, kruh alebo oblúk.
- Sprievodca IPC-7351 má puzdrá SOD-123/323/523 a DPAK/D2PAK (TO-252, TO-263) s chladiacou plôškou a výber z 22 normalizovaných puzdier (SOIC MS-012/MS-013, TSSOP MO-153, MSOP MO-187, SOT-23/-5/-6, SOT-223, SOD), ktorý vyplní rozmery. Pribudli hotové rozmery LQFP-32/48/64/100/144 (MS-026), QFN a WQFN (0,8 mm) 16 až 64 vývodov (MO-220, s obvyklou plôškou pod telom), QFN s odtiahnutými vývodmi (meno PQFN podľa IPC) a DPAK/D2PAK (TO-252 AA, TO-263 AB; chladiaca plôška D2PAK podľa JEDEC E1 × D1) – spolu 44 puzdier.
- Čiara, obdĺžnik, kruh a oblúk sa zmenia na mnohouholník prepísaním druhu v tabuľke kresieb; rohy sa ukážu na úpravu.

### Strom projektu a prehliadač Gerberov
- Gerbery, vŕtacie súbory a ZIP pre výrobu v strome projektu sa dajú prehliadať: dvojklik (alebo pravé tlačidlo > Ukázať v prehliadači Gerberov) otvorí prehliadač s celou sadou – pri Gerberi so všetkými výrobnými súbormi jeho priečinka, pri ZIP so všetkým, čo obsahuje. Majú vlastnú ikonu; ostatné súbory sa otvárajú ako doteraz vo svojom programe.
- Bez gitu sú v strome aj podpriečinky projektu (napr. gerber/), zbalené; otvorený priečinok ostane otvorený.
- Prehliadač číta ZIP aj komprimovaný (deflate), ako ho píšu KiCad, Altium, EasyEDA či výrobcovia; „Otvoriť súbory…“ berie aj ZIP.
- Vŕtacie súbory s číslami bez desatinnej bodky (KiCad 5, Altium: formát z hlavičky, TZ/LZ, METRIC,TZ,000.000) a frézované drážky G00/M15/G01/M16 sa čítajú; predtým v nich chýbali všetky diery (napr. HadesMicro 264).

### Panel
- Panel aj z dosky iného tvaru než obdĺžnik (okrúhla, s výrezmi, do L…): frézovaný kanál ide po obryse každej dosky, mostíky začínajú na jej hrane a siahajú k rámu, k susednej doske alebo k materiálu medzi doskami. Každá dierka mostíka sedí na hrane tam, kde ju pretína jej vlastná čiara. Odpad, ktorý by nič nedržalo, sa vyfrézuje tiež. V-drážky ostávajú pre obdĺžnikové dosky; pri inom tvare okno vyberie mostíky samo.
- Kde meď ide blízko hrany, mostík sa najprv zúži (na ¾ a ½ šírky, aspoň 2 mm) a hľadá miesto s dierkami mimo medi; až potom ostane na medi. Obdĺžniková doska s meďou popri hranách dostane frézovaný kanál po obryse, ak tak menej mostíkov padne na meď. openesc-30x30: mostíky na medi 12 → 8, ctrl32-eval-s3 3 → 0. Okno a MCP (`narrow_tabs`) hlásia, koľko sa ich zúžilo.
- Kresby a meď bez siete mimo dosky (poznámky k vrstvám, logá) sa do panelu nekopírujú – boli by mimo neho.

### Kontrola pravidiel (DRC)
- Výrazne rýchlejšia na veľkých doskách a paneloch: dvojice kusov medi, dier a plôšok pre masku sa hľadajú podľa polohy, nie každý s každým; hrany obrysu a výrezov sa merajú len tie blízke. Panel 2×2 openfc-lite 263 s → 19 s, samotná doska 12,8 s → 3,2 s. Výsledky sú rovnaké.

### Import z KiCadu
- Plôšky bez medi (len na F.Paste alebo F.Mask – okná šablóny pod veľkou plôškou, otvory v maske) sa prenášali ako medené plôšky: meď navyše v Gerberoch, skraty a tisíce falošných chýb DRC. Teraz sú z nich otvory v paste a maske, ako ich autor nakreslil.
- Prenášajú sa pravidlá návrhu: z .kicad_pro (KiCad 6+) najmenšie šírky, prechody, prstenec, diery, vôle a triedy sietí; z dosky KiCadu 5 nastavenia a triedy (net_class).
- Medené vrstvy, ktoré KiCad 5 dovolil premenovať (napr. „GND“, „GND2“), sa spoznajú podľa druhu; predtým mala doska menej vrstiev a vnútorné spoje a rozliatia skončili na F.Cu.
- Plôšky súčiastky s rovnakým číslom, z ktorých KiCad dal sieť len jednej (napr. viac plôšok GND pod puzdrom), dostanú tú istú sieť. hades: 32 plôšok, chyby DRC 49 → 17.
- Príklady opravené: openesc-20x20, openesc-30x30 a openfc-lite (okná šablóny), vesc-4.12 má znova 4 vrstvy, všetkých 7 prenesených dosiek má pravidlá z KiCadu. Chyby DRC napr. vesc-4.12 1936 → 9, openesc-20x20 4465 → 250, hades 406 → 49.

### Import z Altia
- Vrstvy podľa poradia v doske (Board6), vrátane vnútorných rovín (PLANE): rovina sa prenesie ako rozliata meď s jej sieťou, rozdelená rovina (Split Plane) po častiach. Čiary na rovinách sú deliace čiary, nie spoje.
- Prenášajú sa pravidlá návrhu (vôľa, šírky, prechody, diery, prstenec, okraj dosky, maska, pasta, potlač, courtyard), triedy sietí s ich pravidlami a spôsob pripojenia na rozliatu meď (priamo, termálne mostíky, bez pripojenia).
- Rozliatia sa lejú v poradí z Altia (POURINDEX), plné pred šrafovanými.
- Ak projekt (.PrjPcb) odkazuje na dosku s iným menom, vezme sa doska s menom projektu alebo jediná v priečinku, s poznámkou.
- Skúšané dosky: miniFOC 4 vrstvy ako v Gerberoch, chyby DRC 280 → 2; PiDP11 80 → 0; eDP 1492 → 0; ElkPi sa už dá otvoriť.

### Import z EAGLE
- Prenášajú sa pravidlá návrhu z `<designrules>` (vôle, okraj dosky, šírky, diery, prstenec, maska).
- Zakázané plochy puzdier (vrstvy tRestrict/bRestrict 39/40) sú courtyard súčiastky, nie zákaz pre celú dosku.
- Obrys sa skladá ako graf: konce sa spoja do 0,02 mm a odbočky, ktoré nikam nevedú, sa odstránia; predtým jedna odbočka zhodila celý obrys. SparkFun RTK Surveyor: chyby DRC 2711 → 84, nespojené 137 → 3; Adafruit Metro M4 80 → 27; usb64 4 → 0.

### Okná vlastností
- Zarovnanie písma, zvislá poloha, zrkadlenie, otočenie súčiastky, smer menovky, čitateľné písmo a tučný prvý riadok tabuľky sú ikony ako v textovom editore, nie rozbaľovacie zoznamy.

### Schéma
- Rýchlejší editor schémy: list sa pre daný pohľad nakreslí raz a pohyb myši ho len znova ukáže (veľký list HADES: z ~80 ms na ~7 ms pri každom pohybe myši). Pri zväčšovaní a posúvaní sa obraz natiahne a po zastavení ho ostro nakreslí druhé vlákno.
- Úpravy schémy sú rýchlejšie: písanie čísel do obrázka listu (SVG) už nejde cez printf – tvorba obrázka listu z ~21 ms na ~4 ms.

### Inštalátory
- macOS: skladanie ikony padlo, lebo balík ešte nemal priečinok `Contents/Resources` (iconutil si ho vytváral sám); `icns.py` ho teraz vytvorí. Obraz disku pre 0.4.1 preto nevznikol.

## 0.4.1 – 2026-12-20

### Nový vzhľad: Dielňa
- Nová farebná schéma okna **Dielňa** (predvolená): sivé panely na tmavom ráme, čierny riadok ponúk s oranžovou čiarou, tmavé záhlavia panelov, oranžová pre vybrané. Po aktualizácii sa raz nastaví sama; iná zvolená v nastaveniach potom ostane.
- Nové farby výkresov **Dielňa** (predvolené): schéma na bielom papieri (tmavomodré vodiče, súčiastky pálenou oranžovou), doska na čiernom (horná meď modrá, spodná oranžová, obrys žltý).
- Pod doskou je lišta vrstiev: „Všetky“ a tlačidlo pre každú medenú vrstvu s jej farbou; kliknutie ju vyberie na kreslenie spojov, pravé tlačidlo ju zobrazí alebo skryje.
- Hore vo vlastnostiach je na doske **Stav**: umiestnené súčiastky, prepojené siete a prepojené spoje s oranžovými pruhmi a počet problémov z poslednej kontroly; pod ním **Výberový filter** ako prepínače (to isté ako Úpravy > Výberový filter) a **Jednotky** ako rad tlačidiel mm / mils / inches.
- Projekt ostáva vľavo hore.
- Vo vlastnostiach dosky je aj **Doska**: rozmery, plocha, počet medených vrstiev, hrúbka, meď, počet súčiastok, spojov (aj ich dĺžka), priechodov a vŕtaných otvorov.
- Ďalšie štyri predvoľby farieb výkresov s doskou Dielne a inou schémou: **Dielňa tmavá**, **Modrotlač**, **Papier**, **Grafit** (Nastavenia > Farby a čiary).

### Príklady a MCP
- Nový príklad **inoswitch**: schéma 5-portového gigabitového prepínača s RTL8367RB (porty s magnetikami a LED, kryštál, straps pre riadenie cez MDC/MDIO, napájanie 3,3 V a 1,0 V, konektor do hornej dosky); kreslí ju `tools/realtek/rtl8367_switch_example.py` cez MCP.
- Knižnica `fab_ETH_SW`: opravená poznámka k zapojeniu RTL8367RB – vývod 40 cez 1 kΩ a P1LED0, P3LED0 cez 4,7 kΩ na GND (nie nezapojené).
- MCP: `sch_connect` a `sch_no_connect` nájdu vývod na ktorejkoľvek umiestnenej časti súčiastky s viacerými časťami (predtým len na prvej); `render_schematic_svg` a obrázky ponúkajú všetky farby výkresov.

### Inštalátory
- macOS: obraz disku (.dmg) zlyhal pri vydaní 0.4.0, lebo `iconutil` nového macOS odmietol sadu ikon („Failed to generate ICNS“). Súbor ikony `.icns` teraz skladá `packaging/macos/icns.py` sám.

### Git
- Súbor > Git > **Klonovať z Gitu...**: adresa repozitára a priečinok (predvolene Dokumenty/ctrlEDA/<názov>); repozitár sa stiahne a otvorí sa doska v ňom.
- V ľavom strome je repozitár s vetvou a jeho priečinky a súbory ako v gite: zmenené oranžovo (M), nové zeleno (A), zmazané preškrtnuté, konflikt červeno; ↑/↓ koľko commitov čaká na push/pull. Dvojklik otvorí súbor.
- **Pull** stiahne zmeny a otvorenú dosku načíta znova; **Commit a odoslať (Push)...** uloží dosku, spraví commit všetkých zmien so zadaným popisom a odošle ich.
- **Git projekty**: zoznam naklonovaných repozitárov (adresa a priečinok) v strome; dvojklik ho otvorí, pravé tlačidlo: pull, push, priečinok, odstrániť zo zoznamu.
- **Vetvy...**: zoznam vetiev (aj vzdialených), prepnutie dvojklikom a nová vetva; doska sa po prepnutí načíta z vetvy.
- **História...** súboru alebo repozitára (commit, dátum, autor, popis) a **porovnanie dosky** s ľubovoľnou verziou alebo s posledným commitom: pridané, odstránené, posunuté a zmenené súčiastky a zmeny spojov, priechodov a obrysu; dvojklik ukáže súčiastku na doske, jedno tlačidlo vyberie všetky zmenené.
- Používa git nainštalovaný v počítači (Git for Windows); prihlásenie rieši jeho Credential Manager.

### Plošný spoj
- Posúvanie a zväčšovanie dosky kolieskom už nečaká na prekreslenie: kým sa pohľad hýbe, ukazuje sa natiahnutý obraz a okolo neho zmenšený obraz celej dosky (pri oddialení nie sú prázdne okraje); ostrý obraz po zastavení kreslí druhé vlákno a okno medzitým nestojí (veľká doska ~150 ms).

### Okno
- Panel Projekt je vždy hore v ľavom stĺpci, siete pod ním – aj keď staršie uložené rozloženie dalo siete navrch (rozloženie panelov sa po aktualizácii raz nastaví nanovo).

### Knižnica
- Nová knižnica `fab_ETH_SW`: Realtek RTL8367RB-CG (ethernetový prepínač 5+2 porty, 5 gigabitových PHY) – značka v 10 častiach, puzdro LQFP-128 s plôškou zospodu, 3D model.

## 0.4.0 – 2026-12-19

Prvé vydanie po 0.2.0: obsahuje aj všetky zmeny z 0.3.0 nižšie, ktorá ako inštalátor nevyšla.

### Ďalšie otvorené body z porovnania s KiCadom
- Číslovať súčiastky...: od zvoleného čísla, po listoch (101, 201, …) a len vybrané súčiastky.
- Počiatok mriežky na doske (Zobraziť → Počiatok mriežky sem / späť do rohu); ukladá sa v súbore, prenesie sa z KiCadu.
- Alt+klik ukáže zoznam všetkého pod kurzorom (Clarify Selection) na doske aj v schéme; na doske sa ukazovaná vec zvýrazní.
- Úpravy → Filter výberu na doske: púzdra, cesty, priechody, kresby, oblasti a výrezy sa dajú z výberu vynechať.
- Výber lasom na doske: Alt+ťahanie na prázdnom mieste.
- Hľadať v schéme „Len vo vybranom“ (pri viacerých vybraných zapnuté samo).
- R otočí aj box listu (s pinmi) a obrázok v schéme.
- Úpravy → Poloha od počiatku mriežky... (KiCad Position Relative) pre súčiastku alebo priechod.
- R otočí aj tabuľku v schéme.
- Prevrátenie viacerých púzdier na doske ide ako jeden blok aj s cestami a priechodmi medzi nimi; cesty a priechody vybrané spolu sa dajú prevrátiť.
- Úpravy → Presunúť roh na... (KiCad Move Corner To) pre zakázané oblasti, oblasti s pravidlami a výrezy.

### Panel Projekt ako v Altiu
- Ľavý panel „Projekt“ je na každej stránke (doska, schéma, knižnica): projekt so schémou a stromom listov, doska, 3D, knižnica, varianty a výstupy; klik otvorí, čo je otvorené, je tučne.
- Pod projektom súbory jeho priečinka; dvojklik otvorí projekt alebo súbor v jeho programe.
- Karty Doska / Schéma / Knižnica nad výkresom zrušené: prepína sa v paneli Projekt, v menu Zobraziť alebo Ctrl+Alt+1/2/3; pravý klik v paneli dá stránku do vlastného okna a späť.

### Otvorené body z auditu
- Púzdra základnej knižnice SOT-23, SOT-223, SOIC, TSSOP, QFN a lišty kolíkov majú telo, potlač, courtyard a značku pinu 1 (predtým len pady).
- Nové meno siete po zadaní visí na kurzore, klik ho položí, Esc ho vráti.
- Po F8 nové súčiastky visia na kurzore ako jedna skupina; klik ich položí, Esc ich nechá pod doskou.
- Mená sietí sú veľké ako označenia súčiastok.
- Panel vlastností pre viac vybraných súčiastok: spoločná hodnota, puzdro a polia, zmena ide do všetkých.
- Na doske Shift+klik vyberie viac ciest a priechodov, U (Označiť spojenie) vyberie meď spojenú s cestou; Delete a zamknúť pre všetky.
- Globálne mená sietí ukazujú čísla ostatných listov (SDA [2,3]) na obrazovke, pri tlači aj v PDF.
- Kontrola schémy kreslí výstražné značky vo výkrese a po každej úprave sa sama obnoví; klik na nález otvorí jeho list.

### Prechod opráv KiCadu – číslovanie a drôty
- F8 (prenos na dosku) sa najprv opýta, či očíslovať nečíslované súčiastky (R?).
- Rovnaké označenie s inou veľkosťou písmen (U1 a u1) kontrola hlási ako zdvojené, ako KiCad.
- Bodka spoja aj tam, kde na pin prídu dva drôty.
- Klik nástrojom výberu na otvorený koniec pinu alebo drôtu začne kresliť drôt; po dokončení sa vráti výber.
- Nový príkaz Schéma → Prerušiť drôt.
- Kontrola hlási návestie siete položené na krížení dvoch drôtov.

### Prechod opráv KiCadu – návestia sietí
- Okno mena siete ponúkne meno o jedno vyššie ako posledné (D7 → D8), ako KiCad.
- Kontrola hlási globálne meno položené len raz a obyčajné meno, ktoré je inde globálne.

### Prechod opráv KiCadu – ťahanie
- Esc počas ťahania vráti všetko na pôvodné miesto (doska aj schéma).
- Súbor pretiahnutý do okna sa otvorí alebo naimportuje.
- Výber rámikom ako v KiCade: doprava len celé vnútri, doľava aj to, čoho sa dotkne.

### Prechod opráv KiCadu – presun
- Na doske kláves M: vybrané púzdra visia na kurzore do kliknutia, Esc ich vráti.
- Úpravy → Presunúť presne... (Ctrl+Shift+M) v schéme aj na doske.
- Úpravy → Priniesť a presunúť púzdro... podľa označenia.
- Delete počas presunu zmaže to, čo sa hýbe, jedným krokom späť.

### Prechod opráv KiCadu – výber
- Úpravy → Označiť všetko (Ctrl+A) aj na doske; v tabuľkách knižnice označí bunky.
- Úpravy → Označiť spojenie (Ctrl+4) v schéme a Priblížiť na výber v schéme aj na doske.
- Súčiastka na skrytej strane dosky sa už nedá vybrať klikom.

### Prechod opráv KiCadu – Späť/Znova a Kopírovanie (docs/kicad-opravy.csv)
- Ctrl+Z počas kreslenia drôtu, mnohouholníka alebo trasy vezme posledný kúsok (trasa na doske nemala krok späť vôbec);
  počas ťahania Ctrl+Z nerobí nič a Znova počas kreslenia čaká.
- Editor knižnice má Späť a Znova (predtým žiadne).
- Doska má Vystrihnúť, Kopírovať, Vložiť a Duplikovať (predtým nie): footprinty s cestami a prekovmi skupiny, cestu,
  prekov alebo kresbu; vložené footprinty majú nové označenie, siete ostanú, visia na kurzore až do kliku.
- Kópia ide aj do schránky systému: druhé okno programu ju vloží, siete sa nájdu podľa mena (schéma aj doska).
- Tabuľky pinov, padov, kresieb a polí v knižnici kopírujú a vkladajú bunky ako tabuľkový procesor; riadky navyše
  sú nové piny a pady.
- Ponuka Úpravy má Vystrihnúť, Kopírovať, Vložiť, Duplikovať.

### Prechod opráv KiCadu – Otáčanie a Mriežka
- Viac vybraných vecí v schéme (aj s drôtmi) sa otáča a zrkadlí ako jeden blok okolo stredu na mriežke; drôty ostanú
  na pinoch. Predtým sa každá súčiastka otočila na mieste a drôty ostali.
- R počas ťahania otočí a ťahá sa ďalej.
- Zobraziť → Pohľad zospodu (Flip Board View).
- Kreslenie na doske sa prichytí na pady, rohy obrysu, prekovy, konce ciest a kresieb; čiary idú pod 0/45/90°,
  Ctrl dovolí ľubovoľný uhol; klik na prvý roh uzavrie mnohouholník.
- Šípky posunú vybrané o krok mriežky (doska aj schéma).
- Schéma → Zarovnať na mriežku; Kontrola hlási piny mimo mriežky 1,27 mm.
- Delete v bunke tabuľky knižnice vyprázdni bunku namiesto zmazania celého padu.

### Audit podľa KiCadu – drobnosti, ktoré brzdili prácu (docs/AUDIT-KICAD.md)
- Výber súčiastky: „R“ + Enter dá rezistor – výsledky sa radia ako v KiCade, šípky idú zoznamom aj z poľa hľadania.
- Súčiastka bez hodnoty dostane názov symbolu; generické R, C, L, D, LED začínajú s footprintom 0603.
- Čipové footprinty základnej knižnice majú obrys tela, potlač a courtyard (D a LED aj bodku pinu 1).
- Drôt ide najprv tým smerom, ktorým sa pohla myš – už nejde cez súčiastku.
- Voľný koniec drôtu má štvorček, nepripojený pin krúžok (len na obrazovke), ako v KiCade.
- Vložené a duplikované visí na kurzore až do kliku, Esc ho vráti; M presúva vybrané.
- Po otočení ležia texty dvojpinovej súčiastky nad ňou, nie cez pin.
- Panel Vlastnosti bez výberu neukazuje polia s číslami predošlej veci.
- V okne súčiastky sú najprv footprinty jej druhu a s rovnakým počtom padov; písanie hľadá v celom názve.
- Doska: vybraná súčiastka je dobre vidno; prekryté courtyardy sa vyfarbia len počas presunu.
- Okná na ukladanie a export sa otvárajú vedľa dosky, inak tam, kde sa naposledy ukladalo, inak v Dokumentoch.
- Rámik výkresu má dookola čísla stĺpcov a písmená riadkov, ako v KiCade.

### Krížové označovanie medzi schémou a doskou
- Súčiastka označená v schéme sa označí aj na doske – v 2D aj v okne 3D – a naopak; ak je mimo okna, posunie sa
  do neho. Súčiastka z dosky, ktorá je na inom liste schémy, otvorí ten list. Funguje aj vtedy, keď sú schéma,
  doska či 3D vytrhnuté do vlastných okien na druhom monitore (Zobraziť → … vo vlastnom okne).

### Schéma: zem, napájanie a písmo
- GND je značka s jednou vodorovnou čiarou; doterajšia značka s tromi čiarami je teraz Earth (sieť „Earth“).
  Pridať napájanie ponúka aj Earth; import z Altium dáva zemi typu Earth značku Earth.
- Značky napájania sa kreslia rovnako hrubou čiarou ako vodiče (podľa šírky vodiča v štýle), nie hrubšou.
- Písmo osifont: ostré rohy (M, N, A, V, W, v, w, <, >) už nemajú na špičkách dva háčiky, ktoré zostávali
  po vyťahovaní stredových čiar z obrysov; hviezdička je nakreslená nanovo.

## 0.3.0 – 2026-12-18

3D na grafickej karte s tieňmi a leskom (aj bez nej rovnako osvetlené), plynulé a rýchle priblíženie, rozliata meď
ako mnohouholníky s hladkým okrajom (v Gerberi, ODB++, IPC-2581 aj v 3D ako plochy), autorouter s vyjednávaným
preťažením (STMBL 5.0: 242 z 243 sietí), knižnica NXP MCX z katalógových listov (78 značiek), doplnky.

### Autorouter: vyjednávané preťaženie (R-07)

- Signálové siete sa najprv smerujú spolu: smú ležať cez seba za malú cenu, siete v prekryve sa smerujú znova a cena
  prekrytia rastie, kým sa nikde neprekrývajú (PathFinder). Vytrhávanie po jednej sieti dokončí len to, čo zostane.
- Cesta von z plôšky medzi blízkymi susedmi (vývody QFP 0,5 mm) je vyhradená pre jej sieť: iné siete ju nezatarasia.
- Pripojenie vývodov k rozliatej medi cez signály sa vráti, ak by po ňom zostalo nespojených viac signálov.
- STMBL 5.0: 242 z 243 sietí (predtým 234), STMBL 4.0: 227 z 230 (predtým 218).
- Voľba `negotiateRounds` (0 = bez vyjednávania).

### Rozliata meď v 3D ako plocha

- 3D pohľad (grafická karta aj procesor) kreslí rozliatu meď ako jej plochu s hladkým okrajom, nie ťahmi bez
  zaoblených koncov: menej trojuholníkov a rýchlejšie zostavenie scény (STMBL 5.0: 150 ms namiesto 190 ms; prvé
  zostavenie po naliatí raz o 0,4 s dlhšie, potom sa trojuholníky pamätajú).
- Rozrezanie medi cez diery je rýchlejšie (bez zbytočného zjednotenia na každej úrovni).

### 3D bez grafickej karty svieti ako s ňou (T-07)

- Keď OpenGL nie je, 3D pohľad v pokoji aj obrázky MCP `render_3d` majú to isté svetlo ako grafická karta: hlavné
  a doplnkové svetlo, lesk podľa materiálu (kov, maska, plast, matné), tiene od hlavného svetla s mäkkými okrajmi,
  výpočet v lineárnom svetle. Počas pohybu pohľadu zostáva rýchle ploché svetlo; hľadanie, čo je pod myšou, sa nemení.

### Rozliata meď v súboroch pre výrobu ako plochy (D-17)

- Gerber: rozliata meď je zapísaná ako vyplnené oblasti G36/G37, nie tisíce ťahov – plochy s dierami sa rozrežú cez
  diery na časti bez dier, ktoré sa presne dotýkajú; súbor je menší a výrobca vidí hladký okraj.
- ODB++: plocha s dierami (S … OB I / OB H), IPC-2581: obrys s výrezmi (Contour / Cutout).
- Meď prevzatá z iného programu (bez vypočítaných obrysov) ide naďalej ako ťahy.
- Testy MCP majú každý svoj dočasný priečinok: pri behu vedľa seba sa už nebijú (test kusovníka občas zlyhal).

### Knižnica NXP MCX z katalógových listov (K-09)

- `fab_NXP_MCX` má 78 značiek (predtým 20): pribudli MCX N537, N536, N527, N526, N247, typy T (N947T … N247T, N557T, N556T),
  MCX N236/N235 a MCX A345/A346/A355/A356/A365/A366 vo WFBGA169, LQFP144, LQFP100 a LQFP64.
- Tabuľky vývodov rady MCX N sa berú z katalógového listu NXP (Rev. 9), nie z ECAD značky: HLQFP100 má pre N54x/N53x/
  N52x/N24x vlastné rozloženie (doteraz mali N547/N546 rozloženie N947) a vývod 83 je VDD (ECAD značka mala VSS).
  Typy HLQFP100 sa volajú …VKLT ako v katalógovom liste (NXP nimi nahradilo …VNLT).
- Mená vývodov nesú funkcie ALT a analógové funkcie z tabuľky NXP; vývody NC sú typu „nezapojený“.
- Nové stopy: WFBGA169 7 × 7 mm (plná mriežka 13 × 13, 0,5 mm) s 3D modelom, LQFP144 a LQFP100 KiCadu s modelmi.
- `tools/nxp/mcx_pinouts.py` číta tabuľky z PDF (a priloženej tabuľky .xlsx pri N23x) do `tools/nxp/mcx_pinouts.json`.

### Rohy mnohouholníka v tabuľke kresieb (K-01)

- V editore knižnice sa rohy kresleného mnohouholníka puzdra aj značky píšu v tabuľke kresieb ako „x y; x y; x y“.

### Rohy plôšky mnohouholník myšou (D-01)

- V editore knižnice Alt+klik na stranu plôšky mnohouholník pridá roh, Alt+klik na roh ho odoberie (najmenej tri ostanú).

### Kresby na liste spolu (S-07)

- Viac vybraných kresieb na liste schémy sa otáča a zrkadlí spolu ako jeden celok; kruh ide s nimi.

### Hľadanie spojov podľa šírky (S-12)

- Hľadanie na doske (a MCP `board_find`) nájde spoje aj podľa šírky v milimetroch: „0.25“, „0,25 mm“.

### Rozliata meď ako mnohouholníky

- Rozliata meď sa počíta ako v KiCade: obrys zóny mínus prekážky zväčšené o odstup (knižnica Clipper2),
  oblúky z úsekov s odchýlkou do 5 µm, potom zúžená o polovicu najužšej medi. Okraj je hladký – už nie
  schodíky z vodorovných ťahov. Ťahy idú po obryse každého kusu a riadkami cez neho; v okne sa kreslí ako
  jedna plocha.
- Odstupy dodržiava s rezervou 6 µm; ostrovy bez spojenia so sieťou sa vynechajú ako doteraz.

### 3D pohľad na grafickej karte (T-07)

- 3D pohľad kreslí grafická karta (OpenGL): kovové vývody a plôšky sa lesknú, maska je lesklá, púzdra
  majú mäkký lesk plastu, súčiastky vrhajú tiene na dosku a hrany sú vyhladené.
- Kde OpenGL nie je (vzdialená plocha, starý ovládač), kreslí procesor ako doteraz.

### Rýchlejšie kreslenie dosky (T-07)

- Doska, meď, mriežka, potlač a prekryté dvory sa kreslia do obrázka, ktorý sa drží, kým sa nezmenia.
  Pohyb myši, výber, ťahanie spoja a zvýraznenie siete sú na veľkej doske asi 6× rýchlejšie
  (STMBL 5.0: 11 ms namiesto 73 ms na snímku); obraz je pixel po pixeli rovnaký.
- Ťahanie súčiastky na veľkej doske je asi 7× rýchlejšie (STMBL 5.0: 27 ms namiesto 204 ms na pohyb):
  zvyšok dosky sa nakreslí raz a ťahané súčiastky nad ním. Ich chýbajúce spoje vedú počas ťahania
  k najbližšej plôške siete; presné sa ukážu po pustení.
- Jeden krok kolieska sa rozloží do niekoľkých snímok (asi 0,1 s), pohľad sa približuje plynule a bod pod
  myšou ostáva na mieste; ďalší krok počas toho pokračuje odtiaľ, kam mal ísť predošlý.
- Posun a zväčšovanie kolieskom sú plynulejšie: obrázok dosky sa posúva a naťahuje s pohľadom a ostro sa
  nakreslí, keď sa pohľad zastaví (STMBL 5.0: posun 12 ms namiesto 74 ms, koliesko 18 ms namiesto 98 ms).

### Doplnky (O-08)

- Nástroje → Doplnky: vlastné programy, ktoré pracujú s otvorenou doskou cez MCP (jedna požiadavka JSON-RPC
  na riadok na štandardnom vstupe a výstupe). Zmeny sa hneď ukážu a dajú sa vrátiť späť.
- Správca doplnkov: inštalácia z priečinka, spustenie, zastavenie, odstránenie, výpis doplnku; pred prvým
  spustením verzie sa pýta. Príklad `examples/plugins/board-stamp`, popis v docs/PLUGINS.md.

## 0.2.0 – 2026-12-17

Automatické ukladanie a obnova po páde, 30× rýchlejšie kreslenie veľkých dosiek, rýchlejšie knižnice, BGA
vyvedenie s mikroprekovmi, cena súčiastok s množstevnými zľavami, puzdrá podľa IPC-7351B, knižnica NXP MCX,
písmo TrueType na doske, okrúhle otvory v krabičke, posuny pre osadzovanie, kóty k plôškam a prekovom.

### Slepé a vnorené prekovy v autorouteri (D-09)

- V pravidlách sa dá napísať, ktoré slepé a vnorené prekovy výrobca vŕta (Nastavenie dosky → Pravidlá →
  „Slepé a vnorené prekovy (vrstvy)“, napr. `1-2, 2-3`; MCP `rules_set via_spans`; uloží sa so súborom).
- Autorouter ich použije popri priechodných: kde priechodný nemá miesto alebo vyjde drahšie, položí
  najkratší z dovolených, ktorý spojí obe vrstvy; medzi susednými vrstvami ako mikro prekov podľa pravidiel.
  Vypnúť sa dá voľbou `blind_vias` (MCP `autoroute`).
- Kontrola pravidiel nahlási slepý alebo vnorený prekov medzi vrstvami, ktoré pravidlá neuvádzajú
  (`via_span`).
- Oprava: zakázaná oblasť medi na jednej vrstve hlásila aj slepý prekov, ktorý cez tú vrstvu nejde.

### Meď nakreslená tak, ako je (I-02)

- Vyplnený tvar v medi z KiCadu a výplň či plná oblasť (Fill, Region) z Altia sa prenesú ako meď
  presne svojho obrysu: neodsadzuje sa od iných sietí, okraja dosky ani otvorov, tak ako v pôvodnom
  programe. Kde sa iných sietí dotkne, nahlási to kontrola pravidiel. V súbore kľúč `solid` pri ploche medi.

### Kóta na prekove (D-12)

- Koniec kóty na vrstve položený na prekov drží na jeho strede: posunutý prekov kóta nasleduje.
  Prekov na to dostane stále číslo, ktoré sa ukladá do súboru; zmazaný prekov kótu pustí.

### Písmo kreslené obrysmi (D-05)

- Text na doske môže byť v písme TrueType/OpenType: v okne textu voľba Písmo – Sans a Sans Bold
  (DejaVu Sans, ide s programom), písmo systému podľa mena alebo cesta k súboru .ttf; MCP `drawing_add`
  s `font`. Import z KiCadu prevezme písmo textu (`face`), aj tučné, ak ho písmo má.
- Text sa vyplní ťahmi jemného pera, takže ho Gerber, 3D, kontrola pravidiel aj ostatné výstupy berú
  bez zmeny. Písmo, ktoré na počítači nie je, sa napíše v Sans.

### Kolízie podľa tvaru 3D modelu (T-06)

- Kontrola kolízií berie súčiastku s 3D modelom podľa jej skutočného tvaru, nie podľa kvádra okolo neho:
  konektor v tvare L pri stene krabičky už nehlási kolíziu, kde ho stena len obchádza.

### Polomerové kóty z Altia (I-04)

- Import z Altium Designer prevezme aj polomerové kóty: odkazová čiara od bodu na oblúku k textu
  a text „R… mm“ (na HiFive1 tri). Ostatné druhy kót sú vynechané s poznámkou.

### Kóty k plôškam a otvorom (T-04)

- Kóta podľa mien ponúka aj plôšky (J1.3): ich stred, okraje medi a okraje otvoru. Daná hodnota posunie
  súčiastku, ktorej plôška to je. MCP `dimension_add` s plôškou a okrajmi `hole_min`, `hole_max`.

### Okrúhle otvory v krabičke (T-05)

- Otvor v stene alebo vo veku krabičky môže byť okrúhly (kruh alebo elipsa vo vnútri šírky a výšky):
  stĺpec Kruh v okne krabičky, 3D → Okrúhly otvor v krabičke pre vybranú súčiastku, MCP `round`. Stena ho
  drží ako tenké schodíky tesne okolo kruhu, takže ho ukáže 3D, STEP aj kontrola kolízií.
- Otvor pre vybranú súčiastku ide do krabičky, v ktorej súčiastka je, nie vždy do prvej (MCP
  `mech_opening_for` bez `name`).

### Posuny súčiastok v súbore pre osadzovanie (V-03)

- Okno Otočenia pre osadzovanie má stĺpce Posun X a Posun Y: posun stredu súčiastky v rámci púzdra, ktorý
  sa otáča a zrkadlí so súčiastkou; platí pre všetky súbory pre osadzovanie okrem PCBWay (tam ide poloha
  bez opráv). Tlačidlo Opravy pre JLCPCB pridá aj dva riadky JLCKicadTools s posunom. MCP
  `placement_rotation` s `offset_x`, `offset_y`.

### Zakázané oblasti len pre prekovy alebo len pre rozliatu meď

- Zakázaná oblasť môže púšťať spoje alebo prekovy (okno oblasti: „a bez spojov“, „a bez prekovov“,
  MCP `keepout_add` s `tracks`, `vias`); rozliata meď ostáva vonku vždy. Autorouter, ručné ťahanie,
  kontrola pravidiel aj export Specctra (via_keepout, wire_keepout) sa podľa toho riadia.
- Import z KiCadu prevezme, čo oblasť zakazuje (spoje, prekovy, rozliatu meď, puzdrá); predtým bola každá
  zakázaná oblasť zakázaná pre všetko. Ukážky STMBL a drony sú opravené podľa zdrojových súborov
  KiCadu – na STMBL 5.0 autorouter spojí 237 z 243 sietí namiesto 230.

### Diferenciálne páry: obchádzanie, slepé prekovy, oddelená dĺžka, meander páru (R-04, R-05)

- Ručne ťahaný pár: kúsok, ktorý narazí na prekážku, sa najprv pokúsi odtlačiť, čo mu stojí v ceste,
  a inak ju obíde oboma spojmi naraz (pri zapnutom obchádzaní).
- Prekovy páru: zmena vrstvy počas ťahania páru (+, −, Page Up, Page Down) dá dva prekovy; ak majú
  pravidlá pre tie vrstvy slepé rozpätie, alebo pri Shift+V, sú slepé.
- Nová kontrola `diff_pair_uncoupled` s pravidlom „Diferenciálny pár: dĺžka vedená oddelene“ (Nastavenie
  dosky, MCP `rules_set`): ako dlho idú spoje páru každý sám, vrátane vývodov z plôšok.
- Meander páru: oba spoje sa poskladajú spolu a ostanú vedľa seba (okno Dorovnať dĺžku – „Oba spoje páru
  spolu“, MCP `track_tune_length` s `pair: true`); obe siete pribudnú rovnako.

### Panel s mostíkmi a myšacími zúbkami (V-04)

- Súbor → Vytvoriť panel má voľbu Delenie: V-drážky ako doteraz, alebo mostíky s myšacími zúbkami.
  Okolo každej dosky sa vyfrézuje drážka (výrezy panelu), okraje sú rám okolo celého panelu a dosky
  visia na mostíkoch; každý má rad otvorov bez medi pozdĺž hrany dosky (MB1, MB2…, nejdú do kusovníka
  ani do súboru pre osadzovanie). Šírka a počet mostíkov, priemer a rozostup otvorov sa dajú zvoliť.
- Mostík sa po hrane posunie tam, kde sú otvory dosť ďaleko od medi; kde také miesto nie je, program
  to povie a kontrola pravidiel panelu vymenuje plôšky.
- MCP `board_panel` s `parting: tabs`, `tab_width`, `tabs_per_edge`, `bite_drill`, `bite_spacing`.

### Klávesy pri kreslení ako príkazy (O-04)

- Nástroje → Pri kreslení: Dokončiť kreslenie (Enter), Vziať späť posledný úsek (Backspace) a Prepnúť roh
  drôtu (/) – ich klávesy sa dajú zmeniť v nastaveniach. Platia, len keď má klávesnicu doska alebo schéma.
- Enter teraz dokončí aj spoj a diferenciálny pár ťahaný na doske a drôt v schéme (ako Esc).

### Hľadanie spojov na doske (S-12)

- Hľadanie na doske (a MCP `board_find`) nájde aj spoje: podľa mena siete alebo podľa celého mena vrstvy
  medi (B.Cu, In1.Cu). Spoje sú v zozname po cestách – jeden riadok s dĺžkou, počtom úsekov a vrstvami;
  vybraný riadok označí prvý spoj cesty a posunie naň okno.

### Spoje do skupiny ručne (D-11)

- Úpravy → Pridať do skupiny…: vybraný spoj ide do skupiny súčiastok s celou svojou cestou (spoje
  za sebou na vrstve alebo cez prekov, až po plôšky a rozvetvenia), vybraný prekov sám; potom sa hýbe,
  otáča a preklápa so skupinou. Pri viacerých skupinách sa vyberá podľa označení súčiastok.
- Zrušiť skupinu s vybraným spojom vyberie zo skupiny jeho cestu, s prekovom ten prekov; súčiastky
  ostanú skupinou.
- MCP `group_add_route` (aj `single` – len jeden spoj, a `remove` – vybrať zo skupiny).

### Kontrola kusovníka voči ponukám dodávateľov (C-05)

- Nová kontrola `mpn_not_offered` (predvolene vypnutá, ako ostatné kontroly kusovníka): keď sú s doskou
  uložené ponuky dodávateľov, nahlási súčiastku, ktorej číslo (MPN alebo číslo dodávateľa) žiadna ponuka
  nemá – často preklep – a súčiastku, ktorú nikto nemá na sklade.

### Zaoblenie rohov spojov (R-08)

- Doska → Zaobliť rohy spojov… (MCP `tracks_round_corners`): roh dvoch spojov jednej siete, šírky a
  vrstvy bez prekovu, plôšky a tretieho spoja sa nahradí oblúkom zadaného polomeru z krátkych úsekov
  (najviac 15° na úsek). Oblúk zoberie najviac polovicu každého spoja, takže krátky spoj dostane menší
  polomer; roh, kde by oblúk porušil pravidlá, ostane. Spoje vybranej siete, alebo všetky.

### Sprievodca puzdrami IPC: MELF a zaoblené rohy (K-04)

- Puzdrá MELF (rezistory a diódy s valcovými čiapočkami: MELF, MiniMELF, MicroMELF) podľa IPC-7351B,
  tabuľka 3-9, s názvom RESMELF/DIOMELF; prepočítané ručne na MiniMELF (Z 4,50, G 2,25, X 1,75 mm).
- Voľba zaoblených rohov plôšok podľa IPC-7351C (polomer štvrtina kratšej strany, najviac 0,25 mm), aj
  pre plôšku pod telom; v sprievodcovi aj v MCP `footprint_ipc rounded`.

### Kusovník a osadenie pre PCBWay (V-01)

- Výrobné súbory majú aj `-bom-pcbway.csv` (Designator, Quantity, Value, Footprint, Package, MPN, DNP,
  Mount_Type) a `-pos-pcbway.csv` (pos_x, pos_y, rotation, side, designator, mpn, pack, footprint, value,
  mount_type, v mm) – tak, ako ich píše vlastný doplnok PCBWay pre KiCad; aj pre každý variant osadenia.
  Package a MPN sa berú z polí `package` a `mpn`.

### Import z Altia: parametre projektu v textoch (I-04)

- Texty dosky so špeciálnym reťazcom parametra projektu (`'.PCB_Revision'`, `.Designer` …) dostanú jeho
  hodnotu z `.PrjPcb` (sekcie `[ParameterN]`); bez projektu ostanú napísané a import to povie.

### Export ODB++ (V-07)

- Výrobné súbory majú aj úlohu ODB++ 8.1 v jednom ZIP (`-odb.zip`; MCP `export_odb`): matica vrstiev od
  vrchu po spodok, obrys s výrezmi, meď každej vrstvy (plôšky, spoje, prekovy, rozliata meď), maska,
  pasta, potlač, otvory a drážky (pokovené, nepokovené, prekovy), vŕtacia vrstva pre každý rozsah
  slepých a vnorených prekovov, súčiastky na oboch stranách s vývodmi a v eda/data siete s tým, čo spájajú,
  a puzdrá s vývodmi.
- Každá ukážková doska prejde kontrolou súdržnosti úlohy (každá vrstva má svoj súbor, počty prvkov,
  symboly a atribúty sedia, obrysy idú správnym smerom, siete a vývody ukazujú na existujúce prvky). V
  programe výrobcu ani v prehliadači ODB++ to overené nie je.

### Import z Altia: kóty (I-04)

- Dĺžkové kóty z Altia: merajú v smere svojho uhla medzi dvoma bodmi, čiara kóty ide tam, kde v Altiu;
  konce sa chytia plôšky, súčiastky alebo rohu obrysu, takže kóta ich sleduje. Mechanické vrstvy idú do
  kresieb, Overlay do potlače. Uhlové, polomerové a odkazové kóty zatiaľ nie (s poznámkou). Na HiFive1
  vyjdú rozmery dosky 68,58 × 53,34 mm, ako má Arduino.

### Klávesy pre vrstvy a prekovy (O-04)

- Nástroje → Vrstvy a prekovy: Prekov pri ťahaní (V), Prekov len na ďalšiu vrstvu (Shift+V), Ďalšia a
  Predošlá vrstva medi (+, −), Meď hore a dole (Page Up, Page Down) – ako v KiCade, dajú sa zmeniť v
  nastaveniach klávesov; predvoľba Altium dáva `*` na ďalšiu vrstvu.
- Pri ťahaní cesty zmena vrstvy položí prekov: slepý alebo vnorený, keď ho pravidlá medzi tými dvoma
  vrstvami uvádzajú, inak priechodný. Prekov siete, ktorý tam už je a spája obe vrstvy, sa použije.

### Odtláčanie a ťahanie ciest (R-01)

- Diferenciálny pár pri ťahaní odtláča cesty a prekovy iných sietí z cesty oboch svojich ciest naraz; jeho
  vlastné cesty sa nikdy neodtláčajú. Krok späť (Backspace) vráti aj odtlačené cesty.
- Roh cesty sa dá ťahať myšou (chytiť pri konci úseku, kde sa stretajú presne dve cesty siete): obe
  cesty ho nasledujú zo svojich vzdialených koncov po ôsmich smeroch, s odtláčaním. MCP `track_corner_drag`.
- Po odtlačení sa zbytočné zalomenia vyhladia – cesta, ktorá sa medzi dvoma odtlačeniami vráti hore a
  znova klesne, ostane dole. Len kratšie a najviac 1 mm od pôvodnej cesty, takže úmyselné obchádzky ostanú.
- Oprava: odtlačenie, ktoré cestu neodsunulo dosť ďaleko, ju ohýbalo donekonečna a program zamrzol
  (na STMBL 5.0); teraz najviac 32 ohnutí, potom sa odmietne.
- Rýchlejšie: meď dosky sa pri kontrolách zbiera raz namiesto pri každej ceste – na STMBL 5.0 priemerne
  40 ms na odtlačenie namiesto 137 ms.

### Import z Altia: výplne (I-04)

- Výplne (Fills) dosky z Altia: na medi ako meď svojej siete (rozliata meď ich obrysu), na vrstve Overlay ako
  vyplnený tvar potlače (aj v puzdre), na vrstve Keep-Out ako zakázaná oblasť medi; otočené výplne s otočením.
- Oblasti (Regions) z Altia, s oblúkmi (ShapeBasedRegions6) a s otvormi: na medi meď svojej siete, na
  prekrytí vyplnená potlač, zakázané oblasti (Keep-Out, aj na jednej vrstve medi), výrezy dosky. Kúsky výplne
  rozliatych polygónov sa preskočia – polygóny sa rozlejú nanovo.
- Texty z Altia: na potlači dosky aj súčiastok (označenie a komentár ako `${REFERENCE}`/`${VALUE}`, skryté
  sa vynechajú), v medi ako cesty bez siete; špeciálny reťazec `.Layer_Name` sa nahradí menom vrstvy.
  Skúšané na skutočných doskách (HiFive1, Fastino, eDP adaptér, Nano XL Link). Kóty zatiaľ neprejdú.

### Import z EAGLE: zakázané oblasti a frézovanie (I-04)

- Oblasti tRestrict a bRestrict prídu ako zakázané oblasti medi na hornej a spodnej vrstve, tKeepout a bKeepout ako
  oblasti bez súčiastok – z dosky aj z puzdier (na súčiastke na spodku si strany vymenia). Obdĺžniky, mnohouholníky,
  kruhy aj hrubé čiary.
- Uzavreté čiary na vrstve Milling sú výrezy v doske ako tie na Dimension. Oblasti vRestrict (len bez prekovov)
  neprejdú, s poznámkou.

### Otočenia pre JLCPCB jedným kliknutím (V-03)

- **Doska → Otočenia pri osadzovaní → Opravy pre JLCPCB:** pridá 76 riadkov, o koľko sa súčiastky puzdier KiCadu
  v osadzovacom súbore otočia, aby ich JLCPCB osadil správne (SOT-23 −90°, SOIC 270°, QFN 270° …; podľa tabuľky
  JLCKicadTools). Riadky, ktoré v tabuľke už sú, ostanú. MCP: `placement_rotation` s `preset: "jlcpcb"`.

### Import z KiCadu s 3D modelmi (I-01)

- Pri importe projektu KiCad dostanú súčiastky 3D modely: z knižníc programu, keď majú puzdro rovnakého mena,
  inak zo súborov STEP, ktoré ich puzdrá v KiCade menujú (`${KICAD9_3DMODEL_DIR}/…/SOIC-8.wrl` → `SOIC-8.step`),
  hľadaných v priečinku projektu a v priečinkoch modelov KiCadu na počítači – s posunom, otočením a mierkou
  z KiCadu; súčiastka na spodku sa otočí ako jej plôšky. Okno importu povie, koľko súčiastok model má; modely sa
  uložia s doskou. Rovnako v MCP (`kicad_project_import` vráti `with_model`) a v `ctrleda-cli import-kicad`.

### ngspice pribalený (S-17)

- Inštalátor pre Windows a AppImage pre Linux pribalia simulátor **ngspice** (licencia BSD) do priečinka `spice`
  vedľa programu – simulácia ide bez inštalovania ďalšieho programu. Program ho hľadá najprv tam, potom v PATH
  a na obvyklých miestach; na macOS aj v Homebrew (`brew install ngspice`), lebo program spustený z Findera PATH
  shellu nemá. Keď sa ngspice pri zostavení nepodarí stiahnuť, inštalátor sa urobí aj tak (bez neho).

### IPC-2581 – celá doska v jednom súbore pre výrobcu (V-07)

- **Súbor → Export → Výrobné súbory** a MCP `export_fabrication` pridajú `<doska>-ipc2581.xml`: IPC-2581 revízie C
  so všetkým naraz – vrstvy medi, masky, pasty a potlače, vrtanie pre každý rozsah vrstiev (aj slepé a vnorené
  prekovy), stack (meď a dielektrikum), obrys s výrezmi, puzdrá s vývodmi a ich tvarmi, súčiastky na svojej strane
  (zo spodnej zrkadlené), siete s vývodmi, ktoré spájajú, meď každej vrstvy po sieťach (plôšky, spoje, prekovy,
  rozliata meď), otvory pokovené a nepokovené, drážky, kusovník s hodnotou, výrobcom a číslom výrobcu.
- Samostatne: MCP `export_ipc2581`.
- Súbor prejde schémou IPC-2581C (všetkých 12 ukážkových dosiek; test ho kontroluje cez xmllint, kde je).
  V programe výrobcu ani v prehliadači IPC-2581 ešte overený nie je.

### Autorouter dvakrát rýchlejší, vyrovnané spoje (R-08, R-12)

- **Na veľkých doskách dvakrát rýchlejší:** STMBL 4.0 (2 vrstvy, 433 súčiastok) 380 s → 190 s a spojí o dve siete
  viac (224 z 230), STMBL 5.0 560 s → 260 s (230 z 243, o jednu menej). Hľadanie voľnej cesty sa vzdá pri obchádzke
  dlhšej ako trojnásobok priamej a 25 mm, kým sa dajú iné siete vytrhnúť a smerovať znova (prázdne hľadanie po celej
  doske bolo väčšinu času); sieť sa najprv smeruje v okne okolo svojich plôšok a až potom po celej doske; spojitosť
  sa hľadá len pre smerovanú sieť.
- **Vyrovnané spoje:** po smerovaní sa schody a zbytočné zalomenia, ktoré zostali z mriežky, položia znova od rohu
  k rohu pod 0, 45 a 90° (rovno alebo s jedným ohybom), kde to pravidlá dovolia – nikdy dlhšie, mimo výrezov, zakázaných
  oblastí a rozliatej medi iných sietí; odbočky a prekovy na spoji ostanú na mieste. Ak by sa rozliata meď predsa
  oddelila od plôšky, sieť dostane spoje späť.
- **Doska → Vyrovnať spoje:** to isté pre sieť vybraného spoja alebo pre všetky (aj spoje kreslené rukou;
  zamknuté ostanú). MCP `tracks_straighten`.

### Puzdrá podľa IPC-7351B (K-04)

- **Editor knižnice → tlačidlo Podľa IPC-7351…:** celé puzdro z rozmerov vo výkrese katalógového listu. Zadáte najmenšiu
  a najväčšiu hodnotu rozpätia vývodov, dĺžky a šírky vývodu (a výšku, telo, plôšku pod telom) a program vypočíta
  plôšky rovnicami normy: Z = Lmin + 2JT + √(CL² + F² + P²), G = Smax − 2JH − √(…), X = Wmin + 2JS + √(…),
  s tolerančným súčtom RMS ako v norme, spájkovými hranami podľa typu vývodu a výrobnou (F = 0,1 mm) a osadzovacou
  (P = 0,05 mm) toleranciou. Výsledok sa ukazuje už pri písaní; čo sa vypočítať nedá (vývod širší ako rozostup,
  rady narážajúce v rohoch), povie prečo a OK sa nedá stlačiť.
- **Druhy:** čipové R, C, L, D (pod 0603 s jemnejšími hranami a krokom 0,02 mm), tantalové (lisované), SOIC, SOP
  (SSOP, TSSOP, MSOP; jemný rozostup ≤ 0,625 mm so zápornou bočnou hranou), QFP, SOJ, PLCC, SON/DFN, QFN (aj
  s vývodmi odsadenými od okraja tela). **Tri úrovne hustoty** A (najviac materiálu), B (nominálna), C (najmenej)
  aj s presahom obvodu súčiastky (courtyard) 0,5 / 0,25 / 0,1 mm.
- **SOT-23, SOT-23-5, SOT-223:** rady s vynechanými miestami, vlastným počtom miest v pravom rade a širokým
  chladiacim vývodom (SOT95P280X145-5N…).
- **BGA z priemeru guľky:** plôška podľa tabuliek IPC-7351B pre zmršťujúce sa guľky (bežné) aj nezmršťujúce sa
  (plôška väčšia ako guľka, pre prekovy v plôškach); guľka medzi riadkami tabuľky berie riadok menšej guľky
  (s poznámkou); presah 2,0 / 1,0 / 0,5 mm podľa úrovne; názov BGA99C80P10X10_900X900X120N.
- **Názov podľa IPC-7351:** SOIC127P600X175-8N, QFP50P1200X1200X160-64N, QFN50P500X500X100-33N, RESC2012X65N…
- **Plôška pod telom:** plôšky QFN/SON sa pri päte skrátia, aby od nej ostalo 0,2 mm (s poznámkou).
- **Štyri strany s nerovnakými stranami** (napr. QFN 3 × 4 mm so 6 a 4 plôškami na strane) – aj v sprievodcovi
  plôškami a v MCP (`pins_across`, `span_y`).
- Overené: SOIC-8 (JEDEC MS-012AA), LQFP-64 10 × 10, QFN-32 5 × 5 a rezistor 0805 dávajú presne tie plôšky, aké
  má knižnica KiCadu, ktorá ich počíta tými istými rovnicami z tých istých výkresov.
- MCP: `footprint_ipc` (rozmery ako [najmenej, najviac]), vracia Z, G, X, rozpätie, poznámky.

### Cena súčiastok s množstevnými zľavami (V-02)

- **Súbor → Export → Cena súčiastok:** koľko stoja súčiastky dosky pre zvolený počet dosiek. Každý riadok
  kusovníka sa kúpi u dodávateľa, kde stojí spolu najmenej: **množstevné zľavy** (cena podľa počtu kusov), najmenší
  počet a krok predaja (kotúč po 4 000) a ak sú viac kusov na ďalšom stupni spolu lacnejšie (90 × 0,10 = 9,00, ale
  100 × 0,08 = 8,00), kúpi sa viac – v tabuľke s poznámkou. Dodávateľ, ktorý má dosť na sklade, má prednosť; inak
  riadok ukáže, že je málo na sklade. Rezerva pre osadzovanie (percentá a najmenej kusov na riadok), mena výpočtu
  a kurzy iných mien. Spolu za všetky dosky aj za jednu, riadky bez ceny s dôvodom. Tabuľka sa uloží ako .xlsx/.csv.
- **Ponuky sa držia s doskou** (v súbore dosky, s dátumom), takže výpočet sa dá zopakovať a poslať ďalej. Prídu
  z tabuľky akéhokoľvek dodávateľa (Importovať ponuky; aj s bodkočiarkami a desatinnou čiarkou, ako ju uloží
  tabuľkový program; Exportovať ponuky dá šablónu so všetkými číslami súčiastok) alebo **z Mouseru** cez jeho
  vyhľadávacie API s kľúčom vášho účtu (desať čísiel na jednu otázku; ceny čítané aj v tvare „0,09 €“).
- Riadok sa páruje s ponukou podľa čísla výrobcu (pole `mpn`), inak podľa čísla dodávateľa (`supplier_pn`).
- MCP: `offers_set` (objekty alebo tabuľka), `offers_list`, `bom_cost` (počet dosiek, rezerva, mena, kurzy, súbor).
- **Ceny od dodávateľov** jedným tlačidlom z Mouseru, **Farnellu** (element14: kľúč a obchod, napr. sk.farnell.com;
  mena podľa obchodu), **TME** (nové API s tokenom a tajomstvom aplikácie, 50 čísiel na otázku, ceny a sklad pre
  krajinu dodania) a **DigiKey** (aplikácia s client id a secret; strihaná páska aj celý kotúč ako dve ponuky, kotúč
  sa kupuje po celých kotúčoch). Pýta sa len tých, ktorých účet je vyplnený, a berie len súčiastky s presne tým
  číslom výrobcu.
- Spojenie s dodávateľmi je overené na zapísaných odpovediach ich API a na skúšobnom serveri, ktorý odpovedá ako oni
  (adresa, kľúče, hlavičky) – naozajstné volanie potrebuje vaše účty.

### BGA: prekovy v plôškach, mikroprekovy, tepelné prekovy, vyvedenie v autorouteri (R-09)

- **Vyviesť vybranú súčiastku** má okno volieb: vonkajšie rady BGA nechané na svojej vrstve, **prekov v plôške** bez
  cesty (pre jemné BGA, kde sa nič nezmestí medzi guličky; výsledok pripomenie, že výrobca ich musí vyplniť a zakryť –
  IPC-4761 typ VII), **mikroprekovy** z vrstvy plôšok do susednej (na doske s viac ako dvoma vrstvami s mikroprekovmi
  v pravidlách), **tepelné prekovy** v mriežke do plôšky pod telom (QFN, výkonové súčiastky) s voliteľným rozostupom.
  Prekov širší než plôška sa do nej nevloží. MCP `fanout`: `via_in_pad`, `micro_vias`, `thermal_vias`, `thermal_pitch`.
- **Autorouter vyvedie BGA sám** pred ťahaním (voľba `fanout`, predvolene zapnutá; len keď sa ťahajú všetky siete):
  psie kosti prekovmi z pravidiel, a kde sa nezmestia medzi guličky (napr. 0,5 mm ako NXP VFBGA184) a doska má
  mikroprekovy, mikroprekov v každej guličke. Čo urobil, ukáže v zozname problémov; MCP vráti `fanout_vias`
  a `fanout_notes`.
- Oprava autoroutera: od slepého alebo vnoreného prekovu ťahal aj po vrstvách, do ktorých prekov nesiaha.
- Výrobné podklady: keď má doska prekovy v plôškach alebo mikroprekovy, pribudne súbor `<názov>-via-notes.txt` pre
  výrobcu – koľko prekovov v plôškach a s akým vrtákom (vyplniť a zakryť, IPC-4761 typ VII) a mikroprekovy po
  dvojiciach vrstiev (vŕtané laserom, s menom ich vŕtacieho súboru). Prekov v plôške sa pozná sám (prekov tej istej
  siete v plôške na vonkajšej vrstve), aj keď ho niekto položil ručne.

### Doska sa kreslí 30× rýchlejšie (T-07)

- Veľké dosky sa kreslili sekundy na každú snímku (STMBL 5.0: 3,5 s, Hades 1,4 s na pomalom dvojjadrovom stroji) –
  posun a priblíženie boli trhané. Teraz 0,12 s a 0,13 s:
  - spojitosť medi (ktorá meď sa dotýka ktorej) sa hľadá zametaním zoradených obdĺžnikov namiesto porovnania každej
    dvojice kúskov – rozliata meď má tisíce kúskov; skupiny vychádzajú do bodky rovnaké ako doteraz (test proti
    pôvodnému spôsobu na všetkých ukážkových doskách), takže chýbajúce spoje, kontrola pravidiel aj autorouter dávajú
    tie isté výsledky – a rýchlejšie;
  - chýbajúce spoje a obrysy medi každej vrstvy sa pamätajú, kým sa meď nezmení (pozná sa podľa celej medi dosky),
    a meď sa kreslí ako vyplnené obrysy namiesto ťahov s okrúhlymi koncami;
  - kreslí sa len meď, ktorá je v okne;
  - kontrola súčiastok, ktoré si stoja v dvore, porovná obrysy dvorov len pri súčiastkach, ktorých obdĺžniky dvorov sa
    stretnú.
- Prekrývajúca sa meď jednej vrstvy má rovnomernú farbu (doteraz bola v prekryve tmavšia).

### Rýchlejšie čítanie knižníc (K-07)

- Knižnice sa čítajú vedľa okna: okno sa dá používať hneď, súčiastky pribudnú naraz, keď sú prečítané všetky
  (stavový riadok „Čítam knižnice...“). Súbory knižníc sa čítajú viaceré naraz na všetkých jadrách procesora, najväčšie
  prvé; poradie, v ktorom sa pridávajú (súčiastka neskoršieho súboru vyhrá), je rovnaké ako doteraz. Všetky pribalené
  knižnice (45 MB, 85 súborov) na dvojjadrovom stroji za 0,73 s namiesto 1,48 s. Rovnako v MCP (`ctrleda-cli mcp`).
- `--library` a `--screenshot` čakajú, kým sú knižnice prečítané.
- Editor značiek a náhľad: značka z viacerých častí (procesor po portoch, štvoritý hradlový obvod) sa otvorí na prvej
  časti – všetky časti cez seba ostávajú na výber („Všetky časti“). Mená vývodov sa v editore píšu takou veľkosťou
  a s takým odstupom od vývodu ako na liste: čo sa zmestí do tela v editore, zmestí sa aj vo výkrese (doteraz boli
  pri oddialení väčšie a dlhé mená sa orezali).

### Automatické ukladanie, obnova po páde, bezpečné ukladanie

- **Kópia neuložených zmien:** každé 2 minúty (Nastavenia → Ukladanie, 0 = nikdy) sa doska so zmenami, ktoré nie sú
  uložené, zapíše ako kópia do priečinka údajov programu (`recovery`; iný priečinok: premenná `CTRLEDA_RECOVERY`).
  Rovnaká doska sa nezapisuje znova; po uložení, otvorení inej dosky alebo zatvorení okna sa kópia zmaže.
- **Obnova po páde:** ak sa ctrlEDA ukončí bez uloženia (pád, výpadok prúdu, zabitý proces), pri ďalšom štarte
  ponúkne okno **Obnoviť neuloženú prácu** so zoznamom kópií (doska, súbor, čas kópie; upozorní, ak bol súbor uložený
  neskôr než kópia): **Obnoviť** otvorí kópiu ako neuloženú dosku pod jej súborom, **Zmazať kópiu** (s otázkou)
  a **Neskôr**. Kópiu okna, ktoré ešte beží (druhé spustenie programu), neponúka – každé okno drží zámok svojej kópie.
  Overené aj naozajstným pádom (`kill -9`) a novým štartom.
- **Bezpečné ukladanie:** doska, knižnica a ostatné súbory sa zapisujú vedľa pôvodného súboru (`.saving`) a ten
  nahradia až celé – pád alebo plný disk uprostred ukladania nechá súbor taký, aký bol. Súbor len na čítanie sa
  neprepíše, odkaz (symlink) ostane odkazom, súbor držaný iným programom na Windows sa prepíše kopírovaním.
- **Cesty s diakritikou na Windows** (napr. `C:\Users\Pavol Krnáč\Dokumenty`): programy majú manifest s kódovou
  stránkou UTF-8 (Windows 10 1903 a novšie), takže súbory s diakritikou v ceste sa otvárajú a ukladajú správne
  (doteraz sa cesta prekladala cez kódovú stránku systému). Test s takou cestou beží aj na Windows v CI.

### Knižnica NXP MCX

- Nová knižnica `fab_NXP_MCX`: MCX N947, N946, N547, N546 vo VFBGA184 (9 × 9 mm, 0,5 mm) a HLQFP100, MCX A153, A152, A143,
  A142 v HVQFN32, HVQFN48 a LQFP64 – 20 vlastných značiek nakreslených z tabuliek vývodov NXP (ECAD značky MCXN947
  a MCXA153; ostatné typy majú podľa katalógových listov MCXNx4x a MCXA153/A152/A143/A142 rovnaké rozloženie vývodov),
  s odkazom na katalógový list. MCX N v častiach: každý port (P0 … P5) zvlášť, systém/USB/analóg a napájanie (VDD vľavo,
  VSS vpravo); MCX A v jednej časti (porty vľavo a vpravo, napájanie hore, zem dole). Druhy vývodov: porty vstup/výstup,
  napájanie, RESET vstup. Termálna plôška HLQFP100 je vývod 0 (VSS) ako v katalógovom liste, exponovaná plôška HVQFN je
  VSS; mená vývodov podľa katalógového listu (P1_8, nie PIO1_8; VSS, nie VSS_3).
- Puzdrá s 3D modelom: VFBGA184 nakreslená z mapy guličiek NXP na čistej mriežke 0,5 mm s modelom z rozmerov (SOT2172-1,
  výška 0,86 mm), HLQFP100 (SOT2229-1), HVQFN48 (SOT619-28) a LQFP64 zo stôp a modelov KiCadu 10. Stopa HVQFN32
  (SOT617-29) zatiaľ chýba – treba výkres NXP s veľkosťou exponovanej plôšky.

## 0.1.0 – 2026-12-13

Prvé vydanie s inštalátorom pre Windows, AppImage pre Linux a obrazom disku pre macOS.

### Knižnice STM32

- Nové knižnice `fab_STM32_*`: všetky mikrokontroléry STM32 z knižníc KiCadu 10 – 2 820 značiek, každá rada vo vlastnej
  knižnici (C0, F0 … H7, L0 … U5, WB, WL, MP1), s odkazom na katalógový list ST. 117 puzdier v `fab_STM32_packages`, všetky
  s 3D modelom: originálne modely KiCadu 10; pre puzdrá, ku ktorým KiCad model nemá (väčšina BGA a WLCSP od ST),
  model z rozmerov puzdra a plôšok stopy – telo, gulička na každej plôške, značka A1 (`tools/stm32/gen_packages.py`).
- `ctrleda-cli convert-kicad` číta knižnice značiek KiCadu 8+ uložené ako priečinok (`.kicad_symdir`, súbor na
  značku) ako jednu knižnicu: odvodená značka (`extends`) z iného súboru dostane vývody a kresbu rodiča.

### Straty meniča s IGBT a IPM, spätné zotavenie diódy

- Kalkulačky majú novú záložku **Straty meniča (IGBT, IPM)**: trojfázový menič so sínusovou moduláciou – vedenie IGBT
  a diódy podľa ich priamok (VCE(sat), VCE0, VF, VF0) spriemerované cez periódu výstupu, spínacie energie Eon, Eoff a Err
  prepočítané na napätie zbernice a prúd, na jeden spínač aj na všetkých šesť; teplota puzdra a prechodov IGBT aj diódy
  (VCE(sat) rastie s teplotou), účinnosť meniča. Súčiastka zo schémy s týmito poľami alebo hodnoty napísané ručne.
  MCP `inverter_losses`.
- Straty tranzistora v polmoste rátajú aj spätné zotavenie diódy protiľahlého spínača pri tvrdom zapnutí
  (pole `QRR`, kremíkové MOSFET-y); MCP `transistor_losses` ho vracia ako `reverse_recovery`.

### Export STEP so skutočnými tvarmi súčiastok (T-03)

- Súčiastky idú do STEP so tvarom svojho 3D modelu namiesto kvádra: každý model raz ako diel z rovinných plôch
  (trojuholníky, plochy jednej roviny zdieľajú rovinu), každá súčiastka ako výskyt v zostave „components“ pomenovaný
  označením (U1, C5...), umiestnený ako na doske (spodná strana otočená okolo osi Y), s farbami modelu. STMBL 4.0:
  386 súčiastok, 24 MB, 1,4 s. Overené načítaním cez Open CASCADE (rovnaké jadro ako FreeCAD).

### Okrúhle tvary v 3D

- Otvory, okrúhle plôšky, konce ciest a kružnice potlače majú v 3D toľko strán, koľko ich kruh daného polomeru
  potrebuje (odchýlka od kruhu najviac 4 µm) – doteraz vždy 14 strán a 24 pri kružniciach, takže väčšie otvory boli
  viditeľne mnohouholníky.
- Zaoblené plochy modelov sa osvetľujú plynulo (normály v rohoch trojuholníkov spriemerované cez hrany pod 40°,
  ostré hrany ostávajú ostré): valec kondenzátora či konektora je okrúhly, nie pás plochých pruhov. Platí pre všetky
  modely, aj v pribalených knižniciach.
- Modely zo súborov STEP sa delia na trojuholníky jemnejšie (uhlová odchýlka 0,2 rad namiesto 0,5): okrúhle telá
  (kondenzátory, konektory) majú 32 strán namiesto 13. Platí pre modely prevedené odteraz; knižnice `oh_*` sú
  prevedené nanovo (súbory modelov asi 2,3× väčšie), ostatné pribalené knižnice zatiaľ nie.

### Originálne 3D modely v knižniciach oh_*

- Knižnice `oh_STMBL`, `oh_OpenDrone`, `oh_VESC`, `oh_HADES` a príklady STMBL a drony už nemajú vygenerované kvádre: modely sú
  originálne modely KiCadu 10. Puzdro projektu pod vlastným menom dostane model štandardného puzdra s rovnakými plôškami,
  posunutý a otočený tak, ako sedí na ňom (`tools/oh/kicad_match.py`).
- Model z knižnice sedí aj na súčiastke, ktorej plôšky ležia voči puzdru knižnice zrkadlovo alebo otočené (súčiastka
  zo spodnej strany prenesená z KiCadu): „Dať súčiastkam 3D modely z knižnice“ (MCP `models_from_library`) model
  zrkadlí a otočí podľa plôšok. Doteraz bol napr. modul IGBT v STMBL 5.0 vysunutý mimo svojich vývodov a konektory
  na spodnej strane obrátené.
- Model štandardného puzdra KiCadu nájdený podľa mena sa tiež umiestňuje podľa plôšok – staré puzdrá (napr.
  `Socket_Strip_Angled_2x06`) ležia otočené oproti novým; otočenie starého modelu .wrl sa už neprenáša (puzdrá
  SOIC-8 v STMBL boli otočené o 90°). Plôšky sa párujú podľa čísel, montážne plôšky s iným menom (JST SH: P1/P2 a MP)
  podľa polohy; plôšky len pre pastu sa nerátajú. Kde projekt sám zmenšil či zväčšil model blízkeho puzdra (HADES),
  ostáva jeho mierka.
- Nové modely: tranzistory D2PAK-7 vo VESC 4.12 (TO-263-7), kryštály 5 × 3,2 mm (STMBL, VESC), budič DRV8302 vo VESC
  (HTSSOP-56 s plôškou; puzdro, ktoré nemá odkrytú plôšku, sa páruje aj s puzdrom s ňou).
- Model súčiastky sa berie z knižnice jej puzdra: rôzne knižnice majú model rovnakého mena (napr.
  `SOIC-8_3.9x4.9mm_P1.27mm.step`) umiestnený pre svoje puzdro inak a doteraz vyhrala posledná načítaná – puzdrá
  SOIC, SOP, SOT-23 a LQFP tak ležali otočené či obrátene.
- Model na súčiastke zo spodnej strany sedí aj vtedy, keď má puzdro o plôšku či dve viac alebo menej (odkrytá plôška
  nakreslená inak) a keď majú niektoré plôšky rovnaké meno (párujú sa podľa mena tie, ktoré ho majú jedinečné).
- tools/oh: z viacerých puzdier rovnakého mena v projekte sa berie to, s ktorým je nakreslená doska; vlastný STEP
  projektu sa umiestni tak, ako ho umiestňuje kresba puzdra, ktorá ho menuje (nie podľa starého .wrl).
- Model, ktorý starý projekt mierkoval pre .wrl (napr. 0.3937) alebo umiestňoval v palcoch (`at`), má pri štandardnom modeli
  KiCadu mierku 1 – SOIC-8 v STMBL bol predtým 2,5× menší a kryštál obrovský.

### Straty a teplota tranzistora

- Kalkulačky (Doska → Kalkulačky…) majú novú záložku **Straty tranzistora**: tranzistor zo schémy (súčiastky s poľom RDS(on) max – napr. EPC) alebo zadané hodnoty, pracovný bod polmostu (napätie, prúd, strieda, frekvencia, budenie hradla, plató, odpor obvodu hradla, mŕtvy čas, okolie, tepelný odpor puzdra do vzduchu) a výsledok: straty vedením (RDS(on) rastie s teplotou prechodu), pri zapnutí a vypnutí (z nábojov QGS a QGD a prúdu hradla), výstupným nábojom QOSS, v mŕtvom čase (synchrónny spínač), výkon budiča na hradle, ustálená teplota prechodu a puzdra a graf ohrevu prechodu v čase podľa Fosterovej siete z tepelného modelu.
- Nástroj MCP `transistor_losses` počíta to isté pre súčiastku schémy (`reference`) alebo zadané polia.
- Hodnoty polí sa čítajú s jednotkami a predponami (`7 mOhm at VGS 5 V`, `6 nC`, `1.414 K/W`).

### Projekty KiCad 5 a staršie, príklady STMBL a drony

- `import-kicad` prenesie aj projekty KiCad 5 a staršie (.pro, .sch): listy schémy (súčiastky, vodiče, zbernice, uzly, nezapojené vývody, mená spojov, globálne a hierarchické návestia, poznámky, podlisty) so značkami z cache knižnice projektu (`-cache.lib`), z knižnice záchrany (`-rescue.lib`) a z vlastných knižníc, ktoré menuje `sym-lib-table`. Súčiastky na liste použitom viackrát dostanú svoje označenia z riadkov AR.
- Obrys dosky sa načíta aj z kresieb na Edge.Cuts vo vnútri puzdra (niektoré dosky majú obrys ako puzdro), z Bézierových kriviek a zo starých oblúkov KiCad 5 (stred, začiatok, uhol).
- Projekt s bodkou v mene (napr. `stmbl_5.0.kicad_pro`) sa už nájde – meno sa neskracovalo za poslednou bodkou.
- Nové knižnice `oh_STMBL`, `oh_OpenDrone`, `oh_VESC`, `oh_HADES`: puzdrá a značky prenesených projektov, ktoré ostatné knižnice nemali, s 3D modelmi – vlastnými modelmi projektov a štandardnými modelmi KiCadu (hľadanými aj podľa starších mien). Dosky príkladov majú z nich 3D modely. Generátor `tools/oh/oh_libraries.py`.
- Hodnoty súčiastok v schéme sú napísané rovnakým písmom ako ich označenie (rovnako veľké a tučné).
- Nové príklady: servoménič STMBL 4.0 (KiCad 5) a 5.0 (fork jstjst) v `examples/stmbl`, regulátory motorov OpenESC-20x20, OpenESC-30x30, VESC 4.12 a riadiace jednotky OpenFC-Lite, HADES v `examples/drony` – schéma aj doska, s licenciami pôvodných projektov.

### Knižnica EPC – tranzistory eGaN a ePower Stage (K-08)

- Značka môže mať vo vnútri nápisy (nový druh kresby „Text“: v knižnici `{"text", "at", "size"}`, na hárku vždy vzpriamený, v SVG/PDF aj v editore knižníc). Editor knižníc už pri skrytých vývodoch nepíše ich čísla a mená (len slabá čiara; ukáže ich po vybratí) – skryté vývody poukladané na viditeľnom (ďalšie zeme, tepelná plôška) sa neprepisovali cez jeho číslo.
- Značky budičov GaN (LMG1210, NCP51810, STDRIVEG600, uP1966E, EPC33110) sú nakreslené podľa blokových schém výrobcov: vývody tam, kde ich má katalógový list, a vo vnútri bloky (vstupy so Schmittovým klopným obvodom, logika, posun úrovne, budiče, výstupné tranzistory, regulátory, UVLO); mená vývodov stoja nad ich čiarami mimo tela. Kresby sú v `tools/epc/block_diagrams.py`.
- Nová knižnica `ctrlLIBRARY/fab_GaN_DRV`: budiče polmostov pre tranzistory GaN – TI LMG1210 (WQFN-19 RVR s dvoma tepelnými plôškami, pasta 83 %), onsemi NCP51810 (QFN15 4 × 4), ST STDRIVEG600 (SO-16). Plôšky podľa odporúčaných obrazcov z katalógových listov, jednoduché vygenerované 3D modely, polia s odkazmi na katalógový list, stránku výrobcu a poznámkami k návrhu dosky. LMG1210 má v sebe model PSpice od TI (SNOM677) s priradenými vývodmi, overený v ngspice. Generátor `tools/gandrv/gandrv_library.py`.
- Nová knižnica `ctrlLIBRARY/fab_EPC`: 123 súčiastok EPC (eGaN FET, polmosty, ePower Stage, rad-hard EPC7xxx, varianty _55 s olovnatou spájkou, budič uP1966E) v 60 puzdrách s 3D modelmi. Puzdrá a značky sú z knižnice EPC pre Altium (2026 Q4, najnovšie plôšky), čo v nej nie je, z knižnice EPC pre KiCad; súčiastky, ktoré nie sú v žiadnej, ale majú rovnaký čip a plôšky ako iná, dostali jej značku a puzdro (overené podľa ich katalógových listov).
- Každá súčiastka má parametre zo stránky EPC (VDS, VGS max, RDS(on), ID, pulzný prúd, QG, QGS, QGD, QOSS, stav, puzdro), katalógový list, stránku súčiastky, odkazy na modely PSPICE, TSPICE, LTspice, Spectre, tepelný model a PLECS, tepelné odpory RthJB, RthJC a Fosterove siete z tepelného modelu (pre výpočty) a poznámky EPC k montáži a návrhu (Appnote_GaNassembly, Using GaN). 86 súčiastok má celý model (PSpice, pri integrovaných obvodoch behaviorálny model EPC pre LTspice alebo PSpice) a dá sa simulovať v ngspice.
- Holé čipy EPC2090, EPC2091, EPC2092 (medené stĺpiky, na hybridné obvody a moduly) majú puzdro z bodov ich výkresu (plôška = stĺpik, maska presne nad ním, bez pasty) a jednoduchý 3D model; EPC33110 (3-fázový ePower Stage) má plôšky obkreslené z odporúčanej plošky v katalógovom liste; uP1966E (uPI, WLCSP 1,6 x 1,6) podľa svojho katalógového listu.
- Knižnicu vyrába `tools/epc/epc_library.py` (pozri `tools/epc/README.md`).

### Knižnice Altium (.PcbLib, .SchLib)

- `ctrleda-cli convert-kicad` číta aj knižnice Altium: puzdrá (plôšky, potlač, dvorček okolo plôšok, okraje masky a pasty plôšok zadané ručne, otvory masky a šablóny nakreslené ako samostatné plôšky alebo oblasti) a značky (vývody aj v binárnom zápise knižníc, čiary, obdĺžniky, mnohouholníky, kruhy, oblúky, popis, parametre, puzdro). Vývody položené na sebe (veľa vývodov drainu tranzistora) sa kreslia raz, ostatné sú skryté. `--prefer-altium` dá prednosť súčiastke z Altia pred rovnomennou z KiCadu. Puzdro z Altia dostane STEP model svojho mena (alebo najdlhšieho začiatku mena), model kreslený od rohu sa posunie pod plôšky.

### Maska a pasta presne podľa výrobcu

- Import KiCad berie okraje masky a pasty jednotlivých plôšok (`solder_mask_margin`, `solder_paste_margin`) a plôška bez vrstvy masky alebo pasty nemá otvor. Doteraz mali všetky plôšky okraj podľa pravidiel dosky – plôšky definované maskou (EPC, čipy BGA) vyšli nesprávne.
- Otvory, ktoré puzdro kreslí na vrstvách masky a pasty (mnohouholníky, kruhy, čiary), idú do Gerberov masky a pasty; plôška zmenšená zápornym okrajom na nič nedá žiadny otvor.

### Simulácia s modelmi výrobcov

- Model, ktorý si súčiastka nesie v poli `spice_lib` (text `.subckt` alebo `.model`), ide do netlistu – každý raz. Pole `spice_dialect` (`pspice`, `ltspice`) spustí ngspice v režime toho simulátora (modely EPC a iných výrobcov).

### Čísla vývodov v editore knižnice

- Číslo vývodu stojí tesne nad svojou čiarou a je veľké podľa nastavenia „Veľkosť čísel vývodov“ (Nastavenia → kreslenie schémy), aj pri malom priblížení. Predtým malo stálu veľkosť v bodoch obrazovky a pri hustých vývodoch vyzeralo ako číslo vývodu nad ním.

### Podlhovasté otvory (sloty) plôšok

- Plôška môže mať podlhovastý otvor (frézovaný slot): v tabuľke plôšok editora knižnice sa zadá ako „2,85 x 1,35“ (rozmer pozdĺž osí plôšky), v MCP nástroji footprint_create cez `drill_height`. KiCad `(drill oval …)` sa načíta celý (doteraz sa vzal len prvý rozmer).
- Vŕtacie súbory Excellon majú sloty ako G85 (tak ich píše KiCad); prehliadač Gerber ich načíta späť ako ťah. Otvor sa kreslí na doske, v editore knižnice, v SVG a DXF, v 3D náhľade a v exporte STEP (doska s podlhovastým otvorom).
- Kontrola návrhu: najmenší otvor sa meria na užšej strane slotu, medzikružie na každej strane plôšky zvlášť, vzdialenosť otvorov a odstup medi od otvorov bez medi po celej dĺžke slotu.

### Knižnica výkonových modulov IPM – Fuji Electric (K-08)

- Nová knižnica `ctrlLIBRARY/fab_IPM` obsahuje všetkých 23 typov Fuji Small IPM X zo stránky výrobcu v štyroch puzdrách:
  - P633A – 600 V, 15–35 A
  - P633C – 650 V, 15–35 A
  - P641 – 650 V, 20–40 A
  - P642 – 650 V, 50–75 A
- Každý typ má symbol nakreslený ako vnútorná schéma v katalógovom liste Fuji: riadiace vývody vľavo v poradí čísel (chýbajúce čísla ako medzery), budiče HVIC (jeden alebo jeden na fázu) a LVIC, bootstrap diódy s rezistorom, šesť IGBT so spätnými diódami ako tri polmosty, vpravo P, U, V, W a N(U/V/W). K tomu polia výrobca, MPN, napätie, prúd, popis, odkaz na katalógový list (PDF) a na stránku typu, puzdro s plôškami a 3D model výrobcu.
- Plôšky sú na miestach špičiek vývodov odmeraných v STEP modeloch Fuji (odchýlka do 0,36 mm, čo je polovica šírky vývodu).
- **Mitsubishi DIPIPM** – 77 typov v siedmich puzdrách, každé podľa 3D modelu výrobcu (plôšky overené pod špičkami vývodov modelu): Super Mini DIPIPM (Ver.6/Ver.7 E6 aj F6, SiC PSF15/25S92F6), SLIMDIP (S, M, L, W, X, Z, SiC PSF15SG1G6, PSH15SG1G6; rovnaké vývody ako Fuji P641), Compact DIPIPM (PSS30/50SF1F6), Mini DIPIPM TYPE-B (PSS20–50S71F6, S73F6, 1200 V S72FT a S73FT), Large DIPIPM (Ver.6 aj Ver.4 – výrobca pre ne dáva ten istý model), DIPIPM+ (CIB aj CI) a Large DIPIPM+. Čísla vývodov sú skontrolované proti KiCad dátam Mitsubishi, kde ich výrobca dáva.
- Veľké vývody Large DIPIPM+ stoja na dvoch nožičkách: puzdro má pre každú nožičku plôšku s tým istým číslom. Výkonové vývody Large DIPIPM a Large DIPIPM+ majú podlhovasté otvory podľa katalógového listu.
- Symboly Mitsubishi sú nakreslené ako vnútorná schéma v ich katalógových listoch (mená vývodov VUFB, VP1, VNC, FO, CIN, CFO, VOT…). Moduly s usmerňovačom a brzdou (DIPIPM+) majú tieto časti ako samostatné bloky symbolu: usmerňovač so vstupmi R, S, T vľavo a výstupmi P1, N1 vpravo, brzdový tranzistor s vlastným budičom vľavo a B, N(B) vpravo.
- 3D modely Mitsubishi sú v knižnici so súhlasom, ktorý má autor programu; skript ich vie pre iné podmienky z knižnice vynechať.
- **Silan** – všetkých 104 typov zo stránky výrobcu (97 položiek, DIP/SOP varianty DIP-23E/SOP-23H ako samostatné typy) v 16 puzdrách: DIP-24HL, SDIP-26 (ako SLIMDIP), DIP-27H (ako onsemi SPM27), DIP-29A (ako Mitsubishi Mini DIPIPM), DIP-25B/E, DIP-23E, DIP-2VA/B/C, DIP-Q25A, DIP-U33A (menič + PFC), DIP-T46A (dva meniče) a SMD puzdrá SOP-23H, SOP-2V, SOP-30A, SOP-37H (s MCU). Vývody podľa tabuliek v katalógových listoch Silan, rozostupy podľa výkresov puzdier; puzdrá, pre ktoré nie je model iného výrobcu, majú 3D model vygenerovaný z rozmerov výkresu (`gen3d`).
- Symboly Silan podľa vnútornej schémy výrobcu: tri budiče polmostov (HVIC pre každú fázu bez LVIC), jeden budič pre všetkých šesť tranzistorov (SOP-30A, SOP-2V), MOSFET namiesto IGBT, kde ich modul má, spoločný N pre tri emitory (DIP-Q25A), PFC ako samostatný blok so vstupom GATE vľavo a PF+1, PF+2, PF- vpravo (DIP-U33A), dva meniče ako dva bloky symbolu (DIP-T46A) a modul s vlastným MCU ako jeden riadiaci blok (SOP-37H). Symbol modulu, ktorý má nízku stranu na prvých vývodoch (DIP-27H), je kreslený ako u výrobcu: čísla odspodu, horná strana hore.
- Puzdrá ctrlEDA vedia SMD moduly (plôšky `smd`, model s vývodmi do strany); všetkých 16 puzdier Silan prejde DRC s predvolenými pravidlami.
- Knižnicu vyrába skript `tools/ipm/ipm_library.py`; ďalší výrobcovia (Mitsubishi, Silan, Invsemi, onsemi) sa doplnia do toho istého skriptu.

### Ťahanie položenej cesty myšou (drag)

- Vybraná cesta sa dá chytiť myšou a posunúť do boku (ako drag v KiCade). Ide po mriežke a ráta sa len posun naprieč cestou.
- Susedné cesty sa posúvajú po svojej línii, takže ostanú v pôvodnom smere. Kde cesta končí na plôške, prekove alebo odbočke, pripojí ju kúsok pod 45°.
- Ak je zapnuté Nástroje → Odtláčať iné cesty, ťahaná cesta odtlačí cesty a prekovy iných sietí. Tam, kde by porušila pravidlá, sa cesta zastaví na poslednom dovolenom mieste. Zamknutá cesta sa nehýbe.
- Celé ťahanie sa vracia jedným krokom späť. MCP `track_drag` (cesta sa určí bodom na nej, `dx`/`dy` v mm).

### Autorouter vedie diferenciálne páry ako páry

- Autorouter najprv vedie diferenciálne páry, ktoré ešte nemajú nič položené: každý ako pár vedľa seba s medzerou z pravidiel, s vyrovnanými dĺžkami. Až potom ostatné siete.
- Pár, ktorý sa ako pár nezmestí, vedie ako dve samostatné siete a v zozname problémov povie prečo. MCP `autoroute` má voľbu `pairs` (predvolene zapnuté) a vracia `pairs_routed`.

### Odtláčanie, druhá časť (R-01)

- Ťahaná cesta odtlačí aj **prekov inej siete**: prekov ustúpi priamo od cesty a cesty, ktoré na ňom končia (na všetkých vrstvách), idú s ním. Ak by cesta od prekovu ostala šikmo, položí sa znovu ako rovný a šikmý kúsok pod 45°.
- Neodtláča sa zamknutý prekov ani prekov v plôške; v náhľade je nové miesto prekovu vyznačené krúžkom.
- MCP `track_add` s `shove: true` posúva prekovy tiež.

### Vyvedenie BGA a jemných puzdier – fanout (R-09)

- Doska → **Vyviesť vybranú súčiastku (fanout)** (aj MCP `fanout`): každá plôška so sieťou dostane krátku cestu a prekov, aby jej sieť mohla pokračovať na inej vrstve.
- **BGA**: prekov v strede medzi štyrmi guličkami, smerom do rohu svojej štvrtiny („psia kosť“). Vonkajší rad guličiek ostáva na vrchnej vrstve (v MCP `outer_rings`, 0 = všetky).
- **QFN, QFP** (aj rozteč 0,4 mm): cesta rovno von zo strany a prekov za plôškou; prekovy susedov striedavo v dvoch radoch, lebo prekov je širší než rozteč. Plôška pod telom sa nechá tak.
- Nič, čo by porušilo pravidlá, sa nepoloží; plôšky bez miesta sa spočítajú. V MCP sa dá dať menší prekov pre jemné puzdrá (`via_diameter`, `via_drill`).

### Diferenciálne páry vedené automaticky (R-04)

- Doska → **Viesť diferenciálny pár automaticky...** (aj MCP `diff_pair_autoroute`): pár sa vedie od plôšok jedného konca k plôškam druhého sám – obe cesty vedľa seba s medzerou z pravidiel, okolo všetkého, čo stojí v ceste.
- Kde treba, pár prejde na inú vrstvu dvoma prekovmi vedľa seba a vráti sa. Z plôšok vyjde rovno von, za koncom plôšky sa pod 45° stiahne k páru a pri druhom konci sa znovu rozostúpi.
- Keď sú kladná a záporná plôška na dvoch koncoch naopak, pár súčiastku obíde a príde z druhej strany. Keď na to nie je miesto, povie, že by sa cesty museli skrížiť.
- Na konci obe siete vyrovná na rovnakú dĺžku malými vlnkami na kratšej (aj na viacerých úsekoch).
- Sieť s viac ako dvoma plôškami (USB-C má každú linku dvakrát) sa spojí medzi dvoma najvzdialenejšími plôškami; ostatné nechá autorouteru.
- Kontrola medzery páru (`diff_pair_gap`) už nepočíta úsek, ktorý vychádza z plôšky – tam idú cesty od seba tak, ako má plôšky súčiastka.
- Nepoloží nič, čo by porušilo pravidlá, a povie prečo.

### Inštalátory pre Linux a macOS (O-06)

- CI pri ručnom spustení a pri značke verzie vyrobí okrem balíkov pre Windows aj **AppImage pre Linux** (Qt, Open CASCADE, knižnice a príklady v jednom súbore) a **disk .dmg pre macOS** (ctrlEDA.app aj s nástrojom ctrleda-cli). Pri značke verzie pribudnú do vydania.
- Oba balíky CI hneď skúša: zabalený program sa spustí a nakreslí okno.
- Program má vlastnú ikonu (okno, menu v Linuxe, Dock v macOS).
- macOS: balík nie je podpísaný účtom Apple – prvé spustenie pravým klikom → Otvoriť.

### Odtláčanie spojov pri ťahaní (R-01)

- Cesta ťahaná rukou **odtlačí cesty iných sietí** zo svojej cesty ako v KiCade: zasiahnutá cesta sa ohne okolo novej v odstupe podľa pravidiel, po smeroch 0/45/90°, a za ňou sa vráti na svoju pôvodnú dráhu. Odtlačená cesta môže ďalej odtlačiť ďalšiu.
- Kým sa ťahá, náhľad ukáže, kam sa cesty posunú (pôvodná poloha čiarkovane). Odtlačenie a nová cesta sú jeden krok späť.
- Neodtláča sa: plôška, prekov, zamknutá cesta, cesta, ktorú by nová prekrížila, ani taká, čo by po odtlačení porušila pravidlá – vtedy nastúpi obchádzanie (ak je zapnuté).
- Nástroje → **Odtláčať iné cesty** (predvolene zapnuté); MCP `track_add` s `shove: true`.

### Import z Altium Designer (I-04, druhá časť)

- Súbor → Importovať → **Altium Designer → Importovať projekt Altium...** (aj MCP `altium_project_import`): projekt .PrjPcb so všetkými listami a doskou, alebo samostatný .SchDoc či .PcbDoc (binárne súbory OLE, ako staré súbory Office – číta ich vlastný kód).
- Doska: obrys (aj oblúky), použité vrstvy medi, súčiastky na vrchu aj spodku s plôškami (okrúhle, obdĺžnikové, osemuholníkové; SMD aj THT, neprekovené otvory), siete, cesty, oblúky po kúskoch, prekovy aj slepé/vnorené, polygóny ako rozliata meď, čiary potlače.
- Schéma: súčiastky s vývodmi a kresbou svojej časti (aj viacdielne U1A/U1B ako jednotky), označenia, Comment ako hodnota, púzdro z modelu PCBLIB, vodiče, názvy sietí, napájacie porty ako napájacie symboly, porty, texty. Ďalšie listy ako listy v prvom; názvy sietí sú globálne ako v plochom projekte Altium.
- Čo neprišlo (výplne, oblasti, texty dosky, obrázky, hierarchické symboly listov), povie správa po importe.
- Overené na projekte eDP adaptéra (bunnie, z testovacích dát KiCadu): 115 súčiastok na doske, 1 290 ciest, 214 prekovov, 2 listy so 124 súčiastkami a 78 sieťami – rovnako ako doska.

### Import z EAGLE (I-04, prvá časť)

- Súbor → Importovať → **EAGLE → Importovať projekt EAGLE...** (aj MCP `eagle_project_import`): schéma (.sch) a doska (.brd) rovnakého mena z EAGLE 6 a novšieho / Fusion Electronics (XML).
- Doska: obrys z vrstvy Dimension (oblúky, kruhy, výrezy), použité vrstvy medi, súčiastky s plôškami (SMD so zaoblením, THT štvorcové/okrúhle/podlhovasté/osemuholníkové, veľkosť podľa pravidiel návrhu), otvory, potlač a dokumentácia, siete, cesty (oblúky po kúskoch), prekovy aj slepé/vnorené, polygóny ako rozliata meď, texty dosky so zarovnaním; súčiastky na spodnej strane; skryté a presunuté (smashed) názvy a hodnoty.
- Schéma: súčiastky so symbolmi z knižníc v súbore (brány zariadenia ako jednotky, čísla vývodov podľa padov), hodnoty, púzdra, MPN a výrobca z atribútov, siete ako vodiče s názvami, napájacie symboly, texty a čiary; ďalšie listy ako listy v prvom, siete cez listy globálne.
- Overené na projekte Adafruit AHT20: 19 súčiastok, 82 ciest, 11 prekovov, 2 polygóny, všetky siete prepojené (0 otvorených spojov), schéma s rovnakými 6 sieťami ako doska.

### Simulácia SPICE cez ngspice (S-17, prvá časť)

- Schéma → **Simulovať...**: pracovný bod (tabuľka napätí a prúdov), DC rozmietanie zdroja, AC (frekvenčná charakteristika – zisk v dB alebo fáza, frekvencia v logaritmickej mierke) a prechodový dej v čase. Čísla sa píšu ako v SPICE (1u, 10k, 2.2meg).
- Siete na sledovanie sa zaškrtnú v zozname, ďalšie sondy sa dopíšu (i(V1), v(A,B)). Myš nad grafom ukáže hodnoty všetkých priebehov; výsledok sa dá uložiť ako CSV.
- Spúšťa sa nainštalovaný ngspice (nájde sa na PATH alebo v bežnom mieste na Windows, cesta sa dá zadať); chyby ngspice okno vypíše.
- MCP `sch_simulate` (op/dc/ac/tran, sondy, zriedenie na `max_points`).

### Posun názvu a čísla jedného vývodu (S-02)

- V editore knižnice má tabuľka vývodov značky stĺpce **Posun názvu** a **Posun čísla** (x y v jednotkách okna): názov alebo číslo jedného vývodu sa posunie zo spoločného miesta – napr. názov, ktorý zasahuje do kresby. Posun sa otáča a zrkadlí so súčiastkou, kreslí sa v schéme, v PDF aj v editore a ukladá sa do súboru.

### Obrázky a tabuľky v schéme (S-07)

- Nástroj **Obrázok**: PNG alebo JPEG na liste (logo, fotka, nákres konektora); veľkosť podľa súboru (DPI, inak 300 ako KiCad), uloží sa priamo do projektu. Vo Vlastnostiach poloha, šírka (výška drží pomer) a iný súbor.
- Nástroj **Tabuľka**: zoznam revízií, tabuľka vývodov, nastavenia; bunky sa píšu v mriežke vo Vlastnostiach, počet riadkov a stĺpcov, šírky stĺpcov, výška riadkov, písmo, prvý riadok tučne.
- Obe sa vyberajú, ťahajú po rastri, kopírujú, mažú a vracajú späť ako ostatné kresby; sú v obrázku, PDF aj SVG schémy.
- Import z KiCadu prenesie obrázky (podľa mierky, umiestnené stredom) aj tabuľky (šírky, výšky, texty, hlavička).
- MCP: `sch_image` (súbor alebo Base64, šírka), `sch_table` (bunky, šírky, `index` na zmenu), `sch_info` ich vypisuje, `sch_erase` maže.

### Vývody blokov hárkov s tvarom

- Vývod bloku hárku má tvar ako hierarchický názov (vstup, výstup, obojsmerný, tri-state, pasívny); na okraji bloku je jeho značka – vstup ukazuje do bloku – a názov vnútri za ňou (ako v KiCade).
- Okno Vývod hárku ponúkne hierarchické názvy z vnútra hárku, ktoré ešte nemajú vývod, a prevezme ich tvar.
- Okno hárku: **Pridať vývody pre hierarchické názvy vnútri** – výstupy na pravý okraj, ostatné na ľavý, na voľné miesta po rastri; blok sa podľa potreby predĺži; existujúce vývody prevezmú tvar svojho názvu. Bloky, ktoré hárok opakujú, idú s ním.
- Tvar vývodov sa ukladá do súboru a prenáša z KiCadu; MCP `sch_sheet_add` (pins s `shape`), nový `sch_sheet_sync`, `sch_info` vypisuje tvar.

### Názvy sietí ako v KiCade

- Tri druhy názvov sietí: **obyčajný** (platí na svojom hárku, píše sa priamo na vodič, bez štítku), **globálny** (tá istá sieť na každom hárku, na štítku) a **hierarchický** (vedie signál z hárku na vývod s rovnakým názvom na jeho bloku o hárok vyššie; malá značka a názov za ňou).
- Tvar globálneho a hierarchického názvu: vstup, výstup, obojsmerný, tri-state, pasívny – konce štítku ukazujú, kam signál ide (ako v KiCade).
- Smer: automaticky (od súčiastky; na konci dosť dlhého vodiča sa obyčajný názov píše pozdĺž neho, inak za jeho koniec; na zvislom vodiči zvisle) alebo vpravo/hore/vľavo/dole. **R** otočí vybraný názov o štvrť otáčky, **X** ho prevráti vľavo/vpravo.
- Nástroje vľavo: Názov siete (L), Globálny názov siete (Ctrl+L), Hierarchický názov siete (H); okno pri vkladaní a Vlastnosti majú druh, tvar a smer.
- Šírka štítku podľa skutočného písma (nie odhadom podľa počtu znakov), kliknutie trafí názov presne tam, kde je nakreslený.
- Kontrola schémy: hierarchický názov bez vývodu s rovnakým názvom na bloku hárku (alebo na hornom hárku) je chyba.
- Import z KiCadu prenesie druh, tvar aj smer (uhol a zarovnanie) názvov; súbor ich ukladá.
- MCP `sch_label`: `kind` (plain/global/hierarchical), `shape`, `direction`, a `index` na zmenu existujúceho názvu; `sch_info` ich vypisuje.
- Farby: vlastná farba obyčajných a hierarchických názvov (Nastavenia → Farby a čiary); názvy vývodov blokov hárkov už nie sú v KiCad farbách biele (neviditeľné).

### Jemné šípky a značka v knižnici

- **Šípky všade tenké a otvorené** (ako „˅“) namiesto plných trojuholníkov: rozbaľovacie zoznamy, číselné polia,
  podponuky, stromy, tlačidlá s ponukou. Kreslia sa vo farbách zvolenej schémy.
- **Knižnica ukazuje schematickú značku aj pri puzdre**: tú, ktorá toto puzdro používa (najprv tvoju vlastnú),
  značku rovnakého mena (moduly) alebo základnú značku podľa mena puzdra (R_0402 → R, LED_0603 → LED, C_ → C,
  L_ → L, D_ → D), ak sedí počet vývodov. To isté v náhľade vlastností súčiastky na doske.
- Nový vlastný štýl schémy „ctrlEDA“ (predvolený): teplý papier, zelené vodiče, modré zbernice, bordové telesá so svetlou výplňou, petrolejové názvy, štítky sietí s bielym písmom a obrysom – čitateľný, pokojný, profesionálny. Pridané aj farby ako v KiCade („kicad“); „classic“ ostáva.
- Nastavenia → Farby a čiary: každá farba schémy aj dosky (papier, rámik, vodiče, uzly, zbernice, obrysy a výplň telies, vývody, ich názvy a čísla, označenia, hodnoty, napájanie, štítky sietí, nezapojené vývody, hárky, poznámky, vrstvy medi, potlač…) a hrúbky čiar a veľkosti písma; zmena sa hneď ukáže na malej ukážkovej schéme aj v okne. „Späť na pôvodné farby“.
- Nastavenia → Profily: všetky nastavenia (vzhľad, farby, písmo, myš, skratky, knižnice, MCP) pod menom; uložiť, použiť, zmazať, exportovať do súboru *.ctrlprofile a importovať na inom počítači.
- MCP: obrázky aj vo farbách „kicad“.
- Editor knižnice kreslí značku v tých istých farbách a hrúbkach ako schéma (názvy a čísla vývodov vo svojich farbách, obrysy hrubé ako v schéme pri danom priblížení, ostré rohy).

### Písmo výkresov a značky ako v KiCade

- **Čiarové písmo ako v KiCade, v dvoch podobách** (Zobrazenie → Vzhľad → Písmo výkresov):
  - **osifont, čiarové (ISO 3098)** – predvolené. Stredové čiary písma osifont (technické písmo podľa ISO 3098,
    obdoba TGL 0-17 a DIN 6776), vypočítané z jeho obrysov: 924 znakov, všetky písmená slovenčiny, češtiny,
    poľštiny, nemčiny, ukrajinčiny … aj Ω, µ, ±, °, ≤, ≥, √, ∞ a šípky.
  - **KiCad, čiarové (newstroke)** – písmo, ktorým píše KiCad, rovnako vysoké ako osifont.
  - Texty schémy, rámika, menoviek aj potlače dosky (obrazovka, PDF, SVG, Gerber, 3D) sa kreslia čiarami
    okrúhleho pera, ako v KiCade; v SVG ostávajú slová ako názov čiary, dajú sa vyhľadať a skopírovať.
  - Znak, ktorý jedno písmo nemá, sa vezme z druhého; potlač dosky predtým používala vlastné hrubé písmo
    na mriežke 4 × 8 bez väčšiny znakov.
  - Bežné písma systému ostávajú na výber (aj TGL 31034-1 a -2 a osifont ako bežné písmo); potlač dosky
    sa vtedy píše čiarovým osifontom. Kto mal TGL 31034-1 len ako predvolené, dostane osifont.
  - Dáta písiem robí `tools/stroke_fonts.py` (osifont: GPL 3 s výnimkou pre písma; newstroke: CC0).
- **Značky ako v KiCade:** telá súčiastok (odpor, IO, …), rámčeky menoviek a listov majú ostré rohy, čiary
  značiek 0,254 mm ako v knižniciach KiCadu (predtým 0,3 mm a zaoblenie 0,4 mm).

### Ostrejšie rohy

- Rámiky, polia, tlačidlá, ponuky, skupiny, posuvníky aj štítky v pohľade dosky majú úplne ostré rohy (bez
  zaoblenia, predtým 4–6 bodov).

### Každá stránka má svoje ponuky a panely; list a rámik ako v KiCade

- **Ponuky a panely podľa stránky**, ako v KiCade:
  - **Doska:** ponuky Doska a 3D; panely Siete, Vrstvy, Vlastnosti, Problémy.
  - **Schéma:** nová ponuka **Schéma** (aktualizácia dosky zo schémy a naopak, List a rámik, vloženie súčiastky,
    číslovanie, aliasy zberníc, kontrola); panely Listy, Vlastnosti, Problémy. Ponuky Doska a 3D, vrstvy a siete
    dosky ani výrobné exporty sa tu neukazujú; vo Vlastnostiach symbolu nie je 3D model ani strana dosky.
  - **Knižnica:** len Súbor, Úpravy, Zobraziť a Pomoc, bez panelov.
  - Príkazy, ktoré na stránke nie sú, nereagujú ani na klávesy, takže L je na schéme názov siete a na doske zámok.
- **Klik na rámik alebo rohovú pečiatku schémy** otvorí List a rámik (ťah myšou odtiaľ ďalej vyberá ako inde).
  Nad rámikom je kurzor ruka a v stavovom riadku nápoveda.
- **List a rámik má polia KiCadu:** názov, číslo, revízia, dátum, autor, firma, **poznámky 1–9**, papier
  (A5–A0, Letter, Legal, Tabloid, **ANSI A–E**, **vlastný rozmer**), orientácia a voľba **„pre všetky listy“**
  (pečiatka a papier na každý list, každý si nechá svoj názov). V textoch rámika platia aj mená KiCadu
  (`${COMMENT1}`…`${COMMENT9}`, `${REVISION}`, `${ISSUE_DATE}`, `${FILENAME}`, `${#}`, `${##}`).
- **Nový projekt začína na A4 s rámikom „Standard“** – rohová pečiatka ako v KiCade (štyri poznámky, firma,
  názov, rozmer, dátum, revízia, súbor, list).
- Import z KiCadu prenesie poznámky pečiatky, vlastný rozmer papiera a papiere USLetter, USLegal, USLedger.
  MCP `sch_sheet` vie poznámky, nové papiere a vlastný rozmer.
### Cesty medzi súčiastkami bez schémy

- **Cesta sa dá ťahať aj z vývodu, ktorý nemá sieť** (súčiastky položené priamo na dosku, bez schémy), ako v KiCade.
  Vývod dostane novú sieť pomenovanú podľa seba (`Net-(R1-Pad2)`), a kam cestu dotiahneš, tam vývod
  dostane tú istú sieť. Cesta končiaca na vývode, ktorý sieť už má, ju neprepíše. Ctrl+Z vráti cestu aj siete.

### Knižnica: umiestnenie 3D modelu ako v KiCade

- V editore knižnice pribudlo **Umiestnenie modelu**: posun (mm), natočenie (°) a mierka, každé v osiach X, Y, Z –
  rovnaké čísla a rovnaké poradie ako v KiCade (mierka, otočenie okolo X, Y, Z, posun). Zmena sa hneď ukáže
  v 3D náhľade a pohľad, z ktorého sa na súčiastku pozeráš, pri tom ostáva.
- Čísla sa ukladajú so súčiastkou (`model_placement` v súbore knižnice aj dosky) a po otvorení sú späť v poliach.
  Import puzdier z KiCadu si ich zapamätá tiež, takže ich v editore vidíš a vieš doladiť. MCP ich vracia v údajoch
  o puzdre (`model.placement`).

### Knižnica: 3D model sa dá otáčať

- V náhľade súčiastky (editor knižnice, výber súčiastky) sa 3D obrázok **otáča ťahaním ľavým tlačidlom**,
  **posúva pravým alebo stredným**, **približuje kolieskom** a dvojklik vráti pôvodný pohľad. Dá sa pozrieť
  aj zospodu. Počas ťahania sa kreslí hrubšie, po pustení načisto. Náhľad v editore knižnice je vyšší (240 bodov).

### Oprava ovládania okna (11. 12. 2026)

- **Okno sa zmestí na obrazovku notebooku.** Editor knižnice si vynucoval okno najmenej 1728 × 1009 bodov; na
  menšej obrazovke tak okno presahovalo a okraje panelov sa nedali ťahať (stredu nebolo z čoho ubrať). Polia
  súčiastky v editore knižnice sú teraz v rámiku s posuvníkom, najmenšie okno je 956 × 446.
- **Editor knižnice:** obrázky značky, puzdra a 3D modelu sú hore, tlačidlo „Uložiť do mojej knižnice“ dole,
  oboje stále na očiach; tlačidlá kresby sú po štyroch v rade.
- **Okraje panelov** sú viditeľné, 5 bodov široké a pri prejdení myšou sa rozsvietia – aj deliace čiary
  v editore knižnice (boli široké 1 bod). Panely sa už nedajú vytrhnúť zo stĺpca ťahom za nadpis.
- **Schéma:** prázdny list ukazuje papier, rámik a rohovú pečiatku hneď po založení projektu.
- **Horná lišta** je nízka: len ikony (18 bodov), názov príkazu je v bubline pod myšou.
- **Každé okno programu sa otvorí najviac také veľké ako obrazovka a celé na nej** (napr. výber súčiastky
  žiadal výšku 780 bodov) – spoločná poistka pre všetky dialógy.
- **Nastavenie dosky** si pýtalo okno široké 1425 bodov a **List a rámik** 1629 × 703; obe majú posuvník a zmestia sa na notebook.
  Test stráži, aby žiadne z okien (nastavenie dosky, prehliadač Gerberov, list a rámik) nepýtalo viac než obrazovka notebooku.

### Okno programu

- **Panely sa dajú ťahať na ľubovoľnú veľkosť.** Vlastnosti sú v rámiku s posuvníkom, takže neblokujú
  výšku ostatným – panel Vrstvy sa dá roztiahnuť tak, aby bolo vidno všetky vrstvy naraz, a pri prvom
  spustení už taký je. Stĺpce v paneli Siete a v poliach súčiastky sa dajú ťahať myšou.
- **Ponuky:** ikony stoja vo vlastnom stĺpci, s odstupom od okraja aj od textu; položky majú zaoblené
  zvýraznenie, oddeľovače a nadpisy panelov tenkú linku.
- **Ikony zodpovedajú príkazom:** 33 nových ikon (cesta, prekov, autorouter, kontrola pravidiel, rozliata
  meď, diferenciálny pár, meander, výrez, oblasť pravidiel, import, export, PDF, kalkulačky, hľadanie …)
  a 52 príkazov dostalo ikonu podľa toho, čo robia.
- **Predvolené farby:** meď na vrchnej strane je červená, na spodnej modrá.
- **Súbor → Import:** všetky importy sú v jednej ponuke, rozdelené podľa programu, z ktorého dáta
  prichádzajú – KiCad (projekt, puzdrá, symboly, netlist), externý router (Specctra SES), výkres z CAD (DXF).
- **Súbor → Export:** výrobné podklady, PDF, STEP, DSN pre externý router, DXF a SPICE netlist sú v jednej ponuke.

- Automatické rozmiestnenie (D-16): súčiastka, ktorá stojí cez okraj dosky – konektor na hrane, kolíkové lišty –
  pri rozmiestnení všetkých súčiastok ostane na svojom mieste a ostatné sa jej miestu vyhnú. Doteraz pre ňu
  „nebolo miesto“, ostala stáť a iné súčiastky sa položili cez ňu (skraty). MCP `autoplace` ich vráti v `kept_at_edge`.
- Prehliadač Gerberov: meranie sa chytá aj na hranu plôšky (kruhovej, obdĺžnikovej, oválnej), na bok čiary
  a na roh či hranu vyplnenej plochy – dá sa tak odmerať medzera medzi plôškami, nie len rozstup ich stredov.
- Kalkulačky začínajú s hrúbkou medi prednej vrstvy tejto dosky (zo skladby vrstiev) namiesto pevných 35 µm.
- Prehliadač Gerberov (V-08): číta makrá clôn (`%AM`) – kruh, čiaru, obdĺžnik, obrys, pravidelný mnohouholník
  a tepelný kríž, s premennými a výrazmi – a clony tvaru mnohouholníka (`P`). Súbory z KiCadu a iných programov
  so zaoblenými a otočenými plôškami sa tak zobrazia v skutočnom tvare namiesto bodky.
- Riadená impedancia v autorouteri (R-06): spoje siete, ktorej trieda žiada impedanciu, kladie autorouter na každej
  vrstve v šírke, ktorú tam tá impedancia dáva (doteraz v šírke z pravidiel); ostatné siete sa trasujú ako predtým.
- Autorouter je rýchlejší (R-12): bunky mriežky, ktoré zakrýva každá plôška, spoj a prekov, sa počítajú raz
  a pamätajú sa namiesto prepočtu pre každú sieť; odstup siete podľa triedy sa zistí raz a kontrola krátkych
  spojov pri plôškach pozerá len na meď v okolí. Doska S3: 24,5 s → 14,3 s, výsledok trasovania je rovnaký.
- Mikro prekov (D-09): pravidlá dosky môžu mať priemer a vrták mikro prekovu (Nastavenie dosky, MCP `rules_set
  micro_via_diameter/micro_via_drill`). Prekov medzi dvoma susednými vrstvami – Shift+V pri ťahaní spoja alebo
  `via_add` – ich dostane a kontrola pravidiel ho posudzuje podľa nich, nie podľa najmenšieho bežného prekovu.
- Oblasti s vlastnými pravidlami (D-10): oblasť môže mať „šírku nových spojov“ (okno oblasti, MCP `rule_area_add
  track_width`). Spoj ťahaný rukou alebo položený cez MCP `track_add` bez šírky sa na hrane oblasti rozdelí a vnútri
  má jej šírku – napr. užší spoj pod BGA.
- Riadená impedancia páru (R-06): trieda sietí môže mať žiadanú diferenciálnu impedanciu (Nastavenie dosky → Triedy
  sietí, stĺpec Impedancia páru; MCP `net_class_set diff_impedance`). Nástroj Viesť diferenciálny pár a MCP
  `diff_pair_route` položia oba spoje so šírkou a medzerou, ktoré ju na danej vrstve dávajú; kontrola `diff_pair_gap`
  porovná medzeru páru na každej vrstve zvlášť. Medzeru pre šírku a impedanciu vráti `impedance_width` s `diff_ohms`.
- Oblasti s vlastnými pravidlami (D-10): užší odstup oblasti teraz využije rozliata meď, autorouter aj ručné
  ťahanie spoja – pri medi, ktorá leží v oblasti celá aj s okolím obvyklého odstupu (napr. pod BGA alebo jemným
  konektorom). Kontrola pravidiel posudzuje takú dvojicu rovnako. Širší odstup oblasti platí ako doteraz.
- Slepé a vnorené prekovy v exportoch (D-09): netlist IPC-D-356 uvádza slepý prekov s prístupom len z tej strany,
  kam siaha, a vnorený vynecháva; Specctra DSN ich zapisuje s meďou len na ich vrstvách (doteraz ako priechodné).
- Zúženie spoja pri plôške (R-02): pri ručnom ťahaní spoj, ktorý nemá v plnej šírke miesto medzi susednými
  plôškami, vyjde z plôšky (alebo na ňu príde) najužším spojom z pravidiel a rozšíri sa hneď, ako sa zmestí –
  doteraz sa taký úsek ukázal červeno ako nepriechodný.
- Riadená impedancia (R-06): nový spoj siete, ktorej trieda žiada impedanciu a neurčuje šírku, dostane pri ručnom
  ťahaní aj cez MCP `track_add` šírku, ktorá tú impedanciu na danej vrstve dáva – po prekove na inú vrstvu sa šírka
  zmení sama. Šírka určená triedou alebo sieťou má prednosť.
- Diferenciálne páry (R-04): kláves V pri vedení páru položí prekov pre každý z dvoch spojov – stoja na konci
  úseku, každý na svojej strane a tak ďaleko od seba, ako žiadajú pravidlá – a pár pokračuje na druhej strane dosky.
- Dorovnanie dĺžok (R-05): meander môže mať zaoblené rohy – štvrťkruh v každom rohu, položený ako šesť krátkych
  úsekov. V oknách Dorovnať dĺžku a Zrovnať dĺžky sietí je voľba rohov (pravé, zrezané pod 45°, zaoblené), cez MCP
  `corners: "round"` v `track_tune_length` a `nets_match_length`.
- Riadená impedancia (R-06): trieda sietí môže mať žiadanú impedanciu (Nastavenie dosky → Triedy sietí, stĺpec
  Impedancia; MCP `net_class_set impedance`). Kontrola pravidiel `impedance` (varovanie) porovná šírku každého
  spoja takej siete so skladbou vrstiev – mikropásik na vonkajšej vrstve, pásik na vnútornej – a pri odchýlke nad
  desatinu povie, aká šírka by sedela. Šírku pre impedanciu na vrstve vráti MCP `impedance_width` a kalkulačka
  impedancie má riadok „Šírka pre impedanciu“.
- Diferenciálne páry (R-04): Doska → Viesť diferenciálny pár. Kliknutie na vývod jednej siete páru začne medzi
  oboma vývodmi, každé ďalšie kliknutie je roh trasy (po 45°) a oba spoje sa kladú vedľa seba s medzerou z pravidiel;
  kliknutie na vývod páru na druhom konci ukončí a napojí oba vývody. Backspace vráti roh, Esc ukončí, celý ťah je
  jeden krok späť. Prekážkam sa nevyhýba – po položení treba pustiť kontrolu pravidiel.
- Diferenciálne páry (R-04): MCP nástroj `diff_pair_route` položí oba spoje páru jedným ťahom pozdĺž osi medzi
  nimi – idú vedľa seba s medzerou z pravidiel a v každom rohu zatáčajú spolu. Vráti dĺžky oboch a rozdiel, ktorý
  vznikol v rohoch (vonkajší spoj je dlhší); upozorní, keď je medzera menšia než izolačná vzdialenosť sietí.
- Slepé a vnorené prekovy pri ručnom ťahaní spoja: Shift+V položí prekov len na susednú vrstvu a spoj pokračuje
  na nej (V ostáva priechodný prekov). V 2D má taký prekov polovicu vo farbe každej z dvoch vrstiev, ktoré spája.
- Slepé a vnorené prekovy (D-09): prekov môže spájať len časť vrstiev (od–do). Nastaví sa v okne Prekov (na doske
  s viac než dvoma vrstvami) alebo cez MCP `via_add from_layer/to_layer`. Spojitosť, kontrola pravidiel (izolačné
  vzdialenosti aj stena medzi otvormi) a výplne ho berú len na jeho vrstvách; meď je v Gerberoch len na nich,
  maska sa otvára len na strane, kam siaha, a vŕta sa do vlastného súboru pre každú dvojicu vrstiev
  (`<názov>-PTH-F_Cu-In1_Cu.drl`). Import z KiCadu takéto prekovy zachová (doteraz z nich robil priechodné).
  Autorouter a ručné ťahanie spoja robia naďalej len priechodné prekovy.
- Skladba vrstiev: doska s vlastnou skladbou ju pridá k výrobným podkladom ako `<názov>-stackup.txt` (obvyklá
  skladba sa výrobcovi neposiela – je to len predpoklad programu). Kalkulačka impedancie počíta vnútornú vrstvu,
  ktorá neleží v strede medzi rovinami (pole „dielektrikum k bližšej“, vzorec IPC-2141 pre nesúmerný pásik);
  pri voľbe vrstvy dosky sa vyplní samo. `stackup_get` pri vnútornej vrstve uvádza `to_nearer_plane`.
- Skladba vrstiev dosky (D-09, prvá časť): Nastavenie dosky → Vrstvy má tabuľku, z čoho je doska zložená spredu
  dozadu – meď a dielektriká s hrúbkou a permitivitou. Bez vlastnej skladby platí obvyklá pre daný počet vrstiev
  a hrúbku (fólia 35 µm, pri 4 a viac vrstvách prepreg 0,2 mm pod vonkajšími vrstvami, εr 4,5); tlačidlo „Obvyklá
  skladba“ sa k nej vráti. Pri vlastnej skladbe je hrúbka dosky súčtom vrstiev. Ukladá sa s doskou (`stackup`).
  Kalkulačka impedancie vie vziať hodnoty z vrstvy tejto dosky (mikropásik na vonkajšej, pásik medzi rovinami
  na vnútornej). MCP: `stackup_get`, `stackup_set`.
- Diferenciálne páry: nové pravidlo „medzera medzi spojmi páru“ (Nastavenie dosky, MCP `rules_set diff_pair_gap`;
  0 = nekontroluje sa) a kontrola `diff_pair_gap` – kde dva spoje páru idú vedľa seba (rovnobežne, na tej istej
  vrstve), majú držať zadanú medzeru s presnosťou na desatinu; hlási sa dĺžka, na ktorej nesedí, a najhoršia
  medzera. `net_lengths` pri páre ukáže, koľko ide vedľa seba (R-04).
- Zrovnanie dĺžok sietí: keď chýbajúcu dĺžku neunesie jeden úsek, meander sa rozdelí medzi viac úsekov siete
  (od toho s najväčším miestom); buď sa dĺžka dosiahne celá, alebo sa nezmení nič. Meander si teraz drží odstup
  aj od ostatných spojov vlastnej siete, aby sa nedotkol sám seba a neskrátil si cestu (R-05).
- Editor knižnice: vybraný oblúk puzdra aj značky má na vrchole úchytku – potiahnutím sa mení jeho vydutie
  (aj na druhú stranu), konce ostávajú na mieste (K-01).
- Celá vybraná skupina sa preklápa na druhú stranu dosky ako jeden blok: zrkadlí sa okolo vybranej súčiastky,
  spoje skupiny prejdú na zrkadlovú vrstvu a prekovy idú s nimi, takže blok ostane prepojený; dve preklopenia
  vrátia všetko presne. Súčiastky vybrané jednotlivo sa preklápajú každá na mieste ako doteraz. MCP: `group_flip` (D-11).
- Editor knižnice: roh plôšky v tvare mnohouholníka sa dá potiahnuť myšou – vybraná plôška ukáže rohy ako
  úchytky, chytená za roh mení tvar, chytená inde sa posúva ako doteraz. Rozmery plôšky a tabuľka sa prepočítajú;
  funguje aj pri otočenej plôške (D-01).
- Zrovnanie dĺžok sietí v okne má pole „Dĺžka, na ktorú sa zrovnajú“: siete sa dorovnajú na zadanú dĺžku namiesto
  najdlhšej z nich (stačí aj jedna sieť) a dĺžková skupina si cieľ pamätá (R-05).
- Celá vybraná skupina sa otáča ako jeden blok: súčiastky obehnú o štvrť otáčky okolo tej, ktorá bola vybraná,
  a spoje a prekovy skupiny s nimi, takže blok ostane prepojený; štyri otočenia vrátia všetko presne. Súčiastky
  vybrané jednotlivo (nie ako skupina) sa otáčajú každá na mieste ako doteraz. Ak je niektorá súčiastka skupiny
  zamknutá, blok sa neotočí. MCP: `group_rotate` (D-11).
- Odsunutie textov potlače (Doska → Odsunúť texty z plôšok, MCP `silk_tidy`) odsúva texty púzdier aj od textov
  iných súčiastok a textov dosky na tej istej strane, nielen z plôšok (D-06).
- Skupina súčiastok berie so sebou svoje prepojenie: pri zoskupení (Ctrl+G) sa k skupine pridajú spoje a prekovy,
  ktoré ležia celé medzi jej súčiastkami, a pri ťahaní skupiny myšou sa posúvajú s ňou (zamknuté ostanú).
  Zrušenie skupiny ich uvoľní. Ukladá sa do súboru. MCP: `footprint_group` hlási počet pridaných spojov a prekovov
  (voľba `with_copper`), nový `group_move` posunie celú skupinu (D-11).
- Kóta na vrstve drží aj na rohu výrezu v doske. Keď obrys alebo výrez dostane či stratí roh, kóta si svoj roh
  nájde podľa miesta a sleduje ho ďalej; ak roh zanikol, koniec ostane, kde bol (D-12).
- Hľadanie na doske (Ctrl+F) nájde aj prekovy (podľa mena siete) a kresby bez textu (podľa druhu – line, arc,
  circle, polygon – alebo podľa vrstvy, napr. F.SilkS); riadok výsledku ich vyberie a ukáže. Texty nakreslené
  na doske sa dajú hromadne nahradiť (pole „Nahradiť za“ a Nahradiť všetko). MCP: `board_find` a
  `board_replace_text` (S-12).
- Dĺžkové skupiny: skupina sietí, ktoré majú mať rovnakú dĺžku (dátové linky zbernice, hodiny a dáta), sa dá
  uložiť s doskou pod menom – v okne Doska → Zrovnať dĺžky sietí (pole „Uložiť ako skupinu“) alebo cez MCP
  `length_group_set`. Kontrola pravidiel potom hlási každú prepojenú sieť skupiny, ktorá je mimo tolerancie
  (`length_group`, varovanie), a skupina sa dá znova zrovnať podľa mena (`nets_match_length` s `group`).
  Siete sa pamätajú tak, ako boli napísané, takže vzor `DATA*` vezme aj siete pridané neskôr (R-05).
- Balíky knižníc: keď sa pri sťahovaní súboru preruší spojenie, program si ho vypýta znova (až trikrát), než
  vzdá celý balík. Ukázalo sa to na balíku s mnohými súbormi. Pribudol balík „fabrika“ (knižnica Pavla Krnáča,
  CC BY 4.0) v zozname balíkov.
- Tabuľky editora knižnice (plôšky, vývody, kresby), tabuľka rohov oblasti a otvorov krabičky ukazujú dĺžky
  v jednotkách zo Zobraziť → Jednotky (mm, mil, palce); hlavička stĺpca hovorí, v čom je. Čísla sú presné na
  nanometer v každej jednotke a prepnutie jednotiek súčiastku nezmení. Do bunky sa dá napísať aj jednotka
  („1.5 mm“, „50 mil“) a platí tá (D-15).
- Kurzor sa dá prepnúť (Zobraziť → Kurzor): len ukazovateľ ako doteraz, malý krížik, alebo kríž cez celé okno.
  Krížik sa kreslí na doske aj v schéme na mieste mriežky, kam dopadne ďalší klik; voľba sa pamätá.
- Nová kontrola `silk_text_overlap`: dva texty na potlači vytlačené cez seba – označenia susedných súčiastok
  alebo text dosky cez označenie. Predvolene vypnutá (ako `silk_text_over_pad`), zapína sa v pravidlách dosky;
  texty tej istej súčiastky a texty na opačných stranách dosky sa neporovnávajú (D-06).
- Oblúk ide do výroby ako skutočný oblúk: v Gerberi potlače jeden kruhový ťah (G02/G03 so stredom, G75),
  v DXF prvok ARC so stredom, polomerom a uhlami – nie rad krátkych úsečiek. Platí aj pre oblúky púzdier
  otočených alebo položených na druhú stranu (D-05).
- Oblúk na doske a v púzdre je jeden prvok (dva konce a výška oblúka), nie skupina krátkych čiar: vyberá sa
  za krivku, hýbe sa celý, v okne vlastností má konce a polomer, v editore knižnice tlačidlo „+ Oblúk“ (aj myšou),
  riadok v tabuľke a ťahanie koncov. Import púzdier a dosiek z KiCadu oblúky ponechá ako oblúky (doteraz ich
  rozsekal na úsečky), na súčiastke sa otáčajú a zrkadlia s ňou. MCP: `drawing_add` kind `arc` (x1, y1, x2, y2
  a bod xm, ym, ktorým prechádza), `drawing_list` vracia stred a polomer, `footprint_define` berie `arc`.
  Do SVG ide ako krivka, do Gerberu, DXF a 3D ako krátke úsečky (D-05).
- Kóta na vrstve sleduje to, čo meria: koniec položený na plôšku alebo stred púzdra drží na súčiastke (aj po
  otočení a preložení na druhú stranu), koniec na rohu obrysu drží na rohu. Po posune sa kóta prekreslí s novou
  hodnotou; posunutá celá ostane na svojich koncoch a zmení sa len odstup čiary. Premenovaná súčiastka ostáva
  držaná, po zmazaní súčiastky koniec ostane na mieste. Ukladá sa do súboru, funguje so Späť, cez MCP
  `drawing_dimension` (odpoveď `holds_on_to`, voľba `follow`). Staršie kóty ostávajú obyčajnými kresbami (D-12).
- Aliasy zberníc: skupina signálov dostane meno (napr. `CTRL` = `EN PG`) a zbernica `{CTRL}` alebo `PWR{CTRL RST}`
  nesie jej signály; skupina môže obsahovať rozsahy aj iné skupiny. Zadávajú sa v okne Doska → Aliasy zberníc
  alebo cez MCP `sch_bus_alias`, platia pre celú schému a ukladajú sa do súboru. Import z KiCadu aliasy
  ponechá pod ich menom (doteraz ich rozpísal do menoviek). Holé meno aliasu platí ako zbernica len na
  zbernici – vodič s rovnakým menom je obyčajná sieť (S-08).
- Mnohouholník na liste aj v editore knižnice: Alt a klik na stranu pridá roh, Alt a klik na roh ho odoberie
  (tri rohy ostanú vždy); po výbere mnohouholníka na liste to povie stavový riadok (S-07, K-01).
- Kresby na liste schémy (čiara, rám, oblúk, mnohouholník) sa dajú otočiť o štvrť otáčky a zrkadliť tými istými
  príkazmi ako súčiastky; ostávajú na mriežke a štyri otočenia ich vrátia presne (S-07).
- Mnohouholník ako kresba na liste schémy a v značke: kreslí sa myšou (klik na každý roh), dá sa vyplniť,
  jeho rohy sa ťahajú jednotlivo; ukladá sa do súboru, kreslí v PDF/SVG a cez MCP `sch_draw` (kind polygon).
  Z KiCadu sa uzavretá alebo vyplnená lomená čiara značky a uzavretá čiara na liste preberie ako jeden
  mnohouholník (doteraz ako samostatné čiary, výplň sa strácala). V editore knižnice sa dá ťahať aj roh
  mnohouholníka puzdra (S-07, K-01).
- Panel: do okrajových pásov sa pridajú tri značky pre kamery osadzovacej linky (FID1–3, aj na spodnej strane,
  ak tam doska má súčiastky) a štyri technologické otvory zvoleného priemeru (PH1–4). Samotné otvory bez medi
  (montážne a technologické) už nie sú v kusovníku (V-04, časť).
- Editor knižnice: oblúk značky (začiatok, koniec, bod na oblúku) a mnohouholník puzdra (klik na každý roh,
  klik na prvý roh alebo Enter ho uzavrie, Backspace odoberie roh) sa kreslia myšou; nové tlačidlo
  „+ Oblúk“ / „+ Mnohouholník“ (K-01).
- Knižnica: súčiastka sa presunie do inej kategórie potiahnutím v zozname na názov kategórie; zapíše sa do
  vlastnej knižnice (K-03).
- Text na doske a v puzdre má aj zarovnanie hore a dole (stojí na svojom mieste, okolo neho, visí pod ním);
  preberá sa z KiCadu (`justify top/bottom`), nastavuje sa v okne textu a cez MCP `drawing_add` (`align`,
  `valign`, `mirrored`) (I-03, časť).
- Krabička: otvor pre vybranú súčiastku jedným príkazom (3D → Otvor v krabičke pre vybranú súčiastku, MCP
  `mech_opening_for`): do steny, ku ktorej je telo súčiastky najbližšie, podľa rozmerov jej 3D modelu
  s vôľou 0,3 mm (T-05, časť).
- Prehliadač Gerberov meria: tlačidlo Merať a dva kliky dajú dĺžku a jej zložky v X a Y; klik sa chytá na stred
  plôšky, otvor alebo koniec čiary (V-08, časť).
- Editor knižnice: koniec čiary (v značke aj oblúka) a roh obdĺžnika značky sa dá potiahnuť samostatne;
  uchopená za čiaru sa kresba hýbe celá (K-01, časť).
- Kresby na liste schémy: koniec čiary alebo oblúka a roh rámu sa dá potiahnuť samostatne (vybraná kresba má
  na nich značky); uchopená za čiaru sa hýbe celá (S-07, časť).
- Rámček listu má okno vlastností (E): meno a zoznam vývodov, z ktorého sa dá vývod odobrať; odoberie sa aj
  na rámčekoch, ktoré list opakujú. MCP `sch_sheet_pin_remove` (S-09).
- Variant osadenia sa prepína rovno v hlavnej lište (zoznam je tam, len keď doska varianty má); prepnutie je
  jeden krok späť (S-18).
- Obrys dosky z výkresu DXF: Súbor → Importovať obrys z DXF (MCP `import_dxf`). Čiary, krivky s oblúkmi, oblúky
  a kružnice sa spoja do uzavretých tvarov, najväčší je obrys a tvary v ňom výrezy; jednotky podľa výkresu (V-07, časť).
- Kalkulačky: prúd a odpor prekovu podľa IPC-2221 a počet prekovov pre zadaný prúd; vrták a hrúbka dosky
  sa berú z otvorenej dosky (V-08, časť).
- Balíky knižníc sa inštalujú priamo z programu: Súbor → Balíky knižníc… načíta zoznam z repozitára
  ctrlEDA_library, balík stiahne, overí kontrolným súčtom SHA-256 a uloží do priečinka mojich knižníc;
  tým istým oknom sa balík aktualizuje a odstráni (K-06).
- Balíky knižníc: veľké súbory sa pri sťahovaní zapisujú rovno na disk (balík Würth má 828 MB), sťahuje sa
  aj cez systémovú proxy a zavretie okna uprostred sťahovania nenechá po sebe rozrobený balík.
- Okno programu v ďalších siedmich jazykoch: čeština, nemčina, poľština, španielčina, francúzština,
  taliančina a ukrajinčina (Nastavenia → Vzhľad a jazyk) (O-05).
- Nové profily pravidiel výrobcov: JLCPCB 4–6 vrstiev, Elecrow, Eurocircuits a AISLER 4 vrstvy ENIG
  (Nastavenie dosky → Limity výrobcu, MCP `rules_set profile`) (C-04).
- Knižnice sa pri štarte čítajú dvakrát rýchlejšie (súbor knižnice sa už neprechádza zvlášť pre puzdrá
  a zvlášť pre značky): balík Würth za 1,1 s namiesto 2,3 s (K-07, časť).
- Kontrola kolízií v 3D berie dosku jej skutočným obrysom a výrezmi: diel vo výreze dosky tvaru L alebo
  prechádzajúci oknom v doske už nie je hlásený ako kolízia (T-06, časť).
- Prenos z dosky do schémy: keď sa na doske prečísluje viac rovnakých súčiastok (rovnaká hodnota a púzdro),
  spoznajú sa podľa sietí, na ktorých sú ich plôšky (S-13, časť).
- Doska → Odsunúť texty z plôšok: označenia a hodnoty na potlači, ktoré ležia cez plôšku, sa presunú na
  najbližšie voľné miesto vedľa; MCP `silk_tidy` (D-06, časť).
- Značka s posunom názvov vývodov 0 píše názvy vonku nad vývodmi a čísla pod nimi (ako KiCad); import
  KiCadu to preberá (S-02, časť).
- Sprievodca puzdrami: mriežka BGA – okrúhle plôšky pomenované A1, A2… B1… (bez písmen I, O, Q, S, X, Z),
  s možnosťou vynechať miesta; aj MCP `footprint_package pattern=grid` (K-04, časť).
- Prehliadač Gerberov (Súbor → Prehliadač Gerberov): výrobné súbory tejto dosky tak, ako sa práve zapíšu,
  prečítané späť a nakreslené po vrstvách cez seba; vie otvoriť aj cudzie Gerber (RS-274X) a vŕtacie súbory (V-08, časť).
- Externý autorouter (napr. FreeRouting): Súbor → Export pre externý router (Specctra DSN) a Import spojov
  z externého routera (SES); MCP `export_dsn`, `import_ses`. Siete s rozliatou meďou ostávajú na dokončenie
  v programe (R-14, časť).
- 3D pohľad kreslí otvor nespájkovacej masky okolo plôšky – úzky pás holej dosky podľa nastaveného
  zväčšenia masky (V-06).
- Oprava: list schémy, na ktorom boli len kresby (čiary, rámy) a nič iné, sa neuložil do súboru.
- Kresba na liste schémy môže mať vlastnú farbu (vlastnosti kresby, MCP `sch_draw colour`) (S-07, časť).
- Schéma: nástroj Vstup do zbernice – klik na zbernicu položí krátky šikmý vodič, R otáča jeho smer (S-08).
- Editor puzdier a značiek: kresba (čiara, kruh, obdĺžnik, text) sa dá chytiť myšou a posunúť po mriežke;
  jej riadok v tabuľke sa označí (K-01, časť).
- Rohy vybranej zakázanej oblasti, výrezu v doske a oblasti s vlastnými pravidlami majú úchyty a dajú sa
  ťahať myšou (D-04, D-07, D-10).
- Export STEP (Súbor → Export STEP, MCP `export_step`): doska ako teleso s výrezmi a všetkými vŕtanými
  otvormi, každá súčiastka s 3D modelom ako pomenovaný kváder jej rozmerov a krabička okolo dosky –
  na kontrolu zástavby v strojárskom CAD (T-03, D-04, časť).
- Opakované listy: vývod pridaný na jeden rámček sa objaví na všetkých rámčekoch toho istého výkresu
  a rámček sa dá premenovať (E na rámčeku, MCP `sch_sheet_rename`) – opakujúce rámčeky ostanú zviazané (S-09, časť).
- Hranice kontroly pasty (pomer plôch 0,66 a šírka otvoru k hrúbke šablóny 1,5) sú v pravidlách dosky
  a dajú sa zmeniť (Nastavenie dosky, MCP `rules_set`) (C-03).
- Okno variantov osadenia má stĺpec pre ďalšie polia, ktoré sa vo variante líšia (`výrobca=…; lcsc=…`) (S-18, časť).
- Súbor → Vytvoriť panel: obdĺžniková doska sa zopakuje v stĺpcoch a riadkoch do nového súboru, s okrajovými
  pásmi a čiarami V-cut na vrstve Dwgs.User; siete kópií dostanú za meno #2, #3…; MCP `board_panel` (V-04, časť).
- Kreslenie na vrstvu dosky: pribudol oblúk (začiatok, koniec, bod na oblúku) a mnohouholník (klik na
  každý roh; uzavrie ho klik na prvý roh, Enter alebo dvojklik) a hrúbka čiary sa volí už pred kreslením (D-05, časť).
- Doska → Zrovnať dĺžky sietí: skupina sietí (mená alebo vzor ako `DATA*`) sa dorovná na dĺžku najdlhšej
  z nich meandrom na najdlhšom rovnom spoji, kde je miesto; MCP `nets_match_length` (R-05, časť).
- Jednotky z Zobraziť → Jednotky (mm, mil, palce) platia aj v oknách kresieb a kót dosky, rozliatej medi,
  krabičky, opakovania súčiastok a vzoru plôšok (D-15, časť).
- Kóta na vrstve sa pri kreslení chytá na to, čo meria: roh obrysu a výrezu, stred a rohy plôšky, prekov
  (do 8 pixelov od kurzora), inak na mriežku (D-12, časť).
- Export DXF pre strojársky CAD (Súbor → Export DXF, MCP `export_dxf`): obrys a výrezy dosky, všetky
  vŕtané otvory ako kružnice a kresby potlače, výrobnej vrstvy a obrysov súčiastok, každé na svojej vrstve,
  v milimetroch (V-07, časť).
- Text na doske a v púzdre môže začínať alebo končiť na svojom mieste (zarovnanie vľavo/vpravo) a byť
  písaný zrkadlovo; import KiCadu to preberá z `justify left/right/mirror` (I-03, časť).
- Krabička má vlastné okno vlastností (vybrať a stlačiť E): veko a tabuľka otvorov – stena alebo veko,
  poloha a rozmery (T-05, časť).
- Autorouter: každej medenej vrstve sa dá určiť, na čo je – ľubovoľné, vodorovné alebo zvislé spoje, alebo
  napájanie (signály len keď to inak nejde). Nastavenie dosky → Vrstvy, MCP `rules_set layer_use` (R-11, časť).
- Oprava autoroutera: dva prekovy tej istej siete z dvoch po sebe ťahaných spojení už nevzniknú
  tesne vedľa seba (otvory vŕtané do seba).
- Oblasť zakázaná pre súčiastky sa rozsvieti, keď do nej pri ťahaní súčiastka vojde (D-07, časť).
- Sprievodca puzdrami: miesta bez plôšky (SOT-23-5 = dva rady po tri, miesto 5 vynechané) a dva rady
  s nerovnakými stranami – iný počet a šírka plôšok v pravom rade (SOT-223); v okne „Plôšky vo vzore“
  aj cez MCP `footprint_package` (`skip`, `second_row`, `second_pad_width`) (K-04, časť).
- Automatické rozmiestnenie: konektory a lišty, ktoré ešte nie sú s ničím spojené, idú k okrajom dosky
  (každý k inému), nie do stredu. Nové voľby v ponuke Doska: súčiastky sa smú otočiť o 90° a tie, čo sa
  nezmestia, prejsť na druhú stranu (MCP `autoplace` s `rotate`, `both_sides`) (D-16, časť).
- Doska → Kalkulačky: šírka spoja pre daný prúd a oteplenie (IPC-2221) s odporom a úbytkom napätia,
  a impedancia spoja nad plochou, medzi plochami a diferenciálneho páru (V-08, časť).
- Hľadanie na doske (Ctrl+F) nájde okrem súčiastok aj siete podľa mena (sieť sa zvýrazní) a texty
  napísané na doske (S-12, časť).
- Neosádzané súčiastky – označené alebo vynechané v zobrazenom variante – sú na 2D doske preškrtnuté (S-18, časť).
- Kontrola pasty počíta pomer plôch podľa skutočného tvaru otvoru (zaoblený obdĺžnik, ovál, mnohouholník)
  a pribudli kontroly `paste_aspect` (otvor užší než 1,5-násobok hrúbky šablóny) a `paste_outside`
  (pasta presahuje plôšku, predvolene vypnutá) (C-03).
- Kusovník XLSX: tučná hlavička, ktorá pri rolovaní ostáva hore, šírky stĺpcov podľa obsahu a filter (V-01, časť).
- Krabička okolo dosky môže mať veko (voľba „S vekom“) a obdĺžnikové otvory v stenách aj vo veku –
  napr. na konektor; otvory sa zatiaľ zadávajú cez MCP (`mech_add`, `mech_update`) (T-05, časť).
- Autorouter: vrstva s rozliatou meďou len na časti dosky je mimo tej medi pre signály rovnako lacná ako
  ostatné (predtým bola drahšia celá) (R-11, časť).
- Editor knižnice ukazuje pod tabuľkami značku, puzdro a 3D model upravovanej súčiastky (K-03).
- Doska: po zapnutí vrstiev F.Mask, B.Mask, F.Paste, B.Paste sa kreslia otvory masky a pasty každej plôšky
  tak, ako budú vo výrobných súboroch (V-06).
- Editor knižnice: tabuľka plôšok má stĺpce pre vlastnú masku, pastu, „bez pasty“ a pre rohy plôšky
  v tvare mnohouholníka (V-06, D-01).
- Autorouter je asi o tretinu rýchlejší (doska S3: 50 s → 35 s, výsledok rovnaký) (R-12, časť).
- Rozliata meď má hladký okraj: konce pásov výplne sa hľadajú jemnejšie než raster (predtým zúbky do
  polovice najužšej šírky medi) (D-13).
- Doska → Rozmiestniť súčiastky automaticky (`autoplace`): súčiastky čakajúce mimo obrysu sa položia na
  dosku čo najbližšie k tomu, s čím sú spojené, bez prekrytia a s kanálom pre spoje; čo sa nezmestí, ostane
  mimo a je vymenované. Je to začiatok na ručné doladenie, nie hotové rozmiestnenie (D-16).
- Kontrola pravidiel: plôška bez čísla a bez siete ležiaca na inej plôške toho istého púzdra (otvory pasty
  na chladiacej plôške) sa už nehlási ako skrat.
- Dorovnanie dĺžky: meander môže mať rohy zrezané pod 45° (v okne predvolene, cez MCP `corners: "45"`) (R-05).
- Autorouter: široký spoj vyjde z plôšky medzi tesnými susedmi zúžený na najužšiu šírku z pravidiel a
  ďalej pokračuje šírkou siete (R-02).
- Oprava autoroutera: na to isté miesto niekedy položil dva prekovy tej istej siete (nález „otvory do seba“).
- Editor knižnice: so zaškrtnutým „Myšou“ tlačidlá + Čiara, + Obdĺžnik, + Kruh kreslia priamo v obrázku
  (dve kliknutia, na mriežke; Esc alebo pravé tlačidlo končí) – v puzdre aj v značke (K-01).
- Samostatné 3D okno: klávesové skratky príkazov (R, B, Delete, L, E, F, Ctrl+G…) fungujú aj v ňom a
  pracujú s tým, čo je vybrané tam (T-02).
- Oprava importu KiCadu: súčiastky na spodnej strane dosky sa prevzali prevrátené zhora nadol, takže ich
  plôšky ležali na cudzích spojoch (ukážka „video“: 86 skratov a 66 nespojených, teraz žiadne).
- Kontrola pravidiel: písmená a značky nakreslené v medi bez siete sa už nehlásia ako skraty medzi sebou
  ani ako voľné konce; odstup kratší o najviac 0,005 mm je zaokrúhlenie súboru, nie chyba (ako v KiCade).
- Import KiCadu: text s viacerými riadkami (`\n`) a písmo užšie než vysoké sa preberú tak, ako sú.
- Import KiCadu: vyplnený tvar nakreslený v medi mimo puzdier sa prevezme ako rozliata meď jeho obrysu
  (predtým sa vynechal); taká meď ostáva, aj keď sa ničoho nedotýka (I-02).
- Autorouter: k plôške, ktorá neleží na mriežke, príde spoj rovným a šikmým úsekom (45°/90°), nie pod
  ľubovoľným uhlom (R-08, časť).
- Doska → Otočenia pri osadzovaní: tabuľka opráv otočenia podľa púzdra sa upravuje v okne (V-03).
- Značka: zapnutie názvov a čísel vývodov a odsadenie názvov od okraja tela sa nastavuje aj v editore
  knižnice; odsadenie sa preberá z KiCadu (S-02).
- Pravidlá dosky: profily AISLER pre dvojvrstvovú dosku s povrchom HASL a ENIG (C-04).
- Skupiny: Úpravy → Zoskupiť (Ctrl+G) spojí vybrané súčiastky – kliknutie na jednu vyberie všetky, hýbu,
  otáčajú a mažú sa spolu; Zrušiť skupinu (Ctrl+Shift+G). Kóta na vrstve je skupina svojich čiar a čísla:
  posúva a maže sa celá. Cez MCP `footprint_group` (D-11, D-12).
- Puzdro z rozmerov: v editore knižnice okno „Plôšky vo vzore“ nakreslí k plôškam aj telo, potlač mimo
  plôšok s bodkou pri vývode 1, dvor a texty, voliteľne plôšku pod telom; cez MCP `footprint_package` (K-04).
- Strom listov ukazuje pri opakovanom liste, ktorý list opakuje (S-09, časť).
- Jednotky zo Zobraziť → Jednotky (mm, mil, in) platia aj v oknách vlastností (súčiastka, spoj, prekov,
  vodič, oblasti) a v pravidlách dosky; hodnota sa dá napísať s čiarkou aj bodkou (D-15).
- Zaoblená obdĺžniková plôška otočená o ľubovoľný uhol sa počíta svojím presným obrysom (predtým oválom
  okolo nej) (D-02).
- Skupinová zbernica `MENO{A B D[0..3]}`: jej signály sú siete `MENO.A`, `MENO.B`, `MENO.D0`…; aliasy
  zberníc z KiCadu sa pri importe rozpíšu na signály (S-08).
- Doska → Kresliť na vrstvu: čiara (lomená, klik po kliku), rám, kruh a kóta sa kreslia myšou na zvolenú
  vrstvu; kóta dvoma bodmi a miestom kótovacej čiary (D-05, D-12).
- Schéma: kruh a oblúk sa kreslia myšou (nástroje v ľavej lište); kresba má okno vlastností (kláves E) –
  čiara plná, čiarkovaná alebo bodkovaná, šírka, jemná výplň rámu a kruhu; `sch_draw` vie oblúk, `stroke`,
  `width`, `filled` (S-07).
- Varianty osadenia: variant môže mať aj iné polia súčiastky (v okne MPN, cez MCP `variant_set fields`
  ľubovoľné) a dá sa zobraziť v oknách – neosádzané súčiastky sú v schéme preškrtnuté a v 3D chýbajú.
  Súčiastka označená „neosádzať“ je v schéme preškrtnutá a v 3D sa nekreslí vždy (S-18).
- Oprava: súbor dosky s variantom, ktorý mení hodnoty, sa niekedy nedal načítať.
- Kusovník ako zošit Excelu (`-bom.xlsx`, `export_bom format: xlsx`) a súbory pre JLCPCB: kusovník
  (Comment, Designator, Footprint, LCSC Part #) a CPL (Designator, Mid X, Mid Y, Layer, Rotation) –
  vo výrobných súboroch vždy, cez MCP `export_bom maker: jlcpcb`, `export_placement format: jlcpcb`.
  Číslo LCSC sa berie z poľa `lcsc`, alebo zo `supplier_pn`, keď má tvar C a číslice (V-01).
- Doska → Nakresliť výrez v doske a Nakresliť oblasť s vlastnými pravidlami: rohy sa klikajú ako pri
  zakázanej oblasti; oblasť má okno vlastností (názov, vrstva, odstup, najužší spoj), výrez aj oblasť sa
  dajú vybrať za okraj a zmazať (D-04, D-10).
- Rozliata meď a autorouter dodržia širší odstup oblasti s vlastnými pravidlami (D-10).
- Predvoľby klávesových skratiek: pribudli Altium Designer a EAGLE (O-04).
- Maska a pasta pre jedno púzdro a jednu plôšku: vlastné zväčšenie masky, zmenšenie pasty a „bez pasty“
  (okno vlastností súčiastky, `footprint_edit`, `library_add`); platí hodnota plôšky, potom púzdra, potom
  pravidiel dosky. Testovací bod zo základnej knižnice je bez pasty (V-06).
- Základná knižnica má referenčnú značku `Fiducial_1mm_Mask2mm`; tabuľka otočení v osadzovacích súboroch
  podľa púzdra (`placement_rotation`, napr. `SOT-23*` → 180°) (V-03).
- Nové kontroly: `paste_ratio` (pomer plôch otvoru šablóny pod 0,66 pri hrúbke šablóny z pravidiel,
  predvolene 0,12 mm), `mpn_conflict` (to isté MPN pri rôznej hodnote alebo púzdre), `missing_manufacturer`
  a `missing_supplier` (predvolene vypnuté), `silk_text_over_pad` (označenie alebo hodnota cez plôšku,
  predvolene vypnutá), `keepout_part` (C-03, C-05, D-06).
- Zakázaná oblasť môže platiť pre meď, pre súčiastky alebo pre oboje; má okno vlastností (vrstva, čo
  zakazuje, rohy v tabuľke) – kláves E alebo dvojklik (D-07).
- Hľadanie (Ctrl+F): v schéme aj v poliach súčiastok a názvoch púzdier; na doske nájde súčiastku podľa
  označenia, hodnoty, púzdra alebo poľa a ukáže ju (S-12).
- Prenos z dosky do schémy berie aj polia (MPN, výrobca…) a „neosádzať“ (S-13).
- Referenčné značky (označenie FID…, alebo pole `fiducial`) nie sú v kusovníku ani v osadzovacích súboroch;
  výrobné súbory majú ich vlastný zoznam `-fiducials.csv` (V-03).
- Oblasť s vlastnými pravidlami (`rule_area_add`, `rule_area_remove`): vnútri nej platí jej odstup medi
  a jej najužší spoj – v kontrole pravidiel a pri ručnom ťahaní spojov (D-10, časť).
- Nastavenia → Klávesové skratky: predvoľba „ako v KiCade“ (F prevráti súčiastku, Home zobrazí všetko,
  Alt+3 otvorí 3D) (O-04, časť).
- Autorouter beží na pozadí: okno ukazuje, koľká sieť sa ťahá, a tlačidlo Zastaviť nechá to, čo je už
  natiahnuté (R-13).
- Nová kontrola `mask_bridge`: pásik nespájkovacej masky medzi plôškami rôznych sietí užší, než výrobca
  dokáže nechať (pravidlo `mask_bridge`, predvolene 0,1 mm; varovanie) (C-03, časť).
- Kontrola dvorov súčiastok počíta presným obrysom dvora (napr. v tvare L), keď jeho čiary tvoria uzavretý
  obrys; inak obdĺžnikom okolo neho (C-02).
- Autorouter drží pri kladení prekovu pravidlo steny medzi otvormi voči všetkým otvorom na doske (R-10).
- Skratky nástrojov schémy z ľavej lišty sa dajú zmeniť v nastaveniach (O-03).
- Vzhľad a jazyk sú kapitolou okna Nastavenia; Zobraziť → Vzhľad ju otvorí (O-02).
- 3D: dosku možno otočiť a pozrieť aj zospodu (T-01).
- Výrobné súbory obsahujú netlist IPC-D-356 na elektrický test (`.ipc`) a všetko zbalené v jednom ZIP-e
  pre výrobcu (v okne vždy, cez MCP s `zip: true`) (V-05).
- Otočenie v osadzovacích súboroch sa dá opraviť poľom súčiastky `placement_rotation` (V-03, časť).
- Pravidlá dosky: limity výrobcu jedným výberom – JLCPCB a PCBWay (`rules_set profile`); hodnoty sú z ich
  stránok z decembra 2026 pre 1 oz meď, na bezpečnej strane (C-04).
- Nález kontroly pravidiel sa dá označiť ako „v poriadku“ (pravé tlačidlo v zozname Problémy, `drc_exclude`):
  viac sa nehlási, kým sa vylúčenia nezrušia (C-01).
- Nová kontrola `missing_mpn`: osádzaná súčiastka bez čísla dielu výrobcu; predvolene vypnutá (C-05).
- Zväčšenie otvoru masky a zmenšenie otvoru pasty sú v pravidlách dosky (`mask_expansion`, `paste_shrink`) (V-06).
- Kóta na vrstve dosky (Doska → Pridať kótu na vrstvu, `drawing_dimension`): vynášacie čiary, kótovacia
  čiara so šípkami a dĺžka v mm; ide do výrobných súborov ako každá kresba (D-12).
- Texty a kresby dosky mimo púzdier (Doska → Pridať text alebo kresbu, `drawing_add`, `drawing_list`,
  `drawing_remove`): text, čiara, obdĺžnik a kruh na ľubovoľnej nemedenej vrstve; v okne sa dajú vybrať,
  ťahať, upraviť dvojklikom a zmazať (D-05).
- Výrezy v doske (`cutout_add`, `cutout_remove`, import z KiCadu): otvor sa naozaj vyreže v kresbe aj v 3D,
  meď od neho drží odstup ako od okraja, výplň aj router ho obchádzajú a je vo výrobnom súbore obrysu (D-04).
- Plôška môže byť mnohouholník: skosený obdĺžnik, lichobežník aj vlastný tvar z KiCadu sa prevezmú presne
  a tak idú do kontroly, výplne medi, Gerberov, kresby aj 3D (`shape: polygon`, `outline`) (D-01).
- Obdĺžniková plôška otočená o ľubovoľný uhol sa počíta presne, nie ako ovál okolo nej (D-02).
- SMD plôška na opačnej strane dosky než jej púzdro (okrajový konektor) sa pri importe z KiCadu už
  nevynechá (D-03).
- Zobraziť → Jednotky: poloha kurzora v milimetroch, miloch alebo palcoch (D-15, časť).
- Zakázaná oblasť sa kreslí myšou roh po rohu (nový nástroj na doske), dá sa vybrať za hranu a zmazať
  samostatne (D-07, časť).
- Spoj a prekov sa dajú zamknúť (klávesa zamknutia, okno vlastností, `locked` v `track_add` a `via_add`):
  zamknutý sa v okne nezmaže a ostane pri zrušení spojov (D-11, časť).
- Kontrola potlače cez plôšky zahŕňa aj kresby a texty nakreslené na doske mimo púzdier, napr. logo (D-06).
- Šikmo otočená obdĺžniková plôška sa v kontrole a pri ťahaní spojov počíta ako tesný ovál pozdĺž dlhšej
  strany, nie ako kruh okolo celej plôšky: pri šikmých konektoroch ubudne falošných nálezov (D-02, časť).
- Slzy (teardrops) sa po pridaní držia samy: po každej zmene spojov, prekovov alebo súčiastok sa položia
  nanovo, až kým ich neodstrániš (D-08).
- Pravidlá dosky: „Prekovy zakryté nespájkovacou maskou“ (`vias_covered`); po vypnutí má maska otvor nad
  každým prekovom (D-14).
- Názvy a čísla vývodov značky sa dajú skryť (okno vlastností súčiastky → Texty); import z KiCadu preberá
  `pin_names hide` a `pin_numbers hide`, takže odpory a kondenzátory z KiCadu už nemajú čísla vývodov (S-02, časť).
- Názov siete: „globálny“ sa dá zvoliť už pri vkladaní (S-06).
- Varianty osadenia (Doska → Varianty osadenia, `variant_set`, `variant_list`): pre každý variant ktoré
  súčiastky sa neosádzajú a ktoré majú inú hodnotu. Výrobné súbory zapíšu kusovník a osadzovacie súbory
  pre každý variant; `export_bom` a `export_placement` berú `variant` (S-18).
- Súbor → Exportovať netlist SPICE (`export_spice`): schéma ako netlist pre ngspice alebo LTspice; hodnoty
  sa prepíšu do zápisu SPICE (4k7 → 4.7k, 1M → 1Meg), polia `spice_model`, `spice_pins` a `spice` ho riadia.
  Simuláciu program sám nespúšťa (S-17, prvá časť).
- Príklady ctrl32 eval: značky majú typy vývodov (vstup, výstup, napájanie…), takže kontrola schémy ich
  naozaj kontroluje; všetkých päť dosiek ňou prechádza bez nálezu (S-16).
- Kontrola schémy: napájací vývod sa nehlási ako nenapájaný, keď je na jeho sieti pasívna súčiastka, cez
  ktorú napájanie môže prísť (dióda, ferit, konektor).
- Oblúk je vlastný prvok kresby značky aj kresby na liste (začiatok, koniec, vzopätie): import z KiCadu ho
  už nedelí na úsečky, kreslí sa ako skutočný oblúk a dá sa pridať v editore knižnice (S-15).
- Súbor → Tlačiť schému (Ctrl+P): každý list na vlastnú stranu, čierne na bielom, tak veľký, ako strana
  dovolí (S-14).
- Doska → Aktualizovať schému z dosky (`board_to_sch`): hodnoty, púzdra a jednoznačne spoznané
  premenované označenia sa prenesú z dosky späť do schémy (S-13).
- Hľadať a nahradiť v schéme (Úpravy, Ctrl+F): označenia, hodnoty, názvy sietí a poznámky na všetkých
  listoch; riadok zoznamu ukáže nájdené na jeho liste. Cez MCP `sch_find` (S-12).
- Rohová pečiatka: obrázok (logo) zo súboru PNG, JPEG alebo SVG – tretia tabuľka v okne List a rám;
  ukladá sa do rámu aj do súboru dosky a ide do SVG a PDF schémy (S-11).
- Rámček listu: ťahaním za roh vybraného rámčeka sa mení jeho veľkosť (vývody na posúvanej hrane idú s ňou
  aj s vodičmi); kopírovanie a vloženie rámčeka vloží aj kópiu jeho listu s novými označeniami (S-10).
- Jeden výkres použitý ako viac listov: pri vkladaní listu sa dá zvoliť „Ten istý výkres ako …“ (`repeats`
  v `sch_sheet_add`). Čo sa nakreslí na jednom, je na všetkých; súčiastky majú na každom vlastné označenia.
  Import z KiCadu takto načíta súbor použitý viackrát na jednom liste (S-09).
- Zbernica pomenovaná `D[0..7]` nesie siete D0 až D7: vývod listu s takým menom prenesie do listu každú
  z nich podľa mena. Kontrola schémy hlási vodič, ktorý vchádza do pomenovanej zbernice bez mena jej siete
  (`bus_member`) (S-08).
- Kresby na liste, ktoré nie sú súčasťou zapojenia: čiara a rám (dva nové nástroje v schéme), kruh cez
  `sch_draw`. Dajú sa vybrať, posúvať, kopírovať a mazať; ukladajú sa do súboru. Import z KiCadu prenesie
  čiary, obdĺžniky, kruhy, oblúky a textové polia (S-07).
- Globálny názov siete je vlastný prvok: tá istá sieť na každom liste (okno vlastností názvu siete, `global`
  v `sch_label` a v súbore). Kreslí sa s hrotom na oboch koncoch. Import z KiCadu ho prenesie ako globálny názov,
  už nie ako napájaciu značku (S-06).
- Editor knižnice: vývody aj kresba značky majú stĺpec Jednotka a kresba ukáže vybranú jednotku samostatne
  (S-04).
- `symbol_define` vie značku s jednotkami: vývod dostane `unit`, každá jednotka má vlastný rámček (S-05).
- Označenie a hodnota súčiastky sa dajú písať zvislo: R na vybranom texte alebo záložka Texty (S-01).
- Jednotka súčiastky sa dá prepnúť v okne vlastností, kým má knižnica celú značku (S-03).
- Kontrola schémy: vývod typu „nezapojený“ (NC) sa nehlási ako nezapojený.
- Dĺžky sietí: panel Siete má stĺpec Dĺžka; `net_lengths` cez MCP.
- Diferenciálne páry sa rozpoznajú podľa mien sietí (X_P / X_N, X+ / X-, XDP / XDM). Kontrola pravidiel má nový
  druh `diff_pair_skew`: polovice páru sa líšia v dĺžke o viac, než dovoľuje pravidlo (Nastavenie dosky, 0,5 mm).
- Dorovnanie dĺžky: Doska → Dorovnať dĺžku vybraného spoja – rovný spoj sa poskladá do meandra, aby sieť mala
  požadovanú dĺžku; pri páre ponúkne dĺžku druhej polovice. Vlny idú na stranu, kde je miesto, a držia pravidlá
  dosky. `track_tune_length` cez MCP.
- `docs/OTVORENE.md`: jeden zoznam všetkého, čo chýba, je rozrobené, obmedzené alebo neoverené – aj spätne zo
  špecifikácie a starších etáp; body majú značky a veľkosť. Špecifikácia na neho odkazuje a jej zastarané
  zoznamy obmedzení sú opravené.
- Kreslenie spoja rukou obchádza prekážky: keď by priamy kus ku kurzoru porušil pravidlo dosky, program nájde
  cestu okolo plôšok, spojov, prekovov a otvorov iných sietí (rovné a 45° úseky) a jedným klikom ju položí.
  Kde cesty niet, náhľad je červený. Nástroje → Obchádzať prekážky pri kreslení spoja to vypne.
- Doska môže niesť vlastné kresby a texty mimo puzdier na každej vrstve (`drawings` v súbore); sú v kresbe,
  v 3D aj vo výrobných súboroch.
- Panel Vrstvy má riadok pre každú vrstvu ako KiCad: F/B.Adhes, F/B.Paste, F/B.Mask, Dwgs.User, Cmts.User,
  Eco1.User, Eco2.User, Edge.Cuts, Margin (doteraz boli spolu ako „ostatné kresby“). Lepidlo, pasta a maska sú
  na začiatku vypnuté.
- Import celého projektu KiCadu (KiCad 6 a novší): Súbor → Importovať projekt KiCadu, `kicad_project_import`
  cez MCP, `ctrleda-cli import-kicad`. Schéma: súčiastky so značkami zo schémy, jednotky, hodnoty, puzdrá,
  parametre, vodiče, zbernice, názvy sietí, značky nezapojených vývodov, texty, listy v listoch s vývodmi,
  papier a rohová pečiatka. Doska: obrys, vrstvy medi, puzdrá s plôškami a sieťami (aj na zadnej strane), spoje,
  oblúky, prekovy, rozliata meď (vyplní sa nanovo), zakázané oblasti. Globálny názov siete sa stane malou
  napájacou značkou; skryté napájacie vývody sa pripoja na sieť svojho mena ako v KiCade. Prenesú sa všetky
  vrstvy: kresby a texty mimo puzdier na potlači, Fab, používateľských a ostatných vrstvách; text a čiary v medi
  sa stanú spojmi bez siete. Neprenáša sa: vyplnené tvary v medi, 3D modely, slepé prekovy (stanú sa priechodnými);
  výrezy v doske sa len nakreslia na Edge.Cuts.
- Kontrola schémy: vodič, ktorý nesie názov siete, môže voľne končiť; značka s označením začínajúcim `#`
  (PWR_FLAG) nie je súčiastka dosky a nepotrebuje puzdro.
- Súčiastky s viacerými jednotkami (hradlá, dvojité operačné zosilňovače, relé s cievkou a kontaktmi): značka má
  jednotky, každá sa vkladá samostatne a všetky nesú jedno označenie (U1A, U1B…). Pri vkladaní idú jednotky za
  sebou, po poslednej začne nová súčiastka. Kontrola schémy, číslovanie aj prenos na dosku berú jednotky ako
  jednu súčiastku. Dovoz z KiCadu jednotky zachová (druhý spôsob kreslenia – De Morgan – vynechá);
  `sch_place` má `unit`. V dodaných knižniciach má jednotky 25 značiek (LM358, 74HC04, SN74AHCT125PW…).
- Plôšky môžu byť zaoblený obdĺžnik (KiCad `roundrect`): tvar a polomer rohov v editore puzdier (stĺpec Rohy %),
  v súbore (`shape: roundrect`, `corner_ratio`), v `footprint_define`, pri dovoze z KiCadu (`roundrect_rratio`),
  v kontrole pravidiel, v kresbe aj v Gerberoch. V dodaných knižniciach má zaoblené rohy 2 143 plôšok podľa
  zdrojových puzdier KiCadu.
- Viac monitorov: Zobraziť → Schéma / Doska / Knižnica vo vlastnom okne a 3D vo vlastnom okne (Shift+3). Okno sa
  otvorí na ďalšom voľnom monitore, príkazy a skratky v ňom fungujú, 3D okno sleduje každú zmenu dosky.
  Zavretím sa stránka vráti medzi záložky; Všetky okná späť do jedného.
- 3D pohľad sa ovláda ako v ctrl3D: stredné tlačidlo otáča, s Ctrl posúva, so Shift približuje, pravé tlačidlo
  posúva, koliesko približuje na miesto pod kurzorom, dvojklik stredným tlačidlom ukáže celú dosku.
- Súbor → Nastavenia (Ctrl+,): okno s kapitolami vľavo – Myš (tlačidlá a klávesy pre otáčanie, posun a
  priblíženie, rýchlosť otáčania, krok a smer kolieska) a Klávesové skratky (každý príkaz z ponúk, hľadanie,
  upozornenie na rovnaké klávesy, návrat k pôvodným).
- Doska má mriežku: Zobraziť → Mriežka – kroky ako v KiCade (5,08 mm až 0,01 mm), súčiastky a rohy spojov
  na ňu dosadajú; dá sa skryť. Voľba sa pamätá.
- Plôšky na doske sú popísané číslom a názvom siete, keď sú dosť veľké na čítanie.
- Súčiastky, ktorých obrysy (courtyard) sa prekrývajú, sa vyfarbia priehľadne farbou vrstvy courtyard.
- Okno vlastností so záložkami (dvojklik alebo E, Úpravy → Vlastnosti): súčiastka v schéme (Všeobecné, Parametre,
  Vývody, Texty, Náhľad), názov siete, text, vodič, puzdro na doske (Všeobecné, Parametre, Plôšky, Náhľad), spoj
  a prekov.
- Označenie a hodnota súčiastky sa dajú skryť (`hide_reference`, `hide_value` v súbore).
- Doska má nástroje v lište vľavo ako schéma.
- Program sa prvýkrát otvorí na celú obrazovku.
- Schéma, ťahanie: vodiče pri ťahaní súčiastky ostávajú vodorovné a zvislé – predĺžia sa, posunú po vodiči,
  na ktorý sa napájajú, alebo dostanú schodík v strede; názvy sietí a značky „nezapojené“ na vývodoch idú so
  súčiastkou. Ťahaný vodič berie so sebou konce susedov a ostane spojený s vývodom. Otočenie a zrkadlenie už
  nerobí šikmé vodiče. Kusy vodiča v jednej priamke sa spoja do jedného.
- Schéma, kreslenie vodiča: z vývodu vychádza v smere vývodu, medzerník alebo / preklopí roh, Backspace vráti
  posledný kus, druhý klik na to isté miesto vodič ukončí; miesto, kde sa vodič pripojí, je vyznačené štvorčekom.
- Názov siete sa dá chytiť a ťahať za celú vlajku, nielen za hrot.
- Označenie a hodnota súčiastky sa dajú v schéme vybrať a posunúť samostatne (`reference_shift`, `value_shift`
  v súbore).
- Vľavo je panel Listy – strom hierarchických listov schémy; kliknutím sa list otvorí. Panel Vrstvy je vpravo
  nad vlastnosťami.
- Knižnice dodané s programom (Espressif, ctrlLIBRARY) majú typy vývodov zo zdrojových knižníc KiCadu – 1 119 značiek;
  základné značky (odpor, kondenzátor, cievka, dióda, konektor) majú vývody pasívne.
- Vývody značiek majú typ (vstup, výstup, napájací vstup…); nastavuje sa v editore značiek, v `symbol_define`
  a číta sa pri dovoze z KiCadu. Kontrola schémy podľa neho hlási dva výstupy na jednej sieti, napájací vstup
  bez zdroja, vstupy bez budiča a zapojený vývod, ktorý má ostať voľný. Vývody bez typu kontrola nechá tak.
- Doska → Očíslovať nové súčiastky / Očíslovať všetky súčiastky znova; `sch_annotate`.
- Program si pamätá veľkosť okna a rozloženie panelov; prvýkrát sa otvorí podľa veľkosti obrazovky.
- Vloženie súčiastky do schémy: pod zoznamom je náhľad vybranej súčiastky – značka, puzdro a puzdro v 3D.
- Nová schéma začína na liste A4 (doteraz list rástol s kresbou); veľkosť sa mení v okne List a rám.
  Staršie súbory ostávajú, ako boli.
- Rozliata meď: tepelné mostíky – k plôškam svojej siete ide meď štyrmi lúčmi cez medzeru; voľba je v okne
  Pridať rozliatu meď a v `zone_add` (`pads`: `solid`, `thermal`, `none`, `thermal_gap`, `spoke_width`).
- Zakázané oblasti pre meď (Doska → Pridať zakázanú oblasť, `keepout_add`, `keepout_remove`): rozliata meď sa im
  vyhne, autorouter tam nepoloží spoj ani prekov, kontrola pravidiel má nový druh `keepout`.
- Slzy (Doska → Pridať slzy, `teardrops_add`, `teardrops_remove`): kde spoj končí v plôške alebo prekove, meď sa
  k nim rozšíri. Slza, ktorá by porušila izolačnú vzdialenosť, sa vynechá.
- Doska: výber viacerých súčiastok (Shift + klik alebo rám ťahaný myšou), spoločný presun, otočenie a zmazanie.
- Doska: Úpravy → Zarovnať (okraje, stredy), Rozmiestniť rovnomerne, Zamknúť / odomknúť (L), Vytvoriť pole.
  Zamknutá súčiastka sa nepohne, neotočí ani nezmaže; v súbore je ako `locked`.
- MCP: `footprint_align`, `footprint_distribute`, `footprint_array`; `footprint_update` má `locked`.
- Súbor → Exportovať PDF: všetky listy schémy a doska v jednom súbore; z príkazového riadka `ctrlEDA --pdf súbor.pdf doska.ctrlboard`.
- Príklad `examples/ctrl32-eval`: schémy dosiek PICO, RP2350, S31 a P4 so skriptmi, ktoré ich kreslia.
- Ponuka Súbor → Príklady otvorí príklad z priečinka programu ako novú, neuloženú dosku.
- Schéma a editor značiek: názvy vývodov, ktoré stoja (hore a dole na značke), sú písané zvislo a neprekrývajú sa;
  editor značiek už nekreslí guličky na vývodoch a píše názov dnu do tela.
- Schéma: vývody súčiastok už nemajú na konci guličku; bodka je len tam, kde sa spájajú vodiče.
- Vloženie súčiastky do schémy: súčiastky sú v strome podľa kategórií knižnice, hľadanie strom zúži.
- Hranica medzi bočnými panelmi a kresbou je širšia a pri ukázaní myšou sa zvýrazní, dá sa za ňu ťahať.
- Príklad `examples/ctrl32-eval`: drobné súčiastky dosky S3 stoja v radoch na mriežke 0,425 mm, označenia
  nie sú na potlači.
- Kontrola pravidiel nehlási vývod, ktorý je blízko otvoru bez medi vlastného puzdra (konektory s kolíkmi).
- Príklad `examples/ctrl32-eval`: doska S3 je jednostranná – všetkých 96 súčiastok je hore. Sedem súčiastok
  má menšie puzdro (SOT-583, X2QFN-10, SOT-666, SOD-323F, kryštály 2016), odpory a kondenzátory ostali 0402;
  skripty `s3small.py` a `s3place.py`.
- Editor puzdier kreslí všetky vrstvy: čiary, obdĺžniky, kružnice a texty na potlači, obryse súčiastky, dvore
  a ďalších vrstvách sa pridávajú a upravujú v tabuľke a vidno ich v kresbe; tlačidlo Dvor nakreslí dvor
  okolo vývodov a tela.
- Texty potlače (označenie, hodnota, poznámky) sú v súboroch Gerber aj v 3D pohľade, kreslené čiarovým
  písmom s diakritikou; na spodnej strane zrkadlovo.
- Panel Vrstvy zapína a vypína aj potlač, obrys súčiastky a dvor, zvlášť hore a dole.
- Knižnica podľa kategórií: súčiastky (značky), puzdrá aj 3D modely sa prezerajú v strome podľa kategórie
  alebo podľa knižnice; kategória sa určí z typu súčiastky, vlastná sa zadá poľom `category`.
- Súčiastka ako celok: značka + puzdro + 3D model. Editor značky ukáže, či puzdro existuje, či má každý
  vývod plôšku a či má puzdro 3D model; puzdro sa vyberá zo stromu kategórií.
- Priečinky knižníc v nastavení (Súbor → Priečinky knižníc): cesta vnútri priečinka programu sa ukladá
  relatívne, takže inštalácia kdekoľvek nájde svoje súčiastky.
  MCP: `library_categories`, `part_info`, filter `category` v `library_list` a `symbol_list`.
- Hierarchické listy: rámček na liste zastupuje ďalší list (aj list v liste v liste). Vývody rámčeka
  vedú signály dnu a von: vnútri sa k vývodu pripojí meno spoja s rovnakým textom. Mená spojov platia
  len na svojom liste, napájacie značky všade; označenia súčiastok sa číslujú cez všetky listy.
  V okne: nástroje Pridať list, Vývod listu, O list vyššie; dvojklik na rámček otvorí list.
  Kontrola schémy hlási aj list, na ktorom je chyba. Pečiatka píše číslo listu a počet listov.
  MCP: `sch_sheet_add`, `sch_sheet_enter`, `sch_sheet_remove`; `sch_info` vypíše listy.
- Písmo výkresov TGL 31034-1 (Peter Wiegel, CC BY 3.0 DE) je pribalené k programu a je predvolené; pribalený je aj rez TGL 31034-2.
- Rámik schémy a editor rámika: list má rohovú pečiatku s poľami (názov, číslo, revízia, dátum, autor, firma),
  papier A5 až A0 alebo podľa kresby, na šírku aj na výšku, zóny po obvode. Rámiky „ctrlEDA“,
  „ctrlEDA full“ a „None“; vlastné rámiky sa kreslia v okne List a rámik (čiary a texty pečiatky
  s náhľadom), ukladajú medzi moje alebo do súboru `.ctrlframe`. MCP: `sch_sheet`.
- Editor schémy: zvislý panel nástrojov vľavo (výber, súčiastka, napájacia značka, vodič, zbernica, meno
  spoja, nezapojený vývod, text, otočiť, zrkadliť, kopírovať, vložiť, zmazať, kontrola, prenos na dosku).
- Schéma: zbernice (modré, bez signálu), poznámky na liste, značky nezapojeného vývodu; výber oknom,
  výber viacerých vecí, kopírovanie a vkladanie, pri posune ostávajú vodiče pravouhlé.
  MCP: `sch_wire` s `bus`, nové `sch_text` a `sch_no_connect`.
- Puzdrá majú vrstvy ako v KiCade: potlač, obrys súčiastky, dvor a ďalšie; načítanie z `.kicad_mod`,
  kreslenie v 2D aj 3D, potlač v Gerberi. Pribalené knižnice kresby dostali.
- Cievky sa kreslia oblúčikmi, vodiče v schéme sú zelené.
- Balík a inštalátor pre Windows sa zostavujú len na vyžiadanie alebo pri značke verzie.
- Príklad `examples/ctrl32-eval`: kreslená schéma dosky S3, všetky súčiastky s 3D modelom.

## 0.5.0 – 2026-12-22

### Kótovanie a schéma
- Kóta dvoma kliknutiami priamo v 3D (kláves D): prvé kliknutie odkiaľ, druhé kam. Os sa určí podľa smeru, hrana podľa miesta kliknutia (kraj, stred, vnútro steny krabičky); so Shiftom výšková kóta. Dialóg ostal ako „Kóta podľa mien“.
- Panel Vlastnosti funguje aj pre schému: hodnota, poloha, otočenie, neosádzať a polia súčiastky (výrobca, objednávacie číslo, datasheet...).
- Štartovacia voľba `--library` otvorí súčiastku až po načítaní knižníc.

### Knižnice a balíky knižníc
- Pribalená knižnica ctrlLIBRARY: 809 puzdier a 1 156 symbolov, 665 puzdier s 3D modelom.
- `convert-kicad` hľadá modely vo viacerých priečinkoch (`--models` viackrát).
- K programu je pribalených len zopár knižníc: základná s 3D modelmi a Espressif (teraz tiež s 3D modelmi). Inštalátor sa zmenšil.
- Würth Elektronik je samostatný balík knižníc s 3D modelmi: inštalátor pre Windows a zip, vyrába ich postup „Library packs“.
- Program číta aj priečinok knižníc používateľa (Súbor → Priečinok mojich knižníc), kam sa balíky inštalujú.
- 3D modely knižníc sú v úspornom súbore `.ctrlmodels` a čítajú sa až pri položení súčiastky na dosku.

### 3D modely súčiastok
- Súčiastka je v 3D jej skutočný model zo súboru STEP, s farbami zo súboru. Súčiastka bez modelu sa v 3D nekreslí a nevstupuje do kontroly kolízií: nič sa nevymýšľa.
- Čítanie STEP cez Open CASCADE; model sa uloží do dosky aj do knižnice, takže na otvorenie už STEP netreba.
- Základná knižnica má modely z knižnice KiCadu (96 puzdier): čipové súčiastky, SOT, SOIC, TSSOP, QFN, kolíkové lišty.
- Model sa priradí v editore knižníc, vo Vlastnostiach súčiastky na doske a cez MCP (`footprint_update` s `model`, `footprint_define`, `models_from_library`, `mech_add` druhu `step`).
- Import z KiCadu berie modely, ktoré puzdrá menujú, z priečinka so súbormi STEP (`convert-kicad --models`, `library_import_kicad` s `models`).
- Krabička a iné diely sa dajú vložiť aj zo STEP.
- Odstránené: vymyslené telesá súčiastok a nastavovanie ich výšky.

### Editor knižníc
- Záložka Knižnica: editor puzdier (plôšky v tabuľke aj ťahaním, vzory: rad, dva rady, štyri strany) a symbolov (vývody, kresba, obdĺžnik zo zoznamu vývodov), polia súčiastky.
- Vlastná knižnica používateľa v samostatnom súbore; pribalené knižnice sa nemenia, úprava ich súčiastky uloží vlastnú verziu.
- MCP: `footprint_define`, `library_save` s voľbou `own_only`.

### Vzhľad
- 3D ako naozaj: zelená doska s béžovou hranou, meď pod maskou, pocínované plôšky, biela potlač okolo súčiastok.
- Súčiastky vo farbách ako v skutočnosti: čierne rezistory s pocínovanými koncami, béžové keramické a žlté tantalové kondenzátory, čierne puzdrá čipov s vývodmi a značkou vývodu 1, moduly s kovovým krytom, lišty so zlatými kolíkmi, farebné LED.
- Živšia schéma: telesá symbolov podfarbené podľa druhu súčiastky, oranžové vývody a označenia, mená sietí na farebných vlajkách, červené napájanie, rám výkresu s rohovou pečiatkou.

### Editor schémy
- Schéma sa kreslí myšou: vloženie súčiastky z knižnice s vyhľadávaním, vodiče s automatickým rohom, mená sietí.
- Výber, presun (vodiče na vývodoch idú so súčiastkou), otočenie, zrkadlenie, mazanie, úprava označenia, hodnoty a puzdra.
- Kontrola schémy z okna (F10 na záložke Schéma); mriežka na plátne.
- Tie isté klávesy a tlačidlá ako na doske.

### 3D
- Jedno tlačidlo (klávesy 3 a 2) prepne plátno dosky do 3D a späť; pohľad ostane na mieste a v mierke.
- Telesá súčiastok s výškou z poľa súčiastky alebo z odhadu podľa puzdra; hrúbka dosky.
- Mechanické diely viditeľné len v 3D: kváder, krabička na mieru doske, model STL.
- Kóty v osiach X, Y a Z medzi doskou, súčiastkami a dielmi; hodnota kóty presunie súčiastku alebo diel.
- Kontrola kolízií súčiastok, krabičky, modelov a dosky.
- Súčiastky a diely sa v 3D presúvajú myšou; dvojklik na kótu jej dá hodnotu.
- MCP: `mech_add`, `mech_update`, `mech_remove`, `mech_list`, `dimension_add`, `dimension_set`, `dimension_remove`, `dimension_list`, `collisions_check`, `render_3d` (obrázok PNG); spolu 52 nástrojov.

### Knižnice
- Polia pri každej súčiastke (výrobca, objednávacie číslo, datasheet, parametre, licencia), dajú sa pridávať; nová súčiastka ich preberie zo symbolu.
- Základná knižnica priamo v programe: čipové súčiastky, SOT, SOIC, TSSOP, QFN podľa názvu, kolíkové lišty, montážne otvory, konektory.
- Pribalené knižnice Espressif a Würth Elektronik, prevedené z ich knižníc pre KiCad, s vyznačeným pôvodom, úpravou a licenciou.
- `ctrleda-cli convert-kicad` prevedie puzdrá a symboly z KiCadu do `.ctrllib`.
- Import symbolov z KiCadu berie parametre súčiastky, skryté vývody a jeden vývod pre viac plôšok.
- Hľadanie v knižniciach viacerými slovami, aj v parametroch.
- Kusovník má stĺpce Popis a Datasheet.

### Vzhľad
- Vlastné farby výkresov, odlišné od iných programov; pôvodné ako voľba Classic.
- Nastaviteľné písmo výkresov, predvolené TGL 0-17; okno Vzhľad.

### Schéma
- Model schémy uložený spolu s doskou: súčiastky so symbolmi, vodiče, návestia, napájacie symboly.
- Výpočet sietí: koniec vodiča na vodiči je spoj, kríženie nie; rovnaké návestia a napájacie symboly spájajú na diaľku.
- Kontrola schémy: nepripojené vývody, dve mená jednej siete, vodič končiaci v prázdne, stratené návestie, zdvojené označenie, chýbajúce puzdro.
- Zabudované symboly R, C, L, D, LED, GND, PWR; obdĺžnikový symbol zo zoznamu vývodov; import symbolov z KiCadu (`.kicad_sym`).
- Prenos schémy na dosku, opakovateľný: súčiastky na doske ostanú na mieste.
- Obrázok schémy v SVG; záložka Schéma v okne.
- MCP: 13 nástrojov pre schému (spolu 42).

### Aplikácia
- Okno v Qt 6: plátno dosky s posunom a zoomom, panely Vrstvy, Siete, Vlastnosti a Problémy, farebné schémy, slovenčina.
- Výber, presun, otočenie, preklopenie a zmazanie súčiastok; ručné kreslenie ciest v uhloch po 45° s prekovmi.
- Nová doska, otvorenie a uloženie, import puzdier a netlistu z KiCadu, vloženie puzdra z knižnice, rozliata meď, návrhové pravidlá, autorouter, kontrola pravidiel, výrobné súbory.
- MCP server nad otvorenou doskou (HTTP na 127.0.0.1): agent a človek pracujú na tej istej doske a vracajú si kroky navzájom.
- Balík a inštalátor pre Windows z CI.

### Jadro
- Model dosky: medené vrstvy, obrys, siete, puzdrá s vývodmi (SMD, s otvorom, montážny otvor), cesty, prekovy, návrhové pravidlá. Dĺžky sú celé nanometre.
- Súbory `.ctrlboard` (doska) a `.ctrllib` (knižnica puzdier) ako čitateľný JSON.
- Jednorazový import puzdier z KiCadu (`.kicad_mod`, celý priečinok `.pretty`) do vlastného formátu.
- Import netlistu zo schémy v KiCade (`.net`): nové súčiastky sa odložia pod dosku, súčiastky na doske ostanú na mieste; hodnoty, polia pre kusovník a siete sa aktualizujú.
- Prepojenosť: ktoré vývody sú spojené a ktoré spoje ešte chýbajú.

### Rozliata meď
- Zóna jednej siete na vrstve, cez celú dosku alebo s vlastným obrysom; dodrží izoláciu od ostatných sietí, odstup od okraja a od montážnych otvorov, cez meď vlastnej siete ide naplno.
- Kus medi, ktorý sa nedotýka žiadneho vývodu, cesty ani prekovu svojej siete, sa vynechá.
- Výplň sa prepočíta po každej úprave a pri otvorení dosky; je v obrázku SVG aj v súboroch Gerber.

### Autorouter
- Sieť s rozliatou meďou sa pripojí krátkou cestou a prekovom do medi pri každom vývode; signály sa vrstve s cudzou rozliatou meďou vyhýbajú.
- Pamäť sporných miest: cely, o ktoré sa spoje pobili, zdražejú.
- Uhladenie: každý hotový spoj sa potiahne ešte raz a nechá sa kratšia cesta.
- Montážne otvory sú prekážka.
- Routing na mriežke v ôsmich smeroch cez všetky vrstvy, s prekovmi; siete s viacerými vývodmi, vlastná šírka cesty pre sieť.
- Vytrhnutie a nové ťahanie spojov, ktoré prekážajú inému.
- Výsledok vždy dodrží návrhové pravidlá; neprepojený spoj sa vráti s dôvodom.

### Kontrola pravidiel (DRC)
- Izolačná vzdialenosť, skrat, odstup od okraja dosky, meď mimo dosky, odstup od montážnych otvorov, šírka cesty, vŕtanie prekovu, chýbajúce spoje.

### Výstupy
- Obrázok dosky v SVG.
- Kusovník (BOM) v CSV: zoskupenie rovnakých súčiastok, výrobca, MPN, dodávateľ, neosadzované súčiastky.
- Súbor pre osadzovací automat v CSV a vo formáte `.pos`, ktorý načíta OpenPnP (horná a dolná strana zvlášť).
- Gerber (RS-274X s atribútmi X2): medené vrstvy, nespájkovacia maska, pasta, obrys dosky.
- Vŕtanie Excellon: pokovené a nepokovené otvory zvlášť.

### MCP
- Server MCP v `ctrleda-cli mcp` s 29 nástrojmi: doska, pravidlá, knižnica, súčiastky, siete, netlist, rozliata meď, ručné cesty, autorouter, DRC, obrázok, výstupy pre výrobu, krok späť.
