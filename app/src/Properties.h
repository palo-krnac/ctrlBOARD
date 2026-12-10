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
namespace properties {

enum SymbolTab { General = 0, Fields = 1, Pins = 2, Texts = 3, Preview = 4 };

bool editSymbol(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index, int tab = General);
// `names` are the net names offered: those already in the drawing.
bool editLabel(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index, const QStringList& names);
bool editText(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index);
bool editWire(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index);
bool editFootprint(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editSheetDrawing(QWidget* parent, ctrlboard::mcp::Session& session, ctrlboard::core::Schematic& sheet, int index);
bool editTrack(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editVia(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editKeepout(QWidget* parent, ctrlboard::mcp::Session& session, int index);
// An enclosure around the board: its lid and the openings in its walls.
bool editEnclosure(QWidget* parent, ctrlboard::mcp::Session& session, int index);
bool editRuleArea(QWidget* parent, ctrlboard::mcp::Session& session, int index);
// The names for sets of signals of a bus, for the whole schematic: CTRL = EN PG.
bool editBusAliases(QWidget* parent, ctrlboard::mcp::Session& session);

}  // namespace properties
