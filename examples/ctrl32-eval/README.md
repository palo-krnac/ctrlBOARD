# ctrl32 eval

Päť procesorových dosiek (ESP32-PICO, ESP32-S3, ESP32-S31, ESP32-P4, RP2350) vo formáte
Arduino Nano XL Link – 43 × 23 mm, štyri vrstvy – a spoločná nosná doska ctrl32. Každá
doska má Ethernet (CH390H), CAN, RS-485, FRAM, RTC, ADS1115 a napájanie 6 – 60 V.

![ctrl32 eval S3, rozmiestnenie súčiastok](ctrl32-eval-s3.png)

| Súbor | Obsah |
|---|---|
| [SPECIFIKACIA.md](SPECIFIKACIA.md) | špecifikácia: vývody líšt, priradenie GPIO, súčiastky, nosná doska |
| `ctrl32-eval-s3.ctrlboard` | doska S3: schéma (64 súčiastok, 74 spojov) a rozmiestnenie hlavných súčiastok; zatiaľ bez spojov na doske |
| [ctrl32-eval-s3-schema.svg](ctrl32-eval-s3-schema.svg) | schéma dosky S3 |
| `ctrl32-eval-s3.png`, `ctrl32-eval-s3-top.png` | obrázky z 3D pohľadu |
| `mcp/` | skripty, ktorými bola doska zadaná cez MCP – ukážka ovládania programu agentom |

Súbor dosky otvoríte cez Súbor → Otvoriť. Schéma je zadaná menami spojov, bez kreslených
vodičov. Hlavné súčiastky sú rozmiestnené zvrchu; drobné súčiastky (kondenzátory, odpory,
diódy, tlačidlá, prepojky) čakajú pod doskou na rozmiestnenie. Budiče CAN a RS-485, RTC,
FRAM, tlačidlá a Qwiic ešte nemajú 3D model.

Skripty v `mcp/` sa spúšťajú v tomto poradí, s cestou k `ctrlboard-cli` v premennej
`CTRLBOARD_CLI`: `python3 1_schema.py`, potom `python3 2_rozmiestnenie.py`.

Čo je v schéme ešte neoverené: vývody TCAN3414, THVD2410 a RV-3028-C7 (zadané z pamäti,
treba porovnať s datasheetom), prispôsobenie antény, ochrany USB a zberníc.

Stav: návrh. Doska ešte nebola vyrobená.
