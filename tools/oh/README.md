# Libraries oh_* – parts of the open projects in examples/

`oh_libraries.py` takes the boards of the examples (`examples/stmbl`, `examples/drony`) and the original KiCad projects and
writes to `libraries/ctrlLIBRARY/oh_*.ctrllib` the footprints and symbols that other libraries of ctrlEDA do not have:

    KICAD_FOOTPRINTS=<kicad-footprints> python3 tools/oh/oh_libraries.py build/dev/cli/ctrleda-cli <sources> examples [model cache]

`<sources>` is a folder with clones of the projects (`stmbl/src` = rene-dev/stmbl, `stmbl/fork` = jstjst/stmbl,
`drone/OpenESC_20X20`, `drone/OpenESC-30x30`, `drone/OpenFC-Lite`, `drone/bldc-hardware`, `drone/HadesFCS`).

- **Footprints** come from the `.pretty` folders of the projects, otherwise from the `.kicad_pcb` board (turned back to 0°, a
  part of the bottom side flipped to the top).
- **Symbols** come from the schematics of the converted boards (without power symbols).
- **3D models**: the STEP files of the projects, otherwise original models of KiCad 10 (kicad-packages3D 10.0.0 – mirror
  github.com/deepin-community/kicad-packages3d, officially on GitLab) by the name of the footprint or model, older names too
  (`C_0805` → `C_0805_2012Metric`, `_Pitch` → `_P`, table `SAME_AS`). The list of files is `kicad-packages3D-files.txt`
  (`git ls-tree`); models are fetched once into the cache.
- A footprint under a name of the project's own (such as `SOT95P280X145-5N`, `c_tant_B`, `b4b-ph-kl`) gets the model of the
  standard KiCad footprint with the same pads (`kicad_match.py`): the same number of pads (or one more, such as SOIC-8 for
  SOIC-7), every pad of the same number within 0.25 mm after a turn by a multiple of 90° and a shift, the same kind (SMD/THT)
  and a similar size; only footprints of the family given by the name are searched (table `FAMILIES` – LED, crystal, inductor,
  SOIC, SOT-23, JST PH/SH, terminal blocks...). The model is moved and turned as it sits on the standard footprint. This needs
  a clone of the KiCad 10 footprints (`KICAD_FOOTPRINTS`, for example github.com/deepin-community/kicad-footprints).
- Placeholder blocks are not made: where there is no original model, the footprint stays without one.

Every part has the fields `source` and `license` of the original project.
