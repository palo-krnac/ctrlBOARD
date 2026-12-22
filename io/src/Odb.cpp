#include "ctrlboard/io/Odb.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/io/Outputs.h"

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

constexpr double kPi = 3.14159265358979323846;

// A length in millimetres, as features and the outline are written.
std::string mm(double nanometres) {
    char buffer[48];
    std::snprintf(buffer, sizeof buffer, "%.6f", nanometres / 1e6);
    std::string text = buffer;
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    if (text == "-0") text = "0";
    return text;
}
// A size in micrometres, as the names of symbols are written in a job in millimetres.
std::string um(double nanometres) {
    char buffer[48];
    std::snprintf(buffer, sizeof buffer, "%.3f", nanometres / 1e3);
    std::string text = buffer;
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text;
}
std::string xy(Point p) { return mm(static_cast<double>(p.x)) + " " + mm(static_cast<double>(p.y)); }
// ODB++ turns clockwise; the board counter-clockwise.
std::string clockwise(double degrees) {
    double a = std::fmod(360.0 - degrees, 360.0);
    if (a < 0) a += 360.0;
    if (a >= 359.9995) a = 0;
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.3f", a);
    std::string text = buffer;
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text;
}

// Names ODB++ takes: entities in lower case letters, digits and - _ + . ; nets and parts any printable
// character but the semicolon, no spaces.
std::string entityName(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c >= 'A' && c <= 'Z') out += static_cast<char>(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '+' || c == '.') out += c;
        else out += '_';
    }
    return out.empty() ? std::string("board") : out;
}
std::string printable(const std::string& text) {
    std::string out;
    for (const char c : text) out += (static_cast<unsigned char>(c) >= 33 && static_cast<unsigned char>(c) <= 126 && c != ';') ? c : '_';
    return out;
}

// One features file: the symbols it uses, the attributes and their texts, and the features in order (the
// order is what the nets of eda/data refer to).
class Features {
public:
    int symbol(const std::string& name) {
        const auto found = m_symbols.find(name);
        if (found != m_symbols.end()) return found->second;
        const int n = static_cast<int>(m_symbolOrder.size());
        m_symbols.emplace(name, n);
        m_symbolOrder.push_back(name);
        return n;
    }
    int round(Coord diameter) { return symbol("r" + um(static_cast<double>(std::max<Coord>(diameter, 1000)))); }
    // An attribute of the features after it: an option by its index (".pad_usage=toeprint" is 0).
    std::string option(const std::string& name, int index) { return std::to_string(attribute(name)) + "=" + std::to_string(index); }
    std::string flag(const std::string& name) { return std::to_string(attribute(name)); }

    int line(Point a, Point b, Coord width, const std::string& attributes = {}) {
        return add("L " + xy(a) + " " + xy(b) + " " + std::to_string(round(width)) + " P 0" + attrs(attributes));
    }
    // An arc from a to b around a centre, one feature (ODB++ "A": the last field says whether it runs clockwise).
    int arc(Point a, Point b, Point centre, bool clockwise, Coord width, const std::string& attributes = {}) {
        return add("A " + xy(a) + " " + xy(b) + " " + xy(centre) + " " + std::to_string(round(width)) + " P 0 " + (clockwise ? "Y" : "N") + attrs(attributes));
    }
    int pad(Point at, int symbolNumber, double rotation, const std::string& attributes = {}) {
        return add("P " + xy(at) + " " + std::to_string(symbolNumber) + " P 0 8 " + clockwise(rotation) + attrs(attributes));
    }
    // A filled area: islands run clockwise, holes counter-clockwise (seen from the front).
    int surface(const std::vector<std::vector<Point>>& islands, const std::vector<std::vector<Point>>& holes = {}, const std::string& attributes = {}) {
        std::ostringstream out;
        out << "S P 0" << attrs(attributes) << "\n";
        const auto contour = [&](std::vector<Point> ring, bool island) {
            if (ring.size() < 3) return;
            const bool counter = signedArea(ring) > 0;
            if (counter == island) std::reverse(ring.begin(), ring.end());
            out << "OB " << xy(ring.front()) << (island ? " I" : " H") << "\n";
            for (std::size_t i = 1; i <= ring.size(); ++i) out << "OS " << xy(ring[i % ring.size()]) << "\n";
            out << "OE\n";
        };
        for (const auto& ring : islands) contour(ring, true);
        for (const auto& ring : holes) contour(ring, false);
        out << "SE";
        return add(out.str());
    }
    std::size_t size() const { return m_lines.size(); }

    std::string file() const {
        std::ostringstream out;
        out << "UNITS=MM\n#\n#Num Features\n#\nF " << m_lines.size() << "\n";
        if (m_lines.empty()) return out.str();
        out << "#\n#Feature symbol names\n#\n";
        for (std::size_t i = 0; i < m_symbolOrder.size(); ++i) out << "$" << i << " " << m_symbolOrder[i] << "\n";
        out << "#\n#Feature attribute names\n#\n";
        for (std::size_t i = 0; i < m_attributeOrder.size(); ++i) out << "@" << i << " " << m_attributeOrder[i] << "\n";
        out << "#\n#Layer features\n#\n";
        for (const std::string& feature : m_lines) out << feature << "\n";
        return out.str();
    }

private:
    static double signedArea(const std::vector<Point>& ring) {
        double twice = 0;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const Point a = ring[i], b = ring[(i + 1) % ring.size()];
            twice += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
        }
        return twice / 2;
    }
    static std::string attrs(const std::string& attributes) { return attributes.empty() ? std::string(" ;;") : " ;" + attributes; }
    int attribute(const std::string& name) {
        const auto found = m_attributes.find(name);
        if (found != m_attributes.end()) return found->second;
        const int n = static_cast<int>(m_attributeOrder.size());
        m_attributes.emplace(name, n);
        m_attributeOrder.push_back(name);
        return n;
    }
    int add(std::string feature) {
        m_lines.push_back(std::move(feature));
        return static_cast<int>(m_lines.size()) - 1;
    }
    std::map<std::string, int> m_symbols, m_attributes;
    std::vector<std::string> m_symbolOrder, m_attributeOrder, m_lines;
};

// The symbol of a pad grown by `grow` on every side, and the turn it lies at on the board; -1 for a
// polygon pad, which is drawn as a surface.
int padSymbol(Features& layer, const Footprint& footprint, const Pad& pad, Coord grow, double& rotation) {
    const Coord w = pad.width + 2 * grow, h = pad.height + 2 * grow;
    rotation = padRotation(footprint, pad);
    if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) return -1;
    if (w <= 0 || h <= 0) return -2;
    if (pad.shape == PadShape::Circle || (pad.shape == PadShape::Oval && w == h)) {
        rotation = 0;
        return layer.round(std::min(w, h));
    }
    if (pad.shape == PadShape::Oval) return layer.symbol("oval" + um(static_cast<double>(w)) + "x" + um(static_cast<double>(h)));
    if (pad.shape == PadShape::RoundRect) {
        const Coord radius = static_cast<Coord>(std::llround(std::clamp(pad.cornerRatio, 0.0, 0.5) * static_cast<double>(std::min(pad.width, pad.height)))) + grow;
        if (radius > 0) {
            return layer.symbol("rect" + um(static_cast<double>(w)) + "x" + um(static_cast<double>(h)) + "xr" + um(static_cast<double>(std::min(radius, std::min(w, h) / 2))));
        }
    }
    return layer.symbol("rect" + um(static_cast<double>(w)) + "x" + um(static_cast<double>(h)));
}

// A pad on a layer: a standard symbol, or a surface of its corners.
int addPad(Features& layer, const Footprint& footprint, const Pad& pad, Coord grow, const std::string& attributes = {}) {
    double rotation = 0;
    const int symbol = padSymbol(layer, footprint, pad, grow, rotation);
    if (symbol == -2) return -1;
    if (symbol == -1) return layer.surface({padCorners(footprint, pad, grow)}, {}, attributes);
    return layer.pad(padPosition(footprint, pad), symbol, rotation, attributes);
}

std::string today() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm parts{};
#ifdef _WIN32
    gmtime_s(&parts, &now);
#else
    gmtime_r(&now, &parts);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof buffer, "%Y%m%d.%H%M%S", &parts);
    return buffer;
}

}  // namespace

std::map<std::string, std::string> odbFiles(const Board& board, const std::string& name) {
    const std::string job = entityName(name);
    const std::string step = job + "/steps/pcb/";
    const int last = board.copperLayers - 1;
    std::map<std::string, std::string> files;

    // ---- the layers --------------------------------------------------------------------------------
    std::vector<std::string> copper;
    for (int layer = 0; layer <= last; ++layer) {
        copper.push_back(layer == 0 ? std::string("top") : layer == last ? std::string("bottom") : "in" + std::to_string(layer));
    }
    // The spans of drilled holes: through the board, and each pair of layers of blind and buried vias.
    std::map<std::pair<int, int>, std::string> drills;
    const auto drillName = [&](int first, int lastLayer) -> const std::string& {
        auto found = drills.find({first, lastLayer});
        if (found == drills.end()) {
            const std::string layerName = first == 0 && lastLayer == last ? std::string("drill") : "drill_" + copper[static_cast<std::size_t>(first)] + "-" + copper[static_cast<std::size_t>(lastLayer)];
            found = drills.emplace(std::make_pair(first, lastLayer), layerName).first;
        }
        return found->second;
    };
    drillName(0, last);
    for (const Via& via : board.vias) drillName(viaFirstLayer(board, via), viaLastLayer(board, via));

    std::map<std::string, Features> layers;
    for (const std::string& layerName : copper) layers[layerName];
    for (const char* other : {"spt", "sst", "smt", "smb", "ssb", "spb"}) layers[other];
    for (const auto& [span, drillLayer] : drills) layers[drillLayer];

    // ---- the nets of eda/data: each pin, the tracks and each via, with the features they are -----------------
    struct Subnet {
        std::string head;                                  // "TOP T 3 0", "TRC", "VIA"
        std::vector<std::pair<std::string, int>> copper;   // layer, feature
        std::vector<std::pair<std::string, int>> holes;
    };
    std::vector<std::vector<Subnet>> nets(std::max<std::size_t>(board.nets.size(), 1));
    const auto netOf = [&](int net) -> std::vector<Subnet>& { return nets[net > 0 && net < static_cast<int>(nets.size()) ? static_cast<std::size_t>(net) : 0]; };
    const auto netIndex = [&](int net) { return net > 0 && net < static_cast<int>(nets.size()) ? net : 0; };

    // ---- parts: packages, components, and the copper, mask and paste of their pads --------------------
    std::map<std::string, int> packageOf;
    std::vector<std::string> packages;
    std::ostringstream components[2];
    int componentCount[2] = {0, 0};
    std::set<std::string> usedNames;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        // The package: the footprint as drawn, on the front, unturned. One for each distinct footprint.
        std::ostringstream key;
        key << footprint.name;
        for (const Pad& pad : footprint.pads) {
            key << "|" << pad.name << ":" << static_cast<int>(pad.shape) << ":" << pad.offset.x << "," << pad.offset.y << ":" << pad.width << "x" << pad.height << ":" << pad.rotation << ":" << pad.drill;
        }
        auto found = packageOf.find(key.str());
        if (found == packageOf.end()) {
            Coord minX = 0, minY = 0, maxX = 0, maxY = 0;
            bool first = true;
            Coord pitch = 0;
            for (std::size_t i = 0; i < footprint.pads.size(); ++i) {
                const Pad& pad = footprint.pads[i];
                const Coord half = std::max(pad.width, pad.height) / 2;
                if (first) minX = pad.offset.x - half, minY = pad.offset.y - half, maxX = pad.offset.x + half, maxY = pad.offset.y + half, first = false;
                minX = std::min(minX, pad.offset.x - half), minY = std::min(minY, pad.offset.y - half);
                maxX = std::max(maxX, pad.offset.x + half), maxY = std::max(maxY, pad.offset.y + half);
                for (std::size_t j = i + 1; j < footprint.pads.size(); ++j) {
                    const double d = std::hypot(static_cast<double>(pad.offset.x - footprint.pads[j].offset.x), static_cast<double>(pad.offset.y - footprint.pads[j].offset.y));
                    if (d > 0 && (pitch == 0 || d < static_cast<double>(pitch))) pitch = static_cast<Coord>(std::llround(d));
                }
            }
            std::ostringstream pkg;
            pkg << "# PKG " << packages.size() << "\nPKG " << printable(footprint.name.empty() ? "PKG" + std::to_string(packages.size()) : footprint.name) << " "
                << mm(static_cast<double>(pitch > 0 ? pitch : fromMm(1))) << " " << mm(static_cast<double>(minX)) << " " << mm(static_cast<double>(minY)) << " "
                << mm(static_cast<double>(maxX)) << " " << mm(static_cast<double>(maxY)) << " ;;\n";
            pkg << "RC " << mm(static_cast<double>(minX)) << " " << mm(static_cast<double>(minY)) << " " << mm(static_cast<double>(maxX - minX)) << " " << mm(static_cast<double>(maxY - minY)) << "\n";
            for (std::size_t i = 0; i < footprint.pads.size(); ++i) {
                const Pad& pad = footprint.pads[i];
                const bool through = pad.drill > 0;
                pkg << "PIN " << printable(pad.name.empty() ? std::to_string(i + 1) : pad.name) << " " << (through ? "T" : "S") << " " << xy(pad.offset) << " 0 "
                    << (pad.type == PadType::Mechanical ? "M" : "E") << " " << (pad.type == PadType::Mechanical ? "H" : through ? "T" : "S") << "\n";
                // The outline of the pin: a circle, else its corners as a contour.
                if (pad.shape == PadShape::Circle || (pad.shape == PadShape::Oval && pad.width == pad.height)) {
                    pkg << "CR " << xy(pad.offset) << " " << mm(static_cast<double>(pad.width) / 2) << "\n";
                } else {
                    Footprint alone = footprint;
                    alone.position = {0, 0};
                    alone.rotation = 0;
                    alone.side = Side::Front;
                    std::vector<Point> corners = padCorners(alone, pad, 0);
                    if (corners.size() >= 3) {
                        // Clockwise, as an island.
                        double twice = 0;
                        for (std::size_t c = 0; c < corners.size(); ++c) {
                            const Point a = corners[c], b = corners[(c + 1) % corners.size()];
                            twice += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
                        }
                        if (twice > 0) std::reverse(corners.begin(), corners.end());
                        pkg << "CT\nOB " << xy(corners.front()) << " I\n";
                        for (std::size_t c = 1; c <= corners.size(); ++c) pkg << "OS " << xy(corners[c % corners.size()]) << "\n";
                        pkg << "OE\nCE\n";
                    }
                }
            }
            pkg << "#\n";
            found = packageOf.emplace(key.str(), static_cast<int>(packages.size())).first;
            packages.push_back(pkg.str());
        }

        // The component on its side.
        const bool back = footprint.side == Side::Back;
        const int side = back ? 1 : 0;
        std::string reference = printable(footprint.reference.empty() ? "PART" + std::to_string(f + 1) : footprint.reference);
        if (!usedNames.insert(reference).second) {
            for (int n = 1;; ++n) {
                if (usedNames.insert(reference + "_" + std::to_string(n)).second) {
                    reference += "_" + std::to_string(n);
                    break;
                }
            }
        }
        const int component = componentCount[side]++;
        std::ostream& out = components[side];
        const auto fieldValue = [&](const char* fieldName) {
            const auto field = footprint.fields.find(fieldName);
            return field == footprint.fields.end() ? std::string() : field->second;
        };
        const std::string part = printable(!fieldValue("mpn").empty() ? fieldValue("mpn") : footprint.value.empty() ? footprint.name : footprint.value);
        out << "# CMP " << component << "\nCMP " << found->second << " " << xy(footprint.position) << " " << clockwise(footprint.rotation) << " " << (back ? "M" : "N") << " "
            << reference << " " << (part.empty() ? std::string("_") : part) << " ;;\n";
        if (!footprint.value.empty()) out << "PRP VALUE '" << footprint.value << "'\n";
        for (std::size_t i = 0; i < footprint.pads.size(); ++i) {
            const Pad& pad = footprint.pads[i];
            std::vector<Subnet>& net = netOf(pad.net);
            Subnet pin;
            pin.head = std::string("TOP ") + (back ? "B " : "T ") + std::to_string(component) + " " + std::to_string(i);
            // Its copper on each layer it is on.
            if (pad.type != PadType::Mechanical) {
                const int on = padLayer(board, footprint, pad);
                for (int layer = 0; layer <= last; ++layer) {
                    if (on >= 0 && on != layer) continue;
                    Features& features = layers[copper[static_cast<std::size_t>(layer)]];
                    const int feature = addPad(features, footprint, pad, 0, features.option(".pad_usage", 0));
                    if (feature >= 0) pin.copper.push_back({copper[static_cast<std::size_t>(layer)], feature});
                }
            }
            // Its hole: a drill, or a slot drawn as a line of the drill.
            if (pad.drill > 0) {
                Features& drill = layers[drillName(0, last)];
                const PadHole hole = padHole(footprint, pad);
                const std::string plating = drill.option(".drill", pad.type == PadType::Mechanical ? 1 : 0);
                const int feature = hole.slot() ? drill.line(hole.a, hole.b, hole.width, plating) : drill.pad(hole.a, drill.round(hole.width), 0, plating);
                if (pad.type != PadType::Mechanical) pin.holes.push_back({drillName(0, last), feature});
            }
            out << "TOP " << i << " " << xy(padPosition(footprint, pad)) << " " << clockwise(padRotation(footprint, pad)) << " " << (back ? "M" : "N") << " "
                << netIndex(pad.net) << " " << net.size() << " " << printable(pad.name.empty() ? std::to_string(i + 1) : pad.name) << "\n";
            net.push_back(pin);
            // Its openings in the mask and the paste.
            for (const bool front : {true, false}) {
                const bool onThisSide = pad.type == PadType::Smd ? ((footprint.side == Side::Front) != pad.opposite) == front : true;
                if (!onThisSide) continue;
                addPad(layers[front ? "smt" : "smb"], footprint, pad, board.maskExpansionOf(footprint, pad));
                if (board.hasPaste(footprint, pad)) addPad(layers[front ? "spt" : "spb"], footprint, pad, -board.pasteShrinkOf(footprint, pad));
            }
        }
        out << "#\n";
    }

    // ---- vias --------------------------------------------------------------------------------------------
    for (const Via& via : board.vias) {
        Subnet subnet;
        subnet.head = "VIA";
        for (int layer = 0; layer <= last; ++layer) {
            if (!viaOnLayer(board, via, layer)) continue;
            Features& features = layers[copper[static_cast<std::size_t>(layer)]];
            subnet.copper.push_back({copper[static_cast<std::size_t>(layer)], features.pad(via.position, features.round(via.diameter), 0, features.option(".pad_usage", 1))});
        }
        const std::string& drillLayer = drillName(viaFirstLayer(board, via), viaLastLayer(board, via));
        Features& drill = layers[drillLayer];
        subnet.holes.push_back({drillLayer, drill.pad(via.position, drill.round(via.drill), 0, drill.option(".drill", 2))});
        if (!board.rules.viasCovered) {
            for (const auto& [mask, layer] : {std::pair<const char*, int>{"smt", 0}, std::pair<const char*, int>{"smb", last}}) {
                if (viaOnLayer(board, via, layer)) layers[mask].pad(via.position, layers[mask].round(via.diameter + 2 * board.rules.maskExpansion), 0);
            }
        }
        netOf(via.net).push_back(subnet);
    }

    // ---- tracks and poured copper, one subnet of each net ---------------------------------------------------
    std::map<int, Subnet> traces;
    for (const Track& track : board.tracks) {
        if (track.layer < 0 || track.layer > last) continue;
        const std::string& layerName = copper[static_cast<std::size_t>(track.layer)];
        Subnet& trace = traces[netIndex(track.net)];
        trace.head = "TRC";
        TrackArc arc;
        if (trackArc(track, arc)) {
            // An arc as one arc feature around its centre.
            const Point centre{static_cast<Coord>(std::llround(arc.centreX)), static_cast<Coord>(std::llround(arc.centreY))};
            trace.copper.push_back({layerName, layers[layerName].arc(track.a, track.b, centre, arc.sweep < 0, track.width)});
        } else {
            trace.copper.push_back({layerName, layers[layerName].line(track.a, track.b, track.width)});
        }
    }
    for (const Zone& zone : board.zones) {
        if (zone.layer < 0 || zone.layer > last) continue;
        const std::string& layerName = copper[static_cast<std::size_t>(zone.layer)];
        Subnet& trace = traces[netIndex(zone.net)];
        trace.head = "TRC";
        // A surface for every area of the copper, with its holes, where its outlines are known; else its strokes.
        const std::vector<ZoneArea> areas = zoneAreas(zone);
        for (const ZoneArea& area : areas) trace.copper.push_back({layerName, layers[layerName].surface({area.outline}, area.holes)});
        if (areas.empty()) {
            for (const auto& [from, to] : zone.fill) trace.copper.push_back({layerName, layers[layerName].line(from, to, zone.minWidth)});
        }
    }
    for (auto& [net, trace] : traces) {
        if (!trace.copper.empty()) nets[static_cast<std::size_t>(net)].push_back(trace);
    }

    // ---- silkscreen, as strokes; filled shapes as surfaces ----------------------------------------------------
    for (const PlacedGraphic& placed : placedGraphics(board)) {
        const FootprintGraphic& g = *placed.graphic;
        if (g.layer != DrawLayer::Silkscreen || placed.points.empty()) continue;
        Features& out = layers[placed.back ? "ssb" : "sst"];
        const Coord width = std::max<Coord>(g.width, 100'000);
        if (g.kind == FootprintGraphic::Kind::Text) {
            for (const auto& [from, to] : placedTextStrokes(placed)) out.line(from, to, textPenWidth(g));
        } else if (g.kind == FootprintGraphic::Kind::Circle) {
            if (g.filled) {
                out.pad(placed.points[0], out.round(2 * g.radius), 0);
            } else {
                Point previous = {placed.points[0].x + g.radius, placed.points[0].y};
                for (int i = 1; i <= 36; ++i) {
                    const double a = 2 * kPi * i / 36;
                    const Point next = {placed.points[0].x + static_cast<Coord>(std::llround(g.radius * std::cos(a))), placed.points[0].y + static_cast<Coord>(std::llround(g.radius * std::sin(a)))};
                    out.line(previous, next, width);
                    previous = next;
                }
            }
        } else if (g.kind == FootprintGraphic::Kind::Polygon && placed.points.size() >= 3) {
            if (g.filled) {
                out.surface({placed.points});
            } else {
                for (std::size_t i = 0; i < placed.points.size(); ++i) out.line(placed.points[i], placed.points[(i + 1) % placed.points.size()], width);
            }
        } else {
            for (std::size_t i = 1; i < placed.points.size(); ++i) out.line(placed.points[i - 1], placed.points[i], width);
        }
    }

    // ---- matrix -------------------------------------------------------------------------------------------
    std::ostringstream matrix;
    matrix << "STEP {\n   COL=1\n   NAME=PCB\n}\n\n";
    int row = 0;
    const auto matrixLayer = [&](const std::string& layerName, const char* type, const std::string& start = {}, const std::string& end = {}) {
        matrix << "LAYER {\n   ROW=" << ++row << "\n   CONTEXT=BOARD\n   TYPE=" << type << "\n   NAME=" << layerName << "\n   OLD_NAME=\n   POLARITY=POSITIVE\n";
        if (!start.empty()) matrix << "   START_NAME=" << start << "\n   END_NAME=" << end << "\n";
        matrix << "}\n\n";
    };
    matrixLayer("comp_+_top", "COMPONENT");
    matrixLayer("spt", "SOLDER_PASTE");
    matrixLayer("sst", "SILK_SCREEN");
    matrixLayer("smt", "SOLDER_MASK");
    for (int layer = 0; layer <= last; ++layer) {
        const bool power = layer < static_cast<int>(board.rules.layerUse.size()) && board.rules.layerUse[static_cast<std::size_t>(layer)] == LayerUse::Power;
        matrixLayer(copper[static_cast<std::size_t>(layer)], power ? "POWER_GROUND" : "SIGNAL");
    }
    matrixLayer("smb", "SOLDER_MASK");
    matrixLayer("ssb", "SILK_SCREEN");
    matrixLayer("spb", "SOLDER_PASTE");
    matrixLayer("comp_+_bot", "COMPONENT");
    for (const auto& [span, drillLayer] : drills) matrixLayer(drillLayer, "DRILL", copper[static_cast<std::size_t>(span.first)], copper[static_cast<std::size_t>(span.second)]);
    files[job + "/matrix/matrix"] = matrix.str();

    // ---- misc and the step ------------------------------------------------------------------------------
    const std::string now = today();
    files[job + "/misc/info"] = "JOB_NAME=" + job + "\nUNITS=MM\nODB_VERSION_MAJOR=8\nODB_VERSION_MINOR=1\nODB_SOURCE=ctrlBOARD\nCREATION_DATE=" + now +
                                "\nSAVE_DATE=" + now + "\nSAVE_APP=ctrlBOARD\nSAVE_USER=\nMAX_UID=0\n";
    files[step + "stephdr"] = "UNITS=MM\nX_DATUM=0\nY_DATUM=0\nX_ORIGIN=0\nY_ORIGIN=0\nTOP_ACTIVE=0\nBOTTOM_ACTIVE=0\nRIGHT_ACTIVE=0\nLEFT_ACTIVE=0\nAFFECTING_BOM=\nAFFECTING_BOM_CHANGED=0\n";
    Features profile;
    if (board.outline.size() >= 3) profile.surface({board.outline}, board.cutouts);
    files[step + "profile"] = profile.file();
    for (const auto& [layerName, features] : layers) files[step + "layers/" + layerName + "/features"] = features.file();
    for (const int side : {0, 1}) files[step + "layers/" + (side ? "comp_+_bot" : "comp_+_top") + "/components"] = "UNITS=MM\n" + components[side].str();

    // ---- eda/data -----------------------------------------------------------------------------------------
    std::vector<std::string> edaLayers;
    std::map<std::string, int> edaLayerOf;
    const auto edaLayer = [&](const std::string& layerName) {
        const auto found = edaLayerOf.find(layerName);
        if (found != edaLayerOf.end()) return found->second;
        edaLayerOf.emplace(layerName, static_cast<int>(edaLayers.size()));
        edaLayers.push_back(layerName);
        return static_cast<int>(edaLayers.size()) - 1;
    };
    std::ostringstream records;
    for (std::size_t n = 0; n < nets.size(); ++n) {
        const std::string netName = n == 0 ? std::string("$NONE$") : printable(board.nets[n].name.empty() ? "N" + std::to_string(n) : board.nets[n].name);
        records << "# NET " << n << "\nNET " << netName << " ;;\n";
        for (const Subnet& subnet : nets[n]) {
            records << "SNT " << subnet.head << "\n";
            for (const auto& [layerName, feature] : subnet.copper) records << "FID C " << edaLayer(layerName) << " " << feature << "\n";
            for (const auto& [layerName, feature] : subnet.holes) records << "FID H " << edaLayer(layerName) << " " << feature << "\n";
        }
    }
    std::ostringstream eda;
    eda << "HDR ctrlBOARD\nUNITS=MM\nLYR";
    for (const std::string& layerName : edaLayers) eda << " " << layerName;
    eda << "\n" << records.str();
    for (const std::string& pkg : packages) eda << pkg;
    files[step + "eda/data"] = eda.str();
    return files;
}

std::string odbArchive(const Board& board, const std::string& name) { return zipArchive(odbFiles(board, name)); }

}  // namespace ctrlboard::io
