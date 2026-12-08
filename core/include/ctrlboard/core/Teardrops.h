#pragma once

#include "ctrlboard/core/Board.h"

// Teardrops: where a track ends in a pad or a via, the copper widens towards
// it, so that a drill that is a little off does not cut the track from its
// pad. They are laid as short extra tracks marked `teardrop`, fanned from a
// point on the track to the width of the pad or via; that way every output
// and every check knows them without being taught anything new.
namespace ctrlboard::core {

// Takes the teardrops out. Returns how many tracks went.
int removeTeardrops(Board& board);

// Lays teardrops at every track end that sits in a pad or via of its net and
// is narrower than it. Old teardrops are taken out first. A teardrop that
// would come closer to copper of another net, to a hole without copper or to
// the board edge than the rules allow is left out. Returns how many track ends got one.
int addTeardrops(Board& board);

}  // namespace ctrlboard::core
