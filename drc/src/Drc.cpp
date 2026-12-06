#include "ctrlboard/drc/Drc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ctrlboard/core/Copper.h"

namespace ctrlboard::drc {
namespace {

using core::CopperItem;
using core::Point;
using core::Shape;
using core::Vec2;

// Measured gaps are compared with a tolerance of one nanometre, the
// resolution of the board, so a gap that is exactly the rule passes.
constexpr double kTolerance = 1.0;

std::string mm(double nanometres) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.3f mm", nanometres / 1e6);
    return buffer;
}

Point centreOf(const Shape& shape) {
    return {static_cast<core::Coord>(std::llround((shape.min().x + shape.max().x) / 2)),
            static_cast<core::Coord>(std::llround((shape.min().y + shape.max().y) / 2))};
}

Point between(const Shape& a, const Shape& b) {
    const Point p = centreOf(a);
    const Point q = centreOf(b);
    return {(p.x + q.x) / 2, (p.y + q.y) / 2};
}

bool boxesNear(const Shape& a, const Shape& b, double gap) {
    return a.min().x - gap <= b.max().x && b.min().x - gap <= a.max().x &&
           a.min().y - gap <= b.max().y && b.min().y - gap <= a.max().y;
}

}  // namespace

Report check(const core::Board& board) {
    Report report;
    const std::vector<CopperItem> items = core::collectCopper(board);
    const double clearance = static_cast<double>(board.rules.clearance);

    // Copper of different nets: too close, or touching.
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            const CopperItem& a = items[i];
            const CopperItem& b = items[j];
            if (a.net == b.net && a.net != 0) {
                continue;
            }
            // Unconnected pads of one footprint are left alone: their spacing
            // belongs to the footprint, not to the layout.
            if (a.net == 0 && b.net == 0 && a.kind == CopperItem::Kind::Pad &&
                b.kind == CopperItem::Kind::Pad && a.index == b.index) {
                continue;
            }
            if (!a.sharesLayer(b) || !boxesNear(a.shape, b.shape, clearance)) {
                continue;
            }
            const double gap = core::distance(a.shape, b.shape);
            if (gap + kTolerance >= clearance) {
                continue;
            }
            Violation violation;
            violation.type = gap <= kTolerance ? "short" : "clearance";
            violation.at = between(a.shape, b.shape);
            violation.layer = a.layer >= 0 ? a.layer : b.layer;
            violation.actualMm = gap / 1e6;
            violation.requiredMm = clearance / 1e6;
            violation.message = core::describe(board, a) + " (" + board.nets[a.net].name + ") and " +
                                core::describe(board, b) + " (" + board.nets[b.net].name + ") are " +
                                (gap <= kTolerance ? "touching" : mm(gap) + " apart") + ", rule is " +
                                mm(clearance);
            report.violations.push_back(violation);
        }
    }

    // Copper against the board edge.
    if (board.outline.size() >= 3) {
        const double edge = static_cast<double>(board.rules.edgeClearance);
        for (const CopperItem& item : items) {
            const Point centre = centreOf(item.shape);
            if (!core::insidePolygon(core::toVec(centre), board.outline)) {
                report.violations.push_back({"outside_board",
                    core::describe(board, item) + " is outside the board outline", centre, item.layer, 0, 0});
                continue;
            }
            double gap = 1e300;
            for (std::size_t e = 0; e < board.outline.size(); ++e) {
                const Shape side = Shape::capsule(core::toVec(board.outline[e]),
                    core::toVec(board.outline[(e + 1) % board.outline.size()]), 0);
                gap = std::min(gap, core::distance(item.shape, side));
            }
            if (gap + kTolerance < edge) {
                report.violations.push_back({"edge_clearance",
                    core::describe(board, item) + " is " + mm(gap) + " from the board edge, rule is " + mm(edge),
                    centre, item.layer, gap / 1e6, edge / 1e6});
            }
        }
    }

    // Copper against holes without copper (mounting holes).
    const double holeGap = static_cast<double>(board.rules.edgeClearance);
    for (const Shape& hole : core::mechanicalHoles(board)) {
        for (const CopperItem& item : items) {
            if (!boxesNear(item.shape, hole, holeGap)) {
                continue;
            }
            const double gap = core::distance(item.shape, hole);
            if (gap + kTolerance < holeGap) {
                report.violations.push_back({"hole_clearance",
                    core::describe(board, item) + " is " + mm(gap) + " from a hole without copper, rule is " + mm(holeGap),
                    centreOf(hole), item.layer, gap / 1e6, holeGap / 1e6});
            }
        }
    }

    for (std::size_t t = 0; t < board.tracks.size(); ++t) {
        const core::Track& track = board.tracks[t];
        if (track.width < board.rules.minTrackWidth) {
            report.violations.push_back({"track_width",
                "track " + std::to_string(t) + " is " + mm(static_cast<double>(track.width)) +
                    " wide, minimum is " + mm(static_cast<double>(board.rules.minTrackWidth)),
                track.a, track.layer, core::toMm(track.width), core::toMm(board.rules.minTrackWidth)});
        }
    }
    for (std::size_t v = 0; v < board.vias.size(); ++v) {
        const core::Via& via = board.vias[v];
        if (via.drill < board.rules.minViaDrill) {
            report.violations.push_back({"via_drill",
                "via " + std::to_string(v) + " has a " + mm(static_cast<double>(via.drill)) +
                    " drill, minimum is " + mm(static_cast<double>(board.rules.minViaDrill)),
                via.position, -1, core::toMm(via.drill), core::toMm(board.rules.minViaDrill)});
        }
    }

    for (const core::Airwire& wire : core::findAirwires(board)) {
        const core::Footprint& from = board.footprints[wire.fromFootprint];
        const core::Footprint& to = board.footprints[wire.toFootprint];
        report.violations.push_back({"unconnected",
            "net " + board.nets[wire.net].name + ": " + from.reference + "." + from.pads[wire.fromPad].name +
                " is not connected to " + to.reference + "." + to.pads[wire.toPad].name,
            wire.from, -1, 0, 0});
        ++report.unconnected;
    }
    return report;
}

}  // namespace ctrlboard::drc
