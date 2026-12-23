#pragma once

#include <vector>

#include <QString>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/mcp/Session.h"

class BoardView;
class QWidget;

// The windows for the shape of the board and what belongs to its edge: its exact size, cutouts, screw holes,
// connectors on the edge, parts moved against the edge. Each change is one undo step.
namespace shapes {

// Kinds of the shape combo: 0 rectangle, 1 circle, 2 own corners. `cutout` = -1: the outline of the board.
bool editShape(QWidget* parent, ctrlboard::mcp::Session& session, int cutout = -1, QString* note = nullptr);

// Holes for screws. Those that are to come to the mouse are in `atMouse`: they are on the board already.
bool addScrewHoles(QWidget* parent, ctrlboard::mcp::Session& session, std::vector<int>& atMouse);

// Gold fingers on a tab of the board: PCI Express x1 to x16 or of any measures. Returns its reference, empty when cancelled.
QString addEdgeConnector(QWidget* parent, ctrlboard::mcp::Session& session);

// The parts of the selection against the nearest edge, as far over it as asked. The number of parts moved, -1 when cancelled.
int moveToEdge(QWidget* parent, ctrlboard::mcp::Session& session, const std::vector<int>& footprints);

// The exact size of what is being drawn; `typed` is the digit that asked for it. True: the point was set.
bool askSize(QWidget* parent, BoardView& view, const QString& typed);

// What the core says about an edge connector, in the language of the window.
QString inWords(const std::string& trouble);

}  // namespace shapes
