# Krabičky apra Rail DB

`rail_library.py` vyrobí knižnicu `libraries/Enclosures/apra_Rail_DB`. 3D modely sú originály apra-norm, `original3d.cpp` ich len otočí, zafarbí a prečíta z nich miery:

```
L="-lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKFillet -lTKBO -lTKBool -lTKPrim -lTKShHealing -lTKTopAlgo -lTKBRep -lTKGeomAlgo -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF"
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/apra/original3d.cpp -o original3d $L
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/apra/rail3d.cpp -o rail3d $L
python3 tools/apra/rail_library.py build/dev/cli/ctrlboard-cli ./original3d ./rail3d <priečinok s originálmi>
```

Originály v repozitári nie sú. Ponúka ich TraceParts po prihlásení (apra norm, apra Rail DB, STEP AP214); v priečinku sa hľadajú ako `449-xxx-xx.stp` alebo `.step`, aj v podpriečinkoch. Typ, ktorého originál tam nie je, dostane zjednodušený model z `rail3d.cpp`, povie to jeho pole `license` aj `Design note` a skript ho na konci vypíše.

Z katalógu (Enclosure system apra Rail, vydanie 15, strany 36 až 38) sú: šírky, výška 90 mm, hĺbka 58 mm, rozmery dosiek PCB1 až PCB6, objednávacie čísla, čelné panely, farby a dómiky 2,7 x 8 mm.

Z originálov, lebo katalóg to neuvádza (od chrbta krabičky):

- **PCB1** leží na dómikoch vysokých 10 mm. Dómiky sú dva, po uhlopriečke, pri 12 moduloch štyri; dieru v doske majú 3,2 mm.
- **PCB2, PCB3, PCB4** idú do drážok držiakov. Drážky sú vysoké 2 mm a ich dno je na 25,7, 28,5, 31,3, 42,7, 45,5 a 48,3 mm. PCB2 je v prvej, PCB3 v druhej a štvrtej, PCB4 v poslednej: vyššie by PCB3 narazila do schodu krytu.
- **PCB5** stojí v drážkach na -11, 0 a 11 mm od stredu.
- **PCB6** stojí medzi stenou a rebrami krytu, na mieste držiakov. Tie sú v modeli stále.

Skript skontroluje, že drážky sú vo všetkých origináloch rovnaké a dómiky rovnaké v každej šírke. Že sa každá doska na svoje miesto zmestí, skúša `tests/test_shape.cpp`.
