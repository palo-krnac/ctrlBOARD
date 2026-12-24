#pragma once

#include <array>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

// Lengths in a schematic are nanometres like everywhere else, Y goes up.
// Pins sit on a 2.54 mm grid.
constexpr Coord kSchematicGrid = 2'540'000;

// What a pin is electrically; the check of the schematic goes by it.
// Unspecified pins are never complained about.
enum class PinType { Unspecified, Input, Output, Bidirectional, TriState, Passive, PowerIn, PowerOut, OpenCollector, NoConnect };
const char* pinTypeName(PinType type);                 // "input", "power_in", ...
PinType pinTypeFromName(const std::string& name);      // unknown names give Unspecified

struct SymbolPin {
    std::string number;  // matches the pad name of the footprint
    std::string name;    // "VCC", "GPIO4"; may be empty
    Point at;            // where a wire connects, relative to the symbol origin
    int angle = 0;       // direction from that point towards the body: 0, 90, 180 or 270
    Coord length = kSchematicGrid;
    bool hidden = false;  // connects like any pin, but is not drawn (pins that must stay unconnected, extra ground pins)
    PinType type = PinType::Unspecified;
    int unit = 0;  // of a part drawn in several units: the unit the pin belongs to, 0 = every unit
    // The name and the number of this pin moved from where all pins have theirs, in the symbol's own
    // coordinates (they turn and mirror with it): one name that runs into a drawing, one number put aside.
    Point nameShift, numberShift;
};

struct SymbolGraphic {
    enum class Kind { Line, Rect, Circle, Arc, Polygon, Text };
    Kind kind = Kind::Line;
    Point a;           // line start, rectangle corner, circle centre, start of an arc
    Point b;           // line end, opposite rectangle corner, end of an arc
    // Circle: its radius. Arc: the height of the bow over the line from a to b, positive when the
    // arc lies to the left of the way from a to b; more than half that line gives more than half a circle.
    Coord radius = 0;
    bool filled = false;
    int unit = 0;      // the unit it is drawn in, 0 = every unit
    // How its line is drawn and how wide it is. Default = dashed for a drawing on a sheet, solid in a symbol;
    // width 0 = the usual 0.2 mm on a sheet, the width of the outlines (a setting) in a symbol.
    enum class Stroke { Default, Solid, Dashed, Dotted };
    Stroke stroke = Stroke::Default;
    Coord width = 0;
    // Its own colour as "#rrggbb"; empty = the colour of the notes on a sheet, of the symbols in a symbol.
    std::string colour;
    // Polygon: its corners, a closed shape; a and b are not used.
    std::vector<Point> points;
    // Text (a label inside a symbol, such as the blocks of a manufacturer's block diagram): what is written,
    // centred on a and always upright; radius is the height of its letters.
    std::string text;
};

// The points that say how much room a drawing takes and that move with it: the corners of a polygon, the
// middle of a circle, both ends of everything else.
std::vector<Point> graphicCorners(const SymbolGraphic& graphic);
// Moves a drawing as a whole.
void moveGraphic(SymbolGraphic& graphic, Point by);

// The middle point of an arc, and the arc as a row of points close enough to read as a curve.
Point arcMiddle(Point a, Point b, Coord bow);
std::vector<Point> arcPoints(Point a, Point b, Coord bow);
// The bow of the arc from a to b that passes through `through`.
Coord arcBow(Point a, Point b, Point through);

// A symbol of a library: the drawing of one kind of part and its pins.
struct SymbolDef {
    std::string name;             // "R", "ESP32-C6-MINI-1"
    std::string prefix = "U";     // references start with this: R, C, U, J
    std::string footprint;        // footprint new parts get, may be empty
    std::string value;            // value new parts get, may be empty
    // What is known about the part: manufacturer, mpn, datasheet, license
    // and any other parameter. New parts start with a copy.
    std::map<std::string, std::string> fields;
    bool power = false;           // a power symbol: its value is the name of the net it joins
    // A part drawn as several units (the four gates of a 7400, the two halves of a dual op-amp):
    // how many. Each is placed on its own; all carry the same reference.
    int units = 1;
    // The names and the numbers of the pins need not be written (a resistor, a small diode).
    bool hidePinNames = false, hidePinNumbers = false;
    // How far inside the body, from the end of the pin line, the names of the pins start.
    Coord pinNameOffset = 600'000;
    std::vector<SymbolPin> pins;
    std::vector<SymbolGraphic> graphics;
};

// A part placed in the schematic. It carries its own copy of the symbol, so
// a schematic does not change when a library does.
struct SchSymbol {
    // Tells the part from the others on its sheet; a sheet that repeats another has the same parts with
    // the same numbers and its own references. 0 until the sheet is repeated.
    int id = 0;
    std::string reference;  // "R1"; power symbols have "#PWR1"
    std::string value;
    std::string footprint;
    SymbolDef symbol;
    Point position;
    int rotation = 0;     // degrees counter-clockwise: 0, 90, 180 or 270
    bool mirror = false;  // mirrored left to right before turning
    bool doNotPlace = false;
    std::map<std::string, std::string> fields;
    // The reference and the value moved by hand, from where they are written otherwise.
    Point referenceShift, valueShift;
    // Which unit of a part of several units this is, from 1. Its symbol holds the pins and the
    // drawing of that unit only.
    int unit = 1;
    bool hideReference = false, hideValue = false;  // not written on the sheet
    bool referenceUpright = false, valueUpright = false;  // written upwards, turned by 90 degrees
    Coord referenceSize = 0, valueSize = 0;  // height of their letters; 0: as on all parts
};

// How one wire is drawn when it is not drawn as all the others are.
struct SchLine {
    Coord width = 0;           // 0: the width all wires (or buses) have
    std::string colour;        // "#rrggbb"; empty: the colour of the wires (or buses)
    SymbolGraphic::Stroke stroke = SymbolGraphic::Stroke::Default;   // Default: solid
    bool own() const { return width > 0 || !colour.empty() || stroke != SymbolGraphic::Stroke::Default; }
    bool operator==(const SchLine&) const = default;
};

struct SchWire {
    Point a;
    Point b;
    // A bus: a group of wires drawn as one thick line. It carries no net
    // itself; the signals that belong to it are named with labels.
    bool bus = false;
    SchLine line = {};
    bool operator==(const SchWire&) const = default;
};

// A note written on the sheet. It has no part in the nets.
struct SchText {
    std::string text;        // lines divided by a line feed
    Point at;
    Coord size = 1'800'000;  // height of the letters
    int rotation = 0;        // 0 or 90 degrees
    bool bold = false, italic = false;
};
// The lines of a note, and how far below each other they are written, in heights of the letters. The place of the
// note is the start of the baseline of its first line.
std::vector<std::string> linesOf(const std::string& text);
inline constexpr double kLineSpacing = 1.215;   // as KiCad: 1.62 heights of a capital letter, which is 0.75 of the size
// The room a note takes on its sheet: its lower left and upper right corner.
std::pair<Point, Point> noteRoom(const SchText& note);

// A name given to whatever it sits on. Wires with the same label are one net
// even when no line joins them.
// What a global or hierarchical net name says of its signal, drawn as the ends of its flag: an input points
// at the wire it names, an output away from it, a bidirectional or tri-state one both ways, a passive one
// has square ends. As in KiCad.
enum class LabelShape { Input, Output, Bidirectional, TriState, Passive };

struct SchLabel {
    std::string net;
    Point at;
    // A global name is the same net on every sheet; a plain one is known on its own sheet only.
    bool global = false;
    // A hierarchical name is the way a signal goes out of its sheet: it is joined to the pin of the same name
    // on the box that stands for the sheet one sheet up. (A plain name with the name of a pin is joined too.)
    bool hierarchical = false;
    LabelShape shape = LabelShape::Bidirectional;
    // The way the name runs from its place: 0 right, 90 up, 180 left, 270 down; -1 chosen by what it sits on.
    int rotation = -1;
    bool operator==(const SchLabel&) const = default;
};

// How a net name is called in files and over MCP: "input", "output", "bidirectional", "tristate",
// "passive"; and back (false for an unknown name).
const char* labelShapeName(LabelShape shape);
bool labelShapeNamed(const std::string& name, LabelShape& shape);

// ---- the sheet and its frame --------------------------------------------------
// A frame is a drawing template: the border of the sheet and the title block
// in its lower right corner. Its measures are millimetres on the paper. Lines
// and texts of the title block are placed from the upper left corner of the
// block, X to the right and Y down.
struct FrameLine {
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    double width = 0.15;
    bool operator==(const FrameLine&) const = default;
};

// A text of the title block. ${TITLE}, ${NUMBER}, ${REV}, ${DATE}, ${AUTHOR},
// ${COMPANY}, ${FILE}, ${PAPER}, ${SHEET} and ${SHEETS} are replaced with what
// the sheet says.
struct FrameText {
    double x = 0, y = 0;  // start of the base line
    std::string text;
    double size = 2.5;
    bool bold = false;
    bool accent = false;  // drawn in the accent colour, for a name or a logo
    bool operator==(const FrameText&) const = default;
};

// A picture in the title block: a logo. It keeps its proportions inside the given box.
struct FrameImage {
    double x = 2, y = 1;              // upper left corner of its box
    double width = 20, height = 8;
    std::string type = "png";         // "png", "jpeg" or "svg"
    std::string data;                 // the file, in base64
    std::string name;                 // of the file it came from, to tell the pictures apart
    bool operator==(const FrameImage&) const = default;
};

struct FrameTemplate {
    std::string name = "ctrlBOARD";
    double margin = 2;   // from the edge of the paper to the outer border
    double gap = 1;      // between the outer and the inner border
    bool zones = false;  // numbers along the top and bottom, letters along the sides
    double zoneSize = 50;
    double blockWidth = 70, blockHeight = 10;
    std::vector<FrameLine> lines;
    std::vector<FrameText> texts;
    std::vector<FrameImage> images;
    bool operator==(const FrameTemplate&) const = default;
};

// The frames that come with the program: "ctrlBOARD" (a title and the name of
// the program), "ctrlBOARD full" (a title block with all fields and zones) and
// "None" (a border only).
std::vector<FrameTemplate> builtinFrames();
FrameTemplate builtinFrame(const std::string& name);

struct PaperSize {
    std::string name;
    double width = 0, height = 0;  // landscape, in mm
};
const std::vector<PaperSize>& paperSizes();

// What is written into the title block, and the paper.
struct SheetInfo {
    std::string title, number, revision, date, author, company;
    // Comments of the title block, as KiCad has them: ${COMMENT1} to ${COMMENT9}.
    std::array<std::string, 9> comments;
    // "auto": the sheet grows with the drawing; "User": a paper of userWidth x userHeight mm (as it lies,
    // wide or tall by those two numbers). Else a name from paperSizes().
    std::string paper = "auto";
    double userWidth = 0, userHeight = 0;
    bool landscape = true;
    Point origin;  // lower left corner of a sheet of a fixed size
    bool operator==(const SheetInfo&) const = default;
};

// The paper named as KiCad names it (USLetter, USLegal, USLedger, A, B, ...) under our name; other names
// as they are.
std::string paperFromKicad(const std::string& name);
// Width and height of the sheet in mm; {0, 0} for "auto" or an unknown paper.
std::pair<double, double> sheetSize(const SheetInfo& sheet);

// A text of the title block with its ${...} replaced. `file` is the name of
// the project; it is also the title when the sheet has none.
std::string frameText(const std::string& text, const SheetInfo& sheet, const std::string& file, int sheetNumber = 1, int sheetCount = 1);

// ---- sheets in sheets ---------------------------------------------------------
// A box on a sheet stands for another sheet drawn on its own page. Its pins
// carry signals in and out: a pin is joined to what touches it on this sheet,
// and to the net name with the same text inside the sheet of the box.
struct SheetPin {
    std::string name;
    Point at;  // on the edge of the box, where a wire connects
    // What the signal does, seen from the sheet: an input goes into it (its sign points into the box), an
    // output comes out of it. As the hierarchical net name inside.
    LabelShape shape = LabelShape::Bidirectional;
    bool operator==(const SheetPin&) const = default;
};

struct SchSheetBox {
    std::string name;  // of the sheet; unique among the boxes of one sheet
    Point position;    // lower left corner
    Coord width = 16 * kSchematicGrid, height = 10 * kSchematicGrid;
    std::vector<SheetPin> pins;
    // The name of another box of the same sheet whose drawing this one repeats: one drawing used more
    // than once. The parts keep references of their own. Empty for a sheet of its own.
    std::string copyOf;
    bool operator==(const SchSheetBox&) const = default;
};

// ---- pictures and tables on a sheet ---------------------------------------------
// A picture on the sheet, no part of the circuit: a logo, a photo, a drawing of a connector. The file is
// kept as it was given (PNG or JPEG bytes), placed by its lower left corner and as big as it is on paper.
struct SchImage {
    Point at;
    Coord width = 0, height = 0;  // the room it takes on the sheet, as it lies (turned or not)
    std::string data;
    int rotation = 0;              // a quarter turn to the left for each 90: 0, 90, 180, 270
    bool operator==(const SchImage&) const = default;
};
// "png", "jpeg" or "" for bytes that are neither; and the size in pixels and the dots per inch the file
// says (0 when it says none). False when the size cannot be read.
std::string imageFormat(const std::string& data);
// A quarter turn to the left about its middle, as KiCad turns pictures.
void turnImage(SchImage& image);
// A quarter turn to the left of a sheet box with its pins, about its middle, all on the grid: the pins go
// round with the edges they are on.
void turnSheetBox(SchSheetBox& box);
bool imagePixels(const std::string& data, int& width, int& height, double& dpi);
// A picture of these bytes as big as the file says (300 dots per inch when it says nothing, as KiCad),
// times `scale`; empty data when the bytes are no picture. `dpi` over 1 counts in place of what the file says.
SchImage makeImage(const std::string& data, Point at, double scale = 1.0, double dpi = 0);

// A table on the sheet: a revision list, a pin table, a list of settings. Placed by its upper left
// corner; each column and each row has its own size. cells[row][column].
struct SchTable {
    Point at;
    std::vector<Coord> columns;
    std::vector<Coord> rows;
    std::vector<std::vector<std::string>> cells;
    Coord textSize = 1'270'000;   // height of the letters
    bool header = true;           // the first row in bold
    int rotation = 0;             // a quarter turn to the left about its middle for each 90, as KiCad turns tables
    // How each cell lines up its text: align[row][column] is 'l', 'c' or 'r'; a cell not given is to the left.
    std::vector<std::string> align;
    // Cells joined into one: from the cell at row, column over so many rows and columns. Its text is that of
    // the first cell; the others are hidden under it.
    struct Merge {
        int row = 0, column = 0, rows = 1, columns = 1;
        bool operator==(const Merge&) const = default;
    };
    std::vector<Merge> merged;
    bool operator==(const SchTable&) const = default;
    char alignOf(int row, int column) const;
    // The join a cell lies in, or nullptr; and whether the cell is hidden under the first cell of one.
    const Merge* mergeAt(int row, int column) const;
    bool hidden(int row, int column) const;
    // Joins the cells from (row, column) over rows x columns into one, taking the place of joins it overlaps;
    // 1 x 1 just undoes the join there. False when it reaches out of the table.
    bool merge(int row, int column, int rows, int columns);
    Coord width() const;
    Coord height() const;
    // The room it takes on the sheet, turned as it is: lower left and upper right corner. `at` stays the upper
    // left corner of the table as it would lie unturned.
    std::pair<Point, Point> room() const;
    void turn() { rotation = (rotation + 90) % 360; }
    // Makes it `r` rows by `c` columns: new cells are empty, new columns 20 mm, new rows 5.08 mm.
    void resize(int r, int c);
};

// Bytes to Base64 and back (files keep pictures so); empty for text that is not Base64.
std::string toBase64(const std::string& bytes);
std::string fromBase64(const std::string& text);

struct Schematic {
    SheetInfo sheet;
    FrameTemplate frame = builtinFrame("ctrlBOARD");
    std::vector<SchSymbol> symbols;
    std::vector<SchWire> wires;
    std::vector<SchLabel> labels;
    std::vector<SchText> texts;
    // Drawings that are no part of the circuit: lines, frames and circles around blocks, tables.
    // In sheet coordinates; a circle has its middle in `a`.
    std::vector<SymbolGraphic> drawings;
    std::vector<SchImage> images;
    std::vector<SchTable> tables;
    // Pins that are left open on purpose: the check does not report them.
    std::vector<Point> noConnects;

    // Sheets drawn inside this one: children[i] is the drawing of boxes[i].
    std::vector<SchSheetBox> boxes;
    std::vector<Schematic> children;

    // Names for sets of signals of a bus: "CTRL" for "EN PG SYNC". A name of a bus that uses one
    // ("CTRL" itself or "PWR{CTRL RST}") stands for those signals. Kept with the sheet they were
    // written on, but they hold for the whole drawing: see busAliases().
    std::map<std::string, std::string> busAliases;

    bool empty() const {
        return symbols.empty() && wires.empty() && labels.empty() && texts.empty() && noConnects.empty() && boxes.empty() && drawings.empty() && images.empty() && tables.empty();
    }
    // A sheet below this one by the indices of its boxes, level by level; nullptr when there is none.
    const Schematic* sheetAt(const std::vector<int>& path) const;
    Schematic* sheetAt(const std::vector<int>& path);
    // Adds a box and the empty sheet that belongs to it, with the frame of this sheet. Returns its index.
    int addSheet(const SchSheetBox& box);
    void removeSheet(int index);
    // Index of the symbol with this reference, or -1.
    int findSymbol(const std::string& reference) const;
    // The next free reference for a prefix: "R" gives "R1", then "R2".
    std::string nextReference(const std::string& prefix) const;
};

// A new part for the schematic from a library symbol: the next free
// reference, and the footprint, value and fields of the symbol. A GND power
// symbol names its net itself; any other power symbol needs a value.
SchSymbol makeSchSymbol(const Schematic& schematic, const SymbolDef& symbol, int unit = 1);
// The usual footprint of a plain resistor, capacitor, coil, diode or LED whose symbol names none (as the symbols of
// KiCad do not): the 0603 chip of its kind, as with the built-in symbols. Empty for every other symbol.
std::string usualFootprint(const SymbolDef& symbol);
// One unit of a symbol of several units: its pins and its drawing, and what all units share.
SymbolDef symbolUnit(const SymbolDef& symbol, int unit);
// The reference as it is written: "U1", or "U1B" for the second unit of a part of several.
std::string referenceText(const SchSymbol& symbol);

// Where a pin of a placed symbol is in the schematic.
Point pinPosition(const SchSymbol& symbol, const SymbolPin& pin);
// A point of the symbol drawing in the schematic.
Point symbolPoint(const SchSymbol& symbol, Point local);

// What the schematic says electrically.
struct SchNet {
    std::string name;
    std::vector<std::pair<std::string, std::string>> pins;  // reference, pin number
    // Where it lies on the drawing, all sheets counted as one (see netsOnSheet() for one sheet): the numbers
    // of its wires, and the places of its pins (of power symbols too) and net names.
    std::vector<int> wires;
    std::vector<Point> places;
};

// A net as it lies on one sheet: which wires, net names and pins (symbol, pin) of that sheet are of it.
struct SchNetOnSheet {
    std::string name;
    std::vector<std::pair<std::string, std::string>> pins;     // on all sheets: reference, pin number
    std::vector<int> wires, labels;
    std::vector<std::pair<int, int>> symbolPins;
};

struct SchProblem {
    // "unconnected_pin", "duplicate_reference", "two_names", "dangling_wire",
    // "loose_label", "no_footprint", "sheet_pin_open", "sheet_pin_unused", "hierarchical_label_unconnected"
    // (a hierarchical net name with no pin of its name on the box of its sheet),
    // and by the types of the pins: "output_conflict" (two outputs on one net),
    // "power_not_driven" (supply pins with nothing that supplies them: no supply output, no power
    //  symbol, and no passive part through which a supply could come),
    // "input_not_driven" (inputs with nothing that drives them),
    // "no_connect_connected" (a pin that must stay open is wired),
    // "bus_member" (a wire enters a named bus without the name of one of its nets),
    // "label_multiple_wires" (a net name where wires cross), "global_label_single" (a global name placed only
    // once), "label_local_global" (a plain name spelled as a global name of another sheet)
    std::string type;
    std::string message;
    Point at;
    std::string sheet = {};  // the sheet it is on: "" for the top one, else names joined with '/'
};

struct SchConnectivity {
    std::vector<SchNet> nets;
    std::vector<SchProblem> problems;
};

// Works out the nets. Pins, wire ends and labels join where they touch: a
// wire end on another wire makes a junction, wires that only cross do not
// join. Labels and power symbols with the same name join everything they
// sit on. A net is named after its label or power symbol, otherwise after
// one of its pins ("Net-(R1-2)").
// Sheets in sheets count as one drawing: a net name is known on its own sheet
// only ("power/EN" seen from outside), power symbols are known everywhere, and
// the pins of a sheet box carry nets between a sheet and the one above it.
SchConnectivity findSchematicNets(const Schematic& schematic);
// Every net of the schematic that has pins, and what of it is on the sheet `path` leads to (maybe nothing).
std::vector<SchNetOnSheet> netsOnSheet(const Schematic& root, const std::vector<int>& path);
// The same from nets already found with findSchematicNets(root), for asking about several sheets.
std::vector<SchNetOnSheet> netsOnSheet(const Schematic& root, const std::vector<int>& path, const SchConnectivity& known);

// Pins whose ends are not on the 1.27 mm grid the wires are drawn on (KiCad's off-grid ERC warning): a wire drawn
// to such a pin stops beside it. "off_grid" problems, with the sheet each is on.
std::vector<SchProblem> offGridPins(const Schematic& schematic);
// Puts what is on the sheet on the 1.27 mm grid, as KiCad's Align Items to Grid: each part so that its first pin
// lands on the grid (the wires on its pins go along), then the ends of wires, net names, notes and marks.
// Returns how many things moved.
int alignToGrid(Schematic& sheet);

// As KiCad's Break Wire: the wire running through the point becomes two wires meeting there (so one half can be
// dragged on its own). False when no wire runs through the point, or it ends there.
bool breakWire(Schematic& sheet, Point at);

// The next name of a row of net names, as KiCad's auto-increment: the last number in the name goes up by one
// ("D7" -> "D8", "A9_N" -> "A10_N"); a name without a number is given back as it is.
std::string nextName(const std::string& name);

// The sheets each global net name is placed on, by their numbers (1 = the top sheet, in the order of
// sheetPaths): KiCad's intersheet references.
std::map<std::string, std::vector<int>> globalNameSheets(const Schematic& root);

// Keeps the sheets that repeat another one the same as it: what is drawn on one is on all of them,
// each with its own references. `edited` is the sheet that was just changed (the boxes to go through
// from the top); the others of its group follow it. Call after every edit of the schematic.
void repeatSheets(Schematic& root, const std::vector<int>& edited = {});
// Gives a box of the sheet another name; the boxes that repeat it follow the new name. False when the
// name is empty or taken.
bool renameSheetBox(Schematic& sheet, int box, const std::string& name);
// Takes a pin off a box of the sheet, and off the boxes that repeat it or that it repeats (their pins
// go together). The wires that ended on it stay. False when the box has no pin of that name.
bool removeSheetPin(Schematic& sheet, int box, const std::string& pin);
// Gives the box a pin for every hierarchical net name inside its sheet that has none yet, as KiCad's
// "import sheet pins" does: inputs and the others on the left edge, outputs on the right, one grid step
// apart on free places, the box grown when it is too small. A pin that is there takes the shape of its
// name inside. The number of pins added; -1 for no such box.
int syncSheetPins(Schematic& sheet, int box);
// The way the sign of a sheet pin points into its box (0 right, 90 up, 180 left, 270 down), and the pin
// drawn as a hierarchical net name: the layout of its sign and its name inside the box.
int sheetPinDirection(const SchSheetBox& box, const SheetPin& pin);
SchLabel sheetPinLabel(const SchSheetBox& box, const SheetPin& pin);

// The nets a bus name stands for: "D[0..7]" gives D0 … D7, "A[3..0]" gives A3 … A0.
// Empty when the name is no bus name.
std::vector<std::string> busMembers(const std::string& name);
// The names for sets of signals of all sheets of the drawing together; the one nearest the top wins.
std::map<std::string, std::string> busAliases(const Schematic& schematic);
// A bus name with the names of sets written out: with CTRL = "EN PG", "CTRL" gives "{EN PG}" and
// "PWR{CTRL RST}" gives "PWR{EN PG RST}". A name that uses none comes back as it is.
std::string writeOutBusAliases(const std::string& name, const std::map<std::string, std::string>& aliases);
// Whether a text can be the name of a set: not empty, no spaces and none of { } [ ].
bool validBusAliasName(const std::string& name);
// Sets the names of sets for the whole drawing: they are kept on the top sheet only.
void setBusAliases(Schematic& schematic, const std::map<std::string, std::string>& aliases);

// Numbers the parts: every reference that ends in "?" gets the next free
// number of its letters. With `all`, every part is numbered anew, sheet by
// sheet, from the top left to the bottom right. Power symbols keep theirs.
// Returns old reference -> new reference for the parts that changed.
std::map<std::string, std::string> annotateSchematic(Schematic& schematic, bool all);

// As KiCad's Annotate dialog.
struct AnnotateOptions {
    bool all = false;        // every part anew, not only those ending in "?"
    int start = 1;           // the first number given
    bool perSheet = false;   // sheet 1 from 101, sheet 2 from 201, ...: start is added to the sheet number × 100
    std::set<const SchSymbol*> only;  // when not empty: only these parts are numbered, the others keep theirs
};
std::map<std::string, std::string> annotateSchematic(Schematic& schematic, const AnnotateOptions& options);

// All sheets as one flat drawing, each moved to a place of its own: every
// part of the design, for lists and for numbering references.
Schematic flattenSchematic(const Schematic& schematic);
// How many sheets the drawing has, itself included.
int countSheets(const Schematic& schematic);
// The sheets in reading order, each as the path sheetAt() takes; the first is {} for the top sheet.
std::vector<std::vector<int>> sheetPaths(const Schematic& schematic);
// The name of a sheet for people: "" for the top one, else the names of the boxes joined with '/'.
std::string sheetPathName(const Schematic& schematic, const std::vector<int>& path);

// Symbols that are always there: R, C, L, D, LED, GND and PWR (a power
// symbol whose value names the net: +3V3, +5V, VBUS).
std::map<std::string, SymbolDef> builtinSymbols();
// The ground symbols (GND: one bar; EARTH: three bars): drawn below their pin, their net named by them.
bool isGroundSymbol(const SymbolDef& symbol);
// The net a new power symbol of this kind is on: "GND", "Earth"; empty for a supply, which is named when placed.
std::string groundNetOf(const SymbolDef& symbol);

// The pads a pin number stands for. KiCad writes one pin for several pads as
// "[1,2,11,36-53]"; any other number stands for itself.
std::vector<std::string> expandPinNumber(const std::string& number);

// A rectangular symbol made from a list of pins, for parts that have no
// drawn symbol. `side` of each pin is "left", "right", "top" or "bottom".
struct BoxPin {
    std::string number;
    std::string name;
    std::string side = "left";
};
SymbolDef makeBoxSymbol(const std::string& name, const std::string& prefix, const std::vector<BoxPin>& pins);

}  // namespace ctrlboard::core
