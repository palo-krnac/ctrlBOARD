// ctrlboard-cli: headless ctrlBOARD.
//
//   ctrlboard-cli mcp        run the Model Context Protocol server on stdin/stdout
//   ctrlboard-cli --version  print the version

#include <iostream>
#include <string_view>

#include "ctrlboard/mcp/Server.h"

namespace {

void printUsage(std::ostream& out) {
    out << "ctrlboard-cli " << CTRLBOARD_VERSION << "\n\n"
        << "Usage:\n"
        << "  ctrlboard-cli mcp        Run the MCP server on stdin/stdout (for AI agents)\n"
        << "  ctrlboard-cli --version  Print the version\n";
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
    if (command == "--version" || command == "-v") {
        std::cout << CTRLBOARD_VERSION << '\n';
        return 0;
    }
    printUsage(command.empty() || command == "--help" || command == "-h" ? std::cout : std::cerr);
    return command.empty() || command == "--help" || command == "-h" ? 0 : 2;
}
