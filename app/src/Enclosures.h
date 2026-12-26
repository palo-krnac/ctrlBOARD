#pragma once

#include <QString>
#include <functional>
#include <string>
#include <vector>

#include "ctrleda/mcp/Session.h"

class QWidget;

// The windows for the box a board goes into: choosing one of the enclosures of the libraries or the sizes of an own
// one, and the boards that share it.
namespace enclosures {

struct Choice {
    bool own = false;           // by its sizes, else a footprint of the library
    std::string footprint;
    int place = 0;              // where in it the board goes
    double gap = 0.5, wall = 2, height = 25, standoff = 3;   // mm, of an own one
    bool lid = false;
    bool morePacks = false;     // given up to fetch more enclosures from the net
};
// False when it was given up. `outline`: the board has a shape, so an own enclosure can be made to fit it.
bool choose(QWidget* parent, const ctrleda::mcp::Session& session, bool outline, Choice& choice);

// Saves the enclosure `footprint` of the open board to the user's own library with connectors of the board as its
// fittings, chosen in a window; `selected` are ticked. False when it was given up.
bool keep(QWidget* parent, ctrleda::mcp::Session& session, int footprint, const std::vector<int>& selected);

// Tells which connectors of an enclosure no library has.
QString missingFittings(const ctrleda::core::FittingsReport& report);

// The boards of the enclosure `footprint` of the open board: where this one is, which files are at the other places.
// `path`: the file of the open board. `open` opens another of them.
void editBoards(QWidget* parent, ctrleda::mcp::Session& session, int footprint, const QString& path, const std::function<void(const QString&)>& open);

// "86 x 102 mm" and "standing, 11 mm up" of a place.
QString sizeOf(const ctrleda::core::EnclosurePlace& place);
QString whereIs(const ctrleda::core::EnclosurePlace& place);

}  // namespace enclosures
