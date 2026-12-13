#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::route {

struct FanoutOptions {
    // BGA: the outer rings of balls that are left to be routed on their own layer (they escape between
    // nothing). 0 = every ball gets its via.
    int outerRings = 1;
    // Pads already joined by a track or via are left alone.
    bool skipConnected = true;
    // The vias; 0 = those of the rules. Fine parts need smaller ones (0.4/0.2 mm for 0.8 mm balls).
    core::Coord viaDiameter = 0, viaDrill = 0;
};

struct FanoutResult {
    std::string kind;   // "bga", "row" (QFN, QFP, SOIC: pads along the sides), or "" when neither
    int vias = 0, tracks = 0;
    int skipped = 0;    // pads with a net that got nothing: no room for the via, or already joined
    std::vector<std::string> notes;
};

// Fans a part out: every pad with a net gets a short track and a via, so its net can go on on another
// layer. A grid of balls (BGA) gets a via in the middle between four balls, on the side away from the
// middle of the part (a "dog bone"). Pads along the sides (QFN, QFP down to 0.4 mm pitch) get a track
// straight out from the side and a via beyond the pad; the vias of neighbours are staggered in two rows,
// because a via is wider than the pitch. The pad under the body (the thermal pad) is left alone. Nothing
// is laid where it would break the rules of the board.
FanoutResult fanout(core::Board& board, int footprint, const FanoutOptions& options = {});

}  // namespace ctrlboard::route
