#pragma once

#include <map>
#include <string>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::core {

// ctrlBOARD's own library, made by the program itself and always there:
// chip parts 0402 to 2512, SOT-23 and SOT-223, SOIC, TSSOP, QFN with a
// thermal pad, pin headers, mounting holes, a test point. The land patterns
// are typical ones; check them against the datasheet of the part you buy.
std::map<std::string, Footprint> basicFootprints();

// The built-in symbols (see builtinSymbols) plus connectors and a test
// point, each with its footprint from basicFootprints.
std::map<std::string, SymbolDef> basicSymbols();

// A QFN footprint worked out from its name in the usual form
// "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm" (also WQFN, VQFN, UQFN, DFN is
// not covered). Returns false when the name is not of that form.
bool makeQfnFootprint(const std::string& name, Footprint& footprint);

}  // namespace ctrlboard::core
