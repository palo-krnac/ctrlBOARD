// ctrlboard-cli: headless ctrlBOARD.
//
//   ctrlboard-cli mcp        run the Model Context Protocol server on stdin/stdout
//   ctrlboard-cli convert-kicad <folder or file>... -o <library.ctrllib>
//                            convert KiCad footprints and symbols to a ctrlBOARD library
//   ctrlboard-cli --version  print the version

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ctrlboard/core/BasicLibrary.h"
#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/ModelFile.h"
#include "ctrlboard/io/KicadImport.h"
#include "ctrlboard/mcp/Session.h"

#include "ctrlboard/mcp/Server.h"
#include "ctrlboard/step/Step.h"

namespace {

void printUsage(std::ostream& out) {
    out << "ctrlboard-cli " << CTRLBOARD_VERSION << "\n\n"
        << "Usage:\n"
        << "  ctrlboard-cli mcp        Run the MCP server on stdin/stdout (for AI agents)\n"
        << "  ctrlboard-cli convert-kicad <folder or file>... -o <library.ctrllib>\n"
        << "                            Convert KiCad footprints (.kicad_mod) and symbols (.kicad_sym),\n"
        << "                            found in the folders and below them, to one ctrlBOARD library.\n"
        << "                            --field name=value        add a field to every part (repeatable)\n"
        << "                            --only-used-footprints    leave out footprints no symbol uses\n"
        << "                            --models <folder>         STEP files of the 3D models the footprints name; may be given more than once\n"
        << "  ctrlboard-cli import-kicad <project.kicad_pro | .pro | .kicad_sch | .sch | .kicad_pcb> -o <board.ctrlboard>\n"
        << "                            Bring a whole KiCad project over: its schematic with all sheets and its board.\n"
        << "  ctrlboard-cli footprint-graphics <folder or file>... --into <library.ctrllib>\n"
        << "                            Give the footprints of a library their silkscreen, fabrication outline,\n"
        << "                            courtyard and texts from KiCad footprints of the same name.\n"
        << "  ctrlboard-cli basic-models <folder> -o <file.ctrllib>   the basic library with 3D models from KiCad's STEP files\n"
        << "  ctrlboard-cli basic-models --names                      the model files that command looks for\n"
        << "  ctrlboard-cli --version  Print the version\n";
}

// Converts every KiCad footprint and symbol under the given paths into one library file.
void writeLibraryWithModels(const std::string& output, std::vector<ctrlboard::core::Footprint> footprints,
                            const std::vector<ctrlboard::core::SymbolDef>& symbols);

// Where the desktop program keeps the user's libraries: installed library
// packs and the user's own parts. Empty when the home folder is not known.
std::filesystem::path userLibraryFolder() {
#if defined(_WIN32)
    const char* base = std::getenv("LOCALAPPDATA");
    return base ? std::filesystem::path(base) / "ctrl32" / "ctrlBOARD" / "libraries" : std::filesystem::path();
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    return home ? std::filesystem::path(home) / "Library" / "Application Support" / "ctrl32" / "ctrlBOARD" / "libraries" : std::filesystem::path();
#else
    if (const char* data = std::getenv("XDG_DATA_HOME")) {
        return std::filesystem::path(data) / "ctrl32" / "ctrlBOARD" / "libraries";
    }
    const char* home = std::getenv("HOME");
    return home ? std::filesystem::path(home) / ".local" / "share" / "ctrl32" / "ctrlBOARD" / "libraries" : std::filesystem::path();
#endif
}

int convertKicad(const std::vector<std::string>& inputs, const std::string& output,
                 const std::map<std::string, std::string>& fields, bool onlyUsedFootprints,
                 const std::vector<std::string>& models) {
    std::unique_ptr<ctrlboard::step::ModelFinder> finder;
    if (!models.empty()) {
        if (!ctrlboard::step::available()) {
            std::cerr << "This build of ctrlBOARD cannot read STEP files (it was made without Open CASCADE)\n";
            return 1;
        }
        finder = std::make_unique<ctrlboard::step::ModelFinder>(models.front());
        for (std::size_t i = 1; i < models.size(); ++i) {
            finder->addFolder(models[i]);
        }
    }
    namespace fs = std::filesystem;
    using namespace ctrlboard;
    std::map<std::string, io::KicadModel> named;  // the model each footprint names
    std::vector<fs::path> files;
    for (const std::string& input : inputs) {
        std::error_code error;
        if (fs::is_directory(input, error)) {
            for (const fs::directory_entry& entry : fs::recursive_directory_iterator(input, error)) {
                if (entry.is_regular_file(error)) {
                    files.push_back(entry.path());
                }
            }
        } else {
            files.push_back(input);
        }
    }
    std::sort(files.begin(), files.end());

    // Later files replace earlier ones of the same name.
    std::map<std::string, core::Footprint> footprints;
    std::map<std::string, core::SymbolDef> symbols;
    int failed = 0;
    for (const fs::path& file : files) {
        const std::string extension = file.extension().string();
        if (extension != ".kicad_mod" && extension != ".kicad_sym") {
            continue;
        }
        try {
            const std::string text = io::readTextFile(file.string());
            if (extension == ".kicad_mod") {
                core::Footprint footprint = io::importKicadFootprint(text);
                if (footprint.name.empty()) {
                    footprint.name = file.stem().string();
                }
                if (finder) {
                    named[footprint.name] = io::kicadFootprintModel(text);  // read later, for the footprints that are kept
                }
                footprints[footprint.name] = std::move(footprint);
            } else {
                for (core::SymbolDef& symbol : io::importKicadSymbols(text)) {
                    symbols[symbol.name] = std::move(symbol);
                }
            }
        } catch (const std::exception& error) {
            std::cerr << file.string() << ": " << error.what() << '\n';
            ++failed;
        }
    }
    std::vector<core::SymbolDef> symbolList;
    std::map<std::string, bool> used;
    int withoutFootprint = 0;
    int unknownFootprint = 0;
    for (auto& [name, symbol] : symbols) {
        if (!symbol.power) {
            withoutFootprint += symbol.footprint.empty();
            unknownFootprint += !symbol.footprint.empty() && !footprints.count(symbol.footprint);
        }
        used[symbol.footprint] = true;
        // Fields given on the command line mark where the part comes from.
        for (const auto& [key, value] : fields) {
            symbol.fields.try_emplace(key, value);
        }
        symbolList.push_back(std::move(symbol));
    }
    std::vector<core::Footprint> footprintList;
    for (auto& [name, footprint] : footprints) {
        if (onlyUsedFootprints && !used.count(name)) {
            continue;
        }
        for (const auto& [key, value] : fields) {
            footprint.fields.try_emplace(key, value);
        }
        if (finder) {
            const io::KicadModel& model = named[name];
            step::Placement placement;
            std::copy(model.offset, model.offset + 3, placement.offset);
            std::copy(model.rotate, model.rotate + 3, placement.rotate);
            std::copy(model.scale, model.scale + 3, placement.scale);
            footprint.model = finder->find(model.file, placement);
            if (footprint.model) {
                std::copy(model.offset, model.offset + 3, footprint.modelPlacement.offset);
                std::copy(model.rotate, model.rotate + 3, footprint.modelPlacement.rotate);
                std::copy(model.scale, model.scale + 3, footprint.modelPlacement.scale);
            }
        }
        footprintList.push_back(std::move(footprint));
    }
    try {
        writeLibraryWithModels(output, footprintList, symbolList);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    if (finder) {
        int withModel = 0;
        for (const core::Footprint& footprint : footprintList) {
            withModel += footprint.model ? 1 : 0;
        }
        std::cout << "footprints with a 3D model: " << withModel << "\nmodels not found: " << finder->missing()
                  << "\nmodels that could not be read: " << finder->unreadable() << '\n';
    }
    std::cout << "footprints: " << footprintList.size() << "\nsymbols: " << symbolList.size()
              << "\nsymbols without a footprint: " << withoutFootprint
              << "\nsymbols whose footprint is not in this library: " << unknownFootprint
              << "\nfiles that could not be read: " << failed << '\n';
    return failed == 0 ? 0 : 3;
}

// Writes a library and, beside it, the file with the 3D models of its
// footprints. In the library the footprints only name their models.
void writeLibraryWithModels(const std::string& output, std::vector<ctrlboard::core::Footprint> footprints,
                            const std::vector<ctrlboard::core::SymbolDef>& symbols) {
    using namespace ctrlboard;
    std::map<std::string, std::shared_ptr<const core::Mesh3>> models;
    std::map<const core::Mesh3*, std::string> names;
    for (core::Footprint& footprint : footprints) {
        if (!footprint.model) {
            continue;
        }
        auto known = names.find(footprint.model.get());
        if (known == names.end()) {
            // The same STEP file placed two ways is two models.
            std::string name = footprint.model->source;
            for (int n = 2; models.count(name); ++n) {
                name = footprint.model->source + " (" + std::to_string(n) + ")";
            }
            models[name] = footprint.model;
            known = names.emplace(footprint.model.get(), name).first;
        }
        footprint.modelName = known->second;
    }
    io::writeTextFile(output, io::writeLibrary(footprints, symbols, false));
    std::filesystem::path beside = output;
    beside.replace_extension(".ctrlmodels");
    if (models.empty()) {
        std::error_code error;
        std::filesystem::remove(beside, error);
    } else {
        io::writeModelFile(beside.string(), models);
    }
}

// The name of the 3D model in KiCad's model library for a footprint of
// ctrlBOARD's basic library; empty when there is none.
std::string basicModelName(const std::string& name) {
    static const std::map<std::string, std::string> metric = {{"0402", "1005"}, {"0603", "1608"}, {"0805", "2012"}, {"1206", "3216"},
                                                              {"1210", "3225"}, {"2010", "5025"}, {"2512", "6332"}};
    for (const char* kind : {"R_", "C_", "L_", "D_", "LED_"}) {
        if (name.rfind(kind, 0) == 0) {
            const auto size = metric.find(name.substr(std::string(kind).size()));
            return size == metric.end() ? std::string() : name + "_" + size->second + "Metric";
        }
    }
    if (name.rfind("PinHeader_", 0) == 0) {
        return name + "_Vertical";
    }
    static const std::map<std::string, std::string> packages = {
        {"SOIC-8_3.9mm_P1.27mm", "SOIC-8_3.9x4.9mm_P1.27mm"},     {"SOIC-14_3.9mm_P1.27mm", "SOIC-14_3.9x8.7mm_P1.27mm"},
        {"SOIC-16_3.9mm_P1.27mm", "SOIC-16_3.9x9.9mm_P1.27mm"},   {"TSSOP-8_4.4mm_P0.65mm", "TSSOP-8_4.4x3mm_P0.65mm"},
        {"TSSOP-14_4.4mm_P0.65mm", "TSSOP-14_4.4x5mm_P0.65mm"},   {"TSSOP-16_4.4mm_P0.65mm", "TSSOP-16_4.4x5mm_P0.65mm"},
        {"TSSOP-20_4.4mm_P0.65mm", "TSSOP-20_4.4x6.5mm_P0.65mm"}, {"TSSOP-24_4.4mm_P0.65mm", "TSSOP-24_4.4x7.8mm_P0.65mm"},
        {"TSSOP-28_4.4mm_P0.65mm", "TSSOP-28_4.4x9.7mm_P0.65mm"}, {"SOT-23", "SOT-23"},
        {"SOT-23-5", "SOT-23-5"},                                 {"SOT-23-6", "SOT-23-6"},
        {"SOT-223", "SOT-223"}};
    const auto package = packages.find(name);
    if (package != packages.end()) {
        return package->second;
    }
    if (name.find("QFN-") != std::string::npos) {
        return name;
    }
    return {};
}

// Gives the footprints of a library file their drawings (silkscreen,
// fabrication outline, courtyard, texts) from KiCad footprints of the same
// name. Pads, models and symbols of the library stay as they are.
int footprintGraphics(const std::vector<std::string>& inputs, const std::string& library,
                      const std::map<std::string, std::string>& aliases) {
    namespace fs = std::filesystem;
    using namespace ctrlboard;
    std::map<std::string, fs::path> byName;
    for (const std::string& input : inputs) {
        std::error_code error;
        if (fs::is_directory(input, error)) {
            for (const fs::directory_entry& entry : fs::recursive_directory_iterator(input, error)) {
                if (entry.is_regular_file(error) && entry.path().extension() == ".kicad_mod") {
                    byName[entry.path().stem().string()] = entry.path();
                }
            }
        } else if (fs::path(input).extension() == ".kicad_mod") {
            byName[fs::path(input).stem().string()] = input;
        }
    }
    try {
        const std::string text = io::readTextFile(library);
        if (text.find("\"models\"") != std::string::npos) {
            std::cerr << library << " holds its 3D models itself; this command is for libraries with a .ctrlmodels file\n";
            return 1;
        }
        std::vector<core::Footprint> footprints = io::readLibrary(text);
        const std::vector<core::SymbolDef> symbols = io::readLibrarySymbols(text);
        int drawn = 0, missing = 0;
        for (core::Footprint& footprint : footprints) {
            auto found = byName.find(footprint.name);
            if (const auto alias = aliases.find(footprint.name); alias != aliases.end()) {
                found = byName.find(alias->second);
            }
            if (found == byName.end()) {
                found = byName.find(footprint.name + "_Vertical");  // pin headers of the basic library
            }
            if (found == byName.end()) {
                // The basic library shortens KiCad's names: R_0402 is R_0402_1005Metric there.
                // Of the names that go on with "_", the shortest is the plain footprint.
                const std::string prefix = footprint.name + "_";
                for (auto next = byName.lower_bound(prefix); next != byName.end() && next->first.rfind(prefix, 0) == 0; ++next) {
                    if (found == byName.end() || next->first.size() < found->first.size()) found = next;
                }
            }
            if (found == byName.end()) {
                ++missing;
                continue;
            }
            try {
                footprint.graphics = io::importKicadFootprint(io::readTextFile(found->second.string())).graphics;
                drawn += footprint.graphics.empty() ? 0 : 1;
            } catch (const std::exception& error) {
                std::cerr << found->second.string() << ": " << error.what() << '\n';
                ++missing;
            }
        }
        io::writeTextFile(library, io::writeLibrary(footprints, symbols, false));
        std::cout << "footprints: " << footprints.size() << "\nwith drawings now: " << drawn << "\nno KiCad footprint of that name: " << missing << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}


// Gives the footprints of the basic library their 3D models from a folder of
// KiCad's STEP models and writes them as a library. A model that does not
// sit on the pads of its footprint is left out and named.
int basicModels(const std::string& folder, const std::string& output, bool namesOnly) {
    using namespace ctrlboard;
    if (namesOnly) {
        for (const auto& [name, footprint] : core::basicFootprints()) {
            const std::string model = basicModelName(name);
            if (!model.empty()) {
                std::cout << model << '\n';
            }
        }
        return 0;
    }
    if (!step::available()) {
        std::cerr << "This build of ctrlBOARD cannot read STEP files (it was made without Open CASCADE)\n";
        return 1;
    }
    step::ModelFinder finder(folder);
    std::vector<core::Footprint> footprints;
    int skipped = 0;
    for (auto [name, footprint] : core::basicFootprints()) {
        std::string model = basicModelName(name);
        // A QFN of the same body with another thermal pad looks the same from outside.
        const std::size_t pad = model.find("_EP");
        if (!model.empty() && finder.nameStartingWith(model).empty() && pad != std::string::npos) {
            model = finder.nameStartingWith(model.substr(0, pad + 3));
        }
        // KiCad draws the SOT-223 standing, the basic library has it lying with the tab on top.
        step::Placement placement;
        if (name == "SOT-223") {
            placement.rotate[2] = -90;
        }
        footprint.model = model.empty() ? nullptr : finder.find(model, placement);
        if (!footprint.model) {
            continue;
        }
        // The model must lie over the pads: the same middle, give or take.
        double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
        for (const core::Pad& pad : footprint.pads) {
            minX = std::min(minX, core::toMm(pad.offset.x)), maxX = std::max(maxX, core::toMm(pad.offset.x));
            minY = std::min(minY, core::toMm(pad.offset.y)), maxY = std::max(maxY, core::toMm(pad.offset.y));
        }
        const core::Mesh3& m = *footprint.model;
        const double dx = (m.min[0] + m.max[0]) / 2 - (minX + maxX) / 2, dy = (m.min[1] + m.max[1]) / 2 - (minY + maxY) / 2;
        const bool lying = (maxX - minX > maxY - minY + 0.5) != (m.max[0] - m.min[0] > m.max[1] - m.min[1] + 0.5) &&
                           std::abs((maxX - minX) - (maxY - minY)) > 0.5 && std::abs((m.max[0] - m.min[0]) - (m.max[1] - m.min[1])) > 0.5;
        if (std::abs(dx) > 0.6 || std::abs(dy) > 0.6 || lying) {
            std::cerr << name << ": the model " << model << " does not sit on the pads (off by " << dx << ", " << dy << " mm), left out\n";
            ++skipped;
            continue;
        }
        footprint.fields["model_source"] = "KiCad packages3D, " + model + ".step";
        footprint.fields["model_license"] = "CC-BY-SA-4.0 with the KiCad library exception";
        footprints.push_back(std::move(footprint));
    }
    try {
        writeLibraryWithModels(output, footprints, {});
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "footprints with a 3D model: " << footprints.size() << "\nmodels not found: " << finder.missing()
              << "\nmodels that could not be read: " << finder.unreadable() << "\nmodels that do not fit: " << skipped << '\n';
    return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::string_view command = argc > 1 ? argv[1] : "";

    if (command == "mcp") {
        // stdout carries protocol messages only; diagnostics go to stderr.
        std::ios::sync_with_stdio(false);
        // The libraries that come with the program sit next to it.
        ctrlboard::mcp::Session session;
        std::error_code error;
        const std::filesystem::path beside = std::filesystem::weakly_canonical(std::filesystem::path(argv[0]), error).parent_path() / "libraries";
        if (const char* folder = std::getenv("CTRLBOARD_LIBRARIES")) {
            session.loadLibraries(folder);
        } else {
            if (std::filesystem::is_directory(beside, error)) {
                session.loadLibraries(beside.string());
            }
            // Library packs the user installed, and the user's own parts.
            const std::filesystem::path mine = userLibraryFolder();
            if (!mine.empty() && std::filesystem::is_directory(mine, error)) {
                session.loadLibraries(mine.string());
                session.loadOwnLibrary((mine / "own.ctrllib").string());
            }
        }
        ctrlboard::mcp::Server server(session);
        server.run(std::cin, std::cout);
        return 0;
    }
    if (command == "basic-models") {
        std::string folder, output;
        bool names = false;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "-o" && i + 1 < argc) {
                output = argv[++i];
            } else if (argument == "--names") {
                names = true;
            } else {
                folder = argv[i];
            }
        }
        if (!names && (folder.empty() || output.empty())) {
            std::cerr << "basic-models needs a folder of STEP files and -o <file.ctrllib>\n";
            return 2;
        }
        return basicModels(folder, output, names);
    }
    if (command == "import-kicad") {
        std::string input, output;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "-o" && i + 1 < argc) {
                output = argv[++i];
            } else {
                input = argument;
            }
        }
        if (input.empty() || output.empty()) {
            std::cerr << "import-kicad needs a KiCad project and -o <board.ctrlboard>\n";
            return 2;
        }
        try {
            ctrlboard::io::KicadProjectReport report;
            const ctrlboard::core::Board board = ctrlboard::io::importKicadProject(input, &report);
            ctrlboard::io::saveBoard(board, output);
            std::cout << "Schematic: " << report.sheets << " sheets, " << report.symbols << " parts, " << report.wires << " wires, " << report.labels
                      << " net names\nBoard: " << report.footprints << " footprints, " << report.tracks << " tracks, " << report.vias << " vias, "
                      << report.zones << " zones, " << board.copperLayers << " copper layers\n";
            // How well the two agree: the pins of each net of the schematic should lie on one net of the board.
            std::map<std::pair<std::string, std::string>, int> padNet;
            for (const ctrlboard::core::Footprint& part : board.footprints) {
                for (const ctrlboard::core::Pad& pad : part.pads) padNet[{part.reference, pad.name}] = pad.net;
            }
            const ctrlboard::core::SchConnectivity nets = ctrlboard::core::findSchematicNets(board.schematic);
            int agree = 0, differ = 0, absent = 0;
            for (const ctrlboard::core::SchNet& net : nets.nets) {
                std::map<int, int> seen;
                for (const auto& [reference, pin] : net.pins) {
                    for (const std::string& pad : ctrlboard::core::expandPinNumber(pin)) {
                        const auto found = padNet.find({reference, pad});
                        if (found == padNet.end()) {
                            ++absent;
                        } else {
                            ++seen[found->second];
                        }
                    }
                }
                int most = 0, all = 0;
                for (const auto& [id, count] : seen) most = std::max(most, count), all += count;
                agree += most;
                differ += all - most;
            }
            std::map<std::string, int> problems;
            for (const ctrlboard::core::SchProblem& problem : nets.problems) ++problems[problem.type];
            if (!board.footprints.empty() && !nets.nets.empty()) {
                std::cout << "Pins of the schematic on the net the board has them on: " << agree << ", on another: " << differ << ", not on the board: " << absent << "\n";
            }
            for (const auto& [type, count] : problems) std::cout << "  check of the schematic: " << type << " " << count << "\n";
            for (const std::string& note : report.notes) std::cout << "Note: " << note << "\n";
        } catch (const std::exception& error) {
            std::cerr << error.what() << "\n";
            return 1;
        }
        return 0;
    }
    if (command == "footprint-graphics") {
        std::vector<std::string> inputs;
        std::string library;
        std::map<std::string, std::string> aliases;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "--into" && i + 1 < argc) {
                library = argv[++i];
            } else if (argument == "--alias" && i + 1 < argc) {
                // --alias SOIC-8_3.9mm_P1.27mm=SOIC-8_3.9x4.9mm_P1.27mm: the KiCad name of a footprint
                const std::string pair = argv[++i];
                const std::size_t equals = pair.find('=');
                if (equals != std::string::npos) aliases[pair.substr(0, equals)] = pair.substr(equals + 1);
            } else {
                inputs.emplace_back(argument);
            }
        }
        if (inputs.empty() || library.empty()) {
            std::cerr << "footprint-graphics needs KiCad footprint folders and --into <library.ctrllib>\n";
            return 2;
        }
        return footprintGraphics(inputs, library, aliases);
    }
    if (command == "convert-kicad") {
        std::vector<std::string> inputs;
        std::string output;
        std::map<std::string, std::string> fields;
        bool onlyUsedFootprints = false;
        std::vector<std::string> models;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "-o" && i + 1 < argc) {
                output = argv[++i];
            } else if (argument == "--field" && i + 1 < argc) {
                const std::string pair = argv[++i];
                const std::size_t equals = pair.find('=');
                if (equals != std::string::npos) {
                    fields[pair.substr(0, equals)] = pair.substr(equals + 1);
                }
            } else if (argument == "--models" && i + 1 < argc) {
                models.push_back(argv[++i]);
            } else if (argument == "--only-used-footprints") {
                onlyUsedFootprints = true;
            } else {
                inputs.emplace_back(argument);
            }
        }
        if (inputs.empty() || output.empty()) {
            printUsage(std::cerr);
            return 2;
        }
        return convertKicad(inputs, output, fields, onlyUsedFootprints, models);
    }
    if (command == "--version" || command == "-v") {
        std::cout << CTRLBOARD_VERSION << '\n';
        return 0;
    }
    printUsage(command.empty() || command == "--help" || command == "-h" ? std::cout : std::cerr);
    return command.empty() || command == "--help" || command == "-h" ? 0 : 2;
}
