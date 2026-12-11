#include "ctrlboard/route/Walk.h"

#include <algorithm>
#include <cmath>
#include <queue>

#include "ctrlboard/core/Copper.h"

namespace ctrlboard::route {

using core::Coord;
using core::Point;
using core::Shape;
using core::Vec2;

namespace {

// What a new track has to keep away from, each with the room it asks for
// between itself and the middle line of the track.
struct Obstacle {
    Shape shape;
    double reach = 0;
};

struct Field {
    std::vector<Obstacle> obstacles;
    std::vector<Shape> own;  // copper of the net itself: the track may lie on it
    std::vector<Point> outline;
    double edge = 0;         // from the middle line of the track to the edge of the board
    std::vector<std::vector<Point>> keepouts;
};

Field fieldOf(const core::Board& board, int net, int layer, double extra, core::Coord width = 0) {
    Field field;
    const double half = static_cast<double>(width > 0 ? width : board.trackWidthOn(net, layer)) / 2 + extra;
    for (const core::CopperItem& item : core::collectCopper(board)) {
        if (item.kind == core::CopperItem::Kind::Zone || !item.onLayer(layer)) {
            continue;
        }
        if (item.net == net && net > 0) {
            field.own.push_back(item.shape);
            continue;
        }
        // In an area with rules of its own the clearance of that area counts for what lies in it.
        const core::Vec2 low = item.shape.min(), high = item.shape.max();
        const Point middle = {static_cast<core::Coord>((low.x + high.x) / 2), static_cast<core::Coord>((low.y + high.y) / 2)};
        field.obstacles.push_back({item.shape, half + static_cast<double>(board.clearanceAt(net, item.net, middle, layer))});
    }
    for (const Shape& hole : core::mechanicalHoles(board)) {
        field.obstacles.push_back({hole, half + static_cast<double>(board.rules.holeClearance)});
    }
    field.outline = board.outline;
    field.edge = half + static_cast<double>(board.rules.edgeClearance);
    for (const std::vector<Point>& cutout : board.cutouts) {
        if (cutout.size() < 3) continue;
        field.keepouts.push_back(cutout);
        for (std::size_t i = 0; i < cutout.size(); ++i) {
            field.obstacles.push_back({Shape::capsule(core::toVec(cutout[i]), core::toVec(cutout[(i + 1) % cutout.size()]), 0), field.edge});
        }
    }
    for (const core::Keepout& keepout : board.keepouts) {
        if (keepout.copper && keepout.outline.size() >= 3 && (keepout.layer < 0 || keepout.layer == layer)) {
            field.keepouts.push_back(keepout.outline);
        }
    }
    return field;
}

bool pointFree(const Field& field, Vec2 p) {
    for (const Obstacle& obstacle : field.obstacles) {
        if (core::distance(p, obstacle.shape) < obstacle.reach) return false;
    }
    if (field.outline.size() >= 3) {
        if (!core::insidePolygon(p, field.outline)) return false;
        for (std::size_t i = 0; i < field.outline.size(); ++i) {
            if (core::pointSegmentDistance(p, core::toVec(field.outline[i]), core::toVec(field.outline[(i + 1) % field.outline.size()])) < field.edge) return false;
        }
    }
    for (const std::vector<Point>& keepout : field.keepouts) {
        if (core::insidePolygon(p, keepout)) return false;
    }
    return true;
}

bool segmentFree(const Field& field, Vec2 a, Vec2 b) {
    const Shape line = Shape::capsule(a, b, 0);
    for (const Obstacle& obstacle : field.obstacles) {
        if (core::distance(line, obstacle.shape) < obstacle.reach) return false;
    }
    if (field.outline.size() >= 3) {
        if (!core::insidePolygon(a, field.outline) || !core::insidePolygon(b, field.outline)) return false;
        for (std::size_t i = 0; i < field.outline.size(); ++i) {
            if (core::segmentDistance(a, b, core::toVec(field.outline[i]), core::toVec(field.outline[(i + 1) % field.outline.size()])) < field.edge) return false;
        }
    }
    for (const std::vector<Point>& keepout : field.keepouts) {
        if (core::insidePolygon(a, keepout) || core::insidePolygon(b, keepout)) return false;
        for (std::size_t i = 0; i < keepout.size(); ++i) {
            if (core::segmentDistance(a, b, core::toVec(keepout[i]), core::toVec(keepout[(i + 1) % keepout.size()])) <= 0) return false;
        }
    }
    return true;
}

}  // namespace

bool trackIsClear(const core::Board& board, int net, int layer, Point a, Point b) {
    return segmentFree(fieldOf(board, net, layer, 0), core::toVec(a), core::toVec(b));
}

bool trackIsClear(const core::Board& board, int net, int layer, Point a, Point b, core::Coord width) {
    return segmentFree(fieldOf(board, net, layer, 0, width), core::toVec(a), core::toVec(b));
}

Neck neckDown(const core::Board& board, int net, int layer, Point a, Point b, bool padAtA, bool padAtB, core::Coord reach) {
    Neck neck;
    const core::Coord full = board.trackWidthOn(net, layer), narrow = board.rules.minTrackWidth;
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
    if (from == to) {
        return {};
    }
    // The search runs over a grid of points that starts at `from`, in a window around the two
    // ends. A long way is searched on a coarser grid, so the window never gets too large.
    const double span = std::max(std::abs(static_cast<double>(to.x - from.x)), std::abs(static_cast<double>(to.y - from.y)));
    const double margin = std::clamp(span * 0.6, 4e6, 15e6);
    double step = 100'000;  // 0.1 mm
    while ((span + 2 * margin) / step > 700) {
        step *= 2;
    }
    const Field field = fieldOf(board, net, layer, 2'000);  // two micrometres to spare for rounding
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
    if (field.outline.size() >= 3 || !field.keepouts.empty()) {
        Field rest;
        rest.outline = field.outline;
        rest.edge = field.edge + step;
        rest.keepouts = field.keepouts;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (!cell(x, y) && !pointFree(rest, at(x, y))) cell(x, y) = 1;
            }
        }
    }
    // The end: the grid point nearest to `to`.
    const int goalX = std::clamp(offsetX + static_cast<int>(std::llround(static_cast<double>(to.x - from.x) / step)), 0, width - 1);
    const int goalY = std::clamp(offsetY + static_cast<int>(std::llround(static_cast<double>(to.y - from.y) / step)), 0, height - 1);
    const Vec2 goalAt = at(goalX, goalY);
    const Point goal = {static_cast<Coord>(std::llround(goalAt.x)), static_cast<Coord>(std::llround(goalAt.y))};
    const bool exactEnd = !(goal == to);
    if (!pointFree(field, core::toVec(from)) || !pointFree(field, core::toVec(to)) || (exactEnd && !segmentFree(field, goalAt, core::toVec(to)))) {
        return {};
    }
    cell(offsetX, offsetY) = 0;
    cell(goalX, goalY) = 0;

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
    const int goalIndex = index(goalX, goalY);
    bool found = false;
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
        return {};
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
    const Field exact = fieldOf(board, net, layer, 0);
    for (std::size_t i = 1; i < path.size(); ++i) {
        if (!segmentFree(exact, core::toVec(path[i - 1]), core::toVec(path[i]))) {
            return {};
        }
    }
    return path;
}

}  // namespace ctrlboard::route
