# ctrl32 eval – špecifikácia (v0.1, návrh)

Päť procesorových dosiek vo formáte **Arduino Nano XL Link** a jedna spoločná
**nosná doska ctrl32**. Dosky sa kreslia v programe ctrlBOARD.

Stav: návrh na pripomienky. Všetkých päť dosiek má nakreslenú schému; doska S3 má aj rozmiestnené súčiastky (jednostranne), spoje na doske ešte nie. Projekt je uložený ako príklad
programu ctrlBOARD.

## 1. Čo je spoločné pre všetkých päť dosiek

| | |
|---|---|
| Rozmer | 43,18 × 22,82 mm (ako Nano XL Link, v katalógu 43 × 23 mm) |
| Vrstvy | 4 (signál / GND / napájanie / signál), 1,6 mm, len priechodné prekovy |
| Lišty | 2 × (2×15), raster 2,54 mm, 60 vývodov, rozloženie zhodné s Nano XL Link |
| Ethernet | CH390H (MAC + PHY 10/100, SPI), kryštál 25 MHz; na lištu idú páry TX±/RX± a LED |
| CAN | budič 3,3 V na doske, na lištu CANH/CANL, zakončenie 120 Ω spájkovacou prepojkou |
| RS-485 | polduplexný budič 3,3 V, na lištu A/B, zakončenie 120 Ω spájkovacou prepojkou |
| FRAM | I²C, na spoločnej zbernici s RTC a konektorom Qwiic |
| RTC | RV-3028-C7 (I²C, kryštál v puzdre), záloha cez vývod VBAT |
| Presný prevodník | ADS1115 (16 bitov, 4 vstupy, I²C) na každej doske; vstupy na A0 – A3 (návrh) |
| Napájanie | VIN 6 – 30 V (24 V DC) → 3,3 V meničom TI LMR51610; alebo 5 V z USB-C |
| USB | USB-C na krátkej hrane, programovanie a sériová linka |
| Ostatné | tlačidlo RESET, tlačidlo BOOT, používateľská LED, LED napájania, Qwiic (JST SH 4) |

Arduino udáva VIN 7 – 24 V. Menič znesie 65 V, ale ochranná dióda na VIN (SMF33A)
obmedzuje trvalé napätie na 30 V. PoE ide cez izolovaný menič na nosnej doske, ktorý dáva 24 V. V nosnej doske Arduina budú fungovať tiež. Menič dáva 1 A, takže
výstup +3V3 na lište je pre vonkajšie obvody obmedzený na asi 0,3 A.

### Mechanika (z výrobných podkladov Arduina, súbor NC Drill)

Počiatok v rohu pri USB-C, x pozdĺž dosky, pohľad zhora.

| Prvok | Poloha |
|---|---|
| Lišta J3 – vonkajší rad (párne vývody) | y = 1,27 mm |
| Lišta J3 – vnútorný rad (nepárne) | y = 3,81 mm |
| Lišta J4 – vnútorný rad (párne) | y = 19,01 mm |
| Lišta J4 – vonkajší rad (nepárne) | y = 21,55 mm |
| Vývody 1/2 … 29/30 | x = 3,81 … 39,37 mm po 2,54 mm |
| Otvory lišty | Ø 1,0 mm prekovené |
| Upevňovacie otvory 4× | Ø 1,65 mm, x = 1,27 a 41,91; y = 3,81 a 19,05 mm |

Ktorá lišta leží na ktorej strane (J3 dole / J4 hore) treba ešte potvrdiť
z modelu STEP dosky – z vŕtacieho súboru sa to nedá určiť.

## 2. Vývody líšt (zhodné s Nano XL Link)

Vnútorné rady (J3 nepárne, J4 párne) sú klasické Nano.

### J3

| Vývod | Signál | | Vývod | Signál |
|---|---|---|---|---|
| 1 | D13 – SPI SCK | | 2 | USB FS D+ |
| 3 | +3V3 (výstup, 1 A) | | 4 | USB FS D− |
| 5 | AREF | | 6 | D22 – SPI1 MOSI |
| 7 | A0 | | 8 | D23 – SPI1 MISO |
| 9 | A1 | | 10 | D24 – SPI1 SCK |
| 11 | A2 | | 12 | D25 – SPI1 CS |
| 13 | A3 | | 14 | D26 – I²C1 SDA |
| 15 | A4 | | 16 | D27 – I²C1 SCL |
| 17 | A5 | | 18 | D28 – I²S CK |
| 19 | A6 | | 20 | D29 – I²S WS |
| 21 | A7 | | 22 | D30 – I²S SDI |
| 23 | VBUS +5 V | | 24 | D31 – I²S SDO |
| 25 | SWDIO | | 26 | SWCLK |
| 27 | GND | | 28 | D32 – UART2 TX |
| 29 | VIN | | 30 | D33 – UART2 RX |

### J4

| Vývod | Signál | | Vývod | Signál |
|---|---|---|---|---|
| 1 | USB HS D+ | | 2 | D12 – SPI MISO |
| 3 | USB HS D− | | 4 | D11 – SPI MOSI |
| 5 | GND | | 6 | D10 – SPI CS |
| 7 | ETH TX+ | | 8 | D9 (PWM) |
| 9 | ETH TX− | | 10 | D8 (PWM) |
| 11 | GND | | 12 | D7 (PWM) |
| 13 | ETH RX+ | | 14 | D6 (PWM) |
| 15 | ETH RX− | | 16 | D5 (PWM) |
| 17 | GND | | 18 | D4 (PWM) |
| 19 | LED_ACT (LED Ethernetu) | | 20 | D3 (PWM) |
| 21 | NC u Arduina → u nás **VBAT** (záloha RTC) | | 22 | D2 (PWM) |
| 23 | CANH | | 24 | GND |
| 25 | CANL | | 26 | RESET |
| 27 | RS-485 A | | 28 | D0 – UART1 RX |
| 29 | RS-485 B | | 30 | D1 – UART1 TX |

Rozdiely oproti Arduinu:

- **J4-21** je u Arduina nezapojený; u nás naň ide záložné napätie RTC z nosnej dosky.
- **SWDIO/SWCLK** (J3-25/26): pri RP2350 SWD, pri čipoch ESP32 JTAG nie je na dvoch
  vodičoch – vývody ostanú voľné alebo ako bežné I/O.
- **AREF**: čipy ESP32 nemajú vstup referencie – vývod ostane nezapojený.
- Čipy s menším počtom vývodov nechajú časť pozícií D/A nezapojenú (kapitola 4).

## 3. Vnútorné spoje, ktoré potrebuje každá doska

| Funkcia | Vývodov procesora |
|---|---|
| CH390H: SCK, MOSI, MISO, CS, INT | 5 |
| CAN: TX, RX | 2 |
| RS-485: TX, RX, DE (RE spojené s DE) | 3 |
| I²C: SDA, SCL (FRAM, RTC, Qwiic) | 2 |
| používateľská LED | 1 |
| **Spolu** | **13** |

Lišta ponúka 34 pozícií I/O (D0–D13, A0–A7, D22–D33).

## 4. Päť dosiek

| Doska | Čip | Puzdro | Pamäť | Rádio | I/O na lištu (z 34) |
|---|---|---|---|---|---|
| ctrl32 eval PICO | ESP32-PICO-V3-02 | QFN-48 7×7 | 8 MB flash + 2 MB PSRAM v puzdre | Wi-Fi 4, BT | asi 8 + 6 len vstupov |
| ctrl32 eval S3 | ESP32-S3FH4R2 | QFN-56 7×7 | 4 MB flash + 2 MB PSRAM v puzdre | Wi-Fi 4, BLE 5 | 22 + I²C |
| ctrl32 eval S31 | ESP32-S31NRV16 | QFN-80 8×8 | 16 MB PSRAM v puzdre + vonkajšia flash | Wi-Fi 6, BT 5.4, 802.15.4 | podľa datasheetu, cieľ 34 |
| ctrl32 eval P4 | ESP32-P4NRW32 | QFN-104 10×10 | 32 MB PSRAM v puzdre + vonkajšia flash 16 MB | žiadne | 34 |
| ctrl32 eval RP | RP2350B | QFN-80 10×10 | vonkajšia flash 16 MB | modul ESP32-C6-MINI-1U (Wi-Fi 6, BLE, 802.15.4) | 34 |

Poznámky k jednotlivým doskám:

- **PICO** – čip má málo vývodov. Po odrátaní 13 vnútorných ostane asi 8 obojsmerných
  a 6 len vstupných (GPIO 34–39, pôjdu na A0–A5). Nemá vlastné USB, preto prevodník
  CH343P na USB-C. CAN len klasický (nie CAN FD).
- **S3** – vlastné USB na USB-C. CAN len klasický.
- **S31** – čip je nový; Mouser ho vedie bez skladu, Espressif ho predáva cez svoj
  obchod na AliExpresse. Na LCSC som ho nenašiel. Má gigabitový MAC, ale kvôli
  jednotnosti ostáva CH390H.
- **P4** – najtesnejšia doska: čip 10 × 10 mm, vonkajšia flash a viac napájacích vetiev
  na 43 × 23 mm. Bez rádia. USB-C pôjde na sériový/JTAG port, rýchle USB na J4-1/3.
- **RP** – RP2350 nemá radič CAN. Návrh: klasický CAN cez PIO (knižnica can2040), bez
  ďalšej súčiastky. Pre CAN FD by bolo treba MCP2518FD na SPI. ESP32-C6 sa pripojí
  na spoločnú SPI s CH390H (CS + handshake) – na samostatnú zbernicu nezvýšia vývody.

Wi-Fi modul dosky RP je **ESP32-C6-MINI-1U** (13,2 × 12,5 mm, konektor na vonkajšiu
anténu) – rozhodnuté 7. 12. 2026. Modul leží medzi radmi líšt, anténa sa pripája káblikom.

### Priradenie GPIO – ctrl32 eval S3 (ESP32-S3FH4R2)

GPIO 26–32 zaberá flash a PSRAM v puzdre, GPIO 19/20 je USB, GPIO 0 tlačidlo BOOT.

| Vnútri dosky | GPIO |
|---|---|
| CH390H SCK / MOSI / MISO / CS / INT | 36 / 35 / 37 / 34 / 33 |
| CAN TX / RX | 47 / 48 |
| RS-485 TX / RX / DE | 17 / 18 / 21 |
| I²C SDA / SCL (FRAM, RTC, Qwiic) | 41 / 42 |
| používateľská LED | 38 |

| Lišta | GPIO | Poznámka |
|---|---|---|
| A0 – A3 | – | vstupy AIN0 – AIN3 prevodníka ADS1115 (16 bitov) |
| A4 – A7 | 1 – 4 | ADC1 kanály 0 – 3 procesora |
| D0 (RX) / D1 (TX) | 44 / 43 | UART0, výpisy pri štarte |
| D2 / D3 / D4 / D5 | 9 / 14 / 15 / 16 | |
| D6 / D7 | 39 / 40 | |
| D8 / D9 | 45 / 46 | štartovacie vývody – zvonka neťahať k 3,3 V |
| D10 / D11 / D12 / D13 | 10 / 11 / 13 / 12 | SPI: CS / MOSI / MISO / SCK |
| D22 / D23 / D24 / D25 | 5 / 6 / 7 / 8 | SPI1: MOSI / MISO / SCK / CS |
| D26 / D27 | 41 / 42 | I²C spoločná s FRAM, RTC a ADS1115, pull-upy na doske |
| D28 – D33 | – | nezapojené |

Na lištu ide 22 samostatných I/O, štyri presné analógové vstupy a spoločná I²C.

### Priradenie GPIO – ostatné dosky (návrh, 7. 12. 2026)

| Funkcia | PICO | RP2350B | S31 | P4 |
|---|---|---|---|---|
| CH390H SCK / MOSI / MISO / CS / INT | 14 / 13 / 19 / 5 / 35 | 18 / 19 / 16 / 17 / 20 | 12 / 13 / 14 / 15 / 16 | 39 / 40 / 41 / 42 / 43 |
| CAN TX / RX | 25 / 26 | 24 / 25 (PIO) | 17 / 18 | 44 / 45 |
| RS-485 TX / RX / DE | 27 / 34 / 12 | 8 / 9 / 10 | 19 / 35 / 38 | 46 / 47 / 48 |
| I²C SDA / SCL | 21 / 22 | 4 / 5 | 39 / 40 | 7 / 8 |
| používateľská LED | 2 | 47 | MTMS | 28 |
| BOOT | 0 | QSPI_SS cez 1 kΩ | 61 | 35 |
| D0 (RX) / D1 (TX) | 3 / 1 (aj CH343P) | 1 / 0 | 59 / 58 | 38 / 37 |
| D2 – D9 | 4, 15, 20, 7, 8, 32, 33, – | 2, 3, 6, 7, 11, 12, 13, 14 | 2 – 9 | 20, 21, 22, 23, 26, 27, 32, 33 |
| D10 – D13 (SPI) | – | 29, 27, 28, 26 | 46 – 49 | 50 – 53 |
| D22 – D25 | – | 30 – 33 | 50 – 53 | 2 – 5 |
| D28 – D33 | – | 34 – 39 | vývody SDIO | 9 – 14 |
| A4 – A7 | 36 – 39 (len vstupy) | 40 – 43 (ADC0 – 3) | 42 – 45 | 16 – 19 |
| USB-C | CH343P | USB procesora | USB Serial/JTAG (33/34) | USB Serial/JTAG (24/25) |
| J4-1 / J4-3 | – | USB procesora | USB OTG | USB HS |

Doska RP: modul ESP32-C6-MINI-1U má CS na GPIO21, handshake GPIO22, EN GPIO23, sériový port GPIO44/45 a BOOT GPIO46
procesora, takže RP2350 vie do modulu nahrať firmvér.

### Rozmiestnenie

Hlavné súčiastky dosiek S3 a PICO sú zvrchu; drobné pasívne súčiastky sa na vrch
nezmestili a sú naspodku. Poradie od USB-C:
menič, CH390H, procesor, budiče CAN a RS-485 s ADS1115, na konci dosky konektor
antény a Qwiic.

## 5. Súčiastky (LCSC)

Čísla s označením ✔ sú overené na lcsc.com / jlcpcb.com. Ostatné doplním pred kreslením.

| Súčiastka | Typ | LCSC |
|---|---|---|
| Procesor PICO | ESP32-PICO-V3-02 | C908392 ✔ |
| Procesor S3 | ESP32-S3FH4R2 | C3013940 ✔ |
| Procesor S31 | ESP32-S31NRV16 | na LCSC nenájdený |
| Procesor P4 | ESP32-P4NRW32 | doplním |
| Procesor RP | RP2350B | C42415655 ✔ |
| Wi-Fi modul pre RP | ESP32-C6-MINI-1U-N4 | doplním |
| Ethernet | CH390H (QFN-32 5×5) | C7498452 ✔ |
| RS-485 | doska S3: THVD1420DRLR (SOT-583, 2,1 × 1,2 mm, zbernica ±16 V); inde THVD2410DR (ako Arduino) alebo SP3485EN / SIT3485ESA | C3235555 / C1849398 ✔ / C8963 ✔ / C313015 ✔ |
| CAN | budič napájaný z 3,3 V: TCAN3414 (ako Arduino) alebo SN65HVD230 | doplním |
| RTC | RV-3028-C7 | C3019759 ✔ |
| Prevodník A/D | doska S3: ADS1115IRUGR (X2QFN-10, 2 × 1,5 mm); inde ADS1115IDGSR (VSSOP-10) | doplním |
| FRAM | FM24CL64B alebo MB85RC256V | doplním |
| Menič VIN → 3,3 V | TI LMR51610 (4 – 65 V, 1 A, SOT-23-6) | C20539658 ✔ (verzia X) |
| PoE na nosnej doske | radič PD TI (napr. TPS2378) + izolovaný menič | doplním |
| USB-UART (len PICO) | CH343P | doplním |
| Flash (S31, P4, RP) | W25Q128JV | doplním |
| Kryštály, USB-C, LED, pasívne | – | doplním |

Budič CAN musí bežať z 3,3 V: pri napájaní z VIN nie je na doske 5 V. Bežný
TJA1051T/3 preto nevyhovuje.

## 6. Nosná doska ctrl32

- 2 × dutinková lišta 2×15 pre ktorúkoľvek z piatich dosiek (aj pre Arduino Nano XL Link)
- RJ45 s transformátorom a LED
- svorky: napájanie 24 V DC, CAN (H, L, GND), RS-485 (A, B, GND)
- ochrana vstupu: proti prepólovaniu, TVS, poistka
- PoE (802.3af): RJ45 s vyvedenými stredmi vinutí, usmerňovacie mostíky, radič PD;
  výstup ide na VIN. Keďže CAN, RS-485 a USB vychádzajú z krabičky von, norma žiada
  izoláciu 1500 V – preto izolovaný menič PoE → 24 V. Neizolovaný variant (PoE priamo
  na VIN) je možný len pre zariadenie bez iných vonkajších vodičov.
- držiak batérie alebo superkondenzátor pre RTC → J4-21
- vyvedené I/O na lištu 2×20, Qwiic
- rozmer na lištu DIN (krabička) – určí sa pri návrhu

## 7. Čo treba overiť pred kreslením

1. Zapojenie stredov vinutí transformátora: CH390H oproti KSZ8081 na doske Arduina.
   Od toho závisí, či naše dosky pôjdu aj v nosnej doske Arduina (schéma ASX00090).
2. Strana líšt J3/J4 z modelu STEP.
3. Rozloženie vývodov ESP32-S31 a jeho USB.
4. Či sa P4 a RP + C6 dajú rozviesť na 4 vrstvách bez slepých prekovov
   (Arduino má 6 vrstiev a slepé prekovy).
5. Podrobné priradenie GPIO pre každú dosku.

## Zdroje

- Arduino Nano XL Link – dokumentácia, schéma a výrobné podklady:
  <https://docs.arduino.cc/hardware/nano-xl-link/>
- Arduino Nano XL Link Connector Carrier:
  <https://docs.arduino.cc/tutorials/nano-xl-connector-carrier/user-manual/>
- ESP32-S31: <https://documentation.espressif.com/esp32-s31_datasheet_en.pdf>
