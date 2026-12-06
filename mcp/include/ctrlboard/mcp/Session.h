#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ctrlboard/core/BasicLibrary.h"
#include "ctrlboard/core/Board.h"

namespace ctrlboard::mcp {

// One open board with everything that belongs to working on it. The desktop
// application and the MCP server share a session, so an AI agent and the
// person at the window edit the same board and undo each other's steps.
struct Session {
    core::Board board;
    // Footprints and schematic symbols by name. ctrlBOARD's own basic
    // library is there from the start.
    std::map<std::string, core::Footprint> library = core::basicFootprints();
    std::map<std::string, core::SymbolDef> symbols = core::basicSymbols();
    // The user's own parts: the footprints and symbols made or changed in
    // the library editor or by an agent. Only these go into the user's
    // library file; the libraries that come with the program stay as they are.
    std::set<std::string> ownFootprints;
    std::set<std::string> ownSymbols;
    // Reads the user's library file into the library; false when it cannot be read.
    bool loadOwnLibrary(const std::string& path);
    // Writes the user's own parts to the file. Throws std::runtime_error.
    void saveOwnLibrary(const std::string& path) const;

    std::vector<core::Board> undoStack;
    std::vector<core::Board> redoStack;

    // Adds every .ctrllib file in the folder and below it to the library.
    // Returns how many files were read; files that cannot be read are skipped.
    int loadLibraries(const std::string& folder);

    // Gives every part of the board that has no 3D model the model of the
    // footprint of the same name in the library. Returns how many got one.
    int modelsFromLibrary();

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
