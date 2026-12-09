#pragma once

#include <string>
#include <vector>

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

// A group of nets brought to one length: every net shorter than the longest of them (or than `target`,
// when that is given and longer) is folded as above, on its longest straight track that has room -
// a bus of data lines, the lanes of a memory. Nets within `tolerance` of the length are left alone.
struct MatchResult {
    double targetMm = 0;
    struct Net {
        int net = 0;
        bool done = false;       // tuned, or within the tolerance already
        double beforeMm = 0, lengthMm = 0;
        int bumps = 0;
        std::string reason;      // why not
    };
    std::vector<Net> nets;
    int tuned = 0, failed = 0;
};
MatchResult matchLengths(core::Board& board, const std::vector<int>& nets, core::Coord tolerance = core::fromMm(0.1), core::Coord target = 0,
                         core::Coord amplitude = core::fromMm(1.5), bool cutCorners = true);

}  // namespace ctrlboard::route
