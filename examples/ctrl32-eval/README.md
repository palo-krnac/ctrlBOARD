# ctrl32 eval

Päť procesorových dosiek (ESP32-PICO, ESP32-S3, ESP32-S31, ESP32-P4, RP2350) vo formáte
Arduino Nano XL Link – 43 × 23 mm, štyri vrstvy – a spoločná nosná doska ctrl32. Každá
doska má Ethernet (CH390H), CAN, RS-485, FRAM, RTC, ADS1115 a napájanie 6 – 60 V.

![ctrl32 eval S3, rozmiestnenie súčiastok](ctrl32-eval-s3.png)

| Súbor | Obsah |
|---|---|
| [SPECIFIKACIA.md](SPECIFIKACIA.md) | špecifikácia: vývody líšt, priradenie GPIO, súčiastky, nosná doska |
| `ctrl32-eval-s3.ctrlboard` | doska S3: rozmiestnenie súčiastok, všetko zvrchu; zatiaľ bez schémy a spojov |
| `ctrl32-eval-s3.png`, `ctrl32-eval-s3-top.png` | obrázky z 3D pohľadu |

Súbor dosky otvoríte cez Súbor → Otvoriť. Budiče CAN a RS-485 sú zatiaľ nakreslené
zástupnými puzdrami TSSOP-8; tlačidlá, RTC a Qwiic ešte nemajú 3D model.

Stav: návrh. Doska ešte nebola vyrobená.
