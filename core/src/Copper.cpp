#include "ctrlboard/core/Copper.h"

#include "BoxGrid.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

namespace ctrlboard::core {
namespace {

int findRoot(std::vector<int>& parent, int i) {
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

}  // namespace

Shape padShape(const Footprint& footprint, const Pad& pad) {
    const Vec2 centre = toVec(padPosition(footprint, pad));
    const double w = static_cast<double>(pad.width);
    const double h = static_cast<double>(pad.height);
    const double angle = padRotation(footprint, pad);

    if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) {
        std::vector<Vec2> corners;
        for (Point p : padCorners(footprint, pad)) corners.push_back(toVec(p));
        return Shape::polygon(corners);
    }
    if (pad.shape == PadShape::Circle || (pad.shape == PadShape::Oval && w == h)) {
        return Shape::circle(centre, std::min(w, h) / 2);
    }
    if (pad.shape == PadShape::Oval) {
        // A stadium: a segment along the long side, thickened by half the short side.
        const double radius = std::min(w, h) / 2;
        const double half = (std::max(w, h) - std::min(w, h)) / 2;
        const double direction = (angle + (w >= h ? 0.0 : 90.0)) * 3.14159265358979323846 / 180.0;
        const Vec2 d = {std::cos(direction) * half, std::sin(direction) * half};
        return Shape::capsule({centre.x - d.x, centre.y - d.y}, {centre.x + d.x, centre.y + d.y}, radius);
    }
    // Rectangles at multiples of 90 degrees are boxes. At any other angle a plain rectangle is the
    // polygon of its four corners, and one with round corners the polygon around its outline.
    const double quarter = std::fmod(angle, 180.0);
    const double corner = pad.shape == PadShape::RoundRect ? std::clamp(pad.cornerRatio, 0.0, 0.5) * std::min(w, h) : 0.0;
    if (std::abs(quarter) < 1e-6 || std::abs(quarter - 180.0) < 1e-6) {
        return Shape::roundRect({centre.x - w / 2, centre.y - h / 2}, {centre.x + w / 2, centre.y + h / 2}, corner);
    }
    if (std::abs(quarter - 90.0) < 1e-6) {
        return Shape::roundRect({centre.x - h / 2, centre.y - w / 2}, {centre.x + h / 2, centre.y + w / 2}, corner);
    }
    if (corner <= 0) {
        std::vector<Vec2> corners;
        for (Point p : padCorners(footprint, pad)) corners.push_back(toVec(p));
        return Shape::polygon(corners);
    }
    // Round corners at any other angle: the outline itself, each corner an arc of six short sides laid
    // around the true arc, so the shape is never smaller than the pad and larger by under a hundredth
    // of the corner radius.
    const double pi = 3.14159265358979323846;
    const double turn = angle * pi / 180.0, cosTurn = std::cos(turn), sinTurn = std::sin(turn);
    const int steps = 6;
    const double step = pi / 2 / steps, around = corner / std::cos(step / 2);
    const double middles[4][2] = {{w / 2 - corner, h / 2 - corner}, {-(w / 2 - corner), h / 2 - corner},
                                  {-(w / 2 - corner), -(h / 2 - corner)}, {w / 2 - corner, -(h / 2 - corner)}};
    std::vector<Vec2> outline;
    for (int quarterTurn = 0; quarterTurn < 4; ++quarterTurn) {
        for (int k = 0; k < steps; ++k) {
            const double at = quarterTurn * pi / 2 + (k + 0.5) * step;
            const double x = middles[quarterTurn][0] + around * std::cos(at), y = middles[quarterTurn][1] + around * std::sin(at);
            outline.push_back({centre.x + x * cosTurn - y * sinTurn, centre.y + x * sinTurn + y * cosTurn});
        }
    }
    return Shape::polygon(outline);
}

std::vector<CopperItem> collectCopper(const Board& board, bool pours) {
    std::vector<CopperItem> items;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        for (std::size_t p = 0; p < footprint.pads.size(); ++p) {
            const Pad& pad = footprint.pads[p];
            if (pad.type == PadType::Mechanical) {
                continue;
            }
            CopperItem item;
            item.kind = CopperItem::Kind::Pad;
            item.net = pad.net;
            item.layer = padLayer(board, footprint, pad);
            item.shape = padShape(footprint, pad);
            item.index = static_cast<int>(f);
            item.padIndex = static_cast<int>(p);
            items.push_back(item);
        }
    }
    for (std::size_t t = 0; t < board.tracks.size(); ++t) {
        const Track& track = board.tracks[t];
        CopperItem item;
        item.kind = CopperItem::Kind::Track;
        item.net = track.net;
        item.layer = track.layer;
        item.index = static_cast<int>(t);
        if (track.bow == 0) {
            item.shape = Shape::capsule(toVec(track.a), toVec(track.b), static_cast<double>(track.width) / 2);
            items.push_back(item);
            continue;
        }
        // An arc: a piece of copper for each short chord of it, all of the same track.
        const std::vector<Point> way = trackPoints(track);
        for (std::size_t i = 1; i < way.size(); ++i) {
            item.shape = Shape::capsule(toVec(way[i - 1]), toVec(way[i]), static_cast<double>(track.width) / 2);
            items.push_back(item);
        }
    }
    for (std::size_t v = 0; v < board.vias.size(); ++v) {
        const Via& via = board.vias[v];
        CopperItem item;
        item.kind = CopperItem::Kind::Via;
        item.net = via.net;
        item.layer = -1;
        if (!viaIsThrough(board, via)) {
            item.firstLayer = viaFirstLayer(board, via);
            item.lastLayer = viaLastLayer(board, via);
        }
        item.shape = Shape::circle(toVec(via.position), static_cast<double>(via.diameter) / 2);
        item.index = static_cast<int>(v);
        items.push_back(item);
    }
    for (std::size_t z = 0; pours && z < board.zones.size(); ++z) {
        const Zone& zone = board.zones[z];
        for (std::size_t f = 0; f < zone.fill.size(); ++f) {
            CopperItem item;
            item.kind = CopperItem::Kind::Zone;
            item.net = zone.net;
            item.layer = zone.layer;
            item.shape = Shape::capsule(toVec(zone.fill[f].first), toVec(zone.fill[f].second),
                                        static_cast<double>(zone.minWidth) / 2);
            item.index = static_cast<int>(z);
            item.padIndex = static_cast<int>(f);
            items.push_back(item);
        }
    }
    return items;
}

std::vector<Shape> mechanicalHoles(const Board& board) {
    std::vector<Shape> holes;
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.type == PadType::Mechanical && pad.drill > 0) {
                const PadHole hole = padHole(footprint, pad);
                holes.push_back(Shape::capsule(toVec(hole.a), toVec(hole.b), static_cast<double>(hole.width) / 2));
            }
        }
    }
    return holes;
}

std::string describe(const Board& board, const CopperItem& item) {
    switch (item.kind) {
        case CopperItem::Kind::Pad: {
            const Footprint& footprint = board.footprints[item.index];
            return "pad " + footprint.reference + "." + footprint.pads[item.padIndex].name;
        }
        case CopperItem::Kind::Track:
            return "track " + std::to_string(item.index);
        case CopperItem::Kind::Via:
            return "via " + std::to_string(item.index);
        case CopperItem::Kind::Zone:
            return "zone " + std::to_string(item.index);
    }
    return {};
}

Connectivity findConnectivity(const Board& board) { return findConnectivity(board, -1); }

Connectivity findConnectivity(const Board& board, int onlyNet) {
    Connectivity result;
    result.items = collectCopper(board);
    const int count = static_cast<int>(result.items.size());
    std::vector<int> parent(count);
    std::iota(parent.begin(), parent.end(), 0);

    // Only copper of the same net is joined here: copper of different nets
    // that touches is a short circuit, which the design rule check reports.
    std::map<int, std::vector<int>> byNet;
    for (int i = 0; i < count; ++i) {
        if (result.items[i].net > 0 && (onlyNet < 0 || result.items[i].net == onlyNet)) {
            byNet[result.items[i].net].push_back(i);
        }
    }
    // The boxes of the shapes once (a polygon's box walks all its corners).
    std::vector<Vec2> low(count), high(count);
    for (int i = 0; i < count; ++i) {
        low[i] = result.items[i].shape.min();
        high[i] = result.items[i].shape.max();
    }
    for (const auto& [net, members] : byNet) {
        // Pairs whose boxes meet. They are joined in the order every pair used to be tried in, so that each group keeps
        // the same root whatever finds the pairs, and what is built on the groups (airwires) stays the same. Two that
        // are in one group already are not measured again: of a pour nearly all are.
        if (members.size() < 2) continue;
        double extent = 0;
        for (int i : members) extent += std::max(high[i].x - low[i].x, high[i].y - low[i].y);
        BoxGrid grid(std::clamp(extent / static_cast<double>(members.size()), 0.2e6, 5e6), members.size());
        for (std::size_t m = 0; m < members.size(); ++m) grid.add(static_cast<int>(m), low[members[m]], high[members[m]]);
        for (std::size_t a = 0; a < members.size(); ++a) {
            const int i = members[a];
            const CopperItem& first = result.items[i];
            const auto wanted = [&](int b) {
                if (static_cast<std::size_t>(b) <= a) return false;
                const int j = members[static_cast<std::size_t>(b)];
                return low[j].x <= high[i].x + 1 && low[i].x <= high[j].x + 1 && low[i].y <= high[j].y + 1 && low[j].y <= high[i].y + 1 &&
                       first.sharesLayer(result.items[j]) && findRoot(parent, i) != findRoot(parent, j);
            };
            for (const int b : grid.around({low[i].x - 1, low[i].y - 1}, {high[i].x + 1, high[i].y + 1}, wanted)) {
                const int j = members[static_cast<std::size_t>(b)];
                const CopperItem& second = result.items[j];
                const int from = findRoot(parent, i), to = findRoot(parent, j);
                if (from != to && distance(first.shape, second.shape) <= 1.0) parent[from] = to;
            }
        }
    }
    result.group.resize(count);
    for (int i = 0; i < count; ++i) {
        result.group[i] = findRoot(parent, i);
    }
    return result;
}

std::vector<Airwire> findAirwires(const Board& board) {
    const Connectivity connectivity = findConnectivity(board);
    // Pads of each net, by conductor.
    std::map<int, std::map<int, std::vector<int>>> islands;
    for (std::size_t i = 0; i < connectivity.items.size(); ++i) {
        const CopperItem& item = connectivity.items[i];
        if (item.kind == CopperItem::Kind::Pad && item.net > 0) {
            islands[item.net][connectivity.group[i]].push_back(static_cast<int>(i));
        }
    }

    std::vector<Airwire> airwires;
    for (const auto& [net, groups] : islands) {
        if (groups.size() < 2) {
            continue;
        }
        std::vector<const std::vector<int>*> open;
        for (const auto& [group, pads] : groups) {
            open.push_back(&pads);
        }
        // Grow one tree: always add the island nearest to what is joined so far.
        std::vector<int> joined = *open.front();
        open.erase(open.begin());
        while (!open.empty()) {
            double best = 1e300;
            std::size_t bestIsland = 0;
            int bestFrom = 0;
            int bestTo = 0;
            for (std::size_t o = 0; o < open.size(); ++o) {
                for (int from : joined) {
                    for (int to : *open[o]) {
                        const Vec2 a = toVec(padPosition(board.footprints[connectivity.items[from].index],
                            board.footprints[connectivity.items[from].index].pads[connectivity.items[from].padIndex]));
                        const Vec2 b = toVec(padPosition(board.footprints[connectivity.items[to].index],
                            board.footprints[connectivity.items[to].index].pads[connectivity.items[to].padIndex]));
                        const double d = std::hypot(a.x - b.x, a.y - b.y);
                        if (d < best) {
                            best = d;
                            bestIsland = o;
                            bestFrom = from;
                            bestTo = to;
                        }
                    }
                }
            }
            const CopperItem& from = connectivity.items[bestFrom];
            const CopperItem& to = connectivity.items[bestTo];
            Airwire wire;
            wire.net = net;
            wire.fromFootprint = from.index;
            wire.fromPad = from.padIndex;
            wire.toFootprint = to.index;
            wire.toPad = to.padIndex;
            wire.from = padPosition(board.footprints[from.index], board.footprints[from.index].pads[from.padIndex]);
            wire.to = padPosition(board.footprints[to.index], board.footprints[to.index].pads[to.padIndex]);
            airwires.push_back(wire);
            joined.insert(joined.end(), open[bestIsland]->begin(), open[bestIsland]->end());
            open.erase(open.begin() + static_cast<std::ptrdiff_t>(bestIsland));
        }
    }
    return airwires;
}

}  // namespace ctrlboard::core
