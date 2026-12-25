#pragma once

// What the readers of DXF and DWG share: curves, blocks and how blocks are taken apart.

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ctrlboard/io/CadDrawing.h"

namespace ctrlboard::io::cad {

using Way = std::function<std::vector<CadPoint>(double)>;

Way line(CadPoint a, CadPoint b);
Way arc(CadPoint centre, double radius, double from, double sweep);
// major: from the centre to the end of the longer axis; ratio: the shorter one to it; angles are its parameters.
Way ellipse(CadPoint centre, CadPoint major, double ratio, double from, double to, bool mirrored);
Way polyline(std::vector<CadPoint> corners, std::vector<double> bulges, bool closed);
// Control points with weights (none = all 1) and knots; without control points a smooth curve through `through`, at its
// ends in the directions `start` and `end` (0, 0 = free).
Way spline(int degree, std::vector<double> knots, std::vector<CadPoint> control, std::vector<double> weights, std::vector<CadPoint> through,
           CadPoint start = {}, CadPoint end = {});
// Drawn in a plane seen from below (extrusion 0, 0, -1): left and right change.
Way mirrored(Way way);

struct Insert {
    std::string block;
    CadPoint at;
    double sx = 1, sy = 1, turn = 0;
    bool mirrored = false;
    int columns = 1, rows = 1;
    double columnGap = 0, rowGap = 0;
};
struct Entity {
    std::string layer;
    bool closed = false;
    Way way;                        // empty: an insert
    Insert insert;
};
struct Block {
    CadPoint base;
    std::vector<Entity> entities;
};
// The entities of the drawing itself with every inserted block in its place.
void place(CadDrawing& drawing, const std::vector<Entity>& entities, const std::map<std::string, Block>& blocks);

double unitOf(int insUnits);        // $INSUNITS -> millimetres, 0 = none

}  // namespace ctrlboard::io::cad
