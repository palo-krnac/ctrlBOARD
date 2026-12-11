#include "ctrlboard/io/Style.h"

namespace ctrlboard::io {
namespace {

const DrawingStyle kStyles[] = {
    // ctrlBOARD's own look: a drawing-office schematic in graphite and blue,
    // red copper on the front and blue on the back, on a slate board.
    {"ctrlboard", "ctrlBOARD", "TGL 31034-1", false,
     "#fbfcfe", "#1f9d55", "#16324f", "#d9e9ff", "#16324f", "#0d8a7a", "#7a8594",
     "#12161d", "#202a36", "#c9d2dc", "#e0403a", "#3b7ae0", {"#9b6bdf", "#5fb04c", "#e0589b", "#d9c23a"},
     "#dfe5ec", "#f0c94a", "#ffffff", "#f2f4f7",
     "#e8872b", "#c2410c", "#d9363e", "#ffffff", "#1c2430", true},
    // The colours many people know from other programs.
    {"classic", "Classic", "TGL 31034-1", false,
     "#fbfaf5", "#1a7f37", "#8a1c1c", "#fff8dc", "#222222", "#0b5cad", "#777777",
     "#10141a", "#16301f", "#e8d44d", "#d0312d", "#2f6fd6", {"#c2a000", "#2e9e4f", "#b05cc8", "#d97a1e"},
     "#c8c8c8", "#d9a520", "#ffffff", "#f2f2f2",
     "#8a1c1c", "#222222", "#8a1c1c", "#ffffff", "#8a1c1c", false},
};

}  // namespace

std::string DrawingStyle::fontFamily() const {
    std::string family;
    for (char c : font) {
        if (c != '\'' && c != '"' && c != '<' && c != '>' && c != '&') {
            family += c;
        }
    }
    return singleFont ? family : "'" + family + "', 'DejaVu Sans', Arial, sans-serif";
}

std::vector<std::string> drawingStyleIds() {
    std::vector<std::string> ids;
    for (const DrawingStyle& style : kStyles) {
        ids.push_back(style.id);
    }
    return ids;
}

const DrawingStyle& drawingStyle(const std::string& id) {
    for (const DrawingStyle& style : kStyles) {
        if (style.id == id) {
            return style;
        }
    }
    return kStyles[0];
}

}  // namespace ctrlboard::io
