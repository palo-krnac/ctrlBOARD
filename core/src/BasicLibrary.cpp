#include "ctrlboard/core/BasicLibrary.h"

#include "ctrlboard/core/BoardShape.h"

#include <set>

#include <cctype>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace ctrlboard::core {
namespace {

const std::map<std::string, std::string> kFields = {
    {"license", "CC0-1.0"},
    {"source", "ctrlBOARD basic library"},
    {"note", "Typical land pattern; check it against the datasheet of the part"},
};

Pad smd(const std::string& name, double x, double y, double w, double h) {
    Pad pad;
    pad.name = name;
    pad.offset = {fromMm(x), fromMm(y)};
    pad.width = fromMm(w);
    pad.height = fromMm(h);
    return pad;
}

Pad hole(const std::string& name, double x, double y, double diameter, double drill, bool square = false) {
    Pad pad;
    pad.name = name;
    pad.type = PadType::ThroughHole;
    pad.shape = square ? PadShape::Rect : PadShape::Circle;
    pad.offset = {fromMm(x), fromMm(y)};
    pad.width = pad.height = fromMm(diameter);
    pad.drill = fromMm(drill);
    return pad;
}

Footprint named(const std::string& name) {
    Footprint footprint;
    footprint.name = name;
    footprint.fields = kFields;
    return footprint;
}

std::string two(int n) {
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "%02d", n);
    return buffer;
}

// Two rows of pads, numbered down the left side and up the right one.
Footprint dualRow(const std::string& name, int pins, double pitch, double rowX, double padLength, double padWidth) {
    Footprint footprint = named(name);
    const int perSide = pins / 2;
    for (int i = 0; i < perSide; ++i) {
        const double y = (perSide - 1) / 2.0 * pitch - i * pitch;
        footprint.pads.push_back(smd(std::to_string(i + 1), -rowX, y, padLength, padWidth));
    }
    for (int i = 0; i < perSide; ++i) {
        const double y = -(perSide - 1) / 2.0 * pitch + i * pitch;
        footprint.pads.push_back(smd(std::to_string(perSide + i + 1), rowX, y, padLength, padWidth));
    }
    return footprint;
}

// The card-edge connectors of the library; others are made when they are asked for.
std::vector<EdgeConnector> edgeConnectors() {
    std::vector<EdgeConnector> all;
    for (int lanes : {1, 4, 8, 16}) all.push_back(pciExpress(lanes));
    for (int positions : {5, 10, 22}) all.push_back(edgeFingers(positions, fromMm(2.54)));
    for (int positions : {10, 25}) all.push_back(edgeFingers(positions, fromMm(1.27)));
    return all;
}

}  // namespace

double ipcCornerRatio(Coord width, Coord height) {
    const double shorter = static_cast<double>(std::min(width, height));
    if (shorter <= 0) return 0.25;
    return std::min(0.25 * shorter, 250'000.0) / shorter;
}

std::vector<Pad> makePads(const PadPattern& pattern) {
    std::vector<Pad> pads;
    const bool through = pattern.type != PadType::Smd;
    int number = pattern.firstNumber;
    // `acrossX`: the lead points along X (pads of a left or right row).
    int place = 0;
    Coord widthNow = pattern.padWidth, lengthNow = pattern.padLength;
    const auto add = [&](double x, double y, bool acrossX) {
        if (std::find(pattern.skip.begin(), pattern.skip.end(), ++place) != pattern.skip.end()) return;
        Pad pad;
        pad.name = std::to_string(number++);
        pad.type = pattern.type;
        pad.offset = {static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))};
        if (through) {
            // Round pads; the first one square, so pin 1 is found on the board.
            pad.shape = pads.empty() ? PadShape::Rect : PadShape::Circle;
            pad.width = pad.height = pattern.padWidth;
            pad.drill = pattern.drill;
        } else {
            pad.width = acrossX ? lengthNow : widthNow;
            pad.height = acrossX ? widthNow : lengthNow;
            if (pattern.roundedCorners && pattern.kind != PadPattern::Kind::Grid) {
                pad.shape = PadShape::RoundRect;
                pad.cornerRatio = ipcCornerRatio(pad.width, pad.height);
            }
        }
        pads.push_back(pad);
    };
    const double pitch = static_cast<double>(pattern.pitch), half = static_cast<double>(pattern.span) / 2;
    if (pattern.kind == PadPattern::Kind::Row) {
        for (int i = 0; i < pattern.pins; ++i) {
            add((i - (pattern.pins - 1) / 2.0) * pitch, 0, false);
        }
    } else if (pattern.kind == PadPattern::Kind::TwoRows) {
        const int second = pattern.secondRow >= 0 ? std::min(pattern.secondRow, pattern.pins) : pattern.pins / 2;
        const int first = pattern.pins - second;
        const double reach = (first - 1) / 2.0 * pitch, reachSecond = (second - 1) / 2.0 * pitch;
        for (int i = 0; i < first; ++i) add(-half, reach - i * pitch, true);
        if (pattern.secondPadWidth > 0) widthNow = pattern.secondPadWidth;
        double centre = half;
        if (pattern.secondPadLength > 0) {
            lengthNow = pattern.secondPadLength;
            centre = half + static_cast<double>(pattern.padLength) / 2 - static_cast<double>(pattern.secondPadLength) / 2;
        }
        for (int i = 0; i < second; ++i) add(centre, -reachSecond + i * pitch, true);
    } else if (pattern.kind == PadPattern::Kind::Grid) {
        const int columns = std::max(1, pattern.columns > 0 ? pattern.columns : static_cast<int>(std::lround(std::sqrt(static_cast<double>(pattern.pins)))));
        const int rows = (pattern.pins + columns - 1) / columns;
        // The letters of the rows, as JEDEC names them: A to Y without I, O, Q, S, X, Z, then AA, AB...
        const std::string letters = "ABCDEFGHJKLMNPRTUVWY";
        const auto rowName = [&](int row) {
            std::string name;
            for (int n = row; n >= 0; n = n / static_cast<int>(letters.size()) - 1) name.insert(name.begin(), letters[static_cast<std::size_t>(n) % letters.size()]);
            return name;
        };
        for (int row = 0; row < rows; ++row) {
            for (int column = 0; column < columns && row * columns + column < pattern.pins; ++column) {
                const std::size_t before = pads.size();
                add((column - (columns - 1) / 2.0) * pitch, ((rows - 1) / 2.0 - row) * pitch, false);
                if (pads.size() == before) continue;  // a place left out
                Pad& ball = pads.back();
                ball.name = rowName(row) + std::to_string(column + 1);
                ball.shape = PadShape::Circle;
                ball.width = ball.height = pattern.padWidth;
            }
        }
    } else {
        const int across = pattern.pinsAcross > 0 ? pattern.pinsAcross : pattern.pins / 4;
        const int side = pattern.pinsAcross > 0 ? (pattern.pins - 2 * across) / 2 : pattern.pins / 4;
        const double reach = (side - 1) / 2.0 * pitch, reachAcross = (across - 1) / 2.0 * pitch;
        const double halfY = pattern.spanY > 0 ? static_cast<double>(pattern.spanY) / 2 : half;
        // The bottom and the top row: pads of their own size, if they have one.
        const Coord lengthY = pattern.padLengthY > 0 ? pattern.padLengthY : pattern.padLength;
        const Coord widthY = pattern.padWidthY > 0 ? pattern.padWidthY : pattern.padWidth;
        const auto addY = [&](double x, double y) {
            const std::size_t before = pads.size();
            add(x, y, false);
            if (pads.size() == before || through) return;
            pads.back().width = widthY;
            pads.back().height = lengthY;
        };
        for (int i = 0; i < side; ++i) add(-half, reach - i * pitch, true);            // left, top to bottom
        for (int i = 0; i < across; ++i) addY(-reachAcross + i * pitch, -halfY);       // bottom, left to right
        for (int i = 0; i < side; ++i) add(half, -reach + i * pitch, true);             // right, bottom to top
        for (int i = 0; i < across; ++i) addY(reachAcross - i * pitch, halfY);         // top, right to left
    }
    return pads;
}

void dressFootprint(Footprint& footprint, Coord bodyWidth, Coord bodyHeight, Coord courtyardMargin, bool firstPinMark) {
    const auto mine = [](const FootprintGraphic& g) {
        return !g.back && (g.layer == DrawLayer::Fabrication || g.layer == DrawLayer::Silkscreen || g.layer == DrawLayer::Courtyard);
    };
    footprint.graphics.erase(std::remove_if(footprint.graphics.begin(), footprint.graphics.end(), mine), footprint.graphics.end());

    const Coord bx = bodyWidth / 2, by = bodyHeight / 2;
    // The box around all pads (they stand at multiples of 90 degrees in a made pattern).
    Coord left = -bx, right = bx, bottom = -by, top = by;
    struct Box { Coord x0, y0, x1, y1; };
    std::vector<Box> pads;
    for (const Pad& pad : footprint.pads) {
        const bool turned = std::abs(std::fmod(std::abs(pad.rotation), 180.0) - 90.0) < 1e-6;
        const Coord w = (turned ? pad.height : pad.width) / 2, h = (turned ? pad.width : pad.height) / 2;
        pads.push_back({pad.offset.x - w, pad.offset.y - h, pad.offset.x + w, pad.offset.y + h});
        left = std::min(left, pad.offset.x - w), right = std::max(right, pad.offset.x + w);
        bottom = std::min(bottom, pad.offset.y - h), top = std::max(top, pad.offset.y + h);
    }
    const auto line = [&](DrawLayer layer, Point a, Point b, Coord width) {
        FootprintGraphic g;
        g.layer = layer;
        g.a = a;
        g.b = b;
        g.width = width;
        footprint.graphics.push_back(g);
    };
    const auto frame = [&](DrawLayer layer, Coord x0, Coord y0, Coord x1, Coord y1, Coord width) {
        line(layer, {x0, y0}, {x1, y0}, width);
        line(layer, {x1, y0}, {x1, y1}, width);
        line(layer, {x1, y1}, {x0, y1}, width);
        line(layer, {x0, y1}, {x0, y0}, width);
    };
    // The body as it is, with the corner of pin 1 cut: the corner on pin 1's side (top left when pin 1 is
    // there, as on most packages; bottom left on a SOT-223 drawn with its pins below).
    const Coord cut = std::min({fromMm(1.0), bodyWidth / 4, bodyHeight / 4});
    const Coord fx = !footprint.pads.empty() && footprint.pads.front().offset.x > 0 ? -1 : 1;  // mirror left-right
    const Coord fy = !footprint.pads.empty() && footprint.pads.front().offset.y < 0 ? -1 : 1;  // mirror up-down
    const auto at = [&](Coord x, Coord y) { return Point{x * fx, y * fy}; };
    line(DrawLayer::Fabrication, at(-bx + cut, by), at(bx, by), fromMm(0.1));
    line(DrawLayer::Fabrication, at(bx, by), at(bx, -by), fromMm(0.1));
    line(DrawLayer::Fabrication, at(bx, -by), at(-bx, -by), fromMm(0.1));
    line(DrawLayer::Fabrication, at(-bx, -by), at(-bx, by - cut), fromMm(0.1));
    line(DrawLayer::Fabrication, at(-bx, by - cut), at(-bx + cut, by), fromMm(0.1));

    // The silkscreen: the edge of the body 0.12 mm out, each side left out where a pad comes within 0.2 mm.
    const Coord pen = fromMm(0.12), out = fromMm(0.12), keep = fromMm(0.2) + pen / 2;
    const Coord sx = bx + out, sy = by + out;
    const auto silk = [&](Point a, Point b) {
        // The free pieces of a level or an upright line between the pads that reach it.
        const bool level = a.y == b.y;
        const Coord from = level ? std::min(a.x, b.x) : std::min(a.y, b.y), to = level ? std::max(a.x, b.x) : std::max(a.y, b.y);
        const Coord at = level ? a.y : a.x;
        std::vector<std::pair<Coord, Coord>> taken;
        for (const Box& pad : pads) {
            const Coord low = level ? pad.y0 : pad.x0, high = level ? pad.y1 : pad.x1;
            if (at < low - keep || at > high + keep) continue;
            taken.push_back({(level ? pad.x0 : pad.y0) - keep, (level ? pad.x1 : pad.y1) + keep});
        }
        std::sort(taken.begin(), taken.end());
        Coord start = from;
        const auto piece = [&](Coord p, Coord q) {
            if (q - p < fromMm(0.3)) return;  // a stub too short to print
            if (level) line(DrawLayer::Silkscreen, {p, at}, {q, at}, pen);
            else line(DrawLayer::Silkscreen, {at, p}, {at, q}, pen);
        };
        for (const auto& [low, high] : taken) {
            if (low > start) piece(start, std::min(low, to));
            start = std::max(start, high);
            if (start >= to) break;
        }
        if (start < to) piece(start, to);
    };
    silk({-sx, sy}, {sx, sy});
    silk({sx, sy}, {sx, -sy});
    silk({sx, -sy}, {-sx, -sy});
    silk({-sx, -sy}, {-sx, sy});
    // Pin 1: a dot outside the body beside the first pad, clear of every pad.
    if (firstPinMark && !footprint.pads.empty()) {
        const Pad& first = footprint.pads.front();
        FootprintGraphic dot;
        dot.kind = FootprintGraphic::Kind::Circle;
        dot.layer = DrawLayer::Silkscreen;
        dot.radius = fromMm(0.15);
        dot.width = fromMm(0.3);
        dot.filled = true;
        const Coord away = fromMm(0.5);
        // Above the first pad when it is on the left or right row, to its left when it is on the top or bottom one.
        const bool sideRow = std::abs(first.offset.x) >= std::abs(first.offset.y) || footprint.pads.size() == 1;
        dot.a = sideRow ? Point{first.offset.x, std::max(top, sy) + away} : Point{std::min(left, -sx) - away, first.offset.y};
        if (sideRow) top = std::max(top, dot.a.y + dot.radius);
        else left = std::min(left, dot.a.x - dot.radius);
        footprint.graphics.push_back(dot);
    }

    // The courtyard: around the body, the pads and the mark, on a grid of 0.05 mm.
    const Coord grid = fromMm(0.05);
    const auto outward = [&](Coord value) { return value >= 0 ? (value + grid - 1) / grid * grid : -((-value + grid - 1) / grid * grid); };
    const Coord cx0 = outward(std::min(left, -sx) - courtyardMargin), cx1 = outward(std::max(right, sx) + courtyardMargin);
    const Coord cy0 = outward(std::min(bottom, -sy) - courtyardMargin), cy1 = outward(std::max(top, sy) + courtyardMargin);
    frame(DrawLayer::Courtyard, cx0, cy0, cx1, cy1, fromMm(0.05));

    // The reference above on the silkscreen, the value below on the fabrication layer.
    const auto text = [&](DrawLayer layer, const char* what, Coord y) {
        FootprintGraphic g;
        g.kind = FootprintGraphic::Kind::Text;
        g.layer = layer;
        g.text = what;
        g.a = {0, y};
        g.size = fromMm(1.0);
        g.width = fromMm(0.15);
        footprint.graphics.push_back(g);
    };
    text(DrawLayer::Silkscreen, "${REFERENCE}", cy1 + fromMm(0.9));
    text(DrawLayer::Fabrication, "${VALUE}", cy0 - fromMm(0.9));
}

Footprint makePackage(const PackageSpec& spec) {
    Footprint footprint;
    footprint.name = spec.name;
    footprint.pads = makePads(spec.pads);
    if (spec.thermalWidth > 0 && spec.thermalHeight > 0) {
        Pad under;
        under.name = std::to_string(spec.pads.firstNumber + static_cast<int>(footprint.pads.size()));
        under.width = spec.thermalWidth;
        under.height = spec.thermalHeight;
        if (spec.pads.roundedCorners) {
            under.shape = PadShape::RoundRect;
            under.cornerRatio = ipcCornerRatio(under.width, under.height);
        }
        footprint.pads.push_back(under);
    }
    dressFootprint(footprint, spec.bodyWidth, spec.bodyHeight, spec.courtyardMargin);
    return footprint;
}

bool makeQfnFootprint(const std::string& name, Footprint& footprint) {
    int pins = 0;
    double a = 0, b = 0, pitch = 0, epA = 0, epB = 0;
    const std::size_t start = name.find("QFN-");
    if (start == std::string::npos ||
        std::sscanf(name.c_str() + start, "QFN-%d-1EP_%lfx%lfmm_P%lfmm_EP%lfx%lfmm", &pins, &a, &b, &pitch, &epA, &epB) != 6 ||
        pins < 4 || pins % 4 != 0 || pitch <= 0 || a <= 0 || b <= 0) {
        return false;
    }
    footprint = named(name);
    const int perSide = pins / 4;
    const double width = pitch <= 0.4 ? 0.2 : pitch <= 0.5 ? 0.25 : 0.3;
    const double span = (perSide - 1) / 2.0 * pitch;
    // Pads reach 0.35 mm beyond the body and stop short of the neighbouring side's pads.
    const auto row = [&](double body) {
        const double inner = std::max(body / 2 - 0.5, span + width / 2 + 0.15);
        const double outer = body / 2 + 0.35;
        return std::pair<double, double>{(inner + outer) / 2, outer - inner};
    };
    const auto [centreA, lengthA] = row(a);
    const auto [centreB, lengthB] = row(b);
    int number = 1;
    for (int i = 0; i < perSide; ++i) {  // left side, top to bottom
        footprint.pads.push_back(smd(std::to_string(number++), -centreA, span - i * pitch, lengthA, width));
    }
    for (int i = 0; i < perSide; ++i) {  // bottom, left to right
        footprint.pads.push_back(smd(std::to_string(number++), -span + i * pitch, -centreB, width, lengthB));
    }
    for (int i = 0; i < perSide; ++i) {  // right side, bottom to top
        footprint.pads.push_back(smd(std::to_string(number++), centreA, -span + i * pitch, lengthA, width));
    }
    for (int i = 0; i < perSide; ++i) {  // top, right to left
        footprint.pads.push_back(smd(std::to_string(number++), span - i * pitch, centreB, width, lengthB));
    }
    footprint.pads.push_back(smd(std::to_string(number), 0, 0, epA, epB));  // thermal pad
    return true;
}

std::map<std::string, Footprint> basicFootprints() {
    std::map<std::string, Footprint> library;
    const auto add = [&](Footprint footprint) { library[footprint.name] = std::move(footprint); };

    // Chip parts: pad width (along the part), pad height, distance of the pad centres from the middle.
    // With the size of the body (EIA), for the outline on the fabrication layer, the silkscreen and the courtyard
    // a KiCad footprint has too: bare pads alone could not be told apart or kept apart on the board.
    struct Chip {
        const char* size;
        double padWidth, padHeight, centre, bodyLength, bodyWidth;
    };
    for (const Chip& chip : {Chip{"0402", 0.55, 0.6, 0.5, 1.0, 0.5}, Chip{"0603", 0.8, 0.9, 0.8, 1.6, 0.8}, Chip{"0805", 1.0, 1.3, 0.95, 2.0, 1.25},
                             Chip{"1206", 1.15, 1.7, 1.475, 3.2, 1.6}, Chip{"1210", 1.15, 2.6, 1.475, 3.2, 2.5}, Chip{"2010", 1.2, 2.6, 2.4, 5.0, 2.5},
                             Chip{"2512", 1.4, 3.3, 3.0, 6.3, 3.2}}) {
        for (const char* kind : {"R", "C", "L", "LED", "D"}) {
            Footprint footprint = named(std::string(kind) + "_" + chip.size);
            footprint.pads = {smd("1", -chip.centre, 0, chip.padWidth, chip.padHeight),
                              smd("2", chip.centre, 0, chip.padWidth, chip.padHeight)};
            const bool polarised = std::string(kind) == "D" || std::string(kind) == "LED";
            dressFootprint(footprint, fromMm(chip.bodyLength), fromMm(chip.bodyWidth), fromMm(0.25), polarised);
            add(footprint);
        }
    }

    Footprint sot23 = named("SOT-23");
    sot23.pads = {smd("1", -1.0, 0.95, 1.3, 0.6), smd("2", -1.0, -0.95, 1.3, 0.6), smd("3", 1.0, 0, 1.3, 0.6)};
    // The packages wear their body (Fab), silkscreen beside the pads and a courtyard, as the chips do.
    dressFootprint(sot23, fromMm(1.3), fromMm(2.9), fromMm(0.25));
    add(sot23);
    Footprint sot235 = named("SOT-23-5");
    sot235.pads = {smd("1", -1.1, 0.95, 1.1, 0.6), smd("2", -1.1, 0, 1.1, 0.6), smd("3", -1.1, -0.95, 1.1, 0.6),
                   smd("4", 1.1, -0.95, 1.1, 0.6), smd("5", 1.1, 0.95, 1.1, 0.6)};
    dressFootprint(sot235, fromMm(1.6), fromMm(2.9), fromMm(0.25));
    add(sot235);
    Footprint sot236 = dualRow("SOT-23-6", 6, 0.95, 1.1, 1.1, 0.6);
    dressFootprint(sot236, fromMm(1.6), fromMm(2.9), fromMm(0.25));
    add(sot236);
    Footprint sot223 = named("SOT-223");
    sot223.pads = {smd("1", -2.3, -3.15, 0.95, 2.15), smd("2", 0, -3.15, 0.95, 2.15), smd("3", 2.3, -3.15, 0.95, 2.15),
                   smd("4", 0, 3.15, 3.25, 2.15)};
    dressFootprint(sot223, fromMm(6.5), fromMm(3.5), fromMm(0.25));
    add(sot223);

    // Body lengths as the JEDEC drawings give them.
    for (const auto& [pins, length] : std::initializer_list<std::pair<int, double>>{{8, 4.9}, {14, 8.65}, {16, 9.9}}) {
        Footprint soic = dualRow("SOIC-" + std::to_string(pins) + "_3.9mm_P1.27mm", pins, 1.27, 2.7, 1.55, 0.6);
        dressFootprint(soic, fromMm(3.9), fromMm(length), fromMm(0.25));
        add(soic);
    }
    for (const auto& [pins, length] : std::initializer_list<std::pair<int, double>>{{8, 3.0}, {14, 5.0}, {16, 5.0}, {20, 6.5}, {24, 7.8}, {28, 9.7}}) {
        Footprint tssop = dualRow("TSSOP-" + std::to_string(pins) + "_4.4mm_P0.65mm", pins, 0.65, 2.85, 1.45, 0.4);
        dressFootprint(tssop, fromMm(4.4), fromMm(length), fromMm(0.25));
        add(tssop);
    }

    for (const char* name : {"QFN-16-1EP_3x3mm_P0.5mm_EP1.7x1.7mm", "QFN-20-1EP_4x4mm_P0.5mm_EP2.6x2.6mm",
                             "QFN-24-1EP_4x4mm_P0.5mm_EP2.8x2.8mm", "WQFN-28-1EP_4x4mm_P0.4mm_EP2.7x2.7mm",
                             "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm", "QFN-32-1EP_5x5mm_P0.5mm_EP3.6x3.6mm",
                             "QFN-40-1EP_5x5mm_P0.4mm_EP3.6x3.6mm", "QFN-48-1EP_6x6mm_P0.4mm_EP4.3x4.3mm",
                             "QFN-48-1EP_6x6mm_P0.4mm_EP4.6x4.6mm", "QFN-48-1EP_7x7mm_P0.5mm_EP5.15x5.15mm",
                             "QFN-56-1EP_7x7mm_P0.4mm_EP5.6x5.6mm", "QFN-64-1EP_9x9mm_P0.5mm_EP7.15x7.15mm"}) {
        Footprint footprint;
        if (makeQfnFootprint(name, footprint)) {
            double a = 0, b = 0;
            int pins = 0;
            std::sscanf(name + std::string(name).find("QFN-"), "QFN-%d-1EP_%lfx%lfmm", &pins, &a, &b);
            dressFootprint(footprint, fromMm(a), fromMm(b), fromMm(0.25));
            add(footprint);
        }
    }

    // Pin headers, 2.54 mm: pin 1 at the origin with a square pad, the others below it.
    for (int pins = 1; pins <= 20; ++pins) {
        Footprint single = named("PinHeader_1x" + two(pins) + "_P2.54mm");
        Footprint dual = named("PinHeader_2x" + two(pins) + "_P2.54mm");
        for (int i = 0; i < pins; ++i) {
            single.pads.push_back(hole(std::to_string(i + 1), 0, -2.54 * i, 1.7, 1.0, i == 0));
            dual.pads.push_back(hole(std::to_string(2 * i + 1), 0, -2.54 * i, 1.7, 1.0, i == 0));
            dual.pads.push_back(hole(std::to_string(2 * i + 2), 2.54, -2.54 * i, 1.7, 1.0));
        }
        // Their body is the plastic strip under the pins, which starts at pin 1 and not around the origin.
        const auto dressed = [pins](Footprint& header, double width, Point middle) {
            for (Pad& pad : header.pads) pad.offset = {pad.offset.x - middle.x, pad.offset.y - middle.y};
            dressFootprint(header, fromMm(width), fromMm(2.54 * pins), fromMm(0.5));
            const auto back = [&](Point& p) { p = {p.x + middle.x, p.y + middle.y}; };
            for (Pad& pad : header.pads) back(pad.offset);
            for (FootprintGraphic& g : header.graphics) {
                back(g.a);
                back(g.b);
                for (Point& corner : g.points) back(corner);
            }
        };
        dressed(single, 2.54, {0, fromMm(-1.27 * (pins - 1))});
        dressed(dual, 5.08, {fromMm(1.27), fromMm(-1.27 * (pins - 1))});
        add(single);
        add(dual);
    }

    for (const ScrewSize& screw : screwSizes()) {
        for (const ScrewHole kind : {ScrewHole::Bare, ScrewHole::Ring, ScrewHole::RingWithVias}) add(screwHole(screw.name, screw.hole, screw.head, kind));
    }
    for (const EdgeConnector& connector : edgeConnectors()) add(edgeFootprint(connector));

    Footprint testPoint = named("TestPoint_Pad_D1.0mm");
    Pad pad = smd("1", 0, 0, 1.0, 1.0);
    pad.shape = PadShape::Circle;
    pad.noPaste = true;  // a probe touches it, nothing is soldered there
    testPoint.pads.push_back(pad);
    add(testPoint);

    // A mark for the cameras of the assembly machine: a bare copper dot 1 mm across in a mask opening of 2 mm, no paste.
    Footprint fiducial = named("Fiducial_1mm_Mask2mm");
    Pad dot = smd("", 0, 0, 1.0, 1.0);
    dot.shape = PadShape::Circle;
    dot.maskExpansion = fromMm(0.5);
    dot.noPaste = true;
    fiducial.pads.push_back(dot);
    add(fiducial);
    return library;
}

std::map<std::string, SymbolDef> basicSymbols() {
    std::map<std::string, SymbolDef> symbols = builtinSymbols();
    const auto add = [&](SymbolDef symbol, const std::string& footprint) {
        symbol.footprint = footprint;
        symbol.fields = kFields;
        symbol.fields.erase("note");
        symbols[symbol.name] = std::move(symbol);
    };
    for (int pins = 1; pins <= 20; ++pins) {
        std::vector<BoxPin> single;
        std::vector<BoxPin> dual;
        for (int i = 0; i < pins; ++i) {
            single.push_back({std::to_string(i + 1), "", "right"});
            dual.push_back({std::to_string(2 * i + 1), "", "left"});
        }
        for (int i = 0; i < pins; ++i) {
            dual.push_back({std::to_string(2 * i + 2), "", "right"});
        }
        add(makeBoxSymbol("Conn_01x" + two(pins), "J", single), "PinHeader_1x" + two(pins) + "_P2.54mm");
        add(makeBoxSymbol("Conn_02x" + two(pins), "J", dual), "PinHeader_2x" + two(pins) + "_P2.54mm");
    }
    for (const EdgeConnector& connector : edgeConnectors()) symbols[connector.name] = edgeSymbol(connector);
    // A screw hole with copper around it, for the net the screw is to touch (the ground, the case).
    add(makeBoxSymbol("MountingHole_Pad", "H", {{"1", "", "right"}}), "MountingHole_3.2mm_M3_Pad");
    add(makeBoxSymbol("TestPoint", "TP", {{"1", "", "right"}}), "TestPoint_Pad_D1.0mm");
    return symbols;
}

// ---- categories ---------------------------------------------------------------

namespace {

std::string upperCase(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

bool startsWith(const std::string& text, const char* start) { return text.rfind(start, 0) == 0; }

std::string ownCategory(const std::map<std::string, std::string>& fields) {
    const auto found = fields.find("category");
    return found == fields.end() ? std::string() : found->second;
}

}  // namespace

std::string symbolCategory(const SymbolDef& symbol) {
    const std::string own = ownCategory(symbol.fields);
    if (!own.empty()) {
        return own;
    }
    if (symbol.power) {
        return "Power symbols";
    }
    const std::string prefix = upperCase(symbol.prefix);
    static const std::pair<const char*, const char*> known[] = {
        {"R", "Resistors"},       {"RV", "Resistors"},     {"RN", "Resistors"},   {"C", "Capacitors"},
        {"L", "Inductors"},       {"FB", "Inductors"},     {"T", "Transformers"}, {"TR", "Transformers"},
        {"D", "Diodes"},          {"LED", "Diodes"},       {"V", "Diodes"},       {"GDT", "Diodes"},
        {"Q", "Transistors"},     {"U", "Integrated circuits"}, {"IC", "Integrated circuits"},
        {"J", "Connectors"},      {"P", "Connectors"},     {"CON", "Connectors"}, {"X", "Connectors"},
        {"SW", "Switches and relays"}, {"S", "Switches and relays"}, {"K", "Switches and relays"}, {"RE", "Switches and relays"},
        {"Y", "Crystals"},        {"F", "Fuses"},          {"BT", "Power"},       {"PS", "Power"},
        {"MODULE", "Modules"},    {"M", "Modules"},        {"ANT", "Antennas"},   {"AE", "Antennas"},
        {"TP", "Test points and marks"}, {"JP", "Test points and marks"}, {"H", "Test points and marks"},
        {"#G", "Test points and marks"}, {"MK", "Test points and marks"}};
    for (const auto& [letters, category] : known) {
        if (prefix == letters) {
            return category;
        }
    }
    return "Other";
}

std::string footprintCategory(const Footprint& footprint) {
    const std::string own = ownCategory(footprint.fields);
    if (!own.empty()) {
        return own;
    }
    const std::string name = upperCase(footprint.name);
    // The first that fits; the longer and rarer starts come before the short ones.
    static const std::pair<const char*, const char*> known[] = {
        {"PINHEADER", "Connectors"}, {"PINSOCKET", "Connectors"}, {"CONN", "Connectors"}, {"USB", "Connectors"},
        {"JST", "Connectors"},       {"HIROSE", "Connectors"},    {"FPC", "Connectors"},  {"RJ", "Connectors"},
        {"SMA", "Connectors"},       {"SMB", "Connectors"},       {"MOLEX", "Connectors"}, {"TERMINAL", "Connectors"},
        {"J_", "Connectors"},        {"ESP", "Modules"},          {"RPI", "Modules"},     {"RASPI", "Modules"},
        {"CM", "Modules"},           {"MODULE", "Modules"},       {"CRYSTAL", "Crystals"}, {"OSC", "Crystals"},
        {"LED", "Diodes"},           {"SOD", "Diodes"},           {"D_", "Diodes"},       {"DIODE", "Diodes"},
        {"FUSE", "Fuses"},           {"TESTPOINT", "Test points and marks"}, {"TP", "Test points and marks"},
        {"MOUNTINGHOLE", "Test points and marks"}, {"LOGO", "Test points and marks"}, {"FIDUCIAL", "Test points and marks"},
        {"SW_", "Switches and relays"}, {"TS", "Switches and relays"}, {"RELAY", "Switches and relays"},
        {"SOT", "Transistor packages"}, {"TSOT", "Transistor packages"}, {"TO-", "Transistor packages"}, {"TO_", "Transistor packages"},
        {"DPAK", "Transistor packages"},
        {"QFN", "IC packages"},      {"VQFN", "IC packages"},     {"WQFN", "IC packages"}, {"UQFN", "IC packages"},
        {"DFN", "IC packages"},      {"WSON", "IC packages"},     {"SOIC", "IC packages"}, {"ESOIC", "IC packages"},
        {"SOP", "IC packages"},      {"SSOP", "IC packages"},     {"TSSOP", "IC packages"}, {"MSOP", "IC packages"},
        {"HSOP", "IC packages"},     {"HTSSOP", "IC packages"},   {"SO-", "IC packages"}, {"SO_", "IC packages"},
        {"QFP", "IC packages"},      {"LQFP", "IC packages"},     {"TQFP", "IC packages"}, {"BGA", "IC packages"},
        {"LGA", "IC packages"},      {"DIP", "IC packages"},      {"TEXAS", "IC packages"}, {"INFINEON", "IC packages"},
        {"CP_", "Capacitors"},       {"C_", "Capacitors"},        {"R_", "Resistors"},    {"L_", "Inductors"},
        {"T_", "Transformers"},      {"WE-", "Inductors"},        {"WE_", "Inductors"}};
    for (const auto& [start, category] : known) {
        if (startsWith(name, start)) {
            return category;
        }
    }
    return "Other";
}

PartFit partFit(const SymbolDef& symbol, const Footprint& footprint) {
    PartFit fit;
    std::set<std::string> pads, stoodFor;
    for (const Pad& pad : footprint.pads) {
        if (pad.type != PadType::Mechanical && !pad.name.empty()) {
            pads.insert(pad.name);
        }
    }
    for (const SymbolPin& pin : symbol.pins) {
        // One pin can stand for several pads: "[1-3,7]".
        for (const std::string& pad : expandPinNumber(pin.number)) {
            if (pads.count(pad)) {
                stoodFor.insert(pad);
            } else {
                fit.pinsWithoutPad.push_back(pad);
            }
        }
    }
    for (const std::string& pad : pads) {
        if (!stoodFor.count(pad)) {
            fit.padsWithoutPin.push_back(pad);
        }
    }
    return fit;
}

}  // namespace ctrlboard::core
