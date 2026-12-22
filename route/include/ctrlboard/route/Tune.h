#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::route {

// The corners of the bumps of a meander: square, cut at 45 degrees as tracks are usually laid, or
// round - arcs, as large as fit: a bump turns round in half a circle, and one that adds only a little
// is a gentle wave.
enum class Corners { Square, Cut, Round };

struct TuneResult {
    bool done = false;
    double lengthMm = 0;   // of the net afterwards (or as it is, when nothing was done)
    int bumps = 0;
    std::string reason;    // why not, for the user or the agent
    int pushed = 0;        // tracks and vias of other nets pushed aside for it
};

// Makes the net of a track longer by folding that track into a meander: square bumps to one
// side of it, so that the tracks of the net add up to `target`. The bumps are at most
// `amplitude` high and stand `spacing` apart (0 = three track widths); they keep the rules
// of the board against everything of other nets, on whichever side of the track has room.
// The track must run straight and be long enough to hold the bumps.
TuneResult tuneLength(core::Board& board, int track, core::Coord target, core::Coord amplitude = core::fromMm(1.5), core::Coord spacing = 0,
                      Corners corners = Corners::Round);

// The same, folded where the mouse asks for it: only on one side (`side` +1 left of the track seen from
// its first end to its second, -1 right, 0 whichever has room) and around a point `around` nm along the
// track from its first end (-1: the middle); the bumps stay on the track when the point is near an end.
// With `shove`, tracks and vias of other nets in the way are pushed aside, as when a track is laid.
TuneResult tuneLengthAt(core::Board& board, int track, core::Coord target, core::Coord amplitude, core::Coord spacing, Corners corners, int side,
                        double around, bool shove = false);

// The same for both tracks of a differential pair at once: `track` (of either net) and the track of the
// other net that runs beside it are folded together, the line between them into bumps and each track
// at its distance from it, so the two stay side by side all the way. Both nets grow alike (each bump
// turns as often to the left as to the right); `target` is the length the pair should have, the mean
// of its two nets. The bumps are `spacing` wide (0: room for both tracks and the gap, and the
// clearance between neighbouring bumps) and take the stretch where the two run beside each other. What that
// stretch cannot hold is shared out among the others where the two run side by side.
TuneResult tunePairLength(core::Board& board, int track, core::Coord target, core::Coord amplitude = core::fromMm(1.5), core::Coord spacing = 0,
                          Corners corners = Corners::Round);
// The same on this one stretch, where the mouse asks for it: `side`, `around` and `shove` as for tuneLengthAt().
TuneResult tunePairLengthAt(core::Board& board, int track, core::Coord target, core::Coord amplitude, core::Coord spacing, Corners corners, int side,
                            double around, bool shove = false);
// The track of the other net of its differential pair that runs beside a track; -1 when there is none.
int pairPartner(const core::Board& board, int track);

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
                         core::Coord amplitude = core::fromMm(1.5), Corners corners = Corners::Round);

}  // namespace ctrlboard::route
