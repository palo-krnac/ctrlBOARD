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
// stood around. A part on supply nets only (a decoupling capacitor) goes to a supply pin of a chip that has
// both its nets, one to a pin as far as they go. Then parts are moved, turned (when they may be) and
// exchanged for as long as the connections grow shorter or cross less. It is a start to work on by hand,
// not a finished layout.
struct PlaceOptions {
    Coord channel = fromMm(0.6);   // free room kept between the rooms of two parts
    Coord grid = fromMm(0.5);      // the places tried lie on this grid
    bool onlyOutside = true;       // only parts that stand outside the board outline (new, parked parts)
    bool rotate = false;           // a part may be turned by 90 degrees when it then stands nearer to what it is wired to
    bool tighten = true;           // when not all find room, once more with a narrower channel, down to the gap between courtyards
    bool improve = true;           // move, turn and exchange the placed parts for shorter connections that cross less
    bool bothSides = false;        // a surface-mount part with no room on its side goes to the other side
};
struct PlaceResult {
    int placed = 0;
    int turned = 0;   // of those, turned by 90 degrees
    int flipped = 0;  // of those, put on the other side
    Coord channel = 0;        // the room between parts in the end: narrower than asked when the board is tight
    double wiresMm = 0;       // the straight connections between the pins, supply nets left out
    int crossings = 0;        // how often two of them cross
    std::vector<std::string> noRoom;  // references of parts the board has no room for; they stay where they were
    // Parts that stand across the edge of the board - a connector that reaches over it - are left where
    // they are, and the others keep out of their room.
    std::vector<std::string> atEdge;
};
PlaceResult autoPlace(Board& board, const PlaceOptions& options = {});

// A panel: the board repeated in columns and rows on one piece of material, to be parted along
// V-cuts or broken off tabs after assembly. V-cuts need a rectangular board; a board of another shape hangs on tabs
// across a slot milled along its outline (see Parting::Tabs). `rail` adds a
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
    // How the boards are parted. V-cuts: the boards lie side by side (or `gap` apart) and are scored.
    // Tabs: a slot `gap` wide (1 mm at least, 2 mm usual) is milled round every board, the rails go round
    // the whole panel as a frame, and each board hangs on tabs across the slot. Every tab has a row of
    // holes without copper ("mouse bites") along each board edge it joins, the centres of the holes on the
    // edge, where it snaps off. The tabs are spread evenly and each moved along its edge as little as it
// takes for its holes to keep the hole clearance of the rules from the copper of the board. The slots
// are cut-outs of the panel; the holes are footprints MB1, MB2...
    enum class Parting { VCut, Tabs };
    Parting parting = Parting::VCut;
    Coord tabWidth = fromMm(5);
    int tabsPerEdge = 0;                 // 0 = one for every 60 mm of edge begun, as many as fit
    Coord biteDrill = fromMm(0.5);
    Coord biteSpacing = fromMm(0.75);    // centre to centre
};
struct PanelResult {
    bool done = false;
    std::string reason;       // why not
    Coord width = 0, height = 0;
    int boards = 0;
    int tabs = 0, bites = 0;  // with tabs: how many tabs and holes
    // Tab places (one for each edge, not for each copy) where no place along the edge kept the holes clear
    // of the copper of the board; the rule check will name the pads.
    int tabsOnCopper = 0;
    // Tabs made narrower than asked (fewer holes) to keep their holes clear of the copper.
    int narrowTabs = 0;
};
PanelResult makePanel(const Board& board, const PanelOptions& options, Board& panel);

// Moves the texts of the footprints on the silkscreen (reference, value) that are printed over a pad,
// over another text or across a drawing of the silkscreen (an outline of a part, a line, an arc, a
// circle, a polygon - of any footprint or of the board) to the nearest place beside it where they are
// clear of every pad of their side, of the other texts and of those drawings, and on the board.
// Texts that are clear stay. Returns how many were moved; `stuck` counts those with no free place near.
int tidySilkTexts(Board& board, int* stuck = nullptr);

} // namespace ctrlboard::core
