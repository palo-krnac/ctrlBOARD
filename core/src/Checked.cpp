#include "ctrlboard/core/Checked.h"

#include <cmath>
#include <cstdlib>
#include <stdexcept>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Mechanical.h"
#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::core {
namespace {

[[noreturn]] void refuse(const std::string& why) { throw std::runtime_error("The file is damaged: " + why); }

// A text from the file for a message: not all of it when it is long.
std::string quoted(const std::string& text) { return "\"" + text.substr(0, 40) + (text.size() > 40 ? "..." : "") + "\""; }

bool space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

struct Checker {
    std::string what;   // the thing looked at, for the message

    void coord(Coord value) const {
        if (value > kFurthest || value < -kFurthest) refuse(what + " lies further than a board reaches");
    }
    void point(Point p) const { coord(p.x), coord(p.y); }
    void points(const std::vector<Point>& all) const {
        for (Point p : all) point(p);
    }
    void number(double value) const {
        if (!std::isfinite(value)) refuse(what + " has a value that is no number");
    }
};

}  // namespace

void checkFileSize(std::size_t bytes, std::size_t most, const std::string& name) {
    if (bytes > most) throw std::runtime_error(name + " is too large: " + std::to_string(bytes >> 20) + " MB, " + std::to_string(most >> 20) + " MB at most");
}

double checkedNumber(const std::string& text, double otherwise) {
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str()) return otherwise;
    if (!std::isfinite(value)) {
        // "Info" and "nano" begin like "inf" and "nan" and are words.
        const char next = *end;
        if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') || next == '_') return otherwise;
        refuse(quoted(text) + " is no number a board can have");
    }
    return value;
}

double checkedWholeNumber(const std::string& text, double otherwise) {
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    while (space(*end)) ++end;
    const bool whole = end == text.c_str() + text.size();
    if (whole && end == text.c_str()) return otherwise;   // empty
    bool blank = true;
    for (char c : text) blank = blank && space(c);
    if (blank) return otherwise;
    if (!whole || !std::isfinite(value)) refuse(quoted(text) + " stands where a number should");
    return value;
}

Coord checkedCoord(double nm) {
    if (!(std::abs(nm) <= static_cast<double>(kFurthest))) refuse("a place or a size is no number, or further than a board reaches");
    return toCoord(nm);
}

void checkMesh(const Mesh3& mesh) { checkCorners(mesh.vertices); }

void checkCorners(const std::vector<float>& vertices) {
    if (vertices.size() / 9 > ImportLimits::meshTriangles) throw std::runtime_error("The model has too many triangles");
    constexpr float most = static_cast<float>(kFurthest / kNmPerMm);
    for (float v : vertices) {
        if (!(v >= -most && v <= most)) refuse("a corner of the model is no number, or further than a board reaches");
    }
}

void checkSchematic(const Schematic& schematic) {
    // Sheets in sheets, without calling itself: how deep they lie is the file's to say.
    std::vector<const Schematic*> open{&schematic};
    while (!open.empty()) {
        const Schematic& sheet = *open.back();
        open.pop_back();
        Checker check;
        for (const SchSymbol& symbol : sheet.symbols) {
            check.what = "symbol " + symbol.reference;
            check.point(symbol.position);
            check.point(symbol.referenceShift);
            check.point(symbol.valueShift);
            for (const SymbolPin& pin : symbol.symbol.pins) check.point(pin.at), check.coord(pin.length);
            for (const SymbolGraphic& graphic : symbol.symbol.graphics) check.point(graphic.a), check.point(graphic.b), check.coord(graphic.radius), check.points(graphic.points);
        }
        check.what = "a wire";
        for (const SchWire& wire : sheet.wires) check.point(wire.a), check.point(wire.b);
        check.what = "a net name";
        for (const SchLabel& label : sheet.labels) check.point(label.at);
        check.what = "a text of the schematic";
        for (const SchText& text : sheet.texts) check.point(text.at), check.coord(text.size);
        check.what = "a drawing of the schematic";
        for (const SymbolGraphic& graphic : sheet.drawings) check.point(graphic.a), check.point(graphic.b), check.coord(graphic.radius), check.points(graphic.points);
        check.what = "a mark of an open pin";
        check.points(sheet.noConnects);
        for (const SchSheetBox& box : sheet.boxes) {
            check.what = "sheet " + box.name;
            check.point(box.position);
            check.coord(box.width), check.coord(box.height);
            for (const SheetPin& pin : box.pins) check.point(pin.at);
        }
        if (sheet.children.size() != sheet.boxes.size()) refuse("a sheet in the schematic has no drawing");
        for (const Schematic& child : sheet.children) open.push_back(&child);
    }
}

void checkBoard(const Board& board) {
    if (board.copperLayers < 1 || board.copperLayers > 64) refuse("the board has " + std::to_string(board.copperLayers) + " copper layers");
    const int nets = static_cast<int>(board.nets.size());
    Checker check;
    const auto net = [&](int index) {
        if (index != 0 && (index < 0 || index >= nets)) refuse(check.what + " belongs to a net that is not there");
    };
    // `every`: -1 stands for all layers.
    const auto layer = [&](int index, bool every) {
        if (index >= board.copperLayers || index < (every ? -1 : 0)) refuse(check.what + " lies on a copper layer that is not there");
    };
    const auto graphics = [&](const std::vector<FootprintGraphic>& all) {
        for (const FootprintGraphic& graphic : all) {
            check.point(graphic.a), check.point(graphic.b), check.points(graphic.points);
            check.coord(graphic.radius), check.coord(graphic.width), check.coord(graphic.size);
            check.number(graphic.rotation), check.number(graphic.stretch);
        }
    };
    check.what = "the outline";
    check.points(board.outline);
    check.coord(board.thickness);
    check.point(board.gridOrigin);
    check.what = "a cutout";
    for (const std::vector<Point>& cutout : board.cutouts) check.points(cutout);
    for (const Footprint& footprint : board.footprints) {
        check.what = footprint.reference.empty() ? "a footprint" : footprint.reference;
        check.point(footprint.position);
        check.number(footprint.rotation);
        for (const Pad& pad : footprint.pads) {
            net(pad.net);
            check.point(pad.offset), check.points(pad.outline);
            check.coord(pad.width), check.coord(pad.height), check.coord(pad.drill), check.coord(pad.drillHeight);
            check.number(pad.rotation), check.number(pad.cornerRatio);
        }
        graphics(footprint.graphics);
    }
    check.what = "a drawing";
    graphics(board.drawings);
    check.what = "a track";
    for (const Track& track : board.tracks) {
        net(track.net), layer(track.layer, false);
        check.point(track.a), check.point(track.b), check.coord(track.width), check.coord(track.bow);
    }
    check.what = "a via";
    for (const Via& via : board.vias) {
        net(via.net), layer(via.from, false), layer(via.to, true);
        check.point(via.position), check.coord(via.diameter), check.coord(via.drill);
    }
    check.what = "poured copper";
    for (const Zone& zone : board.zones) {
        net(zone.net), layer(zone.layer, false);
        check.points(zone.outline), check.number(zone.hatchAngle);
        for (Coord value : {zone.minWidth, zone.thermalGap, zone.spokeWidth, zone.clearance, zone.hatchWidth, zone.hatchGap, zone.edgeClearance}) check.coord(value);
        for (const auto& [a, b] : zone.fill) check.point(a), check.point(b);
        for (const std::vector<Point>& ring : zone.filled) check.points(ring);
    }
    check.what = "a keepout";
    for (const Keepout& keepout : board.keepouts) layer(keepout.layer, true), check.points(keepout.outline);
    checkSchematic(board.schematic);
}

}  // namespace ctrlboard::core
