#pragma once

// What a track has to keep away from, for the searches of the router that work by hand (walk around,
// pairs): shared by Walk.cpp and PairRoute.cpp, not part of the library's interface.

#include <algorithm>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Copper.h"

namespace ctrlboard::route::detail {

using core::Coord;
using core::Point;
using core::Shape;
using core::Vec2;

// What a new track has to keep away from, each with the room it asks for
// between itself and the middle line of the track.
struct Obstacle {
    Shape shape;
    double reach = 0;
    Vec2 low, high;   // the box a middle line has to touch to be too near at all
    Obstacle(const Shape& of, double room) : shape(of), reach(room), low(of.min()), high(of.max()) {
        low = {low.x - room, low.y - room};
        high = {high.x + room, high.y + room};
    }
};

struct Field {
    std::vector<Obstacle> obstacles;
    std::vector<Shape> own;  // copper of the net itself: the track may lie on it
    std::vector<Point> outline;
    double edge = 0;         // from the middle line of the track to the edge of the board
    std::vector<std::vector<Point>> keepouts;
};

// The same from copper gathered before (collectCopper and mechanicalHoles of the same board).
inline Field fieldFrom(const core::Board& board, const std::vector<core::CopperItem>& copper, const std::vector<Shape>& holes, int net, int layer, double extra,
                       core::Coord width = 0) {
    Field field;
    const double half = static_cast<double>(width > 0 ? width : board.trackWidthOn(net, layer)) / 2 + extra;
    for (const core::CopperItem& item : copper) {
        if (item.kind == core::CopperItem::Kind::Zone || !item.onLayer(layer)) {
            continue;
        }
        if (item.net == net && net > 0) {
            field.own.push_back(item.shape);
            continue;
        }
        // In an area with rules of its own the clearance of that area counts for what lies in it.
        field.obstacles.push_back({item.shape, half + static_cast<double>(board.clearanceAround(net, item.net, item.shape, layer))});
    }
    for (const Shape& hole : holes) {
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
        if (keepout.keepsTracks() && keepout.outline.size() >= 3 && (keepout.layer < 0 || keepout.layer == layer)) {
            field.keepouts.push_back(keepout.outline);
        }
    }
    return field;
}

inline Field fieldOf(const core::Board& board, int net, int layer, double extra, core::Coord width = 0) {
    return fieldFrom(board, core::collectCopper(board), core::mechanicalHoles(board), net, layer, extra, width);
}

inline bool pointFree(const Field& field, Vec2 p) {
    for (const Obstacle& obstacle : field.obstacles) {
        if (p.x < obstacle.low.x || p.x > obstacle.high.x || p.y < obstacle.low.y || p.y > obstacle.high.y) continue;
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

inline bool segmentFree(const Field& field, Vec2 a, Vec2 b) {
    const Shape line = Shape::capsule(a, b, 0);
    const double left = std::min(a.x, b.x), right = std::max(a.x, b.x), below = std::min(a.y, b.y), above = std::max(a.y, b.y);
    for (const Obstacle& obstacle : field.obstacles) {
        if (right < obstacle.low.x || left > obstacle.high.x || above < obstacle.low.y || below > obstacle.high.y) continue;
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


}  // namespace ctrlboard::route::detail
