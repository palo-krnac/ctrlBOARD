#pragma once

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

// Works out the copper of every zone again, the higher priority first, equal ones in the order the zones
// are in the board. The fill
//   - stays inside the zone outline and the board, away from the board edge
//     and from holes without copper by the edge clearance,
//   - keeps the clearance rule (or the zone's own, when larger) from copper of every other net on its
//     layer, zones poured before it included,
//   - is hatched when the zone asks for it,
//   - runs solid over pads, tracks and vias of its own net,
//   - has no piece that is not joined to a pad, track or via of its net,
//     unless `keepLoosePieces` is set (the autorouter uses that to see where
//     copper could be before it joins pads to it).
void fillZones(Board& board, bool keepLoosePieces = false);

// Removes the fill of every zone; the zones themselves stay.
void clearZoneFills(Board& board);

// The copper of a poured zone as areas: each an outline with its holes (an island inside a hole is an area
// of its own). Empty where the zone has no worked-out outlines (Zone::filled); then its strokes are all.
struct ZoneArea {
    std::vector<Point> outline;
    std::vector<std::vector<Point>> holes;
};
std::vector<ZoneArea> zoneAreas(const Zone& zone);

// The same copper as polygons without holes, for formats whose filled shapes cannot have them (Gerber
// regions): every area with holes is cut across through its holes until none is left. The pieces meet
// along their cuts exactly, and together cover what the areas cover. With `strip` the pieces are also cut
// into upright strips that wide, so that none has many corners (for the 3D view, which cuts them into
// triangles).
std::vector<std::vector<Point>> zoneSurfaces(const Zone& zone, Coord strip = 0);

}  // namespace ctrlboard::core
