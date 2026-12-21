#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Geometry.h"

// Reading manufacturing files back, to look at what the board maker will get: Gerber (RS-274X) and
// Excellon drill files. What is read is a picture - strokes, flashes and filled areas - not a board.

namespace ctrlboard::io {

struct GerberImage {
    struct Stroke {
        core::Point a, b;
        core::Coord width = 0;
        bool clear = false;  // drawn with clear polarity: it takes away what was drawn before
    };
    struct Flash {
        enum class Kind { Circle, Rect, Obround };
        Kind kind = Kind::Circle;
        core::Point at;
        core::Coord width = 0, height = 0;
        bool clear = false;
    };
    struct Region {
        std::vector<core::Point> corners;
        bool clear = false;
    };
    std::vector<Stroke> strokes;
    std::vector<Flash> flashes;
    std::vector<Region> regions;
    core::Point min, max;       // the room the picture takes
    int notUnderstood = 0;      // commands this reader does not know
    bool empty() const { return strokes.empty() && flashes.empty() && regions.empty(); }
};

// A Gerber file: format and units from the file, apertures C, R, O and P, macros and blocks (AB), turned, mirrored
// and grown apertures (LR, LM, LS), repeated parts (SR), lines, arcs (as chords),
// flashes, regions and both polarities.
GerberImage readGerber(const std::string& text);
// An Excellon drill file with tools in the header (T1C0.300) and coordinates in millimetres or
// inches with a decimal point; every hole is a round flash.
GerberImage readDrill(const std::string& text);
// True when the text looks like a drill file and not like a Gerber file.
bool looksLikeDrill(const std::string& text);

}  // namespace ctrlboard::io
