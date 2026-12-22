#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/route/Hand.h"
#include "ctrlboard/route/Follow.h"

namespace ctrlboard::route {

// Several tracks drawn at once, as Altium's multi-routing and Allegro's group routing: they leave their pads
// together, come to the spacing of the rules, run side by side along one line and open out again to the pads (or
// the vias) they end on. Nothing crosses: the tracks keep the order their pads stand in.

struct BundleEnd {
    core::Point at;
    double reach = 0;        // how far its copper goes from there: half a pad, the radius of a via, 0 for a track
};

struct BundleLane {
    int net = 0;
    BundleEnd start;
    std::optional<BundleEnd> end;   // the pad it is to end on
};

struct BundleOptions {
    core::Coord spacing = 0;        // between the edges of the tracks, over what the rules ask for
    core::Vec2 leave{0, 0};         // the direction they leave in; (0, 0): square to the row they start in
    Posture posture = Posture::Any;
    bool fixed = false;
    bool shove = false, walk = false;
    // Along the track of another net or the edge of the board near `to`, no further from it than this (nm); 0: not.
    double hug = 0;
};

struct BundleWay {
    bool ok = false;                // there is a shape; else `reason`
    bool clear = false;             // it keeps the rules of the board
    std::string reason;             // "short": no room for a turn there; "crossed": the pads stand in another order
    std::vector<std::vector<core::Point>> ways;   // of each lane, in the order given
    core::Vec2 last{0, 0};          // the direction they run in at the end
    bool pushed = false;            // with the other tracks and vias of the board as below
    std::vector<core::Track> tracks;
    std::vector<core::Via> vias;
};

// The way of all lanes on one layer (pads that stand in several rows, as those of a ball grid, come out between
// those before them) to `to`; when the lanes have ends, to those (`to` then only says from which
// side the hand comes).
BundleWay bundleWay(const core::Board& board, int layer, const std::vector<BundleLane>& lanes, core::Point to, const BundleOptions& options = {});

// Where the vias of the lanes go for a change of layer around `at`: in a row across `direction`, as close as the
// rules let vias and tracks stand, in the order the lanes have there: their starts are where they arrive (the
// ends of a bundleWay to `at`). As ends for bundleWay.
std::vector<BundleEnd> bundleVias(const core::Board& board, const std::vector<BundleLane>& lanes, core::Point at, core::Vec2 direction);

// A track drawn anew: `from` index on, the tracks of the board are the new way from `a` to `b` of one net. The old
// way between the two is taken off where nothing else hangs on it - no pad, no branch, no poured copper at its
// vias. Returns how many tracks and vias went.
int removeOldWay(core::Board& board, int net, const std::vector<core::Track>& laid, core::Point a, int layerA, core::Point b, int layerB);

}  // namespace ctrlboard::route
