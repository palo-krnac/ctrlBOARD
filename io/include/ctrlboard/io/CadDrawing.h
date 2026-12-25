#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

// Drawings of mechanical CAD programs, to take the outline of a board or lines on a layer from: DXF (as text) and
// DWG (AutoCAD R13 to 2018 and later, read here without any other library).
namespace ctrlboard::io {

struct CadPoint {
    double x = 0, y = 0;
};
// One line, arc, polyline... of a drawing, blocks taken apart. Its way is asked for with how far it may stray from the
// true curve, in the units of the drawing.
struct CadPiece {
    std::string layer;
    bool closed = false;
    std::function<std::vector<CadPoint>(double stray)> way;
};
struct CadDrawing {
    std::vector<CadPiece> pieces;
    double unit = 0;                      // millimetres in a unit of the drawing; 0 = the drawing does not say
    std::set<std::string> hidden;         // layers that are switched off or frozen in it
    std::map<std::string, int> skipped;   // things that are no lines, by their kind: TEXT, DIMENSION...
};

// Tells the two formats apart by their contents. Throws std::runtime_error when it is neither, or cannot be read.
CadDrawing readCad(const std::string& contents);
CadDrawing readDxf(const std::string& text);
CadDrawing readDwg(const std::string& bytes);

struct CadOptions {
    std::set<std::string> layers;         // empty = every layer
    double unit = 0;                      // millimetres in a unit; 0 = as the drawing says, else millimetres
    core::Coord join = 10'000;            // ends this near to each other are one point
};

struct CadOutline {
    std::vector<std::vector<core::Point>> loops;   // closed shapes, the largest first
    std::vector<std::vector<core::Point>> open;    // what closes no shape
    std::vector<std::string> layers;               // the layers the drawing has lines on
    int skipped = 0;                               // things that are no lines
};

// The closed shapes of the drawing: its pieces joined end to end. What is drawn twice counts once.
CadOutline outlineOf(const CadDrawing& drawing, const CadOptions& options = {});

// The largest shape becomes the outline of the board, the shapes inside it its cut-outs (what is inside a cut-out is
// left out). Returns the number of cut-outs; throws std::runtime_error when the drawing has no closed shape.
int applyOutline(core::Board& board, const CadOutline& drawing);

}  // namespace ctrlboard::io
