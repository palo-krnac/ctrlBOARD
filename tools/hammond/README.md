# Krabičky Hammond 1551V

`hammond_library.py` vyrobí knižnicu `libraries/Enclosures/Hammond_1551V`. 3D modely sú originálne súbory STEP firmy Hammond; `original3d.cpp` ich iba otočí, posunie na dosku a zafarbí:

```
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/hammond/original3d.cpp -o original3d -lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKTopAlgo -lTKBRep -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF
python3 tools/hammond/hammond_library.py build/dev/cli/ctrlboard-cli ./original3d <priečinok so súbormi 1551V1BK.zip až 1551V13BK.zip>
```

Súbory ZIP sa sťahujú zo stránky každého typu (`hammfg.com/part/1551V1BK`, „Download 3D CAD“). Patria firme Hammond Manufacturing („All rights reserved“), preto v repozitári nie sú; knižnica nesie z nich vyrobené siete trojuholníkov. Čierna, sivá a biela majú ten istý tvar.

Tvar dosky a diery sú z výkresov (`files/parts/pdf/1551V1BK.pdf` a ďalšie, REV 31.08.2023). Čo na výkrese nie je okótované, je odmerané z jeho obrázka a v skripte označené „measured“. Diera na skrutku 2,5 mm je okótovaná len pri okrúhlych typoch; hranaté majú tú istú skrutku, preto ju majú tiež.

Overené na originálnych modeloch: doska hrubá 1,6 mm na stĺpikoch nikde nezasahuje do základne ani do krytu a stĺpiky sú presne pod dierami.

Model stojí okolo dosky hrubej 1,6 mm. Nad ňou ostáva 9,7 mm, pod ňou 4 mm.

Na webe uvádza Hammond pre 1551V3 dosku 54 x 52,9 mm, výkres má 54 x 54 mm. Knižnica sa drží výkresu.
