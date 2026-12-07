# ctrl32 eval

Päť procesorových dosiek (ESP32-PICO, ESP32-S3, ESP32-S31, ESP32-P4, RP2350) vo formáte
Arduino Nano XL Link – 43 × 23 mm, štyri vrstvy – a spoločná nosná doska ctrl32. Každá
doska má Ethernet (CH390H), CAN, RS-485, FRAM, RTC, ADS1115 a napájanie 6 – 60 V.

![ctrl32 eval S3, rozmiestnenie súčiastok](ctrl32-eval-s3-3d.png)

| Súbor | Obsah |
|---|---|
| [SPECIFIKACIA.md](SPECIFIKACIA.md) | špecifikácia: vývody líšt, priradenie GPIO, súčiastky, nosná doska |
| `ctrl32-eval-s3.ctrlboard` | doska S3: kreslená schéma (96 súčiastok, 86 spojov) a rozmiestnenie všetkých súčiastok na hornej strane |
| [ctrl32-eval-s3-schema.svg](ctrl32-eval-s3-schema.svg) | schéma dosky S3 |
| [ctrl32-eval-s3-bom.csv](ctrl32-eval-s3-bom.csv) | zoznam súčiastok |
| `ctrl32-eval-s3-3d.png`, `ctrl32-eval-s3-top.png` | obrázky z 3D pohľadu |
| `ctrl32-eval-pico.ctrlboard`, `-rp`, `-s31`, `-p4` | schémy ostatných štyroch dosiek (bez rozmiestnenia), ku každej obrázok `-schema.svg` a zoznam súčiastok `-bom.csv` |
| `mcp/` | skripty, ktorými boli schémy nakreslené a doska S3 zadaná cez MCP |

![Schéma dosky S3](ctrl32-eval-s3-schema.svg)

Stav dosky S3 (7. 12. 2026):

- schéma je nakreslená vodičmi po blokoch: napájanie, USB-C, procesor s anténou a kryštálom,
  Ethernet, CAN, RS-485, I²C (RTC, FRAM, ADS1115, Qwiic) a lišty; menovky spojov sú len
  medzi blokmi
- skript po nakreslení porovná spoje, ktoré program zo schémy vyčítal, so zamýšľaným
  zapojením – všetkých 86 sedí
- vývody všetkých obvodov sú overené podľa datasheetov
- každá súčiastka má 3D model STEP; výnimkou sú dve spájkovacie prepojky, ktoré sú len
  plôšky na doske. Model RTC je puzdro C7 výrobcu Micro Crystal (z knižnice KiCad),
  model Qwiic je od výrobcu JST
- puzdrá majú potlač, obrys súčiastky a dvor; budiče, FRAM, tlačidlá a prepojky sú puzdrá z knižnice KiCad
- doska je jednostranná: všetkých 96 súčiastok je hore, medzi lištami; spodná strana je voľná (sú na nej len
  kolíkové lišty). Aby sa to zmestilo, sedem súčiastok má menšie puzdro: budič RS-485 THVD1420DRLR (SOT-583),
  ADS1115IRUGR (X2QFN-10), USBLC6-2P6 (SOT-666), diódy PMEG6010CEJ (SOD-323F) a oba kryštály 2,0 × 1,6 mm.
  Odpory a kondenzátory ostali 0402
- súčiastky sú natesno: okolo plôšok a tela každej je 0,075 mm, teda medzi dvoma susedmi najmenej 0,15 mm.
  Plôšky sa nedotýkajú a pravidlo izolačnej vzdialenosti 0,1 mm sedí, ale dvory puzdier sa prekrývajú
  (kontrola hlási 171 prekrytí dvorov a 19 potlačí cez plôšku) – pri osadzovaní to treba prebrať s výrobcom
- rozmiestnenie robí skript: veľké súčiastky majú miesto dané, ostatné si jedna po druhej hľadajú miesto
  s najkratšími spojmi k vývodom, ku ktorým patria. Drobné súčiastky stoja na mriežke 0,425 mm, takže sú
  v radoch; označenia nie sú na potlači (doska je na ne prihustá), ostali na osadzovacom výkrese
- spoje na doske ešte nie sú. Autorouter programu na tejto hustote prepojí 39 z 86 sietí
  (195 z 278 spojení) pri pravidlách 0,1/0,127 mm a prekove 0,4/0,2 mm, takže polovičatý výsledok
  v súbore nie je
- čo treba pred výrobou overiť: THVD1420 znesie na zbernici ±16 V (pôvodný THVD2410 ±70 V), ochranu drží
  len TVS D11; kryštál 40 MHz musí mať toleranciu, akú žiada ESP32-S3 (±10 ppm), a záťažovú kapacitu
  kryštálu 25 MHz (C20885028) som neoveril; ADS1115IRUGR nemá doplnené číslo LCSC

## Schémy dosiek PICO, RP, S31 a P4 (7. 12. 2026)

Spoločné bloky (napájanie, USB-C, Ethernet, CAN, RS-485, I²C, lišty) sú rovnaké ako na doske S3; nové je okolie
procesora. Skript po nakreslení porovná spoje so zamýšľaným zapojením – pri všetkých štyroch sedia
(PICO 78 spojov, RP 106, S31 106, P4 104). Nepoužité vývody majú značku „nezapojené“.

| Doska | Čo je okolo procesora |
|---|---|
| PICO (ESP32-PICO-V3-02) | prevodník USB CH343P s dvoma tranzistormi na automatické programovanie, anténa, tlačidlá; kryštál je v puzdre |
| RP (RP2350B) | kryštál 12 MHz, flash W25Q128, zdroj jadra 1,1 V s tlmivkou 3,3 µH, modul ESP32-C6-MINI-1U na spoločnej SPI s CH390H |
| S31 (ESP32-S31NRV16) | kryštál 40 MHz, flash W25Q128 na VDD_SPI, PSRAM z VDD_LDO_1P8, anténa, USB cez odpory 22 Ω |
| P4 (ESP32-P4NRW32) | kryštál 40 MHz, flash, menič jadra 1,1 V (TLV62569), výstupy vnútorných regulátorov pre flash, PSRAM a MIPI |

Odkiaľ sú čísla vývodov: ESP32-PICO-V3-02, ESP32-S31 a ESP32-P4 z datasheetov a knižnice KiCad od Espressifu,
RP2350B, CH343P, W25Q128JV a TLV62569 z knižnice značiek KiCad.

Čo treba ešte overiť, kým sa začne kresliť doska:

- **P4**: delič spätnej väzby meniča 1,1 V (100 kΩ / 120 kΩ), spôsob pripojenia FB_DCDC a EN_DCDC a napätia výstupov
  VDDO_3/VDDO_4 sú podľa datasheetu, nie podľa referenčnej schémy Espressifu – tú som nevedel otvoriť. Vývod 54 je
  v datasheete VDD_HP_1, v knižnici Espressifu nezapojený; je pripojený na 1,1 V
- **S31**: čip je nový; priradenie GPIO k CAN, UART a SPI predpokladá, že sa dajú voliť ľubovoľne; na linkách flash
  nie sú nulové odpory, ktoré Espressif odporúča
- **RP**: či modul C6 uvoľní MISO, keď nie je vybraný (spoločná SPI s CH390H); CAN beží cez PIO (can2040)
- **PICO**: čip je označený ako „neodporúčaný pre nové návrhy“ (NRND)
- puzdrá: flash je zatiaľ WSON 6 × 5 mm a tlmivky 0402 – pri rozmiestnení ich treba vybrať podľa miesta a prúdu;
  hodnoty prispôsobenia antén a záťažových kondenzátorov kryštálov treba určiť meraním
- priradenie GPIO je v skriptoch `pico.py`, `rp.py`, `s31.py` a `p4.py` (tabuľka `HD` pre lišty, `gp` pre vnútorné spoje)

Skripty v `mcp/`: `python3 pico.py` (`rp.py`, `s31.py`, `p4.py`) nakreslí schému danej dosky; `python3 s3draw.py` nakreslí schému S3 a zostaví dosku, `python3 s3small.py` vymení sedem súčiastok za menšie puzdrá
(priečinok s puzdrami a modelmi STEP v premennej `SMALL_PARTS`), `python3 s3place.py` rozmiestni súčiastky. Potrebuje
`ctrlboard-cli` (premenná `CTRLBOARD_CLI`), knižnice programu (`CTRLBOARD_LIBRARIES`), puzdrá KiCad (`KICAD_FOOTPRINTS`), modely KiCad packages3D (`KICAD_3D`)
a knižnicu KiCad-Library (`CTRL_LIBRARY`).

Hodnoty, ktoré treba ešte určiť meraním alebo výpočtom: prispôsobenie antény (C17, L3, C18),
záťažové kondenzátory kryštálu 40 MHz (C19, C20), tlmivka L2.

Doska ešte nebola vyrobená a v tomto stave sa vyrobiť nedá.
