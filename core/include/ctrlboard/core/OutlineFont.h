#pragma once

#include <string>
#include <utility>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

// Letterings drawn as outlines (TrueType and OpenType fonts), for texts that should look like print rather
// than like a plotter's pen. Everything that writes texts - the silkscreen in the Gerber files, the 3D view,
// the rule check - takes strokes, so an outline text is filled with strokes of a fine pen: rows across each
// letter and a run along its edge, each kept half a pen inside it, so the letter is as wide as drawn.
//
// The fonts by name:
// - "Sans" and "Sans Bold": DejaVu Sans, which comes with ctrlBOARD, so a board writes the same on every
//   machine (Bitstream Vera licence, see core/fonts/LICENSE-DejaVu.txt).
// - A path of a .ttf or .otf file.
// - The name of a font of the system ("Arial", "Liberation Sans"): looked up by the names of the files in
//   the font folders of Windows, macOS and Linux. On a machine without it the text is written in Sans.

// Whether a font of that name can be had here; for a name not found, Sans stands in (see outlineFontUsed).
bool outlineFontAvailable(const std::string& name);
// The name of the font that writes a text asked for in `name`: itself, or "Sans" when it is not here.
std::string outlineFontUsed(const std::string& name);
// A font of the system that has every sign of `text`, for signs the letterings here lack (Chinese, Japanese, Korean);
// empty when there is none on this machine.
std::string outlineFontWith(const std::string& text);
// The fonts that come with ctrlBOARD and those of the system, by name, sorted; for a list to choose from.
std::vector<std::string> outlineFontNames();

// The pen an outline text of that height is filled with: a 40th of it, 0.04 mm at least.
Coord outlinePen(Coord height);

// `text` (UTF-8) in the font `name`, `height` tall (a capital, from the base line to its top), centred on
// `centre`, turned counter-clockwise by `rotation` degrees, mirrored left to right with `mirrored`; lines
// parted by '\n' stand one under the other. Filled with strokes of `pen` (0: outlinePen(height)).
std::vector<std::pair<Point, Point>> outlineTextStrokes(const std::string& text, const std::string& name, Point centre, Coord height,
                                                        double rotation = 0, bool mirrored = false, Coord pen = 0);

}  // namespace ctrlboard::core
