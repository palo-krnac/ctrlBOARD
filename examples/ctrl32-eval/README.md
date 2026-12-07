# ctrl32 eval

Päť procesorových dosiek (ESP32-PICO, ESP32-S3, ESP32-S31, ESP32-P4, RP2350) vo formáte
Arduino Nano XL Link – 43 × 23 mm, štyri vrstvy – a spoločná nosná doska ctrl32. Každá
doska má Ethernet (CH390H), CAN, RS-485, FRAM, RTC, ADS1115 a napájanie 6 – 60 V.

![ctrl32 eval S3, rozmiestnenie súčiastok](ctrl32-eval-s3.png)

| Súbor | Obsah |
|---|---|
| [SPECIFIKACIA.md](SPECIFIKACIA.md) | špecifikácia: vývody líšt, priradenie GPIO, súčiastky, nosná doska |
| `ctrl32-eval-s3.ctrlboard` | doska S3: schéma (64 súčiastok, 74 spojov), rozmiestnenie a rozpracované spoje |
| [ctrl32-eval-s3-schema.svg](ctrl32-eval-s3-schema.svg) | schéma dosky S3 |
| `ctrl32-eval-s3-spoje.png` | doska so spojmi; prerušované čiary sú spoje, ktoré ešte chýbajú |
| `ctrl32-eval-s3.png`, `ctrl32-eval-s3-top.png` | obrázky z 3D pohľadu |
| `mcp/` | skripty, ktorými bola doska zadaná cez MCP – ukážka ovládania programu agentom |

![Doska S3 so spojmi](ctrl32-eval-s3-spoje.png)

Stav dosky S3 (7. 12. 2026):

- schéma je zadaná menami spojov, bez kreslených vodičov; vývody všetkých obvodov sú
  overené podľa datasheetov
- hlavné súčiastky sú zvrchu, 38 drobných (kondenzátory, odpory, diódy, jedno tlačidlo,
  prepojky) je naspodku – na vrch sa nezmestili
- štyri vrstvy: vrch signály, GND, +3V3, spodok signály a GND; spoj 0,127 mm, medzera
  0,1 mm, prekov 0,4 / 0,2 mm
- autorouter spojil 60 zo 74 spojov; 14 ostáva otvorených
- kontrola pravidiel: žiadny skrat; ostáva 8 hlásení o plôškach USB-C blízko otvoru
  (vec puzdra konektora v knižnici) a chýbajúce spoje

Skripty v `mcp/` sa spúšťajú v poradí `1_schema.py`, `2_rozmiestnenie.py`, `3_spoje.py`,
s cestou k `ctrlboard-cli` v premennej `CTRLBOARD_CLI`.

Čo ešte chýba: ochrany USB a zberníc, hodnoty prispôsobenia antény, 3D modely budičov
CAN a RS-485, RTC, FRAM, tlačidiel a Qwiic.

Doska ešte nebola vyrobená a v tomto stave sa vyrobiť nedá.
