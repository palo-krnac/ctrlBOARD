#include "ctrlboard/io/EasyEdaImport.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "IntoBoard.h"
#include "Rings.h"
#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/SchEdit.h"
#include "ctrlboard/core/OutlineFont.h"
#include "ctrlboard/core/StrokeFont.h"
#include "ctrlboard/core/Teardrops.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/Outputs.h"

namespace ctrlboard::io {

using namespace ctrlboard::core;
using json = nlohmann::json;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTenMil = 254'000;   // the unit of EasyEDA Standard, and of the schematics of Pro
constexpr double kMil = 25'400;       // the unit of the boards of Pro

using Note = std::function<void(const std::string&)>;
using Place = std::function<Point(Vec2)>;   // from the numbers of the file to nanometres, y up

// ---- texts and numbers ----------------------------------------------------------------------------------------

std::vector<std::string> split(const std::string& text, const std::string& by) {
    std::vector<std::string> parts;
    std::size_t from = 0;
    for (std::size_t to = text.find(by); to != std::string::npos; to = text.find(by, from)) {
        parts.push_back(text.substr(from, to - from));
        from = to + by.size();
    }
    parts.push_back(text.substr(from));
    return parts;
}

std::string trimmed(const std::string& text) {
    const std::size_t a = text.find_first_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : text.substr(a, text.find_last_not_of(" \t\r\n") - a + 1);
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool startsWith(const std::string& text, const char* with) { return text.rfind(with, 0) == 0; }

void replaceAll(std::string& text, const std::string& from, const std::string& to) {
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);
}

// EasyEDA writes some signs as HTML does.
std::string plainText(std::string text) {
    replaceAll(text, "\\n", "\n");
    if (text.find('&') == std::string::npos) return text;
    for (const auto& [from, to] : {std::pair<const char*, const char*>{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&apos;", "'"},
                                   {"&nbsp;", " "}, {"&#x2F;", "/"}, {"&amp;", "&"}}) {
        replaceAll(text, from, to);
    }
    return text;
}

// The fields of a record, "A~1~2"; one that is not there is empty.
struct Record {
    std::vector<std::string> fields;
    explicit Record(const std::string& text) : fields(split(text, "~")) {}
    const std::string& operator[](std::size_t i) const {
        static const std::string none;
        return i < fields.size() ? fields[i] : none;
    }
    double number(std::size_t i, double otherwise = 0) const { return checkedNumber((*this)[i], otherwise); }
    Vec2 at(std::size_t i) const { return {number(i), number(i + 1)}; }
};

// "key`value`key`value"
std::map<std::string, std::string> parameters(const std::string& text) {
    std::map<std::string, std::string> result;
    const std::vector<std::string> parts = split(text, "`");
    for (std::size_t i = 1; i < parts.size(); i += 2) result[parts[i - 1]] = plainText(parts[i]);
    return result;
}

std::string textOf(const json& value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_null() || value.is_object() || value.is_array()) return {};
    return value.dump();
}

std::string textAt(const json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto found = object.find(key);
    return found == object.end() ? std::string() : textOf(*found);
}

double numberOf(const json& value, double otherwise = 0) {
    if (value.is_number()) {
        const double number = value.get<double>();
        if (!std::isfinite(number)) throw std::runtime_error("A number in this EasyEDA file is none");
        return number;
    }
    if (value.is_boolean()) return value.get<bool>() ? 1 : 0;
    return value.is_string() ? checkedNumber(value.get<std::string>(), otherwise) : otherwise;
}

double numberAt(const json& object, const char* key, double otherwise = 0) {
    if (!object.is_object()) return otherwise;
    const auto found = object.find(key);
    return found == object.end() ? otherwise : numberOf(*found, otherwise);
}

bool trueAt(const json& object, const char* key) {
    if (!object.is_object()) return false;
    const auto found = object.find(key);
    if (found == object.end() || found->is_null()) return false;
    if (found->is_boolean()) return found->get<bool>();
    if (found->is_number()) return found->get<double>() != 0;
    const std::string text = lower(textOf(*found));
    return text == "true" || text == "1" || text == "yes";
}

const json& childOf(const json& object, const char* key) {
    static const json none;
    if (!object.is_object()) return none;
    const auto found = object.find(key);
    return found == object.end() ? none : *found;
}

json parsed(const std::string& text, const char* what) {
    checkFileSize(text.size(), ImportLimits::xmlBytes, what);
    json result = json::parse(text, nullptr, false);
    if (result.is_discarded()) throw std::runtime_error(std::string("This is no file of EasyEDA: ") + what + " cannot be read as JSON");
    return result;
}

// What the fields of a part are called here.
std::string fieldName(const std::string& name) {
    static const std::map<std::string, std::string> known = {
        {"manufacturer part", "mpn"},      {"bom_manufacturer part", "mpn"},   {"manufacturer", "manufacturer"}, {"bom_manufacturer", "manufacturer"},
        {"supplier", "supplier"},          {"bom_supplier", "supplier"},       {"supplier part", "supplier_pn"}, {"bom_supplier part", "supplier_pn"},
        {"lcsc part", "supplier_pn"},      {"link", "datasheet"},              {"datasheet", "datasheet"},       {"description", "description"}};
    const auto found = known.find(lower(name));
    return found == known.end() ? std::string() : found->second;
}

std::map<std::string, std::string> partFields(const std::map<std::string, std::string>& given) {
    std::map<std::string, std::string> result;
    for (const auto& [name, value] : given) {
        const std::string key = fieldName(name);
        if (!key.empty() && !value.empty() && value != "?" && value != "undefined") result.emplace(key, value);
    }
    // The part number of LCSC stands in a field of its own, as the parts lists for JLCPCB want it.
    const auto number = result.find("supplier_pn");
    if (number != result.end() && number->second.size() > 1 && number->second[0] == 'C' &&
        std::all_of(number->second.begin() + 1, number->second.end(), [](unsigned char c) { return std::isdigit(c); })) {
        result["lcsc"] = number->second;
    }
    return result;
}

// ---- lines, arcs and curves -----------------------------------------------------------------------------------

struct Piece {
    Vec2 a, b, through;   // an arc goes through that point
    bool arc = false;
};

struct Way {
    std::vector<Piece> pieces;
    bool closed = false;
    Vec2 centre;          // of a whole circle
    double radius = 0;    // greater than 0 when it is one
};

double lengthOf(Vec2 v) { return std::hypot(v.x, v.y); }

void line(Way& way, Vec2 a, Vec2 b) {
    if (a.x != b.x || a.y != b.y) way.pieces.push_back({a, b, {}, false});
}

void curve(Way& way, Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    // As many pieces as its size and bend ask for.
    const double reach = lengthOf({b.x - a.x, b.y - a.y}) + lengthOf({c.x - b.x, c.y - b.y}) + lengthOf({d.x - c.x, d.y - c.y});
    if (!(reach > 0)) return;
    constexpr int steps = 12;
    Vec2 before = a;
    for (int i = 1; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps, u = 1 - t;
        const Vec2 p = i == steps ? d : Vec2{u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                                             u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y};
        line(way, before, p);
        before = p;
    }
}

Way circleWay(Vec2 centre, double radius) {
    Way way;
    way.closed = true;
    way.centre = centre;
    way.radius = std::abs(radius);
    const Vec2 left{centre.x - radius, centre.y}, right{centre.x + radius, centre.y};
    way.pieces = {{left, right, {centre.x, centre.y + radius}, true}, {right, left, {centre.x, centre.y - radius}, true}};
    return way;
}

// An arc as SVG writes it: the radii, the turn of the axes, the larger one, the direction, the end.
void svgArc(Way& way, Vec2 a, double rx, double ry, double turn, bool large, bool sweep, Vec2 b) {
    rx = std::abs(rx), ry = std::abs(ry);
    if (rx <= 0 || ry <= 0) return line(way, a, b);
    if (a.x == b.x && a.y == b.y) return;
    const double phi = turn * kPi / 180, c = std::cos(phi), s = std::sin(phi);
    const double dx = (a.x - b.x) / 2, dy = (a.y - b.y) / 2;
    const double x = c * dx + s * dy, y = -s * dx + c * dy;
    const double much = x * x / (rx * rx) + y * y / (ry * ry);
    if (much > 1) rx *= std::sqrt(much), ry *= std::sqrt(much);
    const double under = rx * rx * y * y + ry * ry * x * x;
    double factor = under > 0 ? std::sqrt(std::max(0.0, (rx * rx * ry * ry - under) / under)) : 0;
    if (large == sweep) factor = -factor;
    const double cx = factor * rx * y / ry, cy = -factor * ry * x / rx;
    const Vec2 centre{c * cx - s * cy + (a.x + b.x) / 2, s * cx + c * cy + (a.y + b.y) / 2};
    const double from = std::atan2((y - cy) / ry, (x - cx) / rx), to = std::atan2((-y - cy) / ry, (-x - cx) / rx);
    double span = to - from;
    if (sweep && span < 0) span += 2 * kPi;
    if (!sweep && span > 0) span -= 2 * kPi;
    const auto on = [&](double angle) {
        const double u = rx * std::cos(angle), v = ry * std::sin(angle);
        return Vec2{centre.x + c * u - s * v, centre.y + s * u + c * v};
    };
    if (std::abs(rx - ry) <= 1e-6 * rx) {
        way.pieces.push_back({a, b, on(from + span / 2), true});
        return;
    }
    const int steps = std::clamp(static_cast<int>(std::ceil(std::abs(span) / (kPi / 24))), 2, 64);
    Vec2 before = a;
    for (int i = 1; i <= steps; ++i) {
        const Vec2 p = i == steps ? b : on(from + span * i / steps);
        line(way, before, p);
        before = p;
    }
}

// The path of an SVG drawing: "M 10 20 L 30 40 A ... Z", also with numbers one after another and relative.
std::vector<Way> svgWays(const std::string& text) {
    std::vector<Way> ways;
    std::size_t at = 0;
    const auto skip = [&] {
        while (at < text.size() && (std::isspace(static_cast<unsigned char>(text[at])) || text[at] == ',')) ++at;
    };
    const auto number = [&](double& value) {
        skip();
        const std::size_t from = at;
        if (at < text.size() && (text[at] == '-' || text[at] == '+')) ++at;
        bool digits = false, point = false;
        while (at < text.size() && (std::isdigit(static_cast<unsigned char>(text[at])) || (text[at] == '.' && !point))) {
            if (text[at] == '.') point = true; else digits = true;
            ++at;
        }
        if (!digits) {
            at = from;
            return false;
        }
        if (at + 1 < text.size() && (text[at] == 'e' || text[at] == 'E') &&
            (std::isdigit(static_cast<unsigned char>(text[at + 1])) || ((text[at + 1] == '-' || text[at + 1] == '+') && at + 2 < text.size() && std::isdigit(static_cast<unsigned char>(text[at + 2]))))) {
            at += 2;
            while (at < text.size() && std::isdigit(static_cast<unsigned char>(text[at]))) ++at;
        }
        value = checkedNumber(text.substr(from, at - from));
        return true;
    };
    // The two flags of an arc may be written without anything between them.
    const auto flag = [&](bool& value) {
        skip();
        if (at >= text.size() || (text[at] != '0' && text[at] != '1')) return false;
        value = text[at++] == '1';
        return true;
    };
    Way way;
    Vec2 start{}, here{}, control{};
    char command = 0, before = 0;
    const auto finish = [&] {
        if (!way.pieces.empty()) ways.push_back(std::move(way));
        way = {};
    };
    while (true) {
        skip();
        if (at >= text.size()) break;
        if (std::isalpha(static_cast<unsigned char>(text[at]))) {
            command = text[at++];
        } else if (command == 0) {
            break;
        }
        const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(command)));
        const bool relative = command != kind;
        const auto point = [&](Vec2& p) {
            if (!number(p.x) || !number(p.y)) return false;
            if (relative) p = {p.x + here.x, p.y + here.y};
            return true;
        };
        if (kind == 'Z') {
            line(way, here, start);
            way.closed = true;
            here = start;
            finish();
            command = 0;
            before = 'Z';
            // After a Z only another command may come.
            skip();
            if (at < text.size() && !std::isalpha(static_cast<unsigned char>(text[at]))) break;
            continue;
        }
        if (kind == 'M') {
            Vec2 p;
            if (!point(p)) break;
            finish();
            start = here = p;
            command = relative ? 'l' : 'L';   // more points after it are lines
        } else if (kind == 'L') {
            Vec2 p;
            if (!point(p)) break;
            line(way, here, p);
            here = p;
        } else if (kind == 'H' || kind == 'V') {
            double value = 0;
            if (!number(value)) break;
            Vec2 p = here;
            (kind == 'H' ? p.x : p.y) = value + (relative ? (kind == 'H' ? here.x : here.y) : 0);
            line(way, here, p);
            here = p;
        } else if (kind == 'C' || kind == 'S') {
            Vec2 b, c, d;
            if (kind == 'S') {
                b = before == 'C' || before == 'S' ? Vec2{2 * here.x - control.x, 2 * here.y - control.y} : here;
            } else if (!point(b)) {
                break;
            }
            if (!point(c) || !point(d)) break;
            curve(way, here, b, c, d);
            control = c;
            here = d;
        } else if (kind == 'Q' || kind == 'T') {
            Vec2 q, d;
            if (kind == 'T') {
                q = before == 'Q' || before == 'T' ? Vec2{2 * here.x - control.x, 2 * here.y - control.y} : here;
            } else if (!point(q)) {
                break;
            }
            if (!point(d)) break;
            curve(way, here, {here.x + (q.x - here.x) * 2 / 3, here.y + (q.y - here.y) * 2 / 3}, {d.x + (q.x - d.x) * 2 / 3, d.y + (q.y - d.y) * 2 / 3}, d);
            control = q;
            here = d;
        } else if (kind == 'A') {
            double rx = 0, ry = 0, turn = 0;
            bool large = false, sweep = false;
            Vec2 p;
            if (!number(rx) || !number(ry) || !number(turn) || !flag(large) || !flag(sweep) || !point(p)) break;
            svgArc(way, here, rx, ry, turn, large, sweep, p);
            here = p;
        } else {
            break;
        }
        before = kind;
    }
    finish();
    for (Way& one : ways) {
        const Vec2 a = one.pieces.front().a, b = one.pieces.back().b;
        if (std::abs(a.x - b.x) < 1e-4 && std::abs(a.y - b.y) < 1e-4) one.closed = true;
    }
    return ways;
}

// Points one after another: "10 20 30 20"
Way pointsWay(const std::string& text) {
    std::vector<Way> ways = svgWays("M " + text);
    return ways.empty() ? Way{} : ways.front();
}

// An arc between two points that turns by so many degrees, counter-clockwise when they are more than 0.
void turnedArc(Way& way, Vec2 a, Vec2 b, double degrees) {
    const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
    degrees = std::clamp(degrees, -359.9, 359.9);
    if (length <= 0) return;
    if (std::abs(degrees) < 0.01) return line(way, a, b);
    const double bow = length / 2 * std::tan(degrees * kPi / 720);   // to the right of the way
    way.pieces.push_back({a, b, {(a.x + b.x) / 2 + dy / length * bow, (a.y + b.y) / 2 - dx / length * bow}, true});
}

// A path as Pro writes it: [x, y, "L", x, y, x, y, "ARC", angle, x, y, ...], ["CIRCLE", x, y, r],
// ["R", x, y, width, height, angle, radius of the corners].
std::vector<Way> proWays(const json& path, double angles = 1) {
    std::vector<Way> ways;
    if (!path.is_array() || path.empty()) return ways;
    if (path.front().is_array()) {
        for (const json& one : path) {
            for (Way& way : proWays(one, angles)) ways.push_back(std::move(way));
        }
        return ways;
    }
    Way way;
    Vec2 here{};
    const auto number = [&](std::size_t i) { return i < path.size() ? numberOf(path[i]) : 0.0; };
    const auto isNumber = [&](std::size_t i) { return i < path.size() && path[i].is_number(); };
    std::size_t i = 0;
    const auto finish = [&] {
        if (!way.pieces.empty()) ways.push_back(std::move(way));
        way = {};
    };
    while (i < path.size()) {
        if (path[i].is_number()) {
            finish();
            here = {number(i), number(i + 1)};
            i += 2;
            continue;
        }
        const std::string kind = textOf(path[i++]);
        if (kind == "L") {
            while (isNumber(i) && isNumber(i + 1)) {
                const Vec2 p{number(i), number(i + 1)};
                line(way, here, p);
                here = p;
                i += 2;
            }
        } else if (kind == "ARC" || kind == "CARC") {
            while (isNumber(i) && isNumber(i + 2)) {
                const Vec2 p{number(i + 1), number(i + 2)};
                turnedArc(way, here, p, number(i) * angles);
                here = p;
                i += 3;
            }
        } else if (kind == "C") {
            while (isNumber(i) && isNumber(i + 5)) {
                const Vec2 b{number(i), number(i + 1)}, c{number(i + 2), number(i + 3)}, d{number(i + 4), number(i + 5)};
                curve(way, here, b, c, d);
                here = d;
                i += 6;
            }
        } else if (kind == "CIRCLE") {
            finish();
            ways.push_back(circleWay({number(i), number(i + 1)}, number(i + 2)));
            i += 3;
        } else if (kind == "R") {
            finish();
            // From its upper left corner, about which it is turned.
            const Vec2 corner{number(i), number(i + 1)};
            const double w = number(i + 2), h = number(i + 3), angle = number(i + 4) * kPi / 180;
            const double r = std::clamp(number(i + 5), 0.0, std::min(std::abs(w), std::abs(h)) / 2);
            i += 6;
            const double c = std::cos(angle), s = std::sin(angle);
            const auto at = [&](double x, double y) { return Vec2{corner.x + x * c - y * s, corner.y + x * s + y * c}; };
            Way box;
            box.closed = true;
            if (r <= 0) {
                line(box, at(0, 0), at(0, -h)), line(box, at(0, -h), at(w, -h)), line(box, at(w, -h), at(w, 0)), line(box, at(w, 0), at(0, 0));
            } else {
                line(box, at(0, -r), at(0, -h + r)), turnedArc(box, at(0, -h + r), at(r, -h), 90);
                line(box, at(r, -h), at(w - r, -h)), turnedArc(box, at(w - r, -h), at(w, -h + r), 90);
                line(box, at(w, -h + r), at(w, -r)), turnedArc(box, at(w, -r), at(w - r, 0), 90);
                line(box, at(w - r, 0), at(r, 0)), turnedArc(box, at(r, 0), at(0, -r), 90);
            }
            if (!box.pieces.empty()) ways.push_back(std::move(box));
        } else {
            break;
        }
    }
    finish();
    for (Way& one : ways) {
        const Vec2 a = one.pieces.front().a, b = one.pieces.back().b;
        if (std::abs(a.x - b.x) < 1e-3 && std::abs(a.y - b.y) < 1e-3) one.closed = true;
    }
    return ways;
}

Coord bowOf(const Piece& piece, const Place& place) { return piece.arc ? arcBow(place(piece.a), place(piece.b), place(piece.through)) : 0; }

// The way as corners; a closed one without its first corner at the end again.
std::vector<Point> cornersOf(const Way& way, const Place& place) {
    std::vector<Point> corners;
    for (const Piece& piece : way.pieces) {
        for (Point p : arcPoints(place(piece.a), place(piece.b), bowOf(piece, place))) {
            if (corners.empty() || !(corners.back() == p)) corners.push_back(p);
        }
    }
    while (way.closed && corners.size() > 1 && corners.front() == corners.back()) corners.pop_back();
    return corners;
}

// Closed ways drawn one inside another are shapes with holes (and islands in them): as shapes without holes.
std::vector<std::vector<Point>> shapesOf(const std::vector<Way>& ways, const Place& place) {
    std::vector<std::vector<Point>> rings;
    for (const Way& way : ways) {
        std::vector<Point> ring = cornersOf(way, place);
        if (ring.size() > 1 && ring.front() == ring.back()) ring.pop_back();
        if (ring.size() >= 3) rings.push_back(std::move(ring));
    }
    if (rings.size() < 2) return rings;
    Zone area;
    area.filled = std::move(rings);
    return zoneSurfaces(area);
}

// ---- what is drawn, on the board or in a part -----------------------------------------------------------------

struct Layer {
    enum class Kind { None, Copper, Drawing, Edge, All };   // All: copper on every layer, a hole when it is a shape
    Kind kind = Kind::None;
    int copper = 0;       // 0 the front, -1 the back, 1, 2... inside
    DrawLayer draw = DrawLayer::Silkscreen;
    bool back = false;

    static Layer onCopper(int which) { return {Kind::Copper, which, DrawLayer::Silkscreen, which < 0}; }
    static Layer drawn(DrawLayer layer, bool isBack = false) { return {Kind::Drawing, 0, layer, isBack}; }
    // Seen from a part on the back: its own side is the back.
    Layer turned() const {
        Layer other = *this;
        if (kind == Kind::Copper && copper <= 0) other.copper = -1 - copper;
        other.back = !back;
        return other;
    }
};

Layer standardLayer(int number) {
    switch (number) {
        case 1: return Layer::onCopper(0);
        case 2: return Layer::onCopper(-1);
        case 3: return Layer::drawn(DrawLayer::Silkscreen);
        case 4: return Layer::drawn(DrawLayer::Silkscreen, true);
        case 5: return Layer::drawn(DrawLayer::Paste);
        case 6: return Layer::drawn(DrawLayer::Paste, true);
        case 7: return Layer::drawn(DrawLayer::Mask);
        case 8: return Layer::drawn(DrawLayer::Mask, true);
        case 10: return {Layer::Kind::Edge, 0, DrawLayer::Edge, false};
        case 11: return {Layer::Kind::All, 0, DrawLayer::Edge, false};
        case 12: return Layer::drawn(DrawLayer::Drawings);
        case 13: return Layer::drawn(DrawLayer::Fabrication);
        case 14: return Layer::drawn(DrawLayer::Fabrication, true);
        case 15: return Layer::drawn(DrawLayer::Comments);
        case 99: case 101: return Layer::drawn(DrawLayer::Fabrication);   // the body of the part, its mark
        default: return number >= 21 && number <= 52 ? Layer::onCopper(number - 20) : Layer{};
    }
}

Layer proLayer(int number) {
    switch (number) {
        case 1: return Layer::onCopper(0);
        case 2: return Layer::onCopper(-1);
        case 3: return Layer::drawn(DrawLayer::Silkscreen);
        case 4: return Layer::drawn(DrawLayer::Silkscreen, true);
        case 5: return Layer::drawn(DrawLayer::Mask);
        case 6: return Layer::drawn(DrawLayer::Mask, true);
        case 7: return Layer::drawn(DrawLayer::Paste);
        case 8: return Layer::drawn(DrawLayer::Paste, true);
        case 9: return Layer::drawn(DrawLayer::Fabrication);
        case 10: return Layer::drawn(DrawLayer::Fabrication, true);
        case 11: return {Layer::Kind::Edge, 0, DrawLayer::Edge, false};
        case 12: return {Layer::Kind::All, 0, DrawLayer::Edge, false};
        case 13: return Layer::drawn(DrawLayer::Drawings);
        case 14: return Layer::drawn(DrawLayer::Comments);
        case 48: case 49: return Layer::drawn(DrawLayer::Fabrication);   // the body of the part, its mark
        default: return number >= 15 && number <= 46 ? Layer::onCopper(number - 14) : Layer{};
    }
}

struct CopperShape {
    int layer = 0;                // as Layer::copper; kEveryLayer: on all
    std::string net;
    std::vector<Point> outline;   // a filled shape; empty: a stroke
    Point a, b;
    Coord bow = 0, width = 0;
};
constexpr int kEveryLayer = 1000;

struct KeptFree {
    int layer = 0;                // as above
    std::vector<Point> outline;
    bool copper = true, tracks = false, vias = false, parts = false;
};

// Things drawn, in the coordinates of the board or of a part (seen from the front, on its own side).
struct Drawn {
    std::vector<FootprintGraphic> graphics;
    std::vector<CopperShape> copper;
    std::vector<KeptFree> areas;
    std::vector<std::pair<Point, Point>> edge;
    std::vector<std::vector<Point>> rings;

    void stroke(const std::vector<Way>& ways, const Layer& layer, Coord width, const std::string& net, const Place& place) {
        for (const Way& way : ways) {
            if (layer.kind == Layer::Kind::Edge && way.radius > 0) {
                rings.push_back(cornersOf(way, place));
                continue;
            }
            if (layer.kind == Layer::Kind::Drawing && way.radius > 0) {
                FootprintGraphic circle;
                circle.kind = FootprintGraphic::Kind::Circle;
                circle.a = place(way.centre);
                const Point on = place({way.centre.x + way.radius, way.centre.y});
                circle.radius = toCoord(std::hypot(static_cast<double>(on.x - circle.a.x), static_cast<double>(on.y - circle.a.y)));
                put(circle, layer, width);
                continue;
            }
            for (const Piece& piece : way.pieces) {
                const Point a = place(piece.a), b = place(piece.b);
                const Coord bow = bowOf(piece, place);
                if (a == b) continue;
                if (layer.kind == Layer::Kind::Edge) {
                    const std::vector<Point> run = arcPoints(a, b, bow);
                    for (std::size_t i = 1; i < run.size(); ++i) edge.emplace_back(run[i - 1], run[i]);
                } else if (layer.kind == Layer::Kind::Copper || layer.kind == Layer::Kind::All) {
                    copper.push_back({layer.kind == Layer::Kind::All ? kEveryLayer : layer.copper, net, {}, a, b, bow, width});
                } else if (layer.kind == Layer::Kind::Drawing) {
                    FootprintGraphic graphic;
                    graphic.kind = bow != 0 ? FootprintGraphic::Kind::Arc : FootprintGraphic::Kind::Line;
                    graphic.a = a;
                    graphic.b = b;
                    graphic.radius = bow;
                    put(graphic, layer, width);
                }
            }
        }
    }

    void fill(const std::vector<Way>& ways, const Layer& layer, const std::string& net, const Place& place) {
        if (layer.kind == Layer::Kind::None) return;
        if (layer.kind == Layer::Kind::Edge || layer.kind == Layer::Kind::All) {
            // A shape on all layers is cut out of the board.
            for (const Way& way : ways) {
                std::vector<Point> ring = cornersOf(way, place);
                if (ring.size() > 1 && ring.front() == ring.back()) ring.pop_back();
                if (ring.size() >= 3) rings.push_back(std::move(ring));
            }
            return;
        }
        for (std::vector<Point>& shape : shapesOf(ways, place)) {
            if (layer.kind == Layer::Kind::Copper) {
                copper.push_back({layer.copper, net, std::move(shape), {}, {}, 0, 0});
            } else {
                FootprintGraphic graphic;
                graphic.kind = FootprintGraphic::Kind::Polygon;
                graphic.points = std::move(shape);
                graphic.filled = layer.draw != DrawLayer::Fabrication && layer.draw != DrawLayer::Drawings && layer.draw != DrawLayer::Comments;
                put(graphic, layer, graphic.filled ? 0 : 50'000);
            }
        }
    }

    void put(FootprintGraphic graphic, const Layer& layer, Coord width) {
        graphic.layer = layer.draw;
        graphic.back = layer.back;
        graphic.width = width;
        graphics.push_back(std::move(graphic));
    }
};

// A text that begins (align -1), stands around (0) or ends (1) at a place. It is put down by its middle, so that it
// stays where it is when it is turned to be read.
// Signs neither lettering has (Chinese, Japanese, Korean).
bool beyondLetterings(const std::string& text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c >= 0xE3 && c <= 0xED) return true;                       // U+3000 to U+DFFF
        if (c == 0xE2 && i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) >= 0xBA) return true;   // from U+2E80
        if (c >= 0xF0) return true;
    }
    return false;
}

struct Lettering {
    std::string text;
    Point at;
    Coord size = 0, pen = 0;
    double rotation = 0;
    int align = -1, valign = -1;
};

FootprintGraphic textGraphic(const Lettering& given, const std::string& written, const Layer& layer) {
    FootprintGraphic graphic;
    graphic.kind = FootprintGraphic::Kind::Text;
    graphic.text = given.text;
    graphic.layer = layer.draw;
    graphic.back = layer.back;
    graphic.size = std::max<Coord>(given.size, 100'000);
    graphic.width = std::max<Coord>(given.pen, 0);
    graphic.rotation = std::fmod(std::fmod(given.rotation, 360) + 360, 360);
    const int lines = 1 + static_cast<int>(std::count(written.begin(), written.end(), '\n'));
    Coord across = textWidth(written, graphic.size);
    if (beyondLetterings(written)) {
        // Written in a font of this machine that has those signs, where there is one.
        graphic.font = core::outlineFontWith(written);
        if (!graphic.font.empty()) {
            Coord low = kFurthest, high = -kFurthest;
            for (const auto& [from, to] : core::outlineTextStrokes(written, graphic.font, {}, graphic.size)) low = std::min({low, from.x, to.x}), high = std::max({high, from.x, to.x});
            if (high > low) across = high - low;
        }
    }
    const double wide = static_cast<double>(across) / 2 * -given.align * (layer.back ? -1 : 1);
    const double high = static_cast<double>(graphic.size) * (1 + 1.6 * (lines - 1)) / 2 * -given.valign;
    const double angle = graphic.rotation * kPi / 180;
    graphic.a = {given.at.x + toCoord(wide * std::cos(angle) - high * std::sin(angle)), given.at.y + toCoord(wide * std::sin(angle) + high * std::cos(angle))};
    return graphic;
}

// ---- the board put together -------------------------------------------------------------------------------------

struct BoardMaker {
    Board& board;
    Note note;
    std::set<int> inner;               // the inner layers the file uses, 1, 2, ...
    std::vector<int> order;            // of the inner layers
    std::vector<std::pair<Point, Point>> edge;
    std::vector<std::vector<Point>> rings;
    std::set<std::string> references;

    void layersDone() {
        order.assign(inner.begin(), inner.end());
        // A board has its copper in pairs.
        for (int more = 1; order.size() % 2 != 0; ++more) {
            if (!inner.count(more)) order.push_back(more), inner.insert(more);
        }
        std::sort(order.begin(), order.end());
        board.copperLayers = 2 + static_cast<int>(order.size());
    }
    int index(int copper) const {
        if (copper == 0) return 0;
        if (copper < 0) return board.copperLayers - 1;
        const auto found = std::find(order.begin(), order.end(), copper);
        return found == order.end() ? -1 : 1 + static_cast<int>(found - order.begin());
    }
    int net(const std::string& name) { return name.empty() ? 0 : board.addNet(name); }

    std::string freeName(const std::string& letters) {
        for (int i = 1;; ++i) {
            const std::string name = letters + std::to_string(i);
            if (references.insert(name).second) return name;
        }
    }

    // Copper drawn in a part is of the net of the pad it lies on.
    int netUnder(const Footprint& part, const CopperShape& shape, int layer, const std::vector<Point>& at) const {
        std::vector<Vec2> corners;
        for (Point p : at) corners.push_back(toVec(p));
        const Shape drawn = shape.outline.empty() ? Shape::capsule(corners.front(), corners.back(), static_cast<double>(shape.width) / 2) : Shape::polygon(corners);
        for (const Pad& pad : part.pads) {
            if (pad.net == 0 || pad.type == PadType::Mechanical) continue;
            if (pad.type == PadType::Smd && padLayer(board, part, pad) != layer) continue;
            std::vector<Vec2> room;
            for (Point p : padCorners(part, pad)) room.push_back(toVec(p));
            if (distance(drawn, Shape::polygon(room)) <= 0) return pad.net;
        }
        return 0;
    }

    void take(const Drawn& drawn, const Footprint* part) {
        const auto place = [&](Point p) { return part ? footprintPoint(*part, p) : p; };
        const bool back = part && part->side == Side::Back;
        for (const auto& [a, b] : drawn.edge) edge.emplace_back(place(a), place(b));
        for (std::vector<Point> ring : drawn.rings) {
            for (Point& p : ring) p = place(p);
            rings.push_back(std::move(ring));
        }
        for (const CopperShape& shape : drawn.copper) {
            std::vector<int> layers;
            if (shape.layer == kEveryLayer) {
                for (int i = 0; i < board.copperLayers; ++i) layers.push_back(i);
            } else {
                layers = {index(back && shape.layer <= 0 ? -1 - shape.layer : shape.layer)};
            }
            std::vector<Point> at = shape.outline.empty() ? std::vector<Point>{shape.a, shape.b} : shape.outline;
            for (Point& p : at) p = place(p);
            for (int layer : layers) {
                if (layer < 0) continue;
                int number = net(shape.net);
                if (number == 0 && part) number = netUnder(*part, shape, layer, at);
                if (shape.outline.empty()) {
                    Track track;
                    track.net = number;
                    track.layer = layer;
                    track.a = at[0];
                    track.b = at[1];
                    track.bow = back ? -shape.bow : shape.bow;
                    track.width = std::max<Coord>(shape.width, 1000);
                    board.tracks.push_back(track);
                } else {
                    Zone zone;
                    zone.net = number;
                    zone.layer = layer;
                    zone.outline = at;
                    zone.minWidth = fromMm(0.1);
                    zone.keepIslands = true;
                    zone.solid = true;
                    zone.priority = 2000;   // poured copper of other nets goes around it
                    board.zones.push_back(zone);
                }
            }
        }
        for (const KeptFree& area : drawn.areas) {
            Keepout keepout;
            keepout.layer = area.layer == kEveryLayer ? -1 : index(back && area.layer <= 0 ? -1 - area.layer : area.layer);
            keepout.outline = area.outline;
            for (Point& p : keepout.outline) p = place(p);
            keepout.copper = area.copper || area.tracks || area.vias;
            keepout.tracks = area.tracks;
            keepout.vias = area.vias;
            keepout.parts = area.parts;
            if (keepout.outline.size() >= 3 && (keepout.copper || keepout.parts)) board.keepouts.push_back(keepout);
        }
        if (!part) board.drawings.insert(board.drawings.end(), drawn.graphics.begin(), drawn.graphics.end());
    }

    void done(KicadProjectReport* report, bool teardrops) {
        const auto area = [](const std::vector<Point>& r) {
            double sum = 0;
            for (std::size_t i = 0; i < r.size(); ++i) {
                const Point p = r[i], q = r[(i + 1) % r.size()];
                sum += static_cast<double>(p.x) * static_cast<double>(q.y) - static_cast<double>(q.x) * static_cast<double>(p.y);
            }
            return std::abs(sum) / 2;
        };
        // An outline drawn twice over itself is one.
        std::set<std::array<Coord, 4>> known;
        edge.erase(std::remove_if(edge.begin(), edge.end(), [&](std::pair<Point, Point>& piece) {
            Point a = piece.first, b = piece.second;
            if (b.x < a.x || (b.x == a.x && b.y < a.y)) std::swap(a, b);
            return !known.insert({a.x / 1000, a.y / 1000, b.x / 1000, b.y / 1000}).second;
        }), edge.end());
        std::vector<std::vector<Point>> drawn;
        if (!ringsOf(edge, 20'000, drawn)) {
            // Lines drawn without quite meeting: their ends are joined when that gives a larger board.
            const auto largest = [&](const std::vector<std::vector<Point>>& of) {
                double most = 0;
                for (const auto& ring : of) most = std::max(most, area(ring));
                return most;
            };
            std::vector<std::pair<Point, Point>> joined = edge;
            const std::vector<std::pair<Point, Point>> bridges = bridgesOf(edge, 20'000, 3'000'000);
            joined.insert(joined.end(), bridges.begin(), bridges.end());
            std::vector<std::vector<Point>> wider;
            const bool whole = ringsOf(joined, 20'000, wider);
            if (largest(wider) > largest(drawn)) {
                drawn = std::move(wider);
                note("The lines of the board outline did not meet: their ends were joined.");
                if (!whole) note("A part of the board outline is not a closed line and was left out.");
            } else {
                note("A part of the board outline is not a closed line and was left out.");
            }
        }
        rings.insert(rings.end(), drawn.begin(), drawn.end());
        rings.erase(std::remove_if(rings.begin(), rings.end(), [&](const auto& ring) { return ring.size() < 3 || area(ring) < 1e10; }), rings.end());
        std::stable_sort(rings.begin(), rings.end(), [&](const auto& a, const auto& b) { return area(a) > area(b); });
        // The same opening drawn twice is one.
        rings.erase(std::unique(rings.begin(), rings.end()), rings.end());
        board.outline = rings.empty() ? std::vector<Point>{} : rings.front();
        board.cutouts.clear();
        for (std::size_t i = 1; i < rings.size(); ++i) {
            if (insidePolygon(toVec(rings[i].front()), board.outline) || insidePolygon(toVec(rings[i][rings[i].size() / 2]), board.outline)) {
                board.cutouts.push_back(rings[i]);
            } else {
                note("The file holds more than one board outline: the largest was taken.");
            }
        }
        if (rings.empty()) note("The board has no outline.");

        // The lower left corner of the board is the origin.
        Coord x = 0, y = 0;
        if (!board.outline.empty()) {
            x = board.outline.front().x, y = board.outline.front().y;
            for (Point p : board.outline) x = std::min(x, p.x), y = std::min(y, p.y);
        }
        const auto shift = [&](Point& p) { p = {p.x - x, p.y - y}; };
        const auto all = [&](std::vector<Point>& points) { for (Point& p : points) shift(p); };
        all(board.outline);
        for (auto& cut : board.cutouts) all(cut);
        for (Footprint& part : board.footprints) shift(part.position);
        for (Track& track : board.tracks) shift(track.a), shift(track.b);
        for (Via& via : board.vias) shift(via.position);
        for (Zone& zone : board.zones) all(zone.outline);
        for (Keepout& keepout : board.keepouts) all(keepout.outline);
        for (RuleArea& own : board.ruleAreas) all(own.outline);
        for (FootprintGraphic& graphic : board.drawings) shift(graphic.a), shift(graphic.b), all(graphic.points);

        // What the board has must be allowed on it.
        Rules& rules = board.rules;
        for (const Track& track : board.tracks) rules.minTrackWidth = std::min(rules.minTrackWidth, track.width);
        for (const Via& via : board.vias) {
            rules.minViaDiameter = std::min(rules.minViaDiameter, via.diameter);
            rules.minViaDrill = std::min(rules.minViaDrill, via.drill);
            rules.minHole = std::min(rules.minHole, via.drill);
            rules.minAnnularRing = std::min(rules.minAnnularRing, std::max<Coord>(0, (via.diameter - via.drill) / 2));
        }
        if (report) {
            report->footprints += static_cast<int>(board.footprints.size());
            report->tracks += static_cast<int>(board.tracks.size());
            report->vias += static_cast<int>(board.vias.size());
            report->zones += static_cast<int>(board.zones.size());
        }
        if (teardrops) {
            addTeardrops(board);
            board.teardrops = true;
            note("Teardrops were laid anew.");
        }
        fillZones(board);
    }
};

void setPadShape(Pad& pad, const std::string& shape) {
    if (shape == "RECT") {
        pad.shape = PadShape::Rect;
    } else {   // ELLIPSE, OVAL, and what may come
        pad.shape = pad.width == pad.height ? PadShape::Circle : PadShape::Oval;
    }
}

// The middle of a shape given by its corners, and the shape around it.
void setPadOutline(Pad& pad, std::vector<Point> corners) {
    Point low = corners.front(), high = low;
    for (Point p : corners) low = {std::min(low.x, p.x), std::min(low.y, p.y)}, high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    for (Point& p : corners) p = {p.x - pad.offset.x, p.y - pad.offset.y};
    pad.shape = PadShape::Polygon;
    pad.rotation = 0;
    pad.width = high.x - low.x;
    pad.height = high.y - low.y;
    pad.outline = std::move(corners);
}

double wholeTurn(double degrees) {
    const double angle = std::fmod(std::fmod(degrees, 360) + 360, 360);
    return angle > 359.9999 ? 0 : angle;
}

// ---- a board of EasyEDA Standard ----------------------------------------------------------------------------------

// The document itself: some files wrap it ("dataStr", as text or not; "result" of the server).
json standardDocument(json file) {
    for (int depth = 0; depth < 4; ++depth) {
        if (!file.is_object() || file.contains("shape") || file.contains("schematics")) return file;
        const char* inside = file.contains("dataStr") ? "dataStr" : file.contains("result") ? "result" : nullptr;
        if (!inside) return file;
        json next = file[inside];
        if (next.is_string()) next = parsed(next.get<std::string>(), "the drawing");
        file = std::move(next);
    }
    return file;
}

// 1 a sheet, 3 a board, 5 a schematic; 0: something else.
int standardKind(const json& document) {
    if (!document.is_object()) return 0;
    if (document.contains("schematics")) return 5;
    if (!document.contains("shape")) return 0;
    const json& head = childOf(document, "head");
    const std::string kind = head.is_string() ? Record(head.get<std::string>())[0] : textAt(head, "docType");
    return std::atoi(kind.c_str());
}

std::vector<std::string> shapesIn(const json& document) {
    std::vector<std::string> shapes;
    const json& list = childOf(document, "shape");
    if (list.is_array()) {
        for (const json& one : list) if (one.is_string()) shapes.push_back(one.get<std::string>());
    }
    return shapes;
}

class StandardBoard {
public:
    StandardBoard(const json& file, Board& into, const Note& say) : document(file), make{into, say, {}, {}, {}, {}, {}}, note(say) {}

    void read(KicadProjectReport* report) {
        const json& head = childOf(document, "head");
        if (head.is_string()) {
            const Record fields(head.get<std::string>());
            origin = {fields.number(2), fields.number(3)};
        } else {
            origin = {numberAt(head, "x"), numberAt(head, "y")};
        }
        const std::vector<std::string> shapes = shapesIn(document);
        layers(shapes);
        rules();
        // The references first: holes and single pads get names of their own that no part has.
        for (const std::string& shape : shapes) {
            if (!startsWith(shape, "LIB~")) continue;
            const std::size_t at = shape.find("#@$TEXT~P~");
            if (at != std::string::npos) make.references.insert(Record(shape.substr(at + 3, shape.find("#@$", at + 3) - at - 3))[10]);
        }
        const Place place = [this](Vec2 p) { return absolute(p); };
        Drawn drawn;
        for (const std::string& shape : shapes) {
            if (startsWith(shape, "LIB~")) {
                part(shape);
            } else {
                element(shape, drawn, place, nullptr);
            }
        }
        make.take(drawn, nullptr);
        planes();
        make.done(report, false);
    }

private:
    const json& document;
    BoardMaker make;
    Note note;
    Vec2 origin{};
    std::vector<std::pair<int, std::string>> planeNets;   // inner layers that are a plane of one net

    static Coord size(double value) { return checkedCoord(value * kTenMil); }
    Point absolute(Vec2 p) const { return {checkedCoord((p.x - origin.x) * kTenMil), checkedCoord((origin.y - p.y) * kTenMil)}; }

    void layers(const std::vector<std::string>& shapes) {
        const json& list = childOf(document, "layers");
        std::vector<std::string> given;
        if (list.is_array()) {
            for (const json& one : list) given.push_back(textOf(one));
        }
        for (const std::string& one : given) {
            const Record layer(one);
            const Layer which = standardLayer(std::atoi(layer[0].c_str()));
            if (which.kind != Layer::Kind::Copper || which.copper <= 0 || layer[3] != "true" || layer[5] != "true") continue;
            make.inner.insert(which.copper);
            if (lower(layer[7]) == "plane" && !layer[8].empty()) planeNets.emplace_back(which.copper, layer[8]);
        }
        for (const std::string& shape : shapes) {
            const Record fields(shape.substr(0, 60));
            const std::size_t at = fields[0] == "TRACK" || fields[0] == "ARC" || fields[0] == "COPPERAREA" ? 2 : fields[0] == "SOLIDREGION" ? 1 : 0;
            if (at == 0) continue;
            const Layer which = standardLayer(std::atoi(fields[at].c_str()));
            if (which.kind == Layer::Kind::Copper && which.copper > 0) make.inner.insert(which.copper);
        }
        make.layersDone();
    }

    void rules() {
        const json& given = childOf(document, "DRCRULE");
        if (!given.is_object()) return;
        const auto into = [&](const json& rule, Coord& clearance, Coord& width, Coord& diameter, Coord& drill) {
            if (const double value = numberAt(rule, "clearance"); value > 0) clearance = size(value);
            if (const double value = numberAt(rule, "trackWidth"); value > 0) width = size(value);
            if (const double value = numberAt(rule, "viaHoleDiameter"); value > 0) diameter = size(value);
            if (const double value = numberAt(rule, "viaHoleD", numberAt(rule, "viaHoleDrill")); value > 0) drill = size(value);
            if (drill >= diameter) drill = diameter / 2;
        };
        Rules& rules = make.board.rules;
        into(childOf(given, "Default"), rules.clearance, rules.trackWidth, rules.viaDiameter, rules.viaDrill);
        // Rules of their own for some nets become net classes.
        const json& nets = childOf(given, "nets");
        for (const auto& [name, rule] : given.items()) {
            if (name == "Default" || !rule.is_object() || !rule.contains("trackWidth")) continue;
            NetClass netClass;
            netClass.name = name;
            into(rule, netClass.clearance, netClass.trackWidth, netClass.viaDiameter, netClass.viaDrill);
            if (nets.is_object()) {
                for (const auto& [net, used] : nets.items()) if (textOf(used) == name) netClass.patterns.push_back(net);
            }
            if (!netClass.patterns.empty()) rules.classes.push_back(netClass);
        }
        note("The design rules came over from the board.");
    }

    void planes() {
        for (const auto& [layer, name] : planeNets) {
            Zone zone;
            zone.net = make.net(name);
            zone.layer = make.index(layer);
            zone.padConnection = Zone::PadConnection::Thermal;
            zone.name = name;
            make.board.zones.push_back(zone);   // no outline: the whole board
        }
    }

    // A part: everything in it stands where it is on the board; it is taken back into the coordinates of the part.
    void part(const std::string& text) {
        const std::vector<std::string> shapes = split(text, "#@$");
        const Record head(shapes[0]);
        const std::map<std::string, std::string> given = parameters(head[3]);
        Footprint footprint;
        footprint.position = absolute(head.at(1));
        footprint.rotation = wholeTurn(head.number(4));
        footprint.side = head[7] == "2" ? Side::Back : Side::Front;
        footprint.locked = head[9] == "1";
        const auto package = given.find("package");
        footprint.name = package == given.end() ? std::string() : package->second;
        footprint.fields = partFields(given);
        const double angle = -footprint.rotation * kPi / 180, c = std::cos(angle), s = std::sin(angle);
        const Place place = [&](Vec2 p) {
            const Point at = absolute(p);
            const double dx = static_cast<double>(at.x - footprint.position.x), dy = static_cast<double>(at.y - footprint.position.y);
            const double x = dx * c - dy * s, y = dx * s + dy * c;
            return Point{toCoord(footprint.side == Side::Back ? -x : x), toCoord(y)};
        };
        Drawn drawn;
        for (std::size_t i = 1; i < shapes.size(); ++i) element(shapes[i], drawn, place, &footprint);
        if (footprint.reference.empty() || footprint.reference == "undefined") footprint.reference = make.freeName(footprint.pads.empty() ? "LOGO" : "X");
        if (footprint.name.empty()) footprint.name = footprint.value.empty() ? footprint.reference : footprint.value;
        for (FootprintGraphic& graphic : drawn.graphics) {
            // Lines left metres away from the part by a slip of whoever drew it.
            const auto lost = [](Point p) { return std::abs(p.x) > 500'000'000 || std::abs(p.y) > 500'000'000; };
            if (lost(graphic.a) || lost(graphic.b) || std::any_of(graphic.points.begin(), graphic.points.end(), lost)) {
                note("Lines drawn far away from their part were left out.");
                continue;
            }
            footprint.graphics.push_back(std::move(graphic));
        }
        // Vias in a part belong to the pad they are in.
        make.take(drawn, &footprint);
        if (footprint.pads.empty()) {
            // Only something drawn (a logo, a frame): on the board itself.
            for (const FootprintGraphic& graphic : footprint.graphics) {
                if (graphic.kind == FootprintGraphic::Kind::Text && startsWith(graphic.text, "${")) continue;
                FootprintGraphic free = graphic;
                free.a = footprintPoint(footprint, graphic.a);
                free.b = footprintPoint(footprint, graphic.b);
                for (Point& p : free.points) p = footprintPoint(footprint, p);
                free.back = onBack(footprint, graphic);
                if (free.kind == FootprintGraphic::Kind::Arc && footprint.side == Side::Back) free.radius = -free.radius;
                if (free.kind == FootprintGraphic::Kind::Text) free.rotation = wholeTurn(footprint.rotation + (footprint.side == Side::Back ? -graphic.rotation : graphic.rotation));
                make.board.drawings.push_back(std::move(free));
            }
            return;
        }
        make.board.footprints.push_back(std::move(footprint));
    }

    void lettering(const Record& fields, Drawn& drawn, const Place& place, Footprint* part) {
        const std::string kind = fields[1];
        std::string text = plainText(fields[10]);
        if (text.empty()) return;
        if (part && kind == "P") part->reference = text;
        if (part && kind == "N") part->value = text;
        if (fields[12] == "none") return;
        Layer layer = standardLayer(std::atoi(fields[7].c_str()));
        const bool flipped = part && part->side == Side::Back;
        if (flipped) layer = layer.turned();
        if (layer.kind == Layer::Kind::None || layer.kind == Layer::Kind::Edge || layer.kind == Layer::Kind::All) return;
        const std::vector<Way> strokes = svgWays(fields[11]);
        const Coord pen = size(fields.number(4));
        // Letters in copper, and those no lettering here has, are drawn as EasyEDA drew them.
        const bool own = part && (kind == "P" || kind == "N");
        if (layer.kind == Layer::Kind::Copper || (!own && beyondLetterings(text))) {
            if (strokes.empty()) {
                note("A text with signs the letterings of ctrlBOARD do not have was left out.");
                return;
            }
            const bool shapes = std::all_of(strokes.begin(), strokes.end(), [](const Way& way) { return way.closed; });
            if (shapes) drawn.fill(strokes, layer, {}, place); else drawn.stroke(strokes, layer, std::max<Coord>(pen, 50'000), {}, place);
            return;
        }
        Lettering letters;
        letters.text = own ? (kind == "P" ? "${REFERENCE}" : "${VALUE}") : text;
        letters.at = place(fields.at(2));
        letters.size = size(fields.number(9) * 0.955);   // the height of a capital of its lettering
        letters.pen = pen;
        const double turn = fields.number(5);
        letters.rotation = part ? (flipped ? part->rotation - turn : turn - part->rotation) : turn;
        if (!strokes.empty()) {
            // Where the drawn letters really stand: their middle, taken from their strokes.
            Point low{kFurthest, kFurthest}, high{-kFurthest, -kFurthest};
            const double angle = -letters.rotation * kPi / 180, c = std::cos(angle), s = std::sin(angle);
            const auto turned = [](Point p, double cosine, double sine) {
                return Point{toCoord(static_cast<double>(p.x) * cosine - static_cast<double>(p.y) * sine), toCoord(static_cast<double>(p.x) * sine + static_cast<double>(p.y) * cosine)};
            };
            for (const Way& way : strokes) {
                for (Point p : cornersOf(way, place)) {
                    const Point q = turned({p.x - letters.at.x, p.y - letters.at.y}, c, s);
                    low = {std::min(low.x, q.x), std::min(low.y, q.y)}, high = {std::max(high.x, q.x), std::max(high.y, q.y)};
                }
            }
            if (low.x <= high.x && text.find('\n') == std::string::npos) {
                const Point middle = turned({(low.x + high.x) / 2, 0}, c, -s);
                letters.at = {letters.at.x + middle.x, letters.at.y + middle.y};
                letters.align = 0;
            }
        }
        drawn.graphics.push_back(textGraphic(letters, text, layer));
    }

    void pad(const Record& fields, const Place& place, Footprint& part) {
        const int number = std::atoi(fields[6].c_str());
        const bool flipped = part.side == Side::Back;
        Layer layer = standardLayer(number);
        if (flipped) layer = layer.turned();
        Pad made;
        made.name = fields[8];
        made.offset = place(fields.at(2));
        made.width = size(std::abs(fields.number(4)));
        made.height = size(std::abs(fields.number(5)));
        const double turn = fields.number(11);
        made.rotation = wholeTurn(flipped ? part.rotation - turn : turn - part.rotation);
        const Coord drill = size(2 * std::abs(fields.number(9))), slot = size(std::abs(fields.number(13)));
        const bool plated = fields[15] != "N";
        if (layer.kind == Layer::Kind::All || drill > 0) {
            made.type = plated ? PadType::ThroughHole : PadType::Mechanical;
            made.drill = drill;
            if (slot > drill) {
                // The slot lies along the longer side of the pad.
                if (made.width < made.height) made.drillHeight = slot; else made.drill = slot, made.drillHeight = drill;
            }
        } else if (layer.kind == Layer::Kind::Copper) {
            made.opposite = layer.copper < 0;
        } else {
            note("Pads on layers without copper were left out.");
            return;
        }
        const std::string& shape = fields[1];
        if (shape == "POLYGON") {
            const std::vector<Point> corners = cornersOf(pointsWay(fields[10]), place);
            if (corners.size() >= 3) setPadOutline(made, corners); else setPadShape(made, "RECT");
        } else {
            setPadShape(made, shape);
        }
        if (made.type == PadType::Mechanical && !padSlot(made)) made.shape = PadShape::Circle, made.width = made.height = made.drill;
        if (made.width <= 0 || made.height <= 0) {
            if (made.drill <= 0) {
                note("Pads without a size were left out.");
                return;
            }
            made.width = std::max(made.width, made.drill), made.height = std::max(made.height, made.drillHeight > 0 ? made.drillHeight : made.drill);
        }
        if (made.type != PadType::Mechanical) made.net = make.net(fields[7]);
        if (const double paste = fields.number(17); paste != 0 && made.type == PadType::Smd) {
            made.pasteShrink = -size(paste);
            if (2 * *made.pasteShrink >= std::min(made.width, made.height)) made.pasteShrink.reset(), made.noPaste = true;
        }
        if (!fields[18].empty()) {
            const Coord mask = std::max(size(fields.number(18)), -std::min(made.width, made.height) / 2);
            if (mask != make.board.rules.maskExpansion) made.maskExpansion = mask;
        }
        part.pads.push_back(std::move(made));
    }

    void element(const std::string& text, Drawn& drawn, const Place& place, Footprint* part) {
        const Record fields(text);
        const std::string& kind = fields[0];
        const bool flipped = part && part->side == Side::Back;
        const auto layerAt = [&](std::size_t i) {
            const Layer layer = standardLayer(std::atoi(fields[i].c_str()));
            return flipped ? layer.turned() : layer;
        };
        if (kind == "TRACK") {
            drawn.stroke({pointsWay(fields[4])}, layerAt(2), size(fields.number(1)), fields[3], place);
        } else if (kind == "ARC") {
            drawn.stroke(svgWays(fields[4]), layerAt(2), size(fields.number(1)), fields[3], place);
        } else if (kind == "CIRCLE") {
            const Layer layer = layerAt(5);
            // On the layer of the body (a dot at pin 1) and elsewhere: a circle with a line of its width.
            drawn.stroke({circleWay(fields.at(1), fields.number(3))}, layer, size(fields.number(4)), fields[8], place);
        } else if (kind == "RECT") {
            const Vec2 a = fields.at(1);
            const double w = fields.number(3), h = fields.number(4);
            Way box;
            box.closed = true;
            line(box, a, {a.x + w, a.y}), line(box, {a.x + w, a.y}, {a.x + w, a.y + h}), line(box, {a.x + w, a.y + h}, {a.x, a.y + h}), line(box, {a.x, a.y + h}, a);
            const Layer layer = layerAt(5);
            if (box.pieces.empty()) return;
            if (fields[9] == "none" || layer.kind == Layer::Kind::Edge) drawn.stroke({box}, layer, size(fields.number(8)), fields[11], place);
            else drawn.fill({box}, layer, fields[11], place);
        } else if (kind == "SOLIDREGION") {
            const std::vector<Way> ways = svgWays(fields[3]);
            const Layer layer = layerAt(1);
            const std::string use = lower(fields[4]);
            if (use == "cutout") {
                // Poured copper stays out of it, tracks do not.
                for (std::vector<Point>& shape : shapesOf(ways, place)) {
                    drawn.areas.push_back({layer.kind == Layer::Kind::Copper ? layer.copper : kEveryLayer, std::move(shape), true, false, false, false});
                }
            } else if (use == "npth" || use == "cutout-board") {
                drawn.fill(ways, {Layer::Kind::All, 0, DrawLayer::Edge, false}, {}, place);
            } else {
                drawn.fill(ways, layer, fields[2], place);
            }
        } else if (kind == "COPPERAREA") {
            area(fields, place, part, flipped);
        } else if (kind == "VIA") {
            const Coord diameter = size(fields.number(3)), drill = size(2 * fields.number(5));
            if (diameter <= 0) return;
            if (part) {
                Pad via;
                via.type = PadType::ThroughHole;
                via.shape = PadShape::Circle;
                via.offset = place(fields.at(1));
                via.width = via.height = diameter;
                via.drill = drill;
                via.net = make.net(fields[4]);
                part->pads.push_back(via);
                return;
            }
            Via via;
            via.position = place(fields.at(1));
            via.diameter = diameter;
            via.drill = drill;
            via.net = make.net(fields[4]);
            make.board.vias.push_back(via);
        } else if (kind == "HOLE") {
            Pad hole;
            hole.type = PadType::Mechanical;
            hole.shape = PadShape::Circle;
            hole.drill = hole.width = hole.height = size(2 * fields.number(3));
            if (hole.drill <= 0) return;
            if (part) {
                hole.offset = place(fields.at(1));
                part->pads.push_back(hole);
                return;
            }
            Footprint alone;
            alone.reference = make.freeName("H");
            alone.name = "Hole";
            alone.position = place(fields.at(1));
            alone.pads.push_back(hole);
            make.board.footprints.push_back(alone);
        } else if (kind == "PAD") {
            if (part) return pad(fields, place, *part);
            Footprint alone;
            alone.name = "Pad";
            alone.position = place(fields.at(2));
            const Place local = [&](Vec2 p) {
                const Point at = place(p);
                return Point{at.x - alone.position.x, at.y - alone.position.y};
            };
            pad(fields, local, alone);
            if (alone.pads.empty()) return;
            alone.reference = make.freeName("PAD");
            if (alone.pads[0].opposite) {
                // A pad on the back is a part on the back.
                alone.side = Side::Back;
                Pad& made = alone.pads[0];
                made.opposite = false;
                made.rotation = wholeTurn(-made.rotation);
                for (Point& p : made.outline) p.x = -p.x;
            }
            make.board.footprints.push_back(alone);
        } else if (kind == "TEXT") {
            lettering(fields, drawn, place, part);
        } else if (kind == "SVGNODE") {
            const json node = json::parse(text.substr(8), nullptr, false);
            if (node.is_object()) picture(node, drawn, place, flipped);
        } else if (kind == "DIMENSION") {
            drawn.stroke(svgWays(fields[2]), layerAt(1), 100'000, {}, place);
            note("Dimensions came over as drawn lines.");
        } else if (kind == "PROTRACTOR") {
            note("Angles written on the board were left out.");
        } else if (kind == "PLANEZONE") {
            note("The zones of inner planes were left out: draw them as poured copper.");
        }
    }

    void picture(const json& node, Drawn& drawn, const Place& place, bool flipped) {
        const json& attributes = childOf(node, "attrs");
        std::string number = textAt(node, "layerid");
        if (number.empty()) number = textAt(attributes, "layerid");
        if (number == "19" || textAt(attributes, "c_etype") == "outline3D") return;   // the 3D model
        const std::string path = textAt(attributes, "d");
        if (!path.empty()) {
            Layer layer = standardLayer(std::atoi(number.c_str()));
            if (flipped) layer = layer.turned();
            drawn.fill(svgWays(path), layer, {}, place);
        }
        const json& children = childOf(node, "childNodes");
        if (children.is_array()) {
            for (json child : children) {
                if (!child.is_object()) continue;
                if (textAt(child, "layerid").empty() && textAt(childOf(child, "attrs"), "layerid").empty()) child["layerid"] = number;
                picture(child, drawn, place, flipped);
            }
        }
    }

    void area(const Record& fields, const Place& place, const Footprint* part, bool flipped) {
        Layer layer = standardLayer(std::atoi(fields[2].c_str()));
        if (flipped) layer = layer.turned();
        if (layer.kind != Layer::Kind::Copper) return;
        const std::string style = lower(fields[6]);
        if (style == "none") {
            note("Copper areas that are not filled were left out.");
            return;
        }
        for (const Way& way : svgWays(fields[4])) {
            Zone zone;
            zone.outline = cornersOf(way, place);
            if (zone.outline.size() > 1 && zone.outline.front() == zone.outline.back()) zone.outline.pop_back();
            if (zone.outline.size() < 3) continue;
            if (part) for (Point& p : zone.outline) p = footprintPoint(*part, p);
            zone.layer = make.index(flipped && layer.copper <= 0 ? -1 - layer.copper : layer.copper);
            if (zone.layer < 0) continue;
            zone.net = make.net(fields[3]);
            zone.minWidth = std::max(size(fields.number(1)), fromMm(0.1));
            zone.clearance = std::max<Coord>(0, size(fields.number(5)));
            zone.padConnection = lower(fields[8]) == "direct" ? Zone::PadConnection::Solid : Zone::PadConnection::Thermal;
            if (zone.clearance > 0) zone.thermalGap = zone.clearance;
            zone.spokeWidth = std::max(size(fields.number(18)), std::max(zone.minWidth, fromMm(0.2)));
            zone.keepIslands = lower(fields[9]) == "yes";
            zone.priority = std::clamp(1000 - std::atoi(fields[13].c_str()), 0, 1000);
            if (startsWith(style, "grid") || style.find("grid") != std::string::npos) {
                zone.hatched = true;
                zone.hatchWidth = zone.minWidth;
                zone.hatchGap = std::max(zone.minWidth, fromMm(0.5));
            }
            make.board.zones.push_back(std::move(zone));
        }
    }
};

// ---- schematics ---------------------------------------------------------------------------------------------------

// A part of a schematic before it is put on its sheet: units of one part are gathered from all sheets.
struct SheetPart {
    std::size_t sheet = 0;
    std::string reference, value, package;
    int unit = 0;                       // of "U1.2": 2; 0: the part has no units
    std::map<std::string, std::string> fields;
    SymbolDef symbol;                   // as drawn without its turn
    Point position;
    int rotation = 0;
    bool mirror = false, hideReference = false, hideValue = false;
    std::optional<Point> referenceAt, valueAt;
    int referenceAlign = -1, valueAlign = -1;
    bool doNotPlace = false;
};

// Where a text is written against where it would be by itself.
Point textShift(Point wanted, int align, const std::string& text, Point usual, bool centred) {
    constexpr double size = 1'500'000;
    const Coord width = toCoord(0.6 * size * static_cast<double>(text.size()));
    const Coord start = wanted.x - width * (align + 1) / 2;
    return {(centred ? start + width / 2 : start) - usual.x, wanted.y - usual.y};
}

SchSymbol placedPart(const Schematic& sheet, const SheetPart& part, const SymbolDef& symbol) {
    SchSymbol placed = makeSchSymbol(sheet, symbol, std::max(1, part.unit));
    placed.reference = part.reference;
    placed.value = part.value;
    placed.footprint = part.package;
    placed.fields = part.fields;
    placed.position = part.position;
    placed.rotation = part.rotation;
    placed.mirror = part.mirror;
    placed.hideReference = part.hideReference;
    placed.hideValue = part.hideValue;
    placed.doNotPlace = part.doNotPlace;
    const SymbolTexts usual = symbolTexts(placed);
    if (part.referenceAt && usual.hasReference) placed.referenceShift = textShift(*part.referenceAt, part.referenceAlign, referenceText(placed), usual.reference, usual.centred);
    if (part.valueAt) placed.valueShift = textShift(*part.valueAt, part.valueAlign, placed.value, usual.value, usual.centred);
    return placed;
}

std::string prefixOf(const std::string& reference) {
    const std::size_t end = reference.find_first_of("0123456789?.*");
    const std::string letters = reference.substr(0, end);
    return letters.empty() ? "U" : letters;
}

SymbolGraphic drawnLine(Point a, Point b, Coord bow) {
    SymbolGraphic graphic;
    graphic.kind = bow != 0 ? SymbolGraphic::Kind::Arc : SymbolGraphic::Kind::Line;
    graphic.a = a;
    graphic.b = b;
    graphic.radius = bow;
    return graphic;
}

void drawWays(std::vector<SymbolGraphic>& into, const std::vector<Way>& ways, bool filled, const Place& place, const SymbolGraphic& style) {
    const auto put = [&](SymbolGraphic graphic) {
        graphic.stroke = style.stroke;
        graphic.width = style.width;
        graphic.colour = style.colour;
        into.push_back(std::move(graphic));
    };
    for (const Way& way : ways) {
        if (way.radius > 0) {
            SymbolGraphic circle;
            circle.kind = SymbolGraphic::Kind::Circle;
            circle.a = place(way.centre);
            circle.radius = std::abs(place({way.centre.x + way.radius, way.centre.y}).x - circle.a.x) + std::abs(place({way.centre.x + way.radius, way.centre.y}).y - circle.a.y);
            circle.filled = filled;
            put(circle);
        } else if (filled) {
            SymbolGraphic shape;
            shape.kind = SymbolGraphic::Kind::Polygon;
            shape.points = cornersOf(way, place);
            shape.filled = true;
            if (shape.points.size() >= 3) put(shape);
        } else {
            for (const Piece& piece : way.pieces) {
                const Point a = place(piece.a), b = place(piece.b);
                if (!(a == b)) put(drawnLine(a, b, bowOf(piece, place)));
            }
        }
    }
}

// Puts sheets together: the first is the top one, each further one a box on it; the names of nets used on several
// sheets are global; crossing wires meet where a dot is.
struct SheetMaker {
    std::vector<Schematic> sheets;
    std::vector<std::string> names;
    std::vector<std::vector<Point>> dots;
    std::map<std::string, std::set<std::size_t>> netSheets;
    std::vector<SheetPart> parts;
    Note note;

    std::size_t add(const std::string& name) {
        sheets.emplace_back();
        names.push_back(name);
        dots.emplace_back();
        return sheets.size() - 1;
    }

    void power(std::size_t sheet, SymbolDef symbol, const std::string& net, Point position, int rotation, bool mirror, std::optional<Point> textAt, int align) {
        SheetPart flag;
        flag.sheet = sheet;
        flag.reference = "#PWR";
        flag.value = net;
        flag.position = position;
        flag.rotation = rotation;
        flag.mirror = mirror;
        flag.valueAt = textAt;
        flag.valueAlign = align;
        symbol.power = true;
        symbol.prefix = "#PWR";
        symbol.name = net;
        flag.symbol = std::move(symbol);
        netSheets[net].insert(sheet);
        parts.push_back(std::move(flag));
    }

    Schematic done(KicadProjectReport* report) {
        // The units of one part share one symbol.
        std::map<std::string, SymbolDef> whole;
        for (const SheetPart& part : parts) {
            if (part.unit <= 0) continue;
            SymbolDef& symbol = whole[part.reference];
            if (symbol.name.empty()) {
                symbol = part.symbol;
                symbol.pins.clear();
                symbol.graphics.clear();
            }
            symbol.units = std::max(symbol.units, part.unit);
            symbol.hidePinNames = symbol.hidePinNames && part.symbol.hidePinNames;
            symbol.hidePinNumbers = symbol.hidePinNumbers && part.symbol.hidePinNumbers;
            for (SymbolPin pin : part.symbol.pins) pin.unit = part.unit, symbol.pins.push_back(pin);
            for (SymbolGraphic graphic : part.symbol.graphics) graphic.unit = part.unit, symbol.graphics.push_back(graphic);
        }
        int flags = 0;
        for (SheetPart& part : parts) {
            if (part.symbol.power) part.reference = "#PWR" + std::to_string(++flags);
            Schematic& sheet = sheets[part.sheet];
            sheet.symbols.push_back(placedPart(sheet, part, part.unit > 0 ? whole.at(part.reference) : part.symbol));
        }
        for (std::size_t s = 0; s < sheets.size(); ++s) {
            Schematic& sheet = sheets[s];
            // Names hold in the whole project of EasyEDA; on the top sheet a plain name does the same.
            for (SchLabel& label : sheet.labels) label.global = label.global || s > 0 || netSheets[label.net].size() > 1;
            for (Point at : dots[s]) while (breakWire(sheet, at)) {}
        }
        Schematic top = sheets.empty() ? Schematic{} : std::move(sheets.front());
        Coord right = 0, low = 0;
        for (const SchSymbol& symbol : top.symbols) right = std::max(right, symbol.position.x), low = std::min(low, symbol.position.y);
        std::set<std::string> used;
        for (std::size_t s = 1; s < sheets.size(); ++s) {
            SchSheetBox box;
            box.name = names[s].empty() ? "Sheet " + std::to_string(s + 1) : names[s];
            std::replace(box.name.begin(), box.name.end(), '/', '-');
            for (int more = 2; !used.insert(box.name).second; ++more) box.name = names[s] + " " + std::to_string(more);
            box.position = {(right / kSchematicGrid + 10) * kSchematicGrid, (low / kSchematicGrid) * kSchematicGrid + static_cast<Coord>(sheets.size() - s) * 13 * kSchematicGrid};
            top.addSheet(box);
            // The box is there; its page is the sheet as it was read.
            Schematic page = std::move(sheets[s]);
            if (page.sheet.title.empty()) page.sheet.title = box.name;
            top.children.back() = std::move(page);
        }
        if (sheets.size() > 1) note("The further sheets of EasyEDA are sheets inside the first one; their nets meet by global names.");
        if (report) {
            const std::function<void(const Schematic&)> count = [&](const Schematic& sheet) {
                ++report->sheets;
                report->symbols += static_cast<int>(sheet.symbols.size());
                report->wires += static_cast<int>(sheet.wires.size());
                report->labels += static_cast<int>(sheet.labels.size());
                for (const Schematic& child : sheet.children) count(child);
            };
            count(top);
        }
        return top;
    }
};

// A place on a sheet, y up. Hundredths of the unit are kept: ends the file has at 230 and at 230.0000001 meet.
Point onSheet(Vec2 p) { return {checkedCoord(std::round(p.x * 100) * (kTenMil / 100)), checkedCoord(std::round(p.y * 100) * (kTenMil / 100))}; }

// A picture of a sheet, "data:image/png;base64,..."
void placePicture(Schematic& sheet, const std::string& address, Point a, Point b, int rotation, const Note& note) {
    const std::size_t comma = address.find(',');
    if (!startsWith(address, "data:") || comma == std::string::npos || address.substr(0, comma).find("base64") == std::string::npos) {
        note("Pictures that are not in the file (only their address is) were left out.");
        return;
    }
    const std::string bytes = fromBase64(address.substr(comma + 1));
    if (imageFormat(bytes).empty()) {
        note("Pictures in a format ctrlBOARD does not show were left out.");
        return;
    }
    SchImage image;
    image.data = bytes;
    image.at = {(a.x + b.x) / 2, (a.y + b.y) / 2};
    image.width = std::abs(b.x - a.x);
    image.height = std::abs(b.y - a.y);
    image.rotation = ((rotation % 360) + 360) % 360 / 90 * 90;
    if (image.width > 0 && image.height > 0) sheet.images.push_back(std::move(image));
}

class StandardSchematic {
public:
    explicit StandardSchematic(const Note& say) : note(say) { make.note = say; }

    Schematic read(const json& document, KicadProjectReport* report) {
        std::vector<std::pair<std::string, json>> pages;
        if (document.contains("schematics") && document["schematics"].is_array()) {
            for (const json& one : document["schematics"]) pages.emplace_back(textAt(one, "title"), standardDocument(one));
        } else {
            pages.emplace_back("", document);
        }
        pages.erase(std::remove_if(pages.begin(), pages.end(), [](const auto& page) { return standardKind(page.second) != 1; }), pages.end());
        if (pages.empty()) throw std::runtime_error("This EasyEDA file holds no schematic");
        for (const auto& [name, page] : pages) {
            sheet = make.add(name);
            for (const std::string& shape : shapesIn(page)) element(shape);
        }
        units();
        Schematic top = make.done(report);
        if (top.sheet.title.empty()) top.sheet.title = textAt(document, "title");
        return top;
    }

private:
    SheetMaker make;
    Note note;
    std::size_t sheet = 0;

    static Point at(Vec2 p) { return onSheet({p.x, -p.y}); }
    static int quarter(double degrees) { return static_cast<int>(std::lround(wholeTurn(degrees) / 90)) % 4 * 90; }
    static Coord letterSize(const std::string& points) {
        const double size = checkedNumber(points, 9);
        return toCoord(std::clamp(size, 2.0, 200.0) * 0.95 * kTenMil * 0.8);
    }
    static int alignOf(const std::string& name) { return name == "middle" ? 0 : name == "end" ? 1 : -1; }

    static SymbolGraphic styleOf(const std::string& colour, const std::string& width, const std::string& stroke) {
        SymbolGraphic style;
        style.stroke = stroke == "1" ? SymbolGraphic::Stroke::Dashed : stroke == "2" ? SymbolGraphic::Stroke::Dotted : SymbolGraphic::Stroke::Solid;
        style.width = std::clamp<Coord>(toCoord(checkedNumber(width, 1) * kTenMil), 0, fromMm(5));
        if (style.width == static_cast<Coord>(kTenMil)) style.width = 0;
        if (colour.size() == 7 && colour[0] == '#' && lower(colour) != "#000000") style.colour = lower(colour);
        return style;
    }

    static bool filledWith(const std::string& colour) {
        const std::string name = lower(colour);
        return !name.empty() && name != "none" && name != "transparent" && name != "#ffffff" && name != "null";
    }

    // Lines and shapes, the same on a sheet and in a symbol. False: something else.
    static bool drawing(const Record& fields, std::vector<SymbolGraphic>& into, const Place& place, bool plain) {
        const std::string& kind = fields[0];
        std::vector<Way> ways;
        std::size_t style = 2;
        bool closed = false;
        if (kind == "PL" || kind == "PG") {
            Way way = pointsWay(fields[1]);
            closed = kind == "PG";
            if (closed && !way.pieces.empty()) line(way, way.pieces.back().b, way.pieces.front().a), way.closed = true;
            ways = {way};
        } else if (kind == "PT" || kind == "B") {
            ways = svgWays(fields[1]);
            closed = true;
        } else if (kind == "A") {
            ways = svgWays(fields[1]);
            style = 3;
        } else if (kind == "R") {
            const Vec2 a = fields.at(1);
            const double w = fields.number(5), h = fields.number(6);
            Way box;
            box.closed = closed = true;
            line(box, a, {a.x + w, a.y}), line(box, {a.x + w, a.y}, {a.x + w, a.y + h}), line(box, {a.x + w, a.y + h}, {a.x, a.y + h}), line(box, {a.x, a.y + h}, a);
            ways = {box};
            style = 7;
        } else if (kind == "E" || kind == "C") {
            const Vec2 centre = fields.at(1);
            const double rx = fields.number(3), ry = kind == "E" ? fields.number(4) : rx;
            style = kind == "E" ? 5 : 4;
            closed = true;
            if (std::abs(rx - ry) < 1e-6) {
                ways = {circleWay(centre, rx)};
            } else {
                Way round;
                round.closed = true;
                svgArc(round, {centre.x - rx, centre.y}, rx, ry, 0, false, true, {centre.x + rx, centre.y});
                svgArc(round, {centre.x + rx, centre.y}, rx, ry, 0, false, true, {centre.x - rx, centre.y});
                ways = {round};
            }
        } else if (kind == "L") {
            Way one;
            line(one, fields.at(1), fields.at(3));
            ways = {one};
            style = 5;
        } else if (kind == "AR") {
            ways = svgWays(fields[1]);
            closed = true;
            style = 100;   // the head of an arrow, filled
        } else {
            return false;
        }
        const bool filled = style == 100 || (closed && filledWith(fields[style + 3]));
        // In a symbol lines are of the colour and width all symbols have.
        const SymbolGraphic look = plain || style == 100 ? SymbolGraphic{} : styleOf(fields[style], fields[style + 1], fields[style + 2]);
        drawWays(into, ways, filled, place, look);
        return true;
    }

    static std::optional<SymbolPin> pin(const std::string& text, const Place& place, std::vector<SymbolGraphic>& graphics, bool& showsName, bool& showsNumber) {
        const std::vector<std::string> parts = split(text, "^^");
        if (parts.size() < 5) return {};
        const Record main(parts[0]), dot(parts[1]), line(parts[2]), name(parts[3]), number(parts[4]);
        SymbolPin made;
        const Vec2 end = dot.at(0);
        made.at = place(end);
        made.hidden = main[1] == "none";
        made.name = plainText(name[4]);
        made.number = trimmed(number[4]).empty() ? main[3] : trimmed(number[4]);
        showsName = showsName || (name[0] != "0" && !made.name.empty());
        showsNumber = showsNumber || number[0] != "0";
        const std::string& kind = main[2];
        made.type = kind == "1" ? PinType::Input : kind == "2" ? PinType::Output : kind == "3" ? PinType::Bidirectional : kind == "4" ? PinType::Passive : PinType::Unspecified;
        // From where the wire is joined towards the body.
        const std::vector<Way> ways = svgWays(line[0]);
        Vec2 inner = end;
        if (!ways.empty() && !ways.front().pieces.empty()) {
            const Vec2 a = ways.front().pieces.front().a, b = ways.front().pieces.back().b;
            inner = lengthOf({a.x - end.x, a.y - end.y}) < lengthOf({b.x - end.x, b.y - end.y}) ? b : a;
        }
        const Point to = place(inner);
        const double dx = static_cast<double>(to.x - made.at.x), dy = static_cast<double>(to.y - made.at.y);
        made.length = toCoord(std::hypot(dx, dy));
        if (made.length > 0) made.angle = quarter(std::atan2(dy, dx) * 180 / kPi);
        if (parts.size() > 5) {
            const Record inverted(parts[5]);
            if (inverted[0] == "1") {
                SymbolGraphic circle;
                circle.kind = SymbolGraphic::Kind::Circle;
                circle.a = place(inverted.at(1));
                circle.radius = toCoord(3 * kTenMil);
                graphics.push_back(circle);
            }
        }
        if (parts.size() > 6) {
            const Record clock(parts[6]);
            if (clock[0] == "1") drawWays(graphics, svgWays(clock[1]), false, place, {});
        }
        return made;
    }

    void part(const std::string& text) {
        const std::vector<std::string> shapes = split(text, "#@$");
        const Record head(shapes[0]);
        const std::map<std::string, std::string> given = parameters(head[3]);
        const auto parameter = [&](const char* name) {
            const auto found = given.find(name);
            return found == given.end() ? std::string() : found->second;
        };
        if (startsWith(head[6], "frame_lib") || text.find("~frame_tick") != std::string::npos) {
            note("The frames of the sheets were left out: the frame of ctrlBOARD is used.");
            return;
        }
        SheetPart made;
        made.sheet = sheet;
        made.position = at(head.at(1));
        made.rotation = quarter(head.number(4));
        const double angle = -made.rotation * kPi / 180;
        const int c = static_cast<int>(std::lround(std::cos(angle))), s = static_cast<int>(std::lround(std::sin(angle)));
        const Place place = [&](Vec2 p) {
            const Point there = at(p);
            const Coord dx = there.x - made.position.x, dy = there.y - made.position.y;
            return Point{dx * c - dy * s, dx * s + dy * c};
        };
        made.package = parameter("package");
        if (made.package == "NONE") made.package.clear();
        made.fields = partFields(given);
        SymbolDef& symbol = made.symbol;
        bool showsName = false, showsNumber = false;
        std::vector<SchText> loose;
        for (std::size_t i = 1; i < shapes.size(); ++i) {
            const std::string& shape = shapes[i];
            if (startsWith(shape, "P~")) {
                if (std::optional<SymbolPin> one = pin(shape, place, symbol.graphics, showsName, showsNumber)) symbol.pins.push_back(*one);
                continue;
            }
            const Record fields(shape);
            if (fields[0] == "T") {
                const std::string words = plainText(fields[12]);
                const bool shown = fields[13] != "0";
                const bool level = quarter(fields.number(4)) % 180 == 0;
                if (fields[1] == "P") {
                    made.reference = words;
                    made.hideReference = !shown;
                    if (shown && level) made.referenceAt = at(fields.at(2)), made.referenceAlign = alignOf(fields[14]);
                } else if (fields[1] == "N") {
                    made.value = words;
                    made.hideValue = !shown;
                    if (shown && level) made.valueAt = at(fields.at(2)), made.valueAlign = alignOf(fields[14]);
                } else if (shown && !words.empty()) {
                    SymbolGraphic letters;
                    letters.kind = SymbolGraphic::Kind::Text;
                    letters.text = words;
                    letters.radius = letterSize(fields[7]);
                    const Point begin = at(fields.at(2));
                    const Coord half = toCoord(0.3 * static_cast<double>(letters.radius) * static_cast<double>(words.size())) * -alignOf(fields[14]);
                    const Coord dx = begin.x + half - made.position.x, dy = begin.y + letters.radius / 2 - made.position.y;
                    letters.a = {dx * c - dy * s, dx * s + dy * c};
                    symbol.graphics.push_back(letters);
                    loose.push_back({words, begin, letters.radius, level ? 0 : 90});
                }
            } else if (fields[0] == "I" || fields[0] == "Pimage") {
                note("Pictures inside symbols were left out.");
            } else {
                drawing(fields, symbol.graphics, place, true);
            }
        }
        if (symbol.pins.empty()) {
            // Only something drawn: on the sheet itself.
            for (SymbolGraphic graphic : symbol.graphics) {
                if (graphic.kind == SymbolGraphic::Kind::Text) continue;
                const auto back = [&](Point p) { return Point{made.position.x + p.x * c + p.y * s, made.position.y - p.x * s + p.y * c}; };
                graphic.a = back(graphic.a), graphic.b = back(graphic.b);
                for (Point& p : graphic.points) p = back(p);
                graphic.stroke = SymbolGraphic::Stroke::Solid;
                make.sheets[sheet].drawings.push_back(graphic);
            }
            make.sheets[sheet].texts.insert(make.sheets[sheet].texts.end(), loose.begin(), loose.end());
            return;
        }
        symbol.hidePinNames = !showsName;
        symbol.hidePinNumbers = !showsNumber;
        symbol.name = parameter("spiceSymbolName");
        if (symbol.name.empty()) symbol.name = made.value.empty() ? "Part" : made.value;
        if (made.reference.empty()) made.reference = "U?";
        symbol.prefix = prefixOf(made.reference);
        symbol.footprint = made.package;
        make.parts.push_back(std::move(made));
    }

    // U1.1 and U1.2 are units of U1, when there are several of them.
    void units() {
        std::map<std::string, std::set<int>> found;
        const auto taken = [](const std::string& reference) -> std::pair<std::string, int> {
            const std::size_t dot = reference.rfind('.');
            if (dot == std::string::npos || dot == 0 || dot + 1 >= reference.size() || reference.size() - dot > 4) return {"", 0};
            if (!std::all_of(reference.begin() + static_cast<std::ptrdiff_t>(dot) + 1, reference.end(), [](unsigned char c) { return std::isdigit(c); })) return {"", 0};
            return {reference.substr(0, dot), std::atoi(reference.c_str() + dot + 1)};
        };
        for (const SheetPart& part : make.parts) {
            const auto [name, unit] = taken(part.reference);
            if (unit > 0) found[name].insert(unit);
        }
        for (SheetPart& part : make.parts) {
            const auto [name, unit] = taken(part.reference);
            if (unit <= 0) continue;
            part.reference = name;
            if (found[name].size() > 1 || *found[name].begin() > 1) part.unit = unit;
        }
    }

    // GND, +5V and the like, and the ports.
    void flag(const std::string& text) {
        const std::vector<std::string> parts = split(text, "^^");
        if (parts.size() < 3) return;
        const Record main(parts[0]), end(parts[1]), name(parts[2]);
        const std::string net = plainText(name[0]);
        const Point position = at(end[1].empty() ? main.at(2) : end.at(0));
        if (net.empty()) return;
        if (main[1] == "part_netLabel_netPort") {
            SchLabel label;
            label.net = net;
            label.at = position;
            label.global = true;
            make.netSheets[net].insert(sheet);
            make.sheets[sheet].labels.push_back(label);
            return;
        }
        SymbolDef symbol;
        for (std::size_t i = 3; i < parts.size(); ++i) {
            drawing(Record(parts[i]), symbol.graphics, [&](Vec2 p) {
                const Point there = at(p);
                return Point{there.x - position.x, there.y - position.y};
            }, true);
        }
        SymbolPin one;
        one.number = "1";
        one.length = 0;
        one.angle = 90;
        one.type = PinType::PowerIn;
        symbol.pins.push_back(one);
        make.power(sheet, std::move(symbol), net, position, 0, false, name[2].empty() ? std::optional<Point>() : std::optional<Point>(at(name.at(2))), alignOf(name[5]));
    }

    void element(const std::string& text) {
        if (startsWith(text, "LIB~")) return part(text);
        if (startsWith(text, "F~")) return flag(text);
        const Record fields(text);
        const std::string& kind = fields[0];
        Schematic& page = make.sheets[sheet];
        const Place place = [](Vec2 p) { return at(p); };
        if (kind == "W" || kind == "B") {
            // A wire; a bus when it is drawn as one.
            const std::vector<Point> run = cornersOf(pointsWay(fields[1]), place);
            const SymbolGraphic drawn = styleOf(fields[2], fields[3], fields[4]);
            SchLine look{kind == "B" ? 0 : drawn.width, {}, drawn.stroke};
            if (look.stroke == SymbolGraphic::Stroke::Solid) look.stroke = SymbolGraphic::Stroke::Default;
            for (std::size_t i = 1; i < run.size(); ++i) page.wires.push_back({run[i - 1], run[i], kind == "B", look});
            if (kind == "B") note("Buses came over as drawn lines with their names; check how their nets are named.");
        } else if (kind == "BE") {
            const Point a = at(fields.at(2)), b = at(fields.at(4));
            if (!(a == b)) page.wires.push_back({a, b});
        } else if (kind == "N") {
            SchLabel label;
            label.net = plainText(fields[5]);
            label.at = at(fields.at(1));
            if (label.net.empty()) return;
            make.netSheets[label.net].insert(sheet);
            page.labels.push_back(label);
        } else if (kind == "O") {
            page.noConnects.push_back(at(fields.at(1)));
        } else if (kind == "J") {
            make.dots[sheet].push_back(at(fields.at(1)));
        } else if (kind == "T") {
            const std::string words = plainText(fields[12]);
            if (words.empty() || fields[13] == "0") return;
            SchText note;
            note.text = words;
            note.size = letterSize(fields[7]);
            note.rotation = quarter(fields.number(4)) % 180 == 0 ? 0 : 90;
            note.at = at(fields.at(2));
            const int align = alignOf(fields[14]);
            if (align >= 0) {
                const Coord width = toCoord(0.6 * static_cast<double>(note.size) * static_cast<double>(words.size())) * (align + 1) / 2;
                (note.rotation == 0 ? note.at.x : note.at.y) -= width;
            }
            page.texts.push_back(note);
        } else if (kind == "I") {
            const Vec2 a = fields.at(1);
            placePicture(page, fields[6], at(a), at({a.x + fields.number(3), a.y + fields.number(4)}), quarter(fields.number(5)), note);
        } else {
            drawing(fields, page.drawings, place, false);
        }
    }
};

// ---- projects of EasyEDA Pro --------------------------------------------------------------------------------------

// Version 3 writes records with named values, version 2 lists of values: these are given the same names.
struct Row {
    std::string type, id;
    json v;
};

struct Document {
    std::string kind, id;
    json meta;
    std::vector<Row> rows;
};

const std::vector<const char*>* namesOf(const std::string& kind, const std::string& type) {
    using Names = std::vector<const char*>;
    static const std::map<std::string, Names> board = {
        {"VIA", {"groupId", "netName", "ruleName", "centerX", "centerY", "holeDiameter", "viaDiameter", "viaType"}},
        {"LINE", {"groupId", "netName", "layerId", "startX", "startY", "endX", "endY", "width"}},
        {"ARC", {"groupId", "netName", "layerId", "startX", "startY", "endX", "endY", "angle", "width"}},
        {"POLY", {"groupId", "netName", "layerId", "width", "path"}},
        {"FILL", {"groupId", "netName", "layerId", "width", "fillStyle", "path"}},
        {"POUR", {"groupId", "netName", "layerId", "width", "name", "order", "path", "pourType", "keepIsland"}},
        {"REGION", {"groupId", "layerId", "width", "prohibitType", "path"}},
        {"IMAGE", {"groupId", "layerId", "startX", "startY", "width", "height", "angle", "mirror", "path"}},
        {"STRING", {"groupId", "layerId", "x", "y", "text", "fontFamily", "fontSize", "strokeWidth", "bold", "italic", "origin", "angle", "reverse", "expansion", "mirror"}},
        {"PAD", {"groupId", "netName", "layerId", "num", "centerX", "centerY", "padAngle", "hole", "defaultPad", "specialPad", "padOffsetX", "padOffsetY", "relativeAngle",
                 "plated", "padType", "topSolderExpansion", "bottomSolderExpansion", "topPasteExpansion", "bottomPasteExpansion"}},
        {"COMPONENT", {"groupId", "layerId", "x", "y", "angle", "attrs", "locked"}},
        {"ATTR", {"groupId", "parentId", "layerId", "x", "y", "key", "value", "keyVisible", "valueVisible", "fontFamily", "fontSize", "strokeWidth", "bold", "italic", "origin",
                  "angle", "reverse", "expansion", "mirror"}},
        {"LAYER", {"layerType", "layerName", "use"}},
        {"LAYER_PHYS", {"material", "thickness", "permittivity", "lossTangent"}},
        {"TEARDROP", {"netName", "layerId", "path"}},
        {"RULE", {"name", "isDefault", "values"}},
        {"NET", {"netType", "specialColor", "retLine", "differentialName", "isPositiveNet", "equalLengthGroupName"}},
        {"OBJ", {"groupId", "layerId", "fileName", "startX", "startY", "width", "height", "angle", "mirror", "path"}},
    };
    static const std::map<std::string, Names> sheet = {
        {"COMPONENT", {"partId", "x", "y", "rotation", "isMirror", "attrs"}},
        {"ATTR", {"parentId", "key", "value", "keyVisible", "valueVisible", "x", "y", "rotation", "style"}},
        {"WIRE", {"path"}},
        {"BUS", {"name", "path"}},
        {"TEXT", {"x", "y", "rotation", "value", "style"}},
        {"RECT", {"dotX1", "dotY1", "dotX2", "dotY2", "radiusX", "radiusY", "rotation", "style"}},
        {"CIRCLE", {"centerX", "centerY", "radius", "style"}},
        {"ELLIPSE", {"centerX", "centerY", "radiusX", "radiusY", "rotation", "style"}},
        {"ARC", {"startX", "startY", "referX", "referY", "endX", "endY", "style"}},
        {"BEZIER", {"controls", "style"}},
        {"POLY", {"points", "closed", "style"}},
        {"PIN", {"display", "electric", "x", "y", "length", "rotation", "color", "pinShape"}},
        {"PART", {"box"}},
        {"OBJ", {"fileName", "startX", "startY", "width", "height", "rotation", "isMirror", "content"}},
        {"HEAD", {}},
        {"FONTSTYLE", {"fillColor", "color", "fontFamily", "fontSize", "strikeout", "underline", "italic", "fontWeight", "vertical", "horizontal"}},
        {"LINESTYLE", {"strokeColor", "strokeStyle", "fillColor", "strokeWidth"}},
    };
    const std::map<std::string, Names>& names = kind == "SCH_PAGE" || kind == "SYMBOL" ? sheet : board;
    const auto found = names.find(type);
    return found == names.end() ? nullptr : &found->second;
}

// The file of one sheet, board, symbol or footprint of version 2: a list in each line.
Document listDocument(const std::string& text, const std::string& kind, const std::string& id) {
    checkFileSize(text.size(), ImportLimits::xmlBytes, "the drawing");
    Document document{kind, id, json::object(), {}};
    for (const std::string& written : split(text, "\n")) {
        const std::string one = trimmed(written);
        if (one.empty()) continue;
        const json row = json::parse(one, nullptr, false);
        if (!row.is_array() || row.empty() || !row[0].is_string()) continue;
        Row made{row[0].get<std::string>(), row.size() > 1 ? textOf(row[1]) : std::string(), json::object()};
        if (made.type == "HEAD" && row.size() > 1) {
            document.meta = row[1];
            continue;
        }
        if (made.type == "CANVAS") {
            made.v["originX"] = row.size() > 1 ? row[1] : json(0);
            made.v["originY"] = row.size() > 2 ? row[2] : json(0);
        } else if (made.type == "PAD_NET") {
            made.v = {{"component", row.size() > 1 ? row[1] : json()}, {"num", row.size() > 2 ? row[2] : json()}, {"padNet", row.size() > 3 ? row[3] : json()}, {"pad", row.size() > 4 ? row[4] : json()}};
        } else if (made.type == "RULE_SELECTOR") {
            made.v = {{"of", row.size() > 1 ? row[1] : json()}, {"ruleKeyValue", row.size() > 3 ? row[3] : json()}};
        } else if (const auto* names = namesOf(kind, made.type)) {
            for (std::size_t i = 0; i < names->size() && i + 2 < row.size(); ++i) made.v[(*names)[i]] = row[i + 2];
            // A picture written into its record: its type and its bytes stand one place on.
            if (made.type == "OBJ" && (kind == "SYMBOL" || kind == "SCH_PAGE") && row.size() > 9 && row[3].is_string()) {
                made.v = {{"startX", row[4]}, {"startY", row[5]}, {"width", row[6]}, {"height", row[7]}, {"rotation", row[8]}, {"content", "data:" + textOf(row[3]) + "," + textOf(row[9])}};
            }
        } else {
            continue;
        }
        document.rows.push_back(std::move(made));
    }
    return document;
}

// The file of version 3: rows "{what}||{values}|" one after another, new ones in place of old ones of the same id.
std::vector<Document> streamDocuments(const std::string& text) {
    checkFileSize(text.size(), ImportLimits::xmlBytes, "the project");
    std::vector<Document> documents;
    std::map<std::string, std::pair<std::size_t, double>> known;
    const auto finish = [&] {
        if (documents.empty()) return;
        std::vector<Row>& rows = documents.back().rows;
        // What was deleted is there without values.
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const Row& row) { return !row.v.is_object(); }), rows.end());
    };
    for (const std::string& written : split(text, "\n")) {
        const std::size_t bar = written.find("||");
        if (bar == std::string::npos) continue;
        const json what = json::parse(written.substr(0, bar), nullptr, false);
        std::string rest = trimmed(written.substr(bar + 2));
        while (!rest.empty() && rest.back() == '|') rest.pop_back();
        json values = rest.empty() ? json() : json::parse(rest, nullptr, false);
        if (!what.is_object() || values.is_discarded()) continue;
        Row row{textAt(what, "type"), textAt(what, "id"), std::move(values)};
        if (row.type == "DOCHEAD") {
            finish();
            known.clear();
            documents.push_back({textAt(row.v, "docType"), textAt(row.v, "uuid"), json::object(), {}});
            continue;
        }
        if (documents.empty()) continue;
        if (row.type == "META") {
            if (row.v.is_object()) documents.back().meta = row.v;
            continue;
        }
        if (row.type == "ELE_PLACEHOLDER") continue;
        // Some have their values in the id: ["PAD_NET","e2","2","e16"], ["LAYER",1].
        if (row.v.is_object() && !row.id.empty() && row.id[0] == '[') {
            const json parts = json::parse(row.id, nullptr, false);
            if (parts.is_array()) {
                if (row.type == "PAD_NET" && parts.size() > 2) row.v["component"] = parts[1], row.v["num"] = parts[2], row.v["pad"] = parts.size() > 3 ? parts[3] : json();
                if ((row.type == "LAYER" || row.type == "LAYER_PHYS") && parts.size() > 1) row.v["number"] = parts[1];
                if (row.type == "RULE" && parts.size() > 2) row.v["kind"] = parts[1], row.v["name"] = parts[2];
                if (row.type == "RULE_SELECTOR" && parts.size() > 1) row.v["of"] = parts[1];
                if (row.type == "NET" && parts.size() > 1) row.v["net"] = parts[1];
            }
        }
        const double ticket = numberAt(what, "ticket");
        const std::string key = row.type + "|" + row.id;
        const auto before = row.id.empty() ? known.end() : known.find(key);
        if (before == known.end()) {
            if (!row.id.empty()) known[key] = {documents.back().rows.size(), ticket};
            documents.back().rows.push_back(std::move(row));
        } else if (ticket >= before->second.second) {
            documents.back().rows[before->second.first] = std::move(row);
            before->second.second = ticket;
        }
    }
    finish();
    return documents;
}

struct ProProject {
    struct Page {
        std::string name;
        const Document* document = nullptr;
    };
    struct Variant {
        std::string name;
        std::string schematic, board;   // ids
    };
    std::vector<std::unique_ptr<Document>> held;
    std::map<std::string, const Document*> symbols, footprints, boards;
    std::map<std::string, std::string> titles;                        // of symbols and footprints
    std::map<std::string, std::map<std::string, std::string>> devices;   // their values, by name
    std::map<std::string, std::vector<Page>> schematics;
    std::map<std::string, std::string> pictures;
    std::vector<Variant> variants;
    bool third = false;               // version 3

    const Document* keep(Document document) {
        held.push_back(std::make_unique<Document>(std::move(document)));
        return held.back().get();
    }
};

std::map<std::string, std::string> textsOf(const json& object) {
    std::map<std::string, std::string> result;
    if (object.is_object()) for (const auto& [name, value] : object.items()) result[name] = textOf(value);
    return result;
}

std::string baseName(const std::string& path) {
    const std::string name = path.substr(path.find_last_of('/') + 1);
    return name.substr(0, name.find('.'));
}

bool endsWith(const std::string& text, const char* with) {
    const std::string end = with;
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// Boards that no schematic is named with are boards all the same, and the other way round.
void addAlone(ProProject& project, const std::map<std::string, std::string>& boardNames, const std::map<std::string, std::string>& schematicNames) {
    // Empty ones, made and never drawn on, are nothing to choose.
    const auto drawnOn = [](const Document& document) {
        return std::any_of(document.rows.begin(), document.rows.end(), [](const Row& row) {
            return row.type == "COMPONENT" || row.type == "LINE" || row.type == "WIRE" || row.type == "POLY" || row.type == "PAD" || row.type == "TEXT";
        });
    };
    std::set<std::string> boards, schematics;
    for (const auto& variant : project.variants) boards.insert(variant.board), schematics.insert(variant.schematic);
    for (const auto& [id, document] : project.boards) {
        const auto name = boardNames.find(id);
        if (!boards.count(id) && drawnOn(*document)) project.variants.push_back({name == boardNames.end() || name->second.empty() ? id : name->second, "", id});
    }
    for (const auto& [id, pages] : project.schematics) {
        const auto name = schematicNames.find(id);
        if (!schematics.count(id) && std::any_of(pages.begin(), pages.end(), [&](const auto& page) { return drawnOn(*page.document); })) project.variants.push_back({name == schematicNames.end() || name->second.empty() ? id : name->second, id, ""});
    }
    // One with both comes first; names are told apart.
    std::stable_sort(project.variants.begin(), project.variants.end(), [](const auto& a, const auto& b) {
        const auto rank = [](const ProProject::Variant& v) { return !v.board.empty() && !v.schematic.empty() ? 0 : !v.board.empty() ? 1 : 2; };
        return rank(a) < rank(b);
    });
    std::set<std::string> names;
    for (auto& variant : project.variants) {
        const std::string name = variant.name;
        for (int more = 2; !names.insert(variant.name).second; ++more) variant.name = name + " (" + std::to_string(more) + ")";
    }
}

ProProject proProject(const std::map<std::string, std::string>& files) {
    ProProject project;
    std::map<std::string, std::string> boardNames, schematicNames;
    std::vector<Document> stream;
    const std::string* index = nullptr;
    for (const auto& [name, content] : files) {
        if (endsWith(name, ".epru")) {
            for (Document& document : streamDocuments(content)) stream.push_back(std::move(document));
        } else if (name.substr(name.find_last_of('/') + 1) == "project.json") {
            index = &content;
        }
    }
    if (!stream.empty()) {
        project.third = true;
        std::map<std::string, std::string> boardOf, schematicOf, boardTitles;
        std::map<std::string, std::vector<std::pair<double, ProProject::Page>>> pages;
        for (Document& given : stream) {
            const Document* document = project.keep(std::move(given));
            const std::string title = textAt(document->meta, "title");
            const std::string& id = document->id;
            if (document->kind == "SYMBOL") {
                project.symbols[id] = document, project.titles[id] = title;
            } else if (document->kind == "FOOTPRINT") {
                project.footprints[id] = document, project.titles[id] = title;
            } else if (document->kind == "DEVICE") {
                project.devices[id] = textsOf(childOf(document->meta, "attributes"));
                project.devices[id].emplace("Name", title);
            } else if (document->kind == "SCH_PAGE") {
                pages[textAt(document->meta, "schematic")].push_back({numberAt(document->meta, "zIndex"), {title, document}});
            } else if (document->kind == "SCH") {
                schematicNames[id] = title;
                if (const std::string board = textAt(document->meta, "board"); !board.empty()) schematicOf[board] = id;
            } else if (document->kind == "PCB") {
                project.boards[id] = document;
                boardNames[id] = title;
                if (const std::string board = textAt(document->meta, "board"); !board.empty()) boardOf[board] = id;
            } else if (document->kind == "BOARD") {
                boardTitles[id] = title;
            } else if (document->kind == "BLOB") {
                for (const Row& row : document->rows) if (row.type == "BLOB") project.pictures[row.id] = textAt(row.v, "content");
            }
        }
        for (auto& [id, list] : pages) {
            std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (auto& [order, page] : list) project.schematics[id].push_back(page);
        }
        for (const auto& [id, title] : boardTitles) {
            const auto board = boardOf.find(id);
            const auto schematic = schematicOf.find(id);
            if (board == boardOf.end() && schematic == schematicOf.end()) continue;
            project.variants.push_back({title, schematic == schematicOf.end() ? "" : schematic->second, board == boardOf.end() ? "" : board->second});
        }
    } else if (index) {
        const json list = parsed(*index, "project.json");
        for (const auto& [name, content] : files) {
            const std::string id = baseName(name);
            if (endsWith(name, ".esym")) project.symbols[id] = project.keep(listDocument(content, "SYMBOL", id));
            else if (endsWith(name, ".efoo")) project.footprints[id] = project.keep(listDocument(content, "FOOTPRINT", id));
            else if (endsWith(name, ".epcb")) project.boards[id] = project.keep(listDocument(content, "PCB", id));
            else if (endsWith(name, ".eblob")) {
                for (const std::string& written : split(content, "\n")) {
                    const json row = json::parse(written, nullptr, false);
                    if (row.is_array() && row.size() > 3 && textOf(row[0]) == "BLOB") project.pictures[textOf(row[1])] = textOf(row[3]);
                }
            }
        }
        const auto title = [](const json& one) {
            const std::string shown = textAt(one, "display_title");
            return shown.empty() ? textAt(one, "title") : shown;
        };
        for (const char* kind : {"symbols", "footprints"}) {
            const json& all = childOf(list, kind);
            if (all.is_object()) for (const auto& [id, one] : all.items()) project.titles[id] = title(one);
        }
        const json& devices = childOf(list, "devices");
        if (devices.is_object()) {
            for (const auto& [id, one] : devices.items()) {
                project.devices[id] = textsOf(childOf(one, "attributes"));
                project.devices[id].emplace("Name", title(one));
            }
        }
        const json& schematics = childOf(list, "schematics");
        if (schematics.is_object()) {
            for (const auto& [id, one] : schematics.items()) {
                schematicNames[id] = textAt(one, "name");
                const json& sheets = childOf(one, "sheets");
                if (!sheets.is_array()) continue;
                for (const json& sheet : sheets) {
                    for (const auto& [name, content] : files) {
                        if (!endsWith(name, (id + "/" + textAt(sheet, "id") + ".esch").c_str())) continue;
                        project.schematics[id].push_back({textAt(sheet, "name"), project.keep(listDocument(content, "SCH_PAGE", textAt(sheet, "uuid")))});
                    }
                }
            }
        }
        const json& boards = childOf(list, "pcbs");
        if (boards.is_object()) for (const auto& [id, one] : boards.items()) boardNames[id] = one.is_object() ? title(one) : textOf(one);
        const json& together = childOf(list, "boards");
        if (together.is_object()) {
            for (const auto& [name, one] : together.items()) {
                ProProject::Variant variant{name, textAt(one, "schematic"), textAt(one, "pcb")};
                if (!project.schematics.count(variant.schematic)) variant.schematic.clear();
                if (!project.boards.count(variant.board)) variant.board.clear();
                if (!variant.schematic.empty() || !variant.board.empty()) project.variants.push_back(variant);
            }
        }
    } else {
        throw std::runtime_error("This file holds no project of EasyEDA Pro");
    }
    addAlone(project, boardNames, schematicNames);
    if (project.variants.empty()) throw std::runtime_error("This project of EasyEDA Pro holds neither a schematic nor a board");
    return project;
}

// "={Value}" and "={Manufacturer Part} {Value}" stand for other values of the part.
std::string resolved(const std::string& text, const std::map<std::string, std::string>& values, int depth = 0) {
    if (text.empty() || text[0] != '=' || depth > 4) return text;
    std::string result;
    for (std::size_t i = 1; i < text.size();) {
        const std::size_t end = text[i] == '{' ? text.find('}', i) : std::string::npos;
        if (end == std::string::npos) {
            result += text[i++];
            continue;
        }
        const auto found = values.find(text.substr(i + 1, end - i - 1));
        if (found != values.end()) result += resolved(found->second, values, depth + 1);
        i = end + 1;
    }
    return result;
}

// What a part is worth writing beside it: its value, else its name.
std::string valueOf(const std::map<std::string, std::string>& values) {
    for (const char* name : {"Value", "Name", "Manufacturer Part"}) {
        const auto found = values.find(name);
        if (found == values.end()) continue;
        const std::string value = resolved(found->second, values);
        if (!value.empty()) return value;
    }
    return {};
}

std::map<std::string, std::string> resolvedAll(const std::map<std::string, std::string>& values) {
    std::map<std::string, std::string> result;
    for (const auto& [name, value] : values) result[name] = resolved(value, values);
    return result;
}

// Values of the device with those of the part itself in their place.
std::map<std::string, std::string> together(const std::map<std::string, std::string>* device, const std::map<std::string, std::string>& own) {
    std::map<std::string, std::string> result = device ? *device : std::map<std::string, std::string>{};
    for (const auto& [name, value] : own) if (!value.empty() || !result.count(name)) result[name] = value;
    return result;
}

class ProBoard {
public:
    ProBoard(const ProProject& from, const Document& file, Board& into, const Note& say) : project(from), document(file), make{into, say, {}, {}, {}, {}, {}}, note(say) {}

    void read(KicadProjectReport* report) {
        layers();
        rules();
        std::map<std::string, std::vector<const Row*>> attributes, nets;
        std::vector<const Row*> components;
        bool teardrops = false;
        for (const Row& row : document.rows) {
            if (row.type == "COMPONENT") components.push_back(&row);
            else if (row.type == "ATTR") {
                attributes[textAt(row.v, "parentId")].push_back(&row);
                if (textAt(row.v, "key") == "Designator") make.references.insert(textAt(row.v, "value"));
            } else if (row.type == "PAD_NET") nets[textAt(row.v, "component")].push_back(&row);
            else if (row.type == "TEARDROP") teardrops = true;
        }
        for (const Row* component : components) part(*component, attributes[component->id], nets[component->id]);
        const Place place = [](Vec2 p) { return at(p); };
        Drawn drawn;
        for (const Row& row : document.rows) element(row, drawn, place, nullptr, true);
        make.take(drawn, nullptr);
        make.done(report, teardrops);
    }

private:
    const ProProject& project;
    const Document& document;
    BoardMaker make;
    Note note;
    struct Made {
        Footprint footprint;
        Drawn drawn;
    };
    std::map<std::string, Made> footprints;
    struct Profile {
        Coord clearance = 0, pour = 0, minTrack = 0, track = 0, via = 0, drill = 0, hole = 0, mask = -1;
        Coord spokeGap = 0, spokeWidth = 0, shortest = 0, longest = 0;
        bool spokes = true;
    };
    std::map<std::pair<std::string, std::string>, Profile> profiles;   // by kind and name
    std::map<std::string, Profile> usual;                              // the one in force, by kind
    std::map<std::string, std::string> pours, pourSpacing;             // by the id of the poured copper
    std::map<std::string, std::pair<std::string, std::string>> regions;   // by the id of the area: clearance, tracks

    static Point at(Vec2 p) { return {checkedCoord(p.x * kMil), checkedCoord(p.y * kMil)}; }
    static Coord size(double value) { return checkedCoord(value * kMil); }

    void layers() {
        const auto numberOfLayer = [](const Row& row) { return static_cast<int>(std::lround(row.v.contains("number") ? numberAt(row.v, "number") : checkedNumber(row.id))); };
        for (const Row& row : document.rows) {
            if (row.type == "LAYER") {
                const Layer layer = proLayer(numberOfLayer(row));
                if (layer.kind == Layer::Kind::Copper && layer.copper > 0 && trueAt(row.v, "use")) make.inner.insert(layer.copper);
            } else if (row.type == "LINE" || row.type == "ARC" || row.type == "POUR" || row.type == "FILL") {
                const Layer layer = proLayer(static_cast<int>(numberAt(row.v, "layerId")));
                if (layer.kind == Layer::Kind::Copper && layer.copper > 0) make.inner.insert(layer.copper);
            }
        }
        make.layersDone();
        // The layers of the board from the top to the bottom, in mils.
        std::vector<Board::StackLayer> stack;
        bool whole = true;
        for (const Row& row : document.rows) {
            if (row.type != "LAYER_PHYS") continue;
            const int number = numberOfLayer(row);
            const double thick = numberAt(row.v, "thickness"), epsilon = numberAt(row.v, "permittivity");
            const Layer layer = proLayer(number);
            if (layer.kind == Layer::Kind::Copper) {
                const int index = make.index(layer.copper);
                if (index < 0) continue;
                stack.push_back({true, make.board.layerName(index), size(thick), 0});
            } else if (number > 56) {
                stack.push_back({false, stack.size() == static_cast<std::size_t>(make.board.copperLayers) - 1 ? "core" : "prepreg", size(thick), epsilon > 1 ? epsilon : 4.5});
            }
            whole = whole && thick >= 0;
        }
        if (whole && !stack.empty() && std::all_of(stack.begin(), stack.end(), [](const auto& layer) { return layer.thickness > 0; }) &&
            stackupProblem(stack, make.board.copperLayers).empty()) {
            setStackup(make.board, stack);
        }
    }

    // The rules by their kind and name, and those in force everywhere. They are in mils, whatever unit is shown.
    void rules() {
        const auto number = [](const json& list, std::size_t i) { return list.is_array() && i < list.size() ? numberOf(list[i]) : 0.0; };
        const auto from = [&](double value, Coord& into) { if (value > 0) into = size(value); };
        const auto spacing = [&](const json& table, Profile& into) {
            // Rows: track, pad, via... against those before; the row of poured copper is the eighth.
            if (!table.is_array() || table.empty()) return;
            from(number(table[0], 0), into.clearance);
            if (table.size() > 7) from(number(table[7], 0), into.pour);
        };
        static const std::map<std::string, std::string> kinds = {{"1", "SAFE"}, {"2", "OTHER"}, {"3", "TRACK"}, {"5", "RADIUS"}, {"7", "COPPER"}, {"9", "SOLDER"}, {"11", "NET_LENGTH"}};
        for (const Row& row : document.rows) {
            if (row.type != "RULE") continue;
            const json& context = childOf(row.v, "ruleContext");
            const std::string name = textAt(row.v, "name");
            std::string kind = textAt(row.v, "kind");
            Profile profile;
            bool inForce = false;
            if (context.is_object()) {
                inForce = textAt(row.v, "ruleState") == "DEFAULT";
                const auto first = [&](const char* what) -> json {
                    const json& content = childOf(childOf(context, what), "content");
                    return content.is_array() && !content.empty() ? content[0] : json();
                };
                const json& table = childOf(context, "safeSpacing");
                if (kind == "SAFE" && table.is_array() && !table.empty()) spacing(childOf(table[0], "content"), profile);
                if (kind == "TRACK") from(numberAt(first("track"), "stroMin"), profile.minTrack), from(numberAt(first("track"), "stroDef"), profile.track);
                // Half sizes.
                if (kind == "RADIUS") from(2 * numberAt(context, "defRadius"), profile.via), from(2 * numberAt(context, "defInner"), profile.drill);
                if (kind == "OTHER") from(numberAt(context, "holeClearance"), profile.hole);
                if (kind == "SOLDER") profile.mask = std::max<Coord>(0, size(numberAt(context, "padTopExpan")));
                if (kind == "NET_LENGTH") from(numberAt(context, "netLenMin"), profile.shortest), from(numberAt(context, "netLenMax"), profile.longest);
                if (kind == "COPPER") {
                    const json pad = first("mulPad");
                    profile.spokes = textAt(pad, "connType") != "DIRECT";
                    from(numberAt(pad, "spoWidth"), profile.spokeWidth), from(numberAt(pad, "spoSpac"), profile.spokeGap);
                }
            } else {
                // Version 2: the number of the kind, the name, 1 when it is in force, the values with their unit first.
                const auto known = kinds.find(row.id);
                const json& values = childOf(row.v, "values");
                if (known == kinds.end() || !values.is_array() || values.size() < 2) continue;
                kind = known->second;
                inForce = numberAt(row.v, "isDefault") == 1;
                if (kind == "SAFE") spacing(values[1], profile);
                if (kind == "TRACK") {
                    const bool table = values[1].is_object() && !values[1].empty();
                    const json list = table ? *values[1].begin() : values;
                    from(number(list, table ? 0 : 1), profile.minTrack), from(number(list, table ? 1 : 2), profile.track);
                }
                if (kind == "RADIUS") from(2 * number(values, 2), profile.via), from(2 * number(values, 5), profile.drill);
                if (kind == "SOLDER") profile.mask = std::max<Coord>(0, size(number(values, 1)));
                if (kind == "NET_LENGTH") from(number(values, 1), profile.shortest), from(number(values, 2), profile.longest);
                if (kind == "COPPER") {
                    from(number(values, 1), profile.pour), from(number(values, 4), profile.spokeGap), from(number(values, 5), profile.spokeWidth);
                    profile.spokes = values.size() < 4 || textOf(values[3]) == "0";
                }
            }
            profiles[{kind, name}] = profile;
            if (inForce) usual[kind] = profile;
        }
        Rules& rules = make.board.rules;
        const auto into = [](Coord value, Coord& to) { if (value > 0) to = value; };
        into(usual["SAFE"].clearance, rules.clearance);
        into(usual["TRACK"].minTrack, rules.minTrackWidth);
        into(usual["TRACK"].track, rules.trackWidth);
        into(usual["RADIUS"].via, rules.viaDiameter);
        into(usual["RADIUS"].drill, rules.viaDrill);
        into(usual["OTHER"].hole, rules.holeClearance);
        if (usual.count("SOLDER") && usual["SOLDER"].mask >= 0) rules.maskExpansion = usual["SOLDER"].mask;
        if (rules.viaDrill >= rules.viaDiameter) rules.viaDrill = rules.viaDiameter / 2;
        rules.trackWidth = std::max(rules.trackWidth, rules.minTrackWidth);
        if (!profiles.empty()) note("The design rules came over from the board.");

        // What has rules of its own: nets (as classes), poured copper, areas, groups of the same length.
        std::map<std::string, std::vector<std::string>> lengths;
        for (const Row& row : document.rows) {
            if (row.type != "NET") continue;
            const std::string name = row.v.contains("net") ? textAt(row.v, "net") : row.id, group = textAt(row.v, "equalLengthGroupName");
            if (!name.empty() && !group.empty()) lengths[group].push_back(name);
        }
        std::map<std::pair<std::string, std::string>, std::vector<std::string>> classes;
        for (const Row& row : document.rows) {
            if (row.type != "RULE_SELECTOR") continue;
            const json& of = childOf(row.v, "of");
            if (!of.is_array() || of.size() < 2) continue;
            const std::string what = textOf(of[0]), name = textOf(of[1]);
            const json& given = childOf(row.v, "ruleKeyValue");
            const auto chosen = [&](const char* kind, const char* old) {
                const std::string found = textAt(given, kind);
                return found.empty() ? textAt(given, old) : found;
            };
            const std::string safe = chosen("SAFE", "1"), track = chosen("TRACK", "3");
            if (what == "NET" && !name.empty() && (!safe.empty() || !track.empty())) classes[{track, safe}].push_back(name);
            if (what == "REGION") regions[name] = {safe, track};
            if (what == "POUR") {
                pours[name] = chosen("COPPER", "7");
                const std::string kept = textAt(childOf(row.v, "copperValue"), "COPPER");
                if (!kept.empty()) pourSpacing[name] = kept;
            }
            if (what == "EQ_LEN_GRP" && lengths.count(name)) {
                const auto length = profiles.find({"NET_LENGTH", chosen("NET_LENGTH", "11")});
                Board::LengthGroup group;
                group.name = name;
                group.nets = lengths[name];
                if (length != profiles.end() && length->second.longest > 0) {
                    group.target = (length->second.shortest + length->second.longest) / 2;
                    group.tolerance = std::max<Coord>((length->second.longest - length->second.shortest) / 2, 1000);
                }
                if (make.board.findLengthGroup(group.name) < 0) make.board.lengthGroups.push_back(group);
            }
        }
        for (const auto& [names, nets] : classes) {
            NetClass netClass;
            netClass.name = names.first.empty() ? names.second : names.first;
            const Profile track = named("TRACK", names.first), safe = named("SAFE", names.second);
            netClass.trackWidth = track.track;
            netClass.clearance = safe.clearance;
            netClass.patterns = nets;
            if (netClass.trackWidth > 0 || netClass.clearance > 0) rules.classes.push_back(netClass);
        }
    }

    Profile named(const std::string& kind, const std::string& name) const {
        const auto found = profiles.find({kind, name});
        return found == profiles.end() ? Profile{} : found->second;
    }

    const Made* footprintOf(const std::string& id) {
        if (const auto found = footprints.find(id); found != footprints.end()) return &found->second;
        const auto drawn = project.footprints.find(id);
        if (drawn == project.footprints.end()) return nullptr;
        Made made;
        const auto title = project.titles.find(id);
        made.footprint.name = title == project.titles.end() || title->second.empty() ? id : title->second;
        Vec2 origin{};
        for (const Row& row : drawn->second->rows) if (row.type == "CANVAS") origin = {numberAt(row.v, "originX"), numberAt(row.v, "originY")};
        const Place place = [origin](Vec2 p) { return at({p.x - origin.x, p.y - origin.y}); };
        for (const Row& row : drawn->second->rows) element(row, made.drawn, place, &made.footprint, false);
        for (FootprintGraphic& graphic : made.drawn.graphics) made.footprint.graphics.push_back(std::move(graphic));
        made.drawn.graphics.clear();
        return &(footprints[id] = std::move(made));
    }

    void part(const Row& component, const std::vector<const Row*>& attributes, const std::vector<const Row*>& nets) {
        std::map<std::string, std::string> own = textsOf(childOf(component.v, "attrs"));
        const Row* designator = nullptr;
        for (const Row* row : attributes) {
            const std::string key = textAt(row->v, "key");
            own[key] = textAt(row->v, "value");
            if (key == "Designator") designator = row;
        }
        const auto device = project.devices.find(own["Device"]);
        const std::map<std::string, std::string> values = resolvedAll(together(device == project.devices.end() ? nullptr : &device->second, own));
        const auto valueAt = [&](const char* name) {
            const auto found = values.find(name);
            return found == values.end() ? std::string() : found->second;
        };
        const Made* made = footprintOf(valueAt("Footprint"));
        if (!made) {
            note("A part whose footprint is not in the file was left out.");
            return;
        }
        Footprint footprint = made->footprint;
        footprint.position = at({numberAt(component.v, "x"), numberAt(component.v, "y")});
        const double turn = numberAt(component.v, "angle");
        footprint.side = static_cast<int>(numberAt(component.v, "layerId", 1)) == 2 ? Side::Back : Side::Front;
        // On the back EasyEDA turns a part over its level axis, ctrlBOARD over its upright one: half a turn between them.
        footprint.rotation = wholeTurn(footprint.side == Side::Back ? turn + 180 : turn);
        footprint.locked = trueAt(component.v, "locked");
        footprint.reference = valueAt("Designator");
        if (footprint.reference.empty() || endsWith(footprint.reference, "?")) footprint.reference = make.freeName(prefixOf(footprint.reference));
        footprint.value = valueOf(values);
        footprint.fields = partFields(values);
        footprint.doNotPlace = lower(valueAt("Add into BOM")) == "no" && lower(valueAt("Convert to PCB")) == "no";
        for (const Row* row : nets) {
            const std::string number = textAt(row->v, "num");
            const int net = make.net(textAt(row->v, "padNet"));
            for (Pad& pad : footprint.pads) if (pad.name == number && pad.type != PadType::Mechanical) pad.net = net;
        }
        if (designator && trueAt(designator->v, "valueVisible") && designator->v.contains("x") && designator->v["x"].is_number()) {
            const Layer layer = proLayer(static_cast<int>(numberAt(designator->v, "layerId", 3)));
            if (layer.kind == Layer::Kind::Drawing) {
                // From its place on the board into the part.
                const Point there = at({numberAt(designator->v, "x"), numberAt(designator->v, "y")});
                const double angle = -footprint.rotation * kPi / 180, c = std::cos(angle), s = std::sin(angle);
                const double dx = static_cast<double>(there.x - footprint.position.x), dy = static_cast<double>(there.y - footprint.position.y);
                const bool back = footprint.side == Side::Back;
                Lettering letters = letteringOf(designator->v, "${REFERENCE}");
                letters.at = {toCoord((back ? -1 : 1) * (dx * c - dy * s)), toCoord(dx * s + dy * c)};
                // On the back the angle is that seen from there.
                letters.rotation = back ? letters.rotation + footprint.rotation : letters.rotation - footprint.rotation;
                footprint.graphics.push_back(textGraphic(letters, footprint.reference, back ? layer.turned() : layer));
            }
        }
        make.take(made->drawn, &footprint);
        make.board.footprints.push_back(std::move(footprint));
    }

    static Lettering letteringOf(const json& v, const std::string& text) {
        Lettering letters;
        letters.text = text;
        letters.size = size(numberAt(v, "fontSize", 45) * 0.7);
        letters.pen = size(numberAt(v, "strokeWidth", 6));
        letters.rotation = numberAt(v, "angle");
        const std::string origin = textAt(v, "origin");
        if (!origin.empty() && std::isdigit(static_cast<unsigned char>(origin[0]))) {
            // 1 to 9: column by column from the left, each from the top.
            const int place = std::clamp(std::atoi(origin.c_str()), 1, 9) - 1;
            letters.align = place / 3 - 1;
            letters.valign = 1 - place % 3;
        } else {
            letters.align = origin.find("LEFT") != std::string::npos ? -1 : origin.find("RIGHT") != std::string::npos ? 1 : 0;
            letters.valign = origin.find("BOTTOM") != std::string::npos ? -1 : origin.find("TOP") != std::string::npos ? 1 : 0;
            if (origin.empty()) letters.align = letters.valign = -1;
        }
        return letters;
    }

    void pad(const Row& row, const Place& place, Footprint& part) {
        const json& v = row.v;
        const Layer layer = proLayer(static_cast<int>(numberAt(v, "layerId", 1)));
        Pad made;
        made.name = textAt(v, "num");
        made.offset = place({numberAt(v, "centerX"), numberAt(v, "centerY")});
        made.rotation = wholeTurn(numberAt(v, "padAngle"));
        // ["ROUND", w, h] of version 2 is {"holeType": "ROUND", "width": w, "height": h} of version 3.
        const auto measures = [](const json& of, const char* name, std::string& kind, double& w, double& h, json& rest) {
            if (of.is_array() && !of.empty()) {
                kind = textOf(of[0]);
                if (of.size() > 1 && of[1].is_array()) rest = of[1];
                else w = of.size() > 1 ? numberOf(of[1]) : 0, h = of.size() > 2 ? numberOf(of[2]) : 0, rest = of.size() > 3 ? of[3] : json();
            } else if (of.is_object()) {
                kind = textAt(of, name);
                w = numberAt(of, "width"), h = numberAt(of, "height");
                rest = of.contains("path") ? of["path"] : of.contains("radius") ? of["radius"] : json();
            }
        };
        std::string shape, hole;
        double w = 0, h = 0, holeW = 0, holeH = 0;
        json rest, unused;
        measures(childOf(v, "defaultPad"), "padType", shape, w, h, rest);
        measures(childOf(v, "hole"), "holeType", hole, holeW, holeH, unused);
        made.width = size(std::abs(w)), made.height = size(std::abs(h));
        if (holeW > 0 || holeH > 0) {
            made.type = v.contains("plated") && !v["plated"].is_null() && !trueAt(v, "plated") ? PadType::Mechanical : PadType::ThroughHole;
            // The slot has an angle of its own against the pad.
            const double turned = std::fmod(std::abs(numberAt(v, "relativeAngle")), 180);
            if (turned > 45 && turned < 135) std::swap(holeW, holeH);
            made.drill = size(holeW);
            if (hole == "SLOT" && std::abs(holeW - holeH) > 0.01) made.drillHeight = size(holeH);
        } else if (layer.kind == Layer::Kind::Copper) {
            made.opposite = layer.copper < 0;
        } else {
            note("Pads on layers without copper were left out.");
            return;
        }
        if (shape == "POLY" || shape == "POLYGON") {
            std::vector<Point> corners;
            for (const Way& way : proWays(rest)) {
                corners = cornersOf(way, place);
                if (corners.size() >= 3) break;
            }
            if (corners.size() >= 3) setPadOutline(made, corners); else setPadShape(made, "RECT");
        } else {
            setPadShape(made, shape);
            if (shape == "RECT" && rest.is_number() && numberOf(rest) > 0) {
                made.shape = PadShape::RoundRect;
                made.cornerRatio = std::clamp(numberOf(rest) / 100, 0.0, 0.5);
            }
        }
        if (made.width <= 0 || made.height <= 0) {
            if (made.drill <= 0) {
                note("Pads without a size were left out.");
                return;
            }
            made.width = made.drill, made.height = made.drillHeight > 0 ? made.drillHeight : made.drill;
            made.shape = made.drillHeight > 0 ? PadShape::Oval : PadShape::Circle;
        }
        if (made.type == PadType::Mechanical && !padSlot(made)) made.shape = PadShape::Circle, made.width = made.height = made.drill;
        const json& special = childOf(v, "specialPad");
        if (special.is_array() && !special.empty()) note("Pads with another shape on other layers have one shape on all.");
        const char* side = made.opposite ? "bottom" : "top";
        const auto expansion = [&](const char* what) -> std::optional<double> {
            const json& value = childOf(v, (std::string(side) + what).c_str());
            return value.is_number() ? std::optional<double>(numberOf(value)) : std::nullopt;
        };
        if (const auto paste = expansion("PasteExpansion"); paste && *paste != 0 && made.type == PadType::Smd) {
            made.pasteShrink = size(-*paste);
            if (2 * *made.pasteShrink >= std::min(made.width, made.height)) made.pasteShrink.reset(), made.noPaste = true;
        }
        if (const auto mask = expansion("SolderExpansion")) {
            const Coord wide = std::max(size(*mask), -std::min(made.width, made.height) / 2);
            if (wide != make.board.rules.maskExpansion) made.maskExpansion = wide;
        }
        part.pads.push_back(std::move(made));
    }

    void element(const Row& row, Drawn& drawn, const Place& place, Footprint* part, bool onBoard) {
        const json& v = row.v;
        const std::string& kind = row.type;
        const Layer layer = proLayer(static_cast<int>(numberAt(v, "layerId", 0)));
        const std::string net = textAt(v, "netName");
        const json& path = childOf(v, "path");
        if (kind == "LINE") {
            Way way;
            line(way, {numberAt(v, "startX"), numberAt(v, "startY")}, {numberAt(v, "endX"), numberAt(v, "endY")});
            drawn.stroke({way}, layer, size(numberAt(v, "width", 10)), net, place);
        } else if (kind == "ARC") {
            Way way;
            turnedArc(way, {numberAt(v, "startX"), numberAt(v, "startY")}, {numberAt(v, "endX"), numberAt(v, "endY")}, numberAt(v, "angle"));
            drawn.stroke({way}, layer, size(numberAt(v, "width", 10)), net, place);
        } else if (kind == "POLY") {
            drawn.stroke(proWays(path), layer, size(numberAt(v, "width")), net, place);
        } else if (kind == "FILL") {
            // Version 2 writes the angles of arcs in fills of a board ten times too large.
            const bool tenfold = onBoard && row.v.contains("fillStyle") && !row.v["fillStyle"].is_string();
            drawn.fill(proWays(path, tenfold ? 0.1 : 1), layer, net, place);
        } else if (kind == "VIA") {
            Via via;
            via.net = make.net(net);
            via.position = place({numberAt(v, "centerX"), numberAt(v, "centerY")});
            via.drill = size(numberAt(v, "holeDiameter"));
            via.diameter = size(numberAt(v, "viaDiameter"));
            if (via.diameter <= 0 || via.drill <= 0) return;
            if (part) {
                Pad pad;
                pad.type = PadType::ThroughHole;
                pad.shape = PadShape::Circle;
                pad.offset = via.position;
                pad.width = pad.height = via.diameter;
                pad.drill = via.drill;
                part->pads.push_back(pad);
                return;
            }
            if (const std::string rule = textAt(v, "ruleName"); !rule.empty()) note("Blind and buried vias came over as vias through the board: set their layers anew.");
            make.board.vias.push_back(via);
        } else if (kind == "POUR") {
            pour(row, layer, place);
        } else if (kind == "REGION") {
            region(row, layer, drawn, place);
        } else if (kind == "PAD") {
            if (part) return pad(row, place, *part);
            Footprint alone;
            alone.name = "Pad";
            alone.position = place({numberAt(v, "centerX"), numberAt(v, "centerY")});
            pad(row, [&](Vec2 p) {
                const Point there = place(p);
                return Point{there.x - alone.position.x, there.y - alone.position.y};
            }, alone);
            if (alone.pads.empty()) return;
            Pad& made = alone.pads[0];
            if (made.type != PadType::Mechanical) made.net = make.net(net);
            alone.reference = make.freeName(made.type == PadType::Mechanical ? "H" : "PAD");
            if (made.opposite) {
                alone.side = Side::Back;
                made.opposite = false;
                made.rotation = wholeTurn(-made.rotation);
                for (Point& p : made.outline) p.x = -p.x;
            }
            make.board.footprints.push_back(alone);
        } else if (kind == "STRING" || (kind == "ATTR" && part)) {
            // Texts of a footprint: its designator is written where the board has it.
            const std::string text = textAt(v, kind == "STRING" ? "text" : "value");
            if (kind == "ATTR") return;
            if (text.empty() || (layer.kind != Layer::Kind::Drawing && layer.kind != Layer::Kind::Copper)) return;
            if (beyondLetterings(text) && core::outlineFontWith(text).empty()) note("Texts in Chinese are drawn as boxes: no font on this machine has them.");
            Lettering letters = letteringOf(v, text);
            letters.at = place({numberAt(v, "x"), numberAt(v, "y")});
            if (layer.back) letters.rotation = -letters.rotation;
            const FootprintGraphic written = textGraphic(letters, text, layer);
            if (layer.kind == Layer::Kind::Drawing) {
                drawn.graphics.push_back(written);
                return;
            }
            // Letters in copper are copper of no net.
            PlacedGraphic placed;
            placed.graphic = &written;
            placed.back = written.back;
            placed.points = {written.a};
            placed.text = written.text;
            placed.rotation = written.rotation;
            const Coord pen = std::max(textPenWidth(written), fromMm(0.1));
            for (const auto& [from, to] : placedTextStrokes(placed)) {
                if (!(from == to)) drawn.copper.push_back({layer.copper, {}, {}, from, to, 0, pen});
            }
        } else if (kind == "IMAGE") {
            image(v, layer, drawn, place);
        } else if (kind == "OBJ") {
            note("Pictures laid under the board were left out.");
        }
    }

    // A drawing with points of its own, laid into a box whose upper left corner is given.
    void image(const json& v, const Layer& layer, Drawn& drawn, const Place& place) {
        const std::vector<Way> ways = proWays(childOf(v, "path"));
        Vec2 low{1e300, 1e300}, high{-1e300, -1e300};
        for (const Way& way : ways) {
            for (const Piece& piece : way.pieces) {
                for (const Vec2 p : {piece.a, piece.b}) low = {std::min(low.x, p.x), std::min(low.y, p.y)}, high = {std::max(high.x, p.x), std::max(high.y, p.y)};
            }
        }
        if (!(high.x > low.x) || !(high.y > low.y)) return;
        const Vec2 corner{numberAt(v, "startX"), numberAt(v, "startY")};
        const double sx = numberAt(v, "width") / (high.x - low.x), sy = numberAt(v, "height") / (high.y - low.y);
        const double angle = numberAt(v, "angle") * kPi / 180, c = std::cos(angle), s = std::sin(angle);
        const bool mirrored = trueAt(v, "mirror") != layer.back;
        drawn.fill(ways, layer, {}, [&](Vec2 p) {
            const double x = (p.x - low.x) * sx * (mirrored ? -1 : 1), y = (p.y - high.y) * sy;
            return place({corner.x + x * c - y * s, corner.y + x * s + y * c});
        });
    }

    void pour(const Row& row, const Layer& layer, const Place& place) {
        if (layer.kind != Layer::Kind::Copper) return;
        const json& v = row.v;
        Profile own = usual.count("COPPER") ? usual.at("COPPER") : Profile{};
        if (own.pour <= 0 && usual.count("SAFE")) own.pour = usual.at("SAFE").pour;
        if (const auto chosen = pours.find(row.id); chosen != pours.end() && profiles.count({"COPPER", chosen->second})) {
            const Coord before = own.pour;
            own = profiles.at({"COPPER", chosen->second});
            if (own.pour <= 0) own.pour = before;
        }
        if (const auto chosen = pourSpacing.find(row.id); chosen != pourSpacing.end()) {
            if (const Coord kept = named("SAFE", chosen->second).pour; kept > 0) own.pour = kept;
        }
        const json& type = childOf(v, "pourType");
        const std::string style = type.is_array() && !type.empty() ? textOf(type[0]) : textAt(type, "pourType");
        for (const Way& way : proWays(childOf(v, "path"))) {
            Zone zone;
            zone.outline = cornersOf(way, place);
            if (zone.outline.size() > 1 && zone.outline.front() == zone.outline.back()) zone.outline.pop_back();
            zone.layer = make.index(layer.copper);
            if (zone.outline.size() < 3 || zone.layer < 0) continue;
            zone.net = make.net(textAt(v, "netName"));
            zone.name = textAt(v, "name");
            zone.minWidth = fromMm(0.1);
            zone.clearance = own.pour;
            zone.padConnection = own.spokes ? Zone::PadConnection::Thermal : Zone::PadConnection::Solid;
            if (own.spokeGap > 0) zone.thermalGap = own.spokeGap;
            if (own.spokeWidth > 0) zone.spokeWidth = std::max(own.spokeWidth, zone.minWidth);
            zone.keepIslands = trueAt(v, "keepIsland");
            zone.priority = std::clamp(1000 - static_cast<int>(numberAt(v, "order")), 0, 1000);
            if (style.find("GRID") != std::string::npos) zone.hatched = true;
            make.board.zones.push_back(std::move(zone));
        }
    }

    void region(const Row& row, const Layer& layer, Drawn& drawn, const Place& place) {
        const json& v = row.v;
        KeptFree area;
        area.copper = false;
        const json& kinds = childOf(v, "prohibitType");
        if (kinds.is_array()) {
            for (const json& one : kinds) {
                const std::string kind = textOf(one);
                if (kind == "COMPONENT" || kind == "2") area.parts = true;
                else if (kind == "TRACK" || kind == "5") area.tracks = true;
                else if (kind == "VIA" || kind == "3") area.vias = true;
                else if (kind == "COPPER" || kind == "FILL" || kind == "PLANE" || kind == "6" || kind == "7" || kind == "8") area.copper = true;
            }
        }
        if (!area.parts && !area.tracks && !area.vias && !area.copper) {
            const auto rules = regions.find(row.id);
            if (rules == regions.end()) return;
            const Profile safe = named("SAFE", rules->second.first), track = named("TRACK", rules->second.second);
            for (std::vector<Point>& shape : shapesOf(proWays(childOf(v, "path")), place)) {
                RuleArea own;
                own.name = textAt(v, "name");
                own.layer = layer.kind == Layer::Kind::Copper ? make.index(layer.copper) : -1;
                own.outline = std::move(shape);
                own.clearance = safe.clearance;
                own.minTrackWidth = track.minTrack;
                own.trackWidth = track.track;
                if (own.clearance > 0 || own.minTrackWidth > 0) make.board.ruleAreas.push_back(std::move(own));
            }
            return;
        }
        area.layer = layer.kind == Layer::Kind::Copper ? layer.copper : kEveryLayer;
        for (std::vector<Point>& shape : shapesOf(proWays(childOf(v, "path")), place)) {
            area.outline = std::move(shape);
            drawn.areas.push_back(area);
        }
    }
};

class ProSchematic {
public:
    ProSchematic(const ProProject& from, const Note& say) : project(from), note(say) { make.note = say; }

    Schematic read(const std::vector<ProProject::Page>& pages, const std::string& title, KicadProjectReport* report) {
        for (const ProProject::Page& page : pages) {
            sheet = make.add(page.name);
            readPage(*page.document);
        }
        Schematic top = make.done(report);
        if (top.sheet.title.empty()) top.sheet.title = title;
        return top;
    }

private:
    struct Unit {
        std::string id;
        std::vector<SymbolPin> pins;
        std::vector<std::string> pinIds;
        std::vector<SymbolGraphic> graphics;
    };
    struct Drawing {
        int type = 2;   // 2 a part, 18 a net flag, 19 a net port, 20 the frame of a sheet, 22 a short
        std::vector<Unit> units;
        bool showsName = false, showsNumber = false;
        std::string netName;
    };
    const ProProject& project;
    SheetMaker make;
    Note note;
    std::size_t sheet = 0;
    std::map<std::string, Drawing> drawings;

    // The sheets and symbols of version 2 have their y upwards, those of version 3 downwards.
    double up() const { return project.third ? -1 : 1; }
    Point at(Vec2 p) const { return onSheet({p.x, up() * p.y}); }
    static int quarter(double degrees) { return static_cast<int>(std::lround(wholeTurn(degrees) / 90)) % 4 * 90; }
    static Coord letterSize(double points) { return toCoord(std::clamp(points > 0 ? points : 10.0, 2.0, 300.0) * 0.7 * kTenMil); }

    // The height of the letters of a text: its own (version 3) or that of its style.
    static Coord heightOf(const json& v, const std::map<std::string, const json*>& styles) {
        double size = numberAt(v, "fontSize");
        if (size <= 0) {
            const auto style = styles.find(textAt(v, "style"));
            if (style != styles.end()) size = numberAt(*style->second, "fontSize");
        }
        return letterSize(size);
    }

    static std::map<std::string, const json*> stylesOf(const Document& document) {
        std::map<std::string, const json*> styles;
        for (const Row& row : document.rows) if (row.type == "FONTSTYLE" || row.type == "LINESTYLE") styles[row.id] = &row.v;
        return styles;
    }

    static SymbolGraphic lookOf(const json& v, const std::map<std::string, const json*>& styles) {
        SymbolGraphic look;
        look.stroke = SymbolGraphic::Stroke::Solid;
        const auto style = styles.find(textAt(v, "style"));
        const json& from = style == styles.end() ? v : *style->second;
        const std::string stroke = textAt(from, "strokeStyle"), colour = lower(textAt(from, "strokeColor"));
        if (stroke == "1" || stroke == "DASHED" || stroke == "3") look.stroke = SymbolGraphic::Stroke::Dashed;
        if (stroke == "2" || stroke == "DOTTED") look.stroke = SymbolGraphic::Stroke::Dotted;
        if (colour.size() == 7 && colour[0] == '#') look.colour = colour;
        if (const double width = numberAt(from, "strokeWidth"); width > 1) look.width = std::min(toCoord(width * kTenMil), fromMm(5));
        return look;
    }

    static bool filled(const json& v, const std::map<std::string, const json*>& styles) {
        const auto style = styles.find(textAt(v, "style"));
        const std::string colour = lower(textAt(style == styles.end() ? v : *style->second, "fillColor"));
        return !colour.empty() && colour != "none" && colour != "#ffffff" && colour != "transparent";
    }

    // Lines and shapes of a symbol or of a sheet. False: something else.
    bool shapes(const Row& row, std::vector<SymbolGraphic>& into, const std::map<std::string, const json*>& styles, bool plain) const {
        const json& v = row.v;
        std::vector<Way> ways;
        bool closed = false;
        if (row.type == "RECT") {
            const Vec2 a{numberAt(v, "dotX1"), numberAt(v, "dotY1")}, b{numberAt(v, "dotX2"), numberAt(v, "dotY2")};
            Way box;
            box.closed = closed = true;
            line(box, a, {b.x, a.y}), line(box, {b.x, a.y}, b), line(box, b, {a.x, b.y}), line(box, {a.x, b.y}, a);
            ways = {box};
        } else if (row.type == "CIRCLE") {
            ways = {circleWay({numberAt(v, "centerX"), numberAt(v, "centerY")}, numberAt(v, "radius"))};
            closed = true;
        } else if (row.type == "ELLIPSE") {
            const Vec2 centre{numberAt(v, "centerX"), numberAt(v, "centerY")};
            const double rx = std::abs(numberAt(v, "radiusX")), ry = std::abs(numberAt(v, "radiusY"));
            closed = true;
            if (std::abs(rx - ry) < 1e-6) {
                ways = {circleWay(centre, rx)};
            } else {
                Way round;
                round.closed = true;
                svgArc(round, {centre.x - rx, centre.y}, rx, ry, 0, false, true, {centre.x + rx, centre.y});
                svgArc(round, {centre.x + rx, centre.y}, rx, ry, 0, false, true, {centre.x - rx, centre.y});
                ways = {round};
            }
        } else if (row.type == "ARC") {
            Way arc;
            arc.pieces.push_back({{numberAt(v, "startX"), numberAt(v, "startY")}, {numberAt(v, "endX"), numberAt(v, "endY")}, {numberAt(v, "referX"), numberAt(v, "referY")}, true});
            ways = {arc};
        } else if (row.type == "BEZIER" || row.type == "POLY") {
            const json& points = childOf(v, row.type == "POLY" ? "points" : "controls");
            std::vector<Vec2> corners;
            if (points.is_array()) {
                // Numbers one after another, or points {"x": , "y": }.
                if (!points.empty() && points[0].is_object()) {
                    for (const json& p : points) corners.push_back({numberAt(p, "x"), numberAt(p, "y")});
                } else {
                    for (std::size_t i = 1; i < points.size(); i += 2) corners.push_back({numberOf(points[i - 1]), numberOf(points[i])});
                }
            }
            Way way;
            if (row.type == "BEZIER") {
                for (std::size_t i = 3; i < corners.size(); i += 3) curve(way, corners[i - 3], corners[i - 2], corners[i - 1], corners[i]);
            } else {
                for (std::size_t i = 1; i < corners.size(); ++i) line(way, corners[i - 1], corners[i]);
                closed = trueAt(v, "closed") || (corners.size() > 2 && corners.front().x == corners.back().x && corners.front().y == corners.back().y);
                way.closed = closed;
            }
            ways = {way};
        } else {
            return false;
        }
        drawWays(into, ways, closed && filled(v, styles), [this](Vec2 p) { return at(p); }, plain ? SymbolGraphic{} : lookOf(v, styles));
        return true;
    }

    const Drawing* drawingOf(const std::string& id) {
        if (const auto found = drawings.find(id); found != drawings.end()) return &found->second;
        const auto given = project.symbols.find(id);
        if (given == project.symbols.end()) return nullptr;
        const Document& document = *given->second;
        const std::map<std::string, const json*> styles = stylesOf(document);
        Drawing made;
        // In version 3 the kind is a number of its own, or the name of it.
        const double kind = numberAt(document.meta, "symbolType", numberAt(document.meta, "docType", 2));
        made.type = kind > 0 ? static_cast<int>(kind) : 2;
        std::map<std::string, std::map<std::string, std::pair<std::string, bool>>> of;   // values of the pins
        for (const Row& row : document.rows) {
            if (row.type != "ATTR") continue;
            const std::string parent = textAt(row.v, "parentId"), key = textAt(row.v, "key");
            // Not said: shown.
            const json& shown = childOf(row.v, "valueVisible");
            of[parent][key] = {textAt(row.v, "value"), shown.is_null() || trueAt(row.v, "valueVisible")};
            if (parent.empty() && key == "Global Net Name") made.netName = textAt(row.v, "value");
        }
        std::map<std::string, std::size_t> unitOf;
        std::size_t current = 0;
        const auto unitFor = [&](const Row& row) -> Unit& {
            // Version 3 says of each thing which part it is in; in version 2 it stands after it.
            const std::string part = textAt(row.v, "partId");
            if (!part.empty()) {
                const auto found = unitOf.find(part);
                if (found != unitOf.end()) return made.units[found->second];
            }
            if (made.units.empty()) made.units.emplace_back();
            return made.units[std::min(current, made.units.size() - 1)];
        };
        for (const Row& row : document.rows) {
            if (row.type != "PART") continue;
            unitOf[row.id] = made.units.size();
            made.units.emplace_back();
            made.units.back().id = row.id;
        }
        for (const Row& row : document.rows) {
            if (row.type == "PART") {
                current = unitOf[row.id];
                continue;
            }
            Unit& unit = unitFor(row);
            if (row.type == "PIN") {
                SymbolPin pin;
                pin.at = at({numberAt(row.v, "x"), numberAt(row.v, "y")});
                pin.length = std::max<Coord>(0, toCoord(numberAt(row.v, "length") * kTenMil));
                pin.angle = quarter(up() * numberAt(row.v, "rotation"));
                const auto& values = of[row.id];
                const auto value = [&](std::initializer_list<const char*> names) -> std::pair<std::string, bool> {
                    for (const char* name : names) if (const auto found = values.find(name); found != values.end()) return found->second;
                    return {"", false};
                };
                const auto name = value({"Pin Name", "NAME"}), number = value({"Pin Number", "NUMBER"}), type = value({"Pin Type"});
                pin.name = plainText(name.first);
                pin.number = number.first;
                made.showsName = made.showsName || (name.second && !pin.name.empty());
                made.showsNumber = made.showsNumber || number.second;
                pin.type = type.first == "IN" ? PinType::Input : type.first == "OUT" ? PinType::Output : type.first == "BI" ? PinType::Bidirectional
                           : type.first == "Passive" ? PinType::Passive : PinType::Unspecified;
                const std::string shape = textAt(row.v, "pinShape");
                if (shape == "2" || shape.find("INVERTED") != std::string::npos) {
                    // A small circle where the pin meets the body.
                    const double angle = pin.angle * kPi / 180;
                    const double along = static_cast<double>(pin.length) - 1.5 * kTenMil * 1;
                    SymbolGraphic circle;
                    circle.kind = SymbolGraphic::Kind::Circle;
                    circle.radius = toCoord(1.5 * kTenMil);
                    circle.a = {pin.at.x + toCoord(along * std::cos(angle)), pin.at.y + toCoord(along * std::sin(angle))};
                    unit.graphics.push_back(circle);
                }
                unit.pins.push_back(std::move(pin));
                unit.pinIds.push_back(row.id);
            } else if (row.type == "TEXT") {
                const std::string words = plainText(textAt(row.v, "value"));
                if (words.empty() || !childOf(row.v, "x").is_number()) continue;
                SymbolGraphic letters;
                letters.kind = SymbolGraphic::Kind::Text;
                letters.text = words;
                letters.radius = heightOf(row.v, styles);
                letters.a = at({numberAt(row.v, "x"), numberAt(row.v, "y")});
                const std::string align = textAt(row.v, "align");
                if (align.find("CENTER") == std::string::npos && align.find("RIGHT") == std::string::npos) letters.a.x += toCoord(0.3 * static_cast<double>(letters.radius) * static_cast<double>(words.size()));
                if (align.find("MIDDLE") == std::string::npos) letters.a.y += letters.radius / 2;
                unit.graphics.push_back(letters);
            } else if (row.type == "OBJ") {
                if (made.type == 2) note("Pictures inside symbols were left out.");
            } else {
                shapes(row, unit.graphics, styles, true);
            }
        }
        if (made.units.empty()) made.units.emplace_back();
        return &(drawings[id] = std::move(made));
    }

    void readPage(const Document& document) {
        const std::map<std::string, const json*> styles = stylesOf(document);
        std::map<std::string, std::vector<const Row*>> attributes;
        std::map<std::string, std::vector<std::pair<Point, Point>>> lines;   // of the wires, by their id
        std::vector<const Row*> wires, components, buses;
        Schematic& page = make.sheets[sheet];
        for (const Row& row : document.rows) {
            if (row.type == "ATTR") {
                attributes[textAt(row.v, "parentId")].push_back(&row);
            } else if (row.type == "WIRE") {
                wires.push_back(&row);
                const json& path = childOf(row.v, "path");
                if (!path.is_array()) continue;
                for (const json& run : path) {
                    if (!run.is_array()) continue;
                    for (std::size_t i = 3; i < run.size(); i += 2) lines[row.id].push_back({at({numberOf(run[i - 3]), numberOf(run[i - 2])}), at({numberOf(run[i - 1]), numberOf(run[i])})});
                }
            } else if (row.type == "LINE") {
                lines[textAt(row.v, "lineGroup")].push_back({at({numberAt(row.v, "startX"), numberAt(row.v, "startY")}), at({numberAt(row.v, "endX"), numberAt(row.v, "endY")})});
            } else if (row.type == "BUS") {
                buses.push_back(&row);
            } else if (row.type == "COMPONENT") {
                components.push_back(&row);
            } else if (row.type == "TEXT") {
                const std::string words = plainText(textAt(row.v, "value"));
                if (words.empty() || !childOf(row.v, "x").is_number()) continue;
                SchText text;
                text.text = words;
                text.at = at({numberAt(row.v, "x"), numberAt(row.v, "y")});
                text.size = heightOf(row.v, styles);
                text.rotation = quarter(numberAt(row.v, "rotation")) % 180 == 0 ? 0 : 90;
                page.texts.push_back(text);
            } else if (row.type == "OBJ") {
                std::string address = textAt(row.v, "content");
                if (startsWith(address, "blob:")) address = [&] {
                    const auto found = project.pictures.find(address.substr(5));
                    return found == project.pictures.end() ? std::string() : found->second;
                }();
                const Vec2 a{numberAt(row.v, "startX"), numberAt(row.v, "startY")};
                placePicture(page, address, at(a), at({a.x + numberAt(row.v, "width"), a.y - up() * numberAt(row.v, "height")}), quarter(numberAt(row.v, "rotation")), note);
            } else {
                shapes(row, page.drawings, styles, false);
            }
        }
        std::vector<Point> named;   // pins of net flags and ports: a wire on one has its name from it
        for (const Row* component : components) part(*component, attributes, named);
        for (const Row* wire : wires) {
            const auto& run = lines[wire->id];
            const SymbolGraphic drawn = lookOf(wire->v, styles);
            const SchLine look{drawn.width, {}, drawn.stroke == SymbolGraphic::Stroke::Solid ? SymbolGraphic::Stroke::Default : drawn.stroke};
            for (const auto& [a, b] : run) if (!(a == b)) page.wires.push_back({a, b, false, look});
            if (run.empty()) continue;
            const Row* net = nullptr;
            for (const Row* row : attributes[wire->id]) if (textAt(row->v, "key") == "NET") net = row;
            if (!net) continue;
            const std::string name = plainText(textAt(net->v, "value"));
            if (name.empty() || name[0] == '$') continue;   // the name EasyEDA gave it by itself
            const auto onRun = [&](Point p) {
                return std::any_of(run.begin(), run.end(), [&](const auto& piece) {
                    return pointSegmentDistance(toVec(p), toVec(piece.first), toVec(piece.second)) < 1;
                });
            };
            if (!trueAt(net->v, "valueVisible") && std::any_of(named.begin(), named.end(), onRun)) continue;
            // The name goes on the wire, at the place nearest to where it is written.
            Point best = run.front().first;
            if (childOf(net->v, "x").is_number()) {
                const Point written = at({numberAt(net->v, "x"), numberAt(net->v, "y")});
                double least = 1e300;
                for (const auto& [a, b] : run) {
                    const Point corner{std::clamp(written.x, std::min(a.x, b.x), std::max(a.x, b.x)), std::clamp(written.y, std::min(a.y, b.y), std::max(a.y, b.y))};
                    for (const Point p : a.x == b.x || a.y == b.y ? std::vector<Point>{corner} : std::vector<Point>{a, b}) {
                        const double far = std::hypot(static_cast<double>(p.x - written.x), static_cast<double>(p.y - written.y));
                        if (far < least) least = far, best = p;
                    }
                }
            }
            SchLabel label;
            label.net = name;
            label.at = best;
            make.netSheets[name].insert(sheet);
            page.labels.push_back(label);
        }
        if (!buses.empty()) note("Buses were left out: the wires on them keep their names.");
        // Where three ends of one wire meet its lines cross in a dot.
        for (const auto& [id, run] : lines) {
            for (const auto& [a, b] : run) make.dots[sheet].push_back(a), make.dots[sheet].push_back(b);
        }
    }

    void part(const Row& component, std::map<std::string, std::vector<const Row*>>& attributes, std::vector<Point>& named) {
        Schematic& page = make.sheets[sheet];
        std::map<std::string, std::string> own = textsOf(childOf(component.v, "attrs"));
        std::map<std::string, const Row*> rows;
        for (const Row* row : attributes[component.id]) {
            const std::string key = textAt(row->v, "key");
            own[key] = textAt(row->v, "value");
            rows[key] = row;
        }
        const auto device = project.devices.find(own["Device"]);
        const std::map<std::string, std::string> values = resolvedAll(together(device == project.devices.end() ? nullptr : &device->second, own));
        const auto valueAt = [&](const char* name) {
            const auto found = values.find(name);
            return found == values.end() ? std::string() : found->second;
        };
        if (own["Symbol"].empty() && device == project.devices.end()) return;
        const Drawing* drawing = drawingOf(valueAt("Symbol"));
        if (!drawing) {
            note("A part whose symbol is not in the file was left out.");
            return;
        }
        if (drawing->type == 20) {
            note("The frames of the sheets were left out: the frame of ctrlBOARD is used.");
            return;
        }
        const std::string partId = textAt(component.v, "partId");
        std::size_t index = 0;
        for (std::size_t i = 0; i < drawing->units.size(); ++i) if (drawing->units[i].id == partId) index = i;
        const Unit& unit = drawing->units[index];
        SheetPart made;
        made.sheet = sheet;
        made.position = at({numberAt(component.v, "x"), numberAt(component.v, "y")});
        made.rotation = quarter(numberAt(component.v, "rotation"));
        made.mirror = trueAt(component.v, "isMirror");
        SchSymbol placed;
        placed.position = made.position;
        placed.rotation = made.rotation;
        placed.mirror = made.mirror;
        std::vector<Point> ends;
        for (const SymbolPin& pin : unit.pins) ends.push_back(symbolPoint(placed, pin.at));
        // Marks of open pins.
        for (std::size_t i = 0; i < unit.pinIds.size(); ++i) {
            for (const std::string& id : {component.id + unit.pinIds[i], component.id + "-" + unit.pinIds[i]}) {
                const auto found = attributes.find(id);
                if (found == attributes.end()) continue;
                for (const Row* row : found->second) {
                    if (textAt(row->v, "key") == "NO_CONNECT" && lower(textAt(row->v, "value")) != "no") page.noConnects.push_back(ends[i]);
                }
            }
        }
        const auto written = [&](const char* key) -> std::optional<Point> {
            const auto row = rows.find(key);
            if (row == rows.end() || !childOf(row->second->v, "x").is_number()) return {};
            if (quarter(numberAt(row->second->v, "rotation")) % 180 != 0) return {};
            Point place = at({numberAt(row->second->v, "x"), numberAt(row->second->v, "y")});
            // Letters stand a little over their place, or around it.
            place.y += textAt(row->second->v, "align").find("MIDDLE") != std::string::npos ? -750'000 : 300'000;
            return place;
        };
        const auto alignOf = [&](const char* key) {
            const auto row = rows.find(key);
            const std::string align = row == rows.end() ? std::string() : textAt(row->second->v, "align");
            return startsWith(align, "RIGHT") ? 1 : startsWith(align, "CENTER") ? 0 : -1;
        };
        if (drawing->type == 18 || drawing->type == 19) {
            std::string net = valueAt("Global Net Name");
            if (net.empty()) net = valueAt("Name");
            if (net.empty()) net = drawing->netName;
            if (net.empty() || ends.empty()) return;
            named.push_back(ends.front());
            if (drawing->type == 19) {
                SchLabel label;
                label.net = net;
                label.at = ends.front();
                label.global = true;
                label.shape = unit.pins.front().type == PinType::Input ? LabelShape::Input : unit.pins.front().type == PinType::Output ? LabelShape::Output : LabelShape::Bidirectional;
                make.netSheets[net].insert(sheet);
                page.labels.push_back(label);
                return;
            }
            SymbolDef symbol;
            symbol.graphics = unit.graphics;
            symbol.pins = {unit.pins.front()};
            symbol.pins[0].type = PinType::PowerIn;
            symbol.pins[0].number = "1";
            symbol.pins[0].name.clear();
            make.power(sheet, std::move(symbol), net, made.position, made.rotation, made.mirror, {}, 0);
            return;
        }
        if (drawing->type == 22) {
            // Two nets joined on purpose: a wire between its ends.
            for (std::size_t i = 1; i < ends.size(); ++i) if (!(ends[0] == ends[i])) page.wires.push_back({ends[0], ends[i]});
            note("Marks that join two nets came over as wires.");
            return;
        }
        if (unit.pins.empty()) {
            for (SymbolGraphic graphic : unit.graphics) {
                if (graphic.kind == SymbolGraphic::Kind::Text) continue;
                graphic.a = symbolPoint(placed, graphic.a), graphic.b = symbolPoint(placed, graphic.b);
                for (Point& p : graphic.points) p = symbolPoint(placed, p);
                if (made.mirror && graphic.kind == SymbolGraphic::Kind::Arc) graphic.radius = -graphic.radius;
                graphic.stroke = SymbolGraphic::Stroke::Solid;
                page.drawings.push_back(graphic);
            }
            return;
        }
        made.reference = valueAt("Designator");
        if (made.reference.empty()) made.reference = "U?";
        made.value = valueOf(values);
        const auto title = project.titles.find(valueAt("Footprint"));
        if (title != project.titles.end()) made.package = title->second;
        made.fields = partFields(values);
        made.doNotPlace = lower(valueAt("Add into BOM")) == "no" && lower(valueAt("Convert to PCB")) == "no";
        made.unit = drawing->units.size() > 1 ? static_cast<int>(index) + 1 : 0;
        made.referenceAt = written("Designator");
        made.referenceAlign = alignOf("Designator");
        const auto shown = [&](const char* key) {
            const auto row = rows.find(key);
            return row != rows.end() && !childOf(row->second->v, "valueVisible").is_null() && !trueAt(row->second->v, "valueVisible");
        };
        made.hideReference = shown("Designator");
        // The value is the text of "Value" or of "Name", whichever is shown.
        const bool byName = shown("Value") || !rows.count("Value");
        made.valueAt = written(byName ? "Name" : "Value");
        made.valueAlign = alignOf(byName ? "Name" : "Value");
        SymbolDef& symbol = made.symbol;
        const auto name = project.titles.find(valueAt("Symbol"));
        symbol.name = name == project.titles.end() || name->second.empty() ? made.value : name->second;
        symbol.prefix = prefixOf(made.reference);
        symbol.footprint = made.package;
        symbol.pins = unit.pins;
        symbol.graphics = unit.graphics;
        symbol.hidePinNames = !drawing->showsName;
        symbol.hidePinNumbers = !drawing->showsNumber;
        make.parts.push_back(std::move(made));
    }
};

}  // namespace

static Note noteInto(KicadProjectReport* report) {
    return [report](const std::string& words) {
        if (report && std::find(report->notes.begin(), report->notes.end(), words) == report->notes.end()) report->notes.push_back(words);
    };
}

static void readStandardBoard(const json& document, Board& board, KicadProjectReport* report) {
    if (standardKind(document) != 3) throw std::runtime_error("This EasyEDA file holds no board");
    StandardBoard(document, board, noteInto(report)).read(report);
}

void importEasyEdaBoard(const std::string& text, Board& board, KicadProjectReport* report) {
    const json document = standardDocument(parsed(text, "the board"));
    intoBoard(board, report, [&](Board& made, KicadProjectReport* told) { readStandardBoard(document, made, told); });
}

static Schematic readStandardSchematic(const json& document, KicadProjectReport* report) {
    Schematic made = StandardSchematic(noteInto(report)).read(document, report);
    checkSchematic(made);
    return made;
}

Schematic importEasyEdaSchematic(const std::string& text, KicadProjectReport* report) {
    return readStandardSchematic(standardDocument(parsed(text, "the schematic")), report);
}

// ---- files ----------------------------------------------------------------------------------------------------------

namespace {

// One board of a project with what belongs to it.
struct Choice {
    std::string name;
    std::string board, schematic;   // Standard: the text of the files; Pro: ids
};

struct Project {
    bool pro = false;
    ProProject inside;
    std::vector<Choice> choices;
};

// What a JSON file of EasyEDA holds: 3 a board, 1 or 5 a schematic; 0 when it is none.
int kindOfText(const std::string& text) {
    if (text.find("\"head\"") == std::string::npos && text.find("\"schematics\"") == std::string::npos && text.find("dataStr") == std::string::npos) return 0;
    try {
        const json document = standardDocument(parsed(text, "the file"));
        const int kind = standardKind(document);
        return kind == 1 || kind == 3 || kind == 5 ? kind : 0;
    } catch (const std::exception&) {
        return 0;
    }
}

// "PCB_PCB_Watch_2023" and "SCH_Watch_2023", "1-PCB_PCB_Watch" and "1-Schematic_Watch" have the same tail.
std::string tailOf(std::string name) {
    name = lower(name);
    std::size_t at = 0;
    while (at < name.size() && std::isdigit(static_cast<unsigned char>(name[at]))) ++at;
    if (at > 0 && at < name.size() && name[at] == '-') name.erase(0, at + 1);
    for (bool cut = true; cut;) {
        cut = false;
        for (const char* start : {"pcb_", "sch_", "schematic_"}) if (startsWith(name, start)) name.erase(0, std::string(start).size()), cut = true;
    }
    return name;
}

// The name of a file in an archive without its folders and its ending.
std::string stemOf(const std::string& name) {
    const std::string file = name.substr(name.find_last_of('/') + 1);
    return file.substr(0, file.rfind('.'));
}

void addStandard(Project& project, const std::string& group, const std::map<std::string, std::string>& files) {
    std::vector<std::pair<std::string, const std::string*>> boards, schematics;
    for (const auto& [name, content] : files) {
        if (!endsWith(lower(name), ".json")) continue;
        const int kind = kindOfText(content);
        if (kind == 3) boards.emplace_back(stemOf(name), &content);
        if (kind == 1 || kind == 5) schematics.emplace_back(stemOf(name), &content);
    }
    std::set<const std::string*> used;
    for (const auto& [name, text] : boards) {
        const std::string* schematic = nullptr;
        for (const auto& [other, content] : schematics) if (tailOf(other) == tailOf(name)) schematic = content;
        if (!schematic && schematics.size() == 1) schematic = schematics.front().second;
        if (schematic) used.insert(schematic);
        project.choices.push_back({name, *text, schematic ? *schematic : std::string()});
    }
    for (const auto& [name, text] : schematics) if (!used.count(text)) project.choices.push_back({name, {}, *text});
    // Projects packed one by one into a backup.
    for (const auto& [name, content] : files) {
        if (group.empty() && endsWith(lower(name), ".zip")) addStandard(project, name, readZipArchive(content));
    }
}

bool holdsPro(const std::map<std::string, std::string>& files) {
    return std::any_of(files.begin(), files.end(), [](const auto& file) { return endsWith(file.first, ".epru") || endsWith(file.first, ".epcb") || endsWith(file.first, ".esch"); });
}

// The kind of a JSON file, looked at only as far as needed to tell those of something else.
int kindOfFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string start(64, '\0');
    in.read(start.data(), static_cast<std::streamsize>(start.size()));
    const std::string begins = trimmed(start.substr(0, static_cast<std::size_t>(in.gcount())));
    if (begins.empty() || begins[0] != '{') return 0;
    const std::string text = readTextFile(file.string());
    return text.find("editorVersion") == std::string::npos ? 0 : kindOfText(text);
}

// The files beside it whose names have the same tail: PCB_x.json to SCH_x.json.
std::vector<std::filesystem::path> companionsOf(const std::filesystem::path& file) {
    namespace fs = std::filesystem;
    std::vector<fs::path> found;
    std::error_code failed;
    const std::string tail = tailOf(file.stem().string());
    for (fs::directory_iterator it(file.parent_path().empty() ? fs::path(".") : file.parent_path(), failed), end; !failed && it != end; it.increment(failed)) {
        const fs::path& other = it->path();
        // Names that cannot be written in the letters of this computer belong to other files.
        try {
            if (other.filename().string().empty()) continue;
        } catch (const std::exception&) {
            continue;
        }
        if (lower(other.extension().string()) == ".json" && other.filename() != file.filename() && tailOf(other.stem().string()) == tail) found.push_back(other);
    }
    std::sort(found.begin(), found.end());
    return found;
}

Project openProject(const std::string& path) {
    namespace fs = std::filesystem;
    const fs::path file = fs::path(path);
    const std::string ending = lower(file.extension().string()), content = readTextFile(path);
    Project project;
    if (ending == ".json") {
        const int kind = kindOfText(content);
        if (kind == 0) throw std::runtime_error("This JSON file holds no schematic and no board of EasyEDA");
        std::map<std::string, std::string> files = {{file.filename().string(), content}};
        // The other half beside it: the schematic to the board, the board to the schematic.
        for (const fs::path& other : companionsOf(file)) {
            const int its = kindOfFile(other);
            if (its != 0 && (its == 3) != (kind == 3)) files[other.filename().string()] = readTextFile(other.string());
        }
        addStandard(project, "one", files);
        return project;
    }
    const std::map<std::string, std::string> files = readZipArchive(content);
    if (holdsPro(files)) {
        project.pro = true;
        project.inside = proProject(files);
        for (const auto& variant : project.inside.variants) project.choices.push_back({variant.name, variant.board, variant.schematic});
        return project;
    }
    addStandard(project, "", files);
    if (project.choices.empty()) throw std::runtime_error("This archive holds no project of EasyEDA");
    // One that has both comes first.
    std::stable_sort(project.choices.begin(), project.choices.end(), [](const Choice& a, const Choice& b) {
        return (a.board.empty() ? 0 : 2) + (a.schematic.empty() ? 0 : 1) > (b.board.empty() ? 0 : 2) + (b.schematic.empty() ? 0 : 1);
    });
    return project;
}

}  // namespace

std::string easyEdaProject(const std::string& path) {
    namespace fs = std::filesystem;
    const fs::path file(path);
    const std::string ending = lower(file.extension().string());
    if (ending == ".epro" || ending == ".epro2") return path;
    if (ending != ".json" && ending != ".zip") return {};
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size <= 0) return {};
    if (ending == ".json") {
        if (size > (std::streamoff{128} << 20)) return {};
        const int kind = kindOfFile(file);
        if (kind == 0 || kind == 3) return kind == 0 ? std::string() : path;
        for (const fs::path& other : companionsOf(file)) if (kindOfFile(other) == 3) return other.string();
        return path;
    }
    // The names of the files of an archive stand at its end.
    const std::streamoff tail = std::min<std::streamoff>(size, 4 << 20);
    std::string names(static_cast<std::size_t>(tail), '\0');
    in.seekg(size - tail);
    in.read(names.data(), tail);
    const auto has = [&](const char* text) { return names.find(text) != std::string::npos; };
    if (has(".epru") || (has("project.json") && (has(".epcb") || has(".esch")))) return path;
    if (size > (std::streamoff{64} << 20) || !(has("PCB_") || has("SCH_") || has("Schematic_") || has(".zip"))) return {};
    try {
        return openProject(path).choices.empty() ? std::string() : path;
    } catch (const std::exception&) {
        return {};
    }
}

std::vector<std::string> easyEdaBoards(const std::string& path) {
    std::vector<std::string> names;
    for (const Choice& choice : openProject(path).choices) names.push_back(choice.name);
    return names;
}

Board importEasyEdaProject(const std::string& path, KicadProjectReport* report, const std::string& which) {
    const Project project = openProject(path);
    const Choice* chosen = nullptr;
    for (const Choice& choice : project.choices) if (choice.name == which) chosen = &choice;
    if (!chosen && !which.empty()) {
        std::string names;
        for (const Choice& choice : project.choices) names += (names.empty() ? "" : ", ") + choice.name;
        throw std::runtime_error("This project has no board named " + which + "; it has: " + names);
    }
    if (!chosen) chosen = &project.choices.front();
    Board board;
    board.name = project.choices.size() > 1 ? chosen->name : std::filesystem::path(path).stem().string();
    const Note note = noteInto(report);
    if (project.pro) {
        const ProProject& inside = project.inside;
        if (!chosen->board.empty()) {
            intoBoard(board, report, [&](Board& made, KicadProjectReport* told) { ProBoard(inside, *inside.boards.at(chosen->board), made, noteInto(told)).read(told); });
        }
        if (!chosen->schematic.empty()) {
            board.schematic = ProSchematic(inside, note).read(inside.schematics.at(chosen->schematic), chosen->name, report);
            checkSchematic(board.schematic);
        }
    } else {
        if (!chosen->board.empty()) importEasyEdaBoard(chosen->board, board, report);
        if (!chosen->schematic.empty()) board.schematic = importEasyEdaSchematic(chosen->schematic, report);
    }
    if (project.choices.size() > 1 && which.empty()) {
        note("The project holds several boards; the first of them was taken.");
    }
    return board;
}

}  // namespace ctrlboard::io
