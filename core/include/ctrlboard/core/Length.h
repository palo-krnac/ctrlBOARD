#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

// How long the copper of a net is: the sum of its tracks, in nanometres. Vias and poured
// copper do not count; teardrops neither.
double netLength(const Board& board, int net);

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
