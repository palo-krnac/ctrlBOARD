#pragma once

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ctrleda/core/Geometry.h"
#include "ctrleda/core/Pricing.h"
#include "ctrleda/core/Mechanical.h"
#include "ctrleda/core/Schematic.h"

namespace ctrleda::core {

enum class Side { Front, Back };
enum class PadType { Smd, ThroughHole, Mechanical };  // Mechanical: a hole without copper
// RoundRect: a rectangle with round corners, as most surface-mount pads of KiCad's libraries are.
enum class PadShape { Circle, Rect, Oval, RoundRect, Polygon };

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
    // An oblong hole (a slot, KiCad's "drill oval"): drill is its size along the pad's x, drillHeight
    // along its y; 0 (or equal to drill) is a round hole.
    Coord drillHeight = 0;
    // RoundRect: the radius of the corners as a part of the shorter side, 0 to 0.5 (KiCad's roundrect_rratio).
    double cornerRatio = 0.25;
    // Polygon: the corners of the pad around its middle, before it is turned: a rectangle with cut
    // corners, a trapezoid, any outline. Width and height are then the box around it.
    std::vector<Point> outline;
    // A surface-mount pad on the other side of the board than its footprint: the far fingers of an
    // edge connector.
    bool opposite = false;
    // The opening in the solder mask and in the paste stencil of this pad alone; without a value the
    // footprint's or the board's say holds. A pad with noPaste gets no opening in the stencil: a test
    // point, a pad soldered by hand.
    std::optional<Coord> maskExpansion;
    std::optional<Coord> pasteShrink;
    bool noPaste = false;
    int net = 0;          // index into Board::nets, 0 = not connected
};

// A footprint: the copper pattern of one component. The same structure is an
// entry of a library (no reference, position at the origin) and a component
// placed on a board.
// The drawing layers of a footprint and of the board, as KiCad has them.
// Each exists on the front and on the back of the board.
enum class DrawLayer { Silkscreen, Fabrication, Courtyard, Adhesive, Paste, Mask, Drawings, Comments, Eco1, Eco2, Edge, Margin };

// A line, circle, polygon or text drawn on a layer of a footprint:
// the silkscreen outline, the body on the fabrication layer, the courtyard.
struct FootprintGraphic {
    enum class Kind { Line, Circle, Polygon, Text, Arc };
    Kind kind = Kind::Line;
    DrawLayer layer = DrawLayer::Silkscreen;
    bool back = false;          // on the far side of the footprint's own side
    Point a;                    // start of a line or an arc, centre of a circle, place of a text
    Point b;                    // end of a line or an arc
    // Circle: its radius. Arc: the height of the bow over the line from a to b, as in a symbol
    // (see arcPoints() in Schematic.h); its sign says on which side of that line the arc lies.
    Coord radius = 0;
    Coord width = 0;            // width of the stroke
    bool filled = false;        // circle and polygon
    std::vector<Point> points;  // corners of a polygon
    std::string text;           // "${REFERENCE}", "${VALUE}" or any text
    Coord size = 0;             // height of the text
    double rotation = 0;        // of the text, degrees
    // Text: how wide its letters are against the width the lettering has by itself; 1 = as it is.
    double stretch = 1;
    // Text: where it stands against its place - 0 around it, -1 it begins there (left), 1 it ends there (right) -
    // and whether it is written mirrored on its own side (it then reads right through the board).
    int align = 0;
    // Text: up and down against its place - 0 around it, -1 it stands on it, 1 it hangs under it.
    int valign = 0;
    bool mirrored = false;
    // Text: the lettering. Empty: the strokes of a pen (see StrokeFont.h). Else a font drawn as outlines -
    // "Sans", "Sans Bold", a font of the system or a path of a .ttf file (see OutlineFont.h) - filled with
    // strokes of a fine pen; `width` is then not used.
    std::string font;
    // Drawings of the board with the same number other than 0 are one thing: a dimension with its
    // arrows and its number. They are moved and deleted together.
    int group = 0;
    // A drawing of the board: a number that stays with it, given when a dimension holds on to it; 0 = none.
    int id = 0;
};

// One end of a dimension drawn on a layer, and what it holds on to: a footprint (the end keeps its
// place on the footprint when that is moved, turned or put on the other side), a via (the end keeps
// to its centre), a track, a drawing of the board, a corner of the outline, or nothing.
struct DimensionEnd {
    std::string footprint;  // reference of the footprint; empty when the end is on no footprint
    Point local;            // on a footprint: the place in the footprint's own coordinates
    int outline = -1;       // the corner of the outline, or of a cutout, or -1
    Point at;               // where the end was when the dimension was drawn last
    int cutout = -1;        // the cutout whose corner `outline` is; -1: the outline of the board
    int corners = 0;        // how many corners that outline or cutout had: when it has another number, the corner is looked for where it was
    int via = 0;            // the id of the via the end is on (Via::id), or 0
    int viaIndex = -1;      // from dimensionEndAt(): the via under the end, which may have no id yet
    // On a track: its id (Track::id) and where along it, 0 at its first end, 1 at its second; the end goes
    // along when the track is moved or its ends are.
    int track = 0;
    double along = 0;
    int trackIndex = -1;    // from dimensionEndAt(): the track under the end, which may have no id yet
    // On a drawing of the board: its id (FootprintGraphic::id) and which part of it. A line or an arc: `along` it
    // as on a track. A circle: side 0 its centre, side 1 the point of it at the share `along` of a turn. A polygon:
    // `along` its side number `side`. A text: its place.
    int drawing = 0;
    int side = 0;
    int drawingIndex = -1;  // from dimensionEndAt(): the drawing under the end, which may have no id yet
    bool held() const {
        return !footprint.empty() || outline >= 0 || via > 0 || viaIndex >= 0 || track > 0 || trackIndex >= 0 || drawing > 0 || drawingIndex >= 0;
    }
};

// A dimension on a layer that follows what it measures. Its drawings are those of board.drawings
// with the same group; this says how they are made anew when an end has moved.
struct LayerDimension {
    int group = 0;
    DimensionEnd a, b;
    Coord offset = 0;
    DrawLayer layer = DrawLayer::Drawings;
    bool back = false;
    Coord textSize = 1'000'000;
};

// A part that belongs to a place in an enclosure and comes to the board with it: a connector with its pads, a contact
// for the rail. `footprint` names it in the library; where it sits is told as for the holes of the place, from the middle
// of the enclosure's footprint.
struct EnclosureFitting {
    std::string footprint;
    std::string reference;   // "J1": the one it gets, or the next free one with the same letters
    std::string value;
    Point at;
    double rotation = 0;
    Side side = Side::Front;
    bool operator==(const EnclosureFitting&) const = default;
};

// A place for a board in an enclosure. Its frame is that of the board put there: the middle of the enclosure's
// footprint is 0, 0 and z = 0 is the top of the board. `origin`, `x` and `y` say where that frame lies in the
// frame of the enclosure's 3D model (mm; x and y are unit directions, z is what stands on both).
struct EnclosurePlace {
    std::string name;                            // "PCB2"
    std::vector<std::vector<Point>> rings;       // the largest board that fits, then the openings in it
    std::vector<std::pair<Point, Coord>> holes;  // for its screws: where and how wide
    std::array<double, 3> origin{0, 0, 0};
    std::array<double, 3> x{1, 0, 0}, y{0, 1, 0};
    Coord thickness = 0;                         // of the board, when the enclosure asks for one; 0: any
    std::vector<EnclosureFitting> fittings;      // the connectors and pads prepared for it
    bool operator==(const EnclosurePlace&) const = default;
};

// Another board in the same enclosure: the file it is in, from the folder of this board, and its picture, read
// from that file and not kept in this one.
struct EnclosureNeighbour {
    std::string place;
    std::string file;
    std::shared_ptr<const Mesh3> mesh;
};

struct Footprint {
    std::string reference;  // "R1", "U3"
    std::string value;      // "10k", "ESP32-C6-MINI-1"
    std::string name;       // name in the library, "R_0603"
    Point position;
    double rotation = 0;  // degrees, counter-clockwise
    Side side = Side::Front;
    bool doNotPlace = false;
    // A locked footprint is not moved, turned, flipped or deleted by the
    // editor or by the tools that put footprints in order.
    bool locked = false;
    // Footprints with the same number other than 0 are a group: picking one picks them all, so
    // they are moved, turned and deleted together.
    int group = 0;
    // The 3D model of the component, read from a STEP file. A component
    // without a model is not drawn in the 3D view and takes no part in the
    // collision check: nothing is made up. Shared between copies.
    std::shared_ptr<const Mesh3> model;
    // The name of the model in the model file of its library. A model is
    // read from there only when the part is placed on a board; an empty
    // name with no model means the part has none.
    std::string modelName;
    // How the model was put on the footprint. It is already worked into `model`: this is kept so that
    // the library editor can show the numbers and change them, as KiCad does.
    ModelPlacement modelPlacement;
    // More models a KiCad footprint names besides that one, as the chip in its socket: when they are found, they
    // become one with `model` and leave this list.
    struct FurtherModel {
        std::string name;
        ModelPlacement placement;
        bool operator==(const FurtherModel&) const = default;
    };
    std::vector<FurtherModel> furtherModels;
    // Free fields for the bill of materials: "mpn", "manufacturer",
    // "supplier", "supplier_pn" and anything else the user adds.
    std::map<std::string, std::string> fields;
    // Which of the fields the schematic gave when the board was last brought in line with it: one that is gone
    // from the schematic goes from here too, one set on the board stays.
    std::set<std::string> schematicFields;
    // The mask and paste openings of all pads of this footprint, when they differ from the board's rules.
    std::optional<Coord> maskExpansion;
    std::optional<Coord> pasteShrink;
    std::vector<Pad> pads;
    // Everything that is not copper: silkscreen, fabrication outline,
    // courtyard, texts. In the footprint's own coordinates, as the pads.
    std::vector<FootprintGraphic> graphics;
    // Of an enclosure for more than one board: the places there are, the one this board takes, the other boards.
    std::vector<EnclosurePlace> places;
    int place = 0;
    std::vector<EnclosureNeighbour> neighbours;
    // It came with the enclosure as one of its fittings (EnclosureFitting) and goes with it.
    bool fitted = false;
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
    // Part of a teardrop: laid by addTeardrops (Teardrops.h), not drawn by hand.
    bool teardrop = false;
    // A locked track is not deleted in the window and not taken out when the board is unrouted.
    bool locked = false;
    // The group of footprints it belongs to (their number, see Footprint::group); 0 = none. It is
    // moved with the group.
    int group = 0;
    // An arc instead of a straight piece: how far the middle of the arc stands from the line a-b, its sign
    // telling the side as for an arc of a drawing (arcPoints() in Schematic.h); 0 = straight. Being
    // measured from the line between the ends, it moves, turns and stretches with them.
    Coord bow = 0;
    // A number that stays with the track while it is edited, given when a dimension holds on to it; 0 = none.
    int id = 0;
};

// A plated hole through all copper layers.
struct Via {
    int net = 0;
    Point position;
    Coord diameter = 0;
    Coord drill = 0;
    bool locked = false;  // as for a track
    int group = 0;        // as for a track
    // The copper layers it joins, first to last. 0 and -1: through the whole board. A via from an
    // outer layer to an inner one is blind, one between inner layers buried.
    int from = 0;
    int to = -1;
    // A number that stays with the via when it is moved, for what holds on to it (the end of a
    // dimension). 0: none yet; given when something first holds on to the via.
    int id = 0;
};

// Poured copper: an area of one layer filled with copper of one net, kept
// clear of everything else. The fill is worked out by fillZones (Zones.h)
// and is made of overlapping strokes with round ends, so the design rule
// check and connectivity treat it like any other copper. The manufacturing
// files take its outlines (filled) as filled areas where they are known.
struct Zone {
    int net = 0;
    int layer = 0;
    std::vector<Point> outline;        // closed polygon; empty = the whole board
    Coord minWidth = fromMm(0.25);     // narrowest copper the fill may have; also the stroke width
    // How the fill meets the pads of its own net: run over them, reach them
    // only by four spokes across a gap (easier to solder), or stay away.
    // Vias are always covered solid.
    enum class PadConnection { Solid, Thermal, None };
    PadConnection padConnection = PadConnection::Solid;
    Coord thermalGap = fromMm(0.3);    // between the pad and the copper around it
    Coord spokeWidth = fromMm(0.3);    // width of each of the four spokes
    // Pieces of the fill that touch no copper of the net are dropped, unless the pour is a shape
    // drawn in copper for its own sake (a logo, a shield land): then they are kept.
    bool keepIslands = false;
    // Copper drawn as it is (a filled shape of KiCad, a fill or a solid region of Altium): the fill is
    // the whole outline, and keeps no clearance to other copper, to the edge of the board or to holes.
    // Where it comes too close to them the rule check says so, as it would for a track.
    bool solid = false;
    std::string name;                  // as the user calls it ("GND bottom"); empty: by its net and layer
    Coord clearance = 0;               // from copper of other nets, at least: 0 = as the rules say (it never goes under them)
    // Zones on one layer that overlap: the higher number is poured first and keeps its copper; equal ones in the
    // order of the list.
    int priority = 0;
    // Hatched instead of solid: a grid of copper strokes `hatchWidth` wide with square openings `hatchGap`
    // wide between them; along its edges the copper stays solid for one stroke.
    bool hatched = false;
    Coord hatchWidth = fromMm(0.5);
    Coord hatchGap = fromMm(0.5);
    double hatchAngle = 0;             // degrees the grid is turned (45 as KiCad's diagonal hatch)
    Coord edgeClearance = 0;           // from the edge of the board and its cutouts, at least: 0 = as the rules say
    std::vector<std::pair<Point, Point>> fill;  // worked out, not edited by hand
    // Worked out with the fill: the outlines of its copper, pieces and their holes (even-odd), for drawing it
    // as one smooth surface. Empty where the fill came from somewhere else; the strokes are what counts.
    std::vector<std::vector<Point>> filled;
    // The group of footprints it belongs to (see Footprint::group); 0 = none. It moves, turns and goes
    // to the other side with the group, and is poured again there.
    int group = 0;
};

// An area where copper is not allowed: zone fills stay out of it, the
// autorouter lays no track or via there and the design rule check reports
// tracks and vias that are in it. layer -1 = every copper layer.
struct Keepout {
    int layer = -1;
    std::vector<Point> outline;  // closed polygon, at least three corners
    // What the area keeps out: copper (tracks, vias, poured copper), parts, or both. An area for
    // parts on one outer layer holds for that side of the board, on every layer for both sides.
    bool copper = true;
    bool parts = false;
    // With copper: poured copper is always kept out; tracks and vias each unless allowed here, as
    // KiCad's keepouts that forbid only vias, or only poured copper, have it.
    bool tracks = true;
    bool vias = true;
    bool keepsTracks() const { return copper && tracks; }
    bool keepsVias() const { return copper && vias; }
    int group = 0;   // of footprints, as Zone::group
    bool operator==(const Keepout&) const = default;
};

// An area of the board with rules of its own: the tight room under a fine-pitch part, a zone of
// mains voltage. Inside it the rule check and the router for tracks drawn by hand take its
// clearance and its narrowest track in place of those of the board and the net classes; 0 leaves a
// value as it is elsewhere. The autorouter and poured copper keep the rules of the board.
// layer -1 = every copper layer.
struct RuleArea {
    std::string name;
    int layer = -1;
    std::vector<Point> outline;  // closed polygon, at least three corners
    Coord clearance = 0;
    Coord minTrackWidth = 0;
    Coord trackWidth = 0;        // the width new tracks are drawn with inside the area; 0 = as elsewhere
    int group = 0;               // of footprints, as Zone::group
    Coord viaDiameter = 0;       // of new vias placed inside the area, both or neither; 0 = as elsewhere. The
    Coord viaDrill = 0;          // layer of the area does not matter for them: a via is on more than one
    bool operator==(const RuleArea&) const = default;
};

// How much a finding of the design rule check weighs.
enum class Severity { Error, Warning, Ignore };

// A group of nets with rules of their own: power, high voltage, a fast pair.
// A net belongs to the first class one of whose patterns matches its name
// ('*' stands for any run of letters, '?' for one). 0 = as the board rules say.
struct NetClass {
    std::string name;
    std::vector<std::string> patterns;
    Coord clearance = 0;
    Coord trackWidth = 0;
    Coord viaDiameter = 0;
    Coord viaDrill = 0;
    double impedance = 0;  // ohms its tracks should have against the plane next to them; 0 = not asked
    double diffImpedance = 0;  // ohms between the two tracks of a differential pair of the class; 0 = not asked
    // Its tracks on the outer layers run between ground poured this far from their edges (a coplanar waveguide):
    // the pours of other nets keep exactly this gap to them, and their impedance is counted with it. 0 = no.
    Coord coplanarGap = 0;
    bool operator==(const NetClass&) const = default;
};

// A clearance between two sides, each a pattern of net names, or a class as "@NAME": it stands in place of the
// clearances of the classes and the board, wider or tighter. The first one that fits a pair of nets counts.
struct PairClearance {
    std::string a, b;
    Coord clearance = 0;
    bool operator==(const PairClearance&) const = default;
};
// Such rules as text, one on a line: "HV_* : * = 2.5" (mm; a comma or a unit mm may be written; '#' starts a
// remark). parse returns false and says why, naming the line, when one cannot be read.
std::string pairClearanceText(const std::vector<PairClearance>& rules);
bool parsePairClearances(const std::string& text, std::vector<PairClearance>& rules, std::string* problem = nullptr, int* badLine = nullptr);

// What a copper layer is for when tracks are routed by themselves.
enum class LayerUse { Any, Horizontal, Vertical, Power };

struct Rules {
    // Per copper layer, from the front; layers not named are for anything. A layer for horizontal
    // (vertical) tracks carries the other direction at a price; a power layer takes signals only
    // when there is no other way.
    std::vector<LayerUse> layerUse;
    Coord clearance = fromMm(0.2);      // copper to copper of another net
    Coord trackWidth = fromMm(0.25);    // default width of a new track
    Coord viaDiameter = fromMm(0.6);
    Coord viaDrill = fromMm(0.3);
    Coord edgeClearance = fromMm(0.3);  // copper to the board edge
    Coord minTrackWidth = fromMm(0.1);
    Coord minViaDrill = fromMm(0.2);
    // What the manufacturer can make.
    Coord holeClearance = fromMm(0.3);    // copper to a hole without copper
    Coord minViaDiameter = fromMm(0.4);
    Coord minAnnularRing = fromMm(0.1);   // copper left around a drilled hole
    Coord minHole = fromMm(0.2);          // smallest drill of a pad
    Coord holeToHole = fromMm(0.25);      // wall between two drilled holes
    Coord silkClearance = fromMm(0.1);    // silkscreen to a pad that is soldered
    Coord courtyardClearance = 0;         // room between the courtyards of two parts
    // By how much the two nets of a differential pair may differ in length; 0 = not checked.
    Coord diffPairSkew = fromMm(0.5);
    // The gap the two tracks of a differential pair are to keep where they run side by side; 0 = not checked.
    Coord diffPairGap = 0;
    // How long the tracks of a differential pair may run apart (not side by side), out of the pads
    // included; 0 = not checked.
    Coord diffPairUncoupled = 0;
    // A track that leaves a pad between close neighbours narrows there (neck-down): to this width, never under
    // minTrackWidth, and for this long at most from the middle of the pad. 0 = minTrackWidth, and 3 mm.
    Coord neckWidth = 0;
    Coord neckLength = 0;
    Coord neckWidthUsed() const { return std::max(neckWidth, minTrackWidth); }
    Coord neckLengthUsed() const { return neckLength > 0 ? neckLength : fromMm(3); }
    // A micro via: one between two neighbouring layers of a board of more than two, drilled by laser
    // and smaller than the maker's other vias. Both 0: the board has none, such a via is a via as any.
    Coord microViaDiameter = 0;
    Coord microViaDrill = 0;
    // The blind and buried vias the maker drills, by first and last copper layer (0 = top), e.g. {0, 1}
    // and {1, 2}: the autorouter uses them besides through vias, and the rule check reports a via that
    // joins other layers. Empty: any (the autorouter then lays through vias only).
    std::vector<std::pair<int, int>> viaSpans;
    // Vias are covered by the solder mask (tented). When false, the mask is opened over every via.
    bool viasCovered = true;
    // The opening in the solder mask is larger than the pad by this much on every side; the opening
    // in the paste stencil is smaller than the pad by pasteShrink on every side.
    Coord maskExpansion = fromMm(0.05);
    Coord pasteShrink = 0;
    // The narrowest strip of solder mask the maker can leave between two openings; 0 = not checked.
    Coord maskBridge = fromMm(0.1);
    // How thick the paste stencil is: the check of the openings in it counts with this; 0 = not checked.
    Coord stencilThickness = fromMm(0.12);
    // What a paste opening must reach: its area over the area of its walls (IPC-7525 asks 0.66), and
    // its width over the thickness of the stencil (1.5).
    double pasteAreaRatio = 0.66;
    double pasteAspectRatio = 1.5;
    // Findings of the rule check that were looked at and are in order: not reported again. A finding
    // is known by its kind and its place.
    struct Excluded {
        std::string type;
        Point at;
        bool operator==(const Excluded&) const = default;
    };
    std::vector<Excluded> excluded;
    std::vector<PairClearance> pairClearances;
    std::vector<NetClass> classes;
    // Findings whose weight differs from the usual one, by the type of finding.
    std::map<std::string, Severity> severity;
    bool operator==(const Rules&) const = default;
};

// What a board maker makes without extra cost, as a set of rules to start a board from. The numbers
// are on the safe side of what the maker publishes; see the text of each profile for where they are from.
struct RuleProfile {
    std::string id;    // "jlcpcb"
    std::string name;  // "JLCPCB"
    std::string note;  // where the numbers are from
    Coord clearance, minTrackWidth, minViaDiameter, minViaDrill, minAnnularRing, minHole, holeToHole, holeClearance, edgeClearance, silkClearance;
    Coord maskExpansion;
};
const std::vector<RuleProfile>& ruleProfiles();
// Puts the limits of the profile into the rules. Widths and vias for new copper are raised to the
// limits when they are below them; nothing else is touched. False when there is no such profile.
bool applyRuleProfile(Rules& rules, const std::string& id);

// True when `name` fits the pattern: '*' any run of letters, '?' one letter. Letter case does not count.
bool matchesPattern(const std::string& name, const std::string& pattern);
const char* severityName(Severity severity);
Severity parseSeverity(const std::string& name);

// A supply of the board, for working out the currents in its copper: where the current comes from, who draws how much,
// and the net it goes back by. A place is a part ("U3": all its pads on the net) or one pad of it ("J1.2").
struct PowerRail {
    std::string net;
    double voltage = 3.3;
    std::string returnNet = "GND";          // empty: the way back is not worked out
    std::vector<std::string> sources;
    struct Load {
        std::string at;
        double amperes = 0;
        bool operator==(const Load&) const = default;
    };
    std::vector<Load> loads;
    bool operator==(const PowerRail&) const = default;
};

// What a part gives off as heat, and how much warmer than the board under it its chip is.
struct PartHeat {
    double watts = 0;
    double thetaJB = 0;       // from the junction to the board, K/W; 0: not known, only the board under it is told
    double limit = 0;         // the highest temperature it may have, degrees Celsius; 0: 125 for a junction, 105 for the board
    bool operator==(const PartHeat&) const = default;
};

// The air around the board for working out its temperature.
struct BoardCooling {
    double ambient = 25;      // degrees Celsius; in a closed box that of the air in it
    double airSpeed = 0;      // m/s; 0: still air
    bool operator==(const BoardCooling&) const = default;
};

class Board {
public:
    Board();

    std::vector<PowerRail> rails;
    std::map<std::string, PartHeat> partHeat;   // by reference; a part not named gives off what its rails say it draws
    BoardCooling cooling;

    std::string name;
    int copperLayers = 2;
    Point gridOrigin;  // the grid of the board runs through this point, as KiCad's grid origin
    std::vector<Point> outline;  // closed polygon; empty = no outline yet
    // Openings cut through the board inside its outline: slots, windows. Closed polygons. Copper keeps
    // the edge clearance from them as from the outline.
    std::vector<std::vector<Point>> cutouts;
    Rules rules;
    std::vector<Net> nets;  // nets[0] is "not connected"
    std::vector<Footprint> footprints;
    std::vector<Track> tracks;
    std::vector<Via> vias;
    std::vector<Zone> zones;
    std::vector<Keepout> keepouts;
    // Drawings and texts that belong to the board itself, not to a footprint: a logo on the
    // silkscreen, notes on a user layer, a frame. In board coordinates; `back` = on the back.
    std::vector<FootprintGraphic> drawings;
    // Assembly variants: the same board built with other parts. A variant names the parts that are
    // not placed in it and the parts that have another value; everything else is as on the board.
    struct Variant {
        std::string name;
        std::set<std::string> notPlaced;            // references
        std::map<std::string, std::string> values;  // reference -> its value in this variant
        // reference -> fields that differ in this variant: another part number, another maker.
        std::map<std::string, std::map<std::string, std::string>> fields;
        bool operator==(const Variant&) const = default;
    };
    std::vector<Variant> variants;
    // What suppliers ask for the parts, with their quantity discounts (see Pricing.h): kept with the board so
    // that its costing can be done again as it was. Each offer names the part number it is for.
    std::vector<Offer> offers;
    // The variant the windows show: its parts not placed are crossed out in the schematic and left
    // out of the 3D view. Empty = the board as it is.
    std::string shownVariant;
    // The schematic as it is built in a variant: parts not placed marked, values and fields changed.
    Schematic schematicOfVariant(const std::string& variantName) const;
    // By how many degrees the placement file turns the parts of a footprint further: the reel of a
    // part lies differently at each assembler than the footprint is drawn. The key is the name of
    // the footprint, or its beginning followed by a star ("SOT-23*"); the longest fitting key counts.
    std::map<std::string, double> placementRotations;
    // By how much the placement file moves the parts of a footprint: the centre of the reel's part is not
    // the origin of the footprint. Given in the footprint's own frame, in nm (x right, y up as drawn,
    // KiCad's position files' frame), so it turns and flips with the part. Keys as above.
    std::map<std::string, Point> placementOffsets;
    // The board has teardrops and keeps them: they are laid anew whenever tracks, vias or parts change.
    bool teardrops = false;
    int findVariant(const std::string& variantName) const;
    // Gives the parts with these references a field for the bill of materials ("mpn", "manufacturer", "lcsc"...), on
    // the board and in the schematic, on whatever sheet they are; an empty text takes the field away. Returns how
    // many parts changed.
    int setPartField(const std::vector<std::string>& references, const std::string& fieldName, const std::string& text);
    // The board as it is built in the variant: its bill of materials and placement files are those
    // of the variant. An unknown name gives the board as it is.
    Board withVariant(const std::string& variantName) const;
    Coord thickness = fromMm(1.6);
    // What the board is built of, from the front to the back: copper, dielectric, copper ... Empty: the
    // usual build for the number of layers and the thickness (see stackupOf()). When it is given, its
    // layers add up to `thickness`.
    struct StackLayer {
        bool copper = false;
        std::string name;      // "F.Cu", "prepreg", "core"
        Coord thickness = 0;
        double epsilon = 0;    // of a dielectric: its relative permittivity
        bool operator==(const StackLayer&) const = default;
    };
    std::vector<StackLayer> stackup;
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
    // The width of a new track of the net on a copper layer: as trackWidthOf, but a net whose class
    // asks for an impedance and gives no width gets the width that has that impedance on the layer
    // (widthForImpedance), when the build of the board has one.
    Coord trackWidthOn(int net, int layer) const;
    // The class of a net, or nullptr when it is in none.
    const NetClass* classOf(int net) const;
    // The gap copper of this net keeps from other copper; between two nets the larger one counts.
    Coord clearanceOf(int net) const;
    Coord clearanceBetween(int a, int b) const;
    // The widest clearance any rule of the board asks for: nothing further apart needs measuring.
    Coord widestClearance() const;
    // The diameter and drill of a new via of a net at a place: of the area with rules of its own there, else those of the net.
    std::pair<Coord, Coord> viaSizeAt(int net, Point at) const;
    // The same at a place of the board: an area with rules of its own there has the say.
    Coord clearanceAt(int a, int b, Point where, int layer) const;
    // The gap to keep from a piece of copper of net `b` when laying copper of net `a`: the clearance
    // of the two nets; more where an area with a wider clearance holds the middle of the piece; less
    // only where an area with a tighter one holds the whole piece and the room of the usual
    // clearance around it, so that whatever comes that near is judged by the tighter rule as well.
    Coord clearanceAround(int a, int b, const Shape& shape, int layer) const;
    // The narrowest track allowed at a place.
    Coord minTrackWidthAt(Point where, int layer) const;
    // The mask opening around a pad and the paste opening inside it: the pad's own value, then the
    // footprint's, then the rules of the board.
    Coord maskExpansionOf(const Footprint& footprint, const Pad& pad) const {
        return pad.maskExpansion ? *pad.maskExpansion : footprint.maskExpansion ? *footprint.maskExpansion : rules.maskExpansion;
    }
    Coord pasteShrinkOf(const Footprint& footprint, const Pad& pad) const {
        return pad.pasteShrink ? *pad.pasteShrink : footprint.pasteShrink ? *footprint.pasteShrink : rules.pasteShrink;
    }
    // A surface-mount pad gets paste unless it says not, or the opening would shrink to nothing.
    bool hasPaste(const Footprint& footprint, const Pad& pad) const {
        return pad.type == PadType::Smd && !pad.noPaste && 2 * pasteShrinkOf(footprint, pad) < std::min(pad.width, pad.height);
    }
    std::vector<RuleArea> ruleAreas;
    // A number no group of footprints or drawings has yet.
    int freeGroup() const;
    // Groups in groups: a group whose number is here lies in the group it points to. A footprint, track,
    // via or area of an inner group belongs to every group around it as well; picking one takes the
    // outermost group, and that moves, turns and flips as one block.
    std::map<int, int> groupParents;
    int topGroup(int group) const;                       // the outermost group around it (itself when in none)
    bool inGroup(int itemGroup, int group) const;        // the item's group is `group` or lies in it
    // The group an item is picked with while `entered` is open (as KiCad's Enter Group): the group just inside
    // `entered` that holds it, 0 when it lies in `entered` directly (picked alone), and the outermost one
    // when it lies outside `entered` (or `entered` is 0).
    int groupWithin(int itemGroup, int entered) const;
    // Puts groups and loose footprints into one new group around them: the outermost groups of the
    // footprints given become its inner groups, footprints in none join it themselves. Returns its number.
    // With `within` (an open group), the new group goes inside it and is made of the groups just inside it.
    int groupAround(const std::vector<int>& footprintIndices, int within = 0);
    // Undoes one level of a group: its inner groups and what was in it directly go to the group around it
    // (none for an outermost one). Returns how many things it touched.
    int ungroupLevel(int group);
    // The tracks and vias between the footprints of a group join it: those that lie wholly within the
    // box around the pads of its footprints and are in no other group. Returns how many joined.
    int groupCopper(int group);
    // Takes the tracks and vias of a group out of it. Returns how many there were.
    int ungroupCopper(int group);
    // The route a track is part of: the tracks of its net that meet it end to end, on its layer or
    // through a via of the net at the meeting point, one after another, with those vias. It ends at
    // pads (a point within a pad of the net) and where three tracks meet, so a branch is not taken.
    struct Route {
        std::vector<std::size_t> tracks;
        std::vector<std::size_t> vias;
    };
    Route routeOf(std::size_t track) const;
    // Puts tracks and vias by hand into a group of footprints (or takes them out with 0); they are then
    // moved, turned and flipped with it. Teardrops are left alone. Returns how many changed.
    int setCopperGroup(const std::vector<std::size_t>& trackIndices, const std::vector<std::size_t>& viaIndices, int group);
    // Moves a group as a whole: its footprints, tracks and vias. Locked ones stay. Returns how many things moved.
    int moveGroup(int group, Point by);
    // Turns a group a quarter counter-clockwise as one block around a point: its footprints go round the
    // point and turn with it, and its tracks and vias go round with them. Exact: four turns bring all
    // back. Nothing is done, and 0 returned, when a footprint of the group is locked; locked tracks and
    // vias stay. Returns how many things were turned.
    int rotateGroup(int group, Point around);
    // Puts a group on the other side of the board as one block, mirrored left to right about the upright
    // line through a point: its footprints change sides, its tracks go to the layer that lies as far
    // from the other face, its vias follow. Twice brings all back. The same rules for locked ones as
    // rotateGroup(). Returns how many things were flipped.
    int flipGroup(int group, Point around);
    // As KiCad flips a selection: these footprints, tracks and vias go to the other side as one block, mirrored
    // left to right about `around`; a footprint turns the other way round, a track goes to the mirrored copper
    // layer, a blind via to the mirrored layers. Locked ones stay. How many went over.
    int flipBlock(const std::vector<int>& footprintIndices, const std::vector<int>& trackIndices, const std::vector<int>& viaIndices, Point around);
    // Adds drawings that belong together (a dimension) as one group.
    void addGroupedDrawings(std::vector<FootprintGraphic> made);
    // The dimensions on layers that hold on to a footprint or to the outline: see refreshLayerDimensions().
    std::vector<LayerDimension> layerDimensions;
    // Nets that are to have one length: the lanes of a bus, a clock and its data. Kept with the
    // board, checked by the rule check (length_group) and tuned again by name.
    struct LengthGroup {
        std::string name;
        std::vector<std::string> nets;  // names of nets, or patterns such as "DATA*"
        Coord tolerance = 100'000;      // nets this near to the length are fine
        Coord target = 0;               // the length all should have; 0 = that of the longest
    };
    std::vector<LengthGroup> lengthGroups;
    // Index of the group of this name, or -1.
    int findLengthGroup(const std::string& groupName) const;
    Coord viaDiameterOf(int net) const;
    Coord viaDrillOf(int net) const;

    // "F.Cu", "In1.Cu", ..., "B.Cu".
    std::string layerName(int layer) const;
    // Layer index for a name, or -1.
    int findLayer(const std::string& layerName) const;

    void setRectangularOutline(Coord width, Coord height);
    // The outline a new board was given without being asked for. While the outline is still this one, the first shape
    // drawn or read takes its place; any other outline is one somebody chose.
    std::vector<Point> presetOutline;
    bool outlineIsPreset() const { return !presetOutline.empty() && presetOutline == outline; }
};

// Board position of a pad.
Point padPosition(const Footprint& footprint, const Pad& pad);
// How the pads of `from` lie against the pads of `to` in their own coordinates: mirrored left to right
// (x to -x) or not, then turned by 0, 90, 180 or 270 degrees as Footprint::rotation turns, within 0.05 mm,
// pad by pad of the same name where the names tell the pads apart. turn is -1 when nothing fits. Two copies
// of one footprint can differ so: a part on the back imported from KiCad keeps its pads mirrored against
// the same footprint of a library.
struct PadFit {
    int turn = -1;
    bool mirrored = false;
    bool identity() const { return turn == 0 && !mirrored; }
};
// `tolerance` (nm) is how far from each other two pads may lie.
PadFit padFit(const Footprint& from, const Footprint& to, double tolerance = 50000);
// A point of the footprint's own coordinates on the board.
Point footprintPoint(const Footprint& footprint, Point local);
// "F.SilkS", "B.Fab": the name of a drawing layer on one side, and back from the name.
std::string drawLayerName(DrawLayer layer, bool back);
bool parseDrawLayer(const std::string& name, DrawLayer& layer, bool& back);
// The text of a graphic with the reference and value of its footprint filled in.
std::string graphicText(const Footprint& footprint, const FootprintGraphic& graphic);
// A drawing of a placed footprint in board coordinates. A line has two
// points, a polygon its corners, a circle and a text one point.
struct PlacedGraphic {
    const FootprintGraphic* graphic = nullptr;
    int footprint = -1;
    bool back = false;       // on the back of the board
    std::vector<Point> points;
    double rotation = 0;     // of a text, on the board
    std::string text;
};
struct Board;
std::vector<PlacedGraphic> placedGraphics(const Board& board);
// A text of a placed footprint as strokes of a pen (see StrokeFont.h), mirrored on the back of the
// board, and the width of that pen: the one the text names, or 15 % of its height.
std::vector<std::pair<Point, Point>> placedTextStrokes(const PlacedGraphic& placed);
Coord textPenWidth(const FootprintGraphic& graphic);
// Whether a footprint writes its own reference on the silkscreen.
bool hasSilkReference(const Footprint& footprint);
// Whether a graphic of a placed footprint lies on the back of the board.
inline bool onBack(const Footprint& footprint, const FootprintGraphic& graphic) {
    return (footprint.side == Side::Back) != graphic.back;
}
// The usual build of a board of that many copper layers and that thickness: 35 um of copper on every
// layer; with four layers and more a thin prepreg (0.2 mm) under each outer layer and cores for the
// rest. The permittivity is a usual one for FR-4 (4.5): the maker's own figures decide.
std::vector<Board::StackLayer> defaultStackup(int copperLayers, Coord thickness);
// The build of the board: its own when it has as many copper layers as the board, else the usual one.
std::vector<Board::StackLayer> stackupOf(const Board& board);
// Why a build cannot be taken for a board of that many copper layers; empty when it can: copper and
// dielectric in turn, copper outside, every layer with a thickness, every dielectric with a permittivity of 1 at least.
std::string stackupProblem(const std::vector<Board::StackLayer>& stack, int copperLayers);
// Sets the build of the board and its thickness with it. An empty one goes back to the usual build
// (the thickness stays). Throws std::invalid_argument with stackupProblem() when it cannot be taken.
void setStackup(Board& board, const std::vector<Board::StackLayer>& stack);
// The first and the last copper layer a via joins on this board (for a through via 0 and the back),
// whether it goes through the whole board, and whether it has copper on a layer.
int viaFirstLayer(const Board& board, const Via& via);
int viaLastLayer(const Board& board, const Via& via);
bool viaIsThrough(const Board& board, const Via& via);
bool viaOnLayer(const Board& board, const Via& via, int layer);
// Makes a via join the layers from..to (either order); out of the board or one layer only throws
// std::invalid_argument. The whole board gives a through via.
void setViaLayers(const Board& board, Via& via, int from, int to);
// The way a track takes: its two ends for a straight one, a row of points along an arc for an arc,
// none of them more than a micrometre off the true arc. Its length (an arc's measured along the arc),
// and its middle (of the arc, or of the line).
std::vector<Point> trackPoints(const Track& track);
double trackLength(const Track& track);
Point trackMiddle(const Track& track);
// How far a point is from the middle line of a track (along the arc for an arc), nm.
double trackDistance(Vec2 point, const Track& track);
// The arc of a track as a circle: its centre, radius and the angles (radians) at a and at b, the arc
// running from the first to the second (`sweep` signed: positive counter-clockwise). False for a straight one.
struct TrackArc {
    double centreX = 0, centreY = 0, radius = 0, start = 0, sweep = 0;
};
bool trackArc(const Track& track, TrackArc& arc);

// The layers a via must join to take a track from layer `a` to layer `b`: the shortest blind or
// buried span of the rules that holds both, or the whole board (a through via) when the rules list
// none or none holds them. First layer before last.
std::pair<int, int> viaSpanBetween(const Board& board, int a, int b);
// True for a via between two neighbouring layers of a board whose rules have a micro via. Such a via
// is judged by the sizes of the micro via, not by the smallest via the maker drills otherwise.
bool viaIsMicro(const Board& board, const Via& via);
// Gives a via between two neighbouring layers the sizes of the micro via of the rules; others are left as they are.
void sizeIfMicro(const Board& board, Via& via);
// What a track on a copper layer sees, for its impedance: on an outer layer the dielectric down to the
// next copper (microstrip); on an inner one the whole way between the copper above and below it
// (stripline), with the permittivity of the two dielectrics weighed by their thickness.
struct TrackSurround {
    bool stripline = false;
    Coord height = 0;      // to the plane, or between the planes
    Coord nearer = 0;      // stripline: the dielectric to the nearer of the two planes
    Coord copper = 0;      // thickness of the layer itself
    double epsilon = 0;
};
TrackSurround trackSurround(const Board& board, int copperLayer);
// Lays a straight track of a net from `a` to `b` on a layer, as wide as new tracks of the net are
// there (trackWidthOn) - or `width` when given. Where it runs through an area that has a track
// width of its own, the piece inside is that wide: the track is parted at the edge of the area.
// Returns how many tracks were added (0 when a and b are one point).
int layTrack(Board& board, int net, int layer, Point a, Point b, Coord width = 0);
// The pieces layTrack() lays, without laying them; `usual` is the width outside such areas.
std::vector<Track> trackPieces(const Board& board, int net, int layer, Point a, Point b, Coord usual);
// The impedance in ohms of a track of this width on a copper layer, from the build of the board:
// a microstrip on an outer layer, a stripline on an inner one. 0 when it cannot be told (a board
// of one layer, no such layer). An estimate by the usual formulas, as in the calculator.
// With `coplanar` a track on an outer layer has ground poured that far from both its edges.
double trackImpedance(const Board& board, int copperLayer, Coord width, Coord coplanar = 0);
// The width a track on that layer needs for the impedance, to a micrometre; 0 when no width
// between 0.02 and 20 mm gives it.
Coord widthForImpedance(const Board& board, int copperLayer, double ohms, Coord coplanar = 0);
// The gap to the ground poured beside the tracks of a net, as its class asks; 0 when it has none.
Coord coplanarGapOf(const Board& board, int net);
// The impedance asked of a net by its class, 0 when none.
double impedanceOf(const Board& board, int net);
// The differential impedance in ohms of two tracks of this width side by side on a layer, the gap
// between their edges; 0 when it cannot be told. And the gap two tracks of that width need for a
// differential impedance, to a micrometre: 0 when no gap between 0.05 and 5 mm gives it (a pair
// far apart has twice the impedance of one track, never more).
// With `coplanar` ground is poured that far from the outer edge of both, on an outer layer.
double pairImpedance(const Board& board, int copperLayer, Coord width, Coord gap, Coord coplanar = 0);
Coord pairGapForImpedance(const Board& board, int copperLayer, Coord width, double ohms, Coord coplanar = 0);
// The gap to lay the two tracks of a pair with on a layer, their width being `width`: the one that
// gives the differential impedance the class of the positive net asks for, else the pair gap of the
// rules, else the clearance between the two nets.
Coord pairGapOn(const Board& board, int positive, int negative, int copperLayer, Coord width);
// The way of a line or of an arc as a row of points: two for a line, enough to read as a curve for an
// arc. Empty for the other kinds.
std::vector<Point> graphicPath(const FootprintGraphic& graphic);
// An arc of a footprint or of the board: its centre and its radius (not the bow). False when it is
// no arc or is straight.
bool arcCentre(const FootprintGraphic& graphic, Point& centre, Coord& radius);
// The circle a row of points of an arc lies on (as placedGraphics() gives them), from its first,
// middle and last point: its centre, its radius and whether the row runs clockwise (Y up). False
// when the points lie on a line.
bool arcOfPath(const std::vector<Point>& path, Point& centre, Coord& radius, bool& clockwise);
// A dimension between two points as drawings for a layer of the board: two extension lines, the
// dimension line with arrow heads `offset` to the left of the way from a to b, and the length
// written over it in millimetres. Drawings only: see addLayerDimension() for one that follows.
std::vector<FootprintGraphic> dimensionDrawings(Point a, Point b, Coord offset, DrawLayer layer, bool back, Coord textSize = 1'000'000);
// What a point of the board lies on, for an end of a dimension: a pad of a footprint (anywhere on it,
// its corners too) or the middle of a footprint, else a via, else a track (the end keeps its share of the
// way along it), else a corner of the outline or of a cutout, else a drawing of a footprint (the end holds on
// to that footprint) or of the board - not of another dimension -, else nothing.
// Parts are called otherwise in the schematic (old reference -> new; all at once, so R1 and R2 may change places):
// their footprints, what the variants say of them and the dimensions that hold on to them follow. A footprint the
// schematic knows nothing of that has a name now given to another gets the next free number.
void renameParts(Board& board, const std::map<std::string, std::string>& changed);
// One part got another reference in the schematic already. Nothing follows while another unit of it keeps the old one.
void followReference(Board& board, const std::string& from, const std::string& to);

DimensionEnd dimensionEndAt(const Board& board, Point point);
// Draws a dimension between two points as one group of drawings. With `follow`, an end that lies on
// a footprint or on a corner of the outline holds on to it. Returns how many drawings were made:
// 0 when the two points are the same.
int addLayerDimension(Board& board, Point a, Point b, Coord offset, DrawLayer layer, bool back, Coord textSize = 1'000'000, bool follow = true);
// Draws anew the dimensions whose ends have moved with their footprint or with the outline. A
// dimension moved, turned or mirrored as a whole keeps its ends, and its line goes to the side and
// distance where its middle was put; one that was deleted, taken apart or changed in shape no longer
// follows. An end on a via or track that is gone waits where it was and takes a via or track laid
// anew there (as the router does when it rips up and lays a route again). Called after every edit.
// Returns how many were drawn anew.
int refreshLayerDimensions(Board& board);
// Rotation of a pad on the board, degrees in [0, 360).
double padRotation(const Footprint& footprint, const Pad& pad);
// The hole of a pad on the board: a round one has a == b; a slot runs from a to b (the middles of its
// round ends) and is `width` across. Its length is the distance a-b plus width.
struct PadHole {
    Point a;
    Point b;
    Coord width = 0;
    bool slot() const { return a.x != b.x || a.y != b.y; }
};
PadHole padHole(const Footprint& footprint, const Pad& pad);
// True when the pad's hole is oblong.
inline bool padSlot(const Pad& pad) { return pad.drill > 0 && pad.drillHeight > 0 && pad.drillHeight != pad.drill; }
// The smaller size of a pad's hole: what the drill bit is.
inline Coord padDrillWidth(const Pad& pad) { return padSlot(pad) ? std::min(pad.drill, pad.drillHeight) : pad.drill; }
// The corners of a pad on the board: of a polygon pad its outline, of any other the rectangle around
// it, turned and placed as the pad is. `grow` moves every edge outwards.
std::vector<Point> padCorners(const Footprint& footprint, const Pad& pad, Coord grow = 0);
// Copper layer of a pad, or -1 when it is on every layer (through-hole).
int padLayer(const Board& board, const Footprint& footprint, const Pad& pad);

}  // namespace ctrleda::core
