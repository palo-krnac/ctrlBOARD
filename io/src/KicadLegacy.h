#pragma once
// Schematics of KiCad 5 and before (.sch and the symbols of its cache .lib), turned into the text of a
// KiCad 6 schematic for the schematic reader of KicadImport.cpp.
#include <map>
#include <string>
#include <vector>

namespace ctrlboard::io {

struct LegacyLibrary {
    std::map<std::string, std::vector<std::string>> symbols;  // name -> its lines, DEF to the last before ENDDEF
};

// The symbols of .lib files (EESchema-LIBRARY); a name found twice keeps the first.
LegacyLibrary readLegacyLibraries(const std::vector<std::string>& texts);

// One .sch sheet as a .kicad_sch text. `uuid` is that of the root sheet (the paths of parts used on
// sheets that repeat start with it). Symbols the libraries do not have are named in `missing`.
std::string legacySchematicToKicad(const std::string& text, const LegacyLibrary& library, const std::string& uuid,
                                   std::vector<std::string>* missing = nullptr);

}  // namespace ctrlboard::io
