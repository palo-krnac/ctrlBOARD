#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::io {

// A .ctrlboard file is JSON text: readable, friendly to version control and
// easy for other programs to produce. Lengths are whole nanometres.
// The functions throw std::runtime_error with a message for the user.

std::string writeBoard(const core::Board& board);
core::Board readBoard(const std::string& text);

void saveBoard(const core::Board& board, const std::string& path);
core::Board loadBoard(const std::string& path);

// A .ctrllib file: a library of footprints and schematic symbols in the same JSON form.
std::string writeLibrary(const std::vector<core::Footprint>& footprints,
                         const std::vector<core::SymbolDef>& symbols = {});
std::vector<core::Footprint> readLibrary(const std::string& text);
std::vector<core::SymbolDef> readLibrarySymbols(const std::string& text);

std::string readTextFile(const std::string& path);
void writeTextFile(const std::string& path, const std::string& text);

}  // namespace ctrlboard::io
