#pragma once

#include <string>

#include "ctrlboard/core/Board.h"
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
// Puts a sheet of a fixed paper size around the drawing as it is now, on the grid.
void centreSheet(core::Schematic& schematic);
// Whether the drawing lies on its sheet. A sheet that grows with the drawing always fits.
bool drawingFitsSheet(const core::Schematic& schematic);

// `title` is written into the title block of the sheet.
// The picture shows one sheet; the sheets inside it are drawn as boxes.
// `sheetNumber` of `sheetCount` is written where the frame asks for it.
std::string renderSchematicSvg(const core::Schematic& schematic, const DrawingStyle& style = drawingStyle(),
                               const std::string& title = {}, int sheetNumber = 1, int sheetCount = 1);

// Bill of materials as CSV: one row per group of equal parts (same value,
// footprint and part number), with manufacturer, part number, supplier,
// description and a link to the datasheet where the parts carry them. Parts marked "do not place" come last, in
// their own rows, with DNP set.
std::string bomCsv(const core::Board& board);

// Placement file for a pick-and-place machine as CSV: one row per part to
// place, with the centre in millimetres, rotation in degrees and side.
// Parts marked "do not place" and parts without surface-mount pads are left out.
std::string placementCsv(const core::Board& board);

// Placement file in the KiCad .pos text format, which OpenPnP reads
// (File > Import Board > KiCAD .pos). OpenPnP takes the two sides as two
// files, so this writes one side. As in KiCad's own files for OpenPnP, parts
// on the back have their X negated and their rotation as seen from the front.
// Values and footprint names are written without spaces.
std::string placementPos(const core::Board& board, core::Side side);

}  // namespace ctrlboard::io
