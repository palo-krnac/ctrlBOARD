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
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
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
    const std::string deck = spiceNetlist(schematic, title, control.str());
    // The parts bring texts of their own (spice_lib, spice_model, values), and a project may come from anybody. Commands
    // of ngspice, which can start any program (shell), have no business in them: only the block written here stays.
    const std::size_t ours = deck.rfind(control.str());
    std::istringstream lines(deck.substr(0, ours));
    std::string kept;
    bool commands = false, title0 = true;
    for (std::string line; std::getline(lines, line); title0 = false) {
        std::string word = line.substr(std::min(line.size(), line.find_first_not_of(" \t\r")));
        std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        // "*#" and "*ng_script" are the spellings that hide a command in a comment.
        const bool start = word.rfind(".control", 0) == 0, end = word.rfind(".endc", 0) == 0;
        const bool hidden = word.rfind("*#", 0) == 0 || word.rfind("*ng_script", 0) == 0;
        if (start) commands = true;
        if (!start && !end && !hidden && !commands) kept += line + "\n";
        else if (title0) kept += "* ctrlBOARD\n";   // the first line is the title, whatever it says
        if (end) commands = false;
    }
    return kept + deck.substr(ours);
}

SimResult parseSpiceRaw(const std::string& text) {
    SimResult result;
    std::istringstream in(text);
    std::string line;
    std::size_t variables = 0, points = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("Plotname:", 0) == 0) result.plot = line.substr(std::min(line.size(), line.find_first_not_of(' ', 9)));
        if (line.rfind("Flags:", 0) == 0) result.complex = line.find("complex") != std::string::npos;
        if (line.rfind("No. Variables:", 0) == 0) variables = static_cast<std::size_t>(std::strtoull(line.c_str() + 14, nullptr, 10));
        if (line.rfind("No. Points:", 0) == 0) points = static_cast<std::size_t>(std::strtoull(line.c_str() + 11, nullptr, 10));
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
    variables = std::min(variables, result.names.size());   // as many as are there, whatever the file promises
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
    // In single quotes nothing of a path means anything to the shell but the quote itself.
    const auto quoted = [](const std::string& path) {
        std::string text = "'";
        for (const char c : path) text += c == '\'' ? std::string("'\\''") : std::string(1, c);
        return text + "'";
    };
    const std::string command = "cd " + quoted(folder.string()) + " && " + quoted(program) + " -b circuit.cir > ngspice.log 2>&1";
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

// ---- several runs ---------------------------------------------------------------------------------------

namespace ctrlboard::io {

namespace {

std::string spiceText(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.6g", value);
    return text;
}

void giveValues(core::Schematic& sheet, const std::map<std::string, std::string>& values) {
    for (core::SchSymbol& symbol : sheet.symbols) {
        const auto found = values.find(symbol.reference);
        if (found == values.end()) continue;
        // A part whose value is a SPICE model or source (field spice_model) gets the value there instead.
        const auto model = symbol.fields.find("spice_model");
        if (model != symbol.fields.end() && !model->second.empty()) {
            double was = 0;
            if (spiceNumber(model->second, was)) model->second = found->second;
            else continue;   // a source or a model by name: not a number to change
        } else {
            symbol.value = found->second;
        }
    }
    for (core::Schematic& child : sheet.children) giveValues(child, values);
}

// A number in [0, 1) from the generator, the same on every system (std's distributions are not).
double uniform(std::mt19937& generator) { return static_cast<double>(generator()) / 4294967296.0; }

}  // namespace

core::Schematic withValues(const core::Schematic& schematic, const std::map<std::string, std::string>& values) {
    core::Schematic changed = schematic;
    giveValues(changed, values);
    return changed;
}

std::vector<SimRun> parameterSweep(const std::string& reference, double start, double stop, double step, int perDecade) {
    if (reference.empty()) throw std::invalid_argument("name the part to sweep");
    std::vector<double> values;
    if (perDecade > 0) {
        if (start <= 0 || stop <= 0) throw std::invalid_argument("a sweep by decades needs values above 0");
        const double first = std::log10(start), last = std::log10(stop);
        const int count = static_cast<int>(std::floor(std::abs(last - first) * perDecade + 1e-9));
        for (int i = 0; i <= count; ++i) values.push_back(std::pow(10.0, first + (last > first ? 1 : -1) * static_cast<double>(i) / perDecade));
    } else {
        if (step == 0 || (stop - start) / step < 0) throw std::invalid_argument("the step does not lead from start to stop");
        const double count = std::floor((stop - start) / step + 1e-9);
        if (count > 199) throw std::invalid_argument("more than 200 runs");
        for (int i = 0; i <= static_cast<int>(count); ++i) values.push_back(start + step * i);
    }
    if (values.size() > 200) throw std::invalid_argument("more than 200 runs");
    std::vector<SimRun> runs;
    for (double value : values) {
        const std::string text = spiceText(value);
        runs.push_back({reference + "=" + text, {{reference, text}}});
    }
    return runs;
}

std::vector<SimRun> monteCarlo(const core::Schematic& schematic, int count, double tolerance, unsigned seed, bool gaussian) {
    if (count < 1 || count > 200) throw std::invalid_argument("from 1 to 200 runs");
    // The parts that vary: R, C and L with a number for a value, each with its tolerance.
    struct Varied {
        std::string reference;
        double nominal, tolerance;
    };
    std::vector<Varied> parts;
    std::set<std::string> seen;
    const core::Schematic flat = core::flattenSchematic(schematic);
    for (const core::SchSymbol& symbol : flat.symbols) {
        if (symbol.reference.empty() || !seen.insert(symbol.reference).second) continue;
        const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(symbol.reference.front())));
        if (kind != 'R' && kind != 'C' && kind != 'L') continue;
        const auto model = symbol.fields.find("spice_model");
        const std::string written = model != symbol.fields.end() && !model->second.empty() ? model->second : spiceValue(symbol.value);
        double nominal = 0;
        if (!spiceNumber(written, nominal) || nominal == 0) continue;
        double share = tolerance;
        if (const auto given = symbol.fields.find("tolerance"); given != symbol.fields.end()) {
            std::string t = given->second;
            const bool percent = t.find('%') != std::string::npos;
            t.erase(std::remove(t.begin(), t.end(), '%'), t.end());
            double read = 0;
            if (spiceNumber(t, read)) share = percent || read >= 1 ? read / 100.0 : read;
        }
        parts.push_back({symbol.reference, nominal, std::abs(share)});
    }
    std::mt19937 generator(seed);
    std::vector<SimRun> runs;
    for (int run = 0; run < count; ++run) {
        SimRun one;
        one.label = run == 0 ? std::string("nominal") : "#" + std::to_string(run);
        for (const Varied& part : parts) {
            double factor = 0;
            if (run > 0) {
                if (gaussian) {
                    // Box-Muller, 3 sigma at the tolerance, cut there.
                    const double u1 = std::max(1e-12, uniform(generator)), u2 = uniform(generator);
                    factor = std::clamp(std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2) / 3.0, -1.0, 1.0);
                } else {
                    factor = 2.0 * uniform(generator) - 1.0;
                }
            }
            one.values[part.reference] = spiceText(part.nominal * (1.0 + factor * part.tolerance));
        }
        runs.push_back(one);
    }
    return runs;
}

SimResult mergeRuns(const std::vector<SimResult>& results, const std::vector<std::string>& labels) {
    SimResult merged;
    if (results.empty()) return merged;
    const SimResult& first = results.front();
    merged.plot = first.plot;
    merged.complex = first.complex;
    merged.log = first.log;
    // An operating point has no sweep: every value of every run is a variable of its own.
    const bool swept = first.points() > 1 && !first.names.empty();
    const std::size_t from = swept ? 1 : 0;
    if (swept) {
        merged.names.push_back(first.names.front());
        merged.real.push_back(first.real.front());
        merged.imag.push_back(first.imag.front());
    }
    const std::vector<double>& x = first.real.front();
    for (std::size_t r = 0; r < results.size(); ++r) {
        const SimResult& run = results[r];
        const std::string label = r < labels.size() ? labels[r] : "#" + std::to_string(r);
        for (std::size_t v = from; v < run.names.size(); ++v) {
            merged.names.push_back(run.names[v] + " [" + label + "]");
            if (!swept) {
                merged.real.push_back(run.real[v]);
                merged.imag.push_back(run.imag[v]);
                continue;
            }
            // Onto the sweep of the first run, in a straight line between the points of this one.
            const std::vector<double>& rx = run.real.front();
            std::vector<double> re(x.size()), im(x.size());
            std::size_t k = 0;
            for (std::size_t i = 0; i < x.size(); ++i) {
                if (rx.empty()) break;
                while (k + 1 < rx.size() && rx[k + 1] < x[i]) ++k;
                if (k + 1 >= rx.size() || rx[k + 1] == rx[k]) {
                    re[i] = run.real[v][std::min(k, rx.size() - 1)];
                    im[i] = run.imag[v][std::min(k, rx.size() - 1)];
                    continue;
                }
                const double t = std::clamp((x[i] - rx[k]) / (rx[k + 1] - rx[k]), 0.0, 1.0);
                re[i] = run.real[v][k] + (run.real[v][k + 1] - run.real[v][k]) * t;
                im[i] = run.imag[v][k] + (run.imag[v][k + 1] - run.imag[v][k]) * t;
            }
            merged.real.push_back(re);
            merged.imag.push_back(im);
        }
    }
    return merged;
}

SimResult runSimulations(const core::Schematic& schematic, const SimAnalysis& analysis, const std::vector<std::string>& probes,
                         const std::vector<SimRun>& runs, const std::string& ngspice, const std::string& title) {
    if (runs.empty()) return runSimulation(schematic, analysis, probes, ngspice, title);
    std::vector<SimResult> results;
    std::vector<std::string> labels;
    for (const SimRun& run : runs) {
        SimResult one = runSimulation(withValues(schematic, run.values), analysis, probes, ngspice, title);
        if (!one.error.empty()) {
            one.error = run.label + ": " + one.error;
            return one;
        }
        results.push_back(std::move(one));
        labels.push_back(run.label);
    }
    return mergeRuns(results, labels);
}

// ---- the library of models ----------------------------------------------------------------------------

const std::vector<SpiceLibraryModel>& spiceLibrary() {
    // Parameters as the makers publish them for their parts (the usual models of LTspice and KiCad's
    // examples), or for the LEDs and Zener diodes set so the voltage at the usual current is the typical one.
    static const std::vector<SpiceLibraryModel> models = [] {
        std::vector<SpiceLibraryModel> list;
        const auto diode = [&](const std::string& name, const std::string& kind, const std::string& params, const std::string& note) {
            list.push_back({name, kind, "D", name, ".model " + name + " D(" + params + ")", "A K", note});
        };
        diode("1N4148", "diode", "Is=2.52n Rs=0.568 N=1.752 Cjo=4p M=0.4 Tt=20n Bv=100 Ibv=100u", "small-signal switching diode, 100 V");
        diode("1N4007", "diode", "Is=7.03n Rs=0.0342 N=1.81 Eg=1.06 Xti=5 Cjo=10p Vj=0.7 M=0.5 Fc=0.5 Bv=1000 Ibv=5u Tt=100n", "rectifier, 1 A, 1000 V");
        diode("1N5819", "Schottky diode", "Is=31.7u Rs=0.051 N=1.373 Cjo=110p M=0.35 Eg=0.69 Xti=2 Bv=40 Ibv=1m", "Schottky rectifier, 1 A, 40 V");
        diode("BAT54", "Schottky diode", "Is=0.2u N=1.04 Rs=2.2 Cjo=10p M=0.4 Eg=0.69 Xti=2 Bv=30 Ibv=10u", "small Schottky diode, 30 V");
        diode("LED_RED", "LED", "Is=93.2p N=3.73 Rs=2.2 Cjo=17p M=0.3 Bv=5 Ibv=10u", "red LED, about 1.9 V at 20 mA");
        diode("1N5822", "Schottky diode", "Is=531u Rs=0.0313 N=1.66 Cjo=544p M=0.5 Eg=0.69 Xti=2 Bv=40 Ibv=1m", "Schottky rectifier, 3 A, 40 V");
        diode("LED_YELLOW", "LED", "Is=1.2e-19 N=2 Rs=1.5 Cjo=17p M=0.3 Bv=5 Ibv=10u", "yellow LED, about 2.0 V at 20 mA");
        diode("LED_GREEN", "LED", "Is=4.6e-20 N=2 Rs=1 Cjo=17p M=0.3 Bv=5 Ibv=10u", "green LED, about 2.1 V at 20 mA");
        diode("LED_BLUE", "LED", "Is=2.8e-23 N=2.5 Rs=2 Cjo=17p M=0.3 Bv=5 Ibv=10u", "blue or white LED, about 3.1 V at 20 mA");
        diode("ZENER_3V3", "Zener diode", "Is=1e-14 Rs=1 N=1 Bv=3.3 Ibv=5m Cjo=100p", "Zener diode 3.3 V at 5 mA (BZX84C3V3 and the like)");
        diode("ZENER_5V1", "Zener diode", "Is=1e-14 Rs=1 N=1 Bv=5.1 Ibv=5m Cjo=100p", "Zener diode 5.1 V at 5 mA (BZX84C5V1 and the like)");
        diode("ZENER_12V", "Zener diode", "Is=1e-14 Rs=2 N=1 Bv=12 Ibv=5m Cjo=50p", "Zener diode 12 V at 5 mA (BZX84C12 and the like)");
        const auto bjt = [&](const std::string& name, const std::string& type, const std::string& params, const std::string& note) {
            list.push_back({name, type == "NPN" ? "NPN transistor" : "PNP transistor", "Q", name, ".model " + name + " " + type + "(" + params + ")", "C B E", note});
        };
        bjt("2N3904", "NPN", "Is=6.734f Xti=3 Eg=1.11 Vaf=74.03 Bf=416.4 Ne=1.259 Ise=6.734f Ikf=66.78m Xtb=1.5 Br=0.7371 Nc=2 Rc=1 Cjc=3.638p Mjc=0.3085 Vjc=0.75 Fc=0.5 Cje=4.493p Mje=0.2593 Vje=0.75 Tr=239.5n Tf=301.2p Itf=0.4 Vtf=4 Xtf=2 Rb=10", "small NPN, 40 V, 200 mA");
        bjt("2N3906", "PNP", "Is=1.41f Xti=3 Eg=1.11 Vaf=18.7 Bf=180.7 Ne=1.5 Ikf=80m Xtb=1.5 Br=4.977 Nc=2 Rc=2.5 Cjc=9.728p Mjc=0.5776 Vjc=0.75 Fc=0.5 Cje=8.063p Mje=0.3677 Vje=0.75 Tr=33.42n Tf=179.3p Itf=0.4 Vtf=4 Xtf=6 Rb=10", "small PNP, 40 V, 200 mA");
        bjt("BC547B", "NPN", "Is=7.049f Nf=1 Bf=374 Vaf=62 Ikf=80m Ise=68f Ne=1.576 Br=1 Var=33 Ikr=80m Rb=1 Re=0.66 Rc=0.66 Cje=11.5p Mje=0.33 Vje=0.65 Cjc=5.25p Mjc=0.33 Vjc=0.65 Tf=410p Tr=10n", "small NPN, 45 V, 100 mA");
        bjt("BC557B", "PNP", "Is=10.2f Nf=1 Bf=300 Vaf=40 Ikf=80m Ise=10f Ne=1.5 Br=7 Var=20 Ikr=80m Rb=1 Re=0.8 Rc=0.8 Cje=30p Mje=0.38 Vje=0.75 Cjc=10p Mjc=0.33 Vjc=0.7 Tf=600p Tr=10n", "small PNP, 45 V, 100 mA");
        // A MOSFET has four nodes in SPICE, its symbol three: a subcircuit ties the body to the source.
        const auto mos = [&](const std::string& name, const std::string& type, const std::string& params, const std::string& note) {
            const std::string inner = name + "_M";
            list.push_back({name, type == "NMOS" ? "N-channel MOSFET" : "P-channel MOSFET", "X", name,
                            ".subckt " + name + " D G S\nM1 D G S S " + inner + "\n.model " + inner + " " + type + "(" + params + ")\n.ends " + name, "D G S", note});
        };
        mos("2N7002", "NMOS", "Level=1 Vto=2.1 Kp=0.3 Lambda=0.01 Rd=1.5 Rs=0.5 Cgso=20p Cgdo=5p Cbd=20p", "small N-MOSFET, 60 V, 300 mA (simple level 1 model)");
        mos("BSS138", "NMOS", "Level=1 Vto=1.3 Kp=0.5 Lambda=0.01 Rd=1 Rs=0.5 Cgso=25p Cgdo=8p Cbd=20p", "logic-level N-MOSFET, 50 V, 200 mA (simple level 1 model)");
        mos("BSS84", "PMOS", "Level=1 Vto=-1.7 Kp=0.15 Lambda=0.01 Rd=4 Rs=1 Cgso=25p Cgdo=8p Cbd=20p", "small P-MOSFET, -50 V, -130 mA (simple level 1 model)");
        mos("AO3400", "NMOS", "Level=1 Vto=1.05 Kp=20 Lambda=0.01 Rd=0.015 Rs=0.01 Cgso=300p Cgdo=80p Cbd=100p", "logic-level N-MOSFET, 30 V, 5.7 A (simple level 1 model)");
        // An op-amp with a gain of 100 000 and one pole (10 MHz gain bandwidth), its output held at its supplies by
        // two sharp diodes: linear, so ngspice finds the operating point of a circuit with feedback.
        list.push_back({"OPAMP_IDEAL", "op-amp", "X", "OPAMP_IDEAL",
                        ".subckt OPAMP_IDEAL INP INN OUT VCC VEE\nRin INP INN 10meg\nG1 0 N1 INP INN 1m\nR1 N1 0 100meg\nC1 N1 0 16p\n"
                        "D1 N1 VCC DCLAMP_OPAMP\nD2 VEE N1 DCLAMP_OPAMP\nE1 OUT 0 N1 0 1\n.model DCLAMP_OPAMP D(Is=1e-15 N=0.05)\n.ends OPAMP_IDEAL",
                        "INP INN OUT VCC VEE", "op-amp: gain 100 000, 10 MHz gain bandwidth, output from rail to rail"});
        static const std::map<std::string, std::string> ratings = {
            {"1N4148", "100 V, 200 mA"}, {"1N4007", "1000 V, 1 A"}, {"1N5819", "40 V, 1 A"}, {"1N5822", "40 V, 3 A"}, {"BAT54", "30 V, 200 mA"},
            {"LED_RED", "1.9 V / 20 mA"}, {"LED_YELLOW", "2.0 V / 20 mA"}, {"LED_GREEN", "2.1 V / 20 mA"}, {"LED_BLUE", "3.1 V / 20 mA"},
            {"ZENER_3V3", "3.3 V / 5 mA"}, {"ZENER_5V1", "5.1 V / 5 mA"}, {"ZENER_12V", "12 V / 5 mA"},
            {"2N3904", "40 V, 200 mA"}, {"2N3906", "40 V, 200 mA"}, {"BC547B", "45 V, 100 mA"}, {"BC557B", "45 V, 100 mA"},
            {"2N7002", "60 V, 300 mA"}, {"BSS138", "50 V, 200 mA"}, {"BSS84", "50 V, 130 mA"}, {"AO3400", "30 V, 5.7 A"}, {"OPAMP_IDEAL", "100 dB, 10 MHz"}};
        for (SpiceLibraryModel& model : list) model.rating = ratings.at(model.name);
        return list;
    }();
    return models;
}

const SpiceLibraryModel* findSpiceModel(const std::string& name) {
    for (const SpiceLibraryModel& model : spiceLibrary()) {
        if (model.name == name) return &model;
    }
    return nullptr;
}

namespace {

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// The pin numbers of a symbol in the order of the nodes of a model, found by the names of the pins; empty when
// one cannot be told.
std::string pinOrder(const core::SchSymbol& symbol, const std::string& nodes) {
    static const std::map<std::string, std::vector<std::string>> names = {
        {"A", {"A", "ANODE", "+"}},         {"K", {"K", "CATHODE", "C", "-"}},
        {"C", {"C", "COLLECTOR"}},          {"B", {"B", "BASE"}},           {"E", {"E", "EMITTER"}},
        {"D", {"D", "DRAIN"}},              {"G", {"G", "GATE"}},           {"S", {"S", "SOURCE"}},
        {"INP", {"+", "IN+", "+IN", "INP", "NONINV", "V_IN+"}},             {"INN", {"-", "IN-", "-IN", "INN", "INV", "V_IN-"}},
        {"OUT", {"OUT", "~", "VOUT", "O"}}, {"VCC", {"V+", "VCC", "VDD", "+V", "VS+"}}, {"VEE", {"V-", "VEE", "VSS", "-V", "GND", "VS-"}}};
    std::istringstream list(nodes);
    std::string order;
    for (std::string node; list >> node;) {
        const auto wanted = names.find(node);
        if (wanted == names.end()) return {};
        std::string found;
        for (const core::SymbolPin& pin : symbol.symbol.pins) {
            const std::string name = upper(pin.name);
            if (std::find(wanted->second.begin(), wanted->second.end(), name) != wanted->second.end()) {
                found = pin.number;
                break;
            }
        }
        if (found.empty()) return {};
        order += (order.empty() ? "" : " ") + found;
    }
    return order;
}

}  // namespace

void useSpiceModel(core::SchSymbol& symbol, const SpiceLibraryModel& model) {
    symbol.fields["spice_model"] = model.model;
    symbol.fields["spice_lib"] = model.text;
    const char first = symbol.reference.empty() ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(symbol.reference.front())));
    if (model.prefix != std::string(1, first) && !(model.prefix == "X" && first == 'U')) symbol.fields["spice_primitive"] = model.prefix;
    else symbol.fields.erase("spice_primitive");
    // A diode or transistor whose pins are numbered in the order SPICE wants needs no order.
    const std::string order = pinOrder(symbol, model.pins);
    if (!order.empty()) symbol.fields["spice_pins"] = order;
    else symbol.fields.erase("spice_pins");
}

}  // namespace ctrlboard::io
