#pragma once

#include <vector>

#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::core {

// Editing a drawn schematic by hand: what happens to the wires when things
// are moved, and keeping the wires tidy.

// Wires of no length and wires drawn twice go; wires that continue each
// other in a line, or lie over each other, become one. The nets stay as
// they were. Returns true when anything changed.
bool tidyWires(Schematic& schematic);

// The wires after a part of the drawing was moved by `delta`.
//   whole[i]  wire i is moved as it is.
//   anchors   points that moved (pins of the moved parts): a wire end on one
//             of them, or on a wire moved whole, goes along.
//   fixed     points that stay and hold what is on them (pins of the parts
//             that were not moved, net names).
// A wire with one end moved keeps running level or upright: its other end
// slides along the wire it meets there, or a step is put into its middle.
// A wire moved whole away from a fixed point stays joined to it.
// The first wires of the result are the wires given, in order; new ones follow.
std::vector<SchWire> stretchWires(const std::vector<SchWire>& wires, const std::vector<char>& whole, const std::vector<Point>& anchors,
                                  const std::vector<Point>& fixed, Point delta);

// Where the reference and the value of a part are written: the start of the
// base line, or its middle for a power symbol.
struct SymbolTexts {
    Point reference, value;
    bool hasReference = true;  // power symbols show their value only
    bool centred = false;
    bool box = false;          // drawn as a box with pin names
};
SymbolTexts symbolTexts(const SchSymbol& symbol);

// The way the flag of a net name points from its place: 0 right, 90 up, 180 left, 270 down.
// On the end of a pin it points away from the part.
int labelDirection(const Schematic& schematic, const SchLabel& label);

}  // namespace ctrlboard::core
