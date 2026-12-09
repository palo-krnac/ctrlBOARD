#pragma once

#include <vector>

#include "ctrlboard/core/Board.h"

// Putting placed footprints in order: lining them up, spreading them evenly
// and repeating one of them in rows and columns. A locked footprint stays
// where it is in all of them.
namespace ctrlboard::core {

enum class Align { Left, Right, Top, Bottom, CentreX, CentreY };

// The pads of a footprint in board coordinates: the smallest upright box around them.
struct PadBox {
    Coord left = 0, right = 0, bottom = 0, top = 0;
};
PadBox padBounds(const Footprint& footprint);

// Lines the footprints up by the edge of their pads, or by their middles.
// The edge is that of the outermost footprint. Returns how many moved.
int alignFootprints(Board& board, const std::vector<int>& indices, Align align);

// Spreads the footprints so that their middles are evenly apart between the
// two outermost ones, along X or along Y. Returns how many moved.
int distributeFootprints(Board& board, const std::vector<int>& indices, bool horizontal);

// Copies of one footprint in columns and rows, the first place being the
// footprint itself. The copies get the next free references and their pads
// belong to no net. Returns the indices of the new footprints.
std::vector<int> arrayFootprint(Board& board, int index, int columns, int rows, Coord dx, Coord dy);

// Puts footprints on the board by themselves: the largest first, each as near as it can stand to
// the parts it is wired to, none in the room of another, with a channel left between them for
// tracks. Parts keep their side and their rotation; locked parts and parts not named stay and are
// stood around. It is a start to work on by hand, not a finished layout.
struct PlaceOptions {
    Coord channel = fromMm(0.6);   // free room kept between the rooms of two parts
    Coord grid = fromMm(0.5);      // the places tried lie on this grid
    bool onlyOutside = true;       // only parts that stand outside the board outline (new, parked parts)
    bool rotate = false;           // a part may be turned by 90 degrees when it then stands nearer to what it is wired to
    bool bothSides = false;        // a surface-mount part with no room on its side goes to the other side
};
struct PlaceResult {
    int placed = 0;
    int turned = 0;   // of those, turned by 90 degrees
    int flipped = 0;  // of those, put on the other side
    std::vector<std::string> noRoom;  // references of parts the board has no room for; they stay where they were
};
PlaceResult autoPlace(Board& board, const PlaceOptions& options = {});

} // namespace ctrlboard::core
