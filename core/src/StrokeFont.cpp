#include "ctrlboard/core/StrokeFont.h"

#include <cmath>
#include <cstdint>
#include <map>

namespace ctrlboard::core {
namespace {

// A glyph is drawn on a grid: x 0..4, y 0..8 with the base line at 2 and the
// top of a capital at 8 (small letters reach 6, tails go down to 0). Each
// stroke is a run of points written as pairs of digits, x then y; strokes are
// parted by spaces. A point written twice is a dot.
const std::map<char32_t, const char*>& glyphs() {
    static const std::map<char32_t, const char*> table = {
        {U' ', ""},
        {U'A', "022842 1434"},
        {U'B', "02083847463505 3544433202"},
        {U'C', "4738180703123243"},
        {U'D', "02082846442202"},
        {U'E', "48080242 0535"},
        {U'F', "480802 0535"},
        {U'G', "47381807031232434525"},
        {U'H', "0208 4248 0545"},
        {U'I', "1232 1838 2228"},
        {U'J', "0312223338"},
        {U'K', "0208 480542"},
        {U'L', "080242"},
        {U'M', "0208254842"},
        {U'N', "02084248"},
        {U'O', "120307183847433212"},
        {U'P', "02083847463505"},
        {U'Q', "120307183847433212 2442"},
        {U'R', "02083847463505 2542"},
        {U'S', "473818070615354443321203"},
        {U'T', "0848 2228"},
        {U'U', "080312324348"},
        {U'V', "082248"},
        {U'W', "0812253248"},
        {U'X', "0248 0842"},
        {U'Y', "082548 2522"},
        {U'Z', "08480242"},
        {U'0', "120307183847433212 1337"},
        {U'1', "162822 1232"},
        {U'2', "07183847460242"},
        {U'3', "07183847463525 354443321203"},
        {U'4', "380444 3238"},
        {U'5', "480805354443321203"},
        {U'6', "473818070312324344351504"},
        {U'7', "084822"},
        {U'8', "180706153544433212030415 3546473818"},
        {U'9', "031232434738180706153546"},
        {U'a', "16364542 441403123243"},
        {U'b', "0802 0516364543321203"},
        {U'c', "4536160503123243"},
        {U'd', "4842 4536160503123243"},
        {U'e', "04444536160503123243"},
        {U'f', "12172838 0535"},
        {U'g', "4536160503123243 4641301001"},
        {U'h', "0802 0516364542"},
        {U'i', "2226 2828"},
        {U'j', "26211000 2828"},
        {U'k', "0802 460442"},
        {U'l', "282332"},
        {U'm', "0206 05162522 25364542"},
        {U'n', "0206 0516364542"},
        {U'o', "120305163645433212"},
        {U'p', "0600 0516364543321203"},
        {U'q', "4640 4536160503123243"},
        {U'r', "0206 051636"},
        {U's', "45361605143443321203"},
        {U't', "18132232 0636"},
        {U'u', "0603123243 4642"},
        {U'v', "062246"},
        {U'w', "0612243246"},
        {U'x', "0246 0642"},
        {U'y', "0623 4610"},
        {U'z', "06460242"},
        {U'.', "2222"},
        {U',', "2211"},
        {U':', "2222 2525"},
        {U';', "2211 2525"},
        {U'-', "0545"},
        {U'+', "0545 2327"},
        {U'_', "0242"},
        {U'/', "0248"},
        {U'\\', "0842"},
        {U'(', "38262432"},
        {U')', "18262412"},
        {U'[', "38181232"},
        {U']', "18383212"},
        {U'{', "38262432"},
        {U'}', "18262412"},
        {U'=', "0444 0646"},
        {U'*', "1337 1733 0545"},
        {U'#', "1218 3238 0444 0646"},
        {U'%', "0248 1717 3333"},
        {U'!', "2824 2222"},
        {U'?', "07183847462524 2222"},
        {U'\'', "2826"},
        {U'"', "1816 3836"},
        {U'<', "460442"},
        {U'>', "064402"},
        {U'&', "4207182703122244"},
        {U'@', "120307183847433212 2535"},
        {U'$', "473818070615354443321203 2128"},
        {U'^', "162836"},
        {U'~', "04153445"},
        {U'|', "2128"},
        {U'`', "1827"},
        {U'°', "1728372617"},                        // degree
        {U'µ', "0603123243 4642 0300"},              // micro
        {U'Ω', "021214050718384745343242"},          // ohm
        {U'Ω', "021214050718384745343242"},
        {U'±', "0646 2548 0343"},                    // plus-minus
        {U'×', "0246 0642"},                         // times
        {U'Ø', "120307183847433212 0248"},
    };
    return table;
}

// Accented letters: the letter they are made of and the mark above it.
struct Accented {
    char32_t base;
    char mark;  // ' acute, v caron, : diaeresis, ^ circumflex, o ring
};

const std::map<char32_t, Accented>& accented() {
    static const std::map<char32_t, Accented> table = {
        {0xC1, {'A', '\''}}, {0xC9, {'E', '\''}}, {0xCD, {'I', '\''}}, {0xD3, {'O', '\''}}, {0xDA, {'U', '\''}}, {0xDD, {'Y', '\''}},
        {0xE1, {'a', '\''}}, {0xE9, {'e', '\''}}, {0xED, {'i', '\''}}, {0xF3, {'o', '\''}}, {0xFA, {'u', '\''}}, {0xFD, {'y', '\''}},
        {0xC4, {'A', ':'}},  {0xE4, {'a', ':'}},  {0xD6, {'O', ':'}},  {0xF6, {'o', ':'}},  {0xDC, {'U', ':'}},  {0xFC, {'u', ':'}},
        {0xD4, {'O', '^'}},  {0xF4, {'o', '^'}},  {0x10C, {'C', 'v'}}, {0x10D, {'c', 'v'}}, {0x10E, {'D', 'v'}}, {0x10F, {'d', 'v'}},
        {0x11A, {'E', 'v'}}, {0x11B, {'e', 'v'}}, {0x139, {'L', '\''}}, {0x13A, {'l', '\''}}, {0x13D, {'L', 'v'}}, {0x13E, {'l', 'v'}},
        {0x147, {'N', 'v'}}, {0x148, {'n', 'v'}}, {0x154, {'R', '\''}}, {0x155, {'r', '\''}}, {0x158, {'R', 'v'}}, {0x159, {'r', 'v'}},
        {0x160, {'S', 'v'}}, {0x161, {'s', 'v'}}, {0x164, {'T', 'v'}}, {0x165, {'t', 'v'}}, {0x16E, {'U', 'o'}}, {0x16F, {'u', 'o'}},
        {0x17D, {'Z', 'v'}}, {0x17E, {'z', 'v'}},
    };
    return table;
}

// The marks, drawn above a small letter; above a capital or a tall letter they go up by `lift`.
const char* markStrokes(char mark) {
    switch (mark) {
        case '\'': return "1738";
        case 'v': return "182738";
        case ':': return "1818 3838";
        case '^': return "172837";
        default: return "1728372617";
    }
}

std::vector<char32_t> decode(const std::string& text) {
    std::vector<char32_t> letters;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        const int extra = lead < 0x80 ? 0 : (lead >> 5) == 0x6 ? 1 : (lead >> 4) == 0xE ? 2 : (lead >> 3) == 0x1E ? 3 : 0;
        char32_t letter = extra == 0 ? lead : lead & (0x3F >> extra);
        ++i;
        for (int k = 0; k < extra && i < text.size(); ++k, ++i) {
            letter = (letter << 6) | (static_cast<unsigned char>(text[i]) & 0x3F);
        }
        letters.push_back(letter);
    }
    return letters;
}

struct Segment {
    double x1, y1, x2, y2;  // on the grid; y from the base line
};

void strokesOf(const char* glyph, double x, double lift, std::vector<Segment>& out) {
    for (const char* p = glyph; *p;) {
        if (*p == ' ') {
            ++p;
            continue;
        }
        double px = 0, py = 0;
        bool first = true;
        while (*p && *p != ' ' && p[1]) {
            const double gx = x + (p[0] - '0'), gy = (p[1] - '0') - 2 + lift;
            if (!first) {
                out.push_back({px, py, gx, gy});
            }
            px = gx;
            py = gy;
            first = false;
            p += 2;
        }
        if (*p && *p != ' ') {
            ++p;  // a lone digit at the end of a damaged glyph
        }
    }
}

constexpr double kAdvance = 6;  // grid units from one letter to the next
constexpr double kCap = 6;      // grid units from the base line to the top of a capital

std::vector<Segment> layout(const std::string& text, double& width) {
    std::vector<Segment> segments;
    double x = 0;
    for (char32_t letter : decode(text)) {
        const auto plain = glyphs().find(letter);
        if (plain != glyphs().end()) {
            strokesOf(plain->second, x, 0, segments);
        } else if (const auto marked = accented().find(letter); marked != accented().end()) {
            const char32_t base = marked->second.base;
            strokesOf(glyphs().at(base), x, 0, segments);
            // Above capitals and the tall small letters the mark sits higher.
            const bool tall = (base >= U'A' && base <= U'Z') || base == U'd' || base == U'l' || base == U't';
            strokesOf(markStrokes(marked->second.mark), x, tall ? 2.4 : 0, segments);
        } else {
            strokesOf("0208484202", x, 0, segments);  // a letter the lettering does not have
        }
        x += kAdvance;
    }
    width = x > 0 ? x - (kAdvance - 4) : 0;
    return segments;
}

}  // namespace

Coord textWidth(const std::string& text, Coord height) {
    const std::size_t line = text.find('\n');
    if (line != std::string::npos) {
        return std::max(textWidth(text.substr(0, line), height), textWidth(text.substr(line + 1), height));  // the longest line
    }
    double width = 0;
    layout(text, width);
    return static_cast<Coord>(std::llround(width * static_cast<double>(height) / kCap));
}

std::vector<std::pair<Point, Point>> textStrokes(const std::string& text, Point centre, Coord height, double rotation, bool mirrored) {
    // Several lines: each centred, one under the other, the block as a whole around the middle.
    if (text.find('\n') != std::string::npos) {
        std::vector<std::string> lines(1);
        for (char c : text) {
            if (c == '\n') lines.emplace_back();
            else lines.back() += c;
        }
        const double pitch = 1.6 * static_cast<double>(height), turn = rotation * 3.14159265358979323846 / 180.0;
        std::vector<std::pair<Point, Point>> all;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const double up = ((static_cast<double>(lines.size()) - 1) / 2 - static_cast<double>(i)) * pitch;
            const Point middle{centre.x + static_cast<Coord>(std::llround(-up * std::sin(turn))), centre.y + static_cast<Coord>(std::llround(up * std::cos(turn)))};
            const std::vector<std::pair<Point, Point>> one = textStrokes(lines[i], middle, height, rotation, mirrored);
            all.insert(all.end(), one.begin(), one.end());
        }
        return all;
    }
    double width = 0;
    const std::vector<Segment> segments = layout(text, width);
    const double scale = static_cast<double>(height) / kCap;
    const double angle = rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle), s = std::sin(angle);
    const auto place = [&](double gx, double gy) {
        // Centred: half the width left of the middle, half the height of a capital below it.
        double x = (gx - width / 2) * scale, y = (gy - kCap / 2) * scale;
        if (mirrored) {
            x = -x;
        }
        return Point{centre.x + static_cast<Coord>(std::llround(x * c - y * s)), centre.y + static_cast<Coord>(std::llround(x * s + y * c))};
    };
    std::vector<std::pair<Point, Point>> strokes;
    strokes.reserve(segments.size());
    for (const Segment& segment : segments) {
        strokes.emplace_back(place(segment.x1, segment.y1), place(segment.x2, segment.y2));
    }
    return strokes;
}

}  // namespace ctrlboard::core
