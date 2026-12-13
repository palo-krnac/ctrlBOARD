# Knižnica IPM (`libraries/ctrlLIBRARY/fab_IPM`)

`ipm_library.py` vyrobí knižnicu výkonových modulov IPM: puzdrá, symboly (každý typ zvlášť) a 3D modely.

```
tools/ipm/ipm_library.py build/qt/cli/ctrlboard-cli <priečinok so STEP modelmi>
```

Program ctrlboard-cli musí byť zostavený s Open CASCADE. STEP modely sa do repozitára nedávajú, stiahnu sa od výrobcu:

| Výrobca | Puzdro | Model | Typy |
| --- | --- | --- | --- |
| Fuji Electric | P633A | `6MBP15XSD060-50_P633A_3D-CAD_outline.stp` | 6MBP15/20/30/35XSD060-50, …XSF060-50 |
| Fuji Electric | P633C | `6MBP15XSJ065-50_P633C_3D-CAD_outline.STEP` | 6MBP15/20/30/35XSJ065-50, …XSK065-50 |
| Fuji Electric | P641 | `6MBP20XRVF065-50_P641_3D-CAD_outline.step` | 6MBP20/30/40XRVF065-50 |
| Fuji Electric | P642 | `6MBP50XTA065-50_P642_3D-CAD_outline.stp` | 6MBP50/75XTA065-50, …XTC065-50 |
| Mitsubishi Electric | Large DIPIPM | `PSS75SA2FT.stp` | PSS50/75SA2F6, PSS05–75SA2FT, PS21A79, PS21A7A, PS22A72–79 |
| Mitsubishi Electric | Super Mini DIPIPM | `PSS15S92F6-AG.stp` | PSS05–35S92E6/F6, PSS15–40S93E6/F6, PSF15/25S92F6 |
| Mitsubishi Electric | SLIMDIP | `SLIMDIP-NORMAL.stp` | SLIMDIP-S/M/L/W/X/Z, PSF15SG1G6, PSH15SG1G6 |
| Mitsubishi Electric | Compact DIPIPM | `Compact-DIPIPM.stp` | PSS30/50SF1F6 |
| Mitsubishi Electric | Mini DIPIPM TYPE-B | `PSS20S71F6.stp` | PSS20–50S71F6, PSS20–50S73F6, PSS05/10S72FT, PSS05–25S73FT |
| Mitsubishi Electric | DIPIPM+ | `DIPIPM+.stp` | PSS50MC1F6, PSS50NC1F6, PSS05–35MC1FT, PSS05–35NC1FT |
| Mitsubishi Electric | Large DIPIPM+ | `Large-DIPIPM+.stp` | PSS35/50/75/100NE1CT |

Modely Fuji: stránka typu na products.fujielectric.com → CAD data → Product outline (3D-CAD).
Modely Mitsubishi: balíky knižníc typov (`LIB_<typ>.zip`, priečinok `3D`) a modely puzdier zo stránky Mitsubishi (Design Support). Mitsubishi dovoľuje ich ďalšie šírenie len so svojím súhlasom; autor ho pre túto knižnicu má. Puzdro s `model_shared=False` dostane model len pri `--private`.

Typy bez puzdra skript do knižnice nedá; `IPM_PREVIEW=1` ich vyrobí aj bez puzdra, aby sa dali pozrieť symboly.

## Ako sú puzdrá urobené

- Miesta vývodov sú odmerané na špičkách vývodov v STEP modeloch výrobcu a porovnané s jeho výkresom puzdra. Pri zostavení sa overilo, že každá plôška je pod špičkou vývodu modelu.
- Čísla a názvy vývodov sú z katalógových listov a aplikačných manuálov (P633A: MT6M08855, P633C: MT6M16945, P641: katalógový list 6MBP20XRVF065-50, P642: MT6M15234).
- Puzdro je kreslené pri pohľade zhora s modulom na vrchnej strane (vývody dole cez dosku, chladič hore). Modul pod doskou s chladičom dole sa položí na spodnú stranu.
- Otvory: vývody 0,6 × 0,4 mm → vŕtanie 1,0 mm; P641 riadiace 0,4 × 0,4 → 0,8 mm; P642 riadiace → 1,2 mm, výkonové 1,6 × 0,7 → 2,1 mm. Odporúčané otvory Fuji (MT6M16534) z textu nebolo možné prečítať – pred výrobou porovnaj.
- Mitsubishi Large DIPIPM: otvory podľa katalógového listu (obr. 9): riadiace Ø 1,35 mm, výkonové podlhovasté 2,85 × 1,35 mm.
- Mitsubishi Super Mini a Compact: modely nemajú doraz vývodov, modul je posadený tak, že vývody idú 3,5 mm pod povrch dosky – pred výrobou porovnaj s výkresom. Vývod 1 (UP) je vpravo, čísla idú doľava; vynechané čísla (2, 5, 8, 11, 17, 20) sú odstrihnuté vývody vnútri dvojíc, nie medzery.
- Moduly s usmerňovačom a brzdou majú symbol z viacerých blokov (meniče, usmerňovač, brzda).
- Montážne otvory modulu sú na vrstve F.Fab (kružnice), do dosky sa nevŕtajú.

## Silan

Katalógové listy Silan (aj s tabuľkou vývodov a výkresom puzdra) sú na silan.com.cn po overení e-mailom; zoznam typov, puzdier a odkazov je v `silan_parts.tsv`.

- DIP-29A je puzdro Mitsubishi Mini DIPIPM TYPE-B (čísla 1–29 bez medzier), SDIP-26A/C/D je SLIMDIP – použijú sa ich puzdrá aj modely.
- Ostatné puzdrá (DIP-24HL, DIP-27H, DIP-25B/E, DIP-23E, SOP-23H, DIP-2VA/B/C, SOP-2V, SOP-30A, SOP-37H, DIP-Q25A, DIP-U33A, DIP-T46A) sú nakreslené podľa výkresov Silan; rozostupy DIP-Q25A, DIP-U33A, DIP-T46A a SOP-37H sú odmerané z obrázka výkresu (kóty tam nie sú pre každý vývod).
- Varianty vývodov jedného puzdra majú vlastnú tabuľku (`Silan_DIP-27H_VTS/CFOD/VTH`, `Silan_DIP-23E_VTH/NC`, `Silan_DIP-2VC_NU/NC`, `Silan_SOP-37H_DAS/DBSA1`); stĺpec `package` v `silan_parts.tsv` určuje tabuľku, puzdro z nej vyplýva.
- 3D model týchto puzdier vyrobí `gen3d` (jednoduché telo a vývody z rozmerov výkresu, pri SOP vývody do strany):

```
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/ipm/gen3d.cpp -o tools/ipm/gen3d -lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKPrim -lTKTopAlgo -lTKBRep -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF
```

Skript ho spustí sám (alebo cesta v `IPM_GEN3D`) a modely zapíše do priečinka s modelmi.
