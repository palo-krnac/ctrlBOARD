#pragma once

// A picture (PNG, JPEG, BMP, GIF or SVG) turned into filled shapes for the silkscreen, the solder mask or a drawing layer.

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

struct LogoOptions {
    Coord width = 20'000'000;      // of the drawn part of the picture; the height follows
    enum class Ink { Auto, Dark, Light, Opaque };   // what of the picture is printed; Auto: the shape when the ground is transparent, else what is dark
    Ink ink = Ink::Auto;
    double threshold = 0.5;        // from 0 to 1: higher takes less of the greys
    bool trim = true;              // empty edges are cut off, so that the width is that of the drawing itself
    Coord thinnest = 150'000;      // lines and dots the maker cannot print; only reported
};

struct Logo {
    std::vector<std::vector<Point>> shapes;   // without holes; the middle of the logo is 0, 0, y goes up
    Coord width = 0, height = 0;
    double tooThin = 0;            // the share of the printed area in lines and dots thinner than `thinnest`
    double covered = 0;            // the share of the box that is printed
    bool hasText = false;          // an SVG with letters: they are left out, they must be turned into curves first
    std::string error;             // in English; empty when it went well
};
Logo traceLogo(const std::string& picture, const LogoOptions& options = {});

// Puts it on the board as one group, turned by `degrees`, on the back mirrored so that it reads from there. The index of
// its first drawing, -1 when there is nothing to put.
int addLogo(Board& board, const Logo& logo, DrawLayer layer, bool back, Point centre, double degrees = 0);

}  // namespace ctrlboard::core
