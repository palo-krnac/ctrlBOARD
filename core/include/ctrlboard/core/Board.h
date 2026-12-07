#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ctrlboard/core/Geometry.h"
#include "ctrlboard/core/Mechanical.h"
#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::core {

enum class Side { Front, Back };
enum class PadType { Smd, ThroughHole, Mechanical };  // Mechanical: a hole without copper
enum class PadShape { Circle, Rect, Oval };

// A pad of a footprint. Position and rotation are relative to the footprint,
// as seen from the front of the board with the footprint on the front side.
struct Pad {
    std::string name;
    PadType type = PadType::Smd;
    PadShape shape = PadShape::Rect;
    Point offset;
    Coord width = 0;
    Coord height = 0;
    double rotation = 0;  // degrees, counter-clockwise
    Coord drill = 0;      // 0 for surface-mount pads
    int net = 0;          // index into Board::nets, 0 = not connected
};

// A footprint: the copper pattern of one component. The same structure is an
// entry of a library (no reference, position at the origin) and a component
// placed on a board.
struct Footprint {
    std::string reference;  // "R1", "U3"
    std::string value;      // "10k", "ESP32-C6-MINI-1"
    std::string name;       // name in the library, "R_0603"
    Point position;
    double rotation = 0;  // degrees, counter-clockwise
    Side side = Side::Front;
    bool doNotPlace = false;
    // The 3D model of the component, read from a STEP file. A component
    // without a model is not drawn in the 3D view and takes no part in the
    // collision check: nothing is made up. Shared between copies.
    std::shared_ptr<const Mesh3> model;
    // The name of the model in the model file of its library. A model is
    // read from there only when the part is placed on a board; an empty
    // name with no model means the part has none.
    std::string modelName;
    // Free fields for the bill of materials: "mpn", "manufacturer",
    // "supplier", "supplier_pn" and anything else the user adds.
    std::map<std::string, std::string> fields;
    std::vector<Pad> pads;
};

struct Net {
    std::string name;
    Coord trackWidth = 0;  // 0 = use Rules::trackWidth
};

struct Track {
    int net = 0;
    int layer = 0;  // copper layer, 0 = front
    Point a;
    Point b;
    Coord width = 0;
};

// A plated hole through all copper layers.
struct Via {
    int net = 0;
    Point position;
    Coord diameter = 0;
    Coord drill = 0;
};

// Poured copper: an area of one layer filled with copper of one net, kept
// clear of everything else. The fill is worked out by fillZones (Zones.h)
// and is made of overlapping horizontal strokes with round ends, so the
// design rule check, connectivity and the manufacturing files treat it like
// any other copper.
struct Zone {
    int net = 0;
    int layer = 0;
    std::vector<Point> outline;        // closed polygon; empty = the whole board
    Coord minWidth = fromMm(0.25);     // narrowest copper the fill may have; also the stroke width
    std::vector<std::pair<Point, Point>> fill;  // worked out, not edited by hand
};

struct Rules {
    Coord clearance = fromMm(0.2);      // copper to copper of another net
    Coord trackWidth = fromMm(0.25);    // default width of a new track
    Coord viaDiameter = fromMm(0.6);
    Coord viaDrill = fromMm(0.3);
    Coord edgeClearance = fromMm(0.3);  // copper to the board edge
    Coord minTrackWidth = fromMm(0.1);
    Coord minViaDrill = fromMm(0.2);
};

class Board {
public:
    Board();

    std::string name;
    int copperLayers = 2;
    std::vector<Point> outline;  // closed polygon; empty = no outline yet
    Rules rules;
    std::vector<Net> nets;  // nets[0] is "not connected"
    std::vector<Footprint> footprints;
    std::vector<Track> tracks;
    std::vector<Via> vias;
    std::vector<Zone> zones;
    Coord thickness = fromMm(1.6);
    // What is seen in the 3D view only: enclosures and other mechanical
    // parts, and the dimensions between things.
    std::vector<MechPart> parts;
    std::vector<Dimension> dimensions;
    // The schematic the board is made from. It is kept with the board, so
    // one file holds the whole design and one undo history covers both.
    Schematic schematic;

    // Returns the index of the net with this name, adding it when missing.
    int addNet(const std::string& netName);
    // Index of the net, or -1.
    int findNet(const std::string& netName) const;
    // Index of the footprint with this reference, or -1.
    int findFootprint(const std::string& reference) const;
    // Index of the mechanical part or the dimension with this name, or -1.
    int findPart(const std::string& partName) const;
    int findDimension(const std::string& dimensionName) const;

    Coord trackWidthOf(int net) const;

    // "F.Cu", "In1.Cu", ..., "B.Cu".
    std::string layerName(int layer) const;
    // Layer index for a name, or -1.
    int findLayer(const std::string& layerName) const;

    void setRectangularOutline(Coord width, Coord height);
};

// Board position of a pad.
Point padPosition(const Footprint& footprint, const Pad& pad);
// Rotation of a pad on the board, degrees in [0, 360).
double padRotation(const Footprint& footprint, const Pad& pad);
// Copper layer of a pad, or -1 when it is on every layer (through-hole).
int padLayer(const Board& board, const Footprint& footprint, const Pad& pad);

}  // namespace ctrlboard::core
