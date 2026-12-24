#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <utility>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::io {

// Pieces of an outline (of a board as other programs draw it: lines, one after another in any order) joined end to
// end into rings, which are added to `closed`. Ends nearer than `cell` are one point. A piece with a loose end (a
// stub drawn past a corner, a line to nowhere) closes nothing: such pieces are taken off first, else a ring would run
// into one and be lost. False when pieces were left over.
inline bool ringsOf(const std::vector<std::pair<core::Point, core::Point>>& pieces, core::Coord cell, std::vector<std::vector<core::Point>>& closed) {
    using core::Coord;
    using core::Point;
    std::vector<Point> points;
    std::map<std::pair<Coord, Coord>, std::vector<int>> grid;
    const auto pointOf = [&](Point p) {
        const Coord gx = p.x / cell, gy = p.y / cell;
        for (Coord dx = -1; dx <= 1; ++dx) {
            for (Coord dy = -1; dy <= 1; ++dy) {
                const auto found = grid.find({gx + dx, gy + dy});
                if (found == grid.end()) continue;
                for (int index : found->second) {
                    const Point q = points[static_cast<std::size_t>(index)];
                    if (std::abs(p.x - q.x) < cell && std::abs(p.y - q.y) < cell) return index;
                }
            }
        }
        points.push_back(p);
        grid[{gx, gy}].push_back(static_cast<int>(points.size()) - 1);
        return static_cast<int>(points.size()) - 1;
    };
    std::vector<std::pair<int, int>> edges;
    for (const auto& [a, b] : pieces) {
        const int from = pointOf(a), to = pointOf(b);
        if (from != to) edges.emplace_back(from, to);
    }
    std::vector<std::vector<int>> at(points.size());
    for (std::size_t e = 0; e < edges.size(); ++e) at[static_cast<std::size_t>(edges[e].first)].push_back(static_cast<int>(e)), at[static_cast<std::size_t>(edges[e].second)].push_back(static_cast<int>(e));
    std::vector<char> gone(edges.size(), 0);
    std::vector<int> degree(points.size());
    for (std::size_t v = 0; v < points.size(); ++v) degree[v] = static_cast<int>(at[v].size());
    bool loose = false;
    for (bool pruned = true; pruned;) {
        pruned = false;
        for (std::size_t v = 0; v < points.size(); ++v) {
            if (degree[v] != 1) continue;
            for (int e : at[v]) {
                if (gone[static_cast<std::size_t>(e)]) continue;
                gone[static_cast<std::size_t>(e)] = 1;
                --degree[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].first)];
                --degree[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].second)];
                loose = pruned = true;
            }
        }
    }
    // Walked ring by ring: from a piece, on along a piece not yet taken until the start comes back.
    for (std::size_t first = 0; first < edges.size(); ++first) {
        if (gone[first]) continue;
        gone[first] = 1;
        const int start = edges[first].first;
        int here = edges[first].second;
        std::vector<Point> ringPoints = {points[static_cast<std::size_t>(start)], points[static_cast<std::size_t>(here)]};
        while (here != start) {
            int next = -1;
            for (int e : at[static_cast<std::size_t>(here)]) {
                if (!gone[static_cast<std::size_t>(e)]) {
                    next = e;
                    break;
                }
            }
            if (next < 0) break;
            gone[static_cast<std::size_t>(next)] = 1;
            const auto& edge = edges[static_cast<std::size_t>(next)];
            here = edge.first == here ? edge.second : edge.first;
            ringPoints.push_back(points[static_cast<std::size_t>(here)]);
        }
        if (here == start && ringPoints.size() >= 4) {
            ringPoints.pop_back();
            closed.push_back(ringPoints);
        } else {
            loose = true;
        }
    }
    return !loose;
}

// Straight pieces between loose ends of an outline that lie no further than `reach` from each other, the nearest first:
// for outlines whose lines were drawn without quite meeting.
inline std::vector<std::pair<core::Point, core::Point>> bridgesOf(std::vector<std::pair<core::Point, core::Point>> pieces, core::Coord cell, core::Coord reach) {
    using core::Coord;
    using core::Point;
    const auto meet = [&](Point a, Point b) { return std::abs(a.x - b.x) < cell && std::abs(a.y - b.y) < cell; };
    pieces.erase(std::remove_if(pieces.begin(), pieces.end(), [&](const auto& piece) { return meet(piece.first, piece.second); }), pieces.end());
    std::vector<Point> loose;
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        for (const Point end : {pieces[i].first, pieces[i].second}) {
            bool met = false;
            for (std::size_t k = 0; k < pieces.size() && !met; ++k) met = k != i && (meet(pieces[k].first, end) || meet(pieces[k].second, end));
            if (!met) loose.push_back(end);
        }
    }
    struct Pair {
        double length;
        std::size_t a, b;
    };
    std::vector<Pair> pairs;
    if (loose.size() > 400) return {};   // no outline is as broken as that
    for (std::size_t a = 0; a < loose.size(); ++a) {
        for (std::size_t b = a + 1; b < loose.size(); ++b) {
            const double length = std::hypot(static_cast<double>(loose[a].x - loose[b].x), static_cast<double>(loose[a].y - loose[b].y));
            if (length <= static_cast<double>(reach)) pairs.push_back({length, a, b});
        }
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.length < b.length; });
    std::vector<char> used(loose.size(), 0);
    std::vector<std::pair<Point, Point>> bridges;
    for (const Pair& pair : pairs) {
        if (used[pair.a] || used[pair.b]) continue;
        used[pair.a] = used[pair.b] = 1;
        bridges.emplace_back(loose[pair.a], loose[pair.b]);
    }
    return bridges;
}

}  // namespace ctrlboard::io
