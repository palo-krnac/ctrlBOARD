#pragma once

#include <string>
#include <utility>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

// A lettering made of straight strokes, for what is drawn with a pen of a
// given width: the silkscreen in the Gerber files and in the 3D view. It
// has the ASCII letters, digits and signs, the accented letters of Slovak,
// Czech and German, and ° µ Ω ± ×. A letter it does not have is drawn as a
// small box.
//
// The strokes of `text` (UTF-8), `height` tall from the base line to the top
// of a capital, centred on `centre`, turned counter-clockwise by `rotation`
// degrees. `mirrored` flips it left to right, as it must be for the back of
// the board seen from the front.
std::vector<std::pair<Point, Point>> textStrokes(const std::string& text, Point centre, Coord height, double rotation = 0,
                                                 bool mirrored = false);

// How wide the text is.
Coord textWidth(const std::string& text, Coord height);

}  // namespace ctrlboard::core
