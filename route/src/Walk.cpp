#include "ctrlboard/route/Walk.h"
#include "ctrlboard/route/Hand.h"

#include <algorithm>
#include <cmath>
#include <queue>

#include "ctrlboard/core/Copper.h"
#include "WalkField.h"

namespace ctrlboard::route {

using core::Coord;
using core::Point;
using core::Shape;
using core::Vec2;

using namespace detail;


bool trackIsClear(const core::Board& board, int net, int layer, Point a, Point b) {
    return segmentFree(fieldOf(board, net, layer, 0), core::toVec(a), core::toVec(b));
}

bool trackIsClear(const core::Board& board, int net, int layer, Point a, Point b, core::Coord width) {
    return segmentFree(fieldOf(board, net, layer, 0, width), core::toVec(a), core::toVec(b));
}

ClearanceCheck::ClearanceCheck(const core::Board& board) : m_board(board), m_copper(core::collectCopper(board)), m_holes(core::mechanicalHoles(board)) {}

bool ClearanceCheck::track(int net, int layer, Point a, Point b, core::Coord width) const {
    return segmentFree(fieldFrom(m_board, m_copper, m_holes, net, layer, 0, width), core::toVec(a), core::toVec(b));
}

Neck neckDown(const core::Board& board, int net, int layer, Point a, Point b, bool padAtA, bool padAtB, core::Coord reach) {
    Neck neck;
    const core::Coord full = board.trackWidthOn(net, layer), narrow = board.rules.neckWidthUsed();
    if (reach <= 0) reach = board.rules.neckLengthUsed();
    const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length = std::hypot(dx, dy);
    if (narrow <= 0 || narrow >= full || length <= 0 || (!padAtA && !padAtB)) return neck;
    const Field wide = fieldOf(board, net, layer, 0), thin = fieldOf(board, net, layer, 0, narrow);
    if (segmentFree(wide, core::toVec(a), core::toVec(b))) return neck;   // nothing to narrow for
    const double step = 100'000;   // the narrow piece grows by a tenth of a millimetre
    const auto pointAt = [&](double along) {
        return Point{a.x + static_cast<core::Coord>(std::llround(dx / length * along)), a.y + static_cast<core::Coord>(std::llround(dy / length * along))};
    };
    for (const bool atStart : {true, false}) {
        if (atStart ? !padAtA : !padAtB) continue;
        for (double piece = step; piece <= std::min(static_cast<double>(reach), length - step); piece += step) {
            const Point split = pointAt(atStart ? piece : length - piece);
            const Point thinFrom = atStart ? a : split, thinTo = atStart ? split : b;
            const Point wideFrom = atStart ? split : a, wideTo = atStart ? b : split;
            if (!segmentFree(thin, core::toVec(thinFrom), core::toVec(thinTo))) break;   // not even the narrow one gets further
            if (segmentFree(wide, core::toVec(wideFrom), core::toVec(wideTo))) {
                neck.found = true;
                neck.atStart = atStart;
                neck.split = split;
                neck.width = narrow;
                return neck;
            }
        }
    }
    return neck;
}

std::vector<Point> walkAround(const core::Board& board, int net, int layer, Point from, Point to) {
    return walkAround(board, net, layer, from, to, 0, false);
}

namespace {
// The board with the negative net of a pair made the positive one: the copper of both is the pair's own.
core::Board pairAsOne(const core::Board& board, int positive, int negative) {
    core::Board merged = board;
    for (core::Footprint& part : merged.footprints) {
        for (core::Pad& pad : part.pads) {
            if (pad.net == negative) pad.net = positive;
        }
    }
    for (core::Track& track : merged.tracks) {
        if (track.net == negative) track.net = positive;
    }
    for (core::Via& via : merged.vias) {
        if (via.net == negative) via.net = positive;
    }
    for (core::Zone& zone : merged.zones) {
        if (zone.net == negative) zone.net = positive;
    }
    return merged;
}
}  // namespace

bool pairIsClear(const core::Board& board, int positive, int negative, int layer, Point a, Point b, core::Coord fat) {
    return trackIsClear(pairAsOne(board, positive, negative), positive, layer, a, b, fat);
}

std::vector<Point> walkAroundPair(const core::Board& board, int positive, int negative, int layer, Point from, Point to, core::Coord fat) {
    return walkAround(pairAsOne(board, positive, negative), positive, layer, from, to, fat, false);
}

std::vector<Point> walkAround(const core::Board& board, int net, int layer, Point from, Point to, core::Coord trackWidth, bool nearest) {
    if (from == to) {
        return {};
    }
    // The search runs over a grid of points that starts at `from`, in a window around the two
    // ends. A long way is searched on a coarser grid, so the window never gets too large.
    const double span = std::max(std::abs(static_cast<double>(to.x - from.x)), std::abs(static_cast<double>(to.y - from.y)));
    const double margin = std::clamp(span * 0.6, 4e6, 15e6);
    double step = 25'000;  // fine enough for the room between tracks laid as close as the rules allow
    while ((span + 2 * margin) / step > 500) {
        step *= 2;
    }
    const Field field = fieldOf(board, net, layer, 2'000, trackWidth);  // two micrometres to spare for rounding
    const double left = std::min(from.x, to.x) - margin, bottom = std::min(from.y, to.y) - margin;
    const int offsetX = static_cast<int>(std::ceil((static_cast<double>(from.x) - left) / step));
    const int offsetY = static_cast<int>(std::ceil((static_cast<double>(from.y) - bottom) / step));
    const int width = offsetX + static_cast<int>(std::ceil((std::max(from.x, to.x) + margin - static_cast<double>(from.x)) / step)) + 1;
    const int height = offsetY + static_cast<int>(std::ceil((std::max(from.y, to.y) + margin - static_cast<double>(from.y)) / step)) + 1;
    const auto at = [&](int x, int y) { return Vec2{static_cast<double>(from.x) + (x - offsetX) * step, static_cast<double>(from.y) + (y - offsetY) * step}; };

    // Where the middle line of the track may not be. Between two grid points the track comes a
    // little nearer to a round obstacle than at the points themselves; that is added to the reach.
    std::vector<char> blocked(static_cast<std::size_t>(width) * height, 0);
    const auto cell = [&](int x, int y) -> char& { return blocked[static_cast<std::size_t>(y) * width + x]; };
    const double diagonal = step * 1.41421356237;
    for (const Obstacle& obstacle : field.obstacles) {
        const double reach = std::sqrt(obstacle.reach * obstacle.reach + diagonal * diagonal / 4) + 1;
        const Vec2 low = obstacle.shape.min(), high = obstacle.shape.max();
        const int x0 = std::max(0, static_cast<int>(std::floor((low.x - reach - at(0, 0).x) / step)));
        const int x1 = std::min(width - 1, static_cast<int>(std::ceil((high.x + reach - at(0, 0).x) / step)));
        const int y0 = std::max(0, static_cast<int>(std::floor((low.y - reach - at(0, 0).y) / step)));
        const int y1 = std::min(height - 1, static_cast<int>(std::ceil((high.y + reach - at(0, 0).y) / step)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                if (!cell(x, y) && core::distance(at(x, y), obstacle.shape) < reach) cell(x, y) = 1;
            }
        }
    }
    // Outside the board and inside areas kept free: row by row, between the crossings of their outlines; near the
    // edge of the board as near any other obstacle.
    const auto fill = [&](const std::vector<Point>& outline, bool inside) {
        std::vector<double> crossings;
        for (int y = 0; y < height; ++y) {
            const double level = at(0, y).y;
            crossings.clear();
            for (std::size_t i = 0; i < outline.size(); ++i) {
                const Vec2 a = core::toVec(outline[i]), b = core::toVec(outline[(i + 1) % outline.size()]);
                if ((a.y > level) != (b.y > level)) crossings.push_back(a.x + (level - a.y) / (b.y - a.y) * (b.x - a.x));
            }
            std::sort(crossings.begin(), crossings.end());
            std::size_t passed = 0;
            for (int x = 0; x < width; ++x) {
                const double here = at(x, y).x;
                while (passed < crossings.size() && crossings[passed] <= here) ++passed;
                if ((passed % 2 == 1) == inside) cell(x, y) = 1;
            }
        }
    };
    if (field.outline.size() >= 3) {
        fill(field.outline, false);
        const double reach = field.edge + step;
        for (std::size_t i = 0; i < field.outline.size(); ++i) {
            const Vec2 a = core::toVec(field.outline[i]), b = core::toVec(field.outline[(i + 1) % field.outline.size()]);
            const int x0 = std::max(0, static_cast<int>(std::floor((std::min(a.x, b.x) - reach - at(0, 0).x) / step)));
            const int x1 = std::min(width - 1, static_cast<int>(std::ceil((std::max(a.x, b.x) + reach - at(0, 0).x) / step)));
            const int y0 = std::max(0, static_cast<int>(std::floor((std::min(a.y, b.y) - reach - at(0, 0).y) / step)));
            const int y1 = std::min(height - 1, static_cast<int>(std::ceil((std::max(a.y, b.y) + reach - at(0, 0).y) / step)));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    if (!cell(x, y) && core::pointSegmentDistance(at(x, y), a, b) < reach) cell(x, y) = 1;
                }
            }
        }
    }
    for (const std::vector<Point>& keepout : field.keepouts) fill(keepout, true);
    // The end: the grid point nearest to `to`.
    const int goalX = std::clamp(offsetX + static_cast<int>(std::llround(static_cast<double>(to.x - from.x) / step)), 0, width - 1);
    const int goalY = std::clamp(offsetY + static_cast<int>(std::llround(static_cast<double>(to.y - from.y) / step)), 0, height - 1);
    const Vec2 goalAt = at(goalX, goalY);
    const Point goal = {static_cast<Coord>(std::llround(goalAt.x)), static_cast<Coord>(std::llround(goalAt.y))};
    bool exactEnd = !(goal == to);
    if (!pointFree(field, core::toVec(from))) return {};
    const bool reachable = pointFree(field, core::toVec(to)) && (!exactEnd || segmentFree(field, goalAt, core::toVec(to)));
    if (!reachable && !nearest) return {};
    cell(offsetX, offsetY) = 0;
    if (reachable) cell(goalX, goalY) = 0;

    // A* over the grid points, eight ways from each; a turn costs a little, so the way has few corners.
    struct Node {
        double cost = 1e300;
        int parent = -1;
        signed char direction = -1;
    };
    static const int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1}, dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    std::vector<Node> nodes(blocked.size());
    const auto index = [&](int x, int y) { return y * width + x; };
    const auto guess = [&](int x, int y) {
        const double ax = std::abs(x - goalX), ay = std::abs(y - goalY);
        return std::max(ax, ay) + 0.41421356237 * std::min(ax, ay);
    };
    using Entry = std::pair<double, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    nodes[index(offsetX, offsetY)].cost = 0;
    open.push({guess(offsetX, offsetY), index(offsetX, offsetY)});
    int goalIndex = index(goalX, goalY);
    bool found = false;
    // The place nearest to the end that was come to, for when the end itself is out of reach.
    int closest = index(offsetX, offsetY);
    double closestAway = std::hypot(static_cast<double>(offsetX - goalX), static_cast<double>(offsetY - goalY));
    while (!open.empty()) {
        const auto [estimate, current] = open.top();
        open.pop();
        const int x = current % width, y = current / width;
        if (estimate > nodes[current].cost + guess(x, y) + 1e-9) {
            continue;  // an older entry of a point that was reached more cheaply since
        }
        if (current == goalIndex) {
            found = true;
            break;
        }
        if (const double away = std::hypot(static_cast<double>(x - goalX), static_cast<double>(y - goalY)); away < closestAway - 1e-9) {
            closestAway = away;
            closest = current;
        }
        for (int d = 0; d < 8; ++d) {
            const int nx = x + dx[d], ny = y + dy[d];
            if (nx < 0 || ny < 0 || nx >= width || ny >= height || cell(nx, ny)) continue;
            // A slanted step does not cut the corner of something blocked.
            if (d % 2 == 1 && (cell(x + dx[d], y) || cell(x, y + dy[d]))) continue;
            const int turn = nodes[current].direction < 0 ? 0 : std::min((d - nodes[current].direction + 8) % 8, (nodes[current].direction - d + 8) % 8);
            if (turn > 2) continue;  // no sharp corners
            const double cost = nodes[current].cost + (d % 2 == 1 ? 1.41421356237 : 1.0) + 0.6 * turn;
            const int next = index(nx, ny);
            if (cost + 1e-9 < nodes[next].cost) {
                nodes[next].cost = cost;
                nodes[next].parent = current;
                nodes[next].direction = static_cast<signed char>(d);
                open.push({cost + guess(nx, ny), next});
            }
        }
    }
    if (!found) {
        if (!nearest || closest == index(offsetX, offsetY)) return {};
        goalIndex = closest;
        exactEnd = false;
    }
    // Back from the end to the start, then only the corners are kept.
    std::vector<Point> all;
    for (int current = goalIndex; current >= 0; current = nodes[current].parent) {
        const Vec2 p = at(current % width, current / width);
        all.push_back({static_cast<Coord>(std::llround(p.x)), static_cast<Coord>(std::llround(p.y))});
    }
    std::reverse(all.begin(), all.end());
    all.front() = from;
    std::vector<Point> path = {all.front()};
    for (std::size_t i = 1; i < all.size(); ++i) {
        if (i + 1 < all.size()) {
            const Coord ax = all[i].x - all[i - 1].x, ay = all[i].y - all[i - 1].y, bx = all[i + 1].x - all[i].x, by = all[i + 1].y - all[i].y;
            if (ax * by == ay * bx && ax * bx + ay * by > 0) continue;  // on a straight run
        }
        path.push_back(all[i]);
    }
    if (exactEnd) path.push_back(to);
    // What is handed back has been looked at once more, piece by piece, against the rules themselves.
    const Field exact = fieldOf(board, net, layer, 0, trackWidth);
    for (std::size_t i = 1; i < path.size(); ++i) {
        if (!segmentFree(exact, core::toVec(path[i - 1]), core::toVec(path[i]))) {
            return {};
        }
    }
    // The shortest way over the grid is full of small bends; as few pieces as will do, and on to an end beside
    // the grid along the eight directions too.
    return tidyWay(board, net, layer, path, trackWidth);
}

}  // namespace ctrlboard::route
