#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/io/KicadImport.h"

namespace ctrlboard::io {

// Reads a project of EasyEDA (LCEDA):
// - EasyEDA Standard: the JSON files of File > EasyEDA File Source / Export > EasyEDA, a schematic (all its sheets), a
//   board, or both (SCH_x.json and PCB_x.json side by side belong together), and the ZIP of its project backup;
// - EasyEDA Pro: .epro (or .zip) of version 2 and .epro2 of version 3.
//
// Schematic: parts with their symbols (U1.1, U1.2 become units of U1), values, packages and part numbers, wires, net
// names, net flags as power symbols, net ports as global names, marks for open pins, texts, drawings and pictures. A
// further sheet is a box on the first one; names used on several sheets are global.
// Board: the outline with its cut-outs, the copper layers used, the rules, footprints with pads and drawings, tracks
// (arcs stay arcs), vias, poured and solid copper, areas kept free, holes, texts and pictures on the silkscreen; from
// Pro also the stackup.
// What is not taken over is said in report->notes. Throws std::runtime_error when nothing can be read.
//
// A project may hold several boards, each with its schematic: `which` names one of easyEdaBoards(); empty: the first.
core::Board importEasyEdaProject(const std::string& path, KicadProjectReport* report = nullptr, const std::string& which = {});
std::vector<std::string> easyEdaBoards(const std::string& path);

// The file that stands for the project a file belongs to: itself, or the board beside it when it is the schematic of
// EasyEDA Standard to one. Empty when it is no such file, told by its name and by what is in it.
std::string easyEdaProject(const std::string& path);

// A board or a schematic of EasyEDA Standard, the text of its JSON file.
void importEasyEdaBoard(const std::string& text, core::Board& board, KicadProjectReport* report = nullptr);
core::Schematic importEasyEdaSchematic(const std::string& text, KicadProjectReport* report = nullptr);

}  // namespace ctrlboard::io
