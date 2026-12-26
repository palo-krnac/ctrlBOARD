# Hammond 1551V enclosures

`hammond_library.py` makes the library `libraries/Enclosures/Hammond_1551V`. The 3D models are the original STEP files of Hammond; `original3d.cpp` only turns them, moves them onto the board and colours them:

```
g++ -O1 -std=c++17 -w -I/usr/include/opencascade tools/hammond/original3d.cpp -o original3d -lTKXDESTEP -lTKSTEP -lTKXCAF -lTKLCAF -lTKCAF -lTKXSBase -lTKTopAlgo -lTKBRep -lTKG3d -lTKGeomBase -lTKMath -lTKernel -lTKCDF
python3 tools/hammond/hammond_library.py build/dev/cli/ctrleda-cli ./original3d <folder with 1551V1BK.zip to 1551V13BK.zip>
```

The ZIP files are downloaded from the page of each type (`hammfg.com/part/1551V1BK`, "Download 3D CAD"). They belong to Hammond Manufacturing ("All rights reserved"), so they are not in the repository; the library carries triangle meshes made from them. Black, grey and white have the same shape.

The board shape and the holes come from the drawings (`files/parts/pdf/1551V1BK.pdf` and others, REV 31.08.2023). What has no dimension on the drawing is measured from its picture and marked "measured" in the script. The 2.5 mm screw hole has a dimension on the round types only; the square ones use the same screw, so they have it too.

Checked on the original models: a board 1.6 mm thick on the standoffs touches neither the base nor the cover, and the standoffs are exactly below the holes.

The model stands around a board 1.6 mm thick. 9.7 mm are left above it, 4 mm below.

On the web Hammond gives a board of 54 x 52.9 mm for the 1551V3, the drawing has 54 x 54 mm. The library follows the drawing.
