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
    // Parts that stand across the edge of the board - a connector that reaches over it - are left where
    // they are, and the others keep out of their room.
    std::vector<std::string> atEdge;
};
PlaceResult autoPlace(Board& board, const PlaceOptions& options = {});

// A panel: the board repeated in columns and rows on one piece of material, to be parted along
// V-cuts after assembly. Only a board with a rectangular outline can be parted so. `rail` adds a
// strip along the bottom and the top for the machines to hold; `gap` leaves a waste strip between
// the boards. The V-cut lines are drawn on the layer Dwgs.User. The copies keep their references;
// the nets of every copy but the first get "#2", "#3"... after their names, so the copies are not
// taken for one circuit. The panel has no schematic: it is made for the manufacturing files.
struct PanelOptions {
    int columns = 2, rows = 2;
    Coord gap = 0;
    Coord rail = fromMm(5);
    // In the rails, for the assembly line: three marks for the cameras (a copper dot of 1 mm in a mask
    // opening of 2 mm) in three corners - on the back too when the board has parts there - and four holes
    // without copper for the pins that hold the panel. 0 = no holes. Both need rails wide enough.
    bool fiducials = false;
    Coord toolingHole = 0;
};
struct PanelResult {
    bool done = false;
    std::string reason;       // why not
    Coord width = 0, height = 0;
    int boards = 0;
};
PanelResult makePanel(const Board& board, const PanelOptions& options, Board& panel);

// Moves the texts of the footprints on the silkscreen (reference, value) that are printed over a pad
// to the nearest place beside it where they are clear of every pad of their side and on the board.
// Texts that are clear stay. Returns how many were moved; `stuck` counts those with no free place near.
int tidySilkTexts(Board& board, int* stuck = nullptr);

} // namespace ctrlboard::core
