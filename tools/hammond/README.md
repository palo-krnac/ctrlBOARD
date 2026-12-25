# Krabičky Hammond 1551V

`hammond_library.py` vyrobí knižnicu `libraries/ctrlLIBRARY/fab_HAMMOND` a `enclosure3d.cpp` jej 3D modely:

```
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/hammond/enclosure3d.cpp -o enclosure3d -lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKOffset -lTKFillet -lTKBO -lTKBool -lTKPrim -lTKShHealing -lTKTopAlgo -lTKBRep -lTKGeomAlgo -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF
python3 tools/hammond/hammond_library.py build/dev/cli/ctrlboard-cli ./enclosure3d
```

Rozmery sú z výkresov na hammfg.com (`files/parts/pdf/1551V1BK.pdf` a ďalšie, REV 31.08.2023). Čo na výkrese nie je okótované, je odmerané z jeho obrázka a v skripte označené „measured“: zaoblenie rohov V1 a V2, zaoblenie dosky V4, malé rohy výrezov, sklon stien, dierka v stĺpiku. Diera na skrutku 2,5 mm je okótovaná len pri okrúhlych typoch; hranaté majú tú istú skrutku, preto ju majú tiež.

Model je zjednodušený: bez západiek, zámku po obvode a nápisov. Stojí okolo dosky hrubej 1,6 mm. Nad ňou ostáva 9,7 mm, pod ňou 4 mm.

Na webe uvádza Hammond pre 1551V3 dosku 54 x 52,9 mm, výkres má 54 x 54 mm. Knižnica sa drží výkresu.
