# ctrl32 eval

Päť procesorových dosiek (ESP32-PICO, ESP32-S3, ESP32-S31, ESP32-P4, RP2350) vo formáte
Arduino Nano XL Link – 43 × 23 mm, štyri vrstvy – a spoločná nosná doska ctrl32. Každá
doska má Ethernet (CH390H), CAN, RS-485, FRAM, RTC, ADS1115 a napájanie 6 – 60 V.

![ctrl32 eval S3, rozmiestnenie súčiastok](ctrl32-eval-s3.png)

| Súbor | Obsah |
|---|---|
| [SPECIFIKACIA.md](SPECIFIKACIA.md) | špecifikácia: vývody líšt, priradenie GPIO, súčiastky, nosná doska |
| `ctrl32-eval-s3.ctrlboard` | doska S3: kreslená schéma (96 súčiastok, 86 spojov) a rozmiestnenie hlavných súčiastok |
| [ctrl32-eval-s3-schema.svg](ctrl32-eval-s3-schema.svg) | schéma dosky S3 |
| [ctrl32-eval-s3-bom.csv](ctrl32-eval-s3-bom.csv) | zoznam súčiastok |
| `ctrl32-eval-s3.png`, `ctrl32-eval-s3-top.png` | obrázky z 3D pohľadu |
| `mcp/` | skripty, ktorými bola schéma nakreslená a doska zadaná cez MCP |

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
- hlavné súčiastky sú na doske rozmiestnené; 80 drobných čaká pod doskou
- spoje na doske ešte nie sú

Skripty v `mcp/`: `python3 s3draw.py` nakreslí schému a zostaví dosku. Potrebuje
`ctrlboard-cli` (premenná `CTRLBOARD_CLI`), puzdrá KiCad (`KICAD_FOOTPRINTS`), modely KiCad packages3D (`KICAD_3D`)
a knižnicu KiCad-Library (`CTRL_LIBRARY`).

Hodnoty, ktoré treba ešte určiť meraním alebo výpočtom: prispôsobenie antény (C17, L3, C18),
záťažové kondenzátory kryštálu 40 MHz (C19, C20), tlmivka L2.

Doska ešte nebola vyrobená a v tomto stave sa vyrobiť nedá.
