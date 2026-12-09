#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::drc {

struct Violation {
    // One of checkTypes().
    std::string type;
    core::Severity severity = core::Severity::Error;
    std::string message;
    core::Point at;
    int layer = -1;         // -1 = not tied to one layer
    double actualMm = 0;    // measured value
    double requiredMm = 0;  // value the rules ask for
};

struct Report {
    std::vector<Violation> violations;
    int unconnected = 0;  // missing connections (also listed as violations)
    int excluded = 0;     // findings left out because the rules list them as looked at and in order
    bool clean() const { return violations.empty(); }
    int errors() const;
    int warnings() const;
};

// Every kind of finding the check knows, with what it means and how much it
// weighs unless the rules of the board say otherwise.
struct CheckType {
    const char* type;
    const char* meaning;
    core::Severity severity;
};
const std::vector<CheckType>& checkTypes();
core::Severity severityOf(const core::Board& board, const std::string& type);

// The rooms of parts that stand in each other: the four corners of each
// courtyard box that overlaps another one on its side of the board. For
// showing where parts collide while they are placed.
struct CourtyardClash {
    int footprint = -1;
    bool back = false;
    core::Vec2 corners[4];
};
std::vector<CourtyardClash> courtyardClashes(const core::Board& board);

// Checks the whole board against its rules. Findings the rules say to ignore are left out.
Report check(const core::Board& board);

}  // namespace ctrlboard::drc
