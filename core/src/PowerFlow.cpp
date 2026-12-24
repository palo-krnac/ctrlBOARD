#include "ctrlboard/core/PowerFlow.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numeric>
#include <set>

#include "ctrlboard/core/Calc.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kNone = std::numeric_limits<float>::quiet_NaN();

// Ohm millimetres of copper at a temperature.
double resistivity(double celsius) { return 1.724e-5 * (1 + 0.00393 * (celsius - 20)); }

// ---- equations -------------------------------------------------------------------------------
// Conductances between numbered nodes, some held at a value, currents into the others. The matrix is symmetric and
// positive: conjugate gradients with an incomplete Cholesky factor.
class Network {
public:
    explicit Network(std::size_t nodes) : m_nodes(nodes), m_ground(nodes, 0.0), m_into(nodes, 0.0) {}
    void link(int a, int b, double conductance) {
        if (a != b && conductance > 0) m_links.push_back({std::min(a, b), std::max(a, b), conductance});
    }
    // To a place outside held at 0, and a current into the node.
    void toGround(int node, double conductance) { m_ground[static_cast<std::size_t>(node)] += conductance; }
    void into(int node, double current) { m_into[static_cast<std::size_t>(node)] += current; }
    // `start` has a first guess; false when it does not settle.
    bool solve(std::vector<double>& x) {
        const std::size_t n = m_nodes;
        // Upper rows: each link once, at its lower number.
        std::sort(m_links.begin(), m_links.end(), [](const Link& a, const Link& b) { return a.a != b.a ? a.a < b.a : a.b < b.b; });
        std::vector<std::size_t> start(n + 1, 0);
        std::vector<int> column;
        std::vector<double> value, diagonal = m_ground;
        column.reserve(m_links.size());
        value.reserve(m_links.size());
        std::size_t row = 0;
        for (const Link& link : m_links) {
            while (row <= static_cast<std::size_t>(link.a)) start[row++] = column.size();
            diagonal[static_cast<std::size_t>(link.a)] += link.g;
            diagonal[static_cast<std::size_t>(link.b)] += link.g;
            if (column.size() > start[static_cast<std::size_t>(link.a)] && column.back() == link.b) {
                value.back() -= link.g;
            } else {
                column.push_back(link.b);
                value.push_back(-link.g);
            }
        }
        while (row <= n) start[row++] = column.size();
        for (double& d : diagonal) if (d <= 0) d = 1;   // a node nothing leads to
        // Incomplete Cholesky, U^T D U on the pattern of the matrix.
        std::vector<double> factor = value, pivot = diagonal;
        std::vector<int> where(n, -1);
        for (std::size_t i = 0; i < n; ++i) {
            if (pivot[i] <= 1e-12 * diagonal[i]) pivot[i] = diagonal[i];
            for (std::size_t k = start[i]; k < start[i + 1]; ++k) {
                const std::size_t j = static_cast<std::size_t>(column[k]);
                const double ratio = factor[k] / pivot[i];
                pivot[j] -= ratio * factor[k];
                // The other entries of row i meet row j where the pattern has them.
                if (k + 1 < start[i + 1]) {
                    for (std::size_t m = start[j]; m < start[j + 1]; ++m) where[static_cast<std::size_t>(column[m])] = static_cast<int>(m);
                    for (std::size_t m = k + 1; m < start[i + 1]; ++m) {
                        const int to = where[static_cast<std::size_t>(column[m])];
                        if (to >= 0) factor[static_cast<std::size_t>(to)] -= ratio * factor[m];
                    }
                    for (std::size_t m = start[j]; m < start[j + 1]; ++m) where[static_cast<std::size_t>(column[m])] = -1;
                }
            }
        }
        const auto times = [&](const std::vector<double>& v, std::vector<double>& out) {
            for (std::size_t i = 0; i < n; ++i) out[i] = diagonal[i] * v[i];
            for (std::size_t i = 0; i < n; ++i) {
                double sum = 0;
                for (std::size_t k = start[i]; k < start[i + 1]; ++k) {
                    const std::size_t j = static_cast<std::size_t>(column[k]);
                    sum += value[k] * v[j];
                    out[j] += value[k] * v[i];
                }
                out[i] += sum;
            }
        };
        const auto precondition = [&](const std::vector<double>& r, std::vector<double>& z) {
            z = r;
            for (std::size_t i = 0; i < n; ++i) {
                const double scaled = z[i] / pivot[i];
                for (std::size_t k = start[i]; k < start[i + 1]; ++k) z[static_cast<std::size_t>(column[k])] -= factor[k] * scaled;
            }
            for (std::size_t i = n; i-- > 0;) {
                double sum = z[i];
                for (std::size_t k = start[i]; k < start[i + 1]; ++k) sum -= factor[k] * z[static_cast<std::size_t>(column[k])];
                z[i] = sum / pivot[i];
            }
        };
        if (x.size() != n) x.assign(n, 0.0);
        std::vector<double> r(n), z(n), p(n), q(n);
        times(x, q);
        double whole = 0;
        for (std::size_t i = 0; i < n; ++i) r[i] = m_into[i] - q[i], whole += m_into[i] * m_into[i];
        if (whole == 0) {
            std::fill(x.begin(), x.end(), 0.0);
            return true;
        }
        precondition(r, z);
        p = z;
        double rz = std::inner_product(r.begin(), r.end(), z.begin(), 0.0);
        for (int step = 0; step < 20'000; ++step) {
            double left = 0;
            for (double v : r) left += v * v;
            if (left <= 1e-18 * whole) return true;
            times(p, q);
            const double pq = std::inner_product(p.begin(), p.end(), q.begin(), 0.0);
            if (!(pq > 0)) return left <= 1e-10 * whole;
            const double alpha = rz / pq;
            for (std::size_t i = 0; i < n; ++i) x[i] += alpha * p[i], r[i] -= alpha * q[i];
            precondition(r, z);
            const double next = std::inner_product(r.begin(), r.end(), z.begin(), 0.0);
            const double beta = next / rz;
            rz = next;
            for (std::size_t i = 0; i < n; ++i) p[i] = z[i] + beta * p[i];
        }
        return false;
    }

private:
    struct Link {
        int a, b;
        double g;
    };
    std::size_t m_nodes;
    std::vector<Link> m_links;
    std::vector<double> m_ground, m_into;
};

// ---- copper on a grid -----------------------------------------------------------------------------
// Every square is cut into 8 by 8 points, a bit each: 1 where there is copper.
struct Raster {
    static constexpr int kFine = 8;
    double x0 = 0, y0 = 0, cell = 1;   // nm
    int columns = 0, rows = 0;
    std::vector<std::uint64_t> bits;

    void reset(double x, double y, double size, int c, int r) {
        x0 = x, y0 = y, cell = size, columns = c, rows = r;
        bits.assign(static_cast<std::size_t>(c) * static_cast<std::size_t>(r), 0);
    }
    std::size_t index(int column, int row) const { return static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column); }
    Vec2 middle(int column, int row) const { return {x0 + (column + 0.5) * cell, y0 + (row + 0.5) * cell}; }
    double fine() const { return cell / kFine; }
    // The points from `from` to `to` along one fine line.
    void run(int line, double from, double to) {
        if (line < 0 || line >= rows * kFine) return;
        const int first = std::max(0, static_cast<int>(std::ceil((from - x0) / fine() - 0.5)));
        const int last = std::min(columns * kFine - 1, static_cast<int>(std::floor((to - x0) / fine() - 0.5)));
        const int row = line / kFine, sub = line % kFine;
        for (int k = first; k <= last; ++k) bits[index(k / kFine, row)] |= std::uint64_t{1} << (sub * kFine + k % kFine);
    }
    double lineY(int line) const { return y0 + (line + 0.5) * fine(); }
    std::pair<int, int> lines(double low, double high) const {
        return {std::max(0, static_cast<int>(std::floor((low - y0) / fine()))), std::min(rows * kFine - 1, static_cast<int>(std::ceil((high - y0) / fine())))};
    }
    // Closed rings, filled where an odd number of them lies around.
    void rings(const std::vector<std::vector<Point>>& all) {
        double low = 1e300, high = -1e300;
        for (const auto& ring : all) for (Point p : ring) low = std::min(low, static_cast<double>(p.y)), high = std::max(high, static_cast<double>(p.y));
        if (low > high) return;
        const auto [first, last] = lines(low, high);
        std::vector<std::vector<double>> crossings(static_cast<std::size_t>(std::max(0, last - first + 1)));
        for (const auto& ring : all) {
            for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
                Vec2 a = toVec(ring[j]), b = toVec(ring[i]);
                if (a.y == b.y) continue;
                if (a.y > b.y) std::swap(a, b);
                const auto [from, to] = lines(a.y, b.y);
                for (int line = std::max(from, first); line <= std::min(to, last); ++line) {
                    const double y = lineY(line);
                    if (y < a.y || y >= b.y) continue;
                    crossings[static_cast<std::size_t>(line - first)].push_back(a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y));
                }
            }
        }
        for (std::size_t k = 0; k < crossings.size(); ++k) {
            std::sort(crossings[k].begin(), crossings[k].end());
            for (std::size_t m = 0; m + 1 < crossings[k].size(); m += 2) run(first + static_cast<int>(k), crossings[k][m], crossings[k][m + 1]);
        }
    }
    void shape(const Shape& s) {
        const Vec2 low = s.min(), high = s.max();
        const auto [first, last] = lines(low.y, high.y);
        const int from = std::max(0, static_cast<int>(std::floor((low.x - x0) / fine()))), to = std::min(columns * kFine - 1, static_cast<int>(std::ceil((high.x - x0) / fine())));
        for (int line = first; line <= last; ++line) {
            for (int k = from; k <= to; ++k) {
                if (distance({x0 + (k + 0.5) * fine(), lineY(line)}, s) <= 0) bits[index(k / kFine, line / kFine)] |= std::uint64_t{1} << ((line % kFine) * kFine + k % kFine);
            }
        }
    }
    bool copperAt(Vec2 p) const {
        const double fx = (p.x - x0) / fine(), fy = (p.y - y0) / fine();
        if (fx < 0 || fy < 0) return false;
        const int cx = static_cast<int>(fx), cy = static_cast<int>(fy);
        if (cx >= columns * kFine || cy >= rows * kFine) return false;
        return bits[index(cx / kFine, cy / kFine)] >> ((cy % kFine) * kFine + cx % kFine) & 1;
    }
    bool cellAt(Vec2 p, int& column, int& row) const {
        column = static_cast<int>(std::floor((p.x - x0) / cell)), row = static_cast<int>(std::floor((p.y - y0) / cell));
        return column >= 0 && row >= 0 && column < columns && row < rows;
    }
};

int ones(std::uint64_t v) {
    int count = 0;
    for (; v; v &= v - 1) ++count;
    return count;
}

// The share of the width between two neighbours that copper crosses whole, from the middle of one to the middle of
// the other: 0 to 1. `across` bits: the halves that face each other.
double passage(std::uint64_t left, std::uint64_t right, bool upwards) {
    int open = 0;
    for (int k = 0; k < 8; ++k) {
        bool whole = true;
        for (int m = 4; m < 8 && whole; ++m) {
            const int bitHere = upwards ? m * 8 + k : k * 8 + m, bitThere = upwards ? (m - 4) * 8 + k : k * 8 + m - 4;
            whole = (left >> bitHere & 1) && (right >> bitThere & 1);
        }
        open += whole;
    }
    return open / 8.0;
}

struct Sets {
    std::vector<int> parent;
    int make() {
        parent.push_back(static_cast<int>(parent.size()));
        return parent.back();
    }
    int find(int a) {
        while (parent[static_cast<std::size_t>(a)] != a) {
            parent[static_cast<std::size_t>(a)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(a)])];
            a = parent[static_cast<std::size_t>(a)];
        }
        return a;
    }
    void join(int a, int b) { parent[static_cast<std::size_t>(find(a))] = find(b); }
};

// The heights of the copper layers above the back of the board, mm, and their thicknesses.
struct Heights {
    std::vector<double> z, copper;
};
Heights heightsOf(const Board& board) {
    Heights result;
    double depth = 0;
    for (const Board::StackLayer& layer : stackupOf(board)) {
        const double thick = toMm(layer.thickness);
        if (layer.copper) result.z.push_back(depth + thick / 2), result.copper.push_back(thick);
        depth += thick;
    }
    while (static_cast<int>(result.z.size()) < board.copperLayers) result.z.push_back(depth), result.copper.push_back(0.035);
    return result;
}

double drillOf(const Board& board, const Via& via) { return toMm(via.drill > 0 ? via.drill : board.viaDrillOf(via.net)); }
Coord ringOf(const Board& board, const Via& via) { return via.diameter > 0 ? via.diameter : board.viaDiameterOf(via.net); }

// "U3" or "U3.7" ("U3.A.1" is pad A.1).
void placeOf(const Board& board, const std::string& at, int& footprint, std::string& pad) {
    pad.clear();
    footprint = board.findFootprint(at);
    if (footprint >= 0) return;
    const std::size_t dot = at.find('.');
    if (dot == std::string::npos) return;
    footprint = board.findFootprint(at.substr(0, dot));
    pad = at.substr(dot + 1);
}
std::string partOf(const Board& board, const std::string& at) {
    int footprint = -1;
    std::string pad;
    placeOf(board, at, footprint, pad);
    return footprint >= 0 ? board.footprints[static_cast<std::size_t>(footprint)].reference : at;
}

std::string figure(double value, int decimals) {
    char text[48];
    std::snprintf(text, sizeof text, "%.*f", decimals, value);
    return text;
}

}  // namespace

double NetFlow::lowest() const {
    double low = nominal;
    for (const Port& port : ports) low = std::min(low, port.volts);
    return low;
}
double NetFlow::highest() const {
    double high = nominal;
    for (const Port& port : ports) high = std::max(high, port.volts);
    return high;
}

NetFlow solveNet(const Board& board, const std::string& net, const std::vector<FlowPort>& ports, const FlowOptions& options) {
    NetFlow flow;
    flow.net = net;
    const int number = board.findNet(net);
    if (number <= 0) {
        for (const FlowPort& port : ports) flow.unknown.push_back(port.at);
        return flow;
    }
    const Heights heights = heightsOf(board);
    const int layers = std::max(1, board.copperLayers);
    const auto celsius = [&](Vec2 at, int layer) { return options.temperature ? options.temperature(at, layer) : 20.0; };

    // ---- the pours, layer by layer, as squares ----
    double area = 0;
    struct Bounds { double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300; };
    std::vector<Bounds> bounds(static_cast<std::size_t>(layers));
    const auto widen = [&](int layer, double x, double y, double r) {
        Bounds& b = bounds[static_cast<std::size_t>(layer)];
        b.x0 = std::min(b.x0, x - r), b.y0 = std::min(b.y0, y - r), b.x1 = std::max(b.x1, x + r), b.y1 = std::max(b.y1, y + r);
    };
    for (const Zone& zone : board.zones) {
        if (zone.net != number || zone.layer < 0 || zone.layer >= layers) continue;
        for (const auto& ring : zone.filled) for (Point p : ring) widen(zone.layer, static_cast<double>(p.x), static_cast<double>(p.y), 0);
        if (zone.filled.empty()) for (const auto& [a, b] : zone.fill) for (Point p : {a, b}) widen(zone.layer, static_cast<double>(p.x), static_cast<double>(p.y), static_cast<double>(zone.minWidth) / 2);
    }
    for (const Bounds& b : bounds) if (b.x1 > b.x0) area += (b.x1 - b.x0) * (b.y1 - b.y0);
    const double cell = std::clamp(std::sqrt(area / std::max(1000, options.mostCells)), 50'000.0, 2'000'000.0);
    std::vector<Raster> rasters(static_cast<std::size_t>(layers));
    std::vector<std::vector<int>> nodeOfCell(static_cast<std::size_t>(layers));
    Sets sets;
    for (int layer = 0; layer < layers; ++layer) {
        const Bounds& b = bounds[static_cast<std::size_t>(layer)];
        if (b.x1 <= b.x0) continue;
        Raster& raster = rasters[static_cast<std::size_t>(layer)];
        raster.reset(b.x0 - cell / 2, b.y0 - cell / 2, cell, static_cast<int>(std::ceil((b.x1 - b.x0) / cell)) + 1, static_cast<int>(std::ceil((b.y1 - b.y0) / cell)) + 1);
        for (const Zone& zone : board.zones) {
            if (zone.net != number || zone.layer != layer) continue;
            if (!zone.filled.empty()) raster.rings(zone.filled);
            else for (const auto& [from, to] : zone.fill) raster.shape(Shape::capsule(toVec(from), toVec(to), static_cast<double>(zone.minWidth) / 2));
        }
        std::vector<int>& nodes = nodeOfCell[static_cast<std::size_t>(layer)];
        nodes.assign(raster.bits.size(), -1);
        for (std::size_t i = 0; i < nodes.size(); ++i) if (raster.bits[i]) nodes[i] = sets.make();
    }
    // All squares with copper a shape touches are one with it.
    const auto pourUnder = [&](int layer, const Shape& shape, int node) {
        const Raster& raster = rasters[static_cast<std::size_t>(layer)];
        if (raster.bits.empty()) return;
        const Vec2 low = shape.min(), high = shape.max();
        const int c0 = std::max(0, static_cast<int>(std::floor((low.x - raster.x0) / cell))), c1 = std::min(raster.columns - 1, static_cast<int>(std::floor((high.x - raster.x0) / cell)));
        const int r0 = std::max(0, static_cast<int>(std::floor((low.y - raster.y0) / cell))), r1 = std::min(raster.rows - 1, static_cast<int>(std::floor((high.y - raster.y0) / cell)));
        for (int r = r0; r <= r1; ++r) {
            for (int c = c0; c <= c1; ++c) {
                const std::uint64_t bits = raster.bits[raster.index(c, r)];
                if (!bits) continue;
                // A point of its copper inside the shape.
                bool inside = false;
                for (int k = 0; k < 64 && !inside; ++k) {
                    if (bits >> k & 1) inside = distance({raster.x0 + c * cell + (k % 8 + 0.5) * raster.fine(), raster.y0 + r * cell + (k / 8 + 0.5) * raster.fine()}, shape) <= 0;
                }
                if (inside) sets.join(nodeOfCell[static_cast<std::size_t>(layer)][raster.index(c, r)], node);
            }
        }
    };

    // ---- pads and vias ----
    struct Spot {              // of copper that is one node on a layer
        Shape shape;
        int layer = 0, node = 0;
    };
    std::vector<Spot> spots;
    std::map<std::pair<int, int>, int> nodeOfPad;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        for (std::size_t p = 0; p < footprint.pads.size(); ++p) {
            const Pad& pad = footprint.pads[p];
            if (pad.net != number || pad.type == PadType::Mechanical) continue;
            const int node = sets.make(), only = padLayer(board, footprint, pad);
            nodeOfPad[{static_cast<int>(f), static_cast<int>(p)}] = node;
            // The solder and the pin fill the hole: one node on all layers.
            for (int layer = 0; layer < layers; ++layer) if (only < 0 || only == layer) spots.push_back({padShape(footprint, pad), layer, node});
        }
    }
    struct Barrel { int via, from, to; double ohms; Vec2 at; int layer; };
    std::vector<Barrel> barrels;
    for (std::size_t v = 0; v < board.vias.size(); ++v) {
        const Via& via = board.vias[v];
        if (via.net != number) continue;
        const double section = calc::viaArea(drillOf(board, via), options.platingMm);
        int before = -1;
        for (int layer = viaFirstLayer(board, via); layer <= viaLastLayer(board, via); ++layer) {
            const int node = sets.make();
            spots.push_back({Shape::circle(toVec(via.position), static_cast<double>(ringOf(board, via)) / 2), layer, node});
            if (before >= 0 && section > 0) {
                const double long_ = heights.z[static_cast<std::size_t>(layer)] - heights.z[static_cast<std::size_t>(layer - 1)];
                barrels.push_back({static_cast<int>(v), before, node, resistivity(celsius(toVec(via.position), layer)) * std::max(0.01, long_) / section, toVec(via.position), layer});
            }
            before = node;
        }
    }
    std::vector<std::vector<int>> spotsOn(static_cast<std::size_t>(layers));
    for (std::size_t i = 0; i < spots.size(); ++i) {
        pourUnder(spots[i].layer, spots[i].shape, spots[i].node);
        spotsOn[static_cast<std::size_t>(spots[i].layer)].push_back(static_cast<int>(i));
    }
    const auto apart = [](Vec2 low1, Vec2 high1, Vec2 low2, Vec2 high2) { return low1.x > high2.x || low2.x > high1.x || low1.y > high2.y || low2.y > high1.y; };
    for (const std::vector<int>& on : spotsOn) {
        // From left to right, so that only neighbours are compared.
        std::vector<int> order = on;
        std::sort(order.begin(), order.end(), [&](int a, int b) { return spots[static_cast<std::size_t>(a)].shape.min().x < spots[static_cast<std::size_t>(b)].shape.min().x; });
        for (std::size_t i = 0; i < order.size(); ++i) {
            const Spot& one = spots[static_cast<std::size_t>(order[i])];
            for (std::size_t j = i + 1; j < order.size(); ++j) {
                const Spot& two = spots[static_cast<std::size_t>(order[j])];
                if (two.shape.min().x > one.shape.max().x) break;
                if (one.node != two.node && distance(one.shape, two.shape) <= 0) sets.join(one.node, two.node);
            }
        }
    }

    // ---- tracks ----
    struct Way {
        int track = 0, layer = 0;
        double width = 0;               // nm
        std::vector<Vec2> points;
        std::vector<double> from;       // the length up to each point
        Vec2 low, high;
        int nodeA = 0, nodeB = 0;
        double length() const { return from.back(); }
        Vec2 at(double s) const {
            std::size_t i = 1;
            while (i + 1 < points.size() && from[i] < s) ++i;
            const double piece = from[i] - from[i - 1], share = piece > 0 ? std::clamp((s - from[i - 1]) / piece, 0.0, 1.0) : 0;
            return {points[i - 1].x + (points[i].x - points[i - 1].x) * share, points[i - 1].y + (points[i].y - points[i - 1].y) * share};
        }
        // The nearest place on it: how far, and at what length.
        double nearest(Vec2 p, double& s) const {
            double best = 1e300;
            for (std::size_t i = 1; i < points.size(); ++i) {
                const Vec2 a = points[i - 1], b = points[i], d{b.x - a.x, b.y - a.y};
                const double square = d.x * d.x + d.y * d.y;
                const double share = square > 0 ? std::clamp(((p.x - a.x) * d.x + (p.y - a.y) * d.y) / square, 0.0, 1.0) : 0;
                const double gap = std::hypot(p.x - a.x - d.x * share, p.y - a.y - d.y * share);
                if (gap < best) best = gap, s = from[i - 1] + share * (from[i] - from[i - 1]);
            }
            return best;
        }
    };
    std::vector<Way> ways;
    for (std::size_t t = 0; t < board.tracks.size(); ++t) {
        const Track& track = board.tracks[t];
        if (track.net != number || track.layer < 0 || track.layer >= layers) continue;
        Way way;
        way.track = static_cast<int>(t), way.layer = track.layer, way.width = static_cast<double>(std::max<Coord>(track.width, 1000));
        const double r = way.width / 2;
        way.low = {1e300, 1e300}, way.high = {-1e300, -1e300};
        for (Point p : trackPoints(track)) {
            const Vec2 v = toVec(p);
            way.from.push_back(way.points.empty() ? 0 : way.from.back() + std::hypot(v.x - way.points.back().x, v.y - way.points.back().y));
            way.points.push_back(v);
            way.low = {std::min(way.low.x, v.x - r), std::min(way.low.y, v.y - r)}, way.high = {std::max(way.high.x, v.x + r), std::max(way.high.y, v.y + r)};
        }
        if (way.points.size() < 2) continue;
        way.nodeA = sets.make(), way.nodeB = sets.make();
        ways.push_back(way);
    }
    struct Contact {
        double s0 = 0, s1 = 0;
        int start = 0, end = 0;
        bool pour = false;
    };
    std::vector<std::vector<Contact>> contacts(ways.size());
    std::vector<int> order(ways.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return ways[static_cast<std::size_t>(a)].low.x < ways[static_cast<std::size_t>(b)].low.x; });
    for (std::size_t w = 0; w < ways.size(); ++w) {
        Way& way = ways[w];
        contacts[w].push_back({0, 0, way.nodeA, way.nodeA, false});
        contacts[w].push_back({way.length(), way.length(), way.nodeB, way.nodeB, false});
        const double step = std::max({way.width / 6, 20'000.0, way.length() / 4000});
        const int steps = std::max(1, static_cast<int>(std::ceil(way.length() / step)));
        for (int index : spotsOn[static_cast<std::size_t>(way.layer)]) {
            const Spot& spot = spots[static_cast<std::size_t>(index)];
            if (apart(way.low, way.high, spot.shape.min(), spot.shape.max())) continue;
            // Where the middle line runs over it; else the nearest place when its edge touches.
            double first = -1, last = -1, nearest = 1e300, at = 0;
            for (int k = 0; k <= steps; ++k) {
                const double s = way.length() * k / steps, gap = distance(way.at(s), spot.shape);
                if (gap <= 0) {
                    if (first < 0) first = s;
                    last = s;
                }
                if (gap < nearest) nearest = gap, at = s;
            }
            if (first >= 0) contacts[w].push_back({first, last, spot.node, spot.node, false});
            else if (nearest < way.width / 2) contacts[w].push_back({at, at, spot.node, spot.node, false});
        }
        // Over the pour of its own net the current goes by the pour.
        const Raster& raster = rasters[static_cast<std::size_t>(way.layer)];
        if (!raster.bits.empty()) {
            const std::vector<int>& nodes = nodeOfCell[static_cast<std::size_t>(way.layer)];
            double began = -1, before = 0;
            const auto close = [&] {
                if (began < 0) return;
                Contact contact{began, before, sets.make(), sets.make(), true};
                pourUnder(way.layer, Shape::circle(way.at(began), way.width / 2), contact.start);
                pourUnder(way.layer, Shape::circle(way.at(before), way.width / 2), contact.end);
                int c = 0, r = 0;
                for (const auto& [s, node] : {std::pair{began, contact.start}, std::pair{before, contact.end}}) {
                    if (raster.cellAt(way.at(s), c, r) && nodes[raster.index(c, r)] >= 0) sets.join(nodes[raster.index(c, r)], node);
                }
                contacts[w].push_back(contact);
                began = -1;
            };
            for (int k = 0; k <= steps; ++k) {
                const double s = way.length() * k / steps;
                if (raster.copperAt(way.at(s))) {
                    if (began < 0) began = s;
                    before = s;
                } else {
                    close();
                }
            }
            close();
        }
    }
    // Tracks that meet: an end on the other one, or a crossing.
    for (std::size_t i = 0; i < order.size(); ++i) {
        for (std::size_t j = i + 1; j < order.size(); ++j) {
            const std::size_t one = static_cast<std::size_t>(order[i]), two = static_cast<std::size_t>(order[j]);
            const Way &a = ways[one], &b = ways[two];
            if (b.low.x > a.high.x) break;
            if (a.layer != b.layer || apart(a.low, a.high, b.low, b.high)) continue;
            bool met = false;
            const auto endOn = [&](const Way& on, std::size_t index, Vec2 end, int node, double reach) {
                double s = 0;
                if (on.nearest(end, s) >= reach) return;
                contacts[index].push_back({s, s, node, node, false});
                met = true;
            };
            const double reach = std::max(a.width, b.width) / 2;
            endOn(a, one, b.points.front(), b.nodeA, reach), endOn(a, one, b.points.back(), b.nodeB, reach);
            endOn(b, two, a.points.front(), a.nodeA, reach), endOn(b, two, a.points.back(), a.nodeB, reach);
            if (met) continue;
            for (std::size_t p = 1; p < a.points.size() && !met; ++p) {
                for (std::size_t q = 1; q < b.points.size() && !met; ++q) {
                    const Vec2 u{a.points[p].x - a.points[p - 1].x, a.points[p].y - a.points[p - 1].y}, v{b.points[q].x - b.points[q - 1].x, b.points[q].y - b.points[q - 1].y};
                    const double cross = u.x * v.y - u.y * v.x;
                    if (cross == 0) continue;
                    const Vec2 d{b.points[q - 1].x - a.points[p - 1].x, b.points[q - 1].y - a.points[p - 1].y};
                    const double s = (d.x * v.y - d.y * v.x) / cross, t = (d.x * u.y - d.y * u.x) / cross;
                    if (s < 0 || s > 1 || t < 0 || t > 1) continue;
                    const int node = sets.make();
                    const double sa = a.from[p - 1] + s * (a.from[p] - a.from[p - 1]), sb = b.from[q - 1] + t * (b.from[q] - b.from[q - 1]);
                    contacts[one].push_back({sa, sa, node, node, false});
                    contacts[two].push_back({sb, sb, node, node, false});
                    met = true;
                }
            }
        }
    }
    struct Stretch { std::size_t way; double s0, s1; int a, b; double ohms; };
    std::vector<Stretch> stretches;
    for (std::size_t w = 0; w < ways.size(); ++w) {
        const Way& way = ways[w];
        std::vector<Contact>& all = contacts[w];
        std::stable_sort(all.begin(), all.end(), [](const Contact& a, const Contact& b) { return a.s0 < b.s0; });
        const Raster& raster = rasters[static_cast<std::size_t>(way.layer)];
        double reached = all.front().s1;
        int node = all.front().end;
        bool pour = all.front().pour;
        for (std::size_t i = 1; i < all.size(); ++i) {
            const Contact& next = all[i];
            if (next.s0 <= reached + 1000) {
                // They overlap. In the pour the other one hangs on the square it lies on; else both are one.
                if (pour != next.pour) {
                    const Contact& hard = next;
                    int c = 0, r = 0;
                    if (pour && raster.cellAt(way.at(hard.s0), c, r)) {
                        const int square = nodeOfCell[static_cast<std::size_t>(way.layer)][raster.index(c, r)];
                        if (square >= 0) sets.join(square, hard.start);
                    } else if (!pour) {
                        sets.join(node, next.start);
                    }
                } else {
                    sets.join(node, next.start);
                }
            } else {
                const double thick = heights.copper[static_cast<std::size_t>(way.layer)];
                const double ohms = resistivity(celsius(way.at((reached + next.s0) / 2), way.layer)) * toMm(next.s0 - reached) / (toMm(way.width) * thick);
                stretches.push_back({w, reached, next.s0, node, next.start, ohms});
            }
            if (next.s1 >= reached) reached = next.s1, node = next.end, pour = next.pour;
        }
    }

    // ---- ports: the pads of a part on the net are joined inside it ----
    std::vector<int> portNode(ports.size(), -1);
    for (std::size_t i = 0; i < ports.size(); ++i) {
        int footprint = -1;
        std::string name;
        placeOf(board, ports[i].at, footprint, name);
        // By the reference, not the footprint: test points and the like may share one.
        const std::string reference = footprint >= 0 ? board.footprints[static_cast<std::size_t>(footprint)].reference : std::string();
        for (const auto& [where, node] : nodeOfPad) {
            const Footprint& part = board.footprints[static_cast<std::size_t>(where.first)];
            if (footprint < 0 || part.reference != reference || (!name.empty() && part.pads[static_cast<std::size_t>(where.second)].name != name)) continue;
            if (portNode[i] < 0) portNode[i] = node;
            else sets.join(portNode[i], node);
        }
        if (portNode[i] < 0) flow.unknown.push_back(ports[i].at);
    }

    // ---- the squares of the pours as conductances ----
    struct Face { int layer; int a, b; double g; std::size_t cellA; bool up; double share; };
    std::vector<Face> faces;
    for (int layer = 0; layer < layers; ++layer) {
        const Raster& raster = rasters[static_cast<std::size_t>(layer)];
        if (raster.bits.empty()) continue;
        const double thick = heights.copper[static_cast<std::size_t>(layer)];
        const std::vector<int>& nodes = nodeOfCell[static_cast<std::size_t>(layer)];
        for (int r = 0; r < raster.rows; ++r) {
            for (int c = 0; c < raster.columns; ++c) {
                const std::size_t here = raster.index(c, r);
                if (nodes[here] < 0) continue;
                for (const bool up : {false, true}) {
                    if (up ? r + 1 >= raster.rows : c + 1 >= raster.columns) continue;
                    const std::size_t there = up ? raster.index(c, r + 1) : raster.index(c + 1, r);
                    if (nodes[there] < 0) continue;
                    const double share = passage(raster.bits[here], raster.bits[there], up);
                    if (share > 0) faces.push_back({layer, nodes[here], nodes[there], share * thick / resistivity(celsius(raster.middle(c, r), layer)), here, up, share});
                }
            }
        }
    }

    // ---- what hangs together with a source ----
    const std::size_t made = sets.parent.size();
    Sets joined = sets;
    for (const Face& face : faces) joined.join(face.a, face.b);
    for (const Stretch& stretch : stretches) joined.join(stretch.a, stretch.b);
    for (const Barrel& barrel : barrels) joined.join(barrel.from, barrel.to);
    std::set<int> fed;
    for (std::size_t i = 0; i < ports.size(); ++i) if (ports[i].fixed && portNode[i] >= 0) fed.insert(joined.find(portNode[i]));
    std::vector<int> numbered(made, -1);
    std::map<int, double> held;
    for (std::size_t i = 0; i < ports.size(); ++i) if (ports[i].fixed && portNode[i] >= 0) held[sets.find(portNode[i])] = ports[i].volts, flow.nominal = ports[i].volts;
    int count = 0;
    for (std::size_t k = 0; k < made; ++k) {
        const int root = sets.find(static_cast<int>(k));
        if (root != static_cast<int>(k) || held.count(root) || !fed.count(joined.find(root))) continue;
        numbered[k] = count++;
    }
    // Held nodes are taken into the right side: links to them go to "ground" and a current in.
    Network network(static_cast<std::size_t>(count));
    const auto link = [&](int a, int b, double g) {
        a = sets.find(a), b = sets.find(b);
        if (a == b || !(g > 0)) return;
        const auto heldA = held.find(a), heldB = held.find(b);
        const int na = numbered[static_cast<std::size_t>(a)], nb = numbered[static_cast<std::size_t>(b)];
        if (heldA != held.end() && heldB != held.end()) return;
        if (heldA != held.end() || heldB != held.end()) {
            const int free = heldA != held.end() ? nb : na;
            const double volts = heldA != held.end() ? heldA->second : heldB->second;
            if (free >= 0) network.toGround(free, g), network.into(free, g * (volts - flow.nominal));
        } else if (na >= 0 && nb >= 0) {
            network.link(na, nb, g);
        }
    };
    for (const Face& face : faces) link(face.a, face.b, face.g);
    for (const Stretch& stretch : stretches) link(stretch.a, stretch.b, 1 / stretch.ohms);
    for (const Barrel& barrel : barrels) link(barrel.from, barrel.to, 1 / barrel.ohms);
    std::map<int, double> drawn;   // of held nodes: a load on the source itself
    for (std::size_t i = 0; i < ports.size(); ++i) {
        if (ports[i].fixed || portNode[i] < 0) continue;
        const int root = sets.find(portNode[i]);
        if (held.count(root)) drawn[root] += ports[i].amperes;
        else if (numbered[static_cast<std::size_t>(root)] >= 0) network.into(numbered[static_cast<std::size_t>(root)], -ports[i].amperes);
        else flow.unreached.push_back(ports[i].at);
    }
    std::vector<double> x;
    network.solve(x);   // relative to the nominal voltage, so that small drops keep their figures
    const auto volts = [&](int node) {
        const int root = sets.find(node);
        if (const auto it = held.find(root); it != held.end()) return it->second;
        const int at = numbered[static_cast<std::size_t>(root)];
        return at < 0 ? std::numeric_limits<double>::quiet_NaN() : flow.nominal + x[static_cast<std::size_t>(at)];
    };

    // ---- what came out ----
    std::map<int, double> given;   // by held nodes into the copper
    const auto current = [&](int a, int b, double g) {
        const double va = volts(a), vb = volts(b);
        if (!(va == va) || !(vb == vb)) return 0.0;
        const double i = (va - vb) * g;
        if (held.count(sets.find(a))) given[sets.find(a)] += i;
        if (held.count(sets.find(b))) given[sets.find(b)] -= i;
        return i;
    };
    std::vector<std::vector<std::array<double, 4>>> through(static_cast<std::size_t>(layers));   // left, right, down, up
    for (int layer = 0; layer < layers; ++layer) through[static_cast<std::size_t>(layer)].assign(nodeOfCell[static_cast<std::size_t>(layer)].size(), {0, 0, 0, 0});
    for (const Face& face : faces) {
        const double i = current(face.a, face.b, face.g);
        const std::size_t l = static_cast<std::size_t>(face.layer);
        const std::size_t there = face.up ? face.cellA + static_cast<std::size_t>(rasters[l].columns) : face.cellA + 1;
        through[l][face.cellA][face.up ? 3 : 1] = i / face.share;
        through[l][there][face.up ? 2 : 0] = i / face.share;
        const double watts = i * i / face.g;
        flow.watts += watts;
        if (watts > 1e-9) flow.warmth.push_back({rasters[l].middle(static_cast<int>(face.cellA % static_cast<std::size_t>(rasters[l].columns)), static_cast<int>(face.cellA / static_cast<std::size_t>(rasters[l].columns))), face.layer, watts});
    }
    for (int layer = 0; layer < layers; ++layer) {
        const Raster& raster = rasters[static_cast<std::size_t>(layer)];
        if (raster.bits.empty()) continue;
        NetFlow::Sheet sheet;
        sheet.layer = layer;
        sheet.corner = {toCoord(raster.x0), toCoord(raster.y0)};
        sheet.cell = cell, sheet.columns = raster.columns, sheet.rows = raster.rows;
        sheet.volts.assign(raster.bits.size(), kNone);
        sheet.density.assign(raster.bits.size(), kNone);
        const double section = toMm(cell) * heights.copper[static_cast<std::size_t>(layer)];
        for (std::size_t i = 0; i < raster.bits.size(); ++i) {
            const int node = nodeOfCell[static_cast<std::size_t>(layer)][i];
            if (node < 0) continue;
            const double v = volts(node);
            if (!(v == v)) continue;
            sheet.volts[i] = static_cast<float>(v);
            const std::array<double, 4>& t = through[static_cast<std::size_t>(layer)][i];
            const auto mean = [](double a, double b) { return a != 0 && b != 0 ? (a + b) / 2 : a + b; };
            sheet.density[i] = static_cast<float>(std::hypot(mean(t[0], t[1]), mean(t[2], t[3])) / section);
        }
        flow.sheets.push_back(std::move(sheet));
    }
    for (const Stretch& stretch : stretches) {
        const double i = current(stretch.a, stretch.b, 1 / stretch.ohms);
        const Way& way = ways[stretch.way];
        NetFlow::Piece piece;
        piece.track = way.track;
        const Vec2 a = way.at(stretch.s0), b = way.at(stretch.s1);
        piece.a = {toCoord(a.x), toCoord(a.y)}, piece.b = {toCoord(b.x), toCoord(b.y)};
        piece.points.push_back(piece.a);
        for (std::size_t k = 1; k + 1 < way.points.size(); ++k) if (way.from[k] > stretch.s0 && way.from[k] < stretch.s1) piece.points.push_back({toCoord(way.points[k].x), toCoord(way.points[k].y)});
        piece.points.push_back(piece.b);
        piece.fromVolts = volts(stretch.a), piece.toVolts = volts(stretch.b);
        if (!(piece.fromVolts == piece.fromVolts)) continue;
        piece.amperes = std::abs(i);
        const double thick = heights.copper[static_cast<std::size_t>(way.layer)], wide = toMm(way.width);
        piece.density = piece.amperes / (wide * thick);
        const double most = calc::trackCurrent(wide, 1, thick, way.layer == 0 || way.layer == layers - 1);   // with one kelvin
        piece.rise = most > 0 ? std::pow(piece.amperes / most, 1 / 0.44) : 0;
        flow.pieces.push_back(piece);
        const double watts = i * i * stretch.ohms;
        flow.watts += watts;
        // Along the piece, a millimetre at a time.
        const int parts = std::clamp(static_cast<int>(toMm(stretch.s1 - stretch.s0)), 1, 200);
        for (int k = 0; k < parts && watts > 1e-9; ++k) flow.warmth.push_back({way.at(stretch.s0 + (stretch.s1 - stretch.s0) * (k + 0.5) / parts), way.layer, watts / parts});
    }
    std::map<int, NetFlow::Hole> holes;
    for (const Barrel& barrel : barrels) {
        const double i = std::abs(current(barrel.from, barrel.to, 1 / barrel.ohms));
        NetFlow::Hole& hole = holes[barrel.via];
        hole.via = barrel.via;
        hole.amperes = std::max(hole.amperes, i);
        const double watts = i * i * barrel.ohms;
        flow.watts += watts;
        if (watts > 1e-9) flow.warmth.push_back({barrel.at, barrel.layer, watts});
    }
    for (auto& [index, hole] : holes) {
        const double most = calc::viaCurrent(drillOf(board, board.vias[static_cast<std::size_t>(index)]), options.platingMm, 1);
        hole.rise = most > 0 ? std::pow(hole.amperes / most, 1 / 0.44) : 0;
        flow.vias.push_back(hole);
    }
    for (std::size_t i = 0; i < ports.size(); ++i) {
        if (portNode[i] < 0) continue;
        const double v = volts(portNode[i]);
        if (!(v == v)) continue;
        double amperes = ports[i].amperes;
        if (ports[i].fixed) {
            const int root = sets.find(portNode[i]);
            amperes = -(given.count(root) ? given[root] : 0) - (drawn.count(root) ? drawn[root] : 0);
        }
        flow.ports.push_back({ports[i].at, v, amperes});
    }
    for (const auto& [where, node] : nodeOfPad) {
        const double v = volts(node);
        if (v == v) flow.pads.push_back({where.first, where.second, v, 0});
    }
    return flow;
}

// ---- heat ------------------------------------------------------------------------------------------

double BoardHeat::celsiusAt(Vec2 place, int layer) const {
    if (columns <= 0 || rows <= 0 || layers <= 0) return 20;
    const int c = std::clamp(static_cast<int>(std::floor((place.x - static_cast<double>(corner.x)) / cell)), 0, columns - 1);
    const int r = std::clamp(static_cast<int>(std::floor((place.y - static_cast<double>(corner.y)) / cell)), 0, rows - 1);
    layer = std::clamp(layer, 0, layers - 1);
    if (const float here = at(c, r, layer); here == here) return here;
    double best = 1e300, found = 20;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            const float value = at(x, y, layer);
            const double away = std::hypot(x - c, y - r);
            if (value == value && away < best) best = away, found = value;
        }
    }
    return found;
}

BoardHeat solveHeat(const Board& board, const std::vector<HeatSource>& sources, const BoardCooling& cooling, double platingMm, const std::vector<HeatBody>& bodies) {
    BoardHeat heat;
    if (board.outline.size() < 3) return heat;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (Point p : board.outline) {
        x0 = std::min(x0, static_cast<double>(p.x)), y0 = std::min(y0, static_cast<double>(p.y));
        x1 = std::max(x1, static_cast<double>(p.x)), y1 = std::max(y1, static_cast<double>(p.y));
    }
    const Heights heights = heightsOf(board);
    const int coppers = std::max(1, board.copperLayers), planes = std::max(2, coppers);
    // A board with copper on one side has its bare other side as a plane too.
    std::vector<double> z = heights.z;
    if (coppers == 1) z.push_back(z[0] + std::max(0.1, toMm(board.thickness)));
    heat.cell = std::max({500'000.0, std::sqrt((x1 - x0) * (y1 - y0) / 12'000), std::max(x1 - x0, y1 - y0) / 400});
    heat.columns = std::max(1, static_cast<int>(std::ceil((x1 - x0) / heat.cell)));
    heat.rows = std::max(1, static_cast<int>(std::ceil((y1 - y0) / heat.cell)));
    heat.layers = coppers;
    heat.corner = {toCoord(x0), toCoord(y0)};
    const std::size_t squares = static_cast<std::size_t>(heat.columns) * static_cast<std::size_t>(heat.rows);

    // Which squares are board: by their share of it.
    Raster solid;
    solid.reset(x0, y0, heat.cell, heat.columns, heat.rows);
    solid.rings({board.outline});
    for (const auto& cutout : board.cutouts) {
        Raster gone;
        gone.reset(x0, y0, heat.cell, heat.columns, heat.rows);
        gone.rings({cutout});
        for (std::size_t i = 0; i < squares; ++i) solid.bits[i] &= ~gone.bits[i];
    }
    std::vector<int> number(squares, -1);
    int count = 0;
    for (std::size_t i = 0; i < squares; ++i) if (ones(solid.bits[i]) >= 8) number[i] = count++;
    if (count == 0) return heat;

    std::vector<Raster> copper(static_cast<std::size_t>(coppers));
    for (Raster& raster : copper) raster.reset(x0, y0, heat.cell, heat.columns, heat.rows);
    for (const CopperItem& item : collectCopper(board, false)) {
        for (int layer = 0; layer < coppers; ++layer) if (item.onLayer(layer)) copper[static_cast<std::size_t>(layer)].shape(item.shape);
    }
    for (const Zone& zone : board.zones) {
        if (zone.layer < 0 || zone.layer >= coppers) continue;
        if (!zone.filled.empty()) {
            // By itself first: rings of one pour over those of another would cancel each other.
            Raster one;
            one.reset(x0, y0, heat.cell, heat.columns, heat.rows);
            one.rings(zone.filled);
            for (std::size_t i = 0; i < squares; ++i) copper[static_cast<std::size_t>(zone.layer)].bits[i] |= one.bits[i];
        } else {
            for (const auto& [a, b] : zone.fill) copper[static_cast<std::size_t>(zone.layer)].shape(Shape::capsule(toVec(a), toVec(b), static_cast<double>(zone.minWidth) / 2));
        }
    }

    const double kCopper = 0.39, kAlong = 0.0008, kThrough = 0.0003;   // W/(mm K): copper, FR-4 along and through its glass
    const double side = toMm(heat.cell);
    const auto node = [&](std::size_t square, int plane) { return number[square] * planes + plane; };
    // What does not change with the temperature.
    struct Link { int a, b; double g; };
    std::vector<Link> links;
    std::vector<double> dielectric(static_cast<std::size_t>(planes), 0.0);   // the board that counts to a plane
    for (int plane = 0; plane + 1 < planes; ++plane) {
        const double between = std::max(0.02, z[static_cast<std::size_t>(plane + 1)] - z[static_cast<std::size_t>(plane)]);
        dielectric[static_cast<std::size_t>(plane)] += between / 2, dielectric[static_cast<std::size_t>(plane + 1)] += between / 2;
    }
    std::vector<double> plated(squares * static_cast<std::size_t>(planes), 0.0);   // mm2 of copper from a plane to the next
    const auto barrel = [&](Vec2 at, double drill, int first, int last) {
        int c = 0, r = 0;
        if (!solid.cellAt(at, c, r)) return;
        for (int plane = first; plane < last; ++plane) plated[solid.index(c, r) * static_cast<std::size_t>(planes) + static_cast<std::size_t>(plane)] += calc::viaArea(drill, platingMm);
    };
    for (const Via& via : board.vias) barrel(toVec(via.position), drillOf(board, via), viaFirstLayer(board, via), viaLastLayer(board, via));
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) if (pad.type == PadType::ThroughHole && pad.drill > 0) barrel(toVec(padPosition(footprint, pad)), toMm(pad.drill), 0, planes - 1);
    }
    for (int r = 0; r < heat.rows; ++r) {
        for (int c = 0; c < heat.columns; ++c) {
            const std::size_t here = solid.index(c, r);
            if (number[here] < 0) continue;
            for (int plane = 0; plane < planes; ++plane) {
                for (const bool up : {false, true}) {
                    if (up ? r + 1 >= heat.rows : c + 1 >= heat.columns) continue;
                    const std::size_t there = up ? solid.index(c, r + 1) : solid.index(c + 1, r);
                    if (number[there] < 0) continue;
                    double g = kAlong * dielectric[static_cast<std::size_t>(plane)] * passage(solid.bits[here], solid.bits[there], up);
                    if (plane < coppers) {
                        const Raster& raster = copper[static_cast<std::size_t>(plane)];
                        g += kCopper * heights.copper[static_cast<std::size_t>(plane)] * passage(raster.bits[here], raster.bits[there], up);
                    }
                    links.push_back({node(here, plane), node(there, plane), g});
                }
                if (plane + 1 < planes) {
                    const double between = std::max(0.02, z[static_cast<std::size_t>(plane + 1)] - z[static_cast<std::size_t>(plane)]);
                    const double g = (kThrough * side * side * ones(solid.bits[here]) / 64 + kCopper * plated[here * static_cast<std::size_t>(planes) + static_cast<std::size_t>(plane)]) / between;
                    links.push_back({node(here, plane), node(here, plane + 1), g});
                }
            }
        }
    }
    const std::size_t nodes = static_cast<std::size_t>(count * planes) + bodies.size();
    std::vector<double> into(nodes, 0.0);
    const auto squareAt = [&](Vec2 at) {
        const int c = std::clamp(static_cast<int>(std::floor((at.x - x0) / heat.cell)), 0, heat.columns - 1);
        const int r = std::clamp(static_cast<int>(std::floor((at.y - y0) / heat.cell)), 0, heat.rows - 1);
        std::size_t square = solid.index(c, r);
        if (number[square] >= 0) return square;
        double best = 1e300;
        for (int y = 0; y < heat.rows; ++y) for (int x = 0; x < heat.columns; ++x) {
            if (number[solid.index(x, y)] >= 0 && std::hypot(x - c, y - r) < best) best = std::hypot(x - c, y - r), square = solid.index(x, y);
        }
        return square;
    };
    for (const HeatSource& source : sources) {
        if (!(source.watts > 0)) continue;
        into[static_cast<std::size_t>(node(squareAt(source.at), std::clamp(source.layer, 0, planes - 1)))] += source.watts;
        heat.watts += source.watts;
    }
    for (std::size_t b = 0; b < bodies.size(); ++b) {
        const int body = count * planes + static_cast<int>(b);
        double joined = 0;
        for (const HeatBody::Foot& foot : bodies[b].feet) {
            links.push_back({node(squareAt(foot.at), std::clamp(foot.layer, 0, planes - 1)), body, foot.conductance});
            joined += foot.conductance;
        }
        if (joined <= 0) continue;
        into[static_cast<std::size_t>(body)] += bodies[b].watts;
        heat.watts += bodies[b].watts;
    }

    // Air: how much a square millimetre gives off depends on how warm it is, so it is worked out a few times.
    double edge = 0, whole = count * side * side;
    for (std::size_t i = 0, j = board.outline.size() - 1; i < board.outline.size(); j = i++) edge += std::hypot(toMm(board.outline[i].x - board.outline[j].x), toMm(board.outline[i].y - board.outline[j].y));
    const double free = std::max(0.005, whole / std::max(1.0, edge) / 1000), along = std::max(0.005, std::min(toMm(x1 - x0), toMm(y1 - y0)) / 1000);   // m
    const double ambient = cooling.ambient, kelvin = ambient + 273.15;
    const auto film = [&](double rise, bool top) {
        rise = std::max(rise, 0.5);
        const double hot = kelvin + rise;
        const double radiation = 0.9 * 5.67e-8 * (hot * hot + kelvin * kelvin) * (hot + kelvin);
        const double still = (top ? 1.32 : 0.59) * std::pow(rise / free, 0.25);
        const double blown = cooling.airSpeed > 0 ? 3.9 * std::sqrt(cooling.airSpeed / along) : 0;
        return (std::max(still, blown) + radiation) * 1e-6;   // W/(mm2 K)
    };
    std::vector<double> rise(nodes, 0.0);
    double mean = whole > 0 ? heat.watts / (whole * 2 * 1e-5) : 0;
    std::fill(rise.begin(), rise.end(), std::min(mean, 100.0));
    for (int round = 0; round < 12; ++round) {
        Network network(nodes);
        for (const Link& link : links) network.link(link.a, link.b, link.g);
        std::vector<double> before = rise;
        heat.toAir = 0;
        std::vector<double> gives(nodes, 0.0);
        for (std::size_t i = 0; i < squares; ++i) {
            if (number[i] < 0) continue;
            const double face = side * side * ones(solid.bits[i]) / 64;
            for (const int plane : {0, planes - 1}) {
                const int at = node(i, plane);
                gives[static_cast<std::size_t>(at)] = film(rise[static_cast<std::size_t>(at)], plane == 0) * face;
                network.toGround(at, gives[static_cast<std::size_t>(at)]);
            }
        }
        for (std::size_t i = 0; i < into.size(); ++i) if (into[i] > 0) network.into(static_cast<int>(i), into[i]);
        network.solve(rise);
        double moved = 0;
        for (std::size_t i = 0; i < rise.size(); ++i) heat.toAir += gives[i] * rise[i], moved = std::max(moved, std::abs(rise[i] - before[i]));
        if (moved < 0.02) break;
    }
    heat.celsius.assign(squares * static_cast<std::size_t>(coppers), kNone);
    heat.hottest = ambient;
    for (int layer = 0; layer < coppers; ++layer) {
        for (std::size_t i = 0; i < squares; ++i) {
            if (number[i] < 0) continue;
            const double t = ambient + rise[static_cast<std::size_t>(node(i, layer))];
            heat.celsius[static_cast<std::size_t>(layer) * squares + i] = static_cast<float>(t);
            if (t <= heat.hottest) continue;
            heat.hottest = t, heat.hottestLayer = layer;
            const Vec2 at = solid.middle(static_cast<int>(i % static_cast<std::size_t>(heat.columns)), static_cast<int>(i / static_cast<std::size_t>(heat.columns)));
            heat.hottestAt = {toCoord(at.x), toCoord(at.y)};
        }
    }
    return heat;
}

// ---- the whole board ------------------------------------------------------------------------------------

namespace {
// Whether a place has a pad on the net.
bool isOnNet(const Board& board, const std::string& at, const std::string& net) {
    int footprint = -1;
    std::string name;
    placeOf(board, at, footprint, name);
    const int number = board.findNet(net);
    if (footprint < 0 || number <= 0) return false;
    const std::string& reference = board.footprints[static_cast<std::size_t>(footprint)].reference;
    return std::any_of(board.footprints.begin(), board.footprints.end(), [&](const Footprint& part) {
        return part.reference == reference && std::any_of(part.pads.begin(), part.pads.end(), [&](const Pad& pad) { return pad.net == number && pad.type != PadType::Mechanical && (name.empty() || pad.name == name); });
    });
}
std::string lettersOf(const std::string& reference) {
    std::string letters;
    for (char c : reference) {
        if (!std::isalpha(static_cast<unsigned char>(c))) break;
        letters += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return letters;
}

// Who really gives the current of a rail and takes it back: the source itself when it is on the net back. The current of
// an inductor, a fuse or a diode comes from the part behind it: the regulator, the connector.
std::string giverOf(const Board& board, const PowerRail& rail, const std::string& source) {
    const std::string part = partOf(board, source);
    if (rail.returnNet.empty() || isOnNet(board, part, rail.returnNet)) return part;
    const int own = board.findNet(rail.net), index = board.findFootprint(part);
    if (index < 0) return part;
    std::set<int> behind;
    for (const Pad& pad : board.footprints[static_cast<std::size_t>(index)].pads) if (pad.net > 0 && pad.net != own) behind.insert(pad.net);
    const bool coil = lettersOf(part) == "L";
    std::string best;
    int bestRank = 100;
    for (const Footprint& other : board.footprints) {
        if (other.reference == part || !isOnNet(board, other.reference, rail.returnNet)) continue;
        if (std::none_of(other.pads.begin(), other.pads.end(), [&](const Pad& pad) { return behind.count(pad.net) > 0; })) continue;
        const std::string kind = lettersOf(other.reference);
        const bool chip = kind == "U" || kind == "IC" || kind == "VR" || kind == "Q" || kind == "PS", plug = kind == "J" || kind == "P" || kind == "X" || kind == "CN" || kind == "CON" || kind == "BT";
        const int rank = chip ? (coil ? 0 : 1) : plug ? (coil ? 1 : 0) : kind == "D" ? 2 : kind == "C" || kind == "R" ? 100 : 3;
        if (rank < bestRank) best = other.reference, bestRank = rank;
    }
    return best.empty() ? part : best;
}
}  // namespace

std::map<std::string, double> wattsByRails(const Board& board) {
    std::map<std::string, double> in, out;
    std::set<std::string> feeds;
    for (const PowerRail& rail : board.rails) {
        double all = 0;
        for (const PowerRail::Load& load : rail.loads) {
            if (!isOnNet(board, load.at, rail.net)) continue;   // a mistake, told as one
            in[partOf(board, load.at)] += rail.voltage * load.amperes;
            all += load.amperes;
        }
        for (const std::string& source : rail.sources) {
            const std::string part = giverOf(board, rail, source);
            feeds.insert(part);
            out[part] += rail.voltage * all / static_cast<double>(rail.sources.size());
        }
    }
    std::map<std::string, double> watts;
    for (const auto& [reference, taken] : in) {
        const std::string letters = lettersOf(reference);
        if (letters == "J" || letters == "P" || letters == "X" || letters == "CN" || letters == "CON" || letters == "TP") {
            if (!feeds.count(reference)) continue;   // what it feeds is elsewhere
        }
        const double kept = taken - (feeds.count(reference) ? out[reference] : 0);
        if (kept > 1e-9) watts[reference] = kept;
    }
    return watts;
}

double voltageOfName(const std::string& net) {
    // The last part of a path of sheets: "/power/+3V3".
    std::string name = net.substr(net.rfind('/') == std::string::npos ? 0 : net.rfind('/') + 1);
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (name == "VBUS" || name.rfind("VBUS_", 0) == 0 || name == "USB_VBUS") return 5;
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (!digit(name[i])) continue;
        if (i > 0 && (std::isalpha(static_cast<unsigned char>(name[i - 1])) || name[i - 1] == '-')) {
            // "GPIO5V": no voltage; "-5V": not a supply this sum knows.
            const std::string before = name.substr(0, i);
            if (before != "V" && before != "VCC" && before != "VDD" && before != "P" && before != "VIN" && before != "VOUT") {
                while (i < name.size() && digit(name[i])) ++i;
                continue;
            }
        }
        std::size_t j = i;
        double value = 0;
        while (j < name.size() && digit(name[j])) value = value * 10 + (name[j++] - '0');
        double share = 0.1;
        if (j < name.size() && name[j] == '.') {
            for (++j; j < name.size() && digit(name[j]); ++j, share /= 10) value += share * (name[j] - '0');
            if (j < name.size() && name[j] == 'V') return value;
            return 0;
        }
        if (j < name.size() && (name[j] == 'V' || name[j] == 'P')) {
            const bool point = name[j] == 'P';
            for (++j; j < name.size() && digit(name[j]); ++j, share /= 10) value += share * (name[j] - '0');
            if (point && !(j < name.size() && name[j] == 'V')) return 0;
            return value > 0 && value <= 1500 ? value : 0;
        }
        return 0;
    }
    return 0;
}

std::vector<PowerRail> guessRails(const Board& board) {
    std::vector<std::set<int>> on(board.nets.size());
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        for (const Pad& pad : board.footprints[f].pads) if (pad.net > 0 && pad.net < static_cast<int>(on.size()) && pad.type != PadType::Mechanical) on[static_cast<std::size_t>(pad.net)].insert(static_cast<int>(f));
    }
    // The ways back: nets called ground, the one with the most parts first.
    std::vector<int> grounds;
    const auto lastName = [&](std::size_t n) {
        const std::string& path = board.nets[n].name;
        std::string name = path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return name;
    };
    for (std::size_t n = 1; n < board.nets.size(); ++n) {
        const std::string name = lastName(n);
        if (!on[n].empty() && (name.find("GND") != std::string::npos || name == "VSS" || name == "0V")) grounds.push_back(static_cast<int>(n));
    }
    std::stable_sort(grounds.begin(), grounds.end(), [&](int a, int b) { return on[static_cast<std::size_t>(a)].size() > on[static_cast<std::size_t>(b)].size(); });
    const auto letters = [&](int f) {
        std::string result;
        for (char c : board.footprints[static_cast<std::size_t>(f)].reference) {
            if (!std::isalpha(static_cast<unsigned char>(c))) break;
            result += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return result;
    };
    std::map<int, double> supplies;
    for (std::size_t n = 1; n < board.nets.size(); ++n) {
        const double volts = voltageOfName(board.nets[n].name);
        // Signals named after a supply are none: its enable, its feedback, what measures it.
        const std::string name = lastName(n);
        const bool signal = std::any_of(name.begin(), name.end(), [](char c) { return c == ' '; }) ||
                            [&] {
                                for (const char* word : {"EN", "PG", "FB", "ADC", "MON", "SENSE", "MEAS", "PWM", "A", "OK", "FAULT"}) {
                                    const std::string w = word;
                                    if (name.rfind(w + "_", 0) == 0 || (name.size() > w.size() + 1 && name.compare(name.size() - w.size() - 1, w.size() + 1, "_" + w) == 0)) return true;
                                }
                                return false;
                            }();
        if (volts > 0 && !signal && on[n].size() >= 2) supplies[static_cast<int>(n)] = volts;
    }
    std::vector<PowerRail> rails;
    for (const auto& [net, volts] : supplies) {
        const std::string& name = board.nets[static_cast<std::size_t>(net)].name;
        if (std::any_of(board.rails.begin(), board.rails.end(), [&](const PowerRail& rail) { return rail.net == name; })) continue;
        PowerRail rail;
        rail.net = name, rail.voltage = volts;
        const std::set<int>& parts = on[static_cast<std::size_t>(net)];
        // A regulator or its inductor: a chip also on a higher supply. Else a connector.
        int source = -1;
        for (int f : parts) {
            const std::string kind = letters(f);
            const bool higher = std::any_of(supplies.begin(), supplies.end(), [&, own = net, level = volts](const auto& other) { return other.first != own && other.second > level && on[static_cast<std::size_t>(other.first)].count(f); });
            if (source < 0 && higher && (kind == "U" || kind == "IC" || kind == "VR" || kind == "REG" || kind == "PS")) source = f;
        }
        for (int f : parts) if (source < 0 && letters(f) == "L") source = f;
        for (int f : parts) {
            const std::string kind = letters(f);
            if (source < 0 && (kind == "J" || kind == "P" || kind == "X" || kind == "CN" || kind == "CON" || kind == "USB" || kind == "BT")) source = f;
        }
        if (source >= 0) rail.sources.push_back(board.footprints[static_cast<std::size_t>(source)].reference);
        // Back by the ground the source is on, and of those the one most of its parts are on.
        std::size_t most = 0;
        for (const bool strict : {true, false}) {
            for (int ground : grounds) {
                const std::set<int>& there = on[static_cast<std::size_t>(ground)];
                if (strict && source >= 0 && !there.count(source)) continue;
                const std::size_t shared = static_cast<std::size_t>(std::count_if(parts.begin(), parts.end(), [&](int f) { return there.count(f) > 0; }));
                if (shared > most) most = shared, rail.returnNet = board.nets[static_cast<std::size_t>(ground)].name;
            }
            if (most > 0) break;
        }
        if (most == 0) rail.returnNet.clear();
        for (int f : parts) {
            const std::string kind = letters(f);
            if (f != source && (kind == "U" || kind == "IC" || kind == "Q" || kind == "M" || kind == "VR")) rail.loads.push_back({board.footprints[static_cast<std::size_t>(f)].reference, 0});
        }
        rails.push_back(rail);
    }
    std::stable_sort(rails.begin(), rails.end(), [](const PowerRail& a, const PowerRail& b) { return a.voltage > b.voltage; });
    return rails;
}

PowerReport analysePower(const Board& board, const PowerLimits& limits, const FlowOptions& given) {
    PowerReport report;
    const Heights heights = heightsOf(board);
    std::map<std::string, double> watts = wattsByRails(board);
    std::set<std::string> told;
    for (const auto& [reference, heat] : board.partHeat) watts[reference] = heat.watts, told.insert(reference);

    // The ways back: every net with what comes into it at each part.
    std::set<std::string> loadsOfSomething;
    for (const PowerRail& rail : board.rails) for (const PowerRail::Load& load : rail.loads) loadsOfSomething.insert(partOf(board, load.at));

    FlowOptions options = given;
    // Warm copper resists more, and what it loses warms the board: twice round is enough.
    for (int round = 0; round < 3; ++round) {
        report.flows.clear();
        report.copperWatts = 0;
        std::map<std::string, std::map<std::string, double>> back;    // net -> part -> amperes into it
        std::map<std::string, std::vector<std::string>> roots;
        for (const PowerRail& rail : board.rails) {
            std::vector<FlowPort> ports;
            for (const std::string& source : rail.sources) ports.push_back({source, 0, true, rail.voltage});
            for (const PowerRail::Load& load : rail.loads) ports.push_back({load.at, load.amperes, false, 0});
            NetFlow flow = solveNet(board, rail.net, ports, options);
            flow.nominal = rail.voltage;
            if (!rail.returnNet.empty()) {
                for (const NetFlow::Port& port : flow.ports) {
                    const bool source = std::find(rail.sources.begin(), rail.sources.end(), port.at) != rail.sources.end();
                    const std::string part = source ? giverOf(board, rail, port.at) : partOf(board, port.at);
                    back[rail.returnNet][part] += port.amperes;   // a load gives its current back, a source takes it (negative)
                    std::vector<std::string>& of = roots[rail.returnNet];
                    if (source && !loadsOfSomething.count(part) && std::find(of.begin(), of.end(), part) == of.end()) of.push_back(part);
                }
            }
            report.copperWatts += flow.watts;
            report.flows.push_back(std::move(flow));
        }
        for (const auto& [net, parts] : back) {
            std::vector<FlowPort> ports;
            const auto onNet = [&, own = net](const std::string& part) { return isOnNet(board, part, own); };
            // One place is held at 0; the others give and take what the rails say.
            std::string zero;
            for (const std::string& root : roots[net]) if (zero.empty() && onNet(root)) zero = root;
            if (zero.empty()) for (const auto& [part, amperes] : parts) if (zero.empty() && amperes < 0 && onNet(part)) zero = part;
            if (zero.empty()) continue;
            for (const auto& [part, amperes] : parts) {
                if (part == zero) ports.push_back({part, 0, true, 0});
                else if (std::abs(amperes) > 1e-12) ports.push_back({part, -amperes, false, 0});
            }
            NetFlow flow = solveNet(board, net, ports, options);
            report.copperWatts += flow.watts;
            report.flows.push_back(std::move(flow));
        }
        std::vector<HeatSource> sources;
        for (const NetFlow& flow : report.flows) for (const NetFlow::Warmth& warmth : flow.warmth) sources.push_back({warmth.at, warmth.layer, warmth.watts});
        std::vector<HeatBody> bodies;
        for (const auto& [reference, power] : watts) {
            const int index = board.findFootprint(reference);
            if (index < 0 || !(power > 0)) continue;
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
            // Through its pads; a part has no other way in this sum. A square millimetre of solder and lead takes about
            // 20 mW for a kelvin (50 K/W): a leg next to nothing, a pad under the chip nearly all. Large pads in pieces of a millimetre.
            HeatBody body;
            body.watts = power;
            double all = 0;
            for (const Pad& pad : footprint.pads) if (pad.type != PadType::Mechanical) all += toMm(pad.width) * toMm(pad.height);
            if (all <= 0) continue;
            for (const Pad& pad : footprint.pads) {
                if (pad.type == PadType::Mechanical) continue;
                const int only = padLayer(board, footprint, pad);
                const int layer = only >= 0 ? only : footprint.side == Side::Front ? 0 : board.copperLayers - 1;
                const int nx = std::clamp(static_cast<int>(std::ceil(toMm(pad.width))), 1, 30), ny = std::clamp(static_cast<int>(std::ceil(toMm(pad.height))), 1, 30);
                Pad piece = pad;
                for (int a = 0; a < nx; ++a) for (int b = 0; b < ny; ++b) {
                    const double radians = pad.rotation * kPi / 180, dx = (a + 0.5) / nx - 0.5, dy = (b + 0.5) / ny - 0.5;
                    const double px = dx * static_cast<double>(pad.width), py = dy * static_cast<double>(pad.height);
                    piece.offset = {pad.offset.x + toCoord(px * std::cos(radians) - py * std::sin(radians)), pad.offset.y + toCoord(px * std::sin(radians) + py * std::cos(radians))};
                    body.feet.push_back({toVec(padPosition(footprint, piece)), layer, 0.02 * toMm(pad.width) * toMm(pad.height) / nx / ny});
                }
            }
            bodies.push_back(std::move(body));
        }
        report.heat = solveHeat(board, sources, board.cooling, options.platingMm, bodies);
        if (report.heat.celsius.empty() || report.copperWatts < 1e-6 || round == 2) break;
        const BoardHeat heat = report.heat;
        options.temperature = [heat](Vec2 at, int layer) { return heat.celsiusAt(at, layer); };
    }

    // ---- the parts ----
    for (const auto& [reference, power] : watts) {
        const int index = board.findFootprint(reference);
        if (index < 0 || report.heat.celsius.empty()) continue;
        const Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
        PowerReport::Part part;
        part.reference = reference, part.watts = power, part.given = told.count(reference) > 0;
        double all = 0, sum = 0;
        for (const Pad& pad : footprint.pads) {
            if (pad.type == PadType::Mechanical) continue;
            const double area = toMm(pad.width) * toMm(pad.height);
            const int only = padLayer(board, footprint, pad);
            sum += area * report.heat.celsiusAt(toVec(padPosition(footprint, pad)), only >= 0 ? only : footprint.side == Side::Front ? 0 : board.copperLayers - 1);
            all += area;
        }
        if (all <= 0) continue;
        part.board = sum / all;
        const auto heat = board.partHeat.find(reference);
        const double theta = heat != board.partHeat.end() ? heat->second.thetaJB : 0;
        part.junction = part.board + theta * power;
        const double limit = heat != board.partHeat.end() && heat->second.limit > 0 ? heat->second.limit : theta > 0 ? 125 : 105;
        if (part.junction > limit) {
            report.findings.push_back({PowerFinding::Kind::Hot, reference, "", part.junction, limit, footprint.position, footprint.side == Side::Front ? 0 : board.copperLayers - 1,
                                       reference + (theta > 0 ? " gets " : ": the board under it gets ") + figure(part.junction, 0) + " C warm, the limit is " + figure(limit, 0) + " C", 0});
        }
        report.parts.push_back(part);
    }
    std::sort(report.parts.begin(), report.parts.end(), [](const auto& a, const auto& b) { return a.junction > b.junction; });

    // ---- the loads and what is wrong ----
    const auto flowOf = [&](const std::string& net, bool supply) -> const NetFlow* {
        for (std::size_t i = 0; i < report.flows.size(); ++i) if (report.flows[i].net == net && (i < board.rails.size()) == supply) return &report.flows[i];
        return nullptr;
    };
    for (std::size_t r = 0; r < board.rails.size(); ++r) {
        const PowerRail& rail = board.rails[r];
        const NetFlow& flow = report.flows[r];
        const NetFlow* home = rail.returnNet.empty() ? nullptr : flowOf(rail.returnNet, false);
        if (rail.sources.empty()) report.findings.push_back({PowerFinding::Kind::NoSource, rail.net, rail.net, 0, 0, {}, 0, rail.net + " has no source", 0});
        const bool given = std::any_of(rail.sources.begin(), rail.sources.end(), [&](const std::string& source) { return isOnNet(board, giverOf(board, rail, source), rail.returnNet); });
        if (!rail.returnNet.empty() && !rail.sources.empty() && !given && !rail.loads.empty()) {
            report.findings.push_back({PowerFinding::Kind::NoReturn, rail.net, rail.returnNet, 0, 0, {}, 0, "The current of " + rail.net + " has no way back: no source of it is on " + rail.returnNet, 0});
        }
        const auto place = [&](const std::string& at) {
            const int footprint = board.findFootprint(partOf(board, at));
            return footprint >= 0 ? board.footprints[static_cast<std::size_t>(footprint)].position : Point{};
        };
        for (const PowerRail::Load& load : rail.loads) {
            const auto port = std::find_if(flow.ports.begin(), flow.ports.end(), [&](const NetFlow::Port& p) { return p.at == load.at; });
            if (port == flow.ports.end()) continue;
            PowerReport::Load entry{load.at, rail.net, load.amperes, 0, rail.voltage - port->volts, 0};
            // Back from it to the source of this rail.
            if (home) {
                const auto voltsOf = [&](const std::string& part, double& volts) {
                    for (const NetFlow::Port& p : home->ports) if (p.at == part) { volts = p.volts; return true; }
                    return false;
                };
                double here = 0, there = 0;
                if (voltsOf(partOf(board, load.at), here) && !rail.sources.empty() && voltsOf(giverOf(board, rail, rail.sources.front()), there)) entry.dropReturn = here - there;
            }
            entry.volts = rail.voltage - entry.dropSupply - entry.dropReturn;
            const double percent = rail.voltage > 0 ? 100 * (entry.dropSupply + entry.dropReturn) / rail.voltage : 0;
            if (percent > limits.dropPercent) {
                report.findings.push_back({PowerFinding::Kind::Drop, load.at, rail.net, percent, limits.dropPercent, place(load.at), 0,
                                           load.at + " gets " + figure(entry.volts, 3) + " V of " + figure(rail.voltage, 2) + " V: " + figure(percent, 1) + " % is lost in the copper", 0});
                report.findings.back().volts = entry.volts, report.findings.back().amperes = load.amperes;
            }
            report.loads.push_back(entry);
        }
        for (const std::string& at : flow.unreached) report.findings.push_back({PowerFinding::Kind::Unreached, at, rail.net, 0, 0, place(at), 0, at + " is not joined to a source of " + rail.net, 0});
        for (const std::string& at : flow.unknown) report.findings.push_back({PowerFinding::Kind::Unknown, at, rail.net, 0, 0, place(at), 0, at + " has no pad on " + rail.net, 0});
    }
    for (std::size_t f = board.rails.size(); f < report.flows.size(); ++f) {
        const NetFlow& flow = report.flows[f];
        for (const std::string& at : flow.unreached) {
            const int footprint = board.findFootprint(at);
            report.findings.push_back({PowerFinding::Kind::Unreached, at, flow.net, 0, 0, footprint >= 0 ? board.footprints[static_cast<std::size_t>(footprint)].position : Point{}, 0, at + " is not joined to a source of " + flow.net, 0});
        }
        for (const std::string& at : flow.unknown) report.findings.push_back({PowerFinding::Kind::Unknown, at, flow.net, 0, 0, {}, 0, at + " has no pad on " + flow.net, 0});
    }
    for (const NetFlow& flow : report.flows) {
        // Of a track its warmest piece.
        std::map<int, const NetFlow::Piece*> worst;
        for (const NetFlow::Piece& piece : flow.pieces) {
            const NetFlow::Piece*& now = worst[piece.track];
            if (!now || piece.rise > now->rise) now = &piece;
        }
        for (const auto& [index, piece] : worst) {
            if (piece->rise <= limits.trackRise) continue;
            const Track& track = board.tracks[static_cast<std::size_t>(index)];
            const bool outer = track.layer == 0 || track.layer == board.copperLayers - 1;
            const double wide = calc::trackWidth(piece->amperes, limits.trackRise, heights.copper[static_cast<std::size_t>(track.layer)], outer);
            report.findings.push_back({PowerFinding::Kind::Track, "track " + std::to_string(index), flow.net, piece->rise, limits.trackRise,
                                       {(piece->a.x + piece->b.x) / 2, (piece->a.y + piece->b.y) / 2}, track.layer,
                                       "A track of " + flow.net + ", " + figure(toMm(track.width), 2) + " mm wide, carries " + figure(piece->amperes, 2) + " A and warms up by " + figure(std::min(piece->rise, 9999.0), 0) + " K; " +
                                           figure(wide, 2) + " mm would do", wide});
            report.findings.back().width = toMm(track.width), report.findings.back().amperes = piece->amperes;
        }
        for (const NetFlow::Hole& hole : flow.vias) {
            if (hole.rise <= limits.viaRise) continue;
            const Via& via = board.vias[static_cast<std::size_t>(hole.via)];
            const double most = calc::viaCurrent(drillOf(board, via), options.platingMm, limits.viaRise);
            const int wanted = most > 0 ? static_cast<int>(std::ceil(hole.amperes / most)) : 0;
            report.findings.push_back({PowerFinding::Kind::Via, "via " + std::to_string(hole.via), flow.net, hole.rise, limits.viaRise, via.position, viaFirstLayer(board, via),
                                       "A via of " + flow.net + " carries " + figure(hole.amperes, 2) + " A and warms up by " + figure(std::min(hole.rise, 9999.0), 0) + " K; " + std::to_string(wanted) + " of them would do", static_cast<double>(wanted)});
            report.findings.back().amperes = hole.amperes;
        }
    }
    const auto weight = [](const PowerFinding& finding) {
        if (finding.kind >= PowerFinding::Kind::Unreached) return 1e9;
        return finding.limit > 0 ? finding.value / finding.limit : 0;
    };
    std::stable_sort(report.findings.begin(), report.findings.end(), [&](const PowerFinding& a, const PowerFinding& b) { return weight(a) > weight(b); });
    return report;
}

}  // namespace ctrlboard::core
