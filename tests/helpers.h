#pragma once

#include <string>

#include "ctrlboard/core/Board.h"

namespace test {

using namespace ctrlboard::core;

// A two-pad surface-mount part, about the size of an 0603 resistor.
inline Footprint chip(const std::string& reference, double x, double y, double rotation = 0) {
    Footprint footprint;
    footprint.reference = reference;
    footprint.name = "R_0603";
    footprint.position = {fromMm(x), fromMm(y)};
    footprint.rotation = rotation;
    for (int i = 0; i < 2; ++i) {
        Pad pad;
        pad.name = std::to_string(i + 1);
        pad.offset = {fromMm(i == 0 ? -0.8 : 0.8), 0};
        pad.width = fromMm(0.8);
        pad.height = fromMm(0.9);
        footprint.pads.push_back(pad);
    }
    return footprint;
}

// A single square surface-mount pad.
inline Footprint testPoint(const std::string& reference, double x, double y, double size = 0.6) {
    Footprint footprint;
    footprint.reference = reference;
    footprint.name = "TP";
    footprint.position = {fromMm(x), fromMm(y)};
    Pad pad;
    pad.name = "1";
    pad.width = pad.height = fromMm(size);
    footprint.pads.push_back(pad);
    return footprint;
}

inline void connect(Board& board, const std::string& net, const std::string& reference, const std::string& pad) {
    const int index = board.addNet(net);
    for (Pad& candidate : board.footprints[board.findFootprint(reference)].pads) {
        if (candidate.name == pad) {
            candidate.net = index;
        }
    }
}

inline void wall(Board& board, double x1, double y1, double x2, double y2) {
    board.tracks.push_back({board.addNet("WALL"), 0, {fromMm(x1), fromMm(y1)}, {fromMm(x2), fromMm(y2)}, fromMm(0.3)});
}

}  // namespace test
