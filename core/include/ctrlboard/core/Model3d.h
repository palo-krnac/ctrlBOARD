#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

// The board as a solid thing: bodies of the components, mechanical parts
// around it, dimensions between them and the check that nothing collides.
// Everything here is in millimetres; z = 0 is the bottom face of the board.

namespace ctrlboard::core {

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

// A block turned around the vertical axis.
struct Box3 {
    Vec3 centre;
    Vec3 half;            // half of its size along its own axes
    double rotation = 0;  // degrees
};

struct Bounds3 {
    Vec3 min, max;
};

// The room the 3D model of a placed component takes, as a block. False when
// the component has no model.
bool bodyBox(const Board& board, const Footprint& footprint, Box3& box);
// A point of the model of a placed component (footprint frame, mm) on the board.
Vec3 modelPoint(const Board& board, const Footprint& footprint, Vec3 local);
// A point of a neighbour in the same enclosure - in its own frame: mm from the middle of its enclosure, z = 0 the
// top of it - on this board.
Vec3 neighbourPoint(const Board& board, const Footprint& enclosure, const EnclosurePlace& place, Vec3 local);

// The blocks a Box part is made of: one, or a floor and four walls.
std::vector<Box3> partBoxes(const MechPart& part);
// A point of a part (in the part's own frame, mm) as a point of the board.
Vec3 partPoint(const MechPart& part, Vec3 local);

// The opening a placed component needs in an enclosure: through the wall its body is nearest to, as wide
// and as high as the body of its 3D model with `spare` of room on every side. False when the component
// has no 3D model (its height is not known then) or the part is no enclosure.
bool openingFor(const Board& board, const MechPart& enclosure, const Footprint& footprint, Coord spare, MechPart::Opening& opening);
// The enclosure (a Box with walls) a part is inside: the one whose inside holds the middle of the body of
// its 3D model, or of its footprint without a model; with none holding it, the first enclosure; -1 if none.
int enclosureOf(const Board& board, const Footprint& footprint);

Bounds3 partBounds(const MechPart& part);
Bounds3 boardBounds(const Board& board);
Bounds3 boxBounds(const Box3& box);

// The room the thing at one end of a dimension takes (its outside). Throws
// std::runtime_error when the thing does not exist.
Bounds3 anchorBounds(const Board& board, const DimAnchor& anchor);
// Position of one end of a dimension along an axis, in mm.
// Throws std::runtime_error when the thing does not exist.
double anchorPosition(const Board& board, const DimAnchor& anchor, char axis);
// What the dimension shows: position of `to` minus position of `from`, in mm.
double measure(const Board& board, const Dimension& dimension);
// Moves the thing at the `to` end (or the one at `from` when `to` is the
// board) so the dimension shows `mm`. Throws when nothing can move.
void setDimension(Board& board, const Dimension& dimension, double mm);

// The dimension two clicks ask for: from the thing clicked first to the one
// clicked second. It runs along X or Y, whichever the two clicked points
// are farther apart in, or along Z when `height` is set. At each thing it
// takes the edge nearest to where it was clicked: its low side, its middle
// or its high side, for an enclosure also the inside of a wall. The name of
// the dimension is left empty. Throws when a thing does not exist.
Dimension dimensionBetween(const Board& board, DimAnchor first, Vec3 firstClick, DimAnchor second, Vec3 secondClick,
                           bool height = false);

// Removes the dimensions whose footprint or part is gone.
void dropBrokenDimensions(Board& board);

// Two things that take the same room.
struct Collision {
    std::string first;   // "U1", "board" or the name of a mechanical part
    std::string second;
    Vec3 at;
};
std::vector<Collision> findCollisions(const Board& board);

// A tray around the board: `gap` between the board edge and the inside of
// the walls, the board resting `standoff` above the floor.
MechPart makeEnclosure(const Board& board, const std::string& name, Coord gap, Coord wall, Coord height,
                       Coord standoff);

}  // namespace ctrlboard::core
