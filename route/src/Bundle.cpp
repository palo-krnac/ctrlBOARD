#include "ctrlboard/route/Bundle.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <queue>
#include <set>

#include "WalkField.h"
#include "ctrlboard/route/Shove.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using namespace detail;
using core::Board;
using core::Track;
using core::Via;
using core::toVec;

namespace {

constexpr double kRoot = 1.41421356237309505;

Vec2 plus(Vec2 a, Vec2 b, double k) { return {a.x + b.x * k, a.y + b.y * k}; }
double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
Vec2 leftOf(Vec2 d) { return {-d.y, d.x}; }

Vec2 eighth(Vec2 d) {
    const double step = 3.14159265358979323846 / 4;
    const double angle = std::round(std::atan2(d.y, d.x) / step) * step;
    return {std::round(std::cos(angle) * 1e12) / 1e12, std::round(std::sin(angle) * 1e12) / 1e12};
}

Vec2 between(Vec2 a, Vec2 b) {
    const double x = b.x - a.x, y = b.y - a.y, l = std::hypot(x, y);
    return l > 0 ? Vec2{x / l, y / l} : Vec2{0, 0};
}

// The direction of the row the points stand in: of the two furthest apart, along one of the eight. For points in
// several rows (a ball grid) the row that lies across the way to `aim`.
Vec2 rowOf(const std::vector<Vec2>& points, Vec2 aim) {
    double best = -1;
    Vec2 row{1, 0};
    for (std::size_t i = 0; i < points.size(); ++i) {
        for (std::size_t j = i + 1; j < points.size(); ++j) {
            const double away = std::hypot(points[j].x - points[i].x, points[j].y - points[i].y);
            if (away > best) best = away, row = between(points[i], points[j]);
        }
    }
    if (best <= 0) return {1, 0};
    row = eighth(row);
    double low = 1e300, high = -1e300;
    Vec2 mean{0, 0};
    for (const Vec2& p : points) {
        low = std::min(low, dot(p, leftOf(row))), high = std::max(high, dot(p, leftOf(row)));
        mean = plus(mean, p, 1.0 / static_cast<double>(points.size()));
    }
    if (high - low < 250'000) return row;
    return std::abs(aim.x - mean.x) > std::abs(aim.y - mean.y) ? Vec2{0, 1} : Vec2{1, 0};
}

// Out of several rows: each end that has others before it goes at 45 degrees into a gap between them and straight
// on, to the line all are clear of. `prefer`: to which side first.
struct Escape {
    std::vector<std::vector<Vec2>> ways;      // from the end to that line; empty for one that is in front
    std::vector<std::optional<BundleEnd>> ends;
    bool rows = false;
};

Escape escape(const std::vector<std::optional<BundleEnd>>& ends, Vec2 out, const std::vector<Field>& fields, const std::vector<std::vector<double>>& apart, int prefer) {
    Escape result;
    result.ends = ends;
    result.ways.resize(ends.size());
    const Vec2 side = leftOf(out);
    std::vector<std::size_t> order;
    double front = -1e300;
    for (std::size_t i = 0; i < ends.size(); ++i) {
        if (!ends[i]) continue;
        order.push_back(i);
        front = std::max(front, dot(toVec(ends[i]->at), out) + ends[i]->reach + 100'000);
    }
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return dot(toVec(ends[a]->at), out) > dot(toVec(ends[b]->at), out) + 1000; });
    std::vector<std::pair<std::size_t, std::vector<Vec2>>> taken;
    const auto fits = [&](std::size_t i, const std::vector<Vec2>& way) {
        for (std::size_t k = 1; k < way.size(); ++k) {
            if (!segmentFree(fields[i], way[k - 1], way[k])) return false;
            for (const auto& [j, other] : taken) {
                for (std::size_t m = 1; m < other.size(); ++m) {
                    if (core::segmentDistance(way[k - 1], way[k], other[m - 1], other[m]) < apart[i][j]) return false;
                }
            }
        }
        return true;
    };
    for (std::size_t i : order) {
        const Vec2 at = toVec(ends[i]->at);
        const double room = front - dot(at, out);
        const auto wayBy = [&](double shift) {
            std::vector<Vec2> way{at};
            if (shift != 0) way.push_back(plus(plus(at, out, std::abs(shift)), side, shift));
            way.push_back(plus(plus(at, out, room), side, shift));
            return way;
        };
        std::vector<Vec2> way = wayBy(0);
        bool found = fits(i, way);
        for (double shift = 50'000; !found && shift <= std::min(room, 1'500'000.0); shift += 50'000) {
            for (const int to : {prefer, -prefer}) {
                const std::vector<Vec2> bent = wayBy(shift * to);
                if (!fits(i, bent)) continue;
                way = bent;
                found = result.rows = true;
                break;
            }
        }
        if (way.size() > 2) {
            result.ways[i] = way;
            result.ends[i] = BundleEnd{{static_cast<Coord>(std::llround(way.back().x)), static_cast<Coord>(std::llround(way.back().y))}, 0};
        }
        taken.push_back({i, way});
    }
    return result;
}

// The tracks between a row of ends and the lanes, seen from the row: `out` away from it, `side` to the left of
// that. Each runs straight out, bends at 45 degrees on to its lane and is there at `length`.
struct Gather {
    bool ok = false;
    double length = 0;                          // from the line `zero` of the row
    std::vector<std::vector<Vec2>> ways;        // from the end on, by lane; empty for a lane without an end
};

// `place` of each lane to the side; `apart[i]` between the middles of lanes i and i+1 (in the order of `order`).
Gather gather(const std::vector<std::optional<BundleEnd>>& ends, const std::vector<std::size_t>& order, const std::vector<double>& place, const std::vector<double>& apart, Vec2 zero,
              Vec2 out) {
    Gather result;
    result.ways.resize(ends.size());
    const Vec2 side = leftOf(out);
    std::vector<std::size_t> have;
    double base = 0;
    for (std::size_t k = 0; k < order.size(); ++k) {
        if (!ends[order[k]]) continue;
        have.push_back(k);
        const Vec2 at = toVec(ends[order[k]]->at);
        base = std::max(base, dot({at.x - zero.x, at.y - zero.y}, out) + ends[order[k]]->reach + 100'000);
    }
    const auto sideOf = [&](std::size_t k) {
        const Vec2 at = toVec(ends[order[k]]->at);
        return dot({at.x - zero.x, at.y - zero.y}, side);
    };
    std::map<std::size_t, double> bend;
    const auto gapOf = [&](std::size_t from, std::size_t to) {
        double sum = 0;
        for (std::size_t k = from; k < to; ++k) sum += apart[k];
        return sum;
    };
    for (std::size_t k : have) bend[k] = base;
    // Two that bend to the same side keep their distance on the slant: the one that comes behind bends later.
    for (std::size_t i = 1; i < have.size(); ++i) {   // to the right (down): the lower first
        const std::size_t a = have[i - 1], b = have[i];
        if (place[a] - sideOf(a) < -1 && place[b] - sideOf(b) < -1) bend[b] = std::max(bend[b], bend[a] + std::max(0.0, gapOf(a, b) * kRoot - (sideOf(b) - sideOf(a))));
    }
    for (std::size_t i = have.size(); i-- > 1;) {     // to the left (up): the upper first
        const std::size_t a = have[i - 1], b = have[i];
        if (place[a] - sideOf(a) > 1 && place[b] - sideOf(b) > 1) bend[a] = std::max(bend[a], bend[b] + std::max(0.0, gapOf(a, b) * kRoot - (sideOf(b) - sideOf(a))));
    }
    for (std::size_t k : have) {
        const double shift = place[k] - sideOf(k);
        const Vec2 at = toVec(ends[order[k]]->at);
        std::vector<Vec2>& way = result.ways[order[k]];
        way = {at};
        way.push_back(plus(plus(zero, out, bend[k]), side, sideOf(k)));
        way.push_back(plus(plus(zero, out, bend[k] + std::abs(shift)), side, place[k]));
        result.length = std::max(result.length, bend[k] + std::abs(shift));
    }
    result.ok = true;
    return result;
}

// A line moved to its left by `by`; nothing when a piece of it would turn round.
bool moved(const std::vector<Vec2>& axis, double by, std::vector<Vec2>& out) {
    out.clear();
    for (std::size_t i = 0; i < axis.size(); ++i) {
        if (i == 0 || i + 1 == axis.size()) {
            const Vec2 d = i == 0 ? between(axis[0], axis[1]) : between(axis[i - 1], axis[i]);
            out.push_back(plus(axis[i], leftOf(d), by));
            continue;
        }
        const Vec2 u = between(axis[i - 1], axis[i]), v = between(axis[i], axis[i + 1]);
        const double c = 1 + dot(u, v);
        if (c < 0.9) return false;   // sharper than a right angle
        const Vec2 n = leftOf(u), m = leftOf(v);
        out.push_back({axis[i].x + (n.x + m.x) / c * by, axis[i].y + (n.y + m.y) / c * by});
    }
    for (std::size_t i = 1; i < out.size(); ++i) {
        const Vec2 was{axis[i].x - axis[i - 1].x, axis[i].y - axis[i - 1].y}, now{out[i].x - out[i - 1].x, out[i].y - out[i - 1].y};
        if (dot(was, now) < 0) return false;
    }
    return true;
}

// On to whole nanometres so that every piece lies exactly along its one of the eight directions; the ends that are
// pads stay where they are.
std::vector<Point> squared(const std::vector<Vec2>& line, bool keepLast) {
    std::vector<Vec2> way;
    for (const Vec2& p : line) {
        if (!way.empty() && std::hypot(p.x - way.back().x, p.y - way.back().y) < 5) {
            way.back() = way.size() == 1 ? way.back() : p;
            continue;
        }
        if (way.size() >= 2) {
            const Vec2 u = between(way[way.size() - 2], way.back()), v = between(way.back(), p);
            if (dot(u, v) > 1 - 1e-6) way.pop_back();
        }
        way.push_back(p);
    }
    std::vector<Point> out;
    for (const Vec2& p : way) out.push_back({static_cast<Coord>(std::llround(p.x)), static_cast<Coord>(std::llround(p.y))});
    std::vector<Vec2> directions;
    for (std::size_t i = 1; i < way.size(); ++i) {
        const Vec2 is = between(way[i - 1], way[i]), near = eighth(is);
        directions.push_back(dot(is, near) > 1 - 1e-7 || std::hypot(way[i].x - way[i - 1].x, way[i].y - way[i - 1].y) < 2000 ? near : Vec2{2, 2});   // along a curve: as it is
    }
    const auto level = [](Vec2 d) { return std::abs(d.y) < 1e-6; };
    const auto upright = [](Vec2 d) { return std::abs(d.x) < 1e-6; };
    const auto pull = [&](std::size_t moving, std::size_t fixed, Vec2 d, const Vec2* next) {
        // The point put on the line through the fixed one, along what the next piece leaves free.
        Point& p = out[moving];
        const Point& q = out[fixed];
        if (d.x > 1.5) return;
        if (level(d)) p.y = q.y;
        else if (upright(d)) p.x = q.x;
        else {
            const Coord sx = p.x < q.x ? -1 : 1, sy = p.y < q.y ? -1 : 1;
            if (next && upright(*next)) p.y = q.y + sy * std::abs(p.x - q.x);
            else p.x = q.x + sx * std::abs(p.y - q.y);
        }
    };
    if (out.size() < 2) return out;
    if (!keepLast) {
        for (std::size_t i = 1; i < out.size(); ++i) pull(i, i - 1, directions[i - 1], i < directions.size() ? &directions[i] : nullptr);
        return out;
    }
    // Both ends stay: from each end inwards, and the last corner where the two meet takes from both.
    for (std::size_t i = 1; i + 1 < out.size(); ++i) pull(i, i - 1, directions[i - 1], &directions[i]);
    if (out.size() >= 3) {
        const std::size_t c = out.size() - 2;
        const Vec2 in = directions[c - 1], on = directions[c];
        const Point a = out[c - 1], b = out[c + 1];
        if (in.x > 1.5 || on.x > 1.5) return out;
        if (level(on) || upright(on)) {
            if (level(on)) out[c].y = b.y; else out[c].x = b.x;
            if (!level(in) && !upright(in)) {
                if (level(on)) out[c].x = a.x + (out[c].x < a.x ? -1 : 1) * std::abs(out[c].y - a.y);
                else out[c].y = a.y + (out[c].y < a.y ? -1 : 1) * std::abs(out[c].x - a.x);
            }
        }
    }
    return out;
}

double laneWidth(const Board& board, int net, int layer) { return static_cast<double>(board.trackWidthOn(net, layer)); }

}  // namespace

namespace {

BundleWay attempt(const Board& board, int layer, const std::vector<BundleLane>& lanes, Point to, const BundleOptions& options, const std::vector<Field>& fields,
                  const std::vector<std::vector<double>>& gaps, int preferStart, int preferEnd, bool& rows) {
    BundleWay result;
    result.reason = "short";
    std::vector<Vec2> starts, ends;
    std::vector<std::optional<BundleEnd>> from, on;
    for (const BundleLane& lane : lanes) {
        starts.push_back(toVec(lane.start.at));
        from.push_back(lane.start);
        on.push_back(lane.end);
        if (lane.end) ends.push_back(toVec(lane.end->at));
    }
    const bool landing = !ends.empty();
    const auto middleOf = [](const std::vector<Vec2>& points, Vec2 side) {
        // Half way between the outermost ones across the lanes, at the mean along them.
        double low = 1e300, high = -1e300;
        Vec2 mean{0, 0};
        for (const Vec2& p : points) {
            low = std::min(low, dot(p, side)), high = std::max(high, dot(p, side));
            mean = plus(mean, p, 1.0 / static_cast<double>(points.size()));
        }
        return plus(mean, side, (low + high) / 2 - dot(mean, side));
    };
    const Vec2 aim = landing ? middleOf(ends, {0, 1}) : toVec(to);
    Vec2 out = options.leave;
    if (out.x == 0 && out.y == 0) {
        out = leftOf(rowOf(starts, aim));
        const Vec2 c = middleOf(starts, leftOf(out));
        if (dot({aim.x - c.x, aim.y - c.y}, out) < 0) out = {-out.x, -out.y};
    }
    const Escape leaving = escape(from, out, fields, gaps, preferStart);
    rows = rows || leaving.rows;
    from = leaving.ends;
    for (std::size_t i = 0; i < starts.size(); ++i) starts[i] = toVec(from[i]->at);
    const Vec2 side = leftOf(out), zero = middleOf(starts, side);

    // The lanes from right to left as the rows go, and their places around the middle.
    std::vector<std::size_t> order(lanes.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return dot(starts[a], side) < dot(starts[b], side); });
    std::vector<double> apart, place{0};
    for (std::size_t k = 1; k < order.size(); ++k) {
        apart.push_back(gaps[order[k - 1]][order[k]] + static_cast<double>(options.spacing));
        place.push_back(place.back() + apart.back());
    }
    const double half = place.back() / 2;
    for (double& p : place) p -= half;
    apart.push_back(0);
    const Gather open = gather(from, order, place, apart, zero, out);

    struct Close {
        Vec2 in;       // the direction the lanes arrive in
        Vec2 zero;
        Gather fan;
        Escape rows;
    };
    std::vector<Close> closes;
    if (landing) {
        const Vec2 row = rowOf(ends, zero);
        std::vector<Vec2> arrive{leftOf(row), {row.y, -row.x}};
        if (ends.size() == 1) arrive = {out, side, {-side.x, -side.y}};
        const Vec2 way{aim.x - zero.x, aim.y - zero.y};
        std::stable_sort(arrive.begin(), arrive.end(), [&](Vec2 a, Vec2 b) { return dot(a, way) > dot(b, way); });
        for (const Vec2& in : arrive) {
            // The lanes seen by one who comes in: the same order from right to left, or they would cross.
            const Vec2 left = leftOf(in);
            const Escape entering = escape(on, {-in.x, -in.y}, fields, gaps, preferEnd);
            rows = rows || entering.rows;
            std::vector<Vec2> places0;
            for (const auto& end : entering.ends) {
                if (end) places0.push_back(toVec(end->at));
            }
            bool same = true;
            double before = -1e300;
            for (std::size_t k : order) {
                if (!lanes[k].end) continue;
                const double at = dot(toVec(entering.ends[k]->at), left);
                same = same && at > before;
                before = at;
            }
            if (!same) {
                result.reason = "crossed";
                continue;
            }
            // Seen from the pads the lanes lie the other way round.
            std::vector<std::size_t> back(order.rbegin(), order.rend());
            std::vector<double> places(place.rbegin(), place.rend()), gaps;
            for (double& p : places) p = -p;
            for (std::size_t k = 1; k < places.size(); ++k) gaps.push_back(places[k] - places[k - 1]);
            gaps.push_back(0);
            Close close{in, middleOf(places0, left), {}, entering};
            close.fan = gather(entering.ends, back, places, gaps, close.zero, {-in.x, -in.y});
            closes.push_back(close);
        }
        if (closes.empty()) return result;
    } else {
        closes.push_back({{0, 0}, {}, {}, {}});
    }

    const auto lay = [&](const std::vector<Vec2>& axis, const Close& close, std::vector<std::vector<Point>>& ways) {
        ways.assign(lanes.size(), {});
        for (std::size_t k = 0; k < order.size(); ++k) {
            std::vector<Vec2> lane;
            if (!moved(axis, place[k], lane)) return false;
            const std::vector<Vec2>& first = open.ways[order[k]];
            // The lane is reached before its first corner.
            if (dot({lane[1].x - first.back().x, lane[1].y - first.back().y}, out) < -1) return false;
            const std::vector<Vec2>& before = leaving.ways[order[k]];
            std::vector<Vec2> line(before.begin(), before.end());
            line.insert(line.end(), first.begin(), first.end());
            line.insert(line.end(), lane.begin() + 1, lane.end() - 1);
            const bool lands = landing && lanes[order[k]].end.has_value();
            if (lands) {
                const std::vector<Vec2>& last = close.fan.ways[order[k]];
                if (dot({last.back().x - lane[lane.size() - 2].x, last.back().y - lane[lane.size() - 2].y}, close.in) < -1) return false;
                if (axis.size() == 2 && dot({last.back().x - first.back().x, last.back().y - first.back().y}, close.in) < -1) return false;
                line.insert(line.end(), last.rbegin(), last.rend());
                const std::vector<Vec2>& behind = close.rows.ways[order[k]];
                line.insert(line.end(), behind.rbegin(), behind.rend());
            } else {
                line.push_back(lane.back());
            }
            ways[order[k]] = squared(line, lands);
        }
        return true;
    };
    const auto free = [&](const std::vector<std::vector<Point>>& ways) {
        for (std::size_t i = 0; i < ways.size(); ++i) {
            for (std::size_t k = 1; k < ways[i].size(); ++k) {
                if (!segmentFree(fields[i], toVec(ways[i][k - 1]), toVec(ways[i][k]))) return false;
            }
        }
        return true;
    };
    const auto take = [&](std::vector<std::vector<Point>> ways, Vec2 last, bool clear) {
        result.ok = true;
        result.clear = clear;
        result.reason.clear();
        result.ways = std::move(ways);
        result.last = last;
    };
    const auto rounded = [](Vec2 p) { return Point{static_cast<Coord>(std::llround(p.x)), static_cast<Coord>(std::llround(p.y))}; };

    // The board with the copper of all of them made that of the first.
    const auto asOne = [&] {
        Board merged = board;
        std::set<int> nets;
        for (const BundleLane& lane : lanes) nets.insert(lane.net);
        const int one = lanes.front().net;
        for (core::Footprint& part : merged.footprints) {
            for (core::Pad& pad : part.pads) {
                if (nets.count(pad.net)) pad.net = one;
            }
        }
        for (Track& track : merged.tracks) {
            if (nets.count(track.net)) track.net = one;
        }
        for (Via& via : merged.vias) {
            if (nets.count(via.net)) via.net = one;
        }
        return merged;
    };
    if (options.hug > 0 && !landing) {
        const Board merged = asOne();
        const Coord fat = static_cast<Coord>(2 * half + laneWidth(board, lanes.front().net, layer));
        for (const double room : {0.4142 * half + 20'000, half + 20'000}) {
            const FollowWay beside = followWay(merged, lanes.front().net, layer, rounded(plus(zero, out, open.length + room)), to, fat, out, options.hug + half);
            if (!beside.found || !beside.clear) continue;
            std::vector<Vec2> axis{zero};
            for (Point p : beside.line()) {
                const Vec2 v = toVec(p);
                if (std::hypot(v.x - axis.back().x, v.y - axis.back().y) < 5) continue;
                if (axis.size() >= 2 && dot(between(axis[axis.size() - 2], axis.back()), between(axis.back(), v)) > 1 - 1e-6) axis.pop_back();
                axis.push_back(v);
            }
            std::vector<std::vector<Point>> along;
            if (axis.size() < 2 || !lay(axis, closes.front(), along) || !free(along)) continue;
            take(std::move(along), between(axis[axis.size() - 2], axis.back()), true);
            return result;
        }
    }

    HandOptions hand;
    hand.posture = options.posture;
    hand.fixed = options.fixed;
    hand.before = out;
    struct Shape {
        std::vector<Vec2> axis;
        const Close* close;
    };
    std::vector<Shape> shapes;
    std::vector<std::vector<Point>> ways;
    for (const Close& close : closes) {
        // Room for a turn of 45 degrees where the lanes come together, then for a right angle.
        for (const double room : {0.4142 * half + 20'000, half + 20'000}) {
            const Vec2 turn = plus(zero, out, open.length + room);
            const Vec2 goal = landing ? plus(close.zero, close.in, -(close.fan.length + room)) : toVec(to);
            const auto offer = [&](const std::vector<Vec2>& middle) {
                std::vector<Vec2> axis{zero};
                for (const Vec2& p : middle) {
                    if (std::hypot(p.x - axis.back().x, p.y - axis.back().y) < 5) continue;
                    if (axis.size() >= 2 && dot(between(axis[axis.size() - 2], axis.back()), between(axis.back(), p)) > 1 - 1e-6) axis.pop_back();
                    axis.push_back(p);
                }
                if (landing) {
                    if (axis.size() >= 2 && dot(between(axis[axis.size() - 2], axis.back()), close.in) > 1 - 1e-6) axis.pop_back();
                    axis.push_back(close.zero);
                }
                if (axis.size() < 2) return false;
                std::vector<std::vector<Point>> tried;
                if (!lay(axis, close, tried)) return false;
                if (free(tried)) {
                    take(std::move(tried), between(axis[axis.size() - 2], axis.back()), true);
                    return true;
                }
                shapes.push_back({axis, &close});
                return false;
            };
            // Straight on, when the end lies there.
            const Vec2 ahead{goal.x - zero.x, goal.y - zero.y};
            if (std::abs(dot(ahead, side)) < 5 && dot(ahead, out) > open.length) {
                if (offer({goal})) return result;
            }
            const Point a = rounded(turn), b = rounded(goal);
            if (landing) {   // in line with the pads at its end as well
                hand.endAxis = close.in;
                hand.endHalf = half;
                hand.startAxis = out;
                hand.startHalf = half;
            }
            for (const std::vector<Point>& shape : handShapes(a, b, hand)) {
                std::vector<Vec2> middle;
                for (Point p : shape) middle.push_back(toVec(p));
                if (offer(middle)) return result;
            }
        }
    }
    if (shapes.empty() && !landing) {
        // The mouse is nearer than the tracks need to come together: as far as that takes, for something to see.
        const Vec2 near = plus(zero, out, std::max(open.length, dot({aim.x - zero.x, aim.y - zero.y}, out)));
        if (lay({zero, near}, closes.front(), ways)) {
            const bool clear = free(ways);
            take(std::move(ways), out, clear);
        }
        return result;
    }
    if (shapes.empty()) return result;
    if (options.shove) {
        // The poured copper does not count here and is much to copy: without it.
        core::Board light = board;
        for (core::Zone& zone : light.zones) {
            zone.fill.clear();
            zone.filled.clear();
        }
        for (std::size_t i = 0; i < shapes.size() && i < 2; ++i) {
            if (!lay(shapes[i].axis, *shapes[i].close, ways)) continue;
            std::vector<Track> laid;
            for (std::size_t k = 0; k < ways.size(); ++k) {
                for (std::size_t j = 1; j < ways[k].size(); ++j) {
                    if (!(ways[k][j - 1] == ways[k][j])) laid.push_back({lanes[k].net, layer, ways[k][j - 1], ways[k][j], board.trackWidthOn(lanes[k].net, layer)});
                }
            }
            Shove pushed = shoveMany(light, laid);
            if (!pushed.ok) continue;
            const std::vector<Vec2>& axis = shapes[i].axis;
            take(ways, between(axis[axis.size() - 2], axis.back()), true);
            result.pushed = true;
            result.tracks = std::move(pushed.tracks);
            result.vias = std::move(pushed.vias);
            return result;
        }
    }
    if (options.walk) {
        // Around what is in the way as one broad track to which the copper of all of them is its own.
        const Board merged = asOne();
        const int one = lanes.front().net;
        const Coord fat = static_cast<Coord>(2 * half + laneWidth(board, one, layer));
        for (const Close& close : closes) {
            for (const double room : {0.4142 * half + 20'000, half + 20'000}) {
                const Vec2 turn = plus(zero, out, open.length + room), goal = landing ? plus(close.zero, close.in, -(close.fan.length + room)) : toVec(to);
                const std::vector<Point> around = walkAround(merged, one, layer, rounded(turn), rounded(goal), fat);
                if (around.size() < 2) continue;
                std::vector<Vec2> axis{zero};
                for (Point p : around) {
                    const Vec2 v = toVec(p);
                    if (axis.size() >= 2 && dot(between(axis[axis.size() - 2], axis.back()), between(axis.back(), v)) > 1 - 1e-6) axis.pop_back();
                    axis.push_back(v);
                }
                if (landing) {
                    if (dot(between(axis[axis.size() - 2], axis.back()), close.in) > 1 - 1e-6) axis.pop_back();
                    axis.push_back(close.zero);
                }
                if (lay(axis, close, ways) && free(ways)) {
                    take(std::move(ways), between(axis[axis.size() - 2], axis.back()), true);
                    return result;
                }
            }
        }
    }
    if (lay(shapes.front().axis, *shapes.front().close, ways)) {
        const std::vector<Vec2>& axis = shapes.front().axis;
        take(std::move(ways), between(axis[axis.size() - 2], axis.back()), false);
    }
    return result;
}

}  // namespace

BundleWay bundleWay(const Board& board, int layer, const std::vector<BundleLane>& lanes, Point to, const BundleOptions& options) {
    BundleWay best;
    best.reason = "short";
    if (lanes.size() < 2) return best;
    const std::vector<core::CopperItem> copper = core::collectCopper(board);
    const std::vector<Shape> holes = core::mechanicalHoles(board);
    std::vector<Field> fields;
    std::vector<std::vector<double>> gaps(lanes.size(), std::vector<double>(lanes.size(), 0));   // between the middles of two tracks
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        fields.push_back(fieldFrom(board, copper, holes, lanes[i].net, layer, 0));
        for (std::size_t j = 0; j < lanes.size(); ++j) {
            gaps[i][j] = (laneWidth(board, lanes[i].net, layer) + laneWidth(board, lanes[j].net, layer)) / 2 + static_cast<double>(board.clearanceBetween(lanes[i].net, lanes[j].net)) + 1000;
        }
    }
    // Out of several rows a track may go to either side of the one before it: the sides are tried until the order
    // is that of the other end and the way is clear.
    for (const auto& [start, end] : {std::pair{1, 1}, std::pair{-1, 1}, std::pair{1, -1}, std::pair{-1, -1}}) {
        bool rows = false;
        BundleWay way = attempt(board, layer, lanes, to, options, fields, gaps, start, end, rows);
        if (way.clear) return way;
        if ((way.ok && !best.ok) || (!best.ok && way.reason == "crossed")) best = std::move(way);
        if (!rows) break;
    }
    return best;
}

std::vector<BundleEnd> bundleVias(const Board& board, const std::vector<BundleLane>& lanes, Point at, Vec2 direction) {
    // Across the direction, in the order the lanes stand in now.
    const Vec2 side = leftOf(direction);
    std::vector<std::size_t> order(lanes.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return dot(toVec(lanes[a].start.at), side) < dot(toVec(lanes[b].start.at), side); });
    std::vector<double> place{0};
    const auto sizeOf = [&](std::size_t k) { return board.viaSizeAt(lanes[order[k]].net, at); };
    for (std::size_t k = 1; k < order.size(); ++k) {
        const auto [d0, h0] = sizeOf(k - 1);
        const auto [d1, h1] = sizeOf(k);
        const double copper = static_cast<double>(d0 + d1) / 2 + static_cast<double>(board.clearanceBetween(lanes[order[k - 1]].net, lanes[order[k]].net));
        const double holes = static_cast<double>(h0 + h1) / 2 + static_cast<double>(board.rules.holeToHole);
        place.push_back(place.back() + std::max(copper, holes) + 2000);
    }
    std::vector<BundleEnd> out(lanes.size());
    for (std::size_t k = 0; k < order.size(); ++k) {
        const Vec2 p = plus(toVec(at), side, place[k] - place.back() / 2);
        out[order[k]] = {{static_cast<Coord>(std::llround(p.x)), static_cast<Coord>(std::llround(p.y))}, static_cast<double>(sizeOf(k).first) / 2};
    }
    return out;
}

int removeOldWay(Board& board, int net, const std::vector<Track>& laid, Point a, int layerA, Point b, int layerB) {
    if (a == b && layerA == layerB) return 0;
    const auto same = [](const Track& x, const Track& y) { return x.net == y.net && x.layer == y.layer && x.width == y.width && x.a == y.a && x.b == y.b; };
    using Node = std::tuple<Coord, Coord, int>;   // a point on a layer; layer -1: a pad (its x: footprint, its y: pad)
    struct Edge {
        Node from, to;
        int track = -1, via = -1;
        Point p, q;          // of a track, the part of it
    };
    std::vector<Edge> edges;
    const bool poured = std::any_of(board.zones.begin(), board.zones.end(), [&](const core::Zone& zone) { return zone.net == net; });
    // A point that lies in a pad of the net is that pad.
    const auto nodeAt = [&](Point p, int layer) -> Node {
        for (std::size_t f = 0; f < board.footprints.size(); ++f) {
            const core::Footprint& part = board.footprints[f];
            for (std::size_t i = 0; i < part.pads.size(); ++i) {
                if (part.pads[i].net != net) continue;
                const int on = core::padLayer(board, part, part.pads[i]);
                if ((on < 0 || on == layer) && core::distance(toVec(p), core::padShape(part, part.pads[i])) <= 0) return {static_cast<Coord>(f), static_cast<Coord>(i), -1};
            }
        }
        return {p.x, p.y, layer};
    };
    const auto inside = [](const Track& t, Point p) {
        return !(p == t.a) && !(p == t.b) && core::pointSegmentDistance(toVec(p), toVec(t.a), toVec(t.b)) < 2;
    };
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const Track& t = board.tracks[i];
        if (t.net != net || std::any_of(laid.begin(), laid.end(), [&](const Track& mine) { return same(t, mine); })) continue;
        // Parted where the new way joins it and where other tracks of the net end on it.
        std::vector<Point> cuts{t.a, t.b};
        if (t.bow == 0) {
            if (t.layer == layerA && inside(t, a)) cuts.push_back(a);
            if (t.layer == layerB && inside(t, b)) cuts.push_back(b);
            for (const Track& other : board.tracks) {
                if (&other == &t || other.net != net || other.layer != t.layer) continue;
                if (std::any_of(laid.begin(), laid.end(), [&](const Track& mine) { return same(other, mine); })) continue;
                for (Point end : {other.a, other.b}) {
                    if (inside(t, end)) cuts.push_back(end);
                }
            }
            for (const Via& via : board.vias) {
                if (via.net == net && inside(t, via.position)) cuts.push_back(via.position);
            }
            const auto along = [&](Point p) { return static_cast<double>(p.x - t.a.x) * static_cast<double>(t.b.x - t.a.x) + static_cast<double>(p.y - t.a.y) * static_cast<double>(t.b.y - t.a.y); };
            std::sort(cuts.begin(), cuts.end(), [&](Point p, Point q) { return along(p) < along(q); });
            cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        }
        for (std::size_t k = 1; k < cuts.size(); ++k) edges.push_back({nodeAt(cuts[k - 1], t.layer), nodeAt(cuts[k], t.layer), static_cast<int>(i), -1, cuts[k - 1], cuts[k]});
    }
    for (std::size_t i = 0; i < board.vias.size(); ++i) {
        const Via& via = board.vias[i];
        if (via.net != net) continue;
        std::vector<int> layers;
        for (int layer = 0; layer < board.copperLayers; ++layer) {
            if (!viaOnLayer(board, via, layer)) continue;
            const bool used = std::any_of(edges.begin(), edges.end(), [&](const Edge& e) { return e.track >= 0 && board.tracks[static_cast<std::size_t>(e.track)].layer == layer && (e.p == via.position || e.q == via.position); });
            if (used) layers.push_back(layer);
        }
        for (std::size_t k = 1; k < layers.size(); ++k) edges.push_back({nodeAt(via.position, layers[k - 1]), nodeAt(via.position, layers[k]), -1, static_cast<int>(i), via.position, via.position});
    }
    std::map<Node, std::vector<std::size_t>> at;
    for (std::size_t e = 0; e < edges.size(); ++e) {
        if (edges[e].from == edges[e].to) continue;
        at[edges[e].from].push_back(e);
        at[edges[e].to].push_back(e);
    }
    const Node start = nodeAt(a, layerA), goal = nodeAt(b, layerB);
    if (start == goal || !at.count(start) || !at.count(goal)) return 0;
    // From the start along each piece that leaves it, on only through points where just two meet and that are no pad.
    for (std::size_t first : at[start]) {
        std::vector<std::size_t> chain{first};
        std::set<Node> seen{start};
        Node here = edges[first].from == start ? edges[first].to : edges[first].from;
        while (!(here == goal)) {
            const std::vector<std::size_t>& meeting = at[here];
            if (std::get<2>(here) < 0 || meeting.size() != 2 || !seen.insert(here).second) break;
            const std::size_t next = meeting[0] == chain.back() ? meeting[1] : meeting[0];
            chain.push_back(next);
            here = edges[next].from == here ? edges[next].to : edges[next].from;
        }
        if (!(here == goal)) continue;
        bool may = true;
        for (std::size_t e : chain) {
            if (edges[e].via >= 0) may = may && !poured && !board.vias[static_cast<std::size_t>(edges[e].via)].locked;
            else may = may && !board.tracks[static_cast<std::size_t>(edges[e].track)].locked;
        }
        if (!may) continue;
        // What is left of a track that was only used in part goes back.
        std::set<int> tracks, vias;
        for (std::size_t e : chain) (edges[e].via >= 0 ? vias : tracks).insert(edges[e].via >= 0 ? edges[e].via : edges[e].track);
        std::vector<Track> kept;
        for (std::size_t e = 0; e < edges.size(); ++e) {
            if (edges[e].track < 0 || !tracks.count(edges[e].track) || std::find(chain.begin(), chain.end(), e) != chain.end()) continue;
            Track part = board.tracks[static_cast<std::size_t>(edges[e].track)];
            part.a = edges[e].p;
            part.b = edges[e].q;
            kept.push_back(part);
        }
        for (auto it = tracks.rbegin(); it != tracks.rend(); ++it) board.tracks.erase(board.tracks.begin() + *it);
        for (auto it = vias.rbegin(); it != vias.rend(); ++it) board.vias.erase(board.vias.begin() + *it);
        board.tracks.insert(board.tracks.end(), kept.begin(), kept.end());
        return static_cast<int>(tracks.size() + vias.size());
    }
    return 0;
}

}  // namespace ctrlboard::route
