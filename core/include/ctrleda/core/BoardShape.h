#pragma once

// The shape of the board and what belongs to its edge: outlines of the usual shapes, outlines put together from
// lines drawn on Edge.Cuts, card-edge connectors (PCI Express, rows of gold fingers) with their tab in the outline,
// screw holes, and parts put against the edge.

#include <map>
#include <string>
#include <vector>

#include "ctrleda/core/Board.h"
#include "ctrleda/core/Schematic.h"

namespace ctrleda::core {

// Between two opposite corners; the corners rounded with `radius` (as much as fits). Empty when it has no area.
std::vector<Point> rectangleOutline(Point a, Point b, Coord radius = 0);
// Straight pieces that leave the circle by 5 micrometres at most and meet it at its four outermost points.
std::vector<Point> circleOutline(Point centre, Coord radius);
// Every corner of a polygon rounded with `radius`, or with less where its sides are too short.
std::vector<Point> roundedOutline(const std::vector<Point>& corners, Coord radius);

struct OutlineSize {
    Point low, high;       // the box around it
    Coord width() const { return high.x - low.x; }
    Coord height() const { return high.y - low.y; }
    bool rectangle = false;   // four corners, its sides along the axes
    bool circle = false;      // all corners equally far from the middle, 16 at least
};
OutlineSize outlineSize(const std::vector<Point>& outline);

// Lines, arcs, circles and polygons drawn on Edge.Cuts that close into rings become the outline of the board (the
// ring around all others) and its cutouts, and are drawings no more. Ends within 0.01 mm are one place.
// A ring drawn inside the board there is cuts an opening into it, unless the outline is still the one a new board
// starts with (Board::presetOutline), or the parts and tracks of the board lie inside the ring: then it is the outline.
enum EdgeTaken { EdgeNothing = 0, EdgeOpening = 1, EdgeOutline = 2 };   // EdgeNothing: nothing closes yet
EdgeTaken outlineFromEdgeDrawings(Board& board);
// The ends of the lines and arcs on Edge.Cuts that meet no other: where the outline is still open.
std::vector<Point> openEdgeEnds(const Board& board);
// A box the board goes into: a footprint of the category "Enclosures". It has the holes for the standoffs, on Edge.Cuts
// the largest board that fits, and for its 3D model the box, drawn as glass so that the board is seen in it.
bool isEnclosure(const Footprint& footprint);
// The board a footprint draws: its largest closed ring on Edge.Cuts, in the place of the footprint. For an enclosure
// that already gave its shape the same ring, then on Dwgs.User. Empty when there is none.
std::vector<Point> boardOf(const Footprint& footprint);
// That ring becomes the outline of the board. False when there is none; `trouble` as from replaceOutline().
bool outlineFromFootprint(Board& board, int footprint, std::string* trouble = nullptr);
// Enclosures that came to the board since: put in the middle of it when they stand beside it, their shape taken for the
// outline and they locked, for the holes and the edge belong together. The ring stays with them on Dwgs.User, so that
// the outline may be changed. True when there was one.
bool seatEnclosures(Board& board);

// Puts the board into another place of its enclosure: the outline, the openings and the screw holes of that place
// become those of the board, and its thickness when it asks for one. A neighbour that was there goes. False when there is no such place.
bool takePlace(Board& board, int footprint, int place, std::string* trouble = nullptr);
// A new, empty board for another place of the enclosure: its shape and holes there, the rules, layers and thickness of
// this board. `file` is what this board is called; it and its other neighbours are the neighbours of the new one.
Board boardForPlace(const Board& board, int footprint, int place, const std::string& file);
// The connectors and pads the enclosure has at the place this board takes: they come to the board from `library`, locked.
// One that came before, or that waits beside the board, is used again; a connected one that has no place any more stays
// as a part of its own, the others go. The enclosure keeps its place in the list only when nothing before it goes: ask
// enclosureFootprint() again.
struct FittingsReport {
    std::vector<std::string> added;     // references
    std::vector<std::string> removed;   // references
    std::vector<std::string> missing;   // names of footprints the library does not have
};
FittingsReport putFittings(Board& board, int footprint, const std::map<std::string, Footprint>& library);
// The enclosure as a footprint for a library, `name`, with these parts of the board as the fittings of the place the
// board takes. An enclosure without places gets one, with the shape the board has now.
Footprint enclosureWithFittings(const Board& board, int footprint, const std::vector<int>& parts, const std::string& name);
// Boards in one enclosure buy it once: whether that is another of them, the one at an earlier place.
bool boughtWithNeighbour(const Footprint& enclosure);
// The enclosure of the board, -1 when it is in none.
int enclosureFootprint(const Board& board);

// An opening becomes the outline of the board, the openings inside it stay. What replaceOutline() says.
std::string outlineFromCutout(Board& board, int cutout);

// ---- card-edge connectors --------------------------------------------------------
// Gold fingers on a tab of the board that goes into a socket. In the coordinates of the footprint the tab points
// down (-y), finger 1 is on the left, side B on the front of the board and side A on its back.
struct EdgeConnector {
    std::string name;            // of the footprint and the symbol
    int positions = 18;          // on each side
    Coord pitch = 1'000'000;
    Coord fingerWidth = 700'000;
    Coord fingerLength = 4'300'000;
    Coord toTip = 1'300'000;     // from the end of the fingers to the end of the board
    Coord sideMargin = 650'000;  // from the middle of the outermost finger to the side of the tab
    Coord depth = 8'400'000;     // of the tab, from the board to its end
    Coord chamfer = 500'000;     // of the corners of the tab
    int keyAfter = 0;            // a slot after so many positions; 0 = none
    Coord keyExtra = 0;          // how much further apart than the pitch the positions beside the slot stand
    Coord keyWidth = 0;
    bool bothSides = true;       // else fingers on the front only, named 1, 2, 3...
    std::vector<std::string> shortFingers;   // that make contact last: "A1", "B17"
    std::vector<std::string> names;          // of the signals: A1, B1, A2, B2... (1, 2, 3... on one side); empty: the numbers alone
};
// PCI Express cards x1, x4, x8 and x16 by the electromechanical specification, with the names of their signals.
// Any other number of lanes: x1.
EdgeConnector pciExpress(int lanes);
// Plain rows of fingers: 2.54 mm and others.
EdgeConnector edgeFingers(int positions, Coord pitch);
// The one a footprint was made from, also an own one: its measures are written in the footprint. False when it is none.
bool edgeConnectorOf(const Footprint& footprint, EdgeConnector& connector);
// What is wrong with the measures of an own connector: fingers that touch, a slot that cuts into them, a tab shorter
// than its fingers. Empty: nothing.
std::string edgeConnectorTrouble(const EdgeConnector& connector);

Footprint edgeFootprint(const EdgeConnector& connector);
SymbolDef edgeSymbol(const EdgeConnector& connector);
// The tab as it goes from the board on the left of finger 1 around to the right of the last one.
std::vector<Point> edgeTab(const EdgeConnector& connector);
bool isEdgeConnector(const Footprint& footprint);

enum class BoardSide { Bottom, Top, Left, Right };
// Puts the connector on that side of the board: its tab into the outline, its fingers on it, locked, and an area
// around them no poured copper goes into. `shift` moves it along the side from the middle. A footprint of that
// reference already on the board takes its place there and keeps its nets. Empty, or why it cannot be done.
std::string addEdgeConnector(Board& board, const EdgeConnector& connector, BoardSide side, Coord shift, const std::string& reference);

// The outline as it was before the tabs of the edge connectors were put into it.
std::vector<Point> outlineWithoutTabs(const Board& board);
// Another outline for the board. The edge connectors go to the same side of it, with their tabs; one that does not
// fit there stays where it is, free of the edge, and what is returned says so (empty: all is well).
std::string replaceOutline(Board& board, const std::vector<Point>& outline);
// The connector with its tab and the area around its fingers.
void removeEdgeConnector(Board& board, int footprint);

// ---- holes and parts at the edge ----------------------------------------------------
struct ScrewSize {
    const char* name;     // "M3"
    double hole, head;    // mm: the hole a screw goes through with room to spare; the room its head or washer takes
};
const std::vector<ScrewSize>& screwSizes();
enum class ScrewHole { Bare, Ring, RingWithVias };   // no copper; plated with a ring on both sides; and small holes in the ring
// "MountingHole_3.2mm_M3", "..._Pad", "..._Pad_Via". Sizes in millimetres; `screw` may be empty.
Footprint screwHole(const std::string& screw, double hole, double head, ScrewHole kind);
// The places of holes in the corners of the board, that far from its edges; only those that lie on it.
std::vector<Point> cornerPlaces(const Board& board, Coord fromEdge);
// The first of "H1", "H2"... no footprint and no symbol has.
std::string freeReference(const Board& board, const std::string& letters);

// Turns a part so that the side a plug goes into looks out of the board over the nearest straight piece of its edge,
// and moves it until its body stands `over` it (negative: stays inside). Which side that is follows from where its
// body lies against its pads; a part with its pads all around keeps its rotation. False: no outline, or locked.
bool putAtEdge(Board& board, int footprint, Coord over);

}  // namespace ctrleda::core
