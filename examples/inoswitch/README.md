# inoSWITCH – 5-portový gigabitový prepínač s RTL8367RB

Spodná doska prepínača na DIN lištu: prepínač a konektory. Horná doska (napájanie do 48 V, ESP32-C6, PoE)
sa pripája cez J6.

| Súbor | Čo to je |
|---|---|
| `rtl8367rb-5port.ctrlboard` | schéma a súčiastky odložené pod prázdnym obrysom dosky 100 × 70 mm, 4 vrstvy |
| `rtl8367rb-5port-schema.svg` | obrázok schémy |
| `rtl8367rb-5port-bom.csv` | kusovník |

Kreslí ju skript `tools/realtek/rtl8367_switch_example.py` cez MCP server ctrlBOARD:

    python3 tools/realtek/rtl8367_switch_example.py build/qt/cli/ctrlboard-cli

## Zapojenie (podľa katalógového listu RTL8367RB, tab. 3, 8, 11, 37, 43, 50)

- **Porty:** 5 × WE 7499110124 (RJ45 s gigabitovými magnetikami a dvomi LED). Štyri páry každého portu idú
  priamo na PHY (100 Ω zakončenie je v čipe), stredné odbočky cez 100 nF na GND, tienenie cez 1 nF / 2 kV
  a 1 MΩ na GND.
- **Hodiny:** kryštál 25 MHz (12 pF) s 2 × 18 pF; MDIREF 2,49 kΩ 1 % na GND.
- **Riadenie:** MDC/MDIO (MII management) a prerušenie do hornej dosky. DIS_SPIS hore, SMI_SEL dole;
  bez EEPROM a 8051 (DISAUTOLOAD a DIS_8051 hore); PHY zapnuté (EN_PHY hore); detekcia slučky zapnutá
  (DIS_LPD dole). Vývod 40 cez 1 kΩ, P1LED0 a P3LED0 cez 4,7 kΩ na GND.
- **LED:** zelená na LED1, žltá na LED2 každého portu; tieto vývody sú vytiahnuté hore, takže spínajú do
  nuly (tab. 7); 470 Ω z +3V3 na anódu.
- **Napájanie:** +5 V z hornej dosky; SY8089 na +3V3 (AVDDH cez feritovú perlu, DVDDIO), AP3441 na +1V0
  (do 0,83 A: DVDDL; AVDDL a PLLVDDL cez perly). Pri každom napájacom vývode 100 nF, na každej vetve 10 µF.
- **Reset:** RC 10 kΩ / 4,7 µF (47 ms, katalóg žiada aspoň 10 ms po ustálení napätí) a zároveň z hornej
  dosky cez J6 (otvorený kolektor z ESP32-C6).

J6: 1–2 +5V, 3–4 GND, 5 MDC, 6 MDIO, 7 nRESET, 8 INT.

Rozmiestnenie a spoje na doske ešte nie sú: súčiastky sú odložené pod obrysom.
