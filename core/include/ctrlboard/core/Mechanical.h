#pragma once

#include <memory>
#include <string>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

// A mechanical part around the board: an enclosure, a heat sink, a display.
// It is seen in the 3D view only and never reaches the manufacturing files.
//
// Heights are measured from the bottom face of the board (z = 0); the top
// face is at Board::thickness.
struct MechPart {
    enum class Kind {
        Box,   // a block; with `wall` set, a tray open at the top (an enclosure)
        Mesh,  // triangles read from an STL file
    };

    std::string name;
    Kind kind = Kind::Box;
    Point position;       // Box: the middle of its base. Mesh: the origin of the file.
    Coord z = 0;          // height of the base (Box) or of the file's origin (Mesh)
    double rotation = 0;  // degrees around the vertical axis, counter-clockwise
    Coord sizeX = 0, sizeY = 0, sizeZ = 0;  // Box only
    Coord wall = 0;                         // Box only; 0 = solid
    // Mesh only: nine numbers per triangle (three corners, x y z), in mm.
    // Shared, so the undo history does not copy it.
    std::shared_ptr<const std::vector<float>> mesh;
    std::string colour = "#8d99a8";
    double opacity = 1.0;  // 1 = solid, less = the board shows through
};

// One end of a dimension.
struct DimAnchor {
    enum class Kind { Board, Footprint, Part };
    Kind kind = Kind::Board;
    std::string name;             // reference of the footprint or name of the part
    // "centre", "min", "max" along the axis of the dimension; for a hollow
    // part also "inner_min" and "inner_max" (the inside of its walls).
    std::string edge = "centre";
};

// A dimension between two things, along one axis. It always shows the real
// distance; giving it a value moves the thing at its `to` end.
struct Dimension {
    std::string name;
    DimAnchor from;
    DimAnchor to;
    char axis = 'x';  // 'x', 'y' or 'z'
};

}  // namespace ctrlboard::core
