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
    std::string label;        // the flag a global net name is written on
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
    std::string labelText;    // the letters and the edge of that flag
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

    // More of the schematic, each of its own colour. Empty: as the colour named beside it.
    std::string value;        // values of parts (as text)
    std::string pinName;      // names of pins inside a body (as text)
    std::string junction;     // the dot where wires join (as wire)
    std::string noConnect;    // the cross of a pin left open (as pin)
    std::string sheet;        // boxes of the sheets inside a sheet (as symbol)
    std::string notes;        // texts and drawings on the sheet (as text)
    std::string netName;      // a plain net name, written on its wire (as label)
    std::string hierLabel;    // a hierarchical net name and its sign (as sheet)

    // Lines and letters of the schematic, in millimetres.
    double wireWidth = 0.3;
    double busWidth = 0.9;
    double symbolWidth = 0.254;   // outlines of the bodies
    double pinWidth = 0;          // lines of the pins; 0 = as the outlines
    double powerWidth = 0;        // power symbols; 0 = as the wires, so that both are one line
    double junctionSize = 1.1;    // across the dot where wires join
    double referenceSize = 1.8;
    double valueSize = 1.8;       // as large as the references
    double pinNameSize = 1.2;
    double pinNumberSize = 1.0;
    double labelSize = 1.8;

    // The colour, or the one it falls back on when it is not set.
    static const std::string& orElse(const std::string& own, const std::string& otherwise) { return own.empty() ? otherwise : own; }

    const std::string& layer(int layer, int layers) const {
        return layer == 0 ? front : layer == layers - 1 ? back : inner[(layer - 1) % 4];
    }
    // The font as a CSS font-family list, with fallbacks.
    std::string fontFamily() const;
};

// "ctrlboard" (the default), "kicad" (KiCad's own colours) and "classic".
std::vector<std::string> drawingStyleIds();
// The style with this id; an unknown id gives the default one.
const DrawingStyle& drawingStyle(const std::string& id = "ctrlboard");

// Every setting of a style one may change, by its key in a file: a colour ("#rrggbb") or a number.
struct StyleSetting {
    const char* key;
    std::string DrawingStyle::*colour = nullptr;
    double DrawingStyle::*number = nullptr;
};
const std::vector<StyleSetting>& styleSettings();
// What differs from the base style, as JSON ({"wire": "#00aa00", "wireWidth": 0.25}); and a style made of a base
// with such changes. Keys it does not know and values that are not colours or numbers are left out.
std::string styleChanges(const DrawingStyle& style, const DrawingStyle& base);
DrawingStyle styleWithChanges(const DrawingStyle& base, const std::string& changes);

}  // namespace ctrlboard::io
