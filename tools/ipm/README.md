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

Modely Fuji: stránka typu na products.fujielectric.com → CAD data → Product outline (3D-CAD).

## Ako sú puzdrá urobené

- Miesta vývodov sú odmerané na špičkách vývodov v STEP modeloch výrobcu a porovnané s jeho výkresom puzdra. Pri zostavení sa overilo, že každá plôška je pod špičkou vývodu modelu.
- Čísla a názvy vývodov sú z katalógových listov a aplikačných manuálov (P633A: MT6M08855, P633C: MT6M16945, P641: katalógový list 6MBP20XRVF065-50, P642: MT6M15234).
- Puzdro je kreslené pri pohľade zhora s modulom na vrchnej strane (vývody dole cez dosku, chladič hore). Modul pod doskou s chladičom dole sa položí na spodnú stranu.
- Otvory: vývody 0,6 × 0,4 mm → vŕtanie 1,0 mm; P641 riadiace 0,4 × 0,4 → 0,8 mm; P642 riadiace → 1,2 mm, výkonové 1,6 × 0,7 → 2,1 mm. Odporúčané otvory Fuji (MT6M16534) z textu nebolo možné prečítať – pred výrobou porovnaj.
- Montážne otvory modulu sú na vrstve F.Fab (kružnice), do dosky sa nevŕtajú.
