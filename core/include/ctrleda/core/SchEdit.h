#pragma once

#include <functional>
#include <vector>

#include "ctrleda/core/Board.h"
#include "ctrleda/core/Schematic.h"

namespace ctrleda::core {

// Editing a drawn schematic by hand: what happens to the wires when things
// are moved, and keeping the wires tidy.

// Wires of no length and wires drawn twice go; wires that continue each
// other in a line, or lie over each other, become one. The nets stay as
// they were. Returns true when anything changed.
bool tidyWires(Schematic& schematic);

// The wires after a part of the drawing was moved by `delta`.
//   whole[i]  wire i is moved as it is.
//   anchors   points that moved (pins of the moved parts): a wire end on one
//             of them, or on a wire moved whole, goes along.
//   fixed     points that stay and hold what is on them (pins of the parts
//             that were not moved, net names).
// A wire with one end moved keeps running level or upright: its other end
// slides along the wire it meets there, or a step is put into its middle.
// A wire moved whole away from a fixed point stays joined to it.
// The first wires of the result are the wires given, in order; new ones follow.
std::vector<SchWire> stretchWires(const std::vector<SchWire>& wires, const std::vector<char>& whole, const std::vector<Point>& anchors,
                                  const std::vector<Point>& fixed, Point delta);

// Where the reference and the value of a part are written: the start of the
// base line, or its middle for a power symbol.
struct SymbolTexts {
    Point reference, value;
    bool hasReference = true;  // power symbols show their value only
    bool centred = false;
    bool box = false;          // drawn as a box with pin names
};
SymbolTexts symbolTexts(const SchSymbol& symbol);

// Turns a part a quarter to the left, or mirrors it left to right, about its place. A reference or a value that was
// put somewhere goes round with it and stays readable; the others find their usual place.
void turnPart(SchSymbol& symbol, bool mirror);

// The part `symbol` was turned or mirrored: its pins stood at `before`. The wires, net names and marks on them follow,
// by a way that joins and parts nothing; where there is none the wires stay as they are, as in KiCad.
void followTurnedPins(Schematic& sheet, int symbol, const std::vector<Point>& before);

// Parts, sheet boxes and wires (`whole`) were moved or turned, each point of them to go(point), and the wires on them
// stretched: `was` is the sheet before that. When the stretched wires came to touch and so joined, or parted, what was not before, they are drawn anew round
// everything else and true is returned. Left as they are when a pin was put right on another wire or pin: that joins.
// `anew` draws them anew in any case.
bool keepJoined(Schematic& sheet, const Schematic& was, const std::vector<int>& symbols, const std::vector<int>& boxes, std::vector<char> whole,
                const std::function<Point(Point)>& go, bool anew = false);
// The same after a sheet box got another size and some of its pins another place.
bool keepJoined(Schematic& sheet, const Schematic& was, int box);

// The way a net name runs from its place: 0 right, 90 up, 180 left, 270 down. Its own rotation when it
// has one; else on the end of a pin away from the part, on the end of a wire along it when it is long enough for a plain name and away from it otherwise, on a
// standing wire upwards and on any other place to the right.
int labelDirection(const Schematic& schematic, const SchLabel& label);

// Where a net name is drawn, in nanometres with Y up, for letters `size` tall (the height of a capital).
// A plain name is written beside the wire, above it (or left of a standing one); a global name on a flag
// whose ends show its shape; a hierarchical name after a small sign of its shape. The window, the
// pictures and the PDF draw from this, and a click is found in `low`..`high`.
struct LabelLayout {
    int direction = 0;            // as labelDirection
    std::vector<Point> outline;   // the flag or the sign, closed; empty for a plain name
    Point textCentre;             // the middle of the letters
    Coord capital = 0;            // the height of a capital: the base line is half of it below the middle
    bool upright = false;         // written upwards (turned by 90 degrees)
    Coord textWidth = 0;
    Point low, high;              // the room it all takes
};
LabelLayout labelLayout(const Schematic& schematic, const SchLabel& label, Coord size);

// ---- finding and replacing ------------------------------------------------------
struct SchFindOptions {
    bool references = true, values = true, netNames = true, texts = true;
    bool fields = false;  // the fields of a part (mpn, manufacturer...) and the name of its footprint
    bool matchCase = false;
    bool whole = false;  // the whole text must be the same, not a part of it
};

struct SchFound {
    enum class Kind { Reference, Value, NetName, Text, Field };
    std::vector<int> sheet;  // the boxes to go through from the top sheet
    Kind kind = Kind::Text;
    int index = 0;           // of the part, the net name or the note on that sheet
    std::string text;
    Point at;
};

// Everything on all sheets whose text holds `what`.
std::vector<SchFound> findInSchematic(const Schematic& root, const std::string& what, const SchFindOptions& options = {});

// Puts `with` in place of `what` everywhere it is found; with net names also in the pins of the sheet
// boxes, so a sheet stays joined. Returns the number of texts changed. Parts whose reference was
// changed are told from one another afterwards by the check of the schematic.
// References are only changed to names no other part has; `renamed` gets them, old -> new, for renameParts().
int replaceInSchematic(Schematic& root, const std::string& what, const std::string& with, const SchFindOptions& options = {},
                       std::map<std::string, std::string>* renamed = nullptr);

// The footprints of a board whose reference, value, footprint name or one of the fields holds `what`.
std::vector<int> findFootprints(const Board& board, const std::string& what, bool matchCase = false, bool whole = false);
// The nets of the board with the text in their name, and the texts drawn on the board that hold it.
std::vector<int> findNets(const Board& board, const std::string& what, bool matchCase = false, bool whole = false);
std::vector<int> findBoardTexts(const Board& board, const std::string& what, bool matchCase = false, bool whole = false);
// The vias of the nets with the text in their name.
std::vector<int> findVias(const Board& board, const std::string& what, bool matchCase = false, bool whole = false);
// The tracks of the nets with the text in their name, all tracks of a copper layer named in full
// ("B.Cu", "In1.Cu") and all tracks of a width given in millimetres ("0.25", "0.25 mm"). Teardrops are left out.
std::vector<int> findTracks(const Board& board, const std::string& what, bool matchCase = false, bool whole = false);
// Tracks found put together by route (Board::routeOf), each route only with the tracks that were found,
// in the order of their first track.
std::vector<std::vector<int>> tracksByRoute(const Board& board, const std::vector<int>& tracks);
// The drawings of the board that are no text, by what they are and where: "line", "arc", "circle",
// "polygon" or the name of their layer ("F.SilkS", "Dwgs.User").
std::vector<int> findBoardDrawings(const Board& board, const std::string& what, bool matchCase = false, bool whole = false);
// The word for a drawing of the board that findBoardDrawings() goes by: "line", "arc", "circle", "polygon" or "text".
std::string boardDrawingKind(const FootprintGraphic& drawing);
// Puts `with` in place of `what` in the texts drawn on the board itself. The values and fields of the
// parts are left alone: they come from the schematic. A text is never left empty. Returns how many changed.
int replaceBoardTexts(Board& board, const std::string& what, const std::string& with, bool matchCase = false, bool whole = false);

}  // namespace ctrleda::core
