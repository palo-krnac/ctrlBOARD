# ctrl32 eval

Päť procesorových dosiek (ESP32-PICO, ESP32-S3, ESP32-S31, ESP32-P4, RP2350) vo formáte
Arduino Nano XL Link – 43 × 23 mm, štyri vrstvy – a spoločná nosná doska ctrl32. Každá
doska má Ethernet (CH390H), CAN, RS-485, FRAM, RTC, ADS1115 a napájanie 6 – 60 V.

![ctrl32 eval S3, rozmiestnenie súčiastok](ctrl32-eval-s3.png)

| Súbor | Obsah |
|---|---|
| [SPECIFIKACIA.md](SPECIFIKACIA.md) | špecifikácia: vývody líšt, priradenie GPIO, súčiastky, nosná doska |
| `ctrl32-eval-s3.ctrlboard` | doska S3: úplná schéma (96 súčiastok, 86 spojov) a rozmiestnenie hlavných súčiastok |
| [ctrl32-eval-s3-schema.svg](ctrl32-eval-s3-schema.svg) | schéma dosky S3 |
| [ctrl32-eval-s3-bom.csv](ctrl32-eval-s3-bom.csv) | zoznam súčiastok |
| `ctrl32-eval-s3.png`, `ctrl32-eval-s3-top.png` | obrázky z 3D pohľadu |
| `mcp/` | skripty, ktorými bola doska zadaná cez MCP – ukážka ovládania programu agentom |

Stav dosky S3 (7. 12. 2026):

- schéma je úplná a rozdelená do blokov: napájanie, USB-C, procesor, Ethernet, CAN,
  RS-485, I²C (RTC, FRAM, ADS1115, Qwiic) a lišty; je zadaná menami spojov, bez kreslených vodičov
- vývody všetkých obvodov sú overené podľa datasheetov
- v schéme sú ochrany: TVS na VIN, USBLC6-2SC6 na USB, PESD1CAN na CAN, SM712 na RS-485,
  filtre na vstupoch ADS1115, delené zakončenie CAN
- hlavné súčiastky sú na doske rozmiestnené; 80 drobných čaká pod doskou
- spoje na doske ešte nie sú (prvý pokus s autorouterom na neúplnej schéme spojil 60 zo 74
  spojov a bol zahodený)

Skripty v `mcp/` sa spúšťajú v poradí `1_schema.py`, `2_rozmiestnenie.py`, s cestou
k `ctrlboard-cli` v premennej `CTRLBOARD_CLI`.

Hodnoty, ktoré treba ešte určiť meraním alebo výpočtom: prispôsobenie antény (C21, L4, C22),
záťažové kondenzátory kryštálu 40 MHz (C19, C20), tlmivka L3.

Doska ešte nebola vyrobená a v tomto stave sa vyrobiť nedá.
