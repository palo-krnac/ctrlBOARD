#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/core/StrokeFont.h"

#include <sstream>
#include <cmath>
#include <algorithm>
#include <functional>
#include <cctype>
#include <cstdlib>
#include <numeric>
#include <set>

namespace ctrlboard::core {
namespace {

int findRoot(std::vector<int>& parent, int i) {
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

// True when `p` lies on the segment a-b, ends included.
bool onSegment(Point p, Point a, Point b) {
    // Whole numbers, so the test is exact. A sheet is far smaller than the
    // two metres at which these products would no longer fit.
    const double cross = crossOf(a, b, p);
    if (cross != 0) {
        return false;
    }
    return p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) && p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y);
}

// "R12" sorts after "R2".
std::pair<std::string, long> splitReference(const std::string& reference) {
    std::size_t digits = reference.size();
    while (digits > 0 && std::isdigit(static_cast<unsigned char>(reference[digits - 1]))) {
        --digits;
    }
    return {reference.substr(0, digits), digits < reference.size() ? std::atol(reference.c_str() + digits) : 0};
}

SymbolGraphic line(double x1, double y1, double x2, double y2) {
    return {SymbolGraphic::Kind::Line, {fromMm(x1), fromMm(y1)}, {fromMm(x2), fromMm(y2)}, 0, false};
}

SymbolGraphic rect(double x1, double y1, double x2, double y2, bool filled = false) {
    return {SymbolGraphic::Kind::Rect, {fromMm(x1), fromMm(y1)}, {fromMm(x2), fromMm(y2)}, 0, filled};
}

SymbolPin pin(const std::string& number, const std::string& name, double x, double y, int angle, double length = 2.54) {
    return {number, name, {fromMm(x), fromMm(y)}, angle, fromMm(length)};
}

// A two-pin part drawn upright: pin 1 on top, pin 2 at the bottom.
SymbolDef twoPin(const std::string& name, const std::string& prefix, std::vector<SymbolGraphic> graphics) {
    SymbolDef symbol;
    symbol.name = name;
    symbol.prefix = prefix;
    symbol.pins = {pin("1", "", 0, 3.81, 270, 1.27), pin("2", "", 0, -3.81, 90, 1.27)};
    symbol.graphics = std::move(graphics);
    return symbol;
}

}  // namespace

std::vector<Point> graphicCorners(const SymbolGraphic& graphic) {
    if (graphic.kind == SymbolGraphic::Kind::Polygon) return graphic.points;
    if (graphic.kind == SymbolGraphic::Kind::Circle || graphic.kind == SymbolGraphic::Kind::Text) return {graphic.a};
    return {graphic.a, graphic.b};
}

void moveGraphic(SymbolGraphic& graphic, Point by) {
    graphic.a = {graphic.a.x + by.x, graphic.a.y + by.y};
    graphic.b = {graphic.b.x + by.x, graphic.b.y + by.y};
    for (Point& p : graphic.points) p = {p.x + by.x, p.y + by.y};
}

Point arcMiddle(Point a, Point b, Coord bow) {
    const double cx = static_cast<double>(b.x - a.x), cy = static_cast<double>(b.y - a.y);
    const double length = std::hypot(cx, cy);
    if (length <= 0) return a;
    return {static_cast<Coord>(std::llround((a.x + b.x) / 2.0 - cy / length * bow)), static_cast<Coord>(std::llround((a.y + b.y) / 2.0 + cx / length * bow))};
}

Coord arcBow(Point a, Point b, Point through) {
    const double cx = static_cast<double>(b.x - a.x), cy = static_cast<double>(b.y - a.y);
    const double length = std::hypot(cx, cy);
    if (length <= 0) return 0;
    return static_cast<Coord>(std::llround((cx * static_cast<double>(through.y - a.y) - cy * static_cast<double>(through.x - a.x)) / length));
}

std::vector<Point> arcPoints(Point a, Point b, Coord bow) {
    const double cx = static_cast<double>(b.x - a.x), cy = static_cast<double>(b.y - a.y);
    const double length = std::hypot(cx, cy), height = std::abs(static_cast<double>(bow));
    if (length <= 0 || height <= 0) return {a, b};
    const double pi = 3.14159265358979323846;
    const double radius = (length * length / 4 + height * height) / (2 * height);
    const double sign = bow > 0 ? 1.0 : -1.0;
    const Point middle = arcMiddle(a, b, bow);
    // The centre lies from the middle of the arc towards the line, one radius away.
    const double nx = -cy / length * sign, ny = cx / length * sign;
    const double centreX = middle.x - nx * radius, centreY = middle.y - ny * radius;
    const double sweep = 4 * std::atan(2 * height / length);
    const double start = std::atan2(a.y - centreY, a.x - centreX);
    const int steps = std::max(4, static_cast<int>(std::ceil(sweep / (pi / 36))));
    std::vector<Point> points = {a};
    for (int i = 1; i < steps; ++i) {
        const double angle = start - sign * sweep * i / steps;  // to the left of the way: clockwise
        points.push_back({static_cast<Coord>(std::llround(centreX + radius * std::cos(angle))), static_cast<Coord>(std::llround(centreY + radius * std::sin(angle)))});
    }
    points.push_back(b);
    return points;
}

int Schematic::findSymbol(const std::string& reference) const {
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        if (symbols[i].reference == reference) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string Schematic::nextReference(const std::string& prefix) const {
    long highest = 0;
    for (const SchSymbol& symbol : symbols) {
        const auto [text, number] = splitReference(symbol.reference);
        if (text == prefix) {
            highest = std::max(highest, number);
        }
    }
    return prefix + std::to_string(highest + 1);
}

Point symbolPoint(const SchSymbol& symbol, Point local) {
    const Coord x = symbol.mirror ? -local.x : local.x;
    const Coord y = local.y;
    switch (((symbol.rotation % 360) + 360) % 360) {
        case 90: return {symbol.position.x - y, symbol.position.y + x};
        case 180: return {symbol.position.x - x, symbol.position.y - y};
        case 270: return {symbol.position.x + y, symbol.position.y - x};
        default: return {symbol.position.x + x, symbol.position.y + y};
    }
}

SymbolDef symbolUnit(const SymbolDef& symbol, int unit) {
    if (symbol.units <= 1) {
        return symbol;
    }
    SymbolDef one = symbol;
    one.pins.clear();
    one.graphics.clear();
    for (const SymbolPin& pin : symbol.pins) {
        if (pin.unit == 0 || pin.unit == unit) one.pins.push_back(pin);
    }
    for (const SymbolGraphic& graphic : symbol.graphics) {
        if (graphic.unit == 0 || graphic.unit == unit) one.graphics.push_back(graphic);
    }
    return one;
}

std::string referenceText(const SchSymbol& symbol) {
    if (symbol.symbol.units <= 1 || symbol.symbol.power) {
        return symbol.reference;
    }
    // A, B ... Z, then AA, AB.
    std::string letters;
    for (int n = symbol.unit; n > 0; n = (n - 1) / 26) {
        letters.insert(letters.begin(), static_cast<char>('A' + (n - 1) % 26));
    }
    return symbol.reference + letters;
}

SchSymbol makeSchSymbol(const Schematic& schematic, const SymbolDef& symbol, int unit) {
    SchSymbol part;
    part.unit = symbol.units > 1 ? std::clamp(unit, 1, symbol.units) : 1;
    part.symbol = symbolUnit(symbol, part.unit);
    part.reference = schematic.nextReference(symbol.prefix);
    part.footprint = symbol.footprint;
    // As in KiCad: a part whose symbol names no value is valued by the name of its symbol (Conn_01x04).
    part.value = symbol.value.empty() ? symbol.name : symbol.value;
    part.fields = symbol.fields;
    if (symbol.power) {
        part.value = groundNetOf(symbol);
    }
    return part;
}

std::string usualFootprint(const SymbolDef& symbol) {
    if (symbol.power || symbol.units > 1 || symbol.pins.size() != 2) return {};
    const auto numbered = [&](const char* number) { return symbol.pins[0].number == number || symbol.pins[1].number == number; };
    if (!numbered("1") || !numbered("2")) return {};
    // "Device:R_Small_US" is an R; "R_Potentiometer" or "C_Polarized" is something else.
    std::string name = symbol.name.substr(symbol.name.rfind(':') == std::string::npos ? 0 : symbol.name.rfind(':') + 1);
    std::string kind;
    for (std::size_t from = 0; from <= name.size();) {
        const std::size_t to = std::min(name.find('_', from), name.size());
        const std::string word = name.substr(from, to - from);
        if (from == 0) {
            if (word != "R" && word != "C" && word != "L" && word != "D" && word != "LED") return {};
            kind = word;
        } else if (word != "Small" && word != "US" && word != "Filled" && word != "ALT" && word != "Schottky" && word != "Zener") {
            return {};
        }
        from = to + 1;
    }
    return kind + "_0603";
}

Point pinPosition(const SchSymbol& symbol, const SymbolPin& pin) { return symbolPoint(symbol, pin.at); }

namespace {

// A label whose name starts with this mark ties places together without naming the net: the pins of sheet boxes.
constexpr char kTie = '\x01';
// Each sheet of a flattened drawing lies this far from the one before it.
constexpr Coord kSheetPitch = 100'000'000'000;  // 100 m

SchConnectivity flatNets(const Schematic& schematic) {
    SchConnectivity result;

    // Everything that can be part of a net gets a number: pins, then wires, then labels.
    struct PinRef {
        int symbol;
        int pin;
        Point at;
    };
    std::vector<PinRef> pins;
    for (std::size_t s = 0; s < schematic.symbols.size(); ++s) {
        for (std::size_t p = 0; p < schematic.symbols[s].symbol.pins.size(); ++p) {
            pins.push_back({static_cast<int>(s), static_cast<int>(p),
                            pinPosition(schematic.symbols[s], schematic.symbols[s].symbol.pins[p])});
        }
    }
    const int pinCount = static_cast<int>(pins.size());
    const int wireCount = static_cast<int>(schematic.wires.size());
    const int labelCount = static_cast<int>(schematic.labels.size());
    std::vector<int> parent(pinCount + wireCount + labelCount);
    std::iota(parent.begin(), parent.end(), 0);
    const auto join = [&](int a, int b) { parent[findRoot(parent, a)] = findRoot(parent, b); };
    const auto wireAt = [&](int w) { return pinCount + w; };
    const auto labelAt = [&](int l) { return pinCount + wireCount + l; };

    for (int a = 0; a < pinCount; ++a) {
        for (int b = a + 1; b < pinCount; ++b) {
            if (pins[a].at == pins[b].at) {
                join(a, b);
            }
        }
        for (int w = 0; w < wireCount; ++w) {
            if (!schematic.wires[w].bus && onSegment(pins[a].at, schematic.wires[w].a, schematic.wires[w].b)) {
                join(a, wireAt(w));
            }
        }
    }
    for (int a = 0; a < wireCount; ++a) {
        for (int b = a + 1; b < wireCount; ++b) {
            const SchWire& first = schematic.wires[a];
            const SchWire& second = schematic.wires[b];
            if (first.bus != second.bus) {
                continue;  // a wire does not join a bus by touching it
            }
            if (onSegment(first.a, second.a, second.b) || onSegment(first.b, second.a, second.b) ||
                onSegment(second.a, first.a, first.b) || onSegment(second.b, first.a, first.b)) {
                join(wireAt(a), wireAt(b));
            }
        }
    }
    std::vector<char> labelPlaced(labelCount, 0);
    // Of the ties with one name the first is the pin on the box, the others are net names inside its sheet.
    std::vector<char> outerEnd(labelCount, 0);
    std::set<std::string> seenTies;
    for (int l = 0; l < labelCount; ++l) {
        const std::string& name = schematic.labels[l].net;
        outerEnd[l] = !name.empty() && name.front() == kTie && seenTies.insert(name).second;
    }
    for (int l = 0; l < labelCount; ++l) {
        const Point at = schematic.labels[l].at;
        for (int p = 0; p < pinCount; ++p) {
            if (pins[p].at == at) {
                join(labelAt(l), p);
                labelPlaced[l] = 1;
            }
        }
        for (int w = 0; w < wireCount; ++w) {
            if (onSegment(at, schematic.wires[w].a, schematic.wires[w].b)) {
                join(labelAt(l), wireAt(w));
                labelPlaced[l] = 1;
            }
        }
        if (!labelPlaced[l]) {
            const std::string& name = schematic.labels[l].net;
            if (name.empty() || name.front() != kTie) {
                result.problems.push_back({"loose_label", "label " + name + " is not on a wire or a pin", at});
            } else if (outerEnd[l]) {
                result.problems.push_back({"sheet_pin_open", "pin " + name.substr(name.rfind('/') + 1) + " of the sheet " +
                                           name.substr(1, name.rfind('/') - 1) + " is not connected", at});
            } else {
                result.problems.push_back({"loose_label", "label " + name.substr(name.rfind('/') + 1) + " is not on a wire or a pin", at});
            }
        }
    }

    // Names join what carries them: labels and the pins of power symbols.
    std::map<std::string, int> named;
    const auto joinName = [&](const std::string& name, int element) {
        const auto [it, isNew] = named.try_emplace(name, element);
        if (!isNew) {
            join(element, it->second);
        }
    };
    for (int l = 0; l < labelCount; ++l) {
        joinName(schematic.labels[l].net, labelAt(l));
    }
    for (int p = 0; p < pinCount; ++p) {
        const SchSymbol& symbol = schematic.symbols[pins[p].symbol];
        if (symbol.symbol.power && !symbol.value.empty()) {
            joinName(symbol.value, p);
        }
    }

    // Gather each group.
    struct Group {
        std::set<std::string> names;
        std::set<std::string> ties;  // names of sheet pins: a name of last resort
        std::vector<int> realPins;
        bool wired = false;  // more than a lone pin: a wire, a label or a power symbol
        bool powered = false;  // a power symbol sits on it
    };
    std::map<int, Group> groups;
    for (int p = 0; p < pinCount; ++p) {
        const SchSymbol& symbol = schematic.symbols[pins[p].symbol];
        Group& group = groups[findRoot(parent, p)];
        if (symbol.symbol.power) {
            group.powered = true;
            if (!symbol.value.empty()) {
                group.names.insert(symbol.value);
            }
            group.wired = true;
        } else {
            group.realPins.push_back(p);
        }
    }
    for (int w = 0; w < wireCount; ++w) {
        groups[findRoot(parent, wireAt(w))].wired = true;
    }
    for (int l = 0; l < labelCount; ++l) {
        Group& group = groups[findRoot(parent, labelAt(l))];
        const std::string& name = schematic.labels[l].net;
        if (!name.empty() && name.front() == kTie) {
            group.ties.insert(name.substr(1));
        } else {
            group.names.insert(name);
        }
        group.wired = true;
    }

    const auto pinLess = [&](int a, int b) {
        const SchSymbol& sa = schematic.symbols[pins[a].symbol];
        const SchSymbol& sb = schematic.symbols[pins[b].symbol];
        const auto ka = std::make_pair(splitReference(sa.reference), splitReference(sa.symbol.pins[pins[a].pin].number));
        const auto kb = std::make_pair(splitReference(sb.reference), splitReference(sb.symbol.pins[pins[b].pin].number));
        return ka < kb;
    };
    std::map<int, std::vector<int>> wiresOf;
    std::map<int, std::vector<Point>> placesOf;
    for (int w = 0; w < wireCount; ++w) wiresOf[findRoot(parent, wireAt(w))].push_back(w);
    for (int p = 0; p < pinCount; ++p) placesOf[findRoot(parent, p)].push_back(pins[p].at);
    for (int l = 0; l < labelCount; ++l) placesOf[findRoot(parent, labelAt(l))].push_back(schematic.labels[l].at);
    for (auto& [root, group] : groups) {
        if (group.realPins.empty()) {
            continue;
        }
        std::sort(group.realPins.begin(), group.realPins.end(), pinLess);
        const PinRef& first = pins[group.realPins.front()];
        const SchSymbol& firstSymbol = schematic.symbols[first.symbol];
        if (group.realPins.size() == 1 && group.names.empty() && group.ties.empty()) {
            // A pin joined to nothing, or to a wire that leads nowhere.
            if (std::find(schematic.noConnects.begin(), schematic.noConnects.end(), first.at) != schematic.noConnects.end()) {
                continue;  // left open on purpose
            }
            if (firstSymbol.symbol.pins[first.pin].type == PinType::NoConnect) {
                continue;  // a pin that must stay open (NC) is right as it is
            }
            result.problems.push_back({"unconnected_pin",
                "pin " + firstSymbol.reference + "." + firstSymbol.symbol.pins[first.pin].number + " is not connected", first.at});
            continue;
        }
        SchNet net;
        net.wires = wiresOf[root];
        net.places = placesOf[root];
        if (!group.names.empty()) {
            net.name = *group.names.begin();
            if (group.names.size() > 1) {
                std::string all;
                for (const std::string& name : group.names) {
                    all += (all.empty() ? "" : ", ") + name;
                }
                result.problems.push_back({"two_names", "one net has several names: " + all + "; it is called " + net.name, first.at});
            }
        } else if (!group.ties.empty()) {
            net.name = *group.ties.begin();
        } else {
            net.name = "Net-(" + firstSymbol.reference + "-" + firstSymbol.symbol.pins[first.pin].number + ")";
        }
        // The electrical check, by the types of the pins on the net.
        std::vector<std::string> outputs, supplies, inputs, supplied, open;
        bool driven = group.powered;
        bool through = false;  // a passive part is on the net: a supply may come through it (a diode, a ferrite, a connector)
        if (group.powered) {
            supplies.push_back(net.name);     // a power symbol stands for the supply itself
        }
        for (int p : group.realPins) {
            const SchSymbol& symbol = schematic.symbols[pins[p].symbol];
            const SymbolPin& pin = symbol.symbol.pins[pins[p].pin];
            net.pins.emplace_back(symbol.reference, pin.number);
            const std::string name = symbol.reference + "." + pin.number;
            switch (pin.type) {
                case PinType::Output: outputs.push_back(name); driven = true; break;
                case PinType::PowerOut: outputs.push_back(name); supplies.push_back(name); driven = true; break;
                case PinType::Input: inputs.push_back(name); break;
                case PinType::PowerIn: supplied.push_back(name); break;
                case PinType::NoConnect: open.push_back(name); break;
                case PinType::Passive: driven = true; through = true; break;
                default: driven = true; break;  // passive, bidirectional, open collector, unspecified: may drive
            }
        }
        const auto list = [](const std::vector<std::string>& names) {
            std::string all;
            for (const std::string& name : names) {
                all += (all.empty() ? "" : ", ") + name;
            }
            return all;
        };
        if (outputs.size() > 1) {
            result.problems.push_back({"output_conflict", "outputs drive one net: " + list(outputs) + " on " + net.name, first.at});
        }
        if (!supplied.empty() && supplies.empty() && !through) {
            result.problems.push_back({"power_not_driven", "nothing supplies " + net.name + ": " + list(supplied) +
                " need a supply output or a power symbol", first.at});
        }
        if (!inputs.empty() && !driven && supplied.empty()) {
            result.problems.push_back({"input_not_driven", "nothing drives " + net.name + ": only inputs " + list(inputs), first.at});
        }
        if (!open.empty() && group.realPins.size() > 1) {
            result.problems.push_back({"no_connect_connected", list(open) + " must stay open but is wired to " + net.name, first.at});
        }
        result.nets.push_back(net);
    }
    std::sort(result.nets.begin(), result.nets.end(), [](const SchNet& a, const SchNet& b) { return a.name < b.name; });

    // A wire that enters a named bus must carry the name of one of the nets of that bus.
    for (int w = 0; w < wireCount; ++w) {
        if (schematic.wires[w].bus) {
            continue;
        }
        for (Point end : {schematic.wires[w].a, schematic.wires[w].b}) {
            for (int bus = 0; bus < wireCount; ++bus) {
                if (!schematic.wires[bus].bus || !onSegment(end, schematic.wires[bus].a, schematic.wires[bus].b)) {
                    continue;
                }
                std::set<std::string> members;
                std::string busName;
                const int busRoot = findRoot(parent, wireAt(bus)), wireRoot = findRoot(parent, wireAt(w));
                bool named = false, member = false;
                for (int l = 0; l < labelCount; ++l) {
                    if (findRoot(parent, labelAt(l)) != busRoot) continue;
                    const std::string& full = schematic.labels[l].net;
                    const std::string own = full.substr(full.rfind('/') == std::string::npos ? (!full.empty() && full.front() == kTie ? 1 : 0) : full.rfind('/') + 1);
                    for (const std::string& name : busMembers(own)) members.insert(name);
                    if (!busMembers(own).empty()) busName = own;
                }
                if (members.empty()) {
                    continue;  // a bus without a name is a drawing only
                }
                for (int l = 0; l < labelCount; ++l) {
                    if (findRoot(parent, labelAt(l)) != wireRoot) continue;
                    const std::string& full = schematic.labels[l].net;
                    named = true;
                    member = member || members.count(full.substr(full.rfind('/') == std::string::npos ? 0 : full.rfind('/') + 1)) > 0;
                }
                if (!member) {
                    result.problems.push_back({"bus_member", named ? "the wire enters the bus " + busName + " but its net name is not one of the bus"
                                                                   : "the wire enters the bus " + busName + " without a net name", end});
                }
                break;
            }
        }
    }

    // A net name lying where two wires cross (neither ending there): which wire it names cannot be told; KiCad
    // warns of it.
    for (int l = 0; l < labelCount; ++l) {
        const Point at = schematic.labels[l].at;
        int through = 0;
        for (int w = 0; w < wireCount; ++w) {
            const SchWire& wire = schematic.wires[w];
            if (!wire.bus && onSegment(at, wire.a, wire.b) && !(wire.a == at) && !(wire.b == at)) ++through;
        }
        if (through >= 2) {
            result.problems.push_back({"label_multiple_wires", "the net name " + schematic.labels[l].net + " lies where wires cross", at});
        }
    }

    // Wire ends that touch nothing.
    for (int w = 0; w < wireCount; ++w) {
        if (schematic.wires[w].bus) {
            continue;
        }
        for (Point end : {schematic.wires[w].a, schematic.wires[w].b}) {
            bool touches = false;
            for (int p = 0; p < pinCount && !touches; ++p) {
                touches = pins[p].at == end;
            }
            for (int other = 0; other < wireCount && !touches; ++other) {
                touches = other != w && onSegment(end, schematic.wires[other].a, schematic.wires[other].b);
            }
            // A wire that carries a net name may end freely: the name is where it goes on.
            for (int l = 0; l < labelCount && !touches; ++l) {
                touches = onSegment(schematic.labels[l].at, schematic.wires[w].a, schematic.wires[w].b);
            }
            if (!touches) {
                result.problems.push_back({"dangling_wire", "a wire ends on nothing", end});
            }
        }
    }

    // The units of one part share its reference; anything else with the same reference is a mistake.
    std::map<std::string, std::pair<std::string, std::set<int>>> seen;  // reference -> symbol name, units placed
    std::set<std::string> reported;
    for (const SchSymbol& symbol : schematic.symbols) {
        if (symbol.symbol.power) {
            continue;
        }
        // As KiCad: U1 and u1 are one reference (the board and the fabrication files cannot tell them apart).
        std::string key = symbol.reference;
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        const auto found = seen.find(key);
        if (found == seen.end()) {
            seen[key] = {symbol.symbol.name, {symbol.unit}};
        } else {
            const bool otherUnit = symbol.symbol.units > 1 && found->second.first == symbol.symbol.name && found->second.second.insert(symbol.unit).second;
            if (!otherUnit && reported.insert(key).second) {
                result.problems.push_back({"duplicate_reference", "the reference " + symbol.reference + " is used more than once", symbol.position});
            }
        }
        // A mark that is no part of the board (its reference begins with '#') needs no footprint.
        if (symbol.footprint.empty() && !(!symbol.reference.empty() && symbol.reference.front() == '#')) {
            result.problems.push_back({"no_footprint", symbol.reference + " has no footprint", symbol.position});
        }
    }
    return result;
}

// Puts one sheet and those below it into the flat drawing.
void flattenInto(const Schematic& sheet, const std::string& path, Schematic& flat, int& counter, std::vector<SchProblem>& problems) {
    const Coord shift = counter * kSheetPitch;
    const auto moved = [&](Point p) { return Point{p.x + shift, p.y}; };
    for (SchSymbol symbol : sheet.symbols) {
        symbol.position = moved(symbol.position);
        flat.symbols.push_back(symbol);
    }
    for (SchWire wire : sheet.wires) {
        wire.a = moved(wire.a);
        wire.b = moved(wire.b);
        flat.wires.push_back(wire);
    }
    for (Point at : sheet.noConnects) {
        flat.noConnects.push_back(moved(at));
    }
    // The pins by which this sheet is seen from above are in flat.labels already, as ties named path/pin.
    std::set<std::string> ownPins;
    for (const SchLabel& tie : flat.labels) {
        if (!path.empty() && tie.net.size() > path.size() + 2 && tie.net.front() == kTie &&
            tie.net.compare(1, path.size() + 1, path + "/") == 0 && tie.net.find('/', path.size() + 2) == std::string::npos) {
            ownPins.insert(tie.net.substr(path.size() + 2));
        }
    }
    // A pin that carries a bus brings every net of the bus into the sheet.
    std::set<std::string> busPins;
    for (const std::string& pin : std::set<std::string>(ownPins)) {
        for (const std::string& member : busMembers(pin)) {
            ownPins.insert(member);
            busPins.insert(member);
        }
    }
    std::set<std::string> used;
    for (SchLabel label : sheet.labels) {
        label.at = moved(label.at);
        // A hierarchical name goes out of its sheet only through a pin of the same name on the sheet's box.
        if (label.hierarchical && !ownPins.count(label.net)) {
            problems.push_back({"hierarchical_label_unconnected",
                                path.empty() ? "the hierarchical net name " + label.net + " is on the top sheet, which has no box to lead to"
                                             : "the sheet " + path + " has no pin " + label.net + " for its hierarchical net name",
                                label.at, path});
        }
        if (label.global) {
            flat.labels.push_back(label);  // the same name on every sheet: it is not told apart by the sheet
        } else if (ownPins.count(label.net)) {
            used.insert(label.net);
            // The inner end of a pin: joined to the outer end by the same tie name.
            flat.labels.push_back({std::string(1, kTie) + path + "/" + label.net, label.at});
        } else {
            label.net = path.empty() ? label.net : path + "/" + label.net;
            flat.labels.push_back(label);
        }
    }
    for (const std::string& pin : ownPins) {
        if (!used.count(pin) && !busPins.count(pin)) {
            problems.push_back({"sheet_pin_unused", "the sheet " + path + " has no net name " + pin + " for its pin", {}, path});
        }
    }
    const std::size_t count = std::min(sheet.boxes.size(), sheet.children.size());
    // First the outer ends of all pins of this sheet's boxes, then the sheets themselves.
    for (std::size_t i = 0; i < count; ++i) {
        const std::string below = path.empty() ? sheet.boxes[i].name : path + "/" + sheet.boxes[i].name;
        for (const SheetPin& pin : sheet.boxes[i].pins) {
            flat.labels.push_back({std::string(1, kTie) + below + "/" + pin.name, moved(pin.at)});
            // A bus on the pin: each of its nets goes in by its name, from where that name is on this sheet.
            for (const std::string& member : busMembers(pin.name)) {
                for (const SchLabel& label : sheet.labels) {
                    if (label.net == member) {
                        flat.labels.push_back({std::string(1, kTie) + below + "/" + member, moved(label.at)});
                        break;
                    }
                }
            }
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::string below = path.empty() ? sheet.boxes[i].name : path + "/" + sheet.boxes[i].name;
        ++counter;
        flattenInto(sheet.children[i], below, flat, counter, problems);
    }
}

void collectPaths(const Schematic& sheet, std::vector<int>& path, std::vector<std::vector<int>>& paths) {
    paths.push_back(path);
    for (std::size_t i = 0; i < std::min(sheet.boxes.size(), sheet.children.size()); ++i) {
        path.push_back(static_cast<int>(i));
        collectPaths(sheet.children[i], path, paths);
        path.pop_back();
    }
}

}  // namespace

namespace {

// The box at the head of the group of sheets that repeat one another.
int groupHead(const Schematic& sheet, int box) {
    for (int guard = 0; guard < 64; ++guard) {
        const std::string& of = sheet.boxes[static_cast<std::size_t>(box)].copyOf;
        int next = -1;
        for (std::size_t i = 0; i < sheet.boxes.size() && !of.empty(); ++i) {
            if (sheet.boxes[i].name == of && static_cast<int>(i) != box) next = static_cast<int>(i);
        }
        if (next < 0) return box;
        box = next;
    }
    return box;
}

// Every part of the sheet gets a number of its own.
void numberParts(Schematic& sheet) {
    std::set<int> seen;
    int highest = 0;
    for (const SchSymbol& symbol : sheet.symbols) highest = std::max(highest, symbol.id);
    for (SchSymbol& symbol : sheet.symbols) {
        if (symbol.id <= 0 || !seen.insert(symbol.id).second) {
            symbol.id = ++highest;
            seen.insert(symbol.id);
        }
    }
}

// Makes `target` the same drawing as `source`; parts known by their number keep the reference they have
// on the target. Parts that are new there are left without a reference and gathered in `fresh`.
void repeatInto(Schematic& source, Schematic& target) {
    numberParts(source);
    // A sheet that was never paired but has the same parts in the same order (two uses of one file,
    // read one after the other) is paired by that order.
    if (target.symbols.size() == source.symbols.size() &&
        std::all_of(target.symbols.begin(), target.symbols.end(), [](const SchSymbol& symbol) { return symbol.id == 0; })) {
        bool same = true;
        for (std::size_t i = 0; i < source.symbols.size() && same; ++i) {
            same = source.symbols[i].symbol.name == target.symbols[i].symbol.name;
        }
        for (std::size_t i = 0; i < source.symbols.size() && same; ++i) {
            target.symbols[i].id = source.symbols[i].id;
        }
    }
    std::map<int, std::string> references;
    for (const SchSymbol& symbol : target.symbols) {
        if (symbol.id > 0) references.emplace(symbol.id, symbol.reference);
    }
    Schematic made = source;
    for (SchSymbol& symbol : made.symbols) {
        const auto known = references.find(symbol.id);
        symbol.reference = known != references.end() ? known->second : std::string();
    }
    // A part in more units has one reference: a new unit takes that of the units already there.
    for (std::size_t i = 0; i < made.symbols.size(); ++i) {
        if (!made.symbols[i].reference.empty()) continue;
        for (std::size_t other = 0; other < made.symbols.size(); ++other) {
            if (other != i && source.symbols[other].reference == source.symbols[i].reference && !made.symbols[other].reference.empty() &&
                source.symbols[i].symbol.units > 1) {
                made.symbols[i].reference = made.symbols[other].reference;
                break;
            }
        }
    }
    // The sheets inside go the same way, each into the one of the same name.
    for (std::size_t i = 0; i < std::min(made.boxes.size(), made.children.size()); ++i) {
        Schematic inner;
        for (std::size_t old = 0; old < std::min(target.boxes.size(), target.children.size()); ++old) {
            if (target.boxes[old].name == made.boxes[i].name) inner = target.children[old];
        }
        repeatInto(source.children[i], inner);
        made.children[i] = inner;
    }
    target = made;
}

bool anyRepeats(const Schematic& sheet) {
    for (const SchSheetBox& box : sheet.boxes) {
        if (!box.copyOf.empty()) return true;
    }
    return std::any_of(sheet.children.begin(), sheet.children.end(), anyRepeats);
}

// Parts left without a reference get the next free one of the whole drawing.
void nameFresh(Schematic& root, Schematic& sheet) {
    for (std::size_t i = 0; i < sheet.symbols.size(); ++i) {
        if (!sheet.symbols[i].reference.empty()) continue;
        const std::string prefix = sheet.symbols[i].symbol.prefix.empty() ? "U" : sheet.symbols[i].symbol.prefix;
        const std::string reference = flattenSchematic(root).nextReference(prefix);
        sheet.symbols[i].reference = reference;
    }
    for (Schematic& child : sheet.children) nameFresh(root, child);
}

void repeatAll(Schematic& sheet) {
    const std::size_t count = std::min(sheet.boxes.size(), sheet.children.size());
    for (std::size_t i = 0; i < count; ++i) {
        const int head = groupHead(sheet, static_cast<int>(i));
        if (head == static_cast<int>(i)) continue;
        repeatInto(sheet.children[static_cast<std::size_t>(head)], sheet.children[i]);
        // The pins of the box follow the box it repeats: the same names at the same places on it.
        // A pin that stays keeps where it was put on this box, so wires drawn to it hold. A pin added
        // to this box goes to the first one too, and from there to all.
        SchSheetBox& from = sheet.boxes[static_cast<std::size_t>(head)];
        SchSheetBox& box = sheet.boxes[i];
        for (const SheetPin& pin : box.pins) {
            if (std::none_of(from.pins.begin(), from.pins.end(), [&](const SheetPin& own) { return own.name == pin.name; })) {
                SheetPin copied = pin;
                copied.at = {pin.at.x - box.position.x + from.position.x, pin.at.y - box.position.y + from.position.y};
                from.pins.push_back(copied);
            }
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const int head = groupHead(sheet, static_cast<int>(i));
        if (head == static_cast<int>(i)) continue;
        const SchSheetBox& from = sheet.boxes[static_cast<std::size_t>(head)];
        SchSheetBox& box = sheet.boxes[i];
        std::vector<SheetPin> pins;
        for (const SheetPin& pin : from.pins) {
            const auto had = std::find_if(box.pins.begin(), box.pins.end(), [&](const SheetPin& own) { return own.name == pin.name; });
            SheetPin copied = pin;
            if (had != box.pins.end()) {
                copied.at = had->at;   // where it was put on this box; the shape follows the first box
            } else {
                copied.at = {pin.at.x - from.position.x + box.position.x, pin.at.y - from.position.y + box.position.y};
            }
            pins.push_back(copied);
        }
        box.pins = pins;
        box.width = std::max(box.width, from.width);
        box.height = std::max(box.height, from.height);
    }
    for (Schematic& child : sheet.children) repeatAll(child);
}

}  // namespace

bool renameSheetBox(Schematic& sheet, int box, const std::string& name) {
    if (box < 0 || box >= static_cast<int>(sheet.boxes.size()) || name.empty()) return false;
    const std::string old = sheet.boxes[static_cast<std::size_t>(box)].name;
    if (old == name) return true;
    for (const SchSheetBox& other : sheet.boxes) {
        if (other.name == name) return false;
    }
    sheet.boxes[static_cast<std::size_t>(box)].name = name;
    for (SchSheetBox& other : sheet.boxes) {
        if (other.copyOf == old) other.copyOf = name;
    }
    if (box < static_cast<int>(sheet.children.size()) && sheet.children[static_cast<std::size_t>(box)].sheet.title == old) {
        sheet.children[static_cast<std::size_t>(box)].sheet.title = name;
    }
    return true;
}

int sheetPinDirection(const SchSheetBox& box, const SheetPin& pin) {
    if (pin.at.x <= box.position.x) return 0;
    if (pin.at.x >= box.position.x + box.width) return 180;
    if (pin.at.y >= box.position.y + box.height) return 270;
    return 90;
}

SchLabel sheetPinLabel(const SchSheetBox& box, const SheetPin& pin) {
    SchLabel label{pin.name, pin.at};
    label.hierarchical = true;
    label.rotation = sheetPinDirection(box, pin);
    // Seen from outside an input goes in: its sign points into the box, away from the place, as an output
    // name points away from its wire.
    label.shape = pin.shape == LabelShape::Input ? LabelShape::Output : pin.shape == LabelShape::Output ? LabelShape::Input : pin.shape;
    return label;
}

int syncSheetPins(Schematic& sheet, int index) {
    if (index < 0 || index >= static_cast<int>(sheet.boxes.size()) || index >= static_cast<int>(sheet.children.size())) return -1;
    SchSheetBox& box = sheet.boxes[static_cast<std::size_t>(index)];
    const Schematic& inside = sheet.children[static_cast<std::size_t>(index)];
    // The names inside, each once, in the order they were drawn.
    std::vector<std::pair<std::string, LabelShape>> names;
    for (const SchLabel& label : inside.labels) {
        if (!label.hierarchical) continue;
        if (std::none_of(names.begin(), names.end(), [&](const auto& n) { return n.first == label.net; })) names.push_back({label.net, label.shape});
    }
    int added = 0;
    for (const auto& [name, shape] : names) {
        const auto had = std::find_if(box.pins.begin(), box.pins.end(), [&](const SheetPin& pin) { return pin.name == name; });
        if (had != box.pins.end()) {
            had->shape = shape;
            continue;
        }
        const bool right = shape == LabelShape::Output;
        const Coord x = right ? box.position.x + box.width : box.position.x;
        // The first free place on that edge from the top, one grid step apart; the box grows downwards.
        for (Coord y = box.position.y + box.height - kSchematicGrid;; y -= kSchematicGrid) {
            if (y <= box.position.y) {
                const Coord more = box.position.y - y + kSchematicGrid;
                for (SheetPin& pin : box.pins) {
                    if (pin.at.y == box.position.y) pin.at.y -= more;   // pins on the bottom edge go down with it
                }
                box.position.y -= more;
                box.height += more;
            }
            if (std::none_of(box.pins.begin(), box.pins.end(), [&](const SheetPin& pin) { return pin.at.y == y && pin.at.x == x; })) {
                box.pins.push_back({name, {x, y}, shape});
                ++added;
                break;
            }
        }
    }
    return added;
}

bool removeSheetPin(Schematic& sheet, int box, const std::string& pin) {
    if (box < 0 || box >= static_cast<int>(sheet.boxes.size())) return false;
    const SchSheetBox& picked = sheet.boxes[static_cast<std::size_t>(box)];
    const auto named = [&](const SheetPin& one) { return one.name == pin; };
    if (std::none_of(picked.pins.begin(), picked.pins.end(), named)) return false;
    const std::string head = picked.copyOf.empty() ? picked.name : picked.copyOf;
    for (SchSheetBox& other : sheet.boxes) {
        if (other.name == head || other.copyOf == head) {
            other.pins.erase(std::remove_if(other.pins.begin(), other.pins.end(), named), other.pins.end());
        }
    }
    return true;
}

void repeatSheets(Schematic& root, const std::vector<int>& edited) {
    if (!anyRepeats(root)) {
        return;
    }
    // From the sheet that was changed upwards: each one is carried to the others of its group.
    for (std::size_t depth = edited.size(); depth > 0; --depth) {
        Schematic* above = root.sheetAt(std::vector<int>(edited.begin(), edited.begin() + static_cast<std::ptrdiff_t>(depth) - 1));
        const int index = edited[depth - 1];
        if (!above || index < 0 || index >= static_cast<int>(std::min(above->boxes.size(), above->children.size()))) continue;
        const int head = groupHead(*above, index);
        for (std::size_t other = 0; other < std::min(above->boxes.size(), above->children.size()); ++other) {
            if (static_cast<int>(other) != index && groupHead(*above, static_cast<int>(other)) == head) {
                repeatInto(above->children[static_cast<std::size_t>(index)], above->children[other]);
            }
        }
    }
    repeatAll(root);
    nameFresh(root, root);
}

std::vector<std::string> busMembers(const std::string& name) {
    // A group bus, PREFIX{A B D[0..3]}: the signals named inside, each a net "PREFIX.A"; without a
    // prefix the names stand as they are.
    const std::size_t brace = name.find('{');
    if (brace != std::string::npos && name.size() > brace + 1 && name.back() == '}') {
        const std::string prefix = name.substr(0, brace);
        std::vector<std::string> members;
        std::size_t at = brace + 1;
        const std::size_t end = name.size() - 1;
        while (at < end) {
            while (at < end && name[at] == ' ') ++at;
            std::size_t stop = at;
            while (stop < end && name[stop] != ' ') ++stop;
            if (stop > at) {
                const std::string item = name.substr(at, stop - at);
                const std::vector<std::string> row = busMembers(item);
                for (const std::string& one : row.empty() ? std::vector<std::string>{item} : row) {
                    members.push_back(prefix.empty() ? one : prefix + "." + one);
                }
            }
            at = stop;
        }
        return members;
    }
    const std::size_t open = name.find('['), dots = name.find("..", open == std::string::npos ? 0 : open), close = name.find(']', open == std::string::npos ? 0 : open);
    if (open == std::string::npos || dots == std::string::npos || close == std::string::npos || dots > close || open == 0) {
        return {};
    }
    const std::string from = name.substr(open + 1, dots - open - 1), to = name.substr(dots + 2, close - dots - 2);
    const auto digits = [](const std::string& text) {
        return !text.empty() && text.size() <= 4 && std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    };
    if (!digits(from) || !digits(to)) {
        return {};
    }
    const int first = std::stoi(from), last = std::stoi(to);
    std::vector<std::string> members;
    for (int i = first; first <= last ? i <= last : i >= last; i += first <= last ? 1 : -1) {
        members.push_back(name.substr(0, open) + std::to_string(i) + name.substr(close + 1));
    }
    return members;
}

namespace {

void collectAliases(const Schematic& sheet, std::map<std::string, std::string>& all) {
    for (const auto& [name, members] : sheet.busAliases) {
        all.emplace(name, members);  // the first one found, the one nearest the top, stays
    }
    for (const Schematic& child : sheet.children) {
        collectAliases(child, all);
    }
}

void writeOutAliases(Schematic& sheet, const std::map<std::string, std::string>& aliases) {
    // The bare name of a set stands for its signals only on a bus: a wire may carry the same name as a net.
    const auto onBus = [&](Point at) {
        return std::any_of(sheet.wires.begin(), sheet.wires.end(), [&](const SchWire& wire) { return wire.bus && onSegment(at, wire.a, wire.b); });
    };
    for (SchLabel& label : sheet.labels) {
        if (!aliases.count(label.net) || onBus(label.at)) {
            label.net = writeOutBusAliases(label.net, aliases);
        }
    }
    for (SchSheetBox& box : sheet.boxes) {
        for (SheetPin& pin : box.pins) {
            if (!aliases.count(pin.name) || onBus(pin.at)) {
                pin.name = writeOutBusAliases(pin.name, aliases);
            }
        }
    }
    sheet.busAliases.clear();
    for (Schematic& child : sheet.children) {
        writeOutAliases(child, aliases);
    }
}

// The drawing with the names of sets written out, for finding nets; nullopt-like: false when it uses none.
bool writtenOut(const Schematic& schematic, Schematic& out) {
    const std::map<std::string, std::string> aliases = busAliases(schematic);
    if (aliases.empty()) {
        return false;
    }
    out = schematic;
    writeOutAliases(out, aliases);
    return true;
}

}  // namespace

std::map<std::string, std::string> busAliases(const Schematic& schematic) {
    std::map<std::string, std::string> all;
    collectAliases(schematic, all);
    return all;
}

bool validBusAliasName(const std::string& name) {
    return !name.empty() && name.find_first_of(" \t{}[]") == std::string::npos;
}

void setBusAliases(Schematic& schematic, const std::map<std::string, std::string>& aliases) {
    const std::function<void(Schematic&)> clear = [&](Schematic& sheet) {
        sheet.busAliases.clear();
        for (Schematic& child : sheet.children) clear(child);
    };
    clear(schematic);
    schematic.busAliases = aliases;
}

std::string writeOutBusAliases(const std::string& name, const std::map<std::string, std::string>& aliases) {
    if (aliases.empty() || name.empty()) {
        return name;
    }
    // The words of a set, with the sets it names itself written out too; a set that names itself
    // (straight or round about) is left as the word it is.
    const std::function<std::string(const std::string&, int)> words = [&](const std::string& body, int depth) {
        std::string out, word;
        for (char c : body + " ") {
            if (c != ' ') {
                word += c;
                continue;
            }
            if (word.empty()) continue;
            const auto found = aliases.find(word);
            const std::string piece = found != aliases.end() && depth < 8 ? words(found->second, depth + 1) : word;
            if (!piece.empty()) out += (out.empty() ? "" : " ") + piece;
            word.clear();
        }
        return out;
    };
    const auto whole = aliases.find(name);
    if (whole != aliases.end()) {
        return "{" + words(whole->second, 1) + "}";
    }
    const std::size_t brace = name.find('{');
    if (brace == std::string::npos || name.back() != '}') {
        return name;
    }
    return name.substr(0, brace) + "{" + words(name.substr(brace + 1, name.size() - brace - 2), 0) + "}";
}

Schematic flattenSchematic(const Schematic& schematic) {
    if (schematic.children.empty()) {
        return schematic;
    }
    Schematic flat;
    flat.sheet = schematic.sheet;
    flat.frame = schematic.frame;
    int counter = 0;
    std::vector<SchProblem> ignored;
    flattenInto(schematic, "", flat, counter, ignored);
    return flat;
}

// Two findings of KiCad about global names over the whole schematic: a global name placed only once leads
// nowhere, and a plain name on a sheet spelled as a global name looks joined but is not.
void globalNameProblems(const Schematic& schematic, std::vector<SchProblem>& problems) {
    const std::vector<std::vector<int>> paths = sheetPaths(schematic);
    std::map<std::string, int> globals;
    std::set<std::string> powers;
    for (const std::vector<int>& path : paths) {
        const Schematic* sheet = schematic.sheetAt(path);
        if (!sheet) continue;
        for (const SchLabel& label : sheet->labels) {
            if (label.global) ++globals[label.net];
        }
        for (const SchSymbol& symbol : sheet->symbols) {
            if (symbol.symbol.power && !symbol.value.empty()) powers.insert(symbol.value);
        }
    }
    for (const std::vector<int>& path : paths) {
        const Schematic* sheet = schematic.sheetAt(path);
        if (!sheet) continue;
        const std::string name = sheetPathName(schematic, path);
        for (const SchLabel& label : sheet->labels) {
            if (label.global && globals[label.net] == 1 && !powers.count(label.net)) {
                problems.push_back({"global_label_single", "the global net name " + label.net + " is placed only once", label.at, name});
            }
            if (!label.global && !label.hierarchical && globals.count(label.net) && paths.size() > 1) {
                problems.push_back({"label_local_global", "the net name " + label.net + " is plain here but global elsewhere", label.at, name});
            }
        }
    }
}

SchConnectivity findSchematicNets(const Schematic& schematic) {
    Schematic plain;
    if (writtenOut(schematic, plain)) {
        return findSchematicNets(plain);  // the same drawing, each bus named by its signals
    }
    if (schematic.children.empty()) {
        SchConnectivity result = flatNets(schematic);
        globalNameProblems(schematic, result.problems);
        // A drawing of one sheet has no box for a hierarchical name to lead to.
        for (const SchLabel& label : schematic.labels) {
            if (label.hierarchical) {
                result.problems.push_back({"hierarchical_label_unconnected",
                                           "the hierarchical net name " + label.net + " is on the top sheet, which has no box to lead to", label.at});
            }
        }
        return result;
    }
    Schematic flat;
    int counter = 0;
    std::vector<SchProblem> ownProblems;
    flattenInto(schematic, "", flat, counter, ownProblems);
    SchConnectivity result = flatNets(flat);
    // Each finding goes back to the sheet it is on.
    const std::vector<std::vector<int>> paths = sheetPaths(schematic);
    for (SchProblem& problem : result.problems) {
        const Coord index = (problem.at.x + kSheetPitch / 2) / kSheetPitch - (problem.at.x + kSheetPitch / 2 < 0 ? 1 : 0);
        if (index > 0 && index < static_cast<Coord>(paths.size())) {
            problem.at.x -= index * kSheetPitch;
            problem.sheet = sheetPathName(schematic, paths[static_cast<std::size_t>(index)]);
        }
    }
    result.problems.insert(result.problems.end(), ownProblems.begin(), ownProblems.end());
    globalNameProblems(schematic, result.problems);
    return result;
}

std::vector<SchNetOnSheet> netsOnSheet(const Schematic& root, const std::vector<int>& path) { return netsOnSheet(root, path, findSchematicNets(root)); }

std::vector<SchNetOnSheet> netsOnSheet(const Schematic& root, const std::vector<int>& path, const SchConnectivity& known) {
    std::vector<SchNetOnSheet> result;
    const Schematic* sheet = root.sheetAt(path);
    if (!sheet) return result;
    // The sheets lie one after another in the flat drawing, in the order of sheetPaths(): so do their wires.
    int number = 0, firstWire = 0;
    for (const std::vector<int>& other : sheetPaths(root)) {
        if (other == path) break;
        firstWire += static_cast<int>(root.sheetAt(other)->wires.size());
        ++number;
    }
    const Coord shift = number * kSheetPitch;
    std::map<std::pair<Coord, Coord>, std::vector<std::pair<int, int>>> pinsAt;
    for (std::size_t i = 0; i < sheet->symbols.size(); ++i) {
        for (std::size_t p = 0; p < sheet->symbols[i].symbol.pins.size(); ++p) {
            const Point at = pinPosition(sheet->symbols[i], sheet->symbols[i].symbol.pins[p]);
            pinsAt[{at.x + shift, at.y}].push_back({static_cast<int>(i), static_cast<int>(p)});
        }
    }
    std::map<std::pair<Coord, Coord>, std::vector<int>> labelsAt;
    for (std::size_t i = 0; i < sheet->labels.size(); ++i) labelsAt[{sheet->labels[i].at.x + shift, sheet->labels[i].at.y}].push_back(static_cast<int>(i));
    for (const SchNet& net : known.nets) {
        SchNetOnSheet here;
        here.name = net.name;
        here.pins = net.pins;
        for (int wire : net.wires) {
            if (wire >= firstWire && wire < firstWire + static_cast<int>(sheet->wires.size())) here.wires.push_back(wire - firstWire);
        }
        std::set<std::pair<Coord, Coord>> seen;
        for (Point at : net.places) {
            if (!seen.insert({at.x, at.y}).second) continue;
            if (const auto found = pinsAt.find({at.x, at.y}); found != pinsAt.end()) here.symbolPins.insert(here.symbolPins.end(), found->second.begin(), found->second.end());
            if (const auto found = labelsAt.find({at.x, at.y}); found != labelsAt.end()) here.labels.insert(here.labels.end(), found->second.begin(), found->second.end());
        }
        result.push_back(std::move(here));
    }
    return result;
}

int countSheets(const Schematic& schematic) { return static_cast<int>(sheetPaths(schematic).size()); }

std::vector<std::vector<int>> sheetPaths(const Schematic& schematic) {
    std::vector<std::vector<int>> paths;
    std::vector<int> path;
    collectPaths(schematic, path, paths);
    return paths;
}

std::string sheetPathName(const Schematic& schematic, const std::vector<int>& path) {
    std::string name;
    const Schematic* sheet = &schematic;
    for (int index : path) {
        if (index < 0 || index >= static_cast<int>(std::min(sheet->boxes.size(), sheet->children.size()))) {
            break;
        }
        name += (name.empty() ? "" : "/") + sheet->boxes[static_cast<std::size_t>(index)].name;
        sheet = &sheet->children[static_cast<std::size_t>(index)];
    }
    return name;
}

const Schematic* Schematic::sheetAt(const std::vector<int>& path) const {
    const Schematic* sheet = this;
    for (int index : path) {
        if (index < 0 || index >= static_cast<int>(std::min(sheet->boxes.size(), sheet->children.size()))) {
            return nullptr;
        }
        sheet = &sheet->children[static_cast<std::size_t>(index)];
    }
    return sheet;
}

Schematic* Schematic::sheetAt(const std::vector<int>& path) {
    return const_cast<Schematic*>(static_cast<const Schematic*>(this)->sheetAt(path));
}

int Schematic::addSheet(const SchSheetBox& box) {
    boxes.push_back(box);
    children.resize(boxes.size());
    Schematic& child = children.back();
    child = Schematic{};
    child.frame = frame;
    child.sheet = sheet;
    child.sheet.title = box.name;
    child.sheet.origin = {};
    return static_cast<int>(boxes.size()) - 1;
}

void Schematic::removeSheet(int index) {
    if (index < 0 || index >= static_cast<int>(boxes.size())) {
        return;
    }
    boxes.erase(boxes.begin() + index);
    if (index < static_cast<int>(children.size())) {
        children.erase(children.begin() + index);
    }
}

std::vector<std::string> expandPinNumber(const std::string& number) {
    if (number.size() < 3 || number.front() != '[' || number.back() != ']') {
        return {number};
    }
    std::vector<std::string> pads;
    std::size_t start = 1;
    while (start < number.size() - 1) {
        std::size_t end = number.find(',', start);
        if (end == std::string::npos) {
            end = number.size() - 1;
        }
        const std::string part = number.substr(start, end - start);
        const std::size_t dash = part.find('-');
        const bool range = dash != std::string::npos && dash > 0 && dash + 1 < part.size() &&
                           std::all_of(part.begin(), part.begin() + static_cast<std::ptrdiff_t>(dash), [](unsigned char c) { return std::isdigit(c); }) &&
                           std::all_of(part.begin() + static_cast<std::ptrdiff_t>(dash) + 1, part.end(), [](unsigned char c) { return std::isdigit(c); });
        if (range) {
            const long from = std::atol(part.substr(0, dash).c_str());
            const long to = std::atol(part.substr(dash + 1).c_str());
            for (long pad = from; pad <= to && to - from < 10000; ++pad) {
                pads.push_back(std::to_string(pad));
            }
        } else if (!part.empty()) {
            pads.push_back(part);
        }
        start = end + 1;
    }
    return pads.empty() ? std::vector<std::string>{number} : pads;
}

std::map<std::string, SymbolDef> builtinSymbols() {
    std::map<std::string, SymbolDef> symbols;

    symbols["R"] = twoPin("R", "R", {rect(-1.016, -2.54, 1.016, 2.54)});
    symbols["C"] = twoPin("C", "C", {line(-2.032, 0.762, 2.032, 0.762), line(-2.032, -0.762, 2.032, -0.762),
                                     line(0, 2.54, 0, 0.762), line(0, -2.54, 0, -0.762)});
    // Inductor: four half circles, as in IEC 60617.
    std::vector<SymbolGraphic> coil;
    for (int hump = 0; hump < 4; ++hump) {
        const double centre = 1.905 - 1.27 * hump;
        for (int piece = 0; piece < 8; ++piece) {
            const double a = 3.14159265358979323846 * piece / 8, b = 3.14159265358979323846 * (piece + 1) / 8;
            coil.push_back(line(0.635 * std::sin(a), centre + 0.635 * std::cos(a), 0.635 * std::sin(b), centre + 0.635 * std::cos(b)));
        }
    }
    symbols["L"] = twoPin("L", "L", coil);
    // Diodes: pin 1 is the cathode (K) on top, pin 2 the anode (A) below; current flows upwards.
    const std::vector<SymbolGraphic> diode = {line(-1.27, -1.27, 1.27, -1.27), line(-1.27, -1.27, 0, 1.27), line(1.27, -1.27, 0, 1.27),
                                              line(-1.27, 1.27, 1.27, 1.27), line(0, 2.54, 0, 1.27), line(0, -2.54, 0, -1.27)};
    symbols["D"] = twoPin("D", "D", diode);
    symbols["D"].pins[0].name = "K";
    symbols["D"].pins[1].name = "A";
    std::vector<SymbolGraphic> led = diode;
    led.push_back(line(1.778, 0, 3.048, 1.27));
    led.push_back(line(1.778, -1.016, 3.048, 0.254));
    symbols["LED"] = twoPin("LED", "D", led);
    symbols["LED"].pins[0].name = "K";
    symbols["LED"].pins[1].name = "A";
    // A footprint to start with, so a part reaches the board without a stop on the way: the 0603 chip of its
    // kind from the basic library. Changed in the part's window, as any footprint.
    for (const char* kind : {"R", "C", "L", "LED", "D"}) symbols[kind].footprint = std::string(kind) + "_0603";

    SymbolDef ground;
    ground.name = "GND";
    ground.prefix = "#PWR";
    ground.power = true;
    ground.pins = {pin("1", "", 0, 0, 270, 0)};
    // Ground: one level bar (IEC 60617 S00200, as most schematics draw the ground of the circuit).
    ground.graphics = {line(0, 0, 0, -1.27), line(-1.27, -1.27, 1.27, -1.27)};
    symbols["GND"] = ground;
    // Earth: three bars, each shorter (IEC 60617 S00201); its net is called Earth.
    SymbolDef earth = ground;
    earth.name = "EARTH";
    earth.graphics = {line(0, 0, 0, -1.27), line(-1.27, -1.27, 1.27, -1.27), line(-0.762, -1.778, 0.762, -1.778),
                      line(-0.254, -2.286, 0.254, -2.286)};
    symbols["EARTH"] = earth;

    SymbolDef power;
    power.name = "PWR";
    power.prefix = "#PWR";
    power.power = true;
    power.pins = {pin("1", "", 0, 0, 90, 0)};
    power.graphics = {line(0, 0, 0, 1.27), line(-1.27, 1.27, 1.27, 1.27)};
    symbols["PWR"] = power;
    // Resistors, capacitors, coils, diodes and connectors: their pins neither drive nor need driving.
    for (auto& [symbolName, symbol] : symbols) {
        if (!symbol.power) {
            for (SymbolPin& pin : symbol.pins) {
                pin.type = PinType::Passive;
            }
        }
    }
    return symbols;
}

bool isGroundSymbol(const SymbolDef& symbol) { return symbol.power && (symbol.name == "GND" || symbol.name == "EARTH"); }

std::string groundNetOf(const SymbolDef& symbol) {
    if (!symbol.power) return {};
    if (symbol.name == "GND") return "GND";
    if (symbol.name == "EARTH") return "Earth";
    return {};
}

SymbolDef makeBoxSymbol(const std::string& name, const std::string& prefix, const std::vector<BoxPin>& pins) {
    SymbolDef symbol;
    symbol.name = name;
    symbol.prefix = prefix.empty() ? "U" : prefix;

    std::map<std::string, std::vector<const BoxPin*>> sides;
    std::size_t longest = 1;
    for (const BoxPin& boxPin : pins) {
        const std::string side = (boxPin.side == "right" || boxPin.side == "top" || boxPin.side == "bottom") ? boxPin.side : "left";
        sides[side].push_back(&boxPin);
        longest = std::max(longest, boxPin.name.size());
    }
    const Coord grid = kSchematicGrid;
    // Room for the pin names of both sides, in whole grid steps.
    const Coord acrossPins = static_cast<Coord>(std::max(sides["top"].size(), sides["bottom"].size()) + 1) * grid;
    const Coord forNames = static_cast<Coord>((2 * longest * 1'300'000 + 5'000'000) / grid + 1) * grid;
    Coord halfWidth = std::max<Coord>({2 * grid, acrossPins / 2, forNames / 2});
    halfWidth = (halfWidth / grid + (halfWidth % grid ? 1 : 0)) * grid;
    const Coord rows = static_cast<Coord>(std::max<std::size_t>({sides["left"].size(), sides["right"].size(), 1}));
    Coord halfHeight = ((rows + 1) * grid) / 2;
    halfHeight = (halfHeight / grid + (halfHeight % grid ? 1 : 0)) * grid;

    symbol.graphics.push_back({SymbolGraphic::Kind::Rect, {-halfWidth, -halfHeight}, {halfWidth, halfHeight}, 0, false});
    const auto place = [&](const std::vector<const BoxPin*>& list, bool vertical, int sign) {
        const Coord count = static_cast<Coord>(list.size());
        for (Coord i = 0; i < count; ++i) {
            // Centred on the side, first pin at the top or at the left.
            const Coord along = ((count - 1) * grid) / 2 - i * grid;
            const Coord snapped = (along >= 0 ? (along / grid) : -((-along + grid - 1) / grid)) * grid;
            SymbolPin symbolPin;
            symbolPin.number = list[static_cast<std::size_t>(i)]->number;
            symbolPin.name = list[static_cast<std::size_t>(i)]->name;
            symbolPin.length = grid;
            if (vertical) {  // left or right side
                symbolPin.at = {sign * (halfWidth + grid), snapped};
                symbolPin.angle = sign < 0 ? 0 : 180;
            } else {  // top or bottom
                symbolPin.at = {-snapped, sign * (halfHeight + grid)};
                symbolPin.angle = sign < 0 ? 90 : 270;
            }
            symbol.pins.push_back(symbolPin);
        }
    };
    place(sides["left"], true, -1);
    place(sides["right"], true, 1);
    place(sides["top"], false, 1);
    place(sides["bottom"], false, -1);
    return symbol;
}

// ---- the sheet and its frame --------------------------------------------------

std::vector<FrameTemplate> builtinFrames() {
    FrameTemplate simple;
    simple.lines = {{48, 0, 48, 10, 0.15}};
    simple.texts = {{2, 6.8, "${TITLE}", 3.2, true, false}, {50, 5.9, "ctrlBOARD", 2.6, true, true}};

    FrameTemplate full;
    full.name = "ctrlBOARD full";
    full.margin = 5;
    full.gap = 5;
    full.zones = true;
    full.blockWidth = 120;
    full.blockHeight = 32;
    full.lines = {{0, 8, 120, 8, 0.15},  {0, 18, 120, 18, 0.15}, {0, 25, 120, 25, 0.15}, {84, 0, 84, 8, 0.15},
                  {40, 18, 40, 32, 0.15}, {80, 18, 80, 32, 0.15}};
    const auto caption = [](double x, double y, const char* text) { return FrameText{x, y, text, 1.5, false, false}; };
    full.texts = {caption(1, 2.3, "Company"),  {1, 6.6, "${COMPANY}", 3.0, false, false},
                  {86, 5.6, "ctrlBOARD", 3.0, true, true},
                  caption(1, 10.3, "Title"),   {1, 16.2, "${TITLE}", 4.2, true, false},
                  caption(1, 20.3, "Number"),  {12, 23.4, "${NUMBER}", 2.6, false, false},
                  caption(41, 20.3, "Rev."),   {52, 23.4, "${REV}", 2.6, true, false},
                  caption(81, 20.3, "Date"),   {92, 23.4, "${DATE}", 2.6, false, false},
                  caption(1, 27.3, "Author"),  {12, 30.4, "${AUTHOR}", 2.6, false, false},
                  caption(41, 27.3, "File"),   {52, 30.4, "${FILE}", 2.6, false, false},
                  caption(81, 27.3, "Sheet"),  {92, 30.4, "${SHEET} / ${SHEETS}", 2.6, false, false},
                  caption(105, 27.3, "${PAPER}")};

    // As the title block KiCad draws: four comments over the company and the title, then the paper, the
    // date and the revision, then the file and the sheet.
    FrameTemplate standard;
    standard.name = "Standard";
    standard.margin = 10;
    standard.gap = 2;
    // Numbers along the top and bottom, letters down the sides, every 50 mm, as KiCad's sheet has them.
    standard.zones = true;
    standard.blockWidth = 110;
    standard.blockHeight = 44;
    standard.lines = {{0, 17, 110, 17, 0.15}, {0, 24, 110, 24, 0.15}, {0, 32, 110, 32, 0.15}, {0, 38, 110, 38, 0.15},
                      {30, 32, 30, 38, 0.15}, {80, 32, 80, 38, 0.15}, {70, 38, 70, 44, 0.15}};
    standard.texts = {{1, 3.6, "${COMMENT4}", 1.8, false, false},  {1, 7.6, "${COMMENT3}", 1.8, false, false},
                      {1, 11.6, "${COMMENT2}", 1.8, false, false}, {1, 15.6, "${COMMENT1}", 1.8, false, false},
                      {1, 21.8, "${COMPANY}", 2.4, true, false},
                      caption(1, 26.3, "Title:"),                {12, 30.4, "${TITLE}", 3.0, true, false},
                      {1, 36.2, "Size: ${PAPER}", 1.8, false, false}, {31, 36.2, "Date: ${DATE}", 1.8, false, false},
                      {81, 36.2, "Rev: ${REV}", 1.8, false, false},
                      {1, 42.2, "File: ${FILE}", 1.8, false, false},  {71, 42.2, "Sheet: ${SHEET}/${SHEETS}", 1.8, false, false}};

    FrameTemplate none;
    none.name = "None";
    none.blockWidth = none.blockHeight = 0;
    return {simple, full, standard, none};
}

FrameTemplate builtinFrame(const std::string& name) {
    std::vector<FrameTemplate> frames = builtinFrames();
    for (FrameTemplate& frame : frames) {
        if (frame.name == name) {
            return frame;
        }
    }
    return frames.front();
}

const std::vector<PaperSize>& paperSizes() {
    static const std::vector<PaperSize> sizes = {{"A5", 210, 148},   {"A4", 297, 210},     {"A3", 420, 297},  {"A2", 594, 420},
                                                 {"A1", 841, 594},   {"A0", 1189, 841},    {"Letter", 279.4, 215.9},
                                                 {"Legal", 355.6, 215.9}, {"Tabloid", 431.8, 279.4},
                                                 {"A", 279.4, 215.9},     {"B", 431.8, 279.4},      {"C", 558.8, 431.8},
                                                 {"D", 863.6, 558.8},     {"E", 1117.6, 863.6}};
    return sizes;
}

std::string paperFromKicad(const std::string& name) {
    if (name == "USLetter") return "Letter";
    if (name == "USLegal") return "Legal";
    if (name == "USLedger") return "Tabloid";
    return name;
}

std::pair<double, double> sheetSize(const SheetInfo& sheet) {
    if (sheet.paper == "User") {
        if (sheet.userWidth <= 0 || sheet.userHeight <= 0) return {0, 0};
        const double longer = std::max(sheet.userWidth, sheet.userHeight), shorter = std::min(sheet.userWidth, sheet.userHeight);
        return sheet.landscape ? std::pair{longer, shorter} : std::pair{shorter, longer};
    }
    for (const PaperSize& size : paperSizes()) {
        if (size.name == sheet.paper) {
            return sheet.landscape ? std::pair{size.width, size.height} : std::pair{size.height, size.width};
        }
    }
    return {0, 0};
}

std::string frameText(const std::string& text, const SheetInfo& sheet, const std::string& file, int sheetNumber, int sheetCount) {
    std::string paper = sheet.paper == "auto" ? std::string() : sheet.paper;
    if (sheet.paper == "User") {
        const auto [w, h] = sheetSize(sheet);
        std::ostringstream size;
        size << w << " x " << h << " mm";
        paper = size.str();
    }
    std::vector<std::pair<std::string, std::string>> fields = {
        {"${TITLE}", sheet.title.empty() ? file : sheet.title}, {"${NUMBER}", sheet.number}, {"${REV}", sheet.revision},
        {"${DATE}", sheet.date},  {"${AUTHOR}", sheet.author},  {"${COMPANY}", sheet.company}, {"${FILE}", file},
        {"${PAPER}", paper}, {"${SHEET}", std::to_string(sheetNumber)}, {"${SHEETS}", std::to_string(sheetCount)},
        // The names KiCad gives the same fields, so that its drawing sheets read as they are meant to.
        {"${REVISION}", sheet.revision}, {"${ISSUE_DATE}", sheet.date}, {"${FILENAME}", file}, {"${#}", std::to_string(sheetNumber)},
        {"${##}", std::to_string(sheetCount)}};
    for (int i = 0; i < 9; ++i) {
        fields.push_back({"${COMMENT" + std::to_string(i + 1) + "}", sheet.comments[static_cast<std::size_t>(i)]});
    }
    // The longer names first: ${##} is not read as ${#} and a "#".
    std::stable_sort(fields.begin(), fields.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
    std::string result = text;
    for (const auto& [key, value] : fields) {
        const std::string name = key;
        for (std::size_t at = result.find(name); at != std::string::npos; at = result.find(name, at + value.size())) {
            result.replace(at, name.size(), value);
        }
    }
    return result;
}

}  // namespace ctrlboard::core

namespace ctrlboard::core {

const char* pinTypeName(PinType type) {
    switch (type) {
        case PinType::Input: return "input";
        case PinType::Output: return "output";
        case PinType::Bidirectional: return "bidirectional";
        case PinType::TriState: return "tri_state";
        case PinType::Passive: return "passive";
        case PinType::PowerIn: return "power_in";
        case PinType::PowerOut: return "power_out";
        case PinType::OpenCollector: return "open_collector";
        case PinType::NoConnect: return "no_connect";
        default: return "unspecified";
    }
}

PinType pinTypeFromName(const std::string& name) {
    for (PinType type : {PinType::Input, PinType::Output, PinType::Bidirectional, PinType::TriState, PinType::Passive, PinType::PowerIn,
                         PinType::PowerOut, PinType::OpenCollector, PinType::NoConnect}) {
        if (name == pinTypeName(type)) {
            return type;
        }
    }
    // The names KiCad writes that differ from ours.
    if (name == "open_emitter") return PinType::OpenCollector;
    return PinType::Unspecified;
}

namespace {

// The letters of a reference and its number; -1 when it has none ("R?").
std::pair<std::string, int> lettersAndNumber(const std::string& reference) {
    std::size_t end = reference.size();
    while (end > 0 && reference[end - 1] >= '0' && reference[end - 1] <= '9') {
        --end;
    }
    std::string letters = reference.substr(0, end);
    if (!letters.empty() && letters.back() == '?') {
        letters.pop_back();
    }
    const std::string digits = reference.substr(end);
    return {letters, digits.empty() || digits.size() > 8 ? -1 : std::stoi(digits)};
}

void collectSymbols(Schematic& sheet, std::vector<SchSymbol*>& into, std::vector<int>* sheets = nullptr, int* number = nullptr) {
    int own = 1;
    if (!number) number = &own;
    const int here = *number;
    std::vector<SchSymbol*> mine;
    for (SchSymbol& symbol : sheet.symbols) {
        if (!symbol.symbol.power) {
            mine.push_back(&symbol);
        }
    }
    // Top to bottom in bands of a few grid steps, then left to right; Y grows upwards.
    std::stable_sort(mine.begin(), mine.end(), [](const SchSymbol* a, const SchSymbol* b) {
        const Coord band = kSchematicGrid * 4;
        const Coord rowA = -a->position.y / band - (a->position.y > 0 ? 1 : 0), rowB = -b->position.y / band - (b->position.y > 0 ? 1 : 0);
        return rowA != rowB ? rowA < rowB : a->position.x < b->position.x;
    });
    into.insert(into.end(), mine.begin(), mine.end());
    if (sheets) sheets->insert(sheets->end(), mine.size(), here);
    for (Schematic& child : sheet.children) {
        ++*number;  // the sheets are numbered in this order: the top one, then each one inside the one before
        collectSymbols(child, into, sheets, number);
    }
}

}  // namespace

std::map<std::string, std::string> annotateSchematic(Schematic& schematic, bool all) {
    AnnotateOptions options;
    options.all = all;
    return annotateSchematic(schematic, options);
}

std::map<std::string, std::string> annotateSchematic(Schematic& schematic, const AnnotateOptions& options) {
    std::vector<SchSymbol*> symbols;
    std::vector<int> sheetOf;
    collectSymbols(schematic, symbols, &sheetOf);
    const auto chosen = [&](const SchSymbol* symbol) { return options.only.empty() || options.only.count(symbol) > 0; };
    // A part is numbered anew when it is chosen and either all are asked for or it ends in "?".
    const auto renumbered = [&](const SchSymbol* symbol) {
        return chosen(symbol) && (options.all || lettersAndNumber(symbol->reference).second < 0);
    };
    std::map<std::string, std::set<int>> used;
    for (const SchSymbol* symbol : symbols) {
        const auto [letters, number] = lettersAndNumber(symbol->reference);
        if (number >= 0 && !renumbered(symbol)) used[letters].insert(number);  // kept: its number is taken
    }
    std::map<std::string, std::string> changed;
    std::set<std::string> seen;   // old references met already
    for (const SchSymbol* symbol : symbols) {
        if (!renumbered(symbol)) seen.insert(symbol->reference);   // the one that keeps the name is the one on the board
    }
    // The units of one part stay together: those that had one number get one number again, and
    // units not numbered yet fill a part up before the next one is begun.
    std::map<std::string, std::string> together;  // old reference -> new, for parts of several units
    struct Open {
        std::string reference;
        std::set<int> units;
    };
    std::map<std::string, Open> open;  // by letters and symbol name
    for (std::size_t s = 0; s < symbols.size(); ++s) {
        SchSymbol* symbol = symbols[s];
        const auto [letters, number] = lettersAndNumber(symbol->reference);
        if (!renumbered(symbol)) {
            continue;
        }
        const bool several = symbol->symbol.units > 1 && !symbol->symbol.power;
        if (several && number >= 0) {
            const auto found = together.find(symbol->reference);
            if (found != together.end()) {
                symbol->reference = found->second;
                continue;
            }
        }
        if (several && number < 0) {
            Open& part = open[letters + "\n" + symbol->symbol.name];
            if (!part.reference.empty() && part.units.insert(symbol->unit).second) {
                symbol->reference = part.reference;
                continue;
            }
        }
        const std::string old = symbol->reference;
        std::set<int>& taken = used[letters];
        int next = std::max(1, (options.perSheet ? sheetOf[s] * 100 : 0) + options.start);
        while (taken.count(next)) {
            ++next;
        }
        taken.insert(next);
        const std::string reference = letters + std::to_string(next);
        // Two parts with the same old reference cannot both be followed onto the board; the first one is, also when
        // it keeps its number.
        if (seen.insert(old).second && reference != old) changed.emplace(old, reference);
        symbol->reference = reference;
        if (several && number >= 0) {
            together[old] = reference;
        } else if (several) {
            open[letters + "\n" + symbol->symbol.name] = {reference, {symbol->unit}};
        }
    }
    return changed;
}

}  // namespace ctrlboard::core

namespace ctrlboard::core {

namespace {

constexpr Coord kWireGrid = 1'270'000;

Coord onGrid(Coord v) {
    const Coord r = ((v % kWireGrid) + kWireGrid) % kWireGrid;
    return r * 2 < kWireGrid ? v - r : v - r + kWireGrid;
}

bool isOnGrid(Point p) { return p.x % kWireGrid == 0 && p.y % kWireGrid == 0; }

void collectOffGrid(const Schematic& sheet, const std::string& name, std::vector<SchProblem>& found) {
    for (const SchSymbol& symbol : sheet.symbols) {
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pin.hidden) continue;
            const Point at = pinPosition(symbol, pin);
            if (isOnGrid(at)) continue;
            found.push_back({"off_grid", "pin " + pin.number + " of " + symbol.reference + " is off the 1.27 mm grid: a wire drawn to it stops beside it", at, name});
        }
    }
    for (std::size_t i = 0; i < sheet.children.size() && i < sheet.boxes.size(); ++i) {
        collectOffGrid(sheet.children[i], name.empty() ? sheet.boxes[i].name : name + "/" + sheet.boxes[i].name, found);
    }
}

}  // namespace

std::vector<SchProblem> offGridPins(const Schematic& schematic) {
    std::vector<SchProblem> found;
    collectOffGrid(schematic, "", found);
    return found;
}

std::map<std::string, std::vector<int>> globalNameSheets(const Schematic& root) {
    std::map<std::string, std::vector<int>> sheets;
    const std::vector<std::vector<int>> paths = sheetPaths(root);
    for (std::size_t p = 0; p < paths.size(); ++p) {
        const Schematic* sheet = root.sheetAt(paths[p]);
        if (!sheet) continue;
        for (const SchLabel& label : sheet->labels) {
            if (!label.global) continue;
            std::vector<int>& on = sheets[label.net];
            if (on.empty() || on.back() != static_cast<int>(p) + 1) on.push_back(static_cast<int>(p) + 1);
        }
    }
    return sheets;
}

void turnImage(SchImage& image) {
    const Point middle{image.at.x + image.width / 2, image.at.y + image.height / 2};
    std::swap(image.width, image.height);
    image.at = {middle.x - image.width / 2, middle.y - image.height / 2};
    image.rotation = (image.rotation + 90) % 360;
}

void turnSheetBox(SchSheetBox& box) {
    const auto onGrid = [](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / kSchematicGrid)) * kSchematicGrid; };
    const Coord w = box.width, h = box.height;
    const Point middle{box.position.x + w / 2, box.position.y + h / 2};
    const Point corner{onGrid(middle.x - h / 2), onGrid(middle.y - w / 2)};
    // From the old lower left corner (x, y) to the new one: (h - y, x).
    for (SheetPin& pin : box.pins) {
        const Coord x = pin.at.x - box.position.x, y = pin.at.y - box.position.y;
        pin.at = {corner.x + (h - y), corner.y + x};
    }
    box.position = corner;
    box.width = h;
    box.height = w;
}

std::string nextName(const std::string& name) {
    // Bytes, not letters: a UTF-8 letter never holds an ASCII digit byte, so other scripts are safe.
    std::size_t end = name.size();
    while (end > 0 && !(name[end - 1] >= '0' && name[end - 1] <= '9')) --end;
    if (end == 0) return name;
    std::size_t start = end;
    while (start > 0 && name[start - 1] >= '0' && name[start - 1] <= '9') --start;
    std::string digits = name.substr(start, end - start);
    int at = static_cast<int>(digits.size()) - 1;
    while (at >= 0 && digits[at] == '9') digits[at--] = '0';
    if (at < 0) digits.insert(digits.begin(), '1');
    else ++digits[at];
    return name.substr(0, start) + digits + name.substr(end);
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> lines(1);
    for (char c : text) {
        if (c == '\n') lines.emplace_back();
        else if (c != '\r') lines.back() += c;
    }
    while (lines.size() > 1 && lines.back().empty()) lines.pop_back();
    return lines;
}

std::pair<Point, Point> noteRoom(const SchText& note) {
    const std::vector<std::string> lines = linesOf(note.text);
    const double size = static_cast<double>(note.size);
    double wide = 0.6 * size;
    for (const std::string& line : lines) wide = std::max(wide, emText(line, strokeFace()).width * size);
    const Coord right = static_cast<Coord>(wide), up = static_cast<Coord>(0.8 * size),
                down = static_cast<Coord>(size * (0.2 + kLineSpacing * static_cast<double>(lines.size() - 1)));
    if (note.rotation == 90) return {{note.at.x - up, note.at.y}, {note.at.x + down, note.at.y + right}};
    return {{note.at.x, note.at.y - down}, {note.at.x + right, note.at.y + up}};
}

bool breakWire(Schematic& sheet, Point at) {
    for (std::size_t w = 0; w < sheet.wires.size(); ++w) {
        SchWire wire = sheet.wires[w];
        if (!onSegment(at, wire.a, wire.b) || wire.a == at || wire.b == at) continue;
        SchWire second = wire;
        second.a = at;
        sheet.wires[w].b = at;
        sheet.wires.insert(sheet.wires.begin() + static_cast<std::ptrdiff_t>(w) + 1, second);
        return true;
    }
    return false;
}

int alignToGrid(Schematic& sheet) {
    int moved = 0;
    for (SchSymbol& symbol : sheet.symbols) {
        if (symbol.symbol.pins.empty()) continue;
        std::vector<Point> before;
        for (const SymbolPin& pin : symbol.symbol.pins) before.push_back(pinPosition(symbol, pin));
        const Point first = before.front();
        const Point shift{onGrid(first.x) - first.x, onGrid(first.y) - first.y};
        if (shift.x == 0 && shift.y == 0) continue;
        symbol.position = {symbol.position.x + shift.x, symbol.position.y + shift.y};
        ++moved;
        // The wires that ended on its pins end on them where they are now.
        for (SchWire& wire : sheet.wires) {
            for (std::size_t p = 0; p < before.size(); ++p) {
                const Point now{before[p].x + shift.x, before[p].y + shift.y};
                if (wire.a == before[p]) wire.a = now;
                if (wire.b == before[p]) wire.b = now;
            }
        }
        for (SchLabel& label : sheet.labels) {
            for (Point pin : before) {
                if (label.at == pin) label.at = {pin.x + shift.x, pin.y + shift.y};
            }
        }
    }
    const auto snap = [&](Point& p) {
        const Point to{onGrid(p.x), onGrid(p.y)};
        if (!(to == p)) {
            p = to;
            ++moved;
        }
    };
    for (SchWire& wire : sheet.wires) {
        snap(wire.a);
        snap(wire.b);
    }
    for (SchLabel& label : sheet.labels) snap(label.at);
    for (SchText& text : sheet.texts) snap(text.at);
    for (Point& mark : sheet.noConnects) snap(mark);
    return moved;
}

}  // namespace ctrlboard::core
