#include "ctrlboard/io/AltiumImport.h"

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <stdexcept>

#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/SchEdit.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/io/BoardFile.h"
#include "IntoBoard.h"

namespace ctrlboard::io {

using namespace ctrlboard::core;

namespace {

constexpr double kPi = 3.14159265358979323846;

std::uint32_t u32(const std::string& d, std::size_t at) {
    if (at + 4 > d.size()) return 0;
    std::uint32_t v;
    std::memcpy(&v, d.data() + at, 4);
    return v;
}
std::int32_t i32(const std::string& d, std::size_t at) { return static_cast<std::int32_t>(u32(d, at)); }
std::uint16_t u16(const std::string& d, std::size_t at) {
    if (at + 2 > d.size()) return 0;
    std::uint16_t v;
    std::memcpy(&v, d.data() + at, 2);
    return v;
}
std::uint8_t u8(const std::string& d, std::size_t at) { return at < d.size() ? static_cast<std::uint8_t>(d[at]) : 0; }
double f64(const std::string& d, std::size_t at) {
    if (at + 8 > d.size()) return 0;
    double v;
    std::memcpy(&v, d.data() + at, 8);
    return v;
}

// Windows-1252 text as UTF-8 (Latin-1 for the letters above 0x9F, which is where they differ little).
std::string utf8(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// "|KEY=VALUE|KEY=VALUE" as a map; %UTF8%KEY wins over KEY.
std::map<std::string, std::string> properties(const std::string& record) {
    std::map<std::string, std::string> out, wide;
    std::size_t at = 0;
    while (at < record.size()) {
        const std::size_t end = std::min(record.find('|', at + 1), record.size());
        const std::string item = record.substr(at + (record[at] == '|' ? 1 : 0), end - at - (record[at] == '|' ? 1 : 0));
        const std::size_t equals = item.find('=');
        if (equals != std::string::npos) {
            std::string key = item.substr(0, equals);
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            if (key.rfind("%UTF8%", 0) == 0) {
                wide[key.substr(6)] = item.substr(equals + 1);
            } else {
                out[key] = utf8(item.substr(equals + 1));
            }
        }
        at = end;
    }
    for (auto& [key, value] : wide) out[key] = value;
    return out;
}

std::string get(const std::map<std::string, std::string>& p, const std::string& key, const std::string& otherwise = {}) {
    const auto found = p.find(key);
    return found == p.end() ? otherwise : found->second;
}
double number(const std::map<std::string, std::string>& p, const std::string& key, double otherwise = 0) {
    return checkedWholeNumber(get(p, key), otherwise);
}
bool yes(const std::map<std::string, std::string>& p, const std::string& key) {
    const std::string text = get(p, key);
    return text == "T" || text == "TRUE";
}

// A line of a sheet is smallest (0), small (1), medium (2) or large (3). The first two are the usual line here.
Coord lineWidth(const std::map<std::string, std::string>& p) {
    const int step = static_cast<int>(number(p, "LINEWIDTH"));
    return step == 2 ? 500'000 : step >= 3 ? 900'000 : 0;
}
// How a wire or a bus is drawn when it was given a width or a colour of its own. Colours are blue-green-red.
SchLine wireLook(const std::map<std::string, std::string>& p, bool bus) {
    SchLine look;
    if (!bus) look.width = lineWidth(p);
    const long colour = static_cast<long>(number(p, "COLOR", 8388608));
    if (colour != 8388608 && colour > 0 && colour < 0xffffff) {
        char written[8];
        std::snprintf(written, sizeof written, "#%02lx%02lx%02lx", colour & 0xff, (colour >> 8) & 0xff, (colour >> 16) & 0xff);
        look.colour = written;
    }
    return look;
}

// A length with its unit as Altium writes it: "12.5mil", "0.3mm"; mils when nothing is said.
Coord length(const std::string& text) {
    if (text.empty()) return 0;
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    const std::string unit = end == text.c_str() ? "?" : end;
    const double nm = unit == "mm" ? 1e6 : unit.empty() || unit == "mil" ? 25'400 : unit == "in" ? 25.4e6 : 0;
    // Taken for mils, a length in another unit would be a wrong one that nobody is told of.
    if (nm == 0) throw std::runtime_error("The Altium file is damaged: \"" + text.substr(0, 40) + "\" is no length");
    return checkedCoord(value * nm);
}

// The text records of a stream: [length][|KEY=VALUE...] one after the other.
std::vector<std::map<std::string, std::string>> textRecords(const std::string& data) {
    std::vector<std::map<std::string, std::string>> out;
    for (std::size_t at = 0; at + 4 <= data.size();) {
        const std::uint32_t n = u32(data, at) & 0xFFFFFF;
        at += 4;
        if (at + n > data.size()) break;
        std::string text = data.substr(at, n);
        while (!text.empty() && text.back() == '\0') text.pop_back();
        out.push_back(properties(text));
        at += n;
    }
    return out;
}

// Altium's own unit: a ten thousandth of a mil, 2.54 nm.
Coord unit(std::int32_t value) { return toCoord(value * 2.54); }

}  // namespace

// ---- OLE compound files ------------------------------------------------------------------------------

std::map<std::string, std::string> readCompoundFile(const std::string& d) {
    std::map<std::string, std::string> streams;
    if (d.size() < 512 || d.compare(0, 8, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1") != 0) return streams;
    // Sectors of 512 or 4096 bytes and small ones of 64 are all there are; anything else is no such file.
    if (u16(d, 0x1E) < 7 || u16(d, 0x1E) > 16 || u16(d, 0x20) < 2 || u16(d, 0x20) > u16(d, 0x1E)) return streams;
    const std::size_t sector = std::size_t{1} << u16(d, 0x1E), mini = std::size_t{1} << u16(d, 0x20);
    const std::uint32_t fatSectors = u32(d, 0x2C), firstDir = u32(d, 0x30), cutoff = u32(d, 0x38), firstMiniFat = u32(d, 0x3C);
    std::uint32_t difatNext = u32(d, 0x44), difatCount = u32(d, 0x48);
    constexpr std::uint32_t kEnd = 0xFFFFFFFA;
    // Counted in 64 bits, for a program of 32 bits too; a sector past the end of the file is past it, not round again.
    const auto sectorAt = [&](std::uint32_t n) { return static_cast<std::size_t>(std::min<std::uint64_t>((std::uint64_t{n} + 1) * sector, d.size())); };
    std::vector<std::uint32_t> difat;
    for (int i = 0; i < 109; ++i) difat.push_back(u32(d, 0x4C + 4 * i));
    for (int guard = 0; difatNext < kEnd && difatCount > 0 && guard < 10000; ++guard, --difatCount) {
        const std::size_t at = sectorAt(difatNext);
        for (std::size_t i = 0; i + 1 < sector / 4; ++i) difat.push_back(u32(d, at + 4 * i));
        difatNext = u32(d, at + sector - 4);
    }
    std::vector<std::uint32_t> fat;
    for (std::uint32_t i = 0; i < fatSectors && i < difat.size(); ++i) {
        const std::size_t at = sectorAt(difat[i]);
        for (std::size_t k = 0; k < sector / 4; ++k) fat.push_back(u32(d, at + 4 * k));
    }
    const auto chain = [&](std::uint32_t start, std::size_t most) {
        std::string out;
        for (std::size_t guard = 0; start < kEnd && start < fat.size() && guard < fat.size() && out.size() < most; ++guard) {
            const std::size_t at = sectorAt(start);
            if (at >= d.size()) break;
            out += d.substr(at, std::min(sector, d.size() - at));
            start = fat[start];
        }
        return out;
    };
    const std::string dir = chain(firstDir, std::string::npos);
    struct Entry {
        std::string name;
        int type = 0;
        std::uint32_t left = 0, right = 0, child = 0, start = 0;
        std::uint64_t size = 0;
    };
    std::vector<Entry> entries;
    for (std::size_t at = 0; at + 128 <= dir.size(); at += 128) {
        Entry e;
        const std::uint16_t nameLength = u16(dir, at + 0x40);
        for (std::size_t i = 0; i + 2 <= nameLength && i < 64; i += 2) {
            const std::uint16_t c = u16(dir, at + i);
            if (c == 0) break;
            if (c < 0x80) e.name += static_cast<char>(c);
            else if (c < 0x800) e.name += static_cast<char>(0xC0 | (c >> 6)), e.name += static_cast<char>(0x80 | (c & 0x3F));
            else e.name += static_cast<char>(0xE0 | (c >> 12)), e.name += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), e.name += static_cast<char>(0x80 | (c & 0x3F));
        }
        e.type = u8(dir, at + 0x42);
        e.left = u32(dir, at + 0x44);
        e.right = u32(dir, at + 0x48);
        e.child = u32(dir, at + 0x4C);
        e.start = u32(dir, at + 0x74);
        e.size = u32(dir, at + 0x78);
        entries.push_back(e);
    }
    if (entries.empty()) return streams;
    const std::string ministream = chain(entries[0].start, static_cast<std::size_t>(entries[0].size));
    const std::string miniFatBytes = firstMiniFat < kEnd ? chain(firstMiniFat, std::string::npos) : std::string();
    std::vector<std::uint32_t> miniFat;
    for (std::size_t i = 0; i + 4 <= miniFatBytes.size(); i += 4) miniFat.push_back(u32(miniFatBytes, i));
    const auto read = [&](const Entry& e) {
        if (e.size < cutoff) {
            std::string out;
            std::uint32_t s = e.start;
            for (std::size_t guard = 0; s < kEnd && s < miniFat.size() && guard < miniFat.size() && out.size() < e.size; ++guard) {
                const std::size_t at = static_cast<std::size_t>(s) * mini;
                if (at >= ministream.size()) break;
                out += ministream.substr(at, std::min(mini, ministream.size() - at));
                s = miniFat[s];
            }
            return out.substr(0, static_cast<std::size_t>(e.size));
        }
        return chain(e.start, static_cast<std::size_t>(e.size)).substr(0, static_cast<std::size_t>(e.size));
    };
    std::set<std::uint32_t> visited;
    const std::function<void(std::uint32_t, const std::string&)> walk = [&](std::uint32_t i, const std::string& prefix) {
        if (i >= entries.size() || !visited.insert(i).second) return;
        const Entry& e = entries[i];
        walk(e.left, prefix);
        walk(e.right, prefix);
        if (e.type == 2) streams[prefix + e.name] = read(e);
        if (e.type == 1) walk(e.child, prefix + e.name + "/");
    };
    walk(entries[0].child, "");
    return streams;
}

// ---- the board -----------------------------------------------------------------------------------------

namespace {

// Altium's layers: 1 top, 2..31 middle, 32 bottom, 33/34 overlay, 74 all copper layers.
constexpr int kTop = 1, kBottom = 32, kTopOverlay = 33, kBottomOverlay = 34, kTopPaste = 35, kBottomPaste = 36, kTopSolder = 37, kBottomSolder = 38, kKeepOut = 56, kMultiLayer = 74;
int layerNamed(const std::string& name) {
    if (name == "TOP") return kTop;
    if (name == "BOTTOM") return kBottom;
    if (name.rfind("MID", 0) == 0) return 1 + std::atoi(name.c_str() + 3);
    if (name.rfind("PLANE", 0) == 0) return 38 + std::atoi(name.c_str() + 5);  // internal planes 1..16: 39..54
    if (name == "TOPOVERLAY") return kTopOverlay;
    if (name == "BOTTOMOVERLAY") return kBottomOverlay;
    if (name == "MULTILAYER") return kMultiLayer;
    return 0;
}

bool isPlane(int layer) { return layer >= 39 && layer <= 54; }

// The rules of a board: Rules6 holds text records, each after two bytes of its own.
std::vector<std::map<std::string, std::string>> ruleRecords(const std::string& data) {
    std::vector<std::map<std::string, std::string>> out;
    for (std::size_t at = 0; at + 6 <= data.size();) {
        at += 2;
        const std::uint32_t n = u32(data, at) & 0xFFFFFF;
        at += 4;
        if (at + n > data.size()) break;
        std::string text = data.substr(at, n);
        while (!text.empty() && text.back() == '\0') text.pop_back();
        out.push_back(properties(text));
        at += n;
    }
    return out;
}

// Binary records: a type byte, then sub-records each with its length before it.
struct Binary {
    int type = 0;
    std::vector<std::string> parts;
};
std::vector<Binary> binaryRecords(const std::string& data, int partsEach) {
    std::vector<Binary> out;
    for (std::size_t at = 0; at < data.size();) {
        Binary record;
        record.type = u8(data, at++);
        for (int p = 0; p < partsEach && at + 4 <= data.size(); ++p) {
            const std::uint32_t n = u32(data, at);
            at += 4;
            if (at + n > data.size()) return out;
            record.parts.push_back(data.substr(at, n));
            at += n;
        }
        if (static_cast<int>(record.parts.size()) != partsEach) break;
        out.push_back(std::move(record));
    }
    return out;
}

std::vector<Point> arcRun(Point centre, Coord radius, double from, double to) {
    // Degrees counter-clockwise from `from` to `to`, a piece every 10 degrees at most.
    double sweep = to - from;
    while (sweep <= 0) sweep += 360;
    const int steps = std::max(2, static_cast<int>(std::ceil(sweep / 10)));
    std::vector<Point> points;
    for (int i = 0; i <= steps; ++i) {
        const double a = (from + sweep * i / steps) * kPi / 180;
        points.push_back({centre.x + toCoord(radius * std::cos(a)), centre.y + toCoord(radius * std::sin(a))});
    }
    return points;
}

// The corners of an outline written as KIND0, VX0, VY0 (and for an arc CX, CY, R, SA, EA).
std::vector<Point> outlineOf(const std::map<std::string, std::string>& p) {
    std::vector<Point> points;
    for (int i = 0;; ++i) {
        const std::string n = std::to_string(i);
        if (!p.count("VX" + n)) break;
        const Point v{length(get(p, "VX" + n)), length(get(p, "VY" + n))};
        if (get(p, "KIND" + n) == "1") {
            const Point c{length(get(p, "CX" + n)), length(get(p, "CY" + n))};
            const Coord r = length(get(p, "R" + n));
            std::vector<Point> run = arcRun(c, r, number(p, "SA" + n), number(p, "EA" + n));
            // The arc runs from the vertex: its nearer end first.
            const auto near = [&](Point q) { return std::hypot(static_cast<double>(q.x - v.x), static_cast<double>(q.y - v.y)); };
            if (near(run.back()) < near(run.front())) std::reverse(run.begin(), run.end());
            points.insert(points.end(), run.begin(), run.end());
        } else {
            points.push_back(v);
        }
    }
    // Without repeated corners.
    std::vector<Point> clean;
    for (Point q : points) {
        if (clean.empty() || std::abs(clean.back().x - q.x) > 1000 || std::abs(clean.back().y - q.y) > 1000) clean.push_back(q);
    }
    while (clean.size() > 2 && std::abs(clean.front().x - clean.back().x) <= 1000 && std::abs(clean.front().y - clean.back().y) <= 1000) clean.pop_back();
    return clean;
}

}  // namespace

// A polygon with holes as one outline: each hole joined to the outline by a cut of no width from its
// nearest corner, run the other way round, so poured copper and filled drawings leave it open.
std::vector<Point> withHoles(std::vector<Point> outline, const std::vector<std::vector<Point>>& holes) {
    const auto area = [](const std::vector<Point>& ring) {
        double twice = 0;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const Point a = ring[i], b = ring[(i + 1) % ring.size()];
            twice += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
        }
        return twice;
    };
    const bool counter = area(outline) > 0;
    for (std::vector<Point> hole : holes) {
        if (hole.size() < 3 || outline.size() < 3) continue;
        if ((area(hole) > 0) == counter) std::reverse(hole.begin(), hole.end());
        std::size_t bestI = 0, bestJ = 0;
        double best = -1;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            for (std::size_t j = 0; j < hole.size(); ++j) {
                const double d = std::hypot(static_cast<double>(outline[i].x - hole[j].x), static_cast<double>(outline[i].y - hole[j].y));
                if (best < 0 || d < best) best = d, bestI = i, bestJ = j;
            }
        }
        std::vector<Point> joined(outline.begin(), outline.begin() + static_cast<std::ptrdiff_t>(bestI) + 1);
        for (std::size_t k = 0; k <= hole.size(); ++k) joined.push_back(hole[(bestJ + k) % hole.size()]);
        joined.insert(joined.end(), outline.begin() + static_cast<std::ptrdiff_t>(bestI), outline.end());
        outline = std::move(joined);
    }
    return outline;
}

static void readAltiumBoard(const std::string& bytes, Board& board, KicadProjectReport* report, const std::map<std::string, std::string>& parameters) {
    const std::map<std::string, std::string> streams = readCompoundFile(bytes);
    if (!streams.count("Board6/Data")) throw std::runtime_error("This is no Altium board (.PcbDoc)");
    std::set<std::string> said;
    const auto note = [&](const std::string& words) {
        if (report && said.insert(words).second) report->notes.push_back(words);
    };
    const auto stream = [&](const std::string& name) {
        const auto found = streams.find(name);
        return found == streams.end() ? std::string() : found->second;
    };

    // The outline.
    const auto boardRecords = textRecords(stream("Board6/Data"));
    if (!boardRecords.empty()) board.outline = outlineOf(boardRecords.front());
    if (board.outline.size() < 3) {
        board.outline.clear();
        note("The board has no outline in the file.");
    }

    // Nets, in their order: tracks and pads name them by that index.
    board.nets.resize(1);
    std::vector<int> netOf;
    for (const auto& net : textRecords(stream("Nets6/Data"))) netOf.push_back(board.addNet(get(net, "NAME")));
    const auto net = [&](std::uint16_t index) { return index < netOf.size() ? netOf[index] : 0; };

    // The copper layers used, in their order from the top.
    std::set<int> used = {kTop, kBottom};
    const auto pads = binaryRecords(stream("Pads6/Data"), 6);
    const auto tracks = binaryRecords(stream("Tracks6/Data"), 1);
    const auto arcs = binaryRecords(stream("Arcs6/Data"), 1);
    const auto vias = binaryRecords(stream("Vias6/Data"), 1);
    for (const auto* list : {&tracks, &arcs}) {
        for (const Binary& r : *list) {
            const int layer = u8(r.parts[0], 0);
            if (layer >= kTop && layer <= kBottom) used.insert(layer);
        }
    }
    // The layer stack as the file gives it, from the top: LAYERnNEXT runs from the top layer (1) through the
    // middle layers (2..31) and the internal planes (39..54) to the bottom (32). Without it, the layers the
    // copper is on, in their order.
    std::vector<int> copper;
    if (!boardRecords.empty()) {
        const auto& record = boardRecords.front();
        std::set<int> visited;
        for (int layer = kTop; layer != 0 && visited.insert(layer).second;) {
            if ((layer >= kTop && layer <= kBottom) || isPlane(layer)) copper.push_back(layer);
            if (layer == kBottom) break;
            layer = std::atoi(get(record, "LAYER" + std::to_string(layer) + "NEXT", "0").c_str());
        }
        if (copper.empty() || copper.front() != kTop || copper.back() != kBottom) copper.clear();
        // A layer a track is on that the stack does not name is kept too (a file written oddly).
        for (int layer : used) {
            if (!copper.empty() && std::find(copper.begin(), copper.end(), layer) == copper.end()) copper.clear();
        }
    }
    if (copper.empty()) copper.assign(used.begin(), used.end());
    board.copperLayers = static_cast<int>(copper.size());
    const auto copperIndex = [&](int layer) {
        const auto found = std::find(copper.begin(), copper.end(), layer);
        return found == copper.end() ? -1 : static_cast<int>(found - copper.begin());
    };

    // Components as footprints, in their order.
    std::vector<int> footprintOf;
    std::vector<bool> nameShown, commentShown;
    for (const auto& c : textRecords(stream("Components6/Data"))) {
        nameShown.push_back(get(c, "NAMEON", "TRUE") != "FALSE");
        commentShown.push_back(yes(c, "COMMENTON"));
        Footprint part;
        part.reference = get(c, "SOURCEDESIGNATOR");
        part.name = get(c, "PATTERN");
        part.position = {length(get(c, "X")), length(get(c, "Y"))};
        part.rotation = std::fmod(number(c, "ROTATION") + 360, 360);
        part.side = get(c, "LAYER") == "BOTTOM" ? Side::Back : Side::Front;
        part.locked = yes(c, "LOCKED");
        const std::string comment = get(c, "COMMENT");
        if (!comment.empty() && comment != "*") part.value = comment;
        footprintOf.push_back(static_cast<int>(board.footprints.size()));
        board.footprints.push_back(part);
    }
    // A place on the board in the footprint's own coordinates.
    const auto local = [&](const Footprint& part, Point at) {
        const double angle = -part.rotation * kPi / 180;
        const double dx = static_cast<double>(at.x - part.position.x), dy = static_cast<double>(at.y - part.position.y);
        double x = dx * std::cos(angle) - dy * std::sin(angle);
        const double y = dx * std::sin(angle) + dy * std::cos(angle);
        if (part.side == Side::Back) x = -x;
        return Point{toCoord(x), toCoord(y)};
    };
    const auto componentOf = [&](std::uint16_t index) -> Footprint* {
        return index < footprintOf.size() ? &board.footprints[static_cast<std::size_t>(footprintOf[index])] : nullptr;
    };

    // Pads: the main data is in the fifth part of each record.
    int freePads = 0;
    for (const Binary& r : pads) {
        const std::string& name = r.parts[0];
        const std::string& d = r.parts[4];
        if (d.size() < 70) continue;
        Pad pad;
        pad.name = utf8(name.empty() ? std::string() : name.substr(1, static_cast<std::size_t>(u8(name, 0))));
        const int layer = u8(d, 0);
        if (!(layer >= kTop && layer <= kBottom) && layer != kMultiLayer) {
            note("Pads on layers other than copper (logos drawn of pads) were left out.");
            continue;
        }
        pad.net = net(u16(d, 3));
        const std::uint16_t component = u16(d, 7);
        const Point at{unit(i32(d, 13)), unit(i32(d, 17))};
        const Coord width = unit(i32(d, 21)), height = unit(i32(d, 25));
        const Coord hole = unit(i32(d, 45));
        const int shape = u8(d, 49);
        const double direction = f64(d, 52);
        const bool plated = u8(d, 60) != 0;
        pad.width = width;
        pad.height = height;
        pad.drill = hole;
        pad.type = hole > 0 ? (plated ? PadType::ThroughHole : PadType::Mechanical) : PadType::Smd;
        if (shape == 1) {
            pad.shape = width == height ? PadShape::Circle : PadShape::Oval;
        } else if (shape == 3) {
            pad.shape = PadShape::Polygon;
            const double cut = std::min(width, height) * 0.25;
            const double w = width / 2.0, h = height / 2.0;
            for (const auto& [x, y] : std::vector<std::pair<double, double>>{{w - cut, h}, {-w + cut, h}, {-w, h - cut}, {-w, -h + cut}, {-w + cut, -h}, {w - cut, -h}, {w, -h + cut}, {w, h - cut}}) {
                pad.outline.push_back({toCoord(x), toCoord(y)});
            }
        } else {
            pad.shape = PadShape::Rect;
        }
        if (pad.type == PadType::Mechanical) pad.shape = PadShape::Circle, pad.width = pad.height = hole;
        Footprint* part = componentOf(component);
        if (!part) {
            // A pad of no component: one of its own, as KiCad does.
            Footprint alone;
            alone.reference = "PAD" + std::to_string(++freePads);
            alone.name = "Pad";
            alone.position = at;
            pad.rotation = direction;
            board.footprints.push_back(alone);
            part = &board.footprints.back();
            if (layer == kBottom) part->side = Side::Back;
            pad.offset = {};
            part->pads.push_back(pad);
            continue;
        }
        pad.offset = local(*part, at);
        pad.rotation = part->side == Side::Back ? std::fmod(part->rotation - direction + 720, 360) : std::fmod(direction - part->rotation + 720, 360);
        // A surface-mount pad on the other side than its component.
        pad.opposite = pad.type == PadType::Smd && ((layer == kBottom) != (part->side == Side::Back));
        part->pads.push_back(pad);
    }

    // Tracks and arcs: copper with a net, lines of the overlay of a component, of the board.
    int splitLines = 0;
    const auto layTrack = [&](int layer, int netIndex, Point a, Point b, Coord width, std::uint16_t component) {
        if (isPlane(layer)) {
            ++splitLines;  // on a plane a line is a gap that splits it, not copper
            return;
        }
        if (layer >= kTop && layer <= kBottom) {
            if (!(a == b)) board.tracks.push_back({netIndex, copperIndex(layer), a, b, width});
            return;
        }
        if (layer != kTopOverlay && layer != kBottomOverlay) return;
        FootprintGraphic line;
        line.kind = FootprintGraphic::Kind::Line;
        line.layer = DrawLayer::Silkscreen;
        line.width = width;
        if (Footprint* part = componentOf(component)) {
            line.a = local(*part, a);
            line.b = local(*part, b);
            line.back = (layer == kBottomOverlay) != (part->side == Side::Back);
            part->graphics.push_back(line);
        } else {
            line.a = a;
            line.b = b;
            line.back = layer == kBottomOverlay;
            board.drawings.push_back(line);
        }
    };
    for (const Binary& r : tracks) {
        const std::string& d = r.parts[0];
        if (d.size() < 33) continue;
        layTrack(u8(d, 0), net(u16(d, 3)), {unit(i32(d, 13)), unit(i32(d, 17))}, {unit(i32(d, 21)), unit(i32(d, 25))}, unit(i32(d, 29)), u16(d, 7));
    }
    int arcCount = 0;
    for (const Binary& r : arcs) {
        const std::string& d = r.parts[0];
        if (d.size() < 41) continue;
        const std::vector<Point> run = arcRun({unit(i32(d, 13)), unit(i32(d, 17))}, unit(i32(d, 21)), f64(d, 25), f64(d, 33));
        const Coord width = unit(i32(d, 41));
        for (std::size_t i = 1; i < run.size(); ++i) layTrack(u8(d, 0), net(u16(d, 3)), run[i - 1], run[i], width, u16(d, 7));
        ++arcCount;
    }
    if (arcCount) note("Arcs came over as short straight pieces.");
    for (const Binary& r : vias) {
        const std::string& d = r.parts[0];
        if (d.size() < 31) continue;
        Via via;
        via.net = net(u16(d, 3));
        via.position = {unit(i32(d, 13)), unit(i32(d, 17))};
        via.diameter = unit(i32(d, 21));
        via.drill = unit(i32(d, 25));
        const int from = copperIndex(u8(d, 29)), to = copperIndex(u8(d, 30));
        if (from >= 0 && to >= 0 && !(std::min(from, to) == 0 && std::max(from, to) == board.copperLayers - 1)) {
            via.from = std::min(from, to);
            via.to = std::max(from, to);
        }
        board.vias.push_back(via);
    }

    // Polygons: copper poured on a layer for a net.
    // The rules that hold for all: the lowest number of priority wins (1 is first). Rules for a net class
    // become net classes; Classes6 says which nets are in a class.
    std::map<std::string, std::map<std::string, std::string>> rule;
    std::map<std::string, std::map<std::string, std::map<std::string, std::string>>> classRule;  // class -> kind -> rule
    {
        std::map<std::string, int> bestPriority;
        std::map<std::string, int> bestClassPriority;
        for (const auto& r : ruleRecords(stream("Rules6/Data"))) {
            if (get(r, "ENABLED", "TRUE") != "TRUE") continue;
            const std::string kind = get(r, "RULEKIND"), first = get(r, "SCOPE1EXPRESSION", "All"), second = get(r, "SCOPE2EXPRESSION", "All");
            const int priority = std::atoi(get(r, "PRIORITY", "1").c_str());
            if (first == "All" && second == "All") {
                if (!bestPriority.count(kind) || priority < bestPriority[kind]) bestPriority[kind] = priority, rule[kind] = r;
            } else if (first.rfind("InNetClass('", 0) == 0 && first.size() > 14 && first.substr(first.size() - 2) == "')" && second == "All") {
                const std::string name = first.substr(12, first.size() - 14);
                const std::string key = name + "\n" + kind;
                if (!bestClassPriority.count(key) || priority < bestClassPriority[key]) bestClassPriority[key] = priority, classRule[name][kind] = r;
            }
        }
    }
    const auto ruled = [&](const char* kind, const char* key, Coord& into) {
        const auto found = rule.find(kind);
        if (found != rule.end() && !get(found->second, key).empty()) into = length(get(found->second, key));
    };
    if (!rule.empty()) {
        Rules& rules = board.rules;
        ruled("Clearance", "GAP", rules.clearance);
        ruled("Width", "PREFEREDWIDTH", rules.trackWidth);
        ruled("Width", "MINLIMIT", rules.minTrackWidth);
        ruled("RoutingVias", "WIDTH", rules.viaDiameter);
        ruled("RoutingVias", "HOLEWIDTH", rules.viaDrill);
        ruled("RoutingVias", "MINWIDTH", rules.minViaDiameter);
        ruled("RoutingVias", "MINHOLEWIDTH", rules.minViaDrill);
        ruled("HoleSize", "MINLIMIT", rules.minHole);
        ruled("HoleToHoleClearance", "GAP", rules.holeToHole);
        ruled("BoardOutlineClearance", "GAP", rules.edgeClearance);
        ruled("SolderMaskExpansion", "EXPANSION", rules.maskExpansion);
        ruled("MinimumSolderMaskSliver", "MINSOLDERMASKWIDTH", rules.maskBridge);
        ruled("SilkToSolderMaskClearance", "GAP", rules.silkClearance);
        ruled("ComponentClearance", "GAP", rules.courtyardClearance);
        // Altium checks the ring round a hole only when the maker asks for it.
        if (rule.count("MinimumAnnularRing")) ruled("MinimumAnnularRing", "MINIMUMRING", rules.minAnnularRing);
        else rules.minAnnularRing = 0;
        Coord paste = 0;
        ruled("PasteMaskExpansion", "EXPANSION", paste);
        if (paste < 0) rules.pasteShrink = -paste;
        note("The design rules for all nets came over from the board's rules; rules with other scopes than a net class were left out.");
    }
    if (!classRule.empty()) {
        std::map<std::string, std::vector<std::string>> members;
        for (const auto& c : textRecords(stream("Classes6/Data"))) {
            if (get(c, "KIND", "0") != "0") continue;  // net classes only
            std::vector<std::string>& nets = members[get(c, "NAME")];
            for (int m = 0;; ++m) {
                const std::string member = get(c, "M" + std::to_string(m));
                if (member.empty()) break;
                nets.push_back(member);
            }
        }
        for (const auto& [name, kinds] : classRule) {
            NetClass netClass;
            netClass.name = name;
            const auto value = [&](const char* kind, const char* key) {
                const auto found = kinds.find(kind);
                return found == kinds.end() ? Coord{0} : length(get(found->second, key));
            };
            netClass.clearance = value("Clearance", "GAP");
            netClass.trackWidth = value("Width", "PREFEREDWIDTH");
            netClass.viaDiameter = value("RoutingVias", "WIDTH");
            netClass.viaDrill = value("RoutingVias", "HOLEWIDTH");
            netClass.patterns = members[name];
            if (!netClass.patterns.empty() && (netClass.clearance > 0 || netClass.trackWidth > 0 || netClass.viaDiameter > 0)) board.rules.classes.push_back(netClass);
        }
    }
    // How pours and planes meet the pads of their net: straight on (Direct) or by spokes (Relief).
    const auto connectBy = [&](const char* kind, Zone& zone) {
        const auto found = rule.find(kind);
        const std::string style = found == rule.end() ? "Relief" : get(found->second, kind == std::string("PlaneConnect") ? "PLANECONNECTSTYLE" : "CONNECTSTYLE", "Relief");
        zone.padConnection = style == "Direct" ? Zone::PadConnection::Solid : style == "NoConnect" ? Zone::PadConnection::None : Zone::PadConnection::Thermal;
        if (found != rule.end()) {
            if (const Coord spoke = length(get(found->second, "RELIEFCONDUCTORWIDTH")); spoke > 0) zone.spokeWidth = spoke;
            if (const Coord gap = length(get(found->second, "RELIEFAIRGAP")); gap > 0) zone.thermalGap = gap;
        }
    };

    // Polygons: copper poured on a layer for a net, in Altium's order of pouring (POURINDEX): a later one
    // keeps clear of the copper of those before it. Split planes come with the planes below.
    std::vector<std::map<std::string, std::string>> polygons = textRecords(stream("Polygons6/Data"));
    std::stable_sort(polygons.begin(), polygons.end(), [](const auto& a, const auto& b) {
        return std::atoi(get(a, "POURINDEX", "0").c_str()) < std::atoi(get(b, "POURINDEX", "0").c_str());
    });
    for (const auto& p : polygons) {
        const int layer = copperIndex(layerNamed(get(p, "LAYER")));
        if (layer < 0 || get(p, "POLYGONTYPE", "Polygon") != "Polygon" || isPlane(layerNamed(get(p, "LAYER")))) continue;
        Zone zone;
        zone.layer = layer;
        const std::string netText = get(p, "NET");
        zone.net = netText.empty() ? 0 : net(static_cast<std::uint16_t>(std::atoi(netText.c_str())));
        zone.outline = outlineOf(p);
        if (zone.outline.size() < 3) continue;
        zone.minWidth = std::max<Coord>(length(get(p, "TRACKWIDTH", "10mil")), fromMm(0.1));
        zone.keepIslands = !yes(p, "REMOVEDEAD");
        connectBy("PolygonConnect", zone);
        board.zones.push_back(zone);
    }
    // Internal planes: copper over the whole board for the net of the plane, or the split planes drawn on it,
    // each for its net. Pads and vias of other nets keep the clearance of the rules from it.
    for (int index = 0; index < static_cast<int>(copper.size()); ++index) {
        const int layer = copper[static_cast<std::size_t>(index)];
        if (!isPlane(layer)) continue;
        const std::string planeName = "PLANE" + std::to_string(layer - 38);
        bool split = false;
        for (const auto& p : polygons) {
            if (layerNamed(get(p, "LAYER")) != layer || get(p, "POLYGONTYPE") != "Split Plane") continue;
            Zone zone;
            zone.layer = index;
            zone.net = net(static_cast<std::uint16_t>(std::atoi(get(p, "NET", "65535").c_str())));
            zone.outline = outlineOf(p);
            if (zone.outline.size() < 3 || zone.net == 0) continue;
            zone.minWidth = fromMm(0.2);
            connectBy("PlaneConnect", zone);
            board.zones.push_back(zone);
            split = true;
        }
        if (split) continue;
        const std::string netName = boardRecords.empty() ? std::string() : get(boardRecords.front(), planeName + "NETNAME");
        if (netName.empty() || netName.front() == '(') {
            note("An internal plane without a net was left without copper.");
            continue;
        }
        Zone zone;
        zone.layer = index;
        zone.net = board.addNet(netName);
        zone.minWidth = fromMm(0.2);
        connectBy("PlaneConnect", zone);
        board.zones.push_back(zone);  // no outline: the whole board
    }
    if (splitLines > 0) note("Lines that split an internal plane were left out where the file has no split planes for them: the plane is one net.");
    // Fills: rectangles, turned about their middle. On copper they are copper of their net (poured copper of
    // their outline), on the overlay drawings, on the keep-out layer areas kept free of copper.
    for (const Binary& r : binaryRecords(stream("Fills6/Data"), 1)) {
        const std::string& d = r.parts[0];
        if (d.size() < 37) continue;
        const int layer = u8(d, 0);
        const Point a{unit(i32(d, 13)), unit(i32(d, 17))}, b{unit(i32(d, 21)), unit(i32(d, 25))};
        const double turn = f64(d, 29) * kPi / 180;
        const double cx = (static_cast<double>(a.x) + static_cast<double>(b.x)) / 2, cy = (static_cast<double>(a.y) + static_cast<double>(b.y)) / 2;
        std::vector<Point> corners;
        for (const Point& corner : {a, Point{b.x, a.y}, b, Point{a.x, b.y}}) {
            const double x = static_cast<double>(corner.x) - cx, y = static_cast<double>(corner.y) - cy;
            corners.push_back({toCoord(cx + x * std::cos(turn) - y * std::sin(turn)),
                               toCoord(cy + x * std::sin(turn) + y * std::cos(turn))});
        }
        if (layer >= kTop && layer <= kBottom) {
            Zone zone;
            zone.layer = copperIndex(layer);
            zone.net = net(u16(d, 3));
            zone.outline = corners;
            zone.minWidth = fromMm(0.1);
            zone.keepIslands = true;
            zone.solid = true;  // a fill or a solid region is copper as drawn
            zone.padConnection = Zone::PadConnection::Solid;
            if (zone.layer >= 0) board.zones.push_back(zone);
        } else if (layer == kKeepOut) {
            Keepout keepout;
            keepout.outline = corners;
            keepout.layer = -1;
            board.keepouts.push_back(keepout);
        } else if (layer == kTopOverlay || layer == kBottomOverlay) {
            FootprintGraphic shape;
            shape.kind = FootprintGraphic::Kind::Polygon;
            shape.layer = DrawLayer::Silkscreen;
            shape.filled = true;
            if (Footprint* part = componentOf(u16(d, 7))) {
                for (Point& p : corners) p = local(*part, p);
                shape.points = corners;
                shape.back = (layer == kBottomOverlay) != (part->side == Side::Back);
                part->graphics.push_back(shape);
            } else {
                shape.points = corners;
                shape.back = layer == kBottomOverlay;
                board.drawings.push_back(shape);
            }
        }
    }
    // Regions: polygons, with holes. Altium writes them twice, with arcs (ShapeBasedRegions6) and as
    // straight pieces (Regions6); the first is taken when it is there. Pieces of the fill of a poured
    // polygon (it is poured anew here) are skipped.
    const bool shapeBased = !stream("ShapeBasedRegions6/Data").empty();
    int skippedRegions = 0;
    for (const Binary& r : binaryRecords(stream(shapeBased ? "ShapeBasedRegions6/Data" : "Regions6/Data"), 1)) {
        const std::string& d = r.parts[0];
        if (d.size() < 22) continue;
        const int layer = u8(d, 0);
        const bool keepout = u8(d, 2) == 2;
        const std::uint16_t polygon = u16(d, 5), component = u16(d, 7);
        const int holeCount = u16(d, 14);
        std::size_t at = 18;
        const std::uint32_t textLength = u32(d, at);
        at += 4;
        if (at + textLength > d.size()) continue;
        std::string text = d.substr(at, textLength);
        while (!text.empty() && text.back() == '\0') text.pop_back();
        const auto props = properties(text);
        at += textLength;
        const int kind = static_cast<int>(number(props, "KIND"));
        std::vector<Point> outline;
        const std::uint32_t count = u32(d, at) + (shapeBased ? 1 : 0);
        at += 4;
        for (std::uint32_t i = 0; i < count; ++i) {
            if (shapeBased) {
                if (at + 37 > d.size()) break;
                const Point v{unit(i32(d, at + 1)), unit(i32(d, at + 5))};
                if (u8(d, at) != 0) {
                    std::vector<Point> run = arcRun({unit(i32(d, at + 9)), unit(i32(d, at + 13))}, unit(i32(d, at + 17)), f64(d, at + 21), f64(d, at + 29));
                    const auto near = [&](Point q) { return std::hypot(static_cast<double>(q.x - v.x), static_cast<double>(q.y - v.y)); };
                    if (near(run.back()) < near(run.front())) std::reverse(run.begin(), run.end());
                    outline.insert(outline.end(), run.begin(), run.end());
                } else {
                    outline.push_back(v);
                }
                at += 37;
            } else {
                if (at + 16 > d.size()) break;
                outline.push_back({toCoord(f64(d, at) * 2.54), toCoord(f64(d, at + 8) * 2.54)});
                at += 16;
            }
        }
        std::vector<std::vector<Point>> holes;
        for (int h = 0; h < holeCount && at + 4 <= d.size(); ++h) {
            const std::uint32_t n = u32(d, at);
            at += 4;
            std::vector<Point> hole;
            for (std::uint32_t i = 0; i < n && at + 16 <= d.size(); ++i, at += 16) {
                hole.push_back({toCoord(f64(d, at) * 2.54), toCoord(f64(d, at + 8) * 2.54)});
            }
            holes.push_back(hole);
        }
        // Without repeated corners (an arc's end is the next corner).
        std::vector<Point> clean;
        for (Point q : outline) {
            if (clean.empty() || std::abs(clean.back().x - q.x) > 1000 || std::abs(clean.back().y - q.y) > 1000) clean.push_back(q);
        }
        while (clean.size() > 2 && std::abs(clean.front().x - clean.back().x) <= 1000 && std::abs(clean.front().y - clean.back().y) <= 1000) clean.pop_back();
        if (clean.size() < 3) continue;
        if (polygon != 0xFFFF && !keepout) continue;   // a piece of a poured polygon's fill
        if (kind == 0 && yes(props, "ISBOARDCUTOUT")) {
            board.cutouts.push_back(clean);
        } else if (keepout || layer == kKeepOut) {
            Keepout area;
            area.outline = clean;
            area.layer = layer == kKeepOut || layer == kMultiLayer ? -1 : copperIndex(layer);
            if (layer == kKeepOut || layer == kMultiLayer || area.layer >= 0) board.keepouts.push_back(area);
        } else if (kind == 0 && layer >= kTop && layer <= kBottom && copperIndex(layer) >= 0) {
            Zone zone;
            zone.layer = copperIndex(layer);
            zone.net = net(u16(d, 3));
            zone.outline = withHoles(clean, holes);
            zone.minWidth = fromMm(0.1);
            zone.keepIslands = true;
            zone.solid = true;  // a fill or a solid region is copper as drawn
            zone.padConnection = Zone::PadConnection::Solid;
            board.zones.push_back(zone);
        } else if (kind == 0 && (layer == kTopOverlay || layer == kBottomOverlay)) {
            FootprintGraphic shape;
            shape.kind = FootprintGraphic::Kind::Polygon;
            shape.layer = DrawLayer::Silkscreen;
            shape.filled = true;
            shape.points = withHoles(clean, holes);
            if (Footprint* part = componentOf(component)) {
                for (Point& p : shape.points) p = local(*part, p);
                shape.back = (layer == kBottomOverlay) != (part->side == Side::Back);
                part->graphics.push_back(shape);
            } else {
                shape.back = layer == kBottomOverlay;
                board.drawings.push_back(shape);
            }
        } else {
            ++skippedRegions;
        }
    }
    if (skippedRegions) note("Regions on mask, paste and mechanical layers and cutouts of poured copper were left out.");

    // Texts, in the pen's lettering (TrueType texts too). A footprint's name and comment are its reference and value.
    for (const Binary& r : binaryRecords(stream("Texts6/Data"), 2)) {
        const std::string& d = r.parts[0];
        if (d.size() < 40 || r.parts[1].empty()) continue;
        std::string words = utf8(r.parts[1].substr(1, std::min<std::size_t>(u8(r.parts[1], 0), r.parts[1].size() - 1)));
        const int layer = u8(d, 0);
        const std::uint16_t component = u16(d, 7);
        const bool comment = d.size() > 41 && u8(d, 40) != 0, designator = d.size() > 41 && u8(d, 41) != 0;
        if (designator) {
            if (component < nameShown.size() && !nameShown[component]) continue;
            words = "${REFERENCE}";
        } else if (comment) {
            if (component < commentShown.size() && !commentShown[component]) continue;
            words = "${VALUE}";
        } else if (words == ".Designator") {
            words = "${REFERENCE}";
        } else if (words == ".Comment") {
            words = "${VALUE}";
        }
        // Altium's special strings: the layer's name is known here, the project's parameters are not.
        const std::string layerName = layer == kTop ? "Top Layer" : layer == kBottom ? "Bottom Layer" : layer == kTopOverlay ? "Top Overlay"
                                    : layer == kBottomOverlay ? "Bottom Overlay" : "Mid-Layer " + std::to_string(layer - 1);
        for (const std::string special : {"'.Layer_Name'", ".Layer_Name"}) {
            for (std::size_t at = words.find(special); at != std::string::npos; at = words.find(special, at + layerName.size())) words.replace(at, special.size(), layerName);
        }
        // The parameters of the project ('.PCB_Revision'), by name in any case, quoted inside a text or the whole text.
        for (const auto& [parameter, value] : parameters) {
            const auto lower = [](std::string text) {
                std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return text;
            };
            const std::string quoted = lower("'." + parameter + "'");
            for (std::size_t at = lower(words).find(quoted); at != std::string::npos; at = lower(words).find(quoted, at + value.size())) words.replace(at, quoted.size(), value);
            if (lower(words) == lower("." + parameter)) words = value;
        }
        if (words.find("'.") != std::string::npos || (words.size() > 1 && words[0] == '.' && std::isalpha(static_cast<unsigned char>(words[1]))))
            note("Special strings of Altium other than the name, comment and layer (.PCB_Revision and the like) stay as written.");
        if (words.empty()) continue;
        FootprintGraphic text;
        text.kind = FootprintGraphic::Kind::Text;
        text.text = words;
        text.a = {unit(i32(d, 13)), unit(i32(d, 17))};
        text.size = unit(i32(d, 21));
        text.rotation = std::fmod(f64(d, 27) + 360, 360);
        text.width = unit(i32(d, 36));
        text.align = -1;   // Altium places a text by the lower left corner of its letters
        text.valign = -1;
        const bool mirrored = u8(d, 35) != 0;
        if (layer >= kTop && layer <= kBottom) {
            // Letters in copper: tracks of no net.
            const int copperLayer = copperIndex(layer);
            if (copperLayer < 0) continue;
            text.back = copperLayer == board.copperLayers - 1;
            text.mirrored = mirrored != text.back;
            PlacedGraphic placed;
            placed.graphic = &text;
            placed.back = text.back;
            placed.points = {text.a};
            placed.text = words;
            placed.rotation = text.rotation;
            Track track;
            track.layer = copperLayer;
            track.width = textPenWidth(text);
            for (const auto& [from, to] : placedTextStrokes(placed)) {
                if (from == to) continue;
                track.a = from;
                track.b = to;
                board.tracks.push_back(track);
            }
            continue;
        }
        if (layer != kTopOverlay && layer != kBottomOverlay) {
            note("Texts on mask, paste and mechanical layers were left out.");
            continue;
        }
        text.layer = DrawLayer::Silkscreen;
        if (Footprint* part = componentOf(component)) {
            text.a = local(*part, text.a);
            text.back = (layer == kBottomOverlay) != (part->side == Side::Back);
            text.mirrored = mirrored != (layer == kBottomOverlay);
            text.rotation = std::fmod(text.rotation - part->rotation + 720, 360);   // written as it stands on the board
            part->graphics.push_back(text);
        } else {
            if (words == "${REFERENCE}" || words == "${VALUE}") continue;
            text.back = layer == kBottomOverlay;
            text.mirrored = mirrored != text.back;
            board.drawings.push_back(text);
        }
    }
    // Linear dimensions: two reference points measured along ANGLE, the dimension line through X1, Y1.
    // Each record is two bytes and a block of properties. Drawn after the board is moved to the origin.
    struct Measure {
        Point a, b;
        Coord offset = 0;
        DrawLayer layer = DrawLayer::Drawings;
        bool back = false;
        Coord textSize = 0;
    };
    std::vector<Measure> measures;
    // A radial dimension: a leader from the point on the arc to the text, the text "R" and the radius.
    struct Radius {
        Point onArc, text;
        double radius = 0;   // nm
        DrawLayer layer = DrawLayer::Drawings;
        bool back = false;
        Coord textSize = 0, lineWidth = 0;
    };
    std::vector<Radius> radii;
    int otherDimensions = 0;
    {
        const std::string data = stream("Dimensions6/Data");
        for (std::size_t at = 0; at + 6 <= data.size();) {
            const std::uint32_t n = u32(data, at + 2);
            at += 6;
            if (at + n > data.size()) break;
            std::string text = data.substr(at, n);
            at += n;
            while (!text.empty() && text.back() == '\0') text.pop_back();
            const auto p = properties(text);
            // Radial (kind 3): reference 0 is the centre of the arc, reference 1 a point on it.
            if (get(p, "DIMENSIONKIND") == "3" && number(p, "REFERENCES_COUNT") >= 2) {
                Radius r;
                const Point centre{length(get(p, "REFERENCE0POINTX")), length(get(p, "REFERENCE0POINTY"))};
                r.onArc = {length(get(p, "REFERENCE1POINTX")), length(get(p, "REFERENCE1POINTY"))};
                r.radius = std::hypot(static_cast<double>(r.onArc.x - centre.x), static_cast<double>(r.onArc.y - centre.y));
                r.text = {length(get(p, "TEXTX")), length(get(p, "TEXTY"))};
                const std::string layer = get(p, "LAYER");
                if (layer == "TOPOVERLAY" || layer == "BOTTOMOVERLAY") {
                    r.layer = DrawLayer::Silkscreen;
                    r.back = layer == "BOTTOMOVERLAY";
                }
                r.textSize = length(get(p, "TEXTHEIGHT", "60mil"));
                r.lineWidth = length(get(p, "LINEWIDTH", "10mil"));
                if (r.radius > 1000) radii.push_back(r);
                continue;
            }
            if (get(p, "DIMENSIONKIND") != "1" || number(p, "REFERENCES_COUNT") < 2) {
                ++otherDimensions;
                continue;
            }
            const Point first{length(get(p, "REFERENCE0POINTX")), length(get(p, "REFERENCE0POINTY"))};
            const Point second{length(get(p, "REFERENCE1POINTX")), length(get(p, "REFERENCE1POINTY"))};
            const double turn = number(p, "ANGLE") * kPi / 180, dx = std::cos(turn), dy = std::sin(turn);
            const double along = static_cast<double>(second.x - first.x) * dx + static_cast<double>(second.y - first.y) * dy;
            if (std::abs(along) < 1000) continue;
            Measure m;
            m.a = first;
            m.b = {first.x + toCoord(along * dx), first.y + toCoord(along * dy)};
            // The dimension line goes through X1, Y1: how far that is to the left of the way from a to b.
            const double sign = along > 0 ? 1 : -1;
            const Point line{length(get(p, "X1")), length(get(p, "Y1"))};
            m.offset = toCoord((static_cast<double>(line.x - first.x) * -dy + static_cast<double>(line.y - first.y) * dx) * sign);
            const std::string layer = get(p, "LAYER");
            if (layer == "TOPOVERLAY" || layer == "BOTTOMOVERLAY") {
                m.layer = DrawLayer::Silkscreen;
                m.back = layer == "BOTTOMOVERLAY";
            }
            m.textSize = length(get(p, "TEXTHEIGHT", "60mil"));
            measures.push_back(m);
        }
    }
    if (otherDimensions) note("Dimensions other than linear and radial ones (angles, leaders, datums, diameters) were left out.");

    // Everything moved so that the lower left corner of the board is the origin.
    if (!board.outline.empty()) {
        Coord minX = board.outline.front().x, minY = board.outline.front().y;
        for (Point p : board.outline) minX = std::min(minX, p.x), minY = std::min(minY, p.y);
        const auto shift = [&](Point& p) { p = {p.x - minX, p.y - minY}; };
        for (Point& p : board.outline) shift(p);
        for (Footprint& part : board.footprints) shift(part.position);
        for (Track& track : board.tracks) shift(track.a), shift(track.b);
        for (Via& via : board.vias) shift(via.position);
        for (Zone& zone : board.zones) for (Point& p : zone.outline) shift(p);
        for (FootprintGraphic& g : board.drawings) {
            shift(g.a), shift(g.b);
            for (Point& p : g.points) shift(p);
        }
        for (Keepout& keepout : board.keepouts) for (Point& p : keepout.outline) shift(p);
        for (auto& cutout : board.cutouts) for (Point& p : cutout) shift(p);
        for (Measure& m : measures) shift(m.a), shift(m.b);
        for (Radius& r : radii) shift(r.onArc), shift(r.text);
    }
    // Radial dimensions as drawings: they hold on to nothing, the arc they measure does not move apart.
    for (const Radius& r : radii) {
        FootprintGraphic leader;
        leader.kind = FootprintGraphic::Kind::Line;
        leader.layer = r.layer;
        leader.back = r.back;
        leader.a = r.onArc;
        leader.b = r.text;
        leader.width = r.lineWidth > 0 ? r.lineWidth : fromMm(0.15);
        board.drawings.push_back(leader);
        FootprintGraphic label = leader;
        label.kind = FootprintGraphic::Kind::Text;
        label.a = r.text;
        label.b = {};
        char value[32];
        std::snprintf(value, sizeof value, "R%.2f mm", r.radius / 1e6);
        label.text = value;
        label.size = r.textSize > 0 ? r.textSize : fromMm(1.5);
        label.width = std::max<Coord>(label.size / 8, fromMm(0.1));
        label.mirrored = r.back;
        board.drawings.push_back(label);
    }
    // The dimensions, holding on to what their ends lie on (a pad, a part, a corner of the outline).
    for (const Measure& m : measures) addLayerDimension(board, m.a, m.b, m.offset, m.layer, m.back, m.textSize > 0 ? m.textSize : fromMm(1.5));
    // Every footprint writes its reference on the silkscreen, over its middle.
    for (Footprint& part : board.footprints) {
        FootprintGraphic name;
        name.kind = FootprintGraphic::Kind::Text;
        name.layer = DrawLayer::Fabrication;
        name.text = "${REFERENCE}";
        name.size = fromMm(0.8);
        name.width = fromMm(0.12);
        part.graphics.push_back(name);
    }
    if (report) {
        report->footprints += static_cast<int>(board.footprints.size());
        report->tracks += static_cast<int>(board.tracks.size());
        report->vias += static_cast<int>(board.vias.size());
        report->zones += static_cast<int>(board.zones.size());
    }
    // Fills and solid regions are copper as drawn; the polygons are poured round them. The pours go after
    // them, so each keeps its clearance from them (and from the pours before it).
    std::stable_partition(board.zones.begin(), board.zones.end(), [](const Zone& zone) { return zone.solid; });
    fillZones(board);
}

// ---- the schematic ------------------------------------------------------------------------------------

namespace {

// A place on the sheet: in tens of mils, with a fraction in hundred thousandths of that.
Point sheetPoint(const std::map<std::string, std::string>& p, const std::string& x = "LOCATION.X", const std::string& y = "LOCATION.Y") {
    const double fx = number(p, x) + number(p, x + "_FRAC") / 100000, fy = number(p, y) + number(p, y + "_FRAC") / 100000;
    return {toCoord(fx * 254'000), toCoord(fy * 254'000)};
}
// The grid of the schematic is 1.27 mm; Altium draws on 100 mil (2.54 mm): its places fall on it.
Point onGrid(Point p) { return {(p.x + (p.x >= 0 ? kSchematicGrid / 2 : -kSchematicGrid / 2)) / kSchematicGrid * kSchematicGrid, (p.y + (p.y >= 0 ? kSchematicGrid / 2 : -kSchematicGrid / 2)) / kSchematicGrid * kSchematicGrid}; }

}  // namespace

static Schematic readAltiumSchematic(const std::string& bytes, KicadProjectReport* report) {
    const std::map<std::string, std::string> streams = readCompoundFile(bytes);
    const auto header = streams.find("FileHeader");
    if (header == streams.end()) throw std::runtime_error("This is no Altium schematic (.SchDoc)");
    std::set<std::string> said;
    const auto note = [&](const std::string& words) {
        if (report && said.insert(words).second) report->notes.push_back(words);
    };
    std::vector<std::map<std::string, std::string>> records = textRecords(header->second);
    if (!records.empty() && records.front().count("HEADER")) records.erase(records.begin());   // owner indices count from after it

    Schematic sheet;
    // Components: each record of type 1 is one placed part (one unit of a part of several).
    struct Part {
        std::size_t index;
        SchSymbol symbol;
        int partId = 1;
        std::string designator, comment, footprint;
    };
    std::map<std::size_t, Part> parts;
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& r = records[i];
        if (get(r, "RECORD") != "1") continue;
        Part part;
        part.index = i;
        part.partId = static_cast<int>(number(r, "CURRENTPARTID", 1));
        part.symbol.symbol.name = get(r, "LIBREFERENCE", get(r, "DESIGNITEMID", "PART"));
        part.symbol.symbol.units = std::max(1, static_cast<int>(number(r, "PARTCOUNT", 2)) - 1);
        part.symbol.position = onGrid(sheetPoint(r));
        part.symbol.unit = std::max(1, part.partId);
        parts[i] = part;
    }
    // Implementation lists (44) belong to a part; their models (45) name the footprint.
    std::map<std::size_t, std::size_t> listOwner;
    for (std::size_t i = 0; i < records.size(); ++i) {
        if (get(records[i], "RECORD") == "44") listOwner[i] = static_cast<std::size_t>(number(records[i], "OWNERINDEX", -1));
    }
    const auto ownerPart = [&](const std::map<std::string, std::string>& r) -> Part* {
        const double owner = number(r, "OWNERINDEX", -1);
        if (owner < 0) return nullptr;
        const auto found = parts.find(static_cast<std::size_t>(owner));
        return found == parts.end() ? nullptr : &found->second;
    };
    // What a part draws: only the records of its own part (or of all parts) and of the first display mode.
    const auto ownDrawing = [&](const std::map<std::string, std::string>& r, const Part& part) {
        const int partId = static_cast<int>(number(r, "OWNERPARTID", -1));
        return (partId <= 0 || partId == part.partId) && number(r, "OWNERPARTDISPLAYMODE", 0) == 0;
    };
    int sheetPorts = 0;
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& r = records[i];
        const std::string kind = get(r, "RECORD");
        Part* part = ownerPart(r);
        const auto rel = [&](Point p) { return part ? Point{p.x - part->symbol.position.x, p.y - part->symbol.position.y} : p; };
        if (kind == "2" && part) {
            if (!ownDrawing(r, *part)) continue;
            // The pin runs from its place by its length: the far end is where wires join.
            const int bits = static_cast<int>(number(r, "PINCONGLOMERATE"));
            const int way = bits & 3;
            const Coord pinLength = toCoord((number(r, "PINLENGTH") + number(r, "PINLENGTH_FRAC") / 100000) * 254'000);
            const Point root = sheetPoint(r);
            const Point end{root.x + (way == 0 ? pinLength : way == 2 ? -pinLength : 0), root.y + (way == 1 ? pinLength : way == 3 ? -pinLength : 0)};
            SymbolPin pin;
            pin.number = get(r, "DESIGNATOR");
            pin.name = get(r, "NAME");
            pin.at = rel(onGrid(end));
            pin.angle = way == 0 ? 180 : way == 1 ? 270 : way == 2 ? 0 : 90;
            pin.length = pinLength;
            pin.hidden = (bits & 0x04) != 0;
            const int electrical = static_cast<int>(number(r, "ELECTRICAL"));
            static const PinType types[] = {PinType::Input, PinType::Bidirectional, PinType::Output, PinType::OpenCollector, PinType::Passive,
                                            PinType::TriState, PinType::OpenCollector, PinType::PowerIn};
            pin.type = electrical >= 0 && electrical < 8 ? types[electrical] : PinType::Unspecified;
            part->symbol.symbol.pins.push_back(pin);
        } else if ((kind == "13" || kind == "6" || kind == "7" || kind == "14" || kind == "10" || kind == "12" || kind == "8") && part) {
            if (!ownDrawing(r, *part)) continue;
            SymbolGraphic g;
            g.width = lineWidth(r);
            if (kind == "13") {
                g.kind = SymbolGraphic::Kind::Line;
                g.a = rel(sheetPoint(r));
                g.b = rel(sheetPoint(r, "CORNER.X", "CORNER.Y"));
            } else if (kind == "14" || kind == "10") {
                g.kind = SymbolGraphic::Kind::Rect;
                g.a = rel(sheetPoint(r));
                g.b = rel(sheetPoint(r, "CORNER.X", "CORNER.Y"));
                g.filled = false;
            } else if (kind == "6" || kind == "7") {
                const int count = static_cast<int>(number(r, "LOCATIONCOUNT"));
                std::vector<Point> points;
                for (int k = 1; k <= count; ++k) points.push_back(rel(sheetPoint(r, "X" + std::to_string(k), "Y" + std::to_string(k))));
                if (points.size() < 2) continue;
                if (kind == "7" && points.size() >= 3) {
                    g.kind = SymbolGraphic::Kind::Polygon;
                    g.points = points;
                    g.filled = yes(r, "ISSOLID");
                } else {
                    for (std::size_t k = 1; k < points.size(); ++k) part->symbol.symbol.graphics.push_back({SymbolGraphic::Kind::Line, points[k - 1], points[k], 0, false, 0, SymbolGraphic::Stroke::Default, g.width});
                    continue;
                }
            } else if (kind == "8") {
                g.kind = SymbolGraphic::Kind::Circle;
                g.a = rel(sheetPoint(r));
                g.radius = toCoord(number(r, "RADIUS") * 254'000);
                g.filled = yes(r, "ISSOLID");
            } else {
                // An arc around its middle from the start angle to the end angle, counter-clockwise.
                const Point c = rel(sheetPoint(r));
                const Coord radius = toCoord((number(r, "RADIUS") + number(r, "RADIUS_FRAC") / 100000) * 254'000);
                const double from = number(r, "STARTANGLE"), to = number(r, "ENDANGLE", 360);
                if (std::abs(to - from) >= 359.9 || std::abs(to - from) < 0.01) {
                    g.kind = SymbolGraphic::Kind::Circle;
                    g.a = c;
                    g.radius = radius;
                } else {
                    const std::vector<Point> run = arcRun(c, radius, from, to);
                    for (std::size_t k = 1; k < run.size(); ++k) part->symbol.symbol.graphics.push_back({SymbolGraphic::Kind::Line, run[k - 1], run[k], 0, false, 0, SymbolGraphic::Stroke::Default, g.width});
                    continue;
                }
            }
            part->symbol.symbol.graphics.push_back(g);
        } else if (kind == "34" && part) {
            part->designator = get(r, "TEXT");
        } else if (kind == "41" && part) {
            const std::string name = get(r, "NAME");
            const std::string text = get(r, "TEXT");
            std::string lower = name;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lower == "comment") part->comment = text;
            else if (lower == "value" && part->comment.empty()) part->comment = text;
            else if (!text.empty() && text != "*" && lower != "designator") part->symbol.fields[lower == "manufacturer part number" || lower == "mpn" || lower == "part number" ? "mpn" : lower] = text;
        } else if (kind == "45") {
            const double owner = number(r, "OWNERINDEX", -1);
            const auto list = listOwner.find(static_cast<std::size_t>(owner));
            if (list != listOwner.end() && get(r, "MODELTYPE") == "PCBLIB") {
                const auto found = parts.find(list->second);
                if (found != parts.end() && (found->second.footprint.empty() || yes(r, "ISCURRENT"))) found->second.footprint = get(r, "MODELNAME");
            }
        } else if (kind == "27") {
            const SchLine look = wireLook(r, false);
            const int count = static_cast<int>(number(r, "LOCATIONCOUNT"));
            std::vector<Point> points;
            for (int k = 1; k <= count; ++k) points.push_back(onGrid(sheetPoint(r, "X" + std::to_string(k), "Y" + std::to_string(k))));
            for (std::size_t k = 1; k < points.size(); ++k) {
                if (!(points[k - 1] == points[k])) sheet.wires.push_back({points[k - 1], points[k], false, look});
            }
        } else if (kind == "26") {
            const SchLine look = wireLook(r, true);
            const int count = static_cast<int>(number(r, "LOCATIONCOUNT"));
            std::vector<Point> points;
            for (int k = 1; k <= count; ++k) points.push_back(onGrid(sheetPoint(r, "X" + std::to_string(k), "Y" + std::to_string(k))));
            for (std::size_t k = 1; k < points.size(); ++k) sheet.wires.push_back({points[k - 1], points[k], true, look});
        } else if (kind == "25") {
            sheet.labels.push_back({get(r, "TEXT"), onGrid(sheetPoint(r))});
        } else if (kind == "18") {
            // A port: a name that leaves the sheet. Its wire meets it at one of its ends.
            SchLabel port{get(r, "NAME"), onGrid(sheetPoint(r)), true};
            const int io = static_cast<int>(number(r, "IOTYPE"));
            port.shape = io == 1 ? LabelShape::Output : io == 2 ? LabelShape::Input : io == 3 ? LabelShape::Bidirectional : LabelShape::Passive;
            const Coord width = toCoord(number(r, "WIDTH") * 254'000);
            const int style = static_cast<int>(number(r, "STYLE"));
            const bool upright = style >= 4;   // top, bottom, top-bottom
            // The end that a wire touches.
            const Point other{port.at.x + (upright ? 0 : width), port.at.y + (upright ? width : 0)};
            bool farEnd = false;
            for (const auto& w : records) {
                if (get(w, "RECORD") != "27") continue;
                for (int k = 1; k <= static_cast<int>(number(w, "LOCATIONCOUNT")); ++k) {
                    if (onGrid(sheetPoint(w, "X" + std::to_string(k), "Y" + std::to_string(k))) == other) farEnd = true;
                }
            }
            if (farEnd) port.at = other;
            sheet.labels.push_back(port);
            ++sheetPorts;
        } else if (kind == "17") {
            // A power port: a power symbol of its net.
            const std::string text = get(r, "TEXT");
            const int style = static_cast<int>(number(r, "STYLE"));
            std::string upper = text;
            std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            const bool ground = style == 4 || style == 5 || style == 6 || upper.find("GND") != std::string::npos;
            const SymbolDef def = builtinSymbols().at(style == 6 ? "EARTH" : ground ? "GND" : "PWR");  // 6: earth
            SchSymbol power = makeSchSymbol(sheet, def);
            power.value = text;
            power.reference = "#PWR" + std::to_string(i);
            power.position = onGrid(sheetPoint(r));
            // ORIENTATION: the way the symbol points from its place (0 right, 1 up, 2 left, 3 down).
            const int way = static_cast<int>(number(r, "ORIENTATION"));
            const int pointsTo = way * 90;
            power.rotation = ((pointsTo - (ground ? 270 : 90)) % 360 + 360) % 360;
            sheet.symbols.push_back(power);
        } else if (kind == "29") {
            // A junction: wires that end on a wire join there anyway.
        } else if (kind == "4" && number(r, "OWNERINDEX", -1) < 0) {
            SchText text;
            text.text = get(r, "TEXT");
            text.at = sheetPoint(r);
            text.rotation = static_cast<int>(number(r, "ORIENTATION")) % 2 == 1 ? 90 : 0;
            if (!text.text.empty()) sheet.texts.push_back(text);
        } else if (kind == "15") {
            note("Sheet symbols (hierarchy) were left out: their sheets come as sheets inside the first one.");
        } else if (kind == "30") {
            note("Pictures on the sheets were left out (they are not inside the file).");
        }
    }
    // The parts, with their symbols: the pin numbers made unique, the prefix from the designator.
    for (auto& [index, part] : parts) {
        SchSymbol& placed = part.symbol;
        SymbolDef& def = placed.symbol;
        if (def.pins.empty()) {
            note("Parts without pins (logos, frames) were left out.");
            continue;
        }
        placed.reference = part.designator;
        std::string prefix;
        for (char c : part.designator) {
            if (std::isalpha(static_cast<unsigned char>(c))) prefix += c; else break;
        }
        def.prefix = prefix.empty() ? "U" : prefix;
        placed.value = part.comment == "*" || part.comment.empty() ? def.name : part.comment;
        if (!placed.value.empty() && placed.value.front() == '=') placed.value = def.name;
        placed.footprint = part.footprint;
        def.footprint = part.footprint;
        // A part of several units (Altium shows them as U1A, U1B): one reference, each placed unit with its own pins.
        const int units = std::max(1, static_cast<int>(number(records[index], "PARTCOUNT", 2)) - 1);
        def.units = units;
        placed.unit = units > 1 ? std::clamp(part.partId, 1, units) : 1;
        for (SymbolPin& pin : def.pins) pin.unit = units > 1 ? placed.unit : 0;
        for (SymbolGraphic& g : def.graphics) g.unit = units > 1 ? placed.unit : 0;
        sheet.symbols.push_back(placed);
    }
    if (sheetPorts) note("Ports came over as global net names.");
    if (report) {
        report->sheets += 1;
        report->symbols += static_cast<int>(sheet.symbols.size());
        report->wires += static_cast<int>(sheet.wires.size());
        report->labels += static_cast<int>(sheet.labels.size());
    }
    return sheet;
}

namespace {

std::string readFile(const std::filesystem::path& path) {
    return readTextFile(path.string());
}

}  // namespace

void importAltiumBoard(const std::string& bytes, Board& board, KicadProjectReport* report, const std::map<std::string, std::string>& parameters) {
    intoBoard(board, report, [&](Board& made, KicadProjectReport* told) { readAltiumBoard(bytes, made, told, parameters); });
}

Schematic importAltiumSchematic(const std::string& bytes, KicadProjectReport* report) {
    Schematic made = readAltiumSchematic(bytes, report);
    checkSchematic(made);
    return made;
}

Board importAltiumProject(const std::string& path, KicadProjectReport* report) {
    namespace fs = std::filesystem;
    const fs::path given(path);
    std::string ending = given.extension().string();
    std::transform(ending.begin(), ending.end(), ending.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::vector<fs::path> sheets;
    fs::path pcb;
    std::map<std::string, std::string> parameters;
    if (ending == ".prjpcb") {
        // [DocumentN] DocumentPath=power.SchDoc; [ParameterN] Name=PCB_Revision, Value=A
        std::istringstream lines(readFile(given));
        bool inParameter = false;
        std::string parameterName;
        for (std::string line; std::getline(lines, line);) {
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
            if (!line.empty() && line.front() == '[') {
                inParameter = line.rfind("[Parameter", 0) == 0;
                parameterName.clear();
                continue;
            }
            if (inParameter && line.rfind("Name=", 0) == 0) parameterName = line.substr(5);
            if (inParameter && line.rfind("Value=", 0) == 0 && !parameterName.empty()) parameters[parameterName] = line.substr(6);
            if (line.rfind("DocumentPath=", 0) != 0) continue;
            std::string file = line.substr(13);
            std::replace(file.begin(), file.end(), '\\', '/');
            const fs::path document = given.parent_path() / file;
            std::string kind = document.extension().string();
            std::transform(kind.begin(), kind.end(), kind.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (kind == ".schdoc") sheets.push_back(document);
            if (kind == ".pcbdoc" && pcb.empty()) pcb = document;
        }
    } else if (ending == ".schdoc") {
        sheets.push_back(given);
    } else if (ending == ".pcbdoc") {
        pcb = given;
    } else {
        throw std::runtime_error("Not an Altium project, schematic or board: " + path);
    }
    Board board;
    board.name = given.stem().string();
    if (!pcb.empty() && !fs::exists(pcb)) {
        // A project renamed with its board but not the line naming it: the board of the project's own name
        // beside it, or the only board there.
        fs::path found;
        int boards = 0;
        for (const auto& entry : fs::directory_iterator(given.parent_path())) {
            std::string kind = entry.path().extension().string();
            std::transform(kind.begin(), kind.end(), kind.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (kind != ".pcbdoc") continue;
            ++boards;
            if (entry.path().stem() == given.stem() || found.empty()) found = entry.path();
        }
        if (!found.empty() && (boards == 1 || found.stem() == given.stem())) {
            if (report) report->notes.push_back("The board the project names (" + pcb.filename().string() + ") is not there; " + found.filename().string() + " beside it was taken.");
            pcb = found;
        }
    }
    if (!pcb.empty()) {
        if (fs::exists(pcb)) importAltiumBoard(readFile(pcb), board, report, parameters);
        else if (report) report->notes.push_back("The board of the project was not found.");
    }
    bool first = true;
    for (const fs::path& sheetPath : sheets) {
        if (!fs::exists(sheetPath)) {
            if (report) report->notes.push_back("A sheet of the project was not found.");
            continue;
        }
        Schematic read = importAltiumSchematic(readFile(sheetPath), report);
        if (first) {
            board.schematic = std::move(read);
            board.schematic.sheet.title = sheetPath.stem().string();
            first = false;
            continue;
        }
        // A further sheet: a box on the first; its net labels are known by name on every sheet.
        for (SchLabel& label : read.labels) label.global = true;
        SchSheetBox box;
        box.name = sheetPath.stem().string();
        const std::size_t count = board.schematic.boxes.size();
        box.position = {fromMm(-60.96), fromMm(-20.32) - static_cast<Coord>(count) * fromMm(17.78)};
        board.schematic.addSheet(box);
        board.schematic.children.back() = std::move(read);
    }
    if (sheets.size() > 1) {
        // Net labels of the first sheet too: Altium's flat projects join them by name over all sheets.
        for (SchLabel& label : board.schematic.labels) label.global = true;
        if (report) report->notes.push_back("Net labels are global: the sheets of the project are joined by them, as in a flat Altium project.");
    }
    if (first && pcb.empty()) throw std::runtime_error("The project names no schematic or board that could be read");
    return board;
}


// ---- libraries ----------------------------------------------------------------------------------------

namespace {

// The records of a footprint in a .PcbLib: its name, then primitives as in a board, each a type byte
// and its parts (a pad six, the others one).
std::vector<Binary> footprintRecords(const std::string& data) {
    std::vector<Binary> out;
    if (data.size() < 4) return out;
    std::size_t at = 4 + u32(data, 0);
    while (at < data.size()) {
        Binary record;
        record.type = u8(data, at++);
        if (record.type == 0) break;
        const int parts = record.type == 2 ? 6 : 1;
        for (int p = 0; p < parts && at + 4 <= data.size(); ++p) {
            const std::uint32_t n = u32(data, at);
            at += 4;
            if (at + n > data.size()) return out;
            record.parts.push_back(data.substr(at, n));
            at += n;
        }
        if (static_cast<int>(record.parts.size()) != parts) break;
        out.push_back(std::move(record));
    }
    return out;
}

// A string written with its length in the byte before it.
std::string pascal(const std::string& d, std::size_t& at) {
    const std::size_t n = u8(d, at);
    std::string text = d.substr(std::min(d.size(), at + 1), n);
    at += 1 + n;
    return utf8(text);
}

// A pin of a .SchLib, which the library keeps as a binary record: the same keys as a pin of a schematic.
std::map<std::string, std::string> binaryPin(const std::string& d) {
    std::map<std::string, std::string> p;
    if (d.size() < 26 || u32(d, 0) != 2) return p;
    p["RECORD"] = "2";
    p["OWNERPARTID"] = std::to_string(static_cast<std::int16_t>(u16(d, 5)));
    p["OWNERPARTDISPLAYMODE"] = std::to_string(u8(d, 7));
    std::size_t at = 12;
    pascal(d, at);  // a description
    ++at;           // unknown
    p["ELECTRICAL"] = std::to_string(u8(d, at));
    p["PINCONGLOMERATE"] = std::to_string(u8(d, at + 1));
    p["PINLENGTH"] = std::to_string(static_cast<std::int16_t>(u16(d, at + 2)));
    p["LOCATION.X"] = std::to_string(static_cast<std::int16_t>(u16(d, at + 4)));
    p["LOCATION.Y"] = std::to_string(static_cast<std::int16_t>(u16(d, at + 6)));
    at += 12;
    p["NAME"] = pascal(d, at);
    p["DESIGNATOR"] = pascal(d, at);
    return p;
}

Footprint libraryFootprint(const std::string& name, const std::string& data, const std::function<void(const std::string&)>& note) {
    Footprint part;
    part.name = name;
    Coord minX = 0, minY = 0, maxX = 0, maxY = 0;
    bool any = false;
    const auto extend = [&](Point p, Coord half) {
        if (!any) minX = maxX = p.x, minY = maxY = p.y, any = true;
        minX = std::min(minX, p.x - half), maxX = std::max(maxX, p.x + half);
        minY = std::min(minY, p.y - half), maxY = std::max(maxY, p.y + half);
    };
    const auto silk = [&](int layer, Point a, Point b, Coord width) {
        if (layer != kTopOverlay && layer != kBottomOverlay) return;
        FootprintGraphic line;
        line.kind = FootprintGraphic::Kind::Line;
        line.layer = DrawLayer::Silkscreen;
        line.width = width;
        line.a = a;
        line.b = b;
        line.back = layer == kBottomOverlay;
        part.graphics.push_back(line);
        extend(a, width / 2);
        extend(b, width / 2);
    };
    bool mechanical = false, regions = false;
    // Openings of the mask and the stencil drawn as pads or regions of their own, front and back.
    struct Opening {
        Point at;
        Coord width = 0, height = 0;
        double rotation = 0;
        bool round = false;
        std::vector<Point> outline;  // a region
        bool mask = false, back = false;
    };
    std::vector<Opening> openings;
    for (const Binary& r : footprintRecords(data)) {
        if (r.type == 2) {
            const std::string& d = r.parts[4];
            if (d.size() < 70) continue;
            const int layer = u8(d, 0);
            if (layer == kTopPaste || layer == kBottomPaste || layer == kTopSolder || layer == kBottomSolder) {
                Opening o;
                o.at = {unit(i32(d, 13)), unit(i32(d, 17))};
                o.width = unit(i32(d, 21));
                o.height = unit(i32(d, 25));
                o.rotation = std::fmod(f64(d, 52) + 360, 360);
                o.round = u8(d, 49) == 1;
                o.mask = layer == kTopSolder || layer == kBottomSolder;
                o.back = layer == kBottomPaste || layer == kBottomSolder;
                openings.push_back(o);
                continue;
            }
            if (!(layer >= kTop && layer <= kBottom) && layer != kMultiLayer) continue;
            Pad pad;
            const std::string& padName = r.parts[0];
            pad.name = utf8(padName.empty() ? std::string() : padName.substr(1, static_cast<std::size_t>(u8(padName, 0))));
            const Point at{unit(i32(d, 13)), unit(i32(d, 17))};
            pad.width = unit(i32(d, 21));
            pad.height = unit(i32(d, 25));
            pad.drill = unit(i32(d, 45));
            const int shape = u8(d, 49);
            pad.rotation = std::fmod(f64(d, 52) + 360, 360);
            const bool plated = u8(d, 60) != 0;
            pad.type = pad.drill > 0 ? (plated ? PadType::ThroughHole : PadType::Mechanical) : PadType::Smd;
            pad.shape = shape == 1 ? (pad.width == pad.height ? PadShape::Circle : PadShape::Oval) : PadShape::Rect;
            if (shape == 3) {
                pad.shape = PadShape::Polygon;
                const double cut = std::min(pad.width, pad.height) * 0.25;
                const double w = pad.width / 2.0, h = pad.height / 2.0;
                for (const auto& [x, y] : std::vector<std::pair<double, double>>{{w - cut, h}, {-w + cut, h}, {-w, h - cut}, {-w, -h + cut}, {-w + cut, -h}, {w - cut, -h}, {w, -h + cut}, {w, h - cut}}) {
                    pad.outline.push_back({toCoord(x), toCoord(y)});
                }
            }
            if (pad.type == PadType::Mechanical) pad.shape = PadShape::Circle, pad.width = pad.height = pad.drill;
            pad.offset = at;
            pad.opposite = pad.type == PadType::Smd && layer == kBottom;
            // The pad's own margins when the maker set them by hand (mode 2), else the board's rules.
            if (d.size() >= 103) {
                if (u8(d, 101) == 2) pad.pasteShrink = -unit(i32(d, 86));
                if (u8(d, 102) == 2) pad.maskExpansion = unit(i32(d, 90));
            }
            extend(at, std::max(pad.width, pad.height) / 2);
            part.pads.push_back(pad);
        } else if (r.type == 4) {
            const std::string& d = r.parts[0];
            if (d.size() < 33) continue;
            const int layer = u8(d, 0);
            if (layer >= 57) mechanical = true;
            silk(layer, {unit(i32(d, 13)), unit(i32(d, 17))}, {unit(i32(d, 21)), unit(i32(d, 25))}, unit(i32(d, 29)));
        } else if (r.type == 1) {
            const std::string& d = r.parts[0];
            if (d.size() < 45) continue;
            const int layer = u8(d, 0);
            if (layer >= 57) mechanical = true;
            const std::vector<Point> run = arcRun({unit(i32(d, 13)), unit(i32(d, 17))}, unit(i32(d, 21)), f64(d, 25), f64(d, 33));
            for (std::size_t i = 1; i < run.size(); ++i) silk(layer, run[i - 1], run[i], unit(i32(d, 41)));
        } else if (r.type == 11) {
            // A region: its layer, then its keys, then the corners as pairs of doubles.
            const std::string& d = r.parts[0];
            const int layer = u8(d, 0);
            if (d.size() < 22 || !(layer == kTopPaste || layer == kBottomPaste || layer == kTopSolder || layer == kBottomSolder)) {
                regions = true;
                continue;
            }
            std::size_t at = 18;
            at += 4 + u32(d, at);
            const std::uint32_t count = u32(d, at);
            at += 4;
            Opening o;
            for (std::uint32_t k = 0; k < count && at + 16 <= d.size(); ++k, at += 16) {
                o.outline.push_back({toCoord(f64(d, at) * 2.54), toCoord(f64(d, at + 8) * 2.54)});
            }
            if (o.outline.size() < 3) continue;
            o.mask = layer == kTopSolder || layer == kBottomSolder;
            o.back = layer == kBottomPaste || layer == kBottomSolder;
            openings.push_back(o);
        } else if (r.type == 6) {
            regions = true;
        }
    }
    // The openings the maker draws besides the pads, as drawings on the mask and paste layers; the
    // pads keep their own margins.
    for (const bool mask : {true, false}) {
        std::vector<const Opening*> mine;
        for (const Opening& o : openings) if (o.mask == mask) mine.push_back(&o);
        for (const Opening* o : mine) {
            FootprintGraphic g;
            g.kind = FootprintGraphic::Kind::Polygon;
            g.layer = mask ? DrawLayer::Mask : DrawLayer::Paste;
            g.back = o->back;
            g.filled = true;
            if (!o->outline.empty()) {
                g.points = o->outline;
            } else {
                // A box or a stadium around its middle, turned.
                const double a = o->rotation * kPi / 180, ca = std::cos(a), sa = std::sin(a);
                const double w = o->width / 2.0, h = o->height / 2.0;
                std::vector<std::pair<double, double>> local;
                if (o->round) {
                    const double r = std::min(w, h);
                    const double dx = w - r, dy = h - r;
                    for (int q = 0; q < 4; ++q) {
                        const double cx = (q == 0 || q == 3) ? dx : -dx, cy = q < 2 ? dy : -dy;
                        for (int k = 0; k <= 6; ++k) {
                            const double t = (q * 90 + k * 15) * kPi / 180;
                            local.push_back({cx + r * std::cos(t), cy + r * std::sin(t)});
                        }
                    }
                } else {
                    local = {{w, h}, {-w, h}, {-w, -h}, {w, -h}};
                }
                for (const auto& [x, y] : local) {
                    g.points.push_back({o->at.x + toCoord(x * ca - y * sa), o->at.y + toCoord(x * sa + y * ca)});
                }
            }
            part.graphics.push_back(g);
        }
    }
    if (mechanical) note("Mechanical layers (assembly drawings, 3D bodies) were left out.");
    if (regions) note("Regions and fills of footprints were left out.");
    if (any) {
        // The courtyard: a rectangle a quarter of a millimetre around the pads and the silkscreen.
        const Coord m = fromMm(0.25);
        FootprintGraphic box;
        box.kind = FootprintGraphic::Kind::Polygon;
        box.layer = DrawLayer::Courtyard;
        box.width = fromMm(0.05);
        box.points = {{minX - m, minY - m}, {maxX + m, minY - m}, {maxX + m, maxY + m}, {minX - m, maxY + m}};
        part.graphics.push_back(box);
    }
    FootprintGraphic reference;
    reference.kind = FootprintGraphic::Kind::Text;
    reference.layer = DrawLayer::Fabrication;
    reference.text = "${REFERENCE}";
    reference.size = fromMm(0.8);
    reference.width = fromMm(0.12);
    part.graphics.push_back(reference);
    return part;
}

SymbolDef librarySymbol(const std::string& data, const std::function<void(const std::string&)>& note) {
    // The records: text ones as in a schematic, pins as binary records.
    std::vector<std::map<std::string, std::string>> records;
    for (std::size_t at = 0; at + 4 <= data.size();) {
        const std::uint32_t head = u32(data, at);
        const std::uint32_t n = head & 0xFFFFFF;
        at += 4;
        if (at + n > data.size()) break;
        std::string bytes = data.substr(at, n);
        at += n;
        if ((head >> 24) == 1) {
            auto pin = binaryPin(bytes);
            if (!pin.empty()) records.push_back(std::move(pin));
            continue;
        }
        while (!bytes.empty() && bytes.back() == '\0') bytes.pop_back();
        records.push_back(properties(bytes));
    }
    SymbolDef symbol;
    if (records.empty() || get(records.front(), "RECORD") != "1") return symbol;
    const auto& head = records.front();
    symbol.name = get(head, "LIBREFERENCE", get(head, "DESIGNITEMID"));
    symbol.units = std::max(1, static_cast<int>(number(head, "PARTCOUNT", 2)) - 1);
    const std::string description = get(head, "COMPONENTDESCRIPTION");
    if (!description.empty()) symbol.fields["description"] = description;
    const auto at = [&](const std::map<std::string, std::string>& r, const std::string& x = "LOCATION.X", const std::string& y = "LOCATION.Y") {
        return sheetPoint(r, x, y);
    };
    for (const auto& r : records) {
        const std::string kind = get(r, "RECORD");
        if (number(r, "OWNERPARTDISPLAYMODE", 0) != 0) continue;
        const int partId = static_cast<int>(number(r, "OWNERPARTID", -1));
        const int unitOf = symbol.units > 1 && partId > 0 ? partId : 0;
        if (kind == "2") {
            const int bits = static_cast<int>(number(r, "PINCONGLOMERATE"));
            const int way = bits & 3;
            const Coord pinLength = toCoord((number(r, "PINLENGTH") + number(r, "PINLENGTH_FRAC") / 100000) * 254'000);
            const Point root = at(r);
            const Point end{root.x + (way == 0 ? pinLength : way == 2 ? -pinLength : 0), root.y + (way == 1 ? pinLength : way == 3 ? -pinLength : 0)};
            SymbolPin pin;
            pin.number = get(r, "DESIGNATOR");
            pin.name = get(r, "NAME");
            pin.at = onGrid(end);
            pin.angle = way == 0 ? 180 : way == 1 ? 270 : way == 2 ? 0 : 90;
            pin.length = pinLength;
            pin.hidden = (bits & 0x04) != 0;
            const int electrical = static_cast<int>(number(r, "ELECTRICAL"));
            static const PinType types[] = {PinType::Input, PinType::Bidirectional, PinType::Output, PinType::OpenCollector, PinType::Passive,
                                            PinType::TriState, PinType::OpenCollector, PinType::PowerIn};
            pin.type = electrical >= 0 && electrical < 8 ? types[electrical] : PinType::Unspecified;
            pin.unit = unitOf;
            symbol.pins.push_back(pin);
        } else if (kind == "13" || kind == "14" || kind == "10") {
            SymbolGraphic g;
            g.kind = kind == "13" ? SymbolGraphic::Kind::Line : SymbolGraphic::Kind::Rect;
            g.a = at(r);
            g.b = at(r, "CORNER.X", "CORNER.Y");
            g.unit = unitOf;
            g.width = lineWidth(r);
            symbol.graphics.push_back(g);
        } else if (kind == "6" || kind == "7") {
            const int count = static_cast<int>(number(r, "LOCATIONCOUNT"));
            std::vector<Point> points;
            for (int k = 1; k <= count; ++k) points.push_back(at(r, "X" + std::to_string(k), "Y" + std::to_string(k)));
            if (kind == "7" && points.size() >= 3) {
                SymbolGraphic g;
                g.kind = SymbolGraphic::Kind::Polygon;
                g.points = points;
                g.filled = yes(r, "ISSOLID");
                g.unit = unitOf;
                g.width = lineWidth(r);
                symbol.graphics.push_back(g);
            } else {
                for (std::size_t k = 1; k < points.size(); ++k) symbol.graphics.push_back({SymbolGraphic::Kind::Line, points[k - 1], points[k], 0, false, unitOf, SymbolGraphic::Stroke::Default, lineWidth(r)});
            }
        } else if (kind == "8" || kind == "12") {
            const Point c = at(r);
            const Coord radius = toCoord((number(r, "RADIUS") + number(r, "RADIUS_FRAC") / 100000) * 254'000);
            const double from = number(r, "STARTANGLE"), to = number(r, "ENDANGLE", 360);
            if (kind == "8" || std::abs(to - from) >= 359.9 || std::abs(to - from) < 0.01) {
                SymbolGraphic g;
                g.kind = SymbolGraphic::Kind::Circle;
                g.a = c;
                g.radius = radius;
                g.filled = kind == "8" && yes(r, "ISSOLID");
                g.unit = unitOf;
                g.width = lineWidth(r);
                symbol.graphics.push_back(g);
            } else {
                const std::vector<Point> run = arcRun(c, radius, from, to);
                for (std::size_t k = 1; k < run.size(); ++k) symbol.graphics.push_back({SymbolGraphic::Kind::Line, run[k - 1], run[k], 0, false, unitOf, SymbolGraphic::Stroke::Default, lineWidth(r)});
            }
        } else if (kind == "34") {
            std::string prefix = get(r, "TEXT");
            while (!prefix.empty() && (prefix.back() == '?' || std::isdigit(static_cast<unsigned char>(prefix.back())))) prefix.pop_back();
            if (!prefix.empty()) symbol.prefix = prefix;
        } else if (kind == "41") {
            std::string name = get(r, "NAME");
            const std::string text = get(r, "TEXT");
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (text.empty() || text == "*" || text.front() == '=' || name == "comment" || name == "designator") continue;
            if (name == "mfgpn" || name == "manufacturer part number" || name == "mpn" || name == "part number") symbol.fields["mpn"] = text;
            else if (name == "mfg" || name == "manufacturer") symbol.fields["manufacturer"] = text;
            else if (name == "value") symbol.value = text;
            else symbol.fields[name] = text;
        } else if (kind == "45") {
            if (get(r, "MODELTYPE") == "PCBLIB" && (symbol.footprint.empty() || yes(r, "ISCURRENT"))) symbol.footprint = get(r, "MODELNAME");
        } else if (kind == "4") {
            note("Texts of symbols were left out.");
        }
    }
    // Pins stacked on one another (the many drain bumps of a transistor): one is drawn, the others join
    // there unseen, so that their numbers are not written over each other.
    for (std::size_t i = 0; i < symbol.pins.size(); ++i) {
        for (std::size_t k = 0; k < i; ++k) {
            const SymbolPin& a = symbol.pins[k];
            if (!a.hidden && a.at == symbol.pins[i].at && a.unit == symbol.pins[i].unit) {
                symbol.pins[i].hidden = true;
                break;
            }
        }
    }
    return symbol;
}

}  // namespace

AltiumLibrary importAltiumLibrary(const std::string& bytes, KicadProjectReport* report) {
    const std::map<std::string, std::string> streams = readCompoundFile(bytes);
    if (streams.empty()) throw std::runtime_error("This is no Altium library (.PcbLib or .SchLib)");
    std::set<std::string> said;
    const std::function<void(const std::string&)> note = [&](const std::string& words) {
        if (report && said.insert(words).second) report->notes.push_back(words);
    };
    AltiumLibrary library;
    const bool pcb = streams.count("Library/Data") > 0;
    for (const auto& [path, data] : streams) {
        const std::size_t slash = path.find('/');
        if (slash == std::string::npos || path.substr(slash) != "/Data") continue;
        const std::string storage = path.substr(0, slash);
        if (storage == "Library" || storage == "FileHeader") continue;
        if (pcb) {
            // The name: the PATTERN of its parameters (the storage name may be cut short), else the one in the data.
            std::string name;
            const auto parameters = streams.find(storage + "/Parameters");
            if (parameters == streams.end()) continue;  // no footprint: file information and the like
            {
                const auto records = textRecords(parameters->second);
                if (!records.empty()) name = get(records.front(), "PATTERN");
            }
            if (name.empty() && data.size() > 4) {
                std::size_t at = 4;
                name = pascal(data, at);
            }
            if (name.empty()) name = storage;
            library.footprints.push_back(libraryFootprint(name, data, note));
        } else {
            SymbolDef symbol = librarySymbol(data, note);
            if (!symbol.name.empty()) library.symbols.push_back(std::move(symbol));
        }
    }
    if (library.footprints.empty() && library.symbols.empty()) throw std::runtime_error("The Altium library holds no footprints or symbols that could be read");
    if (report) report->footprints += static_cast<int>(library.footprints.size());
    return library;
}

}  // namespace ctrlboard::io
