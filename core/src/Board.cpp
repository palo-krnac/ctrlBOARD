#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/StrokeFont.h"

#include <cctype>

#include <cmath>

namespace ctrlboard::core {

Board::Board() { nets.push_back({}); }

int Board::addNet(const std::string& netName) {
    const int existing = findNet(netName);
    if (existing >= 0) {
        return existing;
    }
    nets.push_back({netName, 0});
    return static_cast<int>(nets.size()) - 1;
}

int Board::findNet(const std::string& netName) const {
    for (std::size_t i = 1; i < nets.size(); ++i) {
        if (nets[i].name == netName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findFootprint(const std::string& reference) const {
    for (std::size_t i = 0; i < footprints.size(); ++i) {
        if (footprints[i].reference == reference) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findVariant(const std::string& variantName) const {
    for (std::size_t i = 0; i < variants.size(); ++i) {
        if (variants[i].name == variantName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Board Board::withVariant(const std::string& variantName) const {
    Board built = *this;
    const int index = findVariant(variantName);
    if (index < 0) {
        return built;
    }
    const Variant& variant = variants[static_cast<std::size_t>(index)];
    for (Footprint& footprint : built.footprints) {
        if (variant.notPlaced.count(footprint.reference)) footprint.doNotPlace = true;
        const auto value = variant.values.find(footprint.reference);
        if (value != variant.values.end()) footprint.value = value->second;
    }
    return built;
}

int Board::findPart(const std::string& partName) const {
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].name == partName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findDimension(const std::string& dimensionName) const {
    for (std::size_t i = 0; i < dimensions.size(); ++i) {
        if (dimensions[i].name == dimensionName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Coord Board::trackWidthOf(int net) const {
    if (net > 0 && net < static_cast<int>(nets.size()) && nets[net].trackWidth > 0) {
        return nets[net].trackWidth;
    }
    const NetClass* netClass = classOf(net);
    return netClass && netClass->trackWidth > 0 ? netClass->trackWidth : rules.trackWidth;
}

const NetClass* Board::classOf(int net) const {
    if (net <= 0 || net >= static_cast<int>(nets.size())) {
        return nullptr;
    }
    for (const NetClass& netClass : rules.classes) {
        for (const std::string& pattern : netClass.patterns) {
            if (matchesPattern(nets[net].name, pattern)) {
                return &netClass;
            }
        }
    }
    return nullptr;
}

Coord Board::clearanceOf(int net) const {
    const NetClass* netClass = classOf(net);
    return netClass && netClass->clearance > 0 ? netClass->clearance : rules.clearance;
}

Coord Board::viaDiameterOf(int net) const {
    const NetClass* netClass = classOf(net);
    return netClass && netClass->viaDiameter > 0 ? netClass->viaDiameter : rules.viaDiameter;
}

Coord Board::viaDrillOf(int net) const {
    const NetClass* netClass = classOf(net);
    return netClass && netClass->viaDrill > 0 ? netClass->viaDrill : rules.viaDrill;
}

bool matchesPattern(const std::string& name, const std::string& pattern) {
    // The usual two-pointer match with a way back to the last '*'.
    const auto same = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    };
    std::size_t n = 0, p = 0, star = std::string::npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || same(pattern[p], name[n]))) {
            ++n;
            ++p;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = n;
        } else if (star != std::string::npos) {
            p = star + 1;
            n = ++mark;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

const char* severityName(Severity severity) {
    return severity == Severity::Error ? "error" : severity == Severity::Warning ? "warning" : "ignore";
}

Severity parseSeverity(const std::string& name) {
    return name == "warning" ? Severity::Warning : name == "ignore" ? Severity::Ignore : Severity::Error;
}

std::string Board::layerName(int layer) const {
    if (layer <= 0) {
        return "F.Cu";
    }
    if (layer >= copperLayers - 1) {
        return "B.Cu";
    }
    return "In" + std::to_string(layer) + ".Cu";
}

int Board::findLayer(const std::string& layerName_) const {
    for (int layer = 0; layer < copperLayers; ++layer) {
        if (layerName(layer) == layerName_) {
            return layer;
        }
    }
    return -1;
}

void Board::setRectangularOutline(Coord width, Coord height) {
    outline = {{0, 0}, {width, 0}, {width, height}, {0, height}};
}

Point padPosition(const Footprint& footprint, const Pad& pad) {
    // A footprint on the back is seen mirrored left to right.
    const double x = static_cast<double>(footprint.side == Side::Back ? -pad.offset.x : pad.offset.x);
    const double y = static_cast<double>(pad.offset.y);
    const double angle = footprint.rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {footprint.position.x + static_cast<Coord>(std::llround(x * c - y * s)),
            footprint.position.y + static_cast<Coord>(std::llround(x * s + y * c))};
}

Point footprintPoint(const Footprint& footprint, Point local) {
    const double x = static_cast<double>(footprint.side == Side::Back ? -local.x : local.x);
    const double y = static_cast<double>(local.y);
    const double angle = footprint.rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {footprint.position.x + static_cast<Coord>(std::llround(x * c - y * s)),
            footprint.position.y + static_cast<Coord>(std::llround(x * s + y * c))};
}

namespace {
const char* const kDrawLayerNames[] = {"SilkS", "Fab", "CrtYd", "Adhes", "Paste", "Mask",
                                       "Dwgs.User", "Cmts.User", "Eco1.User", "Eco2.User", "Edge.Cuts", "Margin"};
constexpr int kSidedLayers = 6;  // the first six exist as F.* and B.*
}  // namespace

std::string drawLayerName(DrawLayer layer, bool back) {
    const int index = static_cast<int>(layer);
    if (index < kSidedLayers) {
        return std::string(back ? "B." : "F.") + kDrawLayerNames[index];
    }
    return kDrawLayerNames[index];
}

bool parseDrawLayer(const std::string& name, DrawLayer& layer, bool& back) {
    for (int index = 0; index < 12; ++index) {
        const std::string plain = kDrawLayerNames[index];
        if (index < kSidedLayers) {
            if (name == "F." + plain || name == "B." + plain) {
                layer = static_cast<DrawLayer>(index);
                back = name[0] == 'B';
                return true;
            }
        } else if (name == plain) {
            layer = static_cast<DrawLayer>(index);
            back = false;
            return true;
        }
    }
    // KiCad's numbered user layers (User.1 to User.9 and more) are drawings for the reader.
    if (name.rfind("User.", 0) == 0) {
        layer = DrawLayer::Drawings;
        back = false;
        return true;
    }
    // Older KiCad files: F.SilkS was F.Silkscreen in some versions, F.CrtYd F.Courtyard.
    if (name == "F.Silkscreen" || name == "B.Silkscreen") {
        layer = DrawLayer::Silkscreen;
        back = name[0] == 'B';
        return true;
    }
    if (name == "F.Courtyard" || name == "B.Courtyard") {
        layer = DrawLayer::Courtyard;
        back = name[0] == 'B';
        return true;
    }
    return false;
}

std::string graphicText(const Footprint& footprint, const FootprintGraphic& graphic) {
    if (graphic.text == "${REFERENCE}" || graphic.text == "REF**" || graphic.text == "%R") {
        return footprint.reference.empty() ? "REF**" : footprint.reference;
    }
    if (graphic.text == "${VALUE}" || graphic.text == "%V") {
        return footprint.value.empty() ? footprint.name : footprint.value;
    }
    return graphic.text;
}

std::vector<PlacedGraphic> placedGraphics(const Board& board) {
    std::vector<PlacedGraphic> result;
    for (std::size_t index = 0; index < board.footprints.size(); ++index) {
        const Footprint& footprint = board.footprints[index];
        for (const FootprintGraphic& graphic : footprint.graphics) {
            PlacedGraphic placed;
            placed.graphic = &graphic;
            placed.footprint = static_cast<int>(index);
            placed.back = onBack(footprint, graphic);
            switch (graphic.kind) {
                case FootprintGraphic::Kind::Line:
                    placed.points = {footprintPoint(footprint, graphic.a), footprintPoint(footprint, graphic.b)};
                    break;
                case FootprintGraphic::Kind::Circle:
                    placed.points = {footprintPoint(footprint, graphic.a)};
                    break;
                case FootprintGraphic::Kind::Polygon:
                    for (Point p : graphic.points) placed.points.push_back(footprintPoint(footprint, p));
                    break;
                case FootprintGraphic::Kind::Text: {
                    placed.points = {footprintPoint(footprint, graphic.a)};
                    placed.text = graphicText(footprint, graphic);
                    // A text stays readable: never upside down.
                    double angle = std::fmod(footprint.rotation + (footprint.side == Side::Back ? -graphic.rotation : graphic.rotation), 360.0);
                    if (angle < 0) angle += 360.0;
                    if (angle > 90.0 && angle <= 270.0) angle -= 180.0;
                    placed.rotation = angle;
                    break;
                }
            }
            result.push_back(std::move(placed));
        }
    }
    // What is drawn on the board itself lies where it is written.
    for (const FootprintGraphic& graphic : board.drawings) {
        PlacedGraphic placed;
        placed.graphic = &graphic;
        placed.back = graphic.back;
        switch (graphic.kind) {
            case FootprintGraphic::Kind::Line: placed.points = {graphic.a, graphic.b}; break;
            case FootprintGraphic::Kind::Polygon: placed.points = graphic.points; break;
            case FootprintGraphic::Kind::Circle: placed.points = {graphic.a}; break;
            case FootprintGraphic::Kind::Text:
                placed.points = {graphic.a};
                placed.text = graphic.text;
                placed.rotation = graphic.rotation;
                break;
        }
        result.push_back(std::move(placed));
    }
    return result;
}

std::vector<std::pair<Point, Point>> placedTextStrokes(const PlacedGraphic& placed) {
    if (!placed.graphic || placed.graphic->kind != FootprintGraphic::Kind::Text || placed.points.empty() || placed.text.empty()) {
        return {};
    }
    // On the back the text reads right when the board is turned over: seen from the front it is
    // flipped, along the same line it is written on.
    return textStrokes(placed.text, placed.points[0], placed.graphic->size > 0 ? placed.graphic->size : fromMm(1.0),
                       placed.rotation, placed.back);
}

Coord textPenWidth(const FootprintGraphic& graphic) {
    const Coord height = graphic.size > 0 ? graphic.size : fromMm(1.0);
    return graphic.width > 0 ? graphic.width : std::max<Coord>(height * 15 / 100, 80'000);
}

bool hasSilkReference(const Footprint& footprint) {
    for (const FootprintGraphic& graphic : footprint.graphics) {
        if (graphic.kind == FootprintGraphic::Kind::Text && graphic.layer == DrawLayer::Silkscreen &&
            (graphic.text == "${REFERENCE}" || graphic.text == "REF**" || graphic.text == "%R")) {
            return true;
        }
    }
    return false;
}

double padRotation(const Footprint& footprint, const Pad& pad) {
    const double own = footprint.side == Side::Back ? -pad.rotation : pad.rotation;
    double angle = std::fmod(footprint.rotation + own, 360.0);
    if (angle < 0) {
        angle += 360.0;
    }
    return angle;
}

int padLayer(const Board& board, const Footprint& footprint, const Pad& pad) {
    if (pad.type != PadType::Smd) {
        return -1;
    }
    return footprint.side == Side::Front ? 0 : board.copperLayers - 1;
}

}  // namespace ctrlboard::core
