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

}  // namespace ctrlboard::route
