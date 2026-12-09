#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

// The board for an autorouter of another maker (FreeRouting and others), in the Specctra formats:
// the design goes out as a DSN file, the routed tracks come back as a session (SES) file.

namespace ctrlboard::io {

// The board as a Specctra design: outline, layers, rules, every pad where it stands, the nets and
// the tracks and vias already drawn (they are kept). Nets with poured copper are left out - their
// pads stand as obstacles and are joined to the pour afterwards, here.
std::string specctraDsn(const core::Board& board);

struct SessionReport {
    int tracks = 0;
    int vias = 0;
    std::vector<std::string> unknownNets;  // nets of the session the board does not have; their wires are left out
};
// Puts the wires and vias of a Specctra session on the board. Throws std::runtime_error with a
// message for the user when the text is no session.
SessionReport applySpecctraSession(core::Board& board, const std::string& session);

}  // namespace ctrlboard::io
