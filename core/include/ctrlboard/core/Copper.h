#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

// One piece of copper on the board, with its exact outline. Design rule
// checks, connectivity and the router all work on this list, so they agree
// on what the copper looks like.
struct CopperItem {
    enum class Kind { Pad, Track, Via, Zone };
    Kind kind = Kind::Pad;
    int net = 0;
    int layer = 0;  // -1 = every copper layer, or those from firstLayer to lastLayer
    int firstLayer = 0, lastLayer = -1;  // with layer -1: lastLayer -1 = every layer (a blind or buried via says which)
    Shape shape;
    int index = 0;     // footprint, track, via or zone index in the board
    int padIndex = 0;  // pad index in the footprint, or stroke index in the zone fill

    bool onLayer(int other) const {
        if (other < 0) return true;
        if (layer >= 0) return layer == other;
        return lastLayer < 0 || (other >= firstLayer && other <= lastLayer);
    }
    bool sharesLayer(const CopperItem& other) const {
        if (other.layer >= 0) return onLayer(other.layer);
        if (layer >= 0) return other.onLayer(layer);
        // Both on several layers: all of them, or two spans that meet.
        return lastLayer < 0 || other.lastLayer < 0 || (firstLayer <= other.lastLayer && other.firstLayer <= lastLayer);
    }
};

Shape padShape(const Footprint& footprint, const Pad& pad);

// Without `pours`: without the strokes of the poured copper, which are most of it on a large board.
std::vector<CopperItem> collectCopper(const Board& board, bool pours = true);

// Holes without copper (mounting holes), as circles. Copper keeps the edge
// clearance from them.
std::vector<Shape> mechanicalHoles(const Board& board);

// "pad R1.2", "track 14", "via 3".
std::string describe(const Board& board, const CopperItem& item);

// Which pieces of copper are joined into one conductor.
struct Connectivity {
    std::vector<CopperItem> items;
    std::vector<int> group;  // group[i] = id of the conductor items[i] belongs to
};

Connectivity findConnectivity(const Board& board);
// The same, joined only for the copper of one net: the pieces of other nets are each their own group.
// The groups of that net are the very ones findConnectivity gives.
Connectivity findConnectivity(const Board& board, int onlyNet);

// A missing connection: two pads of the same net that are not joined yet.
struct Airwire {
    int net = 0;
    int fromFootprint = 0, fromPad = 0;
    int toFootprint = 0, toPad = 0;
    Point from;
    Point to;
};

// The shortest set of connections that would complete every net.
std::vector<Airwire> findAirwires(const Board& board);

}  // namespace ctrlboard::core
