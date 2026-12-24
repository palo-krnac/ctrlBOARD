#include "ctrlboard/route/Hand.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "WalkField.h"
#include "ctrlboard/route/Shove.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using namespace detail;
using core::Track;
using core::toVec;

namespace {

using Way = std::vector<Point>;

Vec2 directionOf(Point a, Point b) {
    const double x = static_cast<double>(b.x - a.x), y = static_cast<double>(b.y - a.y), l = std::hypot(x, y);
    return l > 0 ? Vec2{x / l, y / l} : Vec2{0, 0};
}

double lengthOf(const Way& way) {
    double length = 0;
    for (std::size_t i = 1; i < way.size(); ++i) length += std::hypot(static_cast<double>(way[i].x - way[i - 1].x), static_cast<double>(way[i].y - way[i - 1].y));
    return length;
}

// Points on top of each other and corners on a straight run taken out.
Way plain(const Way& way) {
    Way out;
    for (Point p : way) {
        if (!out.empty() && out.back() == p) continue;
        if (out.size() >= 2) {
            const Vec2 u = directionOf(out[out.size() - 2], out.back()), v = directionOf(out.back(), p);
            if (u.x * v.x + u.y * v.y > 1 - 1e-12) out.pop_back();
        }
        out.push_back(p);
    }
    return out;
}

bool wayFree(const Field& field, const Way& way) {
    for (std::size_t i = 1; i < way.size(); ++i) {
        if (!segmentFree(field, toVec(way[i - 1]), toVec(way[i]))) return false;
    }
    return true;
}

// Sharper than a right angle between two directions.
bool sharp(Vec2 u, Vec2 v) { return u.x * v.x + u.y * v.y < -1e-6; }

bool hasSharp(const Way& way) {
    for (std::size_t i = 2; i < way.size(); ++i) {
        if (sharp(directionOf(way[i - 2], way[i - 1]), directionOf(way[i - 1], way[i]))) return true;
    }
    return false;
}

// The two ways of two pieces: straight first and slanted first (one way when a single piece does).
std::vector<Way> twoPieces(Point from, Point to) {
    if (alongEight(from, to)) return {{from, to}};
    const Coord dx = to.x - from.x, dy = to.y - from.y, m = std::min(std::abs(dx), std::abs(dy)), sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    return {{from, {to.x - sx * m, to.y - sy * m}, to}, {from, {from.x + sx * m, from.y + sy * m}, to}};
}

struct Candidate {
    Way way;
    double cost = 0;
};

// How far a piece strays from the long axis of its pad: 0 along it, 1 at 45 degrees, 2 across it.
double astray(Vec2 axis, Vec2 piece) {
    if (axis.x == 0 && axis.y == 0) return 0;
    const double along = std::abs(axis.x * piece.x + axis.y * piece.y);
    return along > 0.92 ? 0 : along > 0.38 ? 1 : 2;
}

double costOf(const Way& way, const HandOptions& options) {
    const Vec2 leaves = directionOf(way[0], way[1]), arrives = directionOf(way[way.size() - 2], way.back());
    double cost = lengthOf(way) / 1e6 + 0.3 * static_cast<double>(way.size() - 2);
    if (options.before.x != 0 || options.before.y != 0) {
        const double turn = options.before.x * leaves.x + options.before.y * leaves.y;
        cost += turn < -1e-6 ? 100 : turn < 0.5 ? 1.5 : turn < 0.9 ? 0.1 : 0;
    }
    cost += 1.2 * astray(options.startAxis, leaves) + 1.2 * astray(options.endAxis, arrives);
    if (hasSharp(way)) cost += 100;
    const bool straight = std::abs(leaves.x) < 1e-6 || std::abs(leaves.y) < 1e-6;
    // A single piece is what it is; the posture is about ways with a corner.
    if (way.size() > 2 && options.posture != Posture::Any && straight != (options.posture == Posture::Straight)) cost += options.fixed ? 50 : 2.5;
    return cost;
}

std::vector<Candidate> candidates(Point from, Point to, const HandOptions& options) {
    std::vector<Candidate> out;
    const auto offer = [&](Way way) {
        way = plain(way);
        if (way.size() < 2) return;
        for (const Candidate& have : out) {
            if (have.way == way) return;
        }
        for (std::size_t i = 1; i < way.size(); ++i) {
            if (!alongEight(way[i - 1], way[i])) return;
        }
        const double cost = costOf(way, options);
        out.push_back({std::move(way), cost});
    };
    for (Way& way : twoPieces(from, to)) offer(way);
    // On to a pad along it, out of a pad along it, or both: a piece as long as the pad reaches and a little more.
    const double beyond = 250'000;
    const auto along = [](Vec2 axis, Point at, Point other) -> Vec2 {
        // The axis turned towards the other end; along the other when it lies straight across.
        const double toOther = axis.x * static_cast<double>(other.x - at.x) + axis.y * static_cast<double>(other.y - at.y);
        return toOther < 0 ? Vec2{-axis.x, -axis.y} : axis;
    };
    const auto stepOut = [&](Vec2 axis, double half, Point at, Point other) -> Point {
        const Vec2 d = along(axis, at, other);
        // Only for pads that lie along the eight directions.
        const Point p{at.x + static_cast<Coord>(std::llround(d.x * (half + beyond))), at.y + static_cast<Coord>(std::llround(d.y * (half + beyond)))};
        return alongEight(at, p) ? p : at;
    };
    const bool startLong = options.startAxis.x != 0 || options.startAxis.y != 0, endLong = options.endAxis.x != 0 || options.endAxis.y != 0;
    const Point out1 = startLong ? stepOut(options.startAxis, options.startHalf, from, to) : from;
    const Point in1 = endLong ? stepOut(options.endAxis, options.endHalf, to, from) : to;
    for (const auto& [a, b] : {std::pair{from, in1}, std::pair{out1, to}, std::pair{out1, in1}}) {
        if ((a == from && b == to) || a == b) continue;
        for (const Way& middle : twoPieces(a, b)) {
            Way way{from};
            way.insert(way.end(), middle.begin(), middle.end());
            way.push_back(to);
            offer(way);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Candidate& a, const Candidate& b) { return a.cost < b.cost - 1e-9; });
    return out;
}

// The corner moved along: straight - slanted - straight and slanted - straight - slanted, the middle piece at
// several places. As long as the way of two pieces, so still the shortest there is.
std::vector<Candidate> slidCorners(Point from, Point to, const HandOptions& options) {
    std::vector<Candidate> out;
    if (alongEight(from, to)) return out;
    const Coord dx = to.x - from.x, dy = to.y - from.y, m = std::min(std::abs(dx), std::abs(dy)), sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    const Coord rest = std::max(std::abs(dx), std::abs(dy)) - m;
    const bool level = std::abs(dx) > std::abs(dy);
    for (int k = 1; k < 12; ++k) {
        const Coord s = rest * k / 12, d = m * k / 12;
        const Point a = level ? Point{from.x + sx * s, from.y} : Point{from.x, from.y + sy * s};
        const Way one{from, a, {a.x + sx * m, a.y + sy * m}, to};
        const Point b{from.x + sx * d, from.y + sy * d};
        const Way two{from, b, level ? Point{b.x + sx * rest, b.y} : Point{b.x, b.y + sy * rest}, to};
        for (const Way& way : {one, two}) out.push_back({plain(way), costOf(plain(way), options)});
    }
    std::stable_sort(out.begin(), out.end(), [](const Candidate& a, const Candidate& b) { return a.cost < b.cost - 1e-9; });
    return out;
}

// Where the track has no room at its full width beside its pad, the piece there is narrowed as far as it must be.
bool narrowed(const Field& wide, const Field& thin, Coord narrow, Coord reach, const HandOptions& options, const Way& way, HandWay& result) {
    Way points{way.front()};
    std::vector<Coord> widths;
    bool any = false;
    const double step = 100'000;
    for (std::size_t i = 1; i < way.size(); ++i) {
        const Point a = way[i - 1], b = way[i];
        if (segmentFree(wide, toVec(a), toVec(b))) {
            points.push_back(b);
            widths.push_back(0);
            continue;
        }
        const bool first = i == 1 && options.padAtStart, last = i + 1 == way.size() && options.padAtEnd;
        const Vec2 u = directionOf(a, b);
        const double length = lengthOf({a, b});
        bool done = false;
        for (const bool atStart : {true, false}) {
            if (done || (atStart ? !first : !last)) continue;
            // A short piece may be narrow as a whole; the next one is wide again.
            for (double piece = step; !done && piece < std::min(static_cast<double>(reach), length) + step; piece += step) {
                const double along = std::min(piece, length);
                if (along > static_cast<double>(reach)) break;
                const double at = atStart ? along : length - along;
                const Point split = along >= length ? (atStart ? b : a) : Point{a.x + static_cast<Coord>(std::llround(u.x * at)), a.y + static_cast<Coord>(std::llround(u.y * at))};
                const Point thinFrom = atStart ? a : split, thinTo = atStart ? split : b, wideFrom = atStart ? split : a, wideTo = atStart ? b : split;
                if (!segmentFree(thin, toVec(thinFrom), toVec(thinTo))) break;
                if (!(wideFrom == wideTo) && !segmentFree(wide, toVec(wideFrom), toVec(wideTo))) continue;
                if (!(split == a) && !(split == b)) {
                    points.push_back(split);
                    widths.push_back(atStart ? narrow : 0);
                    points.push_back(b);
                    widths.push_back(atStart ? 0 : narrow);
                } else {
                    points.push_back(b);
                    widths.push_back(narrow);
                }
                done = any = true;
            }
        }
        if (!done) return false;
    }
    if (!any) return false;
    result.points = std::move(points);
    result.widths = std::move(widths);
    result.clear = true;
    return true;
}

Way tidy(const Field& field, Way way) {
    way = plain(way);
    // From each corner as far on as two pieces reach; the longest reach first.
    for (std::size_t i = 0; i + 2 < way.size(); ++i) {
        for (std::size_t j = way.size() - 1; j >= i + 2; --j) {
            const Way old(way.begin() + static_cast<std::ptrdiff_t>(i), way.begin() + static_cast<std::ptrdiff_t>(j) + 1);
            const double oldLength = lengthOf(old);
            bool bent = false;   // a piece off the eight directions: any two pieces along them are better
            for (std::size_t k = 1; k < old.size(); ++k) bent = bent || !alongEight(old[k - 1], old[k]);
            Way best;
            double bestCost = 1e300;
            for (const Way& two : twoPieces(way[i], way[j])) {
                if (two.size() > old.size() || (two.size() == old.size() && !bent)) continue;
                if (lengthOf(two) > oldLength + (bent ? 200'000 : 1'000) || !wayFree(field, two)) continue;
                Way whole(way.begin(), way.begin() + static_cast<std::ptrdiff_t>(i));
                whole.insert(whole.end(), two.begin(), two.end());
                whole.insert(whole.end(), way.begin() + static_cast<std::ptrdiff_t>(j) + 1, way.end());
                whole = plain(whole);
                if (hasSharp(whole)) continue;
                const double cost = static_cast<double>(whole.size());
                if (cost < bestCost) {
                    bestCost = cost;
                    best = whole;
                }
            }
            if (!best.empty()) {
                way = best;
                if (i + 2 >= way.size()) return way;
                j = way.size();   // from the far end again
                continue;
            }
        }
    }
    // What is left off the eight directions - the last bit on to a pad beside the grid of the search - is bent
    // along them, by moving the corner before it or in two pieces.
    for (std::size_t i = 1; i < way.size(); ++i) {
        if (alongEight(way[i - 1], way[i])) continue;
        for (const Way& two : twoPieces(way[i - 1], way[i])) {
            Way whole(way.begin(), way.begin() + static_cast<std::ptrdiff_t>(i));
            whole.push_back(two[1]);
            whole.insert(whole.end(), way.begin() + static_cast<std::ptrdiff_t>(i), way.end());
            whole = plain(whole);
            if (wayFree(field, two) && !hasSharp(whole)) {
                way = whole;
                break;
            }
        }
    }
    return way;
}

}  // namespace

bool alongEight(Point a, Point b) {
    const Coord dx = std::abs(b.x - a.x), dy = std::abs(b.y - a.y);
    return dx == 0 || dy == 0 || dx == dy;
}

std::vector<Point> tidyWay(const core::Board& board, int net, int layer, const std::vector<Point>& way, Coord width) {
    if (way.size() < 2) return way;
    return tidy(fieldOf(board, net, layer, 0, width), way);
}

std::vector<std::vector<Point>> handShapes(Point from, Point to, const HandOptions& options) {
    std::vector<Way> shapes;
    if (from == to) return shapes;
    for (const Candidate& candidate : candidates(from, to, options)) shapes.push_back(candidate.way);
    return shapes;
}

HandWay handWay(const core::Board& board, int net, int layer, Point from, Point to, const HandOptions& options) {
    HandWay result;
    const auto take = [&](const Way& way) {
        result.points = way;
        result.widths.assign(way.size() - 1, 0);
        result.clear = true;
        return result;
    };
    if (from == to) {
        result.points = {from, to};
        result.widths = {0};
        result.clear = true;
        return result;
    }
    const std::vector<core::CopperItem> copper = core::collectCopper(board);
    const std::vector<Shape> holes = core::mechanicalHoles(board);
    const Field field = fieldFrom(board, copper, holes, net, layer, 0, options.width);
    const std::vector<Candidate> direct = candidates(from, to, options);
    const auto firstFree = [&](const std::vector<Candidate>& ways) -> const Way* {
        for (const Candidate& candidate : ways) {
            if (candidate.cost < 90 && wayFree(field, candidate.way)) return &candidate.way;
        }
        return nullptr;
    };
    if (const Way* way = firstFree(direct)) return take(*way);
    if (const std::vector<Candidate> slid = slidCorners(from, to, options); const Way* way = firstFree(slid)) return take(*way);
    if (options.shove) {
        const Coord width = options.width > 0 ? options.width : board.trackWidthOn(net, layer);
        // The poured copper does not count here and is much to copy: without it.
        core::Board light = board;
        for (core::Zone& zone : light.zones) {
            zone.fill.clear();
            zone.filled.clear();
        }
        int tried = 0;
        for (const Candidate& candidate : direct) {
            if (++tried > 2) break;
            std::vector<Track> laid;
            for (std::size_t i = 1; i < candidate.way.size(); ++i) laid.push_back({net, layer, candidate.way[i - 1], candidate.way[i], width});
            Shove pushed = laid.size() == 1 ? shoveTracks(light, net, layer, laid[0].a, laid[0].b, options.width) : shoveMany(light, laid);
            if (!pushed.ok) continue;
            take(candidate.way);
            result.pushed = true;
            result.tracks = std::move(pushed.tracks);
            result.vias = std::move(pushed.vias);
            return result;
        }
    }
    const auto around = [&](Point end) -> Way {
        Way way = walkAround(board, net, layer, from, end, options.width);
        return way.size() >= 2 ? way : Way{};
    };
    if (options.walk) {
        if (const Way way = around(to); !way.empty()) return take(way);
    }
    // Between neighbours too close for the track: narrowed beside the pad.
    const Coord full = options.width > 0 ? options.width : board.trackWidthOn(net, layer), narrow = board.rules.neckWidthUsed();
    if ((options.padAtStart || options.padAtEnd) && narrow > 0 && narrow < full) {
        const Field thin = fieldFrom(board, copper, holes, net, layer, 0, narrow);
        for (const auto& ways : {direct, slidCorners(from, to, options)}) {
            for (const Candidate& candidate : ways) {
                if (candidate.cost < 90 && narrowed(field, thin, narrow, board.rules.neckLengthUsed(), options, candidate.way, result)) return result;
            }
        }
    }
    if (!options.landing && options.walk && !pointFree(field, toVec(to))) {
        // The mouse is over something: as near to it as the track may come.
        for (double radius = 50'000; radius <= 3'000'000; radius += radius < 500'000 ? 50'000 : 150'000) {
            Point best{};
            double nearest = 1e300;
            for (int k = 0; k < 16; ++k) {
                const double angle = k * 3.14159265358979323846 / 8;
                const Point p{to.x + static_cast<Coord>(std::llround(radius * std::cos(angle))), to.y + static_cast<Coord>(std::llround(radius * std::sin(angle)))};
                const double away = std::hypot(static_cast<double>(p.x - from.x), static_cast<double>(p.y - from.y));
                if (away < nearest && pointFree(field, toVec(p))) {
                    nearest = away;
                    best = p;
                }
            }
            if (nearest > 1e299) continue;
            if (best == from) return take({from, from});
            if (const std::vector<Candidate> ways = candidates(from, best, options); const Way* way = firstFree(ways)) return take(*way);
            if (const std::vector<Candidate> ways = slidCorners(from, best, options); const Way* way = firstFree(ways)) return take(*way);
            break;
        }
    }
    if (!options.landing && options.walk) {
        // As far towards the mouse as there is a way, as KiCad draws it.
        Way way = walkAround(board, net, layer, from, to, options.width, true);
        if (way.size() >= 2) return take(way);
        if (pointFree(field, toVec(from))) return take({from, from});
    }
    take(direct.front().way);
    result.clear = false;
    return result;
}

}  // namespace ctrlboard::route
