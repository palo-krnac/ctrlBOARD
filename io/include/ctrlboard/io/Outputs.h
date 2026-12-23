#pragma once

#include <map>
#include <string>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Pricing.h"
#include "ctrlboard/io/Style.h"

namespace ctrlboard::io {

struct SvgOptions {
    bool airwires = true;    // draw the missing connections
    bool references = true;  // draw the reference of every footprint
    bool graphics = true;    // draw silkscreen, fabrication outlines and courtyards
    double pixelsPerMm = 20;
    DrawingStyle style = drawingStyle();
};

// A picture of the board as SVG text: copper by layer, vias, outline, in the
// colours and the font of the style.
std::string renderSvg(const core::Board& board, const SvgOptions& options = {});

// A picture of the schematic as SVG: symbols with their references, values
// and pin names, wires, junctions and labels.
// The part of the schematic sheet the picture shows, in nanometres: the
// drawing with a margin around it. One unit of the picture is one millimetre.
struct SchematicFrame {
    double minX = 0, minY = 0, maxX = 0, maxY = 0;
};
SchematicFrame schematicFrame(const core::Schematic& schematic);
// Where the title block lies on the sheet, in sheet coordinates (nm); all zero when the frame has none.
SchematicFrame titleBlockArea(const core::Schematic& schematic);
// Whether a point of the sheet is on its frame: in the title block, or on the border between the
// edge of the paper and the inner border (a little more, so that a thin border is easy to hit).
bool onSheetFrame(const core::Schematic& schematic, core::Point point, core::Coord slack = 0);
// Puts a sheet of a fixed paper size around the drawing as it is now, on the grid.
void centreSheet(core::Schematic& schematic);
// Whether the drawing lies on its sheet. A sheet that grows with the drawing always fits.
bool drawingFitsSheet(const core::Schematic& schematic);

// `title` is written into the title block of the sheet.
// The picture shows one sheet; the sheets inside it are drawn as boxes.
// `sheetNumber` of `sheetCount` is written where the frame asks for it.
// `globalSheets` (core::globalNameSheets of the whole schematic), when given, writes after each global net name
// the numbers of the other sheets it is on, as KiCad's intersheet references: "SDA [2,3]".
std::string renderSchematicSvg(const core::Schematic& schematic, const DrawingStyle& style = drawingStyle(),
                               const std::string& title = {}, int sheetNumber = 1, int sheetCount = 1,
                               const std::map<std::string, std::vector<int>>* globalSheets = nullptr);

// Bill of materials as CSV: one row per group of equal parts (same value,
// footprint and part number), with manufacturer, part number, supplier,
// description and a link to the datasheet where the parts carry them. Parts marked "do not place" come last, in
// their own rows, with DNP set.
std::string bomCsv(const core::Board& board);
// The same as an assembler wants it. "jlcpcb": Comment, Designator, Footprint, LCSC Part # - one row
// per group, the designators separated by commas, parts not placed left out; the LCSC number is the
// field lcsc, or supplier_pn when it looks like one (C followed by digits). "pcbway": Designator, Quantity,
// Value, Footprint, Package, MPN, DNP, Mount_Type, as PCBWay's own KiCad plugin writes it (Package and MPN
// from the fields package and mpn; parts not placed in rows of their own with DNP Yes).
std::string bomCsv(const core::Board& board, const std::string& maker);

// What the parts of a board cost for so many boards, from the offers: each line of the bill of materials
// (equal parts, as in bomCsv; parts not placed, fiducials and bare holes left out) bought where it costs least
// in all, quantity discounts and the supplier's minimum and step considered. A line is matched to offers by its
// part number (field mpn), else by the supplier's number (field supplier_pn).
core::BomCost costBom(const core::Board& board, const std::vector<core::Offer>& offers, const core::CostOptions& options = {});
// The costing as CSV: a row per line with the supplier, pieces bought, price of a piece and the line's total,
// then the total and the price of one board.
std::string bomCostCsv(const core::BomCost& cost);

// Offers of any supplier as CSV, to be read with offersFromCsv: Supplier, SKU, MPN, Currency, Stock, Minimum,
// Multiple, URL, Fetched, then quantity and price of each break in pairs (Qty 1, Price 1, Qty 2, Price 2, ...).
std::string offersCsv(const std::vector<core::Offer>& offers);
// Offers from such a table (a spreadsheet made by hand, a supplier's quote). Prices may be written with a
// decimal comma; empty stock is not known. Rows without a part number or without a price are skipped, and
// their numbers (from 2, the header being 1) go to 'skipped' when given.
std::vector<core::Offer> offersFromCsv(const std::string& text, std::vector<int>* skipped = nullptr);
// The offers in an answer of Mouser's search API (SearchResults.Parts: PriceBreaks, Min, Mult,
// AvailabilityInStock ...), each dated 'fetched'. A price written for the reader ("0,09 €", "$1.234,50") is read.
std::vector<core::Offer> offersFromMouser(const std::string& json, const std::string& fetched);
// The offers in an answer of the element14 (Farnell, Newark) product search API by manufacturer part number
// (manufacturerPartNumberSearchReturn.products: sku, prices from/to/cost, stock.level, translatedMinimumOrderQuality),
// priced in 'currency' - the API does not say which currency its store sells in.
std::vector<core::Offer> offersFromFarnell(const std::string& json, const std::string& fetched, const std::string& currency);
// The offers in an answer of TME's products/data (data.elements: symbol, stock_quantity, prices.elements amount/price,
// prices.currency). The TME symbol is the supplier's part number; the part number of the maker is not in the answer.
std::vector<core::Offer> offersFromTme(const std::string& json, const std::string& fetched);
// The offers in an answer of DigiKey's ProductDetails (Product v4): one offer for each packaging of the product
// (ProductVariations: DigiKeyProductNumber, StandardPricing, MinimumOrderQuantity, QuantityAvailableforPackageType),
// in the currency of SearchLocaleUsed, else 'currency'.
std::vector<core::Offer> offersFromDigikey(const std::string& json, const std::string& fetched, const std::string& currency);
// A price as a supplier writes it: currency signs and spaces left out. With both "." and ",", the later one is
// the decimal point ("$1,234.56", "1.234,56 €"); one of them once is the decimal point ("0,09 €"); one of them
// more than once separates thousands. -1 when there is no number.
double readPrice(const std::string& text);

// Placement file for a pick-and-place machine as CSV: one row per part to
// place, with the centre in millimetres, rotation in degrees and side.
// Parts marked "do not place" and parts without surface-mount pads are left out.
std::string placementCsv(const core::Board& board);
// "jlcpcb": Designator, Mid X, Mid Y, Layer (Top/Bottom), Rotation - the CPL file of JLCPCB.
// "pcbway": pos_x, pos_y, rotation, side (top/bottom), designator, mpn, pack, footprint, value, mount_type
// (smt/tht) - as PCBWay's KiCad plugin writes it; through-hole parts too.
std::string placementCsv(const core::Board& board, const std::string& maker);

// A CSV table as an Excel workbook (.xlsx) with one sheet: numbers stay numbers, everything else is text.
std::string xlsxFromCsv(const std::string& csv, const std::string& sheet = "Sheet1");
// The bill of materials as a workbook, and the files of the makers the program knows by name
// (name-bom.xlsx, name-bom-jlcpcb.csv, name-cpl-jlcpcb.csv, name-bom-pcbway.csv, name-pos-pcbway.csv), to be added to the fabrication files.
std::map<std::string, std::string> assemblyExtras(const core::Board& board, const std::string& name);

// Placement file in the KiCad .pos text format, which OpenPnP reads
// (File > Import Board > KiCAD .pos). OpenPnP takes the two sides as two
// files, so this writes one side. As in KiCad's own files for OpenPnP, parts
// on the back have their X negated and their rotation as seen from the front.
// Values and footprint names are written without spaces.
std::string placementPos(const core::Board& board, core::Side side);

// A fiducial: a mark for the cameras of the placement machine, no part. Its reference starts with
// FID, or it has the field "fiducial". It is in no bill of materials and no placement file; the marks
// have a list of their own. Empty when the board has none.
bool isFiducial(const core::Footprint& footprint);
std::string fiducialsCsv(const core::Board& board);

// The rotation a part has in the placement files: its rotation on the board plus the correction in
// its field "placement_rotation" (degrees), for a reel that feeds the part turned against its footprint.
double placementRotation(const core::Footprint& footprint);
// The same with the table of the board (Board::placementRotations) added: a correction for every part of a footprint.
double placementRotation(const core::Board& board, const core::Footprint& footprint);
// The corrections JLCPCB's assembly needs for KiCad's footprints, as rows of Board::placementRotations
// (degrees counter-clockwise added to the part's own turn): SOT-23 -90, SOIC 270, QFN 270 ...
std::map<std::string, double> jlcpcbPlacementRotations();
// The rows of JLCKicadTools' table that also move the part, as rows of Board::placementOffsets.
std::map<std::string, core::Point> jlcpcbPlacementOffsets();
// Where the placement files put a part: its position moved by the row of Board::placementOffsets
// that fits its footprint (the longest fitting key), turned and flipped with the part.
core::Point placementPosition(const core::Board& board, const core::Footprint& footprint);

// The netlist of the board in the IPC-D-356 format, for the electrical test at the factory: every pad
// and every via with its net, its place, its hole and its size. Lengths in 0.001 mm.
std::string ipcD356(const core::Board& board);

// The board for a mechanical CAD program, as DXF (R12, millimetres): the outline and the cut-outs on
// layer Edge.Cuts, every drilled hole as a circle on layer Drill, and what is drawn on the silkscreen,
// fabrication, courtyard and drawing layers - of the footprints and of the board - on layers of those names.
std::string boardDxf(const core::Board& board);

// The files packed into one ZIP archive (stored, not squeezed), ready to send to the factory.
std::string zipArchive(const std::map<std::string, std::string>& files);

// The files of a ZIP archive by their names (with folders, "gerber/board.gtl"), stored or squeezed
// (deflate) as factories and CAD programs write them. Folders, encrypted files and files of other
// methods are left out; a file whose sum does not match is left out too. Throws when it is no ZIP.
std::map<std::string, std::string> readZipArchive(const std::string& archive);

// A raw deflate stream (RFC 1951) unpacked. Throws on a broken stream.
std::string inflateRaw(const std::string& data, std::size_t most = static_cast<std::size_t>(-1));

// The schematic as a SPICE netlist (for ngspice, LTspice and the like). The first letter of a
// reference says what the part is (R, C, L, D, Q, M, V, I ...); the value is written as SPICE reads
// it (4k7 becomes 4.7k, 1M becomes 1Meg). Fields of a part steer it: "spice_model" is written in
// place of the value (a model or a source such as "DC 5"), "spice_pins" gives the order of the pin
// numbers ("3 1 2"), "spice_primitive" the kind of element when the reference does not tell it ("X" for a
// subcircuit, written as XQ1), "spice" = "skip" leaves the part out. A part that is no SPICE element
// (U, J ...) is a subcircuit X when it has a spice_model, else a comment. Ground (GND, 0, VSS)
// is node 0. `extra` is added before .end: models, .tran, .ac.
std::string spiceNetlist(const core::Schematic& schematic, const std::string& title, const std::string& extra = {});

// A value as SPICE reads it: "4k7" -> "4.7k", "1M" -> "1Meg", "100nF" -> "100n", "4R7" -> "4.7".
std::string spiceValue(const std::string& value);

}  // namespace ctrlboard::io
