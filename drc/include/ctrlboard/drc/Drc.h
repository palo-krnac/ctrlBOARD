#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::drc {

struct Violation {
    // "clearance", "short", "edge_clearance", "outside_board", "track_width",
    // "via_drill", "unconnected"
    std::string type;
    std::string message;
    core::Point at;
    int layer = -1;         // -1 = not tied to one layer
    double actualMm = 0;    // measured value
    double requiredMm = 0;  // value the rules ask for
};

struct Report {
    std::vector<Violation> violations;
    int unconnected = 0;  // missing connections (also listed as violations)
    bool clean() const { return violations.empty(); }
};

// Checks the whole board against its rules.
Report check(const core::Board& board);

// True when `point` is inside the closed polygon.
bool insidePolygon(core::Vec2 point, const std::vector<core::Point>& polygon);

}  // namespace ctrlboard::drc
