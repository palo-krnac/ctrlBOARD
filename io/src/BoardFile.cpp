#include "ctrlboard/io/BoardFile.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "ctrlboard/core/Zones.h"

namespace ctrlboard::io {
namespace {

using json = nlohmann::json;
using namespace ctrlboard::core;

constexpr int kFormatVersion = 1;

json point(Point p) { return json::array({p.x, p.y}); }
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
    throw std::runtime_error("Unknown pad shape: " + text);
}

// Pads name their net, so a file stays right when nets are added or removed by hand.
json footprintJson(const Footprint& footprint, const Board* board) {
    json pads = json::array();
    for (const Pad& pad : footprint.pads) {
        json entry = {{"name", pad.name}, {"type", name(pad.type)}, {"shape", name(pad.shape)},
                      {"at", point(pad.offset)}, {"size", json::array({pad.width, pad.height})}};
        if (pad.rotation != 0) entry["rotation"] = pad.rotation;
        if (pad.drill != 0) entry["drill"] = pad.drill;
        if (board && pad.net > 0) entry["net"] = board->nets[pad.net].name;
        pads.push_back(entry);
    }
    json result = {{"name", footprint.name}, {"pads", pads}};
    if (board) {
        result["reference"] = footprint.reference;
        result["at"] = point(footprint.position);
        result["rotation"] = footprint.rotation;
        result["side"] = footprint.side == Side::Front ? "front" : "back";
    }
    if (!footprint.value.empty()) result["value"] = footprint.value;
    if (footprint.doNotPlace) result["do_not_place"] = true;
    if (!footprint.fields.empty()) result["fields"] = footprint.fields;
    return result;
}

Footprint footprintFrom(const json& j, Board* board) {
    Footprint footprint;
    footprint.name = j.value("name", "");
    footprint.reference = j.value("reference", "");
    footprint.value = j.value("value", "");
    if (j.contains("at")) footprint.position = toPoint(j["at"]);
    footprint.rotation = j.value("rotation", 0.0);
    footprint.side = j.value("side", "front") == "back" ? Side::Back : Side::Front;
    footprint.doNotPlace = j.value("do_not_place", false);
    if (j.contains("fields")) footprint.fields = j["fields"].get<std::map<std::string, std::string>>();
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
        if (board && entry.contains("net")) pad.net = board->addNet(entry["net"].get<std::string>());
        footprint.pads.push_back(pad);
    }
    return footprint;
}

}  // namespace

std::string writeBoard(const Board& board) {
    json j;
    j["format"] = "ctrlboard";
    j["version"] = kFormatVersion;
    j["units"] = "nm";
    j["name"] = board.name;
    j["copper_layers"] = board.copperLayers;
    j["outline"] = json::array();
    for (Point p : board.outline) j["outline"].push_back(point(p));
    j["rules"] = {{"clearance", board.rules.clearance}, {"track_width", board.rules.trackWidth},
                  {"via_diameter", board.rules.viaDiameter}, {"via_drill", board.rules.viaDrill},
                  {"edge_clearance", board.rules.edgeClearance},
                  {"min_track_width", board.rules.minTrackWidth}, {"min_via_drill", board.rules.minViaDrill}};
    j["nets"] = json::array();
    for (std::size_t i = 1; i < board.nets.size(); ++i) {
        json net = {{"name", board.nets[i].name}};
        if (board.nets[i].trackWidth > 0) net["track_width"] = board.nets[i].trackWidth;
        j["nets"].push_back(net);
    }
    j["footprints"] = json::array();
    for (const Footprint& footprint : board.footprints) j["footprints"].push_back(footprintJson(footprint, &board));
    j["tracks"] = json::array();
    for (const Track& track : board.tracks) {
        j["tracks"].push_back({{"net", board.nets[track.net].name}, {"layer", board.layerName(track.layer)},
                               {"from", point(track.a)}, {"to", point(track.b)}, {"width", track.width}});
    }
    j["vias"] = json::array();
    for (const Via& via : board.vias) {
        j["vias"].push_back({{"net", board.nets[via.net].name}, {"at", point(via.position)},
                             {"diameter", via.diameter}, {"drill", via.drill}});
    }
    // The fill of a zone is not saved: it is worked out again when the board is read.
    if (!board.zones.empty()) {
        j["zones"] = json::array();
        for (const Zone& zone : board.zones) {
            json entry = {{"net", board.nets[zone.net].name}, {"layer", board.layerName(zone.layer)},
                          {"min_width", zone.minWidth}, {"outline", json::array()}};
            for (Point p : zone.outline) entry["outline"].push_back(point(p));
            j["zones"].push_back(entry);
        }
    }
    return j.dump(1) + "\n";
}

Board readBoard(const std::string& text) {
    try {
        const json j = json::parse(text);
        if (j.value("format", "") != "ctrlboard") {
            throw std::runtime_error("This is not a ctrlBOARD board file");
        }
        if (j.value("version", 0) > kFormatVersion) {
            throw std::runtime_error("The file was made by a newer ctrlBOARD");
        }
        Board board;
        board.name = j.value("name", "");
        board.copperLayers = j.value("copper_layers", 2);
        if (board.copperLayers < 1 || board.copperLayers > 32) {
            throw std::runtime_error("A board has 1 to 32 copper layers");
        }
        for (const json& p : j.value("outline", json::array())) board.outline.push_back(toPoint(p));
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
        }
        for (const json& net : j.value("nets", json::array())) {
            const int index = board.addNet(net.at("name").get<std::string>());
            board.nets[index].trackWidth = net.value("track_width", Coord{0});
        }
        for (const json& footprint : j.value("footprints", json::array())) {
            board.footprints.push_back(footprintFrom(footprint, &board));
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
            board.tracks.push_back(track);
        }
        for (const json& v : j.value("vias", json::array())) {
            Via via;
            via.net = v.contains("net") && !v["net"].get<std::string>().empty() ? board.addNet(v["net"].get<std::string>()) : 0;
            via.position = toPoint(v.at("at"));
            via.diameter = v.at("diameter").get<Coord>();
            via.drill = v.at("drill").get<Coord>();
            board.vias.push_back(via);
        }
        for (const json& z : j.value("zones", json::array())) {
            Zone zone;
            zone.net = board.addNet(z.at("net").get<std::string>());
            zone.layer = board.findLayer(z.at("layer").get<std::string>());
            if (zone.layer < 0) {
                throw std::runtime_error("Unknown layer: " + z.at("layer").get<std::string>());
            }
            zone.minWidth = z.value("min_width", zone.minWidth);
            for (const json& p : z.value("outline", json::array())) zone.outline.push_back(toPoint(p));
            board.zones.push_back(zone);
        }
        fillZones(board);
        return board;
    } catch (const json::exception& error) {
        throw std::runtime_error(std::string("The board file is damaged: ") + error.what());
    }
}

std::string writeLibrary(const std::vector<Footprint>& footprints) {
    json j = {{"format", "ctrlboard-library"}, {"version", kFormatVersion}, {"units", "nm"},
              {"footprints", json::array()}};
    for (const Footprint& footprint : footprints) j["footprints"].push_back(footprintJson(footprint, nullptr));
    return j.dump(1) + "\n";
}

std::vector<Footprint> readLibrary(const std::string& text) {
    try {
        const json j = json::parse(text);
        if (j.value("format", "") != "ctrlboard-library") {
            throw std::runtime_error("This is not a ctrlBOARD library file");
        }
        std::vector<Footprint> footprints;
        for (const json& footprint : j.at("footprints")) footprints.push_back(footprintFrom(footprint, nullptr));
        return footprints;
    } catch (const json::exception& error) {
        throw std::runtime_error(std::string("The library file is damaged: ") + error.what());
    }
}

std::string readTextFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot open " + path);
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

void writeTextFile(const std::string& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
    if (!file) {
        throw std::runtime_error("Cannot write " + path);
    }
}

void saveBoard(const Board& board, const std::string& path) { writeTextFile(path, writeBoard(board)); }
Board loadBoard(const std::string& path) { return readBoard(readTextFile(path)); }

}  // namespace ctrlboard::io
