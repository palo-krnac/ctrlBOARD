# apra Rail DB enclosures

`rail_library.py` makes the library `libraries/Enclosures/apra_Rail_DB`. The 3D models are the originals of apra-norm; `original3d.cpp` only turns and colours them and reads measures from them:

```
L="-lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKFillet -lTKBO -lTKBool -lTKPrim -lTKShHealing -lTKTopAlgo -lTKBRep -lTKGeomAlgo -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF"
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/apra/original3d.cpp -o original3d $L
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/apra/rail3d.cpp -o rail3d $L
python3 tools/apra/rail_library.py build/dev/cli/ctrleda-cli ./original3d ./rail3d <folder of the originals>
```

The originals are not in the repository. TraceParts offers them after signing in (apra norm, apra Rail DB, STEP AP214); in the folder and below it they are looked for as `449-xxx-xx.stp` or `.step`. A type whose original is not there gets a simplified model from `rail3d.cpp`; its fields `license` and `Design note` say so, and the script lists such types at the end.

From the catalogue (Enclosure system apra Rail, edition 15, pages 36 to 38) come the widths, the height of 90 mm, the depth of 58 mm, the board sizes PCB1 to PCB6, order numbers, front panels, colours and the domes 2.7 x 8 mm.

From the originals, because the catalogue does not give it (measured from the back of the enclosure):

- **PCB1** lies on domes 10 mm high. There are two, on a diagonal; four in the enclosure of 12 modules. Their holes in the board are 3.2 mm.
- **PCB2, PCB3, PCB4** go into the slots of the holders. The slots are 2 mm high, their floors at 25.7, 28.5, 31.3, 42.7, 45.5 and 48.3 mm. PCB2 is in the first, PCB3 in the second and the fourth, PCB4 in the last: any higher, PCB3 would hit the step of the cover.
- **PCB5** stands in the slots at -11, 0 and 11 mm from the middle.
- **PCB6** stands between the wall and the ribs of the cover, instead of the holders, which are always in the model.

The script checks that the slots are the same in all originals and the domes the same in each width. `tests/test_shape.cpp` checks that every board fits its place.
