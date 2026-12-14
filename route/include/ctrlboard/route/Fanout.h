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
    // The vias; 0 = those of the rules (of the micro vias, with microVias). Fine parts need smaller ones
    // (0.4/0.2 mm for 0.8 mm balls).
    core::Coord viaDiameter = 0, viaDrill = 0;
    // The via right in the middle of the pad, without a track: where nothing fits between the balls (BGA of
    // 0.5 mm and finer). The maker must fill such vias and cap them (IPC-4761 type VII), or the solder runs
    // down them; the result says so.
    bool viaInPad = false;
    // Micro vias: laser-drilled from the pad's layer to the next one, of the size the rules give micro vias.
    // Only on a board of more than two layers whose rules have micro vias.
    bool microVias = false;
    // The pad under the body (QFN, power parts) gets vias through the board, in a grid inside it, to carry
    // its heat (and its ground) down: of the via size, at this pitch.
    bool thermalVias = false;
    core::Coord thermalPitch = core::fromMm(1.0);
};

struct FanoutResult {
    std::string kind;   // "bga", "row" (QFN, QFP, SOIC: pads along the sides), or "" when neither
    int vias = 0, tracks = 0;
    int skipped = 0;    // pads with a net that got nothing: no room for the via, or already joined
    int thermalVias = 0;   // vias put into the pad under the body
    std::vector<std::string> notes;
};

// Fans a part out: every pad with a net gets a short track and a via, so its net can go on on another
// layer. A grid of balls (BGA) gets a via in the middle between four balls, on the side away from the
// middle of the part (a "dog bone"). Pads along the sides (QFN, QFP down to 0.4 mm pitch) get a track
// straight out from the side and a via beyond the pad; the vias of neighbours are staggered in two rows,
// because a via is wider than the pitch. The pad under the body (the thermal pad) is left alone. Nothing
// is laid where it would break the rules of the board.
FanoutResult fanout(core::Board& board, int footprint, const FanoutOptions& options = {});

// Whether a part is a grid of balls (BGA, LGA): what fanout would fan out as "bga". Changes nothing.
bool isBallGrid(const core::Board& board, int footprint);

// A ball grid fanned out as the router does it before routing: dog bones of the vias of the rules where they
// fit between the balls; where they do not, and the board has micro vias, a micro via in every pad. Fills in
// what it did into the result.
FanoutResult fanoutForRouting(core::Board& board, int footprint);

}  // namespace ctrlboard::route
