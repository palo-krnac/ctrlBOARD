#include "ctrlboard/io/KicadImport.h"

#include "ctrlboard/core/Teardrops.h"
#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/OutlineFont.h"
#include "IntoBoard.h"

#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/core/StrokeFont.h"

#include "ctrlboard/core/Zones.h"

#include "ctrlboard/core/SchEdit.h"
#include "ctrlboard/io/BoardFile.h"

#include <utility>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <functional>
#include "KicadLegacy.h"
#include <nlohmann/json.hpp>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace ctrlboard::io {
namespace {

// Millimetres of the file as the board keeps them; one no board can have is refused (core::fromMm would hold it to the largest).
core::Coord fromMm(double mm) { return core::checkedCoord(mm * 1e6); }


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
    double number(std::size_t n) const { return core::checkedNumber(value(n)); }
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
    int m_depth = 0;
    void skipSpace() {
        while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at]))) {
            ++m_at;
        }
    }

    Node list(const char* what) {
        Node node;
        node.isList = true;
        // Lists in lists in lists: a real file has about twenty; without an end the program would run out of stack.
        if (++m_depth > 1000) throw std::runtime_error(std::string("The KiCad ") + what + " is damaged: its lists are nested too deep");
        ++m_at;  // (
        for (;;) {
            skipSpace();
            if (m_at >= m_text.size()) {
                throw std::runtime_error(std::string("The KiCad ") + what + " ends too early");
            }
            const char c = m_text[m_at];
            if (c == ')') {
                ++m_at;
                --m_depth;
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
                    if (m_text[m_at] == 'n') {  // a new line inside a text
                        node.text += '\n';
                        ++m_at;
                        continue;
                    }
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
                                       : Point{toCoord(ux + radius * std::cos(angle)),
                                               toCoord(uy + radius * std::sin(angle))};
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
            graphic.radius = toCoord(std::hypot(static_cast<double>(rim.x - graphic.a.x),
                                                                        static_cast<double>(rim.y - graphic.a.y)));
            graphic.filled = isFilled(item, false);
            footprint.graphics.push_back(graphic);
        } else if (kind == "fp_arc" && item.child("start") && item.child("end")) {
            std::vector<std::pair<Point, Point>> chords;
            // An arc stays one drawing: its two ends and how high it bows. One that comes back to its
            // start (nearly a whole circle) has no such form and is kept as short lines.
            const auto asArc = [&](Point start, Point through, Point end) {
                const Coord bow = arcBow(start, end, through);
                const double chord = std::hypot(static_cast<double>(end.x - start.x), static_cast<double>(end.y - start.y));
                if (bow == 0 || chord < 10'000 || std::abs(static_cast<double>(bow)) > 20 * chord) return false;
                graphic.kind = FootprintGraphic::Kind::Arc;
                graphic.a = start;
                graphic.b = end;
                graphic.radius = bow;
                footprint.graphics.push_back(graphic);
                return true;
            };
            if (item.child("mid")) {
                if (asArc(flipped(*item.child("start")), flipped(*item.child("mid")), flipped(*item.child("end")))) continue;
                chords = arcChords(flipped(*item.child("start")), flipped(*item.child("mid")), flipped(*item.child("end")));
            } else if (const Node* angle = item.child("angle")) {
                // The old form: (start) is the centre, (end) the first point, turned by the angle.
                const Node& centre = *item.child("start");
                const Node& first = *item.child("end");
                const double cx = centre.number(0), cy = centre.number(1);
                const double dx = first.number(0) - cx, dy = first.number(1) - cy;
                const double sweep = angle->number(0) * 3.14159265358979323846 / 180.0;
                const auto turned = [&](double a) { return Point{fromMm(cx + dx * std::cos(a) - dy * std::sin(a)), -fromMm(cy + dx * std::sin(a) + dy * std::cos(a))}; };
                if (std::abs(sweep) < 2 * 3.14159265358979323846 && asArc(flipped(first), turned(sweep / 2), turned(sweep))) continue;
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
                    if (const Node* size = font->child("size")) {
                        graphic.size = fromMm(size->number(0));
                        // (size height width): letters narrower or wider than they are tall.
                        const double tall = size->number(0), wide = size->number(1);
                        // KiCad's letters differ in width and take about 0.85 of their nominal width on
                        // average; the lettering here gives every letter the same room.
                        if (tall > 0 && wide > 0) graphic.stretch = std::clamp(0.85 * wide / tall, 0.3, 3.0);
                    }
                    if (const Node* thickness = font->child("thickness")) graphic.width = fromMm(thickness->number(0));
                    // (face "Arial"): a font drawn as outlines (KiCad 7 and later). Its letters take the width they
                    // have, so only the ratio of the size is kept; bold when asked and the font has a bold face.
                    if (const Node* face = font->child("face"); face && !face->value(0).empty()) {
                        graphic.font = face->value(0);
                        if (const Node* size = font->child("size"); size && size->number(0) > 0 && size->number(1) > 0) {
                            graphic.stretch = std::clamp(size->number(1) / size->number(0), 0.3, 3.0);
                        }
                        const Node* bold = font->child("bold");
                        const bool heavy = bold && (bold->items.size() < 2 || bold->value(0) != "no");
                        if (heavy && outlineFontAvailable(graphic.font + " Bold")) graphic.font += " Bold";
                    }
                }
                // (justify left|right top|bottom mirror): where the text stands against its place, and written mirrored.
                if (const Node* justify = effects->child("justify")) {
                    for (std::size_t n = 0; n + 1 < justify->items.size(); ++n) {
                        const std::string& word = justify->value(n);
                        if (word == "left") graphic.align = -1;
                        if (word == "right") graphic.align = 1;
                        // (justify bottom): the text stands on its place; top: it hangs under it.
                        if (word == "bottom") graphic.valign = -1;
                        if (word == "top") graphic.valign = 1;
                        if (word == "mirror") graphic.mirrored = true;
                    }
                }
                // KiCad writes "mirror" at every text on the back, where a text is mirrored anyway;
                // here it means the unusual: mirrored on the front, or readable from the front on the back.
                if (graphic.back) graphic.mirrored = !graphic.mirrored;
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

namespace {
Footprint footprintFromNode(const Node& root, bool onBack = false, double placedAt = 0);
}

Footprint importKicadFootprint(const std::string& text) {
    const Node root = Parser(text).parse("footprint");
    if (root.head() != "footprint" && root.head() != "module") {
        throw std::runtime_error("This is not a KiCad footprint");
    }
    return footprintFromNode(root);
}

namespace {

// The outline of a pad in its footprint, its shape turned by `angle` degrees and every side moved out
// by `grow` (in by a negative one): a box with round corners, a circle, a stadium or its polygon.
std::vector<Point> padOutlineInFootprint(const Pad& pad, double angle, Coord grow) {
    const double pi = 3.14159265358979323846;
    const double w = static_cast<double>(pad.width) / 2 + static_cast<double>(grow);
    const double h = static_cast<double>(pad.height) / 2 + static_cast<double>(grow);
    std::vector<std::pair<double, double>> local;
    if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) {
        for (Point p : pad.outline) local.emplace_back(static_cast<double>(p.x), static_cast<double>(p.y));
    } else if (w > 0 && h > 0) {
        // Round corners: the stadium and the circle are boxes whose corners are as round as they can be.
        double r = pad.shape == PadShape::Circle || pad.shape == PadShape::Oval ? std::min(w, h)
                   : pad.shape == PadShape::RoundRect ? std::clamp(pad.cornerRatio, 0.0, 0.5) * std::min(pad.width, pad.height) + static_cast<double>(grow)
                                                       : 0.0;
        r = std::clamp(r, 0.0, std::min(w, h));
        const double cx[4] = {w - r, -(w - r), -(w - r), w - r}, cy[4] = {h - r, h - r, -(h - r), -(h - r)};
        for (int corner = 0; corner < 4; ++corner) {
            if (r <= 0) {
                local.emplace_back(cx[corner], cy[corner]);
                continue;
            }
            for (int step = 0; step <= 6; ++step) {
                const double a = (corner * 90.0 + step * 15.0) * pi / 180.0;
                local.emplace_back(cx[corner] + r * std::cos(a), cy[corner] + r * std::sin(a));
            }
        }
    }
    const double c = std::cos(angle * pi / 180.0), s = std::sin(angle * pi / 180.0);
    std::vector<Point> placed;
    for (const auto& [x, y] : local) {
        placed.push_back({pad.offset.x + toCoord(x * c - y * s), pad.offset.y + toCoord(x * s + y * c)});
    }
    return placed;
}

// `onBack`: a footprint placed on the back of a board; its own side is then the B layers.
// `placedAt`: in a board file, the angle of the footprint there (its pads' angles are those on the board).
Footprint footprintFromNode(const Node& root, bool onBack, double placedAt) {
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
            // A surface-mount pad on the far side of its own footprint: an edge connector, for one.
            pad.opposite = back != onBack;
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
            // (drill 0.8), or (drill oval 0.8 1.2): a slot 0.8 along the pad's x and 1.2 along its y.
            if (drill->value(0) == "oval") {
                pad.drill = fromMm(drill->number(1));
                pad.drillHeight = fromMm(drill->number(2));
                if (pad.drillHeight <= 0 || pad.drillHeight == pad.drill) pad.drillHeight = 0;
            } else {
                pad.drill = fromMm(drill->number(0));
            }
        }
        if (pad.width <= 0 || pad.height <= 0) {
            continue;
        }
        // The mask and the stencil: the pad's own margins, and none where its layers have no mask or paste
        // (the maker draws the openings on F.Mask and F.Paste, as for solder-mask-defined pads).
        if (const Node* margin = item.child("solder_mask_margin")) pad.maskExpansion = fromMm(margin->number(0));
        if (const Node* margin = item.child("solder_paste_margin")) pad.pasteShrink = -fromMm(margin->number(0));
        if (const Node* layers = item.child("layers")) {
            bool mask = false, paste = false;
            for (std::size_t i = 1; i < layers->items.size(); ++i) {
                const std::string& name = layers->items[i].text;
                mask = mask || name.find(".Mask") != std::string::npos;
                paste = paste || name.find(".Paste") != std::string::npos;
            }
            if (!mask) pad.maskExpansion = -std::max(pad.width, pad.height);
            if (!paste && pad.type == PadType::Smd) pad.noPaste = true;
        }
        // Shapes that are no box, circle or stadium become the polygon of their corners (KiCad's Y points down).
        const Coord halfW = pad.width / 2, halfH = pad.height / 2;
        const Node* chamferRatio = item.child("chamfer_ratio");
        const Node* chamferAt = item.child("chamfer");
        if (shape == "trapezoid") {
            const Node* delta = item.child("rect_delta");
            const Coord ddx = delta ? fromMm(delta->number(0)) / 2 : 0, ddy = delta ? fromMm(delta->number(1)) / 2 : 0;
            if (ddx != 0 || ddy != 0) {
                pad.shape = PadShape::Polygon;
                pad.outline = {{-halfW - ddy, -(halfH + ddx)}, {halfW + ddy, -(halfH - ddx)}, {halfW - ddy, -(-halfH + ddx)}, {-halfW + ddy, -(-halfH - ddx)}};
            }
        } else if (shape == "roundrect" && chamferRatio && chamferAt && chamferRatio->number(0) > 0) {
            const Coord cut = toCoord(std::clamp(chamferRatio->number(0), 0.0, 0.5) * static_cast<double>(std::min(pad.width, pad.height)));
            bool topLeft = false, topRight = false, bottomLeft = false, bottomRight = false;
            for (std::size_t i = 1; i < chamferAt->items.size(); ++i) {
                const std::string& corner = chamferAt->items[i].text;
                topLeft = topLeft || corner == "top_left";
                topRight = topRight || corner == "top_right";
                bottomLeft = bottomLeft || corner == "bottom_left";
                bottomRight = bottomRight || corner == "bottom_right";
            }
            if (cut > 0 && (topLeft || topRight || bottomLeft || bottomRight)) {
                pad.shape = PadShape::Polygon;
                // Round the way from the lower left; "top" in KiCad is up here too once Y is turned.
                const auto corner = [&](bool cutIt, Point at, Point alongFirst, Point alongSecond) {
                    if (cutIt) {
                        pad.outline.push_back({at.x + alongFirst.x * cut, at.y + alongFirst.y * cut});
                        pad.outline.push_back({at.x + alongSecond.x * cut, at.y + alongSecond.y * cut});
                    } else {
                        pad.outline.push_back(at);
                    }
                };
                corner(bottomLeft, {-halfW, -halfH}, {0, 1}, {1, 0});
                corner(bottomRight, {halfW, -halfH}, {-1, 0}, {0, 1});
                corner(topRight, {halfW, halfH}, {0, -1}, {-1, 0});
                corner(topLeft, {-halfW, halfH}, {1, 0}, {0, -1});
            }
        } else if (shape == "custom") {
            // The largest polygon among its primitives is the pad; without one the anchor stays.
            const Node* primitives = item.child("primitives");
            double largest = 0;
            for (std::size_t i = 0; primitives && i < primitives->items.size(); ++i) {
                const Node& primitive = primitives->items[i];
                const Node* pts = primitive.isList && primitive.head() == "gr_poly" ? primitive.child("pts") : nullptr;
                if (!pts) continue;
                std::vector<Point> corners;
                for (const Node& point : pts->items) {
                    if (point.isList && point.head() == "xy") corners.push_back({fromMm(point.number(0)), -fromMm(point.number(1))});
                }
                double area = 0;
                for (std::size_t c = 0; c < corners.size(); ++c) {
                    const Point a = corners[c], b = corners[(c + 1) % corners.size()];
                    area += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
                }
                if (corners.size() >= 3 && std::abs(area) > largest) {
                    largest = std::abs(area);
                    pad.outline = corners;
                }
            }
            if (pad.outline.size() >= 3) {
                pad.shape = PadShape::Polygon;
                Coord left = 0, right = 0, low = 0, high = 0;
                for (Point p : pad.outline) left = std::min(left, p.x), right = std::max(right, p.x), low = std::min(low, p.y), high = std::max(high, p.y);
                pad.width = right - left;
                pad.height = high - low;
            } else {
                const Node* options = item.child("options");
                const Node* anchor = options ? options->child("anchor") : nullptr;
                pad.shape = anchor && anchor->value(0) == "circle" ? PadShape::Circle : PadShape::Rect;
            }
        }
        // A pad without copper - KiCad has them on F.Paste or F.Mask alone, for the windows of a stencil
        // split under a large pad or an opening in the mask - is no pad: it becomes that opening, drawn
        // on its layer, as the maker meant it. Kept as a pad it would be copper.
        if (const Node* layers = item.child("layers"); layers && pad.type != PadType::Mechanical) {
            bool copper = false;
            for (std::size_t i = 1; i < layers->items.size(); ++i) {
                const std::string& name = layers->items[i].text;
                copper = copper || (name.size() >= 3 && name.compare(name.size() - 3, 3, ".Cu") == 0);
            }
            if (!copper) {
                const double minimum = static_cast<double>(std::min(pad.width, pad.height));
                for (std::size_t i = 1; i < layers->items.size(); ++i) {
                    const std::string& name = layers->items[i].text;
                    const bool paste = name.find(".Paste") != std::string::npos, mask = name.find(".Mask") != std::string::npos;
                    if (!paste && !mask) continue;
                    Coord grow = 0;
                    if (paste) {
                        const Node* margin = item.child("solder_paste_margin");
                        const Node* ratio = item.child("solder_paste_margin_ratio");
                        grow = (margin ? fromMm(margin->number(0)) : 0) + toCoord((ratio ? ratio->number(0) : 0.0) * minimum);
                    } else if (const Node* margin = item.child("solder_mask_margin")) {
                        grow = fromMm(margin->number(0));
                    }
                    FootprintGraphic opening;
                    opening.kind = FootprintGraphic::Kind::Polygon;
                    opening.filled = true;
                    opening.points = padOutlineInFootprint(pad, pad.rotation - placedAt, grow);
                    if (opening.points.size() < 3) continue;
                    const std::string sides = name[0] == '*' ? "FB" : name.substr(0, 1);
                    for (char side : sides) {
                        bool back = false;
                        if (!parseDrawLayer(std::string(1, side) + (paste ? ".Paste" : ".Mask"), opening.layer, back)) continue;
                        opening.back = back;
                        footprint.graphics.push_back(opening);
                    }
                }
                continue;
            }
        }
        footprint.pads.push_back(pad);
    }
    readFootprintGraphics(root, footprint);
    return footprint;
}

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

SchematicUpdateReport updateSchematicFromBoard(Board& board, const std::map<std::string, Footprint>& library) {
    SchematicUpdateReport report;
    // Every part of the schematic, on whatever sheet; the units of one part share a reference.
    std::map<std::string, std::vector<SchSymbol*>> parts;
    const std::function<void(Schematic&)> gather = [&](Schematic& sheet) {
        for (SchSymbol& symbol : sheet.symbols) {
            if (!symbol.reference.empty() && symbol.reference.front() != '#' && !symbol.symbol.power) parts[symbol.reference].push_back(&symbol);
        }
        for (Schematic& child : sheet.children) gather(child);
    };
    gather(board.schematic);
    std::map<std::string, const Footprint*> placed;
    for (const Footprint& footprint : board.footprints) placed[footprint.reference] = &footprint;

    // References changed on the board: a part of the board the schematic does not know, and exactly one
    // part of the schematic that is not on the board and has the same value and footprint.
    std::map<std::string, std::string> pinNets;  // reference and pin of the schematic -> the name of its net; made when needed
    for (const Footprint& footprint : board.footprints) {
        if (parts.count(footprint.reference)) continue;
        std::string from;
        int candidates = 0;
        for (const auto& [reference, symbols] : parts) {
            if (!placed.count(reference) && symbols.front()->value == footprint.value && symbols.front()->footprint == footprint.name) {
                from = reference;
                ++candidates;
            }
        }
        int twins = 0;  // other unknown parts of the board that look the same: then nothing is sure
        for (const Footprint& other : board.footprints) {
            twins += !parts.count(other.reference) && other.value == footprint.value && other.name == footprint.name;
        }
        if (candidates > 1 || twins > 1) {
            // Several look the same: the one whose pins are on the nets the pads of this part are on.
            if (pinNets.empty()) {
                for (const SchNet& net : findSchematicNets(board.schematic).nets) {
                    for (const auto& [reference, pin] : net.pins) pinNets[reference + "\n" + pin] = net.name;
                }
            }
            std::string fits;
            int fitting = 0;
            for (const auto& [reference, symbols] : parts) {
                if (placed.count(reference) || symbols.front()->value != footprint.value || symbols.front()->footprint != footprint.name) continue;
                int same = 0;
                bool other = false;
                for (const Pad& pad : footprint.pads) {
                    if (pad.net <= 0 || pad.name.empty()) continue;
                    const auto on = pinNets.find(reference + "\n" + pad.name);
                    if (on != pinNets.end() && on->second == board.nets[static_cast<std::size_t>(pad.net)].name) ++same;
                    else other = true;
                }
                if (same > 0 && !other) {
                    fits = reference;
                    ++fitting;
                }
            }
            if (fitting == 1) {
                from = fits;
                candidates = twins = 1;
            }
        }
        if (candidates == 1 && twins == 1) {
            for (SchSymbol* symbol : parts[from]) symbol->reference = footprint.reference;
            parts[footprint.reference] = parts[from];
            parts.erase(from);
            report.references.push_back(from + " -> " + footprint.reference);
        } else {
            report.unknown.push_back(footprint.reference);
        }
    }
    for (const Footprint& footprint : board.footprints) {
        const auto found = parts.find(footprint.reference);
        if (found == parts.end()) continue;
        const SchSymbol& first = *found->second.front();
        if (first.value != footprint.value) {
            report.values.push_back(footprint.reference + ": value " + first.value + " -> " + footprint.value);
        }
        if (first.footprint != footprint.name && !footprint.name.empty()) {
            report.footprints.push_back(footprint.reference + ": footprint " + first.footprint + " -> " + footprint.name);
        }
        // What the footprint says of itself (its licence, where it comes from) was not said of this part on the board.
        const auto drawn = library.find(footprint.name);
        const auto ofLibrary = [&](const std::string& name, const std::string& value) {
            if (name == "license" || name == "source" || name == "keywords") return true;
            if (drawn == library.end()) return false;
            const auto same = drawn->second.fields.find(name);
            return same != drawn->second.fields.end() && same->second == value;
        };
        // Fields set or changed on the board; a field the board does not have stays in the schematic.
        for (const auto& [name, value] : footprint.fields) {
            if (ofLibrary(name, value)) continue;
            const auto had = first.fields.find(name);
            if (had == first.fields.end() ? !value.empty() : had->second != value) {
                report.fields.push_back(footprint.reference + ": " + name + " -> " + value);
            }
        }
        if (first.doNotPlace != footprint.doNotPlace) {
            report.fields.push_back(footprint.reference + (footprint.doNotPlace ? ": not placed" : ": placed"));
        }
        for (SchSymbol* symbol : found->second) {
            symbol->value = footprint.value;
            if (!footprint.name.empty()) symbol->footprint = footprint.name;
            for (const auto& [name, value] : footprint.fields) {
                if (!ofLibrary(name, value) && (!value.empty() || symbol->fields.count(name))) symbol->fields[name] = value;
            }
            symbol->doNotPlace = footprint.doNotPlace;
        }
    }
    for (Footprint& footprint : board.footprints) {
        const auto found = parts.find(footprint.reference);
        if (found == parts.end()) continue;
        footprint.schematicFields.clear();
        for (const auto& [name, value] : found->second.front()->fields) {
            if (footprint.fields.count(name)) footprint.schematicFields.insert(name);
        }
    }
    return report;
}

namespace {

// Tracks, vias and pours follow their pads to the net these have now: with a net renamed in the schematic (or a part
// numbered anew, by which nets without a name are called) they would otherwise stay on the old one and short the new.
class CopperFollows {
public:
    CopperFollows(const Board& board, const Netlist& netlist) {
        for (const NetlistComponent& component : netlist.components) m_parts.insert(component.reference);
        for (const NetlistNet& net : netlist.nets) {
            for (const auto& pin : net.pins) m_wanted[pin] = net.name;
        }
        // Where every net of the board goes: the names its pads have after.
        bool moved = false;
        m_nets.resize(board.nets.size());
        for (const Footprint& footprint : board.footprints) {
            for (const Pad& pad : footprint.pads) {
                if (pad.net <= 0) continue;
                const std::string name = after(board, footprint, pad);
                if (!name.empty()) m_nets[static_cast<std::size_t>(pad.net)].insert(name);
                moved = moved || (!name.empty() && name != board.nets[static_cast<std::size_t>(pad.net)].name);
            }
        }
        if (moved && (!board.tracks.empty() || !board.vias.empty())) m_copper = findConnectivity(board);
        for (std::size_t i = 0; i < m_copper.items.size(); ++i) {
            const CopperItem& item = m_copper.items[i];
            if (item.kind != CopperItem::Kind::Pad || item.net <= 0) continue;
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(item.index)];
            const std::string name = after(board, footprint, footprint.pads[static_cast<std::size_t>(item.padIndex)]);
            if (!name.empty()) m_groups[m_copper.group[i]].insert(name);
        }
        m_moved = moved;
    }

    // After the pads have their nets. How many tracks and vias went with them.
    int follow(Board& board) const {
        if (!m_moved) return 0;
        int count = 0;
        // The one net all pads of a net went to, or the net itself when they went to several or to none.
        std::vector<int> whole(m_nets.size());
        for (std::size_t net = 0; net < m_nets.size(); ++net) {
            whole[net] = m_nets[net].size() == 1 ? board.addNet(*m_nets[net].begin()) : static_cast<int>(net);
        }
        std::vector<char> done(board.tracks.size() + board.vias.size());
        for (std::size_t i = 0; i < m_copper.items.size(); ++i) {
            const CopperItem& item = m_copper.items[i];
            const bool track = item.kind == CopperItem::Kind::Track;
            if ((!track && item.kind != CopperItem::Kind::Via) || item.net <= 0) continue;
            const std::size_t index = static_cast<std::size_t>(item.index), mark = track ? index : board.tracks.size() + index;
            if (done[mark]) continue;
            done[mark] = 1;
            const auto group = m_groups.find(m_copper.group[i]);
            // Copper that joins pads now on different nets stays: the rule check shows it, and only the user knows which end is wrong.
            const int to = group == m_groups.end() ? whole[static_cast<std::size_t>(item.net)]
                           : group->second.size() == 1 ? board.addNet(*group->second.begin()) : item.net;
            int& net = track ? board.tracks[index].net : board.vias[index].net;
            if (net == to) continue;
            net = to;
            ++count;
        }
        for (Zone& zone : board.zones) {
            if (zone.net > 0 && static_cast<std::size_t>(zone.net) < whole.size()) zone.net = whole[static_cast<std::size_t>(zone.net)];
        }
        // What was said of the net by its name goes along when the old name is no more.
        for (std::size_t net = 1; net < whole.size(); ++net) {
            const std::size_t to = static_cast<std::size_t>(whole[net]);
            if (to == net) continue;
            if (board.nets[to].trackWidth == 0) board.nets[to].trackWidth = board.nets[net].trackWidth;
            const std::string from = board.nets[net].name, name = board.nets[to].name;
            const auto rename = [&](std::vector<std::string>& names) {
                const auto old = std::find(names.begin(), names.end(), from);
                if (old == names.end()) return;
                if (std::find(names.begin(), names.end(), name) == names.end()) *old = name;
                else names.erase(old);
            };
            for (NetClass& one : board.rules.classes) rename(one.patterns);
            for (auto& one : board.lengthGroups) rename(one.nets);
        }
        return count;
    }

private:
    std::string after(const Board& board, const Footprint& footprint, const Pad& pad) const {
        if (!m_parts.count(footprint.reference)) return board.nets[static_cast<std::size_t>(pad.net)].name;
        const auto wanted = m_wanted.find({footprint.reference, pad.name});
        return wanted == m_wanted.end() ? std::string() : wanted->second;
    }
    std::set<std::string> m_parts;
    std::map<std::pair<std::string, std::string>, std::string> m_wanted;
    std::vector<std::set<std::string>> m_nets;
    std::map<int, std::set<std::string>> m_groups;
    Connectivity m_copper;
    bool m_moved = false;
};

}  // namespace

NetlistReport applyNetlist(Board& board, const Netlist& netlist, const std::map<std::string, Footprint>& library) {
    NetlistReport report;
    const CopperFollows copper(board, netlist);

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
            // Another footprint in the schematic: it takes the place of the one that is there.
            Footprint& there = board.footprints[static_cast<std::size_t>(index)];
            if (!component.footprint.empty() && component.footprint != there.name) {
                if (const auto found = library.find(component.footprint); found == library.end()) {
                    report.missing.push_back(component.reference + ": footprint " + component.footprint + " is not in the library");
                } else {
                    Footprint fresh = found->second;
                    fresh.reference = there.reference;
                    fresh.position = there.position;
                    fresh.rotation = there.rotation;
                    fresh.side = there.side;
                    fresh.locked = there.locked;
                    fresh.group = there.group;
                    report.replaced.push_back(component.reference + ": " + there.name + " -> " + component.footprint);
                    there = std::move(fresh);
                }
            }
        }
        Footprint& footprint = board.footprints[index];
        footprint.value = component.value;
        footprint.doNotPlace = component.doNotPlace;
        for (const std::string& key : footprint.schematicFields) {
            if (component.fields.count(key)) continue;
            footprint.fields.erase(key);
            // What the footprint has of its own shows again.
            const auto drawn = library.find(footprint.name);
            if (drawn == library.end()) continue;
            if (const auto own = drawn->second.fields.find(key); own != drawn->second.fields.end()) footprint.fields[key] = own->second;
        }
        footprint.schematicFields.clear();
        for (const auto& [key, value] : component.fields) {
            footprint.fields[key] = value;
            footprint.schematicFields.insert(key);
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

    report.copper = copper.follow(board);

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


// How a line of a schematic is drawn: (stroke (width 0.5) (type dash) (color 255 0 0 1)). What KiCad leaves to its
// defaults stays with the settings here; a line of a symbol of the usual 10 mils is such a one too.
void readLook(const Node& item, Coord& width, std::string& colour, SymbolGraphic::Stroke& stroke) {
    const Node* look = item.child("stroke");
    if (!look) return;
    if (const Node* wide = look->child("width"); wide && wide->number(0) > 0 && wide->number(0) < 100) {
        width = fromMm(wide->number(0));
        if (width == fromMm(0.254)) width = 0;
    }
    if (const Node* type = look->child("type")) {
        const std::string name = type->value(0);
        if (name == "dot") stroke = SymbolGraphic::Stroke::Dotted;
        else if (name.rfind("dash", 0) == 0) stroke = SymbolGraphic::Stroke::Dashed;
        else if (name == "solid") stroke = SymbolGraphic::Stroke::Solid;
    }
    if (const Node* paint = look->child("color"); paint && paint->number(3) > 0) {
        char written[8];
        std::snprintf(written, sizeof written, "#%02x%02x%02x", std::clamp(static_cast<int>(paint->number(0)), 0, 255), std::clamp(static_cast<int>(paint->number(1)), 0, 255),
                      std::clamp(static_cast<int>(paint->number(2)), 0, 255));
        colour = written;
    }
}

// KiCad gives the height of the capital letters; here the size is that of the font, whose capitals are three quarters of it.
constexpr double kKicadLetters = 4.0 / 3.0;

// The size and the weight of a note.
void noteFont(core::SchText& note, const Node* effects) {
    const Node* font = effects ? effects->child("font") : nullptr;
    if (!font) return;
    if (const Node* size = font->child("size")) note.size = fromMm(size->number(0) * kKicadLetters);
    // Older files write a bare "bold", newer ones "(bold yes)".
    const auto said = [&](const char* word) {
        if (const Node* node = font->child(word)) return node->items.size() < 2 || node->value(0) != "no";
        return std::any_of(font->items.begin(), font->items.end(), [&](const Node& n) { return !n.isList && n.text == word; });
    };
    note.bold = said("bold");
    note.italic = said("italic");
}

// KiCad's place of a note is its middle, or the side it is justified to; here it is the start of its first line.
Point noteStart(const SchText& note, const Node* effects) {
    bool left = false, right = false, top = false, bottom = false;
    if (const Node* justify = effects ? effects->child("justify") : nullptr) {
        for (std::size_t n = 0; n + 1 < justify->items.size(); ++n) {
            left = left || justify->value(n) == "left", right = right || justify->value(n) == "right";
            top = top || justify->value(n) == "top", bottom = bottom || justify->value(n) == "bottom";
        }
    }
    double wide = 0;
    const std::vector<std::string> lines = core::linesOf(note.text);
    for (const std::string& line : lines) wide = std::max(wide, core::emText(line, core::strokeFace()).width);
    const double size = static_cast<double>(note.size), rest = core::kLineSpacing * static_cast<double>(lines.size() - 1);
    const double back = left ? 0 : right ? wide * size : wide * size / 2;                                   // along the line
    const double up = bottom ? rest * size : top ? -0.75 * size : (rest - 0.75) * size / 2;                 // over the place
    if (note.rotation == 90) return {note.at.x - static_cast<Coord>(up), note.at.y - static_cast<Coord>(back)};
    return {note.at.x - static_cast<Coord>(back), note.at.y + static_cast<Coord>(up)};
}

// A text broken into lines no wider than `wide` millimetres, at its spaces.
std::string brokenAt(const std::string& text, double size, double wide) {
    if (wide <= size) return text;
    std::string result;
    for (const std::string& line : core::linesOf(text)) {
        if (!result.empty()) result += '\n';
        std::string row;
        std::istringstream words(line);
        for (std::string word; words >> word;) {
            const std::string longer = row.empty() ? word : row + " " + word;
            if (!row.empty() && core::emText(longer, core::strokeFace()).width * size > wide) {
                result += row + '\n';
                row = word;
            } else {
                row = longer;
            }
        }
        result += row;
    }
    return result;
}

void readSymbolBody(const Node& node, SymbolDef& symbol, int unit = 0) {
    const std::size_t pinsBefore = symbol.pins.size(), graphicsBefore = symbol.graphics.size();
    const auto xy = [](const Node& n, std::size_t first = 0) {
        return Point{fromMm(n.number(first)), fromMm(n.number(first + 1))};
    };
    std::size_t looked = graphicsBefore;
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
            // A polyline that comes back to its start, or that is filled, is a shape: kept as a polygon.
            const bool closed = points.size() >= 4 && points.front() == points.back();
            if (closed || (filled && points.size() >= 3)) {
                if (closed) points.pop_back();
                SymbolGraphic shape;
                shape.kind = SymbolGraphic::Kind::Polygon;
                shape.filled = filled;
                shape.a = points.front();
                shape.points = std::move(points);
                symbol.graphics.push_back(std::move(shape));
            } else {
                for (std::size_t i = 1; i < points.size(); ++i) {
                    symbol.graphics.push_back({SymbolGraphic::Kind::Line, points[i - 1], points[i], 0, false});
                }
            }
        } else if (kind == "arc" && item.child("start") && item.child("mid") && item.child("end")) {
            // An arc through three points: kept as an arc.
            const Point from = xy(*item.child("start")), to = xy(*item.child("end"));
            const Coord bow = arcBow(from, to, xy(*item.child("mid")));
            if (!(from == to) && bow != 0) symbol.graphics.push_back({SymbolGraphic::Kind::Arc, from, to, bow, false});
        } else if (kind == "text" && item.child("at") && static_cast<int>(std::lround(std::abs(item.child("at")->number(2)))) % 1800 == 0 && !item.value(0).empty() && !isHidden(item)) {
            // Words inside the body. (Those written upwards are left out: here such a text is always level.)
            SymbolGraphic words;
            words.kind = SymbolGraphic::Kind::Text;
            words.a = xy(*item.child("at"));
            words.text = item.value(0);
            words.radius = fromMm(1.27 * 4 / 3);
            if (const Node* font = item.child("effects") ? item.child("effects")->child("font") : nullptr; font && font->child("size")) {
                words.radius = fromMm(std::clamp(font->child("size")->number(0), 0.1, 50.0) * 4 / 3);
            }
            symbol.graphics.push_back(std::move(words));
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
        for (; looked < symbol.graphics.size(); ++looked) {
            SymbolGraphic& drawn = symbol.graphics[looked];
            readLook(item, drawn.width, drawn.colour, drawn.stroke);
            if (drawn.stroke == SymbolGraphic::Stroke::Solid) drawn.stroke = SymbolGraphic::Stroke::Default;   // as every line of a symbol
        }
    }
    for (std::size_t i = pinsBefore; i < symbol.pins.size(); ++i) symbol.pins[i].unit = unit;
    for (std::size_t i = graphicsBefore; i < symbol.graphics.size(); ++i) symbol.graphics[i].unit = unit;
}

}  // namespace

namespace {
std::vector<SymbolDef> symbolsFromNode(const Node& root);
}

std::vector<SymbolDef> importKicadSymbols(const std::string& text) {
    const Node root = Parser(text).parse("symbol library");
    if (root.head() != "kicad_symbol_lib") {
        throw std::runtime_error("This is not a KiCad symbol library");
    }
    return symbolsFromNode(root);
}

namespace {

// The symbols written directly inside `root`: a symbol library, or the (lib_symbols) of a schematic.
std::vector<SymbolDef> symbolsFromNode(const Node& root) {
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
        // (pin_names hide), (pin_names (offset 0) hide), (pin_names (hide yes)); the same for the numbers.
        const auto hidden = [&](const char* what) {
            const Node* node = item.child(what);
            if (!node) return false;
            for (const Node& word : node->items) {
                if (!word.isList && word.text == "hide") return true;
                if (word.isList && word.head() == "hide" && word.value(0) != "no") return true;
            }
            return false;
        };
        symbol.hidePinNames = hidden("pin_names");
        symbol.hidePinNumbers = hidden("pin_numbers");
        // (pin_names (offset 1.016)): how far inside the body the names start. With 0 the names stand
        // outside, above the pins.
        if (const Node* names = item.child("pin_names")) {
            if (const Node* offset = names->child("offset")) {
                const double mm = offset->number(0);
                if (mm >= 0 && mm < 20) symbol.pinNameOffset = fromMm(mm);
            }
        }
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

}  // namespace

std::vector<SymbolDef> importKicadSymbolFolder(const std::vector<std::string>& texts) {
    std::string body = "(kicad_symbol_lib\n";
    for (const std::string& text : texts) {
        const std::size_t first = text.find("(symbol ");
        const std::size_t last = text.rfind(')');
        if (first != std::string::npos && last != std::string::npos && last > first) body += text.substr(first, last - first) + "\n";
    }
    return importKicadSymbols(body + ")\n");
}

Netlist schematicNetlist(const Schematic& schematic) {
    Netlist netlist;
    // The parts of all sheets.
    const Schematic all = flattenSchematic(schematic);
    for (const SchSymbol& symbol : all.symbols) {
        // Power symbols and marks (references that begin with '#') are not parts of the board.
        if (symbol.symbol.power || (!symbol.reference.empty() && symbol.reference.front() == '#')) {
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
            if (!reference.empty() && reference.front() == '#') continue;
            // One pin of a symbol can stand for several pads of the footprint.
            for (const std::string& pad : expandPinNumber(pin)) {
                entry.pins.emplace_back(reference, pad);
            }
        }
        netlist.nets.push_back(entry);
    }
    return netlist;
}

// ---- whole projects -------------------------------------------------------------

namespace {

std::string readFile(const std::filesystem::path& path) {
    return readTextFile(path.string());
}

std::string afterColon(const std::string& name) {
    const std::size_t colon = name.find(':');
    return colon == std::string::npos ? name : name.substr(colon + 1);
}

// A point of a schematic: millimetres with Y down become nanometres with Y up.
Point schPoint(const Node& node, std::size_t first = 0) { return {fromMm(node.number(first)), -fromMm(node.number(first + 1))}; }

struct SchReader {
    KicadProjectReport* report;
    std::set<std::string> skipped;
    std::vector<std::filesystem::path> open;   // the sheets being read, one in the other
    int sheetsRead = 0;

    void note(const std::string& text) {
        if (report && skipped.insert(text).second) report->notes.push_back(text);
    }

    // `instance`: the path of this sheet in the project ("/<root uuid>/<sheet uuid>..."), by which
    // a sheet that is used more than once tells its parts' references apart.
    Schematic read(const std::filesystem::path& path, const std::string& instance, int depth) {
        // Ten sheets, each with ten times the next in it, are ten files and ten thousand million drawings.
        if (++sheetsRead > 10'000) throw std::runtime_error("The project has too many sheets");
        if (depth > 16) {
            throw std::runtime_error("The sheets of " + path.string() + " lie in each other without end");
        }
        // A sheet of KiCad 5 or before (.sch) is first written as a KiCad 6 one, with the symbols of the
        // project's cache library (and of a rescue library, where KiCad made one).
        std::string text = readFile(path);
        if (path.extension() == ".sch") {
            if (!legacyRead) {
                legacyRead = true;
                std::vector<std::string> libraries;
                for (const auto& entry : std::filesystem::directory_iterator(path.parent_path())) {
                    const std::string name = entry.path().filename().string();
                    if (entry.path().extension() == ".lib" && (name.find("-cache") != std::string::npos || name.find("-rescue") != std::string::npos)) {
                        libraries.push_back(readFile(entry.path()));
                    }
                }
                // Then the project's own libraries its sym-lib-table names (${KIPRJMOD}/...), for symbols the cache lacks.
                const std::filesystem::path table = path.parent_path() / "sym-lib-table";
                if (std::filesystem::exists(table)) {
                    const std::string listed = readFile(table);
                    const std::string mark = "${KIPRJMOD}/";
                    for (std::size_t at = listed.find(mark); at != std::string::npos; at = listed.find(mark, at + 1)) {
                        const std::size_t end = listed.find(')', at);
                        const std::filesystem::path file = path.parent_path() / listed.substr(at + mark.size(), end - at - mark.size());
                        if (file.extension() == ".lib" && std::filesystem::exists(file)) libraries.push_back(readFile(file));
                    }
                }
                legacy = readLegacyLibraries(libraries);
                if (libraries.empty()) note("The KiCad 5 project has no symbol cache library (-cache.lib); its parts are left out.");
            }
            std::vector<std::string> missing;
            text = legacySchematicToKicad(text, legacy, "legacy-root", &missing);
            for (const std::string& name : missing) note("The cache library does not hold the symbol " + name + "; parts of it are left out.");
        }
        const Node root = Parser(text).parse("schematic");
        const bool oldPictures = root.child("version") && root.child("version")->number(0) <= 20230121;
        if (root.head() != "kicad_sch") {
            throw std::runtime_error(path.string() + " is not a KiCad schematic");
        }
        Schematic schematic;
        if (report) ++report->sheets;
        const std::string uuid = root.child("uuid") ? root.child("uuid")->value(0) : std::string();
        const std::string here = instance.empty() ? "/" + uuid : instance;

        // The paper: KiCad's page starts at its upper left corner.
        if (const Node* paper = root.child("paper")) {
            schematic.sheet.paper = paperFromKicad(paper->value(0));
            if (schematic.sheet.paper == "User") {
                // (paper "User" 431.8 279.4 [portrait])
                schematic.sheet.userWidth = paper->number(1);
                schematic.sheet.userHeight = paper->number(2);
                schematic.sheet.landscape = paper->value(3) != "portrait" && schematic.sheet.userWidth >= schematic.sheet.userHeight;
            } else {
                schematic.sheet.landscape = paper->value(1) != "portrait";
            }
            if (sheetSize(schematic.sheet).first <= 0) {
                schematic.sheet.paper = "auto";
            } else {
                schematic.sheet.origin = {0, -fromMm(sheetSize(schematic.sheet).second)};
            }
        }
        if (const Node* title = root.child("title_block")) {
            if (const Node* n = title->child("title")) schematic.sheet.title = n->value(0);
            if (const Node* n = title->child("date")) schematic.sheet.date = n->value(0);
            if (const Node* n = title->child("rev")) schematic.sheet.revision = n->value(0);
            if (const Node* n = title->child("company")) schematic.sheet.company = n->value(0);
            // (comment 1 "...") up to (comment 9 "...")
            for (const Node& comment : title->items) {
                if (comment.head() != "comment") continue;
                const int number = static_cast<int>(comment.number(0));
                if (number >= 1 && number <= 9) schematic.sheet.comments[static_cast<std::size_t>(number - 1)] = comment.value(1);
            }
        }

        std::map<std::string, SymbolDef> library;
        if (const Node* symbols = root.child("lib_symbols")) {
            for (SymbolDef& symbol : symbolsFromNode(*symbols)) {
                library[symbol.name] = symbol;
            }
        }
        // Bus aliases: a name for a set of signals. They are kept by name; the labels stay as written.
        for (const Node& item : root.items) {
            if (item.head() != "bus_alias") continue;
            std::string members;
            if (const Node* list = item.child("members")) {
                for (std::size_t i = 0; i < list->items.size(); ++i) {
                    if (!list->value(i).empty()) members += (members.empty() ? "" : " ") + list->value(i);
                }
            }
            if (validBusAliasName(item.value(0)) && !members.empty()) schematic.busAliases[item.value(0)] = members;
        }
        std::vector<Point> junctions;
        for (const Node& item : root.items) {
            const std::string& kind = item.head();
            const std::size_t drawnBefore = schematic.drawings.size();
            if (kind == "wire" || kind == "bus") {
                const Node* points = item.child("pts");
                if (!points) continue;
                std::vector<Point> corners;
                for (const Node& point : points->items) {
                    if (point.head() == "xy") corners.push_back(schPoint(point));
                }
                SchLine look;
                readLook(item, look.width, look.colour, look.stroke);
                if (look.stroke == SymbolGraphic::Stroke::Solid) look.stroke = SymbolGraphic::Stroke::Default;
                for (std::size_t i = 1; i < corners.size(); ++i) {
                    if (!(corners[i - 1] == corners[i])) schematic.wires.push_back({corners[i - 1], corners[i], kind == "bus", look});
                }
            } else if (kind == "bus_entry" && item.child("at") && item.child("size")) {
                const Point at = schPoint(*item.child("at"));
                const Point size = schPoint(*item.child("size"));
                schematic.wires.push_back({at, {at.x + size.x, at.y + size.y}, false});
            } else if (kind == "junction" && item.child("at")) {
                junctions.push_back(schPoint(*item.child("at")));
            } else if (kind == "no_connect" && item.child("at")) {
                schematic.noConnects.push_back(schPoint(*item.child("at")));
            } else if ((kind == "label" || kind == "hierarchical_label" || kind == "global_label") && item.child("at")) {
                // A hierarchical label is the name the pin of the sheet's box ties to; a global one the same net everywhere.
                SchLabel label{item.value(0), schPoint(*item.child("at")), kind == "global_label"};
                label.hierarchical = kind == "hierarchical_label";
                if (const Node* shape = item.child("shape")) labelShapeNamed(shape->value(0), label.shape);
                // The way it runs: the angle, and (justify right) when the text ends at its place.
                const int angle = ((static_cast<int>(std::lround(item.child("at")->number(2))) % 360) + 360) % 360 / 90 * 90;
                bool right = false, justified = false;
                if (const Node* effects = item.child("effects")) {
                    if (const Node* justify = effects->child("justify")) {
                        for (std::size_t n = 0; n + 1 < justify->items.size(); ++n) {
                            if (justify->value(n) == "right") right = true, justified = true;
                            if (justify->value(n) == "left") justified = true;
                        }
                    }
                }
                if (justified) {
                    label.rotation = angle % 180 == 0 ? (right ? 180 : 0) : (right ? 270 : 90);
                } else {
                    label.rotation = angle;
                }
                schematic.labels.push_back(label);
            } else if (kind == "text" && item.child("at")) {
                SchText note;
                note.text = item.value(0);
                note.at = schPoint(*item.child("at"));
                note.rotation = static_cast<int>(item.child("at")->number(2)) % 180 == 90 ? 90 : 0;
                noteFont(note, item.child("effects"));
                note.at = noteStart(note, item.child("effects"));
                if (!note.text.empty()) schematic.texts.push_back(note);
            } else if (kind == "symbol" && item.child("lib_id")) {
                readSymbol(item, library, here, schematic);
            } else if (kind == "polyline" && item.child("pts")) {
                std::vector<Point> corners;
                for (const Node& point : item.child("pts")->items) {
                    if (point.head() == "xy") corners.push_back(schPoint(point));
                }
                if (corners.size() >= 4 && corners.front() == corners.back()) {
                    // A polyline that comes back to its start is one shape.
                    corners.pop_back();
                    SymbolGraphic shape;
                    shape.kind = SymbolGraphic::Kind::Polygon;
                    shape.a = corners.front();
                    shape.points = std::move(corners);
                    schematic.drawings.push_back(std::move(shape));
                } else {
                    for (std::size_t i = 1; i < corners.size(); ++i) {
                        schematic.drawings.push_back({SymbolGraphic::Kind::Line, corners[i - 1], corners[i], 0, false});
                    }
                }
            } else if (kind == "rectangle" && item.child("start") && item.child("end")) {
                schematic.drawings.push_back({SymbolGraphic::Kind::Rect, schPoint(*item.child("start")), schPoint(*item.child("end")), 0, false});
            } else if (kind == "circle" && item.child("center") && item.child("radius")) {
                schematic.drawings.push_back({SymbolGraphic::Kind::Circle, schPoint(*item.child("center")), {}, fromMm(item.child("radius")->number(0)), false});
            } else if (kind == "arc" && item.child("start") && item.child("mid") && item.child("end")) {
                const Point from = schPoint(*item.child("start")), to = schPoint(*item.child("end"));
                const Coord bow = arcBow(from, to, schPoint(*item.child("mid")));
                if (!(from == to) && bow != 0) schematic.drawings.push_back({SymbolGraphic::Kind::Arc, from, to, bow, false});
            } else if (kind == "text_box" && item.child("at")) {
                // The words of a text box are kept as a note, broken at its width; its frame as a drawing.
                SchText words;
                words.text = item.value(0);
                const Point corner = schPoint(*item.child("at"));
                const Node* room = item.child("size");
                const Node* effects = item.child("effects");
                noteFont(words, effects);
                const double wide = room ? std::abs(room->number(0)) : 0, high = room ? std::abs(room->number(1)) : 0;
                const double margin = item.child("margins") ? item.child("margins")->number(0) : toMm(words.size) * 0.75;
                words.text = brokenAt(words.text, toMm(words.size), wide - 2 * margin);
                // In the box the words begin at the upper left, unless they are said to stand elsewhere in it.
                bool left = false, right = false, top = false, bottom = false;
                if (const Node* justify = effects ? effects->child("justify") : nullptr) {
                    for (std::size_t n = 0; n + 1 < justify->items.size(); ++n) {
                        left = left || justify->value(n) == "left", right = right || justify->value(n) == "right";
                        top = top || justify->value(n) == "top", bottom = bottom || justify->value(n) == "bottom";
                    }
                }
                const double x = left ? margin : right ? wide - margin : wide / 2, y = top ? margin : bottom ? high - margin : high / 2;
                words.at = {corner.x + fromMm(x), corner.y - fromMm(y)};
                words.at = noteStart(words, effects);
                if (!words.text.empty()) schematic.texts.push_back(words);
                if (room) schematic.drawings.push_back({SymbolGraphic::Kind::Rect, corner, {corner.x + fromMm(wide), corner.y - fromMm(high)}, 0, false});
            } else if (kind == "image" && item.child("at") && item.child("data")) {
                // The picture is placed by its middle; its bytes are Base64 in one or more strings.
                std::string text;
                for (const Node& part : item.child("data")->items) {
                    if (!part.isList && part.text != "data") text += part.text;
                }
                const double scale = item.child("scale") ? item.child("scale")->number(0) : 1.0;
                // Up to KiCad 7 the file counts every picture as one of 300 dots per inch, whatever the picture says.
                SchImage image = makeImage(fromBase64(text), {}, scale > 0 ? scale : 1.0, oldPictures ? 300 : 0);
                if (image.data.empty()) {
                    note("A picture on the sheet that is no PNG or JPEG is left out.");
                } else {
                    const Point middle = schPoint(*item.child("at"));
                    image.at = {middle.x - image.width / 2, middle.y - image.height / 2};
                    schematic.images.push_back(image);
                }
            } else if (kind == "table" && item.child("column_count") && item.child("cells")) {
                SchTable table;
                const int columns = std::max(1, static_cast<int>(item.child("column_count")->number(0)));
                if (const Node* widths = item.child("column_widths")) {
                    for (std::size_t n = 0; n + 1 < widths->items.size(); ++n) table.columns.push_back(fromMm(widths->number(n)));
                }
                if (const Node* heights = item.child("row_heights")) {
                    for (std::size_t n = 0; n + 1 < heights->items.size(); ++n) table.rows.push_back(fromMm(heights->number(n)));
                }
                std::vector<std::string> texts;
                std::vector<char> aligns;
                std::vector<std::pair<int, int>> spans;   // columns, rows of each cell; 0 0 under a joined one
                bool first = true;
                for (const Node& cell : item.child("cells")->items) {
                    if (cell.head() != "table_cell") continue;
                    texts.push_back(cell.value(0));
                    char align = 'c';   // KiCad: neither left nor right is the middle
                    if (const Node* effects = cell.child("effects")) {
                        if (const Node* justify = effects->child("justify")) {
                            for (std::size_t k = 0; k < justify->items.size(); ++k) {
                                if (justify->value(k) == "left") align = 'l';
                                if (justify->value(k) == "right") align = 'r';
                            }
                        }
                    }
                    aligns.push_back(align);
                    if (const Node* span = cell.child("span"); span && span->items.size() >= 3) {
                        spans.push_back({static_cast<int>(span->number(0)), static_cast<int>(span->number(1))});
                    } else {
                        spans.push_back({1, 1});
                    }
                    if (first && cell.child("at")) table.at = schPoint(*cell.child("at"));
                    if (first) {
                        if (const Node* effects = cell.child("effects")) {
                            if (const Node* font = effects->child("font")) {
                                if (const Node* size = font->child("size")) table.textSize = fromMm(size->number(0));
                            }
                        }
                    }
                    first = false;
                }
                const int rows = std::max(static_cast<int>(table.rows.size()), (static_cast<int>(texts.size()) + columns - 1) / columns);
                table.resize(rows, columns);
                for (std::size_t n = 0; n < texts.size(); ++n) table.cells[n / static_cast<std::size_t>(columns)][n % static_cast<std::size_t>(columns)] = texts[n];
                table.align.assign(static_cast<std::size_t>(rows), std::string(static_cast<std::size_t>(columns), 'l'));
                for (std::size_t n = 0; n < aligns.size(); ++n) {
                    const int r = static_cast<int>(n) / columns, c = static_cast<int>(n) % columns;
                    table.align[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] = aligns[n];
                    if (spans[n].first > 1 || spans[n].second > 1) table.merge(r, c, std::max(1, spans[n].second), std::max(1, spans[n].first));
                }
                if (const Node* border = item.child("border")) {
                    if (const Node* header = border->child("header")) table.header = header->value(0) != "no";
                }
                schematic.tables.push_back(table);
            } else if (kind == "rule_area" || kind == "netclass_flag" || kind == "directive_label") {
                note("Rule areas and directives on the sheet are left out.");
            }
            // The lines of what was drawn: solid where KiCad says nothing else.
            for (std::size_t d = drawnBefore; d < schematic.drawings.size(); ++d) {
                SymbolGraphic& drawn = schematic.drawings[d];
                drawn.stroke = SymbolGraphic::Stroke::Solid;
                readLook(item, drawn.width, drawn.colour, drawn.stroke);
                const Node* fill = item.child("fill");
                const Node* type = fill ? fill->child("type") : nullptr;
                drawn.filled = type && type->value(0) != "none" && drawn.kind != SymbolGraphic::Kind::Line && drawn.kind != SymbolGraphic::Kind::Arc;
            }
        }
        // KiCad joins crossing wires only where a junction dot sits; here a wire joins another
        // where it ends on it. So a wire is cut in two where a junction lies on its middle.
        for (Point at : junctions) {
            const std::size_t count = schematic.wires.size();
            for (std::size_t w = 0; w < count; ++w) {
                const SchWire wire = schematic.wires[w];
                const bool inside = !(wire.a == at) && !(wire.b == at) &&
                                    core::crossOf(wire.a, wire.b, at) == 0 &&
                                    at.x >= std::min(wire.a.x, wire.b.x) && at.x <= std::max(wire.a.x, wire.b.x) &&
                                    at.y >= std::min(wire.a.y, wire.b.y) && at.y <= std::max(wire.a.y, wire.b.y);
                if (inside) {
                    schematic.wires[w].b = at;
                    schematic.wires.push_back({at, wire.b, wire.bus, wire.line});
                }
            }
        }
        if (report) {
            report->wires += static_cast<int>(schematic.wires.size());
            report->labels += static_cast<int>(schematic.labels.size());
        }

        // The sheets inside this one.
        std::map<std::string, int> usedFiles;
        for (const Node& item : root.items) {
            if (item.head() != "sheet" || !item.child("at") || !item.child("size")) continue;
            SchSheetBox box;
            std::string file;
            for (const Node& property : item.items) {
                if (property.head() != "property") continue;
                if (property.value(0) == "Sheetname" || property.value(0) == "Sheet name") box.name = property.value(1);
                if (property.value(0) == "Sheetfile" || property.value(0) == "Sheet file") file = property.value(1);
            }
            const Node& at = *item.child("at");
            const Node& size = *item.child("size");
            box.width = fromMm(size.number(0));
            box.height = fromMm(size.number(1));
            box.position = {fromMm(at.number(0)), -fromMm(at.number(1)) - box.height};
            for (const Node& pin : item.items) {
                if (pin.head() == "pin" && pin.child("at")) {
                    // (pin "VIN" input (at ...)): the word after the name is its shape.
                    SheetPin read{pin.value(0), schPoint(*pin.child("at"))};
                    labelShapeNamed(pin.value(1), read.shape);
                    box.pins.push_back(read);
                }
            }
            if (box.name.empty()) box.name = std::filesystem::path(file).stem().string();
            // Names of boxes are told apart on one sheet.
            const std::string wanted = box.name;
            for (int n = 2; std::any_of(schematic.boxes.begin(), schematic.boxes.end(), [&](const SchSheetBox& b) { return b.name == box.name; }); ++n) {
                box.name = wanted + " " + std::to_string(n);
            }
            const std::string below = here + "/" + (item.child("uuid") ? item.child("uuid")->value(0) : std::string());
            const int index = schematic.addSheet(box);
            if (file.empty()) {
                note("A sheet box without a file was left empty.");
                continue;
            }
            const FrameTemplate frame = schematic.children[static_cast<std::size_t>(index)].frame;
            // A sheet that is not there stays empty, the rest of the project comes over; one that lies in itself has no end.
            const std::filesystem::path inside = path.parent_path() / file;
            std::error_code gone;
            if (!std::filesystem::is_regular_file(inside, gone)) {
                note("The sheet " + inside.filename().string() + " is missing: it stays empty.");
                continue;
            }
            const std::filesystem::path whole = std::filesystem::weakly_canonical(inside, gone);
            if (std::find(open.begin(), open.end(), whole) != open.end()) throw std::runtime_error("The sheet " + inside.string() + " lies in itself");
            open.push_back(whole);
            schematic.children[static_cast<std::size_t>(index)] = read(inside, below, depth + 1);
            open.pop_back();
            schematic.children[static_cast<std::size_t>(index)].frame = frame;
            // One file used by more boxes of this sheet is one drawing: the later boxes repeat the first.
            // The parts are paired by their order in the file; each use keeps its own references.
            const auto first = usedFiles.find(file);
            if (first == usedFiles.end()) {
                usedFiles[file] = index;
            } else {
                schematic.boxes[static_cast<std::size_t>(index)].copyOf = schematic.boxes[static_cast<std::size_t>(first->second)].name;
            }
        }
        return schematic;
    }

    void readSymbol(const Node& item, const std::map<std::string, SymbolDef>& library, const std::string& here, Schematic& schematic) {
        const std::string id = item.child("lib_name") ? item.child("lib_name")->value(0) : item.child("lib_id")->value(0);
        auto found = library.find(id);
        if (found == library.end()) found = library.find(item.child("lib_id")->value(0));
        if (found == library.end()) {
            note("The schematic does not hold the symbol " + id + "; parts of it are left out.");
            return;
        }
        SchSymbol part;
        part.unit = item.child("unit") ? std::max(1, static_cast<int>(item.child("unit")->number(0))) : 1;
        part.symbol = symbolUnit(found->second, std::min(part.unit, std::max(1, found->second.units)));
        part.symbol.name = afterColon(part.symbol.name);
        const Node& at = *item.child("at");
        part.position = schPoint(at);
        // KiCad turns the part, then mirrors the picture on the sheet; here a part is mirrored
        // left to right first and turned after. The same picture comes out of this:
        const int angle = ((static_cast<int>(at.number(2)) % 360) + 360) % 360;
        const std::string mirror = item.child("mirror") ? item.child("mirror")->value(0) : std::string();
        if (mirror == "x") {
            part.mirror = true;
            part.rotation = (180 - angle + 360) % 360;
        } else if (mirror == "y") {
            part.mirror = true;
            part.rotation = (360 - angle) % 360;
        } else {
            part.rotation = angle;
        }
        if (const Node* dnp = item.child("dnp")) part.doNotPlace = dnp->value(0) == "yes";
        const Node *referenceField = nullptr, *valueField = nullptr;
        for (const Node& property : item.items) {
            if (property.head() != "property") continue;
            const std::string& key = property.value(0);
            const std::string& content = property.value(1);
            if (key == "Reference") {
                part.reference = content;
                part.hideReference = isHidden(property);
                referenceField = &property;
            } else if (key == "Value") {
                part.value = content;
                part.hideValue = isHidden(property);
                valueField = &property;
            } else if (key == "Footprint") {
                part.footprint = afterColon(content);
            } else if (key == "ki_fp_filters" || key == "ki_locked" || key == "ki_keywords" || content.empty() || content == "~" || content == "-") {
                // Not a parameter of the part, or no value given.
            } else {
                part.fields[symbolFieldName(key)] = content;
            }
        }
        // A sheet used more than once gives each use its own references.
        if (const Node* instances = item.child("instances")) {
            for (const Node& project : instances->items) {
                if (project.head() != "project") continue;
                for (const Node& path : project.items) {
                    if (path.head() == "path" && path.value(0) == here && path.child("reference")) {
                        part.reference = path.child("reference")->value(0);
                    }
                }
            }
        }
        // A power symbol names a net by its supply input pin. One without such a pin (PWR_FLAG,
        // which only tells the check that the net is supplied) is a mark, not a name: were it
        // taken for a name, every net with such a flag would become one net.
        if (part.symbol.power && std::none_of(part.symbol.pins.begin(), part.symbol.pins.end(), [](const SymbolPin& pin) { return pin.type == PinType::PowerIn; })) {
            part.symbol.power = false;
            part.hideReference = true;
            if (part.reference.empty() || part.reference.front() != '#') part.reference = "#" + part.reference;
        }
        if (part.symbol.power && part.value.empty()) part.value = part.symbol.name;
        // The reference and the value stand where KiCad writes them, as large and turned as there. KiCad keeps such a
        // text turned with the part: its way and the side it is justified to go through the turn and the mirror of the
        // part, then it is written level or upwards around the middle that comes out.
        const SymbolTexts usual = symbolTexts(part);
        const auto place = [&](const Node* field, const std::string& text, Point usualPlace, double usualSize, bool& upright, Coord& size, Point& shift) {
            if (!field || !field->child("at") || text.empty()) return;
            double height = 1.27;
            double along = 0, over = 0;   // where the middle lies from the place, in halves of the text
            if (const Node* effects = field->child("effects")) {
                if (const Node* font = effects->child("font"); font && font->child("size")) height = std::clamp(font->child("size")->number(0), 0.1, 50.0);
                if (const Node* justify = effects->child("justify")) {
                    for (std::size_t n = 0; n + 1 < justify->items.size(); ++n) {
                        const std::string& side = justify->value(n);
                        if (side == "left") along = 1;
                        else if (side == "right") along = -1;
                        else if (side == "bottom") over = 1;
                        else if (side == "top") over = -1;
                    }
                }
            }
            if (std::abs(height - 1.27) > 0.01) size = fromMm(height * kKicadLetters);
            const double font = size > 0 ? static_cast<double>(size) : usualSize * 1e6;
            const double wide = core::emText(text, core::strokeFace()).width * font / 2, tall = 0.75 * font / 2;
            const bool up = static_cast<int>(std::lround(field->child("at")->number(2))) % 180 != 0;
            const Point local = up ? Point{static_cast<Coord>(-over * tall), static_cast<Coord>(along * wide)}
                                   : Point{static_cast<Coord>(along * wide), static_cast<Coord>(over * tall)};
            const Point turned = symbolPoint(part, local), origin = symbolPoint(part, {0, 0});
            const Point at = schPoint(*field->child("at"));
            const Point middle{at.x + turned.x - origin.x, at.y + turned.y - origin.y};
            upright = up != (part.rotation % 180 != 0);
            const double back = usual.centred ? 0 : wide;
            const Point start = upright ? Point{middle.x + static_cast<Coord>(tall), middle.y - static_cast<Coord>(back)}
                                        : Point{middle.x - static_cast<Coord>(back), middle.y - static_cast<Coord>(tall)};
            shift = {start.x - usualPlace.x, start.y - usualPlace.y};
        };
        if (usual.hasReference) place(referenceField, referenceText(part), usual.reference, 1.8, part.referenceUpright, part.referenceSize, part.referenceShift);
        place(valueField, part.value, usual.value, 1.5, part.valueUpright, part.valueSize, part.valueShift);
        schematic.symbols.push_back(part);
        if (report) ++report->symbols;
        // KiCad joins a hidden supply pin to the net of the pin's name without a wire (the VCC
        // and GND of logic chips). Here that is a power symbol of that name on the pin, not shown.
        if (!part.symbol.power) {
            for (const SymbolPin& pin : part.symbol.pins) {
                if (!pin.hidden || pin.type != PinType::PowerIn || pin.name.empty()) continue;
                SchSymbol tie;
                tie.symbol.name = "IMPLICIT";
                tie.symbol.prefix = "#PWR";
                tie.symbol.power = true;
                SymbolPin joint;
                joint.number = "1";
                joint.length = 0;
                joint.hidden = true;
                joint.type = PinType::PowerIn;
                tie.symbol.pins.push_back(joint);
                tie.reference = "#PWR" + part.reference + "_" + pin.number;
                tie.value = pin.name;
                tie.hideValue = true;
                tie.position = pinPosition(part, pin);
                schematic.symbols.push_back(tie);
                implicit = true;
            }
        }
    }
    bool implicit = false;
    bool legacyRead = false;
    LegacyLibrary legacy;
};

}  // namespace

static Schematic readKicadSchematic(const std::string& path, KicadProjectReport* report) {
    SchReader reader{report};
    Schematic schematic = reader.read(std::filesystem::path(path), std::string(), 0);
    if (reader.implicit) {
        reader.note("Hidden supply pins (VCC, GND of logic chips) are joined to the net of their name, as KiCad does, by power symbols that are not shown.");
    }
    repeatSheets(schematic);  // one file used by more boxes: one drawing, the parts paired
    return schematic;
}

// What the project file beside a board refers to: the footprints by their numbers, places in KiCad's own coordinates.
struct KicadPlaces {
    std::map<std::string, std::size_t> footprints;
    double minX = 0, maxY = 0;
};

static void readKicadBoard(const std::string& text, Board& board, KicadProjectReport* report, KicadPlaces* places = nullptr) {
    const Node root = Parser(text).parse("board");
    if (root.head() != "kicad_pcb") {
        throw std::runtime_error("This is not a KiCad board");
    }
    std::set<std::string> said;
    const auto note = [&](const std::string& words) {
        if (report && said.insert(words).second) report->notes.push_back(words);
    };
    if (const Node* general = root.child("general")) {
        if (const Node* thickness = general->child("thickness")) board.thickness = fromMm(thickness->number(0));
    }
    // The copper layers, in the order they lie in the board: F.Cu, the inner ones by their number, B.Cu.
    // A copper layer is known by its kind (signal, power, mixed, jumper), not only by a name ending in
    // .Cu: KiCad 5 and before let the maker rename them - (1 GND signal) - and the tracks then name the
    // layer so. KiCad 6 and later keep the name In1.Cu and give the maker's name after the kind.
    std::vector<std::pair<int, std::string>> copper;
    std::map<std::string, std::string> copperAlias;  // the maker's name -> the layer's own name
    if (const Node* layers = root.child("layers")) {
        for (const Node& layer : layers->items) {
            if (!layer.isList || layer.items.size() < 2 || layer.items[0].isList || layer.items[1].isList) continue;
            const std::string& name = layer.items[1].text;
            const std::string kind = layer.items.size() > 2 && !layer.items[2].isList ? layer.items[2].text : std::string();
            const bool cu = (name.size() > 3 && name.compare(name.size() - 3, 3, ".Cu") == 0) ||
                            kind == "signal" || kind == "power" || kind == "mixed" || kind == "jumper";
            if (!cu) continue;
            const int ordinal = std::atoi(layer.items[0].text.c_str());
            const int order = name == "F.Cu" ? -1 : name == "B.Cu" ? 1000000 : ordinal;
            copper.emplace_back(order, name);
            if (layer.items.size() > 3 && !layer.items[3].isList && layer.items[3].text != "hide" && !layer.items[3].text.empty()) {
                copperAlias[layer.items[3].text] = name;
            }
        }
    }
    std::sort(copper.begin(), copper.end());
    board.copperLayers = std::max<int>(2, static_cast<int>(copper.size()));
    const auto layerOf = [&](const std::string& given) {
        const auto alias = copperAlias.find(given);
        const std::string& name = alias == copperAlias.end() ? given : alias->second;
        for (std::size_t i = 0; i < copper.size(); ++i) {
            if (copper[i].second == name) return static_cast<int>(i);
        }
        return name == "B.Cu" ? board.copperLayers - 1 : 0;
    };
    const auto isCopper = [&](const std::string& name) {
        if (name.size() >= 3 && name.compare(name.size() - 3, 3, ".Cu") == 0) return true;
        if (copperAlias.count(name)) return true;
        return std::any_of(copper.begin(), copper.end(), [&](const auto& layer) { return layer.second == name; });
    };
    // Nets by number (KiCad up to 9) or by name (KiCad 10).
    std::map<std::string, std::string> netNames;
    for (const Node& item : root.items) {
        if (item.head() == "net" && !item.value(1).empty()) netNames[item.value(0)] = item.value(1);
    }
    const auto netOf = [&](const Node& owner) {
        const Node* net = owner.child("net");
        if (!net) return 0;
        std::string name = net->value(1);
        if (name.empty()) {
            const auto found = netNames.find(net->value(0));
            name = found != netNames.end() ? found->second : net->value(0);
            if (found == netNames.end() && !netNames.empty()) name.clear();  // a bare number that names nothing
            if (name == "0" && netNames.empty()) name.clear();
        }
        return name.empty() ? 0 : board.addNet(name);
    };

    // The outline: what is drawn on Edge.Cuts, as chains of lines.
    struct Piece {
        Vec2 a, b;
    };
    std::vector<Piece> pieces;
    std::vector<std::vector<Vec2>> closed;
    const auto plain = [](const Node& node, std::size_t first = 0) { return Vec2{node.number(first) * 1e6, node.number(first + 1) * 1e6}; };
    // A drawing on Edge.Cuts outside the footprints, or inside one (some boards draw their outline as a
    // footprint): there its points are turned and moved with the footprint.
    const auto outlineOf = [&](const Node& item, const std::string& kind, const std::function<Vec2(Vec2)>& toBoard) {
        const auto raw = [&](const Node& node, std::size_t first = 0) { return toBoard(plain(node, first)); };
        if (kind == "gr_line" && item.child("start") && item.child("end")) {
            pieces.push_back({raw(*item.child("start")), raw(*item.child("end"))});
        } else if (kind == "gr_rect" && item.child("start") && item.child("end")) {
            const Vec2 a = raw(*item.child("start")), b = raw(*item.child("end"));
            closed.push_back({a, {b.x, a.y}, b, {a.x, b.y}});
        } else if (kind == "gr_poly" && item.child("pts")) {
            std::vector<Vec2> corners;
            for (const Node& point : item.child("pts")->items) {
                if (point.head() == "xy") corners.push_back(raw(point));
            }
            if (corners.size() >= 3) closed.push_back(corners);
        } else if (kind == "gr_circle" && item.child("center") && item.child("end")) {
            const Vec2 c = raw(*item.child("center")), rim = raw(*item.child("end"));
            const double r = std::hypot(rim.x - c.x, rim.y - c.y);
            std::vector<Vec2> corners;
            for (int i = 0; i < 72; ++i) {
                const double a = i * 3.14159265358979323846 / 36;
                corners.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a)});
            }
            closed.push_back(corners);
        } else if (kind == "gr_curve" && item.child("pts")) {
            // A cubic Bézier curve from its four points, as short straight pieces.
            std::vector<Vec2> control;
            for (const Node& point : item.child("pts")->items) {
                if (point.head() == "xy") control.push_back(raw(point));
            }
            if (control.size() == 4) {
                Vec2 last = control[0];
                for (int i = 1; i <= 16; ++i) {
                    const double t = i / 16.0, u = 1 - t;
                    const double a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
                    const Vec2 next{a * control[0].x + b * control[1].x + c * control[2].x + d * control[3].x,
                                    a * control[0].y + b * control[1].y + c * control[2].y + d * control[3].y};
                    pieces.push_back({last, next});
                    last = next;
                }
            }
        } else if (kind == "gr_arc" && item.child("start") && item.child("mid") && item.child("end")) {
            const auto point = [&](const char* name) {
                const Vec2 p = raw(*item.child(name));
                return Point{checkedCoord(p.x), checkedCoord(p.y)};
            };
            for (const auto& [from, to] : arcChords(point("start"), point("mid"), point("end"))) {
                pieces.push_back({toVec(from), toVec(to)});
            }
        } else if (kind == "gr_arc" && item.child("start") && item.child("end") && item.child("angle")) {
            // The old form (KiCad 5 and before): (start) is the centre, (end) the first point, turned by the angle.
            const Vec2 centre = plain(*item.child("start")), first = plain(*item.child("end"));
            const double sweep = item.child("angle")->number(0) * 3.14159265358979323846 / 180.0;
            const int steps = std::max(4, static_cast<int>(std::ceil(std::abs(sweep) / (3.14159265358979323846 / 16))));
            const double dx = first.x - centre.x, dy = first.y - centre.y;
            Vec2 last = toBoard(first);
            for (int i = 1; i <= steps; ++i) {
                const double a = sweep * i / steps;
                const Vec2 next = toBoard({centre.x + dx * std::cos(a) - dy * std::sin(a), centre.y + dx * std::sin(a) + dy * std::cos(a)});
                pieces.push_back({last, next});
                last = next;
            }
        }
    };
    for (const Node& item : root.items) {
        const std::string& kind = item.head();
        if (kind.rfind("gr_", 0) == 0) {
            const Node* layer = item.child("layer");
            if (layer && layer->value(0) == "Edge.Cuts") outlineOf(item, kind, [](Vec2 p) { return p; });
            continue;  // drawings on the other layers are read once the board has its place
        }
        if ((kind != "footprint" && kind != "module") || !item.child("at")) continue;
        const Node& at = *item.child("at");
        const Vec2 origin = plain(at);
        const double turn = (at.items.size() > 2 ? at.number(2) : 0.0) * 3.14159265358979323846 / 180;
        const double c = std::cos(turn), sn = std::sin(turn);
        for (const Node& drawing : item.items) {
            const std::string& head = drawing.head();
            if (head.rfind("fp_", 0) != 0) continue;
            const Node* layer = drawing.child("layer");
            if (!layer || layer->value(0) != "Edge.Cuts") continue;
            // KiCad turns a footprint counter-clockwise on a sheet whose Y runs down.
            outlineOf(drawing, "gr_" + head.substr(3), [&](Vec2 p) {
                return Vec2{origin.x + p.x * c + p.y * sn, origin.y - p.x * sn + p.y * c};
            });
        }
    }
    const auto& raw = plain;  // from here on, points as the file has them
    // Lines are joined end to end into closed rings.
    const auto near = [](Vec2 p, Vec2 q) { return std::hypot(p.x - q.x, p.y - q.y) < 20'000; };  // 20 µm
    std::vector<char> used(pieces.size(), 0);
    for (std::size_t first = 0; first < pieces.size(); ++first) {
        if (used[first]) continue;
        used[first] = 1;
        std::vector<Vec2> ring = {pieces[first].a, pieces[first].b};
        for (bool grown = true; grown && !near(ring.front(), ring.back());) {
            grown = false;
            for (std::size_t i = 0; i < pieces.size(); ++i) {
                if (used[i]) continue;
                if (near(pieces[i].a, ring.back())) {
                    ring.push_back(pieces[i].b);
                } else if (near(pieces[i].b, ring.back())) {
                    ring.push_back(pieces[i].a);
                } else {
                    continue;
                }
                used[i] = 1;
                grown = true;
                break;
            }
        }
        if (ring.size() >= 4 && near(ring.front(), ring.back())) {
            ring.pop_back();
            closed.push_back(ring);
        } else {
            note("A part of the board outline is not a closed line and was left out.");
        }
    }
    // The largest ring is the board; rings inside it would be cut-outs.
    const auto area = [](const std::vector<Vec2>& ring) {
        double sum = 0;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const Vec2 p = ring[i], q = ring[(i + 1) % ring.size()];
            sum += p.x * q.y - q.x * p.y;
        }
        return std::abs(sum) / 2;
    };
    std::sort(closed.begin(), closed.end(), [&](const auto& a, const auto& b) { return area(a) > area(b); });

    // Everything is moved so that the lower left corner of the board is the origin; Y is turned up.
    double minX = 1e300, maxY = -1e300;
    const auto see = [&](Vec2 p) {
        minX = std::min(minX, p.x);
        maxY = std::max(maxY, p.y);
    };
    if (!closed.empty()) {
        for (Vec2 p : closed.front()) see(p);
    } else {
        for (const Node& item : root.items) {
            if ((item.head() == "footprint" || item.head() == "module") && item.child("at")) see(raw(*item.child("at")));
        }
        if (minX > 1e299) minX = 0, maxY = 0;
    }
    const auto place = [&](Vec2 p) { return Point{checkedCoord(p.x - minX), checkedCoord(maxY - p.y)}; };
    if (places) places->minX = minX, places->maxY = maxY;
    // KiCad's grid origin, where the grid of the board runs through.
    if (const Node* setup = root.child("setup")) {
        if (const Node* origin = setup->child("grid_origin")) board.gridOrigin = place(plain(*origin));
        // KiCad 5 and before keep the design rules in the board file (KiCad 6 in the .kicad_pro, read
        // by importKicadProject): the smallest track, via and drill, the micro vias.
        const auto mm = [&](const char* name, Coord& into) {
            if (const Node* rule = setup->child(name); rule && !rule->value(0).empty()) into = fromMm(rule->number(0));
        };
        mm("trace_min", board.rules.minTrackWidth);
        mm("via_min_size", board.rules.minViaDiameter);
        mm("via_min_drill", board.rules.minViaDrill);
        mm("via_min_drill", board.rules.minHole);
        mm("edge_clearance", board.rules.edgeClearance);
        mm("hole_to_hole_min", board.rules.holeToHole);
        if (const Node* micro = setup->child("uvias_allowed"); micro && micro->value(0) == "yes") {
            mm("uvia_size", board.rules.microViaDiameter);
            mm("uvia_drill", board.rules.microViaDrill);
        }
        if (board.rules.minViaDiameter > 0 && board.rules.minViaDrill > 0) {
            board.rules.minAnnularRing = std::min(board.rules.minAnnularRing, (board.rules.minViaDiameter - board.rules.minViaDrill) / 2);
        }
    }
    // KiCad 5: (net_class Default "..." (clearance 0.2) (trace_width 0.25) (via_dia 0.8) (via_drill 0.4) (add_net X)...).
    for (const Node& item : root.items) {
        if (item.head() != "net_class") continue;
        const auto mm = [&](const char* name) { const Node* n = item.child(name); return n && !n->value(0).empty() ? fromMm(n->number(0)) : Coord{0}; };
        if (item.value(0) == "Default") {
            if (mm("clearance") > 0) board.rules.clearance = mm("clearance");
            if (mm("trace_width") > 0) board.rules.trackWidth = mm("trace_width");
            if (mm("via_dia") > 0) board.rules.viaDiameter = mm("via_dia");
            if (mm("via_drill") > 0) board.rules.viaDrill = mm("via_drill");
            continue;
        }
        NetClass netClass;
        netClass.name = item.value(0);
        netClass.clearance = mm("clearance");
        netClass.trackWidth = mm("trace_width");
        netClass.viaDiameter = mm("via_dia");
        netClass.viaDrill = mm("via_drill");
        for (const Node& add : item.items) {
            if (add.head() == "add_net" && !add.value(0).empty()) netClass.patterns.push_back(add.value(0));
        }
        if (!netClass.patterns.empty()) board.rules.classes.push_back(netClass);
    }
    board.outline.clear();
    if (!closed.empty()) {
        for (Vec2 p : closed.front()) board.outline.push_back(place(p));
    } else {
        note("The board has no outline on Edge.Cuts.");
    }
    // The rings inside the board are openings cut through it.
    board.cutouts.clear();
    for (std::size_t ring = 1; ring < closed.size(); ++ring) {
        std::vector<Point> cutout;
        for (Vec2 p : closed[ring]) cutout.push_back(place(p));
        if (cutout.size() >= 3) board.cutouts.push_back(cutout);
    }

    // What is drawn on the board outside the footprints, on every layer that is not copper: the
    // silkscreen, the fabrication and user layers, comments. The footprint reader knows these
    // shapes as fp_...; the same shapes on a board are gr_...
    {
        Node shapes;
        shapes.isList = true;
        for (const Node& item : root.items) {
            const std::string& kind = item.head();
            if (kind.rfind("gr_", 0) != 0) continue;
            // KiCad 9 draws a shape on copper and its mask in one: (layers "F.Cu" "F.Mask"), as gold fingers are.
            std::vector<std::string> on;
            for (const char* which : {"layer", "layers"}) {
                if (const Node* named = item.child(which)) {
                    for (std::size_t i = 1; i < named->items.size(); ++i) if (!named->items[i].isList) on.push_back(named->items[i].text);
                }
            }
            for (const std::string& name : on) {
                if (name == "Edge.Cuts" || name == "knockout") continue;
                Node copy = item;
                copy.items[0].text = "fp_" + kind.substr(3);
                for (Node& child : copy.items) {
                    if (child.head() != "layer" && child.head() != "layers") continue;
                    child.items.resize(2);
                    child.items[0].text = "layer", child.items[1].text = name;
                }
                if (name.rfind("User.", 0) == 0) {
                    // The maker's own layers are one here, always seen: an area filled on them would hide the board.
                    std::erase_if(copy.items, [](const Node& child) { return child.head() == "fill"; });
                    Node fill, word, no;
                    fill.isList = true;
                    word.text = "fill", no.text = "no";
                    fill.items = {word, no};
                    copy.items.push_back(fill);
                }
                if (kind == "gr_text") {
                    // (gr_text "words" ...) reads like (fp_text user "words" ...).
                    Node user;
                    user.text = "user";
                    copy.items.insert(copy.items.begin() + 1, user);
                }
                shapes.items.push_back(copy);
            }
        }
        // readFootprintGraphics turned Y up around the origin; here the origin is the board's corner.
        const auto moved = [&](Point p) { return place(Vec2{static_cast<double>(p.x), -static_cast<double>(p.y)}); };
        const auto settle = [&](FootprintGraphic& graphic) {
            graphic.a = moved(graphic.a);
            graphic.b = moved(graphic.b);
            for (Point& p : graphic.points) p = moved(p);
        };
        Node others;
        others.isList = true;
        for (Node& item : shapes.items) {
            Node* layer = nullptr;
            for (Node& child : item.items) {
                if (child.head() == "layer") layer = &child;
            }
            const std::string name = layer->value(0);
            if (!isCopper(name)) {
                others.items.push_back(item);
                continue;
            }
            // Drawn in copper: lines and letters become tracks of no net, so they are etched and checked like any copper.
            const int copperLayer = layerOf(name);
            layer->items[1].text = copperLayer == board.copperLayers - 1 ? "B.SilkS" : "F.SilkS";  // read as a drawing first
            Node one;
            one.isList = true;
            one.items.push_back(item);
            Footprint read;
            readFootprintGraphics(one, read);
            for (FootprintGraphic& graphic : read.graphics) {
                settle(graphic);
                Track track;
                track.layer = copperLayer;
                track.width = graphic.width > 0 ? graphic.width : fromMm(0.15);
                const auto lay = [&](Point a, Point b) {
                    if (a == b) return;
                    track.a = a;
                    track.b = b;
                    board.tracks.push_back(track);
                };
                if (graphic.kind == FootprintGraphic::Kind::Line) {
                    lay(graphic.a, graphic.b);
                } else if (graphic.kind == FootprintGraphic::Kind::Arc) {
                    const std::vector<Point> path = graphicPath(graphic);
                    for (std::size_t i = 1; i < path.size(); ++i) lay(path[i - 1], path[i]);
                } else if (graphic.kind == FootprintGraphic::Kind::Text) {
                    PlacedGraphic placed;
                    placed.graphic = &graphic;
                    placed.back = graphic.back;
                    placed.points = {graphic.a};
                    placed.text = graphic.text;
                    placed.rotation = graphic.rotation;
                    track.width = textPenWidth(graphic);
                    for (const auto& [from, to] : placedTextStrokes(placed)) lay(from, to);
                } else if (graphic.kind == FootprintGraphic::Kind::Polygon && !graphic.filled) {
                    for (std::size_t i = 0; i < graphic.points.size(); ++i) lay(graphic.points[i], graphic.points[(i + 1) % graphic.points.size()]);
                } else {
                    // A filled shape in copper: copper of its outline, of the net the shape names (or of
                    // none), drawn as it is - no clearance cut from it, as in KiCad.
                    Zone pour;
                    pour.layer = copperLayer;
                    pour.net = netOf(item);
                    pour.padConnection = Zone::PadConnection::Solid;
                    pour.minWidth = fromMm(0.1);
                    pour.keepIslands = true;  // it stands where it was drawn, joined to something or not
                    pour.solid = true;
                    if (graphic.kind == FootprintGraphic::Kind::Polygon) {
                        pour.outline = graphic.points;
                    } else if (graphic.kind == FootprintGraphic::Kind::Circle) {
                        const double radius = static_cast<double>(graphic.radius) + static_cast<double>(graphic.width) / 2;
                        for (int i = 0; i < 48; ++i) {
                            const double angle = i * 3.14159265358979323846 / 24;
                            pour.outline.push_back({graphic.a.x + toCoord(radius * std::cos(angle)),
                                                    graphic.a.y + toCoord(radius * std::sin(angle))});
                        }
                    }
                    if (pour.outline.size() >= 3) {
                        board.zones.push_back(pour);
                        if (report) ++report->zones;
                        note("Filled shapes drawn in copper outside the footprints became copper of their outline, drawn as it is.");
                    }
                }
            }
        }
        Footprint sheet;
        readFootprintGraphics(others, sheet);
        for (FootprintGraphic graphic : sheet.graphics) {
            settle(graphic);
            board.drawings.push_back(graphic);
        }
    }

    for (const Node& item : root.items) {
        const std::string& kind = item.head();
        if ((kind == "footprint" || kind == "module") && item.child("at")) {
            const bool back = item.child("layer") && item.child("layer")->value(0) == "B.Cu";
            Footprint part = footprintFromNode(item, back, item.child("at")->number(2));
            part.name = afterColon(item.value(0));
            const Node& at = *item.child("at");
            part.position = place(raw(at));
            part.rotation = at.number(2);
            part.side = back ? Side::Back : Side::Front;
            if (const Node* locked = item.child("locked")) part.locked = locked->value(0) != "no";
            part.locked = part.locked || std::any_of(item.items.begin(), item.items.end(), [](const Node& n) { return !n.isList && n.text == "locked"; });
            for (const Node& property : item.items) {
                if (property.head() == "property" && property.value(0) == "Reference") part.reference = property.value(1);
                if (property.head() == "property" && property.value(0) == "Value") part.value = property.value(1);
                if (property.head() == "fp_text" && property.value(0) == "reference") part.reference = property.value(1);
                if (property.head() == "fp_text" && property.value(0) == "value") part.value = property.value(1);
                if (property.head() == "attr") {
                    part.doNotPlace = std::any_of(property.items.begin(), property.items.end(), [](const Node& n) { return !n.isList && n.text == "dnp"; });
                }
            }
            // The pads: in a board file their angle is that on the board, and a part on the back is written mirrored.
            std::size_t next = 0;
            for (const Node& padNode : item.items) {
                if (padNode.head() != "pad" || next >= part.pads.size()) continue;
                // footprintFromNode leaves out the pads it cannot keep, in the same order.
                Pad& pad = part.pads[next];
                const Node* padAt = padNode.child("at");
                if (pad.name != padNode.value(0) || !padAt || pad.offset.x != fromMm(padAt->number(0)) || pad.offset.y != -fromMm(padAt->number(1))) {
                    continue;
                }
                ++next;
                pad.net = netOf(padNode);
                const double onBoard = padAt->number(2);
                pad.rotation = back ? part.rotation - onBoard : onBoard - part.rotation;
                if (back) pad.offset.x = -pad.offset.x;  // the file has it as it lies on the board; here a part on the back is mirrored left to right when placed
            }
            if (back) {
                for (FootprintGraphic& graphic : part.graphics) {
                    graphic.back = !graphic.back;
                    graphic.a = {-graphic.a.x, graphic.a.y};
                    graphic.b = {-graphic.b.x, graphic.b.y};
                    if (graphic.kind == FootprintGraphic::Kind::Arc) graphic.radius = -graphic.radius;  // mirrored, it bows the other way
                    for (Point& p : graphic.points) p = {-p.x, p.y};
                }
            }
            for (FootprintGraphic& graphic : part.graphics) {
                if (graphic.kind == FootprintGraphic::Kind::Text) graphic.rotation -= part.rotation;  // written as it stands on the board
            }
            // The 3D model the footprint names and how it sits: read later from the libraries or from KiCad's
            // model folders (step::kicadModels), as a part on the back turned half round as its pads are.
            for (const Node& model : item.items) {
                if (model.head() != "model" || model.value(0).empty()) continue;
                const Node* hide = model.child("hide");   // (model "..." hide ...) or (hide yes)
                if ((hide && hide->value(0) != "no") || std::any_of(model.items.begin() + 2, model.items.end(), [](const Node& n) { return !n.isList && n.text == "hide"; })) continue;
                ModelPlacement placement;
                const auto three = [&](const char* name, double* into) {
                    const Node* group = model.child(name);
                    const Node* xyz = group ? group->child("xyz") : nullptr;
                    if (xyz) {
                        for (std::size_t i = 0; i < 3; ++i) into[i] = xyz->number(i);
                    }
                };
                three("offset", placement.offset);
                three("rotate", placement.rotate);
                three("scale", placement.scale);
                if (part.modelName.empty()) part.modelName = model.value(0), part.modelPlacement = placement;
                else part.furtherModels.push_back({model.value(0), placement});
            }
            if (places) {
                for (const char* number : {"uuid", "tstamp"}) {
                    if (const Node* own = item.child(number)) places->footprints[own->value(0)] = board.footprints.size();
                }
            }
            board.footprints.push_back(part);
            if (report) ++report->footprints;
        } else if (kind == "segment" && item.child("start") && item.child("end")) {
            Track track;
            track.net = netOf(item);
            track.layer = layerOf(item.child("layer") ? item.child("layer")->value(0) : "F.Cu");
            track.a = place(raw(*item.child("start")));
            track.b = place(raw(*item.child("end")));
            track.width = item.child("width") ? fromMm(item.child("width")->number(0)) : fromMm(0.25);
            board.tracks.push_back(track);
            if (report) ++report->tracks;
        } else if (kind == "arc" && item.child("start") && item.child("mid") && item.child("end")) {
            Track track;
            track.net = netOf(item);
            track.layer = layerOf(item.child("layer") ? item.child("layer")->value(0) : "F.Cu");
            track.width = item.child("width") ? fromMm(item.child("width")->number(0)) : fromMm(0.25);
            // One track that is an arc, as KiCad has it: from its start to its end through its middle.
            track.a = place(raw(*item.child("start")));
            track.b = place(raw(*item.child("end")));
            track.bow = arcBow(track.a, track.b, place(raw(*item.child("mid"))));
            if (track.a == track.b) {
                // A whole circle cannot be one arc: it is two halves.
                for (const auto& [from, to] : arcChords(track.a, place(raw(*item.child("mid"))), track.b)) {
                    Track piece = track;
                    piece.bow = 0;
                    piece.a = from;
                    piece.b = to;
                    board.tracks.push_back(piece);
                }
            } else {
                board.tracks.push_back(track);
            }
            if (report) ++report->tracks;
        } else if (kind == "via" && item.child("at")) {
            Via via;
            via.net = netOf(item);
            via.position = place(raw(*item.child("at")));
            via.diameter = item.child("size") ? fromMm(item.child("size")->number(0)) : fromMm(0.6);
            via.drill = item.child("drill") ? fromMm(item.child("drill")->number(0)) : fromMm(0.3);
            if (const Node* layers = item.child("layers"); layers && layers->items.size() >= 3) {
                // A blind, buried or micro via says the two layers it joins.
                const int from = layerOf(layers->items[1].text), to = layerOf(layers->items[2].text);
                if (from != to) setViaLayers(board, via, from, to);
            }
            board.vias.push_back(via);
            if (report) ++report->vias;
        } else if (kind == "zone" && item.child("polygon") && item.child("polygon")->child("pts")) {
            std::vector<Point> outline;
            for (const Node& point : item.child("polygon")->child("pts")->items) {
                if (point.head() == "xy") outline.push_back(place(raw(point)));
            }
            if (outline.size() < 3) continue;
            // KiCad keeps every teardrop as a zone of its own and makes them anew when the board changes; so are ours,
            // out of tracks. As pours they would fill the list of pours and stay behind when a track goes.
            if (const Node* attributes = item.child("attr"); attributes && attributes->child("teardrop")) {
                board.teardrops = true;
                continue;
            }
            std::vector<std::string> layers;
            if (const Node* layer = item.child("layer")) layers.push_back(layer->value(0));
            if (const Node* several = item.child("layers")) {
                for (std::size_t i = 1; i < several->items.size(); ++i) layers.push_back(several->items[i].text);
            }
            const bool everyLayer = std::any_of(layers.begin(), layers.end(), [](const std::string& l) { return l == "*.Cu" || l == "F&B.Cu"; });
            if (const Node* rules = item.child("keepout")) {
                Keepout keepout{everyLayer || layers.size() != 1 ? -1 : layerOf(layers.front()), outline};
                // What it forbids: (tracks not_allowed) (vias not_allowed) (copperpour not_allowed) (footprints not_allowed).
                const auto forbids = [&](const char* what, bool otherwise) {
                    const Node* flag = rules->child(what);
                    return flag ? flag->value(0) == "not_allowed" : otherwise;
                };
                keepout.tracks = forbids("tracks", true);
                keepout.vias = forbids("vias", true);
                const bool pour = forbids("copperpour", true);
                keepout.copper = keepout.tracks || keepout.vias || pour;
                keepout.parts = forbids("footprints", false);
                if (!keepout.copper && !keepout.parts) continue;   // forbids nothing we keep
                if (!keepout.copper) keepout.tracks = keepout.vias = true;
                board.keepouts.push_back(keepout);
                continue;
            }
            Zone zone;
            zone.net = netOf(item);
            zone.outline = outline;
            if (const Node* thickness = item.child("min_thickness")) zone.minWidth = std::max<Coord>(fromMm(0.1), fromMm(thickness->number(0)));
            zone.padConnection = Zone::PadConnection::Thermal;
            if (const Node* connect = item.child("connect_pads")) {
                if (connect->value(0) == "yes") zone.padConnection = Zone::PadConnection::Solid;
                if (connect->value(0) == "no") zone.padConnection = Zone::PadConnection::None;
                if (const Node* gap = connect->child("clearance")) zone.clearance = std::max<Coord>(0, fromMm(gap->number(0)));
            }
            if (const Node* priority = item.child("priority")) zone.priority = static_cast<int>(priority->number(0));
            if (const Node* name = item.child("name")) zone.name = name->value(0);
            if (const Node* fill = item.child("fill")) {
                if (const Node* gap = fill->child("thermal_gap")) zone.thermalGap = fromMm(gap->number(0));
                if (const Node* spoke = fill->child("thermal_bridge_width")) zone.spokeWidth = fromMm(spoke->number(0));
                if (const Node* mode = fill->child("mode"); mode && mode->value(0) == "hatch") {
                    zone.hatched = true;
                    if (const Node* width = fill->child("hatch_thickness")) zone.hatchWidth = std::max<Coord>(zone.minWidth, fromMm(width->number(0)));
                    if (const Node* gap = fill->child("hatch_gap")) zone.hatchGap = std::max<Coord>(fromMm(0.1), fromMm(gap->number(0)));
                    if (const Node* angle = fill->child("hatch_orientation")) zone.hatchAngle = angle->number(0);
                }
            }
            for (const std::string& layer : layers) {
                if (!isCopper(layer) || layer == "*.Cu" || layer == "F&B.Cu") continue;
                zone.layer = layerOf(layer);
                board.zones.push_back(zone);
                if (report) ++report->zones;
            }
            if (everyLayer) {
                for (int layer = 0; layer < board.copperLayers; ++layer) {
                    zone.layer = layer;
                    board.zones.push_back(zone);
                    if (report) ++report->zones;
                }
            }
        }
    }
    if (const Node* title = root.child("title_block")) {
        if (const Node* name = title->child("title")) {
            if (!name->value(0).empty()) board.name = name->value(0);
        }
    }
    // Pads of one footprint with the same number are one pin: a mounting hole with a ring of small holes round
    // it, its pads all "1", only one of them given the net in the file. KiCad's netlist gives the net to all;
    // so here, or the others are copper of no net on that net's copper.
    for (Footprint& footprint : board.footprints) {
        std::map<std::string, int> netOf;
        for (const Pad& pad : footprint.pads) {
            if (!pad.name.empty() && pad.net > 0) netOf.emplace(pad.name, pad.net);
        }
        for (Pad& pad : footprint.pads) {
            if (pad.net != 0 || pad.name.empty() || pad.type == PadType::Mechanical) continue;
            if (const auto found = netOf.find(pad.name); found != netOf.end()) pad.net = found->second;
        }
    }
    if (board.teardrops) {
        addTeardrops(board);
        note("Teardrops were laid anew.");
    }
    fillZones(board);
}

namespace {

// The design rules of a KiCad 6 project and later, in its .kicad_pro (JSON): the board's smallest
// sizes and the net classes - Default for the board, the others with the nets they hold.
void readKicadProjectRules(const std::string& text, Board& board, KicadProjectReport* report, const KicadPlaces& places) {
    nlohmann::json project;
    try {
        project = nlohmann::json::parse(text);
    } catch (const std::exception&) {
        if (report) report->notes.push_back("The .kicad_pro could not be read; the board has the design rules of ctrlBOARD.");
        return;
    }
    const auto mm = [](const nlohmann::json& from, const char* name, Coord& into) {
        if (from.is_object() && from.contains(name) && from[name].is_number()) into = fromMm(from[name].get<double>());
    };
    Rules& rules = board.rules;
    const nlohmann::json design = project.contains("board") ? project["board"].value("design_settings", nlohmann::json::object()) : nlohmann::json::object();
    const nlohmann::json limits = design.value("rules", nlohmann::json::object());
    Coord smallestClearance = 0;
    mm(limits, "min_clearance", smallestClearance);
    mm(limits, "min_track_width", rules.minTrackWidth);
    mm(limits, "min_via_diameter", rules.minViaDiameter);
    mm(limits, "min_via_annular_width", rules.minAnnularRing);
    mm(limits, "min_through_hole_diameter", rules.minHole);
    mm(limits, "min_through_hole_diameter", rules.minViaDrill);
    mm(limits, "min_hole_to_hole", rules.holeToHole);
    mm(limits, "min_hole_clearance", rules.holeClearance);
    mm(limits, "min_copper_edge_clearance", rules.edgeClearance);
    mm(limits, "min_silk_clearance", rules.silkClearance);

    // How heavy each finding is to the maker of the board, and what he looked at and found in order.
    static const std::pair<const char*, const char*> kinds[] = {
        {"clearance", "clearance"}, {"shorting_items", "short"}, {"unconnected_items", "unconnected"}, {"copper_edge_clearance", "edge_clearance"},
        {"invalid_outline", "open_outline"}, {"hole_clearance", "hole_clearance"}, {"track_width", "track_width"}, {"via_diameter", "via_diameter"},
        {"drill_out_of_range", "via_drill"}, {"drill_out_of_range", "hole_size"}, {"annular_width", "annular_ring"}, {"hole_to_hole", "hole_to_hole"},
        {"hole_near_hole", "hole_to_hole"}, {"courtyards_overlap", "courtyard_overlap"}, {"silk_over_copper", "silk_over_pad"},
        {"track_dangling", "dangling_track"}, {"items_not_allowed", "keepout"}, {"items_not_allowed", "keepout_part"},
        {"skew_out_of_range", "diff_pair_skew"}, {"length_out_of_range", "length_group"}, {"diff_pair_gap_out_of_range", "diff_pair_gap"},
        {"diff_pair_uncoupled_length_too_long", "diff_pair_uncoupled"}, {"solder_mask_bridge", "mask_bridge"}};
    const nlohmann::json weights = design.value("rule_severities", nlohmann::json::object());
    int silent = 0;
    for (const auto& [kicad, ours] : kinds) {
        if (!weights.is_object() || !weights.contains(kicad) || !weights[kicad].is_string()) continue;
        const std::string weight = weights[kicad].get<std::string>();
        if (weight == "error") rules.severity[ours] = Severity::Error;
        else if (weight == "warning") rules.severity[ours] = Severity::Warning;
        else if (weight == "ignore") rules.severity[ours] = Severity::Ignore, ++silent;
    }
    if (silent > 0 && report) report->notes.push_back("Checks that the KiCad project ignores are ignored here too: " + std::to_string(silent) + ".");
    // "courtyards_overlap|x|y|footprint|footprint": the two footprints say where our finding stands; the end of a track
    // is a place of its own. The others are found elsewhere by our check, and are reported again.
    int left = 0;
    for (const nlohmann::json& entry : design.value("drc_exclusions", nlohmann::json::array())) {
        const nlohmann::json& words = entry.is_array() && !entry.empty() ? entry[0] : entry;
        if (!words.is_string()) continue;
        std::vector<std::string> parts;
        std::istringstream line(words.get<std::string>());
        for (std::string part; std::getline(line, part, '|');) parts.push_back(part);
        if (parts.size() < 5) continue;
        const auto a = places.footprints.find(parts[3]), b = places.footprints.find(parts[4]);
        if (parts[0] == "courtyards_overlap" && a != places.footprints.end() && b != places.footprints.end()) {
            const Point p = board.footprints[a->second].position, q = board.footprints[b->second].position;
            rules.excluded.push_back({"courtyard_overlap", {(p.x + q.x) / 2, (p.y + q.y) / 2}});
        } else if (parts[0] == "track_dangling" || parts[0] == "via_dangling") {
            rules.excluded.push_back({"dangling_track", {checkedCoord(std::strtod(parts[1].c_str(), nullptr) - places.minX), checkedCoord(places.maxY - std::strtod(parts[2].c_str(), nullptr))}});
        } else {
            ++left;
        }
    }
    if (left > 0 && report) report->notes.push_back("Findings the KiCad project lists as in order that are reported again here: " + std::to_string(left) + ".");

    const nlohmann::json settings = project.value("net_settings", nlohmann::json::object());
    std::map<std::string, NetClass> others;
    for (const nlohmann::json& kicad : settings.value("classes", nlohmann::json::array())) {
        const std::string name = kicad.value("name", std::string());
        NetClass netClass;
        netClass.name = name;
        mm(kicad, "clearance", netClass.clearance);
        mm(kicad, "track_width", netClass.trackWidth);
        mm(kicad, "via_diameter", netClass.viaDiameter);
        mm(kicad, "via_drill", netClass.viaDrill);
        if (name == "Default") {
            if (netClass.clearance > 0) rules.clearance = netClass.clearance;
            if (netClass.trackWidth > 0) rules.trackWidth = netClass.trackWidth;
            if (netClass.viaDiameter > 0) rules.viaDiameter = netClass.viaDiameter;
            if (netClass.viaDrill > 0) rules.viaDrill = netClass.viaDrill;
            continue;
        }
        // KiCad 6 lists the nets in the class itself.
        for (const nlohmann::json& net : kicad.value("nets", nlohmann::json::array())) {
            if (net.is_string()) netClass.patterns.push_back(net.get<std::string>());
        }
        others[name] = netClass;
    }
    // KiCad 7 and later: the nets by name or by pattern, kept beside the classes.
    if (settings.contains("netclass_assignments") && settings["netclass_assignments"].is_object()) {
        for (const auto& [net, name] : settings["netclass_assignments"].items()) {
            const std::string className = name.is_string() ? name.get<std::string>() : name.is_array() && !name.empty() && name[0].is_string() ? name[0].get<std::string>() : std::string();
            if (others.count(className)) others[className].patterns.push_back(net);
        }
    }
    for (const nlohmann::json& rule : settings.value("netclass_patterns", nlohmann::json::array())) {
        const std::string className = rule.value("netclass", std::string());
        if (others.count(className) && rule.contains("pattern") && rule["pattern"].is_string()) others[className].patterns.push_back(rule["pattern"].get<std::string>());
    }
    for (auto& [name, netClass] : others) {
        if (!netClass.patterns.empty()) rules.classes.push_back(netClass);
    }
    // No clearance on the board under the smallest KiCad allows anywhere.
    rules.clearance = std::max(rules.clearance, smallestClearance);
}

}  // namespace

void importKicadBoard(const std::string& text, Board& board, KicadProjectReport* report) {
    intoBoard(board, report, [&](Board& made, KicadProjectReport* told) { readKicadBoard(text, made, told); });
}

Schematic importKicadSchematic(const std::string& path, KicadProjectReport* report) {
    Schematic made = readKicadSchematic(path, report);
    checkSchematic(made);
    return made;
}

Board importKicadProject(const std::string& path, KicadProjectReport* report) {
    namespace fs = std::filesystem;
    const fs::path given(path);
    // By name, not replace_extension: a project named "stmbl_5.0" has its files as stmbl_5.0.kicad_sch.
    const fs::path base = given.parent_path() / given.stem();
    fs::path schematic = base.string() + ".kicad_sch";
    const fs::path pcb = base.string() + ".kicad_pcb";
    // A project of KiCad 5 or before has its schematic as .sch.
    if (!fs::exists(schematic) && fs::exists(base.string() + ".sch")) schematic = base.string() + ".sch";
    if (!fs::exists(schematic) && !fs::exists(pcb)) {
        throw std::runtime_error("There is no " + schematic.filename().string() + " or " + pcb.filename().string() + " next to " + given.filename().string());
    }
    Board board;
    board.name = given.stem().string();
    if (fs::exists(pcb)) {
        KicadPlaces places;
        const std::string text = readFile(pcb);
        intoBoard(board, report, [&](Board& made, KicadProjectReport* told) { readKicadBoard(text, made, told, &places); });
        if (fs::exists(base.string() + ".kicad_pro")) {
            readKicadProjectRules(readFile(base.string() + ".kicad_pro"), board, report, places);
            // The copper keeps the clearances of the project, not those it was read with.
            if (board.teardrops) addTeardrops(board);
            fillZones(board);
        }
    } else if (report) {
        report->notes.push_back("The project has no board file; the board is empty.");
    }
    if (fs::exists(schematic)) {
        board.schematic = importKicadSchematic(schematic.string(), report);
    } else if (report) {
        report->notes.push_back("The project has no schematic file.");
    }
    if (board.name.empty()) board.name = given.stem().string();
    return board;
}


}  // namespace ctrlboard::io
