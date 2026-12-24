#pragma once

#include <QStringList>

#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/mcp/Session.h"

class QWidget;

// The windows that show everything known about one thing of the drawing and
// let it be changed: a part of the schematic, a net name, a text, a wire, a
// footprint, a track, a via. What belongs together is on a tab of its own.
// Each returns true when something was changed; the change is one undo step.
// The dialog is named "properties", its tabs "propertyTabs".
class QComboBox;
class QFormLayout;
class QWidget;

class IconChoice;

namespace properties {

enum SymbolTab { General = 0, Fields = 1, Pins = 2, Texts = 3, Preview = 4 };

bool editSymbol(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index, int tab = General);
// `names` are the net names offered: those already in the drawing.
// The fields of a net name: its name, plain, global or hierarchical, its shape and the way it runs. Filled from
// `label`; `read` puts what is chosen back into a label.
struct LabelForm {
    QComboBox* name = nullptr;
    QComboBox* kind = nullptr;
    QComboBox* shape = nullptr;
    ::IconChoice* direction = nullptr;
    void read(ctrlboard::core::SchLabel& label) const;
};
LabelForm labelForm(QFormLayout* form, QWidget* parent, const ctrlboard::core::SchLabel& label, const QStringList& names);
bool editLabel(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index, const QStringList& names);
bool editText(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index);
// `also`: the other wires picked with it; they take the width, the colour and the kind of line.
bool editWire(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index, const std::vector<int>& also = {});
bool editFootprint(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editSheetDrawing(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index);
// A picture on the sheet: its place and width (the height keeps the proportion) and another file for it.
bool editImage(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index);
// A table on the sheet: its cells typed in a grid, the number of rows and columns, the widths, the letters.
bool editTable(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index);
// Reads a PNG or JPEG file for a picture; empty data and a message box when it is none.
ctrlboard::core::SchImage readImageFile(QWidget* parent, const QString& path);
bool editTrack(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editVia(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editKeepout(QWidget* parent, ctrlboard::mcp::Session& session, int index);
// An enclosure around the board: its lid and the openings in its walls.
bool editEnclosure(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editRuleArea(QWidget* parent, ctrlboard::mcp::Session& session, int index);
// Poured copper: its name, net, layer, how it meets the pads, its narrowest copper, its own clearance, its
// priority, loose pieces, hatching, and its outline (the whole board, or corners in a table). `fresh`: a pour
// just made; Cancel takes it away again. Pours again after OK.
bool editZone(QWidget* parent, ctrlboard::mcp::Session& session, int index, bool fresh = false);
// The names for sets of signals of a bus, for the whole schematic: CTRL = EN PG.
bool editBusAliases(QWidget* parent, ctrlboard::mcp::Session& session);

}  // namespace properties
