#include "ctrlboard/io/GerberView.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace ctrlboard::io {

using namespace ctrlboard::core;

namespace {

struct Aperture {
    GerberImage::Flash::Kind kind = GerberImage::Flash::Kind::Circle;
    double width = 0, height = 0;  // in the units of the file
    bool known = true;
    // An aperture made by a macro, or a polygon: filled outlines around its middle, in the units of the
    // file; `second` false for one that takes away what the outlines before it drew.
    std::vector<std::pair<std::vector<Vec2>, bool>> outlines;
};

const double kPi = 3.14159265358979323846;

// An arithmetic expression of an aperture macro: numbers, $n, + - x / and brackets.
class MacroExpression {
public:
    MacroExpression(const std::string& text, const std::map<int, double>& variables) : m_text(text), m_variables(variables) {}
    double value() {
        const double result = sum();
        return result;
    }
    bool fine() const { return m_fine; }

private:
    const std::string& m_text;
    const std::map<int, double>& m_variables;
    std::size_t m_at = 0;
    bool m_fine = true;
    char peek() {
        while (m_at < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_at]))) ++m_at;
        return m_at < m_text.size() ? m_text[m_at] : '\0';
    }
    double sum() {
        double left = product();
        for (char c = peek(); c == '+' || c == '-'; c = peek()) {
            ++m_at;
            const double right = product();
            left = c == '+' ? left + right : left - right;
        }
        return left;
    }
    double product() {
        double left = factor();
        for (char c = peek(); c == 'x' || c == 'X' || c == '/'; c = peek()) {
            ++m_at;
            const double right = factor();
            left = c == '/' ? (right != 0 ? left / right : 0) : left * right;
        }
        return left;
    }
    double factor() {
        const char c = peek();
        if (c == '-') {
            ++m_at;
            return -factor();
        }
        if (c == '+') {
            ++m_at;
            return factor();
        }
        if (c == '(') {
            ++m_at;
            const double inner = sum();
            if (peek() == ')') ++m_at;
            else m_fine = false;
            return inner;
        }
        if (c == '$') {
            ++m_at;
            char* rest = nullptr;
            const long number = std::strtol(m_text.c_str() + m_at, &rest, 10);
            m_at = static_cast<std::size_t>(rest - m_text.c_str());
            const auto found = m_variables.find(static_cast<int>(number));
            return found == m_variables.end() ? 0 : found->second;  // one not given counts as nothing
        }
        char* rest = nullptr;
        const double number = std::strtod(m_text.c_str() + m_at, &rest);
        if (rest == m_text.c_str() + m_at) {
            m_fine = false;
            ++m_at;
            return 0;
        }
        m_at = static_cast<std::size_t>(rest - m_text.c_str());
        return number;
    }
};

std::vector<Vec2> turned(std::vector<Vec2> corners, double degrees) {
    const double angle = degrees * kPi / 180, c = std::cos(angle), sn = std::sin(angle);
    for (Vec2& p : corners) p = {p.x * c - p.y * sn, p.x * sn + p.y * c};
    return corners;
}

std::vector<Vec2> circleOf(double cx, double cy, double radius, double fromDegrees = 0, double toDegrees = 360) {
    std::vector<Vec2> corners;
    const int steps = std::max(4, static_cast<int>(std::ceil(std::abs(toDegrees - fromDegrees) / 10)));
    for (int i = 0; i < steps + (toDegrees - fromDegrees < 360 ? 1 : 0); ++i) {
        const double angle = (fromDegrees + (toDegrees - fromDegrees) * i / steps) * kPi / 180;
        corners.push_back({cx + radius * std::cos(angle), cy + radius * std::sin(angle)});
    }
    return corners;
}

// The outlines a macro draws with the numbers of one aperture. False when a statement is not understood.
bool runMacro(const std::vector<std::string>& body, const std::vector<double>& given, std::vector<std::pair<std::vector<Vec2>, bool>>& outlines) {
    std::map<int, double> variables;
    for (std::size_t i = 0; i < given.size(); ++i) variables[static_cast<int>(i) + 1] = given[i];
    for (const std::string& statement : body) {
        if (statement.empty() || statement[0] == '0') continue;   // a comment
        if (statement[0] == '$') {
            // A variable set from an expression: $4=$1x0.75
            const std::size_t equals = statement.find('=');
            if (equals == std::string::npos) return false;
            const std::string right = statement.substr(equals + 1);
            MacroExpression expression(right, variables);
            const double value = expression.value();
            if (!expression.fine()) return false;
            variables[static_cast<int>(std::strtol(statement.c_str() + 1, nullptr, 10))] = value;
            continue;
        }
        std::vector<double> n;
        std::size_t from = 0;
        while (from <= statement.size()) {
            const std::size_t comma = statement.find(',', from);
            const std::string part = statement.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
            MacroExpression expression(part, variables);
            n.push_back(expression.value());
            if (!expression.fine()) return false;
            if (comma == std::string::npos) break;
            from = comma + 1;
        }
        const int code = static_cast<int>(n[0]);
        const auto at = [&](std::size_t index) { return index < n.size() ? n[index] : 0.0; };
        const bool on = at(1) != 0;
        if (code == 1) {            // circle: exposure, diameter, x, y, rotation
            outlines.push_back({turned(circleOf(at(3), at(4), at(2) / 2), at(5)), on});
        } else if (code == 20 || code == 2) {   // line by its ends: exposure, width, x1, y1, x2, y2, rotation
            const double dx = at(5) - at(3), dy = at(6) - at(4), length = std::hypot(dx, dy);
            if (length <= 0) continue;
            const double nx = -dy / length * at(2) / 2, ny = dx / length * at(2) / 2;
            outlines.push_back({turned({{at(3) + nx, at(4) + ny}, {at(3) - nx, at(4) - ny}, {at(5) - nx, at(6) - ny}, {at(5) + nx, at(6) + ny}}, at(7)), on});
        } else if (code == 21) {    // rectangle by its middle: exposure, width, height, x, y, rotation
            const double w = at(2) / 2, h = at(3) / 2;
            outlines.push_back({turned({{at(4) - w, at(5) - h}, {at(4) + w, at(5) - h}, {at(4) + w, at(5) + h}, {at(4) - w, at(5) + h}}, at(6)), on});
        } else if (code == 4) {     // outline: exposure, corners after the first, x0, y0, ..., rotation
            const std::size_t count = static_cast<std::size_t>(std::max(0.0, at(2))) + 1;
            if (n.size() < 3 + 2 * count) return false;
            std::vector<Vec2> corners;
            for (std::size_t i = 0; i < count; ++i) corners.push_back({at(3 + 2 * i), at(4 + 2 * i)});
            if (corners.size() > 1 && corners.front().x == corners.back().x && corners.front().y == corners.back().y) corners.pop_back();
            outlines.push_back({turned(corners, at(3 + 2 * count)), on});
        } else if (code == 5) {     // regular polygon: exposure, corners, x, y, diameter, rotation
            const int count = static_cast<int>(at(2));
            if (count < 3) return false;
            std::vector<Vec2> corners;
            for (int i = 0; i < count; ++i) {
                const double angle = 2 * kPi * i / count;
                corners.push_back({at(3) + at(5) / 2 * std::cos(angle), at(4) + at(5) / 2 * std::sin(angle)});
            }
            outlines.push_back({turned(corners, at(6)), on});
        } else if (code == 7) {     // thermal: x, y, outer diameter, inner diameter, gap, rotation - four pieces of a ring
            const double outer = at(3) / 2, inner = at(4) / 2, gap = at(5);
            if (outer <= inner || inner < 0) return false;
            // Where the gap cuts the two circles, as an angle from the axis.
            const double cutOuter = std::asin(std::min(1.0, gap / 2 / outer)) * 180 / kPi;
            const double cutInner = inner > 0 ? std::asin(std::min(1.0, gap / 2 / inner)) * 180 / kPi : 45;
            for (int quarter = 0; quarter < 4; ++quarter) {
                const double start = 90.0 * quarter;
                std::vector<Vec2> piece = circleOf(at(1), at(2), outer, start + cutOuter, start + 90 - cutOuter);
                if (cutInner < 45 && inner > 0) {
                    const std::vector<Vec2> back = circleOf(at(1), at(2), inner, start + 90 - cutInner, start + cutInner);
                    piece.insert(piece.end(), back.begin(), back.end());
                } else {
                    piece.push_back({at(1) + gap / 2 * (quarter == 0 || quarter == 3 ? 1 : -1), at(2) + gap / 2 * (quarter < 2 ? 1 : -1)});
                }
                outlines.push_back({turned(piece, at(6)), true});
            }
        } else if (code == 6) {     // moire: x, y, outer diameter, ring thickness, gap, rings at most, cross thickness, cross length, rotation
            const double thick = at(4), step = 2 * (at(4) + at(5));
            if (thick <= 0 || at(5) < 0) return false;
            double outer = at(3);
            for (int ring = 0; ring < std::min(100, static_cast<int>(at(6))) && outer > 0; ++ring, outer -= step) {
                const double inner = outer - 2 * thick;
                if (inner <= 0) {
                    outlines.push_back({turned(circleOf(at(1), at(2), outer / 2), at(9)), true});
                    break;
                }
                for (const double from : {0.0, 180.0}) {   // two halves of the ring, each an outline without a hole
                    std::vector<Vec2> piece = circleOf(at(1), at(2), outer / 2, from, from + 180);
                    std::vector<Vec2> back = circleOf(at(1), at(2), inner / 2, from, from + 180);
                    piece.insert(piece.end(), back.rbegin(), back.rend());
                    outlines.push_back({turned(piece, at(9)), true});
                }
            }
            const double w = at(7) / 2, l = at(8) / 2;
            if (w > 0 && l > 0) {
                for (const auto& [h, v] : {std::pair{l, w}, std::pair{w, l}}) {
                    outlines.push_back({turned({{at(1) - h, at(2) - v}, {at(1) + h, at(2) - v}, {at(1) + h, at(2) + v}, {at(1) - h, at(2) + v}}, at(9)), true});
                }
            }
        } else {
            return false;  // what is not in the standard
        }
    }
    return true;
}

// How an aperture is put down: mirrored, then turned, then grown (LM, LR and LS of the file).
struct Placing {
    bool mirrorX = false, mirrorY = false;   // the x (y) values change their sign
    double degrees = 0, scale = 1;
    bool plain() const { return !mirrorX && !mirrorY && degrees == 0 && scale == 1; }
    Vec2 of(Vec2 p) const {
        if (mirrorX) p.x = -p.x;
        if (mirrorY) p.y = -p.y;
        const double angle = degrees * kPi / 180, c = std::cos(angle), s = std::sin(angle);
        return {(p.x * c - p.y * s) * scale, (p.x * s + p.y * c) * scale};
    }
};

// A flash of the three plain shapes put down so. One that is turned askew becomes an outline.
void putFlash(GerberImage& image, GerberImage::Flash flash, const Placing& placing) {
    flash.width = static_cast<Coord>(std::llround(static_cast<double>(flash.width) * placing.scale));
    flash.height = static_cast<Coord>(std::llround(static_cast<double>(flash.height) * placing.scale));
    const double quarter = std::remainder(placing.degrees, 180);
    if (flash.kind == GerberImage::Flash::Kind::Circle || std::abs(quarter) < 1e-9) {
        image.flashes.push_back(flash);
        return;
    }
    if (std::abs(std::abs(quarter) - 90) < 1e-9) {
        std::swap(flash.width, flash.height);
        image.flashes.push_back(flash);
        return;
    }
    const double w = static_cast<double>(flash.width) / 2, h = static_cast<double>(flash.height) / 2;
    std::vector<Vec2> corners;
    if (flash.kind == GerberImage::Flash::Kind::Rect) {
        corners = {{-w, -h}, {w, -h}, {w, h}, {-w, h}};
    } else {
        const double r = std::min(w, h), x = w - r, y = h - r;   // two half circles at the ends of the longer way
        corners = circleOf(x, y, r, x > 0 ? -90 : 0, x > 0 ? 90 : 180);
        const std::vector<Vec2> other = circleOf(-x, -y, r, x > 0 ? 90 : 180, x > 0 ? 270 : 360);
        corners.insert(corners.end(), other.begin(), other.end());
    }
    Placing turn = placing;
    turn.scale = 1;   // grown already
    GerberImage::Region region;
    for (const Vec2& corner : corners) {
        const Vec2 p = turn.of(corner);
        region.corners.push_back({flash.at.x + static_cast<Coord>(std::llround(p.x)), flash.at.y + static_cast<Coord>(std::llround(p.y))});
    }
    region.clear = flash.clear;
    image.regions.push_back(region);
}

// How many pieces of each kind a picture has: what comes after belongs to a block or a repeated part.
struct Mark {
    std::size_t strokes = 0, flashes = 0, regions = 0;
};
Mark markOf(const GerberImage& image) { return {image.strokes.size(), image.flashes.size(), image.regions.size()}; }
GerberImage since(const GerberImage& image, const Mark& mark) {
    GerberImage part;
    part.strokes.assign(image.strokes.begin() + static_cast<std::ptrdiff_t>(mark.strokes), image.strokes.end());
    part.flashes.assign(image.flashes.begin() + static_cast<std::ptrdiff_t>(mark.flashes), image.flashes.end());
    part.regions.assign(image.regions.begin() + static_cast<std::ptrdiff_t>(mark.regions), image.regions.end());
    return part;
}

// Puts a part down once more; `swap` turns what it draws and what it takes away about (a block on a clear layer).
void putPart(GerberImage& image, const GerberImage& part, Vec2 at, const Placing& placing, bool swap) {
    const auto moved = [&](Point p) {
        const Vec2 q = placing.of(core::toVec(p));
        return Point{static_cast<Coord>(std::llround(q.x + at.x)), static_cast<Coord>(std::llround(q.y + at.y))};
    };
    for (GerberImage::Stroke stroke : part.strokes) {
        stroke.a = moved(stroke.a);
        stroke.b = moved(stroke.b);
        stroke.width = static_cast<Coord>(std::llround(static_cast<double>(stroke.width) * placing.scale));
        stroke.clear = stroke.clear != swap;
        image.strokes.push_back(stroke);
    }
    for (GerberImage::Flash flash : part.flashes) {
        flash.at = moved(flash.at);
        flash.clear = flash.clear != swap;
        putFlash(image, flash, placing);
    }
    for (GerberImage::Region region : part.regions) {
        for (Point& corner : region.corners) corner = moved(corner);
        region.clear = region.clear != swap;
        image.regions.push_back(std::move(region));
    }
}

void bounds(GerberImage& image) {
    bool first = true;
    const auto take = [&](Point p, Coord half) {
        if (first) {
            image.min = {p.x - half, p.y - half};
            image.max = {p.x + half, p.y + half};
            first = false;
        }
        image.min = {std::min(image.min.x, p.x - half), std::min(image.min.y, p.y - half)};
        image.max = {std::max(image.max.x, p.x + half), std::max(image.max.y, p.y + half)};
    };
    for (const GerberImage::Stroke& stroke : image.strokes) take(stroke.a, stroke.width / 2), take(stroke.b, stroke.width / 2);
    for (const GerberImage::Flash& flash : image.flashes) take(flash.at, std::max(flash.width, flash.height) / 2);
    for (const GerberImage::Region& region : image.regions) {
        for (Point p : region.corners) take(p, 0);
    }
}

}  // namespace

bool looksLikeDrill(const std::string& text) {
    const std::string start = text.substr(0, 400);
    return start.find("M48") != std::string::npos && start.find("%FS") == std::string::npos;
}

GerberImage readGerber(const std::string& text) {
    GerberImage image;
    double unit = 1e6;                       // nanometres in one unit of the file
    int decimalsX = 6, decimalsY = 6;
    std::map<int, Aperture> apertures;
    std::map<std::string, std::vector<std::string>> macros;   // by name: the statements of each
    int current = 0;
    bool clear = false, region = false;
    Placing placing;
    std::map<int, GerberImage> blocks;                        // block apertures: a picture round the origin
    std::vector<std::pair<int, Mark>> openBlocks;             // being described, one inside another
    // A part repeated in rows and columns (SR): where it began, how often and how far apart.
    struct Repeat {
        bool open = false;
        Mark from;
        int across = 1, up = 1;
        double stepX = 0, stepY = 0;
    } repeat;
    constexpr std::size_t kMost = 5'000'000;                  // pieces: a broken file must not fill the memory
    const auto closeRepeat = [&] {
        if (!repeat.open) return;
        repeat.open = false;
        const GerberImage part = since(image, repeat.from);
        const std::size_t size = part.strokes.size() + part.flashes.size() + part.regions.size();
        if (size * static_cast<std::size_t>(repeat.across) * static_cast<std::size_t>(repeat.up) > kMost) {
            ++image.notUnderstood;
            return;
        }
        for (int row = 0; row < repeat.up; ++row) {
            for (int column = 0; column < repeat.across; ++column) {
                if (row > 0 || column > 0) putPart(image, part, {column * repeat.stepX, row * repeat.stepY}, {}, false);
            }
        }
    };
    int interpolation = 1;                   // 1 line, 2 clockwise arc, 3 counter-clockwise arc
    double x = 0, y = 0;                     // where the pen is, in nanometres
    std::vector<Point> contour;
    const auto point = [](double px, double py) { return Point{static_cast<Coord>(std::llround(px)), static_cast<Coord>(std::llround(py))}; };
    const auto closeContour = [&] {
        if (contour.size() >= 3) image.regions.push_back({contour, clear});
        contour.clear();
    };

    std::size_t i = 0;
    while (i < text.size()) {
        // One command: up to the next star; an extended one stands between percent signs.
        while (i < text.size() && (std::isspace(static_cast<unsigned char>(text[i])) || text[i] == '%')) ++i;
        const std::size_t end = text.find('*', i);
        if (end == std::string::npos) break;
        std::string command = text.substr(i, end - i);
        i = end + 1;
        command.erase(std::remove_if(command.begin(), command.end(), [](char c) { return c == '\n' || c == '\r'; }), command.end());
        if (command.empty()) continue;

        if (command.rfind("FS", 0) == 0) {
            const std::size_t px = command.find('X'), py = command.find('Y');
            if (px != std::string::npos && px + 2 < command.size()) decimalsX = command[px + 2] - '0';
            if (py != std::string::npos && py + 2 < command.size()) decimalsY = command[py + 2] - '0';
        } else if (command.rfind("MO", 0) == 0) {
            unit = command.find("IN") != std::string::npos ? 25.4e6 : 1e6;
        } else if (command.rfind("ADD", 0) == 0) {
            char* rest = nullptr;
            const int code = static_cast<int>(std::strtol(command.c_str() + 3, &rest, 10));
            Aperture aperture;
            const std::string shape = rest;
            const std::size_t comma = shape.find(',');
            const std::string name = shape.substr(0, comma);
            const std::string numbers = comma == std::string::npos ? "" : shape.substr(comma + 1);
            aperture.width = std::strtod(numbers.c_str(), nullptr);
            const std::size_t by = numbers.find('X');
            aperture.height = by == std::string::npos ? aperture.width : std::strtod(numbers.c_str() + by + 1, nullptr);
            if (name == "C") {
                aperture.kind = GerberImage::Flash::Kind::Circle;
                aperture.height = aperture.width;
            } else if (name == "R") {
                aperture.kind = GerberImage::Flash::Kind::Rect;
            } else if (name == "O") {
                aperture.kind = GerberImage::Flash::Kind::Obround;
            } else if (name == "P") {
                // A regular polygon: diameter of the circle around it, number of corners, turn in degrees.
                std::vector<double> n;
                for (std::size_t from = 0; from <= numbers.size();) {
                    n.push_back(std::strtod(numbers.c_str() + from, nullptr));
                    const std::size_t next = numbers.find('X', from);
                    if (next == std::string::npos) break;
                    from = next + 1;
                }
                const int count = n.size() > 1 ? static_cast<int>(n[1]) : 0;
                if (count >= 3 && n[0] > 0) {
                    std::vector<Vec2> corners;
                    for (int c = 0; c < count; ++c) corners.push_back({n[0] / 2 * std::cos(2 * kPi * c / count), n[0] / 2 * std::sin(2 * kPi * c / count)});
                    aperture.outlines.push_back({turned(corners, n.size() > 2 ? n[2] : 0), true});
                } else {
                    aperture.known = false;
                    ++image.notUnderstood;
                }
            } else if (macros.count(name)) {
                std::vector<double> given;
                for (std::size_t from = 0; !numbers.empty() && from <= numbers.size();) {
                    given.push_back(std::strtod(numbers.c_str() + from, nullptr));
                    const std::size_t next = numbers.find('X', from);
                    if (next == std::string::npos) break;
                    from = next + 1;
                }
                aperture.width = aperture.height = 0;
                if (!runMacro(macros[name], given, aperture.outlines) || aperture.outlines.empty()) {
                    aperture.outlines.clear();
                    aperture.known = false;  // shown as a dot, and counted
                    ++image.notUnderstood;
                }
            } else {
                aperture.known = false;  // a macro that was not given: shown as a dot, and counted
                ++image.notUnderstood;
            }
            apertures[code] = aperture;
            blocks.erase(code);
        } else if (command.rfind("LP", 0) == 0) {
            clear = command.size() > 2 && command[2] == 'C';
        } else if (command.rfind("TF", 0) == 0 || command.rfind("TA", 0) == 0 || command.rfind("TO", 0) == 0 || command.rfind("TD", 0) == 0 ||
                   command.rfind("G04", 0) == 0 || command == "M02" || command == "M00" || command == "G75" || command == "G74" || command.rfind("IP", 0) == 0 ||
                   command.rfind("LN", 0) == 0 || command.rfind("OF", 0) == 0 || command.rfind("G70", 0) == 0 || command.rfind("G71", 0) == 0 ||
                   command.rfind("G90", 0) == 0 || command.rfind("G91", 0) == 0) {
            // attributes, comments and settings that change nothing in the picture
        } else if (command.rfind("AM", 0) == 0) {
            // An aperture macro: its statements go on to the closing percent sign, a star after each.
            const std::size_t close = text.find('%', i);
            std::string body = text.substr(i, close == std::string::npos ? std::string::npos : close - i);
            i = close == std::string::npos ? text.size() : close + 1;
            body.erase(std::remove_if(body.begin(), body.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)); }), body.end());
            std::vector<std::string>& statements = macros[command.substr(2)];
            statements.clear();
            for (std::size_t from = 0; from < body.size();) {
                const std::size_t star = body.find('*', from);
                statements.push_back(body.substr(from, star == std::string::npos ? std::string::npos : star - from));
                if (star == std::string::npos) break;
                from = star + 1;
            }
        } else if (command.rfind("LM", 0) == 0) {
            placing.mirrorX = command.find('X', 2) != std::string::npos;
            placing.mirrorY = command.find('Y', 2) != std::string::npos;
        } else if (command.rfind("LR", 0) == 0) {
            placing.degrees = std::strtod(command.c_str() + 2, nullptr);
        } else if (command.rfind("LS", 0) == 0) {
            const double scale = std::strtod(command.c_str() + 2, nullptr);
            if (scale > 0) placing.scale = scale;
            else ++image.notUnderstood;
        } else if (command.rfind("ABD", 0) == 0) {
            closeContour();
            openBlocks.emplace_back(static_cast<int>(std::strtol(command.c_str() + 3, nullptr, 10)), markOf(image));
        } else if (command == "AB") {
            closeContour();
            if (openBlocks.empty()) {
                ++image.notUnderstood;
                continue;
            }
            const auto [code, mark] = openBlocks.back();
            openBlocks.pop_back();
            blocks[code] = since(image, mark);
            image.strokes.resize(mark.strokes);
            image.flashes.resize(mark.flashes);
            image.regions.resize(mark.regions);
        } else if (command.rfind("SR", 0) == 0) {
            closeContour();
            closeRepeat();   // a new one, or SR alone, ends the one before
            const auto number = [&](char letter, double fallback) {
                const std::size_t place = command.find(letter, 2);
                return place == std::string::npos ? fallback : std::strtod(command.c_str() + place + 1, nullptr);
            };
            repeat.across = static_cast<int>(std::clamp(number('X', 1), 1.0, 1e6));
            repeat.up = static_cast<int>(std::clamp(number('Y', 1), 1.0, 1e6));
            repeat.stepX = number('I', 0) * unit;
            repeat.stepY = number('J', 0) * unit;
            repeat.from = markOf(image);
            repeat.open = repeat.across > 1 || repeat.up > 1;
        } else {
            // Words of a drawing command: G.., X.., Y.., I.., J.., D..
            double nx = x, ny = y, ci = 0, cj = 0;
            int d = -1;
            bool moved = false;
            std::size_t k = 0;
            bool fine = true;
            while (k < command.size() && fine) {
                const char letter = command[k++];
                char* rest = nullptr;
                const double value = std::strtod(command.c_str() + k, &rest);
                const std::size_t used = static_cast<std::size_t>(rest - (command.c_str() + k));
                if (used == 0) {
                    fine = false;
                    break;
                }
                k += used;
                switch (letter) {
                    case 'G': {
                        const int g = static_cast<int>(value);
                        if (g == 1 || g == 2 || g == 3) interpolation = g;
                        else if (g == 36) region = true, contour.clear();
                        else if (g == 37) closeContour(), region = false;
                        break;
                    }
                    case 'X': nx = value / std::pow(10.0, decimalsX) * unit, moved = true; break;
                    case 'Y': ny = value / std::pow(10.0, decimalsY) * unit, moved = true; break;
                    case 'I': ci = value / std::pow(10.0, decimalsX) * unit; break;
                    case 'J': cj = value / std::pow(10.0, decimalsY) * unit; break;
                    case 'D': d = static_cast<int>(value); break;
                    default: fine = false; break;
                }
            }
            if (!fine) {
                ++image.notUnderstood;
                continue;
            }
            if (d >= 10) {
                current = d;
                continue;
            }
            if (d < 0 && !moved) continue;
            if (d < 0) d = 1;  // a coordinate alone repeats the last operation; drawing is the usual one
            const Aperture aperture = apertures.count(current) ? apertures[current] : Aperture{};
            const Coord plainWidth = static_cast<Coord>(std::llround(aperture.width * unit));
            const Coord width = static_cast<Coord>(std::llround(aperture.width * unit * placing.scale));   // of a line: apertures grow with LS
            if (d == 2) {
                if (region) closeContour();
                if (region) contour.push_back(point(nx, ny));
            } else if (d == 1) {
                // The way from the pen to the new point: straight, or an arc cut into chords.
                std::vector<Point> way{point(x, y)};
                if (interpolation != 1) {
                    const double cx = x + ci, cy = y + cj, radius = std::hypot(ci, cj);
                    double from = std::atan2(y - cy, x - cx), to = std::atan2(ny - cy, nx - cx);
                    const double pi = 3.14159265358979323846;
                    if (interpolation == 2) {
                        while (to >= from) to -= 2 * pi;  // clockwise: the angle falls
                    } else {
                        while (to <= from) to += 2 * pi;
                    }
                    const int steps = std::max(2, static_cast<int>(std::ceil(std::abs(to - from) / (pi / 24))));
                    for (int s = 1; s < steps; ++s) {
                        const double angle = from + (to - from) * s / steps;
                        way.push_back(point(cx + radius * std::cos(angle), cy + radius * std::sin(angle)));
                    }
                }
                way.push_back(point(nx, ny));
                for (std::size_t s = 0; s + 1 < way.size(); ++s) {
                    if (region) {
                        if (contour.empty()) contour.push_back(way[s]);
                        contour.push_back(way[s + 1]);
                    } else {
                        image.strokes.push_back({way[s], way[s + 1], width, clear});
                    }
                }
            } else if (d == 3 && blocks.count(current)) {
                const GerberImage block = blocks[current];
                if (image.strokes.size() + image.flashes.size() + image.regions.size() + block.strokes.size() + block.flashes.size() + block.regions.size() > kMost) {
                    ++image.notUnderstood;
                } else {
                    putPart(image, block, {nx, ny}, placing, clear);
                }
            } else if (d == 3 && !aperture.outlines.empty()) {
                // A macro or polygon aperture: its outlines put down here. One of its own that takes away
                // is drawn as taking away; on a clear layer the two change places.
                for (const auto& [corners, on] : aperture.outlines) {
                    GerberImage::Region piece;
                    for (const Vec2& corner : corners) {
                        const Vec2 p = placing.of(corner);
                        piece.corners.push_back(point(nx + p.x * unit, ny + p.y * unit));
                    }
                    piece.clear = on == clear;
                    if (piece.corners.size() >= 3) image.regions.push_back(piece);
                }
            } else if (d == 3) {
                GerberImage::Flash flash;
                flash.kind = aperture.kind;
                flash.at = point(nx, ny);
                flash.width = plainWidth;
                flash.height = static_cast<Coord>(std::llround(aperture.height * unit));
                flash.clear = clear;
                putFlash(image, flash, placing);
            }
            x = nx, y = ny;
        }
    }
    closeContour();
    closeRepeat();
    bounds(image);
    return image;
}

GerberImage readDrill(const std::string& text) {
    GerberImage image;
    double unit = 1e6;
    std::map<int, double> tools;
    int current = 0;
    bool header = true;
    double x = 0, y = 0;
    // Numbers without a decimal point: so many digits before and after it, and which zeros are left out.
    // METRIC,TZ (trailing zeros kept): the digits stand at the right end; LZ: at the left end.
    int whole = 3, fraction = 3;
    bool formatGiven = false, leadingKept = false;
    bool routing = false;   // the bit is down (M15) and G01 cuts
    const auto setFormat = [&](int before, int after) {
        if (before > 0 && before <= 6 && after > 0 && after <= 6) {
            whole = before;
            fraction = after;
            formatGiven = true;
        }
    };
    // A number from `at`: with a decimal point as it is written, without one by the format.
    const auto number = [&](const std::string& line, std::size_t at) {
        std::size_t endAt = at;
        if (endAt < line.size() && (line[endAt] == '-' || line[endAt] == '+')) ++endAt;
        while (endAt < line.size() && (std::isdigit(static_cast<unsigned char>(line[endAt])) || line[endAt] == '.')) ++endAt;
        const std::string part = line.substr(at, endAt - at);
        if (part.find('.') != std::string::npos) return std::strtod(part.c_str(), nullptr) * unit;
        std::string digits = part;
        double sign = 1;
        if (!digits.empty() && (digits[0] == '-' || digits[0] == '+')) {
            if (digits[0] == '-') sign = -1;
            digits.erase(0, 1);
        }
        if (digits.empty()) return 0.0;
        if (leadingKept) {
            while (static_cast<int>(digits.size()) < whole + fraction) digits.push_back('0');
        }
        return sign * std::strtod(digits.c_str(), nullptr) / std::pow(10.0, fraction) * unit;
    };
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t end = text.find('\n', i);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(i, end - i);
        i = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty()) continue;
        if (line[0] == ';') {
            // ; FORMAT={3:3/ absolute / metric / suppress leading zeros}   (KiCad)
            // ;FILE_FORMAT=2:5                                              (Altium)
            std::size_t f = line.find("FORMAT={");
            if (f != std::string::npos) f += 8;
            else if ((f = line.find("FILE_FORMAT=")) != std::string::npos) f += 12;
            if (f != std::string::npos && !formatGiven) {
                int before = 0, after = 0;
                if (std::sscanf(line.c_str() + f, "%d:%d", &before, &after) == 2) setFormat(before, after);
            }
            continue;
        }
        if (line == "%" || line == "M95") {
            header = false;
        } else if (line.rfind("METRIC", 0) == 0 || line.rfind("INCH", 0) == 0) {
            const bool inch = line[0] == 'I';
            unit = inch ? 25.4e6 : 1e6;
            if (!formatGiven) {
                whole = inch ? 2 : 3;
                fraction = inch ? 4 : 3;
            }
            if (line.find(",LZ") != std::string::npos) leadingKept = true;
            if (line.find(",TZ") != std::string::npos) leadingKept = false;
            // METRIC,TZ,000.000: the pattern of the digits
            const std::size_t dot = line.find('.');
            if (dot != std::string::npos) {
                const std::size_t comma = line.rfind(',', dot);
                if (comma != std::string::npos) setFormat(static_cast<int>(dot - comma - 1), static_cast<int>(line.size() - dot - 1));
            }
        } else if (line == "LZ" || line == "TZ") {
            leadingKept = line == "LZ";
        } else if (line == "M71" || line == "M72") {
            unit = line == "M72" ? 25.4e6 : 1e6;
        } else if (line[0] == 'T') {
            char* rest = nullptr;
            const int tool = static_cast<int>(std::strtol(line.c_str() + 1, &rest, 10));
            const std::size_t c = line.find('C');
            if (c != std::string::npos) tools[tool] = std::strtod(line.c_str() + c + 1, nullptr);
            else current = tool;
            if (c != std::string::npos && !header) current = tool;
        } else if ((line[0] == 'X' || line[0] == 'Y') && line.find("G85") != std::string::npos) {
            // A slot: from one point to the other with the current bit (X..Y..G85X..Y..).
            const std::size_t g = line.find("G85");
            const auto read = [&](const std::string& part, double& px, double& py) {
                const std::size_t ax = part.find('X'), ay = part.find('Y');
                if (ax != std::string::npos) px = number(part, ax + 1);
                if (ay != std::string::npos) py = number(part, ay + 1);
            };
            read(line.substr(0, g), x, y);
            const double x0 = x, y0 = y;
            read(line.substr(g + 3), x, y);
            GerberImage::Stroke slot;
            slot.a = {static_cast<Coord>(std::llround(x0)), static_cast<Coord>(std::llround(y0))};
            slot.b = {static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))};
            slot.width = static_cast<Coord>(std::llround((tools.count(current) ? tools[current] : 0.3) * unit));
            image.strokes.push_back(slot);
        } else if ((line.rfind("G00", 0) == 0 || line.rfind("G01", 0) == 0) && line.size() > 3) {
            // A routed slot: G00 to its start, M15 down, G01 along it, M16 up.
            const double x0 = x, y0 = y;
            const std::size_t ax = line.find('X'), ay = line.find('Y');
            if (ax != std::string::npos) x = number(line, ax + 1);
            if (ay != std::string::npos) y = number(line, ay + 1);
            if (line[2] == '1' && routing) {
                GerberImage::Stroke slot;
                slot.a = {static_cast<Coord>(std::llround(x0)), static_cast<Coord>(std::llround(y0))};
                slot.b = {static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))};
                slot.width = static_cast<Coord>(std::llround((tools.count(current) ? tools[current] : 0.3) * unit));
                image.strokes.push_back(slot);
            }
        } else if (line == "M15" || line == "M16" || line == "M17") {
            routing = line == "M15";
        } else if (line[0] == 'X' || line[0] == 'Y') {
            const std::size_t py = line.find('Y');
            if (line[0] == 'X') x = number(line, 1);
            if (py != std::string::npos) y = number(line, py + 1);
            GerberImage::Flash hole;
            hole.at = {static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))};
            hole.width = hole.height = static_cast<Coord>(std::llround((tools.count(current) ? tools[current] : 0.3) * unit));
            image.flashes.push_back(hole);
        } else if (line == "M48" || line == "M30" || line == "M00" || line.rfind("FMAT", 0) == 0 || line.rfind("G90", 0) == 0 ||
                   line.rfind("G05", 0) == 0 || line.rfind("ICI", 0) == 0 || line.rfind("VER", 0) == 0 || line == "G00") {
            // the frame of the file
        } else {
            ++image.notUnderstood;
        }
    }
    bounds(image);
    return image;
}

}  // namespace ctrlboard::io
