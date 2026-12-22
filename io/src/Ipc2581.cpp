#include "ctrlboard/io/Ipc2581.h"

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

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

std::string escape(const std::string& text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:
                // Control characters are not allowed in XML 1.0.
                if (static_cast<unsigned char>(c) >= 0x20 || c == '\t') out += c;
        }
    }
    return out;
}

// A name the schema takes (qualifiedNameType: no more than one colon, not empty).
std::string qualified(std::string name) {
    std::replace(name.begin(), name.end(), ':', '_');
    if (name.empty()) name = "_";
    return escape(name);
}

std::string number(double value) {
    char buffer[48];
    std::snprintf(buffer, sizeof buffer, "%.6f", value);
    std::string text = buffer;
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    if (text == "-0") text = "0";
    return text;
}
std::string mm(Coord value) { return number(toMm(value)); }
std::string mm(double nanometres) { return number(nanometres / 1e6); }

double angle(double degrees) {
    double a = std::fmod(degrees, 360.0);
    if (a < 0) a += 360.0;
    if (a >= 359.995) a = 0;
    return a;
}

std::string xform(double rotation, bool mirror = false) {
    const double a = angle(rotation);
    if (a == 0 && !mirror) return {};
    std::string out = "<Xform";
    if (a != 0) out += " rotation=\"" + number(a) + "\"";
    if (mirror) out += " mirror=\"true\"";
    return out + "/>";
}

std::string location(Point p) { return "<Location x=\"" + mm(p.x) + "\" y=\"" + mm(p.y) + "\"/>"; }

// The names of the layers in the file, as the board names them ("F.Cu", "F.Mask" ...).
struct LayerNames {
    std::vector<std::string> copper;
    std::string topMask = "F.Mask", bottomMask = "B.Mask", topPaste = "F.Paste", bottomPaste = "B.Paste", topSilk = "F.SilkS", bottomSilk = "B.SilkS";
};

// The shapes of the file: each distinct pad shape once in the dictionary, referred to by its id.
class Shapes {
public:
    std::string standard(const std::string& definition) {
        const auto found = m_ids.find(definition);
        if (found != m_ids.end()) return found->second;
        const std::string id = "SHAPE_" + std::to_string(m_ids.size() + 1);
        m_ids.emplace(definition, id);
        m_order.emplace_back(id, definition);
        return id;
    }
    std::string line(Coord width) {
        const auto found = m_lines.find(width);
        if (found != m_lines.end()) return found->second;
        const std::string id = "LINE_" + std::to_string(m_lines.size() + 1);
        m_lines.emplace(width, id);
        return id;
    }
    std::string dictionaries() const {
        std::ostringstream out;
        out << "<DictionaryLineDesc units=\"MILLIMETER\">\n";
        for (const auto& [width, id] : m_lines) {
            out << "<EntryLineDesc id=\"" << id << "\"><LineDesc lineEnd=\"ROUND\" lineWidth=\"" << mm(width) << "\"/></EntryLineDesc>\n";
        }
        out << "</DictionaryLineDesc>\n<DictionaryStandard units=\"MILLIMETER\">\n";
        for (const auto& [id, definition] : m_order) out << "<EntryStandard id=\"" << id << "\">" << definition << "</EntryStandard>\n";
        out << "</DictionaryStandard>\n";
        return out.str();
    }

private:
    std::map<std::string, std::string> m_ids;
    std::vector<std::pair<std::string, std::string>> m_order;
    std::map<Coord, std::string> m_lines;
};

std::string polygon(const std::vector<Point>& corners, Point around, const char* tag = "Polygon") {
    std::string out = std::string("<") + tag + "><PolyBegin x=\"" + mm(corners.front().x - around.x) + "\" y=\"" + mm(corners.front().y - around.y) + "\"/>";
    for (std::size_t i = 1; i <= corners.size(); ++i) {
        const Point p = corners[i % corners.size()];
        out += "<PolyStepSegment x=\"" + mm(p.x - around.x) + "\" y=\"" + mm(p.y - around.y) + "\"/>";
    }
    return out + "</" + tag + ">";
}

// The shape of a pad grown by `grow` on every side, as a standard primitive, and the turn it is placed
// at. A polygon pad is given as it lies on the board (its turn is in its corners).
std::string padShapeId(Shapes& shapes, const Footprint& footprint, const Pad& pad, Coord grow, double& rotation, bool onBoard = true) {
    const Coord w = pad.width + 2 * grow, h = pad.height + 2 * grow;
    rotation = onBoard ? padRotation(footprint, pad) : pad.rotation;
    if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) {
        rotation = 0;
        std::vector<Point> corners;
        Point centre;
        if (onBoard) {
            corners = padCorners(footprint, pad, grow);
            centre = padPosition(footprint, pad);
        } else {
            Footprint alone = footprint;
            alone.position = {0, 0};
            alone.rotation = 0;
            alone.side = Side::Front;
            corners = padCorners(alone, pad, grow);
            centre = pad.offset;
        }
        return shapes.standard("<Contour>" + polygon(corners, centre) + "</Contour>");
    }
    if (w <= 0 || h <= 0) return {};
    if (pad.shape == PadShape::Circle || (pad.shape == PadShape::Oval && w == h)) {
        rotation = 0;
        return shapes.standard("<Circle diameter=\"" + mm(std::min(w, h)) + "\"/>");
    }
    if (pad.shape == PadShape::Oval) return shapes.standard("<Oval width=\"" + mm(w) + "\" height=\"" + mm(h) + "\"/>");
    if (pad.shape == PadShape::RoundRect) {
        const Coord radius = static_cast<Coord>(std::llround(std::clamp(pad.cornerRatio, 0.0, 0.5) * static_cast<double>(std::min(pad.width, pad.height)))) + grow;
        if (radius > 0) {
            return shapes.standard("<RectRound width=\"" + mm(w) + "\" height=\"" + mm(h) + "\" radius=\"" + mm(std::min(radius, std::min(w, h) / 2)) +
                                   "\" upperRight=\"true\" upperLeft=\"true\" lowerLeft=\"true\" lowerRight=\"true\"/>");
        }
    }
    return shapes.standard("<RectCenter width=\"" + mm(w) + "\" height=\"" + mm(h) + "\"/>");
}

// A unique, schema-proof name for each part: its reference, or one made up when it has none or shares it.
std::vector<std::string> referencesOf(const Board& board) {
    std::vector<std::string> names;
    std::set<std::string> used;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        std::string name = board.footprints[f].reference;
        std::replace(name.begin(), name.end(), ':', '_');
        if (name.empty() || used.count(name)) name = (name.empty() ? std::string("PART") : name) + "_" + std::to_string(f + 1);
        used.insert(name);
        names.push_back(name);
    }
    return names;
}

}  // namespace

std::string ipc2581(const Board& board, const std::string& name) {
    const std::string step = qualified(name.empty() ? std::string("board") : name);
    const int last = board.copperLayers - 1;
    LayerNames layers;
    for (int layer = 0; layer <= last; ++layer) layers.copper.push_back(board.layerName(layer));
    Shapes shapes;
    const std::vector<std::string> references = referencesOf(board);

    // Spans of drilled holes: through the board, and each pair of layers of blind and buried vias.
    std::map<std::pair<int, int>, std::string> drillLayers;
    const auto drillLayer = [&](int first, int lastLayer) -> const std::string& {
        auto found = drillLayers.find({first, lastLayer});
        if (found == drillLayers.end()) {
            found = drillLayers.emplace(std::make_pair(first, lastLayer), "DRILL_" + std::to_string(first + 1) + "_" + std::to_string(lastLayer + 1)).first;
        }
        return found->second;
    };
    drillLayer(0, last);
    for (const Via& via : board.vias) drillLayer(viaFirstLayer(board, via), viaLastLayer(board, via));

    // ---- features of each layer, by net -------------------------------------
    std::map<std::string, std::map<int, std::ostringstream>> features;   // layer -> net -> features
    const auto netName = [&](int net) { return net > 0 && net < static_cast<int>(board.nets.size()) ? board.nets[static_cast<std::size_t>(net)].name : std::string(); };
    const auto padFeature = [&](std::ostream& out, const Footprint& footprint, std::size_t f, const Pad& pad, Coord grow, bool pin) {
        double rotation = 0;
        const std::string id = padShapeId(shapes, footprint, pad, grow, rotation);
        if (id.empty()) return;
        out << "<Pad>" << xform(rotation) << location(padPosition(footprint, pad)) << "<StandardPrimitiveRef id=\"" << id << "\"/>";
        if (pin && !pad.name.empty()) out << "<PinRef componentRef=\"" << escape(references[f]) << "\" pin=\"" << escape(pad.name) << "\"/>";
        out << "</Pad>\n";
    };
    std::map<std::string, std::map<int, std::ostringstream>> padSets;    // layer -> net -> pads of parts
    std::map<std::string, std::map<int, std::ostringstream>> viaSets;    // layer -> net -> pads of vias
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        for (const Pad& pad : footprint.pads) {
            if (pad.type == PadType::Mechanical) continue;
            const int on = padLayer(board, footprint, pad);
            for (int layer = 0; layer <= last; ++layer) {
                if (on >= 0 && on != layer) continue;
                padFeature(padSets[layers.copper[static_cast<std::size_t>(layer)]][pad.net], footprint, f, pad, 0, true);
            }
        }
    }
    for (const Via& via : board.vias) {
        const std::string id = shapes.standard("<Circle diameter=\"" + mm(via.diameter) + "\"/>");
        for (int layer = 0; layer <= last; ++layer) {
            if (!viaOnLayer(board, via, layer)) continue;
            viaSets[layers.copper[static_cast<std::size_t>(layer)]][via.net] << "<Pad>" << location(via.position) << "<StandardPrimitiveRef id=\"" << id << "\"/></Pad>\n";
        }
    }
    const auto lineFeature = [&](std::ostream& out, Point a, Point b, Coord width) {
        out << "<Line startX=\"" << mm(a.x) << "\" startY=\"" << mm(a.y) << "\" endX=\"" << mm(b.x) << "\" endY=\"" << mm(b.y)
            << "\"><LineDescRef id=\"" << shapes.line(std::max<Coord>(width, 1000)) << "\"/></Line>\n";
    };
    for (const Track& track : board.tracks) {
        if (track.layer < 0 || track.layer > last) continue;
        std::ostream& out = features[layers.copper[static_cast<std::size_t>(track.layer)]][track.net];
        TrackArc arc;
        if (trackArc(track, arc)) {
            // An arc as one Arc feature around its centre.
            out << "<Arc startX=\"" << mm(track.a.x) << "\" startY=\"" << mm(track.a.y) << "\" endX=\"" << mm(track.b.x) << "\" endY=\"" << mm(track.b.y)
                << "\" centerX=\"" << mm(static_cast<Coord>(std::llround(arc.centreX))) << "\" centerY=\"" << mm(static_cast<Coord>(std::llround(arc.centreY)))
                << "\" clockwise=\"" << (arc.sweep < 0 ? "true" : "false") << "\"><LineDescRef id=\"" << shapes.line(std::max<Coord>(track.width, 1000)) << "\"/></Arc>\n";
        } else {
            lineFeature(out, track.a, track.b, track.width);
        }
    }
    for (const Zone& zone : board.zones) {
        if (zone.layer < 0 || zone.layer > last) continue;
        std::ostream& out = features[layers.copper[static_cast<std::size_t>(zone.layer)]][zone.net];
        // A contour with its cutouts for every area of the copper, where its outlines are known; else its strokes.
        const std::vector<ZoneArea> areas = zoneAreas(zone);
        for (const ZoneArea& area : areas) {
            out << "<Contour>" << polygon(area.outline, {0, 0});
            for (const auto& hole : area.holes) out << polygon(hole, {0, 0}, "Cutout");
            out << "</Contour>\n";
        }
        if (areas.empty()) {
            for (const auto& [from, to] : zone.fill) lineFeature(out, from, to, zone.minWidth);
        }
    }

    // Mask and paste openings.
    std::map<std::string, std::ostringstream> openings;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        for (const Pad& pad : footprint.pads) {
            for (const bool front : {true, false}) {
                const bool onThisSide = pad.type == PadType::Smd ? ((footprint.side == Side::Front) != pad.opposite) == front : true;
                if (!onThisSide) continue;
                padFeature(openings[front ? layers.topMask : layers.bottomMask], footprint, f, pad, board.maskExpansionOf(footprint, pad), false);
                if (board.hasPaste(footprint, pad)) padFeature(openings[front ? layers.topPaste : layers.bottomPaste], footprint, f, pad, -board.pasteShrinkOf(footprint, pad), false);
            }
        }
    }
    if (!board.rules.viasCovered) {
        for (const Via& via : board.vias) {
            const std::string id = shapes.standard("<Circle diameter=\"" + mm(via.diameter + 2 * board.rules.maskExpansion) + "\"/>");
            if (viaOnLayer(board, via, 0)) openings[layers.topMask] << "<Pad>" << location(via.position) << "<StandardPrimitiveRef id=\"" << id << "\"/></Pad>\n";
            if (viaOnLayer(board, via, last)) openings[layers.bottomMask] << "<Pad>" << location(via.position) << "<StandardPrimitiveRef id=\"" << id << "\"/></Pad>\n";
        }
    }

    // Silkscreen: lines, arcs, circles, polygons and texts as strokes.
    std::map<std::string, std::ostringstream> silk, silkPads;   // drawn lines; filled shapes
    for (const PlacedGraphic& placed : placedGraphics(board)) {
        const FootprintGraphic& g = *placed.graphic;
        if (g.layer != DrawLayer::Silkscreen || placed.points.empty()) continue;
        std::ostream& out = silk[placed.back ? layers.bottomSilk : layers.topSilk];
        const Coord width = std::max<Coord>(g.width, 100'000);
        if (g.kind == FootprintGraphic::Kind::Text) {
            for (const auto& [from, to] : placedTextStrokes(placed)) lineFeature(out, from, to, textPenWidth(g));
        } else if (g.kind == FootprintGraphic::Kind::Circle) {
            if (g.filled) {
                const std::string id = shapes.standard("<Circle diameter=\"" + mm(2 * g.radius) + "\"/>");
                silkPads[placed.back ? layers.bottomSilk : layers.topSilk] << "<Pad>" << location(placed.points[0]) << "<StandardPrimitiveRef id=\"" << id << "\"/></Pad>\n";
            } else {
                Point previous = {placed.points[0].x + g.radius, placed.points[0].y};
                for (int i = 1; i <= 36; ++i) {
                    const double a = 2 * 3.14159265358979323846 * i / 36;
                    const Point next = {placed.points[0].x + static_cast<Coord>(std::llround(g.radius * std::cos(a))), placed.points[0].y + static_cast<Coord>(std::llround(g.radius * std::sin(a)))};
                    lineFeature(out, previous, next, width);
                    previous = next;
                }
            }
        } else if (g.kind == FootprintGraphic::Kind::Polygon && placed.points.size() >= 3) {
            if (g.filled) {
                const std::string id = shapes.standard("<Contour>" + polygon(placed.points, placed.points[0]) + "</Contour>");
                silkPads[placed.back ? layers.bottomSilk : layers.topSilk] << "<Pad>" << location(placed.points[0]) << "<StandardPrimitiveRef id=\"" << id << "\"/></Pad>\n";
            } else {
                for (std::size_t i = 0; i < placed.points.size(); ++i) lineFeature(out, placed.points[i], placed.points[(i + 1) % placed.points.size()], width);
            }
        } else {
            for (std::size_t i = 1; i < placed.points.size(); ++i) lineFeature(out, placed.points[i - 1], placed.points[i], width);
        }
    }

    // Holes: plated and not, vias; oblong holes as slots.
    std::map<std::string, std::map<int, std::ostringstream>> holes;
    int holeNumber = 0;
    const auto hole = [&](std::ostream& out, Point at, Coord diameter, const char* plating) {
        out << "<Hole name=\"H" << ++holeNumber << "\" diameter=\"" << mm(diameter) << "\" platingStatus=\"" << plating
            << "\" plusTol=\"0\" minusTol=\"0\" x=\"" << mm(at.x) << "\" y=\"" << mm(at.y) << "\"/>\n";
    };
    for (const Via& via : board.vias) hole(holes[drillLayer(viaFirstLayer(board, via), viaLastLayer(board, via))][via.net], via.position, via.drill, "VIA");
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.drill <= 0) continue;
            const char* plating = pad.type == PadType::Mechanical ? "NONPLATED" : "PLATED";
            std::ostream& out = holes[drillLayer(0, last)][pad.type == PadType::Mechanical ? 0 : pad.net];
            const PadHole drilled = padHole(footprint, pad);
            if (!drilled.slot()) {
                hole(out, drilled.a, drilled.width, plating);
                continue;
            }
            // A slot: an oval as long as the hole, turned the way it runs.
            const double dx = static_cast<double>(drilled.b.x - drilled.a.x), dy = static_cast<double>(drilled.b.y - drilled.a.y);
            const Coord length = static_cast<Coord>(std::llround(std::hypot(dx, dy))) + drilled.width;
            const std::string id = shapes.standard("<Oval width=\"" + mm(length) + "\" height=\"" + mm(drilled.width) + "\"/>");
            const Point centre{(drilled.a.x + drilled.b.x) / 2, (drilled.a.y + drilled.b.y) / 2};
            out << "<SlotCavity name=\"S" << ++holeNumber << "\" platingStatus=\"" << plating << "\" plusTol=\"0\" minusTol=\"0\">" << location(centre)
                << xform(std::atan2(dy, dx) * 180.0 / 3.14159265358979323846) << "<StandardPrimitiveRef id=\"" << id << "\"/></SlotCavity>\n";
        }
    }

    // ---- packages -------------------------------------------------------------
    std::map<std::string, std::string> packageOf;   // footprint key -> package name
    std::ostringstream packages;
    std::vector<std::string> packageNames(board.footprints.size());
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        // A package is the footprint as it is in the library: two footprints of one name that differ get two packages.
        std::ostringstream key;
        key << footprint.name;
        for (const Pad& pad : footprint.pads) key << '|' << pad.name << ',' << pad.offset.x << ',' << pad.offset.y << ',' << pad.width << ',' << pad.height << ',' << static_cast<int>(pad.shape) << ',' << pad.rotation << ',' << pad.drill;
        const auto known = packageOf.find(key.str());
        if (known != packageOf.end()) {
            packageNames[f] = known->second;
            continue;
        }
        std::string base = footprint.name.empty() ? std::string("PACKAGE") : footprint.name;
        std::replace(base.begin(), base.end(), ':', '_');
        std::string unique = base;
        for (int n = 2; std::any_of(packageOf.begin(), packageOf.end(), [&](const auto& entry) { return entry.second == unique; }); ++n) unique = base + "_" + std::to_string(n);
        packageOf.emplace(key.str(), unique);
        packageNames[f] = unique;
        // The outline: the box around the pads and the courtyard, in the footprint's own coordinates.
        Coord lowX = 0, lowY = 0, highX = 0, highY = 0;
        bool any = false;
        const auto include = [&](Coord x, Coord y) {
            if (!any) lowX = highX = x, lowY = highY = y, any = true;
            lowX = std::min(lowX, x), highX = std::max(highX, x), lowY = std::min(lowY, y), highY = std::max(highY, y);
        };
        for (const Pad& pad : footprint.pads) {
            const Coord reach = std::max(pad.width, pad.height) / 2;
            include(pad.offset.x - reach, pad.offset.y - reach);
            include(pad.offset.x + reach, pad.offset.y + reach);
        }
        for (const FootprintGraphic& g : footprint.graphics) {
            if (g.layer != DrawLayer::Courtyard && g.layer != DrawLayer::Fabrication) continue;
            include(g.a.x, g.a.y);
            if (g.kind == FootprintGraphic::Kind::Line) include(g.b.x, g.b.y);
            for (Point p : g.points) include(p.x, p.y);
        }
        if (!any || lowX == highX || lowY == highY) lowX = lowY = -fromMm(0.5), highX = highY = fromMm(0.5);
        const std::vector<Point> box{{lowX, lowY}, {highX, lowY}, {highX, highY}, {lowX, highY}};
        const bool through = std::any_of(footprint.pads.begin(), footprint.pads.end(), [](const Pad& pad) { return pad.drill > 0 && pad.type != PadType::Mechanical; });
        packages << "<Package name=\"" << escape(unique) << "\" type=\"OTHER\" pinOneOrientation=\"OTHER\"";
        if (!footprint.pads.empty() && !footprint.pads.front().name.empty()) packages << " pinOne=\"" << escape(footprint.pads.front().name) << "\"";
        packages << "><Outline>" << polygon(box, {0, 0}) << "<LineDescRef id=\"" << shapes.line(fromMm(0.1)) << "\"/></Outline>\n";
        std::set<std::string> pins;
        for (const Pad& pad : footprint.pads) {
            if (pad.name.empty() || pad.type == PadType::Mechanical || !pins.insert(pad.name).second) continue;
            double rotation = 0;
            const std::string id = padShapeId(shapes, footprint, pad, 0, rotation, false);
            if (id.empty()) continue;
            packages << "<Pin number=\"" << qualified(pad.name) << "\" type=\"" << (pad.drill > 0 ? "THRU" : "SURFACE") << "\">" << xform(rotation)
                     << location(pad.offset) << "<StandardPrimitiveRef id=\"" << id << "\"/></Pin>\n";
        }
        packages << "</Package>\n";
        (void)through;
    }

    // ---- components and nets ----------------------------------------------------
    std::ostringstream components;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        const bool back = footprint.side == Side::Back;
        const bool through = std::any_of(footprint.pads.begin(), footprint.pads.end(), [](const Pad& pad) { return pad.drill > 0 && pad.type != PadType::Mechanical; });
        const auto mpn = footprint.fields.find("mpn");
        const std::string part = mpn != footprint.fields.end() && !mpn->second.empty() ? mpn->second : footprint.value.empty() ? footprint.name : footprint.value;
        components << "<Component refDes=\"" << escape(references[f]) << "\" packageRef=\"" << escape(packageNames[f]) << "\" part=\"" << escape(part)
                   << "\" layerRef=\"" << escape(back ? layers.copper.back() : layers.copper.front()) << "\" mountType=\"" << (through ? "THMT" : "SMT") << "\">"
                   << xform(footprint.rotation, back) << location(footprint.position) << "</Component>\n";
    }
    std::map<int, std::vector<std::pair<std::size_t, std::string>>> pinsOfNet;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        for (const Pad& pad : board.footprints[f].pads) {
            if (pad.net > 0 && !pad.name.empty()) pinsOfNet[pad.net].emplace_back(f, pad.name);
        }
    }
    std::ostringstream nets;
    for (const auto& [net, pins] : pinsOfNet) {
        nets << "<LogicalNet name=\"" << qualified(netName(net)) << "\">";
        std::set<std::pair<std::size_t, std::string>> seen;
        for (const auto& [f, pin] : pins) {
            if (seen.insert({f, pin}).second) nets << "<PinRef componentRef=\"" << escape(references[f]) << "\" pin=\"" << escape(pin) << "\"/>";
        }
        nets << "</LogicalNet>\n";
    }

    // ---- the layer features, assembled ------------------------------------------
    std::ostringstream layerFeatures;
    const auto setsOf = [&](const std::string& layer) {
        std::ostringstream sets;
        std::set<int> netsHere;
        for (auto* source : {&padSets, &viaSets, &features}) {
            const auto found = source->find(layer);
            if (found != source->end()) {
                for (const auto& [net, text] : found->second) netsHere.insert(net);
            }
        }
        for (int net : netsHere) {
            const std::string netAttribute = net > 0 ? " net=\"" + qualified(netName(net)) + "\"" : std::string();
            if (const auto pads = padSets.find(layer); pads != padSets.end() && pads->second.count(net) && !pads->second.at(net).str().empty()) {
                sets << "<Set" << netAttribute << " padUsage=\"TERMINATION\">\n" << pads->second.at(net).str() << "</Set>\n";
            }
            if (const auto vias = viaSets.find(layer); vias != viaSets.end() && vias->second.count(net) && !vias->second.at(net).str().empty()) {
                sets << "<Set" << netAttribute << " padUsage=\"VIA\">\n" << vias->second.at(net).str() << "</Set>\n";
            }
            if (const auto drawn = features.find(layer); drawn != features.end() && drawn->second.count(net) && !drawn->second.at(net).str().empty()) {
                sets << "<Set" << netAttribute << "><Features>\n<UserSpecial>\n" << drawn->second.at(net).str() << "</UserSpecial>\n</Features></Set>\n";
            }
        }
        return sets.str();
    };
    for (const std::string& layer : layers.copper) {
        const std::string sets = setsOf(layer);
        if (!sets.empty()) layerFeatures << "<LayerFeature layerRef=\"" << qualified(layer) << "\">\n" << sets << "</LayerFeature>\n";
    }
    for (const auto& [layer, text] : openings) {
        if (!text.str().empty()) layerFeatures << "<LayerFeature layerRef=\"" << qualified(layer) << "\">\n<Set>\n" << text.str() << "</Set>\n</LayerFeature>\n";
    }
    for (const std::string& layer : {layers.topSilk, layers.bottomSilk}) {
        const std::string lines = silk.count(layer) ? silk.at(layer).str() : std::string();
        const std::string filled = silkPads.count(layer) ? silkPads.at(layer).str() : std::string();
        if (lines.empty() && filled.empty()) continue;
        layerFeatures << "<LayerFeature layerRef=\"" << qualified(layer) << "\">\n";
        if (!lines.empty()) layerFeatures << "<Set geometryUsage=\"GRAPHIC\"><Features>\n<UserSpecial>\n" << lines << "</UserSpecial>\n</Features></Set>\n";
        if (!filled.empty()) layerFeatures << "<Set geometryUsage=\"GRAPHIC\">\n" << filled << "</Set>\n";
        layerFeatures << "</LayerFeature>\n";
    }
    for (const auto& [span, layer] : drillLayers) {
        const auto found = holes.find(layer);
        if (found == holes.end()) continue;
        layerFeatures << "<LayerFeature layerRef=\"" << layer << "\">\n";
        for (const auto& [net, text] : found->second) {
            if (text.str().empty()) continue;
            layerFeatures << "<Set" << (net > 0 ? " net=\"" + qualified(netName(net)) + "\"" : std::string()) << ">\n" << text.str() << "</Set>\n";
        }
        layerFeatures << "</LayerFeature>\n";
    }
    // Only layers that have something, and the copper always.
    std::vector<std::tuple<std::string, std::string, std::string>> layerList;   // name, function, side
    for (int layer = 0; layer <= last; ++layer) {
        layerList.emplace_back(layers.copper[static_cast<std::size_t>(layer)], "SIGNAL", layer == 0 ? "TOP" : layer == last ? "BOTTOM" : "INTERNAL");
    }
    const auto used = [&](const std::string& layer) {
        return (openings.count(layer) && !openings.at(layer).str().empty()) || (silk.count(layer) && !silk.at(layer).str().empty()) ||
               (silkPads.count(layer) && !silkPads.at(layer).str().empty());
    };
    for (const auto& [layer, function, side] : std::vector<std::tuple<std::string, const char*, const char*>>{
             {layers.topSilk, "SILKSCREEN", "TOP"}, {layers.topPaste, "SOLDERPASTE", "TOP"}, {layers.topMask, "SOLDERMASK", "TOP"},
             {layers.bottomMask, "SOLDERMASK", "BOTTOM"}, {layers.bottomPaste, "SOLDERPASTE", "BOTTOM"}, {layers.bottomSilk, "SILKSCREEN", "BOTTOM"}}) {
        if (used(layer)) layerList.emplace_back(layer, function, side);
    }

    // ---- the stack ----------------------------------------------------------------
    const std::vector<Board::StackLayer> stack = stackupOf(board);
    std::ostringstream stackup;
    double total = 0;
    for (const Board::StackLayer& layer : stack) total += toMm(layer.thickness);
    stackup << "<Stackup name=\"STACKUP\" overallThickness=\"" << number(total > 0 ? total : toMm(board.thickness))
            << "\" tolPlus=\"0\" tolMinus=\"0\" whereMeasured=\"METAL\" stackupStatus=\"PROPOSED\">\n"
            << "<StackupGroup name=\"GROUP_PRIMARY\" thickness=\"" << number(total > 0 ? total : toMm(board.thickness)) << "\" tolPlus=\"0\" tolMinus=\"0\">\n";
    std::vector<std::string> dielectrics;
    int copperSeen = 0, sequence = 0;
    for (const Board::StackLayer& layer : stack) {
        std::string ref;
        if (layer.copper) {
            ref = copperSeen <= last ? layers.copper[static_cast<std::size_t>(copperSeen)] : layer.name;
            ++copperSeen;
        } else {
            ref = "DIELECTRIC_" + std::to_string(dielectrics.size() + 1);
            dielectrics.push_back(ref);
        }
        stackup << "<StackupLayer layerOrGroupRef=\"" << qualified(ref) << "\" thickness=\"" << mm(layer.thickness) << "\" tolPlus=\"0\" tolMinus=\"0\" sequence=\"" << ++sequence << "\"/>\n";
    }
    stackup << "</StackupGroup>\n</Stackup>\n";
    for (const std::string& dielectric : dielectrics) layerList.emplace_back(dielectric, "DIELCORE", "INTERNAL");

    // ---- the bill of materials -----------------------------------------------------
    std::map<std::string, std::vector<std::size_t>> bomLines;   // by part number, else value and footprint
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        const auto mpn = footprint.fields.find("mpn");
        bomLines[mpn != footprint.fields.end() && !mpn->second.empty() ? mpn->second : footprint.value + " " + footprint.name].push_back(f);
    }
    std::ostringstream bom;
    bom << "<Bom name=\"" << step << "_BOM\">\n<BomHeader assembly=\"" << step << "\" revision=\"1\"><StepRef name=\"" << step << "\"/></BomHeader>\n";
    for (const auto& [part, members] : bomLines) {
        const Footprint& first = board.footprints[members.front()];
        bom << "<BomItem OEMDesignNumberRef=\"" << escape(part) << "\" quantity=\"" << members.size() << "\" pinCount=\"" << first.pads.size()
            << "\" category=\"ELECTRICAL\" description=\"" << escape(first.value) << "\">";
        for (std::size_t f : members) {
            const Footprint& footprint = board.footprints[f];
            bom << "<RefDes name=\"" << escape(references[f]) << "\" packageRef=\"" << escape(packageNames[f]) << "\" populate=\"" << (footprint.doNotPlace ? "false" : "true")
                << "\" layerRef=\"" << escape(footprint.side == Side::Back ? layers.copper.back() : layers.copper.front()) << "\"/>";
        }
        bom << "<Characteristics category=\"ELECTRICAL\">";
        if (!first.value.empty()) bom << "<Textual definitionSource=\"ctrlBOARD\" textualCharacteristicName=\"value\" textualCharacteristicValue=\"" << escape(first.value) << "\"/>";
        for (const char* field : {"manufacturer", "mpn"}) {
            const auto found = first.fields.find(field);
            if (found != first.fields.end() && !found->second.empty()) {
                bom << "<Textual definitionSource=\"ctrlBOARD\" textualCharacteristicName=\"" << field << "\" textualCharacteristicValue=\"" << escape(found->second) << "\"/>";
            }
        }
        bom << "</Characteristics></BomItem>\n";
    }
    bom << "</Bom>\n";

    // ---- the outline ----------------------------------------------------------------
    std::ostringstream profile;
    if (board.outline.size() >= 3) {
        profile << "<Profile>" << polygon(board.outline, {0, 0});
        for (const std::vector<Point>& cutout : board.cutouts) {
            if (cutout.size() < 3) continue;
            profile << polygon(cutout, {0, 0}, "Cutout");
        }
        profile << "</Profile>\n";
    }

    // ---- the file ---------------------------------------------------------------------
    char when[32];
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", std::gmtime(&now));
    const std::string dictionaries = shapes.dictionaries();   // after every shape is known
    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<IPC-2581 revision=\"C\" xmlns=\"http://webstds.ipc.org/2581\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\n"
        << "<Content roleRef=\"Owner\">\n<FunctionMode mode=\"USERDEF\"/>\n<StepRef name=\"" << step << "\"/>\n";
    for (const auto& [layer, function, side] : layerList) out << "<LayerRef name=\"" << qualified(layer) << "\"/>\n";
    for (const auto& [span, layer] : drillLayers) out << "<LayerRef name=\"" << layer << "\"/>\n";
    if (!bomLines.empty()) out << "<BomRef name=\"" << step << "_BOM\"/>\n";
    out << dictionaries << "</Content>\n"
        << "<LogisticHeader>\n<Role id=\"Owner\" roleFunction=\"SENDER\"/>\n<Enterprise id=\"ctrlBOARD\" code=\"NONE\"/>\n"
        << "<Person name=\"ctrlBOARD\" enterpriseRef=\"ctrlBOARD\" roleRef=\"Owner\"/>\n</LogisticHeader>\n"
        << "<HistoryRecord number=\"1\" origination=\"" << when << "\" software=\"ctrlBOARD\" lastChange=\"" << when << "\">\n"
        << "<FileRevision fileRevisionId=\"1\" comment=\"\"><SoftwarePackage name=\"ctrlBOARD\" vendor=\"ctrlBOARD\" revision=\"" << CTRLBOARD_VERSION
        << "\"><Certification certificationStatus=\"SELFTEST\"/></SoftwarePackage></FileRevision>\n</HistoryRecord>\n"
        << (bomLines.empty() ? std::string() : bom.str())
        << "<Ecad name=\"" << step << "\">\n<CadHeader units=\"MILLIMETER\"/>\n<CadData>\n";
    for (const auto& [layer, function, side] : layerList) {
        out << "<Layer name=\"" << qualified(layer) << "\" layerFunction=\"" << function << "\" side=\"" << side << "\" polarity=\"POSITIVE\"/>\n";
    }
    for (const auto& [span, layer] : drillLayers) {
        out << "<Layer name=\"" << layer << "\" layerFunction=\"DRILL\" side=\"" << (span.first == 0 && span.second == last ? "ALL" : "INTERNAL")
            << "\" polarity=\"POSITIVE\"><Span fromLayer=\"" << qualified(layers.copper[static_cast<std::size_t>(span.first)]) << "\" toLayer=\""
            << qualified(layers.copper[static_cast<std::size_t>(span.second)]) << "\"/></Layer>\n";
    }
    out << stackup.str() << "<Step name=\"" << step << "\">\n<Datum x=\"0\" y=\"0\"/>\n" << profile.str() << packages.str() << components.str() << nets.str()
        << layerFeatures.str() << "</Step>\n</CadData>\n</Ecad>\n</IPC-2581>\n";
    return out.str();
}

}  // namespace ctrlboard::io
