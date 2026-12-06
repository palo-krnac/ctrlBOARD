#pragma once

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

// Works out the copper of every zone again, in the order the zones are in
// the board. The fill
//   - stays inside the zone outline and the board, away from the board edge
//     and from holes without copper by the edge clearance,
//   - keeps the clearance rule from copper of every other net on its layer,
//     earlier zones included,
//   - runs solid over pads, tracks and vias of its own net,
//   - has no piece that is not joined to a pad, track or via of its net,
//     unless `keepLoosePieces` is set (the autorouter uses that to see where
//     copper could be before it joins pads to it).
void fillZones(Board& board, bool keepLoosePieces = false);

// Removes the fill of every zone; the zones themselves stay.
void clearZoneFills(Board& board);

}  // namespace ctrlboard::core
