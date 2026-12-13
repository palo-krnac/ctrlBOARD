// Schematics of KiCad 5 and before (.sch with a symbol cache .lib) turned into the text of a KiCad 6
// schematic (.kicad_sch), which the schematic reader of KicadImport.cpp then reads like any other.
#include "KicadLegacy.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace ctrlboard::io {

namespace {

// Mils (thousandths of an inch) as millimetres, written short.
std::string mm(double mils) {
    std::ostringstream out;
    double v = mils * 0.0254;
    if (std::abs(v) < 1e-9) v = 0;
    out.precision(6);
    out << v;
    return out.str();
}

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') {
            out += "\\n";
            continue;
        }
        out += c;
    }
    return out + "\"";
}

// The words of a line; a text in quotes is one word (its quotes taken off, \" kept as ").
std::vector<std::string> words(const std::string& line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::string word;
        if (line[i] == '"') {
            ++i;
            while (i < line.size() && line[i] != '"') {
                if (line[i] == '\\' && i + 1 < line.size()) ++i;
                word += line[i++];
            }
            ++i;
            out.push_back(word);
            continue;
        }
        while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) word += line[i++];
        out.push_back(word);
    }
    return out;
}

double num(const std::vector<std::string>& w, std::size_t i, double otherwise = 0) {
    if (i >= w.size()) return otherwise;
    try {
        return std::stod(w[i]);
    } catch (...) {
        return otherwise;
    }
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(line);
    }
    return out;
}

std::string pinType(const std::string& code) {
    static const std::map<std::string, std::string> types = {
        {"I", "input"}, {"O", "output"}, {"B", "bidirectional"}, {"T", "tri_state"}, {"P", "passive"},
        {"U", "unspecified"}, {"W", "power_in"}, {"w", "power_out"}, {"C", "open_collector"}, {"E", "open_emitter"},
        {"N", "no_connect"}};
    const auto found = types.find(code);
    return found == types.end() ? "unspecified" : found->second;
}

std::string fillOf(const std::string& code) {
    return code == "F" ? "outline" : code == "f" ? "background" : "none";
}

// One symbol of a .lib, from its DEF line to ENDDEF, as a KiCad 6 (symbol ...).
std::string convertSymbol(const std::vector<std::string>& block, const std::string& name) {
    const std::vector<std::string> def = words(block.front());
    // DEF name reference unused text_offset draw_numbers draw_names unit_count locked flag
    const std::string prefix = def.size() > 2 ? def[2] : "U";
    const double offset = num(def, 4);
    const bool numbers = def.size() <= 5 || def[5] != "N";
    const bool names = def.size() <= 6 || def[6] != "N";
    const bool power = def.size() > 9 && def[9] == "P";
    std::ostringstream head, body;
    head << "(symbol " << quoted(name) << (power ? " (power)" : "");
    if (!numbers) head << " (pin_numbers hide)";
    head << " (pin_names (offset " << mm(offset) << ")" << (names ? "" : " hide") << ")";
    head << " (in_bom yes) (on_board yes)\n";
    std::map<std::string, std::ostringstream> units;  // "unit_convert" -> its drawing
    const auto unitOf = [&](double unit, double convert) -> std::ostringstream* {
        if (convert > 1) return nullptr;  // the De Morgan drawing is left out
        return &units[std::to_string(static_cast<int>(unit)) + "_1"];
    };
    const char* fieldNames[] = {"Reference", "Value", "Footprint", "Datasheet"};
    bool inDraw = false;
    for (std::size_t n = 1; n < block.size(); ++n) {
        const std::string& line = block[n];
        if (line.rfind("DRAW", 0) == 0) {
            inDraw = true;
            continue;
        }
        if (line.rfind("ENDDRAW", 0) == 0) {
            inDraw = false;
            continue;
        }
        const std::vector<std::string> w = words(line);
        if (w.empty()) continue;
        if (!inDraw) {
            // F0 "U" x y size H V C CNN
            if (w[0].size() >= 2 && w[0][0] == 'F' && std::isdigit(static_cast<unsigned char>(w[0][1]))) {
                const int field = std::stoi(w[0].substr(1));
                if (field > 3 || w.size() < 2) continue;
                std::string text = field == 1 ? name.substr(name.find(':') == std::string::npos ? 0 : name.find(':') + 1) : w[1];
                if (field == 0) text = prefix;
                const bool hidden = w.size() > 6 && w[6] == "I";
                head << "  (property " << quoted(fieldNames[field]) << " " << quoted(text) << " (at " << mm(num(w, 2)) << " " << mm(num(w, 3))
                     << " " << (w.size() > 5 && w[5] == "V" ? 90 : 0) << ") (effects (font (size " << mm(num(w, 4, 50)) << " " << mm(num(w, 4, 50))
                     << "))" << (hidden ? " hide" : "") << "))\n";
            }
            continue;
        }
        const std::string& kind = w[0];
        if (kind == "S" && w.size() >= 9) {  // S x1 y1 x2 y2 unit convert width fill
            if (auto* out = unitOf(num(w, 5), num(w, 6))) {
                *out << "    (rectangle (start " << mm(num(w, 1)) << " " << mm(num(w, 2)) << ") (end " << mm(num(w, 3)) << " " << mm(num(w, 4))
                     << ") (stroke (width " << mm(num(w, 7)) << ")) (fill (type " << fillOf(w.size() > 8 ? w[8] : "N") << ")))\n";
            }
        } else if (kind == "P" && w.size() >= 5) {  // P count unit convert width x y ... fill
            const int count = static_cast<int>(num(w, 1));
            if (auto* out = unitOf(num(w, 2), num(w, 3))) {
                *out << "    (polyline (pts";
                for (int i = 0; i < count && 5 + 2 * i + 1 < static_cast<int>(w.size()); ++i) {
                    *out << " (xy " << mm(num(w, 5 + 2 * i)) << " " << mm(num(w, 6 + 2 * i)) << ")";
                }
                const std::size_t fillAt = 5 + 2 * static_cast<std::size_t>(count);
                *out << ") (stroke (width " << mm(num(w, 4)) << ")) (fill (type " << fillOf(fillAt < w.size() ? w[fillAt] : "N") << ")))\n";
            }
        } else if (kind == "C" && w.size() >= 7) {  // C x y r unit convert width fill
            if (auto* out = unitOf(num(w, 4), num(w, 5))) {
                *out << "    (circle (center " << mm(num(w, 1)) << " " << mm(num(w, 2)) << ") (radius " << mm(num(w, 3)) << ") (stroke (width "
                     << mm(num(w, 6)) << ")) (fill (type " << fillOf(w.size() > 7 ? w[7] : "N") << ")))\n";
            }
        } else if (kind == "A" && w.size() >= 14) {  // A x y r start end unit convert width fill sx sy ex ey (angles in 0.1°)
            if (auto* out = unitOf(num(w, 6), num(w, 7))) {
                double from = num(w, 4) / 10, to = num(w, 5) / 10;
                double sweep = to - from;
                while (sweep > 180) sweep -= 360;
                while (sweep <= -180) sweep += 360;
                const double middle = (from + sweep / 2) * 3.14159265358979323846 / 180;
                const double cx = num(w, 1), cy = num(w, 2), r = num(w, 3);
                *out << "    (arc (start " << mm(num(w, 10)) << " " << mm(num(w, 11)) << ") (mid " << mm(cx + r * std::cos(middle)) << " "
                     << mm(cy + r * std::sin(middle)) << ") (end " << mm(num(w, 12)) << " " << mm(num(w, 13)) << ") (stroke (width "
                     << mm(num(w, 8)) << ")) (fill (type " << fillOf(w[9]) << ")))\n";
            }
        } else if (kind == "X" && w.size() >= 12) {  // X name number x y length orient size_num size_name unit convert type [shape]
            if (auto* out = unitOf(num(w, 9), num(w, 10))) {
                const std::string& orient = w[6];
                const int angle = orient == "L" ? 180 : orient == "U" ? 90 : orient == "D" ? 270 : 0;
                const std::string shape = w.size() > 12 ? w[12] : "";
                const bool hidden = !shape.empty() && shape[0] == 'N';
                const std::string pinName = w[1] == "~" ? "" : w[1];
                *out << "    (pin " << pinType(w[11]) << " line (at " << mm(num(w, 3)) << " " << mm(num(w, 4)) << " " << angle << ") (length "
                     << mm(num(w, 5)) << ")" << (hidden ? " hide" : "") << " (name " << quoted(pinName) << " (effects (font (size "
                     << mm(num(w, 8, 50)) << " " << mm(num(w, 8, 50)) << ")))) (number " << quoted(w[2]) << " (effects (font (size "
                     << mm(num(w, 7, 50)) << " " << mm(num(w, 7, 50)) << ")))))\n";
            }
        }
    }
    const std::string bare = name.substr(name.find(':') == std::string::npos ? 0 : name.find(':') + 1);
    for (auto& [key, out] : units) {
        body << "  (symbol " << quoted(bare + "_" + key) << "\n" << out.str() << "  )\n";
    }
    return head.str() + body.str() + ")\n";
}

// The libraries' symbols by name: DEF line to ENDDEF, ALIAS names too.
void readLibrary(const std::string& text, std::map<std::string, std::vector<std::string>>& symbols) {
    const std::vector<std::string> lines = linesOf(text);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].rfind("DEF ", 0) != 0) continue;
        std::vector<std::string> block;
        std::vector<std::string> aliases;
        for (; i < lines.size() && lines[i].rfind("ENDDEF", 0) != 0; ++i) {
            block.push_back(lines[i]);
            if (lines[i].rfind("ALIAS ", 0) == 0) {
                const std::vector<std::string> w = words(lines[i]);
                aliases.insert(aliases.end(), w.begin() + 1, w.end());
            }
        }
        std::string name = words(block.front())[1];
        if (!name.empty() && name[0] == '~') name = name.substr(1);  // a value field that is not shown
        // Also by the name with ":" as "_": KiCad 5.1 names a symbol "lib:name" of a library "x" as x:lib_name.
        for (std::string each : [&] { auto all = aliases; all.push_back(name); return all; }()) {
            symbols.emplace(each, block);
            std::replace(each.begin(), each.end(), ':', '_');
            symbols.emplace(each, block);
        }
    }
}

// The way KiCad 5 placed a part (the matrix of its $Comp) as the angle and mirror of KiCad 6.
std::string placement(int x1, int y1, int x2, int y2) {
    const double pi = 3.14159265358979323846;
    for (int angle : {0, 90, 180, 270}) {
        for (const std::string mirror : {"", "x", "y"}) {
            // Where the symbol's unit vectors (Y up) land on the sheet (Y down): turned first, mirrored after.
            const auto place = [&](double vx, double vy) {
                double sx = vx, sy = -vy;
                const double a = angle * pi / 180;
                const double rx = sx * std::cos(a) + sy * std::sin(a), ry = -sx * std::sin(a) + sy * std::cos(a);
                sx = rx, sy = ry;
                if (mirror == "x") sy = -sy;
                if (mirror == "y") sx = -sx;
                return std::make_pair(static_cast<int>(std::lround(sx)), static_cast<int>(std::lround(sy)));
            };
            const auto [ax, ay] = place(1, 0);
            const auto [bx, by] = place(0, 1);
            if (ax == x1 && ay == x2 && bx == y1 && by == y2) {
                return std::to_string(angle) + ")" + (mirror.empty() ? "" : " (mirror " + mirror + ")");
            }
        }
    }
    return "0)";
}

std::string paperOf(const std::vector<std::string>& descr) {
    // $Descr A4 11693 8268 [portrait]
    if (descr.size() < 2) return "(paper \"A4\")";
    if (descr[1] == "User") return "(paper \"User\" " + mm(num(descr, 2)) + " " + mm(num(descr, 3)) + ")";
    return "(paper " + quoted(descr[1]) + (descr.size() > 4 && descr[4] == "portrait" ? " portrait" : "") + ")";
}

std::string labelShape(const std::string& word) {
    if (word == "Input") return "input";
    if (word == "Output") return "output";
    if (word == "BiDi") return "bidirectional";
    if (word == "3State") return "tri_state";
    return "passive";
}

}  // namespace

LegacyLibrary readLegacyLibraries(const std::vector<std::string>& texts) {
    LegacyLibrary library;
    for (const std::string& text : texts) readLibrary(text, library.symbols);
    return library;
}

std::string legacySchematicToKicad(const std::string& text, const LegacyLibrary& library, const std::string& uuid, std::vector<std::string>* missing) {
    const std::vector<std::string> lines = linesOf(text);
    if (lines.empty() || lines[0].rfind("EESchema Schematic File", 0) != 0) {
        throw std::runtime_error("This is not a KiCad 5 schematic");
    }
    std::ostringstream items, symbols;
    std::set<std::string> used;
    std::string paper = "(paper \"A4\")", title;
    std::map<std::string, std::string> block;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::vector<std::string> w = words(lines[i]);
        if (w.empty()) continue;
        if (w[0] == "$Descr") {
            paper = paperOf(w);
            for (++i; i < lines.size() && lines[i].rfind("$EndDescr", 0) != 0; ++i) {
                const std::vector<std::string> d = words(lines[i]);
                if (d.size() < 2) continue;
                const std::string& key = d[0];
                if (key == "Title") block["title"] = d[1];
                else if (key == "Date") block["date"] = d[1];
                else if (key == "Rev") block["rev"] = d[1];
                else if (key == "Comp") block["company"] = d[1];
                else if (key.rfind("Comment", 0) == 0) block["comment " + key.substr(7)] = d[1];
            }
        } else if (w[0] == "Wire" && w.size() >= 3 && i + 1 < lines.size()) {
            const std::vector<std::string> p = words(lines[++i]);
            if (p.size() < 4) continue;
            const std::string pts = "(pts (xy " + mm(num(p, 0)) + " " + mm(num(p, 1)) + ") (xy " + mm(num(p, 2)) + " " + mm(num(p, 3)) + "))";
            if (w[1] == "Wire") items << "(wire " << pts << ")\n";
            else if (w[1] == "Bus") items << "(bus " << pts << ")\n";
            else items << "(polyline " << pts << ")\n";  // Notes: a line drawn on the sheet
        } else if (w[0] == "Entry" && i + 1 < lines.size()) {
            const std::vector<std::string> p = words(lines[++i]);
            if (p.size() < 4) continue;
            const double dx = num(p, 2) - num(p, 0), dy = num(p, 3) - num(p, 1);
            if (w.size() > 1 && w[1] == "Wire") {
                items << "(bus_entry (at " << mm(num(p, 0)) << " " << mm(num(p, 1)) << ") (size " << mm(dx) << " " << mm(dy) << "))\n";
            } else {
                items << "(bus (pts (xy " << mm(num(p, 0)) << " " << mm(num(p, 1)) << ") (xy " << mm(num(p, 2)) << " " << mm(num(p, 3)) << ")))\n";
            }
        } else if (w[0] == "Connection" && w.size() >= 4) {
            items << "(junction (at " << mm(num(w, 2)) << " " << mm(num(w, 3)) << "))\n";
        } else if (w[0] == "NoConn" && w.size() >= 4) {
            items << "(no_connect (at " << mm(num(w, 2)) << " " << mm(num(w, 3)) << "))\n";
        } else if (w[0] == "Text" && w.size() >= 6 && i + 1 < lines.size()) {
            // Text Label x y orient size [shape] ~ 0, and the text on the next line
            std::string words2 = lines[++i];
            std::string content;
            for (std::size_t c = 0; c < words2.size(); ++c) {
                if (words2[c] == '\\' && c + 1 < words2.size() && words2[c + 1] == 'n') {
                    content += '\n';
                    ++c;
                } else {
                    content += words2[c];
                }
            }
            const int orient = static_cast<int>(num(w, 4)) & 3;
            const int angle = orient * 90;
            const bool right = orient == 2 || orient == 3;
            const std::string at = "(at " + mm(num(w, 2)) + " " + mm(num(w, 3)) + " " + std::to_string(angle) + ")";
            const std::string size = mm(num(w, 5, 50));
            const std::string effects = "(effects (font (size " + size + " " + size + ")) (justify " + (right ? "right" : "left") + "))";
            if (w[1] == "Label") {
                items << "(label " << quoted(content) << " " << at << " " << effects << ")\n";
            } else if (w[1] == "GLabel" || w[1] == "HLabel") {
                // The shape of a global or hierarchical label: the side it points to is the other way round.
                const int flipped = (orient + 2) % 4;
                const std::string turned = "(at " + mm(num(w, 2)) + " " + mm(num(w, 3)) + " " + std::to_string(flipped * 90) + ")";
                const std::string justified = "(effects (font (size " + size + " " + size + ")) (justify " + (flipped == 2 || flipped == 3 ? "right" : "left") + "))";
                items << (w[1] == "GLabel" ? "(global_label " : "(hierarchical_label ") << quoted(content) << " (shape " << labelShape(w.size() > 6 ? w[6] : "")
                      << ") " << turned << " " << justified << ")\n";
            } else {
                items << "(text " << quoted(content) << " (at " << mm(num(w, 2)) << " " << mm(num(w, 3)) << " " << (orient % 2 ? 90 : 0)
                      << ") (effects (font (size " << size << " " << size << ")) (justify left bottom)))\n";
            }
        } else if (w[0] == "$Comp") {
            std::string libName, reference = "?", stamp;
            int unit = 1;
            double x = 0, y = 0;
            std::vector<std::string> fields;
            std::vector<std::pair<std::string, std::string>> others;  // name, text
            std::vector<std::pair<std::string, std::string>> alternates;  // path, reference
            std::string matrix;
            std::vector<int> orientation;
            for (++i; i < lines.size() && lines[i].rfind("$EndComp", 0) != 0; ++i) {
                const std::vector<std::string> c = words(lines[i]);
                if (c.empty()) continue;
                if (c[0] == "L" && c.size() >= 3) {
                    libName = c[1];
                    reference = c[2];
                } else if (c[0] == "U" && c.size() >= 4) {
                    unit = std::max(1, static_cast<int>(num(c, 1)));
                    stamp = c[3];
                } else if (c[0] == "P" && c.size() >= 3) {
                    x = num(c, 1);
                    y = num(c, 2);
                } else if (c[0] == "AR") {
                    std::string path, ref;
                    for (const std::string& part : c) {
                        if (part.rfind("Path=", 0) == 0) path = part.substr(5);
                        if (part.rfind("Ref=", 0) == 0) ref = part.substr(4);
                    }
                    const auto strip = [](std::string s) {
                        s.erase(std::remove(s.begin(), s.end(), '"'), s.end());
                        return s;
                    };
                    alternates.push_back({strip(path), strip(ref)});
                } else if (c[0] == "F" && c.size() >= 9) {
                    // F n "text" orient x y size flags hjust vjust [name]
                    const int field = static_cast<int>(num(c, 1));
                    const bool hidden = c[7].size() >= 4 && c[7][3] == '1';
                    const std::string size = mm(num(c, 6, 50));
                    const std::string name = field == 0 ? "Reference" : field == 1 ? "Value" : field == 2 ? "Footprint" : field == 3 ? "Datasheet"
                                                                                                    : (c.size() > 10 ? c[10] : "Field" + std::to_string(field));
                    std::string content = c[2];
                    if (field == 0) reference = content;
                    std::ostringstream property;
                    property << "  (property " << quoted(name) << " " << quoted(content) << " (at " << mm(num(c, 4)) << " " << mm(num(c, 5)) << " "
                             << (c[3] == "V" ? 90 : 0) << ") (effects (font (size " << size << " " << size << "))" << (hidden ? " hide" : "") << "))\n";
                    fields.push_back(property.str());
                } else if (c.size() == 4 && (c[0] == "1" || c[0] == "0" || c[0] == "-1")) {
                    orientation = {static_cast<int>(num(c, 0)), static_cast<int>(num(c, 1)), static_cast<int>(num(c, 2)), static_cast<int>(num(c, 3))};
                }
            }
            if (libName.empty()) continue;
            // The symbol from the cache: by the name the part gives it, or as KiCad 5.1 writes it there (":" as "_").
            std::string found = libName;
            if (!library.symbols.count(found)) {
                std::string underscored = libName;
                std::replace(underscored.begin(), underscored.end(), ':', '_');
                if (library.symbols.count(underscored)) {
                    found = underscored;
                } else {
                    const std::string bare = libName.substr(libName.find(':') == std::string::npos ? 0 : libName.find(':') + 1);
                    found = library.symbols.count(bare) ? bare : std::string();
                }
            }
            if (found.empty()) {
                if (missing) missing->push_back(libName);
                continue;
            }
            if (used.insert(libName).second) symbols << convertSymbol(library.symbols.at(found), libName);
            items << "(symbol (lib_id " << quoted(libName) << ") (at " << mm(x) << " " << mm(y) << " "
                  << (orientation.size() == 4 ? placement(orientation[0], orientation[1], orientation[2], orientation[3]) : "0)")
                  << " (unit " << unit << ")\n";
            for (const std::string& field : fields) items << field;
            if (!alternates.empty()) {
                items << "  (instances (project \"legacy\"";
                for (const auto& [path, ref] : alternates) {
                    // "/A/B/C": the stamp of the part itself is the last; the sheets above it are the rest.
                    const std::size_t last = path.rfind('/');
                    items << " (path " << quoted("/" + uuid + (last == std::string::npos ? std::string() : path.substr(0, last))) << " (reference " << quoted(ref) << "))";
                }
                items << "))\n";
            }
            items << ")\n";
            (void)stamp;
        } else if (w[0] == "$Sheet") {
            double x = 0, y = 0, width = 0, height = 0;
            std::string stamp, name, file;
            std::ostringstream pins;
            for (++i; i < lines.size() && lines[i].rfind("$EndSheet", 0) != 0; ++i) {
                const std::vector<std::string> s = words(lines[i]);
                if (s.empty()) continue;
                if (s[0] == "S" && s.size() >= 5) {
                    x = num(s, 1), y = num(s, 2), width = num(s, 3), height = num(s, 4);
                } else if (s[0] == "U" && s.size() >= 2) {
                    stamp = s[1];
                } else if (s[0] == "F0" && s.size() >= 2) {
                    name = s[1];
                } else if (s[0] == "F1" && s.size() >= 2) {
                    file = s[1];
                } else if (s[0].size() >= 2 && s[0][0] == 'F' && s.size() >= 7) {
                    // Fn "name" shape side x y size
                    static const std::map<std::string, std::string> shapes = {{"I", "input"}, {"O", "output"}, {"B", "bidirectional"}, {"T", "tri_state"}, {"U", "passive"}};
                    const auto shape = shapes.find(s[2]);
                    const std::string& side = s[3];
                    const int angle = side == "L" ? 180 : side == "T" ? 90 : side == "B" ? 270 : 0;
                    pins << "  (pin " << quoted(s[1]) << " " << (shape == shapes.end() ? "passive" : shape->second) << " (at " << mm(num(s, 4)) << " "
                         << mm(num(s, 5)) << " " << angle << "))\n";
                }
            }
            items << "(sheet (at " << mm(x) << " " << mm(y) << ") (size " << mm(width) << " " << mm(height) << ") (uuid " << quoted(stamp) << ")\n"
                  << "  (property \"Sheetname\" " << quoted(name) << ")\n  (property \"Sheetfile\" " << quoted(file) << ")\n"
                  << pins.str() << ")\n";
        }
    }
    std::ostringstream out;
    out << "(kicad_sch (version 20211123) (generator ctrlboard-legacy) (uuid " << quoted(uuid) << ")\n" << paper << "\n";
    out << "(title_block";
    for (const auto& [key, value] : block) {
        if (key.rfind("comment ", 0) == 0) {
            out << " (comment " << key.substr(8) << " " << quoted(value) << ")";
        } else {
            out << " (" << key << " " << quoted(value) << ")";
        }
    }
    out << ")\n(lib_symbols\n" << symbols.str() << ")\n" << items.str() << ")\n";
    return out.str();
}

}  // namespace ctrlboard::io
