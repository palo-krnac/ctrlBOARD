#include "ctrleda/mcp/Server.h"

#include <algorithm>
#include <thread>
#include <optional>
#include <atomic>
#include <array>
#include <fstream>
#include <iterator>
#include <sstream>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <iostream>
#include <istream>
#include <map>
#include <ostream>
#include <set>
#include <utility>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "ctrleda/core/BoardShape.h"
#include "ctrleda/core/PowerFlow.h"
#include "ctrleda/core/Logo.h"
#include "ctrleda/core/PinMap.h"
#include "ctrleda/io/PowerMap.h"
#include "ctrleda/core/Arrange.h"
#include "ctrleda/core/SchEdit.h"
#include "ctrleda/core/StrokeFont.h"
#include "ctrleda/core/Teardrops.h"
#include "ctrleda/core/Board.h"
#include "ctrleda/mcp/Session.h"
#include "ctrleda/core/Copper.h"
#include "ctrleda/core/Ipc7351.h"
#include "ctrleda/core/Model3d.h"
#include "ctrleda/core/OutlineFont.h"
#include "ctrleda/io/Stl.h"
#include "ctrleda/io/View3d.h"
#include "ctrleda/core/Zones.h"
#include "ctrleda/drc/Drc.h"
#include "ctrleda/io/BoardFile.h"
#include "ctrleda/io/Fabrication.h"
#include "ctrleda/io/Ipc2581.h"
#include "ctrleda/io/Odb.h"
#include "ctrleda/io/KicadImport.h"
#include "ctrleda/route/Tune.h"
#include "ctrleda/core/Length.h"
#include "ctrleda/core/PowerLoss.h"
#include "ctrleda/io/Outputs.h"
#include "ctrleda/io/Simulation.h"
#include "ctrleda/io/EagleImport.h"
#include "ctrleda/io/EasyEdaImport.h"
#include "ctrleda/io/AltiumImport.h"
#include "ctrleda/io/CadDrawing.h"
#include "ctrleda/io/Specctra.h"
#include "ctrleda/route/Router.h"
#include "ctrleda/route/Shove.h"
#include "ctrleda/route/PairRoute.h"
#include "ctrleda/route/Fanout.h"
#include "ctrleda/route/Walk.h"
#include "ctrleda/step/Step.h"

namespace ctrleda::mcp {
namespace {

using json = nlohmann::json;
using namespace ctrleda::core;

constexpr std::array<std::string_view, 3> kProtocolVersions = {
    "2025-06-18", "2025-03-26", "2024-11-05"};

// JSON-RPC error codes.
constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kInvalidParams = -32602;
constexpr int kInternalError = -32603;

constexpr int kDeepestMessage = 200;          // arrays and objects within each other; a tool needs less than ten
constexpr std::size_t kLargestBatch = 1000;   // messages in one array

constexpr std::size_t kUndoLevels = 50;

// Thrown by a tool when the request is well formed but cannot be done.
// It becomes a tool result with isError set, which the agent can read.
struct ToolError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Thrown when the arguments do not match the tool's input schema.
struct ParamError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Tool {
    std::string description;
    json properties;                    // JSON Schema of each argument
    std::vector<std::string> required;
    bool edits = false;                 // changes the board: an undo step is recorded
    std::function<json(const json&)> call;
};

json num(const std::string& description) { return {{"type", "number"}, {"description", description}}; }
json choice(const std::string& description, const std::vector<std::string>& values) {
    return {{"type", "string"}, {"description", description}, {"enum", values}};
}
json str(const std::string& description) { return {{"type", "string"}, {"description", description}}; }
// A text that is often a number - the name of a pin, a value such as 1m: written as either.
json either(const std::string& description) { return {{"type", {"string", "number"}}, {"description", description}}; }
json integer(const std::string& description) { return {{"type", "integer"}, {"description", description}}; }
json boolean(const std::string& description) { return {{"type", "boolean"}, {"description", description}}; }
json strings(const std::string& description) {
    return {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", description}};
}

double number(const json& args, const char* key) {
    if (!args.contains(key) || !args[key].is_number()) {
        throw ParamError(std::string("'") + key + "' must be a number");
    }
    const double value = args[key].get<double>();
    if (!std::isfinite(value)) throw ParamError(std::string("'") + key + "' is not a finite number");
    return value;
}

// Millimetres as the board keeps them. core::fromMm() holds a length too large to the largest there may be, which is
// right for files; an agent is told instead, or it would go on with a board that is not the one it asked for.
Coord fromMm(double mm) {
    constexpr double most = static_cast<double>(kFurthest) / 1e6;
    if (!std::isfinite(mm)) throw ParamError("A length is not a finite number");
    if (std::abs(mm) > most) {
        char text[96];
        std::snprintf(text, sizeof text, "%.6g mm is too far: lengths go up to %.0f mm", mm, most);
        throw ParamError(text);
    }
    return core::fromMm(mm);
}

const char* kindOf(const json& value) {
    if (value.is_number_integer()) return "a whole number";
    if (value.is_number()) return "a number";
    if (value.is_string()) return "a text";
    if (value.is_boolean()) return "true or false";
    if (value.is_array()) return "a list";
    if (value.is_object()) return "an object";
    return "null";
}

// Checks a value against the schema tools/list declares for it: the kind, the values allowed, and the same of what
// is inside. Keys the schema does not know are let through, as JSON Schema does.
void validate(const json& schema, const json& value, const std::string& where) {
    if (const auto type = schema.find("type"); type != schema.end() && type->is_array()) {
        // One of several kinds.
        const bool fits = std::any_of(type->begin(), type->end(), [&](const json& kind) {
            try {
                validate({{"type", kind}}, value, where);
                return true;
            } catch (const ParamError&) {
                return false;
            }
        });
        if (!fits) throw ParamError("'" + where + "' must not be " + kindOf(value));
    } else if (type != schema.end()) {
        const std::string& kind = type->get_ref<const std::string&>();
        // 3.0 is a whole number too: some clients have no other way to write one.
        const auto isWhole = [&] {
            if (value.is_number_integer()) return true;
            if (!value.is_number()) return false;
            const double number = value.get<double>();
            return std::isfinite(number) && number == std::floor(number);
        };
        const bool right = kind == "number"    ? value.is_number()
                           : kind == "integer" ? isWhole()
                           : kind == "string"  ? value.is_string()
                           : kind == "boolean" ? value.is_boolean()
                           : kind == "array"   ? value.is_array()
                           : kind == "object"  ? value.is_object()
                                               : true;
        if (!right) {
            const char* wanted = kind == "number"    ? "a number"
                                 : kind == "integer" ? "a whole number"
                                 : kind == "string"  ? "a string"
                                 : kind == "boolean" ? "true or false"
                                 : kind == "array"   ? "a list"
                                                     : "an object";
            throw ParamError("'" + where + "' must be " + wanted + ", not " + kindOf(value));
        }
        if (value.is_number() && !std::isfinite(value.get<double>())) throw ParamError("'" + where + "' is not a finite number");
    }
    if (const auto allowed = schema.find("enum"); allowed != schema.end() && std::find(allowed->begin(), allowed->end(), value) == allowed->end()) {
        std::string list;
        for (const json& one : *allowed) list += (list.empty() ? "" : ", ") + (one.is_string() ? one.get<std::string>() : one.dump());
        throw ParamError("'" + where + "' must be one of " + list);
    }
    if (const auto least = schema.find("minimum"); least != schema.end() && value.is_number() && value.get<double>() < least->get<double>()) {
        throw ParamError("'" + where + "' must be at least " + least->dump());
    }
    if (const auto most = schema.find("maximum"); most != schema.end() && value.is_number() && value.get<double>() > most->get<double>()) {
        throw ParamError("'" + where + "' must be at most " + most->dump());
    }
    if (const auto items = schema.find("items"); items != schema.end() && value.is_array()) {
        for (std::size_t i = 0; i < value.size(); ++i) validate(*items, value[i], where + "[" + std::to_string(i) + "]");
    }
    if (value.is_object()) {
        if (const auto required = schema.find("required"); required != schema.end()) {
            for (const json& key : *required) {
                if (!value.contains(key.get<std::string>())) throw ParamError("'" + where + "' needs '" + key.get<std::string>() + "'");
            }
        }
        if (const auto properties = schema.find("properties"); properties != schema.end()) {
            for (const auto& [key, inner] : properties->items()) {
                if (value.contains(key)) validate(inner, value[key], where + "." + key);
            }
        }
    }
}

// How deep arrays and objects lie within each other. The JSON reader copes with any depth, copying and writing what
// it read does not: each level takes a piece of the stack.
bool tooDeep(const std::string& text) {
    int depth = 0;
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted) {
            if (c == '\\') ++i;
            else if (c == '"') quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == '[' || c == '{') {
            if (++depth > kDeepestMessage) return true;
        } else if (c == ']' || c == '}') {
            --depth;
        }
    }
    return false;
}

// As one line. A text from a file that is not UTF-8 gets a mark in place of the wrong letters.
std::string written(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

double number(const json& args, const char* key, double fallback) {
    return args.contains(key) ? number(args, key) : fallback;
}
// A count or an angle in whole degrees; far more than any of them can be stays within what an int holds.
int whole(const json& args, const char* key, double fallback) {
    const double value = number(args, key, fallback);
    return value == value ? static_cast<int>(std::clamp(value, -1e6, 1e6)) : 0;
}
int whole(const json& args, const char* key) { return whole(args, key, number(args, key)); }
std::string text(const json& args, const char* key) {
    if (!args.contains(key) || !args[key].is_string()) {
        throw ParamError(std::string("'") + key + "' must be a string");
    }
    return args[key].get<std::string>();
}
std::string text(const json& args, const char* key, const std::string& fallback) {
    return args.contains(key) ? text(args, key) : fallback;
}
// How a wire is drawn: what `args` say of it, over what it was.
SchLine lineFrom(const json& args, SchLine line) {
    if (args.contains("width")) {
        const double mm = number(args, "width");
        if (mm < 0 || mm > 20) throw ParamError("'width' must be from 0 to 20 mm");
        line.width = fromMm(mm);
    }
    if (args.contains("colour")) {
        line.colour = text(args, "colour");
        const bool hex = line.colour.size() == 7 && line.colour[0] == '#' && line.colour.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos;
        if (!line.colour.empty() && !hex) throw ParamError("'colour' must be like #1e90ff");
    }
    if (args.contains("stroke")) {
        const std::string stroke = text(args, "stroke");
        if (stroke != "solid" && stroke != "dashed" && stroke != "dotted") throw ParamError("'stroke' must be solid, dashed or dotted");
        line.stroke = stroke == "dashed" ? SymbolGraphic::Stroke::Dashed : stroke == "dotted" ? SymbolGraphic::Stroke::Dotted : SymbolGraphic::Stroke::Default;
    }
    return line;
}
// A place or a distance that may be negative.
Coord position(const json& args, const char* key) { return fromMm(number(args, key)); }
Coord length(const json& args, const char* key) {
    const double mm = number(args, key);
    if (!(mm > 0)) {
        throw ParamError(std::string("'") + key + "' must be greater than zero");
    }
    if (fromMm(mm) <= 0) throw ParamError(std::string("'") + key + "' is less than a nanometre");
    return fromMm(mm);
}

std::string lowerCase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

// True when every word of `words` (separated by spaces) is in `text`.
bool containsWords(const std::string& text, const std::string& words) {
    std::size_t start = 0;
    while (start < words.size()) {
        std::size_t end = words.find(' ', start);
        if (end == std::string::npos) {
            end = words.size();
        }
        if (end > start && text.find(words.substr(start, end - start)) == std::string::npos) {
            return false;
        }
        start = end + 1;
    }
    return true;
}

double round3(double value) { return std::round(value * 1000) / 1000; }
json mmPoint(Point p) { return json::array({round3(toMm(p.x)), round3(toMm(p.y))}); }

}  // namespace

int Session::loadLibraries(const std::string& folder) { return addLibraries(readLibraryFolder(folder)); }

std::vector<Session::LibraryFile> Session::readLibraryFolder(const std::string& folder) {
    namespace fs = std::filesystem;
    std::error_code error;
    std::vector<fs::path> paths;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder, error)) {
        if (entry.is_regular_file(error) && entry.path().extension() == ".ctrllib") {
            paths.push_back(entry.path());
        }
    }
    std::sort(paths.begin(), paths.end());
    // Each file is read by itself; the threads take the next file not yet taken, the biggest first, so that
    // a big file at the end does not keep the others waiting.
    std::vector<std::optional<LibraryFile>> read(paths.size());
    std::vector<std::size_t> order(paths.size());
    std::vector<std::uintmax_t> sizes(paths.size());
    for (std::size_t i = 0; i < paths.size(); ++i) {
        order[i] = i;
        sizes[i] = fs::file_size(paths[i], error);
        if (error) sizes[i] = 0;
    }
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return sizes[a] > sizes[b]; });
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
        for (std::size_t taken = next++; taken < order.size(); taken = next++) {
            const fs::path& path = paths[order[taken]];
            try {
                LibraryFile file;
                file.name = path.stem().string();
                io::readLibraryParts(io::readTextFile(path.string()), file.footprints, file.symbols);
                // The 3D models of the library are in a file of the same name beside it.
                fs::path models = path;
                models.replace_extension(".ctrlmodels");
                std::error_code missing;
                // Of a pack installed without its models there is their list only (io::FarModel).
                if (!fs::exists(models, missing)) models.replace_extension(".ctrlfar");
                if (fs::exists(models, missing)) file.models = std::make_shared<io::ModelFile>(models.string());
                read[order[taken]] = std::move(file);
            } catch (const std::exception&) {
                // A damaged library file does not stop the others from loading.
            }
        }
    };
    const std::size_t threads = std::min<std::size_t>(paths.size(), std::max(1u, std::thread::hardware_concurrency()));
    std::vector<std::thread> helpers;
    for (std::size_t i = 1; i < threads; ++i) helpers.emplace_back(work);
    work();
    for (std::thread& helper : helpers) helper.join();
    std::vector<LibraryFile> files;
    for (std::optional<LibraryFile>& file : read) {
        if (file) files.push_back(std::move(*file));
    }
    return files;
}

int Session::addLibraries(std::vector<LibraryFile>&& files) {
    for (LibraryFile& file : files) {
        for (Footprint& footprint : file.footprints) {
            footprintLibrary[footprint.name] = file.name;
            library[footprint.name] = std::move(footprint);
        }
        for (SymbolDef& symbol : file.symbols) {
            symbolLibrary[symbol.name] = file.name;
            symbols[symbol.name] = std::move(symbol);
        }
        if (file.models) {
            modelFiles.push_back(file.models);
            modelFileOf[file.name] = file.models;
        }
    }
    return static_cast<int>(files.size());
}

std::string Session::libraryOfFootprint(const std::string& name) const {
    if (ownFootprints.count(name)) {
        return "My parts";
    }
    const auto found = footprintLibrary.find(name);
    return found == footprintLibrary.end() ? "ctrlEDA" : found->second;
}

std::string Session::libraryOfSymbol(const std::string& name) const {
    if (ownSymbols.count(name)) {
        return "My parts";
    }
    const auto found = symbolLibrary.find(name);
    return found == symbolLibrary.end() ? "ctrlEDA" : found->second;
}

void Session::resetLibraries() {
    library = core::basicFootprints();
    symbols = core::basicSymbols();
    ownFootprints.clear();
    ownSymbols.clear();
    footprintLibrary.clear();
    symbolLibrary.clear();
    modelFiles.clear();
    modelFileOf.clear();
}

bool Session::loadOwnLibrary(const std::string& path) {
    try {
        const std::string content = io::readTextFile(path);
        for (Footprint& footprint : io::readLibrary(content)) {
            ownFootprints.insert(footprint.name);
            library[footprint.name] = std::move(footprint);
        }
        for (SymbolDef& symbol : io::readLibrarySymbols(content)) {
            ownSymbols.insert(symbol.name);
            symbols[symbol.name] = std::move(symbol);
        }
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

void Session::saveOwnLibrary(const std::string& path) const {
    std::vector<Footprint> footprints;
    for (const std::string& name : ownFootprints) {
        const auto found = library.find(name);
        if (found != library.end()) {
            footprints.push_back(found->second);
        }
    }
    std::vector<SymbolDef> own;
    for (const std::string& name : ownSymbols) {
        const auto found = symbols.find(name);
        if (found != symbols.end()) {
            own.push_back(found->second);
        }
    }
    io::writeTextFile(path, io::writeLibrary(footprints, own));
}

const SymbolDef* Session::symbolFor(const Footprint& footprint) const {
    if (footprint.name.empty()) return nullptr;
    const auto bare = [](const std::string& name) {
        const std::size_t colon = name.rfind(':');
        return colon == std::string::npos ? name : name.substr(colon + 1);
    };
    // 1. A symbol whose parts get this footprint; the user's own before those of the libraries.
    const SymbolDef* named = nullptr;
    for (const auto& [name, symbol] : symbols) {
        if (symbol.footprint.empty() || bare(symbol.footprint) != footprint.name) continue;
        if (ownSymbols.count(name)) return &symbol;
        if (!named) named = &symbol;
    }
    if (named) return named;
    // 2. A symbol of the same name, as a module often is (ESP32-C6-MINI-1).
    if (const auto same = symbols.find(footprint.name); same != symbols.end()) return &same->second;
    // 3. The plain symbol of its kind, by how footprints are named, if the pins and the pads agree.
    std::set<std::string> pads;
    for (const Pad& pad : footprint.pads) {
        if (pad.type != PadType::Mechanical && !pad.name.empty()) pads.insert(pad.name);
    }
    const std::pair<const char*, const char*> kinds[] = {{"LED_", "LED"}, {"CP_", "C"}, {"C_", "C"}, {"R_", "R"}, {"L_", "L"}, {"D_", "D"}};
    for (const auto& [start, kind] : kinds) {
        if (footprint.name.rfind(start, 0) != 0) continue;
        const auto found = symbols.find(kind);
        if (found != symbols.end() && found->second.pins.size() == pads.size()) return &found->second;
        break;
    }
    return nullptr;
}

io::ModelFile* Session::modelFileWith(const std::string& name, const std::string& footprint) const {
    if (!footprint.empty()) {
        const auto library = footprintLibrary.find(footprint);
        const auto file = library == footprintLibrary.end() ? modelFileOf.end() : modelFileOf.find(library->second);
        if (file != modelFileOf.end() && file->second->has(name)) return file->second.get();
    }
    // Later libraries win, as with footprints of the same name.
    for (auto file = modelFiles.rbegin(); file != modelFiles.rend(); ++file) {
        if ((*file)->has(name)) return file->get();
    }
    return nullptr;
}

std::shared_ptr<const Mesh3> Session::findModel(const std::string& name, const std::string& footprint) const {
    io::ModelFile* file = modelFileWith(name, footprint);
    return file ? file->load(name) : nullptr;
}

bool Session::modelComing(const std::string& name, const std::string& footprint) const {
    const io::ModelFile* file = name.empty() ? nullptr : modelFileWith(name, footprint);
    return file && file->coming(name);
}

int Session::modelsArrived() {
    const auto lacking = [this] {
        return static_cast<int>(std::count_if(board.footprints.begin(), board.footprints.end(), [](const Footprint& footprint) { return !footprint.model; }));
    };
    const int before = lacking();
    resolveModels();
    if (!m_waitForLike.empty()) modelsOfLikePackages();
    return before - lacking();
}

void Session::takeEdges() {
    const bool seated = core::seatEnclosures(board);
    core::EdgeTaken taken = core::outlineFromEdgeDrawings(board);
    if (seated) taken = core::EdgeOutline;
    if (taken == core::EdgeNothing) return;
    edgeTaken = taken;
    if (!board.zones.empty()) core::fillZones(board);   // the copper keeps away from the new edge
}

void Session::refreshTeardrops() {
    if (!board.teardrops) {
        teardropsFor = 0;
        return;
    }
    // A number that changes when anything a teardrop depends on changes.
    std::size_t seen = 1469598103934665603ull;
    const auto mix = [&](std::int64_t value) { seen = (seen ^ static_cast<std::size_t>(value)) * 1099511628211ull; };
    for (const Track& track : board.tracks) {
        if (track.teardrop) continue;
        for (std::int64_t value : {track.a.x, track.a.y, track.b.x, track.b.y, track.width, track.bow, static_cast<Coord>(track.layer), static_cast<Coord>(track.net)}) mix(value);
    }
    for (const Via& via : board.vias) {
        for (std::int64_t value : {via.position.x, via.position.y, via.diameter, static_cast<Coord>(via.net)}) mix(value);
    }
    for (const Footprint& footprint : board.footprints) {
        for (std::int64_t value : {footprint.position.x, footprint.position.y, static_cast<Coord>(std::llround(footprint.rotation * 1000)),
                                   static_cast<Coord>(footprint.side == Side::Front), static_cast<Coord>(footprint.pads.size())}) mix(value);
    }
    mix(board.rules.clearance);
    if (seen == teardropsFor) {
        return;
    }
    teardropsFor = seen;
    addTeardrops(board);
    if (!board.zones.empty()) {
        fillZones(board);
    }
}

void Session::keepEnclosure(int footprint, const std::vector<int>& parts, const std::string& name) {
    Footprint made = core::enclosureWithFittings(board, footprint, parts, name);
    // The model stays in the file of the library it came from; one that is in none goes along.
    if (!made.modelName.empty() && findModel(made.modelName, board.footprints[static_cast<std::size_t>(footprint)].name)) made.model.reset();
    // The library needs the parts themselves too: those only this board has go there.
    for (int index : parts) {
        const Footprint& part = board.footprints[static_cast<std::size_t>(index)];
        if (library.count(part.name)) continue;
        Footprint plain = part;
        plain.reference.clear(), plain.position = {}, plain.rotation = 0, plain.side = Side::Front;
        plain.locked = plain.fitted = false, plain.group = 0;
        for (Pad& pad : plain.pads) pad.net = 0;
        library[part.name] = plain;
        ownFootprints.insert(part.name);
    }
    library[name] = made;
    ownFootprints.insert(name);
}

core::FittingsReport Session::putFittings(core::Board& on) const {
    const core::FittingsReport report = core::putFittings(on, core::enclosureFootprint(on), library);
    Schematic& sheet = on.schematic;
    std::erase_if(sheet.symbols, [&](const SchSymbol& symbol) {
        return !symbol.symbol.power && std::find(report.removed.begin(), report.removed.end(), symbol.reference) != report.removed.end();
    });
    // A column to the left of the parts there are, from the top down.
    constexpr Coord grid = 1'270'000;
    Point at{0, 0};
    if (!sheet.symbols.empty()) {
        at = sheet.symbols.front().position;
        for (const SchSymbol& symbol : sheet.symbols) at = {std::min(at.x, symbol.position.x), std::max(at.y, symbol.position.y)};
        at.x -= 32 * grid;
    }
    at = {at.x / grid * grid, at.y / grid * grid};
    for (const std::string& reference : report.added) {
        const Footprint& part = on.footprints[static_cast<std::size_t>(on.findFootprint(reference))];
        const SymbolDef* def = symbolFor(part);
        if (!def || def->power) continue;
        for (int unit = 1; unit <= std::max(1, def->units); ++unit) {
            SchSymbol symbol;
            symbol.unit = unit;
            symbol.symbol = symbolUnit(*def, unit);
            symbol.reference = reference;
            symbol.footprint = part.name;
            symbol.value = part.value.empty() ? symbol.symbol.value : part.value;
            symbol.fields = symbol.symbol.fields;
            Coord low = 0, high = 0;
            for (const SymbolPin& pin : symbol.symbol.pins) {
                const Coord y = pinPosition(symbol, pin).y;
                low = std::min(low, y), high = std::max(high, y);
            }
            at.y -= (high / grid + 1) * grid;
            symbol.position = at;
            at.y += (low / grid - 4) * grid;
            sheet.symbols.push_back(symbol);
        }
    }
    return report;
}

void Session::resolveModels() {
    for (Footprint& footprint : board.footprints) {
        if (!footprint.model && !footprint.modelName.empty()) {
            footprint.model = findModel(footprint.modelName, footprint.name);
            // As in modelsFromLibrary(): the footprint of the library may lie turned or mirrored against this one.
            const auto pattern = library.find(footprint.name);
            if (footprint.model && pattern != library.end() && pattern->second.modelName == footprint.modelName) {
                const PadFit fit = padFit(pattern->second, footprint);
                if (fit.turn >= 0 && !fit.identity()) footprint.model = fittedMesh(*footprint.model, fit.turn, fit.mirrored);
            }
        }
    }
}

int Session::modelsFromLibrary() {
    int given = 0;
    // One turned (or mirrored) copy of a model for all the parts that need the same.
    std::map<std::pair<std::shared_ptr<const Mesh3>, int>, std::shared_ptr<const Mesh3>> turned;  // keeps the source alive, so its address is never reused
    for (Footprint& footprint : board.footprints) {
        const auto found = library.find(footprint.name);
        if (footprint.model || found == library.end()) {
            continue;
        }
        if (!found->second.model && found->second.modelName.empty()) continue;   // none there: what the footprint names itself stays
        footprint.model = found->second.model;
        footprint.modelName = found->second.modelName;
        if (!footprint.model && !footprint.modelName.empty()) {
            footprint.model = findModel(footprint.modelName, footprint.name);
        }
        // The library's footprint may lie mirrored or turned against this one (a part on the back
        // imported from KiCad lies mirrored): the model is put the same way.
        footprint.modelPlacement = found->second.modelPlacement;
        const PadFit fit = padFit(found->second, footprint);
        if (footprint.model && fit.turn >= 0 && !fit.identity()) {
            auto& copy = turned[{footprint.model, fit.turn + (fit.mirrored ? 1000 : 0)}];
            if (!copy) copy = fittedMesh(*footprint.model, fit.turn, fit.mirrored);
            footprint.model = copy;
        }
        given += footprint.model ? 1 : 0;
    }
    return given;
}

namespace {

std::string lettersOf(const std::string& name) {
    std::string out;
    for (const char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

// The name of a model file without its folders and its ending: "R_0402_1005Metric".
std::string modelStem(const std::string& modelName) {
    std::string name = modelName.substr(modelName.find_last_of("/\\") + 1);
    const std::size_t dot = name.rfind('.');
    if (dot != std::string::npos && name.size() - dot <= 5) name.erase(dot);
    return name;
}

// "R0402" for R_0402_5MIL_DWS, R_0402_1005Metric, 0402R: the kind and the size of a chip part; "" for others.
std::string chipSize(const std::string& footprint, const std::string& reference) {
    std::string kind, size;
    for (const char* known : {"0201", "0402", "0603", "0805", "1206", "1210", "2010", "2512"}) {
        const std::size_t at = footprint.find(known);
        if (at == std::string::npos) continue;
        const bool alone = (at == 0 || !std::isdigit(static_cast<unsigned char>(footprint[at - 1]))) && (at + 4 >= footprint.size() || !std::isdigit(static_cast<unsigned char>(footprint[at + 4])));
        if (alone && (size.empty() || at < footprint.find(size))) size = known;
    }
    if (size.empty()) return {};
    for (const char c : reference) {
        if (!std::isalpha(static_cast<unsigned char>(c))) break;
        kind += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    if (footprint.rfind("LED", 0) == 0) kind = "LED";
    if (kind == "FB") kind = "L";
    return kind == "R" || kind == "C" || kind == "L" || kind == "LED" || kind == "D" ? kind + size : std::string();
}

// A KiCad board without its tracks, pours, drawings and dimensions: the footprints are read from it at once,
// nothing is poured.
std::string footprintsOnly(const std::string& text) {
    std::string out;
    int depth = 0;
    std::size_t begun = 0;
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted) {
            if (c == '\\') ++i;
            else if (c == '"') quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == '(') {
            if (++depth == 2) begun = i;
            if (depth == 1) out += text.substr(i, text.find_first_of("( \t\r\n", i + 1) - i) + ' ';
        } else if (c == ')') {
            if (depth-- == 2) {
                const std::string_view block = std::string_view(text).substr(begun, i + 1 - begun);
                const auto is = [&](std::string_view kind) { return block.substr(0, kind.size()) == kind; };
                if (is("(footprint") || is("(module") || is("(layers") || is("(net ") || is("(general") || is("(version") || is("(host")) out.append(block).push_back('\n');
            }
        }
    }
    return out + ")\n";
}

// The folder of the git repository a folder lies in, or "".
std::filesystem::path repositoryOf(const std::filesystem::path& folder) {
    std::error_code error;
    std::filesystem::path here = std::filesystem::absolute(folder, error);
    for (int i = 0; i < 12 && !here.empty(); ++i) {
        if (std::filesystem::exists(here / ".git", error)) return here;
        if (here == here.parent_path()) break;
        here = here.parent_path();
    }
    return {};
}

}  // namespace

int Session::modelsOfLikePackages() {
    // Real models of the same package under another name: the model file the footprint names, the same name
    // written otherwise (SOT23-5, SOT-23-5), a chip part of the same kind and size. The pads must lie alike.
    // Run again when models were fetched (modelsArrived), only for the footprints that waited.
    const std::set<std::string> waited = std::exchange(m_waitForLike, {});
    const auto wanted = [&](const Footprint& footprint) {
        return !footprint.model && footprint.pads.size() >= 2 && (waited.empty() || waited.count(footprint.name)) && !modelComing(footprint.modelName, footprint.name);
    };
    if (std::none_of(board.footprints.begin(), board.footprints.end(), wanted)) return 0;
    std::multimap<std::string, const Footprint*> known;
    for (const auto& [name, footprint] : library) {
        if (!footprint.model && footprint.modelName.empty()) continue;
        const std::string size = chipSize(name, name);
        std::set<std::string> keys{lettersOf(name), lettersOf(modelStem(footprint.modelName))};
        if (!size.empty()) keys.insert("chip " + size);
        for (const std::string& key : keys) {
            if (!key.empty()) known.emplace(key, &footprint);
        }
    }
    int given = 0;
    std::map<std::pair<std::shared_ptr<const Mesh3>, int>, std::shared_ptr<const Mesh3>> turned;
    for (Footprint& footprint : board.footprints) {
        if (!wanted(footprint)) continue;
        const std::string size = chipSize(footprint.name, footprint.reference);
        for (const std::string& key : {lettersOf(modelStem(footprint.modelName)), lettersOf(footprint.name), size.empty() ? std::string() : "chip " + size}) {
            if (key.empty()) continue;
            const auto [from, to] = known.equal_range(key);
            for (auto it = from; it != to && !footprint.model; ++it) {
                const Footprint& like = *it->second;
                if (like.pads.size() != footprint.pads.size()) continue;
                const PadFit fit = padFit(like, footprint, 400000);
                if (fit.turn < 0) continue;
                std::shared_ptr<const Mesh3> model = like.model ? like.model : findModel(like.modelName, like.name);
                if (!model && modelComing(like.modelName, like.name)) {
                    m_waitForLike.insert(footprint.name);
                    break;
                }
                if (!model) continue;
                if (!fit.identity()) {
                    auto& copy = turned[{model, fit.turn + (fit.mirrored ? 1000 : 0)}];
                    if (!copy) copy = fittedMesh(*model, fit.turn, fit.mirrored);
                    model = copy;
                }
                footprint.model = model;
                footprint.modelName.clear();
                footprint.modelPlacement = {};
                ++given;
            }
            if (footprint.model || m_waitForLike.count(footprint.name)) break;
        }
    }
    return given;
}

int Session::modelsForKicadBoard(const std::string& projectFolder) {
    modelsFromLibrary();
    std::vector<std::string> folders;
    if (!projectFolder.empty()) folders.push_back(projectFolder);
    // The whole repository: the models often lie beside another revision of the board only.
    const std::filesystem::path repository = projectFolder.empty() ? std::filesystem::path() : repositoryOf(projectFolder);
    if (!repository.empty()) folders.push_back(repository.string());
    for (const std::string& folder : step::kicadModelFolders()) folders.push_back(folder);
    step::ModelFinder finder;
    for (const std::string& folder : folders) finder.addFolder(folder);
    step::kicadModels(board, finder);
    // Footprints that name no model, or one that is nowhere: the other boards of the repository may name one
    // for the same footprint.
    const auto without = [this] {
        std::set<std::string> names;
        for (const Footprint& footprint : board.footprints) {
            if (!footprint.model && footprint.pads.size() >= 2) names.insert(footprint.name);
        }
        return names;
    };
    if (std::set<std::string> names = without(); !names.empty() && !repository.empty()) {
        std::error_code error;
        std::vector<std::filesystem::path> others;
        for (auto it = std::filesystem::recursive_directory_iterator(repository, std::filesystem::directory_options::skip_permission_denied, error);
             it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
            if (error) break;
            if (it->path().filename() == ".git") {
                it.disable_recursion_pending();
                continue;
            }
            if (it->path().extension() == ".kicad_pcb") others.push_back(it->path());
        }
        std::sort(others.rbegin(), others.rend());   // the later revisions first
        if (others.size() > 40) others.resize(40);
        for (const std::filesystem::path& path : others) {
            if (names.empty()) break;
            Board other;
            try {
                std::ifstream file(path, std::ios::binary);
                const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
                if (std::none_of(names.begin(), names.end(), [&](const std::string& name) { return text.find(name) != std::string::npos; })) continue;
                io::importKicadBoard(footprintsOnly(text), other);
            } catch (const std::exception&) {
                continue;
            }
            bool named = false;
            for (const Footprint& like : other.footprints) {
                if (like.modelName.empty() || !names.count(like.name)) continue;
                for (Footprint& footprint : board.footprints) {
                    if (footprint.model || footprint.name != like.name || footprint.side != like.side || footprint.pads.size() != like.pads.size()) continue;
                    if (footprint.modelName == like.modelName || !padFit(like, footprint).identity()) continue;
                    footprint.modelName = like.modelName;
                    footprint.modelPlacement = like.modelPlacement;
                    named = true;
                }
            }
            if (named && step::kicadModels(board, finder) > 0) names = without();
        }
    }
    modelsOfLikePackages();
    return static_cast<int>(std::count_if(board.footprints.begin(), board.footprints.end(), [](const Footprint& footprint) { return footprint.model != nullptr; }));
}

void Session::checkpoint() {
    undoStack.push_back(board);
    if (undoStack.size() > kUndoLevels) {
        undoStack.erase(undoStack.begin());
    }
    m_redoBefore = std::move(redoStack);
    redoStack.clear();
}

void Session::takeBack() {
    if (undoStack.empty()) return;
    board = std::move(undoStack.back());
    forgetCheckpoint();
}

void Session::forgetCheckpoint() {
    if (undoStack.empty()) return;
    undoStack.pop_back();
    redoStack = std::move(m_redoBefore);
    m_redoBefore.clear();
}

bool Session::undo() {
    if (undoStack.empty()) {
        return false;
    }
    redoStack.push_back(std::move(board));
    board = std::move(undoStack.back());
    undoStack.pop_back();
    return true;
}

bool Session::redo() {
    if (redoStack.empty()) {
        return false;
    }
    undoStack.push_back(std::move(board));
    board = std::move(redoStack.back());
    redoStack.pop_back();
    return true;
}

struct Server::Impl {
    std::unique_ptr<Session> owned;
    Session& session;
    Board& board;
    // The sheet the sch_ tools work on: the boxes to go through from the top sheet.
    std::vector<int> sheetPath;
    // The board as built in the variant named by the arguments, or as it is.
    Board variantBoard(const json& args) {
        const std::string name = args.value("variant", std::string());
        if (!name.empty() && board.findVariant(name) < 0) {
            throw ToolError("There is no variant '" + name + "'. See variant_list.");
        }
        return board.withVariant(name);
    }
    Schematic& sch() {
        if (Schematic* sheet = board.schematic.sheetAt(sheetPath)) {
            return *sheet;
        }
        sheetPath.clear();  // the sheet is gone, for example after an undo
        return board.schematic;
    }
    std::map<std::string, Footprint>& library;
    std::map<std::string, SymbolDef>& symbols;
    std::map<std::string, Tool> tools;
    std::vector<std::string> toolOrder;

    Impl() : owned(std::make_unique<Session>()), session(*owned), board(session.board), library(session.library), symbols(session.symbols) {
        registerTools();
    }
    explicit Impl(Session& shared) : session(shared), board(session.board), library(session.library), symbols(session.symbols) {
        registerTools();
    }

    void add(const std::string& name, Tool tool) {
        tools[name] = std::move(tool);
        toolOrder.push_back(name);
    }

    // ---- lookups -----------------------------------------------------------

    // Poured copper of a group that has just moved is poured again where it now lies.
    void refillGroupZones(int group) {
        if (std::any_of(board.zones.begin(), board.zones.end(), [&](const Zone& zone) { return zone.group == group && group != 0; })) fillZones(board);
    }

    int netOf(const std::string& name) const {
        const int net = board.findNet(name);
        if (net < 0) {
            throw ToolError("There is no net named '" + name + "'. Use net_connect to make it.");
        }
        return net;
    }

    Footprint& footprintOf(const std::string& reference) {
        const int index = board.findFootprint(reference);
        if (index < 0) {
            throw ToolError("There is no footprint with the reference '" + reference + "'");
        }
        return board.footprints[index];
    }

    static route::Corners cornersOf(const std::string& name) {
        if (name == "square") return route::Corners::Square;
        if (name == "45") return route::Corners::Cut;
        if (name == "round") return route::Corners::Round;
        throw ToolError("'corners' is square, 45 or round");
    }

    int layerOf(const std::string& name) const {
        const int layer = board.findLayer(name);
        if (layer < 0) {
            std::string known;
            for (int i = 0; i < board.copperLayers; ++i) {
                known += (i ? ", " : "") + board.layerName(i);
            }
            throw ToolError("There is no layer '" + name + "'. The copper layers are: " + known);
        }
        return layer;
    }

    json footprintJson(const Footprint& footprint) const {
        json pads = json::array();
        for (const Pad& pad : footprint.pads) {
            const int layer = padLayer(board, footprint, pad);
            pads.push_back({{"name", pad.name},
                            {"at", mmPoint(padPosition(footprint, pad))},
                            {"layer", layer < 0 ? "all" : board.layerName(layer)},
                            {"net", board.nets[pad.net].name}});
        }
        json result = {{"reference", footprint.reference}, {"value", footprint.value},
                       {"footprint", footprint.name}, {"at", mmPoint(footprint.position)},
                       {"rotation", footprint.rotation},
                       {"side", footprint.side == Side::Front ? "front" : "back"}, {"pads", pads}};
        if (footprint.doNotPlace) {
            result["do_not_place"] = true;
        }
        if (footprint.locked) {
            result["locked"] = true;
        }
        if (!footprint.fields.empty()) {
            result["fields"] = footprint.fields;
        }
        // The 3D model: without one the part is not drawn in 3D and is left out of the collision check.
        if (footprint.model) {
            const Mesh3& m = *footprint.model;
            result["model"] = {{"source", m.source}, {"triangles", m.triangles()},
                               {"size", json::array({round3(m.max[0] - m.min[0]), round3(m.max[1] - m.min[1]), round3(m.max[2] - m.min[2])})},
                               {"height", round3(m.max[2])}};
            if (!footprint.modelPlacement.identity()) {
                const ModelPlacement& p = footprint.modelPlacement;
                result["model"]["placement"] = {{"offset", {p.offset[0], p.offset[1], p.offset[2]}},
                                                {"rotate", {p.rotate[0], p.rotate[1], p.rotate[2]}},
                                                {"scale", {p.scale[0], p.scale[1], p.scale[2]}}};
            }
        } else {
            result["model"] = nullptr;
        }
        return result;
    }

    // Reads a STEP file as the model of a part; an empty path means no model.
    // The placement a tool was given with a model, to be remembered on the footprint.
    static ModelPlacement placementIn(const json& args) {
        ModelPlacement placement;
        const auto read = [&](const char* key, double* into) {
            if (args.contains(key) && args[key].is_array() && args[key].size() == 3) {
                for (std::size_t i = 0; i < 3; ++i) into[i] = args[key][i].get<double>();
            }
        };
        read("model_offset", placement.offset);
        read("model_rotate", placement.rotate);
        return placement;
    }

    std::shared_ptr<const Mesh3> stepModel(const std::string& path, const json& args) const {
        if (path.empty()) {
            return nullptr;
        }
        step::Placement placement;
        const auto read = [&](const char* key, double* into) {
            if (args.contains(key) && args[key].is_array() && args[key].size() == 3) {
                for (int i = 0; i < 3; ++i) {
                    into[i] = args[key][static_cast<std::size_t>(i)].get<double>();
                }
            }
        };
        read("model_offset", placement.offset);
        read("model_rotate", placement.rotate);
        try {
            return step::readStep(path, placement);
        } catch (const std::exception& error) {
            throw ToolError(error.what());
        }
    }

    MechPart& partOf(const std::string& name) {
        const int index = board.findPart(name);
        if (index < 0) {
            throw ToolError("There is no mechanical part '" + name + "'. Use mech_list to see the names.");
        }
        return board.parts[index];
    }

    json partJson(const MechPart& part) const {
        const Bounds3 b = partBounds(part);
        json result = {{"name", part.name}, {"kind", part.kind == MechPart::Kind::Mesh ? "stl" : part.wall > 0 ? "enclosure" : "box"},
                       {"at", json::array({round3(toMm(part.position.x)), round3(toMm(part.position.y)), round3(toMm(part.z))})},
                       {"rotation", part.rotation}, {"colour", part.colour}, {"opacity", part.opacity},
                       {"min", json::array({round3(b.min.x), round3(b.min.y), round3(b.min.z)})},
                       {"max", json::array({round3(b.max.x), round3(b.max.y), round3(b.max.z)})}};
        if (part.kind == MechPart::Kind::Mesh) {
            result["triangles"] = part.mesh ? part.mesh->size() / 9 : 0;
        } else {
            result["size"] = json::array({round3(toMm(part.sizeX)), round3(toMm(part.sizeY)), round3(toMm(part.sizeZ))});
            if (part.wall > 0) result["wall"] = round3(toMm(part.wall));
            if (part.lid) result["lid"] = true;
            if (!part.openings.empty()) result["openings"] = part.openings.size();
        }
        return result;
    }

    // "board", the reference of a footprint or the name of a mechanical part.
    DimAnchor anchorOf(const std::string& thing, const std::string& edge) const {
        DimAnchor anchor;
        anchor.edge = edge;
        anchor.name = thing;
        if (thing == "board") {
            anchor.kind = DimAnchor::Kind::Board;
            anchor.name.clear();
        } else if (board.findFootprint(thing) >= 0) {
            anchor.kind = DimAnchor::Kind::Footprint;
        } else if (board.findPart(thing) >= 0) {
            anchor.kind = DimAnchor::Kind::Part;
        } else if (thing.find('.') != std::string::npos && board.findFootprint(thing.substr(0, thing.rfind('.'))) >= 0) {
            anchor.kind = DimAnchor::Kind::Pad;   // reference.pad, J1.3
        } else {
            throw ToolError("'" + thing + "' is neither \"board\", a footprint on the board, a pad (J1.3) nor a mechanical part");
        }
        return anchor;
    }

    static std::string anchorText(const DimAnchor& anchor) {
        return (anchor.kind == DimAnchor::Kind::Board ? std::string("board") : anchor.name) + " " + anchor.edge;
    }

    json dimensionJson(const Dimension& dimension) const {
        json result = {{"name", dimension.name}, {"axis", std::string(1, dimension.axis)},
                       {"from", anchorText(dimension.from)}, {"to", anchorText(dimension.to)}};
        try {
            result["value"] = round3(measure(board, dimension));
        } catch (const std::exception& error) {
            result["broken"] = error.what();
        }
        return result;
    }

    Dimension& dimensionOf(const std::string& name) {
        const int index = board.findDimension(name);
        if (index < 0) {
            throw ToolError("There is no dimension '" + name + "'. Use dimension_list to see the names.");
        }
        return board.dimensions[index];
    }

    void applyPartValues(MechPart& part, const json& args) {
        if (args.contains("x")) part.position.x = fromMm(number(args, "x"));
        if (args.contains("y")) part.position.y = fromMm(number(args, "y"));
        if (args.contains("z")) part.z = fromMm(number(args, "z"));
        if (args.contains("rotation")) part.rotation = number(args, "rotation");
        if (args.contains("colour")) part.colour = text(args, "colour");
        if (args.contains("opacity")) part.opacity = std::clamp(number(args, "opacity"), 0.1, 1.0);
        if (part.kind == MechPart::Kind::Box) {
            if (args.contains("size_x")) part.sizeX = length(args, "size_x");
            if (args.contains("size_y")) part.sizeY = length(args, "size_y");
            if (args.contains("size_z")) part.sizeZ = length(args, "size_z");
            if (args.contains("wall")) part.wall = fromMm(std::max(0.0, number(args, "wall")));
            if (args.contains("lid")) part.lid = args["lid"].get<bool>();
            if (args.contains("openings")) {
                if (!args["openings"].is_array()) throw ParamError("'openings' must be a list");
                std::vector<MechPart::Opening> openings;
                for (const json& entry : args["openings"]) {
                    MechPart::Opening opening;
                    opening.side = entry.value("side", std::string("near"));
                    if (opening.side != "left" && opening.side != "right" && opening.side != "near" && opening.side != "far" && opening.side != "lid") {
                        throw ToolError("The side of an opening is left, right, near, far or lid");
                    }
                    opening.along = fromMm(number(entry, "along", 0));
                    opening.up = fromMm(number(entry, "up", 0));
                    opening.width = fromMm(number(entry, "width"));
                    opening.height = fromMm(number(entry, "height"));
                    if (opening.width <= 0 || opening.height <= 0) throw ToolError("An opening needs a width and a height above 0");
                    opening.round = entry.value("round", false);
                    openings.push_back(opening);
                }
                part.openings = openings;
            }
        }
    }

    json summary() const {
        std::map<int, int> padCount;
        for (const Footprint& footprint : board.footprints) {
            for (const Pad& pad : footprint.pads) {
                ++padCount[pad.net];
            }
        }
        std::map<int, int> open;
        for (const Airwire& wire : findAirwires(board)) {
            ++open[wire.net];
        }
        json nets = json::array();
        int openTotal = 0;
        for (std::size_t i = 1; i < board.nets.size(); ++i) {
            const int net = static_cast<int>(i);
            nets.push_back({{"name", board.nets[i].name}, {"pads", padCount[net]},
                            {"track_width", round3(toMm(board.trackWidthOf(net)))},
                            {"open_connections", open[net]}});
            openTotal += open[net];
        }
        json outline = json::array();
        for (Point p : board.outline) {
            outline.push_back(mmPoint(p));
        }
        json layers = json::array();
        for (int i = 0; i < board.copperLayers; ++i) {
            layers.push_back(board.layerName(i));
        }
        json zones = json::array();
        for (std::size_t i = 0; i < board.zones.size(); ++i) {
            const Zone& zone = board.zones[i];
            json area = json::array();
            for (Point p : zone.outline) {
                area.push_back(mmPoint(p));
            }
            zones.push_back({{"index", i}, {"net", board.nets[zone.net].name}, {"layer", board.layerName(zone.layer)},
                             {"min_width", toMm(zone.minWidth)}, {"outline", area},
                             {"pads", zone.padConnection == Zone::PadConnection::Thermal ? "thermal" : zone.padConnection == Zone::PadConnection::None ? "none" : "solid"},
                             {"filled", !zone.fill.empty()}});
            if (!zone.name.empty()) zones.back()["name"] = zone.name;
            if (zone.priority != 0) zones.back()["priority"] = zone.priority;
            if (zone.clearance > 0) zones.back()["clearance"] = toMm(zone.clearance);
            if (zone.keepIslands) zones.back()["keep_islands"] = true;
            if (zone.hatched) zones.back()["hatched"] = json{{"width", toMm(zone.hatchWidth)}, {"gap", toMm(zone.hatchGap)}, {"angle", zone.hatchAngle}};
            if (zone.edgeClearance > 0) zones.back()["edge_clearance"] = toMm(zone.edgeClearance);
        }
        json keepouts = json::array();
        for (std::size_t i = 0; i < board.keepouts.size(); ++i) {
            json area = json::array();
            for (Point p : board.keepouts[i].outline) {
                area.push_back(mmPoint(p));
            }
            keepouts.push_back({{"index", i}, {"layer", board.keepouts[i].layer < 0 ? std::string("all") : board.layerName(board.keepouts[i].layer)},
                                {"copper", board.keepouts[i].copper}, {"tracks", board.keepouts[i].keepsTracks()}, {"vias", board.keepouts[i].keepsVias()},
                                {"parts", board.keepouts[i].parts}, {"outline", area}});
        }
        json cutouts = json::array();
        for (std::size_t i = 0; i < board.cutouts.size(); ++i) {
            json area = json::array();
            for (Point p : board.cutouts[i]) area.push_back(mmPoint(p));
            cutouts.push_back({{"index", i}, {"outline", area}});
        }
        return {{"name", board.name}, {"layers", layers}, {"outline", outline}, {"cutouts", cutouts}, {"zones", zones}, {"keepouts", keepouts},
                {"rules", rulesJson()},
                {"footprints", board.footprints.size()}, {"tracks", board.tracks.size()},
                {"vias", board.vias.size()}, {"open_connections", openTotal}, {"nets", nets}};
    }

    json rulesJson() const {
        const Rules& r = board.rules;
        json rules = {{"clearance", toMm(r.clearance)}, {"track_width", toMm(r.trackWidth)},
                      {"via_diameter", toMm(r.viaDiameter)}, {"via_drill", toMm(r.viaDrill)},
                      {"edge_clearance", toMm(r.edgeClearance)}, {"hole_clearance", toMm(r.holeClearance)},
                      {"min_track_width", toMm(r.minTrackWidth)}, {"min_via_drill", toMm(r.minViaDrill)},
                      {"min_via_diameter", toMm(r.minViaDiameter)}, {"min_annular_ring", toMm(r.minAnnularRing)},
                      {"min_hole", toMm(r.minHole)}, {"hole_to_hole", toMm(r.holeToHole)},
                      {"silk_clearance", toMm(r.silkClearance)}, {"courtyard_clearance", toMm(r.courtyardClearance)},
                      {"diff_pair_skew", toMm(r.diffPairSkew)}, {"diff_pair_gap", toMm(r.diffPairGap)}, {"diff_pair_uncoupled", toMm(r.diffPairUncoupled)}, {"neck_width", toMm(r.neckWidth)}, {"neck_length", toMm(r.neckLength)},
                      {"micro_via_diameter", toMm(r.microViaDiameter)}, {"micro_via_drill", toMm(r.microViaDrill)}, {"vias_covered", r.viasCovered},
                      {"mask_expansion", toMm(r.maskExpansion)}, {"paste_shrink", toMm(r.pasteShrink)}, {"mask_bridge", toMm(r.maskBridge)},
                      {"stencil_thickness", toMm(r.stencilThickness)}, {"paste_area_ratio", r.pasteAreaRatio}, {"paste_aspect_ratio", r.pasteAspectRatio},
                      {"excluded", r.excluded.size()}};
        if (!r.pairClearances.empty()) {
            rules["pair_clearances"] = json::array();
            for (const PairClearance& rule : r.pairClearances) rules["pair_clearances"].push_back({{"a", rule.a}, {"b", rule.b}, {"clearance", toMm(rule.clearance)}});
        }
        if (!r.viaSpans.empty()) {
            rules["via_spans"] = json::array();
            for (const auto& [first, last] : r.viaSpans) rules["via_spans"].push_back({board.layerName(first), board.layerName(last)});
        }
        if (std::any_of(r.layerUse.begin(), r.layerUse.end(), [](LayerUse use) { return use != LayerUse::Any; })) {
            rules["layer_use"] = json::object();
            for (int layer = 0; layer < board.copperLayers && layer < static_cast<int>(r.layerUse.size()); ++layer) {
                const LayerUse use = r.layerUse[static_cast<std::size_t>(layer)];
                rules["layer_use"][board.layerName(layer)] = use == LayerUse::Horizontal ? "horizontal" : use == LayerUse::Vertical ? "vertical" : use == LayerUse::Power ? "power" : "any";
            }
        }
        json classes = json::array();
        for (const NetClass& netClass : r.classes) {
            json entry = {{"name", netClass.name}, {"nets", netClass.patterns}};
            if (netClass.clearance > 0) entry["clearance"] = toMm(netClass.clearance);
            if (netClass.trackWidth > 0) entry["track_width"] = toMm(netClass.trackWidth);
            if (netClass.viaDiameter > 0) entry["via_diameter"] = toMm(netClass.viaDiameter);
            if (netClass.viaDrill > 0) entry["via_drill"] = toMm(netClass.viaDrill);
            if (netClass.impedance > 0) entry["impedance"] = netClass.impedance;
            if (netClass.diffImpedance > 0) entry["diff_impedance"] = netClass.diffImpedance;
            if (netClass.coplanarGap > 0) entry["coplanar_gap"] = toMm(netClass.coplanarGap);
            classes.push_back(entry);
        }
        rules["classes"] = classes;
        json checks = json::object();
        for (const drc::CheckType& known : drc::checkTypes()) {
            checks[known.type] = severityName(drc::severityOf(board, known.type));
        }
        rules["checks"] = checks;
        return rules;
    }

    // Writes `content` to the file when a path was given, otherwise returns it.
    json deliver(const json& args, const char* key, const std::string& content) const {
        if (args.contains("path")) {
            const std::string path = text(args, "path");
            try {
                io::writeTextFile(path, content);
            } catch (const std::exception& error) {
                throw ToolError(error.what());
            }
            return {{"path", path}, {"bytes", content.size()}};
        }
        return {{key, content}};
    }

    // What came to the board with an enclosure, into an answer.
    static void fittingsJson(const FittingsReport& report, json& into) {
        if (!report.added.empty()) into["fittings_added"] = report.added;
        if (!report.removed.empty()) into["fittings_removed"] = report.removed;
        if (!report.missing.empty()) into["fittings_not_in_library"] = report.missing;
    }

    // ---- tools -------------------------------------------------------------

    void registerTools() {
        add("board_new", {"Start a new, empty board with a rectangular outline. The lower left corner is at "
                          "(0, 0), X goes right and Y goes up. Replaces the current board.",
            {{"name", str("Name of the board")}, {"width", num("Board width in mm")},
             {"height", num("Board height in mm")},
             {"layers", num("Number of copper layers, 1 to 32. Default 2.")},
             {"thickness", num("Board thickness in mm. Default 1.6.")}},
            {"width", "height"}, true, [this](const json& args) {
                const int layers = whole(args, "layers", 2);
                if (layers < 1 || layers > 32) {
                    throw ParamError("'layers' must be 1 to 32");
                }
                Board fresh;
                fresh.name = text(args, "name", "");
                fresh.copperLayers = layers;
                fresh.setRectangularOutline(length(args, "width"), length(args, "height"));
                if (args.contains("thickness")) fresh.thickness = length(args, "thickness");
                board = fresh;
                sheetPath.clear();
                return summary();
            }});

        add("enclosure_boards", {"The enclosure this board is in and the places for boards it has (an enclosure of the library with several places, for "
                                 "example apra_449-360-50; put it on the board with footprint_place). Without arguments it only tells. The other boards are files of "
                                 "their own; they are drawn in render_3d and looked at by collisions_check. A place may have fittings: connectors and pads that come to the board with it, locked, and to the schematic.",
            {{"take", str("Name of the place this board moves to: it gets the shape and the holes of that place")},
             {"place", str("Name of the place to put another board to, or to empty")},
             {"file", str("The .ctrlboard file of the board at that place, from `folder`; an empty text empties the place")},
             {"create", boolean("Write a new, empty board of the right shape to `file` first. Default false.")},
             {"this_file", str("With create: the file name this board has, so that the new one shows it")},
             {"folder", str("The folder the files are named from, that of this board")},
             {"save_as", str("Add this enclosure to the session library under this name, with `parts` as the fittings of the place this board takes (library_save writes it to a file)")},
             {"parts", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "With save_as: references of the connectors and other parts that belong to the enclosure"}}}},
            {}, true, [this](const json& args) {
                int index = enclosureFootprint(board);
                if (index < 0) throw ToolError("The board is in no enclosure of the library");
                const auto box = [&]() -> Footprint& { return board.footprints[static_cast<std::size_t>(index)]; };
                const auto find = [&](const std::string& name) {
                    for (std::size_t i = 0; i < box().places.size(); ++i) {
                        if (box().places[i].name == name) return static_cast<int>(i);
                    }
                    throw ToolError("This enclosure has no place '" + name + "'");
                };
                const std::string folder = args.value("folder", std::string("."));
                std::string trouble;
                FittingsReport fittings;
                if (args.contains("take")) {
                    (void)takePlace(board, index, find(text(args, "take")), &trouble);
                    fittings = session.putFittings(board);
                    index = enclosureFootprint(board);
                    if (!board.zones.empty()) fillZones(board);
                }
                if (args.contains("place")) {
                    const std::string name = text(args, "place"), file = args.value("file", std::string());
                    const int at = find(name);
                    if (at == box().place) throw ToolError("This board is at '" + name + "' itself");
                    if (args.value("create", false)) {
                        if (file.empty()) throw ToolError("Say in which file the new board is to be: file");
                        const std::filesystem::path given(file), path = given.is_absolute() ? given : std::filesystem::path(folder) / given;
                        if (std::filesystem::exists(path)) throw ToolError("The file '" + path.string() + "' is there already");
                        Board made = boardForPlace(board, index, at, args.value("this_file", std::string("board.ctrlboard")));
                        made.name = path.stem().string();
                        (void)session.putFittings(made);
                        try {
                            io::saveBoard(made, path.string());
                        } catch (const std::exception& error) {
                            throw ToolError(error.what());
                        }
                    }
                    std::erase_if(box().neighbours, [&](const EnclosureNeighbour& other) { return other.place == name; });
                    if (!file.empty()) box().neighbours.push_back({name, file, nullptr});
                }
                if (args.contains("save_as")) {
                    const std::string name = text(args, "save_as");
                    if (name.empty()) throw ToolError("Say how the enclosure is to be called: save_as");
                    std::vector<int> parts;
                    for (const json& reference : args.value("parts", json::array())) {
                        (void)footprintOf(reference.get<std::string>());
                        parts.push_back(board.findFootprint(reference.get<std::string>()));
                    }
                    session.keepEnclosure(index, parts, name);
                }
                const std::vector<std::string> missing = io::readNeighbours(board, folder);
                json places = json::array();
                for (std::size_t i = 0; i < box().places.size(); ++i) {
                    const EnclosurePlace& place = box().places[i];
                    json entry = {{"name", place.name}, {"origin", place.origin}, {"x", place.x}, {"y", place.y}};
                    if (!place.rings.empty()) {
                        const OutlineSize size = outlineSize(place.rings.front());
                        entry["largest_board"] = {toMm(size.width()), toMm(size.height())};
                    }
                    if (place.thickness > 0) entry["board_thickness"] = toMm(place.thickness);
                    for (const EnclosureFitting& fitting : place.fittings) {
                        entry["fittings"].push_back({{"footprint", fitting.footprint}, {"reference", fitting.reference}, {"x", toMm(fitting.at.x)}, {"y", toMm(fitting.at.y)},
                                                     {"rotation", fitting.rotation}, {"side", fitting.side == Side::Front ? "front" : "back"}});
                    }
                    if (static_cast<int>(i) == box().place) entry["board"] = "this board";
                    for (const EnclosureNeighbour& other : box().neighbours) if (other.place == place.name) entry["board"] = other.file;
                    places.push_back(entry);
                }
                json result = {{"enclosure", box().reference}, {"footprint", box().name}, {"places", places}};
                fittingsJson(fittings, result);
                if (!missing.empty()) result["cannot_be_read"] = missing;
                if (!trouble.empty()) result["note"] = trouble;
                return result;
            }});

        add("board_outline_set", {"Give the board another outline: a rectangle (corners rounded if asked), a circle, or any polygon. Parts and "
                                  "tracks stay where they are. With cutout=true the shape is an opening cut out of the board instead.",
            {{"shape", choice("What it is", {"rectangle", "circle", "polygon"})},
             {"x", num("Rectangle: its left edge, mm. Circle: its centre. Default 0, for a circle its radius.")},
             {"y", num("Rectangle: its lower edge, mm. Circle: its centre. Default 0, for a circle its radius.")},
             {"width", num("Rectangle: width in mm")}, {"height", num("Rectangle: height in mm")},
             {"diameter", num("Circle: diameter in mm")}, {"corner_radius", num("Rectangle and polygon: radius of the corners in mm. Default 0.")},
             {"points", {{"type", "array"}, {"description", "Polygon: its corners [x, y] in mm"}, {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
             {"cutout", boolean("An opening in the board instead of its outline. Default false.")}},
            {"shape"}, true, [this](const json& args) {
                const std::string shape = text(args, "shape");
                std::vector<Point> ring;
                if (shape == "circle") {
                    const Coord radius = length(args, "diameter") / 2;
                    ring = circleOutline({args.contains("x") ? position(args, "x") : radius, args.contains("y") ? position(args, "y") : radius}, radius);
                } else if (shape == "rectangle") {
                    const Point low{args.contains("x") ? position(args, "x") : 0, args.contains("y") ? position(args, "y") : 0};
                    ring = rectangleOutline(low, {low.x + length(args, "width"), low.y + length(args, "height")}, args.contains("corner_radius") ? fromMm(number(args, "corner_radius")) : 0);
                } else {
                    if (!args.contains("points")) throw ParamError("'points' is required for a polygon");
                    for (const json& point : args["points"]) {
                        if (point.size() != 2) throw ParamError("Each of 'points' must be [x, y]");
                        ring.push_back({fromMm(point[0].get<double>()), fromMm(point[1].get<double>())});
                    }
                    ring = roundedOutline(ring, args.contains("corner_radius") ? fromMm(number(args, "corner_radius")) : 0);
                }
                if (ring.size() < 3) throw ToolError("The shape has no area");
                if (args.value("cutout", false)) board.cutouts.push_back(ring);
                const std::string trouble = args.value("cutout", false) ? std::string() : replaceOutline(board, ring);
                if (!board.zones.empty()) fillZones(board);
                json result = summary();
                if (!trouble.empty()) result["note"] = trouble;
                return result;
            }});

        add("screw_holes_add", {"Add holes for screws: at the places given, or in the corners of the board. Bare, with a copper ring on both sides, "
                                "or with a ring and eight small vias in it.",
            {{"screw", choice("Size of the screw; its hole has room to spare", {"M1.6", "M2", "M2.5", "M3", "M3.5", "M4", "M5", "M6", "M8", "M10"})},
             {"diameter", num("Another hole than for a screw size: its diameter in mm")},
             {"kind", choice("Default bare", {"bare", "ring", "ring_with_vias"})}, {"net", str("Net of the ring, for example GND")},
             {"points", {{"type", "array"}, {"description", "Places [x, y] in mm. Left out: the corners of the board."}, {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
             {"from_edge", num("In the corners: distance of the middle of the hole from the edges in mm. Default 4.")}},
            {}, true, [this](const json& args) {
                double hole = 3.2, head = 6.4;
                std::string screw = args.contains("diameter") ? "" : text(args, "screw", "M3");
                for (const ScrewSize& size : screwSizes()) if (size.name == screw) hole = size.hole, head = size.head;
                if (args.contains("diameter")) hole = toMm(length(args, "diameter")), head = 2 * hole;
                const std::string kind = text(args, "kind", "bare");
                std::vector<Point> places;
                if (args.contains("points")) {
                    for (const json& point : args["points"]) {
                        if (point.size() != 2) throw ParamError("Each of 'points' must be [x, y]");
                        places.push_back({fromMm(point[0].get<double>()), fromMm(point[1].get<double>())});
                    }
                } else {
                    places = cornerPlaces(board, args.contains("from_edge") ? length(args, "from_edge") : fromMm(4));
                }
                if (places.empty()) throw ToolError("No corner of the board has room for a hole that far from its edges");
                json references = json::array();
                for (Point at : places) {
                    Footprint made = screwHole(screw, hole, head, kind == "ring" ? ScrewHole::Ring : kind == "ring_with_vias" ? ScrewHole::RingWithVias : ScrewHole::Bare);
                    made.reference = freeReference(board, "H");
                    made.position = at;
                    if (args.contains("net")) {
                        const int net = board.addNet(text(args, "net"));
                        for (Pad& pad : made.pads) if (pad.type != PadType::Mechanical) pad.net = net;
                    }
                    references.push_back(made.reference);
                    board.footprints.push_back(made);
                }
                if (!board.zones.empty()) fillZones(board);
                return json{{"added", references}};
            }});

        add("edge_connector_add", {"Make a card-edge connector on the board: gold fingers on both sides and their tab in the outline, for PCI Express with "
                                   "its key. Side B is on the front. The connector is locked to the edge. For PCI Express the board should be 1.57 mm thick.",
            {{"type", choice("What it plugs into", {"pcie_x1", "pcie_x4", "pcie_x8", "pcie_x16", "fingers"})},
             {"positions", num("fingers: contacts on each side")}, {"pitch", num("fingers: distance of the contacts in mm. Default 2.54.")},
             {"finger_width", num("fingers: in mm. Default 0.6 of the pitch.")}, {"finger_length", num("fingers: in mm")},
             {"depth", num("fingers: how far the tab stands out of the board, mm")},
             {"to_tip", num("fingers: from their end to the end of the board, mm. Default 1.")}, {"both_sides", boolean("fingers: on both sides of the board. Default true; else on the front only, named 1, 2, 3...")},
             {"key_after", num("fingers: a slot cut into the tab after this contact")}, {"key_width", num("fingers: width of that slot in mm")},
             {"key_extra", num("fingers: how much further apart than the pitch the contacts beside the slot stand, mm. Default 0.")},
             {"name", str("fingers: name of the footprint and the symbol of an own connector")},
             {"signals", {{"type", "array"}, {"description", "fingers: names of the signals for the symbol, in the order A1, B1, A2, B2... or 1, 2, 3..."}, {"items", {{"type", "string"}}}}},
             {"side", choice("Side of the board. Default bottom", {"bottom", "top", "left", "right"})},
             {"shift", num("Along the side from its middle, mm. Default 0.")},
             {"reference", str("Its reference; a part of this footprint already on the board goes to the edge with its nets. Default the next free J.")}},
            {"type"}, true, [this](const json& args) {
                const std::string type = text(args, "type"), side = text(args, "side", "bottom");
                EdgeConnector connector = type == "fingers" ? edgeFingers(whole(args, "positions", 10), args.contains("pitch") ? length(args, "pitch") : fromMm(2.54))
                                                            : pciExpress(std::atoi(type.c_str() + 6));
                if (type == "fingers") {
                    const std::string plain = edgeFootprint(connector).fields.at("edge_connector");
                    if (args.contains("finger_width")) connector.fingerWidth = length(args, "finger_width"), connector.sideMargin = std::max(connector.sideMargin, connector.fingerWidth / 2 + fromMm(0.5));
                    if (args.contains("finger_length")) connector.fingerLength = length(args, "finger_length");
                    if (args.contains("to_tip")) connector.toTip = position(args, "to_tip");
                    connector.depth = args.contains("depth") ? length(args, "depth") : connector.fingerLength + connector.toTip + fromMm(1);
                    connector.bothSides = args.value("both_sides", true);
                    connector.keyAfter = whole(args, "key_after", 0);
                    if (args.contains("key_width")) connector.keyWidth = length(args, "key_width");
                    if (args.contains("key_extra")) connector.keyExtra = position(args, "key_extra");
                    if (args.contains("signals")) for (const json& signal : args["signals"]) connector.names.push_back(signal.get<std::string>());
                    if (args.contains("name")) connector.name = text(args, "name");
                    else if (edgeFootprint(connector).fields.at("edge_connector") != plain) connector.name += "_Own";
                    if (const std::string wrong = edgeConnectorTrouble(connector); !wrong.empty()) throw ToolError(wrong);
                    session.library[connector.name] = edgeFootprint(connector);
                    session.symbols[connector.name] = edgeSymbol(connector);
                }
                const std::string reference = args.contains("reference") ? text(args, "reference") : freeReference(board, "J");
                const std::string trouble = addEdgeConnector(board, connector, side == "top" ? BoardSide::Top : side == "left" ? BoardSide::Left : side == "right" ? BoardSide::Right : BoardSide::Bottom,
                                                             args.contains("shift") ? position(args, "shift") : 0, reference);
                if (!trouble.empty()) throw ToolError(trouble);
                if (!board.zones.empty()) fillZones(board);
                return json{{"reference", reference}, {"footprint", connector.name}, {"board", summary()}};
            }});

        add("footprint_to_edge", {"Put a part against the nearest edge of the board, the side a plug goes into looking out: USB, terminals, jacks.",
            {{"reference", str("Reference of the part")}, {"over", num("How far its body stands over the edge in mm; negative stays inside. Default 0.")}},
            {"reference"}, true, [this](const json& args) {
                const int index = board.findFootprint(text(args, "reference"));
                if (index < 0) throw ToolError("No such part: " + text(args, "reference"));
                if (!putAtEdge(board, index, args.contains("over") ? position(args, "over") : 0)) throw ToolError("The part is locked or the board has no outline");
                if (!board.zones.empty()) fillZones(board);
                const Footprint& part = board.footprints[static_cast<std::size_t>(index)];
                return json{{"reference", part.reference}, {"at", mmPoint(part.position)}, {"rotation", part.rotation}};
            }});

        add("board_open", {"Open a .ctrlboard file. Replaces the current board.",
            {{"path", str("Path of the file")}}, {"path"}, true, [this](const json& args) {
                try {
                    board = io::loadBoard(text(args, "path"));
                    sheetPath.clear();
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                return summary();
            }});

        add("altium_project_import", {"Bring an Altium Designer project over: a .PrjPcb with its schematic sheets and board, or one "
                                      ".SchDoc or .PcbDoc. Replaces the current board. Returns what came over and notes on what was left behind.",
            {{"path", str("Path of the .PrjPcb, .SchDoc or .PcbDoc file")}}, {"path"}, true, [this](const json& args) {
                io::KicadProjectReport report;
                try {
                    board = io::importAltiumProject(text(args, "path"), &report);
                    sheetPath.clear();
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                json result = summary();
                result["imported"] = {{"sheets", report.sheets}, {"parts", report.symbols}, {"wires", report.wires}, {"net_names", report.labels},
                                      {"footprints", report.footprints}, {"tracks", report.tracks}, {"vias", report.vias}, {"zones", report.zones}};
                result["notes"] = report.notes;
                return result;
            }});

        add("eagle_project_import", {"Bring an EAGLE project over (EAGLE 6 and later, Fusion Electronics; XML files): its schematic "
                                     "and its board, the .sch and the .brd of the same name. Replaces the current board. Returns what "
                                     "came over and notes on what was left behind.",
            {{"path", str("Path of the .sch or the .brd file")}}, {"path"}, true, [this](const json& args) {
                io::KicadProjectReport report;
                try {
                    board = io::importEagleProject(text(args, "path"), &report);
                    sheetPath.clear();
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                json result = summary();
                result["imported"] = {{"sheets", report.sheets}, {"parts", report.symbols}, {"wires", report.wires}, {"net_names", report.labels},
                                      {"footprints", report.footprints}, {"tracks", report.tracks}, {"vias", report.vias}, {"zones", report.zones}};
                result["notes"] = report.notes;
                return result;
            }});

        add("easyeda_project_import", {"Bring an EasyEDA (LCEDA) project over: of EasyEDA Standard the JSON files of its schematic "
                                       "and its board (SCH_x.json beside PCB_x.json is found by itself) or the ZIP of a backup, of EasyEDA Pro an "
                                       ".epro, .epro2 or .zip. Replaces the current board. Returns what came over, notes on what was left "
                                       "behind, and the names of the boards when the project holds several.",
            {{"path", str("Path of the .json, .epro, .epro2 or .zip file")},
             {"board", str("Which board of a project that holds several, by its name. Default: the first one.")}}, {"path"}, true, [this](const json& args) {
                io::KicadProjectReport report;
                std::vector<std::string> boards;
                try {
                    const std::string path = text(args, "path");
                    boards = io::easyEdaBoards(path);
                    board = io::importEasyEdaProject(path, &report, text(args, "board", ""));
                    sheetPath.clear();
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                json result = summary();
                result["imported"] = {{"sheets", report.sheets}, {"parts", report.symbols}, {"wires", report.wires}, {"net_names", report.labels},
                                      {"footprints", report.footprints}, {"tracks", report.tracks}, {"vias", report.vias}, {"zones", report.zones}};
                result["notes"] = report.notes;
                if (boards.size() > 1) result["boards"] = boards;
                return result;
            }});

        add("kicad_project_import", {"Bring a whole KiCad project over (KiCad 6 and later): its schematic with all sheets and its board "
                                     "with outline, footprints, pads and nets, tracks, vias and zones. Replaces the current board. "
                                     "Returns what came over and notes on what was left behind.",
            {{"path", str("Path of the project's .kicad_pro, .kicad_sch or .kicad_pcb file")}}, {"path"}, true, [this](const json& args) {
                io::KicadProjectReport report;
                try {
                    board = io::importKicadProject(text(args, "path"), &report);
                    sheetPath.clear();
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                const int naming = static_cast<int>(std::count_if(board.footprints.begin(), board.footprints.end(), [](const Footprint& footprint) {
                    return !footprint.modelName.empty() && step::namesKicadModel(footprint.modelName);
                }));
                const int modelled = session.modelsForKicadBoard(std::filesystem::path(text(args, "path")).parent_path().string());
                json result = summary();
                result["with_model"] = modelled;
                if (naming > 0) {
                    const int open = static_cast<int>(std::count_if(board.footprints.begin(), board.footprints.end(), [](const Footprint& footprint) {
                        return !footprint.model && step::namesKicadModel(footprint.modelName);
                    }));
                    if (open > 0) report.notes.push_back(std::to_string(open) + " footprints name a 3D model that is neither in the libraries nor in KiCad's model folders on this computer.");
                }
                result["imported"] = {{"sheets", report.sheets}, {"parts", report.symbols}, {"wires", report.wires}, {"net_names", report.labels},
                                      {"footprints", report.footprints}, {"tracks", report.tracks}, {"vias", report.vias}, {"zones", report.zones}};
                result["notes"] = report.notes;
                return result;
            }});

        add("board_save", {"Save the board to a .ctrlboard file.",
            {{"path", str("Path of the file")}}, {"path"}, false, [this](const json& args) {
                const std::string path = text(args, "path");
                try {
                    io::saveBoard(board, path);
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                return json{{"path", path}};
            }});

        add("stackup_get", {"What the board is built of, from the front to the back: copper and dielectric layers with their thickness "
                            "and permittivity, and for every copper layer what a track on it sees for its impedance. Without a build "
                            "of its own the board has the usual one for its number of layers and thickness.",
            json::object(), {}, false, [this](const json&) {
                json layers = json::array();
                for (const Board::StackLayer& layer : stackupOf(board)) {
                    json entry = {{"name", layer.name}, {"kind", layer.copper ? "copper" : "dielectric"}, {"thickness", toMm(layer.thickness)}};
                    if (!layer.copper) entry["epsilon"] = layer.epsilon;
                    layers.push_back(entry);
                }
                json tracks = json::array();
                for (int layer = 0; layer < board.copperLayers; ++layer) {
                    const TrackSurround around = trackSurround(board, layer);
                    json track = {{"layer", board.layerName(layer)}, {"kind", around.stripline ? "stripline" : "microstrip"},
                                  {around.stripline ? "between_planes" : "height", toMm(around.height)}, {"copper", toMm(around.copper)}, {"epsilon", around.epsilon}};
                    if (around.stripline) track["to_nearer_plane"] = toMm(around.nearer);
                    tracks.push_back(track);
                }
                return json{{"own", !board.stackup.empty()}, {"thickness", toMm(board.thickness)}, {"layers", layers}, {"tracks", tracks}};
            }});

        add("impedance_width", {"The width a track needs on a copper layer for an impedance, from the build of the board "
                                "(stackup_get): a microstrip on an outer layer, a stripline on an inner one. With 'width' "
                                "instead of 'ohms' it tells the impedance of a track that wide. An estimate by the usual "
                                "formulas; the board maker's own calculation decides.",
            {{"layer", str("Copper layer, for example F.Cu")}, {"ohms", num("The impedance wanted, for example 50")},
             {"width", num("A width in mm, to be told its impedance")},
             {"diff_ohms", num("With 'width': the differential impedance wanted of a pair of tracks that wide, for example 90; the gap between them is told")},
             {"coplanar_gap", num("Ground poured this far from both edges of the track, in mm (a coplanar waveguide, outer layers only)")}},
            {"layer"}, false, [this](const json& args) {
                const int layer = layerOf(text(args, "layer"));
                const Coord coplanar = args.contains("coplanar_gap") ? length(args, "coplanar_gap") : 0;
                if (coplanar < 0) throw ParamError("'coplanar_gap' must not be negative");
                if (coplanar > 0 && trackSurround(board, layer).stripline) throw ToolError("Coplanar ground is counted on the outer layers only");
                if (args.contains("diff_ohms")) {
                    if (!args.contains("width") || args.contains("ohms")) throw ToolError("With 'diff_ohms' give 'width', and not 'ohms'");
                    const Coord width = length(args, "width");
                    const Coord gap = pairGapForImpedance(board, layer, width, number(args, "diff_ohms"), coplanar);
                    if (gap <= 0) {
                        throw ToolError("No gap between 0.05 and 5 mm gives two tracks of that width this differential impedance on " + board.layerName(layer) +
                                        "; one such track has " + std::to_string(round3(trackImpedance(board, layer, width, coplanar))) + " ohm, and a pair never more than twice that");
                    }
                    return json{{"layer", board.layerName(layer)}, {"width", toMm(width)}, {"gap", toMm(gap)}, {"diff_ohms", round3(pairImpedance(board, layer, width, gap, coplanar))},
                                {"ohms", round3(trackImpedance(board, layer, width, coplanar))}};
                }
                if (args.contains("ohms") == args.contains("width")) throw ToolError("Give 'ohms' or 'width', one of the two");
                const TrackSurround around = trackSurround(board, layer);
                if (around.height <= 0) throw ToolError("A board of one copper layer has no plane to count the impedance against");
                json result = {{"layer", board.layerName(layer)}, {"kind", around.stripline ? "stripline" : "microstrip"}};
                if (coplanar > 0) {
                    result["kind"] = "coplanar";
                    result["coplanar_gap"] = toMm(coplanar);
                }
                if (args.contains("width")) {
                    const Coord width = length(args, "width");
                    result["width"] = toMm(width);
                    result["ohms"] = round3(trackImpedance(board, layer, width, coplanar));
                } else {
                    const double ohms = number(args, "ohms");
                    const Coord width = widthForImpedance(board, layer, ohms, coplanar);
                    if (width <= 0) throw ToolError("No track between 0.02 and 20 mm wide has this impedance on " + board.layerName(layer) + " with this build of the board");
                    result["width"] = toMm(width);
                    result["ohms"] = round3(trackImpedance(board, layer, width, coplanar));
                }
                return result;
            }});

        add("stackup_set", {"Set what the board is built of: the layers from the front to the back, copper and dielectric in turn, "
                            "copper on both faces (a board of one layer: its copper, then its base), as many copper layers as the board has. The thickness of the board becomes their "
                            "sum. With reset=true the board goes back to the usual build.",
            {{"layers", {{"type", "array"}, {"description", "Each layer: kind (copper or dielectric), thickness in mm, for a dielectric epsilon (its permittivity), optionally name"},
                         {"items", {{"type", "object"}}}}},
             {"reset", boolean("Go back to the usual build for the number of layers and the thickness. Default false.")}},
            {}, true, [this](const json& args) {
                if (args.value("reset", false)) {
                    board.stackup.clear();
                    return json{{"own", false}, {"thickness", toMm(board.thickness)}};
                }
                if (!args.contains("layers") || !args["layers"].is_array() || args["layers"].empty()) throw ToolError("Give 'layers', or reset=true");
                std::vector<Board::StackLayer> stack;
                int copper = 0, dielectric = 0;
                for (const json& entry : args["layers"]) {
                    if (!entry.is_object()) throw ToolError("Every layer is an object with kind and thickness");
                    const std::string kind = entry.value("kind", std::string());
                    if (kind != "copper" && kind != "dielectric") throw ToolError("'kind' of a layer is copper or dielectric");
                    Board::StackLayer layer;
                    layer.copper = kind == "copper";
                    layer.thickness = fromMm(entry.value("thickness", 0.0));
                    layer.epsilon = layer.copper ? 0.0 : entry.value("epsilon", 0.0);
                    layer.name = entry.value("name", std::string());
                    if (layer.name.empty()) layer.name = layer.copper ? board.layerName(std::min(copper, board.copperLayers - 1)) : "dielectric " + std::to_string(dielectric + 1);
                    (layer.copper ? copper : dielectric) += 1;
                    stack.push_back(layer);
                }
                try {
                    setStackup(board, stack);
                } catch (const std::invalid_argument& error) {
                    throw ToolError(std::string("This build cannot be taken: ") + error.what());
                }
                return json{{"own", true}, {"thickness", toMm(board.thickness)}, {"layers", stack.size()}};
            }});

        add("board_info", {"Summary of the board: layers, outline, rules, counts and every net with the "
                           "number of connections that are still open.",
            json::object(), {}, false, [this](const json&) { return summary(); }});

        add("rules_set", {"Change design rules. Only the given values change. All lengths in mm. 'checks' sets how much "
                          "a kind of finding of drc_check weighs: error, warning or ignore; board_info lists the kinds.",
            {{"clearance", num("Smallest gap between copper of different nets")},
             {"track_width", num("Width of new tracks")},
             {"via_diameter", num("Outer diameter of new vias")}, {"via_drill", num("Drill of new vias")},
             {"edge_clearance", num("Smallest gap between copper and the board edge")},
             {"hole_clearance", num("Smallest gap between copper and a hole without copper")},
             {"min_track_width", num("Narrowest track the manufacturer makes")},
             {"min_via_drill", num("Smallest via drill")}, {"min_via_diameter", num("Smallest via")},
             {"min_annular_ring", num("Least copper left around a drilled hole")},
             {"min_hole", num("Smallest hole of a pad")}, {"hole_to_hole", num("Thinnest wall between two drilled holes")},
             {"silk_clearance", num("Smallest gap between silkscreen and a pad of another part")},
             {"courtyard_clearance", num("Room between the courtyards of two parts; 0 = they may touch")},
             {"diff_pair_skew", num("By how much the two nets of a differential pair may differ in length; 0 = not checked")},
             {"neck_width", num("A track that leaves a pad between close neighbours narrows to this width there, never under min_track_width; 0 = min_track_width")},
             {"neck_length", num("For how long at most, from the middle of the pad; 0 = 3 mm")},
             {"diff_pair_gap", num("The gap the two tracks of a differential pair keep where they run side by side; 0 = not checked")},
             {"diff_pair_uncoupled", num("How long the tracks of a differential pair may run apart, not side by side (pieces out of the pads included); 0 = not checked")},
             {"micro_via_diameter", num("Diameter of a micro via: a via between two neighbouring layers gets it and is judged by it. With micro_via_drill; both 0 = the board has no micro vias")},
             {"micro_via_drill", num("Drill of a micro via")},
             {"vias_covered", boolean("Vias are covered by the solder mask (default). False opens the mask over every via.")},
             {"mask_expansion", num("By how much the opening in the solder mask is larger than the pad on every side, default 0.05")},
             {"paste_shrink", num("By how much the opening in the paste stencil is smaller than the pad on every side, default 0")},
             {"mask_bridge", num("Narrowest strip of solder mask the maker leaves between two pads; 0 = not checked. Default 0.1")},
             {"profile", str("Take the limits of a board maker first: jlcpcb, jlcpcb-4l, pcbway, pcbway-2oz, pcbway-3oz, elecrow, eurocircuits, aisler-hasl, aisler-enig or aisler-4l-enig. Values given beside it are set after.")},
             {"stencil_thickness", num("Thickness of the paste stencil the paste openings are checked against; 0 = not checked. Default 0.12")},
             {"paste_area_ratio", num("Least area ratio of a paste opening (floor over walls). Default 0.66 (IPC-7525)")},
             {"paste_aspect_ratio", num("Least width of a paste opening over the stencil thickness. Default 1.5")},
             {"pair_clearances", {{"type", "array"}, {"items", {{"type", "object"}}},
                                  {"description", "Clearances between two sides that stand in place of those of the classes and the board, wider or tighter: "
                                                  "a list of {a, b, clearance in mm}, a and b patterns of net names (HV_*, *) or a class as @NAME. The first that fits a pair of nets counts. An empty list takes them all away."}}},
             {"via_spans", {{"type", "array"}, {"items", {{"type", "array"}, {"items", {{"type", "string"}}}}},
                            {"description", "The blind and buried vias the maker drills, each as its first and last copper layer, e.g. [[\"F.Cu\", \"In1.Cu\"], [\"In1.Cu\", \"In2.Cu\"]]. "
                                            "The autorouter uses them besides through vias; the rule check reports a via that joins other layers. [] = any (the autorouter lays through vias only)."}}},
             {"layer_use", {{"type", "object"}, {"description", "What each copper layer is for when autorouting, by layer name: 'any', 'horizontal' (tracks left-right; the other way costs double), 'vertical', or 'power' (signals only when there is no other way). Example: {\"F.Cu\": \"horizontal\", \"B.Cu\": \"vertical\", \"In1.Cu\": \"power\"}"}}},
             {"checks", {{"type", "object"}, {"description", "Kind of finding to error, warning or ignore, for example {\"silk_over_pad\": \"ignore\"}"}}}},
            {}, true, [this](const json& args) {
                Rules r = board.rules;
                if (args.contains("profile") && !applyRuleProfile(r, text(args, "profile"))) {
                    throw ToolError("There is no rule profile '" + text(args, "profile") + "'. Known: jlcpcb, jlcpcb-4l, pcbway, pcbway-2oz, pcbway-3oz, elecrow, eurocircuits, aisler-hasl, aisler-enig, aisler-4l-enig.");
                }
                const auto set = [&](const char* key, Coord& value, bool zeroAllowed = false) {
                    if (!args.contains(key)) {
                        return;
                    }
                    const double mm = number(args, key);
                    if (mm < 0 || (mm == 0 && !zeroAllowed)) {
                        throw ParamError(std::string("'") + key + "' must be greater than zero");
                    }
                    value = fromMm(mm);
                };
                set("clearance", r.clearance);
                set("track_width", r.trackWidth);
                set("via_diameter", r.viaDiameter);
                set("via_drill", r.viaDrill);
                set("edge_clearance", r.edgeClearance, true);
                set("hole_clearance", r.holeClearance, true);
                set("min_track_width", r.minTrackWidth);
                set("min_via_drill", r.minViaDrill);
                set("min_via_diameter", r.minViaDiameter);
                set("min_annular_ring", r.minAnnularRing, true);
                set("min_hole", r.minHole);
                set("hole_to_hole", r.holeToHole, true);
                set("silk_clearance", r.silkClearance, true);
                set("courtyard_clearance", r.courtyardClearance, true);
                set("diff_pair_skew", r.diffPairSkew, true);
                set("diff_pair_gap", r.diffPairGap, true);
                set("diff_pair_uncoupled", r.diffPairUncoupled, true);
                set("neck_width", r.neckWidth, true);
                set("neck_length", r.neckLength, true);
                set("micro_via_diameter", r.microViaDiameter, true);
                set("micro_via_drill", r.microViaDrill, true);
                if ((r.microViaDiameter > 0) != (r.microViaDrill > 0) || (r.microViaDrill > 0 && r.microViaDrill >= r.microViaDiameter)) {
                    throw ToolError("A micro via needs a diameter and a smaller drill, or neither");
                }
                set("mask_expansion", r.maskExpansion, true);
                set("paste_shrink", r.pasteShrink, true);
                set("mask_bridge", r.maskBridge, true);
                set("stencil_thickness", r.stencilThickness, true);
                for (const auto& [key, value] : {std::pair<const char*, double*>{"paste_area_ratio", &r.pasteAreaRatio}, std::pair<const char*, double*>{"paste_aspect_ratio", &r.pasteAspectRatio}}) {
                    if (!args.contains(key)) continue;
                    if (number(args, key) <= 0 || number(args, key) > 10) throw ParamError(std::string("'") + key + "' must be more than 0 and 10 at most");
                    *value = number(args, key);
                }
                if (args.contains("vias_covered") && args["vias_covered"].is_boolean()) r.viasCovered = args["vias_covered"].get<bool>();
                if (args.contains("layer_use")) {
                    if (!args["layer_use"].is_object()) throw ParamError("'layer_use' must be an object of layer name and use");
                    r.layerUse.resize(static_cast<std::size_t>(board.copperLayers), LayerUse::Any);
                    for (const auto& [name, use] : args["layer_use"].items()) {
                        const std::string what = use.is_string() ? use.get<std::string>() : std::string();
                        if (what != "any" && what != "horizontal" && what != "vertical" && what != "power") throw ParamError("A layer is for 'any', 'horizontal', 'vertical' or 'power'");
                        r.layerUse[static_cast<std::size_t>(layerOf(name))] =
                            what == "horizontal" ? LayerUse::Horizontal : what == "vertical" ? LayerUse::Vertical : what == "power" ? LayerUse::Power : LayerUse::Any;
                    }
                }
                if (args.contains("pair_clearances")) {
                    if (!args["pair_clearances"].is_array()) throw ParamError("'pair_clearances' must be a list of {a, b, clearance}");
                    std::vector<PairClearance> read;
                    for (const json& entry : args["pair_clearances"]) {
                        if (!entry.is_object()) throw ParamError("Every entry of 'pair_clearances' must be {a, b, clearance}");
                        const PairClearance rule{text(entry, "a"), text(entry, "b"), length(entry, "clearance")};
                        if (rule.a.empty() || rule.b.empty()) throw ParamError("'a' and 'b' of a pair clearance must not be empty");
                        if (rule.clearance <= 0) throw ParamError("The clearance of a pair must be above 0");
                        read.push_back(rule);
                    }
                    r.pairClearances = std::move(read);
                }
                if (args.contains("via_spans")) {
                    if (!args["via_spans"].is_array()) throw ParamError("'via_spans' must be a list of [first layer, last layer]");
                    r.viaSpans.clear();
                    for (const json& span : args["via_spans"]) {
                        if (!span.is_array() || span.size() != 2 || !span[0].is_string() || !span[1].is_string()) throw ParamError("Each via span is [first layer, last layer], by name");
                        int first = layerOf(span[0].get<std::string>()), last = layerOf(span[1].get<std::string>());
                        if (first > last) std::swap(first, last);
                        if (first == last) throw ParamError("A via joins two different layers");
                        if (first == 0 && last == board.copperLayers - 1) throw ParamError("From the front to the back is a through via: it is always allowed");
                        if (std::find(r.viaSpans.begin(), r.viaSpans.end(), std::pair{first, last}) == r.viaSpans.end()) r.viaSpans.push_back({first, last});
                    }
                }
                if (r.viaDrill >= r.viaDiameter) {
                    throw ToolError("The via drill must be smaller than the via diameter");
                }
                if (args.contains("checks")) {
                    if (!args["checks"].is_object()) {
                        throw ParamError("'checks' must be an object");
                    }
                    for (const auto& [type, weight] : args["checks"].items()) {
                        const auto& known = drc::checkTypes();
                        const auto found = std::find_if(known.begin(), known.end(), [&](const drc::CheckType& c) { return type == c.type; });
                        const std::string name = weight.is_string() ? weight.get<std::string>() : std::string();
                        if (found == known.end() || (name != "error" && name != "warning" && name != "ignore")) {
                            throw ToolError("'" + type + "' is not a kind of finding, or its weight is not error, warning or ignore");
                        }
                        if (parseSeverity(name) == found->severity) {
                            r.severity.erase(type);
                        } else {
                            r.severity[type] = parseSeverity(name);
                        }
                    }
                }
                board.rules = r;
                if (!board.zones.empty()) {
                    fillZones(board);
                }
                return rulesJson();
            }});

        add("net_class_set", {"Make or change a class of nets with rules of their own: wider tracks for power, more clearance "
                              "for high voltage. A net belongs to the first class one of whose patterns fits its name; "
                              "'*' stands for any run of letters. Values left out, or 0, mean: as the board rules.",
            {{"name", str("Name of the class, for example Power")},
             {"nets", strings("Net names or patterns, for example [\"+24V\", \"VIN\", \"GND*\"]")},
             {"clearance", num("Clearance in mm")}, {"track_width", num("Track width in mm")},
             {"via_diameter", num("Via diameter in mm")}, {"via_drill", num("Via drill in mm")},
             {"impedance", num("Impedance in ohms the tracks of the class should have, for example 50. The rule check then compares every "
                               "track with the build of the board (stackup_get); impedance_width tells the width for a layer. 0 = not asked.")},
             {"diff_impedance", num("Differential impedance in ohms the pairs of the class should have, for example 90 for USB or 100. "
                                    "diff_pair_route and the pair tool then lay the two tracks with the gap that gives it on the layer, "
                                    "and the rule check compares the gap. 0 = not asked.")},
             {"coplanar_gap", num("Its tracks on the outer layers run between ground poured this far from their edges, in mm (a coplanar "
                                  "waveguide): the pours keep exactly this gap to them, their width and impedance are counted with it, and "
                                  "the rule check (coplanar) tells where no ground stands beside them. 0 = no.")}},
            {"name"}, true, [this](const json& args) {
                if (args.contains("diff_impedance") && number(args, "diff_impedance") < 0) throw ParamError("'diff_impedance' must not be negative");
                const std::string name = text(args, "name");
                if (name.empty()) {
                    throw ParamError("'name' must not be empty");
                }
                std::vector<NetClass>& classes = board.rules.classes;
                auto found = std::find_if(classes.begin(), classes.end(), [&](const NetClass& c) { return c.name == name; });
                NetClass netClass = found == classes.end() ? NetClass{} : *found;
                netClass.name = name;
                if (args.contains("nets")) {
                    if (!args["nets"].is_array()) {
                        throw ParamError("'nets' must be a list of texts");
                    }
                    netClass.patterns.clear();
                    for (const json& pattern : args["nets"]) {
                        if (pattern.is_string() && !pattern.get<std::string>().empty()) {
                            netClass.patterns.push_back(pattern.get<std::string>());
                        }
                    }
                }
                const auto set = [&](const char* key, Coord& value) {
                    if (args.contains(key)) {
                        const double mm = number(args, key);
                        if (mm < 0) {
                            throw ParamError(std::string("'") + key + "' must not be negative");
                        }
                        value = fromMm(mm);
                    }
                };
                set("clearance", netClass.clearance);
                set("track_width", netClass.trackWidth);
                set("via_diameter", netClass.viaDiameter);
                set("via_drill", netClass.viaDrill);
                set("coplanar_gap", netClass.coplanarGap);
                if (args.contains("impedance")) {
                    if (number(args, "impedance") < 0) throw ParamError("'impedance' must not be negative");
                    netClass.impedance = number(args, "impedance");
                }
                if (args.contains("diff_impedance")) netClass.diffImpedance = number(args, "diff_impedance");
                const Coord diameter = netClass.viaDiameter > 0 ? netClass.viaDiameter : board.rules.viaDiameter;
                const Coord drill = netClass.viaDrill > 0 ? netClass.viaDrill : board.rules.viaDrill;
                if (drill >= diameter) {
                    throw ToolError("The via drill must be smaller than the via diameter");
                }
                if (found == classes.end()) {
                    classes.push_back(netClass);
                } else {
                    *found = netClass;
                }
                json members = json::array();
                for (std::size_t net = 1; net < board.nets.size(); ++net) {
                    const NetClass* of = board.classOf(static_cast<int>(net));
                    if (of && of->name == name) {
                        members.push_back(board.nets[net].name);
                    }
                }
                if (!board.zones.empty()) {
                    fillZones(board);
                }
                return json{{"class", name}, {"nets_now_in_it", members}};
            }});

        add("net_class_remove", {"Remove a class of nets; its nets follow the board rules again.",
            {{"name", str("Name of the class")}},
            {"name"}, true, [this](const json& args) {
                const std::string name = text(args, "name");
                std::vector<NetClass>& classes = board.rules.classes;
                const auto found = std::find_if(classes.begin(), classes.end(), [&](const NetClass& c) { return c.name == name; });
                if (found == classes.end()) {
                    throw ToolError("There is no class '" + name + "'");
                }
                classes.erase(found);
                return json{{"classes", classes.size()}};
            }});

        add("library_import_kicad", {"Import KiCad footprints into the session library: one .kicad_mod file "
                                     "or a whole .pretty folder. They are converted to ctrlEDA's own format.",
            {{"path", str("Path of a .kicad_mod file or a .pretty folder")},
             {"models", str("Folder with the STEP files of the 3D models the footprints name. Left out: the "
                            "footprints come without models and are not drawn in the 3D view.")}},
            {"path"}, false,
            [this](const json& args) {
                namespace fs = std::filesystem;
                const fs::path path = text(args, "path");
                std::unique_ptr<step::ModelFinder> finder;
                if (args.contains("models")) {
                    if (!step::available()) {
                        throw ToolError("This build of ctrlEDA cannot read STEP files (it was made without Open CASCADE)");
                    }
                    finder = std::make_unique<step::ModelFinder>(text(args, "models"));
                }
                int withModel = 0;
                std::vector<fs::path> files;
                std::error_code ignored;
                if (fs::is_directory(path, ignored)) {
                    for (const fs::directory_entry& entry : fs::directory_iterator(path, ignored)) {
                        if (entry.path().extension() == ".kicad_mod") {
                            files.push_back(entry.path());
                        }
                    }
                    std::sort(files.begin(), files.end());
                } else {
                    files.push_back(path);
                }
                json imported = json::array();
                json skipped = json::array();
                for (const fs::path& file : files) {
                    try {
                        const std::string content = io::readTextFile(file.string());
                        Footprint footprint = io::importKicadFootprint(content);
                        if (footprint.name.empty()) {
                            footprint.name = file.stem().string();
                        }
                        if (finder) {
                            const io::KicadModel named = io::kicadFootprintModel(content);
                            step::Placement placement;
                            std::copy(named.offset, named.offset + 3, placement.offset);
                            std::copy(named.rotate, named.rotate + 3, placement.rotate);
                            std::copy(named.scale, named.scale + 3, placement.scale);
                            footprint.model = finder->find(named.file, placement);
                            if (footprint.model) {
                                std::copy(named.offset, named.offset + 3, footprint.modelPlacement.offset);
                                std::copy(named.rotate, named.rotate + 3, footprint.modelPlacement.rotate);
                                std::copy(named.scale, named.scale + 3, footprint.modelPlacement.scale);
                            }
                            withModel += footprint.model ? 1 : 0;
                        }
                        imported.push_back(footprint.name);
                        library[footprint.name] = std::move(footprint);
                    } catch (const std::exception& error) {
                        skipped.push_back({{"file", file.string()}, {"reason", error.what()}});
                    }
                }
                if (imported.empty() && skipped.size() == 1) {
                    throw ToolError(skipped[0]["reason"].get<std::string>());
                }
                json result = {{"imported", imported}, {"skipped", skipped}};
                if (finder) {
                    result["with_model"] = withModel;
                    result["models_not_found"] = finder->missing();
                    result["models_unreadable"] = finder->unreadable();
                }
                return result;
            }});

        add("library_open", {"Add the footprints and symbols of a .ctrllib library file to the session library.",
            {{"path", str("Path of the file")}}, {"path"}, false, [this](const json& args) {
                json names = json::array();
                json symbolNames = json::array();
                try {
                    const std::string content = io::readTextFile(text(args, "path"));
                    for (Footprint& footprint : io::readLibrary(content)) {
                        names.push_back(footprint.name);
                        library[footprint.name] = std::move(footprint);
                    }
                    for (SymbolDef& symbol : io::readLibrarySymbols(content)) {
                        symbolNames.push_back(symbol.name);
                        symbols[symbol.name] = std::move(symbol);
                    }
                    // Its 3D models are in the file beside it.
                    std::filesystem::path models = text(args, "path");
                    models.replace_extension(".ctrlmodels");
                    std::error_code missing;
                    if (!std::filesystem::exists(models, missing)) models.replace_extension(".ctrlfar");
                    if (std::filesystem::exists(models, missing)) session.modelFiles.push_back(std::make_shared<io::ModelFile>(models.string()));
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                return json{{"footprints", names}, {"symbols", symbolNames}};
            }});

        add("footprint_package", {"Make a whole footprint from the dimensions of a package and add it to the session library: "
                                  "pads in a usual pattern numbered the usual way (counter-clockwise from the top left), a pad "
                                  "under the body when there is one, the body on the fabrication layer, silkscreen clear of the "
                                  "pads with a dot at pin 1, the courtyard, reference and value. All lengths in mm; take them "
                                  "from the land pattern in the datasheet.",
            {{"name", str("Name of the footprint, for example SOIC-8_3.9x4.9mm_P1.27mm")},
             {"pattern", {{"type", "string"}, {"enum", {"row", "two_rows", "four_sides", "grid"}}, {"description", "row = one row along X; two_rows = SOIC, TSSOP, DIP; four_sides = QFP, QFN; grid = BGA (round pads pad_width across, named A1, A2... B1...; give 'columns')"}}},
             {"columns", num("grid: pads in a row. Default: a square grid.")},
             {"pins", num("Number of pads in the pattern (without the pad under the body)")},
             {"pitch", num("Distance between neighbouring pads")},
             {"span", num("two_rows, four_sides: distance between the centres of opposite rows of pads")},
             {"pad_length", num("Pad size the way the lead points")}, {"pad_width", num("Pad size along the row")},
             {"through_hole", boolean("Through-hole pads: round, pad_width across, the first one square. Default false.")},
             {"drill", num("Hole diameter of through-hole pads")},
             {"skip", {{"type", "array"}, {"items", {{"type", "integer"}}}, {"description", "Places of the pattern left without a pad, counted from 1 in the order of numbering; the numbers go on without them. SOT-23-5: two_rows, pins 6, skip [5]."}}},
             {"pins_across", num("four_sides with unlike sides: pads on the bottom and on the top side each, the rest split over left and right. Default: a quarter.")},
             {"span_y", num("four_sides: distance between the centres of the bottom and the top row, when it differs from 'span'")},
             {"second_row", num("two_rows with unlike sides: how many of the places stand in the right row. SOT-223: pins 4, second_row 1.")},
             {"second_pad_width", num("two_rows: pad size along the row for the pads of the right row, when it differs (the tab of SOT-223)")},
             {"body_width", num("Body size along X")}, {"body_height", num("Body size along Y")},
             {"thermal_width", num("Pad under the body, size along X. Leave out for none.")},
             {"thermal_height", num("Pad under the body, size along Y")},
             {"courtyard_margin", num("Room around body and pads. Default 0.25.")}},
            {"name", "pattern", "pins", "pitch", "pad_length", "pad_width", "body_width", "body_height"}, true, [this](const json& args) {
                PackageSpec spec;
                spec.name = text(args, "name");
                const std::string pattern = text(args, "pattern");
                if (spec.name.empty()) throw ParamError("'name' must not be empty");
                if (pattern != "row" && pattern != "two_rows" && pattern != "four_sides" && pattern != "grid") throw ParamError("'pattern' must be row, two_rows, four_sides or grid");
                spec.pads.kind = pattern == "row" ? PadPattern::Kind::Row : pattern == "two_rows" ? PadPattern::Kind::TwoRows : pattern == "grid" ? PadPattern::Kind::Grid : PadPattern::Kind::FourSides;
                spec.pads.columns = whole(args, "columns", 0);
                spec.pads.pins = whole(args, "pins");
                const int group = pattern == "row" || pattern == "grid" ? 1 : pattern == "two_rows" ? 2 : 4;
                if (args.contains("skip")) {
                    if (!args["skip"].is_array()) throw ParamError("'skip' must be a list of numbers");
                    for (const json& place : args["skip"]) {
                        if (!place.is_number_integer()) throw ParamError("'skip' must be a list of whole numbers");
                        spec.pads.skip.push_back(place.get<int>());
                    }
                }
                if (pattern == "two_rows" && args.contains("second_row")) {
                    spec.pads.secondRow = whole(args, "second_row");
                    if (spec.pads.secondRow < 0 || spec.pads.secondRow > whole(args, "pins")) throw ToolError("'second_row' must be between 0 and 'pins'");
                    spec.pads.secondPadWidth = fromMm(number(args, "second_pad_width", 0));
                }
                if (pattern == "four_sides") {
                    spec.pads.pinsAcross = whole(args, "pins_across", 0);
                    spec.pads.spanY = fromMm(number(args, "span_y", 0));
                    if (spec.pads.pinsAcross < 0 || spec.pads.spanY < 0) throw ToolError("'pins_across' and 'span_y' must not be negative");
                    if (spec.pads.pinsAcross > 0) {
                        const int rest = spec.pads.pins - 2 * spec.pads.pinsAcross;
                        if (rest < 2 || rest % 2 != 0) throw ToolError("'pins' less twice 'pins_across' must leave an even number of pads, two at least, for the left and the right side");
                    }
                }
                if (spec.pads.pins > 2000 || (spec.pads.pinsAcross == 0 && (spec.pads.pins < group || (spec.pads.secondRow < 0 && spec.pads.pins % group != 0)))) {
                    throw ToolError("'pins' must be a multiple of " + std::to_string(group) + " for this pattern, 2000 at most");
                }
                spec.pads.pitch = fromMm(number(args, "pitch"));
                spec.pads.span = fromMm(number(args, "span", 0));
                spec.pads.padLength = fromMm(number(args, "pad_length"));
                spec.pads.padWidth = fromMm(number(args, "pad_width"));
                if (args.value("through_hole", false)) {
                    spec.pads.type = PadType::ThroughHole;
                    spec.pads.drill = fromMm(number(args, "drill"));
                    if (spec.pads.drill <= 0 || spec.pads.drill >= spec.pads.padWidth) throw ToolError("'drill' must be more than 0 and less than pad_width");
                }
                spec.bodyWidth = fromMm(number(args, "body_width"));
                spec.bodyHeight = fromMm(number(args, "body_height"));
                spec.thermalWidth = fromMm(number(args, "thermal_width", 0));
                spec.thermalHeight = fromMm(number(args, "thermal_height", 0));
                spec.courtyardMargin = fromMm(number(args, "courtyard_margin", 0.25));
                if (spec.pads.pitch <= 0 || spec.pads.padLength <= 0 || spec.pads.padWidth <= 0 || spec.bodyWidth <= 0 || spec.bodyHeight <= 0) {
                    throw ToolError("Pitch, pad sizes and body sizes must be more than 0");
                }
                if (pattern == "grid" && args.contains("pad_length") && !args.contains("pad_width")) spec.pads.padWidth = spec.pads.padLength;
                if (group > 1 && spec.pads.span <= 0) throw ToolError("This pattern needs 'span', the distance between opposite rows");
                const Footprint footprint = makePackage(spec);
                library[footprint.name] = footprint;
                session.ownFootprints.insert(footprint.name);
                return json{{"name", footprint.name}, {"pads", footprint.pads.size()}, {"graphics", footprint.graphics.size()}};
            }});

        add("footprint_ipc", {"Make a footprint by IPC-7351B from the dimensions in the drawing of a package and add it to the "
                              "session library: the pads are worked out from the lead span, lead length and lead width with "
                              "their tolerances, the solder fillets the standard asks for and the tolerances of making the board "
                              "and placing the part; the courtyard excess and the name (SOIC127P600X175-8N...) follow the standard "
                              "too. Give each dimension as [least, most] in mm, or as one number when it has no tolerance. "
                              "Returns the name, Z (outer edge to outer edge of opposite pads), G (inner edge to inner edge), "
                              "X (pad width), the pad size and span, and notes about anything to check.",
            {{"family", {{"type", "string"}, {"enum", {"resistor", "capacitor", "inductor", "diode", "tantalum", "melf_resistor", "melf_diode", "soic", "sop", "qfp", "soj", "plcc", "son", "qfn", "sot", "bga"}},
                         {"description", "resistor, capacitor, inductor, diode = chips with end terminations (0402 and up); tantalum = molded body with leads bent under; "
                                         "melf_resistor, melf_diode = cylindrical end caps (MELF, MiniMELF: span = body length, lead_width = diameter, lead_length = end cap); "
                                         "soic (1.27 mm pitch), sop (TSSOP, MSOP, SSOP), qfp = gull-wing; soj, plcc = J-lead; son (DFN), qfn = no leads; "
                                         "sot = gull-wing rows of unlike sides (SOT-23: pins 4, second_row 1, skip [2]; SOT-23-5: pins 6, skip [5]; SOT-223: pins 4, second_row 1, second_lead_width the tab); "
                                         "bga = ball grid from the ball diameter"}}},
             {"density", {{"type", "string"}, {"enum", {"most", "nominal", "least"}}, {"description", "Level A (most material: hand or wave soldering, rugged), B (nominal, the default), C (least: dense boards)"}}},
             {"pins", num("Pads of the leads, without the pad under the body. Chips: 2.")},
             {"pins_across", num("qfp, qfn, plcc with unlike sides: pads on the bottom and on the top side each. Default: a quarter.")},
             {"pitch", num("Lead pitch, mm (not for chips)")},
             {"span", {{"description", "Lead span tip to tip along X, mm (E or HD in the drawing); chips and son/qfn: the body length (D)"}}},
             {"span_y", {{"description", "qfp, qfn, plcc with unlike sides: the lead span along Y"}}},
             {"lead_length", {{"description", "Length of the lead on the pad (L); chips: of the termination"}}},
             {"lead_width", {{"description", "Lead width (b); chips: the body width or the termination width"}}},
             {"inside", {{"description", "Instead of lead_length: the span between the inner ends of the leads or terminations"}}},
             {"pull_back", {{"description", "son, qfn: how far the terminations stop short of the body edge"}}},
             {"body_x", num("Body size along X (across the rows), mm. Chips and son/qfn: from span when left out")},
             {"body_y", num("Body size along Y, mm. Chips: from lead_width; qfn: as body_x")},
             {"height", num("Most height of the part, mm: goes into the name")},
             {"thermal_x", num("Pad under the body (exposed pad), size along X, mm")},
             {"thermal_y", num("Pad under the body, size along Y, mm")},
             {"skip", {{"type", "array"}, {"items", {{"type", "integer"}}}, {"description", "sot, bga: places of the pattern without a pad, counted from 1 in the order of numbering (bga: row by row from A1)"}}},
             {"second_row", num("sot: how many places stand in the right row")},
             {"second_lead_width", {{"description", "sot: lead width of the right row when it differs (the tab of SOT-223)"}}},
             {"columns", num("bga: balls in a row. Default: a square grid")},
             {"ball", num("bga: nominal ball diameter, mm")},
             {"collapsing", boolean("bga: collapsing balls (the usual ones; default true). false = lands larger than the ball, for vias in the lands")},
             {"name", str("Name of the footprint. Default: the IPC-7351 name")},
             {"rounded", boolean("Pads with rounded corners as IPC-7351C asks (radius a quarter of the shorter side, 0.25 mm at most). Default false")},
             {"fabrication_tolerance", num("F, mm. Default 0.1")},
             {"placement_tolerance", num("P, mm. Default 0.05")}},
            {"family"}, true, [this](const json& args) {
                namespace ipc = ctrleda::core::ipc;
                const auto dim = [&](const char* key) {
                    ipc::Dim d;
                    if (!args.contains(key)) return d;
                    const json& v = args[key];
                    if (v.is_number()) {
                        d.min = d.max = v.get<double>();
                    } else if (v.is_array() && v.size() == 2 && v[0].is_number() && v[1].is_number()) {
                        d.min = v[0].get<double>();
                        d.max = v[1].get<double>();
                    } else {
                        throw ParamError(std::string("'") + key + "' must be a number or [least, most]");
                    }
                    if (d.max <= 0 || d.min < 0 || d.min > d.max) throw ToolError(std::string("'") + key + "' must be [least, most] with 0 <= least <= most and most > 0");
                    return d;
                };
                static const std::map<std::string, ipc::Family> families = {
                    {"resistor", ipc::Family::Resistor}, {"capacitor", ipc::Family::Capacitor}, {"inductor", ipc::Family::Inductor},
                    {"diode", ipc::Family::Diode}, {"tantalum", ipc::Family::TantalumCapacitor}, {"melf_resistor", ipc::Family::MelfResistor},
                    {"melf_diode", ipc::Family::MelfDiode}, {"soic", ipc::Family::Soic},
                    {"sop", ipc::Family::Sop}, {"qfp", ipc::Family::Qfp}, {"soj", ipc::Family::Soj}, {"plcc", ipc::Family::Plcc},
                    {"son", ipc::Family::Son}, {"qfn", ipc::Family::Qfn}, {"sot", ipc::Family::Sot}, {"bga", ipc::Family::Bga}};
                const auto family = families.find(text(args, "family"));
                if (family == families.end()) throw ParamError("'family' must be one of resistor, capacitor, inductor, diode, tantalum, melf_resistor, melf_diode, soic, sop, qfp, soj, plcc, son, qfn, sot, bga");
                ipc::Package package;
                package.family = family->second;
                const std::string density = args.value("density", std::string("nominal"));
                if (density != "most" && density != "nominal" && density != "least") throw ParamError("'density' must be most, nominal or least");
                package.density = density == "most" ? ipc::Density::Most : density == "least" ? ipc::Density::Least : ipc::Density::Nominal;
                const bool chip = ipc::leadOf(package.family) == ipc::Lead::Chip || package.family == ipc::Family::TantalumCapacitor || ipc::leadOf(package.family) == ipc::Lead::Melf;
                package.pins = whole(args, "pins", chip ? 2 : 0);
                package.rounded = args.value("rounded", false);
                package.pinsAcross = whole(args, "pins_across", 0);
                package.pitch = number(args, "pitch", 0);
                package.span = dim("span");
                package.spanY = dim("span_y");
                package.length = dim("lead_length");
                package.width = dim("lead_width");
                package.inside = dim("inside");
                package.pullBack = dim("pull_back");
                package.bodyX = number(args, "body_x", 0);
                package.bodyY = number(args, "body_y", 0);
                package.height = number(args, "height", 0);
                package.thermalX = number(args, "thermal_x", 0);
                package.thermalY = number(args, "thermal_y", 0);
                package.fabrication = number(args, "fabrication_tolerance", 0.1);
                package.placement = number(args, "placement_tolerance", 0.05);
                if (args.contains("skip")) {
                    if (!args["skip"].is_array()) throw ParamError("'skip' must be a list of numbers");
                    for (const json& place : args["skip"]) {
                        if (!place.is_number_integer()) throw ParamError("'skip' must be a list of whole numbers");
                        package.skip.push_back(place.get<int>());
                    }
                }
                package.secondRow = whole(args, "second_row", -1);
                package.secondWidth = dim("second_lead_width");
                package.columns = whole(args, "columns", 0);
                package.ball = number(args, "ball", 0);
                package.collapsing = args.value("collapsing", true);
                if (package.family != ipc::Family::Bga && (!package.span.given() || !package.width.given())) {
                    throw ToolError("'span' and 'lead_width' are needed for this family");
                }
                std::vector<ipc::Land> lands;
                PackageSpec spec;
                try {
                    spec = ipc::ipcPackage(package, &lands);
                } catch (const std::invalid_argument& e) {
                    throw ToolError(std::string("IPC-7351: ") + e.what());
                }
                const std::string ipcName = spec.name;
                if (args.contains("name")) spec.name = text(args, "name");
                if (spec.name.empty()) throw ParamError("'name' must not be empty");
                const Footprint footprint = makePackage(spec);
                library[footprint.name] = footprint;
                session.ownFootprints.insert(footprint.name);
                json landsOut = json::array(), notes = json::array();
                for (const ipc::Land& l : lands) {
                    landsOut.push_back({{"z", l.z}, {"g", l.g}, {"x", l.x}, {"pad_length", l.padLength()}, {"span", l.span()}, {"courtyard", l.courtyard}});
                    for (const std::string& note : l.notes) notes.push_back(note);
                }
                return json{{"name", footprint.name}, {"ipc_name", ipcName}, {"pads", footprint.pads.size()}, {"lands", landsOut}, {"notes", notes}};
            }});

        add("footprint_define", {"Make a footprint from a list of pads and add it to the session library as one of "
                                 "the user's own parts. An existing footprint of that name is replaced; parts already "
                                 "on a board keep the footprint they were placed with. Positions are relative to the "
                                 "origin of the footprint (usually its middle), X right, Y up, in mm.",
            {{"name", str("Name of the footprint, for example SOT-23-5")},
             {"pads", {{"type", "array"},
                       {"items", {{"type", "object"},
                                  {"properties", {{"name", either("Pad name: the pin number, for example 1")},
                                                  {"type", {{"type", "string"}, {"enum", {"smd", "through_hole", "mechanical"}}}},
                                                  {"shape", {{"type", "string"}, {"enum", {"rect", "circle", "oval", "roundrect", "polygon"}}}},
                                                  {"outline", {{"type", "array"}, {"description", "polygon: its corners [[x, y], ...] in mm around the middle of the pad, before it is turned; width and height become the box around them"}}},
                                                  {"corner_ratio", {{"type", "number"}, {"description", "roundrect: corner radius as a part of the shorter side, 0 to 0.5 (default 0.25)"}}},
                                                  {"mask_expansion", num("mask opening larger than this pad by, mm (default: the rules of the board)")},
                                                  {"paste_shrink", num("paste opening smaller than this pad by, mm (default: the rules of the board)")},
                                                  {"no_paste", {{"type", "boolean"}, {"description", "no opening in the paste stencil: a test point, a pad soldered by hand"}}},
                                                  {"x", num("mm")}, {"y", num("mm")},
                                                  {"width", num("mm")}, {"height", num("mm")},
                                                  {"rotation", num("Degrees")},
                                                  {"drill", num("Hole diameter in mm, for through_hole and mechanical; with drill_height the slot's size along the pad's x")},
                                                  {"drill_height", num("An oblong hole (slot): its size along the pad's y in mm; drill is then its size along x")}}},
                                  {"required", {"x", "y", "width", "height"}}}}}},
             {"graphics", {{"type", "array"},
                           {"description", "Drawings on the other layers, in mm: silkscreen outline, fabrication outline, courtyard, texts. "
                                           "Each has a layer (F.SilkS, F.Fab, F.CrtYd, B.SilkS...) and one of: line [x1, y1, x2, y2], "
                                           "arc [x1, y1, x2, y2, xm, ym] (its ends and a point it passes), circle [x, y, radius], polygon [[x, y], ...], or text with at [x, y] and size. "
                                           "A text of ${REFERENCE} or ${VALUE} shows the reference or value of the placed part."},
                           {"items", {{"type", "object"},
                                      {"properties", {{"layer", str("Layer name, for example F.SilkS")},
                                                      {"line", {{"type", "array"}, {"items", {{"type", "number"}}}}},
                                                      {"circle", {{"type", "array"}, {"items", {{"type", "number"}}}}},
                                                      {"polygon", {{"type", "array"}, {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
                                                      {"text", str("Text")},
                                                      {"at", {{"type", "array"}, {"items", {{"type", "number"}}}}},
                                                      {"size", num("Height of the text in mm")},
                                                      {"width", num("Line width in mm")},
                                                      {"filled", boolean("Fill a circle or polygon")},
                                                      {"rotation", num("Rotation of the text in degrees")}}},
                                      {"required", {"layer"}}}}}},
             {"model", str("STEP file of the 3D model. Without a model the part is not drawn in the 3D view.")},
             {"fields", {{"type", "object"}, {"description", "Fields of the part: manufacturer, mpn, datasheet, license..."}}}},
            {"name", "pads"}, false, [this](const json& args) {
                Footprint footprint;
                footprint.name = text(args, "name");
                if (footprint.name.empty() || !args["pads"].is_array() || args["pads"].empty()) {
                    throw ParamError("'name' must not be empty and 'pads' must list at least one pad");
                }
                for (const json& entry : args["pads"]) {
                    if (!entry.is_object()) {
                        throw ParamError("Every pad must be an object");
                    }
                    Pad pad;
                    pad.name = entry.contains("name") ? (entry["name"].is_string() ? entry["name"].get<std::string>() : entry["name"].dump()) : "";
                    const std::string type = entry.value("type", "smd"), shape = entry.value("shape", "rect");
                    pad.type = type == "through_hole" ? PadType::ThroughHole : type == "mechanical" ? PadType::Mechanical : PadType::Smd;
                    pad.shape = shape == "circle" ? PadShape::Circle : shape == "oval" ? PadShape::Oval : shape == "roundrect" ? PadShape::RoundRect : PadShape::Rect;
                    pad.cornerRatio = std::clamp(number(entry, "corner_ratio", 0.25), 0.0, 0.5);
                    if (shape == "polygon") {
                        if (!entry.contains("outline") || !entry["outline"].is_array() || entry["outline"].size() < 3) {
                            throw ToolError("A polygon pad needs 'outline' with at least three corners");
                        }
                        Coord left = 0, right = 0, low = 0, high = 0;
                        for (const json& corner : entry["outline"]) {
                            if (!corner.is_array() || corner.size() != 2) throw ToolError("Each corner of 'outline' is [x, y]");
                            const Point p = {fromMm(corner[0].get<double>()), fromMm(corner[1].get<double>())};
                            pad.outline.push_back(p);
                            left = std::min(left, p.x), right = std::max(right, p.x), low = std::min(low, p.y), high = std::max(high, p.y);
                        }
                        pad.shape = PadShape::Polygon;
                        pad.width = right - left;
                        pad.height = high - low;
                    }
                    pad.offset = {fromMm(number(entry, "x")), fromMm(number(entry, "y"))};
                    if (entry.contains("mask_expansion")) pad.maskExpansion = fromMm(number(entry, "mask_expansion"));
                    if (entry.contains("paste_shrink")) pad.pasteShrink = fromMm(number(entry, "paste_shrink"));
                    pad.noPaste = entry.value("no_paste", false);
                    if (pad.shape != PadShape::Polygon) {
                        pad.width = length(entry, "width");
                        pad.height = length(entry, "height");
                    }
                    pad.rotation = number(entry, "rotation", 0);
                    pad.drill = fromMm(std::max(0.0, number(entry, "drill", 0)));
                    pad.drillHeight = fromMm(std::max(0.0, number(entry, "drill_height", 0)));
                    if (pad.drillHeight == pad.drill) pad.drillHeight = 0;
                    if (pad.type != PadType::Smd && pad.drill <= 0) {
                        throw ToolError("Pad '" + pad.name + "' needs a 'drill'");
                    }
                    footprint.pads.push_back(pad);
                }
                if (args.contains("graphics") && args["graphics"].is_array()) {
                    for (const json& entry : args["graphics"]) {
                        FootprintGraphic g;
                        if (!entry.is_object() || !parseDrawLayer(entry.value("layer", ""), g.layer, g.back)) {
                            throw ParamError("Every drawing needs a 'layer' such as F.SilkS, F.Fab or F.CrtYd");
                        }
                        g.width = fromMm(entry.value("width", 0.12));
                        g.filled = entry.value("filled", false);
                        const auto at = [](const json& pair) { return Point{fromMm(pair.at(0).get<double>()), fromMm(pair.at(1).get<double>())}; };
                        if (entry.contains("line") && entry["line"].size() == 4) {
                            g.a = {fromMm(entry["line"][0].get<double>()), fromMm(entry["line"][1].get<double>())};
                            g.b = {fromMm(entry["line"][2].get<double>()), fromMm(entry["line"][3].get<double>())};
                        } else if (entry.contains("arc") && entry["arc"].size() == 6) {
                            // Start, end and a point the arc passes.
                            g.kind = FootprintGraphic::Kind::Arc;
                            g.a = {fromMm(entry["arc"][0].get<double>()), fromMm(entry["arc"][1].get<double>())};
                            g.b = {fromMm(entry["arc"][2].get<double>()), fromMm(entry["arc"][3].get<double>())};
                            g.radius = arcBow(g.a, g.b, {fromMm(entry["arc"][4].get<double>()), fromMm(entry["arc"][5].get<double>())});
                            if (g.a == g.b || g.radius == 0) throw ParamError("An arc needs two different ends and a third point off the line between them");
                        } else if (entry.contains("circle") && entry["circle"].size() == 3) {
                            g.kind = FootprintGraphic::Kind::Circle;
                            g.a = at(entry["circle"]);
                            g.radius = fromMm(entry["circle"][2].get<double>());
                        } else if (entry.contains("polygon") && entry["polygon"].size() >= 3) {
                            g.kind = FootprintGraphic::Kind::Polygon;
                            for (const json& corner : entry["polygon"]) g.points.push_back(at(corner));
                        } else if (entry.contains("text") && entry.contains("at")) {
                            g.kind = FootprintGraphic::Kind::Text;
                            g.text = entry["text"].get<std::string>();
                            g.a = at(entry["at"]);
                            g.size = fromMm(entry.value("size", 1.0));
                            g.rotation = entry.value("rotation", 0.0);
                        } else {
                            throw ParamError("A drawing needs a line, an arc, a circle, a polygon or a text with 'at'");
                        }
                        footprint.graphics.push_back(g);
                    }
                }
                if (args.contains("model")) {
                    footprint.model = stepModel(text(args, "model"), args);
                    footprint.modelPlacement = footprint.model ? placementIn(args) : ModelPlacement{};
                }
                if (args.contains("fields") && args["fields"].is_object()) {
                    for (const auto& [key, content] : args["fields"].items()) {
                        if (content.is_string() && !content.get<std::string>().empty()) footprint.fields[key] = content.get<std::string>();
                    }
                }
                library[footprint.name] = footprint;
                session.ownFootprints.insert(footprint.name);
                return json{{"name", footprint.name}, {"pads", footprint.pads.size()}};
            }});

        add("library_save", {"Save the session library, footprints and symbols, to a .ctrllib file.",
            {{"path", str("Path of the file")},
             {"own_only", boolean("Only the user's own parts (footprint_define, symbol_define, the library editor). Default false.")}},
            {"path"}, false, [this](const json& args) {
                if (args.contains("own_only") && args["own_only"].get<bool>()) {
                    try {
                        session.saveOwnLibrary(text(args, "path"));
                    } catch (const std::exception& error) {
                        throw ToolError(error.what());
                    }
                    return json{{"path", text(args, "path")}, {"footprints", session.ownFootprints.size()}, {"symbols", session.ownSymbols.size()}};
                }
                std::vector<Footprint> footprints;
                for (const auto& [name, footprint] : library) {
                    footprints.push_back(footprint);
                }
                std::vector<SymbolDef> allSymbols;
                for (const auto& [name, symbol] : symbols) {
                    allSymbols.push_back(symbol);
                }
                const std::string path = text(args, "path");
                try {
                    io::writeTextFile(path, io::writeLibrary(footprints, allSymbols));
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                return json{{"path", path}, {"footprints", footprints.size()}, {"symbols", allSymbols.size()}};
            }});

        add("library_list", {"The footprints in the session library, with their pads. Libraries can hold "
                             "thousands: give a filter. At most `limit` are returned; `total` says how many match.",
            {{"filter", str("Only names that contain this text, upper and lower case alike")},
             {"category", str("Only footprints of this category, for example Connectors; library_categories lists them")},
             {"with_model", boolean("Only footprints that have a 3D model")},
             {"limit", num("Most footprints to return. Default 50.")}},
            {}, false, [this](const json& args) {
                const std::string filter = lowerCase(text(args, "filter", ""));
                const std::size_t limit = static_cast<std::size_t>(std::max(1.0, number(args, "limit", 50)));
                json result = json::array();
                std::size_t total = 0;
                const std::string category = text(args, "category", "");
                const bool withModel = args.value("with_model", false);
                for (const auto& [name, footprint] : library) {
                    if (!containsWords(lowerCase(name), filter) || (!category.empty() && footprintCategory(footprint) != category) ||
                        (withModel && !hasModel(footprint))) {
                        continue;
                    }
                    if (++total > limit) {
                        continue;
                    }
                    json pads = json::array();
                    for (const Pad& pad : footprint.pads) {
                        pads.push_back({{"name", pad.name}, {"at", mmPoint(pad.offset)},
                                        {"size", json::array({toMm(pad.width), toMm(pad.height)})},
                                        {"through_hole", pad.type != PadType::Smd}});
                    }
                    json entry = {{"name", name}, {"category", footprintCategory(footprint)}, {"library", session.libraryOfFootprint(name)},
                                  {"model", hasModel(footprint)}, {"pads", pads}};
                    if (!footprint.fields.empty()) {
                        entry["fields"] = footprint.fields;
                    }
                    result.push_back(entry);
                }
                return json{{"footprints", result}, {"total", total}};
            }});

        add("library_categories", {"What the session library holds, by category: parts (schematic symbols), footprints "
                                   "and 3D models, each with how many there are. A part of the library is a symbol "
                                   "with its footprint and the 3D model of that footprint. Use the category names "
                                   "with library_list and symbol_list; set a part's own with the field \"category\".",
            json::object(), {}, false, [this](const json&) {
                std::map<std::string, int> parts, footprints, models, libraries;
                for (const auto& [name, symbol] : symbols) {
                    ++parts[symbolCategory(symbol)];
                    ++libraries[session.libraryOfSymbol(name)];
                }
                for (const auto& [name, footprint] : library) {
                    ++footprints[footprintCategory(footprint)];
                    ++libraries[session.libraryOfFootprint(name)];
                    if (hasModel(footprint)) {
                        ++models[footprintCategory(footprint)];
                    }
                }
                return json{{"parts", parts}, {"footprints", footprints}, {"models", models}, {"libraries", libraries}};
            }});

        add("part_info", {"A part of the library as a whole: its symbol, the footprint the symbol names and the 3D "
                          "model of that footprint, and whether they fit (every pin of the symbol needs a pad of its number).",
            {{"symbol", str("Name of the symbol")}},
            {"symbol"}, false, [this](const json& args) {
                const auto found = symbols.find(text(args, "symbol"));
                if (found == symbols.end()) {
                    throw ToolError("There is no symbol '" + text(args, "symbol") + "'. Use symbol_list.");
                }
                const SymbolDef& symbol = found->second;
                json info = {{"symbol", symbol.name}, {"category", symbolCategory(symbol)}, {"library", session.libraryOfSymbol(symbol.name)},
                             {"pins", symbol.pins.size()}, {"footprint", symbol.footprint}};
                if (!symbol.fields.empty()) {
                    info["fields"] = symbol.fields;
                }
                const auto footprint = library.find(symbol.footprint);
                if (symbol.footprint.empty()) {
                    info["complete"] = false;
                    info["missing"] = "the symbol names no footprint";
                } else if (footprint == library.end()) {
                    info["complete"] = false;
                    info["missing"] = "the footprint '" + symbol.footprint + "' is not in the library";
                } else {
                    const PartFit fit = partFit(symbol, footprint->second);
                    info["footprint_category"] = footprintCategory(footprint->second);
                    info["footprint_library"] = session.libraryOfFootprint(symbol.footprint);
                    info["pads"] = footprint->second.pads.size();
                    info["model"] = hasModel(footprint->second);
                    info["pins_without_pad"] = fit.pinsWithoutPad;
                    info["pads_without_pin"] = fit.padsWithoutPin;
                    info["complete"] = fit.fits() && hasModel(footprint->second);
                    if (!fit.fits()) {
                        info["missing"] = "pins of the symbol have no pad of their number";
                    } else if (!hasModel(footprint->second)) {
                        info["missing"] = "the footprint has no 3D model";
                    }
                }
                return info;
            }});

        add("footprint_place", {"Place a footprint from the session library on the board.",
            {{"reference", str("Reference on the board, for example R1. Must be new.")},
             {"footprint", str("Name of the footprint in the library")},
             {"x", num("X of the footprint origin in mm")}, {"y", num("Y of the footprint origin in mm")},
             {"rotation", num("Rotation in degrees, counter-clockwise. Default 0.")},
             {"side", {{"type", "string"}, {"enum", {"front", "back"}}, {"description", "Board side. Default front."}}},
             {"value", str("Value, for example 10k")},
             {"fields", {{"type", "object"}, {"description",
                 "Fields for the bill of materials: mpn, manufacturer, supplier, supplier_pn or your own"}}},
             {"do_not_place", boolean("The part is not assembled")}},
            {"reference", "footprint", "x", "y"}, true, [this](const json& args) {
                const std::string reference = text(args, "reference");
                if (reference.empty() || board.findFootprint(reference) >= 0) {
                    throw ToolError("The reference '" + reference + "' is empty or already used");
                }
                const auto found = library.find(text(args, "footprint"));
                if (found == library.end()) {
                    throw ToolError("There is no footprint '" + text(args, "footprint") +
                                    "' in the library. Use library_list to see the names.");
                }
                Footprint footprint = found->second;
                if (isEnclosure(footprint) && enclosureFootprint(board) >= 0) throw ToolError("The board is in an enclosure already; remove it first");
                footprint.reference = reference;
                footprint.position = {fromMm(number(args, "x")), fromMm(number(args, "y"))};
                applyFootprintFields(footprint, args);
                board.footprints.push_back(footprint);
                session.resolveModels();  // so the answer tells whether the part has a 3D model
                const bool enclosure = isEnclosure(footprint);
                FittingsReport fittings;
                if (enclosure) {
                    session.takeEdges();
                    if (const int index = enclosureFootprint(board); !board.footprints[static_cast<std::size_t>(index)].places.empty()) {
                        (void)takePlace(board, index, board.footprints[static_cast<std::size_t>(index)].place);
                    }
                    fittings = session.putFittings(board);
                    session.resolveModels();
                }
                json placed = footprintJson(footprintOf(reference));
                fittingsJson(fittings, placed);
                if (enclosure) placed["board"] = "The outline of the board is now the largest one that fits this enclosure; its footprint is locked";
                return placed;
            }});

        add("footprint_update", {"Move, turn or flip a placed footprint, or change its value and fields. "
                                 "Only the given values change. Tracks are not moved with it.",
            {{"reference", str("Reference of the footprint")}, {"x", num("New X in mm")},
             {"y", num("New Y in mm")}, {"rotation", num("New rotation in degrees")},
             {"side", {{"type", "string"}, {"enum", {"front", "back"}}}}, {"value", str("New value")},
             {"fields", {{"type", "object"}, {"description", "Fields to set; an empty text removes a field"}}},
             {"do_not_place", boolean("The part is not assembled")},
             {"mask_expansion", num("Mask opening larger than the pads of this part by this much, mm; a negative number goes back to the rules of the board")},
             {"paste_shrink", num("Paste opening smaller than the pads of this part by this much, mm; a negative number goes back to the rules of the board")},
             {"locked", boolean("A locked footprint cannot be moved, turned or flipped until it is unlocked")},
             {"model", str("STEP file of the 3D model of this part; an empty text removes the model. A part "
                           "without a model is not drawn in the 3D view and is left out of the collision check.")},
             {"model_offset", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Move the model: [x, y, z] in mm"}}},
             {"model_rotate", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Turn the model around X, Y, Z: degrees"}}}},
            {"reference"}, true, [this](const json& args) {
                Footprint& footprint = footprintOf(text(args, "reference"));
                if (args.contains("model")) {
                    footprint.model = stepModel(text(args, "model"), args);
                    footprint.modelName.clear();
                    footprint.modelPlacement = footprint.model ? placementIn(args) : ModelPlacement{};
                }
                const bool unlocking = args.contains("locked") && !args["locked"].get<bool>();
                if (footprint.locked && !unlocking &&
                    (args.contains("x") || args.contains("y") || args.contains("rotation") || args.contains("side"))) {
                    throw ToolError("Footprint '" + footprint.reference + "' is locked. Unlock it first: footprint_update with locked=false.");
                }
                if (args.contains("x")) footprint.position.x = fromMm(number(args, "x"));
                if (args.contains("y")) footprint.position.y = fromMm(number(args, "y"));
                applyFootprintFields(footprint, args);
                return footprintJson(footprint);
            }});

        add("footprint_align", {"Line placed footprints up: by the left, right, top or bottom edge of their pads, or by their "
                                "middles along X (centre_x) or Y (centre_y). Locked footprints stay. Tracks are not moved.",
            {{"references", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Two or more references"}}},
             {"edge", {{"type", "string"}, {"enum", {"left", "right", "top", "bottom", "centre_x", "centre_y"}}}}},
            {"references", "edge"}, true, [this](const json& args) {
                static const std::map<std::string, Align> edges = {{"left", Align::Left}, {"right", Align::Right}, {"top", Align::Top},
                    {"bottom", Align::Bottom}, {"centre_x", Align::CentreX}, {"centre_y", Align::CentreY}};
                const auto edge = edges.find(text(args, "edge"));
                if (edge == edges.end()) {
                    throw ParamError("'edge' must be left, right, top, bottom, centre_x or centre_y");
                }
                return json{{"moved", alignFootprints(board, footprintIndices(args), edge->second)}};
            }});

        add("footprint_distribute", {"Spread three or more placed footprints so that their middles are evenly apart between the "
                                     "two outermost ones. Locked footprints stay.",
            {{"references", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Three or more references"}}},
             {"direction", {{"type", "string"}, {"enum", {"horizontal", "vertical"}}}}},
            {"references", "direction"}, true, [this](const json& args) {
                const std::string direction = text(args, "direction");
                if (direction != "horizontal" && direction != "vertical") {
                    throw ParamError("'direction' must be horizontal or vertical");
                }
                return json{{"moved", distributeFootprints(board, footprintIndices(args), direction == "horizontal")}};
            }});

        add("footprint_array", {"Repeat a placed footprint in columns and rows. The copies get the next free references; "
                                "their pads belong to no net.",
            {{"reference", str("Reference of the footprint to repeat")}, {"columns", integer("Places along X, 1 or more")},
             {"rows", integer("Places along Y, 1 or more")}, {"dx", num("Step along X in mm")}, {"dy", num("Step along Y in mm")}},
            {"reference", "columns", "rows"}, true, [this](const json& args) {
                const std::string reference = text(args, "reference");
                footprintOf(reference);
                const int index = board.findFootprint(reference);
                std::vector<int> made;
                try {
                    made = arrayFootprint(board, index, args["columns"].get<int>(), args["rows"].get<int>(),
                                          fromMm(args.contains("dx") ? number(args, "dx") : 0), fromMm(args.contains("dy") ? number(args, "dy") : 0));
                } catch (const std::invalid_argument& error) {
                    throw ParamError(error.what());
                }
                json references = json::array();
                for (int copy : made) {
                    references.push_back(board.footprints[copy].reference);
                }
                return json{{"created", references}};
            }});

        add("autoplace", {"Put footprints on the board by themselves: the largest first, each as near as it can stand to the parts "
                          "it is wired to, none in the room of another, with a channel between them for tracks. Sides and "
                          "rotations stay unless rotate or both_sides is given; locked parts stay. A decoupling capacitor goes to a supply pin of a chip. "
                          "Then parts are moved and exchanged for shorter connections that cross less (wires_mm, crossings). By default only the parts standing outside the board outline are "
                          "placed (new parts wait there after sch_to_board). A start to work on, not a finished layout.",
            {{"all", boolean("Place every unlocked part anew, not only those outside the outline. Default false.")},
             {"rotate", boolean("A part may be turned by 90 degrees when it then stands nearer to what it is wired to. Default false.")},
             {"both_sides", boolean("A surface-mount part with no room on its side goes to the other side of the board. Default false.")},
             {"channel", num("Free room kept between two parts, in mm. Default 0.6. When not all parts find room it is made narrower, unless tighten is false; the answer tells what it is.")},
             {"tighten", boolean("Place closer together when not all parts find room. Default true.")},
             {"improve", boolean("Move and exchange the placed parts for shorter connections with fewer crossings. Default true.")},
             {"grid", num("Grid of the places tried, in mm. Default 0.5.")}},
            {}, true, [this](const json& args) {
                if (board.outline.size() < 3) throw ToolError("The board has no outline to place the parts in");
                PlaceOptions options;
                options.onlyOutside = !args.value("all", false);
                options.rotate = args.value("rotate", false);
                options.bothSides = args.value("both_sides", false);
                options.tighten = args.value("tighten", true);
                options.improve = args.value("improve", true);
                if (args.contains("channel")) options.channel = fromMm(number(args, "channel"));
                if (args.contains("grid")) options.grid = fromMm(number(args, "grid"));
                if (options.channel < 0 || options.grid < fromMm(0.05)) throw ToolError("'channel' must not be negative and 'grid' at least 0.05");
                const PlaceResult placed = autoPlace(board, options);
                return json{{"placed", placed.placed}, {"turned", placed.turned}, {"flipped", placed.flipped}, {"no_room", placed.noRoom}, {"kept_at_edge", placed.atEdge},
                            {"channel", toMm(placed.channel)}, {"wires_mm", round3(placed.wiresMm)}, {"crossings", placed.crossings}};
            }});

        add("silk_tidy", {"Move the texts of the footprints on the silkscreen (reference, value) that are printed over a pad, or over the "
                          "text of another part or of the board, to the nearest clear place beside it. Texts that are clear stay where they are.",
            {}, {}, true, [this](const json&) {
                int stuck = 0;
                const int moved = tidySilkTexts(board, &stuck);
                return json{{"moved", moved}, {"no_room", stuck}};
            }});

        add("footprint_group", {"Make placed footprints a group: in the window, picking one of them picks them all, so they "
                                "are moved, turned and deleted together. The tracks, vias and areas (poured copper, keepouts, areas with rules of their own) "
                                "that lie between them (wholly within the box around their pads) join the group and are moved with it. With ungroup=true they are single parts again.",
            {{"inside", integer("Number of an open group (as Enter Group in the window): the group just inside it is meant, not the outermost one. Default 0 = the outermost group.")}, {"references", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "References of the footprints"}}},
             {"with_copper", boolean("The tracks and vias between the footprints join the group. Default true.")},
             {"ungroup", boolean("Take these footprints out of their groups. Default false.")}},
            {"references"}, true, [this](const json& args) {
                const std::vector<int> indices = footprintIndices(args);
                const bool apart = args.value("ungroup", false);
                if (!apart && indices.size() < 2) throw ToolError("A group needs at least two footprints");
                // Taken out of a group, the copper of a group that is left with one footprint or none goes too.
                std::set<int> left;
                for (int index : indices) left.insert(board.footprints[static_cast<std::size_t>(index)].group);
                // Put together: footprints already in groups bring their groups along, as groups in the new one.
                const int open = args.value("inside", 0);
                const int group = apart ? 0 : board.groupAround(indices, open);
                if (apart) {
                    // Out of its group into the group around it, if any.
                    for (int index : indices) {
                        int& in = board.footprints[static_cast<std::size_t>(index)].group;
                        const auto parent = board.groupParents.find(in);
                        in = parent == board.groupParents.end() ? 0 : parent->second;
                    }
                }
                int copper = 0;
                if (apart) {
                    for (int was : left) {
                        const auto members = std::count_if(board.footprints.begin(), board.footprints.end(), [&](const Footprint& f) { return f.group == was; });
                        const bool holds = std::any_of(board.groupParents.begin(), board.groupParents.end(), [&](const auto& link) { return link.second == was; });
                        if (was != 0 && members == 0 && !holds) copper += board.ungroupLevel(was);
                    }
                } else if (args.value("with_copper", true)) {
                    copper = board.groupCopper(group);
                }
                return json{{"group", group}, {"footprints", indices.size()}, {"tracks_and_vias", copper}};
            }});

        add("group_move", {"Move a group as a whole: its footprints with the tracks, vias and areas that belong to it (poured copper is "
                           "poured again where it lands). Locked ones stay.",
            {{"inside", integer("Number of an open group (as Enter Group in the window): the group just inside it is meant, not the outermost one. Default 0 = the outermost group.")}, {"reference", str("Reference of one footprint of the group")}, {"dx", num("How far along X, in mm")}, {"dy", num("How far along Y, in mm")}},
            {"reference"}, true, [this](const json& args) {
                const int index = board.findFootprint(text(args, "reference"));
                if (index < 0) throw ToolError("There is no footprint '" + text(args, "reference") + "'");
                const int group = board.groupWithin(board.footprints[static_cast<std::size_t>(index)].group, args.value("inside", 0));
                if (group == 0) throw ToolError("'" + text(args, "reference") + "' is in no group; footprint_group makes one");
                const int moved = board.moveGroup(group, {fromMm(number(args, "dx", 0)), fromMm(number(args, "dy", 0))});
                refillGroupZones(group);
                return json{{"group", group}, {"moved", moved}};
            }});

        add("group_rotate", {"Turn a group a quarter counter-clockwise as one block around one of its footprints: the others go round "
                             "it, and the tracks and vias of the group with them. Refused when a footprint of the group is locked.",
            {{"inside", integer("Number of an open group (as Enter Group in the window): the group just inside it is meant, not the outermost one. Default 0 = the outermost group.")}, {"reference", str("Reference of the footprint of the group to turn around")}},
            {"reference"}, true, [this](const json& args) {
                const int index = board.findFootprint(text(args, "reference"));
                if (index < 0) throw ToolError("There is no footprint '" + text(args, "reference") + "'");
                const int group = board.groupWithin(board.footprints[static_cast<std::size_t>(index)].group, args.value("inside", 0));
                if (group == 0) throw ToolError("'" + text(args, "reference") + "' is in no group; footprint_group makes one");
                const int turned = board.rotateGroup(group, board.footprints[static_cast<std::size_t>(index)].position);
                if (turned == 0) throw ToolError("A footprint of the group is locked; the group is not turned");
                refillGroupZones(group);
                return json{{"group", group}, {"turned", turned}};
            }});

        add("group_flip", {"Put a group on the other side of the board as one block, mirrored left to right about one of its footprints: "
                           "the tracks of the group go to the mirrored layer and its vias follow. Refused when a footprint of the group is locked.",
            {{"inside", integer("Number of an open group (as Enter Group in the window): the group just inside it is meant, not the outermost one. Default 0 = the outermost group.")}, {"reference", str("Reference of the footprint of the group to mirror about")}},
            {"reference"}, true, [this](const json& args) {
                const int index = board.findFootprint(text(args, "reference"));
                if (index < 0) throw ToolError("There is no footprint '" + text(args, "reference") + "'");
                const int group = board.groupWithin(board.footprints[static_cast<std::size_t>(index)].group, args.value("inside", 0));
                if (group == 0) throw ToolError("'" + text(args, "reference") + "' is in no group; footprint_group makes one");
                const int flipped = board.flipGroup(group, board.footprints[static_cast<std::size_t>(index)].position);
                if (flipped == 0) throw ToolError("A footprint of the group is locked; the group is not flipped");
                refillGroupZones(group);
                return json{{"group", group}, {"flipped", flipped}};
            }});

        add("group_add_route", {"Put a route by hand into a group of footprints, so it is moved, turned and flipped with it: the "
                                "track of the net nearest to the point (within 1 mm) and the tracks and vias it goes on through, up to "
                                "pads and branches. With remove=true the route is taken out of its group instead (reference not needed).",
            {{"inside", integer("Number of an open group (as Enter Group in the window): the group just inside it is meant, not the outermost one. Default 0 = the outermost group.")}, {"reference", str("Reference of a footprint of the group")}, {"net", str("Name of the net of the track")},
             {"x", num("X of a point on the track, in mm")}, {"y", num("Y of a point on the track, in mm")},
             {"single", boolean("Only that one track, not the whole route. Default false.")},
             {"remove", boolean("Take the route out of its group. Default false.")}},
            {"net", "x", "y"}, true, [this](const json& args) {
                const int net = netOf(text(args, "net"));
                const Vec2 at = {number(args, "x") * 1e6, number(args, "y") * 1e6};
                int track = -1;
                double nearest = 1e6;  // 1 mm
                for (std::size_t i = 0; i < board.tracks.size(); ++i) {
                    const Track& candidate = board.tracks[i];
                    if (candidate.net != net || candidate.teardrop) continue;
                    const double gap = pointSegmentDistance(at, toVec(candidate.a), toVec(candidate.b));
                    if (gap <= nearest) nearest = gap, track = static_cast<int>(i);
                }
                if (track < 0) throw ToolError("No track of '" + text(args, "net") + "' within 1 mm of the point");
                int group = 0;
                if (!args.value("remove", false)) {
                    const int index = board.findFootprint(text(args, "reference"));
                    if (index < 0) throw ToolError("There is no footprint '" + text(args, "reference") + "'");
                    group = board.groupWithin(board.footprints[static_cast<std::size_t>(index)].group, args.value("inside", 0));
                    if (group == 0) throw ToolError("'" + text(args, "reference") + "' is in no group; footprint_group makes one");
                }
                Board::Route route;
                if (args.value("single", false)) route.tracks = {static_cast<std::size_t>(track)};
                else route = board.routeOf(static_cast<std::size_t>(track));
                const int changed = board.setCopperGroup(route.tracks, route.vias, group);
                return json{{"group", group}, {"tracks", route.tracks.size()}, {"vias", route.vias.size()}, {"changed", changed}};
            }});

        add("group_add_area", {"Put an area into a group of footprints, so it is moved, turned and flipped with it: poured copper (by its "
                               "index in board_info's zones), a keepout or an area with rules of its own (by index). With remove=true it "
                               "is taken out of its group instead (reference not needed).",
            {{"inside", integer("Number of an open group (as Enter Group in the window): the group just inside it is meant, not the outermost one. Default 0 = the outermost group.")}, {"reference", str("Reference of a footprint of the group")},
             {"kind", {{"type", "string"}, {"enum", {"zone", "keepout", "rule_area"}}, {"description", "What kind of area"}}},
             {"index", {{"type", "integer"}, {"description", "Its index among the areas of that kind, from 0"}}},
             {"remove", boolean("Take it out of its group. Default false.")}},
            {"kind", "index"}, true, [this](const json& args) {
                const std::string kind = text(args, "kind");
                const int index = args.value("index", -1);
                int group = 0;
                if (!args.value("remove", false)) {
                    const int part = board.findFootprint(text(args, "reference"));
                    if (part < 0) throw ToolError("There is no footprint '" + text(args, "reference") + "'");
                    group = board.groupWithin(board.footprints[static_cast<std::size_t>(part)].group, args.value("inside", 0));
                    if (group == 0) throw ToolError("'" + text(args, "reference") + "' is in no group; footprint_group makes one");
                }
                const auto take = [&](auto& list) {
                    if (index < 0 || index >= static_cast<int>(list.size())) throw ToolError("There is no " + kind + " " + std::to_string(index));
                    list[static_cast<std::size_t>(index)].group = group;
                };
                if (kind == "zone") {
                    if (index >= 0 && index < static_cast<int>(board.zones.size()) && board.zones[static_cast<std::size_t>(index)].outline.empty())
                        throw ToolError("Poured copper over the whole board cannot follow a group");
                    take(board.zones);
                } else if (kind == "keepout") {
                    take(board.keepouts);
                } else if (kind == "rule_area") {
                    take(board.ruleAreas);
                } else {
                    throw ParamError("'kind' is zone, keepout or rule_area");
                }
                return json{{"group", group}, {"kind", kind}, {"index", index}};
            }});

        add("footprint_remove", {"Remove a footprint from the board.",
            {{"reference", str("Reference of the footprint")}}, {"reference"}, true, [this](const json& args) {
                const std::string reference = text(args, "reference");
                footprintOf(reference);
                board.footprints.erase(board.footprints.begin() + board.findFootprint(reference));
                return json{{"removed", reference}};
            }});

        add("footprint_list", {"Every footprint on the board with its position and its pads: board "
                               "position, layer and net of each pad.",
            json::object(), {}, false, [this](const json&) {
                json result = json::array();
                for (const Footprint& footprint : board.footprints) {
                    result.push_back(footprintJson(footprint));
                }
                return json{{"footprints", result}};
            }});

        add("net_connect", {"Put pads on a net. The net is made when it does not exist yet. A pad is "
                            "written as reference.pad, for example U1.3.",
            {{"net", str("Name of the net, for example GND")},
             {"pads", strings("Pads to put on the net, for example [\"R1.1\", \"U1.3\"]")},
             {"track_width", num("Track width for this net in mm, when it differs from the rule")}},
            {"net", "pads"}, true, [this](const json& args) {
                const std::string name = text(args, "net");
                if (name.empty()) {
                    throw ParamError("'net' must not be empty");
                }
                if (!args["pads"].is_array()) {
                    throw ParamError("'pads' must be a list of texts such as \"R1.1\"");
                }
                // Look everything up before changing anything.
                std::vector<Pad*> pads;
                for (const json& entry : args["pads"]) {
                    if (!entry.is_string()) {
                        throw ParamError("'pads' must be a list of texts such as \"R1.1\"");
                    }
                    const std::string full = entry.get<std::string>();
                    const std::size_t dot = full.rfind('.');
                    if (dot == std::string::npos) {
                        throw ToolError("'" + full + "' is not a pad. Write reference.pad, for example R1.1");
                    }
                    Footprint& footprint = footprintOf(full.substr(0, dot));
                    bool found = false;
                    for (Pad& pad : footprint.pads) {
                        if (pad.name == full.substr(dot + 1)) {
                            pads.push_back(&pad);
                            found = true;
                        }
                    }
                    if (!found) {
                        throw ToolError("Footprint " + footprint.reference + " has no pad '" + full.substr(dot + 1) + "'");
                    }
                }
                const int net = board.addNet(name);
                if (args.contains("track_width")) {
                    board.nets[net].trackWidth = length(args, "track_width");
                }
                for (Pad* pad : pads) {
                    pad->net = net;
                }
                return json{{"net", name}, {"pads", pads.size()}};
            }});

        add("track_add", {"Draw a track by hand through the given points. The autorouter keeps it.",
            {{"net", str("Name of the net")}, {"layer", str("Copper layer, for example F.Cu or B.Cu")},
             {"points", {{"type", "array"}, {"description", "Points [x, y] in mm, at least two"},
                         {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
             {"width", num("Width in mm. Default: the width of the net; for a net whose class asks for an impedance, the width that has it on this layer.")},
             {"locked", boolean("Lock it: it stays when the board is unrouted. Default false.")},
             {"arc_middle", {{"type", "array"}, {"items", {{"type", "number"}}},
                             {"description", "With exactly two points: the track is an arc from the first to the second whose middle is "
                                             "this point [x, y] in mm (as KiCad's mid); it is written to the Gerber as one circular stroke."}}},
             {"shove", boolean("Push tracks of other nets that are in the way aside, as KiCad's router does; vias of other nets "
                               "step aside with the tracks that end on them. Without it a track is laid where it is told even "
                               "when it breaks the rules. Refused when they cannot be pushed.")}},
            {"net", "layer", "points"}, true, [this](const json& args) {
                const int net = netOf(text(args, "net"));
                const int layer = layerOf(text(args, "layer"));
                const Coord width = args.contains("width") ? length(args, "width") : board.trackWidthOn(net, layer);
                const json& points = args["points"];
                if (!points.is_array() || points.size() < 2) {
                    throw ParamError("'points' must hold at least two points");
                }
                std::vector<Point> path;
                for (const json& p : points) {
                    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) {
                        throw ParamError("Every point must be [x, y]");
                    }
                    path.push_back({fromMm(p[0].get<double>()), fromMm(p[1].get<double>())});
                }
                if (args.contains("arc_middle")) {
                    const json& m = args["arc_middle"];
                    if (path.size() != 2) throw ParamError("An arc ('arc_middle') goes between exactly two points");
                    if (!m.is_array() || m.size() != 2 || !m[0].is_number() || !m[1].is_number()) throw ParamError("'arc_middle' must be [x, y]");
                    Track arc{net, layer, path[0], path[1], width};
                    arc.bow = arcBow(path[0], path[1], {fromMm(m[0].get<double>()), fromMm(m[1].get<double>())});
                    if (arc.bow == 0 || path[0] == path[1]) throw ParamError("The middle of the arc lies on the line between its ends: lay a straight track");
                    arc.locked = args.value("locked", false);
                    board.tracks.push_back(arc);
                    return json{{"tracks_added", 1}, {"tracks_pushed", 0}, {"length", toMm(trackLength(arc))}};
                }
                int pushed = 0;
                if (args.value("shove", false)) {
                    // Each piece in turn, on the board as the pieces before it left it.
                    Board trial = board;
                    for (std::size_t i = 1; i < path.size(); ++i) {
                        if (route::trackIsClear(trial, net, layer, path[i - 1], path[i], width)) {
                            trial.tracks.push_back({net, layer, path[i - 1], path[i], width});
                            continue;
                        }
                        const route::Shove moved = route::shoveTracks(trial, net, layer, path[i - 1], path[i], width);
                        if (!moved.ok) throw ToolError("The tracks in the way of the piece " + std::to_string(i) + " cannot be pushed aside");
                        trial.tracks = moved.tracks;
                        trial.vias = moved.vias;
                        trial.tracks.push_back({net, layer, path[i - 1], path[i], width});
                        pushed += moved.moved;
                    }
                    trial.tracks.erase(trial.tracks.end() - static_cast<std::ptrdiff_t>(path.size() - 1), trial.tracks.end());
                    board.tracks = trial.tracks;
                    board.vias = trial.vias;
                }
                // Without a width of its own a track is as wide as the net is on the layer, and inside an area
                // with a track width of its own as wide as that.
                const std::size_t before = board.tracks.size();
                for (std::size_t i = 1; i < path.size(); ++i) {
                    if (args.contains("width")) {
                        board.tracks.push_back({net, layer, path[i - 1], path[i], width, false, args.value("locked", false)});
                    } else {
                        layTrack(board, net, layer, path[i - 1], path[i]);
                    }
                }
                for (std::size_t i = before; i < board.tracks.size(); ++i) board.tracks[i].locked = args.value("locked", false);
                return json{{"tracks_added", board.tracks.size() - before}, {"tracks_pushed", pushed}};
            }});

        add("net_lengths", {"How long the tracks of each net are, and the differential pairs found by the names of the nets "
                            "(X_P / X_N, X+ / X-, XDP / XDM) with the difference in length of their two halves.",
            json::object(), {}, false, [this](const json&) {
                json nets = json::array();
                for (std::size_t net = 1; net < board.nets.size(); ++net) {
                    const double length = netLength(board, static_cast<int>(net));
                    if (length > 0) nets.push_back({{"net", board.nets[net].name}, {"length", toMm(length)}});
                }
                json pairs = json::array();
                for (const DiffPair& pair : findDiffPairs(board)) {
                    const double plus = netLength(board, pair.positive), minus = netLength(board, pair.negative);
                    pairs.push_back({{"name", pair.name}, {"positive", board.nets[pair.positive].name}, {"negative", board.nets[pair.negative].name},
                                     {"positive_length", toMm(plus)}, {"negative_length", toMm(minus)}, {"skew", toMm(std::abs(plus - minus))},
                                     {"allowed_skew", toMm(board.rules.diffPairSkew)}});
                    if (board.rules.diffPairGap > 0) {
                        const DiffPairCoupling coupling = diffPairCoupling(board, pair, board.rules.diffPairGap);
                        pairs.back()["side_by_side"] = toMm(coupling.coupled);
                        pairs.back()["gap_off_along"] = toMm(coupling.off);
                    }
                }
                return json{{"nets", nets}, {"differential_pairs", pairs}};
            }});

        add("track_tune_length", {"Make a net longer by folding one of its tracks into a meander, so that its tracks add up to the "
                                  "target length: for matching the two halves of a differential pair or a group of signals. "
                                  "The track is named by a point on it. The bumps keep the rules of the board.",
            {{"net", str("Name of the net")}, {"x", num("X of a point on the track to fold, in mm")}, {"y", num("Y of that point, in mm")},
             {"target", num("Length the net should have, in mm")},
             {"amplitude", num("Greatest height of a bump in mm. Default 1.5.")},
             {"spacing", num("Width of a bump and the room between two, in mm. Default: three track widths.")},
             {"corners", {{"type", "string"}, {"enum", {"square", "45", "round"}}, {"description", "Corners of the bumps: round (arcs, a bump turns in half a circle), cut at 45 degrees, or square. Default round."}}},
             {"pair", boolean("Fold the track together with the track of the other net of its differential pair beside it, so the two stay "
                              "side by side; 'target' is then the length of the pair, the mean of its two nets. Default false.")},
             {"here", boolean("Lay the bumps around the point given instead of in the middle of the track. Default false.")},
             {"push", boolean("When there is no room, push tracks and vias of other nets aside. Default false.")}},
            {"net", "x", "y", "target"}, true, [this](const json& args) {
                const int net = netOf(text(args, "net"));
                const Vec2 at = {number(args, "x") * 1e6, number(args, "y") * 1e6};
                int best = -1;
                double nearest = 1e300;
                for (std::size_t i = 0; i < board.tracks.size(); ++i) {
                    if (board.tracks[i].net != net || board.tracks[i].teardrop) continue;
                    const double away = trackDistance(at, board.tracks[i]);
                    if (away < nearest) nearest = away, best = static_cast<int>(i);
                }
                if (best < 0 || nearest > static_cast<double>(board.tracks[static_cast<std::size_t>(best)].width) + 200'000) {
                    throw ToolError("There is no track of the net " + text(args, "net") + " at that point");
                }
                const Coord amplitude = args.contains("amplitude") ? length(args, "amplitude") : fromMm(1.5);
                const Coord spacing = args.contains("spacing") ? length(args, "spacing") : 0;
                const bool pair = args.value("pair", false), here = args.value("here", false), push = args.value("push", false);
                const route::Corners corners = cornersOf(text(args, "corners", "round"));
                double around = -1;
                if (here) {
                    const Track& track = board.tracks[static_cast<std::size_t>(best)];
                    const double dx = static_cast<double>(track.b.x - track.a.x), dy = static_cast<double>(track.b.y - track.a.y), all = std::hypot(dx, dy);
                    if (all > 0) around = std::clamp(((at.x - static_cast<double>(track.a.x)) * dx + (at.y - static_cast<double>(track.a.y)) * dy) / all, 0.0, all);
                }
                const Coord target = length(args, "target");
                const route::TuneResult result = pair && !here && !push ? route::tunePairLength(board, best, target, amplitude, spacing, corners)
                                                 : pair                 ? route::tunePairLengthAt(board, best, target, amplitude, spacing, corners, 0, around, push)
                                                                        : route::tuneLengthAt(board, best, target, amplitude, spacing, corners, 0, around, push);
                if (!result.done) {
                    throw ToolError("The track was not changed: " + result.reason);
                }
                json tuned = {{"length", result.lengthMm}, {"bumps", result.bumps}};
                if (result.pushed > 0) tuned["pushed"] = result.pushed;
                return tuned;
            }});

        add("nets_match_length", {"Bring a group of nets to one length: every net shorter than the longest of them (or than 'target') "
                                  "gets a meander on its longest straight track that has room. For a bus of data lines, the lanes "
                                  "of a memory, a clock and its data. Route the nets first; see net_lengths for what they are now.",
            {{"nets", strings("Names of the nets of the group, two at least")},
             {"group", str("Instead of 'nets': the name of a length group kept with the board (length_group_set); its nets, target and tolerance are taken")},
             {"target", num("Length all should have, in mm. Default: the longest of them.")},
             {"tolerance", num("Nets this near to the length are left alone, in mm. Default 0.1.")},
             {"amplitude", num("Greatest height of a bump in mm. Default 1.5.")},
             {"corners", {{"type", "string"}, {"enum", {"square", "45", "round"}}, {"description", "Corners of the bumps. Default round."}}}},
            {}, true, [this](const json& args) {
                std::vector<int> nets;
                Coord groupTolerance = fromMm(0.1), groupTarget = 0;
                if (args.contains("group")) {
                    const int index = board.findLengthGroup(text(args, "group"));
                    if (index < 0) throw ToolError("There is no length group '" + text(args, "group") + "'. length_group_list lists them.");
                    const Board::LengthGroup& group = board.lengthGroups[static_cast<std::size_t>(index)];
                    nets = lengthGroupNets(board, group);
                    groupTolerance = group.tolerance;
                    groupTarget = group.target;
                } else if (args.contains("nets")) {
                    for (const std::string& name : args["nets"].get<std::vector<std::string>>()) nets.push_back(netOf(name));
                } else {
                    throw ToolError("Give 'nets' or the name of a 'group'");
                }
                if (nets.size() < 2 && !args.contains("target") && groupTarget <= 0) throw ToolError("Name two nets at least, or give 'target'");
                const route::MatchResult matched = route::matchLengths(board, nets, args.contains("tolerance") ? length(args, "tolerance") : groupTolerance,
                                                                       args.contains("target") ? length(args, "target") : groupTarget,
                                                                       args.contains("amplitude") ? length(args, "amplitude") : fromMm(1.5),
                                                                       cornersOf(text(args, "corners", "round")));
                json list = json::array();
                for (const route::MatchResult::Net& net : matched.nets) {
                    json entry = {{"net", board.nets[static_cast<std::size_t>(net.net)].name}, {"before", net.beforeMm}, {"length", net.lengthMm}, {"bumps", net.bumps}};
                    if (!net.done) entry["failed"] = net.reason;
                    list.push_back(entry);
                }
                return json{{"target", matched.targetMm}, {"tuned", matched.tuned}, {"failed", matched.failed}, {"nets", list}};
            }});

        add("length_group_set", {"Keep a group of nets that are to have one length with the board: the rule check reports a routed net of "
                                 "it that is off (length_group) and nets_match_length tunes it by its name. A group of the same name is "
                                 "replaced; empty 'nets' removes it.",
            {{"name", str("Name of the group, for example DDR_DATA")},
             {"nets", strings("Names of its nets; a pattern such as DATA* takes every net that fits")},
             {"tolerance", num("How far from the length a net may be, in mm. Default 0.1.")},
             {"target", num("The length all should have, in mm. Default 0: that of the longest routed net of the group.")}},
            {"name"}, true, [this](const json& args) {
                const std::string name = text(args, "name");
                if (name.empty()) throw ToolError("'name' must not be empty");
                const int index = board.findLengthGroup(name);
                std::vector<std::string> nets;
                if (args.contains("nets")) {
                    for (const std::string& net : args["nets"].get<std::vector<std::string>>()) {
                        if (!net.empty()) nets.push_back(net);
                    }
                }
                if (nets.empty()) {
                    if (index < 0) throw ToolError("There is no length group '" + name + "' to remove; give 'nets' to make one");
                    board.lengthGroups.erase(board.lengthGroups.begin() + index);
                    return json{{"groups", board.lengthGroups.size()}};
                }
                Board::LengthGroup group;
                group.name = name;
                group.nets = nets;
                group.tolerance = args.contains("tolerance") ? length(args, "tolerance") : fromMm(0.1);
                group.target = args.contains("target") ? length(args, "target") : 0;
                if (lengthGroupNets(board, group).empty()) throw ToolError("No net of the board fits " + json(nets).dump());
                if (index >= 0) board.lengthGroups[static_cast<std::size_t>(index)] = group;
                else board.lengthGroups.push_back(group);
                return json{{"groups", board.lengthGroups.size()}, {"nets", lengthGroupNets(board, group).size()}};
            }});

        add("length_group_list", {"The length groups of the board with what their nets measure now.", json::object(), {}, false, [this](const json&) {
            json groups = json::array();
            for (const Board::LengthGroup& group : board.lengthGroups) {
                const LengthGroupState state = lengthGroupState(board, group);
                json nets = json::array();
                for (int net : lengthGroupNets(board, group)) {
                    json entry = {{"net", board.nets[static_cast<std::size_t>(net)].name}, {"length", 0.0}, {"routed", false}};
                    for (const LengthGroupState::Net& routed : state.nets) {
                        if (routed.net == net) entry = {{"net", board.nets[static_cast<std::size_t>(net)].name}, {"length", toMm(routed.length)}, {"routed", true}, {"fits", routed.fits}};
                    }
                    nets.push_back(entry);
                }
                groups.push_back({{"name", group.name}, {"patterns", group.nets}, {"tolerance", toMm(group.tolerance)}, {"target", toMm(group.target)},
                                  {"held_to", toMm(state.reference)}, {"off", state.off}, {"nets", nets}});
            }
            return json{{"groups", groups}};
        }});

        add("diff_pair_route", {"Lay both tracks of a differential pair in one stroke along the line between them: the two run "
                                "side by side, the gap of the rules between their edges, and turn together at every corner of "
                                "the line. The pair is named as net_lengths names it (USB for USB_DP and USB_DM). The ends are "
                                "left straight across the line; join them to the pads with track_add. Nothing is checked "
                                "against other copper: run drc_check afterwards.",
            {{"pair", str("Name of the pair, as in net_lengths")}, {"layer", str("Copper layer, for example F.Cu")},
             {"points", {{"type", "array"}, {"description", "Points [x, y] in mm of the line between the two tracks, at least two"},
                         {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
             {"gap", num("Gap between the edges of the two tracks in mm. Default: the gap that gives the differential impedance the class of the pair asks for on this layer; else the pair gap of the rules; else the clearance between the two nets.")},
             {"width", num("Width of each track in mm. Default: the width of the positive net.")},
             {"positive", {{"type", "string"}, {"enum", {"left", "right"}}, {"description", "The side of the positive net, seen along the line. Default left."}}}},
            {"pair", "layer", "points"}, true, [this](const json& args) {
                const std::string name = text(args, "pair");
                const std::vector<DiffPair> pairs = findDiffPairs(board);
                const auto pair = std::find_if(pairs.begin(), pairs.end(), [&](const DiffPair& known) { return known.name == name; });
                if (pair == pairs.end()) throw ToolError("There is no differential pair named '" + name + "'. net_lengths lists the pairs.");
                const int layer = layerOf(text(args, "layer"));
                const json& points = args["points"];
                if (!points.is_array() || points.size() < 2) throw ParamError("'points' must hold at least two points");
                std::vector<Point> centre;
                for (const json& p : points) {
                    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) throw ParamError("Every point must be [x, y]");
                    centre.push_back({fromMm(p[0].get<double>()), fromMm(p[1].get<double>())});
                }
                const Coord width = args.contains("width") ? length(args, "width") : board.trackWidthOn(pair->positive, layer);
                const Coord gap = args.contains("gap") ? length(args, "gap") : pairGapOn(board, pair->positive, pair->negative, layer, width);
                const std::string side = args.value("positive", std::string("left"));
                if (side != "left" && side != "right") throw ToolError("'positive' is left or right");
                const double before[2] = {netLength(board, pair->positive), netLength(board, pair->negative)};
                int added = 0;
                try {
                    added = routePairAlong(board, *pair, centre, layer, gap, width, side == "left");
                } catch (const std::invalid_argument& error) {
                    throw ToolError(std::string("The pair cannot be laid along this line: ") + error.what());
                }
                // The outer track of every corner is the longer one; what that adds up to is told, to be made up for by tuning.
                const double plus = netLength(board, pair->positive) - before[0], minus = netLength(board, pair->negative) - before[1];
                json result = {{"tracks_added", added}, {"gap", toMm(gap)}, {"width", toMm(width)},
                               {"positive_length", round3(plus / 1e6)}, {"negative_length", round3(minus / 1e6)}, {"skew", round3(std::abs(plus - minus) / 1e6)}};
                if (gap < board.clearanceBetween(pair->positive, pair->negative)) {
                    result["note"] = "The gap is under the clearance between the two nets (" + std::to_string(toMm(board.clearanceBetween(pair->positive, pair->negative))) +
                                     " mm): the rule check will report it. Give the pair a class of nets with a smaller clearance.";
                }
                return result;
            }});

        add("track_drag", {"Drag a laid track across itself, as KiCad's drag does: the piece moves sideways, the tracks it "
                           "meets slide along their own lines, and where it ends on a pad, a via or a branch a 45 degree piece "
                           "joins it. Only the part of the move across the track counts. With shove (default) tracks and vias "
                           "of other nets in the way are pushed aside; refused when the rules cannot be kept.",
            {{"net", str("Name of the net of the track")}, {"x", num("X of a point on the track, in mm")}, {"y", num("Y of that point, in mm")},
             {"dx", num("Move in x, mm")}, {"dy", num("Move in y, mm")},
             {"shove", boolean("Push what is in the way aside. Default true.")}},
            {"net", "x", "y", "dx", "dy"}, true, [this](const json& args) {
                const int net = netOf(text(args, "net"));
                const Vec2 at = {number(args, "x") * 1e6, number(args, "y") * 1e6};
                int track = -1;
                double nearest = 1e300;
                for (std::size_t i = 0; i < board.tracks.size(); ++i) {
                    if (board.tracks[i].net != net || board.tracks[i].teardrop) continue;
                    const double away = trackDistance(at, board.tracks[i]);
                    if (away < nearest) nearest = away, track = static_cast<int>(i);
                }
                if (track < 0 || nearest > static_cast<double>(board.tracks[static_cast<std::size_t>(track)].width) + 200'000) {
                    throw ToolError("There is no track of the net " + text(args, "net") + " at that point");
                }
                const route::Drag drag = route::dragTrack(board, track, {fromMm(number(args, "dx")), fromMm(number(args, "dy"))}, args.value("shove", true));
                if (!drag.ok) throw ToolError("The track cannot be dragged there: it is locked, too short for the bends, or the rules cannot be kept");
                board.tracks = drag.tracks;
                board.vias = drag.vias;
                if (!board.zones.empty()) fillZones(board);
                const Track& moved = board.tracks.back();
                return json{{"from", mmPoint(moved.a)}, {"to", mmPoint(moved.b)}, {"pushed", drag.moved}};
            }});

        add("track_corner_drag", {"Drag a corner of a laid track to a new place, as KiCad's corner drag does: the two tracks "
                                  "that meet there follow it from their far ends, each laid along the eight directions. Only a "
                                  "corner of exactly two tracks of one net and width, with no via or pad on it. With shove "
                                  "(default) tracks and vias of other nets in the way are pushed aside; refused when the rules cannot be kept.",
            {{"net", str("Name of the net of the track")}, {"x", num("X of the corner, in mm")}, {"y", num("Y of the corner, in mm")},
             {"to_x", num("New x of the corner, mm")}, {"to_y", num("New y of the corner, mm")},
             {"shove", boolean("Push what is in the way aside. Default true.")}},
            {"net", "x", "y", "to_x", "to_y"}, true, [this](const json& args) {
                const int net = netOf(text(args, "net"));
                const Vec2 at = {number(args, "x") * 1e6, number(args, "y") * 1e6};
                int track = -1;
                bool atB = false;
                double nearest = 1e300;
                for (std::size_t i = 0; i < board.tracks.size(); ++i) {
                    const Track& t = board.tracks[i];
                    if (t.net != net || t.teardrop) continue;
                    for (const bool b : {false, true}) {
                        const Vec2 end = toVec(b ? t.b : t.a);
                        const double away = std::hypot(end.x - at.x, end.y - at.y);
                        if (away < nearest) nearest = away, track = static_cast<int>(i), atB = b;
                    }
                }
                if (track < 0 || nearest > 200'000) throw ToolError("There is no corner of a track of the net " + text(args, "net") + " at that point");
                const route::Drag drag = route::dragCorner(board, track, atB, {fromMm(number(args, "to_x")), fromMm(number(args, "to_y"))}, args.value("shove", true));
                if (!drag.ok) {
                    throw ToolError("The corner cannot be dragged there: it is no corner of two tracks (a via, a pad or a branch is on it), "
                                    "a track is locked, or the rules cannot be kept");
                }
                board.tracks = drag.tracks;
                board.vias = drag.vias;
                if (!board.zones.empty()) fillZones(board);
                return json{{"pushed", drag.moved}, {"tracks", board.tracks.size()}};
            }});

        add("fanout", {"Fan a part out: each pad with a net gets a short track and a via, so its net can go on on another "
                       "layer. A ball grid (BGA) gets a via between four balls towards the corner of its quarter (dog bone); "
                       "the outer ring is left to escape on its own layer unless outer_rings is 0. Pads along the sides "
                       "(QFN, QFP) get a track straight out and a via beyond the pad, staggered in two rows. via_in_pad puts the via "
                       "into the pad itself (fine BGAs where nothing fits between the balls; the maker must fill and cap such vias), "
                       "micro_vias makes them laser vias to the next layer (boards of more than two layers whose rules give micro vias), "
                       "thermal_vias puts a grid of vias into the pad under the body. Nothing is laid "
                       "that breaks the rules; what got nothing is counted as skipped.",
            {{"reference", str("Reference of the part, for example U1")},
             {"outer_rings", {{"type", "integer"}, {"description", "BGA: outer rings of balls left without vias. Default 1."}}},
             {"via_diameter", num("Via diameter in mm. Default: the rules.")},
             {"via_drill", num("Via drill in mm. Default: the rules.")},
             {"via_in_pad", boolean("The via in the middle of each pad, without a track. Default false.")},
             {"micro_vias", boolean("Micro vias from the pad's layer to the next one. Default false.")},
             {"thermal_vias", boolean("A grid of vias in the pad under the body. Default false.")},
             {"thermal_pitch", num("Pitch of the thermal vias in mm. Default 1.0.")}},
            {"reference"}, true, [this](const json& args) {
                const std::string reference = text(args, "reference");
                const int index = board.findFootprint(reference);
                if (index < 0) throw ToolError("There is no part " + reference);
                route::FanoutOptions options;
                options.outerRings = args.value("outer_rings", 1);
                if (args.contains("via_diameter")) options.viaDiameter = length(args, "via_diameter");
                if (args.contains("via_drill")) options.viaDrill = length(args, "via_drill");
                options.viaInPad = args.value("via_in_pad", false);
                options.microVias = args.value("micro_vias", false);
                options.thermalVias = args.value("thermal_vias", false);
                if (args.contains("thermal_pitch")) options.thermalPitch = length(args, "thermal_pitch");
                const route::FanoutResult done = route::fanout(board, index, options);
                if (done.kind.empty()) throw ToolError("The part was not fanned out: " + (done.notes.empty() ? std::string() : done.notes.front()));
                return json{{"kind", done.kind}, {"vias_added", done.vias}, {"tracks_added", done.tracks}, {"skipped", done.skipped},
                            {"thermal_vias", done.thermalVias}, {"notes", done.notes}};
            }});

        add("diff_pair_autoroute", {"Route a differential pair from its pads by itself: both tracks side by side at the gap of the rules, "
                                    "around everything in their way, down to another layer and back through two vias side by side "
                                    "where that is the way, and both nets made equally long with small bumps on the shorter one. A net "
                                    "with more than two pads is joined between its two pads furthest apart. Nothing is laid when the rules cannot be kept; the reason "
                                    "is returned.",
            {{"pair", str("Name of the pair, as in net_lengths (USB for USB_DP and USB_DM)")},
             {"gap", num("Gap between the edges of the two tracks in mm. Default: what the class of the pair asks for.")},
             {"width", num("Width of each track in mm. Default: the width of the positive net.")},
             {"vias", boolean("May change the layer. Default true.")},
             {"match", boolean("Even out the lengths of the two nets. Default true.")}},
            {"pair"}, true, [this](const json& args) {
                const std::string name = text(args, "pair");
                const std::vector<DiffPair> pairs = findDiffPairs(board);
                const auto pair = std::find_if(pairs.begin(), pairs.end(), [&](const DiffPair& known) { return known.name == name; });
                if (pair == pairs.end()) throw ToolError("There is no differential pair named '" + name + "'. net_lengths lists the pairs.");
                route::PairRouteOptions options;
                if (args.contains("gap")) options.gap = length(args, "gap");
                if (args.contains("width")) options.width = length(args, "width");
                options.vias = args.value("vias", true);
                options.match = args.value("match", true);
                const route::PairRouteResult done = route::routeDiffPair(board, *pair, options);
                if (!done.done) throw ToolError("The pair was not routed: " + done.reason);
                json out = {{"tracks_added", done.tracks}, {"vias_added", done.vias}, {"positive_length", round3(done.positiveMm)},
                            {"negative_length", round3(done.negativeMm)}, {"skew", round3(done.skewMm)}, {"bumps", done.bumps}};
                if (!done.note.empty()) out["note"] = done.note;
                return out;
            }});

        add("via_add", {"Place a via by hand. It joins all copper layers, or with from_layer and to_layer only those "
                        "between the two: from an outer layer to an inner one it is a blind via, between inner layers a buried "
                        "one. Such vias are drilled apart (a drill file for each pair of layers) and cost more to make; the "
                        "autorouter makes only vias through the whole board.",
            {{"net", str("Name of the net")}, {"x", num("X in mm")}, {"y", num("Y in mm")},
             {"from_layer", str("First copper layer it joins, for example F.Cu. With to_layer; leave both out for a via through the board.")},
             {"to_layer", str("Last copper layer it joins, for example In1.Cu")},
             {"locked", boolean("Lock it: it stays when the board is unrouted. Default false.")}},
            {"net", "x", "y"}, true, [this](const json& args) {
                const int net = netOf(text(args, "net"));
                const Point at{fromMm(number(args, "x")), fromMm(number(args, "y"))};
                const auto [viaDiameter, viaDrill] = board.viaSizeAt(net, at);
                Via via{net, at, viaDiameter, viaDrill, args.value("locked", false)};
                if (args.contains("from_layer") != args.contains("to_layer")) throw ToolError("Give both from_layer and to_layer, or neither");
                if (args.contains("from_layer")) {
                    try {
                        setViaLayers(board, via, layerOf(text(args, "from_layer")), layerOf(text(args, "to_layer")));
                    } catch (const std::invalid_argument& error) {
                        throw ToolError(std::string("This via cannot be: ") + error.what());
                    }
                }
                sizeIfMicro(board, via);
                board.vias.push_back(via);
                if (!viaIsThrough(board, via)) {
                    return json{{"vias", board.vias.size()}, {"layers", {board.layerName(viaFirstLayer(board, via)), board.layerName(viaLastLayer(board, via))}}};
                }
                return json{{"vias", board.vias.size()}};
            }});

        // What zone_add and zone_set take of a pour, beyond its net and layer.
        const json zoneOptions = {
            {"outline", {{"type", "array"}, {"description", "Corners [x, y] in mm, at least three. Leave out for the whole board."},
                         {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
            {"whole_board", boolean("zone_set: the pour covers the whole board again (its outline goes).")},
            {"name", str("A name for the pour, as the window lists it")},
            {"min_width", num("Narrowest copper the pour may have, in mm. Default 0.25.")},
            {"pads", {{"type", "string"}, {"enum", {"solid", "thermal", "none"}},
                      {"description", "How the pour meets pads of its net: solid over them (default), thermal = four spokes across a gap, none = keeps away"}}},
            {"thermal_gap", num("Gap around a pad with thermal relief, in mm. Default 0.3.")},
            {"spoke_width", num("Width of a thermal spoke, in mm. Default 0.3.")},
            {"clearance", num("Clearance from copper of other nets in mm, at least; 0 = as the rules say (never less than they ask).")},
            {"priority", integer("Pours on one layer that overlap: the higher number is poured first and keeps its copper. Default 0.")},
            {"keep_islands", boolean("Keep pieces joined to nothing of the net (a logo, a shield). Default false.")},
            {"hatched", boolean("A grid of strokes instead of solid copper")},
            {"hatch_width", num("Width of the hatch strokes in mm. Default 0.5.")},
            {"hatch_gap", num("Openings between the hatch strokes in mm. Default 0.5.")},
            {"hatch_angle", num("Degrees the hatch grid is turned, e.g. 45. Default 0.")},
            {"edge_clearance", num("Clearance from the board edge and cutouts in mm, at least; 0 = as the rules say.")}};
        const auto setZone = [this](Zone& zone, const json& args) {
            if (args.contains("min_width")) zone.minWidth = length(args, "min_width");
            if (args.contains("pads")) {
                const std::string pads = text(args, "pads");
                if (pads != "solid" && pads != "thermal" && pads != "none") throw ParamError("'pads' must be solid, thermal or none");
                zone.padConnection = pads == "thermal" ? Zone::PadConnection::Thermal : pads == "none" ? Zone::PadConnection::None : Zone::PadConnection::Solid;
            }
            if (args.contains("thermal_gap")) zone.thermalGap = length(args, "thermal_gap");
            if (args.contains("spoke_width")) zone.spokeWidth = length(args, "spoke_width");
            if (args.contains("name")) zone.name = text(args, "name");
            if (args.contains("clearance")) zone.clearance = std::max<Coord>(0, fromMm(number(args, "clearance")));
            if (args.contains("priority")) {
                const double priority = number(args, "priority");
                if (priority < 0 || priority > 100 || priority != std::floor(priority)) throw ParamError("'priority' is a whole number from 0 to 100");
                zone.priority = static_cast<int>(priority);
            }
            if (args.contains("keep_islands")) zone.keepIslands = args["keep_islands"].get<bool>();
            if (args.contains("hatched")) zone.hatched = args["hatched"].get<bool>();
            if (args.contains("hatch_width")) zone.hatchWidth = std::max<Coord>(fromMm(0.05), length(args, "hatch_width"));
            if (args.contains("hatch_gap")) zone.hatchGap = std::max<Coord>(fromMm(0.05), length(args, "hatch_gap"));
            if (args.contains("hatch_angle")) zone.hatchAngle = std::fmod(number(args, "hatch_angle"), 360.0);
            if (args.contains("edge_clearance")) zone.edgeClearance = std::max<Coord>(0, fromMm(number(args, "edge_clearance")));
            if (args.value("whole_board", false)) zone.outline.clear();
            if (args.contains("outline")) {
                const json& points = args["outline"];
                if (!points.is_array() || points.size() < 3) throw ParamError("'outline' must hold at least three points");
                zone.outline.clear();
                for (const json& p : points) {
                    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) throw ParamError("Every point must be [x, y]");
                    zone.outline.push_back({fromMm(p[0].get<double>()), fromMm(p[1].get<double>())});
                }
            }
            if (zone.outline.empty() && board.outline.size() < 3) throw ToolError("The board has no outline, so the zone needs its own 'outline'");
        };
        json zoneAddArgs = {{"net", str("Name of the net. It is made when it does not exist yet.")}, {"layer", str("Copper layer, for example B.Cu")}};
        zoneAddArgs.update(zoneOptions);
        add("zone_add", {"Pour copper of one net over an area of one layer, for example GND over the whole "
                         "back. The copper keeps the clearance from everything else and is poured again "
                         "after every edit. autoroute joins the pads of the net to it with short tracks "
                         "and vias. A piece that touches no pad, track or via of the net is left out, so "
                         "a new zone may show as not filled until autoroute has run.",
            zoneAddArgs,
            {"net", "layer"}, true, [this, setZone](const json& args) {
                Zone zone;
                zone.layer = layerOf(text(args, "layer"));
                setZone(zone, args);
                const std::string name = text(args, "net");
                if (name.empty()) throw ParamError("'net' must not be empty");
                zone.net = board.addNet(name);
                board.zones.push_back(zone);
                fillZones(board);
                return summary()["zones"];
            }});

        json zoneSetArgs = {{"index", integer("Index of the zone, as board_info lists them")}, {"net", str("Another net (made when it does not exist)")},
                            {"layer", str("Another copper layer")}};
        zoneSetArgs.update(zoneOptions);
        add("zone_set", {"Change a zone of poured copper: any of its settings, its net, layer or outline. It is poured again.",
            zoneSetArgs, {"index"}, true, [this, setZone](const json& args) {
                const double index = number(args, "index");
                if (index < 0 || index >= static_cast<double>(board.zones.size()) || index != std::floor(index)) {
                    throw ToolError("There is no zone with that index. board_info lists the zones.");
                }
                Zone zone = board.zones[static_cast<std::size_t>(index)];
                if (args.contains("layer")) zone.layer = layerOf(text(args, "layer"));
                setZone(zone, args);
                if (args.contains("net")) {
                    const std::string name = text(args, "net");
                    if (name.empty()) throw ParamError("'net' must not be empty");
                    zone.net = board.addNet(name);
                }
                board.zones[static_cast<std::size_t>(index)] = zone;
                fillZones(board);
                return summary()["zones"];
            }});

        add("zone_remove", {"Remove a zone of poured copper, by its index in board_info.",
            {{"index", num("Index of the zone")}}, {"index"}, true, [this](const json& args) {
                const double index = number(args, "index");
                if (index < 0 || index >= static_cast<double>(board.zones.size()) || index != std::floor(index)) {
                    throw ToolError("There is no zone with that index. board_info lists the zones.");
                }
                board.zones.erase(board.zones.begin() + static_cast<std::ptrdiff_t>(index));
                return summary()["zones"];
            }});

        add("keepout_add", {"Mark an area where copper is not allowed: poured copper stays out, autoroute lays nothing there "
                            "and drc_check reports tracks and vias that are in it.",
            {{"outline", {{"type", "array"}, {"description", "Corners [x, y] in mm, at least three"},
                          {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
             {"layer", str("Copper layer, for example F.Cu. Leave out for every copper layer.")},
             {"copper", boolean("Copper is kept out: poured copper always, and tracks and vias unless allowed below. Default true.")},
             {"tracks", boolean("With copper: tracks are kept out too. Default true; false lets tracks through (an area for vias or pours only).")},
             {"vias", boolean("With copper: vias are kept out too. Default true.")},
             {"parts", boolean("Parts are kept out: on the side of an outer layer, on both sides when no layer is given. Default false.")}},
            {"outline"}, true, [this](const json& args) {
                Keepout keepout;
                keepout.copper = args.value("copper", true);
                keepout.parts = args.value("parts", false);
                keepout.tracks = args.value("tracks", true);
                keepout.vias = args.value("vias", true);
                if (!keepout.copper && !keepout.parts) {
                    throw ToolError("An area that keeps out neither copper nor parts does nothing");
                }
                if (args.contains("layer") && text(args, "layer") != "all") {
                    keepout.layer = layerOf(text(args, "layer"));
                }
                const json& points = args["outline"];
                if (!points.is_array() || points.size() < 3) {
                    throw ParamError("'outline' must hold at least three points");
                }
                for (const json& p : points) {
                    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) {
                        throw ParamError("Every point must be [x, y]");
                    }
                    keepout.outline.push_back({fromMm(p[0].get<double>()), fromMm(p[1].get<double>())});
                }
                board.keepouts.push_back(keepout);
                return summary()["keepouts"];
            }});

        add("drawing_add", {"Draw on the board itself, on a layer that is not copper: a text on the silkscreen, a line or a frame "
                            "on a user layer, a note for the factory. Not for copper: tracks and pours are copper.",
            {{"kind", {{"type", "string"}, {"enum", {"text", "line", "arc", "rect", "circle", "polygon"}}}},
             {"layer", str("F.SilkS, B.SilkS, F.Fab, Dwgs.User, Cmts.User, Eco1.User ... Default F.SilkS.")},
             {"xm", num("arc: X of a point the arc passes between its start (x1, y1) and its end (x2, y2)")}, {"ym", num("arc: Y of it")},
             {"text", str("text: what to write")}, {"size", num("text: height of the letters in mm, default 1.5")},
             {"rotation", num("text: degrees, counter-clockwise")},
             {"align", {{"type", "string"}, {"enum", {"left", "centre", "right"}}, {"description", "text: it begins at its place (left), stands around it (centre, the default) or ends there (right)"}}},
             {"valign", {{"type", "string"}, {"enum", {"bottom", "middle", "top"}}, {"description", "text: it stands on its place (bottom), around it (middle, the default) or hangs under it (top)"}}},
             {"mirrored", boolean("text: written mirrored on its own side, so that it reads right through the board")},
             {"font", str("text: a font drawn as outlines - Sans, Sans Bold (they come with ctrlEDA), a font of the system by name (Arial) or "
                          "a path of a .ttf file - filled with strokes of a fine pen. Left out: the strokes of a pen (osifont).")},
             {"x1", num("X of the text, of the start of a line, of one corner of a rect, of the middle of a circle")}, {"y1", num("Y of it")},
             {"x2", num("X of the end of a line or of the opposite corner")}, {"y2", num("Y of it")},
             {"radius", num("circle: its radius in mm")},
             {"points", {{"type", "array"}, {"description", "polygon: its corners [[x, y], ...]"}}},
             {"width", num("Width of the line in mm, default 0.15")}, {"filled", boolean("circle, polygon: filled")}},
            {"kind"}, true, [this](const json& args) {
                FootprintGraphic drawing;
                const std::string kind = text(args, "kind");
                if (!parseDrawLayer(text(args, "layer", "F.SilkS"), drawing.layer, drawing.back)) {
                    throw ToolError("'" + text(args, "layer") + "' is no drawing layer. Try F.SilkS, B.SilkS, F.Fab, Dwgs.User, Cmts.User.");
                }
                drawing.width = args.contains("width") ? length(args, "width") : fromMm(0.15);
                drawing.filled = args.value("filled", false);
                const auto at = [&](const char* x, const char* y) { return Point{fromMm(number(args, x)), fromMm(number(args, y))}; };
                if (kind == "text") {
                    drawing.kind = FootprintGraphic::Kind::Text;
                    drawing.text = text(args, "text");
                    if (drawing.text.empty()) throw ToolError("'text' must not be empty");
                    drawing.size = fromMm(number(args, "size", 1.5));
                    drawing.rotation = number(args, "rotation", 0);
                    const std::string align = text(args, "align", "centre"), valign = text(args, "valign", "middle");
                    if (align != "left" && align != "centre" && align != "right") throw ToolError("'align' is left, centre or right");
                    if (valign != "bottom" && valign != "middle" && valign != "top") throw ToolError("'valign' is bottom, middle or top");
                    drawing.align = align == "left" ? -1 : align == "right" ? 1 : 0;
                    drawing.valign = valign == "bottom" ? -1 : valign == "top" ? 1 : 0;
                    drawing.mirrored = args.value("mirrored", false);
                    drawing.font = text(args, "font", "");
                    drawing.a = at("x1", "y1");
                } else if (kind == "line") {
                    drawing.kind = FootprintGraphic::Kind::Line;
                    drawing.a = at("x1", "y1");
                    drawing.b = at("x2", "y2");
                } else if (kind == "arc") {
                    drawing.kind = FootprintGraphic::Kind::Arc;
                    drawing.a = at("x1", "y1");
                    drawing.b = at("x2", "y2");
                    if (drawing.a == drawing.b) throw ToolError("The start and the end of an arc must differ; a whole round is a circle");
                    drawing.radius = arcBow(drawing.a, drawing.b, at("xm", "ym"));
                    if (drawing.radius == 0) throw ToolError("The point (xm, ym) lies on the line from the start to the end: that is a line, not an arc");
                } else if (kind == "rect") {
                    drawing.kind = FootprintGraphic::Kind::Polygon;
                    const Point a = at("x1", "y1"), b = at("x2", "y2");
                    drawing.points = {a, {b.x, a.y}, b, {a.x, b.y}};
                } else if (kind == "circle") {
                    drawing.kind = FootprintGraphic::Kind::Circle;
                    drawing.a = at("x1", "y1");
                    drawing.radius = length(args, "radius");
                } else if (kind == "polygon") {
                    drawing.kind = FootprintGraphic::Kind::Polygon;
                    if (!args.contains("points") || !args["points"].is_array() || args["points"].size() < 3) throw ToolError("A polygon needs 'points' with at least three corners");
                    for (const json& p : args["points"]) {
                        if (!p.is_array() || p.size() != 2) throw ToolError("Every corner must be [x, y]");
                        drawing.points.push_back({fromMm(p[0].get<double>()), fromMm(p[1].get<double>())});
                    }
                } else {
                    throw ToolError("'kind' is text, line, arc, rect, circle or polygon");
                }
                board.drawings.push_back(drawing);
                if (drawing.layer == DrawLayer::Edge) {
                    // Closed, it is no drawing any more.
                    session.takeEdges();
                    const EdgeTaken taken = std::exchange(session.edgeTaken, EdgeNothing);
                    if (taken != EdgeNothing) return json{{"became", taken == EdgeOutline ? "outline" : "cutout"}, {"drawings", board.drawings.size()}};
                    return json{{"index", board.drawings.size() - 1}, {"drawings", board.drawings.size()}, {"open_ends", openEdgeEnds(board).size()}};
                }
                return json{{"index", board.drawings.size() - 1}, {"drawings", board.drawings.size()}};
            }});

        add("drawing_dimension", {"Draw a dimension between two points on a layer of the board: extension lines, a dimension line "
                                  "with arrow heads and the length in mm. An end that lies on a pad or on the middle of a footprint, "
                                  "or on a corner of the outline, holds on to it: the dimension is drawn anew when that moves.",
            {{"x1", num("X of the first point in mm")}, {"y1", num("Y of it")}, {"x2", num("X of the second point")}, {"y2", num("Y of it")},
             {"offset", num("How far the dimension line lies to the left of the way from the first point to the second, in mm; negative = to the right. Default 3.")},
             {"layer", str("Layer, default Dwgs.User")}, {"size", num("Height of the number in mm, default 1")},
             {"follow", boolean("Whether the ends hold on to what they lie on. Default true.")}},
            {"x1", "y1", "x2", "y2"}, true, [this](const json& args) {
                DrawLayer layer = DrawLayer::Drawings;
                bool back = false;
                if (!parseDrawLayer(text(args, "layer", "Dwgs.User"), layer, back)) throw ToolError("'" + text(args, "layer") + "' is no drawing layer");
                const std::size_t before = board.layerDimensions.size();
                const int made = addLayerDimension(board, {fromMm(number(args, "x1")), fromMm(number(args, "y1"))},
                                                   {fromMm(number(args, "x2")), fromMm(number(args, "y2"))},
                                                   fromMm(number(args, "offset", 3)), layer, back, fromMm(number(args, "size", 1)), args.value("follow", true));
                if (made == 0) throw ToolError("The two points are the same");
                json result = {{"length", board.drawings.back().text}, {"drawings", board.drawings.size()}};
                if (board.layerDimensions.size() > before) {
                    const auto holds = [](const DimensionEnd& end) {
                        return !end.footprint.empty() ? end.footprint
                               : end.outline >= 0 ? (end.cutout >= 0 ? "cutout " + std::to_string(end.cutout) + " corner " : "outline corner ") + std::to_string(end.outline) : std::string();
                    };
                    result["holds_on_to"] = json::array({holds(board.layerDimensions.back().a), holds(board.layerDimensions.back().b)});
                }
                return result;
            }});

        add("drawing_list", {"What is drawn on the board itself, outside the footprints.", json::object(), {}, false, [this](const json&) {
            json list = json::array();
            for (std::size_t i = 0; i < board.drawings.size(); ++i) {
                const FootprintGraphic& drawing = board.drawings[i];
                json entry = {{"index", i}, {"layer", drawLayerName(drawing.layer, drawing.back)},
                              {"kind", drawing.kind == FootprintGraphic::Kind::Text ? "text" : drawing.kind == FootprintGraphic::Kind::Line ? "line"
                                       : drawing.kind == FootprintGraphic::Kind::Arc ? "arc" : drawing.kind == FootprintGraphic::Kind::Circle ? "circle" : "polygon"}};
                if (drawing.kind == FootprintGraphic::Kind::Arc) {
                    entry["to"] = mmPoint(drawing.b);
                    Point centre;
                    Coord radius = 0;
                    if (arcCentre(drawing, centre, radius)) {
                        entry["centre"] = mmPoint(centre);
                        entry["radius"] = toMm(radius);
                    }
                }
                if (drawing.kind == FootprintGraphic::Kind::Text) {
                    entry["text"] = drawing.text;
                    if (drawing.align != 0) entry["align"] = drawing.align < 0 ? "left" : "right";
                    if (drawing.valign != 0) entry["valign"] = drawing.valign < 0 ? "bottom" : "top";
                    if (drawing.mirrored) entry["mirrored"] = true;
                    if (!drawing.font.empty()) {
                        entry["font"] = drawing.font;
                        // A font not on this machine is written in Sans.
                        if (outlineFontUsed(drawing.font) != drawing.font && outlineFontUsed(drawing.font) == "Sans") entry["font_used"] = "Sans";
                    }
                }
                if (drawing.kind != FootprintGraphic::Kind::Polygon) entry["at"] = mmPoint(drawing.a);
                list.push_back(entry);
            }
            return json{{"drawings", list}};
        }});

        add("drawing_remove", {"Remove a drawing of the board, by its index in drawing_list.",
            {{"index", num("Index of the drawing")}}, {"index"}, true, [this](const json& args) {
                const double index = number(args, "index");
                if (index < 0 || index >= static_cast<double>(board.drawings.size()) || index != std::floor(index)) {
                    throw ToolError("There is no drawing with that index. drawing_list lists them.");
                }
                board.drawings.erase(board.drawings.begin() + static_cast<std::ptrdiff_t>(index));
                return json{{"drawings", board.drawings.size()}};
            }});

        add("rule_area_add", {"An area of the board with rules of its own, for example the tight room under a fine-pitch part: "
                              "inside it the rule check and the router for hand-drawn tracks take its clearance and its narrowest "
                              "track. Poured copper and the routers keep a wider clearance of the area, and use a tighter one for copper "
                              "that lies wholly inside it with the room of the usual clearance around it.",
            {{"name", str("Name of the area")},
             {"outline", {{"type", "array"}, {"description", "Corners [[x, y], ...] in mm, at least three"}}},
             {"x", num("Or a rectangle: X of its lower left corner")}, {"y", num("Y of it")}, {"width", num("Its width")}, {"height", num("Its height")},
             {"layer", str("Copper layer, or all (default)")},
             {"clearance", num("Clearance inside the area in mm; leave out to keep the board's")},
             {"min_track_width", num("Narrowest track inside the area in mm; leave out to keep the board's")},
             {"track_width", num("Width new tracks get inside the area in mm (track_add without a width, tracks drawn by hand): a track is parted at the edge of the area. Leave out to keep the width of the net. The autorouter keeps to it too.")},
             {"via_diameter", num("Diameter new vias get inside the area in mm (by hand, by via_add, fanout and the autorouter), with via_drill; leave both out to keep those of the net")},
             {"via_drill", num("Their drill in mm")}},
            {}, true, [this](const json& args) {
                RuleArea area;
                area.name = text(args, "name", "");
                if (args.contains("layer") && text(args, "layer") != "all") area.layer = layerOf(text(args, "layer"));
                if (args.contains("outline") && args["outline"].is_array()) {
                    for (const json& p : args["outline"]) {
                        if (!p.is_array() || p.size() != 2) throw ToolError("Every corner must be [x, y]");
                        area.outline.push_back({fromMm(p[0].get<double>()), fromMm(p[1].get<double>())});
                    }
                } else if (args.contains("width") && args.contains("height")) {
                    const Coord x = fromMm(number(args, "x")), y = fromMm(number(args, "y")), w = length(args, "width"), h = length(args, "height");
                    area.outline = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
                }
                if (area.outline.size() < 3) throw ToolError("Give 'outline' with at least three corners, or x, y, width and height");
                if (args.contains("clearance")) area.clearance = length(args, "clearance");
                if (args.contains("min_track_width")) area.minTrackWidth = length(args, "min_track_width");
                if (args.contains("track_width")) area.trackWidth = length(args, "track_width");
                if (args.contains("via_diameter")) area.viaDiameter = length(args, "via_diameter");
                if (args.contains("via_drill")) area.viaDrill = length(args, "via_drill");
                if ((area.viaDiameter > 0) != (area.viaDrill > 0) || (area.viaDrill > 0 && area.viaDrill >= area.viaDiameter)) throw ToolError("A via of the area needs via_diameter and a smaller via_drill");
                if (area.clearance <= 0 && area.minTrackWidth <= 0 && area.trackWidth <= 0 && area.viaDiameter <= 0) throw ToolError("Give the area a clearance, a narrowest track, a track width or a via of its own");
                board.ruleAreas.push_back(area);
                return json{{"index", board.ruleAreas.size() - 1}, {"rule_areas", board.ruleAreas.size()}};
            }});

        add("rule_area_remove", {"Remove an area with rules of its own, by its index (the order they were added in).",
            {{"index", num("Index of the area")}}, {"index"}, true, [this](const json& args) {
                const double index = number(args, "index");
                if (index < 0 || index >= static_cast<double>(board.ruleAreas.size()) || index != std::floor(index)) {
                    throw ToolError("There is no rule area with that index");
                }
                board.ruleAreas.erase(board.ruleAreas.begin() + static_cast<std::ptrdiff_t>(index));
                return json{{"rule_areas", board.ruleAreas.size()}};
            }});

        add("cutout_add", {"Cut an opening through the board inside its outline: a slot, a window. Copper keeps the edge "
                           "clearance from it; pours and the router go around it; it is in the outline file for the factory.",
            {{"outline", {{"type", "array"}, {"description", "Corners of the opening [[x, y], ...] in mm, at least three"}}},
             {"x", num("Or a rectangle: X of its lower left corner in mm")}, {"y", num("Y of its lower left corner")},
             {"width", num("Width of the rectangle")}, {"height", num("Height of the rectangle")},
             {"radius", num("Or a round opening: its radius, with x and y as its middle")}},
            {}, true, [this](const json& args) {
                std::vector<Point> cutout;
                if (args.contains("outline") && args["outline"].is_array()) {
                    for (const json& p : args["outline"]) {
                        if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) throw ToolError("Every corner must be [x, y]");
                        cutout.push_back({fromMm(p[0].get<double>()), fromMm(p[1].get<double>())});
                    }
                } else if (args.contains("radius")) {
                    const double r = number(args, "radius"), cx = number(args, "x"), cy = number(args, "y");
                    if (r <= 0) throw ToolError("'radius' must be more than 0");
                    for (int i = 0; i < 48; ++i) {
                        const double a = i * 2 * 3.14159265358979323846 / 48;
                        cutout.push_back({fromMm(cx + r * std::cos(a)), fromMm(cy + r * std::sin(a))});
                    }
                } else if (args.contains("width") && args.contains("height")) {
                    const Coord x = fromMm(number(args, "x")), y = fromMm(number(args, "y")), w = length(args, "width"), h = length(args, "height");
                    cutout = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
                }
                if (cutout.size() < 3) throw ToolError("Give 'outline' with at least three corners, or x, y, width and height, or x, y and radius");
                for (Point p : cutout) {
                    if (board.outline.size() >= 3 && !insidePolygon(toVec(p), board.outline)) throw ToolError("The opening must lie inside the board outline");
                }
                board.cutouts.push_back(cutout);
                return summary()["cutouts"];
            }});

        add("cutout_remove", {"Close an opening cut through the board, by its index in board_info.",
            {{"index", num("Index of the opening")}}, {"index"}, true, [this](const json& args) {
                const double index = number(args, "index");
                if (index < 0 || index >= static_cast<double>(board.cutouts.size()) || index != std::floor(index)) {
                    throw ToolError("There is no opening with that index. board_info lists them.");
                }
                board.cutouts.erase(board.cutouts.begin() + static_cast<std::ptrdiff_t>(index));
                return summary()["cutouts"];
            }});

        add("keepout_remove", {"Remove a keepout area, by its index in board_info.",
            {{"index", num("Index of the keepout area")}}, {"index"}, true, [this](const json& args) {
                const double index = number(args, "index");
                if (index < 0 || index >= static_cast<double>(board.keepouts.size()) || index != std::floor(index)) {
                    throw ToolError("There is no keepout area with that index. board_info lists them.");
                }
                board.keepouts.erase(board.keepouts.begin() + static_cast<std::ptrdiff_t>(index));
                return summary()["keepouts"];
            }});

        add("teardrops_add", {"Widen the copper where tracks end in pads and vias, so that a drill a little off does not cut "
                              "a track from its pad. Lays short extra tracks; from then on they are laid anew whenever tracks, vias or parts change, until teardrops_remove.",
            {}, {}, true, [this](const json&) {
                const int ends = addTeardrops(board);
                board.teardrops = true;  // and they follow the tracks from now on
                return json{{"track_ends", ends}, {"tracks", board.tracks.size()}};
            }});

        add("teardrops_remove", {"Take the teardrops out again.", {}, {}, true, [this](const json&) {
                board.teardrops = false;
                return json{{"removed", removeTeardrops(board)}};
            }});

        add("unroute", {"Remove the tracks and vias of the given nets, or of the whole board. Locked tracks and vias stay "
                        "unless 'locked' is true.",
            {{"nets", strings("Names of the nets. Leave out to remove every track and via.")},
             {"locked", boolean("Remove the locked ones too. Default false.")}}, {}, true,
            [this](const json& args) {
                std::set<int> nets;
                const bool all = !args.contains("nets");
                if (!all) {
                    for (const std::string& name : args["nets"].get<std::vector<std::string>>()) {
                        nets.insert(netOf(name));
                    }
                }
                const std::size_t before = board.tracks.size() + board.vias.size();
                const bool locked = args.value("locked", false);
                std::erase_if(board.tracks, [&](const Track& track) { return (all || nets.count(track.net)) && (locked || !track.locked); });
                std::erase_if(board.vias, [&](const Via& via) { return (all || nets.count(via.net)) && (locked || !via.locked); });
                return json{{"removed", before - board.tracks.size() - board.vias.size()}};
            }});

        add("tracks_straighten", {"Straighten tracks: jogs and stairs are laid again from corner to corner the shortest way at "
                                  "0, 45 and 90 degrees, straight or with one bend, wherever that keeps the rules. Only runs of tracks "
                                  "of one width on one layer with nothing else of the net at their corners change; a run is never "
                                  "made longer. A via that only joins two tracks is moved where that makes the way shorter. Locked tracks and vias stay as they are.",
            {{"nets", strings("Names of the nets. Leave out for every net.")}}, {}, true,
            [this](const json& args) {
                std::set<int> nets;
                const bool all = !args.contains("nets");
                if (!all) {
                    for (const std::string& name : args["nets"].get<std::vector<std::string>>()) nets.insert(netOf(name));
                }
                std::vector<std::size_t> tracks;
                for (std::size_t t = 0; t < board.tracks.size(); ++t) {
                    if ((all || nets.count(board.tracks[t].net)) && !board.tracks[t].locked) tracks.push_back(t);
                }
                int vias = 0;
                const int fewer = route::straighten(board, tracks, &vias);
                if (fewer != 0 || vias > 0) fillZones(board);
                return json{{"tracks_fewer", fewer}, {"tracks", board.tracks.size()}, {"vias_moved", vias}};
            }});

        add("tracks_round_corners", {"Round the corners of tracks: where two tracks of one net, width and layer meet with no via, pad "
                                     "or third track there, the corner becomes an arc of the radius: one track that is an arc, written to the "
                                     "Gerber as one circular stroke. An arc takes at most half of each track, so a short track gets a smaller "
                                     "radius; a corner whose arc would break the rules stays. Locked tracks stay as they are.",
            {{"radius", num("Radius of the arcs, mm")}, {"nets", strings("Names of the nets. Leave out for every net.")}}, {"radius"}, true,
            [this](const json& args) {
                const double radius = number(args, "radius");
                if (radius <= 0 || radius > 100) throw ParamError("'radius' must be more than 0 and at most 100 mm");
                std::set<int> nets;
                const bool all = !args.contains("nets");
                if (!all) {
                    for (const std::string& name : args["nets"].get<std::vector<std::string>>()) nets.insert(netOf(name));
                }
                std::vector<std::size_t> tracks;
                for (std::size_t t = 0; t < board.tracks.size(); ++t) {
                    if ((all || nets.count(board.tracks[t].net)) && !board.tracks[t].locked) tracks.push_back(t);
                }
                const int rounded = route::roundCorners(board, tracks, fromMm(radius));
                if (rounded != 0) fillZones(board);
                return json{{"corners_rounded", rounded}, {"tracks", board.tracks.size()}};
            }});

        add("autoroute", {"Route the open connections automatically. Tracks and vias already on the board "
                          "are kept. Everything it adds keeps the design rules. The result lists every net: "
                          "routed or not, and for a net that failed, the reason. When nets fail, move parts "
                          "apart, add layers or loosen the rules, then run it again.",
            {{"nets", strings("Names of the nets to route. Leave out to route everything that is open.")},
             {"grid", num("Routing grid in mm. Default 0.1. Smaller reaches finer pads and is slower.")},
             {"via_cost", num("What a via costs, as track length in mm. Default 3. Higher gives fewer vias.")},
             {"max_ripups", num("How many times a routed net may be taken out to let another through")},
             {"pairs", boolean("Route differential pairs first, each as a pair side by side at the gap of the rules. Default true.")},
             {"fanout", boolean("Fan ball grids (BGA) out first: dog bones, or micro vias in the balls where vias do not fit between them. "
                                "Only when every net is routed. Default true.")},
             {"blind_vias", boolean("Use the blind and buried vias of the rules (rules_set via_spans) besides through vias. Default true.")}},
            {}, true, [this](const json& args) {
                route::Options options;
                options.pairs = args.value("pairs", true);
                options.fanout = args.value("fanout", true);
                options.blindVias = args.value("blind_vias", true);
                if (args.contains("grid")) options.grid = length(args, "grid");
                if (options.grid < fromMm(0.01) || options.grid > fromMm(5)) throw ParamError("'grid' must be between 0.01 and 5 mm");
                if (args.contains("via_cost")) options.viaCostMm = number(args, "via_cost");
                if (args.contains("max_ripups")) options.maxRipups = whole(args, "max_ripups");
                if (args.contains("nets")) {
                    for (const std::string& name : args["nets"].get<std::vector<std::string>>()) {
                        options.nets.push_back(netOf(name));
                    }
                }
                route::Result result;
                try {
                    result = route::autoroute(board, options);
                } catch (const std::runtime_error& error) {
                    throw ToolError(error.what());
                }
                json nets = json::array();
                for (const route::NetResult& net : result.nets) {
                    json entry = {{"net", board.nets[net.net].name}, {"routed", net.routed},
                                  {"length", round3(net.lengthMm)}, {"vias", net.vias}};
                    if (!net.routed) {
                        entry["reason"] = net.reason;
                    }
                    nets.push_back(entry);
                }
                json out = {{"routed", result.routed}, {"failed", result.failed}, {"ripups", result.ripups},
                            {"seconds", round3(result.seconds)}, {"nets", nets}, {"pairs_routed", result.pairs}};
                if (!result.pairNotes.empty()) out["pair_notes"] = result.pairNotes;
                if (!result.fanoutNotes.empty()) {
                    out["fanout_vias"] = result.fanoutVias;
                    out["fanout_notes"] = result.fanoutNotes;
                }
                return out;
            }});

        add("drc_check", {"Run the design rule check: clearance (by net class), short circuits, board edge, holes, widths, "
                          "drills, annular rings, parts in each other's room, silkscreen over pads, loose track ends "
                          "and missing connections. Each finding is an error or a warning; an empty list means the "
                          "board is clean. rules_set changes the limits and what counts as what.",
            json::object(), {}, false, [this](const json&) {
                const drc::Report report = drc::check(board);
                json violations = json::array();
                for (const drc::Violation& v : report.violations) {
                    json entry = {{"type", v.type}, {"severity", severityName(v.severity)}, {"message", v.message}, {"at", mmPoint(v.at)}};
                    if (v.layer >= 0) {
                        entry["layer"] = board.layerName(v.layer);
                    }
                    violations.push_back(entry);
                }
                return json{{"clean", report.clean()}, {"errors", report.errors()}, {"warnings", report.warnings()},
                            {"unconnected", report.unconnected}, {"excluded", report.excluded}, {"violations", violations}};
            }});

        add("drc_exclude", {"Mark a finding of the rule check as looked at and in order: it is not reported again. A finding is "
                            "known by its kind and its place. 'clear' forgets every exclusion.",
            {{"type", str("Kind of the finding, as drc_check gives it")},
             {"x", num("X of the finding in mm, as drc_check gives it in 'at'")}, {"y", num("Y of the finding")},
             {"clear", boolean("Forget every exclusion: all findings are reported again")}},
            {}, true, [this](const json& args) {
                if (args.value("clear", false)) {
                    board.rules.excluded.clear();
                    return json{{"excluded", 0}};
                }
                const std::string type = text(args, "type");
                const Point at = {fromMm(number(args, "x")), fromMm(number(args, "y"))};
                const drc::Report report = drc::check(board);
                const bool found = std::any_of(report.violations.begin(), report.violations.end(), [&](const drc::Violation& v) {
                    return v.type == type && std::abs(v.at.x - at.x) <= 10'000 && std::abs(v.at.y - at.y) <= 10'000;
                });
                if (!found) throw ToolError("The rule check has no finding of that kind at that place");
                board.rules.excluded.push_back({type, at});
                return json{{"excluded", board.rules.excluded.size()}};
            }});

        add("airwires", {"The connections that are still missing, as pairs of pads with their positions.",
            json::object(), {}, false, [this](const json&) {
                json wires = json::array();
                for (const Airwire& wire : findAirwires(board)) {
                    const Footprint& from = board.footprints[wire.fromFootprint];
                    const Footprint& to = board.footprints[wire.toFootprint];
                    wires.push_back({{"net", board.nets[wire.net].name},
                                     {"from", from.reference + "." + from.pads[wire.fromPad].name},
                                     {"to", to.reference + "." + to.pads[wire.toPad].name},
                                     {"from_at", mmPoint(wire.from)}, {"to_at", mmPoint(wire.to)}});
                }
                return json{{"airwires", wires}};
            }});

        add("render_svg", {"A picture of the board as SVG: front copper orange, back copper teal, missing "
                           "connections as dashed lines. Returns the SVG text, or writes it to a file.",
            {{"path", str("File to write. Leave out to get the SVG text back.")},
             {"airwires", boolean("Draw the missing connections. Default true.")},
             {"colours", {{"type", "string"}, {"enum", io::drawingStyleIds()}, {"description", "Colours of the picture: ctrleda (own), kicad (as KiCad has them), classic, workshop (the look of the window) and its schematic colours workshop-dark, blueprint, paper, graphite. Default ctrleda."}}},
             {"font", str("Font of the texts: osifont (default; ISO 3098, drawn as strokes), KiCad (KiCad's stroke lettering) or a font of the system.")}},
            {}, false, [this](const json& args) {
                io::SvgOptions options;
                options.style = styleOf(args);
                if (args.contains("airwires")) options.airwires = args["airwires"].get<bool>();
                return deliver(args, "svg", io::renderSvg(board, options));
            }});

        add("export_bom", {"Bill of materials as CSV, equal parts grouped. Returns the text, or writes a file.",
            {{"path", str("File to write. Leave out to get the CSV text back.")},
             {"variant", str("Assembly variant (see variant_set). Leave out for the board as it is.")},
             {"maker", {{"type", "string"}, {"enum", {"jlcpcb"}}, {"description", "The table as this assembler wants it: jlcpcb = Comment, Designator, Footprint, LCSC Part # (field lcsc or supplier_pn). Leave out for the full table."}}},
             {"format", {{"type", "string"}, {"enum", {"csv", "xlsx"}}, {"description", "xlsx writes an Excel workbook and needs 'path'. Default csv."}}}}, {}, false,
            [this](const json& args) {
                const std::string maker = text(args, "maker", "");
                if (!maker.empty() && maker != "jlcpcb") throw ParamError("'maker' must be jlcpcb");
                const std::string table = io::bomCsv(variantBoard(args), maker);
                if (text(args, "format", "csv") == "xlsx") {
                    if (!args.contains("path")) throw ToolError("An Excel workbook is not text: give 'path' to write it to");
                    return deliver(args, "xlsx", io::xlsxFromCsv(table, "BOM"));
                }
                return deliver(args, "csv", table);
            }});

        add("offers_set", {"Keep with the board what suppliers ask for its parts: prices by quantity (quantity discounts), stock, "
                           "the fewest pieces sold and the step. Give 'offers' (objects) or 'csv' (Supplier, SKU, MPN, Currency, Stock, "
                           "Minimum, Multiple, URL, Fetched, then Qty/Price pairs). An offer replaces one of the same supplier and "
                           "number; 'replace' drops all kept offers first. bom_cost then prices the board.",
            {{"offers", {{"type", "array"}, {"description", "Objects: mpn (or sku), supplier, sku, currency (default EUR), stock, minimum, "
                                                            "multiple, url, fetched (date), breaks: [[quantity, unit price], ...]"},
                         {"items", {{"type", "object"}}}}},
             {"csv", str("The offers as a table instead")},
             {"replace", boolean("Drop the offers kept so far. Default false.")}},
            {}, true, [this](const json& args) {
                std::vector<core::Offer> given;
                std::vector<int> skipped;
                if (args.contains("csv")) given = io::offersFromCsv(text(args, "csv"), &skipped);
                for (const json& entry : args.value("offers", json::array())) {
                    core::Offer offer;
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
                        if (!price.is_array() || price.size() != 2 || !price[0].is_number() || !price[1].is_number()) {
                            throw ParamError("each break is [quantity, unit price]");
                        }
                        offer.breaks.push_back({price[0].get<int>(), price[1].get<double>()});
                    }
                    std::sort(offer.breaks.begin(), offer.breaks.end(), [](const core::PriceBreak& a, const core::PriceBreak& b) { return a.quantity < b.quantity; });
                    if ((offer.mpn.empty() && offer.sku.empty()) || offer.breaks.empty()) throw ParamError("an offer needs mpn or sku and at least one break");
                    given.push_back(offer);
                }
                if (given.empty() && !args.value("replace", false)) throw ParamError("give 'offers' or 'csv' with at least one offer");
                std::vector<core::Offer>& kept = board.offers;
                if (args.value("replace", false)) kept.clear();
                for (const core::Offer& offer : given) {
                    const auto same = std::find_if(kept.begin(), kept.end(), [&](const core::Offer& old) {
                        return old.supplier == offer.supplier && old.mpn == offer.mpn && old.sku == offer.sku;
                    });
                    if (same != kept.end()) {
                        *same = offer;
                    } else {
                        kept.push_back(offer);
                    }
                }
                json out = {{"offers_kept", kept.size()}, {"offers_given", given.size()}};
                if (!skipped.empty()) out["rows_skipped"] = skipped;
                return out;
            }});

        add("offers_list", {"The offers kept with the board (see offers_set), as objects or as CSV.",
            {{"format", {{"type", "string"}, {"enum", {"json", "csv"}}, {"description", "Default json."}}}}, {}, false,
            [this](const json& args) {
                const std::vector<core::Offer>& kept = board.offers;
                if (text(args, "format", "json") == "csv") return json{{"csv", io::offersCsv(kept)}};
                json list = json::array();
                for (const core::Offer& offer : kept) {
                    json breaks = json::array();
                    for (const core::PriceBreak& price : offer.breaks) breaks.push_back({price.quantity, price.unitPrice});
                    list.push_back({{"mpn", offer.mpn}, {"supplier", offer.supplier}, {"sku", offer.sku}, {"currency", offer.currency},
                                    {"stock", offer.stock}, {"minimum", offer.minimum}, {"multiple", offer.multiple}, {"url", offer.url},
                                    {"fetched", offer.fetched}, {"breaks", breaks}});
                }
                return json{{"offers", list}};
            }});

        add("bom_cost", {"What the parts cost for so many boards, from the offers kept with the board (offers_set): each line of the "
                         "bill of materials bought where it costs least in all - quantity discounts, the supplier's minimum and step "
                         "considered (when the next break makes more pieces cheaper in all, more are bought), suppliers with stock "
                         "first. Lines are matched by the field mpn, else supplier_pn. Returns the lines and the total, or writes the "
                         "table (csv or xlsx).",
            {{"boards", num("How many boards. Default 1.")},
             {"spare_percent", num("Spare pieces for the assembler, in percent. Default 0.")},
             {"spare_minimum", num("At least so many spare pieces a line. Default 0.")},
             {"currency", str("The currency of the costing. Default EUR.")},
             {"rates", {{"type", "object"}, {"description", "What one unit of another currency is in it, {\"USD\": 0.92}. Offers in a currency without a rate are not used."}}},
             {"variant", str("Assembly variant (see variant_set). Leave out for the board as it is.")},
             {"path", str("Write the table to this file")},
             {"format", {{"type", "string"}, {"enum", {"csv", "xlsx"}}, {"description", "With 'path'. Default csv."}}}},
            {}, false, [this](const json& args) {
                core::CostOptions options;
                options.boards = std::max(1, whole(args, "boards", 1));
                options.sparePercent = std::max(0.0, args.value("spare_percent", 0.0));
                options.spareMinimum = std::max(0, whole(args, "spare_minimum", 0));
                options.currency = text(args, "currency", "EUR");
                const json rates = args.value("rates", json::object());
                for (const auto& [currency, value] : rates.items()) {
                    if (!value.is_number() || value.get<double>() <= 0) throw ParamError("each rate is a number above 0");
                    options.rates[currency] = value.get<double>();
                }
                const core::Board priced = variantBoard(args);
                const core::BomCost cost = io::costBom(priced, priced.offers, options);
                if (args.contains("path")) {
                    const std::string table = io::bomCostCsv(cost);
                    if (text(args, "format", "csv") == "xlsx") return deliver(args, "xlsx", io::xlsxFromCsv(table, "Cost"));
                    return deliver(args, "csv", table);
                }
                json lines = json::array();
                for (const core::CostLine& line : cost.lines) {
                    json entry = {{"references", line.references}, {"value", line.value}, {"mpn", line.mpn}, {"per_board", line.perBoard}, {"needed", line.needed}};
                    if (line.purchase && line.offer) {
                        entry["supplier"] = line.offer->supplier;
                        entry["sku"] = line.offer->sku;
                        entry["bought"] = line.purchase->quantity;
                        entry["price_from"] = line.purchase->priceFrom;
                        entry["unit_price"] = line.purchase->unitPrice;
                        entry["offer_currency"] = line.offer->currency;
                        entry["total"] = line.total;
                        if (line.purchase->moreForLess) entry["more_for_less"] = true;
                        if (line.purchase->shortOfStock) entry["short_of_stock"] = true;
                    } else {
                        entry["note"] = line.note;
                    }
                    lines.push_back(entry);
                }
                return json{{"lines", lines}, {"boards", cost.boards}, {"currency", cost.currency}, {"total", cost.total},
                            {"per_board", cost.perBoard}, {"priced", cost.priced}, {"unpriced", cost.unpriced}, {"short_of_stock", cost.shortOfStock}};
            }});

        const auto railJson = [](const PowerRail& rail) {
            json loads = json::array();
            for (const PowerRail::Load& load : rail.loads) loads.push_back({{"at", load.at}, {"amperes", load.amperes}});
            return json{{"net", rail.net}, {"voltage", rail.voltage}, {"return", rail.returnNet}, {"sources", rail.sources}, {"loads", loads}};
        };
        add("power_rail_set", {"Say what a supply of the board carries, for power_analyse: its voltage, where the current comes from, which part draws "
                               "how much, and the net it goes back by. A place is a part (U3: all its pads on the net) or one pad (J1.2). "
                               "Replaces the rail of that net. A regulator is a load of its input rail and the source of its output rail.",
            {{"net", str("The supply net, for example +3V3")}, {"voltage", num("In volts")},
             {"return", str("The net back. Default GND; empty text: not worked out.")},
             {"sources", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Where the current comes from: J1, U2"}}},
             {"loads", {{"type", "array"}, {"description", "Who draws how much: {\"at\": \"U3\", \"amperes\": 0.25}"},
                        {"items", {{"type", "object"}, {"properties", {{"at", str("Part or pad")}, {"amperes", num("Current")}}}, {"required", {"at", "amperes"}}}}}},
             {"remove", boolean("Take the rail away instead")}},
            {"net"}, true, [this, railJson](const json& args) {
                const std::string net = text(args, "net");
                const auto known = std::find_if(board.rails.begin(), board.rails.end(), [&](const PowerRail& rail) { return rail.net == net; });
                if (args.value("remove", false)) {
                    if (known == board.rails.end()) throw ToolError("No rail for " + net);
                    board.rails.erase(known);
                    return json{{"removed", net}};
                }
                if (board.findNet(net) <= 0) throw ToolError("No such net: " + net);
                PowerRail rail = known != board.rails.end() ? *known : PowerRail{net, voltageOfName(net) > 0 ? voltageOfName(net) : 3.3, "GND", {}, {}};
                if (args.contains("voltage")) rail.voltage = number(args, "voltage");
                if (args.contains("return")) rail.returnNet = text(args, "return");
                if (!rail.returnNet.empty() && board.findNet(rail.returnNet) <= 0) throw ToolError("No such net: " + rail.returnNet);
                if (args.contains("sources")) {
                    rail.sources.clear();
                    for (const json& source : args["sources"]) rail.sources.push_back(source.get<std::string>());
                }
                if (args.contains("loads")) {
                    rail.loads.clear();
                    for (const json& load : args["loads"]) {
                        const double amperes = number(load, "amperes");
                        if (amperes < 0) throw ParamError("'amperes' must not be negative");
                        rail.loads.push_back({text(load, "at"), amperes});
                    }
                }
                if (known != board.rails.end()) *known = rail;
                else board.rails.push_back(rail);
                return railJson(rail);
            }});

        add("power_rail_list", {"The supplies told with power_rail_set, the heat of the parts and the air around, and the supplies the board seems to have "
                                "by the names of its nets (`guessed`: their currents are not known).", json::object(), {}, false, [this, railJson](const json&) {
                json rails = json::array(), guessed = json::array(), heat = json::object();
                for (const PowerRail& rail : board.rails) rails.push_back(railJson(rail));
                for (const PowerRail& rail : guessRails(board)) guessed.push_back(railJson(rail));
                for (const auto& [reference, part] : board.partHeat) heat[reference] = {{"watts", part.watts}, {"theta_jb", part.thetaJB}, {"limit", part.limit}};
                return json{{"rails", rails}, {"guessed", guessed}, {"part_heat", heat}, {"ambient", board.cooling.ambient}, {"air_speed", board.cooling.airSpeed}};
            }});

        add("part_heat_set", {"What a part gives off as heat, for power_analyse. Without it a part gives off what the rails say it draws. Also the air around the board.",
            {{"reference", str("Reference of the part")}, {"watts", num("Heat in watts")}, {"theta_jb", num("From the junction to the board, K/W (datasheet: RthJB or psiJB)")},
             {"limit", num("Highest temperature allowed, degrees Celsius. Default 125 for a junction, 105 for the board under a part.")},
             {"remove", boolean("Forget what was said of the part")},
             {"ambient", num("Temperature of the air, degrees Celsius; in a closed box that inside it. Default 25.")}, {"air_speed", num("Air moving over the board, m/s. Default 0: still air.")}},
            {}, true, [this](const json& args) {
                if (args.contains("ambient")) board.cooling.ambient = std::clamp(number(args, "ambient"), -60.0, 200.0);
                if (args.contains("air_speed")) board.cooling.airSpeed = std::clamp(number(args, "air_speed"), 0.0, 50.0);
                if (!args.contains("reference")) {
                    if (!args.contains("ambient") && !args.contains("air_speed")) throw ParamError("Give a 'reference', or 'ambient' or 'air_speed'");
                    return json{{"ambient", board.cooling.ambient}, {"air_speed", board.cooling.airSpeed}};
                }
                const std::string reference = text(args, "reference");
                if (args.value("remove", false)) {
                    board.partHeat.erase(reference);
                    return json{{"removed", reference}};
                }
                if (board.findFootprint(reference) < 0) throw ToolError("No such part: " + reference);
                PartHeat heat = board.partHeat.count(reference) ? board.partHeat[reference] : PartHeat{};
                if (!args.contains("watts") && !board.partHeat.count(reference)) {
                    const auto drawn = wattsByRails(board);
                    if (const auto at = drawn.find(reference); at != drawn.end()) heat.watts = at->second;
                }
                if (args.contains("watts")) heat.watts = std::max(0.0, number(args, "watts"));
                if (args.contains("theta_jb")) heat.thetaJB = std::max(0.0, number(args, "theta_jb"));
                if (args.contains("limit")) heat.limit = number(args, "limit");
                board.partHeat[reference] = heat;
                return json{{"reference", reference}, {"watts", heat.watts}, {"theta_jb", heat.thetaJB}, {"limit", heat.limit}};
            }});

        add("power_analyse", {"Work out the currents in the copper of the supplies (power_rail_set) and the way back, and the temperature of the board: the voltage that "
                              "arrives at every load, tracks and vias that carry too much, how warm the parts get. The copper is taken as drawn (tracks, pours, "
                              "vias, thickness from the stackup); direct current, a steady state. With `picture` a map of the board in colours.",
            {{"max_drop_percent", num("Report loads that lose more than this of their voltage, there and back. Default 3.")},
             {"max_rise", num("Report tracks and vias that warm up more than this by IPC-2221, K. Default 20.")},
             {"plating", num("Copper on the walls of the holes in mm. Default 0.02.")},
             {"picture", choice("Draw a map", {"drop", "density", "temperature"})}, {"net", str("Of the map: only this net")},
             {"layer", str("Of the map: only this copper layer")}, {"width", num("Of the map, in points. Default 1000.")}, {"path", str("Write the map (PNG) to this file")},
             {"csv", str("Write all figures as a table to this file")}},
            {}, false, [this](const json& args) {
                if (board.rails.empty() && board.partHeat.empty()) throw ToolError("Nothing to work out: tell the supplies with power_rail_set or the heat of parts with part_heat_set");
                PowerLimits limits;
                limits.dropPercent = number(args, "max_drop_percent", 3);
                limits.trackRise = limits.viaRise = number(args, "max_rise", 20);
                FlowOptions options;
                if (args.contains("plating")) options.platingMm = toMm(length(args, "plating"));
                const PowerReport report = analysePower(board, limits, options);
                const auto rounded = [](double value, double step) { return std::round(value / step) * step; };
                json loads = json::array(), parts = json::array(), findings = json::array(), nets = json::array();
                for (const PowerReport::Load& load : report.loads) {
                    loads.push_back({{"at", load.at}, {"net", load.net}, {"amperes", load.amperes}, {"volts", rounded(load.volts, 1e-4)},
                                     {"lost_supply_mv", rounded(load.dropSupply * 1000, 1e-2)}, {"lost_return_mv", rounded(load.dropReturn * 1000, 1e-2)}});
                }
                for (const PowerReport::Part& part : report.parts) {
                    json entry = {{"reference", part.reference}, {"watts", rounded(part.watts, 1e-4)}, {"board_c", rounded(part.board, 0.1)}};
                    if (part.junction > part.board) entry["junction_c"] = rounded(part.junction, 0.1);
                    parts.push_back(entry);
                }
                for (const NetFlow& flow : report.flows) {
                    double densest = 0;
                    for (const NetFlow::Piece& piece : flow.pieces) densest = std::max(densest, piece.density);
                    json sources = json::array();
                    for (const NetFlow::Port& port : flow.ports) if (port.amperes < 0) sources.push_back({{"at", port.at}, {"amperes", rounded(-port.amperes, 1e-6)}});
                    nets.push_back({{"net", flow.net}, {"lost_watts", rounded(flow.watts, 1e-6)}, {"most_a_mm2_in_a_track", rounded(densest, 0.01)}, {"into_it_at", sources}});
                }
                for (const PowerFinding& finding : report.findings) {
                    if (findings.size() >= 200) break;
                    json entry = {{"what", finding.message}, {"where", finding.where}, {"net", finding.net}, {"at", mmPoint(finding.at)}};
                    if (finding.kind == PowerFinding::Kind::Track) entry["width_that_would_do"] = rounded(finding.wantedWidth, 0.01);
                    findings.push_back(entry);
                }
                json result = {{"loads", loads}, {"parts", parts}, {"nets", nets}, {"findings", findings}, {"findings_total", report.findings.size()}, {"copper_watts", rounded(report.copperWatts, 1e-5)}};
                if (!report.heat.celsius.empty()) {
                    result["hottest_c"] = rounded(report.heat.hottest, 0.1);
                    result["hottest_at"] = mmPoint(report.heat.hottestAt);
                }
                if (args.contains("csv")) {
                    io::writeTextFile(text(args, "csv"), io::powerCsv(board, report));
                    result["csv"] = text(args, "csv");
                }
                if (args.contains("picture")) {
                    const std::string what = text(args, "picture");
                    int layer = -1;
                    if (args.contains("layer")) {
                        for (int l = 0; l < board.copperLayers; ++l) if (board.layerName(l) == text(args, "layer")) layer = l;
                        if (layer < 0) throw ToolError("No such copper layer: " + text(args, "layer"));
                    }
                    const io::PowerMap map = io::powerMap(board, report, what == "density" ? io::PowerView::Density : what == "temperature" ? io::PowerView::Temperature : io::PowerView::Drop, text(args, "net", ""), layer);
                    const std::string png = io::encodePng(io::powerPicture(board, map, whole(args, "width", 1000), layer));
                    result["scale"] = {{"blue", rounded(map.low, 0.01)}, {"red", rounded(map.high, 0.01)}, {"unit", what == "density" ? "A/mm2" : what == "temperature" ? "C" : "mV lost"}};
                    if (args.contains("path")) {
                        io::writeTextFile(text(args, "path"), png);
                        result["path"] = text(args, "path");
                    } else {
                        result["_png"] = io::toBase64(png);
                    }
                }
                return result;
            }});

        add("logo_add", {"Put a picture (PNG, JPEG, BMP, GIF, SVG) on the board as filled shapes: a logo on the silkscreen, or on the solder mask to bare the "
                         "copper under it. Letters of an SVG must be curves. It is one group: moved and removed whole.",
            {{"path", str("The picture")}, {"data", str("Or the picture itself, base64")}, {"width", num("Width of the logo in mm; the height follows")},
             {"x", num("Its middle in mm. Default the middle of the board.")}, {"y", num("Its middle in mm")}, {"rotation", num("Degrees, counter-clockwise. Default 0.")},
             {"layer", str("F.SilkS (default), B.SilkS, F.Mask, B.Mask, F.Fab, Dwgs.User...; on the back it is mirrored so that it reads from there")},
             {"draw", choice("What of the picture is printed. auto: the whole shape when its ground is transparent, else what is dark", {"auto", "dark", "light", "opaque"})},
             {"threshold", num("0 to 1: higher takes less of the greys. Default 0.5.")}},
            {"width"}, true, [this](const json& args) {
                if (args.contains("path") == args.contains("data")) throw ParamError("Give either 'path' or 'data'");
                LogoOptions options;
                options.width = length(args, "width");
                const std::string ink = text(args, "draw", "auto");
                options.ink = ink == "dark" ? LogoOptions::Ink::Dark : ink == "light" ? LogoOptions::Ink::Light : ink == "opaque" ? LogoOptions::Ink::Opaque : LogoOptions::Ink::Auto;
                options.threshold = number(args, "threshold", 0.5);
                DrawLayer layer = DrawLayer::Silkscreen;
                bool back = false;
                if (!parseDrawLayer(text(args, "layer", "F.SilkS"), layer, back)) throw ToolError("No such drawing layer: " + text(args, "layer"));
                if (layer == DrawLayer::Edge) throw ToolError("A logo cannot be the edge of the board");
                const Logo logo = traceLogo(args.contains("path") ? io::readTextFile(text(args, "path")) : io::fromBase64(text(args, "data")), options);
                if (!logo.error.empty()) throw ToolError(logo.error);
                const OutlineSize size = outlineSize(board.outline);
                const Point centre{args.contains("x") ? position(args, "x") : (size.low.x + size.high.x) / 2, args.contains("y") ? position(args, "y") : (size.low.y + size.high.y) / 2};
                const int first = addLogo(board, logo, layer, back, centre, number(args, "rotation", 0));
                json result = {{"index", first}, {"shapes", logo.shapes.size()}, {"width", toMm(logo.width)}, {"height", toMm(logo.height)}};
                if (logo.tooThin > 0) result["too_thin_percent"] = std::round(logo.tooThin * 1000) / 10;
                if (logo.hasText) result["note"] = "Letters in the SVG were left out: they must be turned into curves first";
                return result;
            }});

        add("export_pins", {"What is on which pin of the microcontroller, from the schematic: a header for its firmware (board.h) or a table (json). Pins "
                            "take the names of their nets; the comments say what is on them. Without 'path' the text comes back.",
            {{"reference", str("The microcontroller. Default the one with the most pins a program can use.")},
             {"format", choice("Default by the chip: ESP32 esp-idf, STM32 stm32-hal, RP2040 pico-sdk, AVR avr, else arduino", {"arduino", "esp-idf", "stm32-hal", "pico-sdk", "avr", "json"})},
             {"path", str("Write it to this file")}},
            {}, false, [this](const json& args) {
                const std::vector<Chip> chips = findChips(board.schematic);
                if (chips.empty()) throw ToolError("The schematic has no microcontroller: no part with pins named GPIO4, IO4, PA5 or P0.13");
                const Chip* chip = &chips.front();
                if (args.contains("reference")) {
                    const auto known = std::find_if(chips.begin(), chips.end(), [&](const Chip& c) { return c.reference == text(args, "reference"); });
                    if (known == chips.end()) throw ToolError(text(args, "reference") + " has no pins a program can use");
                    chip = &*known;
                }
                PinFormat format = usualFormat(chip->family);
                if (args.contains("format")) parsePinFormat(text(args, "format"), format);
                const std::string made = pinHeader(*chip, format, board.name, board.schematic.sheet.revision);
                std::size_t named = 0;
                for (const ChipPin& pin : chip->pins) named += !pin.macro.empty();
                json result = {{"reference", chip->reference}, {"chip", chip->part}, {"pins", chip->pins.size()}, {"named", named}};
                if (chips.size() > 1) for (const Chip& other : chips) result["microcontrollers"].push_back(other.reference);
                if (args.contains("path")) {
                    io::writeTextFile(text(args, "path"), made);
                    result["path"] = text(args, "path");
                } else {
                    result["text"] = made;
                }
                return result;
            }});

        add("placement_rotation", {"The table that turns parts in the placement file: an assembler's reel holds a part "
                                   "differently than its footprint is drawn. Give 'footprint' and 'degrees' to set a row, "
                                   "'remove' to drop it; without arguments the table is returned. A part's own field "
                                   "placement_rotation is added on top.",
            {{"footprint", str("Name of the footprint, or its beginning followed by a star, for example SOT-23*")},
             {"degrees", num("Degrees added to the rotation of every such part, counter-clockwise")},
             {"remove", boolean("Remove the row of this footprint")},
             {"offset_x", num("Move of every such part in mm, in the frame of the footprint (x right as drawn); turns and flips with the part. Default 0.")},
             {"offset_y", num("Move in mm along y of the footprint (up as drawn). Default 0.")},
             {"preset", {{"type", "string"}, {"enum", {"jlcpcb"}}, {"description", "Add the rows an assembler needs for KiCad's footprints: jlcpcb (SOT-23, SOIC, QFN ..., and the two that also move the part). Rows already in the table stay as they are."}}}},
            {}, true, [this](const json& args) {
                if (args.contains("preset")) {
                    if (text(args, "preset") != "jlcpcb") throw ParamError("'preset' must be jlcpcb");
                    for (const auto& [key, degrees] : io::jlcpcbPlacementRotations()) board.placementRotations.try_emplace(key, degrees);
                    for (const auto& [key, offset] : io::jlcpcbPlacementOffsets()) board.placementOffsets.try_emplace(key, offset);
                }
                if (args.contains("footprint")) {
                    const std::string key = text(args, "footprint");
                    if (key.empty()) throw ToolError("The name of the footprint must not be empty");
                    if (args.value("remove", false)) {
                        if (!board.placementRotations.count(key) && !board.placementOffsets.count(key)) throw ToolError("The table has no row for " + key);
                        board.placementRotations.erase(key);
                        board.placementOffsets.erase(key);
                    } else {
                        board.placementRotations[key] = number(args, "degrees", 0);
                        const Point offset{fromMm(number(args, "offset_x", 0)), fromMm(number(args, "offset_y", 0))};
                        if (offset.x != 0 || offset.y != 0) board.placementOffsets[key] = offset;
                        else board.placementOffsets.erase(key);
                    }
                }
                json offsets = json::object();
                for (const auto& [key, offset] : board.placementOffsets) offsets[key] = {toMm(offset.x), toMm(offset.y)};
                return json{{"rotations", board.placementRotations}, {"offsets", offsets}};
            }});

        add("variant_set", {"Make or change an assembly variant: the same board built with other parts. A variant names the "
                            "parts that are not placed in it and parts with another value. export_bom and export_placement "
                            "take 'variant'; export_fabrication writes a bill of materials and placement files for each variant.",
            {{"name", str("Name of the variant, for example basic")},
             {"not_placed", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "References of the parts left out. Replaces the list the variant had."}}},
             {"values", {{"type", "object"}, {"description", "Reference -> its value in this variant. Replaces what the variant had."}}},
             {"fields", {{"type", "object"}, {"description", "Reference -> {field: text} for fields that differ in this variant, for example {\"U1\": {\"mpn\": \"ESP32-S3-WROOM-1-N8\"}}. Replaces what the variant had."}}},
             {"show", boolean("The windows show this variant: its parts not placed are crossed out in the schematic and left out of 3D. false shows the board as it is.")},
             {"remove", boolean("Remove the variant.")}},
            {"name"}, true, [this](const json& args) {
                const std::string name = text(args, "name");
                if (name.empty()) throw ToolError("The name of a variant must not be empty");
                const int found = board.findVariant(name);
                if (args.value("remove", false)) {
                    if (found < 0) throw ToolError("There is no variant '" + name + "'");
                    board.variants.erase(board.variants.begin() + found);
                    if (board.shownVariant == name) board.shownVariant.clear();
                    return json{{"variants", board.variants.size()}};
                }
                if (found < 0) board.variants.push_back({name, {}, {}});
                Board::Variant& variant = board.variants[static_cast<std::size_t>(found < 0 ? static_cast<int>(board.variants.size()) - 1 : found)];
                const auto known = [&](const std::string& reference) {
                    if (board.findFootprint(reference) < 0) {
                        if (found < 0) board.variants.pop_back();
                        throw ToolError("There is no footprint with the reference '" + reference + "'");
                    }
                };
                if (args.contains("not_placed") && args["not_placed"].is_array()) {
                    std::set<std::string> left;
                    for (const json& reference : args["not_placed"]) {
                        known(reference.get<std::string>());
                        left.insert(reference.get<std::string>());
                    }
                    variant.notPlaced = left;
                }
                if (args.contains("values") && args["values"].is_object()) {
                    std::map<std::string, std::string> values;
                    for (const auto& [reference, value] : args["values"].items()) {
                        known(reference);
                        values[reference] = value.is_string() ? value.get<std::string>() : value.dump();
                    }
                    variant.values = values;
                }
                if (args.contains("fields") && args["fields"].is_object()) {
                    std::map<std::string, std::map<std::string, std::string>> fields;
                    for (const auto& [reference, changed] : args["fields"].items()) {
                        known(reference);
                        if (!changed.is_object()) throw ToolError("'fields' holds an object of texts for each reference");
                        for (const auto& [field, value] : changed.items()) fields[reference][field] = value.is_string() ? value.get<std::string>() : value.dump();
                    }
                    variant.fields = fields;
                }
                const std::string variantName = variant.name;
                if (args.contains("show")) board.shownVariant = args["show"].get<bool>() ? variantName : (board.shownVariant == variantName ? std::string() : board.shownVariant);
                return json{{"name", variant.name}, {"not_placed", variant.notPlaced}, {"values", variant.values}, {"fields", variant.fields},
                            {"shown", board.shownVariant == variantName}, {"variants", board.variants.size()}};
            }});

        add("variant_list", {"The assembly variants of the board.", json::object(), {}, false, [this](const json&) {
            json list = json::array();
            for (const Board::Variant& variant : board.variants) {
                list.push_back({{"name", variant.name}, {"not_placed", variant.notPlaced}, {"values", variant.values}});
            }
            return json{{"variants", list}};
        }});

        add("board_panel", {"Write a panel of this board to a new board file: the board repeated in columns and rows, to be "
                            "parted after assembly along V-cuts (lines on Dwgs.User) or, with parting=tabs, broken off tabs across "
                            "a milled slot round every board, each tab with a row of holes (mouse bites, footprints MB1...) along "
                            "the board edges it joins; the rails then go round the panel as a frame. V-cuts need a rectangular board; a board of any "
                            "other shape goes on tabs: the slot is milled along its outline and the holes sit on its edge. The board "
                            "in the session stays as it is; open the panel file to check it and to export its fabrication files. "
                            "The nets of every copy but the first get #2, #3... after their names.",
            {{"path", str("File to write the panel to (.ctrlboard)")},
             {"columns", num("Boards side by side. Default 2.")}, {"rows", num("Boards above each other. Default 2.")},
             {"gap", num("Waste strip between the boards in mm. Default 0 (boards share the V-cut).")},
             {"rail", num("Strip along the bottom and the top for the machines to hold, in mm. Default 5; 0 = none.")},
             {"fiducials", boolean("Three marks for the cameras of the assembly line in the rails (FID1...; on the back too when the board has parts there). Needs rails of 3 mm.")},
             {"tooling_hole", num("Diameter in mm of four holes without copper in the rails for the pins that hold the panel (PH1...PH4). 0 = none, the default. Needs rails 2 mm wider than the hole.")},
             {"parting", str("vcut (the default) or tabs")},
             {"tab_width", num("With tabs: width of a tab in mm. Default 5.")},
             {"tabs_per_edge", num("With tabs: tabs on each board edge. Default 0 = one for every 60 mm of edge begun.")},
             {"bite_drill", num("With tabs: diameter of the mouse-bite holes in mm. Default 0.5.")},
             {"bite_spacing", num("With tabs: centre-to-centre distance of the holes in mm. Default 0.75.")}},
            {"path"}, false, [this](const json& args) {
                PanelOptions options;
                options.fiducials = args.value("fiducials", false);
                options.toolingHole = fromMm(number(args, "tooling_hole", 0));
                options.columns = whole(args, "columns", 2);
                options.rows = whole(args, "rows", 2);
                const std::string parting = args.value("parting", std::string("vcut"));
                if (parting != "vcut" && parting != "tabs") throw ParamError("parting is vcut or tabs");
                const bool tabs = parting == "tabs";
                options.parting = tabs ? PanelOptions::Parting::Tabs : PanelOptions::Parting::VCut;
                options.gap = fromMm(number(args, "gap", tabs ? 2 : 0));
                options.rail = fromMm(number(args, "rail", 5));
                options.tabWidth = fromMm(number(args, "tab_width", 5));
                options.tabsPerEdge = whole(args, "tabs_per_edge", 0);
                options.biteDrill = fromMm(number(args, "bite_drill", 0.5));
                options.biteSpacing = fromMm(number(args, "bite_spacing", 0.75));
                Board panel;
                const PanelResult made = makePanel(board, options, panel);
                if (!made.done) throw ToolError("No panel was made: " + made.reason);
                try {
                    io::saveBoard(panel, text(args, "path"));
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                json answer{{"path", text(args, "path")}, {"boards", made.boards}, {"width", toMm(made.width)}, {"height", toMm(made.height)}};
                if (tabs) {
                    answer["tabs"] = made.tabs;
                    answer["bites"] = made.bites;
                    // Places where the holes could not keep clear of the copper: the rule check of the panel names the pads.
                    answer["tabs_on_copper"] = made.tabsOnCopper;
                    answer["narrow_tabs"] = made.narrowTabs;
                }
                return answer;
            }});

        add("export_step", {"Write the board as a STEP file for a mechanical CAD program: the board as one solid with its cut-outs "
                            "and drilled holes, and each component that has a 3D model with the shape of its model (planar faces, each "
                            "model once as a part, each component an occurrence named by its reference), with the enclosure and "
                            "other blocks. Millimetres, the bottom of the board at z = 0.",
            {{"path", str("File to write (.step)")},
             {"parts", boolean("Write the components and mechanical parts too. Default true; false = the bare board.")}},
            {"path"}, false, [this](const json& args) {
                try {
                    const step::BoardStepResult written = step::writeBoardStep(board, text(args, "path"), args.value("parts", true));
                    return json{{"path", text(args, "path")}, {"holes", written.holes}, {"parts", written.parts}};
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
            }});

        add("export_dsn", {"Write the board as a Specctra design (DSN) for an autorouter of another maker, such as FreeRouting: "
                           "outline, rules, pads, nets, and the tracks and vias already there (they are kept). Nets with poured "
                           "copper are left out. Route it there, then bring the result back with import_ses.",
            {{"path", str("File to write (.dsn)")}}, {"path"}, false,
            [this](const json& args) { return deliver(args, "dsn", io::specctraDsn(board)); }});

        add("import_ses", {"Put the tracks and vias of a Specctra session (SES), written by an autorouter of another maker for the "
                           "design from export_dsn, on the board. Run drc_check afterwards.",
            {{"path", str("The session file (.ses)")}}, {"path"}, true,
            [this](const json& args) {
                try {
                    const io::SessionReport report = io::applySpecctraSession(board, io::readTextFile(text(args, "path")));
                    return json{{"tracks", report.tracks}, {"vias", report.vias}, {"unknown_nets", report.unknownNets}};
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
            }});

        add("export_dxf", {"The board for a mechanical CAD program as DXF (R12, millimetres): outline and cut-outs on layer "
                           "Edge.Cuts, every drilled hole as a circle on layer Drill, and the drawings of the silkscreen, "
                           "fabrication, courtyard and drawing layers on layers of those names. Returns the text, or writes a file.",
            {{"path", str("File to write. Leave out to get the DXF text back.")}}, {}, false,
            [this](const json& args) { return deliver(args, "dxf", io::boardDxf(board)); }});

        add("import_dxf", {"Take the outline of the board from a DXF or DWG drawing of a mechanical CAD program: lines, polylines, arcs, "
                           "circles, ellipses and splines, also in blocks, are joined into closed shapes, the largest becomes the outline and the shapes inside it "
                           "the cut-outs. Units follow the drawing. The outline the board had is replaced; parts "
                           "and tracks stay where they are - run drc_check afterwards.",
            {{"path", str("The drawing (.dxf, .dwg)")}, {"layer", str("Only the shapes of this layer. Leave out for every layer.")},
             {"join", num("Ends of lines this near to each other are joined, mm. Default 0.01.")}}, {"path"}, true,
            [this](const json& args) {
                try {
                    io::CadOptions options;
                    if (const std::string layer = args.value("layer", std::string()); !layer.empty()) options.layers = {layer};
                    if (args.contains("join")) options.join = std::clamp<Coord>(length(args, "join"), 1000, fromMm(5));
                    const io::CadOutline drawing = io::outlineOf(io::readCad(io::readTextFile(text(args, "path"))), options);
                    if (drawing.loops.empty()) {
                        json layers = json::array();
                        for (const std::string& layer : drawing.layers) layers.push_back(layer);
                        throw ToolError("the drawing has no closed shape" + std::string(args.contains("layer") ? " on that layer" : "") + "; layers with shapes: " + layers.dump());
                    }
                    const int cutouts = io::applyOutline(board, drawing);
                    if (!board.zones.empty()) core::fillZones(board);
                    return json{{"corners", board.outline.size()}, {"cutouts", cutouts}, {"open_pieces", drawing.open.size()}, {"not_read", drawing.skipped}, {"layers", drawing.layers}};
                } catch (const ToolError&) {
                    throw;
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
            }});

        add("export_placement", {"Placement file for a pick-and-place machine. Format csv: reference, value, "
                                 "footprint, X, Y, rotation, side, both sides in one file. Format openpnp: the "
                                 "KiCad .pos text file that OpenPnP imports (File > Import Board > KiCAD .pos), "
                                 "one side per file. Returns the text, or writes a file.",
            {{"path", str("File to write. Leave out to get the text back.")},
             {"format", {{"type", "string"}, {"enum", {"csv", "jlcpcb", "openpnp"}}, {"description", "jlcpcb = the CPL file of JLCPCB (Designator, Mid X, Mid Y, Layer, Rotation). Default csv."}}},
             {"side", {{"type", "string"}, {"enum", {"front", "back"}},
                       {"description", "Board side for the openpnp format. Default front."}}},
             {"variant", str("Assembly variant (see variant_set). Leave out for the board as it is.")}},
            {}, false, [this](const json& args) {
                const std::string format = text(args, "format", "csv");
                const Board built = variantBoard(args);
                const Board& board = built;
                if (format == "csv") {
                    return deliver(args, "csv", io::placementCsv(board));
                }
                if (format == "jlcpcb") {
                    return deliver(args, "csv", io::placementCsv(board, "jlcpcb"));
                }
                if (format != "openpnp") {
                    throw ParamError("'format' must be csv, jlcpcb or openpnp");
                }
                const std::string side = text(args, "side", "front");
                if (side != "front" && side != "back") {
                    throw ParamError("'side' must be front or back");
                }
                return deliver(args, "pos", io::placementPos(board, side == "front" ? Side::Front : Side::Back));
            }});

        add("export_ipc2581", {"Write the board as one IPC-2581 revision C file (XML): layers and stack, outline, packages and "
                               "components, nets, the copper of every layer by net, mask, paste, silkscreen, holes and the bill of "
                               "materials. export_fabrication writes it too, beside the Gerber files.",
            {{"path", str("File to write, for example board-ipc2581.xml. Leave out to get the XML back.")}},
            {}, false, [this](const json& args) {
                const std::string xml = io::ipc2581(board, board.name.empty() ? "board" : board.name);
                if (!args.contains("path")) return json{{"xml", xml}};
                io::writeTextFile(text(args, "path"), xml);
                return json{{"path", text(args, "path")}, {"bytes", xml.size()}};
            }});

        add("export_odb", {"Write the board as an ODB++ job (version 8.1) packed in one ZIP file: the matrix of layers, the "
                           "outline, the copper of every layer, mask, paste, silkscreen, holes and slots, the parts with their "
                           "pins and the nets with what each joins. export_fabrication writes it too, beside the Gerber files.",
            {{"path", str("ZIP file to write, for example board-odb.zip")}},
            {"path"}, false, [this](const json& args) {
                const std::string zip = io::odbArchive(board, board.name.empty() ? "board" : board.name);
                io::writeTextFile(text(args, "path"), zip);
                return json{{"path", text(args, "path")}, {"bytes", zip.size()}};
            }});

        add("export_fabrication", {"Write everything needed to have the board made and assembled into a "
                                   "folder: Gerber files for copper, solder mask, paste and outline, Excellon "
                                   "drill files, the bill of materials and the placement files (CSV and "
                                   "OpenPnP). Run drc_check first: the files are written as the board is.",
            {{"folder", str("Folder to write into. It is made when missing.")},
             {"zip", boolean("Also pack everything into one ZIP file for the factory. Default false.")},
             {"name", str("Start of every file name. Default: the board name, or board.")}},
            {"folder"}, false, [this](const json& args) {
                namespace fs = std::filesystem;
                std::string name = text(args, "name", board.name.empty() ? "board" : board.name);
                for (char& c : name) {
                    if (c == '/' || c == '\\' || c == ':' || c == ' ') {
                        c = '_';
                    }
                }
                std::map<std::string, std::string> files = io::fabricationFiles(board, name);
                files[name + "-bom.csv"] = io::bomCsv(board);
                for (auto& [file, content] : io::assemblyExtras(board, name)) files[file] = std::move(content);
                if (const std::string marks = io::fiducialsCsv(board); !marks.empty()) files[name + "-fiducials.csv"] = marks;
                files[name + "-placement.csv"] = io::placementCsv(board);
                files[name + "-top.pos"] = io::placementPos(board, Side::Front);
                files[name + "-bottom.pos"] = io::placementPos(board, Side::Back);
                files[name + ".ipc"] = io::ipcD356(board);  // the netlist for the electrical test
                files[name + "-ipc2581.xml"] = io::ipc2581(board, name);  // all of it in one file, for houses that read IPC-2581
                files[name + "-odb.zip"] = io::odbArchive(board, name);    // and as an ODB++ job, for houses that read that
                // Each assembly variant gets a bill of materials and placement files of its own.
                for (const Board::Variant& variant : board.variants) {
                    const Board built = board.withVariant(variant.name);
                    std::string tag = variant.name;
                    for (char& c : tag) {
                        if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '_';
                    }
                    files[name + "-" + tag + "-bom.csv"] = io::bomCsv(built);
                    for (auto& [file, content] : io::assemblyExtras(built, name + "-" + tag)) files[file] = std::move(content);
                    files[name + "-" + tag + "-placement.csv"] = io::placementCsv(built);
                    files[name + "-" + tag + "-top.pos"] = io::placementPos(built, Side::Front);
                    files[name + "-" + tag + "-bottom.pos"] = io::placementPos(built, Side::Back);
                }

                if (args.value("zip", false)) {
                    files[name + "-fabrication.zip"] = io::zipArchive(files);  // everything in one file for the factory
                }
                const fs::path folder = text(args, "folder");
                std::error_code error;
                fs::create_directories(folder, error);
                json written = json::array();
                try {
                    for (const auto& [file, content] : files) {
                        io::writeTextFile((folder / file).string(), content);
                        written.push_back(file);
                    }
                } catch (const std::exception& failure) {
                    throw ToolError(failure.what());
                }
                const drc::Report report = drc::check(board);
                return json{{"folder", folder.string()}, {"files", written},
                            {"drc_clean", report.clean()}, {"drc_violations", report.violations.size()}};
            }});

        add("netlist_import_kicad", {"Bring the board in line with a netlist exported from the KiCad schematic "
                                     "editor (.net). New parts come from the session library and are parked in "
                                     "a row below the board: move them with footprint_update. Parts already on "
                                     "the board keep their place; value, fields and nets are updated. Import "
                                     "the footprints first with library_import_kicad.",
            {{"path", str("Path of the .net file")}}, {"path"}, true, [this](const json& args) {
                io::NetlistReport report;
                try {
                    report = io::applyNetlist(board, io::readKicadNetlist(io::readTextFile(text(args, "path"))), library);
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                return json{{"added", report.added}, {"updated", report.updated}, {"nets", report.nets},
                            {"missing_footprints", report.missing}, {"unknown_pins", report.unknownPins},
                            {"not_in_netlist", report.notInNetlist}};
            }});

        // ---- schematic ---------------------------------------------------------

        add("symbol_list", {"The schematic symbols in the session library, with their pins and what is known "
                            "about the part (manufacturer, datasheet, parameters). R, C, L, D, LED, GND and PWR "
                            "(a power symbol whose value names its net) are built in. Libraries can hold "
                            "thousands: give a filter; it is looked for in the name and in the fields, so a "
                            "series, a value or a manufacturer finds parts too. At most `limit` are returned; "
                            "`total` says how many match. Without a filter a symbol of more than 40 pins has only its `pin_count`.",
            {{"filter", str("Only symbols whose name or fields contain this text, upper and lower case alike")},
             {"category", str("Only symbols of this category, for example Integrated circuits; library_categories lists them")},
             {"limit", num("Most symbols to return. Default 100.")}},
            {}, false, [this](const json& args) {
                const std::string filter = lowerCase(text(args, "filter", ""));
                const std::size_t limit = static_cast<std::size_t>(std::max(1.0, number(args, "limit", 100)));
                json result = json::array();
                std::size_t total = 0;
                for (const auto& [name, symbol] : symbols) {
                    // Every word of the filter must be in the name or in a field.
                    std::string haystack = lowerCase(name);
                    for (const auto& [key, value] : symbol.fields) {
                        haystack += '\n' + lowerCase(value);
                    }
                    if (!containsWords(haystack, filter) || (args.contains("category") && symbolCategory(symbol) != text(args, "category")) ||
                        ++total > limit) {
                        continue;
                    }
                    json pins = json::array();
                    for (const SymbolPin& pin : symbol.pins) {
                        pins.push_back({{"number", pin.number}, {"name", pin.name}, {"at", mmPoint(pin.at)}});
                        if (pin.type != PinType::Unspecified) {
                            pins.back()["type"] = pinTypeName(pin.type);
                        }
                    }
                    json entry = {{"name", name}, {"prefix", symbol.prefix}, {"footprint", symbol.footprint},
                                  {"category", symbolCategory(symbol)}, {"library", session.libraryOfSymbol(name)},
                                  {"power", symbol.power}};
                    if (filter.empty() && symbol.pins.size() > 40) entry["pin_count"] = symbol.pins.size();
                    else entry["pins"] = pins;
                    if (!symbol.fields.empty()) {
                        entry["fields"] = symbol.fields;
                    }
                    result.push_back(entry);
                }
                return json{{"symbols", result}, {"total", total}};
            }});

        add("symbol_define", {"Make a rectangular schematic symbol from a list of pins, for a part that has no "
                              "drawn symbol: an IC, a module, a connector. It is added to the session library.",
            {{"name", str("Name of the symbol, for example ESP32-C6-MINI-1")},
             {"prefix", str("Start of the references: U, J, Q... Default U.")},
             {"footprint", str("Footprint that parts with this symbol get")},
             {"fields", {{"type", "object"}, {"description", "What is known about the part: category, manufacturer, mpn, datasheet..."}}},
             {"pins", {{"type", "array"}, {"description", "The pins, in the order they appear on their side from the top or from the left"},
                       {"items", {{"type", "object"},
                                  {"properties", {{"number", either("Pin number: the pad name of the footprint")},
                                                  {"name", str("Pin name, for example VCC")},
                                                  {"side", {{"type", "string"}, {"enum", {"left", "right", "top", "bottom"}}}},
                                                  {"type", {{"type", "string"}, {"description", "What the pin is, for the check of the schematic: input, output, bidirectional, "
                                                            "tri_state, passive, power_in, power_out, open_collector, no_connect. Left out: not checked."}}},
                                                  {"unit", {{"type", "integer"}, {"description", "For a part of several units (gates, halves of a dual op-amp): the unit this pin "
                                                            "belongs to, from 1. Each unit is drawn as a box of its own pins. Left out or 0: a pin of every unit."}}}}},
                                  {"required", {"number"}}}}}}},
            {"name", "pins"}, false, [this](const json& args) {
                const std::string name = text(args, "name");
                if (name.empty() || !args["pins"].is_array() || args["pins"].empty()) {
                    throw ParamError("'name' must not be empty and 'pins' must list at least one pin");
                }
                std::vector<BoxPin> pins;
                for (const json& entry : args["pins"]) {
                    if (!entry.is_object() || !entry.contains("number")) {
                        throw ParamError("Every pin must be an object with a 'number'");
                    }
                    BoxPin pin;
                    pin.number = entry["number"].is_string() ? entry["number"].get<std::string>() : entry["number"].dump();
                    pin.name = entry.value("name", "");
                    pin.side = entry.value("side", "left");
                    pins.push_back(pin);
                }
                // A part of several units: one box for the pins of each unit (those of every unit are in each box).
                int units = 1;
                std::vector<int> unitOf;
                for (const json& entry : args["pins"]) {
                    const int unit = entry.contains("unit") && entry["unit"].is_number_integer() ? entry["unit"].get<int>() : 0;
                    if (unit < 0 || unit > 64) {
                        throw ParamError("'unit' of a pin must be 1 to 64, or left out");
                    }
                    unitOf.push_back(unit);
                    units = std::max(units, unit);
                }
                SymbolDef symbol;
                if (units == 1) {
                    symbol = makeBoxSymbol(name, text(args, "prefix", "U"), pins);
                } else {
                    symbol.name = name;
                    symbol.prefix = text(args, "prefix", "U");
                    symbol.units = units;
                    for (int unit = 1; unit <= units; ++unit) {
                        std::vector<BoxPin> own;
                        for (std::size_t i = 0; i < pins.size(); ++i) {
                            if (unitOf[i] == unit) own.push_back(pins[i]);
                        }
                        if (own.empty()) {
                            throw ParamError("Unit " + std::to_string(unit) + " has no pins; number the units 1, 2, 3 without a gap");
                        }
                        const SymbolDef box = makeBoxSymbol(name, symbol.prefix, own);
                        for (SymbolPin pin : box.pins) {
                            pin.unit = unit;
                            symbol.pins.push_back(pin);
                        }
                        for (SymbolGraphic graphic : box.graphics) {
                            graphic.unit = unit;
                            symbol.graphics.push_back(graphic);
                        }
                    }
                    // Pins of every unit (a shared supply) hang under the box, hidden: they join by their net name.
                    for (std::size_t i = 0; i < pins.size(); ++i) {
                        if (unitOf[i] != 0) continue;
                        SymbolPin pin;
                        pin.number = pins[i].number;
                        pin.name = pins[i].name;
                        pin.unit = units;  // drawn with the last unit, so that it is on the sheet once
                        pin.at = {0, 0};
                        symbol.pins.push_back(pin);
                    }
                    for (SymbolPin& pin : symbol.pins) {
                        if (pin.at == Point{0, 0} && pin.length == SymbolPin{}.length && pin.unit == units) {
                            // Below the box of the last unit, one grid step apart.
                            Coord lowest = 0;
                            int shared = 0;
                            for (const SymbolPin& other : symbol.pins) {
                                if (other.unit == units && &other != &pin) lowest = std::min(lowest, other.at.y);
                                if (&other < &pin && other.unit == units && other.angle == 90) ++shared;
                            }
                            pin.angle = 90;
                            pin.at = {static_cast<Coord>(shared) * kSchematicGrid, lowest - 3 * kSchematicGrid};
                        }
                    }
                }
                for (const json& entry : args["pins"]) {
                    if (!entry.contains("type") || !entry["type"].is_string()) {
                        continue;
                    }
                    const std::string number = entry["number"].is_string() ? entry["number"].get<std::string>() : entry["number"].dump();
                    for (SymbolPin& pin : symbol.pins) {
                        if (pin.number == number) {
                            pin.type = pinTypeFromName(entry["type"].get<std::string>());
                        }
                    }
                }
                symbol.footprint = text(args, "footprint", "");
                if (args.contains("fields") && args["fields"].is_object()) {
                    for (const auto& [key, value] : args["fields"].items()) {
                        if (value.is_string() && !value.get<std::string>().empty()) {
                            symbol.fields[key] = value.get<std::string>();
                        }
                    }
                }
                symbols[name] = symbol;
                session.ownSymbols.insert(name);
                return json{{"name", name}, {"pins", symbol.pins.size()}, {"units", symbol.units}};
            }});

        add("symbol_import_kicad", {"Import the symbols of a KiCad symbol library (.kicad_sym) into the session "
                                    "library. They are converted to ctrlEDA's own format.",
            {{"path", str("Path of the .kicad_sym file")}}, {"path"}, false, [this](const json& args) {
                json names = json::array();
                try {
                    for (SymbolDef& symbol : io::importKicadSymbols(io::readTextFile(text(args, "path")))) {
                        names.push_back(symbol.name);
                        symbols[symbol.name] = std::move(symbol);
                    }
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                return json{{"imported", names}};
            }});

        add("sch_place", {"Place a part in the schematic. Positions snap to a 1.27 mm grid; X goes right, Y up. "
                          "Returns the part with the positions of its pins, to wire or label them. For a power "
                          "symbol (GND, PWR) the value is the name of the net, for example +3V3.",
            {{"symbol", str("Name of the symbol in the library")}, {"x", num("X in mm")}, {"y", num("Y in mm")},
             {"reference", str("Reference, for example R1. Left out: the next free one for the symbol's prefix.")},
             {"value", str("Value, for example 10k")},
             {"footprint", str("Footprint of the part. Left out: the footprint of the symbol, and for a plain R, C, L, D or LED without one the 0603 chip.")},
             {"rotation", num("0, 90, 180 or 270 degrees counter-clockwise. Default 0.")},
             {"mirror", boolean("Mirror left to right")},
             {"fields", {{"type", "object"}, {"description", "Fields of the part, added to those of the symbol: mpn, manufacturer, "
                                                             "supplier, supplier_pn, datasheet, license or any name of your own"}}},
             {"do_not_place", boolean("The part is not assembled")},
             {"unit", {{"type", "integer"}, {"description", "For a part drawn in several units (gates, halves of a dual op-amp): which one, from 1. "
                                                            "The other units are placed with the same 'reference'."}}}},
            {"symbol", "x", "y"}, true, [this](const json& args) {
                const auto found = symbols.find(text(args, "symbol"));
                if (found == symbols.end()) {
                    throw ToolError("There is no symbol '" + text(args, "symbol") + "'. Use symbol_list, symbol_define or symbol_import_kicad.");
                }
                Schematic& schematic = sch();
                SchSymbol symbol;
                const int units = found->second.units;
                symbol.unit = args.contains("unit") ? args["unit"].get<int>() : 1;
                if (symbol.unit < 1 || symbol.unit > units) {
                    throw ToolError("The symbol '" + found->first + "' has " + std::to_string(units) + " unit(s); 'unit' must be 1 to " + std::to_string(units));
                }
                symbol.symbol = symbolUnit(found->second, symbol.unit);
                // References are counted over all sheets.
                const Schematic all = flattenSchematic(board.schematic);
                symbol.reference = text(args, "reference", all.nextReference(symbol.symbol.prefix));
                // Another unit of a part that is there already shares its reference.
                bool taken = false;
                for (const SchSymbol& other : all.symbols) {
                    if (other.reference == symbol.reference && !other.symbol.power &&
                        !(units > 1 && other.symbol.name == symbol.symbol.name && other.unit != symbol.unit)) {
                        taken = true;
                    }
                }
                if (symbol.reference.empty() || (!symbol.symbol.power && taken)) {
                    throw ToolError("The reference '" + symbol.reference + "' is empty or already used");
                }
                symbol.footprint = symbol.symbol.footprint;
                if (symbol.footprint.empty()) {
                    if (const std::string usual = core::usualFootprint(found->second); library.count(usual)) symbol.footprint = usual;
                }
                symbol.value = symbol.symbol.value;
                symbol.fields = symbol.symbol.fields;  // manufacturer, datasheet, parameters: the part starts with them
                symbol.position = schPoint(number(args, "x"), number(args, "y"));
                if (symbol.symbol.power) {
                    symbol.value = core::groundNetOf(symbol.symbol);
                }
                applySymbolFields(symbol, args);
                if (symbol.symbol.power && symbol.value.empty()) {
                    throw ToolError("A power symbol needs a 'value': the name of its net, for example +3V3");
                }
                schematic.symbols.push_back(symbol);
                return symbolJson(schematic.symbols.back());
            }});

        add("sch_update", {"Move, turn or mirror a part of the schematic, or change its value, footprint and "
                           "fields. Only the given values change. Wires are not moved with it.",
            {{"reference", str("Reference of the part")}, {"x", num("New X in mm")}, {"y", num("New Y in mm")},
             {"rotation", num("0, 90, 180 or 270")}, {"mirror", boolean("Mirror left to right")},
             {"value", str("New value")}, {"footprint", str("New footprint")},
             {"new_reference", str("New reference. The part on the board follows.")},
             {"fields", {{"type", "object"}, {"description", "Fields to set; an empty text removes a field"}}},
             {"do_not_place", boolean("The part is not assembled")}},
            {"reference"}, true, [this](const json& args) {
                SchSymbol& symbol = schSymbolOf(text(args, "reference"));
                if (args.contains("x")) symbol.position.x = schPoint(number(args, "x"), 0).x;
                if (args.contains("y")) symbol.position.y = schPoint(0, number(args, "y")).y;
                if (args.contains("new_reference")) {
                    const std::string name = text(args, "new_reference");
                    if (name.empty() || (name != symbol.reference && flattenSchematic(board.schematic).findSymbol(name) >= 0)) {
                        throw ToolError("The reference '" + name + "' is empty or already used");
                    }
                    const std::string old = symbol.reference;
                    symbol.reference = name;
                    followReference(board, old, name);
                }
                applySymbolFields(symbol, args);
                return symbolJson(symbol);
            }});

        add("sch_remove", {"Remove a part from the schematic.",
            {{"reference", str("Reference of the part")}}, {"reference"}, true, [this](const json& args) {
                const std::string reference = text(args, "reference");
                schSymbolOf(reference);
                sch().symbols.erase(sch().symbols.begin() + sch().findSymbol(reference));
                return json{{"removed", reference}};
            }});

        add("sch_wire", {"Draw a wire through the given points. A wire end on a pin, on another wire or on a "
                         "label joins them; wires that only cross do not join.",
            {{"points", {{"type", "array"}, {"description", "Points [x, y] in mm, at least two"},
                         {"items", {{"type", "array"}, {"items", {{"type", "number"}}}}}}},
             {"bus", boolean("Draw a bus: a thick line for a group of wires. It joins no pins; the signals are named with labels.")},
             {"width", num("Width of its line in mm. Leave out for the width all wires (or buses) have.")},
             {"colour", str("Colour as #rrggbb. Leave out for the colour all wires (or buses) have.")},
             {"stroke", {{"type", "string"}, {"enum", {"solid", "dashed", "dotted"}}, {"description", "Default solid."}}}},
            {"points"}, true, [this](const json& args) {
                const bool bus = args.value("bus", false);
                const SchLine line = lineFrom(args, {});
                const json& points = args["points"];
                if (!points.is_array() || points.size() < 2) {
                    throw ParamError("'points' must hold at least two points");
                }
                std::vector<Point> path;
                for (const json& p : points) {
                    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) {
                        throw ParamError("Every point must be [x, y]");
                    }
                    path.push_back(schPoint(p[0].get<double>(), p[1].get<double>()));
                }
                int added = 0;
                for (std::size_t i = 1; i < path.size(); ++i) {
                    if (!(path[i - 1] == path[i])) {
                        sch().wires.push_back({path[i - 1], path[i], bus, line});
                        ++added;
                    }
                }
                return json{{"wires_added", added}};
            }});

        add("sch_wire_line", {"How wires already drawn look: their width, colour and kind of line. Give the wires by their index in sch_info, or a "
                              "net to change all its wires on this sheet. What is left out stays; width 0 and an empty colour go back to what all wires have.",
            {{"wires", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Indices of wires"}}},
             {"net", str("Name of a net: all its wires on this sheet")},
             {"width", num("Width in mm; 0 = as the other wires")},
             {"colour", str("Colour as #rrggbb; empty = as the other wires")},
             {"stroke", {{"type", "string"}, {"enum", {"solid", "dashed", "dotted"}}}}},
            {}, true, [this](const json& args) {
                Schematic& schematic = sch();
                std::set<int> chosen;
                if (args.contains("wires")) {
                    if (!args["wires"].is_array()) throw ParamError("'wires' must be a list of numbers");
                    for (const json& w : args["wires"]) {
                        if (!w.is_number_integer() || w.get<int>() < 0 || w.get<int>() >= static_cast<int>(schematic.wires.size())) throw ParamError("There is no such wire; see sch_info");
                        chosen.insert(w.get<int>());
                    }
                }
                if (args.contains("net")) {
                    const std::string name = text(args, "net");
                    const std::size_t before = chosen.size();
                    for (const SchNetOnSheet& net : netsOnSheet(board.schematic, sheetPath)) {
                        if (net.name == name) chosen.insert(net.wires.begin(), net.wires.end());
                    }
                    if (chosen.size() == before) throw ToolError("No wire of the net '" + name + "' is on this sheet");
                }
                if (chosen.empty()) throw ParamError("Give 'wires' or 'net'");
                for (int w : chosen) {
                    SchLine& line = schematic.wires[static_cast<std::size_t>(w)].line;
                    line = lineFrom(args, line);
                }
                return json{{"changed", chosen.size()}};
            }});

        add("sch_label", {"Put a net name on a wire or a pin, or change one (index). Everything with the same name is one "
                          "net, even without a line between. A plain name is known on its own sheet and is written on the "
                          "wire; a global one is the same net on every sheet and stands on a flag; a hierarchical one takes "
                          "the signal out of its sheet to the pin of the same name on the sheet's box one sheet up.",
            {{"net", str("Name of the net")}, {"x", num("X in mm")}, {"y", num("Y in mm")},
             {"kind", {{"type", "string"}, {"enum", {"plain", "global", "hierarchical"}}, {"description", "Default plain."}}},
             {"global", boolean("Same as kind global.")},
             {"shape", {{"type", "string"}, {"enum", {"input", "output", "bidirectional", "tristate", "passive"}},
                        {"description", "What the signal does, drawn as the ends of a global or hierarchical name: an input points at "
                                        "its wire, an output away. Default bidirectional."}}},
             {"direction", {{"type", "string"}, {"enum", {"auto", "right", "up", "left", "down"}},
                            {"description", "The way the name runs from its place. Default auto: away from the part or the wire it ends."}}},
             {"index", integer("Change the net name with this index (from sch_info) instead of putting a new one; what is left out stays.")}},
            {}, true, [this](const json& args) {
                Schematic& schematic = sch();
                const bool change = args.contains("index");
                SchLabel label;
                if (change) {
                    const int index = args["index"].get<int>();
                    if (index < 0 || index >= static_cast<int>(schematic.labels.size())) throw ToolError("No net name with this index on this sheet");
                    label = schematic.labels[static_cast<std::size_t>(index)];
                } else if (!args.contains("net") || !args.contains("x") || !args.contains("y")) {
                    throw ParamError("'net', 'x' and 'y' are needed for a new net name");
                }
                if (args.contains("net")) label.net = text(args, "net");
                if (label.net.empty()) throw ParamError("'net' must not be empty");
                if (args.contains("x") || args.contains("y")) {
                    label.at = schPoint(args.contains("x") ? number(args, "x") : toMm(label.at.x), args.contains("y") ? number(args, "y") : toMm(label.at.y));
                }
                if (args.contains("global")) label.global = args["global"].get<bool>(), label.hierarchical = label.hierarchical && !label.global;
                if (args.contains("kind")) {
                    const std::string kind = text(args, "kind");
                    if (kind != "plain" && kind != "global" && kind != "hierarchical") throw ParamError("'kind' must be plain, global or hierarchical");
                    label.global = kind == "global";
                    label.hierarchical = kind == "hierarchical";
                }
                if (args.contains("shape") && !labelShapeNamed(text(args, "shape"), label.shape)) throw ParamError("Unknown 'shape'");
                if (args.contains("direction")) {
                    const std::string way = text(args, "direction");
                    label.rotation = way == "right" ? 0 : way == "up" ? 90 : way == "left" ? 180 : way == "down" ? 270 : -1;
                    if (way != "auto" && label.rotation < 0) throw ParamError("'direction' must be auto, right, up, left or down");
                }
                if (change) {
                    schematic.labels[static_cast<std::size_t>(args["index"].get<int>())] = label;
                } else {
                    schematic.labels.push_back(label);
                }
                return json{{"labels", schematic.labels.size()}};
            }});

        add("sch_image", {"Put a picture (PNG or JPEG) on the sheet: a logo, a photo, a drawing. It is no part of the circuit "
                          "and is kept inside the project file.",
            {{"path", str("The picture file")}, {"data", str("Or the picture's bytes in Base64")},
             {"x", num("X of its lower left corner in mm")}, {"y", num("Y of it")},
             {"width", num("Width on the paper in mm; the height follows. Leave out for the size the file says (300 dpi when it says none).")}},
            {"x", "y"}, true, [this](const json& args) {
                std::string bytes;
                if (args.contains("path")) {
                    std::ifstream file(text(args, "path"), std::ios::binary);
                    if (!file) throw ToolError("The file '" + text(args, "path") + "' cannot be read");
                    bytes.assign(std::istreambuf_iterator<char>(file), {});
                } else if (args.contains("data")) {
                    bytes = fromBase64(text(args, "data"));
                }
                SchImage image = makeImage(bytes, schPoint(number(args, "x"), number(args, "y")));
                if (image.data.empty()) throw ToolError("This is no PNG or JPEG picture");
                if (args.contains("width")) {
                    const double width = number(args, "width");
                    if (width <= 0) throw ParamError("'width' must be more than 0");
                    image.height = static_cast<Coord>(std::llround(static_cast<double>(image.height) * fromMm(width) / static_cast<double>(image.width)));
                    image.width = fromMm(width);
                }
                sch().images.push_back(image);
                return json{{"index", sch().images.size() - 1}, {"width", toMm(image.width)}, {"height", toMm(image.height)}};
            }});

        add("sch_table", {"Put a table on the sheet (revisions, pin list, settings), or change one (index). It is no part of the circuit.",
            {{"cells", {{"type", "array"}, {"description", "Rows of cells: [[\"Rev\", \"Date\"], [\"A\", \"2026-12-12\"]]"}}},
             {"x", num("X of its upper left corner in mm")}, {"y", num("Y of it")},
             {"columns", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Width of each column in mm. Default: by the longest text."}}},
             {"row_height", num("Height of the rows in mm. Default 5.08.")},
             {"text_size", num("Height of the letters in mm. Default 1.27.")},
             {"header", boolean("The first row in bold. Default true.")},
             {"align", {{"type", "array"}, {"items", {{"type", "string"}}},
                        {"description", "How each row lines up its cells, a letter per cell: l left, c middle, r right (\"lcr\"). Default: all to the left."}}},
             {"merge", {{"type", "array"}, {"items", {{"type", "array"}, {"items", {{"type", "integer"}}}}},
                        {"description", "Cells to join, each [row, column, rows, columns] counted from 0: [[0, 0, 1, 3]] joins the first three cells of the first row. "
                                        "[row, column, 1, 1] splits a joined cell again."}}},
             {"index", integer("Change the table with this index instead of putting a new one.")}},
            {}, true, [this](const json& args) {
                Schematic& schematic = sch();
                SchTable table;
                const bool change = args.contains("index");
                if (change) {
                    const int index = args["index"].get<int>();
                    if (index < 0 || index >= static_cast<int>(schematic.tables.size())) throw ToolError("No table with this index on this sheet");
                    table = schematic.tables[static_cast<std::size_t>(index)];
                } else if (!args.contains("cells") || !args.contains("x") || !args.contains("y")) {
                    throw ParamError("'cells', 'x' and 'y' are needed for a new table");
                }
                if (args.contains("x") || args.contains("y")) {
                    table.at = schPoint(args.contains("x") ? number(args, "x") : toMm(table.at.x), args.contains("y") ? number(args, "y") : toMm(table.at.y));
                }
                if (args.contains("text_size")) table.textSize = fromMm(number(args, "text_size"));
                if (args.contains("header")) table.header = args["header"].get<bool>();
                if (args.contains("cells")) {
                    if (!args["cells"].is_array() || args["cells"].empty()) throw ParamError("'cells' must be a list of rows");
                    std::size_t columns = 1;
                    for (const json& row : args["cells"]) {
                        if (!row.is_array()) throw ParamError("each row of 'cells' must be a list");
                        columns = std::max(columns, row.size());
                    }
                    table.cells.clear();
                    table.resize(static_cast<int>(args["cells"].size()), static_cast<int>(columns));
                    for (std::size_t r = 0; r < args["cells"].size(); ++r) {
                        for (std::size_t c = 0; c < args["cells"][r].size(); ++c) {
                            const json& cell = args["cells"][r][c];
                            table.cells[r][c] = cell.is_string() ? cell.get<std::string>() : cell.dump();
                        }
                    }
                    if (!args.contains("columns")) {
                        // As wide as the longest text of the column and a little more.
                        for (std::size_t c = 0; c < columns; ++c) {
                            Coord widest = 0;
                            for (const auto& row : table.cells) widest = std::max(widest, textWidth(row[c], table.textSize));
                            table.columns[c] = std::max<Coord>(5'080'000, (widest + table.textSize * 2 + 1'270'000) / 1'270'000 * 1'270'000);
                        }
                    }
                }
                if (args.contains("columns")) {
                    const json& widths = args["columns"];
                    for (std::size_t c = 0; c < std::min(widths.size(), table.columns.size()); ++c) {
                        if (!widths[c].is_number() || widths[c].get<double>() <= 0) throw ParamError("each column width must be more than 0");
                        table.columns[c] = fromMm(widths[c].get<double>());
                    }
                }
                if (args.contains("align")) {
                    if (!args["align"].is_array()) throw ParamError("'align' must be a list of strings");
                    table.align.clear();
                    for (const json& row : args["align"]) {
                        if (!row.is_string() || row.get<std::string>().find_first_not_of("lcr") != std::string::npos) throw ParamError("each row of 'align' is made of l, c and r");
                        table.align.push_back(row.get<std::string>());
                    }
                }
                for (const json& m : args.value("merge", json::array())) {
                    if (!m.is_array() || m.size() != 4 || !std::all_of(m.begin(), m.end(), [](const json& v) { return v.is_number_integer(); })) {
                        throw ParamError("each join of 'merge' is [row, column, rows, columns]");
                    }
                    if (!table.merge(m[0].get<int>(), m[1].get<int>(), m[2].get<int>(), m[3].get<int>())) throw ParamError("a join of 'merge' reaches out of the table");
                }
                if (args.contains("row_height")) {
                    if (number(args, "row_height") <= 0) throw ParamError("'row_height' must be more than 0");
                    for (Coord& row : table.rows) row = fromMm(number(args, "row_height"));
                }
                if (change) {
                    schematic.tables[static_cast<std::size_t>(args["index"].get<int>())] = table;
                } else {
                    schematic.tables.push_back(table);
                }
                return json{{"tables", schematic.tables.size()}, {"width", toMm(table.width())}, {"height", toMm(table.height())}};
            }});

        add("sch_simulate", {"Simulate the schematic with ngspice (it must be installed): the operating point, a DC sweep of a "
                             "source, the frequency response (AC) or the course in time (transient). The parts need SPICE "
                             "values: a source gets the field spice_model, for example \"DC 5\" or \"DC 0 AC 1 PULSE(0 5 0 1n 1n 1m 2m)\". "
                             "Returns the values of the probes; long results are thinned to about 'max_points'.",
            {{"analysis", {{"type", "string"}, {"enum", {"op", "dc", "ac", "tran"}}}},
             {"source", str("dc: the source swept, for example V1")},
             {"start", either("dc: from (V); ac: from (Hz). SPICE numbers: 10, 1k, 2.2meg")},
             {"stop", either("dc: to; ac: to (Hz); tran: up to (s), for example 1m")},
             {"step", either("dc: the step; tran: the step in time, for example 1u")},
             {"points", integer("ac: points per decade. Default 20.")},
             {"probes", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Nets (OUT) or what ngspice writes (i(V1)). Default: all."}}},
             {"max_points", integer("At most this many points come back. Default 200.")},
             {"sweep", {{"type", "object"},
                        {"description", "Run again for each value of one part: {part: R1, start, stop, step} or {part, start, stop, per_decade}. "
                                        "Every probe comes back once for each run, named '<probe> [R1=1k]'."}}},
             {"monte_carlo", {{"type", "object"},
                              {"description", "Run again with the resistors, capacitors and inductors varied within their tolerance (field "
                                              "'tolerance', else this one): {runs: 20, tolerance: 0.05, seed: 1, gaussian: false}. The first run is nominal."}}},
             {"ngspice", str("Path of ngspice when it is not found on its own")}},
            {"analysis"}, false, [this](const json& args) {
                io::SimAnalysis analysis;
                const std::string kind = text(args, "analysis");
                analysis.kind = kind == "dc" ? io::SimAnalysis::Kind::Dc : kind == "ac" ? io::SimAnalysis::Kind::Ac : kind == "tran" ? io::SimAnalysis::Kind::Tran
                                                                                                                       : io::SimAnalysis::Kind::Op;
                const auto value = [&](const char* key, double otherwise) {
                    if (!args.contains(key)) return otherwise;
                    double read = 0;
                    const std::string written = args[key].is_string() ? args[key].get<std::string>() : args[key].dump();
                    if (!io::spiceNumber(written, read)) throw ParamError(std::string("'") + key + "' is no number");
                    return read;
                };
                analysis.source = args.value("source", std::string());
                analysis.start = value("start", analysis.kind == io::SimAnalysis::Kind::Ac ? 10 : 0);
                analysis.stop = value("stop", 0);
                analysis.step = value("step", 0);
                analysis.points = args.value("points", 20);
                if (analysis.kind == io::SimAnalysis::Kind::Dc && (analysis.source.empty() || analysis.step == 0)) throw ParamError("dc needs 'source' and 'step'");
                if (analysis.kind == io::SimAnalysis::Kind::Ac && analysis.stop <= analysis.start) throw ParamError("ac needs 'stop' above 'start'");
                if (analysis.kind == io::SimAnalysis::Kind::Tran && (analysis.step <= 0 || analysis.stop <= analysis.step)) throw ParamError("tran needs 'step' and a longer 'stop'");
                std::vector<std::string> probes;
                for (const json& probe : args.value("probes", json::array())) probes.push_back(probe.get<std::string>());
                std::vector<io::SimRun> runs;
                try {
                    if (args.contains("sweep")) {
                        const json& sweep = args["sweep"];
                        if (!sweep.is_object()) throw ParamError("'sweep' is an object");
                        const auto in = [&](const char* key, double otherwise) {
                            if (!sweep.contains(key)) return otherwise;
                            double read = 0;
                            const std::string written = sweep[key].is_string() ? sweep[key].get<std::string>() : sweep[key].dump();
                            if (!io::spiceNumber(written, read)) throw ParamError(std::string("'sweep.") + key + "' is no number");
                            return read;
                        };
                        const std::string part = sweep.value("part", std::string());
                        if (part.empty()) throw ParamError("'sweep' needs 'part'");
                        runs = io::parameterSweep(part, in("start", 0), in("stop", 0), in("step", 0), sweep.value("per_decade", 0));
                    } else if (args.contains("monte_carlo")) {
                        const json& mc = args["monte_carlo"];
                        if (!mc.is_object()) throw ParamError("'monte_carlo' is an object");
                        runs = io::monteCarlo(board.schematic, mc.value("runs", 20), mc.value("tolerance", 0.05), mc.value("seed", 1u), mc.value("gaussian", false));
                    }
                } catch (const std::invalid_argument& wrong) {
                    throw ParamError(wrong.what());
                }
                const io::SimResult result = runs.empty() ? io::runSimulation(board.schematic, analysis, probes, args.value("ngspice", std::string()), board.name)
                                                          : io::runSimulations(board.schematic, analysis, probes, runs, args.value("ngspice", std::string()), board.name);
                if (!result.error.empty()) {
                    std::string said;
                    std::istringstream lines(result.log);
                    for (std::string line; std::getline(lines, line);) {
                        if (line.find("rror") != std::string::npos || line.find("unknown") != std::string::npos) said += "\n" + line;
                    }
                    throw ToolError(result.error + said);
                }
                const std::size_t most = static_cast<std::size_t>(std::max(2, args.value("max_points", 200)));
                const std::size_t every = std::max<std::size_t>(1, (result.points() + most - 1) / most);
                json values = json::object();
                for (std::size_t v = 0; v < result.names.size(); ++v) {
                    json column = json::array();
                    for (std::size_t i = 0; i < result.points(); i += every) {
                        if (result.complex && v > 0) {
                            column.push_back({{"db", 20 * std::log10(std::max(1e-30, std::hypot(result.real[v][i], result.imag[v][i])))},
                                              {"deg", std::atan2(result.imag[v][i], result.real[v][i]) * 57.29577951308232}});
                        } else {
                            column.push_back(result.real[v][i]);
                        }
                    }
                    values[result.names[v]] = column;
                }
                json answer{{"plot", result.plot}, {"points", result.points()}, {"values", values}};
                if (!runs.empty()) {
                    json list = json::array();
                    for (const io::SimRun& run : runs) list.push_back({{"label", run.label}, {"values", run.values}});
                    answer["runs"] = list;
                }
                return answer;
            }});

        add("sch_spice_model", {"The SPICE models the program knows (diodes, LEDs, Zener diodes, transistors, MOSFETs, an op-amp), or one of "
                                "them given to a part of the schematic: its fields spice_model and spice_lib are set, and spice_pins from "
                                "the names of its pins (A K, C B E, D G S, + - OUT V+ V-) when they tell the order.",
            {{"reference", str("The part to give the model; without it the models are listed")},
             {"model", str("The name of the model, as the list gives it (1N4148, 2N7002, OPAMP_IDEAL ...)")}},
            {}, true, [this](const json& args) {
                if (!args.contains("reference")) {
                    json list = json::array();
                    for (const io::SpiceLibraryModel& model : io::spiceLibrary())
                        list.push_back({{"name", model.name}, {"kind", model.kind}, {"nodes", model.pins}, {"note", model.note}});
                    return json{{"models", list}};
                }
                const io::SpiceLibraryModel* model = io::findSpiceModel(text(args, "model"));
                if (!model) throw ToolError("There is no model '" + text(args, "model") + "'; call without a reference for the list");
                const std::string reference = text(args, "reference");
                int given = 0;
                const std::function<void(Schematic&)> give = [&](Schematic& sheet) {
                    for (SchSymbol& symbol : sheet.symbols) {
                        if (symbol.reference == reference) io::useSpiceModel(symbol, *model), ++given;
                    }
                    for (Schematic& child : sheet.children) give(child);
                };
                give(board.schematic);
                if (given == 0) throw ToolError("There is no part '" + reference + "' on the schematic");
                const SchSymbol* first = nullptr;
                const std::function<void(const Schematic&)> find = [&](const Schematic& sheet) {
                    for (const SchSymbol& symbol : sheet.symbols) {
                        if (!first && symbol.reference == reference) first = &symbol;
                    }
                    for (const Schematic& child : sheet.children) find(child);
                };
                find(board.schematic);
                const auto field = [&](const char* name) {
                    const auto found = first->fields.find(name);
                    return found == first->fields.end() ? std::string() : found->second;
                };
                return json{{"reference", reference}, {"model", model->name}, {"units", given}, {"spice_pins", field("spice_pins")}, {"spice_primitive", field("spice_primitive")}};
            }});

        add("transistor_losses", {"The losses of a transistor switching in a half bridge and the temperature of its junction, from the "
                                  "datasheet values in the fields of a part of the schematic (RDS(on) max, QG, QGS, QGD, QOSS, RthJC, "
                                  "Thermal Foster JC - the EPC parts have them; QRR for the body diode of a silicon MOSFET) or given in "
                                  "'fields'. Conduction, switching (by the gate charges and the gate current), output charge, reverse "
                                  "recovery of the opposite diode, dead time and gate drive; the steady junction "
                                  "temperature with RDS(on) rising with it, and how the junction warms up. Estimates, not a simulation.",
            {{"reference", str("A part of the schematic, on any sheet, for example Q1")},
             {"fields", {{"type", "object"}, {"description", "Values to use in place of (or without) the part's fields, as the fields write them: {\"RDS(on) max\": \"7 mOhm\", \"QG\": \"6 nC\"...}"}}},
             {"bus_voltage", num("V switched. Default 48.")}, {"current", num("A through the transistor while it conducts. Default 10.")},
             {"duty", num("The part of the period it conducts, 0..1. Default 0.5.")}, {"frequency", num("Hz. Default 500000.")},
             {"gate_voltage", num("V of the driver. Default 5.")}, {"plateau", num("V, the Miller plateau. Default 2.5.")},
             {"gate_resistance", num("Ohms in the gate loop. Default 2.")}, {"dead_time", num("s per edge. Default 10e-9.")},
             {"reverse_drop", num("V conducting backwards in the dead time. Default 2.")}, {"ambient", num("°C. Default 25.")},
             {"rth_case_ambient", num("K/W from the case or the board under it to the air. Default 20.")},
             {"rds_rise", num("Rise of RDS(on) per K above 25 °C. Default 0.005.")},
             {"hard_switched", boolean("It switches on against the bus (control switch); false: at no voltage (synchronous switch). Default true.")}},
            {}, false, [this](const json& args) {
                std::map<std::string, std::string> fields;
                std::string reference = args.value("reference", std::string());
                if (!reference.empty()) {
                    const SchSymbol* found = nullptr;
                    std::function<void(const Schematic&)> look = [&](const Schematic& sheet) {
                        for (const SchSymbol& symbol : sheet.symbols) {
                            if (symbol.reference == reference) found = &symbol;
                        }
                        for (const Schematic& child : sheet.children) {
                            if (!found) look(child);
                        }
                    };
                    look(board.schematic);
                    if (!found) throw ToolError("The schematic has no part " + reference);
                    fields = found->symbol.fields;
                    for (const auto& [key, value] : found->fields) fields[key] = value;
                }
                if (args.contains("fields") && args["fields"].is_object()) {
                    for (const auto& [key, value] : args["fields"].items()) fields[key] = value.is_string() ? value.get<std::string>() : value.dump();
                }
                if (fields.empty()) throw ParamError("Give 'reference' or 'fields'");
                std::vector<std::string> missing;
                const core::loss::Transistor transistor = core::loss::transistorFrom(fields, &missing);
                core::loss::Operation op;
                const auto set = [&](const char* key, double& into) {
                    if (args.contains(key) && args[key].is_number()) into = args[key].get<double>();
                };
                set("bus_voltage", op.busVoltage);
                set("current", op.current);
                set("duty", op.duty);
                set("frequency", op.frequency);
                set("gate_voltage", op.gateVoltage);
                set("plateau", op.plateau);
                set("gate_resistance", op.gateResistance);
                set("dead_time", op.deadTime);
                set("reverse_drop", op.reverseDrop);
                set("ambient", op.ambient);
                set("rth_case_ambient", op.rthCaseAmbient);
                set("rds_rise", op.rdsRise);
                op.hardSwitched = args.value("hard_switched", true);
                const core::loss::Losses l = core::loss::losses(transistor, op);
                const auto w = [](double watts) { return std::round(watts * 1e4) / 1e4; };
                json heating = json::array();
                for (const auto& [s, t] : l.heating) {
                    // One point a decade is enough to read.
                    const double decade = std::log10(s);
                    if (std::abs(decade - std::round(decade)) < 1e-9) heating.push_back({{"s", s}, {"junction_c", std::round(t * 10) / 10}});
                }
                json result = {{"part", transistor.name.empty() ? reference : transistor.name},
                               {"losses_w", {{"conduction", w(l.conduction)}, {"turn_on", w(l.turnOn)}, {"turn_off", w(l.turnOff)},
                                             {"output_charge", w(l.outputCharge)}, {"dead_time", w(l.deadTime)},
                                             {"reverse_recovery", w(l.reverseRecovery)}, {"total", w(l.total)}}},
                               {"gate_drive_w", w(l.gateDrive)},
                               {"switching_ns", {{"turn_on", std::round(l.riseTime * 1e11) / 100}, {"turn_off", std::round(l.fallTime * 1e11) / 100}}},
                               {"rds_on_hot_mohm", std::round(l.rdsHot * 1e5) / 100},
                               {"junction_c", std::round(l.junction * 10) / 10}, {"case_c", std::round(l.caseTemperature * 10) / 10},
                               {"settles", l.converged}, {"heating", heating}};
                if (!missing.empty()) result["missing_fields"] = missing;
                if (transistor.voltage > 0 && op.busVoltage > 0.8 * transistor.voltage) result["warning"] = "The bus is above 80 % of the transistor's voltage rating";
                return result;
            }});

        add("inverter_losses", {"The losses of the IGBTs and diodes of a three-phase inverter with sine modulation (a motor drive, an "
                                "IPM) and their temperatures, from the datasheet values in the fields of a part of the schematic or "
                                "given in 'fields': VCE(sat) ('1.65 V at 15 A'), VCE0 (the knee, else 2/3 of VCE(sat)), VF, VF0, Eon, "
                                "Eoff, Err ('0.45 mJ at 300 V, 15 A'), RthJC and RthJC diode (K/W per switch). Conduction by the "
                                "forward lines averaged over the output period, switching and recovery energies scaled by bus voltage "
                                "and current; per switch and for all six, the case and junction temperatures. Estimates, not a simulation.",
            {{"reference", str("A part of the schematic, on any sheet, for example U12")},
             {"fields", {{"type", "object"}, {"description", "Values to use in place of (or without) the part's fields, as the fields write them"}}},
             {"bus_voltage", num("V of the DC bus. Default 300.")}, {"current", num("A RMS of the phase current. Default 10.")},
             {"frequency", num("Hz of the switching. Default 10000.")},
             {"modulation", num("The peak phase voltage over half the bus, 0..1.15. Default 0.9.")},
             {"power_factor", num("cos phi of the load. Default 0.85.")}, {"ambient", num("°C. Default 40.")},
             {"rth_case_ambient", num("K/W from the case to the air (heat sink and paste). Default 0.5.")},
             {"case_shared", boolean("All six switches warm one case (an IPM, a six-pack). Default true; false: one switch alone.")}},
            {}, false, [this](const json& args) {
                std::map<std::string, std::string> fields;
                const std::string reference = args.value("reference", std::string());
                if (!reference.empty()) {
                    const SchSymbol* found = nullptr;
                    std::function<void(const Schematic&)> look = [&](const Schematic& sheet) {
                        for (const SchSymbol& symbol : sheet.symbols) {
                            if (symbol.reference == reference) found = &symbol;
                        }
                        for (const Schematic& child : sheet.children) {
                            if (!found) look(child);
                        }
                    };
                    look(board.schematic);
                    if (!found) throw ToolError("The schematic has no part " + reference);
                    fields = found->symbol.fields;
                    for (const auto& [key, value] : found->fields) fields[key] = value;
                }
                if (args.contains("fields") && args["fields"].is_object()) {
                    for (const auto& [key, value] : args["fields"].items()) fields[key] = value.is_string() ? value.get<std::string>() : value.dump();
                }
                if (fields.empty()) throw ParamError("Give 'reference' or 'fields'");
                std::vector<std::string> missing;
                const core::loss::Igbt igbt = core::loss::igbtFrom(fields, &missing);
                core::loss::Inverter op;
                const auto set = [&](const char* key, double& into) {
                    if (args.contains(key) && args[key].is_number()) into = args[key].get<double>();
                };
                set("bus_voltage", op.busVoltage);
                set("current", op.current);
                set("frequency", op.frequency);
                set("modulation", op.modulation);
                set("power_factor", op.powerFactor);
                set("ambient", op.ambient);
                set("rth_case_ambient", op.rthCaseAmbient);
                op.caseShared = args.value("case_shared", true);
                const core::loss::InverterLosses l = core::loss::inverterLosses(igbt, op);
                const auto w = [](double watts) { return std::round(watts * 1e3) / 1e3; };
                const auto c = [](double celsius) { return std::round(celsius * 10) / 10; };
                json result = {{"part", igbt.name.empty() ? reference : igbt.name},
                               {"per_switch_w", {{"igbt_conduction", w(l.igbtConduction)}, {"igbt_switching", w(l.igbtSwitching)},
                                                 {"diode_conduction", w(l.diodeConduction)}, {"diode_recovery", w(l.diodeRecovery)},
                                                 {"igbt", w(l.igbt)}, {"diode", w(l.diode)}, {"switch", w(l.perSwitch)}}},
                               {"total_w", w(l.total)}, {"peak_current_a", std::round(l.peak * 100) / 100},
                               {"case_c", c(l.caseTemperature)}, {"igbt_junction_c", c(l.igbtJunction)}, {"diode_junction_c", c(l.diodeJunction)},
                               {"efficiency", std::round(l.efficiency * 10000) / 10000}, {"settles", l.converged}};
                if (!missing.empty()) result["missing_fields"] = missing;
                if (igbt.voltage > 0 && op.busVoltage > 0.8 * igbt.voltage) result["warning"] = "The bus is above 80 % of the voltage rating";
                if (igbt.current > 0 && l.peak > igbt.current) result["warning_current"] = "The peak current is above the current rating";
                return result;
            }});

        add("sch_draw", {"Draw on the sheet something that is no part of the circuit: a line, a frame around a block, a circle.",
            {{"kind", {{"type", "string"}, {"enum", {"line", "rect", "circle", "arc", "polygon"}}}},
             {"bow", num("arc: the height of the bow over the line from the start to the end in mm, positive to the left of that way")},
             {"points", {{"type", "array"}, {"description", "polygon: its corners [[x, y], ...] in mm, three at least; x1 and y1 are not needed"}}},
             {"stroke", {{"type", "string"}, {"enum", {"dashed", "solid", "dotted"}}, {"description", "How the line is drawn. Default dashed."}}},
             {"colour", str("Colour of the line as #rrggbb. Leave out for the colour of the notes.")},
             {"width", num("Width of the line in mm. Default 0.2.")},
             {"filled", boolean("rect, circle, polygon: filled lightly. Default false.")},
             {"x1", num("X of the start, of one corner or of the middle of the circle, in mm")}, {"y1", num("Y of it")},
             {"x2", num("X of the end or of the opposite corner (line, rect)")}, {"y2", num("Y of it")},
             {"radius", num("Radius of the circle in mm")}},
            {"kind"}, true, [this](const json& args) {
                const std::string kind = text(args, "kind");
                SymbolGraphic drawing;
                if (kind != "polygon") drawing.a = schPoint(number(args, "x1"), number(args, "y1"));
                if (kind == "polygon") {
                    drawing.kind = SymbolGraphic::Kind::Polygon;
                    if (!args.contains("points") || !args["points"].is_array() || args["points"].size() < 3) throw ToolError("A polygon needs 'points' with at least three corners");
                    for (const json& p : args["points"]) {
                        if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) throw ToolError("Every corner must be [x, y]");
                        drawing.points.push_back(schPoint(p[0].get<double>(), p[1].get<double>()));
                    }
                    drawing.a = drawing.points.front();
                } else if (kind == "circle") {
                    drawing.kind = SymbolGraphic::Kind::Circle;
                    drawing.radius = length(args, "radius");
                    if (drawing.radius <= 0) throw ParamError("'radius' must be more than 0");
                } else if (kind == "line" || kind == "rect") {
                    drawing.kind = kind == "line" ? SymbolGraphic::Kind::Line : SymbolGraphic::Kind::Rect;
                    drawing.b = schPoint(number(args, "x2"), number(args, "y2"));
                    if (drawing.a == drawing.b) throw ToolError("The two points are the same: nothing to draw");
                } else if (kind == "arc") {
                    drawing.kind = SymbolGraphic::Kind::Arc;
                    drawing.b = schPoint(number(args, "x2"), number(args, "y2"));
                    drawing.radius = fromMm(number(args, "bow"));
                    if (drawing.a == drawing.b || drawing.radius == 0) throw ToolError("An arc needs two different ends and a bow other than 0");
                } else {
                    throw ParamError("'kind' must be line, rect, circle, arc or polygon");
                }
                const std::string stroke = text(args, "stroke", "dashed");
                if (stroke != "dashed" && stroke != "solid" && stroke != "dotted") throw ParamError("'stroke' must be dashed, solid or dotted");
                drawing.stroke = stroke == "solid" ? SymbolGraphic::Stroke::Solid : stroke == "dotted" ? SymbolGraphic::Stroke::Dotted : SymbolGraphic::Stroke::Default;
                if (args.contains("width")) drawing.width = fromMm(number(args, "width"));
                drawing.filled = args.value("filled", false) && (kind == "rect" || kind == "circle" || kind == "polygon");
                if (args.contains("colour")) {
                    drawing.colour = text(args, "colour");
                    const bool hex = drawing.colour.size() == 7 && drawing.colour[0] == '#' && drawing.colour.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos;
                    if (!drawing.colour.empty() && !hex) throw ParamError("'colour' must be like #1e90ff");
                }
                sch().drawings.push_back(drawing);
                return json{{"drawings", sch().drawings.size()}};
            }});

        add("sch_text", {"Write a note on the sheet: a title of a block, a remark. It has no part in the nets.",
            {{"text", str("The note")}, {"x", num("X in mm")}, {"y", num("Y in mm")},
             {"size", num("Height of the letters in mm. Default 1.8.")},
             {"rotation", num("0 or 90 degrees. Default 0.")}, {"bold", boolean("Bold letters")}, {"italic", boolean("Slanted letters")}},
            {"text", "x", "y"}, true, [this](const json& args) {
                SchText note;
                note.text = text(args, "text");
                if (note.text.empty()) {
                    throw ParamError("'text' must not be empty");
                }
                note.at = schPoint(number(args, "x"), number(args, "y"));
                note.size = fromMm(std::clamp(number(args, "size", 1.8), 0.5, 20.0));
                note.rotation = whole(args, "rotation", 0) == 90 ? 90 : 0;
                note.bold = args.value("bold", false);
                note.italic = args.value("italic", false);
                sch().texts.push_back(note);
                return json{{"texts", sch().texts.size()}};
            }});

        add("board_find", {"Find a text on the board: footprints by reference, value, footprint name or a field; nets by name and "
                           "their vias and tracks (the tracks by route: one entry for tracks laid one after another, with their "
                           "length); tracks also by a copper layer named in full (B.Cu) or by their width in mm (0.25); texts drawn on the board; other drawings by "
                           "what they are (line, arc, circle, polygon) or by their layer (F.SilkS, Dwgs.User). Changes nothing; see board_replace_text.",
            {{"text", str("What to look for")},
             {"match_case", boolean("Capital and small letters are told apart. Default false.")},
             {"whole", boolean("The whole text must be the same, not a part of it. Default false.")}},
            {"text"}, false, [this](const json& args) {
                const std::string what = text(args, "text");
                if (what.empty()) throw ToolError("'text' must not be empty");
                const bool matchCase = args.value("match_case", false), whole = args.value("whole", false);
                json footprints = json::array(), nets = json::array(), vias = json::array(), texts = json::array(), drawings = json::array();
                for (int index : findFootprints(board, what, matchCase, whole)) {
                    const Footprint& part = board.footprints[static_cast<std::size_t>(index)];
                    footprints.push_back({{"reference", part.reference}, {"value", part.value}, {"footprint", part.name}, {"at", mmPoint(part.position)}});
                }
                for (int net : findNets(board, what, matchCase, whole)) nets.push_back(board.nets[static_cast<std::size_t>(net)].name);
                for (int index : findVias(board, what, matchCase, whole)) {
                    const Via& via = board.vias[static_cast<std::size_t>(index)];
                    vias.push_back({{"index", index}, {"net", board.nets[static_cast<std::size_t>(via.net)].name}, {"at", mmPoint(via.position)}});
                    if (!viaIsThrough(board, via)) vias.back()["layers"] = {board.layerName(viaFirstLayer(board, via)), board.layerName(viaLastLayer(board, via))};
                }
                json routes = json::array();
                for (const std::vector<int>& route : tracksByRoute(board, findTracks(board, what, matchCase, whole))) {
                    if (routes.size() >= 500) break;
                    double length = 0;
                    std::set<int> layers;
                    for (int index : route) {
                        const Track& track = board.tracks[static_cast<std::size_t>(index)];
                        length += core::trackLength(track);
                        layers.insert(track.layer);
                    }
                    json names = json::array();
                    for (int layer : layers) names.push_back(board.layerName(layer));
                    const Track& first = board.tracks[static_cast<std::size_t>(route.front())];
                    routes.push_back({{"net", board.nets[static_cast<std::size_t>(first.net)].name}, {"layers", names}, {"tracks", route.size()},
                                      {"length", std::round(length / 1e3) / 1e3}, {"at", mmPoint(first.a)}, {"first_index", route.front()}});
                }
                for (int index : findBoardTexts(board, what, matchCase, whole)) {
                    const FootprintGraphic& drawing = board.drawings[static_cast<std::size_t>(index)];
                    texts.push_back({{"index", index}, {"text", drawing.text}, {"layer", drawLayerName(drawing.layer, drawing.back)}, {"at", mmPoint(drawing.a)}});
                }
                for (int index : findBoardDrawings(board, what, matchCase, whole)) {
                    const FootprintGraphic& drawing = board.drawings[static_cast<std::size_t>(index)];
                    drawings.push_back({{"index", index}, {"kind", boardDrawingKind(drawing)}, {"layer", drawLayerName(drawing.layer, drawing.back)}});
                }
                return json{{"footprints", footprints}, {"nets", nets}, {"vias", vias}, {"routes", routes}, {"texts", texts}, {"drawings", drawings}};
            }});

        add("board_replace_text", {"Put another text in place of one in the texts drawn on the board itself. The values and fields of "
                                   "parts are not changed here: they come from the schematic (sch_find with 'replace'). A text is never left empty.",
            {{"text", str("What to look for")}, {"replace", str("What to put in its place")},
             {"match_case", boolean("Capital and small letters are told apart. Default false.")},
             {"whole", boolean("The whole text must be the same, not a part of it. Default false.")}},
            {"text", "replace"}, true, [this](const json& args) {
                const std::string what = text(args, "text");
                if (what.empty()) throw ToolError("'text' must not be empty");
                return json{{"replaced", replaceBoardTexts(board, what, text(args, "replace"), args.value("match_case", false), args.value("whole", false))}};
            }});

        add("sch_find", {"Find a text on all sheets of the schematic: in references, values, net names and notes. With "
                         "'replace', put another text in its place everywhere it was found (net names also in the pins of sheet boxes).",
            {{"text", str("What to look for")},
             {"replace", str("What to put in its place. Leave out to only find.")},
             {"in", {{"type", "array"}, {"items", {{"type", "string"}, {"enum", {"references", "values", "net_names", "texts", "fields"}}}},
                     {"description", "Where to look. Default: references, values, net names and notes; 'fields' adds the fields of parts (mpn, manufacturer...) and their footprints."}}},
             {"match_case", boolean("Capital and small letters are told apart. Default false.")},
             {"whole", boolean("The whole text must be the same, not a part of it. Default false.")}},
            {"text"}, true, [this](const json& args) {
                const std::string what = text(args, "text");
                if (what.empty()) throw ToolError("'text' must not be empty");
                SchFindOptions options;
                if (args.contains("in") && args["in"].is_array()) {
                    options.references = options.values = options.netNames = options.texts = options.fields = false;
                    for (const json& where : args["in"]) {
                        const std::string name = where.is_string() ? where.get<std::string>() : std::string();
                        if (name == "references") options.references = true;
                        else if (name == "values") options.values = true;
                        else if (name == "net_names") options.netNames = true;
                        else if (name == "texts") options.texts = true;
                        else if (name == "fields") options.fields = true;
                        else throw ToolError("'in' holds references, values, net_names, texts or fields");
                    }
                }
                options.matchCase = args.value("match_case", false);
                options.whole = args.value("whole", false);
                json found = json::array();
                for (const SchFound& item : findInSchematic(board.schematic, what, options)) {
                    found.push_back({{"sheet", sheetPathName(board.schematic, item.sheet)},
                                     {"kind", item.kind == SchFound::Kind::Reference ? "reference" : item.kind == SchFound::Kind::Value ? "value"
                                              : item.kind == SchFound::Kind::NetName ? "net_name" : item.kind == SchFound::Kind::Field ? "field" : "text"},
                                     {"text", item.text}, {"at", mmPoint(item.at)}});
                }
                json result = {{"found", found}};
                if (args.contains("replace")) {
                    std::map<std::string, std::string> renamed;
                    result["replaced"] = replaceInSchematic(board.schematic, what, text(args, "replace"), options, &renamed);
                    renameParts(board, renamed);
                }
                return result;
            }});

        add("sch_annotate", {"Number the parts of the schematic. Parts whose reference ends in '?' get the next free number. "
                             "With all=true every part is numbered anew, sheet by sheet from the top left; the footprints "
                             "on the board follow their parts.",
            {{"all", boolean("Number every part anew, not only the unnumbered ones. Default false.")}}, {}, true, [this](const json& args) {
                const std::map<std::string, std::string> changed = annotateSchematic(board.schematic, args.value("all", false));
                renameParts(board, changed);
                json list = json::object();
                for (const auto& [from, to] : changed) {
                    list[from] = to;
                }
                return json{{"changed", list}};
            }});

        add("sch_no_connect", {"Mark pins that are left open on purpose, so the check does not report them. "
                               "A pin is written as reference.pin number, for example U1.28.",
            {{"pins", strings("Pins to mark, for example [\"U1.28\", \"J3.5\"]")}},
            {"pins"}, true, [this](const json& args) {
                if (!args["pins"].is_array()) {
                    throw ParamError("'pins' must be a list of texts such as \"U1.28\"");
                }
                Schematic& schematic = sch();
                int marked = 0;
                for (const json& entry : args["pins"]) {
                    const std::string full = entry.is_string() ? entry.get<std::string>() : std::string();
                    const std::size_t dot = full.find('.');
                    const int index = dot == std::string::npos ? -1 : schematic.findSymbol(full.substr(0, dot));
                    if (index < 0) {
                        throw ToolError("'" + full + "' is not a pin. Write reference.pin, for example U1.28");
                    }
                    bool found = false;
                    for (const SchSymbol& symbol : schematic.symbols) {
                        if (symbol.reference != full.substr(0, dot)) continue;   // every unit of the part
                        for (const SymbolPin& pin : symbol.symbol.pins) {
                            if (pin.number != full.substr(dot + 1)) continue;
                            found = true;
                            const Point at = pinPosition(symbol, pin);
                            if (std::find(schematic.noConnects.begin(), schematic.noConnects.end(), at) == schematic.noConnects.end()) {
                                schematic.noConnects.push_back(at);
                                ++marked;
                            }
                        }
                    }
                    if (!found) {
                        throw ToolError(full.substr(0, dot) + " has no pin '" + full.substr(dot + 1) + "' on the units placed");
                    }
                }
                return json{{"marked", marked}, {"no_connects", schematic.noConnects.size()}};
            }});

        add("sch_sheet_add", {"Put a box on the current sheet that stands for another sheet drawn on a page of its own "
                              "(a sheet in a sheet). Its pins carry signals in and out: outside, wire to the pin; inside "
                              "the new sheet, put a net name (sch_label) with the same text as the pin. Net names are "
                              "known on their own sheet only, power symbols everywhere. Go into the sheet with sch_sheet_enter.",
            {{"name", str("Name of the sheet, for example power")},
             {"x", num("X of the lower left corner of the box in mm")}, {"y", num("Y of the lower left corner in mm")},
             {"width", num("Width of the box in mm. Default 40.64.")}, {"height", num("Height in mm. Default: room for the pins, at least 25.4.")},
             {"pins", {{"type", "array"}, {"description", "Pins: [{name, side, shape}] with side left (default), right, top or bottom, "
                                                         "and shape input, output, bidirectional (default), tristate or passive. "
                                                         "They are spread along their side 2.54 mm apart, from the top or from the left; "
                                                         "'at' gives the distance in mm from the top or left corner instead."},
                       {"items", {{"type", "object"}}}}},
             {"repeats", str("Name of another box of this sheet: the new sheet is the same drawing used once more. What is "
                             "drawn on one is on both; the parts have references of their own. Without 'pins' the box "
                             "gets the pins and the size of that box.")}},
            {"name", "x", "y"}, true, [this](const json& args) {
                Schematic& schematic = sch();
                SchSheetBox box;
                box.name = text(args, "name");
                const SchSheetBox* repeated = nullptr;
                if (args.contains("repeats") && !text(args, "repeats").empty()) {
                    for (const SchSheetBox& other : schematic.boxes) {
                        if (other.name == text(args, "repeats")) repeated = &other;
                    }
                    if (!repeated) throw ToolError("This sheet has no sheet '" + text(args, "repeats") + "' to repeat");
                    box.copyOf = repeated->name;
                }
                if (box.name.empty() || box.name.find('/') != std::string::npos) {
                    throw ToolError("The name of a sheet must not be empty or hold '/'");
                }
                for (const SchSheetBox& other : schematic.boxes) {
                    if (other.name == box.name) {
                        throw ToolError("This sheet already has a sheet '" + box.name + "'");
                    }
                }
                box.position = schPoint(number(args, "x"), number(args, "y"));
                const json pins = args.value("pins", json::array());
                int perSide[4] = {0, 0, 0, 0};
                const auto sideOf = [](const json& pin) {
                    const std::string side = pin.value("side", std::string("left"));
                    return side == "right" ? 1 : side == "top" ? 2 : side == "bottom" ? 3 : 0;
                };
                for (const json& pin : pins) {
                    ++perSide[sideOf(pin)];
                }
                const Coord grid = kSchematicGrid;
                box.width = std::max(args.contains("width") ? schPoint(number(args, "width"), 0).x : 16 * grid,
                                     (std::max(perSide[2], perSide[3]) + 1) * grid);
                box.height = std::max(args.contains("height") ? schPoint(number(args, "height"), 0).x : 10 * grid,
                                      (std::max(perSide[0], perSide[1]) + 1) * grid);
                int next[4] = {1, 1, 1, 1};
                for (const json& pin : pins) {
                    if (!pin.is_object() || !pin.contains("name") || !pin["name"].is_string() || pin["name"].get<std::string>().empty()) {
                        throw ParamError("each pin needs a 'name'");
                    }
                    const int side = sideOf(pin);
                    const Coord along = pin.contains("at") && pin["at"].is_number() ? schPoint(pin["at"].get<double>(), 0).x : next[side]++ * grid;
                    SheetPin made;
                    made.name = pin["name"].get<std::string>();
                    if (pin.contains("shape") && (!pin["shape"].is_string() || !labelShapeNamed(pin["shape"].get<std::string>(), made.shape))) {
                        throw ParamError("unknown 'shape' of a pin");
                    }
                    made.at = side == 0   ? Point{box.position.x, box.position.y + box.height - along}
                              : side == 1 ? Point{box.position.x + box.width, box.position.y + box.height - along}
                              : side == 2 ? Point{box.position.x + along, box.position.y + box.height}
                                          : Point{box.position.x + along, box.position.y};
                    for (const SheetPin& other : box.pins) {
                        if (other.name == made.name) {
                            throw ToolError("The pin '" + made.name + "' is there twice");
                        }
                    }
                    box.pins.push_back(made);
                }
                if (repeated && pins.empty()) {
                    if (!args.contains("width")) box.width = repeated->width;
                    if (!args.contains("height")) box.height = repeated->height;
                    for (SheetPin pin : repeated->pins) {
                        pin.at = {pin.at.x - repeated->position.x + box.position.x, pin.at.y - repeated->position.y + box.position.y};
                        box.pins.push_back(pin);
                    }
                }
                schematic.addSheet(box);
                json made = json::array();
                for (const SheetPin& pin : box.pins) {
                    made.push_back({{"name", pin.name}, {"at", mmPoint(pin.at)}, {"shape", labelShapeName(pin.shape)}});
                }
                const std::string here = sheetPathName(board.schematic, sheetPath);
                return json{{"sheet", (here.empty() ? "" : here + "/") + box.name}, {"pins", made},
                            {"width", toMm(box.width)}, {"height", toMm(box.height)}};
            }});

        add("sch_sheet_enter", {"Choose the sheet the sch_ tools work on. The top sheet is \"\"; a sheet inside is named by "
                                "the boxes on the way to it, joined with '/', for example power or power/usb. sch_info "
                                "tells where you are and lists all sheets.",
            {{"sheet", str("\"\" for the top sheet, or a path such as power/usb")}},
            {"sheet"}, false, [this](const json& args) {
                const std::string wanted = text(args, "sheet");
                for (const std::vector<int>& path : sheetPaths(board.schematic)) {
                    if (sheetPathName(board.schematic, path) == (wanted == "/" ? std::string() : wanted)) {
                        sheetPath = path;
                        const Schematic& sheet = sch();
                        return json{{"sheet", wanted == "/" ? std::string() : wanted}, {"parts", sheet.symbols.size()}, {"sheets", sheet.boxes.size()}};
                    }
                }
                throw ToolError("There is no sheet '" + wanted + "'. sch_info lists all sheets.");
            }});

        add("sch_sheet_rename", {"Give a box of the current sheet, and the sheet it stands for, another name. Boxes that repeat it follow.",
            {{"name", str("Name of the sheet now")}, {"new_name", str("Its new name")}},
            {"name", "new_name"}, true, [this](const json& args) {
                Schematic& schematic = sch();
                for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
                    if (schematic.boxes[i].name != text(args, "name")) continue;
                    if (!renameSheetBox(schematic, static_cast<int>(i), text(args, "new_name"))) throw ToolError("The new name is empty or this sheet already has a sheet of that name");
                    return json{{"name", schematic.boxes[i].name}};
                }
                throw ToolError("This sheet has no sheet '" + text(args, "name") + "'");
            }});

        add("sch_sheet_sync", {"Give a box of the current sheet a pin for every hierarchical net name inside its sheet that has "
                               "none yet (as KiCad's import of sheet pins): outputs on the right edge, the others on the left, "
                               "the box grown when needed. Pins that are there take the shape of their names.",
            {{"name", str("Name of the sheet (the box)")}},
            {"name"}, true, [this](const json& args) {
                Schematic& schematic = sch();
                for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
                    if (schematic.boxes[i].name != text(args, "name")) continue;
                    const int added = syncSheetPins(schematic, static_cast<int>(i));
                    if (added < 0) throw ToolError("The sheet '" + text(args, "name") + "' has no drawing of its own");
                    json pins = json::array();
                    for (const SheetPin& pin : schematic.boxes[i].pins) pins.push_back({{"name", pin.name}, {"at", mmPoint(pin.at)}, {"shape", labelShapeName(pin.shape)}});
                    return json{{"added", added}, {"pins", pins}};
                }
                throw ToolError("This sheet has no sheet '" + text(args, "name") + "'");
            }});

        add("sch_sheet_pin_remove", {"Take a pin off a box of the current sheet. Boxes that repeat the box, or that it repeats, lose "
                                     "the pin too. The wires that ended on it stay where they are.",
            {{"name", str("Name of the sheet (the box)")}, {"pin", str("Name of the pin")}},
            {"name", "pin"}, true, [this](const json& args) {
                Schematic& schematic = sch();
                for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
                    if (schematic.boxes[i].name != text(args, "name")) continue;
                    if (!removeSheetPin(schematic, static_cast<int>(i), text(args, "pin"))) throw ToolError("The sheet '" + text(args, "name") + "' has no pin '" + text(args, "pin") + "'");
                    json left = json::array();
                    for (const SheetPin& pin : schematic.boxes[i].pins) left.push_back(pin.name);
                    return json{{"pins", left}};
                }
                throw ToolError("This sheet has no sheet '" + text(args, "name") + "'");
            }});

        add("sch_bus_alias", {"Name a set of signals of a bus, for the whole schematic: with CTRL = \"EN PG\", a bus named {CTRL} "
                              "carries EN and PG, and PWR{CTRL RST} carries PWR.EN, PWR.PG and PWR.RST. A set may name other sets "
                              "and ranges such as D[0..7]. Empty members take the name away. Without arguments the sets are listed.",
            {{"name", str("Name of the set: no spaces and none of { } [ ]")},
             {"members", str("The signals of the set, separated by spaces; empty removes the set")}},
            {}, true, [this](const json& args) {
                std::map<std::string, std::string> sets = busAliases(board.schematic);
                if (args.contains("name")) {
                    const std::string name = text(args, "name");
                    if (!validBusAliasName(name)) throw ToolError("'" + name + "' cannot name a set: no spaces and none of { } [ ]");
                    std::string members, word;
                    for (char c : args.value("members", std::string()) + " ") {
                        if (c != ' ' && c != ',' && c != '\t' && c != '\n') {
                            word += c;
                            continue;
                        }
                        if (!word.empty()) members += (members.empty() ? "" : " ") + word;
                        word.clear();
                    }
                    if (members.empty()) {
                        if (!sets.erase(name)) throw ToolError("There is no set named '" + name + "'");
                    } else {
                        sets[name] = members;
                    }
                    setBusAliases(board.schematic, sets);
                } else if (args.contains("members")) {
                    throw ToolError("Give the name of the set");
                }
                json list = json::object();
                for (const auto& [name, members] : sets) {
                    list[name] = {{"members", members}, {"signals", busMembers(writeOutBusAliases("{" + name + "}", sets))}};
                }
                return json{{"sets", list}};
            }});

        add("sch_sheet_remove", {"Remove a box from the current sheet together with the sheet it stands for and everything on it.",
            {{"name", str("Name of the sheet")}},
            {"name"}, true, [this](const json& args) {
                Schematic& schematic = sch();
                const std::string name = text(args, "name");
                for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
                    if (schematic.boxes[i].name == name) {
                        schematic.removeSheet(static_cast<int>(i));
                        return json{{"sheets", schematic.boxes.size()}};
                    }
                }
                throw ToolError("This sheet has no sheet '" + name + "'");
            }});

        add("sch_sheet", {"Fill in the title block of the schematic sheet, choose the paper and the frame. Only what is "
                          "given changes. A frame is a name of a frame that comes with the program (\"ctrlEDA\", "
                          "\"ctrlEDA full\", \"Standard\" as KiCad's, \"None\") or an object that describes one: name, margin, gap, zones, "
                          "zone_size, block [width, height], lines [[x1, y1, x2, y2, width]], texts [{at [x, y], text, "
                          "size, bold, accent}] in mm from the upper left corner of the title block, Y down. Texts may "
                          "hold ${TITLE}, ${NUMBER}, ${REV}, ${DATE}, ${AUTHOR}, ${COMPANY}, ${FILE}, ${PAPER}, ${SHEET}, ${SHEETS}, "
                          "${COMMENT1} to ${COMMENT9}.",
            {{"title", str("Title of the sheet. Empty: the name of the project.")},
             {"number", str("Drawing number")}, {"revision", str("Revision")}, {"date", str("Date")},
             {"author", str("Who drew it")}, {"company", str("Company")},
             {"paper", str("auto (the sheet grows with the drawing), A5, A4, A3, A2, A1, A0, Letter, Legal, Tabloid, A, B, C, D, E, "
                           "or User with user_width and user_height")},
             {"user_width", num("Width of a User paper in mm")}, {"user_height", num("Height of a User paper in mm")},
             {"comments", json{{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Comment 1 to 9 of the title block (${COMMENT1}...)"}}},
             {"landscape", boolean("Wide (true, default) or tall sheet")},
             {"frame", json{{"description", "Name of a frame, or an object that describes one"}}}},
            {}, true, [this](const json& args) {
                Schematic& schematic = sch();
                SheetInfo sheet = schematic.sheet;
                sheet.title = text(args, "title", sheet.title);
                sheet.number = text(args, "number", sheet.number);
                sheet.revision = text(args, "revision", sheet.revision);
                sheet.date = text(args, "date", sheet.date);
                sheet.author = text(args, "author", sheet.author);
                sheet.company = text(args, "company", sheet.company);
                sheet.paper = paperFromKicad(text(args, "paper", sheet.paper));
                if (args.contains("user_width") && args["user_width"].is_number()) sheet.userWidth = args["user_width"].get<double>();
                if (args.contains("user_height") && args["user_height"].is_number()) sheet.userHeight = args["user_height"].get<double>();
                if (args.contains("comments") && args["comments"].is_array()) {
                    for (std::size_t i = 0; i < 9; ++i) {
                        sheet.comments[i] = i < args["comments"].size() && args["comments"][i].is_string() ? args["comments"][i].get<std::string>() : std::string();
                    }
                }
                if (args.contains("landscape") && args["landscape"].is_boolean()) {
                    sheet.landscape = args["landscape"].get<bool>();
                }
                if (sheet.paper != "auto" && sheetSize(sheet).first <= 0) {
                    throw ToolError(sheet.paper == "User" ? "A User paper needs user_width and user_height in mm"
                                                          : "'paper' must be auto, A5, A4, A3, A2, A1, A0, Letter, Legal, Tabloid, A, B, C, D, E or User");
                }
                if (args.contains("frame")) {
                    if (args["frame"].is_string()) {
                        const std::string name = args["frame"].get<std::string>();
                        const FrameTemplate frame = builtinFrame(name);
                        if (frame.name != name) {
                            throw ToolError("There is no frame '" + name + "'. Frames: ctrlEDA, ctrlEDA full, Standard, None");
                        }
                        schematic.frame = frame;
                    } else if (args["frame"].is_object()) {
                        json described = args["frame"];
                        described["format"] = "ctrlframe";
                        try {
                            schematic.frame = io::readFrame(described.dump());
                        } catch (const std::exception& error) {
                            throw ToolError(error.what());
                        }
                    } else {
                        throw ParamError("'frame' must be a name or an object");
                    }
                }
                const bool moved = sheet.paper != schematic.sheet.paper || sheet.landscape != schematic.sheet.landscape;
                schematic.sheet = sheet;
                if (moved) {
                    io::centreSheet(schematic);
                }
                const io::SchematicFrame bounds = io::schematicFrame(schematic);
                return json{{"paper", sheet.paper}, {"frame", schematic.frame.name}, {"drawing_fits", io::drawingFitsSheet(schematic)},
                            {"width_mm", (bounds.maxX - bounds.minX) / 1e6}, {"height_mm", (bounds.maxY - bounds.minY) / 1e6}};
            }});

        add("sch_connect", {"Join pins into a net by name, without drawing wires: every pin gets a label with "
                            "the net name. A pin is written as reference.pin number, for example U1.3. The "
                            "quickest way to enter a circuit; wires can be drawn later for the look.",
            {{"net", str("Name of the net, for example SDA")},
             {"pins", strings("Pins to join, for example [\"R1.1\", \"U1.3\"]")}},
            {"net", "pins"}, true, [this](const json& args) {
                const std::string net = text(args, "net");
                if (net.empty() || !args["pins"].is_array()) {
                    throw ParamError("'net' must not be empty and 'pins' must be a list of texts such as \"R1.1\"");
                }
                std::vector<Point> places;
                for (const json& entry : args["pins"]) {
                    if (!entry.is_string()) {
                        throw ParamError("'pins' must be a list of texts such as \"R1.1\"");
                    }
                    const std::string full = entry.get<std::string>();
                    const std::size_t dot = full.rfind('.');
                    if (dot == std::string::npos) {
                        throw ToolError("'" + full + "' is not a pin. Write reference.pin, for example R1.1");
                    }
                    // The pin is on whichever unit of the part holds it.
                    bool found = false;
                    for (const SchSymbol* symbol : schUnitsOf(full.substr(0, dot))) {
                        for (const SymbolPin& pin : symbol->symbol.pins) {
                            // A pin that stands for several pads answers to each of them.
                            const std::vector<std::string> pads = expandPinNumber(pin.number);
                            if (pin.number == full.substr(dot + 1) || std::find(pads.begin(), pads.end(), full.substr(dot + 1)) != pads.end()) {
                                places.push_back(pinPosition(*symbol, pin));
                                found = true;
                            }
                        }
                    }
                    if (!found) {
                        throw ToolError(full.substr(0, dot) + " has no pin '" + full.substr(dot + 1) + "' on the units placed");
                    }
                }
                int added = 0;
                for (Point at : places) {
                    const bool there = std::any_of(sch().labels.begin(), sch().labels.end(),
                                                   [&](const SchLabel& label) { return label.net == net && label.at == at; });
                    if (!there) {
                        sch().labels.push_back({net, at});
                        ++added;
                    }
                }
                return json{{"net", net}, {"labels_added", added}};
            }});

        add("sch_erase", {"Remove wires, labels, pictures and tables from the schematic, by their index in sch_info, or all wires and labels.",
            {{"wires", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Indices of wires"}}},
             {"labels", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Indices of labels"}}},
             {"images", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Indices of pictures"}}},
             {"tables", {{"type", "array"}, {"items", {{"type", "number"}}}, {"description", "Indices of tables"}}},
             {"all", boolean("Remove every wire and label")}},
            {}, true, [this](const json& args) {
                Schematic& schematic = sch();
                const std::size_t before = schematic.wires.size() + schematic.labels.size() + schematic.images.size() + schematic.tables.size();
                if (args.value("all", false)) {
                    schematic.wires.clear();
                    schematic.labels.clear();
                    schematic.texts.clear();
                    schematic.noConnects.clear();
                } else {
                    const auto erase = [&](const char* key, auto& list) {
                        if (!args.contains(key)) {
                            return;
                        }
                        std::set<std::size_t, std::greater<>> indices;
                        for (const json& index : args[key]) {
                            if (!index.is_number_unsigned() || index.get<std::size_t>() >= list.size()) {
                                throw ToolError(std::string("There is no entry with that index in '") + key + "'. sch_info lists them.");
                            }
                            indices.insert(index.get<std::size_t>());
                        }
                        for (std::size_t index : indices) {
                            list.erase(list.begin() + static_cast<std::ptrdiff_t>(index));
                        }
                    };
                    erase("wires", schematic.wires);
                    erase("labels", schematic.labels);
                    erase("images", schematic.images);
                    erase("tables", schematic.tables);
                }
                return json{{"removed", before - schematic.wires.size() - schematic.labels.size() - schematic.images.size() - schematic.tables.size()}};
            }});

        add("sch_info", {"The schematic: parts with their pin positions, wires, labels, the nets worked out "
                         "from them and the problems found (unconnected pins, parts without a footprint...).",
            json::object(), {}, false, [this](const json&) {
                const Schematic& schematic = sch();
                json parts = json::array();
                for (const SchSymbol& symbol : schematic.symbols) {
                    parts.push_back(symbolJson(symbol));
                }
                json wires = json::array();
                for (const SchWire& wire : schematic.wires) {
                    wires.push_back({{"from", mmPoint(wire.a)}, {"to", mmPoint(wire.b)}});
                    if (wire.bus) wires.back()["bus"] = true;
                    if (wire.line.width > 0) wires.back()["width"] = toMm(wire.line.width);
                    if (!wire.line.colour.empty()) wires.back()["colour"] = wire.line.colour;
                    if (wire.line.stroke == SymbolGraphic::Stroke::Dashed) wires.back()["stroke"] = "dashed";
                    if (wire.line.stroke == SymbolGraphic::Stroke::Dotted) wires.back()["stroke"] = "dotted";
                }
                json labels = json::array();
                for (const SchLabel& label : schematic.labels) {
                    labels.push_back({{"net", label.net}, {"at", mmPoint(label.at)},
                                      {"kind", label.global ? "global" : label.hierarchical ? "hierarchical" : "plain"},
                                      {"direction", std::array<const char*, 4>{"right", "up", "left", "down"}[static_cast<std::size_t>(labelDirection(schematic, label) / 90)]}});
                    if (label.global) labels.back()["global"] = true;
                    if (label.global || label.hierarchical) labels.back()["shape"] = labelShapeName(label.shape);
                }
                // Nets and problems are those of the whole drawing, all sheets together.
                const SchConnectivity connectivity = findSchematicNets(board.schematic);
                json nets = json::array();
                for (const SchNet& net : connectivity.nets) {
                    json pins = json::array();
                    for (const auto& [reference, pin] : net.pins) {
                        pins.push_back(reference + "." + pin);
                    }
                    nets.push_back({{"name", net.name}, {"pins", pins}});
                }
                json problems = json::array();
                for (const SchProblem& problem : connectivity.problems) {
                    json entry = {{"type", problem.type}, {"message", problem.message}, {"at", mmPoint(problem.at)}};
                    if (!problem.sheet.empty()) entry["sheet"] = problem.sheet;
                    problems.push_back(entry);
                }
                json images = json::array();
                for (const SchImage& image : schematic.images) {
                    images.push_back({{"at", mmPoint(image.at)}, {"width", toMm(image.width)}, {"height", toMm(image.height)}, {"format", imageFormat(image.data)}});
                }
                json tables = json::array();
                for (const SchTable& table : schematic.tables) {
                    tables.push_back({{"at", mmPoint(table.at)}, {"width", toMm(table.width())}, {"height", toMm(table.height())}, {"cells", table.cells}});
                }
                json sheets = json::array();
                for (const SchSheetBox& box : schematic.boxes) {
                    json pins = json::array();
                    for (const SheetPin& pin : box.pins) {
                        pins.push_back({{"name", pin.name}, {"at", mmPoint(pin.at)}, {"shape", labelShapeName(pin.shape)}});
                    }
                    sheets.push_back({{"name", box.name}, {"at", mmPoint(box.position)}, {"width", toMm(box.width)},
                                      {"height", toMm(box.height)}, {"pins", pins}});
                }
                json all = json::array();
                for (const std::vector<int>& path : sheetPaths(board.schematic)) {
                    all.push_back(sheetPathName(board.schematic, path));
                }
                return json{{"sheet", sheetPathName(board.schematic, sheetPath)}, {"all_sheets", all}, {"sheets", sheets},
                            {"parts", parts}, {"wires", wires}, {"labels", labels}, {"images", images}, {"tables", tables}, {"nets", nets}, {"problems", problems}};
            }});

        add("sch_to_board", {"Bring the board in line with the schematic. New parts get their footprint from the "
                             "session library and are parked in a row below the board: move them with "
                             "footprint_update. Parts already on the board keep their place; value, fields and "
                             "nets are updated; one with another footprint in the schematic gets it in the same place. "
                             "Tracks, vias and pours follow when a net is called otherwise. Nothing is removed from the board.",
            json::object(), {}, true, [this](const json&) {
                const io::NetlistReport report = io::applyNetlist(board, io::schematicNetlist(board.schematic), library);
                json problems = json::array();
                for (const SchProblem& problem : findSchematicNets(board.schematic).problems) {
                    problems.push_back({{"type", problem.type}, {"message", problem.message}});
                }
                return json{{"added", report.added}, {"updated", report.updated}, {"nets", report.nets},
                            {"replaced_footprints", report.replaced}, {"copper_moved_to_new_nets", report.copper},
                            {"missing_footprints", report.missing}, {"unknown_pins", report.unknownPins},
                            {"not_in_schematic", report.notInNetlist}, {"schematic_problems", problems}};
            }});

        add("board_to_sch", {"Take what was changed on the board back into the schematic: values, footprints, fields and 'do not place' of the parts, "
                             "and a reference changed on the board when the part can be told for sure. Nothing is added "
                             "to the schematic or removed from it.",
            json::object(), {}, true, [this](const json&) {
                const io::SchematicUpdateReport report = io::updateSchematicFromBoard(board, library);
                return json{{"values", report.values}, {"footprints", report.footprints}, {"references", report.references},
                            {"fields", report.fields}, {"not_in_schematic", report.unknown}};
            }});

        add("export_spice", {"The schematic as a SPICE netlist for ngspice or LTspice. The first letter of a reference says what the "
                             "part is (R, C, L, D, Q, M, V, I); fields steer it: spice_model (a model name, or a source such as "
                             "\"DC 5\"), spice_pins (order of the pin numbers), spice = skip. Ground is node 0. The program "
                             "does not run the simulation itself.",
            {{"path", str("File to write. Leave out to get the text back.")},
             {"extra", str("Lines added before .end: .model, .tran, .ac ...")}},
            {}, false, [this](const json& args) {
                return deliver(args, "netlist", io::spiceNetlist(board.schematic, board.name, args.value("extra", std::string())));
            }});

        add("render_schematic_svg", {"A picture of the schematic as SVG. Returns the SVG text, or writes it to a file.",
            {{"path", str("File to write. Leave out to get the SVG text back.")},
             {"colours", {{"type", "string"}, {"enum", io::drawingStyleIds()}, {"description", "Colours of the picture: ctrleda (own), kicad (as KiCad has them), classic, workshop (the look of the window) and its schematic colours workshop-dark, blueprint, paper, graphite. Default ctrleda."}}},
             {"font", str("Font of the texts: osifont (default; ISO 3098, drawn as strokes), KiCad (KiCad's stroke lettering) or a font of the system.")}},
            {}, false,
            [this](const json& args) {
                // The sheet the sch_ tools are on, with its number among all sheets.
                const Schematic& sheet = sch();
                const std::vector<std::vector<int>> paths = sheetPaths(board.schematic);
                const int number = static_cast<int>(std::find(paths.begin(), paths.end(), sheetPath) - paths.begin()) + 1;
                return deliver(args, "svg", io::renderSchematicSvg(sheet, styleOf(args), board.name, number, static_cast<int>(paths.size())));
            }});

        // ---- 3D: mechanical parts, dimensions, collisions ----

        add("mech_add", {"Add a mechanical part around the board: it is seen in the 3D view only and never "
                         "reaches the manufacturing files. Kind box: a solid block. Kind enclosure: a tray open "
                         "at the top; without sizes it is made to fit the board (gap between board edge and "
                         "walls, board resting on standoffs above the floor). Kind step: an enclosure or another part "
                         "from a STEP file, with its colours. Kind stl: triangles from an STL file. Heights are measured from the bottom face of the board (z = 0).",
            {{"name", str("Name of the part, for example enclosure")},
             {"kind", {{"type", "string"}, {"enum", {"box", "enclosure", "step", "stl"}}}},
             {"x", num("X of the middle of the base (box, enclosure) or of the file's origin (stl), mm")},
             {"y", num("Y in mm")}, {"z", num("Height of the base in mm; negative = below the board")},
             {"rotation", num("Degrees around the vertical axis")},
             {"size_x", num("Outer size along X in mm")}, {"size_y", num("Outer size along Y in mm")},
             {"size_z", num("Outer height in mm")}, {"wall", num("Wall and floor thickness of an enclosure in mm. Default 2.")},
             {"lid", boolean("Enclosure: closed by a lid as thick as its walls, lying on top of them")},
             {"openings", {{"type", "array"}, {"description", "Enclosure: openings cut through a wall or the lid, each {side: left|right|near|far|lid, along: middle along the wall from the middle of the wall in mm (lid: along X), up: middle above the base of the part in mm (lid: along Y from the middle), width, height, round: true for a circle (an ellipse) inside width x height}. Replaces the openings the part had."}}},
             {"gap", num("Enclosure made to fit: room between board edge and walls in mm. Default 0.5.")},
             {"standoff", num("Enclosure made to fit: height of the board above the floor in mm. Default 3.")},
             {"path", str("The STEP or STL file")}, {"scale", num("STL: multiply the file's numbers to get mm. Default 1.")},
             {"colour", str("Colour as #rrggbb")}, {"opacity", num("1 = solid, 0.1 to 1. Default 0.45 for an enclosure.")}},
            {"name", "kind"}, true, [this](const json& args) {
                const std::string name = text(args, "name");
                const std::string kind = text(args, "kind");
                if (name.empty() || name == "board" || board.findPart(name) >= 0 || board.findFootprint(name) >= 0) {
                    throw ToolError("The name '" + name + "' is empty or already used");
                }
                MechPart part;
                if (kind == "enclosure" && !args.contains("size_x")) {
                    const Coord wall = fromMm(number(args, "wall", 2.0));
                    try {
                        part = makeEnclosure(board, name, fromMm(number(args, "gap", 0.5)), wall,
                                             args.contains("size_z") ? length(args, "size_z") : fromMm(25.0),
                                             fromMm(number(args, "standoff", 3.0)));
                    } catch (const std::exception& error) {
                        throw ToolError(error.what());
                    }
                } else if (kind == "box" || kind == "enclosure") {
                    part.sizeX = length(args, "size_x");
                    part.sizeY = length(args, "size_y");
                    part.sizeZ = length(args, "size_z");
                    if (kind == "enclosure") {
                        part.wall = fromMm(number(args, "wall", 2.0));
                        part.opacity = 0.45;
                    }
                } else if (kind == "step") {
                    part.kind = MechPart::Kind::Mesh;
                    const std::shared_ptr<const Mesh3> model = stepModel(text(args, "path"), args);
                    if (!model) {
                        throw ParamError("'path' must name a STEP file");
                    }
                    part.mesh = std::make_shared<std::vector<float>>(model->vertices);
                    part.meshColours = std::make_shared<std::vector<std::uint32_t>>(model->colours);
                } else if (kind == "stl") {
                    part.kind = MechPart::Kind::Mesh;
                    try {
                        part.mesh = std::make_shared<std::vector<float>>(
                            io::readStl(io::readTextFile(text(args, "path")), number(args, "scale", 1.0)));
                    } catch (const std::exception& error) {
                        throw ToolError(error.what());
                    }
                } else {
                    throw ParamError("'kind' must be box, enclosure, step or stl");
                }
                part.name = name;
                applyPartValues(part, args);
                board.parts.push_back(part);
                return partJson(board.parts.back());
            }});

        add("mech_update", {"Move, turn, resize or recolour a mechanical part. Only the given values change.",
            {{"name", str("Name of the part")}, {"x", num("mm")}, {"y", num("mm")}, {"z", num("mm")},
             {"rotation", num("Degrees")}, {"size_x", num("mm")}, {"size_y", num("mm")}, {"size_z", num("mm")},
             {"wall", num("mm; 0 = solid")}, {"colour", str("#rrggbb")}, {"opacity", num("0.1 to 1")},
             {"lid", boolean("Enclosure: closed by a lid as thick as its walls, lying on top of them")},
             {"openings", {{"type", "array"}, {"description", "Enclosure: openings cut through a wall or the lid, each {side: left|right|near|far|lid, along: middle along the wall from the middle of the wall in mm (lid: along X), up: middle above the base of the part in mm (lid: along Y from the middle), width, height, round: true for a circle (an ellipse) inside width x height}. Replaces the openings the part had."}}}},
            {"name"}, true, [this](const json& args) {
                MechPart& part = partOf(text(args, "name"));
                applyPartValues(part, args);
                return partJson(part);
            }});

        add("mech_opening_for", {"Cut the opening a placed component needs through a wall of an enclosure: the wall its body is "
                                 "nearest to, as wide and as high as the body of its 3D model with some room around. For a "
                                 "connector, a switch or a display that has to be reached from outside. The component needs a 3D model.",
            {{"name", str("Name of the enclosure. Default: the enclosure the component is inside, else the first one")}, {"reference", str("Reference of the component")},
             {"room", num("mm of room around the body on every side. Default 0.3")},
             {"round", boolean("A round opening (a jack, an LED, a round button): a circle as wide as the larger side of the body, with the room. Default false.")}},
            {"reference"}, true, [this](const json& args) {
                const Footprint& component = footprintOf(text(args, "reference"));
                if (!args.contains("name")) {
                    const int enclosure = enclosureOf(board, component);
                    if (enclosure < 0) throw ToolError("The board has no enclosure");
                }
                MechPart& part = args.contains("name") ? partOf(text(args, "name")) : board.parts[static_cast<std::size_t>(enclosureOf(board, component))];
                const Footprint& footprint = footprintOf(text(args, "reference"));
                const double room = args.value("room", 0.3);
                if (room < 0 || room > 20) throw ParamError("'room' must be between 0 and 20 mm");
                MechPart::Opening opening;
                if (!openingFor(board, part, footprint, fromMm(room), opening)) {
                    throw ToolError(part.kind != MechPart::Kind::Box || part.wall <= 0 ? "'" + part.name + "' is no enclosure: it has no walls"
                                                                                        : footprint.reference + " has no 3D model, so its height is not known");
                }
                if (args.value("round", false)) {
                    opening.round = true;
                    opening.width = opening.height = std::max(opening.width, opening.height);
                }
                part.openings.push_back(opening);
                return json{{"enclosure", part.name}, {"round", opening.round}, {"side", opening.side}, {"along", round3(toMm(opening.along))}, {"up", round3(toMm(opening.up))},
                            {"width", round3(toMm(opening.width))}, {"height", round3(toMm(opening.height))}, {"openings", part.openings.size()}};
            }});

        add("mech_remove", {"Remove a mechanical part. Dimensions to it are removed too.",
            {{"name", str("Name of the part")}}, {"name"}, true, [this](const json& args) {
                const std::string name = text(args, "name");
                partOf(name);
                board.parts.erase(board.parts.begin() + board.findPart(name));
                std::erase_if(board.dimensions, [&](const Dimension& d) {
                    return (d.from.kind == DimAnchor::Kind::Part && d.from.name == name) ||
                           (d.to.kind == DimAnchor::Kind::Part && d.to.name == name);
                });
                return json{{"removed", name}};
            }});

        add("mech_list", {"Every mechanical part with its position and the room it takes (min and max corner, mm).",
            json::object(), {}, false, [this](const json&) {
                json result = json::array();
                for (const MechPart& part : board.parts) {
                    result.push_back(partJson(part));
                }
                return json{{"parts", result}, {"board_thickness", round3(toMm(board.thickness))}};
            }});

        add("dimension_add", {"Add a dimension between two things along one axis. A thing is \"board\", the "
                              "reference of a footprint or the name of a mechanical part. The edge is centre "
                              "(of a footprint: its origin), min or max (the low or high side of the thing along "
                              "the axis), inner_min / inner_max (inside of the walls of an enclosure), or for a pad (J1.3) min / max of its "
                              "copper and hole_min / hole_max of its hole. The "
                              "dimension shows position of 'to' minus position of 'from'. With 'value' the thing "
                              "at 'to' is moved at once so the dimension shows it. Example: U1 5 mm from the left "
                              "board edge: from board, from_edge min, to U1, to_edge min, axis x, value 5.",
            {{"name", str("Name of the dimension. Left out: D1, D2, ...")},
             {"from", str("board, a footprint reference, a pad (reference.pad, J1.3) or a part name")},
             {"from_edge", {{"type", "string"}, {"enum", {"centre", "min", "max", "inner_min", "inner_max", "hole_min", "hole_max"}}}},
             {"to", str("board, a footprint reference, a pad (reference.pad, J1.3) or a part name")},
             {"to_edge", {{"type", "string"}, {"enum", {"centre", "min", "max", "inner_min", "inner_max", "hole_min", "hole_max"}}}},
             {"axis", {{"type", "string"}, {"enum", {"x", "y", "z"}}}},
             {"value", num("Distance in mm to set at once")}},
            {"from", "to", "axis"}, true, [this](const json& args) {
                Dimension dimension;
                dimension.name = text(args, "name", "");
                if (dimension.name.empty()) {
                    for (int n = 1;; ++n) {
                        dimension.name = "D" + std::to_string(n);
                        if (board.findDimension(dimension.name) < 0) break;
                    }
                } else if (board.findDimension(dimension.name) >= 0) {
                    throw ToolError("There already is a dimension '" + dimension.name + "'");
                }
                const std::string axis = text(args, "axis");
                if (axis != "x" && axis != "y" && axis != "z") {
                    throw ParamError("'axis' must be x, y or z");
                }
                dimension.axis = axis[0];
                dimension.from = anchorOf(text(args, "from"), text(args, "from_edge", "centre"));
                dimension.to = anchorOf(text(args, "to"), text(args, "to_edge", "centre"));
                try {
                    if (args.contains("value")) {
                        setDimension(board, dimension, number(args, "value"));
                    }
                    measure(board, dimension);
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                board.dimensions.push_back(dimension);
                return dimensionJson(dimension);
            }});

        add("dimension_set", {"Give a dimension a value: the thing at its 'to' end moves (or the one at 'from' "
                              "when 'to' is the board) until the dimension shows the value. Tracks do not move "
                              "with a footprint.",
            {{"name", str("Name of the dimension")}, {"value", num("Distance in mm")}}, {"name", "value"}, true,
            [this](const json& args) {
                const Dimension dimension = dimensionOf(text(args, "name"));
                try {
                    setDimension(board, dimension, number(args, "value"));
                } catch (const std::exception& error) {
                    throw ToolError(error.what());
                }
                return dimensionJson(dimension);
            }});

        add("dimension_remove", {"Remove a dimension. Nothing moves.",
            {{"name", str("Name of the dimension")}}, {"name"}, true, [this](const json& args) {
                const std::string name = text(args, "name");
                dimensionOf(name);
                board.dimensions.erase(board.dimensions.begin() + board.findDimension(name));
                return json{{"removed", name}};
            }});

        add("dimension_list", {"Every dimension with the distance it shows now, in mm.",
            json::object(), {}, false, [this](const json&) {
                json result = json::array();
                for (const Dimension& dimension : board.dimensions) {
                    result.push_back(dimensionJson(dimension));
                }
                return json{{"dimensions", result}};
            }});

        add("models_from_library", {"Give every part of the board that has no 3D model the model of the footprint of "
                                    "the same name in the library. For boards made before the library had models.",
            json::object(), {}, true, [this](const json&) {
                const int given = session.modelsFromLibrary();
                int without = 0;
                for (const Footprint& footprint : board.footprints) {
                    without += footprint.model ? 0 : 1;
                }
                return json{{"given", given}, {"without_model", without}};
            }});

        add("collisions_check", {"Check the board as a solid thing: bodies of components that run into each "
                                 "other, into a mechanical part, or a board that does not fit its enclosure. A "
                                 "body is a block over the pads with the height of the component.",
            json::object(), {}, false, [this](const json&) {
                json result = json::array();
                for (const Collision& c : findCollisions(board)) {
                    result.push_back({{"first", c.first}, {"second", c.second},
                                      {"at", json::array({round3(c.at.x), round3(c.at.y), round3(c.at.z)})}});
                }
                return json{{"collisions", result}, {"count", result.size()}};
            }});

        add("render_3d", {"A 3D picture of the board as PNG: board, copper, bodies of the components, "
                          "mechanical parts and dimension lines. Returns the picture, or writes it to a file. "
                          "pitch 90 looks straight from above, -90 from below, yaw turns around the board. "
                          "It can be cut by a plane (section_axis, section_at) to see into an enclosure.",
            {{"path", str("File to write. Leave out to get the picture back.")},
             {"yaw", num("Degrees around the vertical axis. Default -30.")},
             {"pitch", num("Degrees above the board, -180 to 180. Default 50.")},
             {"width", num("Pixels. Default 800.")}, {"height", num("Pixels. Default 500.")},
             {"parts", boolean("Draw the mechanical parts. Default true.")},
             {"section_axis", {{"type", "string"}, {"enum", {"x", "y", "z"}}, {"description", "Cut the picture by a plane across this axis."}}},
             {"section_at", num("Where the plane is, mm. Default the middle of what is seen.")},
             {"section_flip", boolean("Take the other side away. Default false.")},
             {"enclosure_transparency", num("0 = solid ... 100 = not seen. Default 72 for an enclosure of the library.")},
             {"parts_transparency", num("The components, 0 ... 100. Default 0.")},
             {"board_transparency", num("The board, 0 ... 100. Default 0.")},
             {"colours", {{"type", "string"}, {"enum", io::drawingStyleIds()}}}},
            {}, false, [this](const json& args) {
                io::SceneOptions options;
                options.style = styleOf(args);
                if (args.contains("parts")) options.parts = args["parts"].get<bool>();
                const int width = std::clamp(whole(args, "width", 800), 64, 4000);
                const int height = std::clamp(whole(args, "height", 500), 64, 4000);
                const auto seen = [&](const char* name, double& opacity) {
                    if (args.contains(name)) opacity = 1 - std::clamp(number(args, name), 0.0, 100.0) / 100;
                };
                seen("enclosure_transparency", options.opacity.enclosure);
                seen("parts_transparency", options.opacity.bodies);
                seen("board_transparency", options.opacity.board);
                io::Scene scene = io::buildScene(board, options);
                const io::Camera camera = io::fitCamera(scene, width, height, number(args, "yaw", -30), number(args, "pitch", 50));
                if (args.contains("section_axis")) {
                    const std::string axis = args["section_axis"].get<std::string>();
                    if (axis != "x" && axis != "y" && axis != "z") throw ToolError("section_axis is x, y or z");
                    io::Section section;
                    section.on = true;
                    section.axis = axis[0] - 'x';
                    const Vec3 lo = scene.bounds.min, hi = scene.bounds.max;
                    section.at = number(args, "section_at", section.axis == 0 ? (lo.x + hi.x) / 2 : section.axis == 1 ? (lo.y + hi.y) / 2 : (lo.z + hi.z) / 2);
                    section.flip = args.value("section_flip", false);
                    scene = io::Cutter(scene, board).cut(section);
                }
                const std::string png = io::encodePng(io::render(scene, camera, io::colourOf(options.style.canvas)));
                json dimensions = json::array();
                for (const Dimension& dimension : board.dimensions) {
                    dimensions.push_back(dimensionJson(dimension));
                }
                if (args.contains("path")) {
                    json result = deliver(args, "png", png);
                    result["dimensions"] = dimensions;
                    return result;
                }
                return json{{"width", width}, {"height", height}, {"dimensions", dimensions}, {"_png", io::toBase64(png)}};
            }});

        add("undo", {"Undo the last edit.", json::object(), {}, false, [this](const json&) {
                if (!session.undo()) {
                    throw ToolError("There is nothing to undo");
                }
                return summary();
            }});

        add("redo", {"Redo the edit that was undone last.", json::object(), {}, false, [this](const json&) {
                if (!session.redo()) {
                    throw ToolError("There is nothing to redo");
                }
                return summary();
            }});
    }

    // The colours and the font a picture is asked for in.
    io::DrawingStyle styleOf(const json& args) const {
        io::DrawingStyle style = io::drawingStyle(text(args, "colours", "ctrleda"));
        if (args.contains("font") && !text(args, "font").empty()) {
            style.font = text(args, "font");
        }
        return style;
    }

    // Schematic positions land on a 1.27 mm grid, so pins, wires and labels meet exactly.
    static Point schPoint(double xMm, double yMm) {
        const Coord grid = kSchematicGrid / 2;
        const auto snap = [&](double mm) { return static_cast<Coord>(std::llround(static_cast<double>(fromMm(mm)) / static_cast<double>(grid))) * grid; };
        return {snap(xMm), snap(yMm)};
    }

    // Every unit of a part drawn in several units, in the order they were placed.
    std::vector<const SchSymbol*> schUnitsOf(const std::string& reference) {
        std::vector<const SchSymbol*> units;
        for (const SchSymbol& symbol : sch().symbols) {
            if (symbol.reference == reference) units.push_back(&symbol);
        }
        if (units.empty()) throw ToolError("There is no part with the reference '" + reference + "' in the schematic");
        return units;
    }

    SchSymbol& schSymbolOf(const std::string& reference) {
        const int index = sch().findSymbol(reference);
        if (index < 0) {
            throw ToolError("There is no part with the reference '" + reference + "' in the schematic");
        }
        return sch().symbols[index];
    }

    json symbolJson(const SchSymbol& symbol) const {
        json pins = json::array();
        for (const SymbolPin& pin : symbol.symbol.pins) {
            pins.push_back({{"number", pin.number}, {"name", pin.name}, {"at", mmPoint(pinPosition(symbol, pin))}});
        }
        json result = {{"reference", symbol.reference}, {"value", symbol.value}, {"symbol", symbol.symbol.name},
                       {"footprint", symbol.footprint}, {"at", mmPoint(symbol.position)},
                       {"rotation", symbol.rotation}, {"mirror", symbol.mirror}, {"pins", pins}};
        if (symbol.symbol.units > 1) {
            result["unit"] = symbol.unit;
            result["units"] = symbol.symbol.units;
        }
        if (symbol.doNotPlace) {
            result["do_not_place"] = true;
        }
        if (!symbol.fields.empty()) {
            result["fields"] = symbol.fields;
        }
        return result;
    }

    void applySymbolFields(SchSymbol& symbol, const json& args) {
        if (args.contains("rotation")) {
            const double rotation = number(args, "rotation");
            if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270) {
                throw ParamError("'rotation' must be 0, 90, 180 or 270");
            }
            symbol.rotation = static_cast<int>(rotation);
        }
        if (args.contains("mirror")) symbol.mirror = args["mirror"].get<bool>();
        if (args.contains("value")) symbol.value = text(args, "value");
        if (args.contains("footprint")) symbol.footprint = text(args, "footprint");
        if (args.contains("do_not_place")) symbol.doNotPlace = args["do_not_place"].get<bool>();
        if (args.contains("fields")) {
            if (!args["fields"].is_object()) {
                throw ParamError("'fields' must be an object of texts");
            }
            for (const auto& [key, value] : args["fields"].items()) {
                if (!value.is_string()) {
                    throw ParamError("'fields' must be an object of texts");
                }
                if (value.get<std::string>().empty()) {
                    symbol.fields.erase(key);
                } else {
                    symbol.fields[key] = value.get<std::string>();
                }
            }
        }
    }

    // The footprints named in 'references', as indices into the board.
    std::vector<int> footprintIndices(const json& args) {
        if (!args.contains("references") || !args["references"].is_array()) {
            throw ParamError("'references' must be a list of references");
        }
        std::vector<int> indices;
        for (const json& entry : args["references"]) {
            if (!entry.is_string()) {
                throw ParamError("'references' must be a list of references");
            }
            const std::string reference = entry.get<std::string>();
            footprintOf(reference);
            indices.push_back(board.findFootprint(reference));
        }
        return indices;
    }

    void applyFootprintFields(Footprint& footprint, const json& args) {
        if (args.contains("rotation")) footprint.rotation = number(args, "rotation");
        if (args.contains("side")) {
            const std::string side = text(args, "side");
            if (side != "front" && side != "back") {
                throw ParamError("'side' must be front or back");
            }
            footprint.side = side == "front" ? Side::Front : Side::Back;
        }
        if (args.contains("value")) footprint.value = text(args, "value");
        if (args.contains("do_not_place")) footprint.doNotPlace = args["do_not_place"].get<bool>();
        if (args.contains("locked")) footprint.locked = args["locked"].get<bool>();
        for (const auto& [key, slot] : {std::pair<const char*, std::optional<Coord>*>{"mask_expansion", &footprint.maskExpansion}, {"paste_shrink", &footprint.pasteShrink}}) {
            if (!args.contains(key)) continue;
            const double value = number(args, key);
            if (value < 0) slot->reset();
            else *slot = fromMm(value);
        }
        if (args.contains("fields")) {
            if (!args["fields"].is_object()) {
                throw ParamError("'fields' must be an object of texts");
            }
            for (const auto& [key, value] : args["fields"].items()) {
                if (!value.is_string()) {
                    throw ParamError("'fields' must be an object of texts");
                }
                if (value.get<std::string>().empty()) {
                    footprint.fields.erase(key);
                } else {
                    footprint.fields[key] = value.get<std::string>();
                }
            }
        }
    }

    // ---- protocol ----------------------------------------------------------

    json toolsList() const {
        json list = json::array();
        for (const std::string& name : toolOrder) {
            const Tool& tool = tools.at(name);
            list.push_back({{"name", name}, {"description", tool.description},
                            {"inputSchema", {{"type", "object"},
                                             {"properties", tool.properties.is_null() ? json::object() : tool.properties},
                                             {"required", tool.required}}}});
        }
        return {{"tools", list}};
    }

    json callTool(const json& params) {
        if (!params.is_object() || !params.contains("name") || !params["name"].is_string()) {
            throw ParamError("'name' must be the name of a tool");
        }
        const auto it = tools.find(params["name"].get<std::string>());
        if (it == tools.end()) {
            throw ParamError("Unknown tool: " + params["name"].get<std::string>());
        }
        json args = params.contains("arguments") ? params["arguments"] : json::object();
        if (!args.is_object()) {
            throw ParamError("'arguments' must be an object");
        }
        // Some clients write out every argument they know and put null where nothing was given.
        for (auto argument = args.begin(); argument != args.end();) {
            argument = argument->is_null() ? args.erase(argument) : std::next(argument);
        }
        for (const std::string& key : it->second.required) {
            if (!args.contains(key)) {
                throw ParamError("'" + key + "' is required");
            }
        }
        if (it->second.properties.is_object()) {
            for (const auto& [key, schema] : it->second.properties.items()) {
                if (args.contains(key)) validate(schema, args[key], key);
            }
        }
        // An edit that fails leaves the board exactly as it was.
        const Board before = it->second.edits ? board : Board();
        bool counted = false;   // it is a step to undo already
        const auto restore = [&] {
            if (!it->second.edits) return;
            if (counted) session.forgetCheckpoint();
            board = before;
        };
        try {
            json result = it->second.call(args);
            // A picture goes back as a picture, not as text.
            json picture;
            if (result.contains("_png")) {
                picture = {{"type", "image"}, {"data", result["_png"]}, {"mimeType", "image/png"}};
                result.erase("_png");
            }
            if (it->second.edits) {
                dropBrokenDimensions(board);
                refreshLayerDimensions(board);
                // Poured copper follows every edit. autoroute and board_open pour it themselves.
                if (!board.zones.empty() && it->first != "autoroute" && it->first != "board_open") {
                    fillZones(board);
                }
                Board now = std::move(board);
                board = before;
                session.checkpoint();
                counted = true;
                board = std::move(now);
            }
            {
                const std::vector<int> shown = session.editedSheet;  // of the window, when the program is open
                session.editedSheet = sheetPath;
                session.notify();
                session.editedSheet = shown;
            }
            json content = {{{"type", "text"}, {"text", written(result)}}};
            if (!picture.is_null()) {
                content.push_back(picture);
            }
            return {{"content", content}, {"structuredContent", result}, {"isError", false}};
        } catch (const ToolError& error) {
            restore();
            return {{"content", {{{"type", "text"}, {"text", error.what()}}}}, {"isError", true}};
        } catch (const ParamError&) {
            restore();
            throw;
        } catch (const json::exception&) {
            restore();
            throw;
        } catch (const std::exception& error) {
            // A file that cannot be written, a damaged one, no memory left: the call fails, the server and the program
            // it may run in go on.
            restore();
            return {{"content", {{{"type", "text"}, {"text", error.what()}}}}, {"isError", true}};
        } catch (...) {
            restore();
            throw;
        }
    }

    json initialize(const json& params) const {
        std::string version(kProtocolVersions.front());
        if (params.is_object() && params.contains("protocolVersion") &&
            params["protocolVersion"].is_string()) {
            const std::string requested = params["protocolVersion"].get<std::string>();
            if (std::find(kProtocolVersions.begin(), kProtocolVersions.end(), requested) !=
                kProtocolVersions.end()) {
                version = requested;
            }
        }
        return {{"protocolVersion", version},
                {"capabilities", {{"tools", {{"listChanged", false}}}}},
                {"serverInfo", {{"name", "ctrleda"}, {"version", CTRLEDA_VERSION}}},
                {"instructions",
                 "ctrlEDA is a printed circuit board design program. Lengths are in millimetres, X goes "
                 "right and Y goes up, angles are counter-clockwise. A design can start from a "
                 "schematic: sch_place the parts, sch_connect their pins (or sch_wire and sch_label), "
                 "check sch_info, then sch_to_board. Usual order of work on the board: board_new, "
                 "library_import_kicad or library_open, footprint_place and net_connect (or "
                 "netlist_import_kicad), zone_add for ground and power, autoroute, "
                 "drc_check, render_svg to look at the result, export_fabrication for the "
                 "manufacturing files. Call board_info to see where things stand. Edits are undoable."}};
    }
};

namespace {

json errorResponse(const json& id, int code, const std::string& message) {
    return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
}

}  // namespace

Server::Server() : m_impl(std::make_unique<Impl>()) {}
Server::Server(Session& session) : m_impl(std::make_unique<Impl>(session)) {}
Server::~Server() = default;

std::string Server::handleMessage(const std::string& message, bool* unreadable) {
    if (unreadable) *unreadable = false;
    // The answer to one message; null for a notification.
    const auto answer = [this](const json& request) -> json {
        // The id goes back with the answer: only what JSON-RPC allows for one.
        json id;
        if (request.is_object() && request.contains("id") && (request["id"].is_string() || request["id"].is_number())) id = request["id"];
        const auto isText = [&](const char* key) { return request.contains(key) && request[key].is_string(); };
        if (!request.is_object() || !isText("jsonrpc") || request["jsonrpc"] != "2.0" || !isText("method") ||
            (request.contains("id") && id.is_null() && !request["id"].is_null())) {
            return errorResponse(id, kInvalidRequest, "Invalid request");
        }
        if (!request.contains("id")) return {};  // notifications/initialized, notifications/cancelled, ...
        const std::string method = request["method"].get<std::string>();
        const json params = request.contains("params") ? request["params"] : json::object();
        try {
            json result;
            if (method == "initialize") {
                result = m_impl->initialize(params);
            } else if (method == "ping") {
                result = json::object();
            } else if (method == "tools/list") {
                result = m_impl->toolsList();
            } else if (method == "tools/call") {
                result = m_impl->callTool(params);
            } else {
                return errorResponse(id, kMethodNotFound, "Method not found: " + method);
            }
            return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
        } catch (const ParamError& error) {
            return errorResponse(id, kInvalidParams, error.what());
        } catch (const json::exception& error) {
            return errorResponse(id, kInvalidParams, error.what());
        } catch (const std::exception& error) {
            // What went wrong inside is written here, for the one who runs the program; the client is told only that it did.
            std::cerr << "ctrleda mcp: " << method << ": " << error.what() << std::endl;
            return errorResponse(id, kInternalError, "Internal error");
        } catch (...) {
            std::cerr << "ctrleda mcp: " << method << ": unknown error" << std::endl;
            return errorResponse(id, kInternalError, "Internal error");
        }
    };
    try {
        if (tooDeep(message)) return written(errorResponse(nullptr, kInvalidRequest, "Arrays and objects within each other too deep"));
        const json request = json::parse(message, nullptr, false);
        if (request.is_discarded()) {
            if (unreadable) *unreadable = true;
            return written(errorResponse(nullptr, kParseError, "Parse error"));
        }
        if (!request.is_array()) {
            const json one = answer(request);
            return one.is_null() ? std::string() : written(one);
        }
        if (request.empty() || request.size() > kLargestBatch) {
            return written(errorResponse(nullptr, kInvalidRequest, request.empty() ? "An empty batch" : "Too many messages in one batch"));
        }
        json answers = json::array();
        for (const json& each : request) {
            json one = answer(each);
            if (!one.is_null()) answers.push_back(std::move(one));
        }
        return answers.empty() ? std::string() : written(answers);
    } catch (const std::exception& error) {
        std::cerr << "ctrleda mcp: " << error.what() << std::endl;
        return R"({"error":{"code":-32603,"message":"Internal error"},"id":null,"jsonrpc":"2.0"})";
    }
}

void Server::run(std::istream& in, std::ostream& out) {
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::string response = handleMessage(line);
        if (!response.empty()) {
            out << response << '\n' << std::flush;
        }
    }
}

}  // namespace ctrleda::mcp
