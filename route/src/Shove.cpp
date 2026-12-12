#include "ctrlboard/route/Shove.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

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
bool pushOne(const Board& board, std::vector<Track>& tracks, std::vector<std::size_t>& bent, int& moved, int net, int layer, Point a, Point b, Coord width) {
    const Vec2 va = toVec(a), vb = toVec(b);
    // Vias of other nets in the way are not moved: the push is not for them.
    for (const Via& via : board.vias) {
        if (via.net == net || !viaOnLayer(board, via, layer)) continue;
        const double need = width / 2.0 + via.diameter / 2.0 + static_cast<double>(board.clearanceBetween(net, via.net));
        if (pointSegmentDistance(toVec(via.position), va, vb) < need) return false;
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
                for (const Via& via : board.vias) {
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
    std::vector<std::size_t> bent;
    int moved = 0;
    // The new track pushes; then each bent piece pushes in turn, so a push goes on into the next track. Bent
    // pieces are not pushed by the new track's own net again; a few rounds at most.
    if (!pushOne(board, tracks, bent, moved, net, layer, a, b, width)) return result;
    for (int round = 0; round < 6; ++round) {
        bool more = false;
        const std::vector<std::size_t> pieces = bent;
        for (std::size_t place : pieces) {
            if (place >= tracks.size()) continue;
            const Track piece = tracks[place];
            Board around = board;
            around.tracks = tracks;
            around.tracks.push_back({net, layer, a, b, width});
            if (trackIsClear(around, piece.net, piece.layer, piece.a, piece.b, piece.width)) continue;
            // The pushed piece pushes on; the new track itself is not a thing it may push.
            const int before = moved;
            if (!pushOne(board, tracks, bent, moved, piece.net, piece.layer, piece.a, piece.b, piece.width)) return result;
            more = more || moved > before;
            break;   // the places have changed: looked at again from the start
        }
        if (!more) break;
    }
    // Everything must keep the rules now: the new track and every piece that was bent.
    Board after = board;
    after.tracks = tracks;
    if (!trackIsClear(after, net, layer, a, b, width)) return result;
    after.tracks.push_back({net, layer, a, b, width});
    for (std::size_t place : bent) {
        if (place >= tracks.size()) continue;
        const Track& t = tracks[place];
        if (!trackIsClear(after, t.net, t.layer, t.a, t.b, t.width)) return result;
    }
    result.ok = true;
    result.moved = moved;
    result.tracks = tracks;
    return result;
}

}  // namespace ctrlboard::route
