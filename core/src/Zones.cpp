#include "ctrlboard/core/Zones.h"

#include <atomic>
#include <exception>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <map>
#include <numeric>

#include "ctrlboard/core/Copper.h"
#include "clipper2/clipper.h"

namespace ctrlboard::core {
namespace {


// Poured copper is worked out as polygons, as KiCad does: the area of the zone, less what it must keep
// away from, each grown by its clearance; the piece that is left is opened by half the narrowest copper,
// so that nothing thinner stays. The copper is written as strokes of that width: along the outline of
// every piece and in rows across it, so that its edge is the smooth outline itself.
using Clipper2Lib::Path64;
using Clipper2Lib::Paths64;
using Clipper2Lib::Point64;

constexpr double kArc = 5'000;      // nm: the most a curve cut into straight pieces stands off the true curve (as KiCad)
constexpr double kMargin = 6'000;   // nm: added to every distance kept, so that the straight pieces never come closer

Point64 at(Vec2 p) { return Point64(static_cast<int64_t>(std::llround(p.x)), static_cast<int64_t>(std::llround(p.y))); }
Path64 pathOf(const std::vector<Point>& polygon) {
    Path64 path;
    for (Point p : polygon) path.push_back(Point64(p.x, p.y));
    return path;
}

// Shapes grown by distances, put together by distance so that each distance is grown in one go.
struct Grower {
    struct Group {
        Paths64 open;    // lines and points, grown with round ends
        Paths64 closed;  // outlines, grown with round corners
    };
    std::map<int64_t, Group> groups;  // by the distance grown, in nm

    // The shape grown by `grow`: everything within `grow` of it (and a margin more).
    void add(const Shape& shape, double grow) {
        if (shape.kind == Shape::Kind::Capsule) {
            Group& group = groups[std::llround(shape.r + grow + kMargin)];
            Path64 line{at(shape.a)};
            if (std::hypot(shape.b.x - shape.a.x, shape.b.y - shape.a.y) > 1) line.push_back(at(shape.b));
            group.open.push_back(line);
        } else if (shape.kind == Shape::Kind::Rect) {
            // A rectangle with round corners is the rectangle inside them grown by their radius.
            const double r = std::min({shape.r, (shape.b.x - shape.a.x) / 2, (shape.b.y - shape.a.y) / 2});
            const Vec2 low{shape.a.x + r, shape.a.y + r}, high{shape.b.x - r, shape.b.y - r};
            Group& group = groups[std::llround(r + grow + kMargin)];
            group.closed.push_back({at(low), at({high.x, low.y}), at(high), at({low.x, high.y})});
        } else if (shape.points.size() >= 3) {
            Group& group = groups[std::llround(grow + kMargin)];
            Path64 path;
            for (Vec2 p : shape.points) path.push_back(at(p));
            if (Clipper2Lib::Area(path) < 0) std::reverse(path.begin(), path.end());
            group.closed.push_back(path);
        }
    }
    // A polygon grown by `grow`.
    void add(const Path64& polygon, double grow) {
        if (polygon.size() < 3) return;
        Path64 path = polygon;
        if (Clipper2Lib::Area(path) < 0) std::reverse(path.begin(), path.end());
        groups[std::llround(grow + kMargin)].closed.push_back(path);
    }
    Paths64 result() const {
        Paths64 all;
        for (const auto& [delta, group] : groups) {
            Clipper2Lib::ClipperOffset offset(2.0, kArc);
            if (!group.open.empty()) offset.AddPaths(group.open, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Round);
            if (!group.closed.empty()) offset.AddPaths(group.closed, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon);
            Paths64 grown;
            offset.Execute(static_cast<double>(delta), grown);
            all.insert(all.end(), grown.begin(), grown.end());
        }
        return all;
    }
};

// How far a point is from the nearest side of the paths.
double distanceToPaths(Vec2 p, const Paths64& paths) {
    double best = 1e300;
    for (const Path64& path : paths) {
        for (std::size_t i = 0; i < path.size(); ++i) {
            const Point64& a = path[i];
            const Point64& b = path[(i + 1) % path.size()];
            best = std::min(best, pointSegmentDistance(p, {static_cast<double>(a.x), static_cast<double>(a.y)}, {static_cast<double>(b.x), static_cast<double>(b.y)}));
        }
    }
    return best;
}

// Whether a point is inside a piece: inside its outline and outside its holes.
bool insidePiece(Vec2 p, const Paths64& piece) {
    int inside = 0;
    const Point64 q = at(p);
    for (const Path64& path : piece) {
        if (Clipper2Lib::PointInPolygon(q, path) != Clipper2Lib::PointInPolygonResult::IsOutside) inside ^= 1;
    }
    return inside != 0;
}

// `copper` is that of the board without its pours. `poured`: the copper of the zones poured before this one in the same
// pass, as polygons, by zone. Of the other zones only those on the layer of this one are looked at: the layers are poured
// side by side.
void fillZone(Board& board, std::size_t index, bool keepLoosePieces, const std::vector<CopperItem>& copper, std::vector<Paths64>& poured) {
    Zone& zone = board.zones[index];
    zone.fill.clear();
    zone.filled.clear();
    const bool boardOutline = board.outline.size() >= 3;
    const std::vector<Point>& area = zone.outline.size() >= 3 ? zone.outline : board.outline;
    if (area.size() < 3 || zone.minWidth <= 0 || zone.layer < 0 || zone.layer >= board.copperLayers) {
        return;
    }
    const double radius = static_cast<double>(zone.minWidth) / 2;
    const double edge = static_cast<double>(std::max(board.rules.edgeClearance, zone.edgeClearance));
    const auto inset = [&](const Paths64& paths, double by) {
        return Clipper2Lib::InflatePaths(paths, -by, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2.0, kArc);
    };

    // Where copper may be: the zone, inside the board and away from its edge.
    Paths64 region = Clipper2Lib::Union(Paths64{pathOf(area)}, Clipper2Lib::FillRule::EvenOdd);
    if (&area == &board.outline && !zone.solid) {
        region = inset(region, edge + kMargin);
    } else if (boardOutline && !zone.solid) {
        region = Clipper2Lib::Intersect(region, inset(Paths64{pathOf(board.outline)}, edge + kMargin), Clipper2Lib::FillRule::NonZero);
    }

    // What it keeps away from, each grown by its distance. Copper drawn as it is (solid) stops only at its own outline.
    // Only what comes near the zone counts: its box, widened by the widest distance kept.
    const Clipper2Lib::Rect64 zoneBox = Clipper2Lib::GetBounds(region);
    Coord widest = std::max({board.widestClearance(), board.rules.holeClearance, board.rules.edgeClearance, zone.edgeClearance, zone.thermalGap});
    for (const NetClass& rules : board.rules.classes) widest = std::max(widest, rules.coplanarGap);
    const double reachOut = 1e6 + 2 * static_cast<double>(widest) + 10 * radius;
    const auto near = [&](Vec2 low, Vec2 high) {
        return high.x >= static_cast<double>(zoneBox.left) - reachOut && low.x <= static_cast<double>(zoneBox.right) + reachOut &&
               high.y >= static_cast<double>(zoneBox.top) - reachOut && low.y <= static_cast<double>(zoneBox.bottom) + reachOut;
    };
    const auto nearPath = [&](const Path64& path) {
        const Clipper2Lib::Rect64 b = Clipper2Lib::GetBounds(path);
        return near({static_cast<double>(b.left), static_cast<double>(b.top)}, {static_cast<double>(b.right), static_cast<double>(b.bottom)});
    };
    Grower away;
    if (!zone.solid) {
        for (const Shape& hole : mechanicalHoles(board)) {
            if (near(hole.min(), hole.max())) away.add(hole, static_cast<double>(board.rules.holeClearance));
        }
        for (const std::vector<Point>& cutout : board.cutouts) {
            if (cutout.size() >= 3) away.add(pathOf(cutout), edge);
        }
        for (const Keepout& keepout : board.keepouts) {
            if (keepout.copper && (keepout.layer < 0 || keepout.layer == zone.layer) && keepout.outline.size() >= 3) away.add(pathOf(keepout.outline), 0);
        }
        // The copper of zones poured before, of other nets on this layer: their polygons, grown by the widest
        // clearance any of their strokes asks for.
        for (std::size_t other = 0; other < board.zones.size(); ++other) {
            const Zone& before = board.zones[other];
            if (other == index || before.layer != zone.layer || before.net == zone.net || before.fill.empty()) continue;
            const auto stroke = [&](const std::pair<Point, Point>& line) { return Shape::capsule(toVec(line.first), toVec(line.second), static_cast<double>(before.minWidth) / 2); };
            Coord gap = std::max(zone.clearance, board.clearanceBetween(zone.net, before.net));
            if (!board.ruleAreas.empty()) {
                gap = zone.clearance;
                for (const auto& line : before.fill) gap = std::max(gap, board.clearanceAround(zone.net, before.net, stroke(line), zone.layer));
            }
            if (other < poured.size() && !poured[other].empty()) {
                for (const Path64& path : poured[other]) {
                    if (nearPath(path)) away.add(path, static_cast<double>(gap));
                }
            } else {
                for (const auto& line : before.fill) away.add(stroke(line), static_cast<double>(gap));
            }
        }
        for (const CopperItem& item : copper) {
            if (!item.onLayer(zone.layer) || item.kind == CopperItem::Kind::Zone || !near(item.shape.min(), item.shape.max())) continue;
            if (item.net != zone.net) {
                // An area with a wider clearance around this copper is kept; a tighter one is used for copper wholly inside it.
                const Coord rules = board.clearanceAround(zone.net, item.net, item.shape, zone.layer);
                // Beside a track of a coplanar waveguide the pour stands exactly at its gap, whatever its own clearance is.
                const bool outer = zone.layer == 0 || zone.layer == board.copperLayers - 1;
                const Coord coplanar = outer && item.kind == CopperItem::Kind::Track ? coplanarGapOf(board, item.net) : 0;
                away.add(item.shape, static_cast<double>(std::max(coplanar > 0 ? coplanar : zone.clearance, rules)));
            } else if (item.kind == CopperItem::Kind::Pad && zone.padConnection == Zone::PadConnection::None) {
                away.add(item.shape, static_cast<double>(board.rules.clearance));
            }
        }
    }
    Paths64 kept = away.result();
    // Thermal relief: around each pad of the net a gap, crossed by four spokes through the middle of the pad.
    if (!zone.solid && zone.padConnection == Zone::PadConnection::Thermal) {
        for (const CopperItem& item : copper) {
            if (item.net != zone.net || !item.onLayer(zone.layer) || item.kind != CopperItem::Kind::Pad) continue;
            Grower ring;
            ring.add(item.shape, static_cast<double>(zone.thermalGap));
            const Vec2 low = item.shape.min(), high = item.shape.max();
            const Vec2 middle{(low.x + high.x) / 2, (low.y + high.y) / 2};
            const double reach = std::max(high.x - low.x, high.y - low.y) / 2 + static_cast<double>(zone.thermalGap) + 2 * radius + kMargin;
            const double half = std::max(static_cast<double>(zone.spokeWidth) / 2, radius + 1'000);
            const Paths64 spokes{
                {at({middle.x - reach, middle.y - half}), at({middle.x + reach, middle.y - half}), at({middle.x + reach, middle.y + half}), at({middle.x - reach, middle.y + half})},
                {at({middle.x - half, middle.y - reach}), at({middle.x + half, middle.y - reach}), at({middle.x + half, middle.y + reach}), at({middle.x - half, middle.y + reach})}};
            const Paths64 gap = Clipper2Lib::Difference(ring.result(), spokes, Clipper2Lib::FillRule::NonZero);
            kept.insert(kept.end(), gap.begin(), gap.end());
        }
    }
    Paths64 free = Clipper2Lib::Difference(region, kept, Clipper2Lib::FillRule::NonZero);
    // Hatched: square openings on a grid, kept one stroke inside the edges so the border stays whole.
    if (zone.hatched && !zone.solid && zone.hatchGap > 0 && zone.hatchWidth > 0) {
        const double width = static_cast<double>(std::max(zone.hatchWidth, zone.minWidth)), gap = static_cast<double>(zone.hatchGap);
        const double step = width + gap;
        const Paths64 inner = inset(free, width);
        if (!inner.empty()) {
            const Clipper2Lib::Rect64 box = Clipper2Lib::GetBounds(inner);
            // The grid is laid in its own turned frame, anchored at the origin of the board, so it stays put
            // when the outline changes; the box is taken into that frame to know how far it reaches.
            const double turn = zone.hatchAngle * 3.14159265358979323846 / 180.0, c = std::cos(turn), s = std::sin(turn);
            const auto out = [&](double u, double v) { return at({u * c - v * s, u * s + v * c}); };
            double lowU = 1e300, lowV = 1e300, highU = -1e300, highV = -1e300;
            for (const auto& [x, y] : {std::pair{box.left, box.top}, std::pair{box.right, box.top}, std::pair{box.right, box.bottom}, std::pair{box.left, box.bottom}}) {
                const double u = static_cast<double>(x) * c + static_cast<double>(y) * s, v = -static_cast<double>(x) * s + static_cast<double>(y) * c;
                lowU = std::min(lowU, u), highU = std::max(highU, u), lowV = std::min(lowV, v), highV = std::max(highV, v);
            }
            Paths64 openings;
            for (double v = std::floor(lowV / step) * step + width / 2 - step; v < highV; v += step) {
                for (double u = std::floor(lowU / step) * step + width / 2 - step; u < highU; u += step) {
                    openings.push_back({out(u, v), out(u + gap, v), out(u + gap, v + gap), out(u, v + gap)});
                }
            }
            const Paths64 cut = Clipper2Lib::Intersect(openings, inner, Clipper2Lib::FillRule::NonZero);
            free = Clipper2Lib::Difference(free, cut, Clipper2Lib::FillRule::NonZero);
        }
    }

    // The middle lines of the strokes: the free copper shrunk by half the narrowest copper. What is too
    // narrow for it is gone; every stroke of that width along it stays inside the free copper.
    Clipper2Lib::PolyTree64 pieces;
    {
        Clipper2Lib::ClipperOffset offset(2.0, kArc);
        offset.AddPaths(free, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon);
        offset.Execute(-(radius + 500), pieces);
    }

    // Each piece with its holes; one that reaches no pad, track or via of the net is left out.
    std::vector<Paths64> kept_pieces;
    std::vector<const Clipper2Lib::PolyPath64*> outers;
    const std::function<void(const Clipper2Lib::PolyPath64&)> walk = [&](const Clipper2Lib::PolyPath64& node) {
        for (std::size_t i = 0; i < node.Count(); ++i) {
            const Clipper2Lib::PolyPath64& child = *node[i];
            if (!child.IsHole()) outers.push_back(&child);
            walk(child);
        }
    };
    walk(pieces);
    for (const Clipper2Lib::PolyPath64* outer : outers) {
        Paths64 piece{outer->Polygon()};
        for (std::size_t i = 0; i < outer->Count(); ++i) piece.push_back((*outer)[i]->Polygon());
        const Clipper2Lib::Rect64 pieceBox = Clipper2Lib::GetBounds(piece.front());
        bool anchored = keepLoosePieces || zone.keepIslands || zone.solid;
        for (std::size_t i = 0; !anchored && i < copper.size(); ++i) {
            const CopperItem& item = copper[i];
            if (item.net != zone.net || !item.onLayer(zone.layer) || item.kind == CopperItem::Kind::Zone) continue;
            const Vec2 low = item.shape.min(), high = item.shape.max();
            const double room = radius + item.shape.r + 1'000;
            if (high.x + room < static_cast<double>(pieceBox.left) || low.x - room > static_cast<double>(pieceBox.right) ||
                high.y + room < static_cast<double>(pieceBox.top) || low.y - room > static_cast<double>(pieceBox.bottom)) continue;
            std::vector<Vec2> probes{{(low.x + high.x) / 2, (low.y + high.y) / 2}};
            if (item.shape.kind == Shape::Kind::Capsule) probes.insert(probes.end(), {item.shape.a, item.shape.b});
            for (Vec2 p : probes) {
                if (insidePiece(p, piece) || distanceToPaths(p, piece) <= radius + item.shape.r + 1'000) {
                    anchored = true;
                    break;
                }
            }
            // A pad or track that only touches the piece with its edge.
            if (!anchored) {
                const Path64& outline = piece.front();
                Clipper2Lib::Rect64 box = Clipper2Lib::GetBounds(outline);
                if (high.x + radius >= static_cast<double>(box.left) && low.x - radius <= static_cast<double>(box.right) &&
                    high.y + radius >= static_cast<double>(box.top) && low.y - radius <= static_cast<double>(box.bottom)) {
                    for (const Path64& path : piece) {
                        for (std::size_t k = 0; !anchored && k < path.size(); ++k) {
                            const Point64& a = path[k];
                            const Point64& b = path[(k + 1) % path.size()];
                            const Shape stroke = Shape::capsule({static_cast<double>(a.x), static_cast<double>(a.y)}, {static_cast<double>(b.x), static_cast<double>(b.y)}, radius);
                            anchored = distance(stroke, item.shape) <= 1.0;
                        }
                    }
                }
            }
        }
        if (anchored) kept_pieces.push_back(std::move(piece));
    }

    // The copper itself, for the zones poured after this one: the middle lines grown by half the stroke.
    if (index < poured.size()) {
        Paths64 middles;
        for (const Paths64& piece : kept_pieces) middles.insert(middles.end(), piece.begin(), piece.end());
        poured[index] = Clipper2Lib::InflatePaths(middles, radius, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2.0, kArc);
        for (const Path64& path : poured[index]) {
            std::vector<Point>& ring = zone.filled.emplace_back();
            for (const Point64& p : path) ring.push_back({static_cast<Coord>(p.x), static_cast<Coord>(p.y)});
        }
    }
    // Strokes along every outline and hole, then rows across, a little closer than a stroke is wide.
    const double pitch = std::max(1.6 * radius, 10'000.0);
    for (const Paths64& piece : kept_pieces) {
        for (const Path64& path : piece) {
            for (std::size_t k = 0; k < path.size(); ++k) {
                const Point64& a = path[k];
                const Point64& b = path[(k + 1) % path.size()];
                zone.fill.push_back({{static_cast<Coord>(a.x), static_cast<Coord>(a.y)}, {static_cast<Coord>(b.x), static_cast<Coord>(b.y)}});
            }
        }
        const Clipper2Lib::Rect64 box = Clipper2Lib::GetBounds(piece.front());
        for (double y = static_cast<double>(box.top) + pitch / 2; y < static_cast<double>(box.bottom); y += pitch) {
            std::vector<double> crossings;
            for (const Path64& path : piece) {
                for (std::size_t k = 0; k < path.size(); ++k) {
                    const Point64& a = path[k];
                    const Point64& b = path[(k + 1) % path.size()];
                    if ((static_cast<double>(a.y) > y) != (static_cast<double>(b.y) > y)) {
                        crossings.push_back(static_cast<double>(a.x) + static_cast<double>(b.x - a.x) * (y - static_cast<double>(a.y)) / static_cast<double>(b.y - a.y));
                    }
                }
            }
            std::sort(crossings.begin(), crossings.end());
            for (std::size_t c = 0; c + 1 < crossings.size(); c += 2) {
                const Coord from = static_cast<Coord>(std::llround(crossings[c])), to = static_cast<Coord>(std::llround(crossings[c + 1]));
                if (to > from) zone.fill.push_back({{from, static_cast<Coord>(std::llround(y))}, {to, static_cast<Coord>(std::llround(y))}});
            }
        }
    }
}

}  // namespace

void clearZoneFills(Board& board) {
    for (Zone& zone : board.zones) {
        zone.fill.clear();
        zone.filled.clear();
    }
}

void fillZones(Board& board, bool keepLoosePieces) {
    clearZoneFills(board);
    std::vector<Paths64> poured(board.zones.size());
    // The higher priority first; equal ones in the order of the list.
    std::vector<std::size_t> order(board.zones.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return board.zones[a].priority > board.zones[b].priority; });
    const std::vector<CopperItem> copper = collectCopper(board, false);
    // Zones not poured yet count as nothing for one (their fill is cleared): only those before it in the order. Pours
    // of different layers have nothing to do with each other, so each layer is a piece of work of its own.
    std::map<int, std::vector<std::size_t>> byLayer;
    for (std::size_t i : order) byLayer[board.zones[i].layer].push_back(i);
    std::vector<const std::vector<std::size_t>*> work;
    for (const auto& [layer, zones] : byLayer) work.push_back(&zones);
    std::atomic<std::size_t> next{0};
    std::exception_ptr failed;
    std::mutex failing;
    const auto pour = [&] {
        for (std::size_t w = next++; w < work.size(); w = next++) {
            try {
                for (std::size_t i : *work[w]) fillZone(board, i, keepLoosePieces, copper, poured);
            } catch (...) {
                const std::lock_guard<std::mutex> lock(failing);
                failed = std::current_exception();
            }
        }
    };
    std::vector<std::thread> helpers;
    const std::size_t hands = std::min<std::size_t>(work.size(), std::max(1u, std::thread::hardware_concurrency()));
    for (std::size_t h = 1; h < hands; ++h) helpers.emplace_back(pour);
    pour();
    for (std::thread& helper : helpers) helper.join();
    if (failed) std::rethrow_exception(failed);
}

namespace {

std::vector<Point> pointsOf(const Path64& path) {
    std::vector<Point> out;
    out.reserve(path.size());
    for (const Point64& p : path) out.push_back({static_cast<Coord>(p.x), static_cast<Coord>(p.y)});
    return out;
}

void collectAreas(const Clipper2Lib::PolyPath64& node, std::vector<ZoneArea>& out) {
    for (const auto& child : node) {
        // child: an outline; its children: holes; theirs: islands again.
        ZoneArea area;
        area.outline = pointsOf(child->Polygon());
        for (const auto& hole : *child) {
            area.holes.push_back(pointsOf(hole->Polygon()));
            collectAreas(*hole, out);
        }
        if (area.outline.size() >= 3) out.push_back(std::move(area));
    }
}

Paths64 areaPaths(const ZoneArea& area) {
    Paths64 paths{pathOf(area.outline)};
    for (const auto& hole : area.holes) paths.push_back(pathOf(hole));
    return paths;
}

// Cuts the copper at the middle of its holes, the middle one first so that each half keeps about half of them,
// until no piece has a hole.
void cutHoles(const Clipper2Lib::PolyTree64& tree, std::vector<std::vector<Point>>& out, int depth) {
    std::vector<ZoneArea> areas;
    collectAreas(tree, areas);
    for (const ZoneArea& area : areas) {
        if (area.holes.empty() || depth > 64) {
            out.push_back(area.outline);
            continue;
        }
        std::vector<int64_t> middles;
        for (const auto& hole : area.holes) {
            const Clipper2Lib::Rect64 box = Clipper2Lib::GetBounds(pathOf(hole));
            middles.push_back(box.left / 2 + box.right / 2);
        }
        std::nth_element(middles.begin(), middles.begin() + static_cast<std::ptrdiff_t>(middles.size() / 2), middles.end());
        const int64_t cut = middles[middles.size() / 2];
        const Paths64 subject = areaPaths(area);
        const Clipper2Lib::Rect64 box = Clipper2Lib::GetBounds(subject);
        for (const Clipper2Lib::Rect64 half : {Clipper2Lib::Rect64(box.left - 1, box.top - 1, cut, box.bottom + 1),
                                              Clipper2Lib::Rect64(cut, box.top - 1, box.right + 1, box.bottom + 1)}) {
            if (half.left >= half.right) continue;
            Clipper2Lib::PolyTree64 piece;
            Clipper2Lib::Clipper64 clip;
            clip.AddSubject(subject);
            clip.AddClip(Paths64{half.AsPath()});
            clip.Execute(Clipper2Lib::ClipType::Intersection, Clipper2Lib::FillRule::EvenOdd, piece);
            cutHoles(piece, out, depth + 1);
        }
    }
}

}  // namespace

std::vector<ZoneArea> zoneAreas(const Zone& zone) {
    std::vector<ZoneArea> out;
    if (zone.filled.empty()) return out;
    Paths64 paths;
    for (const auto& ring : zone.filled) {
        if (ring.size() >= 3) paths.push_back(pathOf(ring));
    }
    Clipper2Lib::PolyTree64 tree;
    Clipper2Lib::Clipper64 union_;
    union_.AddSubject(paths);
    union_.Execute(Clipper2Lib::ClipType::Union, Clipper2Lib::FillRule::EvenOdd, tree);
    collectAreas(tree, out);
    return out;
}

std::vector<std::vector<Point>> zoneSurfaces(const Zone& zone, Coord strip) {
    std::vector<std::vector<Point>> out;
    for (const ZoneArea& area : zoneAreas(zone)) {
        if (area.holes.empty()) {
            out.push_back(area.outline);
        } else {
            Clipper2Lib::PolyTree64 tree;
            Clipper2Lib::Clipper64 union_;
            union_.AddSubject(areaPaths(area));
            union_.Execute(Clipper2Lib::ClipType::Union, Clipper2Lib::FillRule::EvenOdd, tree);
            cutHoles(tree, out, 0);
        }
    }
    if (strip <= 0) return out;
    // A piece without holes cut by a strip gives pieces without holes again.
    std::vector<std::vector<Point>> strips;
    for (const auto& piece : out) {
        const Path64 path = pathOf(piece);
        const Clipper2Lib::Rect64 box = Clipper2Lib::GetBounds(path);
        if (box.right - box.left <= strip) {
            strips.push_back(piece);
            continue;
        }
        for (int64_t x = box.left; x < box.right; x += strip) {
            const Clipper2Lib::Rect64 band(x, box.top - 1, std::min<int64_t>(x + strip, box.right), box.bottom + 1);
            for (const Path64& part : Clipper2Lib::Intersect(Paths64{path}, Paths64{band.AsPath()}, Clipper2Lib::FillRule::EvenOdd)) {
                if (part.size() >= 3) strips.push_back(pointsOf(part));
            }
        }
    }
    return strips;
}

}  // namespace ctrlboard::core
