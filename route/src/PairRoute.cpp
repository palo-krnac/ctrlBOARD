#include "ctrlboard/route/PairRoute.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <stdexcept>

#include "WalkField.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/route/Tune.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using namespace detail;

namespace {

Point rounded(Vec2 v) { return {static_cast<Coord>(std::llround(v.x)), static_cast<Coord>(std::llround(v.y))}; }
double length(Point a, Point b) { return std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y)); }

struct PadEnd {
    Point at;
    std::vector<int> layers;   // copper layers it is on
    Vec2 low, high;            // the box around its copper
    // How far its copper reaches from its middle along a direction.
    double reach(Vec2 u) const {
        double most = 0;
        for (const Vec2 corner : {low, high, Vec2{low.x, high.y}, Vec2{high.x, low.y}}) {
            most = std::max(most, (corner.x - static_cast<double>(at.x)) * u.x + (corner.y - static_cast<double>(at.y)) * u.y);
        }
        return most;
    }
};

// A track of the pair begins at its pad: from the pad it runs straight out
// along the pair, past the end of the pad copper (`out` from the pad's middle),
// then slants over at 45 degrees to its place beside the other track. `track`
// starts where the pair starts; the pad is put in front of it.
bool leadFromPad(std::vector<Point>& track, Point pad, double out) {
    if (track.size() < 2) return false;
    const Vec2 t0 = core::toVec(track[0]), t1 = core::toVec(track[1]);
    const double run = std::hypot(t1.x - t0.x, t1.y - t0.y);
    if (run <= 0) return false;
    const Vec2 u{(t1.x - t0.x) / run, (t1.y - t0.y) / run}, n{-u.y, u.x};
    const Vec2 p = core::toVec(pad);
    const double along = (p.x - t0.x) * u.x + (p.y - t0.y) * u.y, off = (p.x - t0.x) * n.x + (p.y - t0.y) * n.y;
    const double reach = std::max(out, along) + std::abs(off);
    if (reach >= run - 1000) return false;
    std::vector<Point> lead = {pad};
    const Vec2 b{p.x + u.x * (std::max(out, along) - along), p.y + u.y * (std::max(out, along) - along)};
    if (std::hypot(b.x - p.x, b.y - p.y) > 1000) lead.push_back(rounded(b));
    const Point c = rounded({t0.x + u.x * reach, t0.y + u.y * reach});
    if (!(lead.back() == c)) lead.push_back(c);
    lead.insert(lead.end(), track.begin() + 1, track.end());
    track = lead;
    return true;
}

}   // namespace

PairRouteResult routeDiffPair(core::Board& board, const core::DiffPair& pair, const PairRouteOptions& options) {
    PairRouteResult result;
    const int P = pair.positive, N = pair.negative;
    // The pads of the two nets.
    std::vector<PadEnd> plus, minus;
    {
        std::map<std::pair<int, int>, PadEnd> pads;
        for (const core::CopperItem& item : core::collectCopper(board)) {
            if (item.kind != core::CopperItem::Kind::Pad || (item.net != P && item.net != N)) continue;
            PadEnd& end = pads[{item.index, item.padIndex}];
            const core::Footprint& part = board.footprints[static_cast<std::size_t>(item.index)];
            end.at = core::padPosition(part, part.pads[static_cast<std::size_t>(item.padIndex)]);
            end.low = item.shape.min();
            end.high = item.shape.max();
            for (int layer = 0; layer < board.copperLayers; ++layer) {
                if (item.onLayer(layer) && std::find(end.layers.begin(), end.layers.end(), layer) == end.layers.end()) end.layers.push_back(layer);
            }
        }
        for (const auto& [key, end] : pads) {
            const core::Footprint& part = board.footprints[static_cast<std::size_t>(key.first)];
            (part.pads[static_cast<std::size_t>(key.second)].net == P ? plus : minus).push_back(end);
        }
    }
    if (plus.size() < 2 || minus.size() < 2) {
        result.reason = "each net of the pair needs two pads to join (it has " + std::to_string(plus.size()) + " and " + std::to_string(minus.size()) + ")";
        return result;
    }
    // With more pads (a USB-C connector has each line twice, a protection diode
    // sits on them) the pair runs between the two positive pads furthest apart,
    // each with the negative pad nearest to it.
    if (plus.size() > 2 || minus.size() > 2) {
        std::size_t a = 0, b = 1;
        for (std::size_t i = 0; i < plus.size(); ++i) {
            for (std::size_t j = i + 1; j < plus.size(); ++j) {
                if (length(plus[i].at, plus[j].at) > length(plus[a].at, plus[b].at)) a = i, b = j;
            }
        }
        const auto nearest = [&](Point to, std::size_t skip) {
            std::size_t best = skip == 0 ? 1 : 0;
            for (std::size_t k = 0; k < minus.size(); ++k) {
                if (k != skip && length(minus[k].at, to) < length(minus[best].at, to)) best = k;
            }
            return best;
        };
        const std::size_t na = nearest(plus[a].at, minus.size()), nb = nearest(plus[b].at, na);
        result.note =
            "the nets have more pads than the two ends; the others are "
            "left to the router";
        plus = {plus[a], plus[b]};
        minus = {minus[na], minus[nb]};
    } else if (length(plus[0].at, minus[0].at) + length(plus[1].at, minus[1].at) > length(plus[0].at, minus[1].at) + length(plus[1].at, minus[0].at)) {
        // Which negative pad goes with which positive one: the nearer pairing.
        std::swap(minus[0], minus[1]);
    }
    const auto shared = [](const PadEnd& a, const PadEnd& b) {
        std::vector<int> both;
        for (int layer : a.layers) {
            if (std::find(b.layers.begin(), b.layers.end(), layer) != b.layers.end()) both.push_back(layer);
        }
        return both;
    };
    const std::vector<int> startLayers = shared(plus[0], minus[0]), goalLayers = shared(plus[1], minus[1]);
    if (startLayers.empty() || goalLayers.empty()) {
        result.reason = "the two pads of one end are not on a common copper layer";
        return result;
    }
    const int firstLayer = startLayers.front();
    const Coord width = options.width > 0 ? options.width : board.trackWidthOn(P, firstLayer);
    const Coord gap = options.gap > 0 ? options.gap : core::pairGapOn(board, P, N, firstLayer, width);
    if (gap < board.clearanceBetween(P, N)) {
        result.reason = "the gap of the pair (" + std::to_string(core::toMm(gap)) +
                        " mm) is under the clearance between its nets; give the "
                        "pair a class with a smaller clearance";
        return result;
    }
    const double half = static_cast<double>(gap + width) / 2 + 500;   // from the middle line to the middle of each track
                                                                      // (half a micrometre for rounding)
    const Coord fat = gap + 2 * width;                                // both tracks as one
    const Coord viaDiameter = board.viaDiameterOf(P), viaDrill = board.viaDrillOf(P);
    // The vias of a layer change: side by side across the line, at least as far
    // apart as the tracks.
    const double viaHalf = std::max(half, static_cast<double>(viaDiameter + board.clearanceBetween(P, N)) / 2);

    // The board with both nets as one: the two tracks are one wide track that may
    // touch its own pads.
    core::Board merged = board;
    for (core::Footprint& part : merged.footprints) {
        for (core::Pad& pad : part.pads) {
            if (pad.net == N) pad.net = P;
        }
    }
    for (core::Track& track : merged.tracks) {
        if (track.net == N) track.net = P;
    }
    for (core::Via& via : merged.vias) {
        if (via.net == N) via.net = P;
    }

    // The grid of the search, in a window around the two ends.
    const Point from = rounded({(plus[0].at.x + minus[0].at.x) / 2.0, (plus[0].at.y + minus[0].at.y) / 2.0});
    const Point to = rounded({(plus[1].at.x + minus[1].at.x) / 2.0, (plus[1].at.y + minus[1].at.y) / 2.0});
    const double span = std::max(std::abs(static_cast<double>(to.x - from.x)), std::abs(static_cast<double>(to.y - from.y)));
    const double margin = std::clamp(span * 0.6, 5e6, 20e6);
    double step = 100'000;
    while ((span + 2 * margin) / step > 600) step *= 2;
    const double left = std::min(from.x, to.x) - margin, bottom = std::min(from.y, to.y) - margin;
    const int offsetX = static_cast<int>(std::ceil((static_cast<double>(from.x) - left) / step));
    const int offsetY = static_cast<int>(std::ceil((static_cast<double>(from.y) - bottom) / step));
    const int W = offsetX + static_cast<int>(std::ceil((std::max(from.x, to.x) + margin - static_cast<double>(from.x)) / step)) + 1;
    const int H = offsetY + static_cast<int>(std::ceil((std::max(from.y, to.y) + margin - static_cast<double>(from.y)) / step)) + 1;
    const auto at = [&](int x, int y) { return Vec2{static_cast<double>(from.x) + (x - offsetX) * step, static_cast<double>(from.y) + (y - offsetY) * step}; };
    const int layers = board.copperLayers;
    static const int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1}, dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    const auto onLayer = [](const std::vector<int>& list, int layer) { return std::find(list.begin(), list.end(), layer) != list.end(); };

    // Where the middle line may not be, on each layer.
    std::vector<std::vector<char>> blocked(static_cast<std::size_t>(layers), std::vector<char>(static_cast<std::size_t>(W) * H, 0));
    const double diagonal = step * 1.41421356237;
    for (int layer = 0; layer < layers; ++layer) {
        std::vector<char>& cells = blocked[static_cast<std::size_t>(layer)];
        const Field field = fieldOf(merged, P, layer, 2'000, fat);
        for (const Obstacle& obstacle : field.obstacles) {
            const double reach = std::sqrt(obstacle.reach * obstacle.reach + diagonal * diagonal / 4) + 1;
            const Vec2 low = obstacle.shape.min(), high = obstacle.shape.max();
            const int x0 = std::max(0, static_cast<int>(std::floor((low.x - reach - at(0, 0).x) / step)));
            const int x1 = std::min(W - 1, static_cast<int>(std::ceil((high.x + reach - at(0, 0).x) / step)));
            const int y0 = std::max(0, static_cast<int>(std::floor((low.y - reach - at(0, 0).y) / step)));
            const int y1 = std::min(H - 1, static_cast<int>(std::ceil((high.y + reach - at(0, 0).y) / step)));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    char& c = cells[static_cast<std::size_t>(y) * W + x];
                    if (!c && core::distance(at(x, y), obstacle.shape) < reach) c = 1;
                }
            }
        }
        if (field.outline.size() >= 3 || !field.keepouts.empty()) {
            Field rest;
            rest.outline = field.outline;
            rest.edge = field.edge + step;
            rest.keepouts = field.keepouts;
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    char& c = cells[static_cast<std::size_t>(y) * W + x];
                    if (!c && !pointFree(rest, at(x, y))) c = 1;
                }
            }
        }
    }
    // Around the pads of each end the line may start between neighbours: the
    // tracks that leave the pads are checked one by one at the end.
    const int goalX = std::clamp(offsetX + static_cast<int>(std::llround(static_cast<double>(to.x - from.x) / step)), 0, W - 1);
    const int goalY = std::clamp(offsetY + static_cast<int>(std::llround(static_cast<double>(to.y - from.y) / step)), 0, H - 1);
    const auto freeAround = [&](int cx, int cy, double radius, const std::vector<int>& on) {
        const int r = static_cast<int>(std::ceil(radius / step));
        for (int layer : on) {
            for (int y = std::max(0, cy - r); y <= std::min(H - 1, cy + r); ++y) {
                for (int x = std::max(0, cx - r); x <= std::min(W - 1, cx + r); ++x) {
                    if (std::hypot(x - cx, y - cy) * step <= radius) blocked[static_cast<std::size_t>(layer)][static_cast<std::size_t>(y) * W + x] = 0;
                }
            }
        }
    };
    freeAround(offsetX, offsetY, length(plus[0].at, minus[0].at) / 2 + static_cast<double>(width), startLayers);
    freeAround(goalX, goalY, length(plus[1].at, minus[1].at) / 2 + static_cast<double>(width), goalLayers);

    // Where two vias side by side fit, across each of the four directions of a
    // line.
    std::vector<Field> viaFields;
    for (int layer = 0; layer < layers; ++layer) viaFields.push_back(fieldOf(merged, P, layer, 2'000, viaDiameter));
    std::map<std::pair<int, int>, bool> viaRoom;
    const auto across = [&](int d) {
        const double length = std::hypot(dx[d], dy[d]);
        return Vec2{-dy[d] / length, dx[d] / length};
    };
    const auto viasFit = [&](int cellIndex, int d) {
        const auto key = std::make_pair(cellIndex, d % 4);
        const auto found = viaRoom.find(key);
        if (found != viaRoom.end()) return found->second;
        const Vec2 c = at(cellIndex % W, cellIndex / W), n = across(d);
        bool fits = true;
        for (const Field& field : viaFields) {
            for (const double side : {1.0, -1.0}) {
                if (!pointFree(field, {c.x + n.x * viaHalf * side, c.y + n.y * viaHalf * side})) fits = false;
            }
        }
        return viaRoom[key] = fits;
    };

    // A* over (layer, point); eight ways in a layer, a turn of at most 90
    // degrees, and a layer change where the vias fit, after which the line goes
    // on straight for a step.
    struct Node {
        double cost = 1e300;
        int parent = -1;
        signed char direction = -1;
        bool via = false;
        unsigned char straight = 0;   // steps since the last corner
    };
    // Between two corners the line runs straight long enough for the inner track
    // to get round both.
    const int leastRun = std::max(1, static_cast<int>(std::ceil(2.2 * half / step)));
    const int cellsPerLayer = W * H;
    const auto guess = [&](int x, int y) {
        const double ax = std::abs(x - goalX), ay = std::abs(y - goalY);
        return std::max(ax, ay) + 0.41421356237 * std::min(ax, ay);
    };
    const double viaCost = options.vias ? 3e6 / step + 4 : 1e300;
    // The pair leaves its pads and comes to them straight across the line between
    // the two pads, for a lead long enough to clear them; the search runs between
    // the ends of the two leads.
    const auto leaveDirection = [&](const PadEnd& a, const PadEnd& b) {
        const double ax = static_cast<double>(b.at.x - a.at.x), ay = static_cast<double>(b.at.y - a.at.y);
        const double angle = std::atan2(ax, -ay);   // across the line from a to b
        int d = static_cast<int>(std::lround(angle / (3.14159265358979323846 / 4)));
        return ((d % 8) + 8) % 8;
    };
    const auto leadSteps = [&](const PadEnd& a, const PadEnd& b, int d) {
        const Vec2 u{dx[d] / std::hypot(dx[d], dy[d]), dy[d] / std::hypot(dx[d], dy[d])};
        // Out past the pads, over to the pair at 45 degrees, and a little straight
        // piece after.
        const double out = std::max(a.reach(u), b.reach(u)) + static_cast<double>(width) / 2 + static_cast<double>(board.rules.clearance);
        const double reach = out + std::abs(length(a.at, b.at) / 2 - half) + static_cast<double>(width + gap);
        return std::max(1, static_cast<int>(std::ceil(reach / (step * std::hypot(dx[d], dy[d])))));
    };
    const int startAcross = leaveDirection(plus[0], minus[0]), goalAcross = leaveDirection(plus[1], minus[1]);
    struct Lead {
        int direction, steps;
    };
    std::vector<Lead> startLeads, goalLeads;
    for (const int d : {startAcross, (startAcross + 4) % 8}) startLeads.push_back({d, leadSteps(plus[0], minus[0], d)});
    for (const int d : {goalAcross, (goalAcross + 4) % 8}) goalLeads.push_back({d, leadSteps(plus[1], minus[1], d)});
    const auto inside = [&](int x, int y) { return x >= 0 && y >= 0 && x < W && y < H; };
    // Which side of the line the positive pad is on, seen along a direction from
    // a point.
    const auto positiveLeftOf = [&](const PadEnd& p, const PadEnd& n, int cx, int cy, int d) {
        const Vec2 c = at(cx, cy), side = across(d);
        const double toP = (static_cast<double>(p.at.x) - c.x) * side.x + (static_cast<double>(p.at.y) - c.y) * side.y;
        const double toN = (static_cast<double>(n.at.x) - c.x) * side.x + (static_cast<double>(n.at.y) - c.y) * side.y;
        return toP > toN;
    };
    // The search once for each way of leaving the start; the cheaper result is
    // kept.
    using Entry = std::pair<double, int>;
    std::vector<Node> nodes;
    int goal = -1;
    double best = 1e300;
    bool sideSkipped = false;   // an end was left out because the tracks would cross there
    for (std::size_t sl = 0; sl < startLeads.size(); ++sl) {
        const bool startLeft = positiveLeftOf(plus[0], minus[0], offsetX, offsetY, startLeads[sl].direction);
        // A point reached right after a layer change is a state of its own: from it
        // the line only goes straight on.
        std::vector<Node> trial(static_cast<std::size_t>(cellsPerLayer) * layers * 2);
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        std::vector<int> skipped;   // ends where the tracks would come in crossed
        for (int layer : startLayers) {
            {
                const Lead& lead = startLeads[sl];
                const int x = offsetX + dx[lead.direction] * lead.steps, y = offsetY + dy[lead.direction] * lead.steps;
                if (!inside(x, y) || blocked[static_cast<std::size_t>(layer)][static_cast<std::size_t>(y) * W + x]) continue;
                const int start = layer * cellsPerLayer + y * W + x;
                trial[static_cast<std::size_t>(start)] = {lead.steps * std::hypot(dx[lead.direction], dy[lead.direction]), -1, static_cast<signed char>(lead.direction),
                                                          false, static_cast<unsigned char>(std::min(lead.steps, 255))};
                open.push({trial[static_cast<std::size_t>(start)].cost + guess(x, y), start});
            }
        }
        // Where a lead to the end begins, with the direction along it towards the
        // pads.
        std::map<int, int> goalLeadAt;
        for (const Lead& lead : goalLeads) {
            // Only an end at which the positive track lies on the same side as at the
            // start: the two never cross.
            if (positiveLeftOf(plus[1], minus[1], goalX, goalY, (lead.direction + 4) % 8) != startLeft) {
                const int x = goalX + dx[lead.direction] * lead.steps, y = goalY + dy[lead.direction] * lead.steps;
                if (inside(x, y)) skipped.push_back(y * W + x);
                continue;
            }
            const int x = goalX + dx[lead.direction] * lead.steps, y = goalY + dy[lead.direction] * lead.steps;
            if (inside(x, y)) goalLeadAt[y * W + x] = (lead.direction + 4) % 8;
        }
        int found = -1;
        while (!open.empty()) {
            const auto [estimate, current] = open.top();
            open.pop();
            const int layer = (current / cellsPerLayer) % layers, cellIndex = current % cellsPerLayer, x = cellIndex % W, y = cellIndex / W;
            const Node node = trial[static_cast<std::size_t>(current)];
            if (estimate > node.cost + guess(x, y) + 1e-9) continue;
            if (onLayer(goalLayers, layer)) {
                const auto lead = goalLeadAt.find(cellIndex);
                if (lead != goalLeadAt.end()) {
                    // Right after a layer change only straight on.
                    const int turn = std::min((lead->second - node.direction + 8) % 8, (node.direction - lead->second + 8) % 8);
                    if (turn == 0 || (turn <= 2 && node.straight >= leastRun)) {
                        found = current;
                        break;
                    }
                }
            }
            const std::vector<char>& cells = blocked[static_cast<std::size_t>(layer)];
            for (int d = 0; d < 8; ++d) {
                if (node.via && d != node.direction) continue;
                const int turn = node.direction < 0 ? 0 : std::min((d - node.direction + 8) % 8, (node.direction - d + 8) % 8);
                if (turn > 2 || (turn > 0 && node.straight < leastRun)) continue;
                const int nx = x + dx[d], ny = y + dy[d];
                if (nx < 0 || ny < 0 || nx >= W || ny >= H || cells[static_cast<std::size_t>(ny) * W + nx]) continue;
                if (d % 2 == 1 && (cells[static_cast<std::size_t>(y) * W + nx] || cells[static_cast<std::size_t>(ny) * W + x])) continue;
                // A corner costs more than for one track: the outer track gets longer
                // there. A little more off the layers of the start: the pair changes
                // layer where it has to, not sooner.
                const double cost = node.cost + (d % 2 == 1 ? 1.41421356237 : 1.0) * (onLayer(startLayers, layer) ? 1.0 : 1.02) + 1.5 * turn;
                const int next = layer * cellsPerLayer + ny * W + nx;
                Node& target = trial[static_cast<std::size_t>(next)];
                if (cost + 1e-9 < target.cost) {
                    target = {cost, current, static_cast<signed char>(d), false, static_cast<unsigned char>(turn == 0 ? std::min(node.straight + 1, 255) : 1)};
                    open.push({cost + guess(nx, ny), next});
                }
            }
            // Down or up through two vias: not at the very start, not right after
            // another change.
            if (options.vias && node.direction >= 0 && !node.via && node.parent >= 0 && node.straight >= leastRun && viasFit(cellIndex, node.direction)) {
                for (int other = 0; other < layers; ++other) {
                    if (other == layer || blocked[static_cast<std::size_t>(other)][static_cast<std::size_t>(cellIndex)]) continue;
                    const int next = (other + layers) * cellsPerLayer + cellIndex;
                    Node& target = trial[static_cast<std::size_t>(next)];
                    const double cost = node.cost + viaCost;
                    if (cost + 1e-9 < target.cost) {
                        target = {cost, current, node.direction, true, 0};
                        open.push({cost + guess(x, y), next});
                    }
                }
            }
        }
        // An end reached the wrong way round tells why, when no end is reached the
        // right way.
        for (const int cell : skipped) {
            for (int slot = 0; slot < 2 * layers; ++slot) {
                if (onLayer(goalLayers, slot % layers) && trial[static_cast<std::size_t>(slot) * cellsPerLayer + cell].cost < 1e299) sideSkipped = true;
            }
        }
        if (found >= 0 && trial[static_cast<std::size_t>(found)].cost < best) {
            best = trial[static_cast<std::size_t>(found)].cost;
            goal = found;
            nodes = std::move(trial);
        }
    }
    if (goal < 0) {
        result.reason = sideSkipped ? "the positive and negative pads lie the other way round at the "
                                      "two ends and there is no room to go around: the tracks would "
                                      "have to cross; swap the pins or turn one part"
                                    : "there is no way wide enough for both tracks between the two "
                                      "ends";
        return result;
    }

    // The way back from the end, then in runs on one layer each.
    struct Step {
        Point at;
        int layer;
        int direction;
    };
    std::vector<Step> way;
    for (int current = goal; current >= 0; current = nodes[static_cast<std::size_t>(current)].parent) {
        const int cellIndex = current % cellsPerLayer;
        way.push_back({rounded(at(cellIndex % W, cellIndex / W)), (current / cellsPerLayer) % layers, nodes[static_cast<std::size_t>(current)].direction});
    }
    std::reverse(way.begin(), way.end());
    way.insert(way.begin(), {from, way.front().layer, -1});
    way.push_back({rounded(at(goalX, goalY)), way.back().layer, -1});
    struct Run {
        int layer;
        std::vector<Point> line;
        int lastDirection = 0;
    };
    std::vector<Run> runs;
    for (const Step& s : way) {
        if (runs.empty() || runs.back().layer != s.layer) runs.push_back({s.layer, {}});
        runs.back().line.push_back(s.at);
        if (s.direction >= 0) runs.back().lastDirection = s.direction;
    }
    for (Run& run : runs) {
        std::vector<Point> corners = {run.line.front()};
        for (std::size_t i = 1; i < run.line.size(); ++i) {
            if (i + 1 < run.line.size()) {
                const Coord ax = run.line[i].x - run.line[i - 1].x, ay = run.line[i].y - run.line[i - 1].y;
                const Coord bx = run.line[i + 1].x - run.line[i].x, by = run.line[i + 1].y - run.line[i].y;
                if (ax * by == ay * bx && ax * bx + ay * by > 0) continue;
            }
            corners.push_back(run.line[i]);
        }
        run.line = corners;
        if (run.line.size() < 2) {
            result.reason = "the way found has a piece too short for the pair";
            return result;
        }
    }

    // The two tracks along each run; which side the positive one is on, from its
    // pad at the start.
    std::vector<core::PairPaths> paths;
    try {
        for (const Run& run : runs) paths.push_back(core::offsetPair(run.line, static_cast<Coord>(std::llround(half))));
    } catch (const std::invalid_argument&) {
        result.reason = "the way found turns too tightly for the pair";
        return result;
    }
    const bool positiveLeft = length(plus[0].at, paths.front().left.front()) + length(minus[0].at, paths.front().right.front()) <=
                              length(plus[0].at, paths.front().right.front()) + length(minus[0].at, paths.front().left.front());
    {
        const core::PairPaths& last = paths.back();
        const Point positiveEnd = positiveLeft ? last.left.back() : last.right.back(), negativeEnd = positiveLeft ? last.right.back() : last.left.back();
        if (length(plus[1].at, positiveEnd) + length(minus[1].at, negativeEnd) > length(plus[1].at, negativeEnd) + length(minus[1].at, positiveEnd)) {
            result.reason =
                "the positive and negative pads lie the other way round "
                "at the two ends: the tracks would have to cross; swap "
                "the pins or turn one part";
            return result;
        }
    }
    // The tracks of each run, positive and negative, with the leads from the pads
    // at both ends.
    std::vector<std::vector<Point>> positive, negative;
    for (const core::PairPaths& path : paths) {
        positive.push_back(positiveLeft ? path.left : path.right);
        negative.push_back(positiveLeft ? path.right : path.left);
    }
    {
        const auto outFrom = [&](const PadEnd& a, const PadEnd& b, const std::vector<Point>& track) {
            const Vec2 t0 = core::toVec(track[0]), t1 = core::toVec(track[1]);
            const double run = std::hypot(t1.x - t0.x, t1.y - t0.y);
            const Vec2 u{(t1.x - t0.x) / run, (t1.y - t0.y) / run};
            return std::max(a.reach(u), b.reach(u)) + static_cast<double>(width) / 2 + static_cast<double>(board.rules.clearance);
        };
        bool fits = true;
        const double out0 = outFrom(plus[0], minus[0], positive.front());
        fits = leadFromPad(positive.front(), plus[0].at, out0) && leadFromPad(negative.front(), minus[0].at, out0) && fits;
        std::reverse(positive.back().begin(), positive.back().end());
        std::reverse(negative.back().begin(), negative.back().end());
        const double out1 = outFrom(plus[1], minus[1], positive.back());
        fits = leadFromPad(positive.back(), plus[1].at, out1) && leadFromPad(negative.back(), minus[1].at, out1) && fits;
        std::reverse(positive.back().begin(), positive.back().end());
        std::reverse(negative.back().begin(), negative.back().end());
        if (!fits) {
            result.reason =
                "the way found leaves no room for the tracks to come "
                "together from their pads";
            return result;
        }
    }
    std::vector<core::Track> laid;
    std::vector<core::Via> vias;
    const auto lay = [&](int net, int layer, Point a, Point b) {
        if (!(a == b)) laid.push_back({net, layer, a, b, width});
    };
    for (std::size_t r = 0; r < runs.size(); ++r) {
        const std::vector<Point>& pos = positive[r];
        const std::vector<Point>& neg = negative[r];
        for (std::size_t i = 1; i < pos.size(); ++i) lay(P, runs[r].layer, pos[i - 1], pos[i]);
        for (std::size_t i = 1; i < neg.size(); ++i) lay(N, runs[r].layer, neg[i - 1], neg[i]);
        if (r + 1 < runs.size()) {
            // The two vias at the end of this run, on the side of each track, joined
            // to it on both layers.
            const Point c = runs[r].line.back();
            const Point pEnd = pos.back(), nEnd = neg.back();
            const Vec2 toP{static_cast<double>(pEnd.x - c.x), static_cast<double>(pEnd.y - c.y)};
            const double lenP = std::hypot(toP.x, toP.y);
            const Point pVia = rounded({c.x + toP.x / lenP * viaHalf, c.y + toP.y / lenP * viaHalf});
            const Point nVia = rounded({c.x - toP.x / lenP * viaHalf, c.y - toP.y / lenP * viaHalf});
            for (const int layer : {runs[r].layer, runs[r + 1].layer}) {
                lay(P, layer, pEnd, pVia);
                lay(N, layer, nEnd, nVia);
            }
            core::Via a;
            a.net = P;
            a.position = pVia;
            a.diameter = viaDiameter;
            a.drill = viaDrill;
            core::Via b = a;
            b.net = N;
            b.position = nVia;
            vias.push_back(a);
            vias.push_back(b);
        }
    }
    // All of it once more against the rules, on the board with everything laid.
    core::Board after = board;
    after.tracks.insert(after.tracks.end(), laid.begin(), laid.end());
    after.vias.insert(after.vias.end(), vias.begin(), vias.end());
    for (const core::Track& track : laid) {
        if (!trackIsClear(after, track.net, track.layer, track.a, track.b, track.width)) {
            result.reason = track.a == plus[0].at || track.a == minus[0].at || track.b == plus[1].at || track.b == minus[1].at
                                ? "the tracks cannot leave the pads at the width and gap of the "
                                  "pair (the pads are too close to their neighbours)"
                                : "the tracks laid would come too close to other copper";
            return result;
        }
    }
    for (const core::Via& via : vias) {
        for (int layer = 0; layer < layers; ++layer) {
            if (!trackIsClear(after, via.net, layer, via.position, via.position, via.diameter)) {
                result.reason = "the vias of the layer change would come too close to other copper";
                return result;
            }
        }
    }
    board = std::move(after);
    result.tracks = static_cast<int>(laid.size());
    result.vias = static_cast<int>(vias.size());

    // The shorter one as long as the other: small bumps on its longest straight
    // piece.
    double lengthP = core::netLength(board, P), lengthN = core::netLength(board, N);
    if (options.match && std::abs(lengthP - lengthN) > static_cast<double>(options.tolerance)) {
        // The shorter one folded into bumps no higher than the pair is wide, spread
        // over several of its straight pieces when one does not hold it all.
        const Coord amplitude = std::max<Coord>(core::fromMm(0.3), 2 * width + gap);
        const MatchResult matched = matchLengths(board, {P, N}, options.tolerance, 0, amplitude, Corners::Round);
        for (const MatchResult::Net& net : matched.nets) result.bumps += net.bumps;
        lengthP = core::netLength(board, P);
        lengthN = core::netLength(board, N);
    }
    if (!board.zones.empty()) core::fillZones(board);
    result.done = true;
    result.positiveMm = lengthP / 1e6;
    result.negativeMm = lengthN / 1e6;
    result.skewMm = std::abs(lengthP - lengthN) / 1e6;
    return result;
}

}   // namespace ctrlboard::route
