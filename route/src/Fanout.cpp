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
    bool through = false;   // a pad through every layer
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

// The pads of a part, the pad under the body set apart, and the rows and columns they stand in.
struct Layout {
    std::vector<PadAt> pads, outer, under;   // all, those around, the pad(s) under the body
    std::vector<Coord> columns, rows;
    double middleX = 0, middleY = 0;
    bool grid = false;
};

const Coord kTolerance = core::fromMm(0.01);

bool lay(const core::Board& board, int footprint, Layout& out, std::vector<std::string>& notes) {
    const core::Footprint& part = board.footprints[static_cast<std::size_t>(footprint)];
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
        p.through = item.layer < 0;
        p.shape = item.shape;
        const Vec2 low = item.shape.min(), high = item.shape.max();
        p.area = (high.x - low.x) * (high.y - low.y);
        // A pad through every layer is listed once.
        if (std::none_of(out.pads.begin(), out.pads.end(), [&](const PadAt& known) { return known.index == p.index; })) out.pads.push_back(p);
    }
    if (out.pads.size() < 4) {
        notes.push_back("the part has too few pads to fan out");
        return false;
    }
    // The pad under the body: much larger than the others, near the middle.
    std::vector<double> areas;
    for (const PadAt& p : out.pads) areas.push_back(p.area);
    std::nth_element(areas.begin(), areas.begin() + static_cast<long>(areas.size() / 2), areas.end());
    const double typical = areas[areas.size() / 2];
    for (const PadAt& p : out.pads) {
        (p.area > 4 * typical && out.pads.size() > 4 ? out.under : out.outer).push_back(p);
    }
    std::vector<Coord> xs, ys;
    for (const PadAt& p : out.outer) xs.push_back(p.local.x), ys.push_back(p.local.y);
    out.columns = distinct(xs, kTolerance);
    out.rows = distinct(ys, kTolerance);
    out.middleX = (static_cast<double>(out.columns.front()) + static_cast<double>(out.columns.back())) / 2;
    out.middleY = (static_cast<double>(out.rows.front()) + static_cast<double>(out.rows.back())) / 2;
    out.grid = out.columns.size() >= 3 && out.rows.size() >= 3 && out.outer.size() * 2 >= out.columns.size() * out.rows.size();
    return true;
}

// Whether a circle of this radius around the point lies inside the shape.
bool holds(const core::Shape& shape, Vec2 centre, double radius) {
    if (shape.kind == core::Shape::Kind::Rect) {
        const Vec2 low = shape.min(), high = shape.max();
        return centre.x - radius >= low.x && centre.x + radius <= high.x && centre.y - radius >= low.y && centre.y + radius <= high.y;
    }
    if (shape.kind == core::Shape::Kind::Polygon) {
        if (shape.points.size() < 3) return false;
        bool inside = false;
        for (std::size_t i = 0, j = shape.points.size() - 1; i < shape.points.size(); j = i++) {
            const Vec2 a = shape.points[i], b = shape.points[j];
            if ((a.y > centre.y) != (b.y > centre.y) && centre.x < (b.x - a.x) * (centre.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
            if (core::pointSegmentDistance(centre, a, b) < radius) return false;
        }
        return inside;
    }
    return core::pointSegmentDistance(centre, shape.a, shape.b) + radius <= shape.r;
}

}   // namespace

bool isBallGrid(const core::Board& board, int footprint) {
    if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size())) return false;
    Layout layout;
    std::vector<std::string> notes;
    return lay(board, footprint, layout, notes) && layout.grid;
}

FanoutResult fanout(core::Board& board, int footprint, const FanoutOptions& options) {
    FanoutResult result;
    if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size())) {
        result.notes.push_back("there is no such part");
        return result;
    }
    const core::Footprint& part = board.footprints[static_cast<std::size_t>(footprint)];
    Layout layout;
    if (!lay(board, footprint, layout, result.notes)) return result;
    const std::vector<PadAt>& outer = layout.outer;
    if (!layout.under.empty() && !options.thermalVias) result.notes.push_back("the pad under the body was left alone");
    const std::vector<Coord>& columns = layout.columns;
    const std::vector<Coord>& rows = layout.rows;
    const double middleX = layout.middleX, middleY = layout.middleY;
    const bool grid = layout.grid;
    const Coord tolerance = kTolerance;
    result.kind = grid ? "bga" : "row";

    const bool microReady = board.copperLayers > 2 && board.rules.microViaDiameter > 0 && board.rules.microViaDrill > 0;
    if (options.microVias && !microReady) {
        result.notes.push_back("micro vias need a board of more than two layers whose rules give their size (Board Setup)");
        return result;
    }
    const Coord viaDiameter = options.viaDiameter > 0 ? options.viaDiameter : options.microVias ? board.rules.microViaDiameter : board.viaSizeAt(0, part.position).first;
    const Coord viaDrill = options.viaDrill > 0 ? options.viaDrill : options.microVias ? board.rules.microViaDrill : board.viaSizeAt(0, part.position).second;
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
    // A via of the options for a pad: through the board, or a micro via from the pad's layer to the next.
    const auto viaFor = [&](const PadAt& p, Point at, bool micro) {
        core::Via v;
        v.net = p.net;
        v.position = at;
        v.diameter = viaDiameter;
        v.drill = viaDrill;
        if (micro) core::setViaLayers(work, v, p.layer, p.layer == 0 ? 1 : p.layer - 1);
        return v;
    };
    // Whether a via keeps the rules on every layer it reaches.
    const auto viaClear = [&](const core::Board& trial, const core::Via& v) {
        for (int layer = core::viaFirstLayer(trial, v); layer <= core::viaLastLayer(trial, v); ++layer) {
            if (!trackIsClear(trial, v.net, layer, v.position, v.position, v.diameter)) return false;
        }
        return true;
    };
    int tooLarge = 0;
    // A track from the pad and a via at its end (or the via in the pad), when both keep the rules against
    // everything laid so far.
    const auto tryLay = [&](const PadAt& p, Point via) {
        const bool micro = options.microVias && !p.through;
        if (options.viaInPad) {
            // In the pad: as wide as the pad at most, so it does not reach past it.
            const Vec2 low = p.shape.min(), high = p.shape.max();
            if (static_cast<double>(viaDiameter) > std::min(high.x - low.x, high.y - low.y) + 1) {
                ++tooLarge;
                return false;
            }
            core::Board trial = work;
            trial.vias.push_back(viaFor(p, p.at, micro));
            if (!viaClear(trial, trial.vias.back())) return false;
            work = std::move(trial);
            return true;
        }
        Coord width = work.trackWidthOn(p.net, p.layer);
        for (int attempt = 0; attempt < 2; ++attempt) {
            core::Board trial = work;
            trial.vias.push_back(viaFor(p, via, micro));
            trial.tracks.push_back({p.net, p.layer, p.at, via, width});
            const bool clear = trackIsClear(trial, p.net, p.layer, p.at, via, width) && viaClear(trial, trial.vias.back());
            if (clear) {
                work = std::move(trial);
                return true;
            }
            // Between close pads at the narrowest width the rules allow.
            if (board.rules.neckWidthUsed() <= 0 || board.rules.neckWidthUsed() >= width) break;
            width = board.rules.neckWidthUsed();
        }
        return false;
    };
    const auto laid = [&] {
        ++result.vias;
        if (!options.viaInPad) ++result.tracks;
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
                laid();
            } else {
                ++result.skipped;
            }
        }
        if (result.skipped > 0) result.notes.push_back(options.viaInPad ? "some balls got no via: it is wider than the ball, comes too close to another net, or they were joined already"
                                                                         : "some balls got no via: a via of the rules does not fit between four balls, or they were joined already");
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
                bool done = false;
                for (const double out : {first, second}) {
                    if (tryLay(p, rounded({p.at.x + n.x * out, p.at.y + n.y * out}))) {
                        done = true;
                        break;
                    }
                    if (options.viaInPad) break;   // the pad has one middle
                }
                if (done) {
                    laid();
                } else {
                    ++result.skipped;
                }
            }
        }
        if (result.skipped > 0) result.notes.push_back(options.viaInPad ? "some pads got no via: it is wider than the pad, comes too close to another net, or they were joined already"
                                                                         : "some pads got no via: no room beyond the pad, or they were joined already");
    }
    if (tooLarge > 0) result.notes.push_back("some pads are narrower than the via: no via was put into them");

    // Vias through the pad under the body, in a grid inside it, to take its heat down.
    if (options.thermalVias) {
        const Coord thermalDiameter = options.viaDiameter > 0 ? options.viaDiameter : board.rules.viaDiameter;
        const Coord thermalDrill = options.viaDrill > 0 ? options.viaDrill : board.rules.viaDrill;
        const double pitch = static_cast<double>(std::max(options.thermalPitch, thermalDrill + board.rules.holeToHole));
        for (const PadAt& p : layout.under) {
            if (p.net <= 0) continue;
            const Vec2 low = p.shape.min(), high = p.shape.max();
            const double r = static_cast<double>(thermalDiameter) / 2;
            const int nx = static_cast<int>(std::floor((high.x - low.x - 2 * r) / pitch)) + 1;
            const int ny = static_cast<int>(std::floor((high.y - low.y - 2 * r) / pitch)) + 1;
            const Vec2 centre{(low.x + high.x) / 2, (low.y + high.y) / 2};
            for (int i = 0; i < nx; ++i) {
                for (int j = 0; j < ny; ++j) {
                    const Vec2 at{centre.x + (i - (nx - 1) / 2.0) * pitch, centre.y + (j - (ny - 1) / 2.0) * pitch};
                    if (!holds(p.shape, at, r)) continue;
                    core::Board trial = work;
                    core::Via v;
                    v.net = p.net;
                    v.position = rounded(at);
                    v.diameter = thermalDiameter;
                    v.drill = thermalDrill;
                    trial.vias.push_back(v);
                    if (!viaClear(trial, v)) continue;
                    work = std::move(trial);
                    ++result.thermalVias;
                    ++result.vias;
                }
            }
        }
        if (layout.under.empty()) result.notes.push_back("the part has no pad under the body for thermal vias");
    }
    if (result.vias > 0) {
        if (options.viaInPad) result.notes.push_back("vias in pads: the board maker must fill and cap them (IPC-4761 type VII)");
        if (options.microVias) result.notes.push_back("micro vias from the layer of the pads to the next one");
        board = std::move(work);
        if (!board.zones.empty()) core::fillZones(board);
    }
    return result;
}

FanoutResult fanoutForRouting(core::Board& board, int footprint) {
    core::Board dogBones = board;
    FanoutResult result = fanout(dogBones, footprint);
    if (result.kind != "bga") return result;
    const bool microReady = board.copperLayers > 2 && board.rules.microViaDiameter > 0 && board.rules.microViaDrill > 0;
    if (result.skipped > 0 && microReady) {
        // The vias of the rules do not fit between the balls: a micro via in each ball, if that gets more out.
        FanoutOptions inPad;
        inPad.viaInPad = true;
        inPad.microVias = true;
        core::Board micro = board;
        FanoutResult inPads = fanout(micro, footprint, inPad);
        if (inPads.vias > result.vias) {
            inPads.notes.insert(inPads.notes.begin(), "the vias of the rules do not fit between the balls: a micro via in each ball");
            board = std::move(micro);
            return inPads;
        }
    }
    board = std::move(dogBones);
    return result;
}

}   // namespace ctrlboard::route
