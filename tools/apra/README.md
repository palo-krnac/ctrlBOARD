# Krabičky apra Rail DB

`rail_library.py` vyrobí knižnicu `libraries/Enclosures/apra_Rail_DB` a `rail3d.cpp` jej 3D modely:

```
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/apra/rail3d.cpp -o rail3d -lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKFillet -lTKBO -lTKBool -lTKPrim -lTKShHealing -lTKTopAlgo -lTKBRep -lTKGeomAlgo -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF
python3 tools/apra/rail_library.py build/dev/cli/ctrlboard-cli ./rail3d
```

Z katalógu (Enclosure system apra Rail, vydanie 15, strany 36 až 38) sú: šírky, výška 90 mm, hĺbka 58 mm, rozmery dosiek PCB1 až PCB6, objednávacie čísla, čelné panely, farby a dómiky 2,7 x 8 mm.

Katalóg neuvádza:

- **hĺbky dosiek** (`origin` v `places()`): sú odmerané z obrázka polôh, neistota asi 2 mm. PCB1 vychádza z dna 2 mm a dómikov 8 mm.
- **polohy dómikov**: doska PCB1 preto nemá diery na skrutky.
- **profil krytu**: schody 63 a 45 mm vyplývajú z dosiek, ktoré sa doň musia zmestiť. Model je zjednodušený, bez príchytiek na lištu a držiakov dosiek.

Originálny STEP ponúka TraceParts po prihlásení (apra norm, apra Rail DB). S ním sa dajú hĺbky a model spresniť.
