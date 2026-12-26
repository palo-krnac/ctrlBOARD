# ctrl32 eval – specification (v0.1, draft)

Five processor boards in the **Arduino Nano XL Link** format and one common **ctrl32 carrier board**, drawn in ctrlEDA.

State: a draft for comments. All five boards have a schematic; board S3 also has its parts placed (on one side), without tracks. The
project is an example of ctrlEDA.

## 1. Common to all five boards

| | |
|---|---|
| Size | 43.18 × 22.82 mm (as the Nano XL Link, 43 × 23 mm in the catalogue) |
| Layers | 4 (signal / GND / supply / signal), 1.6 mm, through vias only |
| Headers | 2 × (2×15), pitch 2.54 mm, 60 pins, layout of the Nano XL Link |
| Ethernet | CH390H (MAC + PHY 10/100, SPI), 25 MHz crystal; the pairs TX±/RX± and the LEDs go to the header |
| CAN | 3.3 V driver on the board, CANH/CANL to the header, 120 Ω termination with a solder jumper |
| RS-485 | half-duplex 3.3 V driver, A/B to the header, 120 Ω termination with a solder jumper |
| FRAM | I²C, on the bus shared with the RTC and the Qwiic connector |
| RTC | RV-3028-C7 (I²C, crystal in the package), backup through the pin VBAT |
| Precision converter | ADS1115 (16 bits, 4 inputs, I²C) on every board; inputs on A0 – A3 (proposal) |
| Supply | VIN 6 – 30 V (24 V DC) → 3.3 V with a TI LMR51610 converter; or 5 V from USB-C |
| USB | USB-C on the short edge, programming and serial line |
| Other | RESET button, BOOT button, user LED, power LED, Qwiic (JST SH 4) |

Arduino gives VIN 7 – 24 V. The converter stands 65 V, but the protection diode on VIN (SMF33A) limits the continuous voltage to
30 V. PoE goes through an isolated converter on the carrier board, which gives 24 V. The boards will work in the Arduino carrier too.
The converter gives 1 A, so the +3V3 output on the header is limited to about 0.3 A for outside circuits.

### Mechanics (from the Arduino production files, NC Drill)

Origin in the corner at USB-C, x along the board, seen from above.

| Item | Position |
|---|---|
| Header J3 – outer row (even pins) | y = 1.27 mm |
| Header J3 – inner row (odd) | y = 3.81 mm |
| Header J4 – inner row (even) | y = 19.01 mm |
| Header J4 – outer row (odd) | y = 21.55 mm |
| Pins 1/2 … 29/30 | x = 3.81 … 39.37 mm, step 2.54 mm |
| Header holes | Ø 1.0 mm plated |
| Mounting holes 4× | Ø 1.65 mm, x = 1.27 and 41.91; y = 3.81 and 19.05 mm |

Which header lies on which side (J3 below / J4 above) must still be confirmed from the STEP model of the board; the drill file does
not tell.

## 2. Header pins (as the Nano XL Link)

The inner rows (J3 odd, J4 even) are the classic Nano.

### J3

| Pin | Signal | | Pin | Signal |
|---|---|---|---|---|
| 1 | D13 – SPI SCK | | 2 | USB FS D+ |
| 3 | +3V3 (output, 1 A) | | 4 | USB FS D− |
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

| Pin | Signal | | Pin | Signal |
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
| 19 | LED_ACT (Ethernet LED) | | 20 | D3 (PWM) |
| 21 | NC on Arduino → here **VBAT** (RTC backup) | | 22 | D2 (PWM) |
| 23 | CANH | | 24 | GND |
| 25 | CANL | | 26 | RESET |
| 27 | RS-485 A | | 28 | D0 – UART1 RX |
| 29 | RS-485 B | | 30 | D1 – UART1 TX |

Differences from Arduino:

- **J4-21** is not connected on Arduino; here it takes the RTC backup voltage from the carrier board.
- **SWDIO/SWCLK** (J3-25/26): SWD on the RP2350; the ESP32 chips have no two-wire JTAG, so the pins stay free or serve as I/O.
- **AREF**: ESP32 chips have no reference input; the pin stays unconnected.
- Chips with fewer pins leave some D/A positions unconnected (chapter 4).

## 3. Inner connections every board needs

| Function | Processor pins |
|---|---|
| CH390H: SCK, MOSI, MISO, CS, INT | 5 |
| CAN: TX, RX | 2 |
| RS-485: TX, RX, DE (RE joined with DE) | 3 |
| I²C: SDA, SCL (FRAM, RTC, Qwiic) | 2 |
| user LED | 1 |
| **Total** | **13** |

The header offers 34 I/O positions (D0–D13, A0–A7, D22–D33).

## 4. The five boards

| Board | Chip | Package | Memory | Radio | I/O on the header (of 34) |
|---|---|---|---|---|---|
| ctrl32 eval PICO | ESP32-PICO-V3-02 | QFN-48 7×7 | 8 MB flash + 2 MB PSRAM in the package | Wi-Fi 4, BT | about 8 + 6 inputs only |
| ctrl32 eval S3 | ESP32-S3FH4R2 | QFN-56 7×7 | 4 MB flash + 2 MB PSRAM in the package | Wi-Fi 4, BLE 5 | 22 + I²C |
| ctrl32 eval S31 | ESP32-S31NRV16 | QFN-80 8×8 | 16 MB PSRAM in the package + external flash | Wi-Fi 6, BT 5.4, 802.15.4 | by the datasheet, goal 34 |
| ctrl32 eval P4 | ESP32-P4NRW32 | QFN-104 10×10 | 32 MB PSRAM in the package + external flash 16 MB | none | 34 |
| ctrl32 eval RP | RP2350B | QFN-80 10×10 | external flash 16 MB | module ESP32-C6-MINI-1U (Wi-Fi 6, BLE, 802.15.4) | 34 |

- **PICO** – the chip has few pins. After the 13 inner ones, about 8 bidirectional and 6 input-only pins are left (GPIO 34–39, for
  A0–A5). It has no USB of its own, hence the converter CH343P at USB-C. Classic CAN only (no CAN FD).
- **S3** – its own USB at USB-C. Classic CAN only.
- **S31** – a new chip; Mouser lists it without stock, Espressif sells it in its AliExpress shop; not found on LCSC. It has a gigabit
  MAC, but the CH390H stays for uniformity.
- **P4** – the tightest board: a 10 × 10 mm chip, external flash and more supply rails on 43 × 23 mm. No radio. USB-C goes to the
  serial/JTAG port, high-speed USB to J4-1/3.
- **RP** – the RP2350 has no CAN controller. Proposal: classic CAN through PIO (library can2040) without another part. CAN FD would
  need an MCP2518FD on SPI. The ESP32-C6 connects to the SPI shared with the CH390H (CS + handshake); there are no pins left for a
  bus of its own.

The Wi-Fi module of board RP is the **ESP32-C6-MINI-1U** (13.2 × 12.5 mm, connector for an external antenna), decided on 7 December
2026. The module lies between the header rows, the antenna connects with a cable.

### GPIO assignment – ctrl32 eval S3 (ESP32-S3FH4R2)

GPIO 26–32 are taken by the flash and PSRAM in the package, GPIO 19/20 are USB, GPIO 0 is the BOOT button.

| Inside the board | GPIO |
|---|---|
| CH390H SCK / MOSI / MISO / CS / INT | 36 / 35 / 37 / 34 / 33 |
| CAN TX / RX | 47 / 48 |
| RS-485 TX / RX / DE | 17 / 18 / 21 |
| I²C SDA / SCL (FRAM, RTC, Qwiic) | 41 / 42 |
| user LED | 38 |

| Header | GPIO | Note |
|---|---|---|
| A0 – A3 | – | inputs AIN0 – AIN3 of the ADS1115 (16 bits) |
| A4 – A7 | 1 – 4 | ADC1 channels 0 – 3 of the processor |
| D0 (RX) / D1 (TX) | 44 / 43 | UART0, output at start |
| D2 / D3 / D4 / D5 | 9 / 14 / 15 / 16 | |
| D6 / D7 | 39 / 40 | |
| D8 / D9 | 45 / 46 | strapping pins – do not pull to 3.3 V from outside |
| D10 / D11 / D12 / D13 | 10 / 11 / 13 / 12 | SPI: CS / MOSI / MISO / SCK |
| D22 / D23 / D24 / D25 | 5 / 6 / 7 / 8 | SPI1: MOSI / MISO / SCK / CS |
| D26 / D27 | 41 / 42 | I²C shared with FRAM, RTC and ADS1115, pull-ups on the board |
| D28 – D33 | – | not connected |

The header gets 22 separate I/O, four precise analogue inputs and the shared I²C.

### GPIO assignment – the other boards (proposal, 7 December 2026)

| Function | PICO | RP2350B | S31 | P4 |
|---|---|---|---|---|
| CH390H SCK / MOSI / MISO / CS / INT | 14 / 13 / 19 / 5 / 35 | 18 / 19 / 16 / 17 / 20 | 12 / 13 / 14 / 15 / 16 | 39 / 40 / 41 / 42 / 43 |
| CAN TX / RX | 25 / 26 | 24 / 25 (PIO) | 17 / 18 | 44 / 45 |
| RS-485 TX / RX / DE | 27 / 34 / 12 | 8 / 9 / 10 | 19 / 35 / 38 | 46 / 47 / 48 |
| I²C SDA / SCL | 21 / 22 | 4 / 5 | 39 / 40 | 7 / 8 |
| user LED | 2 | 47 | MTMS | 28 |
| BOOT | 0 | QSPI_SS through 1 kΩ | 61 | 35 |
| D0 (RX) / D1 (TX) | 3 / 1 (CH343P too) | 1 / 0 | 59 / 58 | 38 / 37 |
| D2 – D9 | 4, 15, 20, 7, 8, 32, 33, – | 2, 3, 6, 7, 11, 12, 13, 14 | 2 – 9 | 20, 21, 22, 23, 26, 27, 32, 33 |
| D10 – D13 (SPI) | – | 29, 27, 28, 26 | 46 – 49 | 50 – 53 |
| D22 – D25 | – | 30 – 33 | 50 – 53 | 2 – 5 |
| D28 – D33 | – | 34 – 39 | SDIO pins | 9 – 14 |
| A4 – A7 | 36 – 39 (inputs only) | 40 – 43 (ADC0 – 3) | 42 – 45 | 16 – 19 |
| USB-C | CH343P | USB of the processor | USB Serial/JTAG (33/34) | USB Serial/JTAG (24/25) |
| J4-1 / J4-3 | – | USB of the processor | USB OTG | USB HS |

Board RP: the ESP32-C6-MINI-1U module has CS on GPIO21, handshake GPIO22, EN GPIO23, the serial port GPIO44/45 and BOOT GPIO46 of the
processor, so the RP2350 can load its firmware.

### Placement

The main parts of the boards S3 and PICO are on top; the small passive parts did not fit there and are on the bottom. The order from
USB-C: converter, CH390H, processor, CAN and RS-485 drivers with the ADS1115, at the end of the board the antenna connector and Qwiic.

## 5. Parts (LCSC)

Numbers marked ✔ are verified on lcsc.com / jlcpcb.com. The others are to be filled in before drawing.

| Part | Type | LCSC |
|---|---|---|
| Processor PICO | ESP32-PICO-V3-02 | C908392 ✔ |
| Processor S3 | ESP32-S3FH4R2 | C3013940 ✔ |
| Processor S31 | ESP32-S31NRV16 | not found on LCSC |
| Processor P4 | ESP32-P4NRW32 | open |
| Processor RP | RP2350B | C42415655 ✔ |
| Wi-Fi module for RP | ESP32-C6-MINI-1U-N4 | open |
| Ethernet | CH390H (QFN-32 5×5) | C7498452 ✔ |
| RS-485 | board S3: THVD1420DRLR (SOT-583, 2.1 × 1.2 mm, bus ±16 V); elsewhere THVD2410DR (as Arduino) or SP3485EN / SIT3485ESA | C3235555 / C1849398 ✔ / C8963 ✔ / C313015 ✔ |
| CAN | a driver supplied with 3.3 V: TCAN3414 (as Arduino) or SN65HVD230 | open |
| RTC | RV-3028-C7 | C3019759 ✔ |
| A/D converter | board S3: ADS1115IRUGR (X2QFN-10, 2 × 1.5 mm); elsewhere ADS1115IDGSR (VSSOP-10) | open |
| FRAM | FM24CL64B or MB85RC256V | open |
| Converter VIN → 3.3 V | TI LMR51610 (4 – 65 V, 1 A, SOT-23-6) | C20539658 ✔ (version X) |
| PoE on the carrier board | TI PD controller (for example TPS2378) + isolated converter | open |
| USB-UART (PICO only) | CH343P | open |
| Flash (S31, P4, RP) | W25Q128JV | open |
| Crystals, USB-C, LEDs, passives | – | open |

The CAN driver must run from 3.3 V: with a supply from VIN there is no 5 V on the board, so the usual TJA1051T/3 does not fit.

## 6. The ctrl32 carrier board

- 2 × socket header 2×15 for any of the five boards (and for the Arduino Nano XL Link)
- RJ45 with transformer and LEDs
- terminals: 24 V DC supply, CAN (H, L, GND), RS-485 (A, B, GND)
- input protection: reverse polarity, TVS, fuse
- PoE (802.3af): RJ45 with the centre taps brought out, rectifier bridges, a PD controller; the output goes to VIN. CAN, RS-485 and
  USB leave the enclosure, so the standard asks for 1500 V isolation, hence an isolated PoE → 24 V converter. A non-isolated version
  (PoE straight to VIN) is possible only for a device without other outside wires.
- battery holder or supercapacitor for the RTC → J4-21
- I/O on a 2×20 header, Qwiic
- size for a DIN rail enclosure – to be set in the design

## 7. To verify before drawing

1. The connection of the transformer centre taps: CH390H against the KSZ8081 of the Arduino board. It decides whether the boards work
   in the Arduino carrier too (schematic ASX00090).
2. The side of the headers J3/J4 from the STEP model.
3. The pin layout of the ESP32-S31 and its USB.
4. Whether P4 and RP + C6 can be routed on 4 layers without blind vias (Arduino has 6 layers and blind vias).
5. The detailed GPIO assignment of every board.

## Sources

- Arduino Nano XL Link – documentation, schematic and production files: <https://docs.arduino.cc/hardware/nano-xl-link/>
- Arduino Nano XL Link Connector Carrier: <https://docs.arduino.cc/tutorials/nano-xl-connector-carrier/user-manual/>
- ESP32-S31: <https://documentation.espressif.com/esp32-s31_datasheet_en.pdf>
