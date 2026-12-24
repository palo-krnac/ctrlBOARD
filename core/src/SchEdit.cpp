#include "ctrlboard/core/SchEdit.h"

#include "ctrlboard/core/StrokeFont.h"

#include <map>
#include <set>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>

namespace ctrlboard::core {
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
    const double width = static_cast<double>(textWidth(label.net, size));
    layout.textWidth = static_cast<Coord>(width);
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
        textAcross = 0.25 * s + s / 2;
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

}  // namespace ctrlboard::core
