#pragma once

#include <utility>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Checked.h"
#include "ctrlboard/io/KicadImport.h"

namespace ctrlboard::io {

// Reads a file into a board without risking it: `read` works on a copy, the copy is checked as a whole, and only
// then does it take the place of the board (and what was told, of the report). When anything goes wrong the board
// is as it was, whatever part of the file had been read by then.
template <typename Read>
void intoBoard(core::Board& board, KicadProjectReport* report, Read read) {
    core::Board made = board;
    KicadProjectReport told = report ? *report : KicadProjectReport{};
    read(made, report ? &told : nullptr);
    core::checkBoard(made);
    board = std::move(made);
    if (report) *report = std::move(told);
}

}  // namespace ctrlboard::io
