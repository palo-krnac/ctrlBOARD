#pragma once

#include <string>
#include <utility>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

// Letterings made of strokes of a round pen, as a plotter writes and as KiCad writes: the silkscreen in
// the Gerber files and in the 3D view, and the texts of the drawings when one of them is chosen.
//
// - Osifont: the middle lines of osifont, the ISO 3098 lettering (github.com/hikikomori82/osifont,
//   GNU GPL 3 with font exception). Latin with every accent of Europe, Greek, Cyrillic, the signs of
//   electronics (Ω µ ± ° ≤ ≥ √ ∞ arrows).
// - Newstroke: KiCad's own lettering (Vladimir Uryvaev, CC0), up to the arrows and the signs of
//   mathematics and electronics.
// A letter one of them lacks is taken from the other; one neither has is drawn as a small box.
enum class StrokeFace { Osifont, Newstroke };

// The lettering the silkscreen and the 3D view are written in; Osifont unless set otherwise.
StrokeFace strokeFace();
void setStrokeFace(StrokeFace face);
// By the name a user sees: "osifont" or "KiCad"; false for a name that is not a stroke lettering.
bool strokeFaceNamed(const std::string& name, StrokeFace& face);

// A text as strokes, in ems: x from the start of the text, y up from the base line. `width` is the
// advance of the whole text. The strokes are runs of points; a run of two equal points is a dot.
struct EmText {
    std::vector<std::vector<std::pair<double, double>>> runs;
    double width = 0;
};
EmText emText(const std::string& text, StrokeFace face);
// The height of a capital (its middle line, from the base line to the top) in ems, and the width of the
// pen the lettering was drawn with.
double capHeightEm(StrokeFace face);
double penEm(StrokeFace face);

// The strokes of `text` (UTF-8), `height` tall (the middle line of a capital, from the base line to its
// top), centred on `centre`, turned counter-clockwise by `rotation` degrees. `mirrored` flips it left to
// right, as it must be for the back of the board seen from the front. Lines parted by '\n' stand one under
// the other. Written in strokeFace().
std::vector<std::pair<Point, Point>> textStrokes(const std::string& text, Point centre, Coord height, double rotation = 0,
                                                 bool mirrored = false);

// How wide the text is: from the leftmost to the rightmost stroke, of its longest line.
Coord textWidth(const std::string& text, Coord height);

}  // namespace ctrlboard::core
