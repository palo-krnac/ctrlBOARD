#include "ctrlboard/io/EagleImport.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>

#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/SchEdit.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/io/BoardFile.h"
#include "IntoBoard.h"

namespace ctrlboard::io {

using namespace ctrlboard::core;

namespace {

constexpr double kPi = 3.14159265358979323846;

// ---- a small XML reader: elements, attributes and text, as EAGLE writes them -------------------------
struct Element {
    std::string name;
    std::map<std::string, std::string> attributes;
    std::vector<Element> children;
    std::string text;

    const std::string& attr(const std::string& key) const {
        static const std::string empty;
        const auto found = attributes.find(key);
        return found == attributes.end() ? empty : found->second;
    }
    double number(const std::string& key, double otherwise = 0) const {
        return checkedWholeNumber(attr(key), otherwise);
    }
    const Element* child(const std::string& childName) const {
        for (const Element& element : children) {
            if (element.name == childName) return &element;
        }
        return nullptr;
    }
    // The element at the end of a path of names: "drawing/board/plain".
    const Element* at(const std::string& path) const {
        const Element* here = this;
        for (std::size_t from = 0; here && from <= path.size();) {
            const std::size_t to = std::min(path.find('/', from), path.size());
            here = here->child(path.substr(from, to - from));
            from = to + 1;
        }
        return here;
    }
};

class XmlReader {
public:
    explicit XmlReader(const std::string& text) : m_text(text) {}

    Element read() {
        checkFileSize(m_text.size(), ImportLimits::xmlBytes, "The EAGLE file");
        std::size_t elements = 0, attributes = 0;
        Element root;
        root.name = "#document";
        std::vector<Element*> open{&root};
        while (m_at < m_text.size()) {
            if (m_text[m_at] != '<') {
                const std::size_t next = m_text.find('<', m_at);
                open.back()->text += decode(m_text.substr(m_at, next == std::string::npos ? std::string::npos : next - m_at));
                m_at = next == std::string::npos ? m_text.size() : next;
                continue;
            }
            if (m_text.compare(m_at, 4, "<!--") == 0) {
                skipPast("-->");
            } else if (m_text.compare(m_at, 9, "<![CDATA[") == 0) {
                const std::size_t end = m_text.find("]]>", m_at);
                open.back()->text += m_text.substr(m_at + 9, end == std::string::npos ? std::string::npos : end - m_at - 9);
                m_at = end == std::string::npos ? m_text.size() : end + 3;
            } else if (m_text.compare(m_at, 2, "<?") == 0) {
                skipPast("?>");
            } else if (m_text.compare(m_at, 2, "<!") == 0) {
                // <!DOCTYPE ...> with an inner part in brackets perhaps.
                int depth = 0;
                for (; m_at < m_text.size(); ++m_at) {
                    if (m_text[m_at] == '[') ++depth;
                    if (m_text[m_at] == ']') --depth;
                    if (m_text[m_at] == '>' && depth <= 0) break;
                }
                ++m_at;
            } else if (m_text.compare(m_at, 2, "</") == 0) {
                m_at += 2;
                const std::string closing = name();
                skipPast(">");
                // Closed in another order than opened, the elements would lie in each other otherwise than they were written.
                if (open.size() < 2 || open.back()->name != closing) {
                    damaged(open.size() < 2 ? "</" + closing + "> closes nothing" : "<" + open.back()->name + "> is closed by </" + closing + ">");
                }
                open.pop_back();
            } else {
                ++m_at;
                Element element;
                element.name = name();
                bool closed = false;
                for (;;) {
                    skipSpace();
                    if (m_at >= m_text.size()) break;
                    if (m_text[m_at] == '/') {
                        closed = true;
                        skipPast(">");
                        break;
                    }
                    if (m_text[m_at] == '>') {
                        ++m_at;
                        break;
                    }
                    const std::string key = name();
                    skipSpace();
                    std::string value;
                    if (m_at < m_text.size() && m_text[m_at] == '=') {
                        ++m_at;
                        skipSpace();
                        const char quote = m_at < m_text.size() ? m_text[m_at] : '"';
                        if (quote == '"' || quote == '\'') {
                            const std::size_t end = m_text.find(quote, m_at + 1);
                            value = decode(m_text.substr(m_at + 1, end == std::string::npos ? std::string::npos : end - m_at - 1));
                            m_at = end == std::string::npos ? m_text.size() : end + 1;
                        } else {
                            value = name();
                        }
                    }
                    if (key.empty()) {
                        ++m_at;   // something that is no attribute: stepped over
                        continue;
                    }
                    element.attributes[key] = value;
                    if (++attributes > ImportLimits::xmlAttributes) damaged("it has too many attributes");
                }
                if (element.name.empty()) damaged("an element has no name");
                if (++elements > ImportLimits::xmlElements) damaged("it has too many elements");
                open.back()->children.push_back(std::move(element));
                if (open.size() > ImportLimits::xmlDepth) damaged("its elements are nested too deep");
                if (!closed) open.push_back(&open.back()->children.back());
            }
        }
        if (open.size() > 1) damaged("it ends within <" + open.back()->name + ">");
        return root;
    }

private:
    [[noreturn]] static void damaged(const std::string& why) { throw std::runtime_error("The EAGLE file is damaged: " + why.substr(0, 200)); }
    void skipSpace() {
        while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at]))) ++m_at;
    }
    void skipPast(const char* end) {
        const std::size_t found = m_text.find(end, m_at);
        m_at = found == std::string::npos ? m_text.size() : found + std::char_traits<char>::length(end);
    }
    std::string name() {
        const std::size_t from = m_at;
        while (m_at < m_text.size() && !std::isspace(static_cast<unsigned char>(m_text[m_at])) && m_text[m_at] != '=' && m_text[m_at] != '>' &&
               m_text[m_at] != '/') {
            ++m_at;
        }
        return m_text.substr(from, m_at - from);
    }
    static std::string decode(const std::string& text) {
        if (text.find('&') == std::string::npos) return text;
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '&') {
                out += text[i];
                continue;
            }
            const std::size_t end = text.find(';', i);
            if (end == std::string::npos) {
                out += text[i];
                continue;
            }
            const std::string entity = text.substr(i + 1, end - i - 1);
            unsigned long code = 0;
            if (entity == "lt") code = '<';
            else if (entity == "gt") code = '>';
            else if (entity == "amp") code = '&';
            else if (entity == "quot") code = '"';
            else if (entity == "apos") code = '\'';
            else if (!entity.empty() && entity[0] == '#') code = std::strtoul(entity.c_str() + (entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X') ? 2 : 1), nullptr, entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X') ? 16 : 10);
            if (code == 0) {
                out += text.substr(i, end - i + 1);
            } else if (code < 0x80) {
                out += static_cast<char>(code);
            } else if (code < 0x800) {
                out += static_cast<char>(0xC0 | (code >> 6));
                out += static_cast<char>(0x80 | (code & 0x3F));
            } else if (code < 0x10000) {
                out += static_cast<char>(0xE0 | (code >> 12));
                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (code & 0x3F));
            } else {
                out += static_cast<char>(0xF0 | (code >> 18));
                out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (code & 0x3F));
            }
            i = end;
        }
        return out;
    }

    const std::string& m_text;
    std::size_t m_at = 0;
};

Element parse(const std::string& text) {
    Element root = XmlReader(text).read();
    const Element* eagle = root.child("eagle");
    if (!eagle) throw std::runtime_error("This is no EAGLE file (EAGLE 6 or later, XML)");
    return *eagle;
}

// ---- small helpers ------------------------------------------------------------------------------------

Coord mm(double value) { return checkedCoord(value * 1e6); }
Point at(const Element& e, const char* x = "x", const char* y = "y") { return {mm(e.number(x)), mm(e.number(y))}; }

// "R90", "MR180", "SR45", "SMR270": the angle, and whether it is mirrored.
struct Turn {
    double angle = 0;
    bool mirror = false;
};
Turn turnOf(const std::string& rot) {
    Turn turn;
    std::size_t i = 0;
    while (i < rot.size() && std::isalpha(static_cast<unsigned char>(rot[i])) && rot[i] != 'R') {
        if (rot[i] == 'M') turn.mirror = true;
        ++i;
    }
    if (i < rot.size() && rot[i] == 'R') turn.angle = checkedWholeNumber(rot.substr(i + 1));
    return turn;
}

// The bow of an arc as SymbolGraphic and FootprintGraphic keep it, from EAGLE's curve: the angle the arc
// turns through, counter-clockwise from the first end to the second when positive.
Coord bowOf(Point a, Point b, double curve) {
    const double chord = std::hypot(static_cast<double>(b.x - a.x), static_cast<double>(b.y - a.y));
    const double half = std::abs(curve) * kPi / 360;
    if (chord == 0 || half == 0) return 0;
    const double radius = chord / (2 * std::sin(half));
    const double sagitta = radius * (1 - std::cos(half));
    // Counter-clockwise from a to b the arc lies on the right of the way from a to b: a negative bow.
    return toCoord(curve > 0 ? -sagitta : sagitta);
}

// An arc as short straight pieces (for tracks and outlines).
std::vector<Point> arcPieces(Point a, Point b, double curve) {
    if (curve == 0) return {a, b};
    return arcPoints(a, b, bowOf(a, b, curve));
}

// EAGLE's align ("bottom-left", "center", "top-right" ...) as a text of the board keeps it: across -1 begins
// there, 0 around it, 1 ends there; up and down -1 stands on it, 0 around it, 1 hangs under it.
void alignText(FootprintGraphic& graphic, const std::string& align) {
    const std::string a = align.empty() ? "bottom-left" : align;
    graphic.align = a.find("left") != std::string::npos ? -1 : a.find("right") != std::string::npos ? 1 : 0;
    graphic.valign = a.rfind("bottom", 0) == 0 ? -1 : a.rfind("top", 0) == 0 ? 1 : 0;
}

PinType pinTypeOf(const std::string& direction) {
    if (direction == "in") return PinType::Input;
    if (direction == "out") return PinType::Output;
    if (direction == "io") return PinType::Bidirectional;
    if (direction == "oc") return PinType::OpenCollector;
    if (direction == "hiz") return PinType::TriState;
    if (direction == "pwr") return PinType::PowerIn;
    if (direction == "sup") return PinType::PowerOut;
    if (direction == "nc") return PinType::NoConnect;
    if (direction == "pas") return PinType::Passive;
    return PinType::Unspecified;
}

Coord pinLength(const std::string& length) {
    if (length == "point") return 0;
    if (length == "short") return mm(2.54);
    if (length == "middle") return mm(5.08);
    return mm(7.62);   // long, and what EAGLE takes when nothing is said
}

// A value of the design rules: "10mil", "0.25mm", "0.25" (as a part), with its unit.
double ruleValue(const Element* rules, const std::string& name, double otherwise) {
    if (!rules) return otherwise;
    for (const Element& param : rules->children) {
        if (param.name != "param" || param.attr("name") != name) continue;
        const std::string value = param.attr("value");
        char* end = nullptr;
        const double read = std::strtod(value.c_str(), &end);
        if (end == value.c_str() || !std::isfinite(read)) return otherwise;
        const std::string unit = end;
        if (unit.rfind("mil", 0) == 0) return read * 0.0254;
        if (unit.rfind("mm", 0) == 0) return read;
        if (unit.rfind("inch", 0) == 0) return read * 25.4;
        if (unit.rfind("mic", 0) == 0) return read / 1000;
        return read;
    }
    return otherwise;
}

}  // namespace

// ---- the board ----------------------------------------------------------------------------------------

static void readEagleBoard(const std::string& text, Board& board, KicadProjectReport* report) {
    const Element eagle = parse(text);
    const Element* drawing = eagle.child("drawing");
    const Element* brd = drawing ? drawing->child("board") : nullptr;
    if (!brd) throw std::runtime_error("This EAGLE file holds no board");
    std::set<std::string> said;
    const auto note = [&](const std::string& words) {
        if (report && said.insert(words).second) report->notes.push_back(words);
    };
    const Element* rules = brd->child("designrules");
    // The design rules of the board (EAGLE keeps them in the file): its clearances, sizes and drills.
    if (rules) {
        Rules& r = board.rules;
        const auto set = [&](Coord& into, const char* name) {
            const double value = ruleValue(rules, name, -1);
            if (value >= 0) into = mm(value);
        };
        // One clearance for copper of different nets: the least EAGLE asks between any two kinds.
        double least = 1e9;
        for (const char* name : {"mdWireWire", "mdWirePad", "mdWireVia", "mdPadPad", "mdPadVia", "mdViaVia", "mdSmdPad", "mdSmdVia", "mdSmdSmd"}) {
            const double value = ruleValue(rules, name, -1);
            if (value > 0) least = std::min(least, value);
        }
        if (least < 1e9) r.clearance = mm(least);
        set(r.edgeClearance, "mdCopperDimension");
        set(r.holeToHole, "mdDrill");
        set(r.minTrackWidth, "msWidth");
        set(r.minViaDrill, "msDrill");
        set(r.minHole, "msDrill");
        set(r.minAnnularRing, "rlMinViaOuter");
        set(r.maskExpansion, "mlMinStopFrame");
        if (r.minViaDrill > 0) r.minViaDiameter = r.minViaDrill + 2 * r.minAnnularRing;
        r.trackWidth = std::max(r.trackWidth, r.minTrackWidth);
        note("The design rules came over from the board (clearance: the least of EAGLE's clearances).");
    }
    // A pad or a via without a size of its own: as the design rules make it round its drill.
    const auto ring = [&](double drill, const char* part, const char* least, const char* most) {
        const double width = std::clamp(drill * ruleValue(rules, part, 0.25), ruleValue(rules, least, 0.254), ruleValue(rules, most, 0.508));
        return drill + 2 * width;
    };

    // The copper layers used: 1 is the top, 16 the bottom, those between inner ones in their order.
    std::set<int> used = {1, 16};
    const auto useLayer = [&](const std::string& layer) {
        const int number = std::atoi(layer.c_str());
        if (number >= 1 && number <= 16) used.insert(number);
    };
    if (const Element* signals = brd->child("signals")) {
        for (const Element& signal : signals->children) {
            for (const Element& item : signal.children) {
                if (item.name == "wire" || item.name == "polygon") useLayer(item.attr("layer"));
            }
        }
    }
    const std::vector<int> copper(used.begin(), used.end());
    board.copperLayers = static_cast<int>(copper.size());
    const auto layerIndex = [&](const std::string& layer) {
        const int number = std::atoi(layer.c_str());
        const auto found = std::find(copper.begin(), copper.end(), number);
        return found == copper.end() ? -1 : static_cast<int>(found - copper.begin());
    };

    // The outline: lines, arcs and circles on Dimension (20), on the board and in the packages.
    std::vector<std::pair<Point, Point>> pieces;
    std::vector<std::vector<Point>> closed;
    const auto onDimension = [&](const Element& item, const std::function<Point(Point)>& placed) {
        // Dimension (20) and Milling (46): a closed milled line inside the board is a cutout.
        if (item.attr("layer") != "20" && item.attr("layer") != "46") return;
        if (item.name == "wire") {
            const std::vector<Point> run = arcPieces(placed(at(item, "x1", "y1")), placed(at(item, "x2", "y2")), item.number("curve"));
            for (std::size_t i = 1; i < run.size(); ++i) pieces.push_back({run[i - 1], run[i]});
        } else if (item.name == "circle") {
            const Point c = placed(at(item));
            const double r = item.number("radius") * 1e6;
            std::vector<Point> corners;
            for (int i = 0; i < 72; ++i) corners.push_back({c.x + toCoord(r * std::cos(i * kPi / 36)), c.y + toCoord(r * std::sin(i * kPi / 36))});
            closed.push_back(corners);
        } else if (item.name == "rectangle") {
            const Point a = placed(at(item, "x1", "y1")), b = placed(at(item, "x2", "y2"));
            closed.push_back({a, {b.x, a.y}, b, {a.x, b.y}});
        }
    };
    // Areas kept free: tRestrict / bRestrict (41, 42) of copper, tKeepout / bKeepout (39, 40) of parts; on the
    // board and in the packages, whose layers swap sides on a part on the bottom.
    struct Restrict {
        bool copper = true;
        bool bottom = false;
        std::vector<Point> outline;
    };
    std::vector<Restrict> restricts;
    bool viaRestrict = false;
    const auto onRestrict = [&](const Element& item, const std::function<Point(Point)>& placed, bool mirrored) {
        int layer = std::atoi(item.attr("layer").c_str());
        if (layer == 43) {
            viaRestrict = true;
            return;
        }
        if (layer < 39 || layer > 42) return;
        if (mirrored) layer = layer % 2 == 1 ? layer + 1 : layer - 1;
        Restrict area;
        area.copper = layer >= 41;
        area.bottom = layer == 40 || layer == 42;
        if (item.name == "rectangle") {
            const Point a = placed(at(item, "x1", "y1")), b = placed(at(item, "x2", "y2"));
            area.outline = {a, {b.x, a.y}, b, {a.x, b.y}};
        } else if (item.name == "polygon") {
            for (const Element& vertex : item.children) {
                if (vertex.name == "vertex") area.outline.push_back(placed(at(vertex)));
            }
        } else if (item.name == "circle") {
            const Point c = placed(at(item));
            const double r = item.number("radius") * 1e6 + item.number("width") * 5e5;
            for (int i = 0; i < 36; ++i) area.outline.push_back({c.x + toCoord(r * std::cos(i * kPi / 18)), c.y + toCoord(r * std::sin(i * kPi / 18))});
        } else if (item.name == "wire" && item.number("width") > 0) {
            // A thick line: the band it covers.
            const Point a = placed(at(item, "x1", "y1")), b = placed(at(item, "x2", "y2"));
            const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length = std::hypot(dx, dy);
            if (length <= 0) return;
            const double half = item.number("width") * 5e5;
            const Coord nx = toCoord(-dy / length * half), ny = toCoord(dx / length * half);
            const Coord ex = toCoord(dx / length * half), ey = toCoord(dy / length * half);
            area.outline = {{a.x - ex + nx, a.y - ey + ny}, {b.x + ex + nx, b.y + ey + ny}, {b.x + ex - nx, b.y + ey - ny}, {a.x - ex - nx, a.y - ey - ny}};
        }
        if (area.outline.size() >= 3) restricts.push_back(std::move(area));
    };
    const auto same = [](Point p) { return p; };
    if (const Element* plain = brd->child("plain")) {
        for (const Element& item : plain->children) {
            onDimension(item, same);
            onRestrict(item, same, false);
        }
    }

    // The packages of the libraries in the file.
    std::map<std::string, Footprint> packages;   // "library/package"
    if (const Element* libraries = brd->child("libraries")) {
        for (const Element& library : libraries->children) {
            const Element* list = library.child("packages");
            if (!list) continue;
            for (const Element& package : list->children) {
                if (package.name != "package") continue;
                Footprint part;
                part.name = package.attr("name");
                for (const Element& item : package.children) {
                    const std::string& layer = item.attr("layer");
                    if (item.name == "smd") {
                        Pad pad;
                        pad.name = item.attr("name");
                        pad.type = PadType::Smd;
                        pad.offset = at(item);
                        pad.width = mm(item.number("dx"));
                        pad.height = mm(item.number("dy"));
                        const Turn turn = turnOf(item.attr("rot"));
                        pad.rotation = turn.angle;
                        const double roundness = item.number("roundness");
                        pad.shape = roundness >= 100 && pad.width == pad.height ? PadShape::Circle : roundness >= 100 ? PadShape::Oval : roundness > 0 ? PadShape::RoundRect : PadShape::Rect;
                        pad.cornerRatio = roundness / 200;
                        pad.opposite = layer == "16";
                        if (item.attr("cream") == "no") pad.noPaste = true;
                        part.pads.push_back(pad);
                    } else if (item.name == "pad") {
                        Pad pad;
                        pad.name = item.attr("name");
                        pad.type = PadType::ThroughHole;
                        pad.offset = at(item);
                        const double drill = item.number("drill");
                        pad.drill = mm(drill);
                        const double diameter = item.number("diameter") > 0 ? item.number("diameter") : ring(drill, "rvPadTop", "rlMinPadTop", "rlMaxPadTop");
                        const std::string& shape = item.attr("shape");
                        pad.width = pad.height = mm(diameter);
                        pad.rotation = turnOf(item.attr("rot")).angle;
                        if (shape == "square") {
                            pad.shape = PadShape::Rect;
                        } else if (shape == "long" || shape == "offset") {
                            pad.shape = PadShape::Oval;
                            pad.width = mm(diameter * 2);
                        } else if (shape == "octagon") {
                            pad.shape = PadShape::Polygon;
                            const double r = diameter / 2 / std::cos(kPi / 8);
                            for (int i = 0; i < 8; ++i) pad.outline.push_back({mm(r * std::cos(kPi / 8 + i * kPi / 4)), mm(r * std::sin(kPi / 8 + i * kPi / 4))});
                        } else {
                            pad.shape = PadShape::Circle;
                        }
                        part.pads.push_back(pad);
                    } else if (item.name == "hole") {
                        Pad hole;
                        hole.type = PadType::Mechanical;
                        hole.shape = PadShape::Circle;
                        hole.offset = at(item);
                        hole.drill = hole.width = hole.height = mm(item.number("drill"));
                        part.pads.push_back(hole);
                    } else if (layer == "21" || layer == "22" || layer == "51" || layer == "52" || layer == "25" || layer == "26" || layer == "27" || layer == "28" ||
                               layer == "39" || layer == "40") {
                        FootprintGraphic graphic;
                        // tKeepout / bKeepout of a package: the room the part takes, its courtyard.
                        graphic.layer = layer == "39" || layer == "40" ? DrawLayer::Courtyard
                                        : layer == "51" || layer == "52" || layer == "27" || layer == "28" ? DrawLayer::Fabrication : DrawLayer::Silkscreen;
                        graphic.back = layer == "22" || layer == "52" || layer == "26" || layer == "28" || layer == "40";
                        graphic.width = mm(std::max(item.number("width"), 0.1));
                        if (item.name == "wire") {
                            graphic.a = at(item, "x1", "y1");
                            graphic.b = at(item, "x2", "y2");
                            const double curve = item.number("curve");
                            graphic.kind = curve != 0 ? FootprintGraphic::Kind::Arc : FootprintGraphic::Kind::Line;
                            graphic.radius = bowOf(graphic.a, graphic.b, curve);
                        } else if (item.name == "circle") {
                            graphic.kind = FootprintGraphic::Kind::Circle;
                            graphic.a = at(item);
                            graphic.radius = mm(item.number("radius"));
                            graphic.filled = item.number("width") == 0;
                        } else if (item.name == "rectangle") {
                            graphic.kind = FootprintGraphic::Kind::Polygon;
                            const Point a = at(item, "x1", "y1"), b = at(item, "x2", "y2");
                            graphic.points = {a, {b.x, a.y}, b, {a.x, b.y}};
                            graphic.filled = true;
                        } else if (item.name == "polygon") {
                            graphic.kind = FootprintGraphic::Kind::Polygon;
                            for (const Element& vertex : item.children) {
                                if (vertex.name == "vertex") graphic.points.push_back(at(vertex));
                            }
                            graphic.filled = true;
                            if (graphic.points.size() < 3) continue;
                        } else if (item.name == "text") {
                            graphic.kind = FootprintGraphic::Kind::Text;
                            const std::string words = item.text;
                            graphic.text = words == ">NAME" ? "${REFERENCE}" : words == ">VALUE" ? "${VALUE}" : words;
                            graphic.a = at(item);
                            graphic.size = mm(item.number("size", 1.27));
                            graphic.width = std::max<Coord>(graphic.size / 8, mm(0.1));
                            graphic.rotation = turnOf(item.attr("rot")).angle;
                            graphic.mirrored = turnOf(item.attr("rot")).mirror;
                            alignText(graphic, item.attr("align"));
                        } else {
                            continue;
                        }
                        part.graphics.push_back(graphic);
                    } else if (layer == "20" && (item.name == "wire" || item.name == "circle")) {
                        part.graphics.push_back({});   // a place holder, taken out below: the outline is drawn on the board
                        part.graphics.pop_back();
                    }
                }
                packages[library.attr("name") + "/" + part.name] = part;
            }
        }
    }

    // The nets, one per signal; the elements as footprints with their pads joined to them.
    board.nets.resize(1);
    std::map<std::pair<std::string, std::string>, int> padNet;   // element, pad -> net
    if (const Element* signals = brd->child("signals")) {
        for (const Element& signal : signals->children) {
            if (signal.name != "signal") continue;
            const int net = board.addNet(signal.attr("name"));
            for (const Element& ref : signal.children) {
                if (ref.name == "contactref") padNet[{ref.attr("element"), ref.attr("pad")}] = net;
            }
        }
    }
    if (const Element* elements = brd->child("elements")) {
        for (const Element& element : elements->children) {
            if (element.name != "element") continue;
            const auto found = packages.find(element.attr("library") + "/" + element.attr("package"));
            if (found == packages.end()) {
                note("A part whose package is not in the file was left out.");
                continue;
            }
            Footprint part = found->second;
            part.reference = element.attr("name");
            part.value = element.attr("value");
            part.position = at(element);
            const Turn turn = turnOf(element.attr("rot"));
            // EAGLE turns a part and then mirrors it (as KiCad flips it): seen as mirrored first, it is turned the other way.
            part.rotation = turn.mirror ? std::fmod(360 - turn.angle, 360) : turn.angle;
            part.side = turn.mirror ? Side::Back : Side::Front;
            part.locked = element.attr("locked") == "yes";
            for (Pad& pad : part.pads) {
                const auto net = padNet.find({part.reference, pad.name});
                if (net != padNet.end()) pad.net = net->second;
            }
            // A smashed part writes its name and value where its own attributes say, or not at all; one with an
            // attribute switched off does not write it.
            const bool smashed = element.attr("smashed") == "yes";
            for (const char* which : {"NAME", "VALUE"}) {
                const std::string field = std::string(which) == "NAME" ? "${REFERENCE}" : "${VALUE}";
                const Element* own = nullptr;
                for (const Element& attribute : element.children) {
                    if (attribute.name == "attribute" && attribute.attr("name") == which) own = &attribute;
                }
                if (!smashed && !(own && own->attr("display") == "off")) continue;
                const auto drawn = std::find_if(part.graphics.begin(), part.graphics.end(), [&](const FootprintGraphic& g) { return g.text == field; });
                FootprintGraphic kept = drawn != part.graphics.end() ? *drawn : FootprintGraphic{};
                part.graphics.erase(std::remove_if(part.graphics.begin(), part.graphics.end(), [&](const FootprintGraphic& g) { return g.text == field; }),
                                    part.graphics.end());
                if (!own || own->attr("display") == "off" || own->attr("x").empty()) continue;
                // From the place on the board back into the part's own coordinates.
                const std::string& layer = own->attr("layer");
                if (layer != "25" && layer != "26" && layer != "27" && layer != "28" && layer != "21" && layer != "22" && layer != "51" && layer != "52") continue;
                const double angle = -part.rotation * kPi / 180;
                const double dx = static_cast<double>(mm(own->number("x")) - part.position.x), dy = static_cast<double>(mm(own->number("y")) - part.position.y);
                double lx = dx * std::cos(angle) - dy * std::sin(angle);
                const double ly = dx * std::sin(angle) + dy * std::cos(angle);
                if (part.side == Side::Back) lx = -lx;
                kept.kind = FootprintGraphic::Kind::Text;
                kept.text = field;
                kept.layer = layer == "27" || layer == "28" || layer == "51" || layer == "52" ? DrawLayer::Fabrication : DrawLayer::Silkscreen;
                kept.back = (layer == "26" || layer == "28" || layer == "22" || layer == "52") != (part.side == Side::Back);
                kept.a = {toCoord(lx), toCoord(ly)};
                kept.size = mm(own->number("size", 1.27));
                kept.width = std::max<Coord>(kept.size / 8, mm(0.1));
                kept.rotation = turnOf(own->attr("rot")).angle - part.rotation;
                alignText(kept, own->attr("align"));
                part.graphics.push_back(kept);
            }
            // Lines of the outline drawn in the package (a cut for a connector): on the board where it stands.
            for (const Element& library : brd->child("libraries")->children) {
                if (library.attr("name") != element.attr("library") || !library.child("packages")) continue;
                for (const Element& package : library.child("packages")->children) {
                    if (package.attr("name") != element.attr("package")) continue;
                    for (const Element& item : package.children) {
                        onDimension(item, [&](Point p) { return footprintPoint(part, p); });
                        // The keep-outs of parts in a package (39, 40) are its courtyard, taken above.
                        if (item.attr("layer") == "39" || item.attr("layer") == "40") continue;
                        onRestrict(item, [&](Point p) { return footprintPoint(part, p); }, part.side == Side::Back);
                    }
                }
            }
            board.footprints.push_back(part);
        }
    }

    // Tracks, vias and poured copper of each signal.
    int arcs = 0;
    if (const Element* signals = brd->child("signals")) {
        for (const Element& signal : signals->children) {
            if (signal.name != "signal") continue;
            const int net = board.findNet(signal.attr("name"));
            for (const Element& item : signal.children) {
                if (item.name == "wire") {
                    const int layer = layerIndex(item.attr("layer"));
                    if (layer < 0) continue;
                    const double curve = item.number("curve");
                    if (curve != 0) ++arcs;
                    const std::vector<Point> run = arcPieces(at(item, "x1", "y1"), at(item, "x2", "y2"), curve);
                    for (std::size_t i = 1; i < run.size(); ++i) {
                        if (run[i - 1] == run[i]) continue;
                        Track track;
                        track.net = net;
                        track.layer = layer;
                        track.a = run[i - 1];
                        track.b = run[i];
                        track.width = mm(item.number("width", 0.25));
                        board.tracks.push_back(track);
                    }
                } else if (item.name == "via") {
                    Via via;
                    via.net = net;
                    via.position = at(item);
                    const double drill = item.number("drill");
                    via.drill = mm(drill);
                    via.diameter = mm(item.number("diameter") > 0 ? item.number("diameter") : ring(drill, "rvViaOuter", "rlMinViaOuter", "rlMaxViaOuter"));
                    // "1-16": through; anything shorter blind or buried.
                    const std::string extent = item.attr("extent");
                    const std::size_t dash = extent.find('-');
                    if (dash != std::string::npos) {
                        const int from = layerIndex(extent.substr(0, dash)), to = layerIndex(extent.substr(dash + 1));
                        if (from >= 0 && to >= 0 && !(from == 0 && to == board.copperLayers - 1)) {
                            via.from = std::min(from, to);
                            via.to = std::max(from, to);
                        }
                    }
                    board.vias.push_back(via);
                } else if (item.name == "polygon") {
                    const int layer = layerIndex(item.attr("layer"));
                    if (layer < 0) continue;
                    Zone zone;
                    zone.net = net;
                    zone.layer = layer;
                    std::vector<const Element*> vertices;
                    for (const Element& vertex : item.children) {
                        if (vertex.name == "vertex") vertices.push_back(&vertex);
                    }
                    // A vertex may start an arc to the next one.
                    for (std::size_t v = 0; v < vertices.size(); ++v) {
                        const Point from = at(*vertices[v]), to = at(*vertices[(v + 1) % vertices.size()]);
                        const std::vector<Point> run = arcPieces(from, to, vertices[v]->number("curve"));
                        zone.outline.insert(zone.outline.end(), run.begin(), run.end() - 1);
                    }
                    if (zone.outline.size() < 3) continue;
                    zone.minWidth = std::max(mm(item.number("width", 0.25)), mm(0.1));
                    if (item.attr("isolate").size()) zone.thermalGap = std::max(zone.thermalGap, mm(item.number("isolate")));
                    zone.padConnection = item.attr("thermals") == "no" ? Zone::PadConnection::Solid : Zone::PadConnection::Thermal;
                    zone.keepIslands = item.attr("orphans") == "yes";
                    board.zones.push_back(zone);
                }
            }
        }
    }
    if (arcs) note("Arcs of tracks were laid as short straight pieces.");

    // The outline: the pieces joined end to end into rings; the largest is the board, the others cut-outs.
    // Ends within 0.02 mm are one point. A piece with a loose end (a stub drawn past a corner, a line to
    // nowhere) closes nothing: such pieces are taken off first, else a ring would run into one and be lost.
    {
        std::vector<Point> points;
        std::map<std::pair<Coord, Coord>, std::vector<int>> grid;
        const Coord cell = 20'000;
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
        if (loose) note("A part of the board outline is not a closed line and was left out.");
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
                note("A part of the board outline is not a closed line and was left out.");
            }
        }
    }
    const auto area = [](const std::vector<Point>& r) {
        double sum = 0;
        for (std::size_t i = 0; i < r.size(); ++i) {
            const Point p = r[i], q = r[(i + 1) % r.size()];
            sum += static_cast<double>(p.x) * static_cast<double>(q.y) - static_cast<double>(q.x) * static_cast<double>(p.y);
        }
        return std::abs(sum) / 2;
    };
    std::sort(closed.begin(), closed.end(), [&](const auto& a, const auto& b) { return area(a) > area(b); });
    board.outline = closed.empty() ? std::vector<Point>{} : closed.front();
    board.cutouts.assign(closed.size() > 1 ? closed.begin() + 1 : closed.end(), closed.end());
    if (closed.empty()) note("The board has no outline on the layer Dimension.");

    // Everything moved so that the lower left corner of the board is the origin.
    Coord minX = 0, minY = 0;
    if (!board.outline.empty()) {
        minX = board.outline.front().x, minY = board.outline.front().y;
        for (Point p : board.outline) minX = std::min(minX, p.x), minY = std::min(minY, p.y);
    }
    const auto shift = [&](Point& p) { p = {p.x - minX, p.y - minY}; };
    for (Point& p : board.outline) shift(p);
    for (auto& cut : board.cutouts) for (Point& p : cut) shift(p);
    for (Footprint& part : board.footprints) shift(part.position);
    for (Track& track : board.tracks) shift(track.a), shift(track.b);
    for (Via& via : board.vias) shift(via.position);
    for (Zone& zone : board.zones) for (Point& p : zone.outline) shift(p);
    for (Restrict& area : restricts) {
        for (Point& p : area.outline) shift(p);
        Keepout keepout;
        keepout.outline = area.outline;
        keepout.layer = area.bottom ? board.copperLayers - 1 : 0;
        keepout.copper = area.copper;
        keepout.parts = !area.copper;
        board.keepouts.push_back(keepout);
    }
    if (viaRestrict) note("Areas without vias (vRestrict) were left out: tracks may still go there, only vias may not.");

    // Texts and lines of the board itself on the silkscreen.
    if (const Element* plain = brd->child("plain")) {
        for (const Element& item : plain->children) {
            const std::string& layer = item.attr("layer");
            if (layer != "21" && layer != "22") {
                if (layer == "1" || layer == "16") note("Copper drawn without a signal (plain) was left out.");
                continue;
            }
            FootprintGraphic graphic;
            graphic.layer = DrawLayer::Silkscreen;
            graphic.back = layer == "22";
            if (item.name == "wire") {
                graphic.kind = item.number("curve") != 0 ? FootprintGraphic::Kind::Arc : FootprintGraphic::Kind::Line;
                graphic.a = at(item, "x1", "y1");
                graphic.b = at(item, "x2", "y2");
                graphic.radius = bowOf(graphic.a, graphic.b, item.number("curve"));
                graphic.width = mm(std::max(item.number("width"), 0.1));
                shift(graphic.a);
                shift(graphic.b);
            } else if (item.name == "text") {
                graphic.kind = FootprintGraphic::Kind::Text;
                graphic.text = item.text;
                graphic.a = at(item);
                shift(graphic.a);
                graphic.size = mm(item.number("size", 1.27));
                graphic.width = std::max<Coord>(graphic.size / 8, mm(0.1));
                graphic.rotation = turnOf(item.attr("rot")).angle;
                graphic.mirrored = turnOf(item.attr("rot")).mirror;
                alignText(graphic, item.attr("align"));
            } else {
                continue;
            }
            board.drawings.push_back(graphic);
        }
    }
    if (report) {
        report->footprints += static_cast<int>(board.footprints.size());
        report->tracks += static_cast<int>(board.tracks.size());
        report->vias += static_cast<int>(board.vias.size());
        report->zones += static_cast<int>(board.zones.size());
    }
    fillZones(board);
}

// ---- the schematic ------------------------------------------------------------------------------------

static Schematic readEagleSchematic(const std::string& text, KicadProjectReport* report) {
    const Element eagle = parse(text);
    const Element* sch = eagle.at("drawing/schematic");
    if (!sch) throw std::runtime_error("This EAGLE file holds no schematic");
    std::set<std::string> said;
    const auto note = [&](const std::string& words) {
        if (report && said.insert(words).second) report->notes.push_back(words);
    };

    // The libraries inside the file: symbols, and devices that tie their pins to pads.
    std::map<std::string, const Element*> symbols, devicesets;   // "library/name"
    if (const Element* libraries = sch->child("libraries")) {
        for (const Element& library : libraries->children) {
            const std::string lib = library.attr("name");
            if (const Element* list = library.child("symbols")) {
                for (const Element& symbol : list->children) symbols[lib + "/" + symbol.attr("name")] = &symbol;
            }
            if (const Element* list = library.child("devicesets")) {
                for (const Element& set : list->children) devicesets[lib + "/" + set.attr("name")] = &set;
            }
        }
    }
    struct Made {
        SymbolDef symbol;
        std::map<std::string, int> unitOfGate;
    };
    std::map<std::string, Made> made;   // "library/deviceset/device"
    const auto symbolFor = [&](const std::string& library, const std::string& setName, const std::string& deviceName) -> const Made* {
        const std::string key = library + "/" + setName + "/" + deviceName;
        if (const auto found = made.find(key); found != made.end()) return &found->second;
        const auto set = devicesets.find(library + "/" + setName);
        if (set == devicesets.end()) return nullptr;
        Made result;
        SymbolDef& def = result.symbol;
        def.name = setName + deviceName;
        def.prefix = set->second->attr("prefix").empty() ? "U" : set->second->attr("prefix");
        const Element* device = nullptr;
        if (const Element* devices = set->second->child("devices")) {
            for (const Element& d : devices->children) {
                if (d.attr("name") == deviceName) device = &d;
            }
        }
        if (device) def.footprint = device->attr("package");
        // Pin -> pad of this device; a pin on several pads takes the first.
        std::map<std::pair<std::string, std::string>, std::string> padOf;
        if (device && device->child("connects")) {
            for (const Element& connect : device->child("connects")->children) {
                std::string pad = connect.attr("pad");
                pad = pad.substr(0, pad.find(' '));
                padOf[{connect.attr("gate"), connect.attr("pin")}] = pad;
            }
        }
        int unit = 0;
        bool anyVisibleName = false, anyVisibleNumber = false, supply = false;
        const Element* gates = set->second->child("gates");
        const int gateCount = gates ? static_cast<int>(std::count_if(gates->children.begin(), gates->children.end(), [](const Element& g) { return g.name == "gate"; })) : 0;
        for (const Element* gate = gates ? gates->children.data() : nullptr; gates && gate != gates->children.data() + gates->children.size(); ++gate) {
            if (gate->name != "gate") continue;
            ++unit;
            result.unitOfGate[gate->attr("name")] = unit;
            const auto symbol = symbols.find(library + "/" + gate->attr("symbol"));
            if (symbol == symbols.end()) continue;
            const int own = gateCount > 1 ? unit : 0;
            for (const Element& item : symbol->second->children) {
                if (item.name == "pin") {
                    SymbolPin pin;
                    pin.name = item.attr("name");
                    // An @ makes pins of the same name different in EAGLE; it is not shown.
                    if (const std::size_t sign = pin.name.find('@'); sign != std::string::npos) pin.name.erase(sign);
                    const auto pad = padOf.find({gate->attr("name"), item.attr("name")});
                    pin.number = pad != padOf.end() ? pad->second : pin.name;
                    pin.at = at(item);
                    const Turn turn = turnOf(item.attr("rot"));
                    pin.angle = static_cast<int>(std::lround(turn.angle)) % 360;
                    pin.length = pinLength(item.attr("length"));
                    pin.type = pinTypeOf(item.attr("direction"));
                    pin.unit = own;
                    const std::string& visible = item.attr("visible");
                    anyVisibleName = anyVisibleName || visible.empty() || visible == "pin" || visible == "both";
                    anyVisibleNumber = anyVisibleNumber || visible.empty() || visible == "pad" || visible == "both";
                    supply = supply || item.attr("direction") == "sup";
                    def.pins.push_back(pin);
                } else if (item.name == "wire" || item.name == "circle" || item.name == "rectangle" || item.name == "polygon") {
                    SymbolGraphic graphic;
                    graphic.unit = own;
                    if (item.name == "wire") {
                        graphic.a = at(item, "x1", "y1");
                        graphic.b = at(item, "x2", "y2");
                        const double curve = item.number("curve");
                        graphic.kind = curve != 0 ? SymbolGraphic::Kind::Arc : SymbolGraphic::Kind::Line;
                        graphic.radius = bowOf(graphic.a, graphic.b, curve);
                    } else if (item.name == "circle") {
                        graphic.kind = SymbolGraphic::Kind::Circle;
                        graphic.a = at(item);
                        graphic.radius = mm(item.number("radius"));
                        graphic.filled = item.number("width") == 0;
                    } else if (item.name == "rectangle") {
                        graphic.kind = SymbolGraphic::Kind::Polygon;
                        const Point a = at(item, "x1", "y1"), b = at(item, "x2", "y2");
                        graphic.points = {a, {b.x, a.y}, b, {a.x, b.y}};
                        graphic.filled = true;
                    } else {
                        graphic.kind = SymbolGraphic::Kind::Polygon;
                        for (const Element& vertex : item.children) {
                            if (vertex.name == "vertex") graphic.points.push_back(at(vertex));
                        }
                        graphic.filled = true;
                        if (graphic.points.size() < 3) continue;
                    }
                    def.graphics.push_back(graphic);
                }
            }
        }
        def.units = std::max(1, gateCount);
        def.hidePinNames = !anyVisibleName;
        def.hidePinNumbers = !anyVisibleNumber;
        // A supply symbol (GND, +5V): one pin, no package. Its value is the name of its net.
        def.power = supply && def.footprint.empty() && def.pins.size() == 1;
        if (def.power) def.pins[0].hidden = false;
        return &(made[key] = std::move(result));
    };

    // The parts: their deviceset, device and value.
    struct PartInfo {
        std::string library, deviceset, device, value;
        std::map<std::string, std::string> fields;
    };
    std::map<std::string, PartInfo> parts;
    if (const Element* list = sch->child("parts")) {
        for (const Element& part : list->children) {
            PartInfo info{part.attr("library"), part.attr("deviceset"), part.attr("device"), part.attr("value"), {}};
            for (const Element& attribute : part.children) {
                if (attribute.name == "attribute" && !attribute.attr("value").empty()) {
                    std::string key = attribute.attr("name");
                    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    info.fields[key == "mpn" || key == "mfr_pn" || key == "partno" ? "mpn" : key == "manufacturer" || key == "mf" ? "manufacturer" : key] = attribute.attr("value");
                }
            }
            parts[part.attr("name")] = info;
        }
    }

    // Which nets run over more than one sheet: those are named globally.
    std::map<std::string, std::set<int>> sheetsOfNet;
    std::vector<const Element*> sheets;
    if (const Element* list = sch->child("sheets")) {
        for (const Element& sheet : list->children) {
            if (sheet.name == "sheet") sheets.push_back(&sheet);
        }
    }
    for (std::size_t s = 0; s < sheets.size(); ++s) {
        if (const Element* nets = sheets[s]->child("nets")) {
            for (const Element& net : nets->children) sheetsOfNet[net.attr("name")].insert(static_cast<int>(s));
        }
    }

    const auto readSheet = [&](const Element& sheet, Schematic& out) {
        if (const Element* instances = sheet.child("instances")) {
            for (const Element& instance : instances->children) {
                const auto part = parts.find(instance.attr("part"));
                if (part == parts.end()) continue;
                const Made* def = symbolFor(part->second.library, part->second.deviceset, part->second.device);
                if (!def) {
                    note("A part whose device is not in the file was left out.");
                    continue;
                }
                if (def->symbol.pins.empty()) {
                    note("Frames and drawings placed as parts (no pins) were left out.");
                    continue;
                }
                const auto gate = def->unitOfGate.find(instance.attr("gate"));
                SchSymbol placed = makeSchSymbol(out, def->symbol, gate == def->unitOfGate.end() ? 1 : gate->second);
                placed.reference = instance.attr("part");
                placed.value = part->second.value.empty() ? (def->symbol.power ? def->symbol.pins[0].name : part->second.deviceset + part->second.device) : part->second.value;
                if (def->symbol.power) {
                    placed.reference = "#PWR" + placed.reference;
                    placed.value = def->symbol.pins[0].name;
                    if (const Element* nets = sheet.child("nets")) {
                        // The net its pin is on names the supply (GND, +5V, VCC).
                        for (const Element& net : nets->children) {
                            for (const Element& segment : net.children) {
                                for (const Element& ref : segment.children) {
                                    if (ref.name == "pinref" && ref.attr("part") == instance.attr("part")) placed.value = net.attr("name");
                                }
                            }
                        }
                    }
                }
                placed.footprint = def->symbol.footprint;
                placed.fields = part->second.fields;
                placed.position = at(instance);
                const Turn turn = turnOf(instance.attr("rot"));
                placed.rotation = static_cast<int>(std::lround(turn.angle)) % 360;
                placed.mirror = turn.mirror;
                out.symbols.push_back(placed);
            }
        }
        if (const Element* nets = sheet.child("nets")) {
            for (const Element& net : nets->children) {
                const std::string& name = net.attr("name");
                const bool global = sheetsOfNet[name].size() > 1;
                const bool automatic = name.rfind("N$", 0) == 0;
                for (const Element& segment : net.children) {
                    Point first{};
                    bool any = false;
                    bool labelled = false;
                    // A segment with a supply symbol on it is named by that symbol: its name is not written again.
                    bool supplied = false;
                    for (const Element& ref : segment.children) {
                        if (ref.name != "pinref") continue;
                        const auto part = parts.find(ref.attr("part"));
                        if (part == parts.end()) continue;
                        const Made* def = symbolFor(part->second.library, part->second.deviceset, part->second.device);
                        supplied = supplied || (def && def->symbol.power);
                    }
                    for (const Element& item : segment.children) {
                        if (item.name == "wire") {
                            const Point a = at(item, "x1", "y1"), b = at(item, "x2", "y2");
                            const std::vector<Point> run = arcPieces(a, b, item.number("curve"));
                            for (std::size_t i = 1; i < run.size(); ++i) {
                                if (!(run[i - 1] == run[i])) out.wires.push_back({run[i - 1], run[i]});
                            }
                            if (!any) first = a, any = true;
                        } else if (item.name == "label") {
                            // The label stands at its own place in EAGLE; here the name is put on the wire end nearest to it.
                            labelled = true;
                        }
                    }
                    // A named net carries its name on each of its segments; a net on several sheets is global.
                    if (supplied && !global) {
                        // named by its supply symbol
                    } else if (any && (!automatic || global)) {
                        SchLabel label{name, first, global};
                        out.labels.push_back(label);
                    } else if (any && labelled) {
                        out.labels.push_back({name, first});
                    }
                }
            }
        }
        if (const Element* plain = sheet.child("plain")) {
            for (const Element& item : plain->children) {
                if (item.name == "text" && !item.text.empty()) {
                    SchText note;
                    note.text = item.text;
                    note.at = at(item);
                    note.size = mm(item.number("size", 1.778));
                    note.rotation = static_cast<int>(std::lround(turnOf(item.attr("rot")).angle)) % 180 == 90 ? 90 : 0;
                    out.texts.push_back(note);
                } else if (item.name == "wire") {
                    SymbolGraphic line;
                    line.a = at(item, "x1", "y1");
                    line.b = at(item, "x2", "y2");
                    const double curve = item.number("curve");
                    line.kind = curve != 0 ? SymbolGraphic::Kind::Arc : SymbolGraphic::Kind::Line;
                    line.radius = bowOf(line.a, line.b, curve);
                    line.stroke = item.attr("style") == "shortdash" || item.attr("style") == "longdash" ? SymbolGraphic::Stroke::Dashed : SymbolGraphic::Stroke::Solid;
                    out.drawings.push_back(line);
                } else if (item.name == "frame") {
                    note("The frames of the sheets were left out: the frame of ctrlBOARD is used.");
                }
            }
        }
        if (const Element* busses = sheet.child("busses")) {
            for (const Element& bus : busses->children) {
                for (const Element& segment : bus.children) {
                    for (const Element& item : segment.children) {
                        if (item.name == "wire") out.wires.push_back({at(item, "x1", "y1"), at(item, "x2", "y2"), true});
                    }
                }
                if (!bus.children.empty()) note("Buses came over as drawn lines with their names; check how their nets are named.");
            }
        }
    };

    Schematic top;
    if (sheets.empty()) throw std::runtime_error("The EAGLE schematic has no sheets");
    readSheet(*sheets[0], top);
    // Further sheets: a box for each on the first one; their nets meet by global names.
    for (std::size_t s = 1; s < sheets.size(); ++s) {
        SchSheetBox box;
        box.name = "Sheet " + std::to_string(s + 1);
        Coord maxX = 0, minY = 0;
        for (const SchSymbol& symbol : top.symbols) maxX = std::max(maxX, symbol.position.x), minY = std::min(minY, symbol.position.y);
        box.position = {(maxX / kSchematicGrid + 10) * kSchematicGrid, (minY / kSchematicGrid) * kSchematicGrid - static_cast<Coord>(s) * 15 * kSchematicGrid};
        top.addSheet(box);
        Schematic& page = top.children.back();
        readSheet(*sheets[s], page);
    }
    if (sheets.size() > 1) note("The further sheets of EAGLE are sheets inside the first one; their nets meet by global names.");

    if (report) {
        report->sheets += static_cast<int>(sheets.size());
        std::size_t symbolsCount = 0, wiresCount = 0, labelsCount = 0;
        const std::function<void(const Schematic&)> count = [&](const Schematic& s) {
            symbolsCount += s.symbols.size();
            wiresCount += s.wires.size();
            labelsCount += s.labels.size();
            for (const Schematic& child : s.children) count(child);
        };
        count(top);
        report->symbols += static_cast<int>(symbolsCount);
        report->wires += static_cast<int>(wiresCount);
        report->labels += static_cast<int>(labelsCount);
    }
    return top;
}

void importEagleBoard(const std::string& text, Board& board, KicadProjectReport* report) {
    intoBoard(board, report, [&](Board& made, KicadProjectReport* told) { readEagleBoard(text, made, told); });
}

Schematic importEagleSchematic(const std::string& text, KicadProjectReport* report) {
    Schematic made = readEagleSchematic(text, report);
    checkSchematic(made);
    return made;
}

Board importEagleProject(const std::string& path, KicadProjectReport* report) {
    namespace fs = std::filesystem;
    const fs::path given(path);
    fs::path schPath = given, brdPath = given;
    schPath.replace_extension(".sch");
    brdPath.replace_extension(".brd");
    Board board;
    board.name = given.stem().string();
    bool any = false;
    if (fs::exists(brdPath)) {
        importEagleBoard(readTextFile(brdPath.string()), board, report);
        any = true;
    }
    if (fs::exists(schPath)) {
        board.schematic = importEagleSchematic(readTextFile(schPath.string()), report);
        any = true;
    }
    if (!any) throw std::runtime_error("No EAGLE schematic or board was found at " + path);
    return board;
}

}  // namespace ctrlboard::io
