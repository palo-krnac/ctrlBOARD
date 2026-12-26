#include "ctrleda/io/BoardFile.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstring>

#include "ctrleda/core/Checked.h"
#include "ctrleda/core/Zones.h"
#include "ctrleda/io/Stl.h"

namespace ctrleda::io {
namespace {

using json = nlohmann::json;
using namespace ctrleda::core;

constexpr int kFormatVersion = 1;

json point(Point p) { return json::array({p.x, p.y}); }
// The JSON of a file, its numbers brought within what a board can have (see kFurthest): places and sizes are whole
// nanometres and are read as they stand.
json parsed(const std::string& text) {
    json whole = json::parse(text);
    std::vector<std::pair<json*, int>> open = {{&whole, 0}};
    while (!open.empty()) {
        json& value = *open.back().first;
        const int depth = open.back().second;
        open.pop_back();
        if (value.is_structured()) {
            // Sheets in sheets are read one in the other.
            if (depth > 1000) throw std::runtime_error("The file is damaged: it is nested too deep");
            for (json& inside : value) open.emplace_back(&inside, depth + 1);
        } else if (value.is_number_unsigned() ? value.get<std::uint64_t>() > static_cast<std::uint64_t>(kFurthest)
                                              : value.is_number() && std::abs(value.get<double>()) > static_cast<double>(kFurthest)) {
            value = value.get<double>() < 0 ? -kFurthest : kFurthest;
        }
    }
    return whole;
}

Point toPoint(const json& j) { return {j.at(0).get<Coord>(), j.at(1).get<Coord>()}; }

const char* name(PadType type) {
    switch (type) {
        case PadType::Smd: return "smd";
        case PadType::ThroughHole: return "through_hole";
        case PadType::Mechanical: return "mechanical";
    }
    return "smd";
}
const char* name(PadShape shape) {
    switch (shape) {
        case PadShape::Circle: return "circle";
        case PadShape::Rect: return "rect";
        case PadShape::Oval: return "oval";
        case PadShape::RoundRect: return "roundrect";
        case PadShape::Polygon: return "polygon";
    }
    return "rect";
}
PadType padType(const std::string& text) {
    if (text == "smd") return PadType::Smd;
    if (text == "through_hole") return PadType::ThroughHole;
    if (text == "mechanical") return PadType::Mechanical;
    throw std::runtime_error("Unknown pad type: " + text);
}
PadShape padShapeOf(const std::string& text) {
    if (text == "circle") return PadShape::Circle;
    if (text == "rect") return PadShape::Rect;
    if (text == "oval") return PadShape::Oval;
    if (text == "roundrect") return PadShape::RoundRect;
    if (text == "polygon") return PadShape::Polygon;
    throw std::runtime_error("Unknown pad shape: " + text);
}

// The 3D models of a file. Many footprints share one model, so models are
// written once, under a name, and footprints name theirs.
struct ModelTable {
    std::map<const Mesh3*, std::string> names;       // writing
    std::map<std::string, std::shared_ptr<const Mesh3>> models;

    std::string nameOf(const std::shared_ptr<const Mesh3>& model) {
        const auto known = names.find(model.get());
        if (known != names.end()) {
            return known->second;
        }
        const std::string base = model->source.empty() ? "model" : model->source;
        std::string name = base;
        for (int n = 2; models.count(name); ++n) {
            name = base + " (" + std::to_string(n) + ")";
        }
        names[model.get()] = name;
        models[name] = model;
        return name;
    }

    template <typename T>
    static std::string pack(const std::vector<T>& values) {  // 32-bit values, low byte first, in base64
        std::string bytes(values.size() * 4, '\0');
        for (std::size_t i = 0; i < values.size(); ++i) {
            std::uint32_t bits;
            std::memcpy(&bits, &values[i], 4);
            for (int k = 0; k < 4; ++k) bytes[i * 4 + k] = static_cast<char>((bits >> (8 * k)) & 0xff);
        }
        return toBase64(bytes);
    }
    template <typename T>
    static std::vector<T> unpack(const std::string& text) {
        const std::string bytes = fromBase64(text);
        std::vector<T> values(bytes.size() / 4);
        for (std::size_t i = 0; i < values.size(); ++i) {
            std::uint32_t bits = 0;
            for (int k = 3; k >= 0; --k) bits = (bits << 8) | static_cast<unsigned char>(bytes[i * 4 + k]);
            std::memcpy(&values[i], &bits, 4);
        }
        return values;
    }

    // One model as a line of JSON text.
    static std::string line(const std::string& name, const Mesh3& mesh) {
        return json(name).dump() + ": " + json{{"source", mesh.source}, {"triangles", pack(mesh.vertices)}, {"colours", pack(mesh.colours)}}.dump();
    }
    void read(const json& j) {
        if (!j.contains("models")) {
            return;
        }
        for (const auto& [name, entry] : j["models"].items()) {
            Mesh3 mesh;
            mesh.source = entry.value("source", name);
            mesh.vertices = unpack<float>(entry.value("triangles", ""));
            mesh.colours = unpack<std::uint32_t>(entry.value("colours", ""));
            models[name] = finishMesh(std::move(mesh));
        }
    }
};

json graphicsJson(const std::vector<FootprintGraphic>& list) {
    json graphics = json::array();
    for (const FootprintGraphic& g : list) {
        json entry = {{"layer", drawLayerName(g.layer, g.back)}};
        if (g.width != 0) entry["width"] = g.width;
        if (g.group != 0) entry["group"] = g.group;
        if (g.id != 0) entry["id"] = g.id;
        switch (g.kind) {
            case FootprintGraphic::Kind::Line:
                entry["line"] = json::array({g.a.x, g.a.y, g.b.x, g.b.y});
                break;
            case FootprintGraphic::Kind::Arc:
                // The two ends and the height of the bow over the line between them.
                entry["arc"] = json::array({g.a.x, g.a.y, g.b.x, g.b.y, g.radius});
                break;
            case FootprintGraphic::Kind::Circle:
                entry["circle"] = json::array({g.a.x, g.a.y, g.radius});
                if (g.filled) entry["filled"] = true;
                break;
            case FootprintGraphic::Kind::Polygon: {
                json corners = json::array();
                for (Point p : g.points) corners.push_back(point(p));
                entry["polygon"] = corners;
                if (g.filled) entry["filled"] = true;
                break;
            }
            case FootprintGraphic::Kind::Text:
                entry["text"] = g.text;
                entry["at"] = point(g.a);
                entry["size"] = g.size;
                if (g.rotation != 0) entry["rotation"] = g.rotation;
                if (g.stretch != 1) entry["stretch"] = g.stretch;
                if (g.align != 0) entry["align"] = g.align < 0 ? "left" : "right";
                if (g.valign != 0) entry["valign"] = g.valign < 0 ? "bottom" : "top";
                if (g.mirrored) entry["mirrored"] = true;
                if (!g.font.empty()) entry["font"] = g.font;
                break;
        }
        graphics.push_back(entry);
    }
    return graphics;
}

std::vector<FootprintGraphic> graphicsFrom(const json& list) {
    std::vector<FootprintGraphic> result;
    for (const json& entry : list) {
        FootprintGraphic g;
        if (!parseDrawLayer(entry.value("layer", ""), g.layer, g.back)) continue;
        g.width = entry.value("width", Coord{0});
        g.group = entry.value("group", 0);
        if (entry.contains("id") && entry["id"].is_number_integer()) g.id = std::max(0, entry["id"].get<int>());
        g.filled = entry.value("filled", false);
        if (entry.contains("line")) {
            const json& l = entry["line"];
            g.a = {l.at(0).get<Coord>(), l.at(1).get<Coord>()};
            g.b = {l.at(2).get<Coord>(), l.at(3).get<Coord>()};
        } else if (entry.contains("arc")) {
            const json& l = entry["arc"];
            g.kind = FootprintGraphic::Kind::Arc;
            g.a = {l.at(0).get<Coord>(), l.at(1).get<Coord>()};
            g.b = {l.at(2).get<Coord>(), l.at(3).get<Coord>()};
            g.radius = l.at(4).get<Coord>();
        } else if (entry.contains("circle")) {
            const json& c = entry["circle"];
            g.kind = FootprintGraphic::Kind::Circle;
            g.a = {c.at(0).get<Coord>(), c.at(1).get<Coord>()};
            g.radius = c.at(2).get<Coord>();
        } else if (entry.contains("polygon")) {
            g.kind = FootprintGraphic::Kind::Polygon;
            for (const json& corner : entry["polygon"]) g.points.push_back(toPoint(corner));
        } else if (entry.contains("text")) {
            g.kind = FootprintGraphic::Kind::Text;
            g.text = entry["text"].get<std::string>();
            if (entry.contains("at")) g.a = toPoint(entry["at"]);
            g.size = entry.value("size", Coord{1'000'000});
            g.rotation = entry.value("rotation", 0.0);
            g.stretch = entry.value("stretch", 1.0);
            {
                const std::string align = entry.value("align", std::string());
                g.align = align == "left" ? -1 : align == "right" ? 1 : 0;
                const std::string valign = entry.value("valign", std::string());
                g.valign = valign == "bottom" ? -1 : valign == "top" ? 1 : 0;
            }
            g.mirrored = entry.value("mirrored", false);
            g.font = entry.value("font", std::string());
        } else {
            continue;
        }
        result.push_back(g);
    }
    return result;
}

// Pads name their net, so a file stays right when nets are added or removed by hand.
json footprintJson(const Footprint& footprint, const Board* board, ModelTable* table = nullptr) {
    json pads = json::array();
    for (const Pad& pad : footprint.pads) {
        json entry = {{"name", pad.name}, {"type", name(pad.type)}, {"shape", name(pad.shape)},
                      {"at", point(pad.offset)}, {"size", json::array({pad.width, pad.height})}};
        if (pad.rotation != 0) entry["rotation"] = pad.rotation;
        if (pad.drill != 0) entry["drill"] = pad.drill;
        if (core::padSlot(pad)) entry["drill_height"] = pad.drillHeight;
        if (pad.shape == PadShape::RoundRect) entry["corner_ratio"] = pad.cornerRatio;
        if (pad.opposite) entry["opposite"] = true;
        if (pad.maskExpansion) entry["mask_expansion"] = *pad.maskExpansion;
        if (pad.pasteShrink) entry["paste_shrink"] = *pad.pasteShrink;
        if (pad.noPaste) entry["no_paste"] = true;
        if (pad.shape == PadShape::Polygon) {
            entry["outline"] = json::array();
            for (Point p : pad.outline) entry["outline"].push_back(json::array({p.x, p.y}));
        }
        if (board && pad.net > 0) entry["net"] = board->nets[pad.net].name;
        pads.push_back(entry);
    }
    json result = {{"name", footprint.name}, {"pads", pads}};
    if (!footprint.graphics.empty()) {
        const json graphics = graphicsJson(footprint.graphics);
        result["graphics"] = graphics;
    }
    if (board) {
        result["reference"] = footprint.reference;
        result["at"] = point(footprint.position);
        result["rotation"] = footprint.rotation;
        result["side"] = footprint.side == Side::Front ? "front" : "back";
    }
    if (!footprint.value.empty()) result["value"] = footprint.value;
    if (footprint.doNotPlace) result["do_not_place"] = true;
    if (footprint.locked) result["locked"] = true;
    if (footprint.fitted) result["fitted"] = true;
    if (footprint.group != 0) result["group"] = footprint.group;
    if (footprint.maskExpansion) result["mask_expansion"] = *footprint.maskExpansion;
    if (footprint.pasteShrink) result["paste_shrink"] = *footprint.pasteShrink;
    if (!footprint.fields.empty()) result["fields"] = footprint.fields;
    if (!footprint.schematicFields.empty()) result["schematic_fields"] = footprint.schematicFields;
    if (table && footprint.model) result["model"] = table->nameOf(footprint.model);
    else if (!footprint.modelName.empty()) result["model"] = footprint.modelName;  // read from a model file when needed
    else if (footprint.model) result["model"] = footprint.model->source;
    const auto placed = [](const ModelPlacement& p) {
        return json{{"offset", {p.offset[0], p.offset[1], p.offset[2]}}, {"rotate", {p.rotate[0], p.rotate[1], p.rotate[2]}}, {"scale", {p.scale[0], p.scale[1], p.scale[2]}}};
    };
    if (!footprint.modelPlacement.identity()) result["model_placement"] = placed(footprint.modelPlacement);
    if (!footprint.places.empty()) {
        json& places = result["places"] = json::array();
        for (const EnclosurePlace& place : footprint.places) {
            json rings = json::array(), holes = json::array();
            for (const auto& ring : place.rings) {
                json points = json::array();
                for (Point p : ring) points.push_back(point(p));
                rings.push_back(points);
            }
            for (const auto& [at, width] : place.holes) holes.push_back({at.x, at.y, width});
            json entry = {{"name", place.name}, {"rings", rings}, {"holes", holes}, {"origin", place.origin}, {"x", place.x}, {"y", place.y}};
            if (place.thickness > 0) entry["thickness"] = place.thickness;
            for (const EnclosureFitting& fitting : place.fittings) {
                json part = {{"footprint", fitting.footprint}, {"reference", fitting.reference}, {"at", point(fitting.at)}};
                if (!fitting.value.empty()) part["value"] = fitting.value;
                if (fitting.rotation != 0) part["rotation"] = fitting.rotation;
                if (fitting.side == Side::Back) part["side"] = "back";
                entry["fittings"].push_back(part);
            }
            places.push_back(entry);
        }
        if (footprint.place != 0) result["place"] = footprint.place;
        for (const EnclosureNeighbour& other : footprint.neighbours) result["neighbours"].push_back({{"place", other.place}, {"file", other.file}});
    }
    for (const Footprint::FurtherModel& further : footprint.furtherModels) {
        json entry = {{"model", further.name}};
        if (!further.placement.identity()) entry["model_placement"] = placed(further.placement);
        result["further_models"].push_back(entry);
    }
    return result;
}

Footprint footprintFrom(const json& j, Board* board, const ModelTable* table = nullptr) {
    Footprint footprint;
    footprint.name = j.value("name", "");
    footprint.reference = j.value("reference", "");
    footprint.value = j.value("value", "");
    if (j.contains("at")) footprint.position = toPoint(j["at"]);
    footprint.rotation = j.value("rotation", 0.0);
    footprint.side = j.value("side", "front") == "back" ? Side::Back : Side::Front;
    footprint.doNotPlace = j.value("do_not_place", false);
    footprint.locked = j.value("locked", false);
    footprint.fitted = j.value("fitted", false);
    footprint.group = j.value("group", 0);
    if (j.contains("mask_expansion")) footprint.maskExpansion = j["mask_expansion"].get<Coord>();
    if (j.contains("paste_shrink")) footprint.pasteShrink = j["paste_shrink"].get<Coord>();
    if (j.contains("fields")) footprint.fields = j["fields"].get<std::map<std::string, std::string>>();
    if (j.contains("schematic_fields")) footprint.schematicFields = j["schematic_fields"].get<std::set<std::string>>();
    if (j.contains("model")) {
        footprint.modelName = j["model"].get<std::string>();
        if (table) {
            const auto found = table->models.find(footprint.modelName);
            if (found != table->models.end()) footprint.model = found->second;
        }
    }
    const auto placementIn = [](const json& owner, ModelPlacement& placement) {
        if (!owner.contains("model_placement") || !owner["model_placement"].is_object()) return;
        const json& from = owner["model_placement"];
        const auto three = [&](const char* key, double* into) {
            if (from.contains(key) && from[key].is_array() && from[key].size() == 3) {
                for (std::size_t i = 0; i < 3; ++i) into[i] = from[key][i].get<double>();
            }
        };
        three("offset", placement.offset);
        three("rotate", placement.rotate);
        three("scale", placement.scale);
    };
    placementIn(j, footprint.modelPlacement);
    for (const json& entry : j.value("places", json::array())) {
        EnclosurePlace place;
        place.name = entry.value("name", "");
        for (const json& ring : entry.value("rings", json::array())) {
            std::vector<Point> points;
            for (const json& p : ring) points.push_back(toPoint(p));
            place.rings.push_back(points);
        }
        for (const json& hole : entry.value("holes", json::array())) {
            place.holes.push_back({{hole.at(0).get<Coord>(), hole.at(1).get<Coord>()}, hole.at(2).get<Coord>()});
        }
        place.origin = entry.value("origin", place.origin);
        place.x = entry.value("x", place.x);
        place.y = entry.value("y", place.y);
        place.thickness = std::max<Coord>(0, entry.value("thickness", Coord{0}));
        for (const json& part : entry.value("fittings", json::array())) {
            place.fittings.push_back({part.value("footprint", ""), part.value("reference", ""), part.value("value", ""), toPoint(part.at("at")),
                                      part.value("rotation", 0.0), part.value("side", "front") == "back" ? Side::Back : Side::Front});
        }
        footprint.places.push_back(place);
    }
    footprint.place = std::clamp(j.value("place", 0), 0, std::max(0, static_cast<int>(footprint.places.size()) - 1));
    for (const json& entry : j.value("neighbours", json::array())) {
        footprint.neighbours.push_back({entry.value("place", ""), entry.value("file", ""), nullptr});
    }
    for (const json& entry : j.value("further_models", json::array())) {
        Footprint::FurtherModel further;
        further.name = entry.value("model", "");
        placementIn(entry, further.placement);
        if (!further.name.empty()) footprint.furtherModels.push_back(further);
    }
    for (const json& entry : j.at("pads")) {
        Pad pad;
        pad.name = entry.value("name", "");
        pad.type = padType(entry.value("type", "smd"));
        pad.shape = padShapeOf(entry.value("shape", "rect"));
        pad.offset = toPoint(entry.at("at"));
        pad.width = entry.at("size").at(0).get<Coord>();
        pad.height = entry.at("size").at(1).get<Coord>();
        pad.rotation = entry.value("rotation", 0.0);
        pad.drill = entry.value("drill", Coord{0});
        pad.drillHeight = entry.value("drill_height", Coord{0});
        pad.cornerRatio = entry.value("corner_ratio", 0.25);
        pad.opposite = entry.value("opposite", false);
        if (entry.contains("mask_expansion")) pad.maskExpansion = entry["mask_expansion"].get<Coord>();
        if (entry.contains("paste_shrink")) pad.pasteShrink = entry["paste_shrink"].get<Coord>();
        pad.noPaste = entry.value("no_paste", false);
        for (const json& p : entry.value("outline", json::array())) {
            if (p.is_array() && p.size() == 2) pad.outline.push_back({p[0].get<Coord>(), p[1].get<Coord>()});
        }
        if (pad.shape == PadShape::Polygon && pad.outline.size() < 3) pad.shape = PadShape::Rect;
        if (board && entry.contains("net")) pad.net = board->addNet(entry["net"].get<std::string>());
        footprint.pads.push_back(pad);
    }
    if (j.contains("graphics")) {
        footprint.graphics = graphicsFrom(j["graphics"]);
    }
    return footprint;
}

// How a line is drawn, where it is not drawn as the others are: "width" in nanometres, "colour", "stroke".
void lookToJson(Coord width, const std::string& colour, SymbolGraphic::Stroke stroke, json& entry) {
    if (stroke != SymbolGraphic::Stroke::Default) {
        entry["stroke"] = stroke == SymbolGraphic::Stroke::Solid ? "solid" : stroke == SymbolGraphic::Stroke::Dotted ? "dotted" : "dashed";
    }
    if (width != 0) entry["width"] = width;
    if (!colour.empty()) entry["colour"] = colour;
}
void lookFromJson(const json& entry, Coord& width, std::string& colour, SymbolGraphic::Stroke& stroke) {
    const std::string name = entry.value("stroke", std::string());
    stroke = name == "solid" ? SymbolGraphic::Stroke::Solid : name == "dotted" ? SymbolGraphic::Stroke::Dotted
             : name == "dashed" ? SymbolGraphic::Stroke::Dashed : SymbolGraphic::Stroke::Default;
    width = std::max<Coord>(0, entry.value("width", Coord{0}));
    colour = entry.value("colour", std::string());
}

json symbolDefJson(const SymbolDef& symbol) {
    json pins = json::array();
    for (const SymbolPin& pin : symbol.pins) {
        json entry = {{"number", pin.number}, {"name", pin.name}, {"at", point(pin.at)}, {"angle", pin.angle},
                      {"length", pin.length}};
        if (pin.hidden) entry["hidden"] = true;
        if (pin.type != PinType::Unspecified) entry["type"] = pinTypeName(pin.type);
        if (pin.unit != 0) entry["unit"] = pin.unit;
        if (!(pin.nameShift == Point{})) entry["name_shift"] = point(pin.nameShift);
        if (!(pin.numberShift == Point{})) entry["number_shift"] = point(pin.numberShift);
        pins.push_back(entry);
    }
    json graphics = json::array();
    for (const SymbolGraphic& graphic : symbol.graphics) {
        switch (graphic.kind) {
            case SymbolGraphic::Kind::Line:
                graphics.push_back({{"line", json::array({graphic.a.x, graphic.a.y, graphic.b.x, graphic.b.y})}});
                break;
            case SymbolGraphic::Kind::Rect:
                graphics.push_back({{"rect", json::array({graphic.a.x, graphic.a.y, graphic.b.x, graphic.b.y})},
                                    {"filled", graphic.filled}});
                break;
            case SymbolGraphic::Kind::Circle:
                graphics.push_back({{"circle", json::array({graphic.a.x, graphic.a.y, graphic.radius})},
                                    {"filled", graphic.filled}});
                break;
            case SymbolGraphic::Kind::Arc:  // start, end, the height of the bow
                graphics.push_back({{"arc", json::array({graphic.a.x, graphic.a.y, graphic.b.x, graphic.b.y, graphic.radius})}});
                break;
            case SymbolGraphic::Kind::Polygon: {  // x y of each corner
                json corners = json::array();
                for (Point p : graphic.points) {
                    corners.push_back(p.x);
                    corners.push_back(p.y);
                }
                graphics.push_back({{"polygon", corners}, {"filled", graphic.filled}});
                break;
            }
            case SymbolGraphic::Kind::Text:  // centred on its point, the height of its letters
                graphics.push_back({{"text", graphic.text}, {"at", json::array({graphic.a.x, graphic.a.y})}, {"size", graphic.radius}});
                break;
        }
        if (graphic.unit != 0) graphics.back()["unit"] = graphic.unit;
        lookToJson(graphic.width, graphic.colour, graphic.stroke, graphics.back());
    }
    json result = {{"name", symbol.name}, {"prefix", symbol.prefix}, {"pins", pins}, {"graphics", graphics}};
    if (!symbol.footprint.empty()) result["footprint"] = symbol.footprint;
    if (!symbol.value.empty()) result["value"] = symbol.value;
    if (!symbol.fields.empty()) result["fields"] = symbol.fields;
    if (symbol.power) result["power"] = true;
    if (symbol.units > 1) result["units"] = symbol.units;
    if (symbol.hidePinNames) result["hide_pin_names"] = true;
    if (symbol.hidePinNumbers) result["hide_pin_numbers"] = true;
    if (symbol.pinNameOffset != 600'000) result["pin_name_offset"] = symbol.pinNameOffset;
    return result;
}

SymbolDef symbolDefFrom(const json& j) {
    SymbolDef symbol;
    symbol.name = j.value("name", "");
    symbol.prefix = j.value("prefix", "U");
    symbol.footprint = j.value("footprint", "");
    symbol.power = j.value("power", false);
    symbol.value = j.value("value", "");
    symbol.units = std::max(1, j.value("units", 1));
    symbol.hidePinNames = j.value("hide_pin_names", false);
    symbol.hidePinNumbers = j.value("hide_pin_numbers", false);
    symbol.pinNameOffset = j.value("pin_name_offset", Coord{600'000});
    if (j.contains("fields")) symbol.fields = j["fields"].get<std::map<std::string, std::string>>();
    for (const json& entry : j.value("pins", json::array())) {
        SymbolPin pin;
        pin.number = entry.value("number", "");
        pin.name = entry.value("name", "");
        pin.at = toPoint(entry.at("at"));
        pin.angle = entry.value("angle", 0);
        pin.length = entry.value("length", kSchematicGrid);
        pin.hidden = entry.value("hidden", false);
        pin.type = pinTypeFromName(entry.value("type", std::string()));
        pin.unit = entry.value("unit", 0);
        if (entry.contains("name_shift")) pin.nameShift = toPoint(entry.at("name_shift"));
        if (entry.contains("number_shift")) pin.numberShift = toPoint(entry.at("number_shift"));
        symbol.pins.push_back(pin);
    }
    for (const json& entry : j.value("graphics", json::array())) {
        SymbolGraphic graphic;
        lookFromJson(entry, graphic.width, graphic.colour, graphic.stroke);
        graphic.filled = entry.value("filled", false);
        graphic.unit = entry.value("unit", 0);
        if (entry.contains("line")) {
            graphic.kind = SymbolGraphic::Kind::Line;
            graphic.a = {entry["line"].at(0).get<Coord>(), entry["line"].at(1).get<Coord>()};
            graphic.b = {entry["line"].at(2).get<Coord>(), entry["line"].at(3).get<Coord>()};
        } else if (entry.contains("rect")) {
            graphic.kind = SymbolGraphic::Kind::Rect;
            graphic.a = {entry["rect"].at(0).get<Coord>(), entry["rect"].at(1).get<Coord>()};
            graphic.b = {entry["rect"].at(2).get<Coord>(), entry["rect"].at(3).get<Coord>()};
        } else if (entry.contains("arc") && entry["arc"].size() == 5) {
            graphic.kind = SymbolGraphic::Kind::Arc;
            graphic.a = {entry["arc"].at(0).get<Coord>(), entry["arc"].at(1).get<Coord>()};
            graphic.b = {entry["arc"].at(2).get<Coord>(), entry["arc"].at(3).get<Coord>()};
            graphic.radius = entry["arc"].at(4).get<Coord>();
        } else if (entry.contains("polygon") && entry["polygon"].size() >= 6 && entry["polygon"].size() % 2 == 0) {
            graphic.kind = SymbolGraphic::Kind::Polygon;
            for (std::size_t i = 0; i + 1 < entry["polygon"].size(); i += 2) {
                graphic.points.push_back({entry["polygon"].at(i).get<Coord>(), entry["polygon"].at(i + 1).get<Coord>()});
            }
        } else if (entry.contains("circle")) {
            graphic.kind = SymbolGraphic::Kind::Circle;
            graphic.a = {entry["circle"].at(0).get<Coord>(), entry["circle"].at(1).get<Coord>()};
            graphic.radius = entry["circle"].at(2).get<Coord>();
        } else if (entry.contains("text") && entry["text"].is_string() && entry.contains("at")) {
            graphic.kind = SymbolGraphic::Kind::Text;
            graphic.text = entry["text"].get<std::string>();
            graphic.a = {entry["at"].at(0).get<Coord>(), entry["at"].at(1).get<Coord>()};
            graphic.radius = entry.value("size", Coord{1'270'000});
        } else {
            continue;
        }
        symbol.graphics.push_back(graphic);
    }
    return symbol;
}

}  // namespace

json frameJson(const FrameTemplate& frame) {
    json lines = json::array(), texts = json::array();
    for (const FrameLine& line : frame.lines) {
        lines.push_back(json::array({line.x1, line.y1, line.x2, line.y2, line.width}));
    }
    for (const FrameText& text : frame.texts) {
        json entry = {{"at", json::array({text.x, text.y})}, {"text", text.text}, {"size", text.size}};
        if (text.bold) entry["bold"] = true;
        if (text.accent) entry["accent"] = true;
        texts.push_back(entry);
    }
    json result = {{"name", frame.name}, {"margin", frame.margin}, {"gap", frame.gap}, {"zones", frame.zones},
                   {"zone_size", frame.zoneSize}, {"block", json::array({frame.blockWidth, frame.blockHeight})},
                   {"lines", lines}, {"texts", texts}};
    if (!frame.images.empty()) {
        json images = json::array();
        for (const FrameImage& image : frame.images) {
            images.push_back({{"at", json::array({image.x, image.y})}, {"size", json::array({image.width, image.height})},
                              {"type", image.type}, {"name", image.name}, {"data", image.data}});
        }
        result["images"] = images;
    }
    return result;
}

FrameTemplate frameFrom(const json& j) {
    FrameTemplate frame;
    frame.name = j.value("name", std::string("Frame"));
    frame.margin = std::clamp(j.value("margin", 2.0), 0.0, 50.0);
    frame.gap = std::clamp(j.value("gap", 1.0), 0.0, 20.0);
    frame.zones = j.value("zones", false);
    frame.zoneSize = std::clamp(j.value("zone_size", 50.0), 10.0, 500.0);
    if (j.contains("block") && j["block"].is_array() && j["block"].size() == 2) {
        frame.blockWidth = std::clamp(j["block"][0].get<double>(), 0.0, 400.0);
        frame.blockHeight = std::clamp(j["block"][1].get<double>(), 0.0, 200.0);
    }
    for (const json& entry : j.value("lines", json::array())) {
        if (!entry.is_array() || entry.size() < 4) continue;
        FrameLine line{entry[0].get<double>(), entry[1].get<double>(), entry[2].get<double>(), entry[3].get<double>()};
        if (entry.size() > 4) line.width = entry[4].get<double>();
        frame.lines.push_back(line);
    }
    for (const json& entry : j.value("texts", json::array())) {
        FrameText text;
        if (entry.contains("at") && entry["at"].is_array() && entry["at"].size() == 2) {
            text.x = entry["at"][0].get<double>();
            text.y = entry["at"][1].get<double>();
        }
        text.text = entry.value("text", "");
        text.size = std::clamp(entry.value("size", 2.5), 0.5, 50.0);
        text.bold = entry.value("bold", false);
        text.accent = entry.value("accent", false);
        frame.texts.push_back(text);
    }
    for (const json& entry : j.value("images", json::array())) {
        FrameImage image;
        if (entry.contains("at") && entry["at"].is_array() && entry["at"].size() == 2) {
            image.x = entry["at"][0].get<double>();
            image.y = entry["at"][1].get<double>();
        }
        if (entry.contains("size") && entry["size"].is_array() && entry["size"].size() == 2) {
            image.width = std::clamp(entry["size"][0].get<double>(), 0.5, 400.0);
            image.height = std::clamp(entry["size"][1].get<double>(), 0.5, 200.0);
        }
        const std::string type = entry.value("type", "png");
        image.type = type == "jpeg" || type == "svg" ? type : "png";
        image.name = entry.value("name", "");
        image.data = entry.value("data", "");
        // Only what base64 is made of: the data goes into the drawing as it is.
        if (!image.data.empty() && std::all_of(image.data.begin(), image.data.end(), [](unsigned char c) { return std::isalnum(c) || c == '+' || c == '/' || c == '='; })) {
            frame.images.push_back(image);
        }
    }
    return frame;
}

std::string writeFrame(const FrameTemplate& frame) {
    json j = frameJson(frame);
    j["format"] = "ctrlframe";
    return j.dump(1) + "\n";
}

FrameTemplate readFrame(const std::string& text) {
    try {
        const json j = parsed(text);
        if (j.value("format", "") != "ctrlframe") {
            throw std::runtime_error("This is not a frame file of ctrlEDA.");
        }
        return frameFrom(j);
    } catch (const json::exception& error) {
        throw std::runtime_error(std::string("The frame file cannot be read: ") + error.what());
    }
}

namespace {

json sheetJson(const SheetInfo& sheet) {
    json j = json::object();
    const auto put = [&](const char* key, const std::string& value) {
        if (!value.empty()) j[key] = value;
    };
    put("title", sheet.title);
    put("number", sheet.number);
    put("revision", sheet.revision);
    put("date", sheet.date);
    put("author", sheet.author);
    put("company", sheet.company);
    json comments = json::array();
    std::size_t used = 0;
    for (std::size_t i = 0; i < sheet.comments.size(); ++i) {
        if (!sheet.comments[i].empty()) used = i + 1;
    }
    for (std::size_t i = 0; i < used; ++i) comments.push_back(sheet.comments[i]);
    if (used > 0) j["comments"] = comments;
    if (sheet.paper != "auto") {
        j["paper"] = sheet.paper;
        if (sheet.paper == "User") j["user_size"] = {sheet.userWidth, sheet.userHeight};
        j["landscape"] = sheet.landscape;
        j["origin"] = point(sheet.origin);
    }
    return j;
}

SheetInfo sheetFrom(const json& j) {
    SheetInfo sheet;
    sheet.title = j.value("title", "");
    sheet.number = j.value("number", "");
    sheet.revision = j.value("revision", "");
    sheet.date = j.value("date", "");
    sheet.author = j.value("author", "");
    sheet.company = j.value("company", "");
    if (j.contains("comments") && j["comments"].is_array()) {
        for (std::size_t i = 0; i < std::min<std::size_t>(9, j["comments"].size()); ++i) sheet.comments[i] = j["comments"][i].get<std::string>();
    }
    sheet.paper = j.value("paper", std::string("auto"));
    if (j.contains("user_size") && j["user_size"].is_array() && j["user_size"].size() == 2) {
        sheet.userWidth = j["user_size"][0].get<double>();
        sheet.userHeight = j["user_size"][1].get<double>();
    }
    sheet.landscape = j.value("landscape", true);
    if (j.contains("origin")) sheet.origin = toPoint(j["origin"]);
    return sheet;
}

json schematicJson(const Schematic& schematic) {
    json symbols = json::array();
    for (const SchSymbol& symbol : schematic.symbols) {
        json entry = {{"reference", symbol.reference}, {"value", symbol.value}, {"at", point(symbol.position)},
                      {"rotation", symbol.rotation}, {"symbol", symbolDefJson(symbol.symbol)}};
        if (!symbol.footprint.empty()) entry["footprint"] = symbol.footprint;
        if (symbol.mirror) entry["mirror"] = true;
        if (symbol.doNotPlace) entry["do_not_place"] = true;
        if (!symbol.fields.empty()) entry["fields"] = symbol.fields;
        if (!(symbol.referenceShift == Point{})) entry["reference_shift"] = point(symbol.referenceShift);
        if (!(symbol.valueShift == Point{})) entry["value_shift"] = point(symbol.valueShift);
        if (symbol.hideReference) entry["hide_reference"] = true;
        if (symbol.hideValue) entry["hide_value"] = true;
        if (symbol.referenceUpright) entry["reference_upright"] = true;
        if (symbol.valueUpright) entry["value_upright"] = true;
        if (symbol.referenceSize > 0) entry["reference_size"] = symbol.referenceSize;
        if (symbol.valueSize > 0) entry["value_size"] = symbol.valueSize;
        if (symbol.unit != 1) entry["unit"] = symbol.unit;
        if (symbol.id != 0) entry["id"] = symbol.id;
        symbols.push_back(entry);
    }
    json wires = json::array();
    for (const SchWire& wire : schematic.wires) {
        if (!wire.bus) wires.push_back(json::array({wire.a.x, wire.a.y, wire.b.x, wire.b.y}));
    }
    json buses = json::array();
    for (const SchWire& wire : schematic.wires) {
        if (wire.bus) buses.push_back(json::array({wire.a.x, wire.a.y, wire.b.x, wire.b.y}));
    }
    // Wires and buses drawn otherwise than the rest, by their number in those lists: older programs pass them over.
    json wireLines = json::array(), busLines = json::array();
    int wireNumber = 0, busNumber = 0;
    for (const SchWire& wire : schematic.wires) {
        const int number = wire.bus ? busNumber++ : wireNumber++;
        if (!wire.line.own()) continue;
        json entry = {{"of", number}};
        lookToJson(wire.line.width, wire.line.colour, wire.line.stroke, entry);
        (wire.bus ? busLines : wireLines).push_back(entry);
    }
    json texts = json::array();
    for (const SchText& text : schematic.texts) {
        json entry = {{"text", text.text}, {"at", point(text.at)}, {"size", text.size}};
        if (text.rotation != 0) entry["rotation"] = text.rotation;
        if (text.bold) entry["bold"] = true;
        if (text.italic) entry["italic"] = true;
        texts.push_back(entry);
    }
    json noConnects = json::array();
    for (Point at : schematic.noConnects) noConnects.push_back(point(at));
    json labels = json::array();
    for (const SchLabel& label : schematic.labels) {
        labels.push_back({{"net", label.net}, {"at", point(label.at)}});
        if (label.global) labels.back()["global"] = true;
        if (label.hierarchical) labels.back()["hierarchical"] = true;
        if ((label.global || label.hierarchical) && label.shape != LabelShape::Bidirectional) labels.back()["shape"] = labelShapeName(label.shape);
        if (label.rotation >= 0) labels.back()["rotation"] = label.rotation;
    }
    json result = {{"symbols", symbols}, {"wires", wires}, {"labels", labels}};
    if (!wireLines.empty()) result["wire_lines"] = wireLines;
    if (!busLines.empty()) result["bus_lines"] = busLines;
    if (!schematic.drawings.empty()) {
        json drawings = json::array();
        for (const SymbolGraphic& drawing : schematic.drawings) {
            json entry = {{"kind", drawing.kind == SymbolGraphic::Kind::Line ? "line" : drawing.kind == SymbolGraphic::Kind::Rect ? "rect" : drawing.kind == SymbolGraphic::Kind::Arc ? "arc"
                                   : drawing.kind == SymbolGraphic::Kind::Polygon ? "polygon" : "circle"},
                          {"a", point(drawing.a)}};
            if (drawing.kind == SymbolGraphic::Kind::Polygon) {
                json corners = json::array();
                for (Point p : drawing.points) corners.push_back(point(p));
                entry["points"] = corners;
            } else if (drawing.kind != SymbolGraphic::Kind::Circle) {
                entry["b"] = point(drawing.b);
            }
            if (drawing.kind == SymbolGraphic::Kind::Circle || drawing.kind == SymbolGraphic::Kind::Arc) entry["radius"] = drawing.radius;
            lookToJson(drawing.width, drawing.colour, drawing.stroke, entry);
            if (drawing.filled) entry["filled"] = true;
            drawings.push_back(entry);
        }
        result["drawings"] = drawings;
    }
    if (!schematic.images.empty()) {
        json images = json::array();
        for (const SchImage& image : schematic.images) {
            json entry = {{"at", point(image.at)}, {"width", image.width}, {"height", image.height}, {"data", toBase64(image.data)}};
            if (image.rotation != 0) entry["rotation"] = image.rotation;
            images.push_back(entry);
        }
        result["images"] = images;
    }
    if (!schematic.tables.empty()) {
        json tables = json::array();
        for (const SchTable& table : schematic.tables) {
            json entry = {{"at", point(table.at)}, {"columns", table.columns}, {"rows", table.rows}, {"cells", table.cells},
                          {"text_size", table.textSize}, {"header", table.header}};
            if (table.rotation != 0) entry["rotation"] = table.rotation;
            if (std::any_of(table.align.begin(), table.align.end(), [](const std::string& row) { return row.find_first_of("cr") != std::string::npos; })) entry["align"] = table.align;
            if (!table.merged.empty()) {
                entry["merged"] = json::array();
                for (const SchTable::Merge& m : table.merged) entry["merged"].push_back({m.row, m.column, m.rows, m.columns});
            }
            tables.push_back(entry);
        }
        result["tables"] = tables;
    }
    if (!buses.empty()) result["buses"] = buses;
    if (!texts.empty()) result["texts"] = texts;
    if (!noConnects.empty()) result["no_connects"] = noConnects;
    if (!schematic.busAliases.empty()) result["bus_aliases"] = schematic.busAliases;
    if (!(schematic.sheet == SheetInfo{})) result["sheet"] = sheetJson(schematic.sheet);
    if (!(schematic.frame == builtinFrame("ctrlEDA"))) result["frame"] = frameJson(schematic.frame);
    // Sheets drawn inside this one, each with its box.
    json sheets = json::array();
    for (std::size_t i = 0; i < std::min(schematic.boxes.size(), schematic.children.size()); ++i) {
        const SchSheetBox& box = schematic.boxes[i];
        json pins = json::array();
        for (const SheetPin& pin : box.pins) {
            pins.push_back({{"name", pin.name}, {"at", point(pin.at)}});
            if (pin.shape != LabelShape::Bidirectional) pins.back()["shape"] = labelShapeName(pin.shape);
        }
        sheets.push_back({{"name", box.name}, {"at", point(box.position)}, {"size", json::array({box.width, box.height})},
                          {"pins", pins}, {"schematic", schematicJson(schematic.children[i])}});
        if (!box.copyOf.empty()) sheets.back()["copy_of"] = box.copyOf;
    }
    if (!sheets.empty()) result["sheets"] = sheets;
    return result;
}

Schematic schematicFrom(const json& j) {
    Schematic schematic;
    for (const json& entry : j.value("symbols", json::array())) {
        SchSymbol symbol;
        symbol.reference = entry.value("reference", "");
        symbol.value = entry.value("value", "");
        symbol.footprint = entry.value("footprint", "");
        symbol.position = toPoint(entry.at("at"));
        symbol.rotation = entry.value("rotation", 0);
        symbol.mirror = entry.value("mirror", false);
        symbol.doNotPlace = entry.value("do_not_place", false);
        if (entry.contains("reference_shift")) symbol.referenceShift = toPoint(entry["reference_shift"]);
        if (entry.contains("value_shift")) symbol.valueShift = toPoint(entry["value_shift"]);
        symbol.hideReference = entry.value("hide_reference", false);
        symbol.hideValue = entry.value("hide_value", false);
        symbol.referenceUpright = entry.value("reference_upright", false);
        symbol.valueUpright = entry.value("value_upright", false);
        symbol.referenceSize = std::clamp<Coord>(entry.value("reference_size", Coord{0}), 0, 50'000'000);
        symbol.valueSize = std::clamp<Coord>(entry.value("value_size", Coord{0}), 0, 50'000'000);
        symbol.unit = std::max(1, entry.value("unit", 1));
        symbol.id = entry.value("id", 0);
        if (entry.contains("fields")) symbol.fields = entry["fields"].get<std::map<std::string, std::string>>();
        symbol.symbol = symbolDefFrom(entry.at("symbol"));
        schematic.symbols.push_back(symbol);
    }
    for (const json& wire : j.value("wires", json::array())) {
        schematic.wires.push_back({{wire.at(0).get<Coord>(), wire.at(1).get<Coord>()}, {wire.at(2).get<Coord>(), wire.at(3).get<Coord>()}});
    }
    for (const json& entry : j.value("drawings", json::array())) {
        SymbolGraphic drawing;
        const std::string kind = entry.value("kind", "line");
        drawing.kind = kind == "rect" ? SymbolGraphic::Kind::Rect : kind == "circle" ? SymbolGraphic::Kind::Circle : kind == "arc" ? SymbolGraphic::Kind::Arc
                       : kind == "polygon" ? SymbolGraphic::Kind::Polygon : SymbolGraphic::Kind::Line;
        drawing.a = toPoint(entry.at("a"));
        for (const json& corner : entry.value("points", json::array())) drawing.points.push_back(toPoint(corner));
        if (drawing.kind == SymbolGraphic::Kind::Polygon && drawing.points.size() < 3) continue;  // no shape
        if (entry.contains("b")) drawing.b = toPoint(entry["b"]);
        drawing.radius = entry.value("radius", Coord{0});
        lookFromJson(entry, drawing.width, drawing.colour, drawing.stroke);
        drawing.filled = entry.value("filled", false);
        schematic.drawings.push_back(drawing);
    }
    for (const json& label : j.value("labels", json::array())) {
        SchLabel read{label.at("net").get<std::string>(), toPoint(label.at("at")), label.value("global", false)};
        read.hierarchical = label.value("hierarchical", false);
        labelShapeNamed(label.value("shape", std::string("bidirectional")), read.shape);
        read.rotation = label.value("rotation", -1);
        schematic.labels.push_back(read);
    }
    for (const json& entry : j.value("images", json::array())) {
        SchImage image;
        image.at = toPoint(entry.at("at"));
        image.width = entry.value("width", Coord{0});
        image.height = entry.value("height", Coord{0});
        image.data = fromBase64(entry.value("data", std::string()));
        image.rotation = ((entry.value("rotation", 0) % 360) + 360) % 360 / 90 * 90;
        if (!image.data.empty() && image.width > 0 && image.height > 0) schematic.images.push_back(image);
    }
    for (const json& entry : j.value("tables", json::array())) {
        SchTable table;
        table.at = toPoint(entry.at("at"));
        table.columns = entry.value("columns", std::vector<Coord>());
        table.rows = entry.value("rows", std::vector<Coord>());
        table.cells = entry.value("cells", std::vector<std::vector<std::string>>());
        table.textSize = entry.value("text_size", table.textSize);
        table.header = entry.value("header", true);
        table.rotation = ((entry.value("rotation", 0) % 360) + 360) % 360 / 90 * 90;
        if (entry.contains("align") && entry["align"].is_array()) {
            for (const json& row : entry["align"]) table.align.push_back(row.is_string() ? row.get<std::string>() : std::string());
        }
        for (const json& m : entry.value("merged", json::array())) {
            if (m.is_array() && m.size() == 4 && m[0].is_number_integer() && m[1].is_number_integer() && m[2].is_number_integer() && m[3].is_number_integer()) {
                table.merged.push_back({m[0].get<int>(), m[1].get<int>(), m[2].get<int>(), m[3].get<int>()});
            }
        }
        table.resize(static_cast<int>(table.rows.size()), static_cast<int>(table.columns.size()));   // every row as wide as the table
        schematic.tables.push_back(table);
    }
    for (const json& wire : j.value("buses", json::array())) {
        schematic.wires.push_back({{wire.at(0).get<Coord>(), wire.at(1).get<Coord>()}, {wire.at(2).get<Coord>(), wire.at(3).get<Coord>()}, true});
    }
    std::vector<std::size_t> numbers[2];
    for (std::size_t w = 0; w < schematic.wires.size(); ++w) numbers[schematic.wires[w].bus ? 1 : 0].push_back(w);
    for (const int bus : {0, 1}) {
        for (const json& entry : j.value(bus ? "bus_lines" : "wire_lines", json::array())) {
            const int of = entry.value("of", -1);
            if (of < 0 || of >= static_cast<int>(numbers[bus].size())) continue;
            SchLine& line = schematic.wires[numbers[bus][static_cast<std::size_t>(of)]].line;
            lookFromJson(entry, line.width, line.colour, line.stroke);
        }
    }
    for (const json& text : j.value("texts", json::array())) {
        SchText note;
        note.text = text.value("text", "");
        note.at = toPoint(text.at("at"));
        note.size = text.value("size", note.size);
        note.rotation = text.value("rotation", 0);
        note.bold = text.value("bold", false), note.italic = text.value("italic", false);
        schematic.texts.push_back(note);
    }
    if (j.contains("bus_aliases") && j["bus_aliases"].is_object()) {
        for (const auto& [name, members] : j["bus_aliases"].items()) {
            if (members.is_string() && core::validBusAliasName(name)) schematic.busAliases[name] = members.get<std::string>();
        }
    }
    for (const json& at : j.value("no_connects", json::array())) {
        schematic.noConnects.push_back(toPoint(at));
    }
    if (j.contains("sheet")) schematic.sheet = sheetFrom(j["sheet"]);
    if (j.contains("frame")) {
        schematic.frame = frameFrom(j["frame"]);
        // The standard frame as it was before it had its zones: it gets them, as it is drawn now.
        FrameTemplate older = builtinFrame("Standard");
        older.zones = false;
        if (schematic.frame == older) schematic.frame.zones = true;
    }
    for (const json& entry : j.value("sheets", json::array())) {
        SchSheetBox box;
        box.name = entry.value("name", "");
        box.copyOf = entry.value("copy_of", "");
        if (entry.contains("at")) box.position = toPoint(entry["at"]);
        if (entry.contains("size") && entry["size"].is_array() && entry["size"].size() == 2) {
            box.width = entry["size"][0].get<Coord>();
            box.height = entry["size"][1].get<Coord>();
        }
        for (const json& pin : entry.value("pins", json::array())) {
            SheetPin read{pin.value("name", ""), toPoint(pin.at("at"))};
            labelShapeNamed(pin.value("shape", std::string("bidirectional")), read.shape);
            box.pins.push_back(read);
        }
        schematic.boxes.push_back(box);
        schematic.children.push_back(entry.contains("schematic") ? schematicFrom(entry["schematic"]) : Schematic{});
    }
    return schematic;
}

json anchorJson(const DimAnchor& anchor) {
    json j = {{"edge", anchor.edge}};
    switch (anchor.kind) {
        case DimAnchor::Kind::Board: j["board"] = true; break;
        case DimAnchor::Kind::Footprint: j["footprint"] = anchor.name; break;
        case DimAnchor::Kind::Part: j["part"] = anchor.name; break;
        case DimAnchor::Kind::Pad: j["pad"] = anchor.name; break;
    }
    return j;
}

DimAnchor anchorFrom(const json& j) {
    DimAnchor anchor;
    anchor.edge = j.value("edge", "centre");
    if (j.contains("footprint")) {
        anchor.kind = DimAnchor::Kind::Footprint;
        anchor.name = j["footprint"].get<std::string>();
    } else if (j.contains("part")) {
        anchor.kind = DimAnchor::Kind::Part;
        anchor.name = j["part"].get<std::string>();
    } else if (j.contains("pad")) {
        anchor.kind = DimAnchor::Kind::Pad;
        anchor.name = j["pad"].get<std::string>();
    }
    return anchor;
}

// A mesh is saved as its numbers (32-bit, low byte first) in base64.
json partJson(const MechPart& part) {
    json j = {{"name", part.name}, {"at", json::array({part.position.x, part.position.y, part.z})},
              {"rotation", part.rotation}, {"colour", part.colour}, {"opacity", part.opacity}};
    if (part.kind == MechPart::Kind::Mesh) {
        std::string bytes;
        if (part.mesh) {
            bytes.resize(part.mesh->size() * 4);
            for (std::size_t i = 0; i < part.mesh->size(); ++i) {
                std::uint32_t bits;
                std::memcpy(&bits, &(*part.mesh)[i], 4);
                for (int k = 0; k < 4; ++k) bytes[i * 4 + k] = static_cast<char>((bits >> (8 * k)) & 0xff);
            }
        }
        j["mesh"] = toBase64(bytes);
        if (part.meshColours) j["mesh_colours"] = ModelTable::pack(*part.meshColours);
    } else {
        j["size"] = json::array({part.sizeX, part.sizeY, part.sizeZ});
        if (part.wall > 0) j["wall"] = part.wall;
        if (part.lid) j["lid"] = true;
        for (const MechPart::Opening& opening : part.openings) {
            json entry{{"side", opening.side}, {"along", opening.along}, {"up", opening.up}, {"size", json::array({opening.width, opening.height})}};
            if (opening.round) entry["round"] = true;
            j["openings"].push_back(entry);
        }
    }
    return j;
}

MechPart partFrom(const json& j) {
    MechPart part;
    part.name = j.value("name", "");
    part.position = {j.at("at").at(0).get<Coord>(), j.at("at").at(1).get<Coord>()};
    part.z = j.at("at").at(2).get<Coord>();
    part.rotation = j.value("rotation", 0.0);
    part.colour = j.value("colour", part.colour);
    part.opacity = j.value("opacity", 1.0);
    if (j.contains("mesh")) {
        part.kind = MechPart::Kind::Mesh;
        const std::string bytes = fromBase64(j["mesh"].get<std::string>());
        auto mesh = std::make_shared<std::vector<float>>(bytes.size() / 4);
        for (std::size_t i = 0; i < mesh->size(); ++i) {
            std::uint32_t bits = 0;
            for (int k = 3; k >= 0; --k) bits = (bits << 8) | static_cast<unsigned char>(bytes[i * 4 + k]);
            std::memcpy(&(*mesh)[i], &bits, 4);
        }
        mesh->resize(mesh->size() / 9 * 9);
        part.mesh = mesh;
        if (j.contains("mesh_colours")) {
            part.meshColours = std::make_shared<std::vector<std::uint32_t>>(ModelTable::unpack<std::uint32_t>(j["mesh_colours"].get<std::string>()));
        }
    } else {
        part.sizeX = j.at("size").at(0).get<Coord>();
        part.sizeY = j.at("size").at(1).get<Coord>();
        part.sizeZ = j.at("size").at(2).get<Coord>();
        part.wall = j.value("wall", Coord{0});
        part.lid = j.value("lid", false);
        const json openings = j.value("openings", json::array());
        for (const json& entry : openings) {
            MechPart::Opening opening;
            opening.side = entry.value("side", std::string("near"));
            opening.along = entry.value("along", Coord{0});
            opening.up = entry.value("up", Coord{0});
            if (entry.contains("size") && entry["size"].size() == 2) {
                opening.width = entry["size"][0].get<Coord>();
                opening.height = entry["size"][1].get<Coord>();
            }
            opening.round = entry.value("round", false);
            part.openings.push_back(opening);
        }
    }
    return part;
}

}  // namespace

std::string writeBoard(const Board& board) {
    json j;
    j["format"] = "ctrlboard";
    j["version"] = kFormatVersion;
    j["units"] = "nm";
    j["name"] = board.name;
    j["copper_layers"] = board.copperLayers;
    if (board.gridOrigin.x != 0 || board.gridOrigin.y != 0) j["grid_origin"] = {board.gridOrigin.x, board.gridOrigin.y};
    j["thickness"] = board.thickness;
    for (const Board::StackLayer& layer : board.stackup) {
        json entry = {{"name", layer.name}, {"thickness", layer.thickness}};
        if (layer.copper) entry["copper"] = true;
        else entry["epsilon"] = layer.epsilon;
        j["stackup"].push_back(entry);
    }
    j["outline"] = json::array();
    if (board.outlineIsPreset()) j["outline_preset"] = true;
    for (Point p : board.outline) j["outline"].push_back(point(p));
    j["rules"] = {{"clearance", board.rules.clearance}, {"track_width", board.rules.trackWidth},
                  {"via_diameter", board.rules.viaDiameter}, {"via_drill", board.rules.viaDrill},
                  {"edge_clearance", board.rules.edgeClearance},
                  {"min_track_width", board.rules.minTrackWidth}, {"min_via_drill", board.rules.minViaDrill},
                  {"hole_clearance", board.rules.holeClearance}, {"min_via_diameter", board.rules.minViaDiameter},
                  {"min_annular_ring", board.rules.minAnnularRing}, {"min_hole", board.rules.minHole},
                  {"hole_to_hole", board.rules.holeToHole}, {"silk_clearance", board.rules.silkClearance},
                  {"courtyard_clearance", board.rules.courtyardClearance},
                  {"diff_pair_skew", board.rules.diffPairSkew}};
    if (board.rules.diffPairGap > 0) j["rules"]["diff_pair_gap"] = board.rules.diffPairGap;
    if (board.rules.diffPairUncoupled > 0) j["rules"]["diff_pair_uncoupled"] = board.rules.diffPairUncoupled;
    if (board.rules.neckWidth > 0) j["rules"]["neck_width"] = board.rules.neckWidth;
    if (board.rules.neckLength > 0) j["rules"]["neck_length"] = board.rules.neckLength;
    if (board.rules.microViaDiameter > 0 && board.rules.microViaDrill > 0) {
        j["rules"]["micro_via_diameter"] = board.rules.microViaDiameter;
        j["rules"]["micro_via_drill"] = board.rules.microViaDrill;
    }
    if (!board.rules.viasCovered) j["rules"]["vias_covered"] = false;
    if (!board.rules.viaSpans.empty()) {
        json spans = json::array();
        for (const auto& [first, last] : board.rules.viaSpans) spans.push_back({first, last});
        j["rules"]["via_spans"] = spans;
    }
    if (!board.rules.pairClearances.empty()) {
        j["rules"]["pair_clearances"] = json::array();
        for (const PairClearance& rule : board.rules.pairClearances) j["rules"]["pair_clearances"].push_back({{"a", rule.a}, {"b", rule.b}, {"clearance", rule.clearance}});
    }
    if (!board.rules.classes.empty()) {
        json classes = json::array();
        for (const NetClass& netClass : board.rules.classes) {
            json entry = {{"name", netClass.name}, {"nets", netClass.patterns}};
            if (netClass.clearance > 0) entry["clearance"] = netClass.clearance;
            if (netClass.trackWidth > 0) entry["track_width"] = netClass.trackWidth;
            if (netClass.viaDiameter > 0) entry["via_diameter"] = netClass.viaDiameter;
            if (netClass.viaDrill > 0) entry["via_drill"] = netClass.viaDrill;
            if (netClass.impedance > 0) entry["impedance"] = netClass.impedance;
            if (netClass.diffImpedance > 0) entry["diff_impedance"] = netClass.diffImpedance;
            if (netClass.coplanarGap > 0) entry["coplanar_gap"] = netClass.coplanarGap;
            classes.push_back(entry);
        }
        j["rules"]["classes"] = classes;
    }
    if (board.rules.maskExpansion != fromMm(0.05)) j["rules"]["mask_expansion"] = board.rules.maskExpansion;
    if (board.rules.pasteShrink != 0) j["rules"]["paste_shrink"] = board.rules.pasteShrink;
    if (board.rules.stencilThickness != fromMm(0.12)) j["rules"]["stencil_thickness"] = board.rules.stencilThickness;
    if (board.rules.pasteAreaRatio != 0.66) j["rules"]["paste_area_ratio"] = board.rules.pasteAreaRatio;
    if (board.rules.pasteAspectRatio != 1.5) j["rules"]["paste_aspect_ratio"] = board.rules.pasteAspectRatio;
    if (board.rules.maskBridge != fromMm(0.1)) j["rules"]["mask_bridge"] = board.rules.maskBridge;
    if (std::any_of(board.rules.layerUse.begin(), board.rules.layerUse.end(), [](LayerUse use) { return use != LayerUse::Any; })) {
        j["rules"]["layer_use"] = json::array();
        for (LayerUse use : board.rules.layerUse) {
            j["rules"]["layer_use"].push_back(use == LayerUse::Horizontal ? "horizontal" : use == LayerUse::Vertical ? "vertical" : use == LayerUse::Power ? "power" : "any");
        }
    }
    if (!board.rules.excluded.empty()) {
        j["rules"]["excluded"] = json::array();
        for (const Rules::Excluded& excluded : board.rules.excluded) {
            j["rules"]["excluded"].push_back({{"type", excluded.type}, {"at", point(excluded.at)}});
        }
    }
    if (!board.rules.severity.empty()) {
        json severity = json::object();
        for (const auto& [type, weight] : board.rules.severity) {
            severity[type] = severityName(weight);
        }
        j["rules"]["severity"] = severity;
    }
    j["nets"] = json::array();
    for (std::size_t i = 1; i < board.nets.size(); ++i) {
        json net = {{"name", board.nets[i].name}};
        if (board.nets[i].trackWidth > 0) net["track_width"] = board.nets[i].trackWidth;
        j["nets"].push_back(net);
    }
    j["footprints"] = json::array();
    ModelTable table;
    for (const Footprint& footprint : board.footprints) j["footprints"].push_back(footprintJson(footprint, &board, &table));
    j["tracks"] = json::array();
    for (const Track& track : board.tracks) {
        j["tracks"].push_back({{"net", board.nets[track.net].name}, {"layer", board.layerName(track.layer)},
                               {"from", point(track.a)}, {"to", point(track.b)}, {"width", track.width}});
        if (track.bow != 0) j["tracks"].back()["bow"] = track.bow;   // an arc
        if (track.id > 0) j["tracks"].back()["id"] = track.id;
        if (track.teardrop) j["tracks"].back()["teardrop"] = true;
        if (track.locked) j["tracks"].back()["locked"] = true;
        if (track.group != 0) j["tracks"].back()["group"] = track.group;
    }
    j["vias"] = json::array();
    for (const Via& via : board.vias) {
        j["vias"].push_back({{"net", board.nets[via.net].name}, {"at", point(via.position)},
                             {"diameter", via.diameter}, {"drill", via.drill}});
        if (via.locked) j["vias"].back()["locked"] = true;
        if (via.group != 0) j["vias"].back()["group"] = via.group;
        if (via.id > 0) j["vias"].back()["id"] = via.id;
        if (!viaIsThrough(board, via)) {
            j["vias"].back()["layers"] = {board.layerName(viaFirstLayer(board, via)), board.layerName(viaLastLayer(board, via))};
        }
    }
    if (!board.schematic.empty() || !board.schematic.busAliases.empty()) {
        j["schematic"] = schematicJson(board.schematic);
    }
    // The fill of a zone is not saved: it is worked out again when the board is read.
    if (!board.zones.empty()) {
        j["zones"] = json::array();
        for (const Zone& zone : board.zones) {
            json entry = {{"net", zone.net > 0 ? board.nets[zone.net].name : std::string()}, {"layer", board.layerName(zone.layer)},
                          {"min_width", zone.minWidth}, {"outline", json::array()}};
            if (zone.padConnection != Zone::PadConnection::Solid) {
                entry["pads"] = zone.padConnection == Zone::PadConnection::Thermal ? "thermal" : "none";
                entry["thermal_gap"] = zone.thermalGap;
                entry["spoke_width"] = zone.spokeWidth;
            }
            for (Point p : zone.outline) entry["outline"].push_back(point(p));
            if (zone.keepIslands) entry["keep_islands"] = true;
            if (zone.solid) entry["solid"] = true;
            if (zone.group != 0) entry["group"] = zone.group;
            if (!zone.name.empty()) entry["name"] = zone.name;
            if (zone.clearance > 0) entry["clearance"] = zone.clearance;
            if (zone.priority != 0) entry["priority"] = zone.priority;
            if (zone.hatched) {
                entry["hatched"] = true;
                entry["hatch_width"] = zone.hatchWidth;
                entry["hatch_gap"] = zone.hatchGap;
                if (zone.hatchAngle != 0) entry["hatch_angle"] = zone.hatchAngle;
            }
            if (zone.edgeClearance > 0) entry["edge_clearance"] = zone.edgeClearance;
            j["zones"].push_back(entry);
        }
    }
    if (!board.drawings.empty()) {
        j["drawings"] = graphicsJson(board.drawings);
    }
    // Dimensions that follow what they measure: which group of drawings, and what each end holds on to.
    for (const LayerDimension& dimension : board.layerDimensions) {
        const auto end = [](const DimensionEnd& e) {
            json out = {{"at", point(e.at)}};
            if (!e.footprint.empty()) {
                out["footprint"] = e.footprint;
                out["local"] = point(e.local);
            } else if (e.via > 0) {
                out["via"] = e.via;
            } else if (e.track > 0) {
                out["track"] = e.track;
                out["along"] = e.along;
            } else if (e.drawing > 0) {
                out["drawing"] = e.drawing;
                out["side"] = e.side;
                out["along"] = e.along;
            } else if (e.outline >= 0) {
                out["outline"] = e.outline;
                if (e.cutout >= 0) out["cutout"] = e.cutout;
                if (e.corners > 0) out["corners"] = e.corners;
            }
            return out;
        };
        j["layer_dimensions"].push_back({{"group", dimension.group}, {"offset", dimension.offset}, {"size", dimension.textSize},
                                         {"a", end(dimension.a)}, {"b", end(dimension.b)}});
    }
    for (const Board::LengthGroup& group : board.lengthGroups) {
        json entry = {{"name", group.name}, {"nets", group.nets}, {"tolerance", group.tolerance}};
        if (group.target > 0) entry["target"] = group.target;
        j["length_groups"].push_back(entry);
    }
    if (board.teardrops) j["teardrops"] = true;
    if (!board.groupParents.empty()) {
        j["group_parents"] = json::array();
        for (const auto& [child, parent] : board.groupParents) j["group_parents"].push_back({child, parent});
    }
    if (!board.variants.empty()) {
        j["variants"] = json::array();
    }
    if (!board.placementOffsets.empty()) {
        json offsets = json::object();
        for (const auto& [key, offset] : board.placementOffsets) offsets[key] = json::array({offset.x, offset.y});
        j["placement_offsets"] = offsets;
    }
    if (!board.placementRotations.empty()) {
        j["placement_rotations"] = board.placementRotations;
    }
    if (!board.rails.empty()) {
        j["power_rails"] = json::array();
        for (const PowerRail& rail : board.rails) {
            json entry = {{"net", rail.net}, {"voltage", rail.voltage}, {"return", rail.returnNet}, {"sources", rail.sources}, {"loads", json::array()}};
            for (const PowerRail::Load& load : rail.loads) entry["loads"].push_back({{"at", load.at}, {"amperes", load.amperes}});
            j["power_rails"].push_back(entry);
        }
    }
    for (const auto& [reference, heat] : board.partHeat) {
        j["part_heat"][reference] = {{"watts", heat.watts}, {"theta_jb", heat.thetaJB}, {"limit", heat.limit}};
    }
    if (!(board.cooling == BoardCooling{})) j["cooling"] = {{"ambient", board.cooling.ambient}, {"air_speed", board.cooling.airSpeed}};
    if (!board.offers.empty()) {
        j["offers"] = json::array();
        for (const Offer& offer : board.offers) {
            json entry = {{"mpn", offer.mpn}, {"supplier", offer.supplier}, {"currency", offer.currency}};
            if (!offer.sku.empty()) entry["sku"] = offer.sku;
            if (!offer.url.empty()) entry["url"] = offer.url;
            if (!offer.fetched.empty()) entry["fetched"] = offer.fetched;
            if (offer.stock >= 0) entry["stock"] = offer.stock;
            if (offer.minimum != 1) entry["minimum"] = offer.minimum;
            if (offer.multiple != 1) entry["multiple"] = offer.multiple;
            entry["breaks"] = json::array();
            for (const PriceBreak& price : offer.breaks) entry["breaks"].push_back({price.quantity, price.unitPrice});
            j["offers"].push_back(entry);
        }
    }
    if (!board.variants.empty()) {
        for (const Board::Variant& variant : board.variants) {
            j["variants"].push_back({{"name", variant.name}, {"not_placed", variant.notPlaced}, {"values", variant.values}});
            if (!variant.fields.empty()) j["variants"].back()["fields"] = variant.fields;
        }
        if (!board.shownVariant.empty()) j["shown_variant"] = board.shownVariant;
    }
    if (!board.cutouts.empty()) {
        j["cutouts"] = json::array();
        for (const std::vector<Point>& cutout : board.cutouts) {
            json corners = json::array();
            for (Point p : cutout) corners.push_back(point(p));
            j["cutouts"].push_back(corners);
        }
    }
    if (!board.ruleAreas.empty()) {
        j["rule_areas"] = json::array();
        for (const RuleArea& area : board.ruleAreas) {
            json entry = {{"name", area.name}, {"layer", area.layer < 0 ? std::string("all") : board.layerName(area.layer)},
                          {"clearance", area.clearance}, {"min_track_width", area.minTrackWidth}, {"outline", json::array()}};
            for (Point p : area.outline) entry["outline"].push_back(point(p));
            if (area.trackWidth > 0) entry["track_width"] = area.trackWidth;
            if (area.viaDiameter > 0) entry["via_diameter"] = area.viaDiameter;
            if (area.viaDrill > 0) entry["via_drill"] = area.viaDrill;
            if (area.group != 0) entry["group"] = area.group;
            j["rule_areas"].push_back(entry);
        }
    }
    if (!board.keepouts.empty()) {
        j["keepouts"] = json::array();
        for (const Keepout& keepout : board.keepouts) {
            json entry = {{"layer", keepout.layer < 0 ? std::string("all") : board.layerName(keepout.layer)}, {"outline", json::array()}};
            for (Point p : keepout.outline) entry["outline"].push_back(point(p));
            if (!keepout.copper) entry["copper"] = false;
            if (keepout.parts) entry["parts"] = true;
            if (!keepout.tracks) entry["tracks"] = false;
            if (!keepout.vias) entry["vias"] = false;
            if (keepout.group != 0) entry["group"] = keepout.group;
            j["keepouts"].push_back(entry);
        }
    }
    if (!board.parts.empty()) {
        j["mechanical"] = json::array();
        for (const MechPart& part : board.parts) j["mechanical"].push_back(partJson(part));
    }
    if (!board.dimensions.empty()) {
        j["dimensions"] = json::array();
        for (const Dimension& dimension : board.dimensions) {
            j["dimensions"].push_back({{"name", dimension.name}, {"axis", std::string(1, dimension.axis)},
                                       {"from", anchorJson(dimension.from)}, {"to", anchorJson(dimension.to)}});
        }
    }
    std::string text = j.dump(1);
    if (!table.models.empty()) {
        // The models go last, one long line each, so the rest of the file stays readable.
        text.erase(text.rfind('}'));
        while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) text.pop_back();
        text += ",\n \"models\": {";
        bool first = true;
        for (const auto& [name, mesh] : table.models) {
            text += (first ? "\n  " : ",\n  ") + ModelTable::line(name, *mesh);
            first = false;
        }
        text += "\n }\n}";
    }
    return text + "\n";
}

Board readBoard(const std::string& text) {
    try {
        const json j = parsed(text);
        if (j.value("format", "") != "ctrlboard") {
            throw std::runtime_error("This is not a ctrlEDA board file");
        }
        if (j.value("version", 0) > kFormatVersion) {
            throw std::runtime_error("The file was made by a newer ctrlEDA");
        }
        Board board;
        ModelTable table;
        table.read(j);
        board.name = j.value("name", "");
        board.copperLayers = j.value("copper_layers", 2);
        if (j.contains("grid_origin") && j["grid_origin"].is_array() && j["grid_origin"].size() == 2) {
            board.gridOrigin = {j["grid_origin"][0].get<Coord>(), j["grid_origin"][1].get<Coord>()};
        }
        board.thickness = j.value("thickness", board.thickness);
        {
            // A build that does not fit the board (written by hand, or for another number of layers) is left out.
            std::vector<Board::StackLayer> stack;
            for (const json& entry : j.value("stackup", json::array())) {
                if (!entry.is_object() || !entry.value("thickness", json()).is_number_integer()) continue;
                Board::StackLayer layer;
                layer.copper = entry.value("copper", json(false)).is_boolean() && entry.value("copper", false);
                layer.name = entry.value("name", json("")).is_string() ? entry.value("name", std::string()) : std::string();
                layer.thickness = entry["thickness"].get<Coord>();
                layer.epsilon = entry.value("epsilon", json(0)).is_number() ? entry.value("epsilon", 0.0) : 0.0;
                stack.push_back(layer);
            }
            if (!stack.empty() && stackupProblem(stack, board.copperLayers).empty()) setStackup(board, stack);  // the thickness is their sum
        }
        if (board.copperLayers < 1 || board.copperLayers > 32) {
            throw std::runtime_error("A board has 1 to 32 copper layers");
        }
        for (const json& p : j.value("outline", json::array())) board.outline.push_back(toPoint(p));
        if (j.value("outline_preset", false)) board.presetOutline = board.outline;
        if (j.contains("rules")) {
            const json& r = j["rules"];
            Rules& rules = board.rules;
            rules.clearance = r.value("clearance", rules.clearance);
            rules.trackWidth = r.value("track_width", rules.trackWidth);
            rules.viaDiameter = r.value("via_diameter", rules.viaDiameter);
            rules.viaDrill = r.value("via_drill", rules.viaDrill);
            rules.edgeClearance = r.value("edge_clearance", rules.edgeClearance);
            rules.minTrackWidth = r.value("min_track_width", rules.minTrackWidth);
            rules.minViaDrill = r.value("min_via_drill", rules.minViaDrill);
            // A file from before holes had a rule of their own: they kept the distance of the board edge.
            rules.holeClearance = r.value("hole_clearance", rules.edgeClearance);
            rules.minViaDiameter = r.value("min_via_diameter", rules.minViaDiameter);
            rules.minAnnularRing = r.value("min_annular_ring", rules.minAnnularRing);
            rules.minHole = r.value("min_hole", rules.minHole);
            rules.holeToHole = r.value("hole_to_hole", rules.holeToHole);
            rules.silkClearance = r.value("silk_clearance", rules.silkClearance);
            rules.courtyardClearance = r.value("courtyard_clearance", rules.courtyardClearance);
            rules.diffPairSkew = r.value("diff_pair_skew", rules.diffPairSkew);
            rules.diffPairGap = r.value("diff_pair_gap", json(0)).is_number_integer() ? std::max<Coord>(0, r.value("diff_pair_gap", Coord{0})) : 0;
            rules.neckWidth = r.value("neck_width", json(0)).is_number_integer() ? std::max<Coord>(0, r.value("neck_width", Coord{0})) : 0;
            rules.neckLength = r.value("neck_length", json(0)).is_number_integer() ? std::max<Coord>(0, r.value("neck_length", Coord{0})) : 0;
            rules.diffPairUncoupled = r.value("diff_pair_uncoupled", json(0)).is_number_integer() ? std::max<Coord>(0, r.value("diff_pair_uncoupled", Coord{0})) : 0;
            rules.viasCovered = r.value("vias_covered", true);
            if (r.value("micro_via_diameter", json(0)).is_number_integer() && r.value("micro_via_drill", json(0)).is_number_integer()) {
                const Coord diameter = r.value("micro_via_diameter", Coord{0}), drill = r.value("micro_via_drill", Coord{0});
                if (drill > 0 && diameter > drill) {
                    rules.microViaDiameter = diameter;
                    rules.microViaDrill = drill;
                }
            }
            // Blind and buried vias the maker drills: pairs of copper layers within the board, first before last.
            for (const json& span : r.value("via_spans", json::array())) {
                if (!span.is_array() || span.size() != 2 || !span[0].is_number_integer() || !span[1].is_number_integer()) continue;
                int first = span[0].get<int>(), last = span[1].get<int>();
                if (first > last) std::swap(first, last);
                if (first < 0 || last >= board.copperLayers || first == last) continue;
                if (std::find(rules.viaSpans.begin(), rules.viaSpans.end(), std::pair{first, last}) == rules.viaSpans.end()) rules.viaSpans.push_back({first, last});
            }
            for (const json& entry : r.value("pair_clearances", json::array())) {
                if (!entry.is_object()) continue;
                const PairClearance rule{entry.value("a", ""), entry.value("b", ""), entry.value("clearance", Coord{0})};
                if (!rule.a.empty() && !rule.b.empty() && rule.clearance > 0) rules.pairClearances.push_back(rule);
            }
            for (const json& entry : r.value("classes", json::array())) {
                NetClass netClass;
                netClass.name = entry.value("name", "");
                netClass.patterns = entry.value("nets", std::vector<std::string>{});
                netClass.clearance = entry.value("clearance", Coord{0});
                netClass.trackWidth = entry.value("track_width", Coord{0});
                netClass.viaDiameter = entry.value("via_diameter", Coord{0});
                netClass.viaDrill = entry.value("via_drill", Coord{0});
                netClass.impedance = entry.value("impedance", json(0)).is_number() ? std::max(0.0, entry.value("impedance", 0.0)) : 0.0;
                netClass.diffImpedance = entry.value("diff_impedance", json(0)).is_number() ? std::max(0.0, entry.value("diff_impedance", 0.0)) : 0.0;
                netClass.coplanarGap = entry.value("coplanar_gap", json(0)).is_number_integer() ? std::max<Coord>(0, entry.value("coplanar_gap", Coord{0})) : 0;
                rules.classes.push_back(netClass);
            }
            rules.maskExpansion = r.value("mask_expansion", rules.maskExpansion);
            rules.pasteShrink = r.value("paste_shrink", Coord{0});
            rules.stencilThickness = r.value("stencil_thickness", rules.stencilThickness);
            rules.pasteAreaRatio = r.value("paste_area_ratio", rules.pasteAreaRatio);
            rules.pasteAspectRatio = r.value("paste_aspect_ratio", rules.pasteAspectRatio);
            rules.maskBridge = r.value("mask_bridge", rules.maskBridge);
            for (const json& entry : r.value("layer_use", json::array())) {
                const std::string use = entry.is_string() ? entry.get<std::string>() : std::string();
                rules.layerUse.push_back(use == "horizontal" ? LayerUse::Horizontal : use == "vertical" ? LayerUse::Vertical : use == "power" ? LayerUse::Power : LayerUse::Any);
            }
            for (const json& entry : r.value("excluded", json::array())) {
                if (entry.contains("type") && entry.contains("at")) rules.excluded.push_back({entry["type"].get<std::string>(), toPoint(entry["at"])});
            }
            if (r.contains("severity") && r["severity"].is_object()) {
                for (const auto& [type, weight] : r["severity"].items()) {
                    if (weight.is_string()) rules.severity[type] = parseSeverity(weight.get<std::string>());
                }
            }
        }
        for (const json& net : j.value("nets", json::array())) {
            const int index = board.addNet(net.at("name").get<std::string>());
            board.nets[index].trackWidth = net.value("track_width", Coord{0});
        }
        for (const json& footprint : j.value("footprints", json::array())) {
            board.footprints.push_back(footprintFrom(footprint, &board, &table));
        }
        for (const json& t : j.value("tracks", json::array())) {
            Track track;
            track.net = t.contains("net") && !t["net"].get<std::string>().empty() ? board.addNet(t["net"].get<std::string>()) : 0;
            track.layer = board.findLayer(t.at("layer").get<std::string>());
            if (track.layer < 0) {
                throw std::runtime_error("Unknown layer: " + t.at("layer").get<std::string>());
            }
            track.a = toPoint(t.at("from"));
            track.b = toPoint(t.at("to"));
            track.width = t.at("width").get<Coord>();
            track.bow = t.value("bow", json(0)).is_number() ? t.value("bow", Coord(0)) : 0;
            track.id = t.value("id", json(0)).is_number_integer() ? std::max(0, t.value("id", 0)) : 0;
            track.teardrop = t.value("teardrop", false);
            track.locked = t.value("locked", false);
            track.group = t.value("group", json(0)).is_number_integer() ? t.value("group", 0) : 0;
            board.tracks.push_back(track);
        }
        for (const json& v : j.value("vias", json::array())) {
            Via via;
            via.net = v.contains("net") && !v["net"].get<std::string>().empty() ? board.addNet(v["net"].get<std::string>()) : 0;
            via.position = toPoint(v.at("at"));
            via.diameter = v.at("diameter").get<Coord>();
            via.drill = v.at("drill").get<Coord>();
            via.locked = v.value("locked", false);
            via.group = v.value("group", json(0)).is_number_integer() ? v.value("group", 0) : 0;
            via.id = v.value("id", json(0)).is_number_integer() ? std::max(0, v.value("id", 0)) : 0;
            if (v.contains("layers") && v["layers"].is_array() && v["layers"].size() == 2 && v["layers"][0].is_string() && v["layers"][1].is_string()) {
                // The layers a blind or buried via joins; what does not fit the board stays a through via.
                const int from = board.findLayer(v["layers"][0].get<std::string>()), to = board.findLayer(v["layers"][1].get<std::string>());
                if (from >= 0 && to >= 0 && from != to && from < board.copperLayers && to < board.copperLayers) setViaLayers(board, via, from, to);
            }
            board.vias.push_back(via);
        }
        for (const json& z : j.value("zones", json::array())) {
            Zone zone;
            const std::string zoneNet = z.at("net").get<std::string>();
            zone.net = zoneNet.empty() ? 0 : board.addNet(zoneNet);  // copper of no net: a shape drawn for its own sake
            zone.layer = board.findLayer(z.at("layer").get<std::string>());
            if (zone.layer < 0) {
                throw std::runtime_error("Unknown layer: " + z.at("layer").get<std::string>());
            }
            zone.minWidth = z.value("min_width", zone.minWidth);
            const std::string pads = z.value("pads", std::string("solid"));
            zone.padConnection = pads == "thermal" ? Zone::PadConnection::Thermal : pads == "none" ? Zone::PadConnection::None : Zone::PadConnection::Solid;
            zone.thermalGap = z.value("thermal_gap", zone.thermalGap);
            zone.spokeWidth = z.value("spoke_width", zone.spokeWidth);
            zone.keepIslands = z.value("keep_islands", false);
            zone.solid = z.value("solid", json(false)).is_boolean() && z.value("solid", false);
            for (const json& p : z.value("outline", json::array())) zone.outline.push_back(toPoint(p));
            zone.group = z.value("group", json(0)).is_number_integer() ? z.value("group", 0) : 0;
            zone.name = z.value("name", json("")).is_string() ? z.value("name", std::string()) : std::string();
            zone.clearance = z.value("clearance", json(0)).is_number_integer() ? std::max<Coord>(0, z.value("clearance", Coord{0})) : 0;
            zone.priority = z.value("priority", json(0)).is_number_integer() ? z.value("priority", 0) : 0;
            zone.hatched = z.value("hatched", json(false)).is_boolean() && z.value("hatched", false);
            if (z.value("hatch_width", json(0)).is_number_integer() && z.value("hatch_width", Coord{0}) > 0) zone.hatchWidth = z.value("hatch_width", Coord{0});
            if (z.value("hatch_gap", json(0)).is_number_integer() && z.value("hatch_gap", Coord{0}) > 0) zone.hatchGap = z.value("hatch_gap", Coord{0});
            if (z.value("hatch_angle", json(0)).is_number()) zone.hatchAngle = std::fmod(z.value("hatch_angle", 0.0), 360.0);
            if (z.value("edge_clearance", json(0)).is_number_integer()) zone.edgeClearance = std::max<Coord>(0, z.value("edge_clearance", Coord{0}));
            board.zones.push_back(zone);
        }
        if (j.contains("drawings")) {
            board.drawings = graphicsFrom(j["drawings"]);
        }
        for (const json& entry : j.value("layer_dimensions", json::array())) {
            if (!entry.is_object() || !entry.contains("a") || !entry.contains("b")) continue;
            const auto whole = [](const json& e) {
                const auto pair = [](const json& p) { return p.is_array() && p.size() == 2 && p[0].is_number_integer() && p[1].is_number_integer(); };
                return e.is_object() && e.contains("at") && pair(e["at"]) && (!e.contains("footprint") || (e["footprint"].is_string() && e.contains("local") && pair(e["local"]))) &&
                       (!e.contains("outline") || e["outline"].is_number_integer());
            };
            if (!whole(entry["a"]) || !whole(entry["b"]) || !entry.value("group", json(0)).is_number_integer() ||
                !entry.value("offset", json(0)).is_number_integer() || !entry.value("size", json(1)).is_number_integer()) {
                continue;  // written by hand and not whole: the drawings stay, they only do not follow
            }
            const auto end = [](const json& e) {
                DimensionEnd out;
                out.at = toPoint(e.at("at"));
                out.footprint = e.value("footprint", std::string());
                if (!out.footprint.empty()) out.local = toPoint(e.at("local"));
                else if (e.value("via", json(0)).is_number_integer() && e.value("via", 0) > 0) out.via = e.value("via", 0);
                else if (e.value("track", json(0)).is_number_integer() && e.value("track", 0) > 0) {
                    out.track = e.value("track", 0);
                    out.along = e.value("along", json(0.0)).is_number() ? std::clamp(e.value("along", 0.0), 0.0, 1.0) : 0.0;
                } else if (e.value("drawing", json(0)).is_number_integer() && e.value("drawing", 0) > 0) {
                    out.drawing = e.value("drawing", 0);
                    out.side = e.value("side", json(0)).is_number_integer() ? e.value("side", 0) : 0;
                    out.along = e.value("along", json(0.0)).is_number() ? std::clamp(e.value("along", 0.0), 0.0, 1.0) : 0.0;
                } else {
                    out.outline = e.value("outline", -1);
                    out.cutout = e.value("cutout", json(-1)).is_number_integer() ? e.value("cutout", -1) : -1;
                    out.corners = e.value("corners", json(0)).is_number_integer() ? e.value("corners", 0) : 0;
                }
                return out;
            };
            LayerDimension dimension;
            dimension.group = entry.value("group", 0);
            dimension.offset = entry.value("offset", Coord{0});
            dimension.textSize = entry.value("size", Coord{1'000'000});
            dimension.a = end(entry["a"]);
            dimension.b = end(entry["b"]);
            for (const FootprintGraphic& drawing : board.drawings) {
                if (drawing.group == dimension.group) {
                    dimension.layer = drawing.layer;
                    dimension.back = drawing.back;
                    break;
                }
            }
            if (dimension.group > 0 && dimension.textSize > 0) board.layerDimensions.push_back(dimension);
        }
        for (const json& entry : j.value("length_groups", json::array())) {
            if (!entry.is_object() || !entry.value("name", json()).is_string() || !entry.value("nets", json()).is_array()) continue;
            Board::LengthGroup group;
            group.name = entry["name"].get<std::string>();
            for (const json& net : entry["nets"]) {
                if (net.is_string() && !net.get<std::string>().empty()) group.nets.push_back(net.get<std::string>());
            }
            if (entry.value("tolerance", json(0)).is_number_integer()) group.tolerance = std::max<Coord>(0, entry.value("tolerance", group.tolerance));
            if (entry.value("target", json(0)).is_number_integer()) group.target = std::max<Coord>(0, entry.value("target", Coord{0}));
            if (!group.name.empty() && !group.nets.empty() && board.findLengthGroup(group.name) < 0) board.lengthGroups.push_back(group);
        }
        board.teardrops = j.value("teardrops", false);
        for (const json& link : j.value("group_parents", json::array())) {
            if (link.is_array() && link.size() == 2 && link[0].is_number_integer() && link[1].is_number_integer() && link[0] != link[1]) {
                board.groupParents[link[0].get<int>()] = link[1].get<int>();
            }
        }
        board.shownVariant = j.value("shown_variant", std::string());
        if (j.contains("placement_rotations")) board.placementRotations = j["placement_rotations"].get<std::map<std::string, double>>();
        if (j.contains("placement_offsets") && j["placement_offsets"].is_object()) {
            for (const auto& [key, offset] : j["placement_offsets"].items()) {
                if (offset.is_array() && offset.size() == 2 && offset[0].is_number_integer() && offset[1].is_number_integer()) {
                    board.placementOffsets[key] = {offset[0].get<Coord>(), offset[1].get<Coord>()};
                }
            }
        }
        for (const json& entry : j.value("power_rails", json::array())) {
            PowerRail rail;
            rail.net = entry.value("net", "");
            rail.voltage = entry.value("voltage", 3.3);
            rail.returnNet = entry.value("return", "");
            const json sources = entry.value("sources", json::array()), loads = entry.value("loads", json::array());
            for (const json& source : sources) rail.sources.push_back(source.get<std::string>());
            for (const json& load : loads) rail.loads.push_back({load.value("at", ""), load.value("amperes", 0.0)});
            if (!rail.net.empty()) board.rails.push_back(rail);
        }
        if (j.contains("part_heat")) {
            for (const auto& [reference, entry] : j["part_heat"].items()) {
                board.partHeat[reference] = {entry.value("watts", 0.0), entry.value("theta_jb", 0.0), entry.value("limit", 0.0)};
            }
        }
        if (j.contains("cooling")) board.cooling = {j["cooling"].value("ambient", 25.0), j["cooling"].value("air_speed", 0.0)};
        for (const json& entry : j.value("offers", json::array())) {
            Offer offer;
            offer.mpn = entry.value("mpn", "");
            offer.supplier = entry.value("supplier", "");
            offer.sku = entry.value("sku", "");
            offer.currency = entry.value("currency", "EUR");
            offer.url = entry.value("url", "");
            offer.fetched = entry.value("fetched", "");
            offer.stock = entry.value("stock", -1);
            offer.minimum = std::max(1, entry.value("minimum", 1));
            offer.multiple = std::max(1, entry.value("multiple", 1));
            for (const json& price : entry.value("breaks", json::array())) {
                if (price.is_array() && price.size() == 2) offer.breaks.push_back({price[0].get<int>(), price[1].get<double>()});
            }
            if (!offer.mpn.empty() || !offer.sku.empty()) board.offers.push_back(offer);
        }
        for (const json& entry : j.value("variants", json::array())) {
            Board::Variant variant;
            variant.name = entry.value("name", "");
            // The lists are kept while they are gone through: a range over a temporary would be gone at once.
            const json left = entry.value("not_placed", json::array()), values = entry.value("values", json::object());
            for (const json& reference : left) variant.notPlaced.insert(reference.get<std::string>());
            for (const auto& [reference, value] : values.items()) variant.values[reference] = value.get<std::string>();
            if (entry.contains("fields")) variant.fields = entry["fields"].get<std::map<std::string, std::map<std::string, std::string>>>();
            if (!variant.name.empty() && board.findVariant(variant.name) < 0) board.variants.push_back(variant);
        }
        for (const json& corners : j.value("cutouts", json::array())) {
            std::vector<Point> cutout;
            for (const json& p : corners) cutout.push_back(toPoint(p));
            if (cutout.size() >= 3) board.cutouts.push_back(cutout);
        }
        for (const json& entry : j.value("rule_areas", json::array())) {
            RuleArea area;
            area.name = entry.value("name", "");
            const std::string layer = entry.value("layer", "all");
            if (layer != "all") {
                for (int i = 0; i < board.copperLayers; ++i) {
                    if (board.layerName(i) == layer) area.layer = i;
                }
            }
            area.clearance = entry.value("clearance", Coord{0});
            area.minTrackWidth = entry.value("min_track_width", Coord{0});
            area.trackWidth = entry.value("track_width", json(0)).is_number_integer() ? std::max<Coord>(0, entry.value("track_width", Coord{0})) : 0;
            const Coord diameter = entry.value("via_diameter", json(0)).is_number_integer() ? entry.value("via_diameter", Coord{0}) : 0;
            const Coord drill = entry.value("via_drill", json(0)).is_number_integer() ? entry.value("via_drill", Coord{0}) : 0;
            if (drill > 0 && diameter > drill) area.viaDiameter = diameter, area.viaDrill = drill;
            for (const json& p : entry.value("outline", json::array())) area.outline.push_back(toPoint(p));
            area.group = entry.value("group", json(0)).is_number_integer() ? entry.value("group", 0) : 0;
            if (area.outline.size() >= 3) board.ruleAreas.push_back(area);
        }
        for (const json& k : j.value("keepouts", json::array())) {
            Keepout keepout;
            const std::string layer = k.value("layer", std::string("all"));
            keepout.layer = layer == "all" ? -1 : board.findLayer(layer);
            if (layer != "all" && keepout.layer < 0) {
                throw std::runtime_error("Unknown layer: " + layer);
            }
            for (const json& p : k.value("outline", json::array())) keepout.outline.push_back(toPoint(p));
            keepout.copper = k.value("copper", true);
            keepout.parts = k.value("parts", false);
            keepout.tracks = k.value("tracks", true);
            keepout.vias = k.value("vias", true);
            keepout.group = k.value("group", json(0)).is_number_integer() ? k.value("group", 0) : 0;
            board.keepouts.push_back(keepout);
        }
        if (j.contains("schematic")) {
            board.schematic = schematicFrom(j["schematic"]);
        }
        for (const json& part : j.value("mechanical", json::array())) board.parts.push_back(partFrom(part));
        for (const json& d : j.value("dimensions", json::array())) {
            Dimension dimension;
            dimension.name = d.value("name", "");
            const std::string axis = d.value("axis", "x");
            dimension.axis = axis.empty() ? 'x' : axis[0];
            dimension.from = anchorFrom(d.at("from"));
            dimension.to = anchorFrom(d.at("to"));
            board.dimensions.push_back(dimension);
        }
        checkBoard(board);
        fillZones(board);
        return board;
    } catch (const json::exception& error) {
        throw std::runtime_error(std::string("The board file is damaged: ") + error.what());
    }
}

std::string writeLibrary(const std::vector<Footprint>& footprints, const std::vector<SymbolDef>& symbols, bool withModels) {
    // One footprint or symbol per line: compact, and a change to one part is
    // one changed line for version control.
    std::string text = "{\n \"format\": \"ctrlboard-library\",\n \"version\": " + std::to_string(kFormatVersion) +
                       ",\n \"units\": \"nm\",\n \"footprints\": [";
    ModelTable table;
    for (std::size_t i = 0; i < footprints.size(); ++i) {
        text += (i ? ",\n  " : "\n  ") + footprintJson(footprints[i], nullptr, withModels ? &table : nullptr).dump();
    }
    text += footprints.empty() ? "],\n \"symbols\": [" : "\n ],\n \"symbols\": [";
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        text += (i ? ",\n  " : "\n  ") + symbolDefJson(symbols[i]).dump();
    }
    text += symbols.empty() ? "]" : "\n ]";
    if (!table.models.empty()) {
        text += ",\n \"models\": {";
        bool first = true;
        for (const auto& [name, mesh] : table.models) {
            text += (first ? "\n  " : ",\n  ") + ModelTable::line(name, *mesh);
            first = false;
        }
        text += "\n }";
    }
    text += "\n}\n";
    return text;
}

std::vector<Footprint> readLibrary(const std::string& text) {
    try {
        const json j = parsed(text);
        if (j.value("format", "") != "ctrlboard-library") {
            throw std::runtime_error("This is not a ctrlEDA library file");
        }
        std::vector<Footprint> footprints;
        ModelTable table;
        table.read(j);
        for (const json& footprint : j.value("footprints", json::array())) footprints.push_back(footprintFrom(footprint, nullptr, &table));
        return footprints;
    } catch (const json::exception& error) {
        throw std::runtime_error(std::string("The library file is damaged: ") + error.what());
    }
}

void readLibraryParts(const std::string& text, std::vector<Footprint>& footprints, std::vector<SymbolDef>& symbols) {
    try {
        const json j = parsed(text);
        if (j.value("format", "") != "ctrlboard-library") {
            throw std::runtime_error("This is not a ctrlEDA library file");
        }
        ModelTable table;
        table.read(j);
        if (const auto found = j.find("footprints"); found != j.end() && found->is_array()) {
            footprints.reserve(found->size());
            for (const json& footprint : *found) footprints.push_back(footprintFrom(footprint, nullptr, &table));
        }
        if (const auto found = j.find("symbols"); found != j.end() && found->is_array()) {
            symbols.reserve(found->size());
            for (const json& symbol : *found) symbols.push_back(symbolDefFrom(symbol));
        }
    } catch (const json::exception& error) {
        throw std::runtime_error(std::string("The library file is damaged: ") + error.what());
    }
}

std::vector<SymbolDef> readLibrarySymbols(const std::string& text) {
    try {
        const json j = parsed(text);
        if (j.value("format", "") != "ctrlboard-library") {
            throw std::runtime_error("This is not a ctrlEDA library file");
        }
        std::vector<SymbolDef> symbols;
        for (const json& symbol : j.value("symbols", json::array())) symbols.push_back(symbolDefFrom(symbol));
        return symbols;
    } catch (const json::exception& error) {
        throw std::runtime_error(std::string("The library file is damaged: ") + error.what());
    }
}

std::string readTextFile(const std::string& path) {
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot open " + path);
    }
    std::error_code unknown;
    const std::uintmax_t size = std::filesystem::file_size(std::filesystem::path(path), unknown);
    if (!unknown) checkFileSize(static_cast<std::size_t>(std::min<std::uintmax_t>(size, SIZE_MAX)), ImportLimits::fileBytes, path);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

namespace {

// The text in the file, written straight over what it held.
void writeInPlace(const std::filesystem::path& path, const std::string& text, const std::string& name) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    if (!file) {
        throw std::runtime_error("Cannot write " + name);
    }
}

}  // namespace

// The text goes to a file beside the one named, and only when all of it is there does that file take the
// name: a crash, a full disk or a lost network drive in the middle of saving leaves the file as it was.
void writeTextFile(const std::string& name, const std::string& text) {
    namespace fs = std::filesystem;
    fs::path path(name);
    std::error_code error;
    // A link stays a link: the file it points to gets the text.
    if (fs::is_symlink(path, error)) {
        const fs::path target = fs::read_symlink(path, error);
        if (!error) path = target.is_absolute() ? target : path.parent_path() / target;
    }
    const fs::file_status status = fs::status(path, error);
    const bool existed = !error && fs::exists(status);
    if (existed && (status.permissions() & fs::perms::owner_write) == fs::perms::none) {
        throw std::runtime_error("Cannot write " + name + ": the file is read-only");
    }
    fs::path part = path;
    part += ".saving";
    {
        std::ofstream file(part, std::ios::binary | std::ios::trunc);
        if (!file) {
            // A folder where no new file may be made, though the file itself may be written.
            writeInPlace(path, text, name);
            return;
        }
        file << text;
        file.close();
        if (!file) {
            fs::remove(part, error);
            throw std::runtime_error("Cannot write " + name);
        }
    }
    if (existed) fs::permissions(part, status.permissions(), error);
    std::error_code renamed;
    fs::rename(part, path, renamed);
    if (renamed) {
        // Windows refuses to replace a file another program holds open (a virus scanner, a backup):
        // the text is copied over it instead.
        std::error_code copied;
        fs::copy_file(part, path, fs::copy_options::overwrite_existing, copied);
        fs::remove(part, error);
        if (copied) throw std::runtime_error("Cannot write " + name + ": " + copied.message());
    }
}

void saveBoard(const Board& board, const std::string& path) { writeTextFile(path, writeBoard(board)); }
Board loadBoard(const std::string& path) { return readBoard(readTextFile(path)); }

}  // namespace ctrleda::io
