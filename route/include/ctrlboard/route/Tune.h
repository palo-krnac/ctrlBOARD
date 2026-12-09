#pragma once

#include <string>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::route {

struct TuneResult {
    bool done = false;
    double lengthMm = 0;   // of the net afterwards (or as it is, when nothing was done)
    int bumps = 0;
    std::string reason;    // why not, for the user or the agent
};

// Makes the net of a track longer by folding that track into a meander: square bumps to one
// side of it, so that the tracks of the net add up to `target`. The bumps are at most
// `amplitude` high and stand `spacing` apart (0 = three track widths); they keep the rules
// of the board against everything of other nets, on whichever side of the track has room.
// The track must run straight and be long enough to hold the bumps.
// With `cutCorners` the corners of the bumps are cut at 45 degrees, as tracks are usually laid.
TuneResult tuneLength(core::Board& board, int track, core::Coord target, core::Coord amplitude = core::fromMm(1.5), core::Coord spacing = 0,
                      bool cutCorners = false);

}  // namespace ctrlboard::route
