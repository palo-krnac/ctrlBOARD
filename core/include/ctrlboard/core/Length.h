#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

// How long the copper of a net is: the sum of its tracks, in nanometres. Vias and poured
// copper do not count; teardrops neither.
double netLength(const Board& board, int net);

// The nets a length group names, by their indices, in the order of the board's nets.
std::vector<int> lengthGroupNets(const Board& board, const Board::LengthGroup& group);

// How a length group stands: the length its nets are held to (its target, or its longest routed
// net) and each routed net with its length. Nets with no track yet are left out.
struct LengthGroupState {
    double reference = 0;  // nm; 0 when nothing of it is routed
    struct Net {
        int net = 0;
        double length = 0;
        bool fits = true;  // within the tolerance of the reference
    };
    std::vector<Net> nets;
    int off = 0;  // how many do not fit
};
LengthGroupState lengthGroupState(const Board& board, const Board::LengthGroup& group);

// Two nets that carry one signal as a pair: USB_DP / USB_DM, CLK_P / CLK_N, RX+ / RX-.
struct DiffPair {
    std::string name;  // what the two names share: "USB_D", "CLK", "RX"
    int positive = 0;  // net indices
    int negative = 0;
};

// The pairs among the nets of the board, by their names: the same name ending in
// P and N, + and -, or DP and DM (with or without an underscore before it).
std::vector<DiffPair> findDiffPairs(const Board& board);

}  // namespace ctrlboard::core
