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

bool sameTrack(const Track& x, const Track& y) {
    return x.net == y.net && x.layer == y.layer && x.a == y.a && x.b == y.b && x.bow == y.bow && x.width == y.width && x.locked == y.locked && x.teardrop == y.teardrop && x.group == y.group;
}
const auto findTrack = [](std::vector<Track>& list, const Track& t) {
    return std::find_if(list.begin(), list.end(), [&](const Track& x) { return sameTrack(x, t); });
};

Point snap(Vec2 v) { return {static_cast<Coord>(std::llround(v.x)), static_cast<Coord>(std::llround(v.y))}; }

}  // namespace

namespace {

// Bends every track of another net that comes too close to the track `net` a->b out of its way. The pieces
// made are added at the end of `tracks`, and their places put into `bent`. False when one cannot be bent.
bool pushOne(const Board& board, std::vector<Track>& tracks, std::vector<Via>& vias, std::vector<std::size_t>& bent, std::vector<std::size_t>& shifted, int& moved,
             int net, int layer, Point a, Point b, Coord width, const std::set<int>& fixed) {
    const Vec2 va = toVec(a), vb = toVec(b);
    // A via of another net in the way steps aside, straight away from the pushing track, and the tracks that
    // end on it follow it. Not a locked one, and not one that sits in a pad of its net.
    for (std::size_t v = 0; v < vias.size(); ++v) {
        Via& via = vias[v];
        if (via.net == net || !viaOnLayer(board, via, layer)) continue;
        const double need = width / 2.0 + via.diameter / 2.0 + static_cast<double>(board.clearanceBetween(net, via.net));
        const Vec2 at = toVec(via.position);
        if (pointSegmentDistance(at, va, vb) >= need - 1) continue;
        if (via.locked || fixed.count(via.net)) return false;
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
            if (t2.locked) return false;   // an arc on the via stretches with it: its bow stays
            if (t2.a == via.position) t2.a = to;
            if (t2.b == via.position) t2.b = to;
            if (std::find(bent.begin(), bent.end(), i) == bent.end()) bent.push_back(i);
        }
        via.position = to;
        if (std::find(shifted.begin(), shifted.end(), v) == shifted.end()) shifted.push_back(v);
        ++moved;
    }
    // Each bend starts the look from the beginning again; a run that a bend does not take far enough
    // away would be bent for ever: a bounded number of bends, then the push is refused.
    int bends = 0;
    for (std::size_t first = 0; first < tracks.size(); ++first) {
        const Track start = tracks[first];
        if (start.layer != layer || start.net == net || start.net == 0) continue;
        const double reach = width / 2.0 + start.width / 2.0 + static_cast<double>(board.clearanceBetween(net, start.net));
        // An arc by its row of points: how near it comes, and the run goes along it.
        const std::vector<Point> startWay = trackPoints(start);
        double away = 1e300;
        for (std::size_t k = 1; k < startWay.size(); ++k) away = std::min(away, segmentDistance(toVec(startWay[k - 1]), toVec(startWay[k]), va, vb));
        if (away >= reach - 1) continue;
        if (away < 1 || fixed.count(start.net)) return false;   // it crosses the pushing track, or may not move
        const std::vector<Vec2> hull = hullOf(va, vb, reach + 2000);
        // The run of this net's tracks through the hull: followed on both sides while its corners lie inside.
        std::vector<std::size_t> run = {first};
        std::vector<Point> points = startWay;
        // The arcs of the run: their tracks and where their rows of points lie in `points` (first, last), the row
        // running from the arc's a to its b or the other way.
        struct RunArc {
            Track track;
            std::size_t from, to;
            bool forward;
        };
        std::vector<RunArc> arcs;
        if (start.bow != 0) arcs.push_back({start, 0, points.size() - 1, true});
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
                std::vector<Point> way = trackPoints(next);
                const bool forward = way.front() == corner;   // from the corner on: its a first
                if (!forward) std::reverse(way.begin(), way.end());
                run.push_back(found);
                if (atEnd) {
                    const std::size_t at = points.size() - 1;
                    points.insert(points.end(), way.begin() + 1, way.end());
                    if (next.bow != 0) arcs.push_back({next, at, points.size() - 1, forward});
                } else {
                    // Put in front: the row runs the other way, and every place counted so far moves on.
                    const std::size_t added = way.size() - 1;
                    for (RunArc& arc : arcs) arc.from += added, arc.to += added;
                    points.insert(points.begin(), way.rbegin(), way.rend() - 1);
                    if (next.bow != 0) arcs.push_back({next, 0, added, !forward});
                }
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
        // For each point of the bent way, the arc kept whole that runs from it to the next point (-1: none): an arc
        // of the run outside the hull keeps its shape and is laid again as one arc.
        std::vector<int> arcFrom;
        const std::size_t before = static_cast<std::size_t>(entry.along), after = static_cast<std::size_t>(exit.along);
        const auto keptArc = [&](std::size_t i) {
            for (std::size_t k = 0; k < arcs.size(); ++k) {
                const bool whole = arcs[k].to <= before || arcs[k].from >= after + 1;
                if (whole && i >= arcs[k].from && i < arcs[k].to) return static_cast<int>(k);
            }
            return -1;
        };
        for (std::size_t i = 0; i <= before; ++i) bentWay.push_back(points[i]), arcFrom.push_back(keptArc(i));
        bentWay.push_back(snap(entry.at)), arcFrom.push_back(-1);
        for (Vec2 v : around) bentWay.push_back(snap(v)), arcFrom.push_back(-1);
        bentWay.push_back(snap(exit.at)), arcFrom.push_back(-1);
        for (std::size_t i = after + 1; i < points.size(); ++i) bentWay.push_back(points[i]), arcFrom.push_back(keptArc(i));
        // An arc cut by the hull is the bent part: its piece outside stays as its short straight pieces.
        // Without repeated points and without corners on a straight line; the points of a kept arc stay.
        std::vector<Point> clean;
        std::vector<int> cleanArc;
        const auto onArc = [&](std::size_t i) { return arcFrom[i] >= 0 || (i > 0 && arcFrom[i - 1] >= 0); };
        std::vector<bool> cleanKeep;
        for (std::size_t i = 0; i < bentWay.size(); ++i) {
            const Point p = bentWay[i];
            const bool keep = onArc(i);
            if (!keep && !clean.empty() && std::abs(clean.back().x - p.x) < 1000 && std::abs(clean.back().y - p.y) < 1000) continue;
            while (!keep && clean.size() >= 2 && !cleanKeep.back()) {
                const Vec2 u = toVec(clean[clean.size() - 2]), v = toVec(clean.back()), w = toVec(p);
                const double lengths = std::hypot(v.x - u.x, v.y - u.y) * std::hypot(w.x - v.x, w.y - v.y);
                if (std::abs(cross(u, v, w)) >= 1e-3 * std::max(1.0, lengths)) break;
                clean.pop_back();
                cleanArc.pop_back();
                cleanKeep.pop_back();
            }
            clean.push_back(p);
            cleanArc.push_back(arcFrom[i]);
            cleanKeep.push_back(keep);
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
        for (std::size_t i = 0; i + 1 < clean.size();) {
            Track piece = start;
            piece.bow = 0;
            piece.id = 0;
            piece.a = clean[i];
            if (const int k = cleanArc[i]; k >= 0) {
                // A whole arc again: from its first point to its last, its bow by the way its row ran.
                std::size_t j = i;
                while (j + 1 < clean.size() && cleanArc[j] == k) ++j;
                const RunArc& arc = arcs[static_cast<std::size_t>(k)];
                piece = arc.track;
                piece.a = clean[i];
                piece.b = clean[j];
                piece.bow = arc.forward ? arc.track.bow : -arc.track.bow;
                i = j;
            } else {
                piece.b = clean[i + 1];
                ++i;
            }
            bent.push_back(tracks.size());
            tracks.push_back(piece);
        }
        ++moved;
        if (++bends > 32) return false;
        first = static_cast<std::size_t>(-1);   // from the start again: the list has changed
    }
    return true;
}

}  // namespace

namespace {

// The ways from `from` to `to` along the eight directions: one piece, or two - straight first or 45 degrees first.
std::vector<std::vector<Point>> eightWays(Point from, Point to) {
    const Coord dx = to.x - from.x, dy = to.y - from.y;
    if (dx == 0 || dy == 0 || std::abs(dx) == std::abs(dy)) return {{from, to}};
    const Coord m = std::min(std::abs(dx), std::abs(dy)), sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    return {{from, {to.x - sx * m, to.y - sy * m}, to}, {from, {from.x + sx * m, from.y + sy * m}, to}};
}

double pathLength(const std::vector<Point>& points, std::size_t from, std::size_t to) {
    double sum = 0;
    for (std::size_t i = from; i < to; ++i) sum += std::hypot(static_cast<double>(points[i + 1].x - points[i].x), static_cast<double>(points[i + 1].y - points[i].y));
    return sum;
}

// How far two lines of pieces are from each other at most: from every corner and middle of a piece of each
// to the other line.
double apart(const std::vector<Point>& one, const std::vector<Point>& two) {
    const auto from = [](const std::vector<Point>& points, const std::vector<Point>& line) {
        double most = 0;
        for (std::size_t i = 0; i < points.size(); ++i) {
            std::vector<Vec2> places = {toVec(points[i])};
            if (i + 1 < points.size()) places.push_back({(toVec(points[i]).x + toVec(points[i + 1]).x) / 2, (toVec(points[i]).y + toVec(points[i + 1]).y) / 2});
            for (Vec2 v : places) {
                double nearest = 1e300;
                for (std::size_t k = 0; k + 1 < line.size(); ++k) nearest = std::min(nearest, pointSegmentDistance(v, toVec(line[k]), toVec(line[k + 1])));
                most = std::max(most, nearest);
            }
        }
        return most;
    };
    return std::max(from(one, two), from(two, one));
}
// A tidied way stays this near the way it replaces: what a push left is taken out, not a detour drawn on purpose.
constexpr double kTidyReach = 1e6;

// Corners that pushes one after another leave for nothing - a track that comes back up between two
// pushes and goes down again - are taken out: each run of bent pieces (corners of two tracks only, no via
// or pad) is laid again from corner to corner where a shorter way along the eight directions keeps the
// rules. A run is never made longer and nothing outside the bent pieces moves.
void tidy(const Board& board, std::vector<Track>& tracks, const std::vector<Via>& vias, std::vector<std::size_t>& bent, const Track& pushing) {
    std::set<std::size_t> pieces;
    for (std::size_t place : bent) {
        if (place < tracks.size()) pieces.insert(place);
    }
    const auto meeting = [&](const Track& t, Point p) {
        std::vector<std::size_t> out;
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i].net == t.net && tracks[i].layer == t.layer && (tracks[i].a == p || tracks[i].b == p)) out.push_back(i);
        }
        return out;
    };
    const auto anchored = [&](const Track& t, Point p) {
        for (const Via& via : vias) {
            if (via.position == p) return true;
        }
        for (const Footprint& part : board.footprints) {
            for (const Pad& pad : part.pads) {
                if (pad.net == t.net && distance(toVec(p), padShape(part, pad)) <= 0) return true;
            }
        }
        return false;
    };
    std::set<std::size_t> seen, gone;
    std::vector<Track> added;
    for (std::size_t first : pieces) {
        if (seen.count(first) || tracks[first].bow != 0) continue;   // an arc is no corner a push left
        // The run through this piece, followed both ways through plain corners of two bent pieces.
        const Track start = tracks[first];
        std::vector<std::size_t> run = {first};
        std::vector<Point> points = {start.a, start.b};
        seen.insert(first);
        for (const bool atEnd : {true, false}) {
            // Beyond the bent pieces at most two more: the corner a bump goes back up at lies there.
            int beyond = 0;
            for (;;) {
                const Point corner = atEnd ? points.back() : points.front();
                const std::vector<std::size_t> there = meeting(start, corner);
                if (there.size() != 2 || anchored(start, corner)) break;
                const std::size_t next = there[0] == (atEnd ? run.back() : run.front()) ? there[1] : there[0];
                if (seen.count(next) || tracks[next].width != start.width || tracks[next].locked || tracks[next].bow != 0) break;
                if (pieces.count(next)) {
                    beyond = 0;
                } else if (++beyond > 2) {
                    break;
                }
                seen.insert(next);
                const Point other = tracks[next].a == corner ? tracks[next].b : tracks[next].a;
                if (atEnd) {
                    run.push_back(next);
                    points.push_back(other);
                } else {
                    run.insert(run.begin(), next);
                    points.insert(points.begin(), other);
                }
            }
        }
        if (points.size() < 4) continue;
        // The rest of the board with the pushing track, without this run.
        Board rest = board;
        rest.vias = vias;
        rest.tracks.clear();
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (std::find(run.begin(), run.end(), i) == run.end()) rest.tracks.push_back(tracks[i]);
        }
        rest.tracks.push_back(pushing);
        const ClearanceCheck restCheck(rest);
        const auto clear = [&](const std::vector<Point>& way) {
            for (std::size_t k = 1; k < way.size(); ++k) {
                if (!restCheck.track(start.net, start.layer, way[k - 1], way[k], start.width)) return false;
            }
            return true;
        };
        std::vector<Point> better = {points.front()};
        bool changed = false;
        for (std::size_t i = 0; i + 1 < points.size();) {
            bool jumped = false;
            for (std::size_t j = points.size() - 1; j >= i + 2 && !jumped; --j) {
                // Only where it takes out something a push made.
                bool pushed = false;
                for (std::size_t k = i; k < j; ++k) pushed = pushed || pieces.count(run[k]);
                if (!pushed) continue;
                const double was = pathLength(points, i, j);
                const std::vector<Point> old(points.begin() + static_cast<std::ptrdiff_t>(i), points.begin() + static_cast<std::ptrdiff_t>(j) + 1);
                for (const std::vector<Point>& way : eightWays(points[i], points[j])) {
                    if (pathLength(way, 0, way.size() - 1) >= was - 1000 || apart(old, way) > kTidyReach || !clear(way)) continue;
                    better.insert(better.end(), way.begin() + 1, way.end());
                    i = j;
                    jumped = changed = true;
                    break;
                }
            }
            if (!jumped) {
                better.push_back(points[i + 1]);
                ++i;
            }
        }
        if (!changed) continue;
        for (std::size_t i : run) gone.insert(i);
        for (std::size_t k = 1; k < better.size(); ++k) {
            if (better[k - 1] == better[k]) continue;
            Track piece = start;
            if (k > 1) piece.id = 0;   // the number stays with one piece only
            piece.a = better[k - 1];
            piece.b = better[k];
            added.push_back(piece);
        }
    }
    if (gone.empty()) return;
    // The board's tracks without the old runs, the new pieces at the end; the places of bent pieces anew.
    std::vector<Track> kept;
    std::vector<std::size_t> placeOf(tracks.size(), static_cast<std::size_t>(-1));
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (gone.count(i)) continue;
        placeOf[i] = kept.size();
        kept.push_back(tracks[i]);
    }
    std::vector<std::size_t> nowBent;
    for (std::size_t place : bent) {
        if (place < placeOf.size() && placeOf[place] != static_cast<std::size_t>(-1)) nowBent.push_back(placeOf[place]);
    }
    for (const Track& piece : added) {
        nowBent.push_back(kept.size());
        kept.push_back(piece);
    }
    tracks = kept;
    bent = nowBent;
}

Shove shoveFixed(const Board& board, int net, int layer, Point a, Point b, Coord width, const std::set<int>& fixed) {
    Shove result;
    if (width <= 0) width = board.trackWidthOn(net, layer);
    std::vector<Track> tracks = board.tracks;
    std::vector<Via> vias = board.vias;
    std::vector<std::size_t> bent, shifted;
    int moved = 0;
    // The new track pushes; then each bent piece pushes in turn, so a push goes on into the next track. Bent
    // pieces are not pushed by the new track's own net again; a few rounds at most.
    if (!pushOne(board, tracks, vias, bent, shifted, moved, net, layer, a, b, width, fixed)) return result;
    for (int round = 0; round < 6; ++round) {
        bool more = false;
        const std::vector<std::size_t> pieces = bent;
        Board around = board;   // the board as it is in this round, with the new track
        around.tracks = tracks;
        around.vias = vias;
        around.tracks.push_back({net, layer, a, b, width});
        const ClearanceCheck aroundCheck(around);
        for (std::size_t place : pieces) {
            if (place >= tracks.size()) continue;
            const Track piece = tracks[place];
            // An arc is looked at, and pushes on, by the first of its short pieces that is in the way of something.
            const std::vector<Point> way = trackPoints(piece);
            std::size_t blocked = 1;
            while (blocked < way.size() && aroundCheck.track(piece.net, piece.layer, way[blocked - 1], way[blocked], piece.width)) ++blocked;
            if (blocked >= way.size()) continue;
            // The pushed piece pushes on; the new track itself is not a thing it may push.
            const int before = moved;
            if (!pushOne(board, tracks, vias, bent, shifted, moved, piece.net, piece.layer, way[blocked - 1], way[blocked], piece.width, fixed)) return result;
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
            if (t.net != vias[v].net || t.bow != 0 || (!(t.a == at) && !(t.b == at))) continue;   // an arc has stretched: it stays one arc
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
                second.id = 0;
                tracks[i] = first;
                tracks.push_back(second);
                bent.push_back(tracks.size() - 1);
                break;
            }
        }
    }
    tidy(board, tracks, vias, bent, {net, layer, a, b, width});
    // Everything must keep the rules now: the new track, every piece that was bent and every via moved.
    Board after = board;
    after.tracks = tracks;
    after.vias = vias;
    if (!trackIsClear(after, net, layer, a, b, width)) return result;
    after.tracks.push_back({net, layer, a, b, width});
    const ClearanceCheck afterCheck(after);
    for (std::size_t place : bent) {
        if (place >= tracks.size()) continue;
        const Track& t = tracks[place];
        // An arc all along its way, not along the line between its ends.
        const std::vector<Point> way = trackPoints(t);
        for (std::size_t k = 1; k < way.size(); ++k) {
            if (!afterCheck.track(t.net, t.layer, way[k - 1], way[k], t.width)) return result;
        }
    }
    for (std::size_t v : shifted) {
        const Via& via = vias[v];
        for (int l = 0; l < board.copperLayers; ++l) {
            if (viaOnLayer(board, via, l) && !afterCheck.track(via.net, l, via.position, via.position, via.diameter > 0 ? via.diameter : board.viaDiameterOf(via.net))) return result;
        }
    }
    result.ok = true;
    result.moved = moved;
    result.viasMoved = static_cast<int>(shifted.size());
    result.tracks = tracks;
    result.vias = vias;
    return result;
}

}  // namespace

Shove shoveTracks(const Board& board, int net, int layer, Point a, Point b, Coord width) {
    if (width <= 0) width = board.trackWidthOn(net, layer);
    return shoveFixed(board, net, layer, a, b, width, {});
}

Shove shoveMany(const Board& board, const std::vector<Track>& laid) {
    Shove result;
    std::set<int> fixed;
    for (const Track& t : laid) fixed.insert(t.net);
    Board work = board;
    std::vector<Track> placed;   // the new tracks laid so far: in the way of the next, never pushed
    for (const Track& t : laid) {
        Board with = work;
        with.tracks.insert(with.tracks.end(), placed.begin(), placed.end());
        if (!trackIsClear(with, t.net, t.layer, t.a, t.b, t.width)) {
            const Shove pushed = shoveFixed(with, t.net, t.layer, t.a, t.b, t.width > 0 ? t.width : board.trackWidthOn(t.net, t.layer), fixed);
            if (!pushed.ok) return result;
            // The new tracks so far are taken out again: they were never moved, only renumbered.
            std::vector<Track> rest = pushed.tracks;
            for (const Track& mine : placed) {
                const auto found = findTrack(rest, mine);
                if (found != rest.end()) rest.erase(found);
            }
            work.tracks = rest;
            work.vias = pushed.vias;
            result.moved += pushed.moved;
            result.viasMoved += pushed.viasMoved;
        }
        placed.push_back(t);
    }
    result.ok = true;
    result.tracks = work.tracks;
    result.vias = work.vias;
    return result;
}

namespace {
Drag settle(const Board& board, const std::vector<Track>& tracks, const std::vector<Track>& pieces, bool shove);
}  // namespace

Drag dragTrack(const Board& board, int index, Point by, bool shove) {
    Drag result;
    if (index < 0 || index >= static_cast<int>(board.tracks.size())) return result;
    const Track t = board.tracks[static_cast<std::size_t>(index)];
    if (t.locked) return result;
    if (t.bow != 0) {
        // An arc is dragged by its middle, as in KiCad: its ends stay, it bows out further or less as far
        // as the mouse went across the line between them (through straight to the other side too).
        const Vec2 a = toVec(t.a), b = toVec(t.b);
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        if (length < 1) return result;
        const Point middle = arcMiddle(t.a, t.b, t.bow);
        const Point to{middle.x + by.x, middle.y + by.y};
        Track bent = t;
        bent.bow = arcBow(t.a, t.b, to);
        if (bent.bow == t.bow) return result;
        // Not past a half circle: the arc would run back over its own ends.
        if (std::abs(static_cast<double>(bent.bow)) > length / 2.0) bent.bow = static_cast<Coord>(std::llround(std::copysign(length / 2.0, static_cast<double>(bent.bow))));
        std::vector<Track> tracks = board.tracks;
        tracks.erase(tracks.begin() + index);
        return settle(board, tracks, {bent}, shove);
    }
    const Vec2 a = toVec(t.a), b = toVec(t.b);
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    if (length < 1) return result;
    const Vec2 u{(b.x - a.x) / length, (b.y - a.y) / length}, n{-u.y, u.x};
    const double across = static_cast<double>(by.x) * n.x + static_cast<double>(by.y) * n.y;
    if (std::abs(across) < 1) return result;
    const Vec2 s{n.x * across, n.y * across};
    std::vector<Track> tracks = board.tracks;
    std::vector<std::size_t> changed = {static_cast<std::size_t>(index)};
    Track moved = t;
    // Each end: a single track of the net meeting it slides along its own line; else a 45 degree piece
    // from the old end joins the moved one.
    for (const bool atA : {true, false}) {
        const Point end = atA ? t.a : t.b;
        std::vector<std::size_t> meeting;
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (static_cast<int>(i) != index && tracks[i].net == t.net && tracks[i].layer == t.layer && (tracks[i].a == end || tracks[i].b == end)) meeting.push_back(i);
        }
        bool onVia = false;
        for (const Via& via : board.vias) onVia = onVia || via.position == end;
        const Vec2 shifted{toVec(end).x + s.x, toVec(end).y + s.y};
        // The other track's line, when one track meets this end and does not run on in the same line.
        bool slide = meeting.size() == 1 && !onVia;
        Vec2 f{}, d{};
        if (slide) {
            const Track& other = tracks[meeting.front()];
            f = toVec(other.a == end ? other.b : other.a);
            d = {toVec(end).x - f.x, toVec(end).y - f.y};
            slide = std::abs(d.x * u.y - d.y * u.x) > 1e-6 * std::hypot(d.x, d.y);
            // Sliding works only while the other track keeps a piece of its length; past its far end a
            // bend joins instead.
            if (slide) {
                const double k = ((shifted.x - f.x) * u.y - (shifted.y - f.y) * u.x) / (d.x * u.y - d.y * u.x);
                slide = k > 0.05;
            }
        }
        if (slide) {
            Track& other = tracks[meeting.front()];
            if (other.locked || other.bow != 0) return result;
            // Where the moved line crosses the line of the other track.
            const double k = ((shifted.x - f.x) * u.y - (shifted.y - f.y) * u.x) / (d.x * u.y - d.y * u.x);
            const Point p = snap({f.x + d.x * k, f.y + d.y * k});
            if (other.a == end) other.a = p; else other.b = p;
            changed.push_back(meeting.front());
            (atA ? moved.a : moved.b) = p;
        } else {
            // From the old end at 45 degrees into the moved line.
            const double inward = atA ? 1.0 : -1.0;
            const Vec2 corner{shifted.x + u.x * std::abs(across) * inward, shifted.y + u.y * std::abs(across) * inward};
            if (2 * std::abs(across) >= length) return result;   // too short to take both bends
            const Point p = snap(corner);
            Track join = t;
            join.a = end;
            join.b = p;
            tracks.push_back(join);
            changed.push_back(tracks.size() - 1);
            (atA ? moved.a : moved.b) = p;
        }
    }
    tracks[static_cast<std::size_t>(index)] = moved;
    std::vector<Track> pieces;
    std::sort(changed.begin(), changed.end());
    changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
    for (std::size_t place : changed) {
        if (place != static_cast<std::size_t>(index)) pieces.push_back(tracks[place]);
    }
    pieces.push_back(moved);
    for (auto it = changed.rbegin(); it != changed.rend(); ++it) tracks.erase(tracks.begin() + static_cast<std::ptrdiff_t>(*it));
    return settle(board, tracks, pieces, shove);
}

namespace {

// The pieces that changed in a drag, taken out of `tracks`: the rest of the board makes room for them one
// by one, or without pushing they must fit as they are. The pieces come back at the end, in their order.
Drag settle(const Board& board, const std::vector<Track>& tracks, const std::vector<Track>& pieces, bool shove) {
    Drag result;
    Board work = board;
    work.tracks = tracks;
    const auto withPieces = [&](const Board& base) {
        Board all = base;
        all.tracks.insert(all.tracks.end(), pieces.begin(), pieces.end());
        return all;
    };
    // An arc pushes and is checked by the short straight pieces along it.
    const auto ways = [](const Track& piece) {
        std::vector<std::pair<Point, Point>> out;
        const std::vector<Point> way = trackPoints(piece);
        for (std::size_t k = 1; k < way.size(); ++k) out.push_back({way[k - 1], way[k]});
        return out;
    };
    for (const Track& piece : pieces) {
        for (const auto& [from, to] : ways(piece)) {
            if (trackIsClear(withPieces(work), piece.net, piece.layer, from, to, piece.width)) continue;
            if (!shove) return result;
            const Shove pushed = shoveTracks(work, piece.net, piece.layer, from, to, piece.width);
            if (!pushed.ok) return result;
            work.tracks = pushed.tracks;
            work.vias = pushed.vias;
            result.moved += pushed.moved;
        }
    }
    const Board after = withPieces(work);
    for (const Track& piece : pieces) {
        for (const auto& [from, to] : ways(piece)) {
            if (!trackIsClear(after, piece.net, piece.layer, from, to, piece.width)) return result;
        }
    }
    result.ok = true;
    result.tracks = after.tracks;
    result.vias = after.vias;
    return result;
}

// The way from `from` to `to` along the eight directions: one piece, or two - leaving `from` in the
// direction `keep` when that is one of the two ways, else at 45 degrees first.
std::vector<Point> octilinear(Point from, Point to, Vec2 keep) {
    const Coord dx = to.x - from.x, dy = to.y - from.y;
    if (dx == 0 || dy == 0 || std::abs(dx) == std::abs(dy)) return {from, to};
    const Coord m = std::min(std::abs(dx), std::abs(dy)), sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    const Point diagonalFirst{from.x + sx * m, from.y + sy * m};
    const Point straightFirst{to.x - sx * m, to.y - sy * m};
    const auto along = [&](Point mid) {
        const double lx = static_cast<double>(mid.x - from.x), ly = static_cast<double>(mid.y - from.y), l = std::hypot(lx, ly);
        return l > 0 && std::abs(lx / l * keep.x + ly / l * keep.y - 1) < 1e-6;
    };
    return {from, along(straightFirst) ? straightFirst : diagonalFirst, to};
}

}  // namespace

Drag dragCorner(const Board& board, int index, bool atB, Point to, bool shove) {
    Drag result;
    if (index < 0 || index >= static_cast<int>(board.tracks.size())) return result;
    const Track t = board.tracks[static_cast<std::size_t>(index)];
    const Point corner = atB ? t.b : t.a;
    if (t.locked || to == corner) return result;
    // The one other track of the net that meets the corner; no via, no pad there.
    int other = -1;
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const Track& u = board.tracks[i];
        if (static_cast<int>(i) == index || u.net != t.net || u.layer != t.layer || (!(u.a == corner) && !(u.b == corner))) continue;
        if (other >= 0) return result;   // a branch
        other = static_cast<int>(i);
    }
    if (other < 0) return result;
    const Track u = board.tracks[static_cast<std::size_t>(other)];
    if (u.locked || u.width != t.width) return result;
    for (const Via& via : board.vias) {
        if (via.position == corner) return result;
    }
    for (const Footprint& part : board.footprints) {
        for (const Pad& pad : part.pads) {
            if (pad.net == t.net && distance(toVec(corner), padShape(part, pad)) <= 0) return result;
        }
    }
    // Each track from its far end to the new corner.
    std::vector<Track> pieces;
    for (const Track& track : {u, t}) {
        const Point far = track.a == corner ? track.b : track.a;
        if (track.bow != 0) {
            // An arc keeps its bow and follows the corner with its end: it stretches and turns, no bend added.
            Track piece = track;
            (track.a == corner ? piece.a : piece.b) = to;
            if (piece.a == piece.b) return result;
            pieces.push_back(piece);
            continue;
        }
        const double lx = static_cast<double>(corner.x - far.x), ly = static_cast<double>(corner.y - far.y), l = std::hypot(lx, ly);
        const std::vector<Point> way = octilinear(far, to, l > 0 ? Vec2{lx / l, ly / l} : Vec2{0, 0});
        for (std::size_t k = 1; k < way.size(); ++k) {
            if (way[k - 1] == way[k]) continue;
            Track piece = track;
            piece.a = way[k - 1];
            piece.b = way[k];
            pieces.push_back(piece);
        }
    }
    std::vector<Track> tracks = board.tracks;
    tracks.erase(tracks.begin() + std::max(index, other));
    tracks.erase(tracks.begin() + std::min(index, other));
    return settle(board, tracks, pieces, shove);
}

}  // namespace ctrlboard::route
