#include "ctrlboard/io/Simulation.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#include <cstdint>
#include <iterator>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "ctrlboard/io/Outputs.h"

namespace ctrlboard::io {

std::string spiceNode(const std::string& name) {
    std::string upper;
    for (char c : name) upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (upper == "GND" || upper == "0" || upper == "VSS" || upper == "AGND" || upper == "DGND") return "0";
    std::string clean;
    for (char c : name) clean += std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '+' || c == '-' || c == '.' ? c : '_';
    return clean.empty() ? std::string("N") : clean;
}

std::vector<std::string> spiceNodes(const core::Schematic& schematic) {
    std::set<std::string> nodes;
    for (const core::SchNet& net : core::findSchematicNets(schematic).nets) {
        const std::string node = spiceNode(net.name);
        if (node != "0" && net.pins.size() > 1) nodes.insert(node);
    }
    return {nodes.begin(), nodes.end()};
}

namespace {

std::string number(double value) {
    std::ostringstream out;
    out.precision(9);
    out << value;
    return out.str();
}

// A probe as ngspice writes it: a node is its voltage, anything with a bracket as it is.
std::string probeName(const std::string& probe) {
    if (probe.find('(') != std::string::npos) return probe;
    return "v(" + spiceNode(probe) + ")";
}

}  // namespace

std::string simulationDeck(const core::Schematic& schematic, const SimAnalysis& analysis, const std::vector<std::string>& probes,
                           const std::string& rawPath, const std::string& title) {
    std::ostringstream control;
    control << ".control\nset filetype=ascii\n";
    switch (analysis.kind) {
        case SimAnalysis::Kind::Op: control << "op\n"; break;
        case SimAnalysis::Kind::Dc:
            control << "dc " << analysis.source << " " << number(analysis.start) << " " << number(analysis.stop) << " " << number(analysis.step) << "\n";
            break;
        case SimAnalysis::Kind::Ac:
            control << "ac dec " << std::max(1, analysis.points) << " " << number(analysis.start) << " " << number(analysis.stop) << "\n";
            break;
        case SimAnalysis::Kind::Tran: control << "tran " << number(analysis.step) << " " << number(analysis.stop) << "\n"; break;
    }
    // ngspice takes the name as it is written, quotes and all: no spaces in it.
    control << "write " << rawPath;
    if (probes.empty()) {
        control << " all";
    } else {
        for (const std::string& probe : probes) control << " " << probeName(probe);
    }
    control << "\nquit\n.endc";
    return spiceNetlist(schematic, title, control.str());
}

SimResult parseSpiceRaw(const std::string& text) {
    SimResult result;
    std::istringstream in(text);
    std::string line;
    std::size_t variables = 0, points = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("Plotname:", 0) == 0) result.plot = line.substr(line.find_first_not_of(' ', 9));
        if (line.rfind("Flags:", 0) == 0) result.complex = line.find("complex") != std::string::npos;
        if (line.rfind("No. Variables:", 0) == 0) variables = std::stoul(line.substr(14));
        if (line.rfind("No. Points:", 0) == 0) points = std::stoul(line.substr(11));
        if (line.rfind("Variables:", 0) == 0) {
            for (std::size_t v = 0; v < variables && std::getline(in, line); ++v) {
                std::istringstream fields(line);
                std::string index, name;
                fields >> index >> name;
                result.names.push_back(name);
            }
        }
        if (line.rfind("Values:", 0) == 0) break;
    }
    if (result.names.empty() || variables == 0) {
        result.error = "ngspice wrote no results";
        return result;
    }
    result.real.assign(variables, {});
    result.imag.assign(variables, {});
    // Each point: its number, then one value per variable, each on its own line; complex ones as re,im.
    std::string token;
    std::size_t variable = 0;
    bool expectIndex = true;
    while (in >> token) {
        if (expectIndex) {
            expectIndex = false;
            variable = 0;
            continue;
        }
        const std::size_t comma = token.find(',');
        result.real[variable].push_back(std::strtod(token.substr(0, comma).c_str(), nullptr));
        result.imag[variable].push_back(comma == std::string::npos ? 0.0 : std::strtod(token.substr(comma + 1).c_str(), nullptr));
        if (++variable == variables) expectIndex = true;
    }
    if (points && result.points() != points) result.error = "the results of ngspice are cut short";
    return result;
}

bool spiceNumber(const std::string& text, double& value) {
    std::string t;
    for (char c : text) {
        if (!std::isspace(static_cast<unsigned char>(c))) t += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (t.empty()) return false;
    char* end = nullptr;
    value = std::strtod(t.c_str(), &end);
    if (end == t.c_str()) return false;
    const std::string rest = end;
    static const std::pair<const char*, double> suffixes[] = {{"meg", 1e6}, {"mil", 25.4e-6}, {"f", 1e-15}, {"p", 1e-12}, {"n", 1e-9}, {"u", 1e-6},
                                                              {"µ", 1e-6}, {"m", 1e-3}, {"k", 1e3}, {"g", 1e9}, {"t", 1e12}};
    for (const auto& [suffix, factor] : suffixes) {
        if (rest.rfind(suffix, 0) == 0) {
            value *= factor;
            return true;
        }
    }
    return rest.empty() || std::isalpha(static_cast<unsigned char>(rest.front())) != 0;
}

namespace {
// The folder of the running program, or empty when it cannot be told.
std::filesystem::path programFolder() {
    std::error_code error;
#ifdef _WIN32
    wchar_t buffer[32768];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer)) return {};
    return std::filesystem::path(std::wstring(buffer, length)).parent_path();
#elif defined(__APPLE__)
    char buffer[4096];
    std::uint32_t size = sizeof buffer;
    if (_NSGetExecutablePath(buffer, &size) != 0) return {};
    const std::filesystem::path real = std::filesystem::weakly_canonical(buffer, error);
    return error ? std::filesystem::path(buffer).parent_path() : real.parent_path();
#else
    const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
    return error ? std::filesystem::path() : self.parent_path();
#endif
}
}  // namespace

std::string findNgspice() {
    const char* path = std::getenv("PATH");
#ifdef _WIN32
    const char separator = ';';
    const std::vector<std::string> names = {"ngspice_con.exe", "ngspice.exe"};
#else
    const char separator = ':';
    const std::vector<std::string> names = {"ngspice"};
#endif
    std::vector<std::filesystem::path> folders;
    // The one the installer puts beside the program comes first: spice/bin in the program's folder.
    if (const std::filesystem::path own = programFolder(); !own.empty()) {
        folders.push_back(own / "spice" / "bin");
        folders.push_back(own / "spice");
    }
    if (path) {
        std::string all = path;
        for (std::size_t from = 0; from <= all.size();) {
            const std::size_t to = std::min(all.find(separator, from), all.size());
            if (to > from) folders.emplace_back(all.substr(from, to - from));
            from = to + 1;
        }
    }
#ifdef __APPLE__
    // A program started from the Finder does not get the PATH of the shell: where Homebrew puts it.
    folders.emplace_back("/opt/homebrew/bin");
    folders.emplace_back("/usr/local/bin");
#endif
#ifdef _WIN32
    folders.emplace_back("C:/Program Files/Spice64/bin");
    folders.emplace_back("C:/Spice64/bin");
    folders.emplace_back("C:/Program Files/KiCad/9.0/bin");
    folders.emplace_back("C:/Program Files/KiCad/8.0/bin");
#endif
    for (const auto& folder : folders) {
        for (const std::string& name : names) {
            std::error_code error;
            const std::filesystem::path candidate = folder / name;
            if (std::filesystem::is_regular_file(candidate, error)) return candidate.string();
        }
    }
    return {};
}

SimResult runSimulation(const core::Schematic& schematic, const SimAnalysis& analysis, const std::vector<std::string>& probes,
                        const std::string& ngspice, const std::string& title) {
    SimResult result;
    const std::string program = ngspice.empty() ? findNgspice() : ngspice;
    if (program.empty()) {
        result.error = "ngspice was not found; install it (ngspice.sourceforge.io) or give its place";
        return result;
    }
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path folder = fs::temp_directory_path() / ("ctrlboard-sim-" + std::to_string(stamp));
    std::error_code error;
    fs::create_directories(folder, error);
    const fs::path deckPath = folder / "circuit.cir", rawPath = folder / "result.raw", logPath = folder / "ngspice.log";
    {
        std::ofstream deck(deckPath);
        deck << simulationDeck(schematic, analysis, probes, "result.raw", title);
    }
    // Models written for PSpice or LTspice (field spice_dialect): ngspice reads them in that simulator's mode.
    const core::Schematic flat = core::flattenSchematic(schematic);
    bool pspice = false, ltspice = false;
    for (const core::SchSymbol& symbol : flat.symbols) {
        const auto found = symbol.fields.find("spice_dialect");
        if (found == symbol.fields.end()) continue;
        pspice = pspice || found->second == "pspice";
        ltspice = ltspice || found->second == "ltspice";
    }
    if (pspice || ltspice) {
        std::ofstream init(folder / ".spiceinit");
        init << "set ngbehavior=" << (ltspice ? "ltpsa" : "psa") << "\n";
    }
    // In the folder of the deck, so that the results are written there whatever its path is.
#ifdef _WIN32
    const std::string command = "cd /d \"" + folder.string() + "\" && \"" + program + "\" -b circuit.cir > ngspice.log 2>&1";
    const int code = std::system(("\"" + command + "\"").c_str());
#else
    const std::string command = "cd \"" + folder.string() + "\" && \"" + program + "\" -b circuit.cir > ngspice.log 2>&1";
    const int code = std::system(command.c_str());
#endif
    std::ifstream log(logPath);
    result.log.assign(std::istreambuf_iterator<char>(log), {});
    std::ifstream raw(rawPath);
    if (!raw) {
        result.error = "ngspice gave no results (exit code " + std::to_string(code) + ")";
    } else {
        const std::string text{std::istreambuf_iterator<char>(raw), {}};
        const std::string log = result.log;
        result = parseSpiceRaw(text);
        result.log = log;
    }
    fs::remove_all(folder, error);
    return result;
}

}  // namespace ctrlboard::io
