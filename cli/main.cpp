// ctrlboard-cli: headless ctrlBOARD.
//
//   ctrlboard-cli mcp        run the Model Context Protocol server on stdin/stdout
//   ctrlboard-cli convert-kicad <folder or file>... -o <library.ctrllib>
//                            convert KiCad footprints and symbols to a ctrlBOARD library
//   ctrlboard-cli --version  print the version

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/KicadImport.h"
#include "ctrlboard/mcp/Session.h"

#include "ctrlboard/mcp/Server.h"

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
        << "  ctrlboard-cli --version  Print the version\n";
}

// Converts every KiCad footprint and symbol under the given paths into one library file.
int convertKicad(const std::vector<std::string>& inputs, const std::string& output,
                 const std::map<std::string, std::string>& fields, bool onlyUsedFootprints) {
    namespace fs = std::filesystem;
    using namespace ctrlboard;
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
        footprintList.push_back(std::move(footprint));
    }
    try {
        io::writeTextFile(output, io::writeLibrary(footprintList, symbolList));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "footprints: " << footprintList.size() << "\nsymbols: " << symbolList.size()
              << "\nsymbols without a footprint: " << withoutFootprint
              << "\nsymbols whose footprint is not in this library: " << unknownFootprint
              << "\nfiles that could not be read: " << failed << '\n';
    return failed == 0 ? 0 : 3;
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
        } else if (std::filesystem::is_directory(beside, error)) {
            session.loadLibraries(beside.string());
        }
        ctrlboard::mcp::Server server(session);
        server.run(std::cin, std::cout);
        return 0;
    }
    if (command == "convert-kicad") {
        std::vector<std::string> inputs;
        std::string output;
        std::map<std::string, std::string> fields;
        bool onlyUsedFootprints = false;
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
        return convertKicad(inputs, output, fields, onlyUsedFootprints);
    }
    if (command == "--version" || command == "-v") {
        std::cout << CTRLBOARD_VERSION << '\n';
        return 0;
    }
    printUsage(command.empty() || command == "--help" || command == "-h" ? std::cout : std::cerr);
    return command.empty() || command == "--help" || command == "-h" ? 0 : 2;
}
