# fab_ETH_SW – radiče ethernetových prepínačov

`rtl8367_library.py` kreslí puzdro (KiCad .kicad_mod, prevedie ho `ctrlboard-cli convert-kicad`), jednoduchý 3D model
(cez `tools/ipm/gen3d`, cesta v `EPC_GEN3D`) a značku:

    EPC_GEN3D=/cesta/gen3d python3 tools/realtek/rtl8367_library.py build/qt/cli/ctrlboard-cli

| Súčiastka | Výrobca | Puzdro | Zdroj |
|---|---|---|---|
| RTL8367RB-CG | Realtek | LQFP-128 E-PAD 14 × 14 mm, rozstup 0,4 mm, plôška 5,5 × 5,5 mm (GND, vývod 129) | katalógový list RTL8367RB Rev. 1.0 (9. 6. 2011): tabuľka 1 (vývody), kap. 13 (rozmery), tab. 11, 37 |

- Značka má 10 častí: 5 portov PHY (páry MDI), 2 rozširujúce porty (RGMII/MII), LED a konfiguračné vývody,
  systém a správa (kryštál, reset, SPI/SMI, prerušenie, rezervované), napájanie.
- Vývod 118 je v tabuľke 1 PLLGND0 a v tabuľke 13 PLLVDDL0; použitá je tabuľka 1 (vývod 116 je PLLVDDL0). Overiť
  podľa referenčnej schémy Realteku.
- Plôšky vývodov ako LQFP-128_14x14mm_P0.4mm KiCadu (1,525 × 0,25 mm, stred 7,6625 mm od stredu), plôška zospodu
  5,5 mm s 16 priechodmi 0,3 mm, pasta o 0,6 mm menšia dookola.
- Napájanie (tab. 37): AVDDH a DVDDIO 3,3 V; DVDDIO_1 a DVDDIO_2 3,3 V alebo 2,5 V; DVDDL, AVDDL, PLLVDDL 1,0 V.
  Kryštál 25 MHz ±50 ppm; MDIREF 2,49 kΩ 1 % na GND; RTT1, RTT2, ATESTCK0 a RESERVED 35, 37, 38 nezapojené; vývod 40 cez 1 kΩ a P1LED0 (82), P3LED0 (77) cez 4,7 kΩ na GND (tab. 3, 8).
