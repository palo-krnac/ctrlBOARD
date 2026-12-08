#include "ctrlboard/io/KicadImport.h"

#include <utility>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace ctrlboard::io {
namespace {


using namespace ctrlboard::core;

// A node of an S-expression: an atom (text) or a list.
struct Node {
    bool isList = false;
    std::string text;
    std::vector<Node> items;

    const std::string& head() const {
        static const std::string empty;
        return isList && !items.empty() && !items[0].isList ? items[0].text : empty;
    }
    const Node* child(const std::string& name) const {
        for (const Node& item : items) {
            if (item.head() == name) {
                return &item;
            }
        }
        return nullptr;
    }
    // The n-th value after the head, as text ("" when missing).
    const std::string& value(std::size_t n) const {
        static const std::string empty;
        return n + 1 < items.size() && !items[n + 1].isList ? items[n + 1].text : empty;
    }
    double number(std::size_t n) const { return std::strtod(value(n).c_str(), nullptr); }
};

class Parser {
public:
    explicit Parser(const std::string& text) : m_text(text) {}

    Node parse(const char* what) {
        skipSpace();
        if (m_at >= m_text.size() || m_text[m_at] != '(') {
            throw std::runtime_error(std::string("This is not a KiCad ") + what);
        }
        return list(what);
    }

private:
    void skipSpace() {
        while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at]))) {
            ++m_at;
        }
    }

    Node list(const char* what) {
        Node node;
        node.isList = true;
        ++m_at;  // (
        for (;;) {
            skipSpace();
            if (m_at >= m_text.size()) {
                throw std::runtime_error(std::string("The KiCad ") + what + " ends too early");
            }
            const char c = m_text[m_at];
            if (c == ')') {
                ++m_at;
                return node;
            }
            if (c == '(') {
                node.items.push_back(list(what));
            } else {
                node.items.push_back(atom());
            }
        }
    }

    Node atom() {
        Node node;
        if (m_text[m_at] == '"') {
            ++m_at;
            while (m_at < m_text.size() && m_text[m_at] != '"') {
                if (m_text[m_at] == '\\' && m_at + 1 < m_text.size()) {
                    ++m_at;
                }
                node.text += m_text[m_at++];
            }
            ++m_at;  // closing quote
        } else {
            while (m_at < m_text.size() && !std::isspace(static_cast<unsigned char>(m_text[m_at])) &&
                   m_text[m_at] != '(' && m_text[m_at] != ')') {
                node.text += m_text[m_at++];
            }
        }
        return node;
    }

    const std::string& m_text;
    std::size_t m_at = 0;
};

}  // namespace

namespace {

// The chords of the arc through three points. Points on one line give the two straight pieces.
std::vector<std::pair<Point, Point>> arcChords(Point start, Point mid, Point end) {
    const double ax = static_cast<double>(start.x), ay = static_cast<double>(start.y);
    const double bx = static_cast<double>(mid.x), by = static_cast<double>(mid.y);
    const double cx = static_cast<double>(end.x), cy = static_cast<double>(end.y);
    const double d = 2.0 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by));
    const double scale = std::max({std::abs(ax - cx), std::abs(ay - cy), std::abs(ax - bx), std::abs(ay - by), 1.0});
    if (std::abs(d) < scale * scale * 1e-6) {
        return {{start, mid}, {mid, end}};
    }
    const double ux = ((ax * ax + ay * ay) * (by - cy) + (bx * bx + by * by) * (cy - ay) + (cx * cx + cy * cy) * (ay - by)) / d;
    const double uy = ((ax * ax + ay * ay) * (cx - bx) + (bx * bx + by * by) * (ax - cx) + (cx * cx + cy * cy) * (bx - ax)) / d;
    const double radius = std::hypot(ax - ux, ay - uy);
    const double pi = 3.14159265358979323846;
    const double a0 = std::atan2(ay - uy, ax - ux);
    double a1 = std::atan2(by - uy, bx - ux) - a0;
    double a2 = std::atan2(cy - uy, cx - ux) - a0;
    // Turn the same way from the start through the middle to the end.
    while (a1 < 0) a1 += 2 * pi;
    while (a2 < 0) a2 += 2 * pi;
    if (a1 > a2) {
        a1 -= 2 * pi;
        a2 -= 2 * pi;
    }
    const int pieces = std::max(4, static_cast<int>(std::ceil(std::abs(a2) / (pi / 8))));
    std::vector<std::pair<Point, Point>> chords;
    Point previous = start;
    for (int i = 1; i <= pieces; ++i) {
        const double angle = a0 + a2 * i / pieces;
        const Point next = i == pieces ? end
                                       : Point{static_cast<Coord>(std::llround(ux + radius * std::cos(angle))),
                                               static_cast<Coord>(std::llround(uy + radius * std::sin(angle)))};
        chords.emplace_back(previous, next);
        previous = next;
    }
    return chords;
}

}  // namespace

namespace {

// Line width of a KiCad graphic: (width 0.12) in old files, (stroke (width 0.12) ...) in new ones.
Coord strokeWidth(const Node& item) {
    if (const Node* stroke = item.child("stroke")) {
        if (const Node* width = stroke->child("width")) return fromMm(width->number(0));
    }
    if (const Node* width = item.child("width")) return fromMm(width->number(0));
    return 0;
}

bool isFilled(const Node& item, bool byDefault) {
    if (const Node* fill = item.child("fill")) {
        // (fill solid), (fill yes), (fill (type solid)); "none" and "no" mean an outline.
        std::string kind = fill->value(0);
        if (const Node* type = fill->child("type")) kind = type->value(0);
        return kind != "none" && kind != "no";
    }
    return byDefault;
}

bool isHidden(const Node& item) {
    const auto hides = [](const Node& node) {
        if (const Node* hide = node.child("hide")) {
            if (hide->value(0) != "no") return true;
        }
        return std::any_of(node.items.begin(), node.items.end(), [](const Node& n) { return !n.isList && n.text == "hide"; });
    };
    if (hides(item)) return true;
    if (const Node* effects = item.child("effects")) return hides(*effects);
    return false;
}

// KiCad's Y axis points down, ctrlBOARD's points up.
Point flipped(const Node& node) {
    return {fromMm(node.number(0)), -fromMm(node.number(1))};
}

// The drawings of a footprint: everything that is not a pad.
void readFootprintGraphics(const Node& root, Footprint& footprint) {
    for (const Node& item : root.items) {
        const std::string& kind = item.head();
        const bool text = kind == "fp_text" || kind == "property";
        if (kind != "fp_line" && kind != "fp_rect" && kind != "fp_circle" && kind != "fp_arc" && kind != "fp_poly" && !text) {
            continue;
        }
        const Node* layerNode = item.child("layer");
        FootprintGraphic graphic;
        if (!layerNode || !parseDrawLayer(layerNode->value(0), graphic.layer, graphic.back)) {
            continue;  // copper drawings and layers this program does not have
        }
        graphic.width = strokeWidth(item);

        if (kind == "fp_line" && item.child("start") && item.child("end")) {
            graphic.a = flipped(*item.child("start"));
            graphic.b = flipped(*item.child("end"));
            footprint.graphics.push_back(graphic);
        } else if (kind == "fp_rect" && item.child("start") && item.child("end")) {
            const Point a = flipped(*item.child("start")), b = flipped(*item.child("end"));
            graphic.kind = FootprintGraphic::Kind::Polygon;
            graphic.filled = isFilled(item, false);
            graphic.points = {a, {b.x, a.y}, b, {a.x, b.y}};
            footprint.graphics.push_back(graphic);
        } else if (kind == "fp_circle" && item.child("center") && item.child("end")) {
            graphic.kind = FootprintGraphic::Kind::Circle;
            graphic.a = flipped(*item.child("center"));
            const Point rim = flipped(*item.child("end"));
            graphic.radius = static_cast<Coord>(std::llround(std::hypot(static_cast<double>(rim.x - graphic.a.x),
                                                                        static_cast<double>(rim.y - graphic.a.y))));
            graphic.filled = isFilled(item, false);
            footprint.graphics.push_back(graphic);
        } else if (kind == "fp_arc" && item.child("start") && item.child("end")) {
            std::vector<std::pair<Point, Point>> chords;
            if (item.child("mid")) {
                chords = arcChords(flipped(*item.child("start")), flipped(*item.child("mid")), flipped(*item.child("end")));
            } else if (const Node* angle = item.child("angle")) {
                // The old form: (start) is the centre, (end) the first point, turned by the angle.
                const Node& centre = *item.child("start");
                const Node& first = *item.child("end");
                const double cx = centre.number(0), cy = centre.number(1);
                const double dx = first.number(0) - cx, dy = first.number(1) - cy;
                const double sweep = angle->number(0) * 3.14159265358979323846 / 180.0;
                const int pieces = std::max(4, static_cast<int>(std::ceil(std::abs(sweep) / (3.14159265358979323846 / 8))));
                Point previous = flipped(first);
                for (int i = 1; i <= pieces; ++i) {
                    const double a = sweep * i / pieces;
                    const Point next = {fromMm(cx + dx * std::cos(a) - dy * std::sin(a)), -fromMm(cy + dx * std::sin(a) + dy * std::cos(a))};
                    chords.emplace_back(previous, next);
                    previous = next;
                }
            }
            for (const auto& [from, to] : chords) {
                graphic.a = from;
                graphic.b = to;
                footprint.graphics.push_back(graphic);
            }
        } else if (kind == "fp_poly" && item.child("pts")) {
            graphic.kind = FootprintGraphic::Kind::Polygon;
            graphic.filled = isFilled(item, true);
            for (const Node& point : item.child("pts")->items) {
                if (point.head() == "xy") graphic.points.push_back(flipped(point));
            }
            if (graphic.points.size() >= 3) footprint.graphics.push_back(graphic);
        } else if (text) {
            // (fp_text reference "REF**" ...), (fp_text user "${REFERENCE}" ...),
            // (property "Reference" "REF**" ...). Hidden texts are left out.
            if (isHidden(item)) continue;
            const std::string& what = item.value(0);
            std::string content = item.value(1);
            if (kind == "property" && what != "Reference" && what != "Value") continue;
            if (what == "reference" || what == "Reference") content = "${REFERENCE}";
            if (what == "value" || what == "Value") content = "${VALUE}";
            if (content.empty()) continue;
            graphic.kind = FootprintGraphic::Kind::Text;
            graphic.text = content;
            if (const Node* at = item.child("at")) {
                graphic.a = flipped(*at);
                graphic.rotation = at->number(2);
            }
            graphic.size = fromMm(1.0);
            if (const Node* effects = item.child("effects")) {
                if (const Node* font = effects->child("font")) {
                    if (const Node* size = font->child("size")) graphic.size = fromMm(size->number(0));
                    if (const Node* thickness = font->child("thickness")) graphic.width = fromMm(thickness->number(0));
                }
            }
            footprint.graphics.push_back(graphic);
        }
    }
}

}  // namespace

KicadModel kicadFootprintModel(const std::string& text) {
    KicadModel model;
    const Node root = Parser(text).parse("footprint");
    const Node* node = root.child("model");
    if (!node) {
        return model;
    }
    model.file = node->value(0);
    const auto read = [&](const char* name, double* into) {
        const Node* part = node->child(name);
        const Node* xyz = part ? part->child("xyz") : nullptr;
        if (xyz) {
            for (int i = 0; i < 3; ++i) {
                into[i] = xyz->number(static_cast<std::size_t>(i));
            }
        }
    };
    read("offset", model.offset);
    read("rotate", model.rotate);
    read("scale", model.scale);
    return model;
}

Footprint importKicadFootprint(const std::string& text) {
    const Node root = Parser(text).parse("footprint");
    if (root.head() != "footprint" && root.head() != "module") {
        throw std::runtime_error("This is not a KiCad footprint");
    }
    Footprint footprint;
    footprint.name = root.value(0);

    for (const Node& item : root.items) {
        if (item.head() != "pad") {
            continue;
        }
        Pad pad;
        pad.name = item.value(0);
        const std::string& type = item.value(1);
        const std::string& shape = item.value(2);

        bool back = false;
        if (const Node* layers = item.child("layers")) {
            for (std::size_t i = 1; i < layers->items.size(); ++i) {
                back = back || layers->items[i].text == "B.Cu";
            }
        }
        if (type == "thru_hole") {
            pad.type = PadType::ThroughHole;
        } else if (type == "np_thru_hole") {
            pad.type = PadType::Mechanical;
        } else {
            pad.type = PadType::Smd;
            if (back) {
                // A surface-mount pad on the far side of its own footprint
                // (an edge connector, for one) has no place in this model yet.
                continue;
            }
        }
        pad.shape = shape == "circle" ? PadShape::Circle : shape == "oval" ? PadShape::Oval : shape == "roundrect" ? PadShape::RoundRect : PadShape::Rect;
        if (const Node* ratio = item.child("roundrect_rratio")) {
            pad.cornerRatio = std::clamp(ratio->number(0), 0.0, 0.5);
        }

        if (const Node* at = item.child("at")) {
            // KiCad's Y axis points down, ctrlBOARD's points up.
            pad.offset = {fromMm(at->number(0)), -fromMm(at->number(1))};
            pad.rotation = at->number(2);
        }
        if (const Node* size = item.child("size")) {
            pad.width = fromMm(size->number(0));
            pad.height = fromMm(size->number(1));
        }
        if (const Node* drill = item.child("drill")) {
            // (drill 0.8) or (drill oval 0.8 1.2): the first number is used.
            pad.drill = fromMm(drill->value(0) == "oval" ? drill->number(1) : drill->number(0));
        }
        if (pad.width <= 0 || pad.height <= 0) {
            continue;
        }
        footprint.pads.push_back(pad);
    }
    readFootprintGraphics(root, footprint);
    return footprint;
}

namespace {

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// The names people give the same bill-of-materials field.
std::string fieldName(const std::string& name) {
    const std::string key = lower(name);
    if (key == "mpn" || key == "mfr part" || key == "manufacturer part number" || key == "part number") return "mpn";
    if (key == "manufacturer" || key == "mfr" || key == "mfg") return "manufacturer";
    if (key == "supplier" || key == "vendor" || key == "distributor") return "supplier";
    if (key == "supplier_pn" || key == "supplier pn" || key == "supplier part number" || key == "lcsc" ||
        key == "lcsc part" || key == "sku") return "supplier_pn";
    return key;
}

}  // namespace

Netlist readKicadNetlist(const std::string& text) {
    const Node root = Parser(text).parse("netlist");
    if (root.head() != "export") {
        throw std::runtime_error("This is not a KiCad netlist");
    }
    Netlist netlist;
    if (const Node* components = root.child("components")) {
        for (const Node& comp : components->items) {
            if (comp.head() != "comp") {
                continue;
            }
            NetlistComponent component;
            if (const Node* ref = comp.child("ref")) component.reference = ref->value(0);
            if (const Node* value = comp.child("value")) component.value = value->value(0);
            if (const Node* footprint = comp.child("footprint")) {
                const std::string& full = footprint->value(0);
                component.footprint = full.substr(full.find(':') == std::string::npos ? 0 : full.find(':') + 1);
            }
            // (property (name "MPN") (value "...")) and, in older files,
            // (fields (field (name "MPN") "...")).
            for (const Node& item : comp.items) {
                if (item.head() != "property") {
                    continue;
                }
                const Node* name = item.child("name");
                const Node* value = item.child("value");
                if (!name) {
                    continue;
                }
                const std::string key = lower(name->value(0));
                if (key == "dnp") {
                    component.doNotPlace = true;
                } else if (value && !value->value(0).empty() && key != "sheetname" && key != "sheetfile" &&
                           key != "exclude_from_bom" && key != "exclude_from_board") {
                    component.fields[fieldName(name->value(0))] = value->value(0);
                }
            }
            if (const Node* fields = comp.child("fields")) {
                for (const Node& field : fields->items) {
                    const Node* name = field.child("name");
                    if (field.head() == "field" && name && !field.items.back().isList && !field.items.back().text.empty()) {
                        component.fields[fieldName(name->value(0))] = field.items.back().text;
                    }
                }
            }
            if (!component.reference.empty()) {
                netlist.components.push_back(component);
            }
        }
    }
    if (const Node* nets = root.child("nets")) {
        for (const Node& item : nets->items) {
            if (item.head() != "net") {
                continue;
            }
            NetlistNet net;
            if (const Node* name = item.child("name")) net.name = name->value(0);
            for (const Node& node : item.items) {
                const Node* ref = node.child("ref");
                const Node* pin = node.child("pin");
                if (node.head() == "node" && ref && pin) {
                    net.pins.emplace_back(ref->value(0), pin->value(0));
                }
            }
            if (!net.name.empty()) {
                netlist.nets.push_back(net);
            }
        }
    }
    return netlist;
}

NetlistReport applyNetlist(Board& board, const Netlist& netlist, const std::map<std::string, Footprint>& library) {
    NetlistReport report;

    // New parts are parked in rows below the board (or below the origin).
    Coord left = 0, bottom = 0, right = fromMm(100);
    if (!board.outline.empty()) {
        left = right = board.outline[0].x;
        bottom = board.outline[0].y;
        for (Point p : board.outline) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            bottom = std::min(bottom, p.y);
        }
    }
    const Coord gap = fromMm(2);
    Coord cursorX = left;
    Coord rowTop = bottom - fromMm(5);
    Coord rowHeight = 0;

    std::map<std::string, bool> inNetlist;
    for (const NetlistComponent& component : netlist.components) {
        inNetlist[component.reference] = true;
        int index = board.findFootprint(component.reference);
        if (index < 0) {
            const auto found = library.find(component.footprint);
            if (found == library.end()) {
                report.missing.push_back(component.reference + ": footprint " +
                                         (component.footprint.empty() ? "(none)" : component.footprint) +
                                         " is not in the library");
                continue;
            }
            Footprint footprint = found->second;
            footprint.reference = component.reference;
            // The box around the pads decides how much room the part takes.
            Coord minX = 0, maxX = 0, minY = 0, maxY = 0;
            for (const Pad& pad : footprint.pads) {
                const Coord reach = std::max(pad.width, pad.height) / 2;
                minX = std::min(minX, pad.offset.x - reach);
                maxX = std::max(maxX, pad.offset.x + reach);
                minY = std::min(minY, pad.offset.y - reach);
                maxY = std::max(maxY, pad.offset.y + reach);
            }
            if (cursorX > left && cursorX + (maxX - minX) > right) {
                cursorX = left;
                rowTop -= rowHeight + gap;
                rowHeight = 0;
            }
            footprint.position = {cursorX - minX, rowTop - maxY};
            cursorX += (maxX - minX) + gap;
            rowHeight = std::max(rowHeight, maxY - minY);
            board.footprints.push_back(footprint);
            index = static_cast<int>(board.footprints.size()) - 1;
            report.added.push_back(component.reference);
        } else {
            report.updated.push_back(component.reference);
        }
        Footprint& footprint = board.footprints[index];
        footprint.value = component.value;
        footprint.doNotPlace = component.doNotPlace;
        for (const auto& [key, value] : component.fields) {
            footprint.fields[key] = value;
        }
        // The netlist decides the nets of this part.
        for (Pad& pad : footprint.pads) {
            pad.net = 0;
        }
    }

    for (const NetlistNet& net : netlist.nets) {
        bool used = false;
        for (const auto& [reference, pin] : net.pins) {
            const int index = board.findFootprint(reference);
            if (index < 0) {
                continue;  // reported as missing above
            }
            bool found = false;
            for (Pad& pad : board.footprints[index].pads) {
                if (pad.name == pin) {
                    if (!used) {
                        used = true;
                        ++report.nets;
                    }
                    pad.net = board.addNet(net.name);
                    found = true;
                }
            }
            if (!found) {
                report.unknownPins.push_back(reference + "." + pin);
            }
        }
    }

    for (const Footprint& footprint : board.footprints) {
        if (!inNetlist.count(footprint.reference)) {
            report.notInNetlist.push_back(footprint.reference);
        }
    }
    return report;
}

namespace {

// Parameters every program knows get one name; the rest keep the name the
// library gives them ("L (uH)", "Series").
std::string symbolFieldName(const std::string& name) {
    const std::string key = lower(name);
    if (key == "datasheet") return "datasheet";
    if (key == "description" || key == "ki_description") return "description";
    if (key == "ki_keywords" || key == "keywords") return "keywords";
    const std::string known = fieldName(name);
    if (known == "mpn" || known == "manufacturer" || known == "supplier" || known == "supplier_pn") {
        return known;
    }
    return name;
}

// Adds the drawing and the pins found directly inside `node` to the symbol.


void readSymbolBody(const Node& node, SymbolDef& symbol, int unit = 0) {
    const std::size_t pinsBefore = symbol.pins.size(), graphicsBefore = symbol.graphics.size();
    const auto xy = [](const Node& n, std::size_t first = 0) {
        return Point{fromMm(n.number(first)), fromMm(n.number(first + 1))};
    };
    for (const Node& item : node.items) {
        const std::string& kind = item.head();
        const Node* fill = item.child("fill");
        // "outline" fills a shape with the line colour. "background" is the
        // pale inside of a symbol body, which every body gets here anyway.
        const bool filled = fill && fill->child("type") && fill->child("type")->value(0) == "outline";
        if (kind == "rectangle" && item.child("start") && item.child("end")) {
            symbol.graphics.push_back({SymbolGraphic::Kind::Rect, xy(*item.child("start")), xy(*item.child("end")), 0, filled});
        } else if (kind == "circle" && item.child("center") && item.child("radius")) {
            symbol.graphics.push_back({SymbolGraphic::Kind::Circle, xy(*item.child("center")), {},
                                       fromMm(item.child("radius")->number(0)), filled});
        } else if (kind == "polyline" && item.child("pts")) {
            std::vector<Point> points;
            for (const Node& point : item.child("pts")->items) {
                if (point.head() == "xy") {
                    points.push_back(xy(point));
                }
            }
            for (std::size_t i = 1; i < points.size(); ++i) {
                symbol.graphics.push_back({SymbolGraphic::Kind::Line, points[i - 1], points[i], 0, false});
            }
        } else if (kind == "arc" && item.child("start") && item.child("mid") && item.child("end")) {
            // An arc through three points, drawn as short chords so that it reads as a curve.
            for (const auto& [from, to] : arcChords(xy(*item.child("start")), xy(*item.child("mid")), xy(*item.child("end")))) {
                symbol.graphics.push_back({SymbolGraphic::Kind::Line, from, to, 0, false});
            }
        } else if (kind == "pin") {
            SymbolPin pin;
            pin.type = pinTypeFromName(item.value(0));   // (pin input line ...): the first word is the electrical type
            if (const Node* at = item.child("at")) {
                pin.at = xy(*at);
                pin.angle = ((static_cast<int>(at->number(2)) % 360) + 360) % 360;
            }
            if (const Node* length = item.child("length")) pin.length = fromMm(length->number(0));
            if (const Node* name = item.child("name")) pin.name = name->value(0) == "~" ? "" : name->value(0);
            if (const Node* number = item.child("number")) pin.number = number->value(0);
            // Older files write a bare "hide", newer ones "(hide yes)".
            const Node* hide = item.child("hide");
            pin.hidden = (hide && hide->value(0) != "no") ||
                         std::any_of(item.items.begin(), item.items.end(), [](const Node& n) { return !n.isList && n.text == "hide"; });
            symbol.pins.push_back(pin);
        }
    }
    for (std::size_t i = pinsBefore; i < symbol.pins.size(); ++i) symbol.pins[i].unit = unit;
    for (std::size_t i = graphicsBefore; i < symbol.graphics.size(); ++i) symbol.graphics[i].unit = unit;
}

}  // namespace

std::vector<SymbolDef> importKicadSymbols(const std::string& text) {
    const Node root = Parser(text).parse("symbol library");
    if (root.head() != "kicad_symbol_lib") {
        throw std::runtime_error("This is not a KiCad symbol library");
    }
    std::vector<SymbolDef> symbols;
    std::map<std::string, std::size_t> byName;
    std::vector<std::pair<std::size_t, std::string>> derived;  // symbol index, name of its parent
    for (const Node& item : root.items) {
        if (item.head() != "symbol") {
            continue;
        }
        SymbolDef symbol;
        symbol.name = item.value(0);
        symbol.power = item.child("power") != nullptr;
        for (const Node& property : item.items) {
            if (property.head() != "property") {
                continue;
            }
            const std::string& key = property.value(0);
            const std::string& content = property.value(1);
            if (key == "Reference") {
                symbol.prefix = content;
            } else if (key == "Footprint") {
                symbol.footprint = content.substr(content.find(':') == std::string::npos ? 0 : content.find(':') + 1);
            } else if (key == "Value") {
                symbol.value = content;
            } else if (key == "ki_fp_filters" || key == "ki_locked" || content.empty() || content == "~" || content == "-" ||
                       content == "\xE2\x80\x93") {
                // Not a parameter of the part, or no value given.
            } else {
                symbol.fields[symbolFieldName(key)] = content;
            }
        }
        // The drawing sits in nested symbols named "<name>_<unit>_<style>".
        // Unit 0 is what all units share; of the two ways to draw a unit (style 2 is the
        // De Morgan form) the usual one is taken.
        readSymbolBody(item, symbol);
        for (const Node& part : item.items) {
            if (part.head() != "symbol") {
                continue;
            }
            int unit = 0, style = 1;
            const std::string& nested = part.value(0);
            const std::size_t last = nested.rfind('_');
            const std::size_t before = last == std::string::npos || last == 0 ? std::string::npos : nested.rfind('_', last - 1);
            if (before != std::string::npos) {
                try {
                    unit = std::stoi(nested.substr(before + 1, last - before - 1));
                    style = std::stoi(nested.substr(last + 1));
                } catch (const std::exception&) {
                    unit = 0, style = 1;
                }
            }
            if (style > 1) {
                continue;
            }
            readSymbolBody(part, symbol, unit);
            symbol.units = std::max(symbol.units, unit);
        }
        if (symbol.units <= 1) {
            // One unit only: nothing to tell apart.
            for (SymbolPin& pin : symbol.pins) pin.unit = 0;
            for (SymbolGraphic& graphic : symbol.graphics) graphic.unit = 0;
        }
        if (const Node* parent = item.child("extends")) {
            derived.emplace_back(symbols.size(), parent->value(0));
        }
        byName[symbol.name] = symbols.size();
        symbols.push_back(symbol);
    }
    // A derived symbol has its parent's drawing and pins.
    for (const auto& [index, parent] : derived) {
        const auto found = byName.find(parent);
        if (found != byName.end()) {
            symbols[index].pins = symbols[found->second].pins;
            symbols[index].graphics = symbols[found->second].graphics;
            symbols[index].units = symbols[found->second].units;
            if (symbols[index].footprint.empty()) {
                symbols[index].footprint = symbols[found->second].footprint;
            }
        }
    }
    return symbols;
}

Netlist schematicNetlist(const Schematic& schematic) {
    Netlist netlist;
    // The parts of all sheets.
    const Schematic all = flattenSchematic(schematic);
    for (const SchSymbol& symbol : all.symbols) {
        if (symbol.symbol.power) {
            continue;
        }
        // The units of one part are one component.
        if (std::any_of(netlist.components.begin(), netlist.components.end(), [&](const NetlistComponent& c) { return c.reference == symbol.reference; })) {
            continue;
        }
        NetlistComponent component;
        component.reference = symbol.reference;
        component.value = symbol.value;
        component.footprint = symbol.footprint;
        component.doNotPlace = symbol.doNotPlace;
        component.fields = symbol.fields;
        netlist.components.push_back(component);
    }
    for (const SchNet& net : findSchematicNets(schematic).nets) {
        NetlistNet entry;
        entry.name = net.name;
        for (const auto& [reference, pin] : net.pins) {
            // One pin of a symbol can stand for several pads of the footprint.
            for (const std::string& pad : expandPinNumber(pin)) {
                entry.pins.emplace_back(reference, pad);
            }
        }
        netlist.nets.push_back(entry);
    }
    return netlist;
}

}  // namespace ctrlboard::io
