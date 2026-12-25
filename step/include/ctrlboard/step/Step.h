#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Mechanical.h"

// Reading STEP files: the 3D models of components and enclosures. The work
// is done by Open CASCADE; a build without it still reads boards and
// libraries whose models were read before, it only cannot read new STEP files.

namespace ctrlboard::step {

// How a model sits on its footprint, as KiCad footprints give it:
// turned around X, Y and Z (degrees), scaled, then moved (mm).
struct Placement {
    double offset[3] = {0, 0, 0};
    double rotate[3] = {0, 0, 0};
    double scale[3] = {1, 1, 1};
};

// True when this build can read STEP files.
bool available();

// Reads a STEP file into coloured triangles, in millimetres. Faces keep the
// colours of the file. Throws std::runtime_error with a message for the user.
std::shared_ptr<const core::Mesh3> readStep(const std::string& path, const Placement& placement = {});

// A VRML 2.0 model (.wrl) as KiCad and most CAD programs write it, in millimetres. Throws std::runtime_error.
std::shared_ptr<const core::Mesh3> readVrml(const std::string& text);

// Writes the board as a STEP file for a mechanical CAD program: the board itself as one solid with its
// cut-outs and every drilled hole, and - with `parts` - each component that has a 3D model as a block
// of the room that model takes, named by its reference, and the enclosure and other blocks around
// the board. Millimetres; the bottom face of the board is at z = 0. Throws std::runtime_error with a
// message for the user (also when this build cannot write STEP).
struct BoardStepResult {
    int holes = 0;   // drilled holes and cut-outs through the board
    int parts = 0;   // blocks of components and of mechanical parts
};
BoardStepResult writeBoardStep(const core::Board& board, const std::string& path, bool parts = true);

// Finds the STEP files that footprints name, and VRML files (.wrl) where there is no STEP file of the name. A footprint says something like
// "${KICAD8_3DMODEL_DIR}/Package_SO.3dshapes/SOIC-8.wrl"; the file is looked
// up by its name, with the ending .step or .stp, anywhere below the folder.
class ModelFinder {
public:
    ModelFinder() = default;
    explicit ModelFinder(const std::string& folder);
    // More places to look in; a file found earlier keeps its place.
    void addFolder(const std::string& folder);
    // The model, or nothing when there is no such STEP file or it cannot be
    // read. A model read once is shared by every footprint that names it.
    std::shared_ptr<const core::Mesh3> find(const std::string& named, const Placement& placement = {});
    // What becomes of a model once it is read, before it is kept: a program that goes through thousands of them sets
    // each aside in a file and keeps only what stands for it.
    void onRead(std::function<std::shared_ptr<const core::Mesh3>(const core::Mesh3&)> keep) { m_keep = std::move(keep); }
    // The name of the first file whose name starts like this, or "".
    std::string nameStartingWith(const std::string& start) const;
    int filesFound() const { return static_cast<int>(m_files.size() + m_vrml.size()); }
    int missing() const { return m_missing; }
    int unreadable() const { return m_unreadable; }

private:
    std::map<std::string, std::string> m_files;  // lower-case name without ending -> path
    std::map<std::string, std::string> m_vrml;   // the same for the VRML files
    std::map<std::string, std::shared_ptr<const core::Mesh3>> m_read;
    std::function<std::shared_ptr<const core::Mesh3>(const core::Mesh3&)> m_keep;
    int m_missing = 0;
    int m_unreadable = 0;
};

// The folders KiCad keeps its 3D models in on this computer: those its environment variables name
// (KICAD9_3DMODEL_DIR ... KICAD6_3DMODEL_DIR, KISYS3DMOD) and the usual places of an installed KiCad.
std::vector<std::string> kicadModelFolders();

// Models for the footprints of a board imported from KiCad: each that has none and names a KiCad model
// (modelName "${KICAD9_3DMODEL_DIR}/Package_SO.3dshapes/SOIC-8.wrl" with its modelPlacement) gets the
// STEP file of that name found below `folders`, placed as KiCad places it. A part on the back is turned
// half round, as the importer turns its pads. Returns how many got a model.
int kicadModels(core::Board& board, const std::vector<std::string>& folders);
// The same with a finder kept between boards: what it has read once is not read again.
int kicadModels(core::Board& board, ModelFinder& finder);
// True when a footprint's modelName is a KiCad model path, not the name of a model in a library.
bool namesKicadModel(const std::string& modelName);

}  // namespace ctrlboard::step
