#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/route/Fanout.h"

namespace ctrlboard::route {

struct Options {
    // Spacing of the routing grid. Smaller reaches finer pads and costs time.
    core::Coord grid = core::fromMm(0.1);
    // What one via costs, as track length in millimetres. Higher = fewer vias.
    double viaCostMm = 3.0;
    // How many times a routed net may be taken out again to let another one
    // through. -1 = ten times the number of nets.
    int maxRipups = -1;
    // How many times every finished net is routed once more to shorten it.
    int optimizePasses = 2;
    // Nets to route, by index. Empty = every net that is not complete.
    std::vector<int> nets;
    // Called before each net is taken up, with the number of nets done and of all nets. When it
    // returns false the router stops: what is routed stays, the rest is reported as not routed.
    // It is called from the thread the router runs in.
    std::function<bool(int done, int total)> progress;
    // Differential pairs (USB_DP/USB_DM, CLK_P/CLK_N) are routed first, each as a pair side by side at the
    // gap of the rules (routeDiffPair), before the other nets take the room. A pair that does not fit as a
    // pair is left to the router as two nets.
    bool pairs = true;
    // Ball grids (BGA) are fanned out first, as fanoutForRouting does: dog bones, or micro vias in the balls
    // where the vias do not fit between them. Only when every net is routed (nets is empty).
    bool fanout = true;
    // The finished tracks are straightened: jogs and stairs the grid left are laid again from corner to
    // corner at 0, 45 and 90 degrees where that keeps the rules (never longer than before).
    bool smooth = true;
    // The blind and buried vias of the rules (Rules::viaSpans) are used where a through via has no room or
    // costs more: a via from the top to an inner layer leaves the layers under it free. A via between two
    // neighbouring layers is a micro via when the rules give one.
    bool blindVias = true;
    // Negotiated congestion (PathFinder) before the nets are taken out and routed again one by one: every
    // net is first routed letting its tracks lie over other nets' tracks at a small price; the nets that
    // overlap are routed again, the price of overlapping rising each round and the cells they fought over
    // getting dearer for good, until none overlap or the rounds run out. 0 = no negotiation.
    int negotiateRounds = 30;
    // Every search keeps a cell of the grid once for each direction a track reaches it in, so that of all ways the one
    // with the fewest turns for its length is found. That takes two to three times as long and twice the memory, and the
    // whole board gets no better by it (measured on ten boards, docs/AUDIT-2026-12-23.md): it is always done where a
    // finished net is laid once more (optimizePasses) and only the better way is kept, and everywhere when this is on.
    bool directions = false;
    // Nets that found no way are looked for once more on a grid of half and then a quarter of the spacing.
    bool refine = true;
};

struct NetResult {
    int net = 0;
    bool routed = false;
    double lengthMm = 0;  // length of the tracks this run added
    int vias = 0;         // vias this run added
    std::string reason;   // why it failed, for the user or the agent
};

struct Result {
    std::vector<NetResult> nets;
    int routed = 0;
    int failed = 0;
    int ripups = 0;
    double seconds = 0;
    bool stopped = false;  // the progress call asked to stop
    int pairs = 0;         // differential pairs routed as pairs
    std::vector<std::string> pairNotes;   // "USB: why it was not routed as a pair"
    int fanoutVias = 0;                   // vias the fan-out of ball grids laid
    std::vector<std::string> fanoutNotes; // "U3: what the fan-out did"
    // The same by part: its reference and what its fan-out did.
    std::vector<std::pair<std::string, FanoutResult>> fanouts;
};

// Routes the open connections of the board. Tracks and vias that are already
// there are kept and never moved. Poured copper (zones) is poured again
// around the new tracks, and the pads of its net are joined to it. Everything the router adds keeps the
// clearance, width and edge rules of the board, so a design rule check of
// its work comes out clean. Throws std::runtime_error when the board is too
// large for the chosen grid.
Result autoroute(core::Board& board, const Options& options = {});

// Straightens tracks: each run of the given tracks of one width on one layer, with nothing else of its
// net at its corners (no pad, via or other track), is laid again from corner to corner the shortest way
// at 0, 45 and 90 degrees - straight or with one bend - wherever that keeps the clearance, edge,
// cutout and keepout rules. A run is never made longer. Tracks not given are left as they are; the
// tracks of the board are renumbered. A via that only joins two of the given tracks is moved to where the
// way through it is shorter (`viasMoved`: how many were); a locked one, one on a pad or on poured copper of
// its net, and those of differential pairs and length groups stay. Arcs stay as they are. Returns how many
// tracks fewer the board has. Poured copper is not poured again.
int straighten(core::Board& board, const std::vector<std::size_t>& tracks, int* viasMoved = nullptr);

// Rounds the corners of the given tracks: where two of them of one net, width and layer meet, with no via,
// pad or third track there, the corner becomes an arc of that radius: one track that is an arc (Track::bow),
// written to the Gerber as one circular stroke. The arc touches both tracks and needs at most half of each; a
// shorter track gets a smaller radius. A corner whose arc would break the clearance, edge, cutout or
// keepout rules stays as it is. Tracks not given are left as they are; the tracks of the board are
// renumbered. Returns how many corners were rounded. Poured copper is not poured again.
int roundCorners(core::Board& board, const std::vector<std::size_t>& tracks, core::Coord radius);

}  // namespace ctrlboard::route
