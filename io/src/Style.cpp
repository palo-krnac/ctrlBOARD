#include "ctrlboard/io/Style.h"

#include <nlohmann/json.hpp>

#include <cctype>

namespace ctrlboard::io {
namespace {

using json = nlohmann::json;

// ctrlBOARD's own look. The schematic takes what draftsmen of KiCad, Eagle, OrCAD and Altium all know - dark
// red bodies on cream, green wires, blue buses - and calms it: one cream for every body, teal names of
// pins and parts, a graphite frame, warm white paper. The board: red copper on the front and blue on the
// back, on a slate board.
DrawingStyle ownStyle() {
    DrawingStyle s;
    s.id = "ctrlboard";
    s.name = "ctrlBOARD";
    s.font = "osifont";
    s.paper = "#fbfbf8";
    s.wire = "#1e7b3a";
    s.junction = "#1e7b3a";
    s.bus = "#1f4fa8";
    s.symbol = "#8b1e1e";
    s.symbolFill = "#fff6d5";
    s.pin = "#8b1e1e";
    s.pinName = "#0f5c63";
    s.pinNumber = "#8a4b1f";
    s.reference = "#0f5c63";
    s.value = "#34566e";
    s.text = "#2b3440";
    s.label = "#0f5c63";       // the flag of a global net name
    s.labelText = "#ffffff";   // its letters
    s.netName = "#0f5c63";     // a plain net name on its wire
    s.hierLabel = "#7a2e8c";   // a hierarchical name, in the colour of the sheets
    s.power = "#b3261e";
    s.frame = "#5a6270";
    s.noConnect = "#1f4fa8";
    s.sheet = "#7a2e8c";
    s.notes = "#2b4c9b";
    s.tintByKind = false;
    s.wireWidth = 0.25;
    s.busWidth = 0.75;
    s.symbolWidth = 0.254;
    s.referenceSize = 1.6;
    s.valueSize = 1.6;
    s.pinNameSize = 1.2;
    s.pinNumberSize = 1.0;
    s.labelSize = 1.6;  // as large as the references: a net name is read as often as they are

    s.canvas = "#12161d";
    s.board = "#202a36";
    s.outline = "#c9d2dc";
    s.front = "#e0403a";
    s.back = "#3b7ae0";
    s.inner[0] = "#9b6bdf", s.inner[1] = "#5fb04c", s.inner[2] = "#e0589b", s.inner[3] = "#d9c23a";
    s.via = "#dfe5ec";
    s.throughPad = "#f0c94a";
    s.airwire = "#ffffff";
    s.boardText = "#f2f4f7";
    return s;
}

// KiCad's own colours, as it comes.
DrawingStyle kicadStyle() {
    DrawingStyle s;
    s.id = "kicad";
    s.name = "KiCad";
    s.font = "KiCad";
    s.paper = "#f5f4ef";
    s.wire = "#008400";
    s.junction = "#008400";
    s.bus = "#000084";
    s.symbol = "#840000";
    s.symbolFill = "#ffffc2";
    s.pin = "#840000";
    s.pinName = "#006464";
    s.pinNumber = "#a90000";
    s.reference = "#006464";
    s.value = "#006464";
    s.text = "#006464";
    s.label = "#ffffff";
    s.labelText = "#840000";
    s.netName = "#000000";
    s.hierLabel = "#725600";
    s.power = "#840000";
    s.frame = "#840000";
    s.noConnect = "#000084";
    s.sheet = "#840084";
    s.notes = "#0000c2";
    s.tintByKind = false;
    s.wireWidth = 0.1524;
    s.busWidth = 0.3048;
    s.symbolWidth = 0.254;
    s.referenceSize = 1.27;
    s.valueSize = 1.27;
    s.pinNameSize = 1.27;
    s.pinNumberSize = 1.27;
    s.labelSize = 1.27;

    s.canvas = "#001023";
    s.board = "#001023";
    s.outline = "#d0d2cd";
    s.front = "#c83434";
    s.back = "#4d7fc4";
    s.inner[0] = "#7fc87f", s.inner[1] = "#ce7d2c", s.inner[2] = "#4fcbcb", s.inner[3] = "#db628b";
    s.via = "#ececec";
    s.throughPad = "#e3b72e";
    s.airwire = "#00f8ff";
    s.boardText = "#f2eda1";
    s.silk = "#f2eda1";
    s.silkBack = "#e8b2a7";
    s.fab = "#afafaf";
    s.courtyard = "#ff26e2";
    s.drawing = "#c2c2c2";
    return s;
}

// The colours of ctrlBOARD before: a blue drawing-office schematic with bodies tinted by kind.
DrawingStyle classicStyle() {
    DrawingStyle s;
    s.id = "classic";
    s.name = "Classic";
    s.font = "osifont";
    s.paper = "#fbfaf5";
    s.wire = "#1a7f37";
    s.symbol = "#8a1c1c";
    s.symbolFill = "#fff8dc";
    s.text = "#222222";
    s.label = "#0b5cad";
    s.pinNumber = "#777777";
    s.canvas = "#10141a";
    s.board = "#16301f";
    s.outline = "#e8d44d";
    s.front = "#d0312d";
    s.back = "#2f6fd6";
    s.inner[0] = "#c2a000", s.inner[1] = "#2e9e4f", s.inner[2] = "#b05cc8", s.inner[3] = "#d97a1e";
    s.via = "#c8c8c8";
    s.throughPad = "#d9a520";
    s.airwire = "#ffffff";
    s.boardText = "#f2f2f2";
    s.pin = "#8a1c1c";
    s.reference = "#222222";
    s.power = "#8a1c1c";
    s.labelText = "#ffffff";
    s.frame = "#8a1c1c";
    s.tintByKind = false;
    return s;
}

// The workshop: the schematic on white paper, dark blue wires and buses, symbols and their pins in a burnt
// orange, black names and values; the board on black - the top copper blue, the bottom orange, the inner
// layers green, violet, pink and yellow, the outline of the board yellow, silkscreen white.
DrawingStyle workshopStyle() {
    DrawingStyle s;
    s.id = "workshop";
    s.name = "Workshop";
    s.font = "osifont";
    s.paper = "#ffffff";
    s.wire = "#1f3c88";
    s.junction = "#1f3c88";
    s.bus = "#1f3c88";
    s.symbol = "#b4500f";
    s.symbolFill = "#ffffff";
    s.pin = "#b4500f";
    s.pinName = "#b4500f";
    s.pinNumber = "#b4500f";
    s.reference = "#000000";
    s.value = "#000000";
    s.text = "#000000";
    s.label = "#b4500f";
    s.labelText = "#ffffff";
    s.netName = "#1f3c88";
    s.hierLabel = "#b4500f";
    s.power = "#b4500f";
    s.frame = "#000000";
    s.noConnect = "#1f3c88";
    s.sheet = "#b4500f";
    s.notes = "#1f3c88";
    s.tintByKind = false;
    s.wireWidth = 0.2;
    s.busWidth = 0.6;
    s.symbolWidth = 0.2;
    s.referenceSize = 1.6;
    s.valueSize = 1.6;
    s.pinNameSize = 1.2;
    s.pinNumberSize = 1.0;
    s.labelSize = 1.6;

    s.canvas = "#000000";
    s.board = "#000000";
    s.outline = "#e3e300";
    s.front = "#2f86e0";
    s.back = "#e8902c";
    s.inner[0] = "#36b04a", s.inner[1] = "#9b5de5", s.inner[2] = "#e0569a", s.inner[3] = "#d9c23a";
    s.via = "#c8c8c8";
    s.throughPad = "#e5b94a";
    s.airwire = "#ffffff";
    s.boardText = "#f0f0f0";
    s.silk = "#ffffff";
    s.silkBack = "#d6d6d6";
    return s;
}

// The other schematic colours of the workshop, with its board on black.
struct SheetColours {
    const char *id, *name, *paper, *wire, *symbol, *fill, *text, *pinText, *label, *labelText, *power, *frame;
};

DrawingStyle workshopWith(const SheetColours& c) {
    DrawingStyle s = workshopStyle();
    s.id = c.id;
    s.name = c.name;
    s.paper = c.paper;
    s.wire = s.junction = s.bus = s.noConnect = s.netName = c.wire;
    s.symbol = s.pin = s.sheet = c.symbol;
    s.symbolFill = c.fill;
    s.pinName = s.pinNumber = c.pinText;
    s.reference = s.value = s.text = s.notes = c.text;
    s.label = s.hierLabel = c.label;
    s.labelText = c.labelText;
    s.power = c.power;
    s.frame = c.frame;
    return s;
}

// Dark: a dark grey sheet as the board around it, green wires, orange parts and names.
DrawingStyle workshopDarkStyle() {
    return workshopWith({"workshop-dark", "Workshop Dark", "#1c1c1c", "#4ec94e", "#f28c1e", "#262626", "#e8e8e8", "#f2b46e", "#f28c1e", "#1c1c1c", "#ff5a4f", "#8a8a8a"});
}

// Blueprint: white wires and light blue parts on dark blue, the names yellow.
DrawingStyle blueprintStyle() {
    return workshopWith({"blueprint", "Blueprint", "#0f2a4a", "#ffffff", "#7fd3ff", "#14365e", "#ffffff", "#bfe7ff", "#ffd166", "#0f2a4a", "#ff8c69", "#7fa6cf"});
}

// Paper: a cream sheet, green wires, dark red parts filled light.
DrawingStyle paperStyle() {
    return workshopWith({"paper", "Paper", "#fbf8f0", "#1b7f3a", "#8a1c1c", "#fff3d6", "#2a2520", "#8a1c1c", "#1b7f3a", "#ffffff", "#c0392b", "#6b6257"});
}

// Graphite: a light grey sheet, blue wires, dark grey parts, orange names.
DrawingStyle graphiteStyle() {
    return workshopWith({"graphite", "Graphite", "#f2f2f2", "#2a6fb0", "#333333", "#ffffff", "#111111", "#555555", "#f28c1e", "#ffffff", "#d0021b", "#888888"});
}

const std::vector<DrawingStyle>& styles() {
    static const std::vector<DrawingStyle> all = {ownStyle(), kicadStyle(), classicStyle(), workshopStyle(), workshopDarkStyle(), blueprintStyle(), paperStyle(), graphiteStyle()};
    return all;
}

bool isColour(const std::string& text) {
    if (text.size() != 7 || text[0] != '#') return false;
    for (std::size_t i = 1; i < 7; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(text[i]))) return false;
    }
    return true;
}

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
    for (const DrawingStyle& style : styles()) ids.push_back(style.id);
    return ids;
}

const DrawingStyle& drawingStyle(const std::string& id) {
    for (const DrawingStyle& style : styles()) {
        if (style.id == id) return style;
    }
    return styles().front();
}

const std::vector<StyleSetting>& styleSettings() {
    using S = DrawingStyle;
    static const std::vector<StyleSetting> all = {
        // Schematic.
        {"paper", &S::paper}, {"frame", &S::frame}, {"wire", &S::wire}, {"junction", &S::junction}, {"bus", &S::bus},
        {"symbol", &S::symbol}, {"symbolFill", &S::symbolFill}, {"pin", &S::pin}, {"pinName", &S::pinName}, {"pinNumber", &S::pinNumber},
        {"reference", &S::reference}, {"value", &S::value}, {"power", &S::power}, {"label", &S::label}, {"labelText", &S::labelText},
        {"netName", &S::netName}, {"hierLabel", &S::hierLabel}, {"noConnect", &S::noConnect}, {"sheet", &S::sheet}, {"text", &S::text}, {"notes", &S::notes},
        {"wireWidth", nullptr, &S::wireWidth}, {"busWidth", nullptr, &S::busWidth}, {"symbolWidth", nullptr, &S::symbolWidth},
        {"pinWidth", nullptr, &S::pinWidth}, {"powerWidth", nullptr, &S::powerWidth}, {"junctionSize", nullptr, &S::junctionSize},
        {"referenceSize", nullptr, &S::referenceSize}, {"valueSize", nullptr, &S::valueSize}, {"pinNameSize", nullptr, &S::pinNameSize},
        {"pinNumberSize", nullptr, &S::pinNumberSize}, {"labelSize", nullptr, &S::labelSize},
        // Board.
        {"canvas", &S::canvas}, {"board", &S::board}, {"outline", &S::outline}, {"front", &S::front}, {"back", &S::back},
        {"inner1", nullptr, nullptr}, {"inner2", nullptr, nullptr}, {"inner3", nullptr, nullptr}, {"inner4", nullptr, nullptr},
        {"via", &S::via}, {"throughPad", &S::throughPad}, {"airwire", &S::airwire}, {"boardText", &S::boardText},
        {"silk", &S::silk}, {"silkBack", &S::silkBack}, {"fab", &S::fab}, {"courtyard", &S::courtyard}, {"drawing", &S::drawing},
    };
    return all;
}

namespace {
// The inner layers are kept in an array: read and written by their number.
std::string* innerOf(DrawingStyle& style, const std::string& key) {
    if (key.size() == 6 && key.rfind("inner", 0) == 0 && key[5] >= '1' && key[5] <= '4') return &style.inner[key[5] - '1'];
    return nullptr;
}
}  // namespace

std::string styleChanges(const DrawingStyle& style, const DrawingStyle& base) {
    json changes = json::object();
    DrawingStyle a = style, b = base;
    for (const StyleSetting& setting : styleSettings()) {
        if (setting.colour) {
            if (a.*setting.colour != b.*setting.colour) changes[setting.key] = a.*setting.colour;
        } else if (setting.number) {
            if (a.*setting.number != b.*setting.number) changes[setting.key] = a.*setting.number;
        } else if (std::string* own = innerOf(a, setting.key); own && *own != *innerOf(b, setting.key)) {
            changes[setting.key] = *own;
        }
    }
    return changes.empty() ? std::string() : changes.dump();
}

DrawingStyle styleWithChanges(const DrawingStyle& base, const std::string& changes) {
    DrawingStyle style = base;
    if (changes.empty()) return style;
    const json read = json::parse(changes, nullptr, false);
    if (!read.is_object()) return style;
    for (const StyleSetting& setting : styleSettings()) {
        if (!read.contains(setting.key)) continue;
        const json& value = read[setting.key];
        if (setting.number) {
            // 0 stands for "as another one" where a style has it so.
            const bool zero = setting.number == &DrawingStyle::pinWidth || setting.number == &DrawingStyle::powerWidth;
            if (value.is_number() && (value.get<double>() > 0 || (zero && value.get<double>() == 0)) && value.get<double>() < 20) style.*setting.number = value.get<double>();
        } else if (value.is_string() && isColour(value.get<std::string>())) {
            if (setting.colour) style.*setting.colour = value.get<std::string>();
            else if (std::string* own = innerOf(style, setting.key)) *own = value.get<std::string>();
        }
    }
    return style;
}

}  // namespace ctrlboard::io
