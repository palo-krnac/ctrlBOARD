#include "ctrlboard/io/Outputs.h"

#include <nlohmann/json.hpp>
#include "ctrlboard/io/Simulation.h"

#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/SchEdit.h"

#include <algorithm>
#include <cstdint>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <tuple>
#include <vector>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/StrokeFont.h"

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

// Four decimals at most, trailing zeros left out: "12.5", "-0.0254", "3". Written by hand - pictures hold
// hundreds of thousands of numbers and printf was most of the time spent on them; snprintf only for what is
// out of the range of whole ten-thousandths.
std::string number(double value) {
    const double scaled = value * 10000.0;
    if (!(std::abs(scaled) < 9.0e15)) {
        char buffer[48];
        std::snprintf(buffer, sizeof buffer, "%.4f", value);
        std::string text = buffer;
        text.erase(text.find_last_not_of('0') + 1);
        if (!text.empty() && text.back() == '.') text.pop_back();
        return text == "-0" ? "0" : text;
    }
    long long units = std::llround(scaled);
    if (units == 0) return "0";
    char buffer[32];
    char* end = buffer + sizeof buffer;
    char* at = end;
    const bool negative = units < 0;
    unsigned long long magnitude = negative ? static_cast<unsigned long long>(-units) : static_cast<unsigned long long>(units);
    int fraction = static_cast<int>(magnitude % 10000);
    unsigned long long whole = magnitude / 10000;
    if (fraction != 0) {
        int digits = 4;
        while (fraction % 10 == 0) fraction /= 10, --digits;
        for (int i = 0; i < digits; ++i) *--at = static_cast<char>('0' + fraction % 10), fraction /= 10;
        *--at = '.';
    }
    do {
        *--at = static_cast<char>('0' + whole % 10);
        whole /= 10;
    } while (whole != 0);
    if (negative) *--at = '-';
    return std::string(at, end);
}

// The texts of a picture written with a stroke lettering: each <text> becomes the strokes of a round
// pen, as KiCad draws its texts. Size, anchor, colour, weight and turn are those of the text or of the
// groups around it. The picture is ours, so a plain reading of its tags is enough.
std::string strokedTexts(const std::string& svg, core::StrokeFace face) {
    const auto attributes = [](const std::string& tag) {
        std::map<std::string, std::string> found;
        for (std::size_t i = 0; i < tag.size();) {
            const std::size_t eq = tag.find("=\"", i);
            if (eq == std::string::npos) break;
            std::size_t start = eq;
            while (start > 0 && (std::isalnum(static_cast<unsigned char>(tag[start - 1])) || tag[start - 1] == '-' || tag[start - 1] == ':')) --start;
            const std::size_t end = tag.find('"', eq + 2);
            if (end == std::string::npos) break;
            found[tag.substr(start, eq - start)] = tag.substr(eq + 2, end - eq - 2);
            i = end + 1;
        }
        return found;
    };
    const auto unescape = [](const std::string& text) {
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
            const std::string name = text.substr(i + 1, end - i - 1);
            if (name == "amp") out += '&';
            else if (name == "lt") out += '<';
            else if (name == "gt") out += '>';
            else if (name == "quot") out += '"';
            else if (name == "apos") out += '\'';
            else if (!name.empty() && name[0] == '#') {
                const unsigned long code = name.size() > 1 && (name[1] == 'x' || name[1] == 'X') ? std::strtoul(name.c_str() + 2, nullptr, 16)
                                                                                             : std::strtoul(name.c_str() + 1, nullptr, 10);
                // Back to UTF-8.
                if (code < 0x80) out += static_cast<char>(code);
                else if (code < 0x800) out += static_cast<char>(0xC0 | (code >> 6)), out += static_cast<char>(0x80 | (code & 0x3F));
                else if (code < 0x10000)
                    out += static_cast<char>(0xE0 | (code >> 12)), out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)), out += static_cast<char>(0x80 | (code & 0x3F));
                else
                    out += static_cast<char>(0xF0 | (code >> 18)), out += static_cast<char>(0x80 | ((code >> 12) & 0x3F)),
                        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)), out += static_cast<char>(0x80 | (code & 0x3F));
            } else {
                out += text.substr(i, end - i + 1);
            }
            i = end;
        }
        return out;
    };
    const double cap = core::capHeightEm(face);
    // The pen: as the lettering was drawn, and a heavier one for bold texts.
    const double pen = face == core::StrokeFace::Osifont ? core::penEm(face) : cap / 8;
    const double boldPen = pen * 1.55;
    std::string out;
    out.reserve(svg.size() * 2);
    std::vector<std::map<std::string, std::string>> open;  // the elements around: their attributes
    const auto inherited = [&](const std::map<std::string, std::string>& own, const std::string& name, const std::string& otherwise) {
        if (const auto found = own.find(name); found != own.end()) return found->second;
        for (auto it = open.rbegin(); it != open.rend(); ++it) {
            if (const auto found = it->find(name); found != it->end()) return found->second;
        }
        return otherwise;
    };
    std::size_t i = 0;
    while (i < svg.size()) {
        const std::size_t lt = svg.find('<', i);
        if (lt == std::string::npos) {
            out.append(svg, i, std::string::npos);
            break;
        }
        out.append(svg, i, lt - i);
        const std::size_t gt = svg.find('>', lt);
        if (gt == std::string::npos) {
            out.append(svg, lt, std::string::npos);
            break;
        }
        const std::string tag = svg.substr(lt, gt - lt + 1);
        i = gt + 1;
        if (tag.rfind("<?", 0) == 0 || tag.rfind("<!", 0) == 0) {
            out += tag;
            continue;
        }
        if (tag.rfind("</", 0) == 0) {
            if (!open.empty()) open.pop_back();
            out += tag;
            continue;
        }
        const bool closed = tag.size() >= 2 && tag[tag.size() - 2] == '/';
        const bool text = tag.rfind("<text", 0) == 0 && (tag.size() > 5 && (tag[5] == ' ' || tag[5] == '>'));
        if (!text) {
            if (!closed) open.push_back(attributes(tag));
            out += tag;
            continue;
        }
        const std::size_t end = svg.find("</text>", i);
        if (end == std::string::npos) {
            out += tag;
            continue;
        }
        const std::string raw = svg.substr(i, end - i);
        const std::string content = unescape(raw);
        i = end + 7;
        const std::map<std::string, std::string> own = attributes(tag);
        // Signs the strokes do not have (Chinese, Japanese, Korean: from U+2E80 on) stay letters, for a font of the machine.
        if (std::any_of(content.begin(), content.end(), [](char c) { return static_cast<unsigned char>(c) >= 0xE3; })) {
            out += tag.substr(0, tag.size() - 1) + " font-family=\"sans-serif\">" + raw + "</text>";
            continue;
        }
        const double size = std::atof(inherited(own, "font-size", "16").c_str());
        const double x = std::atof(inherited(own, "x", "0").c_str()), y = std::atof(inherited(own, "y", "0").c_str());
        const std::string anchor = inherited(own, "text-anchor", "start");
        const std::string baseline = inherited(own, "dominant-baseline", "auto");
        const std::string weight = inherited(own, "font-weight", "normal");
        const bool bold = weight == "bold" || std::atoi(weight.c_str()) >= 600;
        const double lean = inherited(own, "font-style", "normal") == "italic" ? 0.2 : 0;   // slanted: the higher the farther right
        const core::EmText em = core::emText(content, face);
        if (em.runs.empty()) continue;
        // From the advance of the text: as a font would place it.
        const double width = em.width * size;
        const double left = anchor == "middle" ? x - width / 2 : anchor == "end" ? x - width : x;
        const double base = baseline == "central" || baseline == "middle" ? y + cap * size / 2 : y;
        std::string path;
        for (const auto& run : em.runs) {
            for (std::size_t k = 0; k < run.size(); ++k) {
                path += k == 0 ? 'M' : 'L';
                path += number(left + (run[k].first + lean * run[k].second) * size);
                path += ' ';
                path += number(base - run[k].second * size);
            }
        }
        out += "<path";
        if (const auto found = own.find("class"); found != own.end()) out += " class=\"" + found->second + "\"";
        if (const auto found = own.find("transform"); found != own.end()) out += " transform=\"" + found->second + "\"";
        out += " fill=\"none\" stroke=\"" + inherited(own, "fill", "#000000") + "\" stroke-width=\"" + number((bold ? boldPen : pen) * size) +
               "\" stroke-linecap=\"round\" stroke-linejoin=\"round\" stroke-dasharray=\"none\" d=\"" + path + "\">";
        // The words stay in the picture as its title: to be found, read aloud and copied.
        out += "<title>" + raw + "</title></path>";
    }
    return out;
}

// The picture as asked for: its texts as strokes when the font is a stroke lettering.
std::string finished(std::string svg, const DrawingStyle& style) {
    core::StrokeFace face;
    return core::strokeFaceNamed(style.font, face) ? strokedTexts(svg, face) : svg;
}

std::string xml(const std::string& text) {
    std::string out;
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c;
        }
    }
    return out;
}

std::string csv(const std::string& text) {
    if (text.find_first_of(",\"\n") == std::string::npos) {
        return text;
    }
    std::string out = "\"";
    for (char c : text) {
        out += c;
        if (c == '"') {
            out += '"';
        }
    }
    return out + "\"";
}

// "R12" sorts after "R2".
std::pair<std::string, long> splitReference(const std::string& reference) {
    std::size_t digits = reference.size();
    while (digits > 0 && std::isdigit(static_cast<unsigned char>(reference[digits - 1]))) {
        --digits;
    }
    return {reference.substr(0, digits), digits < reference.size() ? std::atol(reference.c_str() + digits) : 0};
}

std::string field(const Footprint& footprint, const std::string& key) {
    const auto it = footprint.fields.find(key);
    return it == footprint.fields.end() ? std::string() : it->second;
}

}  // namespace

std::string renderSvg(const Board& board, const SvgOptions& options) {
    const std::vector<CopperItem> copper = collectCopper(board);
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    const auto include = [&](Vec2 lo, Vec2 hi) {
        minX = std::min(minX, lo.x);
        minY = std::min(minY, lo.y);
        maxX = std::max(maxX, hi.x);
        maxY = std::max(maxY, hi.y);
    };
    for (Point p : board.outline) include(toVec(p), toVec(p));
    for (const CopperItem& item : copper) include(item.shape.min(), item.shape.max());
    const std::vector<PlacedGraphic> drawings = options.graphics ? placedGraphics(board) : std::vector<PlacedGraphic>{};
    for (const PlacedGraphic& placed : drawings) {
        const double grow = static_cast<double>(placed.graphic->radius);
        for (Point p : placed.points) include({toVec(p).x - grow, toVec(p).y - grow}, {toVec(p).x + grow, toVec(p).y + grow});
    }
    if (minX > maxX) {
        minX = minY = 0;
        maxX = maxY = 10e6;
    }
    const double margin = 1e6;
    minX -= margin; minY -= margin; maxX += margin; maxY += margin;

    // Board coordinates are millimetres with Y up; SVG has Y down.
    const auto X = [&](double x) { return number((x - minX) / 1e6); };
    const auto Y = [&](double y) { return number((maxY - y) / 1e6); };
    const double width = (maxX - minX) / 1e6;
    const double height = (maxY - minY) / 1e6;

    std::ostringstream svg;
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << number(width * options.pixelsPerMm)
        << "\" height=\"" << number(height * options.pixelsPerMm) << "\" viewBox=\"0 0 " << number(width) << ' '
        << number(height) << "\">\n";
    const DrawingStyle& style = options.style;
    svg << "<rect width=\"100%\" height=\"100%\" fill=\"" << style.canvas << "\"/>\n";

    if (board.outline.size() >= 3) {
        svg << "<polygon fill=\"" << style.board << "\" stroke=\"" << style.outline << "\" stroke-width=\"0.1\" points=\"";
        for (Point p : board.outline) svg << X(static_cast<double>(p.x)) << ',' << Y(static_cast<double>(p.y)) << ' ';
        svg << "\"/>\n";
    }
    // Where the board is cut through, the canvas shows.
    for (const std::vector<Point>& cutout : board.cutouts) {
        svg << "<polygon class=\"cutout\" fill=\"" << style.canvas << "\" stroke=\"" << style.outline << "\" stroke-width=\"0.1\" points=\"";
        for (Point p : cutout) svg << X(static_cast<double>(p.x)) << ',' << Y(static_cast<double>(p.y)) << ' ';
        svg << "\"/>\n";
    }

    // Back layer first, so the front is drawn on top.
    for (int layer = board.copperLayers - 1; layer >= 0; --layer) {
        svg << "<g id=\"" << board.layerName(layer) << "\" fill=\"" << style.layer(layer, board.copperLayers)
            << "\" stroke=\"" << style.layer(layer, board.copperLayers) << "\" opacity=\"0.85\">\n";
        // Poured copper first and fainter, so pads and tracks stand out on it.
        svg << "<g opacity=\"0.45\" fill=\"none\" stroke-linecap=\"round\">\n";
        for (const CopperItem& item : copper) {
            if (item.kind == CopperItem::Kind::Zone && item.layer == layer) {
                const Shape& s = item.shape;
                svg << "<line stroke-width=\"" << number(2 * s.r / 1e6) << "\" x1=\"" << X(s.a.x) << "\" y1=\""
                    << Y(s.a.y) << "\" x2=\"" << X(s.b.x) << "\" y2=\"" << Y(s.b.y) << "\"/>\n";
            }
        }
        svg << "</g>\n";
        for (const CopperItem& item : copper) {
            if (item.kind == CopperItem::Kind::Via || item.kind == CopperItem::Kind::Zone || item.layer != layer) {
                continue;  // through-hole pads and vias are drawn after the layers
            }
            const Shape& s = item.shape;
            if (s.kind == Shape::Kind::Polygon) {
                svg << "<polygon stroke=\"none\" points=\"";
                for (Vec2 p : s.points) svg << X(p.x) << "," << Y(p.y) << " ";
                svg << "\"/>\n";
            } else if (s.kind == Shape::Kind::Rect) {
                svg << "<rect stroke=\"none\" x=\"" << X(s.a.x) << "\" y=\"" << Y(s.b.y) << "\" width=\""
                    << number((s.b.x - s.a.x) / 1e6) << "\" height=\"" << number((s.b.y - s.a.y) / 1e6) << "\" rx=\"" << number(s.r / 1e6) << "\"/>\n";
            } else {
                svg << "<line fill=\"none\" stroke-linecap=\"round\" stroke-width=\"" << number(2 * s.r / 1e6)
                    << "\" x1=\"" << X(s.a.x) << "\" y1=\"" << Y(s.a.y) << "\" x2=\"" << X(s.b.x) << "\" y2=\""
                    << Y(s.b.y) << "\"/>\n";
            }
        }
        svg << "</g>\n";
    }

    // Copper on every layer: through-hole pads and vias, with their holes.
    svg << "<g id=\"through\">\n";
    for (const CopperItem& item : copper) {
        if (item.layer >= 0) {
            continue;
        }
        const Shape& s = item.shape;
        const std::string& colour = item.kind == CopperItem::Kind::Via ? style.via : style.throughPad;
        double drill = 0;
        Vec2 centre = {(s.min().x + s.max().x) / 2, (s.min().y + s.max().y) / 2};
        Vec2 slotA = centre, slotB = centre;
        if (item.kind == CopperItem::Kind::Via) {
            drill = static_cast<double>(board.vias[item.index].drill);
        } else {
            const Footprint& footprint = board.footprints[item.index];
            const PadHole hole = padHole(footprint, footprint.pads[item.padIndex]);
            drill = static_cast<double>(hole.width);
            slotA = toVec(hole.a);
            slotB = toVec(hole.b);
        }
        if (s.kind == Shape::Kind::Polygon) {
            svg << "<polygon fill=\"" << colour << "\" points=\"";
            for (Vec2 p : s.points) svg << X(p.x) << "," << Y(p.y) << " ";
            svg << "\"/>\n";
        } else if (s.kind == Shape::Kind::Rect) {
            svg << "<rect fill=\"" << colour << "\" x=\"" << X(s.a.x) << "\" y=\"" << Y(s.b.y) << "\" width=\""
                << number((s.b.x - s.a.x) / 1e6) << "\" height=\"" << number((s.b.y - s.a.y) / 1e6) << "\" rx=\"" << number(s.r / 1e6) << "\"/>\n";
        } else {
            svg << "<line stroke=\"" << colour << "\" stroke-linecap=\"round\" stroke-width=\"" << number(2 * s.r / 1e6)
                << "\" x1=\"" << X(s.a.x) << "\" y1=\"" << Y(s.a.y) << "\" x2=\"" << X(s.b.x) << "\" y2=\"" << Y(s.b.y)
                << "\"/>\n";
        }
        if (drill > 0 && (slotA.x != slotB.x || slotA.y != slotB.y)) {
            svg << "<line stroke=\"" << style.canvas << "\" stroke-linecap=\"round\" stroke-width=\"" << number(drill / 1e6) << "\" x1=\""
                << X(slotA.x) << "\" y1=\"" << Y(slotA.y) << "\" x2=\"" << X(slotB.x) << "\" y2=\"" << Y(slotB.y) << "\"/>\n";
        } else if (drill > 0) {
            svg << "<circle fill=\"" << style.canvas << "\" cx=\"" << X(centre.x) << "\" cy=\"" << Y(centre.y) << "\" r=\""
                << number(drill / 2e6) << "\"/>\n";
        }
    }
    svg << "</g>\n";

    if (options.graphics && !drawings.empty()) {
        // From the least to the most important: fabrication, courtyard, the rest, silkscreen.
        const auto colourOf = [&](const PlacedGraphic& placed) -> const std::string& {
            switch (placed.graphic->layer) {
                case DrawLayer::Silkscreen: return placed.back ? style.silkBack : style.silk;
                case DrawLayer::Fabrication: return style.fab;
                case DrawLayer::Courtyard: return style.courtyard;
                default: return style.drawing;
            }
        };
        const auto rank = [](DrawLayer layer) {
            return layer == DrawLayer::Silkscreen ? 3 : layer == DrawLayer::Courtyard ? 1 : layer == DrawLayer::Fabrication ? 0 : 2;
        };
        svg << "<g id=\"drawings\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n";
        for (int pass = 0; pass < 4; ++pass) {
            for (const PlacedGraphic& placed : drawings) {
                const FootprintGraphic& g = *placed.graphic;
                if (rank(g.layer) != pass || g.layer == DrawLayer::Paste || g.layer == DrawLayer::Mask) continue;
                const std::string& colour = colourOf(placed);
                const std::string layer = drawLayerName(g.layer, placed.back);
                const double width = std::max(static_cast<double>(g.width), 50'000.0) / 1e6;
                const std::string opacity = placed.back ? " opacity=\"0.6\"" : "";
                if (g.kind == FootprintGraphic::Kind::Line) {
                    svg << "<line class=\"" << layer << "\" stroke=\"" << colour << "\" stroke-width=\"" << number(width) << "\"" << opacity
                        << " x1=\"" << X(toVec(placed.points[0]).x) << "\" y1=\"" << Y(toVec(placed.points[0]).y) << "\" x2=\""
                        << X(toVec(placed.points[1]).x) << "\" y2=\"" << Y(toVec(placed.points[1]).y) << "\"/>\n";
                } else if (g.kind == FootprintGraphic::Kind::Arc) {
                    svg << "<polyline class=\"" << layer << "\" stroke=\"" << colour << "\" stroke-width=\"" << number(width) << "\"" << opacity << " points=\"";
                    for (Point p : placed.points) svg << X(toVec(p).x) << "," << Y(toVec(p).y) << " ";
                    svg << "\"/>\n";
                } else if (g.kind == FootprintGraphic::Kind::Circle) {
                    svg << "<circle class=\"" << layer << "\" " << (g.filled ? "fill" : "stroke") << "=\"" << colour << "\" stroke-width=\""
                        << number(width) << "\"" << opacity << " cx=\"" << X(toVec(placed.points[0]).x) << "\" cy=\""
                        << Y(toVec(placed.points[0]).y) << "\" r=\"" << number(static_cast<double>(g.radius) / 1e6) << "\"/>\n";
                } else if (g.kind == FootprintGraphic::Kind::Polygon) {
                    svg << "<polygon class=\"" << layer << "\" " << (g.filled ? "fill" : "stroke") << "=\"" << colour << "\" stroke-width=\""
                        << number(width) << "\"" << opacity << " points=\"";
                    for (Point p : placed.points) svg << X(toVec(p).x) << "," << Y(toVec(p).y) << " ";
                    svg << "\"/>\n";
                } else if (!placed.text.empty()) {
                    const std::string x = X(toVec(placed.points[0]).x), y = Y(toVec(placed.points[0]).y);
                    svg << "<text class=\"" << layer << "\" fill=\"" << colour << "\" stroke=\"none\" font-family=\"" << style.fontFamily()
                        << "\" font-size=\"" << number(static_cast<double>(g.size) / 1e6) << "\" text-anchor=\"middle\" dominant-baseline=\"central\""
                        << opacity << " x=\"" << x << "\" y=\"" << y << "\"";
                    if (placed.rotation != 0) svg << " transform=\"rotate(" << number(-placed.rotation) << " " << x << " " << y << ")\"";
                    svg << ">" << xml(placed.text) << "</text>\n";
                }
            }
        }
        svg << "</g>\n";
    }

    if (options.airwires) {
        svg << "<g id=\"airwires\" stroke=\"" << style.airwire << "\" stroke-width=\"0.06\" stroke-dasharray=\"0.3 0.2\">\n";
        for (const Airwire& wire : findAirwires(board)) {
            svg << "<line x1=\"" << X(static_cast<double>(wire.from.x)) << "\" y1=\"" << Y(static_cast<double>(wire.from.y))
                << "\" x2=\"" << X(static_cast<double>(wire.to.x)) << "\" y2=\"" << Y(static_cast<double>(wire.to.y))
                << "\"/>\n";
        }
        svg << "</g>\n";
    }

    if (options.references) {
        svg << "<g id=\"references\" fill=\"" << style.boardText << "\" font-family=\"" << style.fontFamily()
            << "\" font-size=\"0.9\" text-anchor=\"middle\">\n";
        for (const Footprint& footprint : board.footprints) {
            if (options.graphics && hasSilkReference(footprint)) {
                continue;  // the footprint writes its reference itself
            }
            double top = -1e300;
            for (const Pad& pad : footprint.pads) {
                top = std::max(top, padShape(footprint, pad).max().y);
            }
            if (footprint.pads.empty()) {
                top = static_cast<double>(footprint.position.y);
            }
            svg << "<text x=\"" << X(static_cast<double>(footprint.position.x)) << "\" y=\"" << Y(top + 0.4e6) << "\">"
                << xml(footprint.reference) << "</text>\n";
        }
        svg << "</g>\n";
    }
    // Areas kept free of copper, as dashed frames.
    for (const Keepout& keepout : board.keepouts) {
        if (keepout.outline.size() < 3) continue;
        svg << "<polygon fill=\"#e5484d\" fill-opacity=\"0.12\" stroke=\"#e5484d\" stroke-width=\"0.1\" stroke-dasharray=\"0.5 0.3\" points=\"";
        for (Point p : keepout.outline) svg << X(static_cast<double>(p.x)) << ',' << Y(static_cast<double>(p.y)) << ' ';
        svg << "\"/>\n";
    }
    svg << "</svg>\n";
    return finished(svg.str(), style);
}

SchematicFrame schematicFrame(const Schematic& schematic) {
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    const auto include = [&](Point p) {
        minX = std::min(minX, static_cast<double>(p.x));
        minY = std::min(minY, static_cast<double>(p.y));
        maxX = std::max(maxX, static_cast<double>(p.x));
        maxY = std::max(maxY, static_cast<double>(p.y));
    };
    for (const SchSymbol& symbol : schematic.symbols) {
        include(symbol.position);
        for (const SymbolPin& pin : symbol.symbol.pins) include(pinPosition(symbol, pin));
        for (const SymbolGraphic& graphic : symbol.symbol.graphics) {
            for (Point corner : graphicCorners(graphic)) include(symbolPoint(symbol, corner));
            if (graphic.kind == SymbolGraphic::Kind::Arc) include(symbolPoint(symbol, arcMiddle(graphic.a, graphic.b, graphic.radius)));
        }
    }
    for (const SchWire& wire : schematic.wires) {
        include(wire.a);
        include(wire.b);
    }
    for (const SchLabel& label : schematic.labels) {
        const LabelLayout layout = labelLayout(schematic, label, 1'500'000);
        include(layout.low);
        include(layout.high);
    }
    for (const SchImage& image : schematic.images) {
        include(image.at);
        include({image.at.x + image.width, image.at.y + image.height});
    }
    for (const SchTable& table : schematic.tables) {
        include(table.room().first);
        include(table.room().second);
    }
    for (const SymbolGraphic& drawing : schematic.drawings) {
        if (drawing.kind == SymbolGraphic::Kind::Arc) include(arcMiddle(drawing.a, drawing.b, drawing.radius));
        if (drawing.kind == SymbolGraphic::Kind::Circle) {
            include({drawing.a.x - drawing.radius, drawing.a.y - drawing.radius});
            include({drawing.a.x + drawing.radius, drawing.a.y + drawing.radius});
        } else {
            for (Point corner : graphicCorners(drawing)) include(corner);
        }
    }
    for (const SchText& text : schematic.texts) {
        const auto [low, high] = core::noteRoom(text);
        include(low);
        include(high);
    }
    for (Point at : schematic.noConnects) include(at);
    for (const SchSheetBox& box : schematic.boxes) {
        include(box.position);
        include({box.position.x + box.width, box.position.y + box.height + 3'000'000});  // and its name above
    }
    if (minX > maxX) {
        minX = minY = 0;
        maxX = maxY = 50e6;
    }
    // A sheet of a fixed size lies where it was put.
    const auto [paperWidth, paperHeight] = sheetSize(schematic.sheet);
    if (paperWidth > 0) {
        const double x = static_cast<double>(schematic.sheet.origin.x), y = static_cast<double>(schematic.sheet.origin.y);
        return {x, y, x + paperWidth * 1e6, y + paperHeight * 1e6};
    }
    // Else it grows with the drawing: room for the border, and below for the title block.
    const FrameTemplate& frame = schematic.frame;
    const double border = (frame.margin + frame.gap) * 1e6;
    const double margin = 7e6 + border;
    minX -= margin; minY -= margin + (frame.blockHeight > 0 ? frame.blockHeight * 1e6 + 2e6 : 0); maxX += margin; maxY += margin;
    // A sheet is never narrower than its title block.
    const double least = std::max(60e6, frame.blockWidth * 1e6 + 14e6 + 2 * border);
    if (maxX - minX < least) {
        const double grow = (least - (maxX - minX)) / 2;
        minX -= grow; maxX += grow;
    }
    return {minX, minY, maxX, maxY};
}

bool drawingFitsSheet(const Schematic& schematic) {
    if (sheetSize(schematic.sheet).first <= 0) {
        return true;
    }
    Schematic drawing = schematic;
    drawing.sheet.paper = "auto";
    drawing.frame = builtinFrame("None");
    const SchematicFrame need = schematicFrame(drawing), have = schematicFrame(schematic);
    // The drawing with its margin, less the room an empty frame takes.
    const double slack = 7e6;
    return need.minX + slack >= have.minX && need.maxX - slack <= have.maxX && need.minY + slack >= have.minY && need.maxY - slack <= have.maxY;
}

void centreSheet(Schematic& schematic) {
    const auto [paperWidth, paperHeight] = sheetSize(schematic.sheet);
    if (paperWidth <= 0) {
        return;
    }
    // Where the drawing is now, without the room the frame takes below it.
    Schematic drawing = schematic;
    drawing.sheet.paper = "auto";
    drawing.frame = builtinFrame("None");
    const SchematicFrame bounds = schematicFrame(drawing);
    const auto snap = [](double value) {
        return toCoord(value / static_cast<double>(kSchematicGrid)) * kSchematicGrid;
    };
    const double inner = schematic.frame.margin + schematic.frame.gap;
    // The drawing is centred in the room above the title block.
    const double roomBottom = inner + (schematic.frame.blockHeight > 0 ? schematic.frame.blockHeight + 2 : 0);
    schematic.sheet.origin = {snap((bounds.minX + bounds.maxX) / 2 - paperWidth * 1e6 / 2),
                              snap((bounds.minY + bounds.maxY) / 2 - (paperHeight + roomBottom - inner) * 1e6 / 2)};
}

namespace {

// Tint of a symbol body by the kind of part its reference names.
// The attributes of a line that is drawn otherwise than the ones around it; `usual` is their width in mm.
std::string lookOf(Coord width, const std::string& colour, SymbolGraphic::Stroke stroke, double usual) {
    std::string look;
    const double pen = width > 0 ? static_cast<double>(width) / 1e6 : usual;
    if (width > 0) look += " stroke-width=\"" + number(pen) + "\"";
    if (!colour.empty()) look += " stroke=\"" + xml(colour) + "\"";
    if (stroke == SymbolGraphic::Stroke::Dashed) look += " stroke-dasharray=\"" + number(std::max(1.0, 5 * pen)) + " " + number(std::max(0.8, 4 * pen)) + "\"";
    if (stroke == SymbolGraphic::Stroke::Dotted) look += " stroke-dasharray=\"0.02 " + number(std::max(0.6, 2.5 * pen)) + "\"";
    return look;
}

std::string bodyTint(const SchSymbol& symbol, const DrawingStyle& style) {
    if (!style.tintByKind) {
        return style.symbolFill;
    }
    std::string prefix;
    for (char c : symbol.reference) {
        if (!std::isalpha(static_cast<unsigned char>(c))) break;
        prefix += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    if (prefix == "R" || prefix == "C" || prefix == "L" || prefix == "FB" || prefix == "F") return "#fde8c2";  // passives: amber
    if (prefix == "D" || prefix == "LED") return "#ffd6cf";                                                    // diodes: red
    if (prefix == "Q" || prefix == "T") return "#e6dcff";                                                      // transistors: violet
    if (prefix == "J" || prefix == "P" || prefix == "X" || prefix == "CN" || prefix == "TP") return "#d3f2dc";  // connectors: green
    if (prefix == "SW" || prefix == "S" || prefix == "K" || prefix == "Y") return "#fff3a8";                    // switches, crystals: yellow
    return style.symbolFill;                                                                                   // chips: blue
}

}  // namespace

SchematicFrame titleBlockArea(const Schematic& schematic) {
    const FrameTemplate& frame = schematic.frame;
    if (frame.blockWidth <= 0 || frame.blockHeight <= 0) return {};
    const SchematicFrame sheet = schematicFrame(schematic);
    const double inner = (frame.margin + frame.gap) * 1e6;
    // As the picture draws it: in the lower right corner, against the inner border.
    return {sheet.maxX - inner - frame.blockWidth * 1e6, sheet.minY + inner, sheet.maxX - inner, sheet.minY + inner + frame.blockHeight * 1e6};
}

bool onSheetFrame(const Schematic& schematic, Point point, Coord slack) {
    const double x = static_cast<double>(point.x), y = static_cast<double>(point.y), s = static_cast<double>(slack);
    const SchematicFrame block = titleBlockArea(schematic);
    if (block.maxX > block.minX && x >= block.minX - s && x <= block.maxX + s && y >= block.minY - s && y <= block.maxY + s) return true;
    const SchematicFrame sheet = schematicFrame(schematic);
    const double inner = (schematic.frame.margin + schematic.frame.gap) * 1e6 + s;
    const bool onPaper = x >= sheet.minX && x <= sheet.maxX && y >= sheet.minY && y <= sheet.maxY;
    const bool inside = x > sheet.minX + inner && x < sheet.maxX - inner && y > sheet.minY + inner && y < sheet.maxY - inner;
    return onPaper && !inside;
}

std::string renderSchematicSvg(const Schematic& schematic, const DrawingStyle& style, const std::string& title, int sheetNumber, int sheetCount,
                               const std::map<std::string, std::vector<int>>* globalSheets) {
    const SchematicFrame frame = schematicFrame(schematic);
    const double minX = frame.minX, minY = frame.minY, maxX = frame.maxX, maxY = frame.maxY;
    const auto X = [&](Coord x) { return number((static_cast<double>(x) - minX) / 1e6); };
    const auto Y = [&](Coord y) { return number((maxY - static_cast<double>(y)) / 1e6); };
    // An arc from a to b through m, as the path of a true arc.
    const auto arcPath = [&](Point a, Point m, Point b) {
        const double length = std::hypot(static_cast<double>(b.x - a.x), static_cast<double>(b.y - a.y));
        const Coord bow = arcBow(a, b, m);
        const double height = std::abs(static_cast<double>(bow));
        if (length <= 0 || height <= 0) {
            return "M" + X(a.x) + " " + Y(a.y) + " L" + X(b.x) + " " + Y(b.y);
        }
        const std::string radius = number((length * length / 4 + height * height) / (2 * height) / 1e6);
        return "M" + X(a.x) + " " + Y(a.y) + " A" + radius + " " + radius + " 0 " + (height > length / 2 ? "1 " : "0 ") + (bow > 0 ? "1 " : "0 ") +
               X(b.x) + " " + Y(b.y);
    };
    const double width = (maxX - minX) / 1e6;
    const double height = (maxY - minY) / 1e6;

    std::ostringstream svg;
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"" << number(width * 8) << "\" height=\"" << number(height * 8)
        << "\" viewBox=\"0 0 " << number(width) << ' ' << number(height) << "\" font-family=\"" << style.fontFamily() << "\">\n"
        << "<rect width=\"100%\" height=\"100%\" fill=\"" << style.paper << "\"/>\n";

    // The sheet: its border, zones, and the title block in the lower right corner.
    const FrameTemplate& sheet = schematic.frame;
    const double outer = sheet.margin, inner = sheet.margin + sheet.gap;
    svg << "<g id=\"sheet\" fill=\"none\" stroke=\"" << style.frame << "\">\n"
        << "<rect x=\"" << number(outer) << "\" y=\"" << number(outer) << "\" width=\"" << number(width - 2 * outer) << "\" height=\""
        << number(height - 2 * outer) << "\" stroke-width=\"0.5\"/>\n";
    if (sheet.gap > 0) {
        svg << "<rect x=\"" << number(inner) << "\" y=\"" << number(inner) << "\" width=\"" << number(width - 2 * inner) << "\" height=\""
            << number(height - 2 * inner) << "\" stroke-width=\"0.15\"/>\n";
    }
    std::ostringstream zoneNames;
    if (sheet.zones && sheet.gap >= 2) {
        // Numbers along the top and bottom, letters down the sides, as on drawings.
        const double innerWidth = width - 2 * inner, innerHeight = height - 2 * inner;
        const int columns = std::max(1, static_cast<int>(std::lround(innerWidth / sheet.zoneSize)));
        const int rows = std::max(1, static_cast<int>(std::lround(innerHeight / sheet.zoneSize)));
        // The capitals as tall as KiCad writes them (1.3 mm in its 2 mm gap): the font size is the em, of
        // which a capital takes about two thirds.
        const double capital = std::min(3.0, sheet.gap * 0.65);
        const double letter = capital / 0.66;
        for (int i = 0; i < columns; ++i) {
            const double x = inner + innerWidth * i / columns;
            if (i > 0) {
                svg << "<line x1=\"" << number(x) << "\" y1=\"" << number(outer) << "\" x2=\"" << number(x) << "\" y2=\"" << number(inner) << "\" stroke-width=\"0.15\"/>\n"
                    << "<line x1=\"" << number(x) << "\" y1=\"" << number(height - inner) << "\" x2=\"" << number(x) << "\" y2=\"" << number(height - outer) << "\" stroke-width=\"0.15\"/>\n";
            }
            const double middle = x + innerWidth / columns / 2;
            for (double y : {outer + sheet.gap / 2 + capital / 2, height - outer - sheet.gap / 2 + capital / 2}) {
                zoneNames << "<text x=\"" << number(middle) << "\" y=\"" << number(y) << "\" font-size=\"" << number(letter) << "\" text-anchor=\"middle\">" << i + 1 << "</text>\n";
            }
        }
        for (int i = 0; i < rows; ++i) {
            const double y = inner + innerHeight * i / rows;
            if (i > 0) {
                svg << "<line x1=\"" << number(outer) << "\" y1=\"" << number(y) << "\" x2=\"" << number(inner) << "\" y2=\"" << number(y) << "\" stroke-width=\"0.15\"/>\n"
                    << "<line x1=\"" << number(width - inner) << "\" y1=\"" << number(y) << "\" x2=\"" << number(width - outer) << "\" y2=\"" << number(y) << "\" stroke-width=\"0.15\"/>\n";
            }
            const double middle = y + innerHeight / rows / 2 + capital / 2;
            const char name = static_cast<char>('A' + i % 26);
            for (double x : {outer + sheet.gap / 2, width - outer - sheet.gap / 2}) {
                zoneNames << "<text x=\"" << number(x) << "\" y=\"" << number(middle) << "\" font-size=\"" << number(letter) << "\" text-anchor=\"middle\">" << name << "</text>\n";
            }
        }
    }
    const double blockX = width - inner - sheet.blockWidth, blockY = height - inner - sheet.blockHeight;
    if (sheet.blockWidth > 0 && sheet.blockHeight > 0) {
        svg << "<rect x=\"" << number(blockX) << "\" y=\"" << number(blockY) << "\" width=\"" << number(sheet.blockWidth) << "\" height=\""
            << number(sheet.blockHeight) << "\" stroke-width=\"0.3\" fill=\"" << style.paper << "\"/>\n";
        for (const FrameLine& line : sheet.lines) {
            svg << "<line x1=\"" << number(blockX + line.x1) << "\" y1=\"" << number(blockY + line.y1) << "\" x2=\"" << number(blockX + line.x2)
                << "\" y2=\"" << number(blockY + line.y2) << "\" stroke-width=\"" << number(line.width) << "\"/>\n";
        }
    }
    svg << "</g>\n"
        << "<g id=\"title\" fill=\"" << style.frame << "\">\n"
        << zoneNames.str();
    if (sheet.blockWidth > 0 && sheet.blockHeight > 0) {
        for (const FrameImage& image : sheet.images) {
            if (image.data.empty()) continue;
            svg << "<image x=\"" << number(blockX + image.x) << "\" y=\"" << number(blockY + image.y) << "\" width=\"" << number(image.width)
                << "\" height=\"" << number(image.height) << "\" preserveAspectRatio=\"xMidYMid meet\" xlink:href=\"data:image/"
                << (image.type == "svg" ? "svg+xml" : image.type) << ";base64," << image.data << "\"/>\n";
        }
        for (const FrameText& text : sheet.texts) {
            const std::string written = frameText(text.text, schematic.sheet, title, sheetNumber, sheetCount);
            if (written.empty()) {
                continue;
            }
            svg << "<text x=\"" << number(blockX + text.x) << "\" y=\"" << number(blockY + text.y) << "\" font-size=\"" << number(text.size) << "\""
                << (text.bold ? " font-weight=\"bold\"" : "") << (text.accent ? " fill=\"" + style.pin + "\"" : std::string()) << ">"
                << xml(written) << "</text>\n";
        }
    }
    svg << "</g>\n";

    // The sheets inside this one: a box with its name above and its pins named inside.
    if (!schematic.boxes.empty()) {
        svg << "<g id=\"sheets\" stroke=\"" << DrawingStyle::orElse(style.sheet, style.symbol) << "\" stroke-width=\"0.35\" fill=\"" << style.symbolFill << "\" font-size=\"1.6\">\n";
        for (const SchSheetBox& box : schematic.boxes) {
            svg << "<rect stroke-linejoin=\"miter\" x=\"" << X(box.position.x) << "\" y=\"" << Y(box.position.y + box.height) << "\" width=\"" << number(toMm(box.width))
                << "\" height=\"" << number(toMm(box.height)) << "\"/>\n"
                << "<text stroke=\"none\" fill=\"" << style.text << "\" font-size=\"2.2\" font-weight=\"bold\" x=\"" << X(box.position.x) << "\" y=\""
                << Y(box.position.y + box.height + 800'000) << "\">" << xml(box.name) << "</text>\n";
            for (const SheetPin& pin : box.pins) {
                // A sign of its shape on the edge, pointing into the box for an input, and the name inside after it.
                const LabelLayout layout = labelLayout(schematic, sheetPinLabel(box, pin), toCoord(style.labelSize * 1e6));
                const std::string& colour = DrawingStyle::orElse(style.hierLabel, DrawingStyle::orElse(style.sheet, style.symbol));
                svg << "<polygon stroke=\"" << colour << "\" stroke-width=\"" << number(style.symbolWidth) << "\" fill=\"" << style.symbolFill << "\" points=\"";
                for (Point p : layout.outline) svg << X(p.x) << ',' << Y(p.y) << ' ';
                const double cx = (static_cast<double>(layout.textCentre.x) - minX) / 1e6, cy = (maxY - static_cast<double>(layout.textCentre.y)) / 1e6;
                svg << "\"/>\n<text stroke=\"none\" fill=\"" << colour << "\" font-size=\"" << number(style.labelSize) << "\" text-anchor=\"middle\" x=\"" << number(cx)
                    << "\" y=\"" << number(cy + style.labelSize / 2) << "\"";
                if (layout.upright) svg << " transform=\"rotate(-90 " << number(cx) << ' ' << number(cy) << ")\"";
                svg << ">" << xml(pin.name) << "</text>\n";
            }
        }
        svg << "</g>\n";
    }

    // Pictures, under everything else, as their bytes say.
    for (const SchImage& image : schematic.images) {
        const std::string format = imageFormat(image.data);
        if (format.empty()) continue;
        if (image.rotation % 360 == 0) {
            svg << "<image x=\"" << X(image.at.x) << "\" y=\"" << Y(image.at.y + image.height) << "\" width=\"" << number(toMm(image.width)) << "\" height=\""
                << number(toMm(image.height)) << "\" preserveAspectRatio=\"none\" href=\"data:image/" << format << ";base64," << toBase64(image.data)
                << "\" xlink:href=\"data:image/" << format << ";base64," << toBase64(image.data) << "\"/>\n";
            continue;
        }
        // Turned: drawn as it was, about the middle of its room, then turned (to the left: a negative angle,
        // as the picture's Y runs down).
        const bool sideways = image.rotation % 180 != 0;
        const Coord w = sideways ? image.height : image.width, h = sideways ? image.width : image.height;
        const double cx = (static_cast<double>(image.at.x + image.width / 2) - minX) / 1e6, cy = (maxY - static_cast<double>(image.at.y + image.height / 2)) / 1e6;
        svg << "<image x=\"" << number(cx - toMm(w) / 2) << "\" y=\"" << number(cy - toMm(h) / 2) << "\" width=\"" << number(toMm(w)) << "\" height=\""
            << number(toMm(h)) << "\" transform=\"rotate(" << -image.rotation << " " << number(cx) << " " << number(cy)
            << ")\" preserveAspectRatio=\"none\" href=\"data:image/" << format << ";base64," << toBase64(image.data)
            << "\" xlink:href=\"data:image/" << format << ";base64," << toBase64(image.data) << "\"/>\n";
    }
    // Tables: their lines in the colour of the notes, the letters of each cell from its left side, the first row bold.
    for (const SchTable& table : schematic.tables) {
        const std::string& colour = DrawingStyle::orElse(style.notes, style.text);
        const double size = toMm(table.textSize);
        // Turned: the whole table about its middle (to the left: a negative angle, as the picture's Y runs down).
        std::string turn;
        if (table.rotation % 360 != 0) {
            const double cx = (static_cast<double>(table.at.x + table.width() / 2) - minX) / 1e6;
            const double cy = (maxY - static_cast<double>(table.at.y - table.height() / 2)) / 1e6;
            turn = " transform=\"rotate(" + std::to_string(-table.rotation) + " " + number(cx) + " " + number(cy) + ")\"";
        }
        svg << "<g class=\"table\" font-size=\"" << number(size) << "\"" << turn << ">\n<rect fill=\"none\" stroke=\"" << colour << "\" stroke-width=\"0.25\" x=\""
            << X(table.at.x) << "\" y=\"" << Y(table.at.y) << "\" width=\"" << number(toMm(table.width())) << "\" height=\"" << number(toMm(table.height())) << "\"/>\n";
        // Where each row and column starts; a line between two cells unless they are joined into one.
        const int rowCount = static_cast<int>(table.rows.size()), columnCount = static_cast<int>(table.columns.size());
        std::vector<Coord> xs = {table.at.x}, ys = {table.at.y};
        for (Coord w : table.columns) xs.push_back(xs.back() + w);
        for (Coord h : table.rows) ys.push_back(ys.back() - h);
        const auto same = [&](int r1, int c1, int r2, int c2) {
            const SchTable::Merge* a = table.mergeAt(r1, c1);
            return a && a == table.mergeAt(r2, c2);
        };
        for (int c = 0; c + 1 < columnCount; ++c) {
            for (int r = 0; r < rowCount; ++r) {
                if (same(r, c, r, c + 1)) continue;
                const std::size_t k = static_cast<std::size_t>(c + 1);
                svg << "<line stroke=\"" << colour << "\" stroke-width=\"0.15\" x1=\"" << X(xs[k]) << "\" y1=\"" << Y(ys[static_cast<std::size_t>(r)]) << "\" x2=\"" << X(xs[k])
                    << "\" y2=\"" << Y(ys[static_cast<std::size_t>(r + 1)]) << "\"/>\n";
            }
        }
        for (int r = 0; r + 1 < rowCount; ++r) {
            for (int c = 0; c < columnCount; ++c) {
                if (same(r, c, r + 1, c)) continue;
                const std::size_t k = static_cast<std::size_t>(r + 1);
                svg << "<line stroke=\"" << colour << "\" stroke-width=\"" << (r == 0 && table.header ? "0.25" : "0.15") << "\" x1=\"" << X(xs[static_cast<std::size_t>(c)])
                    << "\" y1=\"" << Y(ys[k]) << "\" x2=\"" << X(xs[static_cast<std::size_t>(c + 1)]) << "\" y2=\"" << Y(ys[k]) << "\"/>\n";
            }
        }
        for (int r = 0; r < rowCount; ++r) {
            for (int c = 0; c < columnCount; ++c) {
                const std::string& cell = r < static_cast<int>(table.cells.size()) && c < static_cast<int>(table.cells[static_cast<std::size_t>(r)].size())
                                              ? table.cells[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] : std::string();
                if (cell.empty() || table.hidden(r, c)) continue;
                // A joined cell: the room of all its cells.
                const SchTable::Merge* m = table.mergeAt(r, c);
                const int lastRow = m ? r + m->rows : r + 1, lastColumn = m ? c + m->columns : c + 1;
                const Coord top = ys[static_cast<std::size_t>(r)], bottom = ys[static_cast<std::size_t>(lastRow)];
                const Coord left = xs[static_cast<std::size_t>(c)], right = xs[static_cast<std::size_t>(lastColumn)];
                // The base line a third of a letter under the middle of the cell.
                const double base = (maxY - static_cast<double>(top + bottom) / 2) / 1e6 + size * 0.45;
                const char align = table.alignOf(r, c);
                const double tx = align == 'c'   ? (static_cast<double>(left + right) / 2 - minX) / 1e6
                                  : align == 'r' ? (static_cast<double>(right) - minX) / 1e6 - size * 0.5
                                                 : (static_cast<double>(left) - minX) / 1e6 + size * 0.5;
                const char* anchor = align == 'c' ? " text-anchor=\"middle\"" : align == 'r' ? " text-anchor=\"end\"" : "";
                svg << "<text fill=\"" << DrawingStyle::orElse(style.text, colour) << "\"" << (r == 0 && table.header ? " font-weight=\"bold\"" : "") << anchor << " x=\""
                    << number(tx) << "\" y=\"" << number(base) << "\">" << xml(cell) << "</text>\n";
            }
        }
        svg << "</g>\n";
    }

    // Drawings that are no part of the circuit, under everything else: dashed, in the colour of the notes.
    if (!schematic.drawings.empty()) {
        svg << "<g id=\"drawings\" fill=\"none\" stroke=\"" << DrawingStyle::orElse(style.notes, style.text) << "\" stroke-width=\"0.2\" stroke-dasharray=\"1.2 0.8\">\n";
        for (const SymbolGraphic& drawing : schematic.drawings) {
            // What a drawing says of its own line goes over the dashes of the group.
            std::string own;
            if (drawing.stroke == SymbolGraphic::Stroke::Solid) own += " stroke-dasharray=\"none\"";
            else if (drawing.stroke == SymbolGraphic::Stroke::Dotted) own += " stroke-dasharray=\"0.3 0.6\" stroke-linecap=\"round\"";
            if (drawing.width > 0) own += " stroke-width=\"" + number(static_cast<double>(drawing.width) / 1e6) + "\"";
            if (!drawing.colour.empty()) own += " stroke=\"" + xml(drawing.colour) + "\"";
            if (drawing.filled && drawing.kind != SymbolGraphic::Kind::Line && drawing.kind != SymbolGraphic::Kind::Arc) {
                own += " fill=\"" + (drawing.colour.empty() ? DrawingStyle::orElse(style.notes, style.text) : xml(drawing.colour)) + "\" fill-opacity=\"0.12\"";
            }
            if (drawing.kind == SymbolGraphic::Kind::Line) {
                svg << "<line x1=\"" << X(drawing.a.x) << "\" y1=\"" << Y(drawing.a.y) << "\" x2=\"" << X(drawing.b.x) << "\" y2=\"" << Y(drawing.b.y) << "\"" << own << "/>\n";
            } else if (drawing.kind == SymbolGraphic::Kind::Rect) {
                svg << "<rect x=\"" << X(std::min(drawing.a.x, drawing.b.x)) << "\" y=\"" << Y(std::max(drawing.a.y, drawing.b.y)) << "\" width=\""
                    << number(std::abs(static_cast<double>(drawing.b.x - drawing.a.x)) / 1e6) << "\" height=\""
                    << number(std::abs(static_cast<double>(drawing.b.y - drawing.a.y)) / 1e6) << "\"" << own << "/>\n";
            } else if (drawing.kind == SymbolGraphic::Kind::Arc) {
                svg << "<path d=\"" << arcPath(drawing.a, arcMiddle(drawing.a, drawing.b, drawing.radius), drawing.b) << "\"" << own << "/>\n";
            } else if (drawing.kind == SymbolGraphic::Kind::Polygon) {
                svg << "<polygon points=\"";
                for (Point p : drawing.points) svg << X(p.x) << "," << Y(p.y) << " ";
                svg << "\"" << own << "/>\n";
            } else {
                svg << "<circle cx=\"" << X(drawing.a.x) << "\" cy=\"" << Y(drawing.a.y) << "\" r=\"" << number(static_cast<double>(drawing.radius) / 1e6) << "\"" << own << "/>\n";
            }
        }
        svg << "</g>\n";
    }
    svg << "<g id=\"wires\" stroke=\"" << style.wire << "\" stroke-width=\"" << number(style.wireWidth) << "\" stroke-linecap=\"round\">\n";
    for (const SchWire& wire : schematic.wires) {
        if (wire.bus) continue;
        svg << "<line x1=\"" << X(wire.a.x) << "\" y1=\"" << Y(wire.a.y) << "\" x2=\"" << X(wire.b.x) << "\" y2=\"" << Y(wire.b.y) << "\"" << lookOf(wire.line.width, wire.line.colour, wire.line.stroke, style.wireWidth) << "/>\n";
    }
    svg << "</g>\n";
    svg << "<g id=\"buses\" stroke=\"" << style.bus << "\" stroke-width=\"" << number(style.busWidth) << "\" stroke-linecap=\"round\">\n";
    for (const SchWire& wire : schematic.wires) {
        if (!wire.bus) continue;
        svg << "<line x1=\"" << X(wire.a.x) << "\" y1=\"" << Y(wire.a.y) << "\" x2=\"" << X(wire.b.x) << "\" y2=\"" << Y(wire.b.y) << "\"" << lookOf(wire.line.width, wire.line.colour, wire.line.stroke, style.busWidth) << "/>\n";
    }
    svg << "</g>\n";
    // A dot where three or more wire ends or pins meet, as KiCad counts them: a wire end or a pin is one, a wire
    // that goes on through the point is two. (Pins were left out: two wires ending on a pin had no dot.)
    std::map<std::pair<Coord, Coord>, int> ends;
    for (const SchWire& wire : schematic.wires) {
        if (wire.bus) continue;
        ++ends[{wire.a.x, wire.a.y}];
        ++ends[{wire.b.x, wire.b.y}];
    }
    for (const SchSymbol& symbol : schematic.symbols) {
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pin.hidden) continue;
            const Point at = pinPosition(symbol, pin);
            ++ends[{at.x, at.y}];
        }
    }
    for (const SchWire& wire : schematic.wires) {
        if (wire.bus) continue;
        for (auto& [at, count] : ends) {
            const Point p = {at.first, at.second};
            const bool inside = !(p == wire.a) && !(p == wire.b) &&
                                core::crossOf(wire.a, wire.b, p) == 0 &&
                                p.x >= std::min(wire.a.x, wire.b.x) && p.x <= std::max(wire.a.x, wire.b.x) &&
                                p.y >= std::min(wire.a.y, wire.b.y) && p.y <= std::max(wire.a.y, wire.b.y);
            if (inside) {
                count += 2;
            }
        }
    }
    svg << "<g id=\"junctions\" fill=\"" << DrawingStyle::orElse(style.junction, style.wire) << "\">\n";
    for (const auto& [at, count] : ends) {
        if (count >= 3) {
            svg << "<circle cx=\"" << X(at.first) << "\" cy=\"" << Y(at.second) << "\" r=\"" << number(style.junctionSize / 2) << "\"/>\n";
        }
    }
    svg << "</g>\n";

    // As KiCad draws its symbols: lines of 0.254 mm (10 mil), boxes with sharp corners.
    svg << "<g id=\"symbols\" stroke=\"" << style.symbol << "\" stroke-width=\"" << number(style.symbolWidth) << "\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n";
    for (const SchSymbol& symbol : schematic.symbols) {
        const std::string tint = bodyTint(symbol, style);
        const std::string pinPen = style.pinWidth > 0 && !symbol.symbol.power ? " stroke-width=\"" + number(style.pinWidth) + "\"" : std::string();
        // A power symbol goes on the wire it stands on: drawn as thick as that wire, so the two are one line.
        if (symbol.symbol.power) {
            svg << "<g stroke=\"" << style.power << "\" stroke-width=\"" << number(style.powerWidth > 0 ? style.powerWidth : style.wireWidth) << "\">\n";
        }
        for (const SymbolGraphic& graphic : symbol.symbol.graphics) {
            const Point a = symbolPoint(symbol, graphic.a);
            const Point b = symbolPoint(symbol, graphic.b);
            const std::string fill = graphic.filled ? " fill=\"" + (graphic.colour.empty() ? (symbol.symbol.power ? style.power : style.symbol) : xml(graphic.colour)) + "\"" : std::string();
            const std::string own = lookOf(graphic.width, graphic.colour, graphic.stroke, style.symbolWidth);
            if (graphic.kind == SymbolGraphic::Kind::Line) {
                svg << "<line x1=\"" << X(a.x) << "\" y1=\"" << Y(a.y) << "\" x2=\"" << X(b.x) << "\" y2=\"" << Y(b.y) << "\"" << own << "/>\n";
            } else if (graphic.kind == SymbolGraphic::Kind::Rect) {
                svg << "<rect" << (graphic.filled ? fill : " fill=\"" + tint + "\"") << " stroke-linejoin=\"miter\" x=\"" << X(std::min(a.x, b.x)) << "\" y=\""
                    << Y(std::max(a.y, b.y)) << "\" width=\"" << number(toMm(std::abs(b.x - a.x))) << "\" height=\""
                    << number(toMm(std::abs(b.y - a.y))) << "\"" << own << "/>\n";
            } else if (graphic.kind == SymbolGraphic::Kind::Arc) {
                svg << "<path fill=\"none\" d=\"" << arcPath(a, symbolPoint(symbol, arcMiddle(graphic.a, graphic.b, graphic.radius)), b) << "\"" << own << "/>\n";
            } else if (graphic.kind == SymbolGraphic::Kind::Polygon) {
                // A filled polygon is solid (an arrow head, the bar of a diode); an open one shows the body's tint.
                svg << "<polygon" << (graphic.filled ? fill : " fill=\"" + tint + "\"") << " points=\"";
                for (Point corner : graphic.points) {
                    const Point p = symbolPoint(symbol, corner);
                    svg << X(p.x) << "," << Y(p.y) << " ";
                }
                svg << "\"" << own << "/>\n";
            } else if (graphic.kind == SymbolGraphic::Kind::Text) {
                // Upright whichever way the part is turned, its middle on the point (the baseline a third
                // of the letters lower).
                const double size = toMm(graphic.radius > 0 ? graphic.radius : 1'270'000);
                svg << "<text stroke=\"none\" fill=\"" << (symbol.symbol.power ? style.power : style.symbol) << "\" font-size=\"" << number(size)
                    << "\" text-anchor=\"middle\" x=\"" << X(a.x) << "\" y=\"" << number((maxY - static_cast<double>(a.y)) / 1e6 + size * 0.35) << "\">" << xml(graphic.text) << "</text>\n";
            } else {
                svg << "<circle" << fill << " cx=\"" << X(a.x) << "\" cy=\"" << Y(a.y) << "\" r=\"" << number(toMm(graphic.radius)) << "\"" << own << "/>\n";
            }
        }
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pin.hidden) {
                continue;
            }
            // The pin line runs from where the wire joins towards the body.
            const Point from = pinPosition(symbol, pin);
            Point local = pin.at;
            switch (((pin.angle % 360) + 360) % 360) {
                case 0: local.x += pin.length; break;
                case 90: local.y += pin.length; break;
                case 180: local.x -= pin.length; break;
                default: local.y -= pin.length; break;
            }
            const Point to = symbolPoint(symbol, local);
            const std::string& colour = symbol.symbol.power ? style.power : style.pin;
            svg << "<line stroke=\"" << colour << "\"" << pinPen << " x1=\"" << X(from.x) << "\" y1=\"" << Y(from.y) << "\" x2=\"" << X(to.x) << "\" y2=\"" << Y(to.y) << "\"/>\n";
        }
        if (symbol.symbol.power) {
            svg << "</g>\n";
        }
    }
    svg << "</g>\n";

    svg << "<g id=\"texts\" fill=\"" << style.text << "\" font-size=\"1.5\">\n";
    for (const SchSymbol& symbol : schematic.symbols) {
        // The box around the drawing decides where the texts go.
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
        // A part drawn as a box shows its pin names and numbers; small
        // two-pin parts (resistors, capacitors, diodes) do not need them.
        // A part that is not placed is crossed out.
        if (symbol.doNotPlace && !symbol.symbol.power && right > left && top > bottom) {
            svg << "<g stroke=\"#d64545\" stroke-width=\"0.35\" stroke-opacity=\"0.85\"><line x1=\"" << X(left) << "\" y1=\"" << Y(top) << "\" x2=\"" << X(right)
                << "\" y2=\"" << Y(bottom) << "\"/><line x1=\"" << X(left) << "\" y1=\"" << Y(bottom) << "\" x2=\"" << X(right) << "\" y2=\"" << Y(top) << "\"/></g>\n";
        }
        const SymbolTexts places = symbolTexts(symbol);
        const bool box = places.box || (!symbol.symbol.power && (symbol.symbol.pins.size() > 2 || right - left > 6'000'000));
        // A text written upwards is turned about its start.
        const auto turned = [&](bool upright, Point at) {
            return upright ? " transform=\"rotate(-90 " + X(at.x) + " " + Y(at.y) + ")\"" : std::string();
        };
        if (places.hasReference) {
            const std::string anchor = places.centred ? " text-anchor=\"middle\"" : "";
            if (!symbol.hideReference) {
                svg << "<text" << anchor << " x=\"" << X(places.reference.x) << "\" y=\"" << Y(places.reference.y) << "\" font-size=\"" << number(symbol.referenceSize > 0 ? toMm(symbol.referenceSize) : style.referenceSize) << "\" font-weight=\"bold\" fill=\""
                    << style.reference << "\"" << turned(symbol.referenceUpright, places.reference) << ">" << xml(referenceText(symbol)) << "</text>\n";
            }
            if (!symbol.hideValue) {
                svg << "<text" << anchor << " x=\"" << X(places.value.x) << "\" y=\"" << Y(places.value.y) << "\" font-size=\"" << number(symbol.valueSize > 0 ? toMm(symbol.valueSize) : style.valueSize) << "\" font-weight=\"bold\" fill=\""
                    << DrawingStyle::orElse(style.value, style.text) << "\"" << turned(symbol.valueUpright, places.value) << ">"
                    << xml(symbol.value) << "</text>\n";
            }
        } else if (!symbol.hideValue) {
            svg << "<text font-weight=\"bold\" fill=\"" << style.power << "\" text-anchor=\"middle\" x=\"" << X(places.value.x) << "\" y=\""
                << Y(places.value.y) << "\"" << (symbol.valueSize > 0 ? " font-size=\"" + number(toMm(symbol.valueSize)) + "\"" : std::string())
                << turned(symbol.valueUpright, places.value) << ">" << xml(symbol.value) << "</text>\n";
        }
        if (box) {
            for (const SymbolPin& pin : symbol.symbol.pins) {
                if (pin.hidden) {
                    continue;
                }
                // Name inside the body, number above the pin line.
                const Coord nameIn = symbol.symbol.pinNameOffset;
                Point inner = pin.at;
                Point middle = pin.at;
                switch (((pin.angle % 360) + 360) % 360) {
                    // nameIn: how far into the body the name starts
                    case 0: inner.x += pin.length + nameIn; middle.x += pin.length / 2; break;
                    case 90: inner.y += pin.length + nameIn; middle.y += pin.length / 2; break;
                    case 180: inner.x -= pin.length + nameIn; middle.x -= pin.length / 2; break;
                    default: inner.y -= pin.length + nameIn; middle.y -= pin.length / 2; break;
                }
                const Point namePoint = symbolPoint(symbol, {inner.x + pin.nameShift.x, inner.y + pin.nameShift.y});
                const Point numberPoint = symbolPoint(symbol, {middle.x + pin.numberShift.x, middle.y + pin.numberShift.y});
                // Outside the body the name stands over the pin line: it moves from the number's place.
                const Point outsidePoint = symbolPoint(symbol, {middle.x + pin.nameShift.x, middle.y + pin.nameShift.y});
                const Point joint = pinPosition(symbol, pin);
                // With no way into the body the names stand outside it: above the pin, the number below it.
                const bool outside = nameIn == 0;
                if (symbol.symbol.hidePinNames) {
                    // the names are not written
                } else if (outside) {
                    const bool lies = symbolPoint(symbol, middle).y == joint.y;
                    svg << "<text font-size=\"" << number(style.pinNameSize) << "\" fill=\"" << DrawingStyle::orElse(style.pinName, style.text) << "\" text-anchor=\"" << (lies ? "middle" : "end") << "\" x=\""
                        << number((static_cast<double>(outsidePoint.x) - minX) / 1e6 - (lies ? 0.0 : 0.4)) << "\" y=\""
                        << number((maxY - static_cast<double>(outsidePoint.y)) / 1e6 + (lies ? -0.3 : -0.5)) << "\">" << xml(pin.name) << "</text>\n";
                } else if (symbolPoint(symbol, inner).x == joint.x) {
                    // A pin that stands has its name written upwards, so that neighbours do not run into each other.
                    const double tx = (static_cast<double>(namePoint.x) - minX) / 1e6 + 0.4, ty = (maxY - static_cast<double>(namePoint.y)) / 1e6;
                    svg << "<text font-size=\"" << number(style.pinNameSize) << "\" fill=\"" << DrawingStyle::orElse(style.pinName, style.text) << "\" text-anchor=\"" << (symbolPoint(symbol, inner).y < joint.y ? "end" : "start") << "\" transform=\"rotate(-90 "
                        << number(tx) << " " << number(ty) << ")\" x=\"" << number(tx) << "\" y=\"" << number(ty) << "\">" << xml(pin.name) << "</text>\n";
                } else {
                    const char* anchor = symbolPoint(symbol, inner).x > joint.x ? "start" : "end";
                    svg << "<text font-size=\"" << number(style.pinNameSize) << "\" fill=\"" << DrawingStyle::orElse(style.pinName, style.text) << "\" text-anchor=\"" << anchor << "\" x=\"" << X(namePoint.x) << "\" y=\""
                        << number((maxY - static_cast<double>(namePoint.y)) / 1e6 + 0.4) << "\">" << xml(pin.name) << "</text>\n";
                }
                if (symbol.symbol.hidePinNumbers) {
                    continue;
                }
                // Above a pin that lies flat, beside one that stands.
                const bool flat = symbolPoint(symbol, middle).y == joint.y;
                const bool under = outside && !symbol.symbol.hidePinNames;  // the name has the place above the pin
                svg << "<text font-size=\"" << number(style.pinNumberSize) << "\" fill=\"" << style.pinNumber << "\" text-anchor=\"" << (flat ? "middle" : "end") << "\" x=\""
                    << number((static_cast<double>(numberPoint.x) - minX) / 1e6 - (flat ? 0.0 : 0.4)) << "\" y=\""
                    << number((maxY - static_cast<double>(numberPoint.y)) / 1e6 + (flat ? (under ? 1.1 : -0.3) : (under ? 1.0 : 0.35))) << "\">" << xml(pin.number) << "</text>\n";
            }
        }
    }
    svg << "</g>\n";

    // Pins left open on purpose: a small cross.
    svg << "<g id=\"no-connects\" stroke=\"" << DrawingStyle::orElse(style.noConnect, style.pin) << "\" stroke-width=\"0.25\" stroke-linecap=\"round\">\n";
    for (Point at : schematic.noConnects) {
        const double x = (static_cast<double>(at.x) - minX) / 1e6, y = (maxY - static_cast<double>(at.y)) / 1e6;
        svg << "<path d=\"M" << number(x - 0.7) << " " << number(y - 0.7) << " L" << number(x + 0.7) << " " << number(y + 0.7) << " M"
            << number(x - 0.7) << " " << number(y + 0.7) << " L" << number(x + 0.7) << " " << number(y - 0.7) << "\"/>\n";
    }
    svg << "</g>\n";
    // Notes.
    svg << "<g id=\"texts\" fill=\"" << DrawingStyle::orElse(style.notes, style.text) << "\">\n";
    for (const SchText& text : schematic.texts) {
        const double x = (static_cast<double>(text.at.x) - minX) / 1e6, y = (maxY - static_cast<double>(text.at.y)) / 1e6;
        const double size = static_cast<double>(text.size) / 1e6;
        double below = 0;
        for (const std::string& line : core::linesOf(text.text)) {
            if (!line.empty()) {
                svg << "<text x=\"" << number(x) << "\" y=\"" << number(y + below) << "\" font-size=\"" << number(size) << "\"";
                if (text.bold) svg << " font-weight=\"bold\"";
                if (text.italic) svg << " font-style=\"italic\"";
                if (text.rotation == 90) svg << " transform=\"rotate(-90 " << number(x) << " " << number(y) << ")\"";
                svg << ">" << xml(line) << "</text>\n";
            }
            below += size * core::kLineSpacing;
        }
    }
    svg << "</g>\n";
    // Net names: a plain one written on its wire, a global one on a flag, a hierarchical one after a sign of its
    // shape (see core::labelLayout).
    const Coord labelHeight = toCoord(style.labelSize * 1e6);
    const std::string& plainColour = DrawingStyle::orElse(style.netName, style.label);
    const std::string& hierColour = DrawingStyle::orElse(style.hierLabel, DrawingStyle::orElse(style.sheet, style.symbol));
    svg << "<g id=\"labels\" font-size=\"" << number(style.labelSize) << "\" stroke-linejoin=\"miter\">\n";
    for (const SchLabel& shown : schematic.labels) {
        // A global name on other sheets too says on which, inside its flag.
        SchLabel label = shown;
        if (label.global && globalSheets) {
            const auto found = globalSheets->find(label.net);
            std::string others;
            if (found != globalSheets->end()) {
                for (int page : found->second) {
                    if (page == sheetNumber) continue;
                    others += (others.empty() ? "" : ",") + std::to_string(page);
                }
            }
            if (!others.empty()) label.net += " [" + others + "]";
        }
        const LabelLayout layout = labelLayout(schematic, label, labelHeight);
        std::string letters = plainColour;
        if (!layout.outline.empty()) {
            const bool global = label.global;
            letters = global ? style.labelText : hierColour;
            svg << "<polygon stroke=\"" << (global ? style.labelText : hierColour) << "\" stroke-width=\"" << (global ? "0.2" : number(style.symbolWidth))
                << "\" fill=\"" << (global ? style.label : "none") << "\" points=\"";
            for (Point p : layout.outline) svg << X(p.x) << ',' << Y(p.y) << ' ';
            svg << "\"/>\n";
        }
        // The letters, their middle on the layout's, the base line half a capital below it.
        const double cx = (static_cast<double>(layout.textCentre.x) - minX) / 1e6, cy = (maxY - static_cast<double>(layout.textCentre.y)) / 1e6;
        svg << "<text fill=\"" << letters << "\"" << (label.global ? " font-weight=\"bold\"" : "") << " text-anchor=\"middle\" x=\"" << number(cx)
            << "\" y=\"" << number(cy + style.labelSize / 2) << "\"";
        if (layout.upright) svg << " transform=\"rotate(-90 " << number(cx) << ' ' << number(cy) << ")\"";
        svg << ">" << xml(label.net) << "</text>\n";
    }
    svg << "</g>\n</svg>\n";
    return finished(svg.str(), style);
}

namespace {
// Nothing to buy and to place: the fingers of an edge connector, a screw hole, and any footprint that is nothing but
// holes without copper and has no value.
bool isBareHole(const Footprint& footprint) {
    if (isEdgeConnector(footprint) || (footprint.value.empty() && footprint.name.rfind("MountingHole", 0) == 0)) return true;
    return !footprint.pads.empty() && footprint.value.empty() &&
           std::all_of(footprint.pads.begin(), footprint.pads.end(), [](const Pad& pad) { return pad.type == PadType::Mechanical; });
}
// Nothing for the machine that places parts: those, and the enclosure, which is bought but put on by hand.
bool isNotPlaced(const Footprint& footprint) { return isBareHole(footprint) || isEnclosure(footprint); }
}  // namespace

namespace {

// Parts are equal when everything a buyer cares about is equal.
using BomKey = std::tuple<bool, std::string, std::string, std::string, std::string, std::string, std::string>;
struct BomRow {
    BomKey key;   // not placed, value, footprint, manufacturer, mpn, supplier, supplier_pn
    std::vector<std::string> references;
};

// The lines of the bill of materials: groups of equal parts, those placed first, each in the order of its first
// reference.
std::vector<BomRow> bomRows(const Board& board) {
    std::map<BomKey, std::vector<std::string>> groups;
    for (const Footprint& footprint : board.footprints) {
        if (isFiducial(footprint)) continue;  // a mark, nothing to buy
        if (isBareHole(footprint)) continue;  // a hole for a pin or a screw, nothing to buy either
        if (isEnclosure(footprint) && boughtWithNeighbour(footprint)) continue;  // the board at an earlier place lists it
        groups[{footprint.doNotPlace, footprint.value, footprint.name, field(footprint, "manufacturer"),
                field(footprint, "mpn"), field(footprint, "supplier"), field(footprint, "supplier_pn")}]
            .push_back(footprint.reference);
    }
    std::vector<BomRow> rows;
    for (auto& [key, references] : groups) {
        std::sort(references.begin(), references.end(),
                  [](const std::string& a, const std::string& b) { return splitReference(a) < splitReference(b); });
        rows.push_back({key, references});
    }
    std::sort(rows.begin(), rows.end(), [](const BomRow& a, const BomRow& b) {
        if (std::get<0>(a.key) != std::get<0>(b.key)) {
            return !std::get<0>(a.key);
        }
        return splitReference(a.references.front()) < splitReference(b.references.front());
    });
    return rows;
}

}  // namespace

std::string bomCsv(const Board& board) {
    const std::vector<BomRow> rows = bomRows(board);
    std::ostringstream out;
    out << "Item,Quantity,References,Value,Footprint,Manufacturer,MPN,Supplier,Supplier PN,Description,Datasheet,DNP\n";
    int item = 0;
    for (const BomRow& row : rows) {
        std::string references;
        for (const std::string& reference : row.references) {
            references += (references.empty() ? "" : " ") + reference;
        }
        // Description and datasheet come from the first part of the group.
        const Footprint& first = board.footprints[board.findFootprint(row.references.front())];
        out << ++item << ',' << row.references.size() << ',' << csv(references) << ',' << csv(std::get<1>(row.key)) << ','
            << csv(std::get<2>(row.key)) << ',' << csv(std::get<3>(row.key)) << ',' << csv(std::get<4>(row.key)) << ','
            << csv(std::get<5>(row.key)) << ',' << csv(std::get<6>(row.key)) << ',' << csv(field(first, "description")) << ','
            << csv(field(first, "datasheet")) << ',' << (std::get<0>(row.key) ? "DNP" : "") << '\n';
    }
    return out.str();
}

namespace {

std::string lowered(std::string text) {
    // Part numbers are compared without case and the spaces around them.
    const auto first = text.find_first_not_of(" \t"), last = text.find_last_not_of(" \t");
    text = first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

}  // namespace

BomCost costBom(const Board& board, const std::vector<Offer>& offers, const CostOptions& options) {
    BomCost cost;
    cost.boards = std::max(1, options.boards);
    cost.currency = options.currency;
    // What a unit of a currency is in the currency of the costing; 0 when it cannot be told.
    const auto rate = [&](const std::string& currency) {
        if (currency == options.currency) return 1.0;
        const auto found = options.rates.find(currency);
        return found == options.rates.end() ? 0.0 : found->second;
    };
    for (const BomRow& row : bomRows(board)) {
        if (std::get<0>(row.key)) continue;   // not placed: not bought
        CostLine line;
        line.references = row.references;
        line.value = std::get<1>(row.key);
        line.footprint = std::get<2>(row.key);
        line.manufacturer = std::get<3>(row.key);
        line.mpn = std::get<4>(row.key);
        line.supplierPn = std::get<6>(row.key);
        line.perBoard = static_cast<int>(row.references.size());
        const int parts = line.perBoard * cost.boards;
        const int spare = std::max(options.spareMinimum, static_cast<int>(std::ceil(parts * options.sparePercent / 100.0 - 1e-9)));
        line.needed = parts + std::max(0, spare);
        const std::string mpn = lowered(line.mpn), sku = lowered(line.supplierPn);
        if (mpn.empty() && sku.empty()) {
            line.note = "no part number (field mpn or supplier_pn)";
        } else {
            bool any = false, foreign = false;
            for (const Offer& offer : offers) {
                const bool match = (!mpn.empty() && lowered(offer.mpn) == mpn) || (!sku.empty() && lowered(offer.sku) == sku);
                if (!match) continue;
                any = true;
                const double inCurrency = rate(offer.currency);
                if (inCurrency <= 0) {
                    foreign = true;
                    continue;
                }
                const std::optional<Purchase> purchase = cheapestPurchase(offer, line.needed);
                if (!purchase) continue;
                const double total = purchase->total * inCurrency;
                // In stock before short of it, then the cheaper.
                const bool better = !line.purchase || (line.purchase->shortOfStock && !purchase->shortOfStock) ||
                                    (line.purchase->shortOfStock == purchase->shortOfStock && total < line.total - 1e-9);
                if (better) {
                    line.offer = offer;
                    line.purchase = purchase;
                    line.total = total;
                }
            }
            if (!line.purchase) {
                line.note = !any ? "no offer for this part" : foreign ? "the offers are in a currency without a rate" : "the offers have no prices";
            }
        }
        if (line.purchase) {
            ++cost.priced;
            cost.total += line.total;
            if (line.purchase->shortOfStock) ++cost.shortOfStock;
        } else {
            ++cost.unpriced;
        }
        cost.lines.push_back(std::move(line));
    }
    cost.perBoard = cost.total / cost.boards;
    return cost;
}

double readPrice(const std::string& text) {
    std::string kept;
    for (const char c : text) {
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == ',') kept += c;
    }
    if (kept.empty() || std::none_of(kept.begin(), kept.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) return -1;
    const auto dots = std::count(kept.begin(), kept.end(), '.'), commas = std::count(kept.begin(), kept.end(), ',');
    char decimal = 0;
    if (dots > 0 && commas > 0) {
        decimal = kept.find_last_of('.') > kept.find_last_of(',') ? '.' : ',';
    } else if (dots == 1) {
        decimal = '.';
    } else if (commas == 1) {
        decimal = ',';
    }
    std::string number;
    for (const char c : kept) {
        if (std::isdigit(static_cast<unsigned char>(c))) {
            number += c;
        } else if (c == decimal) {
            number += '.';
        }
    }
    try {
        return std::stod(number);
    } catch (const std::exception&) {
        return -1;
    }
}

namespace {

// The cells of a CSV line, quotes taken off ("" in quotes is one "). Separated by commas, or by semicolons as
// a spreadsheet writes them where the comma is the decimal point.
std::vector<std::string> csvCells(const std::string& line, char separator) {
    std::vector<std::string> cells(1);
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quoted) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                cells.back() += '"';
                ++i;
            } else if (c == '"') {
                quoted = false;
            } else {
                cells.back() += c;
            }
        } else if (c == '"') {
            quoted = true;
        } else if (c == separator) {
            cells.emplace_back();
        } else if (c != '\r') {
            cells.back() += c;
        }
    }
    return cells;
}

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t"), last = text.find_last_not_of(" \t");
    return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
}

int wholeOr(const std::string& text, int otherwise) {
    std::string digits;
    for (const char c : text) {
        if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
    }
    if (digits.empty()) return otherwise;
    try {
        return std::stoi(digits);
    } catch (const std::exception&) {
        return otherwise;
    }
}

}  // namespace

std::string offersCsv(const std::vector<Offer>& offers) {
    std::size_t most = 0;
    for (const Offer& offer : offers) most = std::max(most, offer.breaks.size());
    std::ostringstream out;
    out << "Supplier,SKU,MPN,Currency,Stock,Minimum,Multiple,URL,Fetched";
    for (std::size_t i = 1; i <= std::max<std::size_t>(most, 3); ++i) out << ",Qty " << i << ",Price " << i;
    out << '\n';
    for (const Offer& offer : offers) {
        out << csv(offer.supplier) << ',' << csv(offer.sku) << ',' << csv(offer.mpn) << ',' << csv(offer.currency) << ','
            << (offer.stock >= 0 ? std::to_string(offer.stock) : std::string()) << ',' << offer.minimum << ',' << offer.multiple << ','
            << csv(offer.url) << ',' << csv(offer.fetched);
        for (const PriceBreak& price : offer.breaks) {
            char buffer[32];
            std::snprintf(buffer, sizeof buffer, "%.6g", price.unitPrice);
            out << ',' << price.quantity << ',' << buffer;
        }
        out << '\n';
    }
    return out.str();
}

std::vector<Offer> offersFromCsv(const std::string& text, std::vector<int>* skipped) {
    std::vector<Offer> offers;
    std::istringstream lines(text);
    std::string line;
    int number = 0;
    std::map<std::string, std::size_t> column;   // by the header's name, without case
    std::size_t firstBreak = 9;
    char separator = ',';
    while (std::getline(lines, line)) {
        ++number;
        if (number == 1 && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line = line.substr(3);   // a byte-order mark
        if (number == 1 && std::count(line.begin(), line.end(), ';') > std::count(line.begin(), line.end(), ',')) separator = ';';
        const std::vector<std::string> cells = csvCells(line, separator);
        if (number == 1) {
            bool breaksFound = false;
            for (std::size_t i = 0; i < cells.size(); ++i) {
                std::string name = trimmed(cells[i]);
                for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                column[name] = i;
                if (name.rfind("qty", 0) == 0 && !breaksFound) {
                    firstBreak = i;   // the breaks begin at the first "Qty" column
                    breaksFound = true;
                }
            }
            if (!column.count("mpn") && !column.count("sku")) {
                // No header: the columns in the order offersCsv writes them.
                column = {{"supplier", 0}, {"sku", 1}, {"mpn", 2}, {"currency", 3}, {"stock", 4}, {"minimum", 5}, {"multiple", 6}, {"url", 7}, {"fetched", 8}};
                firstBreak = 9;
            } else {
                continue;
            }
        }
        if (trimmed(line).empty()) continue;
        const auto cell = [&](const std::string& name) {
            const auto found = column.find(name);
            return found == column.end() || found->second >= cells.size() ? std::string() : trimmed(cells[found->second]);
        };
        Offer offer;
        offer.supplier = cell("supplier");
        offer.sku = cell("sku");
        offer.mpn = cell("mpn");
        offer.currency = cell("currency").empty() ? "EUR" : cell("currency");
        offer.stock = cell("stock").empty() ? -1 : wholeOr(cell("stock"), -1);
        offer.minimum = std::max(1, wholeOr(cell("minimum"), 1));
        offer.multiple = std::max(1, wholeOr(cell("multiple"), 1));
        offer.url = cell("url");
        offer.fetched = cell("fetched");
        for (std::size_t i = firstBreak; i + 1 < cells.size(); i += 2) {
            const std::string quantity = trimmed(cells[i]), price = trimmed(cells[i + 1]);
            if (quantity.empty() || price.empty()) continue;
            const int pieces = wholeOr(quantity, 0);
            const double each = readPrice(price);
            if (pieces > 0 && each >= 0) offer.breaks.push_back({pieces, each});
        }
        std::sort(offer.breaks.begin(), offer.breaks.end(), [](const PriceBreak& a, const PriceBreak& b) { return a.quantity < b.quantity; });
        if ((offer.mpn.empty() && offer.sku.empty()) || offer.breaks.empty()) {
            if (skipped) skipped->push_back(number);
            continue;
        }
        offers.push_back(offer);
    }
    return offers;
}

std::vector<Offer> offersFromMouser(const std::string& text, const std::string& fetched) {
    std::vector<Offer> offers;
    const nlohmann::json answer = nlohmann::json::parse(text, nullptr, false);
    if (answer.is_discarded() || !answer.is_object()) return offers;
    const nlohmann::json results = answer.value("SearchResults", nlohmann::json::object());
    if (!results.is_object()) return offers;
    // Numbers come as text ("1", "125000") or as numbers.
    const auto whole = [](const nlohmann::json& value, int otherwise) {
        if (value.is_number_integer()) return value.get<int>();
        if (value.is_string()) return wholeOr(value.get<std::string>(), otherwise);
        return otherwise;
    };
    for (const nlohmann::json& part : results.value("Parts", nlohmann::json::array())) {
        if (!part.is_object()) continue;
        Offer offer;
        offer.supplier = "Mouser";
        offer.mpn = part.value("ManufacturerPartNumber", "");
        offer.sku = part.value("MouserPartNumber", "");
        offer.url = part.value("ProductDetailUrl", "");
        offer.fetched = fetched;
        offer.minimum = std::max(1, whole(part.value("Min", nlohmann::json()), 1));
        offer.multiple = std::max(1, whole(part.value("Mult", nlohmann::json()), 1));
        const nlohmann::json inStock = part.value("AvailabilityInStock", nlohmann::json());
        offer.stock = inStock.is_null() ? -1 : whole(inStock, -1);
        if (offer.stock < 0 && part.value("Availability", "").find("In Stock") != std::string::npos) offer.stock = wholeOr(part.value("Availability", ""), -1);
        for (const nlohmann::json& price : part.value("PriceBreaks", nlohmann::json::array())) {
            const int quantity = whole(price.value("Quantity", nlohmann::json()), 0);
            const nlohmann::json written = price.value("Price", nlohmann::json());
            const double each = written.is_number() ? written.get<double>() : written.is_string() ? readPrice(written.get<std::string>()) : -1;
            if (quantity > 0 && each >= 0) offer.breaks.push_back({quantity, each});
            if (price.contains("Currency") && price["Currency"].is_string()) offer.currency = price["Currency"].get<std::string>();
        }
        std::sort(offer.breaks.begin(), offer.breaks.end(), [](const PriceBreak& a, const PriceBreak& b) { return a.quantity < b.quantity; });
        if ((!offer.mpn.empty() || !offer.sku.empty()) && !offer.breaks.empty()) offers.push_back(offer);
    }
    return offers;
}

namespace {
// A number written as a number or as text.
double numberIn(const nlohmann::json& value, double otherwise) {
    if (value.is_number()) return value.get<double>();
    if (value.is_string()) {
        const double read = readPrice(value.get<std::string>());
        return read >= 0 ? read : otherwise;
    }
    return otherwise;
}
const nlohmann::json& member(const nlohmann::json& object, const char* name) {
    static const nlohmann::json none;
    if (!object.is_object()) return none;
    const auto found = object.find(name);
    return found == object.end() ? none : *found;
}
std::string textIn(const nlohmann::json& object, const char* name) {
    const nlohmann::json& value = member(object, name);
    return value.is_string() ? value.get<std::string>() : value.is_number() ? value.dump() : std::string();
}
void sortBreaks(Offer& offer) {
    std::sort(offer.breaks.begin(), offer.breaks.end(), [](const PriceBreak& a, const PriceBreak& b) { return a.quantity < b.quantity; });
    offer.breaks.erase(std::unique(offer.breaks.begin(), offer.breaks.end(), [](const PriceBreak& a, const PriceBreak& b) { return a.quantity == b.quantity; }), offer.breaks.end());
}
}  // namespace

std::vector<Offer> offersFromFarnell(const std::string& text, const std::string& fetched, const std::string& currency) {
    std::vector<Offer> offers;
    const nlohmann::json answer = nlohmann::json::parse(text, nullptr, false);
    if (answer.is_discarded() || !answer.is_object()) return offers;
    // The search by maker's number answers in manufacturerPartNumberSearchReturn, by element14 number in
    // premierFarnellPartNumberReturn, by keyword in keywordSearchReturn: the products are the same.
    for (const char* group : {"manufacturerPartNumberSearchReturn", "premierFarnellPartNumberReturn", "keywordSearchReturn"}) {
        for (const nlohmann::json& product : member(member(answer, group), "products")) {
            if (!product.is_object()) continue;
            Offer offer;
            offer.supplier = "Farnell";
            offer.mpn = textIn(product, "translatedManufacturerPartNumber");
            offer.sku = textIn(product, "sku");
            offer.url = textIn(product, "productURL");
            offer.currency = currency.empty() ? "EUR" : currency;
            offer.fetched = fetched;
            offer.minimum = std::max(1, static_cast<int>(numberIn(member(product, "translatedMinimumOrderQuality"), 1)));
            offer.multiple = std::max(1, static_cast<int>(numberIn(member(product, "orderMultiples"), 1)));
            const nlohmann::json& stock = member(product, "stock");
            offer.stock = stock.is_object() ? static_cast<int>(numberIn(member(stock, "level"), -1)) : -1;
            for (const nlohmann::json& price : member(product, "prices")) {
                const int from = static_cast<int>(numberIn(member(price, "from"), 0));
                const double cost = numberIn(member(price, "cost"), -1);
                if (from > 0 && cost >= 0) offer.breaks.push_back({from, cost});
            }
            sortBreaks(offer);
            if ((!offer.mpn.empty() || !offer.sku.empty()) && !offer.breaks.empty()) offers.push_back(offer);
        }
    }
    return offers;
}

std::vector<Offer> offersFromTme(const std::string& text, const std::string& fetched) {
    std::vector<Offer> offers;
    const nlohmann::json answer = nlohmann::json::parse(text, nullptr, false);
    if (answer.is_discarded() || !answer.is_object()) return offers;
    for (const nlohmann::json& element : member(member(answer, "data"), "elements")) {
        if (!element.is_object()) continue;
        Offer offer;
        offer.supplier = "TME";
        offer.sku = textIn(element, "symbol");
        offer.fetched = fetched;
        offer.url = offer.sku.empty() ? std::string() : "https://www.tme.eu/details/" + offer.sku;
        offer.stock = member(element, "stock_quantity").is_null() ? -1 : static_cast<int>(numberIn(member(element, "stock_quantity"), -1));
        const nlohmann::json& prices = member(element, "prices");
        if (!textIn(prices, "currency").empty()) offer.currency = textIn(prices, "currency");
        for (const nlohmann::json& price : member(prices, "elements")) {
            const int amount = static_cast<int>(numberIn(member(price, "amount"), 0));
            const double each = numberIn(member(price, "price"), -1);
            if (amount > 0 && each >= 0) offer.breaks.push_back({amount, each});
        }
        sortBreaks(offer);
        // TME sells from the first step of its prices.
        if (!offer.breaks.empty()) offer.minimum = std::max(1, offer.breaks.front().quantity);
        if (!offer.sku.empty() && !offer.breaks.empty()) offers.push_back(offer);
    }
    return offers;
}

std::vector<Offer> offersFromDigikey(const std::string& text, const std::string& fetched, const std::string& currency) {
    std::vector<Offer> offers;
    const nlohmann::json answer = nlohmann::json::parse(text, nullptr, false);
    if (answer.is_discarded() || !answer.is_object()) return offers;
    std::string used = textIn(member(answer, "SearchLocaleUsed"), "Currency");
    if (used.empty()) used = currency.empty() ? "USD" : currency;
    // ProductDetails answers with one Product, KeywordSearch with a list of them.
    std::vector<nlohmann::json> products;
    if (member(answer, "Product").is_object()) products.push_back(member(answer, "Product"));
    for (const nlohmann::json& product : member(answer, "Products")) products.push_back(product);
    for (const nlohmann::json& product : products) {
        const std::string mpn = textIn(product, "ManufacturerProductNumber");
        const std::string url = textIn(product, "ProductUrl");
        for (const nlohmann::json& variation : member(product, "ProductVariations")) {
            Offer offer;
            offer.supplier = "DigiKey";
            offer.mpn = mpn;
            offer.sku = textIn(variation, "DigiKeyProductNumber");
            offer.url = url;
            offer.currency = used;
            offer.fetched = fetched;
            offer.minimum = std::max(1, static_cast<int>(numberIn(member(variation, "MinimumOrderQuantity"), 1)));
            const nlohmann::json& stock = member(variation, "QuantityAvailableforPackageType");
            offer.stock = stock.is_null() ? -1 : static_cast<int>(numberIn(stock, -1));
            // A reel is sold in whole reels: its smallest step is its step.
            const std::string package = textIn(member(variation, "PackageType"), "Name");
            for (const nlohmann::json& price : member(variation, "StandardPricing")) {
                const int quantity = static_cast<int>(numberIn(member(price, "BreakQuantity"), 0));
                const double each = numberIn(member(price, "UnitPrice"), -1);
                if (quantity > 0 && each >= 0) offer.breaks.push_back({quantity, each});
            }
            sortBreaks(offer);
            if (package.find("Tape & Reel") != std::string::npos && !offer.breaks.empty()) offer.multiple = offer.breaks.front().quantity;
            if ((!offer.mpn.empty() || !offer.sku.empty()) && !offer.breaks.empty()) offers.push_back(offer);
        }
    }
    return offers;
}

std::string bomCostCsv(const BomCost& cost) {
    const auto money = [](double value) {
        char buffer[32];
        std::snprintf(buffer, sizeof buffer, "%.4f", value);
        return std::string(buffer);
    };
    std::ostringstream out;
    out << "Item,References,Value,Footprint,Manufacturer,MPN,Per board,Needed,Supplier,Supplier PN,Bought,Price from,Unit price,Line total,Currency,Stock,Note\n";
    int item = 0;
    for (const CostLine& line : cost.lines) {
        std::string references;
        for (const std::string& reference : line.references) references += (references.empty() ? "" : " ") + reference;
        out << ++item << ',' << csv(references) << ',' << csv(line.value) << ',' << csv(line.footprint) << ',' << csv(line.manufacturer) << ','
            << csv(line.mpn) << ',' << line.perBoard << ',' << line.needed << ',';
        if (line.purchase && line.offer) {
            std::string note;
            if (line.purchase->moreForLess) note = "more pieces bought: they cost less in all";
            if (line.purchase->shortOfStock) note += std::string(note.empty() ? "" : "; ") + "short of stock";
            out << csv(line.offer->supplier) << ',' << csv(line.offer->sku) << ',' << line.purchase->quantity << ',' << line.purchase->priceFrom << ','
                << money(line.purchase->unitPrice) << ',' << money(line.total) << ',' << csv(cost.currency) << ','
                << (line.offer->stock >= 0 ? std::to_string(line.offer->stock) : std::string()) << ',' << csv(note) << '\n';
        } else {
            out << ",,,,,,,," << csv(line.note) << '\n';
        }
    }
    out << ",Total for " << cost.boards << (cost.boards == 1 ? " board" : " boards") << ",,,,,,,,,,,," << money(cost.total) << ',' << csv(cost.currency) << ",,"
        << (cost.unpriced > 0 ? csv(std::to_string(cost.unpriced) + " lines without a price") : std::string()) << '\n';
    out << ",One board,,,,,,,,,,,," << money(cost.perBoard) << ',' << csv(cost.currency) << ",,\n";
    return out.str();
}


// A fiducial is a mark for the machine camera, not a part to buy or place.
bool isFiducial(const Footprint& footprint) {
    const std::string& reference = footprint.reference;
    const bool named = reference.size() > 3 && (reference.compare(0, 3, "FID") == 0 || reference.compare(0, 3, "fid") == 0) &&
                       std::isdigit(static_cast<unsigned char>(reference[3]));
    const auto marked = footprint.fields.find("fiducial");
    if (footprint.name.compare(0, 8, "Fiducial") == 0) return true;
    return named || (marked != footprint.fields.end() && !marked->second.empty() && marked->second != "no");
}

std::string fiducialsCsv(const Board& board) {
    std::ostringstream out;
    bool any = false;
    for (const Footprint& footprint : board.footprints) {
        if (!isFiducial(footprint)) continue;
        if (!any) out << "Reference,X (mm),Y (mm),Side\n";
        any = true;
        out << csv(footprint.reference) << ',' << number(toMm(footprint.position.x)) << ',' << number(toMm(footprint.position.y)) << ','
            << (footprint.side == Side::Front ? "front" : "back") << '\n';
    }
    return out.str();
}

namespace {

std::vector<const Footprint*> placedParts(const Board& board) {
    std::vector<const Footprint*> parts;
    for (const Footprint& footprint : board.footprints) {
        const bool surfaceMount = std::any_of(footprint.pads.begin(), footprint.pads.end(),
                                              [](const Pad& pad) { return pad.type == PadType::Smd; });
        if (surfaceMount && !footprint.doNotPlace && !isFiducial(footprint) && !isNotPlaced(footprint)) {
            parts.push_back(&footprint);
        }
    }
    std::sort(parts.begin(), parts.end(), [](const Footprint* a, const Footprint* b) {
        return splitReference(a->reference) < splitReference(b->reference);
    });
    return parts;
}

// One word for a column of a .pos file: no spaces, never empty.
std::string word(const std::string& text) {
    std::string out;
    for (char c : text) {
        out += std::isspace(static_cast<unsigned char>(c)) ? '_' : c;
    }
    return out.empty() ? "-" : out;
}

}  // namespace

std::string placementPos(const Board& board, Side side) {
    std::ostringstream out;
    out << "### Footprint positions - created by ctrlBOARD " << CTRLBOARD_VERSION << " ###\n"
        << "## Unit = mm, Angle = deg.\n"
        << "## Side : " << (side == Side::Front ? "top" : "bottom") << "\n"
        << "# Ref     Val       Package                PosX       PosY       Rot  Side\n";
    for (const Footprint* part : placedParts(board)) {
        if (part->side != side) {
            continue;
        }
        double rotation = std::fmod(placementRotation(board, *part), 360.0);
        if (rotation < 0) {
            rotation += 360.0;
        }
        const Point at = placementPosition(board, *part);
        const double x = toMm(at.x) * (side == Side::Back ? -1.0 : 1.0);
        char line[512];
        // The numbers always carry a decimal point: OpenPnP expects one.
        std::snprintf(line, sizeof line, "%-9s %-9s %-22s %10.4f %10.4f %9.4f %s\n", word(part->reference).c_str(),
                      word(part->value).c_str(), word(part->name).c_str(), x == 0 ? 0.0 : x, toMm(at.y),
                      rotation, side == Side::Front ? "top" : "bottom");
        out << line;
    }
    out << "## End\n";
    return out.str();
}

namespace {

// PCBWay's own KiCad plugin (github.com/pcbway/PCBWay-Plug-in-for-Kicad) writes its bill of materials as
// Designator, Quantity, Value, Footprint, Package, MPN, DNP, Mount_Type - equal parts in one row, the
// designators parted by ", ", a part not placed in a row of its own - and its placement as pos_x, pos_y,
// rotation, side, designator, mpn, pack, footprint, value, mount_type in millimetres, Y up.
bool throughHole(const Footprint& footprint) {
    return std::none_of(footprint.pads.begin(), footprint.pads.end(), [](const Pad& pad) { return pad.type == PadType::Smd; });
}

std::string pcbwayBom(const Board& board) {
    std::map<std::tuple<std::string, std::string, std::string, std::string, std::string>, std::vector<std::string>> groups;
    for (const Footprint& footprint : board.footprints) {
        if (isFiducial(footprint) || footprint.pads.empty() || isNotPlaced(footprint)) continue;
        // A part not placed: a row of its own, keyed by its reference.
        groups[{footprint.doNotPlace ? footprint.reference : std::string(), footprint.value, footprint.name, field(footprint, "package"), field(footprint, "mpn")}].push_back(footprint.reference);
    }
    std::vector<std::pair<std::tuple<std::string, std::string, std::string, std::string, std::string>, std::vector<std::string>>> rows(groups.begin(), groups.end());
    for (auto& row : rows) {
        std::sort(row.second.begin(), row.second.end(), [](const std::string& a, const std::string& b) { return splitReference(a) < splitReference(b); });
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return splitReference(a.second.front()) < splitReference(b.second.front()); });
    std::ostringstream out;
    out << "Designator,Quantity,Value,Footprint,Package,MPN,DNP,Mount_Type\n";
    for (const auto& [key, references] : rows) {
        std::string list;
        for (const std::string& reference : references) list += (list.empty() ? "" : ", ") + reference;
        const Footprint* first = nullptr;
        for (const Footprint& footprint : board.footprints) {
            if (footprint.reference == references.front()) first = &footprint;
        }
        out << csv(list) << ',' << references.size() << ',' << csv(std::get<1>(key)) << ',' << csv(std::get<2>(key)) << ',' << csv(std::get<3>(key)) << ','
            << csv(std::get<4>(key)) << ',' << (std::get<0>(key).empty() ? "" : "Yes") << ',' << (first && throughHole(*first) ? "tht" : "smt") << '\n';
    }
    return out.str();
}

std::string pcbwayPlacement(const Board& board) {
    std::vector<const Footprint*> parts;
    for (const Footprint& footprint : board.footprints) {
        if (!footprint.doNotPlace && !isFiducial(footprint) && !footprint.pads.empty() && !isNotPlaced(footprint)) parts.push_back(&footprint);
    }
    std::sort(parts.begin(), parts.end(), [](const Footprint* a, const Footprint* b) { return splitReference(a->reference) < splitReference(b->reference); });
    std::ostringstream out;
    out << "pos_x,pos_y,rotation,side,designator,mpn,pack,footprint,value,mount_type\n";
    for (const Footprint* part : parts) {
        out << number(toMm(part->position.x)) << ',' << number(toMm(part->position.y)) << ',' << number(part->rotation) << ','
            << (part->side == Side::Front ? "top" : "bottom") << ',' << csv(part->reference) << ',' << csv(field(*part, "mpn")) << ',' << csv(field(*part, "package")) << ','
            << csv(part->name) << ',' << csv(part->value) << ',' << (throughHole(*part) ? "tht" : "smt") << '\n';
    }
    return out.str();
}

}  // namespace

std::string bomCsv(const Board& board, const std::string& maker) {
    if (maker == "pcbway") return pcbwayBom(board);
    if (maker != "jlcpcb") return bomCsv(board);
    const auto lcsc = [](const Footprint& footprint) {
        std::string number = field(footprint, "lcsc");
        if (number.empty()) {
            const std::string other = field(footprint, "supplier_pn");
            const bool looksLikeOne = other.size() > 1 && (other[0] == 'C' || other[0] == 'c') &&
                                      std::all_of(other.begin() + 1, other.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
            if (looksLikeOne) number = other;
        }
        return number;
    };
    std::map<std::tuple<std::string, std::string, std::string>, std::vector<std::string>> groups;
    for (const Footprint& footprint : board.footprints) {
        if (footprint.doNotPlace || isFiducial(footprint) || footprint.pads.empty() || isNotPlaced(footprint)) continue;
        groups[{footprint.value, footprint.name, lcsc(footprint)}].push_back(footprint.reference);
    }
    std::vector<std::pair<std::tuple<std::string, std::string, std::string>, std::vector<std::string>>> rows(groups.begin(), groups.end());
    for (auto& row : rows) {
        std::sort(row.second.begin(), row.second.end(), [](const std::string& a, const std::string& b) { return splitReference(a) < splitReference(b); });
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return splitReference(a.second.front()) < splitReference(b.second.front()); });
    std::ostringstream out;
    out << "Comment,Designator,Footprint,LCSC Part #\n";
    for (const auto& [key, references] : rows) {
        std::string list;
        for (const std::string& reference : references) list += (list.empty() ? "" : ",") + reference;
        out << csv(std::get<0>(key)) << ',' << csv(list) << ',' << csv(std::get<1>(key)) << ',' << csv(std::get<2>(key)) << '\n';
    }
    return out.str();
}

std::string placementCsv(const Board& board, const std::string& maker) {
    if (maker == "pcbway") return pcbwayPlacement(board);
    if (maker != "jlcpcb") return placementCsv(board);
    std::ostringstream out;
    out << "Designator,Mid X,Mid Y,Layer,Rotation\n";
    for (const Footprint* part : placedParts(board)) {
        const Point at = placementPosition(board, *part);
        out << csv(part->reference) << ',' << number(toMm(at.x)) << ',' << number(toMm(at.y)) << ','
            << (part->side == Side::Front ? "Top" : "Bottom") << ',' << number(placementRotation(board, *part)) << '\n';
    }
    return out.str();
}

std::string xlsxFromCsv(const std::string& text, const std::string& sheet) {
    // The rows of the table: commas outside quotes part the cells, two quotes inside quotes are one.
    std::vector<std::vector<std::string>> rows(1, std::vector<std::string>(1));
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted) {
            if (c == '"' && i + 1 < text.size() && text[i + 1] == '"') { rows.back().back() += '"'; ++i; }
            else if (c == '"') quoted = false;
            else rows.back().back() += c;
        } else if (c == '"') quoted = true;
        else if (c == ',') rows.back().emplace_back();
        else if (c == '\n') rows.emplace_back(1);
        else if (c != '\r') rows.back().back() += c;
    }
    if (rows.back().size() == 1 && rows.back()[0].empty()) rows.pop_back();
    const auto column = [](std::size_t index) {
        std::string name;
        for (std::size_t n = index + 1; n > 0; n = (n - 1) / 26) name.insert(name.begin(), static_cast<char>('A' + (n - 1) % 26));
        return name;
    };
    const auto isNumber = [](const std::string& cell) {
        if (cell.empty() || cell.size() > 15 || (cell.size() > 1 && cell[0] == '0' && cell[1] != '.')) return false;  // 0402 is a name
        std::size_t used = 0;
        try { (void)std::stod(cell, &used); } catch (const std::exception&) { return false; }
        return used == cell.size() && cell.find_first_not_of("0123456789.-") == std::string::npos;
    };
    std::ostringstream data;
    data << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
         << "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
         // The head row stays in place while the table scrolls.
         << "<sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews>";
    // Each column as wide as its longest cell, within reason.
    std::vector<std::size_t> widths;
    for (const std::vector<std::string>& row : rows) {
        if (row.size() > widths.size()) widths.resize(row.size(), 0);
        for (std::size_t c = 0; c < row.size(); ++c) {
            std::size_t letters = 0;
            for (const char ch : row[c]) letters += (static_cast<unsigned char>(ch) & 0xC0) != 0x80 ? 1 : 0;  // UTF-8: letters, not bytes
            widths[c] = std::max(widths[c], letters);
        }
    }
    if (!widths.empty()) {
        data << "<cols>";
        for (std::size_t c = 0; c < widths.size(); ++c)
            data << "<col min=\"" << c + 1 << "\" max=\"" << c + 1 << "\" width=\"" << std::clamp<std::size_t>(widths[c] + 2, 6, 60) << "\" customWidth=\"1\"/>";
        data << "</cols>";
    }
    data << "<sheetData>";
    for (std::size_t r = 0; r < rows.size(); ++r) {
        data << "<row r=\"" << r + 1 << "\">";
        for (std::size_t c = 0; c < rows[r].size(); ++c) {
            const std::string& cell = rows[r][c];
            if (cell.empty()) continue;
            if (r > 0 && isNumber(cell)) data << "<c r=\"" << column(c) << r + 1 << "\"><v>" << cell << "</v></c>";
            else data << "<c r=\"" << column(c) << r + 1 << "\"" << (r == 0 ? " s=\"1\"" : "") << " t=\"inlineStr\"><is><t xml:space=\"preserve\">" << xml(cell) << "</t></is></c>";
        }
        data << "</row>";
    }
    data << "</sheetData>";
    if (!rows.empty() && !widths.empty()) data << "<autoFilter ref=\"A1:" << column(widths.size() - 1) << rows.size() << "\"/>";
    data << "</worksheet>\n";
    const std::string head = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
    return zipArchive({
        {"[Content_Types].xml", head + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                                       "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                                       "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                                       "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
                                       "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
                                       "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
                                       "</Types>\n"},
        {"_rels/.rels", head + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                               "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
                               "</Relationships>\n"},
        {"xl/workbook.xml", head + "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
                                   "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets>"
                                   "<sheet name=\"" + xml(sheet) + "\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>\n"},
        {"xl/_rels/workbook.xml.rels", head + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                                              "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
                                              "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
                                              "</Relationships>\n"},
        // Two looks of a cell: plain, and the bold head on grey.
        {"xl/styles.xml", head + "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                                 "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font><font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
                                 "<fills count=\"3\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
                                 "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFE3E7ED\"/><bgColor indexed=\"64\"/></patternFill></fill></fills>"
                                 "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
                                 "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
                                 "<cellXfs count=\"2\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
                                 "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\"/></cellXfs>"
                                 "</styleSheet>\n"},
        {"xl/worksheets/sheet1.xml", data.str()},
    });
}

std::map<std::string, std::string> assemblyExtras(const Board& board, const std::string& name) {
    return {{name + "-bom.xlsx", xlsxFromCsv(bomCsv(board), "BOM")},
            {name + "-bom-jlcpcb.csv", bomCsv(board, "jlcpcb")},
            {name + "-cpl-jlcpcb.csv", placementCsv(board, "jlcpcb")},
            {name + "-bom-pcbway.csv", bomCsv(board, "pcbway")},
            {name + "-pos-pcbway.csv", placementCsv(board, "pcbway")}};
}

std::map<std::string, double> jlcpcbPlacementRotations() {
    // From the table of JLCKicadTools by Matthew Lai (GPL-3.0, github.com/matthewlai/JLCKicadTools,
    // cpl_rotations_db.csv), for KiCad's footprint names: its patterns written as names with a star; the two
    // rows that also move the part are here with their turn, their move in jlcpcbPlacementOffsets.
    return {
        {"USB_C_Receptacle_XKB_U262-16XN-4BVC11*", 0},
        {"PinHeader_2x05_P1.27mm_Vertical*", 90},
        {"R_Array_Convex_*", 90},
        {"R_Array_Concave_*", 90},
        {"SOT-223*", 180},
        {"SOT-23*", -90},
        {"SOT-89*", 180},
        {"TSOT-23*", 180},
        {"SOT-353*", 180},
        {"SOT-363*", 180},
        {"LQFP-*", 270},
        {"TQFP-*", 270},
        {"SOP-4_*", 0},
        {"SOP-*", 270},
        {"SOP-18_*", 0},
        {"TSSOP-*", 270},
        {"SSOP-*", 270},
        {"DFN-*", 270},
        {"SOIC-*", 270},
        {"VSSOP-8_3.0x3.0mm_P0.65mm*", 270},
        {"VSSOP-8_*", 180},
        {"VSSOP-10_*", 270},
        {"VSON-8_*", 270},
        {"TSOP-6*", 270},
        {"UDFN-10*", 270},
        {"USON-10*", 270},
        {"TDSON-8-1*", 270},
        {"CP_EIA-*", 180},
        {"CP_Elec_8x5.4*", 180},
        {"CP_Elec_8x10.5*", 180},
        {"CP_Elec_6.3x7.7*", 180},
        {"CP_Elec_8x6.7*", 180},
        {"CP_Elec_8x10*", 180},
        {"CP_Elec_10x10*", 180},
        {"QFN-16-*", 270},
        {"QFN-16_*", 270},
        {"VQFN-16-*", 270},
        {"VQFN-16_*", 270},
        {"QFN-20-*", 270},
        {"QFN-20_*", 270},
        {"VQFN-20-*", 270},
        {"VQFN-20_*", 270},
        {"QFN-24-*", 270},
        {"QFN-24_*", 270},
        {"VQFN-24-*", 270},
        {"VQFN-24_*", 270},
        {"QFN-28-*", 270},
        {"QFN-28_*", 270},
        {"VQFN-28-*", 270},
        {"VQFN-28_*", 270},
        {"QFN-40-*", 270},
        {"QFN-40_*", 270},
        {"VQFN-40-*", 270},
        {"VQFN-40_*", 270},
        {"Bosch_LGA-8_2x2.5mm_P0.65mm_ClockwisePinNumbering*", 90},
        {"PowerPAK_SO-8_Single*", 270},
        {"HTSSOP-28-1EP_4.4x9.7mm*", 270},
        {"PUIAudio_SMT_0825_S_4_R*", 270},
        {"USB_C_Receptacle_HRO_TYPE-C-31-M-12*", 180},
        {"ESP32-W*", 270},
        {"SOIC127P798X216-8N*", -90},
        {"SW_DIP_SPSTx01_Slide_Copal_CHS-01B_W7.62mm_P1.27mm*", -180},
        {"BatteryHolder_Keystone_1060_1x2032*", -180},
        {"SO-14*", -90},
        {"HTSSOP-*", 270},
        {"Relay_DPDT_Omron_G6K-2F-Y*", 270},
        {"RP2040-QFN-56*", 270},
        {"TO-277*", 90},
        {"SW_SPST_B3*", 90},
        {"Transformer_Ethernet_Pulse_HX0068ANL*", 270},
        {"JST_GH_SM*", 180},
        {"JST_PH_S*", 180},
        {"Diodes_PowerDI3333-8*", 270},
        {"Quectel_L80-R*", 270},
        {"SC-74-6*", 180},
        {"SOT-143*", 180},
        {"LED_WS2812B-2020_PLCC4_2.0x2.0mm*", 90},
        {"WSON-8-1EP_6x5mm_P1.27mm*", -90}};
}

std::map<std::string, Point> jlcpcbPlacementOffsets() {
    // The same table, its columns Offset X and Offset Y (mm, in the frame of KiCad's position file).
    return {{"USB_C_Receptacle_XKB_U262-16XN-4BVC11*", {fromMm(1.44), 0}},
            {"PinHeader_2x05_P1.27mm_Vertical*", {fromMm(2.54), fromMm(0.635)}}};
}

namespace {
// The row of a table whose key fits the footprint best: the name itself, or the longest beginning with a star.
template <typename Value>
const Value* bestRow(const std::map<std::string, Value>& table, const Footprint& footprint) {
    const Value* found = nullptr;
    std::size_t best = 0;
    for (const auto& [key, value] : table) {
        const bool start = !key.empty() && key.back() == '*';
        const std::string stem = start ? key.substr(0, key.size() - 1) : key;
        const bool fits = start ? footprint.name.compare(0, stem.size(), stem) == 0 : footprint.name == key;
        if (fits && key.size() + 1 > best) {
            best = key.size() + 1;
            found = &value;
        }
    }
    return found;
}
}  // namespace

Point placementPosition(const Board& board, const Footprint& footprint) {
    const Point* offset = bestRow(board.placementOffsets, footprint);
    if (!offset || (offset->x == 0 && offset->y == 0)) return footprint.position;
    // As a pad at that offset would lie: turned with the part, mirrored on the back.
    Pad at;
    at.offset = *offset;
    return padPosition(footprint, at);
}

double placementRotation(const Board& board, const Footprint& footprint) {
    const double* row = bestRow(board.placementRotations, footprint);
    const double extra = row ? *row : 0;
    const double rotation = std::fmod(placementRotation(footprint) + extra, 360.0);
    return rotation < 0 ? rotation + 360.0 : rotation;
}

double placementRotation(const Footprint& footprint) {
    double rotation = footprint.rotation;
    const auto correction = footprint.fields.find("placement_rotation");
    if (correction != footprint.fields.end()) {
        try {
            rotation += std::stod(correction->second);
        } catch (const std::exception&) {
            // not a number: no correction
        }
    }
    rotation = std::fmod(rotation, 360.0);
    return rotation < 0 ? rotation + 360.0 : rotation;
}

std::string ipcD356(const Board& board) {
    // Net names longer than the 14 places of the format get short names, listed at the top.
    std::map<int, std::string> shortName;
    std::ostringstream names;
    int aliases = 0;
    const auto netName = [&](int net) -> std::string {
        if (net <= 0 || net >= static_cast<int>(board.nets.size())) return "N/C";
        const auto known = shortName.find(net);
        if (known != shortName.end()) return known->second;
        std::string name = board.nets[static_cast<std::size_t>(net)].name;
        if (name.size() > 14) {
            char alias[16];
            std::snprintf(alias, sizeof alias, "NNAME%05d", ++aliases);
            names << "P  " << alias << " " << name << "\n";
            name = alias;
        }
        return shortName[net] = name;
    };
    const auto field = [](std::string text, std::size_t width) {
        text.resize(width, ' ');
        return text;
    };
    const auto micro = [](Coord value) { return static_cast<long long>(std::llround(static_cast<double>(value) / 1000.0)); };
    std::ostringstream records;
    const auto record = [&](bool hole, int net, const std::string& reference, const std::string& pin, Coord drill, bool plated, int access, Point at,
                            Coord width, Coord height, double rotation) {
        char line[96];
        std::string holePart = "         ";  // no hole: the places stay empty
        if (hole) {
            char text[16];
            std::snprintf(text, sizeof text, "D%04lld%cA%02d", std::min(9999LL, micro(drill)), plated ? 'P' : 'U', access);
            holePart = text;
        } else {
            char text[16];
            std::snprintf(text, sizeof text, "      A%02d", access);
            holePart = text;
        }
        std::snprintf(line, sizeof line, "%s%s   %s-%s %sX%+07lldY%+07lldX%04lldY%04lldR%03d S0", hole ? "317" : "327", field(netName(net), 14).c_str(),
                      field(reference, 6).c_str(), field(pin, 4).c_str(), holePart.c_str(), micro(at.x), micro(at.y), std::min(9999LL, micro(width)),
                      std::min(9999LL, micro(height)), static_cast<int>(std::llround(rotation)) % 360);
        records << line << "\n";
    };
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.type == PadType::Mechanical) continue;
            const bool hole = pad.type == PadType::ThroughHole;
            const int layer = padLayer(board, footprint, pad);
            record(hole, pad.net, footprint.reference, pad.name, pad.drill, true, hole ? 0 : layer == 0 ? 1 : board.copperLayers, padPosition(footprint, pad),
                   pad.width, pad.height, padRotation(footprint, pad));
        }
    }
    for (const Via& via : board.vias) {
        // A via through the board can be probed from both faces; a blind one only from the face it
        // reaches; a buried one from neither, so the tester is told nothing of it.
        const bool front = viaOnLayer(board, via, 0), back = viaOnLayer(board, via, board.copperLayers - 1);
        if (!front && !back) continue;
        record(true, via.net, "VIA", "", via.drill, true, front && back ? 0 : front ? 1 : board.copperLayers, via.position, via.diameter, 0, 0);
    }
    std::ostringstream out;
    out << "C  IPC-D-356 netlist of " << board.name << ", written by ctrlBOARD\n"
        << "P  JOB " << board.name << "\n"
        << "P  CODE 00\n"
        << "P  UNITS CUST 1\n"   // millimetres, 0.001 mm
        << "P  DIM   N\n"
        << names.str() << records.str() << "999\n";
    return out.str();
}

std::string zipArchive(const std::map<std::string, std::string>& files) {
    // CRC-32 as ZIP wants it.
    static const auto table = [] {
        std::array<std::uint32_t, 256> made{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            made[i] = c;
        }
        return made;
    }();
    const auto crc = [&](const std::string& data) {
        std::uint32_t c = 0xFFFFFFFFu;
        for (unsigned char byte : data) c = table[(c ^ byte) & 0xFF] ^ (c >> 8);
        return c ^ 0xFFFFFFFFu;
    };
    std::string out, directory;
    const auto put16 = [](std::string& to, std::uint32_t value) {
        to.push_back(static_cast<char>(value & 0xFF));
        to.push_back(static_cast<char>((value >> 8) & 0xFF));
    };
    const auto put32 = [&](std::string& to, std::uint32_t value) {
        put16(to, value & 0xFFFF);
        put16(to, value >> 16);
    };
    std::uint32_t count = 0;
    for (const auto& [name, content] : files) {
        const std::uint32_t sum = crc(content), size = static_cast<std::uint32_t>(content.size()), at = static_cast<std::uint32_t>(out.size());
        // The header of the file, then the file as it is.
        put32(out, 0x04034b50);
        put16(out, 20); put16(out, 0); put16(out, 0);      // version, flags, stored
        put16(out, 0); put16(out, 0x21);                    // time 00:00, date 1980-01-01
        put32(out, sum); put32(out, size); put32(out, size);
        put16(out, static_cast<std::uint32_t>(name.size())); put16(out, 0);
        out += name;
        out += content;
        put32(directory, 0x02014b50);
        put16(directory, 20); put16(directory, 20); put16(directory, 0); put16(directory, 0);
        put16(directory, 0); put16(directory, 0x21);
        put32(directory, sum); put32(directory, size); put32(directory, size);
        put16(directory, static_cast<std::uint32_t>(name.size())); put16(directory, 0); put16(directory, 0);
        put16(directory, 0); put16(directory, 0); put32(directory, 0);
        put32(directory, at);
        directory += name;
        ++count;
    }
    const std::uint32_t start = static_cast<std::uint32_t>(out.size());
    out += directory;
    put32(out, 0x06054b50);
    put16(out, 0); put16(out, 0); put16(out, count); put16(out, count);
    put32(out, static_cast<std::uint32_t>(directory.size())); put32(out, start);
    put16(out, 0);
    return out;
}

namespace {

std::uint32_t zipCrc(const std::string& data) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> made{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            made[i] = c;
        }
        return made;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (unsigned char byte : data) c = table[(c ^ byte) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// Inflate as RFC 1951 tells it: bits taken from the low end of each byte, Huffman codes canonical.
class Inflater {
public:
    Inflater(const std::string& data, std::size_t most) : m_data(data), m_most(most) {}
    std::string run() {
        bool last = false;
        while (!last) {
            last = bits(1) != 0;
            const int type = bits(2);
            if (type == 0) stored();
            else if (type == 1) fixed();
            else if (type == 2) dynamic();
            else throw std::runtime_error("Broken deflate stream (block type 3)");
        }
        return m_out;
    }

private:
    struct Huffman {
        std::array<short, 16> count{};
        std::vector<short> symbol;
    };
    const std::string& m_data;
    std::size_t m_at = 0;
    std::uint32_t m_bits = 0;
    int m_have = 0;
    std::string m_out;
    std::size_t m_most;   // a few bytes can stand for a thousand times as many
    void room(std::size_t more) const {
        if (more > m_most - m_out.size()) throw std::runtime_error("The packed file is larger than it says");
    }

    int bits(int need) {
        while (m_have < need) {
            if (m_at >= m_data.size()) throw std::runtime_error("Broken deflate stream (it ends too soon)");
            m_bits |= static_cast<std::uint32_t>(static_cast<unsigned char>(m_data[m_at++])) << m_have;
            m_have += 8;
        }
        const int value = static_cast<int>(m_bits & ((1u << need) - 1));
        m_bits >>= need;
        m_have -= need;
        return value;
    }
    static Huffman build(const short* lengths, int n) {
        Huffman h;
        h.symbol.assign(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n; ++i) ++h.count[static_cast<std::size_t>(lengths[i])];
        h.count[0] = 0;
        std::array<short, 16> offset{};
        for (int len = 1; len < 15; ++len) offset[static_cast<std::size_t>(len + 1)] = static_cast<short>(offset[static_cast<std::size_t>(len)] + h.count[static_cast<std::size_t>(len)]);
        for (int i = 0; i < n; ++i) {
            if (lengths[i] != 0) h.symbol[static_cast<std::size_t>(offset[static_cast<std::size_t>(lengths[i])]++)] = static_cast<short>(i);
        }
        return h;
    }
    int decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; ++len) {
            code |= bits(1);
            const int count = h.count[static_cast<std::size_t>(len)];
            if (code - count < first) return h.symbol[static_cast<std::size_t>(index + (code - first))];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        throw std::runtime_error("Broken deflate stream (no such code)");
    }
    void stored() {
        m_bits = 0;
        m_have = 0;   // to the next whole byte
        if (m_at + 4 > m_data.size()) throw std::runtime_error("Broken deflate stream (stored block)");
        const auto byte = [&](std::size_t i) { return static_cast<unsigned>(static_cast<unsigned char>(m_data[i])); };
        const unsigned length = byte(m_at) | (byte(m_at + 1) << 8), check = byte(m_at + 2) | (byte(m_at + 3) << 8);
        if ((length ^ 0xFFFFu) != check) throw std::runtime_error("Broken deflate stream (stored length)");
        m_at += 4;
        if (m_at + length > m_data.size()) throw std::runtime_error("Broken deflate stream (stored block ends too soon)");
        room(length);
        m_out.append(m_data, m_at, length);
        m_at += length;
    }
    void codes(const Huffman& lengthCodes, const Huffman& distanceCodes) {
        static const short base[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const short extra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const int distanceBase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const short distanceExtra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int symbol = decode(lengthCodes);
            if (symbol < 256) {
                room(1);
                m_out.push_back(static_cast<char>(symbol));
            } else if (symbol == 256) {
                return;
            } else {
                symbol -= 257;
                if (symbol >= 29) throw std::runtime_error("Broken deflate stream (length code)");
                const int length = base[symbol] + bits(extra[symbol]);
                const int d = decode(distanceCodes);
                if (d >= 30) throw std::runtime_error("Broken deflate stream (distance code)");
                const std::size_t distance = static_cast<std::size_t>(distanceBase[d] + bits(distanceExtra[d]));
                if (distance > m_out.size()) throw std::runtime_error("Broken deflate stream (distance too far back)");
                room(static_cast<std::size_t>(length));
                for (int i = 0; i < length; ++i) m_out.push_back(m_out[m_out.size() - distance]);
            }
        }
    }
    void fixed() {
        static const auto tables = [] {
            short lengths[288 + 30];
            int i = 0;
            for (; i < 144; ++i) lengths[i] = 8;
            for (; i < 256; ++i) lengths[i] = 9;
            for (; i < 280; ++i) lengths[i] = 7;
            for (; i < 288; ++i) lengths[i] = 8;
            for (int k = 0; k < 30; ++k) lengths[288 + k] = 5;
            return std::make_pair(build(lengths, 288), build(lengths + 288, 30));
        }();
        codes(tables.first, tables.second);
    }
    void dynamic() {
        static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int literals = bits(5) + 257, distances = bits(5) + 1, codeLengths = bits(4) + 4;
        if (literals > 286 || distances > 30) throw std::runtime_error("Broken deflate stream (too many codes)");
        short lengths[320] = {};
        for (int i = 0; i < codeLengths; ++i) lengths[order[i]] = static_cast<short>(bits(3));
        const Huffman lengthCode = build(lengths, 19);
        int index = 0;
        while (index < literals + distances) {
            int symbol = decode(lengthCode);
            if (symbol < 16) {
                lengths[index++] = static_cast<short>(symbol);
                continue;
            }
            short value = 0;
            int repeat;
            if (symbol == 16) {
                if (index == 0) throw std::runtime_error("Broken deflate stream (repeat with nothing before)");
                value = lengths[index - 1];
                repeat = 3 + bits(2);
            } else if (symbol == 17) {
                repeat = 3 + bits(3);
            } else {
                repeat = 11 + bits(7);
            }
            if (index + repeat > literals + distances) throw std::runtime_error("Broken deflate stream (too many lengths)");
            while (repeat--) lengths[index++] = value;
        }
        if (lengths[256] == 0) throw std::runtime_error("Broken deflate stream (no end code)");
        codes(build(lengths, literals), build(lengths + literals, distances));
    }
};

}  // namespace

std::string inflateRaw(const std::string& data, std::size_t most) { return Inflater(data, std::min(most, core::ImportLimits::unpackedBytes)).run(); }

std::map<std::string, std::string> readZipArchive(const std::string& archive) {
    const auto u16 = [&](std::size_t at) -> std::uint32_t {
        if (at + 2 > archive.size()) throw std::runtime_error("This ZIP archive is cut short");
        return static_cast<unsigned char>(archive[at]) | (static_cast<std::uint32_t>(static_cast<unsigned char>(archive[at + 1])) << 8);
    };
    const auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16); };
    // The end record lies in the last 64 kB (after it only a comment).
    std::size_t end = std::string::npos;
    if (archive.size() >= 22) {
        const std::size_t lowest = archive.size() > 22 + 65535 ? archive.size() - 22 - 65535 : 0;
        for (std::size_t at = archive.size() - 22 + 1; at-- > lowest;) {
            if (u32(at) == 0x06054b50) {
                end = at;
                break;
            }
        }
    }
    if (end == std::string::npos) throw std::runtime_error("This is no ZIP archive");
    const std::uint32_t count = u16(end + 10);
    std::size_t at = u32(end + 16);
    std::size_t unpacked = 0;
    std::map<std::string, std::string> files;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (u32(at) != 0x02014b50) throw std::runtime_error("The list of files of this ZIP archive is broken");
        const std::uint32_t flags = u16(at + 8), method = u16(at + 10), sum = u32(at + 16), packed = u32(at + 20), size = u32(at + 24);
        const std::uint32_t nameLength = u16(at + 28), extraLength = u16(at + 30), commentLength = u16(at + 32), local = u32(at + 42);
        if (at + 46 + nameLength > archive.size()) throw std::runtime_error("The list of files of this ZIP archive is broken");
        std::string name = archive.substr(at + 46, nameLength);
        at += 46 + nameLength + extraLength + commentLength;
        std::replace(name.begin(), name.end(), '\\', '/');
        if (name.empty() || name.back() == '/' || (flags & 1) || (method != 0 && method != 8)) continue;
        if (u32(local) != 0x04034b50) continue;
        const std::size_t data = local + 30 + u16(local + 26) + u16(local + 28);
        if (data + packed > archive.size()) continue;
        // The same bytes may be listed as many files; what counts is what they take unpacked.
        unpacked += size;
        if (unpacked > core::ImportLimits::unpackedBytes) throw std::runtime_error("The files of this ZIP archive are too large unpacked");
        std::string content;
        try {
            content = method == 0 ? archive.substr(data, packed) : inflateRaw(archive.substr(data, packed), size);
        } catch (const std::exception&) {
            continue;
        }
        if (content.size() != size || zipCrc(content) != sum) continue;
        files[name] = std::move(content);
    }
    return files;
}

std::string placementCsv(const Board& board) {
    const std::vector<const Footprint*> parts = placedParts(board);
    std::ostringstream out;
    out << "Reference,Value,Footprint,X (mm),Y (mm),Rotation,Side\n";
    for (const Footprint* part : parts) {
        const Point at = placementPosition(board, *part);
        out << csv(part->reference) << ',' << csv(part->value) << ',' << csv(part->name) << ','
            << number(toMm(at.x)) << ',' << number(toMm(at.y)) << ','
            << number(placementRotation(board, *part)) << ',' << (part->side == Side::Front ? "front" : "back") << '\n';
    }
    return out.str();
}

std::string spiceValue(const std::string& value) {
    // digits, then one letter that is a multiplier or R, then maybe more digits: 4k7, 4R7, 2u2
    std::string text;
    for (char c : value) {
        if (c != ' ') text += c;
    }
    for (const char* micro : {"\xC2\xB5", "\xCE\xBC"}) {  // the micro sign and the Greek mu
        const std::size_t at = text.find(micro);
        if (at != std::string::npos) text.replace(at, 2, "u");
    }
    std::size_t digits = 0;
    while (digits < text.size() && (std::isdigit(static_cast<unsigned char>(text[digits])) || text[digits] == '.')) ++digits;
    if (digits == 0 || digits == text.size()) {
        return text;
    }
    const std::string whole = text.substr(0, digits);
    const char letter = text[digits];
    std::size_t after = digits + 1;
    std::string fraction;
    while (after < text.size() && std::isdigit(static_cast<unsigned char>(text[after]))) fraction += text[after++];
    std::string multiplier;
    switch (letter) {
        case 'R': case 'r': case 'E': multiplier = ""; break;
        case 'M': multiplier = "Meg"; break;
        case 'k': case 'K': multiplier = "k"; break;
        case 'm': multiplier = "m"; break;
        case 'u': multiplier = "u"; break;
        case 'n': multiplier = "n"; break;
        case 'p': multiplier = "p"; break;
        case 'G': multiplier = "G"; break;
        default: return text;  // not a number with a multiplier: a model name, left as it is
    }
    if (whole.find('.') != std::string::npos && !fraction.empty()) {
        return text;
    }
    return whole + (fraction.empty() ? "" : "." + fraction) + multiplier;
}

std::string spiceNetlist(const core::Schematic& schematic, const std::string& title, const std::string& extra) {
    const core::Schematic flat = core::flattenSchematic(schematic);
    const core::SchConnectivity nets = core::findSchematicNets(schematic);
    const auto node = [](const std::string& name) { return spiceNode(name); };
    std::map<std::pair<std::string, std::string>, std::string> nodeOf;
    for (const core::SchNet& net : nets.nets) {
        for (const auto& pin : net.pins) nodeOf[pin] = node(net.name);
    }
    // The pins of each part, all its units together, in the order of their numbers.
    struct Part {
        const core::SchSymbol* symbol = nullptr;
        std::vector<std::string> pins;
    };
    std::map<std::string, Part> parts;
    std::vector<std::string> order;
    for (const core::SchSymbol& symbol : flat.symbols) {
        if (symbol.reference.empty() || symbol.reference.front() == '#' || symbol.symbol.power) continue;
        Part& part = parts[symbol.reference];
        if (!part.symbol) {
            part.symbol = &symbol;
            order.push_back(symbol.reference);
        }
        for (const core::SymbolPin& pin : symbol.symbol.pins) {
            if ((pin.unit == 0 || pin.unit == symbol.unit || symbol.symbol.units <= 1) &&
                std::find(part.pins.begin(), part.pins.end(), pin.number) == part.pins.end()) {
                part.pins.push_back(pin.number);
            }
        }
    }
    const auto numberLess = [](const std::string& a, const std::string& b) {
        const bool na = !a.empty() && std::all_of(a.begin(), a.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
        const bool nb = !b.empty() && std::all_of(b.begin(), b.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
        if (na && nb) return a.size() != b.size() ? a.size() < b.size() : a < b;
        return na != nb ? na : a < b;
    };
    std::ostringstream out;
    out << "* " << (title.empty() ? "ctrlBOARD" : title) << "\n";
    // The models the parts bring with them (field spice_lib: the text of a .subckt or a .model), each once.
    std::vector<std::string> libraries;
    for (const std::string& reference : order) {
        const auto found = parts[reference].symbol->fields.find("spice_lib");
        if (found == parts[reference].symbol->fields.end() || found->second.empty()) continue;
        if (std::find(libraries.begin(), libraries.end(), found->second) == libraries.end()) libraries.push_back(found->second);
    }
    for (const std::string& library : libraries) {
        out << library << (library.back() == '\n' ? "" : "\n");
    }
    for (const std::string& reference : order) {
        Part& part = parts[reference];
        const core::SchSymbol& symbol = *part.symbol;
        const auto field = [&](const char* name) {
            const auto found = symbol.fields.find(name);
            return found == symbol.fields.end() ? std::string() : found->second;
        };
        if (field("spice") == "skip" || symbol.doNotPlace) {
            out << "* " << reference << " left out\n";
            continue;
        }
        std::vector<std::string> pins = part.pins;
        std::sort(pins.begin(), pins.end(), numberLess);
        if (!field("spice_pins").empty()) {
            pins.clear();
            std::istringstream given(field("spice_pins"));
            for (std::string pin; given >> pin;) pins.push_back(pin);
        }
        // The kind of element: the field spice_primitive (as KiCad's Spice_Primitive: "X" for a subcircuit, "M"
        // for a MOSFET), else the first letter of the reference.
        const std::string primitive = field("spice_primitive");
        const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(primitive.empty() ? reference.front() : primitive.front())));
        const bool element = std::string("RCLDQMVIJKSWTEFGHB").find(kind) != std::string::npos && !(kind == 'J' || kind == 'S' || kind == 'W' || kind == 'T');
        const std::string model = field("spice_model");
        if (!element && model.empty()) {
            out << "* " << reference << " " << symbol.value << ": no SPICE element; give it a field spice_model to make it a subcircuit\n";
            continue;
        }
        const char first = static_cast<char>(std::toupper(static_cast<unsigned char>(reference.front())));
        out << (!element ? (first == 'X' ? "" : "X") : first == kind ? "" : std::string(1, kind)) << reference;
        for (const std::string& pin : pins) {
            const auto found = nodeOf.find({reference, pin});
            out << " " << (found == nodeOf.end() ? "NC_" + reference + "_" + pin : found->second);
        }
        const bool passive = kind == 'R' || kind == 'C' || kind == 'L';
        out << " " << (!model.empty() ? model : passive ? spiceValue(symbol.value) : symbol.value) << "\n";
    }
    if (!extra.empty()) {
        out << extra << (extra.back() == '\n' ? "" : "\n");
    }
    out << ".end\n";
    return out.str();
}

std::string boardDxf(const Board& board) {
    std::ostringstream body;
    std::set<std::string> layers;
    const auto mm = [](Coord v) { return number(toMm(v)); };
    const auto line = [&](const std::string& layer, Point a, Point b) {
        layers.insert(layer);
        body << "0\nLINE\n8\n" << layer << "\n10\n" << mm(a.x) << "\n20\n" << mm(a.y) << "\n11\n" << mm(b.x) << "\n21\n" << mm(b.y) << "\n";
    };
    const auto circle = [&](const std::string& layer, Point centre, Coord radius) {
        layers.insert(layer);
        body << "0\nCIRCLE\n8\n" << layer << "\n10\n" << mm(centre.x) << "\n20\n" << mm(centre.y) << "\n40\n" << mm(radius) << "\n";
    };
    const auto closed = [&](const std::string& layer, const std::vector<Point>& corners) {
        for (std::size_t i = 0; i < corners.size(); ++i) line(layer, corners[i], corners[(i + 1) % corners.size()]);
    };
    if (board.outline.size() >= 3) closed("Edge.Cuts", board.outline);
    for (const std::vector<Point>& cutout : board.cutouts) {
        if (cutout.size() >= 3) closed("Edge.Cuts", cutout);
    }
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.drill <= 0) continue;
            const PadHole hole = padHole(footprint, pad);
            if (!hole.slot()) {
                circle("Drill", hole.a, hole.width / 2);
                continue;
            }
            // A slot: its two long sides and two half circles at the ends.
            const double dx = static_cast<double>(hole.b.x - hole.a.x), dy = static_cast<double>(hole.b.y - hole.a.y), len = std::hypot(dx, dy);
            const double r = static_cast<double>(hole.width) / 2, nx = -dy / len * r, ny = dx / len * r;
            const auto at = [](Point p, double ox, double oy) { return Point{p.x + toCoord(ox), p.y + toCoord(oy)}; };
            line("Drill", at(hole.a, nx, ny), at(hole.b, nx, ny));
            line("Drill", at(hole.a, -nx, -ny), at(hole.b, -nx, -ny));
            const double base = std::atan2(dy, dx);
            for (int end = 0; end < 2; ++end) {
                const Point c = end ? hole.b : hole.a;
                const double from = base + (end ? -1.5707963267948966 : 1.5707963267948966);
                for (int i = 0; i < 16; ++i) {
                    const double t0 = from + 3.141592653589793 * i / 16, t1 = from + 3.141592653589793 * (i + 1) / 16;
                    line("Drill", at(c, r * std::cos(t0), r * std::sin(t0)), at(c, r * std::cos(t1), r * std::sin(t1)));
                }
            }
        }
    }
    for (const Via& via : board.vias) circle("Drill", via.position, via.drill / 2);
    for (const PlacedGraphic& placed : placedGraphics(board)) {
        const FootprintGraphic& graphic = *placed.graphic;
        const std::string layer = drawLayerName(graphic.layer, placed.back);
        switch (graphic.kind) {
            case FootprintGraphic::Kind::Line:
                if (placed.points.size() >= 2) line(layer, placed.points[0], placed.points[1]);
                break;
            case FootprintGraphic::Kind::Arc: {
                // A true arc: DXF runs it counter-clockwise from its first angle to its second.
                Point centre;
                Coord radius = 0;
                bool clockwise = false;
                if (arcOfPath(placed.points, centre, radius, clockwise)) {
                    const Point from = clockwise ? placed.points.back() : placed.points.front(), to = clockwise ? placed.points.front() : placed.points.back();
                    const auto angle = [&](Point p) {
                        double degrees = std::atan2(static_cast<double>(p.y - centre.y), static_cast<double>(p.x - centre.x)) * 180.0 / 3.14159265358979323846;
                        return degrees < 0 ? degrees + 360.0 : degrees;
                    };
                    layers.insert(layer);
                    char angles[64];
                    std::snprintf(angles, sizeof angles, "50\n%.6f\n51\n%.6f\n", angle(from), angle(to));
                    body << "0\nARC\n8\n" << layer << "\n10\n" << mm(centre.x) << "\n20\n" << mm(centre.y) << "\n40\n" << mm(radius) << "\n" << angles;
                } else {
                    for (std::size_t i = 1; i < placed.points.size(); ++i) line(layer, placed.points[i - 1], placed.points[i]);
                }
                break;
            }
            case FootprintGraphic::Kind::Circle:
                if (!placed.points.empty()) circle(layer, placed.points[0], graphic.radius);
                break;
            case FootprintGraphic::Kind::Polygon:
                if (placed.points.size() >= 2) closed(layer, placed.points);
                break;
            case FootprintGraphic::Kind::Text:
                // Written with the same strokes as on the board, so it looks the same in any program.
                for (const auto& [from, to] : placedTextStrokes(placed)) line(layer, from, to);
                break;
        }
    }
    std::ostringstream out;
    // The header says millimetres; the table names the layers so that a reader shows them apart.
    out << "0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1009\n9\n$INSUNITS\n70\n4\n9\n$MEASUREMENT\n70\n1\n0\nENDSEC\n";
    out << "0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLTYPE\n70\n1\n0\nLTYPE\n2\nCONTINUOUS\n70\n0\n3\nSolid line\n72\n65\n73\n0\n40\n0.0\n0\nENDTAB\n"
        << "0\nTABLE\n2\nLAYER\n70\n" << layers.size() << "\n";
    int colour = 1;
    for (const std::string& layer : layers) {
        out << "0\nLAYER\n2\n" << layer << "\n70\n0\n62\n" << (layer == "Edge.Cuts" ? 7 : 1 + colour++ % 6) << "\n6\nCONTINUOUS\n";
    }
    out << "0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n" << body.str() << "0\nENDSEC\n0\nEOF\n";
    return out.str();
}

}  // namespace ctrlboard::io
