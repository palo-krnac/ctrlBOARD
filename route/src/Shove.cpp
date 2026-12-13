#include "ctrlboard/route/Shove.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using namespace ctrlboard::core;

namespace {

constexpr double kPi = 3.14159265358979323846;

double cross(Vec2 o, Vec2 p, Vec2 q) { return (p.x - o.x) * (q.y - o.y) - (p.y - o.y) * (q.x - o.x); }

// The room the new track keeps free for a track of another net: the track widened by `reach` on every
// side, as an octagon around each end and what lies between, so that its sides run along the eight directions.
std::vector<Vec2> hullOf(Vec2 a, Vec2 b, double reach) {
    const double r = reach / std::cos(kPi / 8);
    std::vector<Vec2> points;
    for (Vec2 c : {a, b}) {
        for (int i = 0; i < 8; ++i) points.push_back({c.x + r * std::cos(kPi / 8 + i * kPi / 4), c.y + r * std::sin(kPi / 8 + i * kPi / 4)});
    }
    // Convex hull, counter-clockwise (monotone chain).
    std::sort(points.begin(), points.end(), [](Vec2 p, Vec2 q) { return p.x < q.x || (p.x == q.x && p.y < q.y); });
    std::vector<Vec2> hull(2 * points.size());
    std::size_t k = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], points[i]) <= 0) --k;
        hull[k++] = points[i];
    }
    for (std::size_t i = points.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], points[i - 1]) <= 0) --k;
        hull[k++] = points[i - 1];
    }
    hull.resize(k - 1);
    return hull;
}

bool inside(const std::vector<Vec2>& hull, Vec2 p) {
    for (std::size_t i = 0; i < hull.size(); ++i) {
        if (cross(hull[i], hull[(i + 1) % hull.size()], p) < 0) return false;
    }
    return true;
}

// Where the piece p->q crosses the edge e->f: the part of the way along p->q, or -1.
double crossing(Vec2 p, Vec2 q, Vec2 e, Vec2 f) {
    const double d = (q.x - p.x) * (f.y - e.y) - (q.y - p.y) * (f.x - e.x);
    if (std::abs(d) < 1e-9) return -1;
    const double t = ((e.x - p.x) * (f.y - e.y) - (e.y - p.y) * (f.x - e.x)) / d;
    const double u = ((e.x - p.x) * (q.y - p.y) - (e.y - p.y) * (q.x - p.x)) / d;
    return t >= 0 && t <= 1 && u >= 0 && u <= 1 ? t : -1;
}

Point snap(Vec2 v) { return {static_cast<Coord>(std::llround(v.x)), static_cast<Coord>(std::llround(v.y))}; }

}  // namespace

namespace {

// Bends every track of another net that comes too close to the track `net` a->b out of its way. The pieces
// made are added at the end of `tracks`, and their places put into `bent`. False when one cannot be bent.
bool pushOne(const Board& board, std::vector<Track>& tracks, std::vector<Via>& vias, std::vector<std::size_t>& bent, std::vector<std::size_t>& shifted, int& moved,
             int net, int layer, Point a, Point b, Coord width) {
    const Vec2 va = toVec(a), vb = toVec(b);
    // A via of another net in the way steps aside, straight away from the pushing track, and the tracks that
    // end on it follow it. Not a locked one, and not one that sits in a pad of its net.
    for (std::size_t v = 0; v < vias.size(); ++v) {
        Via& via = vias[v];
        if (via.net == net || !viaOnLayer(board, via, layer)) continue;
        const double need = width / 2.0 + via.diameter / 2.0 + static_cast<double>(board.clearanceBetween(net, via.net));
        const Vec2 at = toVec(via.position);
        if (pointSegmentDistance(at, va, vb) >= need - 1) continue;
        if (via.locked) return false;
        for (const Footprint& part : board.footprints) {
            for (const Pad& pad : part.pads) {
                if (pad.net == via.net && distance(at, padShape(part, pad)) <= 0) return false;
            }
        }
        // The nearest point of the pushing track, and from there out to the via.
        const double lx = vb.x - va.x, ly = vb.y - va.y, l2 = lx * lx + ly * ly;
        const double t = l2 > 0 ? std::clamp(((at.x - va.x) * lx + (at.y - va.y) * ly) / l2, 0.0, 1.0) : 0.0;
        const Vec2 q{va.x + lx * t, va.y + ly * t};
        const double off = std::hypot(at.x - q.x, at.y - q.y);
        if (off < 1) return false;   // right on the track: no side to go to
        const Point to = snap({q.x + (at.x - q.x) / off * (need + 2000), q.y + (at.y - q.y) / off * (need + 2000)});
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            Track& t2 = tracks[i];
            if (t2.net != via.net || (!(t2.a == via.position) && !(t2.b == via.position))) continue;
            if (t2.locked) return false;
            if (t2.a == via.position) t2.a = to;
            if (t2.b == via.position) t2.b = to;
            if (std::find(bent.begin(), bent.end(), i) == bent.end()) bent.push_back(i);
        }
        via.position = to;
        if (std::find(shifted.begin(), shifted.end(), v) == shifted.end()) shifted.push_back(v);
        ++moved;
    }
    for (std::size_t first = 0; first < tracks.size(); ++first) {
        const Track start = tracks[first];
        if (start.layer != layer || start.net == net || start.net == 0) continue;
        const double reach = width / 2.0 + start.width / 2.0 + static_cast<double>(board.clearanceBetween(net, start.net));
        const double away = segmentDistance(toVec(start.a), toVec(start.b), va, vb);
        if (away >= reach - 1) continue;
        if (away < 1) return false;   // it crosses the pushing track
        const std::vector<Vec2> hull = hullOf(va, vb, reach + 2000);
        // The run of this net's tracks through the hull: followed on both sides while its corners lie inside.
        std::vector<std::size_t> run = {first};
        std::vector<Point> points = {start.a, start.b};
        const auto extend = [&](bool atEnd) {
            for (;;) {
                const Point corner = atEnd ? points.back() : points.front();
                if (!inside(hull, toVec(corner))) return true;
                std::size_t found = tracks.size();
                int count = 0;
                for (std::size_t i = 0; i < tracks.size(); ++i) {
                    if (std::find(run.begin(), run.end(), i) != run.end()) continue;
                    const Track& t = tracks[i];
                    if (t.layer == layer && t.net == start.net && (t.a == corner || t.b == corner)) found = i, ++count;
                }
                if (count != 1) return false;   // a pad, a via or a branch at a corner that must move
                for (const Via& via : vias) {
                    if (via.position == corner) return false;
                }
                const Track& next = tracks[found];
                const Point other = next.a == corner ? next.b : next.a;
                run.push_back(found);
                if (atEnd) points.push_back(other); else points.insert(points.begin(), other);
            }
        };
        if (!extend(true) || !extend(false)) return false;
        for (std::size_t i : run) {
            if (tracks[i].locked || tracks[i].width != start.width) return false;
        }
        // The side of the pushing track the run is on: where the run comes nearest to it.
        double side = 0, nearest = 1e300;
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            const Vec2 p = toVec(points[i]), q = toVec(points[i + 1]);
            for (int k = 0; k <= 64; ++k) {
                const Vec2 s{p.x + (q.x - p.x) * k / 64, p.y + (q.y - p.y) * k / 64};
                const double d = pointSegmentDistance(s, va, vb);
                if (d < nearest) nearest = d, side = cross(va, vb, s);
            }
        }
        if (std::abs(side) < 1) return false;   // it meets the pushing track end on: there is no side to go to
        // The first and the last place where the run meets the edge of the hull.
        struct Hit {
            double along;
            std::size_t edge;
            Vec2 at;
        };
        std::vector<Hit> hits;
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            const Vec2 p = toVec(points[i]), q = toVec(points[i + 1]);
            for (std::size_t e = 0; e < hull.size(); ++e) {
                const double t = crossing(p, q, hull[e], hull[(e + 1) % hull.size()]);
                if (t >= 0) hits.push_back({static_cast<double>(i) + t, e, {p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t}});
            }
        }
        if (hits.size() < 2) return false;
        std::sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) { return x.along < y.along; });
        const Hit entry = hits.front(), exit = hits.back();
        // Around the hull from the entry to the exit, on the run's side.
        const auto walk = [&](bool forward) {
            std::vector<Vec2> way;
            std::size_t e = entry.edge;
            for (int guard = 0; guard < static_cast<int>(hull.size()) + 1 && e != exit.edge; ++guard) {
                way.push_back(hull[forward ? (e + 1) % hull.size() : e]);
                e = forward ? (e + 1) % hull.size() : (e + hull.size() - 1) % hull.size();
            }
            return way;
        };
        std::vector<Vec2> around;
        for (bool forward : {true, false}) {
            const std::vector<Vec2> way = walk(forward);
            double sum = 0;
            for (Vec2 v : way) sum += cross(va, vb, v);
            if (way.empty() || (sum > 0) == (side > 0)) {
                around = way;
                break;
            }
        }
        std::vector<Point> bentWay;
        const std::size_t before = static_cast<std::size_t>(entry.along), after = static_cast<std::size_t>(exit.along);
        for (std::size_t i = 0; i <= before; ++i) bentWay.push_back(points[i]);
        bentWay.push_back(snap(entry.at));
        for (Vec2 v : around) bentWay.push_back(snap(v));
        bentWay.push_back(snap(exit.at));
        for (std::size_t i = after + 1; i < points.size(); ++i) bentWay.push_back(points[i]);
        // Without repeated points and without corners on a straight line.
        std::vector<Point> clean;
        for (Point p : bentWay) {
            if (!clean.empty() && std::abs(clean.back().x - p.x) < 1000 && std::abs(clean.back().y - p.y) < 1000) continue;
            while (clean.size() >= 2) {
                const Vec2 u = toVec(clean[clean.size() - 2]), v = toVec(clean.back()), w = toVec(p);
                const double lengths = std::hypot(v.x - u.x, v.y - u.y) * std::hypot(w.x - v.x, w.y - v.y);
                if (std::abs(cross(u, v, w)) >= 1e-3 * std::max(1.0, lengths)) break;
                clean.pop_back();
            }
            clean.push_back(p);
        }
        // The run goes; its bent pieces come at the end. Places of earlier bent pieces after a removed one shift.
        std::sort(run.begin(), run.end(), std::greater<>());
        for (std::size_t i : run) {
            tracks.erase(tracks.begin() + static_cast<std::ptrdiff_t>(i));
            for (std::size_t& place : bent) {
                if (place > i) --place;
            }
            bent.erase(std::remove(bent.begin(), bent.end(), i), bent.end());
        }
        for (std::size_t i = 1; i < clean.size(); ++i) {
            Track piece = start;
            piece.a = clean[i - 1];
            piece.b = clean[i];
            bent.push_back(tracks.size());
            tracks.push_back(piece);
        }
        ++moved;
        first = static_cast<std::size_t>(-1);   // from the start again: the list has changed
    }
    return true;
}

}  // namespace

Shove shoveTracks(const Board& board, int net, int layer, Point a, Point b, Coord width) {
    Shove result;
    if (width <= 0) width = board.trackWidthOn(net, layer);
    std::vector<Track> tracks = board.tracks;
    std::vector<Via> vias = board.vias;
    std::vector<std::size_t> bent, shifted;
    int moved = 0;
    // The new track pushes; then each bent piece pushes in turn, so a push goes on into the next track. Bent
    // pieces are not pushed by the new track's own net again; a few rounds at most.
    if (!pushOne(board, tracks, vias, bent, shifted, moved, net, layer, a, b, width)) return result;
    for (int round = 0; round < 6; ++round) {
        bool more = false;
        const std::vector<std::size_t> pieces = bent;
        for (std::size_t place : pieces) {
            if (place >= tracks.size()) continue;
            const Track piece = tracks[place];
            Board around = board;
            around.tracks = tracks;
            around.vias = vias;
            around.tracks.push_back({net, layer, a, b, width});
            if (trackIsClear(around, piece.net, piece.layer, piece.a, piece.b, piece.width)) continue;
            // The pushed piece pushes on; the new track itself is not a thing it may push.
            const int before = moved;
            if (!pushOne(board, tracks, vias, bent, shifted, moved, piece.net, piece.layer, piece.a, piece.b, piece.width)) return result;
            more = more || moved > before;
            break;   // the places have changed: looked at again from the start
        }
        if (!more) break;
    }
    // A track that a moved via left slanted is laid again along the eight directions: a straight and a
    // slanted piece, whichever way round keeps the rules.
    for (std::size_t v : shifted) {
        const Point at = vias[v].position;
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            const Track t = tracks[i];
            if (t.net != vias[v].net || (!(t.a == at) && !(t.b == at))) continue;
            const Coord dx = t.b.x - t.a.x, dy = t.b.y - t.a.y;
            if (dx == 0 || dy == 0 || std::abs(std::abs(dx) - std::abs(dy)) < 10) continue;
            const Coord m = std::min(std::abs(dx), std::abs(dy)), sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
            Board around = board;
            around.tracks = tracks;
            around.tracks.erase(around.tracks.begin() + static_cast<std::ptrdiff_t>(i));
            around.vias = vias;
            around.tracks.push_back({net, layer, a, b, width});
            for (const Point corner : {Point{t.a.x + sx * m, t.a.y + sy * m}, Point{t.b.x - sx * m, t.b.y - sy * m}}) {
                if (!trackIsClear(around, t.net, t.layer, t.a, corner, t.width) || !trackIsClear(around, t.net, t.layer, corner, t.b, t.width)) continue;
                Track first = t, second = t;
                first.b = corner;
                second.a = corner;
                tracks[i] = first;
                tracks.push_back(second);
                bent.push_back(tracks.size() - 1);
                break;
            }
        }
    }
    // Everything must keep the rules now: the new track, every piece that was bent and every via moved.
    Board after = board;
    after.tracks = tracks;
    after.vias = vias;
    if (!trackIsClear(after, net, layer, a, b, width)) return result;
    after.tracks.push_back({net, layer, a, b, width});
    for (std::size_t place : bent) {
        if (place >= tracks.size()) continue;
        const Track& t = tracks[place];
        if (!trackIsClear(after, t.net, t.layer, t.a, t.b, t.width)) return result;
    }
    for (std::size_t v : shifted) {
        const Via& via = vias[v];
        for (int l = 0; l < board.copperLayers; ++l) {
            if (viaOnLayer(board, via, l) && !trackIsClear(after, via.net, l, via.position, via.position, via.diameter > 0 ? via.diameter : board.viaDiameterOf(via.net))) return result;
        }
    }
    result.ok = true;
    result.moved = moved;
    result.viasMoved = static_cast<int>(shifted.size());
    result.tracks = tracks;
    result.vias = vias;
    return result;
}

}  // namespace ctrlboard::route
