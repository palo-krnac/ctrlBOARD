// ctrlboard-cli: headless ctrlBOARD.
//
//   ctrlboard-cli mcp        run the Model Context Protocol server on stdin/stdout
//   ctrlboard-cli convert-kicad <folder or file>... -o <library.ctrllib>
//                            convert KiCad footprints and symbols to a ctrlBOARD library
//   ctrlboard-cli --version  print the version

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/KicadImport.h"

#include "ctrlboard/mcp/Server.h"

namespace {

void printUsage(std::ostream& out) {
    out << "ctrlboard-cli " << CTRLBOARD_VERSION << "\n\n"
        << "Usage:\n"
        << "  ctrlboard-cli mcp        Run the MCP server on stdin/stdout (for AI agents)\n"
        << "  ctrlboard-cli convert-kicad <folder or file>... -o <library.ctrllib>\n"
        << "                            Convert KiCad footprints (.kicad_mod) and symbols (.kicad_sym),\n"
        << "                            found in the folders and below them, to one ctrlBOARD library\n"
        << "  ctrlboard-cli --version  Print the version\n";
}

// Converts every KiCad footprint and symbol under the given paths into one library file.
int convertKicad(const std::vector<std::string>& inputs, const std::string& output) {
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
    std::vector<core::Footprint> footprintList;
    for (auto& [name, footprint] : footprints) {
        footprintList.push_back(std::move(footprint));
    }
    std::vector<core::SymbolDef> symbolList;
    int withoutFootprint = 0;
    int unknownFootprint = 0;
    for (auto& [name, symbol] : symbols) {
        if (!symbol.power) {
            withoutFootprint += symbol.footprint.empty();
            unknownFootprint += !symbol.footprint.empty() && !footprints.count(symbol.footprint);
        }
        symbolList.push_back(std::move(symbol));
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
        ctrlboard::mcp::Server server;
        server.run(std::cin, std::cout);
        return 0;
    }
    if (command == "convert-kicad") {
        std::vector<std::string> inputs;
        std::string output;
        for (int i = 2; i < argc; ++i) {
            const std::string_view argument = argv[i];
            if (argument == "-o" && i + 1 < argc) {
                output = argv[++i];
            } else {
                inputs.emplace_back(argument);
            }
        }
        if (inputs.empty() || output.empty()) {
            printUsage(std::cerr);
            return 2;
        }
        return convertKicad(inputs, output);
    }
    if (command == "--version" || command == "-v") {
        std::cout << CTRLBOARD_VERSION << '\n';
        return 0;
    }
    printUsage(command.empty() || command == "--help" || command == "-h" ? std::cout : std::cerr);
    return command.empty() || command == "--help" || command == "-h" ? 0 : 2;
}
