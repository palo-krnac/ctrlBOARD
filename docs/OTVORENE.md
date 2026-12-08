# Čo ešte treba spraviť

Jeden zoznam všetkého, čo je rozrobené, obmedzené alebo neoverené. Dopĺňa sa pri každej zmene: keď sa niečo
dokončí len sčasti, zvyšok sa zapíše sem; keď sa dokončí celé, riadok sa vymaže. Poradie veľkých funkcií podľa
porovnania s KiCadom je v [SPECIFIKACIA.md](SPECIFIKACIA.md), kapitola 10a.

Stav k 8. 12. 2026.

## Schéma

- Texty súčiastky (označenie, hodnota) sa dajú posunúť a skryť, nedajú sa otáčať.
- Názvy a čísla vývodov sa nedajú posúvať.
- Jednotka súčiastky s viacerými jednotkami sa v okne vlastností len ukazuje, nedá sa prepnúť.
- Editor knižnice kreslí všetky jednotky značky cez seba; jednotky sa v ňom nedajú upravovať oddelene.
- `symbol_define` cez MCP nevie vytvoriť značku s jednotkami.
- Globálny názov siete nie je vlastný prvok – pri importe z KiCadu sa mení na malú napájaciu značku.
- Kresby na liste mimo zapojenia (čiary, rámy, obrázky, textové polia) neexistujú a pri importe sa vynechajú.
- Značky uložené v príkladoch ctrl32 eval nemajú typy vývodov.

## Doska

- **Interaktívny router**: prekážky obchádza, cudzie spoje neodtláča nabok.
- **Interaktívny router**: nevyjde z plôšky pri veľmi jemnom rastri, kde sa izolačné vzdialenosti susedných
  plôšok prekrývajú.
- **Interaktívny router**: rýchlosť na veľkej doske nie je zmeraná.
- **Diferenciálne páry**: páry sa rozpoznajú a kontroluje sa rozdiel dĺžok, ale obe polovice sa nevedú spolu
  jedným ťahom a medzera v páre sa nekontroluje.
- **Dorovnanie dĺžok**: meander je pravouhlý (bez oblúkov a 45° rohov), robí sa na jednom rovnom spoji; skupiny
  sietí s rovnakou dĺžkou (zbernice) a riadená impedancia chýbajú.
- **Plôšky**: skosený obdĺžnik, lichobežník a vlastný tvar chýbajú (pri importe sa stanú obdĺžnikom).
- **Výrezy v doske**: len sa nakreslia na Edge.Cuts, doska sa tam nevyreže (kresba, 3D, výroba, kontrola).
- **Kresby dosky mimo puzdier** sa dajú iba doviezť; v okne sa nedajú kresliť ani upravovať. Kontrola potlače cez
  plôšky ich neberie do úvahy.
- **Zakázané oblasti**: v okne len obdĺžnik, mazať sa dajú len všetky naraz.
- **Slzy** (teardrops) treba po zmene spojov pridať znova.
- **Slepé, vnorené a mikro prekovy** a skladba vrstiev (stackup) chýbajú.
- Triedy sietí a vyvedenie z BGA (fanout) – podľa špecifikácie, kapitola 5.

## 3D

- Pohľad zospodu dosky nejde; sklon končí pri pohľade zboku.
- V samostatnom 3D okne nefungujú klávesové skratky príkazov.
- Export STEP celej dosky chýba.

## Import a výstupy

- Import KiCadu: 3D modely sa nečítajú; vyplnené tvary v medi mimo puzdier sa vynechajú.
- Import KiCadu: schéma ukážky `video` hlási po importe 98 nezapojených vývodov – príčina nie je dohľadaná.
- Import KiCadu: vyskúšaný na štyroch ukážkových projektoch KiCadu, nie na vlastných projektoch.
- Import z Eagle a Altium chýba.
- IPC-2581 a ODB++ chýbajú. Simulácia chýba.

## Okno programu

- Správanie bočných panelov (zmena šírky) na Windows nie je overené po poslednej úprave.
- Nastavenia: kapitoly Myš a Klávesové skratky; vzhľad je stále v samostatnom okne (Zobraziť → Vzhľad).
- Skratky nástrojov schémy z ľavej lišty (P, Q, T, Shift+B) sa v nastaveniach nedajú zmeniť.
- Všetko z 8. 12. 2026 je overené automatickými testami a snímkami okna, nie ručným preklikaním myšou.

## Projekt ctrl32 eval

- Doska S3: prepojiť (autorouter spojil 195 z 278 spojov).
- Dosky PICO, RP, S31, P4: zatiaľ len schémy, bez rozmiestnenia.
- Nosná doska ctrl32.
- Overiť pred návrhom dosiek: P4 – delič DCDC 100k/120k, FB_DCDC/EN_DCDC, vývod 54 VDD_HP_1 na 1,1 V;
  S31 – voľnosť GPIO; RP – zdieľanie MISO s C6; PICO je NRND; flash WSON 6×5 a cievky 0402 sú predbežné.
- THVD1420: odolnosť zbernice ±16 V oproti ±70 V; tolerancia a záťaž kryštálov; objednávacie číslo ADS1115IRUGR.
