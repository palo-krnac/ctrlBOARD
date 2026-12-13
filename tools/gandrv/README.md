# fab_GaN_DRV – budiče tranzistorov GaN

`gandrv_library.py` kreslí puzdrá (KiCad .kicad_mod, prevedie ich `ctrlboard-cli convert-kicad`), jednoduché 3D modely
(cez `tools/ipm/gen3d`, cesta v `EPC_GEN3D`) a značky budičov:

    EPC_GEN3D=/cesta/gen3d python3 tools/gandrv/gandrv_library.py build/dev/cli/ctrlboard-cli

| Súčiastka | Výrobca | Puzdro | Zdroj rozmerov |
|---|---|---|---|
| LMG1210 | Texas Instruments | WQFN-19 4 × 3 mm (RVR0019A) | SNOSD12D, str. 23–25 (plôšky, šablóna 83 % na tepelných plôškach) |
| NCP51810 | onsemi | QFN15 4 × 4 mm (case 485FN) | 98AON81104G, odporúčané plôšky |
| STDRIVEG600 | STMicroelectronics | SO-16 3,9 × 9,9 mm | DS13548 Rev 1, str. 21 |

Značky sú nakreslené podľa blokových schém z katalógových listov (`tools/epc/block_diagrams.py`, spoločné s uP1966E a EPC33110 vo `fab_EPC`).

uP1966E (uPI, predáva EPC) je v `fab_EPC`. uP1969 chýba – katalógový list uPI sa dá stiahnuť len cez formulár.

Model SPICE LMG1210 (TI SNOM677, `models/LMG1210_TRANS.lib`) je v súčiastke (`spice_lib`, `spice_model`, `spice_pins`,
`spice_dialect` pspice). Overené v ngspice na netliste z programu: režim PWM, VIN 12 V → VDD 5,0 V, LO a HO 5 V striedavo.
Model spája HS_DAP, LS_DAP a NC_0..2 so zemou cez 1 mΩ, preto majú v netliste vlastné uzly (inak by skratovali spínaný HS);
HS_3 je na vývode 9. Pri prudko spínanom HS (48 V za 2–10 ns, ideálne zdroje) sa model TI v ngspice zasekne
(„timestep too small“) – treba reálnejšie zapojenie (kondenzátor bootstrapu, odpory v hradle).
