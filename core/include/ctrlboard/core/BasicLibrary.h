#pragma once

#include <map>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::core {

// ctrlBOARD's own library, made by the program itself and always there:
// chip parts 0402 to 2512, SOT-23 and SOT-223, SOIC, TSSOP, QFN with a
// thermal pad, pin headers, mounting holes, a test point. The land patterns
// are typical ones; check them against the datasheet of the part you buy.
std::map<std::string, Footprint> basicFootprints();

// The built-in symbols (see builtinSymbols) plus connectors and a test
// point, each with its footprint from basicFootprints.
std::map<std::string, SymbolDef> basicSymbols();

// ---- categories ---------------------------------------------------------------
// Every part of a library belongs to a category, so thousands of them can be
// looked through: the field "category" of the part when it has one, otherwise
// worked out from what the part is.
//
// Of a symbol, by the letters its references start with: "Resistors",
// "Capacitors", "Integrated circuits", "Connectors"...
std::string symbolCategory(const SymbolDef& symbol);
// Of a footprint, by its name: "Resistors", "IC packages", "Connectors",
// "Modules"... The same category holds its 3D model.
std::string footprintCategory(const Footprint& footprint);
// Whether a footprint has a 3D model, in the part itself or in a model file.
inline bool hasModel(const Footprint& footprint) { return footprint.model != nullptr || !footprint.modelName.empty(); }

// How a symbol and a footprint fit as one part: pins of the symbol that have
// no pad of that number, and pads no pin stands for.
struct PartFit {
    std::vector<std::string> pinsWithoutPad;
    std::vector<std::string> padsWithoutPin;
    bool fits() const { return pinsWithoutPad.empty(); }
};
PartFit partFit(const SymbolDef& symbol, const Footprint& footprint);

// A QFN footprint worked out from its name in the usual form
// "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm" (also WQFN, VQFN, UQFN, DFN is
// not covered). Returns false when the name is not of that form.
bool makeQfnFootprint(const std::string& name, Footprint& footprint);

// Pads laid out in one of the usual patterns and numbered the usual way,
// for the footprint editor.
struct PadPattern {
    enum class Kind {
        Row,        // one row along X, numbered left to right
        TwoRows,    // SOIC, DIP: down the left side, up the right one
        FourSides,  // QFP, QFN: counter-clockwise from the top left corner
        Grid,       // BGA: round pads in rows named A, B, C... (without I, O, Q, S, X, Z) and columns 1, 2, 3...
    };
    Kind kind = Kind::Row;
    int pins = 2;                    // all pads of the pattern
    Coord pitch = fromMm(1.27);
    Coord span = fromMm(5.4);        // TwoRows, FourSides: distance between the centres of opposite rows
    Coord padLength = fromMm(1.5);   // across the row, the way the lead points
    Coord padWidth = fromMm(0.6);    // along the row
    PadType type = PadType::Smd;
    Coord drill = 0;                 // for through-hole pads
    int firstNumber = 1;
    // Places of the pattern that get no pad; the numbers go on without them. SOT-23-5 is two rows of
    // three with place 5 left out. Counted from 1 in the order the pattern is numbered.
    std::vector<int> skip;
    // TwoRows with unlike sides: how many of the places stand in the second (right) row, -1 = half of them,
    // and how wide those pads are along the row, 0 = as the others. SOT-223 is 4 places, 1 in the
    // second row, that one 3.3 mm wide.
    int secondRow = -1;
    Coord secondPadWidth = 0;
    // And how long they are across the row, 0 = as the others: their outer ends line up with those of a pad of
    // the usual length (the heat tab of DPAK, D2PAK reaches further in under the body).
    Coord secondPadLength = 0;
    // Grid: how many pads stand in a row; the rows follow from `pins`. Pads are round, padWidth across.
    int columns = 0;
    // FourSides with unlike sides: pads on the bottom and the top side each (0 = a quarter of them,
    // the rest on the left and the right side), the distance between the centres of the bottom and
    // the top row, and the size of their pads (0 = as along X).
    int pinsAcross = 0;
    Coord spanY = 0;
    Coord padLengthY = 0;
    Coord padWidthY = 0;
    // Surface-mount pads (and the pad under the body) with rounded corners, as IPC-7351C asks: a radius
    // of a quarter of the shorter side, 0.25 mm at most.
    bool roundedCorners = false;
};
// The corner ratio of a rounded pad of that size by IPC-7351C (radius 25 % of the shorter side, 0.25 mm at most).
double ipcCornerRatio(Coord width, Coord height);
std::vector<Pad> makePads(const PadPattern& pattern);

// A whole footprint from the dimensions of a package: the pads of a pattern, a pad under the body
// when the package has one, and everything around them - the body on the fabrication layer, the
// silkscreen where no pad is in its way with a mark at pin 1, the courtyard, the reference and the value.
struct PackageSpec {
    std::string name;
    PadPattern pads;
    Coord bodyWidth = fromMm(3.9);    // along X
    Coord bodyHeight = fromMm(4.9);   // along Y
    Coord thermalWidth = 0;           // the pad under the body, 0 = none; it gets the next number
    Coord thermalHeight = 0;
    Coord courtyardMargin = fromMm(0.25);
};
Footprint makePackage(const PackageSpec& spec);
// The drawings alone, around the pads a footprint already has; what it had on those layers is replaced.
// `firstPinMark`: a dot beside pad 1; parts that go either way round (resistors, capacitors) have none.
void dressFootprint(Footprint& footprint, Coord bodyWidth, Coord bodyHeight, Coord courtyardMargin = fromMm(0.25), bool firstPinMark = true);

}  // namespace ctrlboard::core
