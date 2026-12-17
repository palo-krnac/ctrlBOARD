#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

// A solid as coloured triangles: the 3D model of a component, read from a
// STEP file. Millimetres, in the frame of the footprint: X to the right, Y
// up as on the board, Z away from the board, z = 0 on the board surface.
struct Mesh3 {
    std::vector<float> vertices;         // nine numbers per triangle
    std::vector<std::uint32_t> colours;  // 0xrrggbb for each triangle
    float min[3] = {0, 0, 0};            // the room the model takes
    float max[3] = {0, 0, 0};
    std::string source;                  // name of the file it was read from
    // The direction the surface faces at each corner (nine numbers per triangle, unit length): along a
    // curved surface the corners shared by triangles that meet at a small angle (under 40°) face the same
    // way, so a cylinder is lit as round, not as a row of flat strips; at sharp edges each face keeps its own.
    // Filled by finishMesh(); empty means flat triangles.
    std::vector<float> normals;

    std::size_t triangles() const { return vertices.size() / 9; }
};
// Works out `min` and `max` and gives every triangle a colour.
std::shared_ptr<const Mesh3> finishMesh(Mesh3 mesh);

// How a model is put on its footprint, as KiCad writes it: scaled, turned around X, then Y, then Z
// (degrees), then moved (millimetres).
struct ModelPlacement {
    double offset[3] = {0, 0, 0};
    double rotate[3] = {0, 0, 0};
    double scale[3] = {1, 1, 1};

    bool identity() const {
        for (int i = 0; i < 3; ++i) {
            if (offset[i] != 0 || rotate[i] != 0 || scale[i] != 1) return false;
        }
        return true;
    }
    bool operator==(const ModelPlacement&) const = default;
};
// The model put on the footprint so, and a placed model as it was before: the second undoes the first
// (a scale of zero is taken as a thousandth, so nothing is divided by zero).
std::shared_ptr<const Mesh3> placedMesh(const Mesh3& mesh, const ModelPlacement& placement);
std::shared_ptr<const Mesh3> unplacedMesh(const Mesh3& mesh, const ModelPlacement& placement);
// The model mirrored left to right (x to -x, its triangles kept facing out) when `mirrored`, then turned
// about z by `turn` degrees as a footprint turns: to lie on a copy of its footprint whose pads padFit()
// found mirrored and turned so.
std::shared_ptr<const Mesh3> fittedMesh(const Mesh3& mesh, int turn, bool mirrored);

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
    // An enclosure (Box with walls) may be closed by a lid as thick as its walls, lying on top of them,
    // and have openings cut through a wall or the lid: for a connector, a display, a cable.
    bool lid = false;
    struct Opening {
        std::string side = "near";  // "left", "right", "near", "far" (the walls, seen from above) or "lid"
        Coord along = 0;            // middle of the opening along the wall, from the middle of the wall (lid: along X)
        Coord up = 0;               // its middle above the base of the part (lid: along Y from the middle)
        Coord width = 0, height = 0;
        // Round: a circle (an ellipse when width and height differ) inside width × height, for a jack, an
        // LED, a round button. The wall keeps it as thin stair steps all round the outside of the circle
        // (a step at most 0.25 mm high), so the 3D view, the STEP file and the collisions all show it.
        bool round = false;
        bool operator==(const Opening&) const = default;
    };
    std::vector<Opening> openings;
    // Mesh only: nine numbers per triangle (three corners, x y z), in mm.
    // Shared, so the undo history does not copy it.
    std::shared_ptr<const std::vector<float>> mesh;
    // Mesh only: a colour for each triangle, when the file had colours (STEP).
    std::shared_ptr<const std::vector<std::uint32_t>> meshColours;
    std::string colour = "#8d99a8";
    double opacity = 1.0;  // 1 = solid, less = the board shows through
};

// One end of a dimension.
struct DimAnchor {
    enum class Kind { Board, Footprint, Part, Pad };
    Kind kind = Kind::Board;
    // Reference of the footprint, name of the part, or reference and pad with a dot between ("J1.3").
    std::string name;
    // "centre", "min", "max" along the axis of the dimension; for a hollow
    // part also "inner_min" and "inner_max" (the inside of its walls); for a pad
    // with a hole also "hole_min" and "hole_max" (the edges of the hole).
    // A pad's min and max are the edges of its copper; up, its copper face.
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
