#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ctrleda/core/BasicLibrary.h"
#include "ctrleda/core/Board.h"
#include "ctrleda/core/BoardShape.h"
#include "ctrleda/io/ModelFile.h"

namespace ctrleda::mcp {

// One open board with everything that belongs to working on it. The desktop
// application and the MCP server share a session, so an AI agent and the
// person at the window edit the same board and undo each other's steps.
struct Session {
    core::Board board;
    // Footprints and schematic symbols by name. ctrlEDA's own basic
    // library is there from the start.
    std::map<std::string, core::Footprint> library = core::basicFootprints();
    std::map<std::string, core::SymbolDef> symbols = core::basicSymbols();
    // The user's own parts: the footprints and symbols made or changed in
    // the library editor or by an agent. Only these go into the user's
    // library file; the libraries that come with the program stay as they are.
    std::set<std::string> ownFootprints;
    std::set<std::string> ownSymbols;
    // The library each part came from, by its name: the name of the library
    // file without its ending. The program's own parts and parts made in
    // this session are in none.
    std::map<std::string, std::string> footprintLibrary;
    std::map<std::string, std::string> symbolLibrary;
    // The library of a part for people: its file, "My parts" or "ctrlEDA".
    std::string libraryOfFootprint(const std::string& name) const;
    std::string libraryOfSymbol(const std::string& name) const;
    // Forgets every part but the program's own and the model files, to read the libraries anew.
    void resetLibraries();
    // Reads the user's library file into the library; false when it cannot be read.
    bool loadOwnLibrary(const std::string& path);
    // Writes the user's own parts to the file. Throws std::runtime_error.
    void saveOwnLibrary(const std::string& path) const;

    std::vector<core::Board> undoStack;
    std::vector<core::Board> redoStack;

    // Adds every .ctrllib file in the folder and below it to the library.
    // Returns how many files were read; files that cannot be read are skipped.
    int loadLibraries(const std::string& folder);

    // The library files of a folder and below it, read but not yet added: several files at once, on as
    // many cores as the computer has. Touches no session, so it may run beside the window.
    struct LibraryFile {
        std::string name;   // the file's name without its ending: the library's name
        std::vector<core::Footprint> footprints;
        std::vector<core::SymbolDef> symbols;
        std::shared_ptr<io::ModelFile> models;   // the .ctrlmodels file beside it, if there is one
    };
    static std::vector<LibraryFile> readLibraryFolder(const std::string& folder);
    // Adds files read so, in their order (by path): a part of a later file wins over one of the same name.
    // Returns how many files were added.
    int addLibraries(std::vector<LibraryFile>&& files);

    // The model files (.ctrlmodels) of the loaded libraries. Models are read
    // from them when a part that names one is placed.
    std::vector<std::shared_ptr<io::ModelFile>> modelFiles;
    // The model of this name from the model files, or nothing. Given the footprint that names it, the
    // model file of that footprint's own library comes first: libraries may hold models of the same name
    // placed differently for their own footprints.
    std::shared_ptr<const core::Mesh3> findModel(const std::string& name, const std::string& footprint = {}) const;
    // The model file of each library, by the library's name.
    std::map<std::string, std::shared_ptr<io::ModelFile>> modelFileOf;
    // The schematic symbol of a footprint, to show beside it: one that names this footprint (the user's
    // own first), one of the same name, or the plain symbol of its kind (R_0402 -> R, LED_0603 -> LED)
    // when it has as many pins as the footprint has pads. Null when there is none.
    const core::SymbolDef* symbolFor(const core::Footprint& footprint) const;
    // Gives the enclosure of the board `on` the connectors and pads it has at the place taken (core::putFittings) from the
    // library, and those that have a symbol a place in the schematic, beside what is drawn there, so that they can be wired.
    core::FittingsReport putFittings(core::Board& on) const;
    // The enclosure of the board, an own part of the library from now on, with these parts of the board as its fittings
    // (core::enclosureWithFittings). The library file is written with saveOwnLibrary().
    void keepEnclosure(int footprint, const std::vector<int>& parts, const std::string& name);

    // Reads the model of every part of the board that names one and has
    // none yet. Called after every edit.
    void resolveModels();

    // Gives every part of the board that has no 3D model the model of the
    // footprint of the same name in the library. Returns how many got one.
    int modelsFromLibrary();
    // After a board came from KiCad: models from the library for the footprints it has (modelsFromLibrary),
    // then for the others the STEP and VRML files their KiCad models name, from the project's folder, the git
    // repository it lies in and KiCad's model folders (step::kicadModels); a footprint that names none takes
    // what another board of the repository names for the same footprint; the rest from modelsOfLikePackages.
    // Returns how many parts have a model now.
    int modelsForKicadBoard(const std::string& projectFolder);

    // Models from the library for parts whose package is there under another name (R_0402_5MIL_DWS: R_0402),
    // when the pads lie alike. Returns how many got one.
    int modelsOfLikePackages();

    // Whether the model lies in a library pack installed without its models and is still to be fetched (io::FarModel).
    bool modelComing(const std::string& name, const std::string& footprint = {}) const;
    // Models that were fetched go to the parts that wait for them. Returns how many parts got one.
    int modelsArrived();

private:
    io::ModelFile* modelFileWith(const std::string& name, const std::string& footprint) const;
    std::set<std::string> m_waitForLike;     // names of footprints modelsOfLikePackages() found a model for that is not here yet
    std::vector<core::Board> m_redoBefore;   // what the last checkpoint() put an end to
public:

    // Called after the board, the library or the undo history changed.
    std::function<void()> onChange;

    // Remembers the board as it is now as an undo step. Call before an edit.
    void checkpoint();
    // The edit since the last checkpoint() is given up (Esc in the middle of a drag): the board is as it was
    // then, and what could be redone can be again.
    void takeBack();
    // The edit the last checkpoint() was for changed nothing: it is no step to undo.
    void forgetCheckpoint();
    // Both return false when there is nothing to undo or redo.
    bool undo();
    bool redo();
    // The sheet of the schematic that is being drawn on: sheets that repeat it follow it after every edit.
    std::vector<int> editedSheet;
    // A board that keeps teardrops gets them laid anew when its tracks, vias or parts have changed
    // since they were laid last. Called after every edit.
    void refreshTeardrops();
    std::size_t teardropsFor = 0;  // what the copper looked like when the teardrops were laid
    // What is drawn on Edge.Cuts is the edge of the board, whatever drew it (the mouse, a paste, a change of the
    // layer, an agent): closed lines become the outline or an opening. What was taken stays here until it is read.
    core::EdgeTaken edgeTaken = core::EdgeNothing;
    void takeEdges();
    void notify() {
        core::repeatSheets(board.schematic, editedSheet);
        takeEdges();
        core::refreshLayerDimensions(board);
        refreshTeardrops();
        resolveModels();
        if (onChange) {
            onChange();
        }
    }
};

}  // namespace ctrleda::mcp
