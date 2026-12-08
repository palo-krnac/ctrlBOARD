#include "ctrlboard/core/SchEdit.h"

#include <algorithm>
#include <cmath>

namespace ctrlboard::core {
namespace {

bool on(Point p, Point a, Point b) {
    const Coord cross = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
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
    for (bool again = true; again;) {
        again = false;
        for (std::size_t i = 0; i < wires.size() && !again; ++i) {
            for (std::size_t j = i + 1; j < wires.size() && !again; ++j) {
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
                const Coord low = std::min(lowA, lowB), high = std::max(highA, highB);
                first.a = level ? Point{low, first.a.y} : Point{first.a.x, low};
                first.b = level ? Point{high, first.a.y} : Point{first.a.x, high};
                wires.erase(wires.begin() + static_cast<std::ptrdiff_t>(j));
                again = changed = true;
            }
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
    const auto join = [&](Point from, Point to, bool bus) {  // a level and an upright piece from a point that stays
        const Point corner = {to.x, from.y};
        if (!(from == corner)) result.push_back({from, corner, bus});
        if (!(corner == to)) result.push_back({corner, to, bus});
    };
    for (std::size_t i = 0; i < count; ++i) {
        const SchWire& wire = wires[i];
        if (isWhole(i)) {
            result[i].a = shifted(wire.a);
            result[i].b = shifted(wire.b);
            for (Point end : {wire.a, wire.b}) {
                if (has(fixed, end) && !has(anchors, end)) join(end, shifted(end), wire.bus);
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
            result.push_back({{x, moved.y}, {x, stays.y}, wire.bus});
            if (x != stays.x) result.push_back({{x, stays.y}, stays, wire.bus});
        } else {
            const Coord y = toGrid((moved.y + stays.y) / 2);
            otherEnd = {moved.x, y};
            result.push_back({{moved.x, y}, {stays.x, y}, wire.bus});
            if (y != stays.y) result.push_back({{stays.x, y}, stays, wire.bus});
        }
    }
    return result;
}

SymbolTexts symbolTexts(const SchSymbol& symbol) {
    Coord left = symbol.position.x, right = symbol.position.x, top = symbol.position.y, bottom = symbol.position.y;
    for (const SymbolGraphic& graphic : symbol.symbol.graphics) {
        for (Point p : {symbolPoint(symbol, graphic.a), symbolPoint(symbol, graphic.kind == SymbolGraphic::Kind::Circle ? graphic.a : graphic.b)}) {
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
        texts.value = symbol.symbol.name == "GND" ? Point{symbol.position.x, bottom - 1'600'000} : Point{symbol.position.x, top + 500'000};
    } else if (texts.box) {
        texts.reference = {left, top + 600'000};
        texts.value = {left, bottom - 1'800'000};
    } else {
        texts.reference = {right + 800'000, symbol.position.y + 300'000};
        texts.value = {right + 800'000, symbol.position.y - 1'500'000};
    }
    texts.reference = {texts.reference.x + symbol.referenceShift.x, texts.reference.y + symbol.referenceShift.y};
    texts.value = {texts.value.x + symbol.valueShift.x, texts.value.y + symbol.valueShift.y};
    return texts;
}

int labelDirection(const Schematic& schematic, const SchLabel& label) {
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
    return 0;
}

}  // namespace ctrlboard::core
