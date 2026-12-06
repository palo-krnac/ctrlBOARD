#include "ctrlboard/route/Router.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <stdexcept>
#include <unordered_map>

#include "ctrlboard/core/Copper.h"

namespace ctrlboard::route {
namespace {

using core::Board;
using core::Coord;
using core::CopperItem;
using core::Point;
using core::Shape;
using core::Vec2;

// What may be on a grid cell.
constexpr std::uint8_t kFree = 0;
constexpr std::uint8_t kSoft = 1;  // blocked by a track or via this run made: it can be taken out
constexpr std::uint8_t kHard = 2;  // blocked by a pad, the board edge or the user's own copper

constexpr float kSoftPenalty = 40.0f;  // cost of pushing through a cell another routed net uses
constexpr float kTurn45 = 0.3f;
constexpr float kTurn90 = 1.0f;
constexpr double kSlack = 2.0;  // nanometres kept beyond every rule, against rounding

const int kDx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
const int kDy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

// A place where new copper may join a conductor: a pad, the end of a track, a via.
struct Attach {
    Point point;
    int layer = -1;  // -1 = every layer
    bool isPad = false;
    Shape pad;
    std::string name;
};

// A grid node a search may start from or end at.
struct Seed {
    int node = 0;
    int attach = -1;  // index into the attach list, -1 = the node is already on a routed track
    float cost = 0;   // length of the short track from the attach point to the node, in cells
};

class Router {
public:
    Router(Board& board, const Options& options) : m_board(board), m_options(options) {
        m_grid = options.grid;
        if (m_grid < core::fromMm(0.01)) {
            throw std::runtime_error("The routing grid must be at least 0.01 mm");
        }
        m_layers = board.copperLayers;
        m_madeTrack.assign(board.tracks.size(), 0);
        m_madeVia.assign(board.vias.size(), 0);
        setExtent();
    }

    Result run() {
        const auto started = std::chrono::steady_clock::now();
        Result result;

        std::vector<int> nets = m_options.nets;
        if (nets.empty()) {
            for (int net = 1; net < static_cast<int>(m_board.nets.size()); ++net) {
                nets.push_back(net);
            }
        }
        // Short nets first: they have the fewest ways around an obstacle.
        std::map<int, double> span = netSpans();
        std::erase_if(nets, [&](int net) { return !span.count(net); });
        std::stable_sort(nets.begin(), nets.end(), [&](int a, int b) { return span[a] < span[b]; });

        const int budget = m_options.maxRipups >= 0 ? m_options.maxRipups
                                                    : std::max(50, 10 * static_cast<int>(nets.size()));
        std::deque<int> queue(nets.begin(), nets.end());
        std::map<int, std::string> failed;

        while (!queue.empty()) {
            const int net = queue.front();
            queue.pop_front();
            std::string reason;
            if (routeNet(net, false, reason)) {
                failed.erase(net);
                continue;
            }
            if (result.ripups < budget) {
                // Route it through other nets' tracks, then take those nets
                // out and route them again around the new copper.
                const std::size_t firstTrack = m_board.tracks.size();
                const std::size_t firstVia = m_board.vias.size();
                std::string softReason;
                if (routeNet(net, true, softReason)) {
                    for (int victim : victimsOf(net, firstTrack, firstVia)) {
                        removeMade(victim);
                        ++result.ripups;
                        if (std::find(queue.begin(), queue.end(), victim) == queue.end()) {
                            queue.push_back(victim);
                        }
                    }
                    failed.erase(net);
                    continue;
                }
                reason = softReason;
            }
            failed[net] = reason;
        }

        // Nets that failed get one more try: the board may have changed since.
        for (auto it = failed.begin(); it != failed.end();) {
            std::string reason;
            if (routeNet(it->first, false, reason)) {
                it = failed.erase(it);
            } else {
                ++it;
            }
        }

        std::set<int> open;
        for (const core::Airwire& wire : core::findAirwires(m_board)) {
            open.insert(wire.net);
        }
        for (int net : nets) {
            NetResult entry;
            entry.net = net;
            entry.routed = !open.count(net);
            for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
                if (m_madeTrack[t] && m_board.tracks[t].net == net) {
                    const Vec2 a = core::toVec(m_board.tracks[t].a);
                    const Vec2 b = core::toVec(m_board.tracks[t].b);
                    entry.lengthMm += std::hypot(a.x - b.x, a.y - b.y) / 1e6;
                }
            }
            for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
                entry.vias += m_madeVia[v] && m_board.vias[v].net == net;
            }
            if (!entry.routed) {
                entry.reason = failed.count(net) ? failed[net] : "no free path was found";
                ++result.failed;
            } else {
                ++result.routed;
            }
            result.nets.push_back(entry);
        }
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return result;
    }

private:
    // ---- grid ------------------------------------------------------------

    void setExtent() {
        double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
        const auto include = [&](Vec2 lo, Vec2 hi) {
            minX = std::min(minX, lo.x);
            minY = std::min(minY, lo.y);
            maxX = std::max(maxX, hi.x);
            maxY = std::max(maxY, hi.y);
        };
        if (m_board.outline.size() >= 3) {
            for (Point p : m_board.outline) {
                include(core::toVec(p), core::toVec(p));
            }
        } else {
            for (const CopperItem& item : core::collectCopper(m_board)) {
                include(item.shape.min(), item.shape.max());
            }
            const double margin = 5e6;  // room to route around the parts of a board without an outline
            minX -= margin;
            minY -= margin;
            maxX += margin;
            maxY += margin;
        }
        if (minX > maxX) {
            minX = minY = 0;
            maxX = maxY = 0;
        }
        const double g = static_cast<double>(m_grid);
        m_originX = static_cast<Coord>(std::floor(minX / g)) * m_grid;
        m_originY = static_cast<Coord>(std::floor(minY / g)) * m_grid;
        m_width = static_cast<int>(std::floor((maxX - static_cast<double>(m_originX)) / g)) + 1;
        m_height = static_cast<int>(std::floor((maxY - static_cast<double>(m_originY)) / g)) + 1;
        if (static_cast<double>(m_width) * m_height * m_layers > 60e6) {
            throw std::runtime_error("The board is too large for a " + std::to_string(core::toMm(m_grid)) +
                                     " mm routing grid; use a coarser grid");
        }
        m_cells = m_width * m_height;

        // Cells inside the outline, row by row.
        m_inside.assign(m_cells, m_board.outline.size() >= 3 ? 0 : 1);
        if (m_board.outline.size() >= 3) {
            const std::size_t count = m_board.outline.size();
            for (int y = 0; y < m_height; ++y) {
                const double py = cellY(y);
                std::vector<double> crossings;
                for (std::size_t i = 0; i < count; ++i) {
                    const Vec2 a = core::toVec(m_board.outline[i]);
                    const Vec2 b = core::toVec(m_board.outline[(i + 1) % count]);
                    if ((a.y > py) != (b.y > py)) {
                        crossings.push_back(a.x + (b.x - a.x) * (py - a.y) / (b.y - a.y));
                    }
                }
                std::sort(crossings.begin(), crossings.end());
                for (std::size_t c = 0; c + 1 < crossings.size(); c += 2) {
                    const int from = std::max(0, static_cast<int>(std::ceil((crossings[c] - static_cast<double>(m_originX)) / g)));
                    const int to = std::min(m_width - 1, static_cast<int>(std::floor((crossings[c + 1] - static_cast<double>(m_originX)) / g)));
                    for (int x = from; x <= to; ++x) {
                        m_inside[y * m_width + x] = 1;
                    }
                }
            }
        }
    }

    double cellX(int x) const { return static_cast<double>(m_originX + static_cast<Coord>(x) * m_grid); }
    double cellY(int y) const { return static_cast<double>(m_originY + static_cast<Coord>(y) * m_grid); }
    Point cellPoint(int cell) const {
        return {m_originX + static_cast<Coord>(cell % m_width) * m_grid,
                m_originY + static_cast<Coord>(cell / m_width) * m_grid};
    }

    bool isMade(const CopperItem& item) const {
        if (item.kind == CopperItem::Kind::Track) {
            return item.index < static_cast<int>(m_madeTrack.size()) && m_madeTrack[item.index];
        }
        if (item.kind == CopperItem::Kind::Via) {
            return item.index < static_cast<int>(m_madeVia.size()) && m_madeVia[item.index];
        }
        return false;
    }

    // Raises every cell of `grid` whose centre is closer than `reach` to the shape.
    void mark(std::uint8_t* grid, const Shape& shape, double reach, std::uint8_t level) {
        const double g = static_cast<double>(m_grid);
        const int x0 = std::max(0, static_cast<int>(std::floor((shape.min().x - reach - static_cast<double>(m_originX)) / g)));
        const int x1 = std::min(m_width - 1, static_cast<int>(std::ceil((shape.max().x + reach - static_cast<double>(m_originX)) / g)));
        const int y0 = std::max(0, static_cast<int>(std::floor((shape.min().y - reach - static_cast<double>(m_originY)) / g)));
        const int y1 = std::min(m_height - 1, static_cast<int>(std::ceil((shape.max().y + reach - static_cast<double>(m_originY)) / g)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                std::uint8_t& cell = grid[y * m_width + x];
                if (cell < level && core::distance({cellX(x), cellY(y)}, shape) < reach) {
                    cell = level;
                }
            }
        }
    }

    // Fills the grids with everything the tracks and vias of `net` must keep away from.
    void buildGrids(int net) {
        const double g = static_cast<double>(m_grid);
        const double clearance = static_cast<double>(m_board.rules.clearance);
        const double halfTrack = static_cast<double>(m_board.trackWidthOf(net)) / 2;
        const double halfVia = static_cast<double>(m_board.rules.viaDiameter) / 2;
        const double edge = static_cast<double>(m_board.rules.edgeClearance);

        // A track is checked at cell centres only. Between two neighbouring
        // centres it can come closer to an obstacle than at either of them,
        // by at most this much, so the reach is widened to make up for it.
        const auto widened = [&](double reach) { return std::sqrt(reach * reach + g * g / 2) + kSlack; };

        m_track.assign(static_cast<std::size_t>(m_cells) * m_layers, kFree);
        m_via.assign(m_cells, kFree);
        for (int cell = 0; cell < m_cells; ++cell) {
            if (!m_inside[cell]) {
                m_via[cell] = kHard;
                for (int layer = 0; layer < m_layers; ++layer) {
                    m_track[static_cast<std::size_t>(layer) * m_cells + cell] = kHard;
                }
            }
        }
        for (std::size_t i = 0; i < m_board.outline.size() && m_board.outline.size() >= 3; ++i) {
            const Shape side = Shape::capsule(core::toVec(m_board.outline[i]),
                core::toVec(m_board.outline[(i + 1) % m_board.outline.size()]), 0);
            for (int layer = 0; layer < m_layers; ++layer) {
                mark(&m_track[static_cast<std::size_t>(layer) * m_cells], side, widened(edge + halfTrack), kHard);
            }
            mark(m_via.data(), side, edge + halfVia + kSlack, kHard);
        }
        for (const CopperItem& item : m_copper) {
            if (item.net == net) {
                // No via inside a surface-mount pad, not even of the same net:
                // solder would run into the hole.
                if (item.kind == CopperItem::Kind::Pad && item.layer >= 0) {
                    mark(m_via.data(), item.shape, halfVia + kSlack, kHard);
                }
                continue;
            }
            const std::uint8_t level = isMade(item) ? kSoft : kHard;
            for (int layer = 0; layer < m_layers; ++layer) {
                if (item.onLayer(layer)) {
                    mark(&m_track[static_cast<std::size_t>(layer) * m_cells], item.shape,
                         widened(clearance + halfTrack), level);
                }
            }
            mark(m_via.data(), item.shape, clearance + halfVia + kSlack, level);
        }
    }

    // ---- joining a conductor ---------------------------------------------

    // True when a short track from an attach point to a cell centre keeps the rules.
    bool stubClear(int net, int layer, Vec2 a, Vec2 b, bool soft) const {
        const double clearance = static_cast<double>(m_board.rules.clearance);
        const Shape stub = Shape::capsule(a, b, static_cast<double>(m_board.trackWidthOf(net)) / 2);
        for (const CopperItem& item : m_copper) {
            if (item.net == net || !item.onLayer(layer) || (soft && isMade(item))) {
                continue;
            }
            if (core::distance(stub, item.shape) < clearance + kSlack) {
                return false;
            }
        }
        if (m_board.outline.size() >= 3) {
            const double edge = static_cast<double>(m_board.rules.edgeClearance);
            for (std::size_t i = 0; i < m_board.outline.size(); ++i) {
                const Shape side = Shape::capsule(core::toVec(m_board.outline[i]),
                    core::toVec(m_board.outline[(i + 1) % m_board.outline.size()]), 0);
                if (core::distance(stub, side) < edge + kSlack) {
                    return false;
                }
            }
        }
        return true;
    }

    // The attach points of one conductor (a set of copper items of the net).
    std::vector<Attach> attachPoints(const std::vector<int>& members) const {
        std::vector<Attach> points;
        for (int index : members) {
            const CopperItem& item = m_copper[index];
            if (item.kind == CopperItem::Kind::Pad) {
                const core::Footprint& footprint = m_board.footprints[item.index];
                const core::Pad& pad = footprint.pads[item.padIndex];
                points.push_back({core::padPosition(footprint, pad), item.layer, true, item.shape,
                                  footprint.reference + "." + pad.name});
            } else if (item.kind == CopperItem::Kind::Track) {
                const core::Track& track = m_board.tracks[item.index];
                points.push_back({track.a, track.layer, false, {}, "track"});
                points.push_back({track.b, track.layer, false, {}, "track"});
            } else {
                points.push_back({m_board.vias[item.index].position, -1, false, {}, "via"});
            }
        }
        return points;
    }

    // Grid nodes from which a track can reach the attach points.
    // `first` is the index the points have in m_attach.
    std::vector<Seed> seedsOf(int net, const std::vector<Attach>& points, int first, bool soft) const {
        const double g = static_cast<double>(m_grid);
        const std::uint8_t allowed = soft ? kSoft : kFree;
        std::vector<Seed> seeds;
        std::set<int> seen;
        for (std::size_t p = 0; p < points.size(); ++p) {
            const Attach& attach = points[p];
            const Vec2 at = core::toVec(attach.point);
            const double fx = (at.x - static_cast<double>(m_originX)) / g;
            const double fy = (at.y - static_cast<double>(m_originY)) / g;
            std::vector<std::pair<int, int>> cells = {
                {static_cast<int>(std::floor(fx)), static_cast<int>(std::floor(fy))},
                {static_cast<int>(std::ceil(fx)), static_cast<int>(std::floor(fy))},
                {static_cast<int>(std::floor(fx)), static_cast<int>(std::ceil(fy))},
                {static_cast<int>(std::ceil(fx)), static_cast<int>(std::ceil(fy))}};
            if (attach.isPad) {
                // Any cell on the pad will do; on large pads every few cells is enough.
                const int x0 = static_cast<int>(std::ceil((attach.pad.min().x - static_cast<double>(m_originX)) / g));
                const int x1 = static_cast<int>(std::floor((attach.pad.max().x - static_cast<double>(m_originX)) / g));
                const int y0 = static_cast<int>(std::ceil((attach.pad.min().y - static_cast<double>(m_originY)) / g));
                const int y1 = static_cast<int>(std::floor((attach.pad.max().y - static_cast<double>(m_originY)) / g));
                const int step = std::max(1, std::max(x1 - x0, y1 - y0) / 16);
                for (int y = y0; y <= y1; y += step) {
                    for (int x = x0; x <= x1; x += step) {
                        if (core::distance({cellX(x), cellY(y)}, attach.pad) <= 0) {
                            cells.emplace_back(x, y);
                        }
                    }
                }
            }
            for (const auto& [x, y] : cells) {
                if (x < 0 || y < 0 || x >= m_width || y >= m_height) {
                    continue;
                }
                const int cell = y * m_width + x;
                for (int layer = 0; layer < m_layers; ++layer) {
                    if (attach.layer >= 0 && attach.layer != layer) {
                        continue;
                    }
                    const int node = layer * m_cells + cell;
                    if (m_track[node] > allowed || seen.count(node)) {
                        continue;
                    }
                    if (!stubClear(net, layer, at, {cellX(x), cellY(y)}, soft)) {
                        continue;
                    }
                    seen.insert(node);
                    const float stub = static_cast<float>(std::hypot(at.x - cellX(x), at.y - cellY(y)) / g);
                    seeds.push_back({node, first + static_cast<int>(p), stub});
                }
            }
        }
        return seeds;
    }

    // ---- search ----------------------------------------------------------

    // Cheapest path from any source to any target, as nodes from source to target.
    std::vector<int> search(const std::vector<Seed>& sources, const std::vector<Seed>& targets, bool soft) {
        const std::uint8_t allowed = soft ? kSoft : kFree;
        const float viaCost = static_cast<float>(m_options.viaCostMm * 1e6 / static_cast<double>(m_grid));
        const std::size_t nodes = static_cast<std::size_t>(m_cells) * m_layers;

        m_cost.assign(nodes, std::numeric_limits<float>::infinity());
        m_parent.assign(nodes, -1);
        m_direction.assign(nodes, -1);
        m_targetCost.assign(nodes, -1.0f);
        m_finished.assign(nodes, 0);

        int minX = m_width, minY = m_height, maxX = -1, maxY = -1;
        for (const Seed& seed : targets) {
            m_targetCost[seed.node] = seed.cost;
            const int cell = seed.node % m_cells;
            minX = std::min(minX, cell % m_width);
            maxX = std::max(maxX, cell % m_width);
            minY = std::min(minY, cell / m_width);
            maxY = std::max(maxY, cell / m_width);
        }
        const auto estimate = [&](int cell) {
            const int x = cell % m_width;
            const int y = cell / m_width;
            const int dx = std::max({minX - x, 0, x - maxX});
            const int dy = std::max({minY - y, 0, y - maxY});
            return static_cast<float>(std::max(dx, dy)) + 0.41421356f * static_cast<float>(std::min(dx, dy));
        };

        using Entry = std::pair<float, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
        for (const Seed& seed : sources) {
            if (seed.cost < m_cost[seed.node]) {
                m_cost[seed.node] = seed.cost;
                open.emplace(seed.cost + estimate(seed.node % m_cells), seed.node);
            }
        }

        int found = -1;
        while (!open.empty()) {
            const auto [priority, entry] = open.top();
            open.pop();
            if (entry < 0) {
                found = -1 - entry;  // the cheapest way to a pad, its last short track included
                break;
            }
            const int node = entry;
            const int cell = node % m_cells;
            const int layer = node / m_cells;
            const float cost = m_cost[node];
            if (priority > cost + estimate(cell) + 1e-2f) {
                continue;  // an older, worse entry for this node
            }
            if (m_targetCost[node] >= 0 && !m_finished[node]) {
                // Reaching the cell is not the end: the short track from here
                // to the pad counts too, so pads are entered the short way.
                m_finished[node] = 1;
                open.emplace(cost + m_targetCost[node], -1 - node);
            }
            const int x = cell % m_width;
            const int y = cell / m_width;
            const int came = m_direction[node];
            for (int d = 0; d < 8; ++d) {
                const int nx = x + kDx[d];
                const int ny = y + kDy[d];
                if (nx < 0 || ny < 0 || nx >= m_width || ny >= m_height) {
                    continue;
                }
                const int next = layer * m_cells + ny * m_width + nx;
                const std::uint8_t level = m_track[next];
                if (level > allowed) {
                    continue;
                }
                float step = (d & 1) ? 1.41421356f : 1.0f;
                if (level == kSoft) {
                    step += kSoftPenalty;
                }
                if (came >= 0 && came != d) {
                    const int turn = std::min(std::abs(came - d), 8 - std::abs(came - d));
                    step += turn == 1 ? kTurn45 : kTurn90;
                }
                if (cost + step < m_cost[next]) {
                    m_cost[next] = cost + step;
                    m_parent[next] = node;
                    m_direction[next] = static_cast<std::int8_t>(d);
                    open.emplace(cost + step + estimate(next % m_cells), next);
                }
            }
            // Change layer through a via.
            if (m_layers > 1 && m_via[cell] <= allowed) {
                bool free = true;
                for (int other = 0; other < m_layers && free; ++other) {
                    free = m_track[other * m_cells + cell] <= allowed;
                }
                if (free) {
                    const float step = viaCost + (m_via[cell] == kSoft ? kSoftPenalty : 0.0f);
                    for (int other = 0; other < m_layers; ++other) {
                        const int next = other * m_cells + cell;
                        if (other != layer && cost + step < m_cost[next]) {
                            m_cost[next] = cost + step;
                            m_parent[next] = node;
                            m_direction[next] = -1;
                            open.emplace(cost + step + estimate(cell), next);
                        }
                    }
                }
            }
        }

        std::vector<int> path;
        for (int node = found; node >= 0; node = m_parent[node]) {
            path.push_back(node);
        }
        std::reverse(path.begin(), path.end());
        return path;
    }

    // ---- writing copper ----------------------------------------------------

    void addTrack(int net, int layer, Point a, Point b) {
        if (a == b) {
            return;
        }
        m_board.tracks.push_back({net, layer, a, b, m_board.trackWidthOf(net)});
        m_madeTrack.push_back(1);
    }

    // Turns a path of grid nodes into tracks and vias.
    void emitPath(int net, const std::vector<int>& path) {
        std::size_t start = 0;
        for (std::size_t i = 1; i <= path.size(); ++i) {
            const bool end = i == path.size();
            const bool layerChange = !end && path[i] / m_cells != path[i - 1] / m_cells;
            bool bend = false;
            if (!end && !layerChange && i >= start + 2) {
                const Point p0 = cellPoint(path[i - 2] % m_cells);
                const Point p1 = cellPoint(path[i - 1] % m_cells);
                const Point p2 = cellPoint(path[i] % m_cells);
                bend = (p1.x - p0.x) != (p2.x - p1.x) || (p1.y - p0.y) != (p2.y - p1.y);
            }
            if (end || layerChange || bend) {
                addTrack(net, path[start] / m_cells, cellPoint(path[start] % m_cells), cellPoint(path[i - 1] % m_cells));
                start = i - 1;
            }
            if (layerChange) {
                m_board.vias.push_back({net, cellPoint(path[i] % m_cells), m_board.rules.viaDiameter, m_board.rules.viaDrill});
                m_madeVia.push_back(1);
                start = i;
            }
        }
    }

    void truncate(std::size_t tracks, std::size_t vias) {
        m_board.tracks.resize(tracks);
        m_madeTrack.resize(tracks);
        m_board.vias.resize(vias);
        m_madeVia.resize(vias);
    }

    // Takes out everything this run routed for the net.
    void removeMade(int net) {
        std::size_t kept = 0;
        for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
            if (!(m_madeTrack[t] && m_board.tracks[t].net == net)) {
                m_board.tracks[kept] = m_board.tracks[t];
                m_madeTrack[kept++] = m_madeTrack[t];
            }
        }
        m_board.tracks.resize(kept);
        m_madeTrack.resize(kept);
        kept = 0;
        for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
            if (!(m_madeVia[v] && m_board.vias[v].net == net)) {
                m_board.vias[kept] = m_board.vias[v];
                m_madeVia[kept++] = m_madeVia[v];
            }
        }
        m_board.vias.resize(kept);
        m_madeVia.resize(kept);
    }

    // Routed nets whose copper is now too close to the copper just added for `net`.
    std::set<int> victimsOf(int net, std::size_t firstTrack, std::size_t firstVia) const {
        const double clearance = static_cast<double>(m_board.rules.clearance);
        const std::vector<CopperItem> copper = core::collectCopper(m_board);
        std::vector<const CopperItem*> added;
        for (const CopperItem& item : copper) {
            if ((item.kind == CopperItem::Kind::Track && item.index >= static_cast<int>(firstTrack)) ||
                (item.kind == CopperItem::Kind::Via && item.index >= static_cast<int>(firstVia))) {
                added.push_back(&item);
            }
        }
        std::set<int> victims;
        for (const CopperItem& item : copper) {
            if (item.net == net || !isMade(item) || victims.count(item.net)) {
                continue;
            }
            for (const CopperItem* fresh : added) {
                if (fresh->sharesLayer(item) && core::distance(fresh->shape, item.shape) < clearance + kSlack) {
                    victims.insert(item.net);
                    break;
                }
            }
        }
        return victims;
    }

    // ---- one net -----------------------------------------------------------

    bool routeNet(int net, bool soft, std::string& reason) {
        const core::Connectivity connectivity = core::findConnectivity(m_board);
        m_copper = connectivity.items;

        // The separate conductors of the net that hold at least one pad.
        std::map<int, std::vector<int>> groups;
        std::set<int> withPad;
        for (std::size_t i = 0; i < m_copper.size(); ++i) {
            if (m_copper[i].net == net) {
                groups[connectivity.group[i]].push_back(static_cast<int>(i));
                if (m_copper[i].kind == CopperItem::Kind::Pad) {
                    withPad.insert(connectivity.group[i]);
                }
            }
        }
        std::vector<std::vector<Attach>> islands;
        for (const auto& [group, members] : groups) {
            if (withPad.count(group)) {
                islands.push_back(attachPoints(members));
            }
        }
        if (islands.size() < 2) {
            return true;
        }

        buildGrids(net);
        const std::size_t firstTrack = m_board.tracks.size();
        const std::size_t firstVia = m_board.vias.size();

        m_attach = islands.front();
        std::vector<Seed> tree = seedsOf(net, islands.front(), 0, soft);
        std::vector<Point> joined;
        for (const Attach& attach : islands.front()) {
            joined.push_back(attach.point);
        }
        islands.erase(islands.begin());
        if (tree.empty()) {
            reason = m_attach.front().name + " cannot be reached: there is no room for a " +
                     widthText(net) + " track with the clearance rule";
            return false;
        }

        while (!islands.empty()) {
            // Nearest island next.
            std::size_t nearest = 0;
            double best = 1e300;
            for (std::size_t i = 0; i < islands.size(); ++i) {
                for (const Attach& attach : islands[i]) {
                    for (Point p : joined) {
                        const double d = std::hypot(static_cast<double>(attach.point.x - p.x),
                                                    static_cast<double>(attach.point.y - p.y));
                        if (d < best) {
                            best = d;
                            nearest = i;
                        }
                    }
                }
            }
            const std::vector<Attach> island = islands[nearest];
            islands.erase(islands.begin() + static_cast<std::ptrdiff_t>(nearest));

            const int first = static_cast<int>(m_attach.size());
            m_attach.insert(m_attach.end(), island.begin(), island.end());
            const std::vector<Seed> targets = seedsOf(net, island, first, soft);
            if (targets.empty()) {
                reason = island.front().name + " cannot be reached: there is no room for a " +
                         widthText(net) + " track with the clearance rule";
                truncate(firstTrack, firstVia);
                return false;
            }
            const std::vector<int> path = search(tree, targets, soft);
            if (path.empty()) {
                reason = "no free path to " + island.front().name;
                truncate(firstTrack, firstVia);
                return false;
            }

            // Short tracks from the attach points to the grid, then the path itself.
            const auto stub = [&](const std::vector<Seed>& seeds, int node) {
                const Seed* cheapest = nullptr;
                for (const Seed& seed : seeds) {
                    if (seed.node == node && (!cheapest || seed.cost < cheapest->cost)) {
                        cheapest = &seed;
                    }
                }
                if (cheapest && cheapest->attach >= 0) {
                    addTrack(net, node / m_cells, m_attach[cheapest->attach].point, cellPoint(node % m_cells));
                }
            };
            stub(tree, path.front());
            stub(targets, path.back());
            emitPath(net, path);

            for (int node : path) {
                tree.push_back({node, -1, 0});
            }
            tree.insert(tree.end(), targets.begin(), targets.end());
            for (const Attach& attach : island) {
                joined.push_back(attach.point);
            }
        }
        return true;
    }

    std::string widthText(int net) const {
        char buffer[32];
        std::snprintf(buffer, sizeof buffer, "%.3f mm", core::toMm(m_board.trackWidthOf(net)));
        return buffer;
    }

    // Half the perimeter of the box around the pads of each net with open connections.
    std::map<int, double> netSpans() const {
        std::map<int, double> spans;
        std::map<int, std::array<double, 4>> boxes;
        for (const core::Airwire& wire : core::findAirwires(m_board)) {
            auto [it, isNew] = boxes.try_emplace(wire.net, std::array<double, 4>{1e300, 1e300, -1e300, -1e300});
            for (Point p : {wire.from, wire.to}) {
                it->second[0] = std::min(it->second[0], static_cast<double>(p.x));
                it->second[1] = std::min(it->second[1], static_cast<double>(p.y));
                it->second[2] = std::max(it->second[2], static_cast<double>(p.x));
                it->second[3] = std::max(it->second[3], static_cast<double>(p.y));
            }
        }
        for (const auto& [net, box] : boxes) {
            spans[net] = (box[2] - box[0]) + (box[3] - box[1]);
        }
        return spans;
    }

    Board& m_board;
    Options m_options;
    Coord m_grid = 0;
    Coord m_originX = 0, m_originY = 0;
    int m_width = 0, m_height = 0, m_layers = 0, m_cells = 0;

    std::vector<char> m_madeTrack;  // parallel to board.tracks: 1 = added by this run
    std::vector<char> m_madeVia;    // parallel to board.vias
    std::vector<std::uint8_t> m_inside;
    std::vector<std::uint8_t> m_track;  // per layer and cell: may a track centre be here
    std::vector<std::uint8_t> m_via;    // per cell: may a via centre be here
    std::vector<CopperItem> m_copper;   // the copper of the board when the current net started
    std::vector<Attach> m_attach;

    std::vector<float> m_cost;
    std::vector<int> m_parent;
    std::vector<std::int8_t> m_direction;
    std::vector<float> m_targetCost;  // per node: cost of ending here, -1 = not a target
    std::vector<std::uint8_t> m_finished;
};

}  // namespace

Result autoroute(Board& board, const Options& options) {
    Router router(board, options);
    return router.run();
}

}  // namespace ctrlboard::route
