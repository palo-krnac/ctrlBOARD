#pragma once

#include <string>
#include <vector>

namespace ctrlboard::io {

// The colours and the lettering of the drawings: the schematic and the
// board, in the window and in the pictures. Colours are "#rrggbb".
struct DrawingStyle {
    std::string id;
    std::string name;

    // Lettering of the drawings. When the font is not installed, the next
    // one a system has is used.
    std::string font = "osifont";   // ISO 3098 technical lettering, built into the program
    // Write only the font itself into pictures, without fallbacks. For
    // renderers that do not understand a list of fonts.
    bool singleFont = false;

    // Schematic.
    std::string paper;
    std::string wire;
    std::string symbol;       // outlines of symbols and their pins
    std::string symbolFill;   // inside of a symbol body
    std::string text;         // references and values
    std::string label;        // net names
    std::string pinNumber;

    // Board.
    std::string canvas;       // around the board
    std::string board;        // the board itself
    std::string outline;
    std::string front;        // front copper
    std::string back;         // back copper
    std::string inner[4];     // inner copper layers, in turn
    std::string via;
    std::string throughPad;
    std::string airwire;
    std::string boardText;

    // More of the schematic.
    std::string pin;          // pin lines and the dots where wires join them
    std::string reference;    // R1, U3
    std::string power;        // power symbols and the names of their nets
    std::string labelText;    // text on the flag of a net name
    std::string frame;        // border of the sheet and its title block
    // Bodies are tinted by the kind of part (passives, chips, connectors,
    // diodes, transistors), so a sheet reads at a glance.
    bool tintByKind = false;
    std::string bus = "#0a6cf0";  // a group of wires drawn as one thick line

    // Drawing layers of the board.
    std::string silk = "#eef1f5";        // silkscreen on the front
    std::string silkBack = "#8e9bb0";    // silkscreen on the back
    std::string fab = "#7d8794";         // fabrication outline of the parts
    std::string courtyard = "#d946a8";   // the room a part needs
    std::string drawing = "#9aa5b3";     // user drawings and comments

    const std::string& layer(int layer, int layers) const {
        return layer == 0 ? front : layer == layers - 1 ? back : inner[(layer - 1) % 4];
    }
    // The font as a CSS font-family list, with fallbacks.
    std::string fontFamily() const;
};

// "ctrlboard" (the default) and "classic" (red and blue copper, green wires).
std::vector<std::string> drawingStyleIds();
// The style with this id; an unknown id gives the default one.
const DrawingStyle& drawingStyle(const std::string& id = "ctrlboard");

}  // namespace ctrlboard::io
