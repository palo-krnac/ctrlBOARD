#include "ctrlboard/io/Outputs.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <tuple>
#include <vector>

#include "ctrlboard/core/Copper.h"

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

std::string number(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.4f", value);
    std::string text = buffer;
    text.erase(text.find_last_not_of('0') + 1);
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    return text == "-0" ? "0" : text;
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

// Front copper red, back copper blue, inner layers in between.
const char* layerColour(int layer, int layers) {
    static const char* inner[] = {"#c2a000", "#2e9e4f", "#b05cc8", "#d97a1e"};
    if (layer == 0) return "#d0312d";
    if (layer == layers - 1) return "#2f6fd6";
    return inner[(layer - 1) % 4];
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
    svg << "<rect width=\"100%\" height=\"100%\" fill=\"#10141a\"/>\n";

    if (board.outline.size() >= 3) {
        svg << "<polygon fill=\"#16301f\" stroke=\"#e8d44d\" stroke-width=\"0.1\" points=\"";
        for (Point p : board.outline) svg << X(static_cast<double>(p.x)) << ',' << Y(static_cast<double>(p.y)) << ' ';
        svg << "\"/>\n";
    }

    // Back layer first, so the front is drawn on top.
    for (int layer = board.copperLayers - 1; layer >= 0; --layer) {
        svg << "<g id=\"" << board.layerName(layer) << "\" fill=\"" << layerColour(layer, board.copperLayers)
            << "\" stroke=\"" << layerColour(layer, board.copperLayers) << "\" opacity=\"0.85\">\n";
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
            if (s.kind == Shape::Kind::Rect) {
                svg << "<rect stroke=\"none\" x=\"" << X(s.a.x) << "\" y=\"" << Y(s.b.y) << "\" width=\""
                    << number((s.b.x - s.a.x) / 1e6) << "\" height=\"" << number((s.b.y - s.a.y) / 1e6) << "\"/>\n";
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
        const char* colour = item.kind == CopperItem::Kind::Via ? "#c8c8c8" : "#d9a520";
        double drill = 0;
        Vec2 centre = {(s.min().x + s.max().x) / 2, (s.min().y + s.max().y) / 2};
        if (item.kind == CopperItem::Kind::Via) {
            drill = static_cast<double>(board.vias[item.index].drill);
        } else {
            drill = static_cast<double>(board.footprints[item.index].pads[item.padIndex].drill);
        }
        if (s.kind == Shape::Kind::Rect) {
            svg << "<rect fill=\"" << colour << "\" x=\"" << X(s.a.x) << "\" y=\"" << Y(s.b.y) << "\" width=\""
                << number((s.b.x - s.a.x) / 1e6) << "\" height=\"" << number((s.b.y - s.a.y) / 1e6) << "\"/>\n";
        } else {
            svg << "<line stroke=\"" << colour << "\" stroke-linecap=\"round\" stroke-width=\"" << number(2 * s.r / 1e6)
                << "\" x1=\"" << X(s.a.x) << "\" y1=\"" << Y(s.a.y) << "\" x2=\"" << X(s.b.x) << "\" y2=\"" << Y(s.b.y)
                << "\"/>\n";
        }
        if (drill > 0) {
            svg << "<circle fill=\"#10141a\" cx=\"" << X(centre.x) << "\" cy=\"" << Y(centre.y) << "\" r=\""
                << number(drill / 2e6) << "\"/>\n";
        }
    }
    svg << "</g>\n";

    if (options.airwires) {
        svg << "<g id=\"airwires\" stroke=\"#ffffff\" stroke-width=\"0.06\" stroke-dasharray=\"0.3 0.2\">\n";
        for (const Airwire& wire : findAirwires(board)) {
            svg << "<line x1=\"" << X(static_cast<double>(wire.from.x)) << "\" y1=\"" << Y(static_cast<double>(wire.from.y))
                << "\" x2=\"" << X(static_cast<double>(wire.to.x)) << "\" y2=\"" << Y(static_cast<double>(wire.to.y))
                << "\"/>\n";
        }
        svg << "</g>\n";
    }

    if (options.references) {
        svg << "<g id=\"references\" fill=\"#f2f2f2\" font-family=\"sans-serif\" font-size=\"0.9\" text-anchor=\"middle\">\n";
        for (const Footprint& footprint : board.footprints) {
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
    svg << "</svg>\n";
    return svg.str();
}

std::string bomCsv(const Board& board) {
    // Parts are equal when everything a buyer cares about is equal.
    using Key = std::tuple<bool, std::string, std::string, std::string, std::string, std::string, std::string>;
    std::map<Key, std::vector<std::string>> groups;
    for (const Footprint& footprint : board.footprints) {
        groups[{footprint.doNotPlace, footprint.value, footprint.name, field(footprint, "manufacturer"),
                field(footprint, "mpn"), field(footprint, "supplier"), field(footprint, "supplier_pn")}]
            .push_back(footprint.reference);
    }
    struct Row {
        Key key;
        std::vector<std::string> references;
    };
    std::vector<Row> rows;
    for (auto& [key, references] : groups) {
        std::sort(references.begin(), references.end(),
                  [](const std::string& a, const std::string& b) { return splitReference(a) < splitReference(b); });
        rows.push_back({key, references});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        if (std::get<0>(a.key) != std::get<0>(b.key)) {
            return !std::get<0>(a.key);
        }
        return splitReference(a.references.front()) < splitReference(b.references.front());
    });

    std::ostringstream out;
    out << "Item,Quantity,References,Value,Footprint,Manufacturer,MPN,Supplier,Supplier PN,DNP\n";
    int item = 0;
    for (const Row& row : rows) {
        std::string references;
        for (const std::string& reference : row.references) {
            references += (references.empty() ? "" : " ") + reference;
        }
        out << ++item << ',' << row.references.size() << ',' << csv(references) << ',' << csv(std::get<1>(row.key)) << ','
            << csv(std::get<2>(row.key)) << ',' << csv(std::get<3>(row.key)) << ',' << csv(std::get<4>(row.key)) << ','
            << csv(std::get<5>(row.key)) << ',' << csv(std::get<6>(row.key)) << ',' << (std::get<0>(row.key) ? "DNP" : "")
            << '\n';
    }
    return out.str();
}

namespace {

// Parts a machine places: surface-mount, not marked "do not place".
std::vector<const Footprint*> placedParts(const Board& board) {
    std::vector<const Footprint*> parts;
    for (const Footprint& footprint : board.footprints) {
        const bool surfaceMount = std::any_of(footprint.pads.begin(), footprint.pads.end(),
                                              [](const Pad& pad) { return pad.type == PadType::Smd; });
        if (surfaceMount && !footprint.doNotPlace) {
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
        double rotation = std::fmod(part->rotation, 360.0);
        if (rotation < 0) {
            rotation += 360.0;
        }
        const double x = toMm(part->position.x) * (side == Side::Back ? -1.0 : 1.0);
        char line[512];
        // The numbers always carry a decimal point: OpenPnP expects one.
        std::snprintf(line, sizeof line, "%-9s %-9s %-22s %10.4f %10.4f %9.4f %s\n", word(part->reference).c_str(),
                      word(part->value).c_str(), word(part->name).c_str(), x == 0 ? 0.0 : x, toMm(part->position.y),
                      rotation, side == Side::Front ? "top" : "bottom");
        out << line;
    }
    out << "## End\n";
    return out.str();
}

std::string placementCsv(const Board& board) {
    const std::vector<const Footprint*> parts = placedParts(board);
    std::ostringstream out;
    out << "Reference,Value,Footprint,X (mm),Y (mm),Rotation,Side\n";
    for (const Footprint* part : parts) {
        out << csv(part->reference) << ',' << csv(part->value) << ',' << csv(part->name) << ','
            << number(toMm(part->position.x)) << ',' << number(toMm(part->position.y)) << ','
            << number(part->rotation) << ',' << (part->side == Side::Front ? "front" : "back") << '\n';
    }
    return out.str();
}

}  // namespace ctrlboard::io
