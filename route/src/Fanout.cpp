#include "ctrlboard/route/Fanout.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using core::Coord;
using core::Point;
using core::Vec2;

namespace {

struct PadAt {
    int index = 0;   // in the footprint
    int net = 0;
    Point local, at;   // in the footprint's own coordinates and on the board
    int layer = 0;     // copper layer of a surface pad; the first one for a pad through all
    core::Shape shape;
    double area = 0;
};

Point rounded(Vec2 v) { return {static_cast<Coord>(std::llround(v.x)), static_cast<Coord>(std::llround(v.y))}; }

// The distinct values of a list, closer than `tolerance` taken as one.
std::vector<Coord> distinct(std::vector<Coord> values, Coord tolerance) {
    std::sort(values.begin(), values.end());
    std::vector<Coord> out;
    for (Coord v : values) {
        if (out.empty() || v - out.back() > tolerance) out.push_back(v);
    }
    return out;
}

Coord smallestStep(const std::vector<Coord>& sorted) {
    Coord step = 0;
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        const Coord d = sorted[i] - sorted[i - 1];
        if (step == 0 || d < step) step = d;
    }
    return step;
}

}   // namespace

FanoutResult fanout(core::Board& board, int footprint, const FanoutOptions& options) {
    FanoutResult result;
    if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size())) {
        result.notes.push_back("there is no such part");
        return result;
    }
    const core::Footprint& part = board.footprints[static_cast<std::size_t>(footprint)];
    std::vector<PadAt> pads;
    for (const core::CopperItem& item : core::collectCopper(board)) {
        if (item.kind != core::CopperItem::Kind::Pad || item.index != footprint) continue;
        const core::Pad& pad = part.pads[static_cast<std::size_t>(item.padIndex)];
        if (pad.type == core::PadType::Mechanical) continue;
        PadAt p;
        p.index = item.padIndex;
        p.net = pad.net;
        p.local = pad.offset;
        p.at = core::padPosition(part, pad);
        p.layer = item.layer >= 0 ? item.layer : 0;
        p.shape = item.shape;
        const Vec2 low = item.shape.min(), high = item.shape.max();
        p.area = (high.x - low.x) * (high.y - low.y);
        // A pad through every layer is listed once.
        if (std::none_of(pads.begin(), pads.end(), [&](const PadAt& known) { return known.index == p.index; })) pads.push_back(p);
    }
    if (pads.size() < 4) {
        result.notes.push_back("the part has too few pads to fan out");
        return result;
    }
    // The pad under the body: much larger than the others, near the middle.
    std::vector<double> areas;
    for (const PadAt& p : pads) areas.push_back(p.area);
    std::nth_element(areas.begin(), areas.begin() + static_cast<long>(areas.size() / 2), areas.end());
    const double typical = areas[areas.size() / 2];
    std::vector<PadAt> outer;
    for (const PadAt& p : pads) {
        if (p.area > 4 * typical && pads.size() > 4) continue;
        outer.push_back(p);
    }
    if (outer.size() < pads.size()) result.notes.push_back("the pad under the body was left alone");

    // Where the part is: its middle, from the pads.
    std::vector<Coord> xs, ys;
    for (const PadAt& p : outer) xs.push_back(p.local.x), ys.push_back(p.local.y);
    const Coord tolerance = core::fromMm(0.01);
    const std::vector<Coord> columns = distinct(xs, tolerance), rows = distinct(ys, tolerance);
    const double middleX = (static_cast<double>(columns.front()) + static_cast<double>(columns.back())) / 2;
    const double middleY = (static_cast<double>(rows.front()) + static_cast<double>(rows.back())) / 2;
    const bool grid = columns.size() >= 3 && rows.size() >= 3 && outer.size() * 2 >= columns.size() * rows.size();
    result.kind = grid ? "bga" : "row";

    const Coord viaDiameter = options.viaDiameter > 0 ? options.viaDiameter : board.rules.viaDiameter;
    const Coord viaDrill = options.viaDrill > 0 ? options.viaDrill : board.rules.viaDrill;
    core::Board work = board;
    // A direction of the footprint's own coordinates on the board.
    const auto onBoard = [&](Vec2 local) {
        const Point a = core::footprintPoint(part, {0, 0});
        const Point b = core::footprintPoint(part, rounded({local.x * 1e6, local.y * 1e6}));
        const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length = std::hypot(dx, dy);
        return Vec2{dx / length, dy / length};
    };
    const auto joined = [&](const PadAt& p) {
        for (const core::Track& track : board.tracks) {
            if (track.net == p.net && (core::distance(core::toVec(track.a), p.shape) <= 0 || core::distance(core::toVec(track.b), p.shape) <= 0)) return true;
        }
        for (const core::Via& via : board.vias) {
            if (via.net == p.net && core::distance(core::toVec(via.position), p.shape) <= 0) return true;
        }
        return false;
    };
    // A track from the pad and a via at its end, when both keep the rules against everything laid so far.
    const auto tryLay = [&](const PadAt& p, Point via) {
        Coord width = work.trackWidthOn(p.net, p.layer);
        for (int attempt = 0; attempt < 2; ++attempt) {
            core::Board trial = work;
            core::Via v;
            v.net = p.net;
            v.position = via;
            v.diameter = viaDiameter;
            v.drill = viaDrill;
            trial.vias.push_back(v);
            trial.tracks.push_back({p.net, p.layer, p.at, via, width});
            bool clear = trackIsClear(trial, p.net, p.layer, p.at, via, width);
            for (int layer = 0; clear && layer < trial.copperLayers; ++layer) clear = trackIsClear(trial, p.net, layer, via, via, viaDiameter);
            if (clear) {
                work = std::move(trial);
                return true;
            }
            // Between close pads at the narrowest width the rules allow.
            if (board.rules.minTrackWidth <= 0 || board.rules.minTrackWidth >= width) break;
            width = board.rules.minTrackWidth;
        }
        return false;
    };

    if (grid) {
        const Coord stepX = smallestStep(columns), stepY = smallestStep(rows);
        for (const PadAt& p : outer) {
            if (p.net <= 0) continue;
            const int ix = static_cast<int>(std::lower_bound(columns.begin(), columns.end(), p.local.x - tolerance) - columns.begin());
            const int iy = static_cast<int>(std::lower_bound(rows.begin(), rows.end(), p.local.y - tolerance) - rows.begin());
            const int ring = std::min({ix, iy, static_cast<int>(columns.size()) - 1 - ix, static_cast<int>(rows.size()) - 1 - iy});
            if (ring < options.outerRings) continue;
            if (options.skipConnected && joined(p)) {
                ++result.skipped;
                continue;
            }
            // Towards the corner of its quarter: away from the middle.
            const double sx = static_cast<double>(p.local.x) >= middleX ? 1 : -1, sy = static_cast<double>(p.local.y) >= middleY ? 1 : -1;
            const Point local =
                rounded({static_cast<double>(p.local.x) + sx * static_cast<double>(stepX) / 2, static_cast<double>(p.local.y) + sy * static_cast<double>(stepY) / 2});
            const Point via = core::footprintPoint(part, local);
            if (tryLay(p, via)) {
                ++result.vias;
                ++result.tracks;
            } else {
                ++result.skipped;
            }
        }
        if (result.skipped > 0) result.notes.push_back("some balls got no via: a via of the rules does not fit between four balls, or they were joined already");
    } else {
        // Each pad on the side it is nearest to, out from that side; along a side every other via further out.
        std::map<int, std::vector<const PadAt*>> sides;   // 0 right, 1 top, 2 left, 3 bottom (own coordinates)
        for (const PadAt& p : outer) {
            const double toSide[4] = {static_cast<double>(columns.back() - p.local.x), static_cast<double>(rows.back() - p.local.y),
                                      static_cast<double>(p.local.x - columns.front()), static_cast<double>(p.local.y - rows.front())};
            sides[static_cast<int>(std::min_element(toSide, toSide + 4) - toSide)].push_back(&p);
        }
        for (auto& [side, list] : sides) {
            std::sort(list.begin(), list.end(), [&](const PadAt* a, const PadAt* b) { return side % 2 == 0 ? a->local.y < b->local.y : a->local.x < b->local.x; });
            const Vec2 n = onBoard({side == 0 ? 1.0 : side == 2 ? -1.0 : 0.0, side == 1 ? 1.0 : side == 3 ? -1.0 : 0.0});
            for (std::size_t i = 0; i < list.size(); ++i) {
                const PadAt& p = *list[i];
                if (p.net <= 0) continue;
                if (options.skipConnected && joined(p)) {
                    ++result.skipped;
                    continue;
                }
                // How far the pad reaches out, then the via clear of it; the second row one via further.
                double reach = 0;
                const Vec2 low = p.shape.min(), high = p.shape.max();
                for (const Vec2 corner : {low, high, Vec2{low.x, high.y}, Vec2{high.x, low.y}}) {
                    reach = std::max(reach, (corner.x - static_cast<double>(p.at.x)) * n.x + (corner.y - static_cast<double>(p.at.y)) * n.y);
                }
                const double near = reach + static_cast<double>(board.rules.clearance + viaDiameter / 2);
                const double far = near + static_cast<double>(viaDiameter + board.rules.clearance);
                const double first = i % 2 == 0 ? near : far, second = i % 2 == 0 ? far : near;
                bool laid = false;
                for (const double out : {first, second}) {
                    if (tryLay(p, rounded({p.at.x + n.x * out, p.at.y + n.y * out}))) {
                        laid = true;
                        break;
                    }
                }
                if (laid) {
                    ++result.vias;
                    ++result.tracks;
                } else {
                    ++result.skipped;
                }
            }
        }
        if (result.skipped > 0) result.notes.push_back("some pads got no via: no room beyond the pad, or they were joined already");
    }
    if (result.vias > 0) {
        board = std::move(work);
        if (!board.zones.empty()) core::fillZones(board);
    }
    return result;
}

}   // namespace ctrlboard::route
