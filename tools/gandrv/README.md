# fab_GaN_DRV – GaN transistor drivers

`gandrv_library.py` draws the footprints (KiCad .kicad_mod, converted by `ctrleda-cli convert-kicad`), simple 3D models (through
`tools/ipm/gen3d`, its path in `EPC_GEN3D`) and the symbols of the drivers:

    EPC_GEN3D=/path/gen3d python3 tools/gandrv/gandrv_library.py build/dev/cli/ctrleda-cli

| Part | Manufacturer | Package | Source of the dimensions |
|---|---|---|---|
| LMG1210 | Texas Instruments | WQFN-19 4 × 3 mm (RVR0019A) | SNOSD12D, pages 23–25 (pads, stencil 83 % on the thermal pads) |
| NCP51810 | onsemi | QFN15 4 × 4 mm (case 485FN) | 98AON81104G, recommended pads |
| STDRIVEG600 | STMicroelectronics | SO-16 3.9 × 9.9 mm | DS13548 Rev 1, page 21 |

The symbols are drawn after the block diagrams of the datasheets (`tools/epc/block_diagrams.py`, shared with uP1966E and
EPC33110 in `fab_EPC`).

uP1966E (uPI, sold by EPC) is in `fab_EPC`. uP1969 is missing: the uPI datasheet can be downloaded only through a form.

The SPICE model of the LMG1210 (TI SNOM677, `models/LMG1210_TRANS.lib`) is in the part (`spice_lib`, `spice_model`, `spice_pins`,
`spice_dialect` pspice). Checked in ngspice on a netlist from the program: PWM mode, VIN 12 V → VDD 5.0 V, LO and HO 5 V in turn.
The model joins HS_DAP, LS_DAP and NC_0..2 to ground through 1 mΩ, so they have their own nodes in the netlist (otherwise they
would short the switched HS); HS_3 is on pin 9. With HS switched hard (48 V in 2–10 ns, ideal sources) the TI model gets stuck in
ngspice ("timestep too small"); a more realistic circuit is needed (bootstrap capacitor, gate resistors).
