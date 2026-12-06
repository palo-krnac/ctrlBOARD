#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::mcp {

// One open board with everything that belongs to working on it. The desktop
// application and the MCP server share a session, so an AI agent and the
// person at the window edit the same board and undo each other's steps.
struct Session {
    core::Board board;
    std::map<std::string, core::Footprint> library;
    // Schematic symbols by name. The built-in ones are there from the start.
    std::map<std::string, core::SymbolDef> symbols = core::builtinSymbols();
    std::vector<core::Board> undoStack;
    std::vector<core::Board> redoStack;

    // Called after the board, the library or the undo history changed.
    std::function<void()> onChange;

    // Remembers the board as it is now as an undo step. Call before an edit.
    void checkpoint();
    // Both return false when there is nothing to undo or redo.
    bool undo();
    bool redo();
    void notify() const {
        if (onChange) {
            onChange();
        }
    }
};

}  // namespace ctrlboard::mcp
