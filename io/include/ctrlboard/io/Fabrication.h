#pragma once

#include <map>
#include <string>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::io {

// The files a board house needs, as file name -> content:
//   <name>-F_Cu.gbr, <name>-In1_Cu.gbr, ..., <name>-B_Cu.gbr   copper layers
//   <name>-F_Mask.gbr, <name>-B_Mask.gbr                        solder mask openings
//   <name>-F_Paste.gbr, <name>-B_Paste.gbr                      solder paste
//   <name>-Edge_Cuts.gbr                                        board outline
//   <name>-PTH.drl, <name>-NPTH.drl                             plated and non-plated holes
//   <name>-PTH-F_Cu-In1_Cu.drl, ...                             blind and buried vias, a file for each pair of layers
//   <name>-stackup.txt                                          the layer build, when the board has one of its own
// Gerber files are RS-274X with X2 attributes, in millimetres; drill files
// are Excellon. Everything is seen from the front of the board.
std::map<std::string, std::string> fabricationFiles(const core::Board& board, const std::string& name);

}  // namespace ctrlboard::io
