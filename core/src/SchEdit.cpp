#include "ctrleda/core/SchEdit.h"

#include "ctrleda/core/StrokeFont.h"

#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>

namespace ctrleda::core {
namespace {

bool on(Point p, Point a, Point b) {
    const double cross = crossOf(a, b, p);
    return cross == 0 && p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) && p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y);
}

bool has(const std::vector<Point>& points, Point p) { return std::find(points.begin(), points.end(), p) != points.end(); }

Coord toGrid(Coord v) {
    const Coord step = kSchematicGrid / 2;
    return static_cast<Coord>(std::llround(static_cast<double>(v) / static_cast<double>(step))) * step;
}

}  // namespace

bool tidyWires(Schematic& schematic) {
    std::vector<SchWire>& wires = schematic.wires;
    bool changed = false;
    const auto before = wires.size();
    wires.erase(std::remove_if(wires.begin(), wires.end(), [](const SchWire& w) { return w.a == w.b; }), wires.end());
    changed = wires.size() != before;
    // A wire that grew is held against the later ones again; those before it met neither of its halves and meet
    // none of the whole.
    for (std::size_t i = 0; i < wires.size(); ++i) {
        for (std::size_t j = i + 1; j < wires.size(); ++j) {
            SchWire& first = wires[i];
            const SchWire& second = wires[j];
            if (first.bus != second.bus) continue;
            const bool level = first.a.y == first.b.y && second.a.y == second.b.y && first.a.y == second.a.y;
            const bool upright = first.a.x == first.b.x && second.a.x == second.b.x && first.a.x == second.a.x;
            if (!level && !upright) continue;
            const auto along = [&](Point p) { return level ? p.x : p.y; };
            const Coord lowA = std::min(along(first.a), along(first.b)), highA = std::max(along(first.a), along(first.b));
            const Coord lowB = std::min(along(second.a), along(second.b)), highB = std::max(along(second.a), along(second.b));
            if (lowB > highA || lowA > highB) continue;  // apart
            // End to end and drawn differently: the user made them so. On top of each other they are one.
            if (first.line != second.line && (lowB == highA || lowA == highB)) continue;
            // End to end where a wire goes across without an end of its own there: these two ends are what joins them
            // to it. Made one, the wires would merely cross.
            if (lowB == highA || lowA == highB) {
                const Coord meet = lowB == highA ? highA : lowA;
                const Point at = level ? Point{meet, first.a.y} : Point{first.a.x, meet};
                bool crossed = false;
                for (std::size_t k = 0; k < wires.size() && !crossed; ++k) {
                    if (k == i || k == j || wires[k].bus != first.bus || !on(at, wires[k].a, wires[k].b)) continue;
                    crossed = !(wires[k].a == at) && !(wires[k].b == at);
                }
                if (crossed) continue;
            }
            if (!first.line.own()) first.line = second.line;
            const Coord low = std::min(lowA, lowB), high = std::max(highA, highB);
            first.a = level ? Point{low, first.a.y} : Point{first.a.x, low};
            first.b = level ? Point{high, first.a.y} : Point{first.a.x, high};
            wires.erase(wires.begin() + static_cast<std::ptrdiff_t>(j));
            changed = true;
            j = i;
        }
    }
    return changed;
}

std::vector<SchWire> stretchWires(const std::vector<SchWire>& wires, const std::vector<char>& whole, const std::vector<Point>& anchors,
                                  const std::vector<Point>& fixed, Point delta) {
    std::vector<SchWire> result = wires;
    if (delta.x == 0 && delta.y == 0) {
        return result;
    }
    const std::size_t count = wires.size();
    const auto isWhole = [&](std::size_t i) { return i < whole.size() && whole[i]; };
    const auto shifted = [&](Point p) { return Point{p.x + delta.x, p.y + delta.y}; };
    const auto moves = [&](std::size_t self, Point p) {
        if (has(anchors, p)) return true;
        for (std::size_t w = 0; w < count; ++w) {
            if (w != self && isWhole(w) && wires[w].bus == wires[self].bus && on(p, wires[w].a, wires[w].b)) return true;
        }
        return false;
    };
    std::vector<char> endA(count, 0), endB(count, 0);
    for (std::size_t i = 0; i < count; ++i) {
        if (isWhole(i)) {
            endA[i] = endB[i] = 1;
        } else {
            endA[i] = moves(i, wires[i].a);
            endB[i] = moves(i, wires[i].b);
        }
    }
    const auto join = [&](Point from, Point to, const SchWire& like) {  // a level and an upright piece from a point that stays
        const Point corner = {to.x, from.y};
        if (!(from == corner)) result.push_back({from, corner, like.bus, like.line});
        if (!(corner == to)) result.push_back({corner, to, like.bus, like.line});
    };
    for (std::size_t i = 0; i < count; ++i) {
        const SchWire& wire = wires[i];
        if (isWhole(i)) {
            result[i].a = shifted(wire.a);
            result[i].b = shifted(wire.b);
            for (Point end : {wire.a, wire.b}) {
                if (has(fixed, end) && !has(anchors, end)) join(end, shifted(end), wire);
            }
            continue;
        }
        if (endA[i] && endB[i]) {
            result[i].a = shifted(wire.a);
            result[i].b = shifted(wire.b);
            continue;
        }
        if (!endA[i] && !endB[i]) {
            continue;
        }
        const Point moved = shifted(endA[i] ? wire.a : wire.b);
        const Point stays = endA[i] ? wire.b : wire.a;
        Point& movedEnd = endA[i] ? result[i].a : result[i].b;
        Point& otherEnd = endA[i] ? result[i].b : result[i].a;
        movedEnd = moved;
        const bool level = wire.a.y == wire.b.y, upright = wire.a.x == wire.b.x;
        if (!level && !upright) {
            continue;  // a slanted wire just follows
        }
        if (level ? moved.y == stays.y : moved.x == stays.x) {
            continue;  // still in line: longer or shorter
        }
        // The far end may slide along the wires it meets, when all of them run across this one.
        const Point slid = level ? Point{stays.x, moved.y} : Point{moved.x, stays.y};
        bool slides = !has(fixed, stays);
        std::vector<std::size_t> ends;
        bool any = false;
        for (std::size_t w = 0; w < count && slides; ++w) {
            if (w == i || wires[w].bus != wire.bus || !on(stays, wires[w].a, wires[w].b)) continue;
            any = true;
            const bool across = level ? wires[w].a.x == wires[w].b.x : wires[w].a.y == wires[w].b.y;
            if (!across || endA[w] || endB[w]) {
                slides = false;
            } else if (wires[w].a == stays || wires[w].b == stays) {
                ends.push_back(w);
            } else if (!on(slid, wires[w].a, wires[w].b)) {
                slides = false;
            }
        }
        if (slides && any) {
            otherEnd = slid;
            for (std::size_t w : ends) {
                (wires[w].a == stays ? result[w].a : result[w].b) = slid;
            }
            continue;
        }
        // A step in the middle.
        if (level) {
            const Coord x = toGrid((moved.x + stays.x) / 2);
            otherEnd = {x, moved.y};
            result.push_back({{x, moved.y}, {x, stays.y}, wire.bus, wire.line});
            if (x != stays.x) result.push_back({{x, stays.y}, stays, wire.bus, wire.line});
        } else {
            const Coord y = toGrid((moved.y + stays.y) / 2);
            otherEnd = {moved.x, y};
            result.push_back({{moved.x, y}, {stays.x, y}, wire.bus, wire.line});
            if (y != stays.y) result.push_back({{stays.x, y}, stays, wire.bus, wire.line});
        }
    }
    return result;
}

SymbolTexts symbolTexts(const SchSymbol& symbol) {
    Coord left = symbol.position.x, right = symbol.position.x, top = symbol.position.y, bottom = symbol.position.y;
    for (const SymbolGraphic& graphic : symbol.symbol.graphics) {
        for (Point corner : graphicCorners(graphic)) {
            const Point p = symbolPoint(symbol, corner);
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::max(top, p.y);
            bottom = std::min(bottom, p.y);
        }
    }
    SymbolTexts texts;
    texts.box = symbol.symbol.pins.size() > 2 || right - left > 6'000'000;
    if (symbol.symbol.power) {
        texts.hasReference = false;
        texts.centred = true;
        texts.box = false;
        texts.value = isGroundSymbol(symbol.symbol) ? Point{symbol.position.x, bottom - 1'600'000} : Point{symbol.position.x, top + 500'000};
    } else if (texts.box) {
        texts.reference = {left, top + 600'000};
        texts.value = {left, bottom - 1'800'000};
    } else if (symbol.symbol.pins.size() == 2 &&
               symbolPoint(symbol, symbol.symbol.pins[0].at).y == symbolPoint(symbol, symbol.symbol.pins[1].at).y) {
        // Lying across (turned a quarter): written over it, in the middle, as KiCad places the fields; on
        // the right they would lie on a pin.
        texts.centred = true;
        const Coord middle = (left + right) / 2;
        texts.reference = {middle, top + 2'400'000};
        texts.value = {middle, top + 600'000};
    } else {
        texts.reference = {right + 800'000, symbol.position.y + 300'000};
        texts.value = {right + 800'000, symbol.position.y - 1'500'000};
    }
    texts.reference = {texts.reference.x + symbol.referenceShift.x, texts.reference.y + symbol.referenceShift.y};
    texts.value = {texts.value.x + symbol.valueShift.x, texts.value.y + symbol.valueShift.y};
    return texts;
}

void turnPart(SchSymbol& symbol, bool mirror) {
    // The middle of a text that has a place of its own, from the place of the part.
    struct Kept {
        bool own = false, upright = false;
        double x = 0, y = 0, wide = 0, tall = 0;
    };
    const auto look = [&](bool value) {
        Kept kept;
        const Point shift = value ? symbol.valueShift : symbol.referenceShift;
        kept.upright = value ? symbol.valueUpright : symbol.referenceUpright;
        kept.own = !(shift == Point{}) || kept.upright;
        if (!kept.own) return kept;
        const SymbolTexts places = symbolTexts(symbol);
        const Coord size = value ? symbol.valueSize : symbol.referenceSize;
        const double font = size > 0 ? static_cast<double>(size) : value ? 1.5e6 : 1.8e6;
        kept.wide = emText(value ? symbol.value : referenceText(symbol), strokeFace()).width * font / 2;
        kept.tall = 0.75 * font / 2;
        const Point at = value ? places.value : places.reference;
        const double back = places.centred ? 0 : kept.wide;
        kept.x = static_cast<double>(at.x - symbol.position.x) + (kept.upright ? -kept.tall : back);
        kept.y = static_cast<double>(at.y - symbol.position.y) + (kept.upright ? back : kept.tall);
        return kept;
    };
    const Kept reference = look(false), value = look(true);
    if (mirror) symbol.mirror = !symbol.mirror;
    else symbol.rotation = (symbol.rotation + 90) % 360;
    // Mirrored left to right on the sheet, a part lying across is mirrored and turned by half.
    if (mirror && symbol.rotation % 180 != 0) symbol.rotation = (symbol.rotation + 180) % 360;
    const auto put = [&](const Kept& kept, bool isValue) {
        if (!kept.own) return;
        Point& shift = isValue ? symbol.valueShift : symbol.referenceShift;
        bool& upright = isValue ? symbol.valueUpright : symbol.referenceUpright;
        shift = {};
        if (!mirror) upright = !kept.upright;
        const SymbolTexts places = symbolTexts(symbol);
        const Point usual = isValue ? places.value : places.reference;
        const double x = static_cast<double>(symbol.position.x) + (mirror ? -kept.x : -kept.y);
        const double y = static_cast<double>(symbol.position.y) + (mirror ? kept.y : kept.x);
        const double back = places.centred ? 0 : kept.wide;
        const Point start{static_cast<Coord>(std::llround(x + (upright ? kept.tall : -back))), static_cast<Coord>(std::llround(y - (upright ? back : kept.tall)))};
        shift = {start.x - usual.x, start.y - usual.y};
    };
    put(reference, false);
    put(value, true);
}

namespace {

// The boxes of other sheets as parts with their pins, so that one sheet alone tells what is joined to them.
void boxesToParts(Schematic& sheet) {
    sheet.children.clear();
    for (const SchSheetBox& box : sheet.boxes) {
        SchSymbol part;
        part.symbol.name = "BOX";
        for (const SheetPin& at : box.pins) {
            SymbolPin pin;
            pin.number = pin.name = std::to_string(part.symbol.pins.size() + 1);
            pin.at = at.at;
            part.symbol.pins.push_back(pin);
        }
        part.reference = "S" + std::to_string(sheet.symbols.size());
        sheet.symbols.push_back(std::move(part));
    }
    sheet.boxes.clear();
}

// What is joined to what on one sheet: the pins of every net, by the number of their part, and the names given to it.
std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> joinedPins(Schematic sheet) {
    boxesToParts(sheet);
    for (std::size_t i = 0; i < sheet.symbols.size(); ++i) {
        if (!sheet.symbols[i].symbol.power) sheet.symbols[i].reference = "S" + std::to_string(i);
        sheet.symbols[i].unit = 1;
        sheet.symbols[i].symbol.units = 1;
    }
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> all;
    for (const SchNet& net : findSchematicNets(sheet).nets) {
        auto pins = net.pins;
        std::sort(pins.begin(), pins.end());
        all.emplace_back(net.name.rfind("Net-(", 0) == 0 ? std::string() : net.name, std::move(pins));
    }
    std::sort(all.begin(), all.end());
    return all;
}

}  // namespace

namespace {

// Draws the wires of a turned part anew, each from its pin to the place that holds the rest of its net, on the grid
// round everything else: over a wire of another net it goes straight across, it never ends, turns or runs along on one,
// and touches no other pin or name. Fewest corners first, and not through the bodies of parts where it can be helped.
class WireFinder {
public:
    struct Job {
        Point from, to;
        SchWire like;
        int net = -1;
    };

    // `nets`: the net of each wire of the sheet; `pins`: every point that joins (pins, names, marks) with its net.
    WireFinder(const std::vector<SchWire>& wires, const std::vector<int>& nets, const std::vector<std::pair<Point, int>>& points,
               const std::vector<std::pair<Point, Point>>& bodies, Point origin, Point low, Point high)
        : m_off{origin.x % kCell, origin.y % kCell}, m_low{cellX(low.x) - kRoom, cellY(low.y) - kRoom} {
        m_wide = cellX(high.x) + kRoom - static_cast<int>(m_low.x) + 1;
        m_high = cellY(high.y) + kRoom - static_cast<int>(m_low.y) + 1;
        if (m_wide <= 0 || m_high <= 0 || m_wide > 400 || m_high > 400) {
            m_wide = m_high = 0;
            return;
        }
        m_cells.resize(static_cast<std::size_t>(m_wide) * static_cast<std::size_t>(m_high));
        for (std::size_t w = 0; w < wires.size(); ++w) addWire(wires[w], nets[w]);
        for (const auto& [at, net] : points) hold(at, net);
        for (const auto& [from, to] : bodies) {
            for (int y = std::max(0, cellY(from.y) - static_cast<int>(m_low.y)); y <= std::min(m_high - 1, cellY(to.y) - static_cast<int>(m_low.y)); ++y) {
                for (int x = std::max(0, cellX(from.x) - static_cast<int>(m_low.x)); x <= std::min(m_wide - 1, cellX(to.x) - static_cast<int>(m_low.x)); ++x) cell(x, y).body = true;
            }
        }
    }

    // The corners of the way, first and last point included; empty when there is none.
    std::vector<Point> find(const Job& job) {
        int fx, fy, tx, ty;
        if (m_wide == 0 || !place(job.from, fx, fy) || !place(job.to, tx, ty)) return {};
        constexpr int kStep = 2, kTurn = 9, kBody = 24, kCross = 3;
        const std::size_t states = m_cells.size() * 4;
        // One set of numbers for all searches; what an earlier one left is known by its mark.
        m_states.resize(states);
        ++m_search;
        const auto at = [&](int state) -> State& {
            State& found = m_states[static_cast<std::size_t>(state)];
            if (found.search != m_search) found = {std::numeric_limits<int>::max(), -1, m_search};
            return found;
        };
        // The prices are small whole numbers: what is open lies in a row by price.
        for (std::vector<int>& row : m_open) row.clear();
        std::size_t least = 0;
        const auto push = [&](int price, int state) {
            const std::size_t row = static_cast<std::size_t>(price);
            if (row >= m_open.size()) m_open.resize(row + 64);
            m_open[row].push_back(state);
            least = std::min(least, row);
        };
        const auto state = [&](int x, int y, int way) { return (y * m_wide + x) * 4 + way; };
        constexpr int dx[4] = {1, 0, -1, 0}, dy[4] = {0, 1, 0, -1};
        const auto stranger = [&](int net) { return net != -1 && net != job.net; };
        // The least it can still cost: the length, and a corner unless it lies straight ahead.
        const auto lower = [&](int x, int y, int way) {
            const int ox = tx - x, oy = ty - y;
            const bool ahead = (ox == 0 && oy == 0) || (oy == 0 && ox * dx[way] > 0) || (ox == 0 && oy * dy[way] > 0);
            return kStep * (std::abs(ox) + std::abs(oy)) + (ahead || (x == fx && y == fy) ? 0 : kTurn);
        };
        {
            // The pin itself may not stand on a wire of another net.
            const Cell& start = cell(fx, fy);
            if (stranger(start.level) || stranger(start.upright) || stranger(start.slanted) || start.held==kClosed) return {};
        }
        for (int way = 0; way < 4; ++way) {
            at(state(fx, fy, way)).cost = 0;
            push(lower(fx, fy, way), state(fx, fy, way));
        }
        int reached = -1;
        while (true) {
            while (least < m_open.size() && m_open[least].empty()) ++least;
            if (least >= m_open.size()) break;
            const int estimate = static_cast<int>(least), now = m_open[least].back();
            m_open[least].pop_back();
            const int way = now % 4, x = now / 4 % m_wide, y = now / 4 / m_wide;
            const int spent = at(now).cost;
            if (estimate > spent + lower(x, y, way)) continue;
            if (x == tx && y == ty) {
                reached = now;
                break;
            }
            const Cell& here = cell(x, y);
            const bool first = x == fx && y == fy;
            for (int next = 0; next < 4; ++next) {
                if (next == (way + 2) % 4 && !first) continue;
                // A corner on a wire of another net would join it.
                if (next != way && !first && (stranger(here.level) || stranger(here.upright))) continue;
                const int nx = x + dx[next], ny = y + dy[next];
                if (nx < 0 || ny < 0 || nx >= m_wide || ny >= m_high) continue;
                const Cell& there = cell(nx, ny);
                // Along a wire of another net.
                const bool level = dy[next] == 0;
                const Cell& piece = level ? cell(std::min(x, nx), y) : cell(x, std::min(y, ny));
                if (stranger(level ? piece.levelOn : piece.uprightOn)) continue;
                const bool goal = nx == tx && ny == ty;
                if (stranger(there.held) || stranger(there.slanted) || there.held == kClosed) continue;
                if (goal && (stranger(there.level) || stranger(there.upright))) continue;
                int price = spent + kStep;
                if (next != way && !first) price += kTurn;
                if (there.body && !goal) price += kBody;
                if (stranger(there.level) || stranger(there.upright)) price += kCross;
                const int to = state(nx, ny, next);
                State& reach = at(to);
                if (price >= reach.cost) continue;
                reach.cost = price;
                reach.back = now;
                push(price + lower(nx, ny, next), to);
            }
        }
        if (reached < 0) return {};
        std::vector<Point> way;
        for (int now = reached; now >= 0; now = at(now).back) {
            const Point corner{(m_low.x + now / 4 % m_wide) * kCell + m_off.x, (m_low.y + now / 4 / m_wide) * kCell + m_off.y};
            if (way.size() >= 2) {
                const Point a = way[way.size() - 2], b = way.back();
                if ((a.x == b.x && b.x == corner.x) || (a.y == b.y && b.y == corner.y)) way.pop_back();
            }
            if (way.empty() || !(way.back() == corner)) way.push_back(corner);
        }
        std::reverse(way.begin(), way.end());
        return way;
    }

    void addWire(const SchWire& wire, int net) {
        if (wire.a == wire.b) return;
        const bool level = wire.a.y == wire.b.y, upright = wire.a.x == wire.b.x;
        hold(wire.a, net);
        hold(wire.b, net);
        if (!level && !upright) {
            // A slanted wire closes the points it passes; nothing is laid near it.
            const double length = std::max(std::abs(static_cast<double>(wire.b.x - wire.a.x)), std::abs(static_cast<double>(wire.b.y - wire.a.y)));
            const int steps = static_cast<int>(length / static_cast<double>(kCell)) + 1;
            for (int i = 0; i <= steps; ++i) {
                int x, y;
                const Point p{wire.a.x + (wire.b.x - wire.a.x) * i / steps, wire.a.y + (wire.b.y - wire.a.y) * i / steps};
                if (within(p, x, y)) take(cell(x, y).slanted, net);
            }
            return;
        }
        // Off the grid nothing can meet it but by crossing; the points beside it are closed then.
        const int row = (level ? cellY(wire.a.y) : cellX(wire.a.x)) - static_cast<int>(level ? m_low.y : m_low.x);
        const int from = (level ? cellX(std::min(wire.a.x, wire.b.x)) : cellY(std::min(wire.a.y, wire.b.y))) - static_cast<int>(level ? m_low.x : m_low.y);
        const int to = (level ? cellX(std::max(wire.a.x, wire.b.x)) : cellY(std::max(wire.a.y, wire.b.y))) - static_cast<int>(level ? m_low.x : m_low.y);
        if (row < 0 || row >= (level ? m_high : m_wide)) return;
        for (int i = std::max(0, from); i <= std::min(to, (level ? m_wide : m_high) - 1); ++i) {
            Cell& c = level ? cell(i, row) : cell(row, i);
            take(level ? c.level : c.upright, net);
            if (i < to) take(level ? c.levelOn : c.uprightOn, net);
        }
    }

private:
    static constexpr Coord kCell = kSchematicGrid / 2;
    static constexpr int kRoom = 14;          // cells round what has to be joined
    static constexpr int kClosed = -2;        // of two nets at once: nobody's
    struct Cell {
        int level = -1, upright = -1;         // the net of the wire that passes here, lying or standing
        int levelOn = -1, uprightOn = -1;     // and of the one that goes on from here to the right, or up
        int slanted = -1;
        int held = -1;                        // a pin, a name or the end of a wire
        bool body = false;
    };
    static int cellOf(Coord v) { return static_cast<int>(std::floor(static_cast<double>(v) / static_cast<double>(kCell) + 0.5)); }
    int cellX(Coord x) const { return cellOf(x - m_off.x); }
    int cellY(Coord y) const { return cellOf(y - m_off.y); }
    static void take(int& holder, int net) { holder = holder == -1 || holder == net ? net : kClosed; }
    Cell& cell(int x, int y) { return m_cells[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_wide) + static_cast<std::size_t>(x)]; }
    bool within(Point p, int& x, int& y) const {
        x = cellX(p.x) - static_cast<int>(m_low.x), y = cellY(p.y) - static_cast<int>(m_low.y);
        return x >= 0 && y >= 0 && x < m_wide && y < m_high;
    }
    bool place(Point p, int& x, int& y) const { return (p.x - m_off.x) % kCell == 0 && (p.y - m_off.y) % kCell == 0 && within(p, x, y); }
    void hold(Point p, int net) {
        int x, y;
        if (within(p, x, y)) take(cell(x, y).held, net);
    }

    Point m_off;   // of the grid: a drawing may lie beside the usual one
    Point m_low;   // in cells
    int m_wide = 0, m_high = 0;
    std::vector<Cell> m_cells;
    struct State {
        int cost, back, search;
    };
    std::vector<State> m_states;
    std::vector<std::vector<int>> m_open;
    int m_search = 0;
};

// What went to another place, and what goes along with it.
struct Gone {
    std::vector<int> symbols, boxes;
    std::vector<char> whole;   // the wires that go as they are, and where a point of them goes
    std::function<Point(Point)> go;
};

// The wires of what was turned or moved are taken off and drawn anew by the finder. The parts stand at their new places
// already, the wires are still the old ones. False when one of them finds no way, or when what is joined would not be
// the same.
bool drawTurnedWires(Schematic& sheet, const Gone& moved, const Schematic& was, const std::vector<Point>& before, const std::vector<Point>& now,
                     const std::vector<std::pair<std::size_t, std::size_t>>& labels, const std::vector<std::pair<std::size_t, std::size_t>>& marks,
                     const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& joined) {
    // The nets as they were; what lies on none of them has one of its own.
    Schematic flat = was;
    boxesToParts(flat);
    const SchConnectivity known = findSchematicNets(flat);
    std::vector<int> wireNet(sheet.wires.size(), -1);
    std::map<std::pair<Coord, Coord>, int> pointNet;
    int nets = 0;
    for (const SchNet& net : known.nets) {
        for (int wire : net.wires) {
            if (wire >= 0 && wire < static_cast<int>(wireNet.size())) wireNet[static_cast<std::size_t>(wire)] = nets;
        }
        for (Point at : net.places) pointNet[{at.x, at.y}] = nets;
        ++nets;
    }
    for (int& net : wireNet) {
        if (net < 0) net = nets++;
    }
    const auto netAt = [&](Point p) {
        if (const auto found = pointNet.find({p.x, p.y}); found != pointNet.end()) return found->second;
        for (std::size_t w = 0; w < sheet.wires.size(); ++w) {
            if (!sheet.wires[w].bus && on(p, sheet.wires[w].a, sheet.wires[w].b)) return wireNet[w];
        }
        return pointNet[{p.x, p.y}] = nets++;
    };
    // What holds a line where it is: other parts, names that stay, marks, the pins of sheet boxes.
    std::vector<std::pair<Point, int>> points;
    std::set<std::pair<Coord, Coord>> staying;
    const auto stay = [&](Point p) {
        points.push_back({p, netAt(p)});
        staying.insert({p.x, p.y});
    };
    for (std::size_t i = 0; i < sheet.symbols.size(); ++i) {
        if (std::find(moved.symbols.begin(), moved.symbols.end(), static_cast<int>(i)) != moved.symbols.end()) continue;
        for (const SymbolPin& pin : sheet.symbols[i].symbol.pins) stay(pinPosition(sheet.symbols[i], pin));
    }
    for (std::size_t l = 0; l < sheet.labels.size(); ++l) {
        if (std::none_of(labels.begin(), labels.end(), [&](const auto& gone) { return gone.first == l; })) stay(sheet.labels[l].at);
    }
    for (std::size_t n = 0; n < sheet.noConnects.size(); ++n) {
        if (std::none_of(marks.begin(), marks.end(), [&](const auto& gone) { return gone.first == n; })) stay(sheet.noConnects[n]);
    }
    for (std::size_t i = 0; i < sheet.boxes.size(); ++i) {
        if (std::find(moved.boxes.begin(), moved.boxes.end(), static_cast<int>(i)) != moved.boxes.end()) continue;
        for (const SheetPin& pin : sheet.boxes[i].pins) stay(pin.at);
    }
    for (std::size_t p = 0; p < before.size() && p < now.size(); ++p) {
        if (before[p] == now[p]) stay(before[p]);
    }
    // The wires in pieces, cut wherever something joins them, so that a line can be followed from place to place.
    std::vector<SchWire> wires;
    std::vector<int> pieceNet;
    const auto isWhole = [&](std::size_t w) { return w < moved.whole.size() && moved.whole[w]; };
    {
        std::set<std::pair<Coord, Coord>> cuts = staying;
        for (Point p : before) cuts.insert({p.x, p.y});
        for (const SchWire& wire : sheet.wires) {
            if (wire.bus) continue;
            if (isWhole(static_cast<std::size_t>(&wire - sheet.wires.data()))) continue;
            cuts.insert({wire.a.x, wire.a.y});
            cuts.insert({wire.b.x, wire.b.y});
        }
        for (std::size_t w = 0; w < sheet.wires.size(); ++w) {
            const SchWire& wire = sheet.wires[w];
            if (isWhole(w)) continue;
            std::vector<Point> along;
            if (!wire.bus) {
                for (const auto& [x, y] : cuts) {
                    if (const Point q{x, y}; !(q == wire.a) && !(q == wire.b) && on(q, wire.a, wire.b)) along.push_back(q);
                }
            }
            const auto away = [&](Point q) { return std::abs(q.x - wire.a.x) + std::abs(q.y - wire.a.y); };
            std::sort(along.begin(), along.end(), [&](Point p, Point q) { return away(p) < away(q); });
            along.push_back(wire.b);
            Point from = wire.a;
            for (Point to : along) {
                SchWire piece = wire;
                piece.a = from, piece.b = to;
                wires.push_back(piece);
                pieceNet.push_back(wireNet[w]);
                from = to;
            }
        }
    }
    std::map<std::pair<Coord, Coord>, std::vector<std::size_t>> meet;
    for (std::size_t w = 0; w < wires.size(); ++w) {
        if (wires[w].bus || wires[w].a == wires[w].b) continue;
        meet[{wires[w].a.x, wires[w].a.y}].push_back(w);
        meet[{wires[w].b.x, wires[w].b.y}].push_back(w);
    }
    // Each line from an old place of a pin is taken off up to where something holds it.
    std::vector<char> gone(wires.size(), 0);
    std::vector<WireFinder::Job> jobs;
    for (std::size_t p = 0; p < before.size() && p < now.size(); ++p) {
        if (before[p] == now[p]) continue;
        const int net = netAt(before[p]);
        if (staying.count({before[p].x, before[p].y})) {
            jobs.push_back({now[p], before[p], SchWire{}, net});   // pin on pin: a wire joins them from now on
            continue;                                             // what else ends there holds on to the other pin
        }
        for (const std::size_t start : meet[{before[p].x, before[p].y}]) {
            Point at = before[p];
            std::size_t w = start;
            while (!gone[w]) {
                gone[w] = 1;
                const Point end = wires[w].a == at ? wires[w].b : wires[w].a;
                const std::vector<std::size_t>& there = meet[{end.x, end.y}];
                const auto own = std::find(before.begin(), before.end(), end);
                if (!staying.count({end.x, end.y}) && own != before.end()) {
                    // From one pin of the part to another one.
                    const std::size_t other = static_cast<std::size_t>(own - before.begin());
                    if (other < now.size()) jobs.push_back({now[p], now[other], wires[start], net});
                    break;
                }
                if (staying.count({end.x, end.y}) || there.size() != 2) {
                    jobs.push_back({now[p], end, wires[start], net});
                    break;
                }
                w = there[0] == w ? there[1] : there[0];
                at = end;
            }
        }
    }
    if (jobs.empty()) return false;
    std::vector<SchWire> left;
    std::vector<int> leftNet;
    for (std::size_t w = 0; w < wires.size(); ++w) {
        if (gone[w]) continue;
        left.push_back(wires[w]);
        leftNet.push_back(pieceNet[w]);
    }
    for (std::size_t w = 0; w < sheet.wires.size(); ++w) {
        if (!isWhole(w)) continue;
        SchWire wire = sheet.wires[w];
        wire.a = moved.go(wire.a);
        wire.b = moved.go(wire.b);
        left.push_back(wire);
        leftNet.push_back(wireNet[w]);
    }
    for (std::size_t p = 0; p < now.size() && p < before.size(); ++p) points.push_back({now[p], netAt(before[p])});
    Point low = jobs.front().from, high = low;
    for (const WireFinder::Job& job : jobs) {
        for (Point p : {job.from, job.to}) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y)};
        }
    }
    std::vector<std::pair<Point, Point>> bodies;
    for (const SchSymbol& part : sheet.symbols) {
        // The line of a pin, from beside its end to the body.
        for (const SymbolPin& pin : part.symbol.pins) {
            if (pin.hidden || pin.length < kSchematicGrid) continue;
            const int turn = ((pin.angle % 360) + 360) % 360;
            const auto inward = [&](Coord by) {
                return symbolPoint(part, {pin.at.x + (turn == 0 ? by : turn == 180 ? -by : 0), pin.at.y + (turn == 90 ? by : turn == 270 ? -by : 0)});
            };
            const Point p = inward(kSchematicGrid / 2), q = inward(pin.length);
            bodies.push_back({{std::min(p.x, q.x), std::min(p.y, q.y)}, {std::max(p.x, q.x), std::max(p.y, q.y)}});
        }
        if (part.symbol.power || part.symbol.graphics.empty()) continue;
        Point from = part.position, to = part.position;
        for (const SymbolGraphic& graphic : part.symbol.graphics) {
            for (Point corner : graphicCorners(graphic)) {
                const Point q = symbolPoint(part, corner);
                from = {std::min(from.x, q.x), std::min(from.y, q.y)};
                to = {std::max(to.x, q.x), std::max(to.y, q.y)};
            }
        }
        bodies.push_back({from, to});
    }
    for (const SchSheetBox& box : sheet.boxes) {
        // The edges too: a wire leaves a pin straight and does not run along the box.
        bodies.push_back({box.position, {box.position.x + box.width, box.position.y + box.height}});
    }
    const auto length = [](const WireFinder::Job& job) { return std::abs(job.from.x - job.to.x) + std::abs(job.from.y - job.to.y); };
    std::stable_sort(jobs.begin(), jobs.end(), [&](const auto& a, const auto& b) { return length(a) < length(b); });
    // Which line is drawn first decides which finds its way: one that finds none goes to the front, and all begin anew.
    for (int round = 0; round < 8; ++round) {
        WireFinder finder(left, leftNet, points, bodies, jobs.front().to, low, high);
        Schematic tried = sheet;
        tried.wires = left;
        std::size_t failed = jobs.size();
        for (std::size_t j = 0; j < jobs.size(); ++j) {
            if (jobs[j].from == jobs[j].to) continue;
            const std::vector<Point> way = finder.find(jobs[j]);
            if (way.size() < 2) {
                failed = j;
                break;
            }
            for (std::size_t k = 1; k < way.size(); ++k) {
                const SchWire wire{way[k - 1], way[k], false, jobs[j].like.line};
                tried.wires.push_back(wire);
                finder.addWire(wire, jobs[j].net);
            }
        }
        if (failed < jobs.size()) {
            if (failed == 0) return false;   // it had the sheet for itself
            std::rotate(jobs.begin(), jobs.begin() + static_cast<std::ptrdiff_t>(failed), jobs.begin() + static_cast<std::ptrdiff_t>(failed) + 1);
            continue;
        }
        for (const auto& [label, pin] : labels) tried.labels[label].at = now[pin];
        for (const auto& [mark, pin] : marks) tried.noConnects[mark] = now[pin];
        tidyWires(tried);
        if (joinedPins(tried) != joined) return false;
        sheet.wires = std::move(tried.wires);
        sheet.labels = std::move(tried.labels);
        sheet.noConnects = std::move(tried.noConnects);
        return true;
    }
    return false;
}

}  // namespace

void followTurnedPins(Schematic& sheet, int index, const std::vector<Point>& before) {
    const SchSymbol& symbol = sheet.symbols[static_cast<std::size_t>(index)];
    std::vector<Point> now;
    for (const SymbolPin& pin : symbol.symbol.pins) now.push_back(pinPosition(symbol, pin));
    // Looked up first, on the drawing as it was: a pin may land where another one was.
    struct End {
        std::size_t wire;
        bool second;
        std::size_t pin;
    };
    std::vector<End> ends;
    std::vector<std::pair<std::size_t, std::size_t>> labels, marks;
    for (std::size_t p = 0; p < before.size() && p < now.size(); ++p) {
        if (before[p] == now[p]) continue;
        for (std::size_t w = 0; w < sheet.wires.size(); ++w) {
            if (sheet.wires[w].a == before[p]) ends.push_back({w, false, p});
            if (sheet.wires[w].b == before[p]) ends.push_back({w, true, p});
        }
        for (std::size_t l = 0; l < sheet.labels.size(); ++l) {
            if (sheet.labels[l].at == before[p]) labels.push_back({l, p});
        }
        for (std::size_t n = 0; n < sheet.noConnects.size(); ++n) {
            if (sheet.noConnects[n] == before[p]) marks.push_back({n, p});
        }
    }
    bool onAnother = false;   // a pin that stood right on the pin of another part, with no wire between them
    for (std::size_t i = 0; i < sheet.symbols.size() && !onAnother; ++i) {
        if (static_cast<int>(i) == index) continue;
        for (const SymbolPin& pin : sheet.symbols[i].symbol.pins) onAnother = onAnother || has(before, pinPosition(sheet.symbols[i], pin));
    }
    if (ends.empty() && labels.empty() && marks.empty() && !onAnother) return;
    // The sheet as it was, for what was joined then: the pins of the part where they stood.
    Schematic was = sheet;
    {
        SchSymbol& old = was.symbols[static_cast<std::size_t>(index)];
        old.position = {};
        old.rotation = 0;
        old.mirror = false;
        for (std::size_t p = 0; p < old.symbol.pins.size() && p < before.size(); ++p) old.symbol.pins[p].at = before[p];
    }
    const auto joined = joinedPins(was);
    // Many wires seldom fit the plain ways below, and trying them on a big sheet takes long.
    const bool many = ends.size() > 3;
    const Gone turned{{index}, {}, {}, {}};
    if (many && drawTurnedWires(sheet, turned, was, before, now, labels, marks, joined)) return;
    // Each wire end goes to its pin round a corner: one of the two there are, or out from the part first and round
    // it. The ways are tried from the plainest on, all ends the same first, then mixed.
    constexpr int kWays = 4;
    std::vector<std::vector<int>> plans;
    for (int way = 0; way < kWays; ++way) plans.emplace_back(ends.size(), way);
    if (ends.size() > 1 && ends.size() <= 3) {
        const int count = static_cast<int>(std::lround(std::pow(kWays, static_cast<double>(ends.size()))));
        for (int n = 0; n < count; ++n) {
            std::vector<int> plan;
            for (std::size_t e = 0, rest = static_cast<std::size_t>(n); e < ends.size(); ++e, rest /= kWays) plan.push_back(static_cast<int>(rest % kWays));
            plans.push_back(std::move(plan));
        }
        std::stable_sort(plans.begin() + kWays, plans.end(), [](const std::vector<int>& a, const std::vector<int>& b) {
            return std::accumulate(a.begin(), a.end(), 0) < std::accumulate(b.begin(), b.end(), 0);
        });
    }
    // The whole line from a pin to where something else holds it - a branch, a name, another pin: drawn anew when its
    // last piece alone finds no way.
    struct Line {
        std::vector<std::size_t> pieces;
        Point to;
    };
    std::vector<Line> lines;
    for (const End& end : ends) {
        const SchWire& first = sheet.wires[end.wire];
        Line line{{end.wire}, end.second ? first.a : first.b};
        for (int guard = 0; guard < 64; ++guard) {
            std::size_t next = sheet.wires.size(), met = 0;
            for (std::size_t w = 0; w < sheet.wires.size(); ++w) {
                if (std::find(line.pieces.begin(), line.pieces.end(), w) != line.pieces.end() || !on(line.to, sheet.wires[w].a, sheet.wires[w].b)) continue;
                ++met;
                if (sheet.wires[w].a == line.to || sheet.wires[w].b == line.to) next = w;
            }
            const bool held = std::any_of(sheet.labels.begin(), sheet.labels.end(), [&](const SchLabel& l) { return l.at == line.to; }) ||
                              std::any_of(sheet.symbols.begin(), sheet.symbols.end(), [&](const SchSymbol& part) {
                                  return &part != &symbol && std::any_of(part.symbol.pins.begin(), part.symbol.pins.end(), [&](const SymbolPin& pin) { return pinPosition(part, pin) == line.to; });
                              }) ||
                              std::any_of(ends.begin(), ends.end(), [&](const End& other) { return next == other.wire; });
            if (met != 1 || next == sheet.wires.size() || held || sheet.wires[next].bus != first.bus) break;
            const bool named = std::any_of(sheet.labels.begin(), sheet.labels.end(), [&](const SchLabel& l) { return on(l.at, sheet.wires[next].a, sheet.wires[next].b); });
            if (named) break;   // a name written along the piece would lose its wire
            line.pieces.push_back(next);
            line.to = sheet.wires[next].a == line.to ? sheet.wires[next].b : sheet.wires[next].a;
        }
        lines.push_back(std::move(line));
    }
    const bool longer = std::any_of(lines.begin(), lines.end(), [](const Line& line) { return line.pieces.size() > 1; });
    const std::size_t simple = plans.size();
    if (longer) {
        const std::vector<std::vector<int>> again = plans;
        plans.insert(plans.end(), again.begin(), again.end());
    }
    for (std::size_t p = 0; p < plans.size(); ++p) {
        const std::vector<int>& plan = plans[p];
        const bool anew = p >= simple;
        Schematic tried = sheet;
        for (std::size_t e = 0; e < ends.size(); ++e) {
            const End& end = ends[e];
            if (anew) {
                // The pieces shrink to nothing where the line ends; the tidying takes them away.
                for (std::size_t piece : lines[e].pieces) tried.wires[piece].a = tried.wires[piece].b = lines[e].to;
            }
            const SchWire wire = tried.wires[end.wire];
            const Point stays = anew ? lines[e].to : end.second ? wire.a : wire.b;
            const Point pin = now[end.pin];
            Point from = pin;
            if (plan[e] >= 2) {
                const Coord dx = pin.x - symbol.position.x, dy = pin.y - symbol.position.y;
                const Coord step = 2 * kSchematicGrid;
                from = std::abs(dx) >= std::abs(dy) ? Point{pin.x + (dx < 0 ? -step : step), pin.y} : Point{pin.x, pin.y + (dy < 0 ? -step : step)};
                tried.wires.push_back({pin, from, wire.bus, wire.line});
            }
            const bool level = sheet.wires[end.wire].a.y == sheet.wires[end.wire].b.y;
            Point corner = from;
            if (from.x != stays.x && from.y != stays.y) {
                corner = level != (plan[e] % 2 == 1) ? Point{from.x, stays.y} : Point{stays.x, from.y};
                tried.wires.push_back({from, corner, wire.bus, wire.line});
            }
            (end.second ? tried.wires[end.wire].b : tried.wires[end.wire].a) = corner;
        }
        for (const auto& [label, pin] : labels) tried.labels[label].at = now[pin];
        for (const auto& [mark, pin] : marks) tried.noConnects[mark] = now[pin];
        tidyWires(tried);
        if (joinedPins(tried) != joined) continue;
        sheet.wires = std::move(tried.wires);
        sheet.labels = std::move(tried.labels);
        sheet.noConnects = std::move(tried.noConnects);
        return;
    }
    if (!many) drawTurnedWires(sheet, turned, was, before, now, labels, marks, joined);
}

bool keepJoined(Schematic& sheet, const Schematic& was, const std::vector<int>& symbols, const std::vector<int>& boxes, std::vector<char> whole,
                const std::function<Point(Point)>& go, bool anew) {
    if (sheet.symbols.size() != was.symbols.size() || sheet.boxes.size() != was.boxes.size() || sheet.labels.size() != was.labels.size() ||
        sheet.noConnects.size() != was.noConnects.size()) {
        return false;
    }
    const auto joined = joinedPins(was);
    if (!anew && joinedPins(sheet) == joined) return false;
    whole.resize(was.wires.size(), 0);
    // What moves and holds wires: the pins, then the places where something meets a wire that goes as it is.
    std::vector<Point> before;
    const auto add = [&](Point p) {
        if (!has(before, p)) before.push_back(p);
    };
    for (int i : symbols) {
        for (const SymbolPin& pin : was.symbols[static_cast<std::size_t>(i)].symbol.pins) add(pinPosition(was.symbols[static_cast<std::size_t>(i)], pin));
    }
    for (int i : boxes) {
        for (const SheetPin& pin : was.boxes[static_cast<std::size_t>(i)].pins) add(pin.at);
    }
    const auto onWhole = [&](Point p) {
        for (std::size_t w = 0; w < was.wires.size(); ++w) {
            if (whole[w] && !was.wires[w].bus && on(p, was.wires[w].a, was.wires[w].b)) return true;
        }
        return false;
    };
    for (std::size_t w = 0; w < was.wires.size(); ++w) {
        for (Point end : {was.wires[w].a, was.wires[w].b}) {
            if (was.wires[w].bus) {
                if (has(before, end)) return false;   // a bus on a pin is left to who draws it
            } else if (whole[w] || onWhole(end)) {
                add(end);
            }
        }
    }
    for (std::size_t i = 0; i < was.symbols.size(); ++i) {
        if (std::find(symbols.begin(), symbols.end(), static_cast<int>(i)) != symbols.end()) continue;
        for (const SymbolPin& pin : was.symbols[i].symbol.pins) {
            if (const Point p = pinPosition(was.symbols[i], pin); onWhole(p)) add(p);
        }
    }
    std::vector<std::pair<std::size_t, std::size_t>> labels, marks;
    for (std::size_t l = 0; l < was.labels.size(); ++l) {
        const Point at = was.labels[l].at;
        if (sheet.labels[l].at == at) {
            if (onWhole(at)) add(at);   // it stays while its wire goes: a new wire joins them
            continue;
        }
        if (!has(before, at) && !onWhole(at)) return false;   // a name taken to another place on purpose
        add(at);
        labels.push_back({l, static_cast<std::size_t>(std::find(before.begin(), before.end(), at) - before.begin())});
    }
    for (std::size_t n = 0; n < was.noConnects.size(); ++n) {
        const Point at = was.noConnects[n];
        if (sheet.noConnects[n] == at) continue;
        add(at);
        marks.push_back({n, static_cast<std::size_t>(std::find(before.begin(), before.end(), at) - before.begin())});
    }
    // From one thing that moves to another: as it is.
    for (std::size_t w = 0; w < was.wires.size(); ++w) {
        if (!was.wires[w].bus && has(before, was.wires[w].a) && has(before, was.wires[w].b)) whole[w] = 1;
    }
    std::vector<Point> now;
    for (Point p : before) now.push_back(go(p));
    Schematic tried = sheet;
    tried.wires = was.wires;
    if (!drawTurnedWires(tried, Gone{symbols, boxes, whole, go}, was, before, now, labels, marks, joined)) return false;
    sheet = std::move(tried);
    return true;
}

bool keepJoined(Schematic& sheet, const Schematic& was, int box) {
    const std::size_t at = static_cast<std::size_t>(box);
    if (box < 0 || at >= sheet.boxes.size() || at >= was.boxes.size() || sheet.boxes[at].pins.size() != was.boxes[at].pins.size()) return false;
    const auto joined = joinedPins(was);
    if (joinedPins(sheet) == joined) return false;
    std::vector<Point> before, now;
    for (std::size_t p = 0; p < was.boxes[at].pins.size(); ++p) {
        before.push_back(was.boxes[at].pins[p].at);
        now.push_back(sheet.boxes[at].pins[p].at);
    }
    for (const SchWire& wire : was.wires) {
        if (wire.bus && (has(before, wire.a) || has(before, wire.b))) return false;
    }
    Schematic tried = sheet;
    tried.wires = was.wires;
    if (!drawTurnedWires(tried, Gone{{}, {box}, {}, {}}, was, before, now, {}, {}, joined)) return false;
    sheet = std::move(tried);
    return true;
}

int labelDirection(const Schematic& schematic, const SchLabel& label) {
    if (label.rotation >= 0) return ((label.rotation % 360) + 360) % 360 / 90 * 90;
    for (const SchSymbol& symbol : schematic.symbols) {
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pinPosition(symbol, pin) == label.at) {
                Point inner = pin.at;
                switch (((pin.angle % 360) + 360) % 360) {
                    case 0: inner.x += kSchematicGrid; break;
                    case 90: inner.y += kSchematicGrid; break;
                    case 180: inner.x -= kSchematicGrid; break;
                    default: inner.y -= kSchematicGrid; break;
                }
                const Point towards = symbolPoint(symbol, inner);
                return towards.x > label.at.x ? 180 : towards.x < label.at.x ? 0 : towards.y > label.at.y ? 270 : 90;
            }
        }
    }
    // On the end of a wire: away from the wire, so the name does not lie on it. On a wire between its ends:
    // along it.
    bool standing = false, onWire = false;
    for (const SchWire& wire : schematic.wires) {
        const bool atA = wire.a == label.at, atB = wire.b == label.at;
        if (atA || atB) {
            const Point other = atA ? wire.b : wire.a;
            // A plain name is written on the wire when the wire is long enough for it; a flag goes off its end.
            const Coord length = std::abs(other.x - label.at.x) + std::abs(other.y - label.at.y);
            const bool along = !label.global && !label.hierarchical && !wire.bus &&
                               length >= textWidth(label.net, 1'400'000) + 2 * kSchematicGrid;
            if (other.y == label.at.y) return (other.x > label.at.x) == along ? 0 : 180;
            if (other.x == label.at.x) return (other.y > label.at.y) == along ? 90 : 270;
            return other.x > label.at.x ? 180 : 0;
        }
        const bool vertical = wire.a.x == wire.b.x && wire.a.x == label.at.x &&
                              label.at.y > std::min(wire.a.y, wire.b.y) && label.at.y < std::max(wire.a.y, wire.b.y);
        const bool level = wire.a.y == wire.b.y && wire.a.y == label.at.y &&
                           label.at.x > std::min(wire.a.x, wire.b.x) && label.at.x < std::max(wire.a.x, wire.b.x);
        if (vertical) standing = true;
        if (level) onWire = true;
    }
    return standing && !onWire ? 90 : 0;
}

LabelLayout labelLayout(const Schematic& schematic, const SchLabel& label, Coord size) {
    LabelLayout layout;
    layout.direction = labelDirection(schematic, label);
    const double s = static_cast<double>(size);
    // The size is that of the font; its capitals are lower. The room is made for the letters as they are drawn.
    const double capital = s * capHeightEm(strokeFace());
    const double width = static_cast<double>(textWidth(label.net, static_cast<Coord>(std::llround(capital))));
    layout.textWidth = static_cast<Coord>(width);
    layout.capital = static_cast<Coord>(std::llround(capital));
    layout.upright = layout.direction == 90 || layout.direction == 270;
    // u runs from the place the way the name runs, v across it: up beside a level name, left beside a standing one.
    const double ux = layout.direction == 0 ? 1 : layout.direction == 180 ? -1 : 0;
    const double uy = layout.direction == 90 ? 1 : layout.direction == 270 ? -1 : 0;
    const double vx = layout.upright ? -1 : 0, vy = layout.upright ? 0 : 1;
    const auto at = [&](double u, double v) {
        return Point{label.at.x + static_cast<Coord>(std::llround(u * ux + v * vx)), label.at.y + static_cast<Coord>(std::llround(u * uy + v * vy))};
    };
    const double half = 0.75 * s;   // half the height of a flag
    const auto inward = [](LabelShape shape) { return shape == LabelShape::Input || shape == LabelShape::Bidirectional || shape == LabelShape::TriState; };
    const auto outward = [](LabelShape shape) { return shape == LabelShape::Output || shape == LabelShape::Bidirectional || shape == LabelShape::TriState; };
    double textMiddle = 0, textAcross = 0;
    if (label.global) {
        // The flag: a point at the end where the signal goes in, the name between, a point where it goes out.
        const double start = inward(label.shape) ? half : 0;
        const double end = start + 0.5 * s + width + 0.5 * s;
        layout.outline.push_back(inward(label.shape) ? at(0, 0) : at(0, -half));
        if (!inward(label.shape)) layout.outline.push_back(at(0, half));
        layout.outline.push_back(at(start, half));
        layout.outline.push_back(at(end, half));
        if (outward(label.shape)) layout.outline.push_back(at(end + half, 0));
        layout.outline.push_back(at(end, -half));
        layout.outline.push_back(at(start, -half));
        textMiddle = (start + end) / 2;
    } else if (label.hierarchical) {
        // A small sign of the shape, a square of the height of the letters, and the name after it.
        const double h = 0.5 * s, e = 2 * h;
        switch (label.shape) {
            case LabelShape::Input: layout.outline = {at(0, 0), at(h, h), at(e, h), at(e, -h), at(h, -h)}; break;
            case LabelShape::Output: layout.outline = {at(0, h), at(h, h), at(e, 0), at(h, -h), at(0, -h)}; break;
            case LabelShape::Passive: layout.outline = {at(0, h), at(e, h), at(e, -h), at(0, -h)}; break;
            default: layout.outline = {at(0, 0), at(h, h), at(e, 0), at(h, -h)}; break;
        }
        textMiddle = e + 0.4 * s + width / 2;
    } else {
        // A plain name stands on the wire, a little above it, from its place on.
        textMiddle = 0.25 * s + width / 2;
        textAcross = 0.25 * s + capital / 2;
    }
    layout.textCentre = at(textMiddle, textAcross);
    // The room: the outline and the box of the letters.
    std::vector<Point> corners = layout.outline;
    corners.push_back(at(textMiddle - width / 2, textAcross - 0.65 * s));
    corners.push_back(at(textMiddle + width / 2, textAcross + 0.65 * s));
    corners.push_back(label.at);
    layout.low = layout.high = corners.front();
    for (Point p : corners) {
        layout.low = {std::min(layout.low.x, p.x), std::min(layout.low.y, p.y)};
        layout.high = {std::max(layout.high.x, p.x), std::max(layout.high.y, p.y)};
    }
    return layout;
}

const char* labelShapeName(LabelShape shape) {
    switch (shape) {
        case LabelShape::Input: return "input";
        case LabelShape::Output: return "output";
        case LabelShape::TriState: return "tristate";
        case LabelShape::Passive: return "passive";
        default: return "bidirectional";
    }
}

bool labelShapeNamed(const std::string& name, LabelShape& shape) {
    static const std::pair<const char*, LabelShape> names[] = {{"input", LabelShape::Input}, {"output", LabelShape::Output},
        {"bidirectional", LabelShape::Bidirectional}, {"tristate", LabelShape::TriState}, {"tri_state", LabelShape::TriState},
        {"passive", LabelShape::Passive}, {"unspecified", LabelShape::Passive}};
    for (const auto& [n, s] : names) {
        if (name == n) {
            shape = s;
            return true;
        }
    }
    return false;
}

namespace {

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

// Where `what` is in `text`: every start, left to right, without overlap.
std::vector<std::size_t> occurrences(const std::string& text, const std::string& what, const SchFindOptions& options) {
    std::vector<std::size_t> found;
    if (what.empty() || what.size() > text.size()) return found;
    const auto same = [&](std::size_t at) {
        for (std::size_t i = 0; i < what.size(); ++i) {
            if (options.matchCase ? text[at + i] != what[i] : lower(text[at + i]) != lower(what[i])) return false;
        }
        return true;
    };
    if (options.whole) {
        if (text.size() == what.size() && same(0)) found.push_back(0);
        return found;
    }
    for (std::size_t at = 0; at + what.size() <= text.size();) {
        if (same(at)) {
            found.push_back(at);
            at += what.size();
        } else {
            ++at;
        }
    }
    return found;
}

bool replaceIn(std::string& text, const std::string& what, const std::string& with, const SchFindOptions& options) {
    const std::vector<std::size_t> found = occurrences(text, what, options);
    for (auto at = found.rbegin(); at != found.rend(); ++at) {
        text.replace(*at, what.size(), with);
    }
    return !found.empty();
}

void findOn(const Schematic& sheet, std::vector<int>& path, const std::string& what, const SchFindOptions& options, std::vector<SchFound>& found) {
    const auto has = [&](const std::string& text) { return !occurrences(text, what, options).empty(); };
    for (std::size_t i = 0; i < sheet.symbols.size(); ++i) {
        const SchSymbol& symbol = sheet.symbols[i];
        const bool mark = !symbol.reference.empty() && symbol.reference.front() == '#';  // a power symbol: its value is a net name
        if (options.references && !mark && has(symbol.reference)) {
            found.push_back({path, SchFound::Kind::Reference, static_cast<int>(i), symbol.reference, symbol.position});
        }
        if ((mark ? options.netNames : options.values) && has(symbol.value)) {
            found.push_back({path, mark ? SchFound::Kind::NetName : SchFound::Kind::Value, static_cast<int>(i), symbol.value, symbol.position});
        }
        if (options.fields && !mark) {
            if (has(symbol.footprint)) found.push_back({path, SchFound::Kind::Field, static_cast<int>(i), symbol.reference + " footprint: " + symbol.footprint, symbol.position});
            for (const auto& [name, value] : symbol.fields) {
                if (has(value)) found.push_back({path, SchFound::Kind::Field, static_cast<int>(i), symbol.reference + " " + name + ": " + value, symbol.position});
            }
        }
    }
    for (std::size_t i = 0; i < sheet.labels.size() && options.netNames; ++i) {
        if (has(sheet.labels[i].net)) found.push_back({path, SchFound::Kind::NetName, static_cast<int>(i), sheet.labels[i].net, sheet.labels[i].at});
    }
    for (std::size_t i = 0; i < sheet.texts.size() && options.texts; ++i) {
        if (has(sheet.texts[i].text)) found.push_back({path, SchFound::Kind::Text, static_cast<int>(i), sheet.texts[i].text, sheet.texts[i].at});
    }
    for (std::size_t i = 0; i < std::min(sheet.boxes.size(), sheet.children.size()); ++i) {
        path.push_back(static_cast<int>(i));
        findOn(sheet.children[i], path, what, options, found);
        path.pop_back();
    }
}

int replaceOn(Schematic& sheet, const std::string& what, const std::string& with, const SchFindOptions& options) {
    int changed = 0;
    for (SchSymbol& symbol : sheet.symbols) {
        const bool mark = !symbol.reference.empty() && symbol.reference.front() == '#';
        if (mark ? options.netNames : options.values) changed += replaceIn(symbol.value, what, with, options);
        if (options.fields && !mark) {
            // Found by the name of the footprint too, so replaced in it; an empty name would take the footprint away.
            std::string footprint = symbol.footprint;
            if (replaceIn(footprint, what, with, options) && !footprint.empty()) {
                symbol.footprint = footprint;
                ++changed;
            }
            for (auto& [name, value] : symbol.fields) changed += replaceIn(value, what, with, options);
        }
    }
    if (options.netNames) {
        for (SchLabel& label : sheet.labels) {
            std::string name = label.net;
            if (replaceIn(name, what, with, options) && !name.empty()) {
                label.net = name;
                ++changed;
            }
        }
        for (SchSheetBox& box : sheet.boxes) {
            for (SheetPin& pin : box.pins) {
                std::string name = pin.name;
                if (replaceIn(name, what, with, options) && !name.empty()) {
                    pin.name = name;
                    ++changed;
                }
            }
        }
    }
    if (options.texts) {
        for (SchText& text : sheet.texts) changed += replaceIn(text.text, what, with, options);
    }
    for (Schematic& child : sheet.children) changed += replaceOn(child, what, with, options);
    return changed;
}

}  // namespace

std::vector<SchFound> findInSchematic(const Schematic& root, const std::string& what, const SchFindOptions& options) {
    std::vector<SchFound> found;
    std::vector<int> path;
    findOn(root, path, what, options, found);
    return found;
}

std::vector<int> findFootprints(const Board& board, const std::string& what, bool matchCase, bool whole) {
    std::vector<int> found;
    if (what.empty()) return found;
    SchFindOptions options;
    options.matchCase = matchCase;
    options.whole = whole;
    const auto has = [&](const std::string& text) { return !occurrences(text, what, options).empty(); };
    for (std::size_t i = 0; i < board.footprints.size(); ++i) {
        const Footprint& footprint = board.footprints[i];
        bool fits = has(footprint.reference) || has(footprint.value) || has(footprint.name);
        for (const auto& [name, value] : footprint.fields) fits = fits || has(value);
        if (fits) found.push_back(static_cast<int>(i));
    }
    return found;
}

std::vector<int> findNets(const Board& board, const std::string& what, bool matchCase, bool whole) {
    std::vector<int> found;
    if (what.empty()) return found;
    SchFindOptions options;
    options.matchCase = matchCase;
    options.whole = whole;
    for (std::size_t i = 1; i < board.nets.size(); ++i) {
        if (!occurrences(board.nets[i].name, what, options).empty()) found.push_back(static_cast<int>(i));
    }
    return found;
}

std::vector<int> findBoardTexts(const Board& board, const std::string& what, bool matchCase, bool whole) {
    std::vector<int> found;
    if (what.empty()) return found;
    SchFindOptions options;
    options.matchCase = matchCase;
    options.whole = whole;
    for (std::size_t i = 0; i < board.drawings.size(); ++i) {
        if (!board.drawings[i].text.empty() && !occurrences(board.drawings[i].text, what, options).empty()) found.push_back(static_cast<int>(i));
    }
    return found;
}

std::vector<int> findVias(const Board& board, const std::string& what, bool matchCase, bool whole) {
    std::vector<int> found;
    const std::vector<int> nets = findNets(board, what, matchCase, whole);
    for (std::size_t i = 0; i < board.vias.size(); ++i) {
        if (std::find(nets.begin(), nets.end(), board.vias[i].net) != nets.end()) found.push_back(static_cast<int>(i));
    }
    return found;
}

std::vector<int> findTracks(const Board& board, const std::string& what, bool matchCase, bool whole) {
    std::vector<int> found;
    if (what.empty()) return found;
    const std::vector<int> nets = findNets(board, what, matchCase, whole);
    SchFindOptions layerOptions;
    layerOptions.matchCase = matchCase;
    layerOptions.whole = true;  // "Cu" alone would be every layer
    std::vector<bool> layerNamed(static_cast<std::size_t>(std::max(board.copperLayers, 2)), false);
    for (int layer = 0; layer < static_cast<int>(layerNamed.size()); ++layer) {
        layerNamed[static_cast<std::size_t>(layer)] = !occurrences(board.layerName(layer), what, layerOptions).empty();
    }
    // A width: a number of millimetres, with "mm" or without ("0.25", "0,25 mm").
    Coord width = -1;
    {
        std::string number;
        std::size_t at = 0;
        while (at < what.size() && std::isspace(static_cast<unsigned char>(what[at]))) ++at;
        while (at < what.size() && (std::isdigit(static_cast<unsigned char>(what[at])) || what[at] == '.' || what[at] == ',')) {
            number += what[at] == ',' ? '.' : what[at];
            ++at;
        }
        while (at < what.size() && std::isspace(static_cast<unsigned char>(what[at]))) ++at;
        std::string rest = what.substr(at);
        while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.back()))) rest.pop_back();
        if (!number.empty() && std::count(number.begin(), number.end(), '.') <= 1 && number != "." && (rest.empty() || rest == "mm" || rest == "MM")) {
            const double value = std::strtod(number.c_str(), nullptr);
            if (value > 0 && value < 100) width = static_cast<Coord>(std::llround(value * 1e6));
        }
    }
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const Track& track = board.tracks[i];
        if (track.teardrop) continue;
        const bool onLayer = track.layer >= 0 && track.layer < static_cast<int>(layerNamed.size()) && layerNamed[static_cast<std::size_t>(track.layer)];
        const bool ofWidth = width > 0 && std::llabs(track.width - width) <= 500;   // to half a micrometre
        if (onLayer || ofWidth || std::find(nets.begin(), nets.end(), track.net) != nets.end()) found.push_back(static_cast<int>(i));
    }
    return found;
}

std::vector<std::vector<int>> tracksByRoute(const Board& board, const std::vector<int>& tracks) {
    std::vector<std::vector<int>> routes;
    std::vector<bool> wanted(board.tracks.size(), false), done(board.tracks.size(), false);
    for (int index : tracks) {
        if (index >= 0 && index < static_cast<int>(board.tracks.size())) wanted[static_cast<std::size_t>(index)] = true;
    }
    for (int index : tracks) {
        if (index < 0 || index >= static_cast<int>(board.tracks.size()) || done[static_cast<std::size_t>(index)]) continue;
        std::vector<int> route;
        for (std::size_t member : board.routeOf(static_cast<std::size_t>(index)).tracks) {
            if (wanted[member] && !done[member]) done[member] = true, route.push_back(static_cast<int>(member));
        }
        if (!done[static_cast<std::size_t>(index)]) done[static_cast<std::size_t>(index)] = true, route.push_back(index);
        routes.push_back(std::move(route));
    }
    return routes;
}

std::string boardDrawingKind(const FootprintGraphic& drawing) {
    switch (drawing.kind) {
        case FootprintGraphic::Kind::Line: return "line";
        case FootprintGraphic::Kind::Arc: return "arc";
        case FootprintGraphic::Kind::Circle: return "circle";
        case FootprintGraphic::Kind::Polygon: return "polygon";
        case FootprintGraphic::Kind::Text: return "text";
    }
    return "line";
}

std::vector<int> findBoardDrawings(const Board& board, const std::string& what, bool matchCase, bool whole) {
    std::vector<int> found;
    if (what.empty()) return found;
    SchFindOptions options;
    options.matchCase = matchCase;
    options.whole = whole;
    for (std::size_t i = 0; i < board.drawings.size(); ++i) {
        const FootprintGraphic& drawing = board.drawings[i];
        if (drawing.kind == FootprintGraphic::Kind::Text) continue;  // found by what it says
        if (!occurrences(boardDrawingKind(drawing), what, options).empty() || !occurrences(drawLayerName(drawing.layer, drawing.back), what, options).empty()) {
            found.push_back(static_cast<int>(i));
        }
    }
    return found;
}

int replaceBoardTexts(Board& board, const std::string& what, const std::string& with, bool matchCase, bool whole) {
    if (what.empty()) return 0;
    SchFindOptions options;
    options.matchCase = matchCase;
    options.whole = whole;
    int changed = 0;
    for (FootprintGraphic& drawing : board.drawings) {
        if (drawing.kind != FootprintGraphic::Kind::Text) continue;
        std::string text = drawing.text;
        if (replaceIn(text, what, with, options) && !text.empty()) {
            drawing.text = text;
            ++changed;
        }
    }
    return changed;
}

int replaceInSchematic(Schematic& root, const std::string& what, const std::string& with, const SchFindOptions& options,
                       std::map<std::string, std::string>* renamed) {
    if (what.empty()) return 0;
    int changed = 0;
    if (options.references) {
        // All sheets at once: the units of a part stay one part, and two parts never become one.
        std::vector<SchSymbol*> parts;
        std::vector<Schematic*> open{&root};
        while (!open.empty()) {
            Schematic& sheet = *open.back();
            open.pop_back();
            for (SchSymbol& symbol : sheet.symbols) {
                if (!symbol.reference.empty() && symbol.reference.front() != '#') parts.push_back(&symbol);
            }
            for (Schematic& child : sheet.children) open.push_back(&child);
        }
        std::set<std::string> used;
        for (const SchSymbol* part : parts) used.insert(part->reference);
        std::map<std::string, std::string> names;
        for (const std::string& reference : std::set<std::string>(used)) {
            std::string name = reference;
            if (!replaceIn(name, what, with, options) || name.empty() || name.front() == '#' || !used.insert(name).second) continue;
            names[reference] = name;
        }
        for (SchSymbol* part : parts) {
            if (const auto found = names.find(part->reference); found != names.end()) {
                part->reference = found->second;
                ++changed;
            }
        }
        if (renamed) *renamed = names;
    }
    return changed + replaceOn(root, what, with, options);
}

}  // namespace ctrleda::core
