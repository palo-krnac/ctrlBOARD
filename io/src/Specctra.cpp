#include "ctrlboard/io/Specctra.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/Copper.h"

namespace ctrlboard::io {

using namespace ctrlboard::core;

namespace {

// Lengths go out in micrometres with one decimal place.
std::string um(double nm) {
    char text[40];
    std::snprintf(text, sizeof text, "%.1f", nm / 1000.0);
    std::string out = text;
    if (out.size() > 2 && out.compare(out.size() - 2, 2, ".0") == 0) out.erase(out.size() - 2);
    return out == "-0" ? "0" : out;
}

std::string quoted(const std::string& name) {
    std::string out = "\"";
    for (char c : name) out += c == '"' ? '\'' : c;
    return out + "\"";
}

// A list as the Specctra files are written: words and lists in brackets.
struct Item {
    bool list = false;
    std::string word;
    std::vector<Item> items;
    const std::string& head() const {
        static const std::string none;
        return list && !items.empty() && !items[0].list ? items[0].word : none;
    }
    const Item* child(const std::string& name) const {
        for (const Item& item : items) {
            if (item.head() == name) return &item;
        }
        return nullptr;
    }
    const std::string& value(std::size_t n) const {
        static const std::string none;
        return n + 1 < items.size() && !items[n + 1].list ? items[n + 1].word : none;
    }
};

Item parse(const std::string& text) {
    std::vector<Item> stack(1);
    stack[0].list = true;
    std::size_t i = 0;
    const auto close = [&] {
        Item done = std::move(stack.back());
        stack.pop_back();
        stack.back().items.push_back(std::move(done));
    };
    while (i < text.size()) {
        const char c = text[i];
        if (c == '(') {
            if (stack.size() > 1000) throw std::runtime_error("The file is damaged: its lists are nested too deep");
            stack.emplace_back();
            stack.back().list = true;
            ++i;
        } else if (c == ')') {
            if (stack.size() < 2) throw std::runtime_error("The file has a bracket too many");
            close();
            ++i;
        } else if (c == '"') {
            std::size_t end = text.find('"', i + 1);
            if (end == std::string::npos) end = text.size();
            stack.back().items.push_back({false, text.substr(i + 1, end - i - 1), {}});
            i = end + 1;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
        } else {
            std::size_t end = i;
            while (end < text.size() && !std::isspace(static_cast<unsigned char>(text[end])) && text[end] != '(' && text[end] != ')') ++end;
            const std::string word = text.substr(i, end - i);
            stack.back().items.push_back({false, word, {}});
            i = end;
            // (string_quote ") names the quote itself: the sign after it is no start of a text.
            if (word == "string_quote") {
                while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
                if (i < text.size() && text[i] != ')') ++i;
            }
        }
    }
    while (stack.size() > 1) close();
    return std::move(stack[0]);
}

}  // namespace

std::string specctraDsn(const Board& board) {
    std::ostringstream out;
    const int layers = board.copperLayers;
    const auto layer = [&](int index) { return board.layerName(index); };
    const auto viaName = [&](Coord diameter, Coord drill) {
        return "Via[0-" + std::to_string(layers - 1) + "]_" + um(static_cast<double>(diameter)) + ":" + um(static_cast<double>(drill)) + "_um";
    };
    const auto corners = [](std::ostringstream& to, const std::vector<Point>& points) {
        for (Point p : points) to << ' ' << um(static_cast<double>(p.x)) << ' ' << um(static_cast<double>(p.y));
    };
    // Nets with a pour are finished here, not by the other router.
    std::set<int> poured;
    for (const Zone& zone : board.zones) poured.insert(zone.net);

    out << "(pcb " << quoted(board.name.empty() ? "board" : board.name) << "\n"
        << "  (parser\n    (string_quote \")\n    (space_in_quoted_tokens on)\n    (host_cad \"ctrlBOARD\")\n    (host_version \"1\")\n  )\n"
        << "  (resolution um 10)\n  (unit um)\n  (structure\n";
    for (int i = 0; i < layers; ++i) {
        const bool power = i < static_cast<int>(board.rules.layerUse.size()) && board.rules.layerUse[static_cast<std::size_t>(i)] == LayerUse::Power;
        out << "    (layer " << layer(i) << "\n      (type " << (power ? "power" : "signal") << ")\n      (property\n        (index " << i << ")\n      )\n    )\n";
    }
    {
        std::vector<Point> closedOutline = board.outline;
        if (!closedOutline.empty()) closedOutline.push_back(closedOutline.front());
        out << "    (boundary\n      (path pcb 0";
        corners(out, closedOutline);
        out << ")\n    )\n";
    }
    for (const std::vector<Point>& cutout : board.cutouts) {
        if (cutout.size() < 3) continue;
        out << "    (keepout \"\" (polygon signal 0";
        corners(out, cutout);
        out << "))\n";
    }
    for (const Keepout& keepout : board.keepouts) {
        if ((!keepout.keepsTracks() && !keepout.keepsVias()) || keepout.outline.size() < 3) continue;
        // Specctra: a keepout keeps out both, a via_keepout vias only, a wire_keepout tracks only.
        out << (keepout.keepsTracks() && keepout.keepsVias() ? "    (keepout \"\" (polygon " : keepout.keepsVias() ? "    (via_keepout \"\" (polygon " : "    (wire_keepout \"\" (polygon ") << (keepout.layer < 0 ? std::string("signal") : layer(keepout.layer)) << " 0";
        corners(out, keepout.outline);
        out << "))\n";
    }
    // Holes without copper: nothing may be laid over them.
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.type != PadType::Mechanical || pad.drill <= 0) continue;
            const Point at = padPosition(footprint, pad);
            out << "    (keepout \"\" (circle signal " << um(static_cast<double>(pad.drill + 2 * board.rules.holeClearance)) << ' ' << um(static_cast<double>(at.x)) << ' '
                << um(static_cast<double>(at.y)) << "))\n";
        }
    }
    // The vias the nets use, the default one first.
    std::vector<std::pair<Coord, Coord>> vias{{board.rules.viaDiameter, board.rules.viaDrill}};
    for (std::size_t net = 1; net < board.nets.size(); ++net) {
        const std::pair<Coord, Coord> own{board.viaDiameterOf(static_cast<int>(net)), board.viaDrillOf(static_cast<int>(net))};
        if (std::find(vias.begin(), vias.end(), own) == vias.end()) vias.push_back(own);
    }
    out << "    (via";
    for (const auto& [diameter, drill] : vias) out << ' ' << quoted(viaName(diameter, drill));
    out << ")\n    (rule\n      (width " << um(static_cast<double>(board.rules.trackWidth)) << ")\n      (clearance "
        << um(static_cast<double>(std::max(board.rules.clearance, board.rules.edgeClearance)) + 100) << ")\n      (clearance "
        << um(static_cast<double>(board.rules.clearance) + 100) << " (type default_smd))\n      (clearance " << um(static_cast<double>(board.rules.clearance) + 100)
        << " (type smd_smd))\n    )\n  )\n";

    // Every part stands at the origin, unturned, and its pads are given where they are on the board:
    // sides, rotations and pads turned in their footprints need no explaining to the other program.
    std::map<std::string, int> stacks;  // the shape of a pad on its layers -> number of the padstack
    std::vector<std::string> stackTexts;
    std::ostringstream images, places, wiring;
    std::map<int, std::vector<std::string>> pinsOfNet;
    std::set<std::string> references;
    const std::vector<CopperItem> copper = collectCopper(board);
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        std::ostringstream image;
        std::map<std::string, int> used;
        bool any = false;
        // A reference used twice (the copies on a panel) gets a number after it.
        std::string reference = footprint.reference.empty() ? "PART" : footprint.reference;
        for (int n = 2; !references.insert(reference).second; ++n) reference = footprint.reference + "_" + std::to_string(n);
        for (const CopperItem& item : copper) {
            if (item.kind != CopperItem::Kind::Pad || item.index != static_cast<int>(f)) continue;
            const Pad& pad = footprint.pads[static_cast<std::size_t>(item.padIndex)];
            const Point at = padPosition(footprint, pad);
            // The shape around the place of the pad.
            std::ostringstream shape;
            const auto onLayers = [&](const std::string& body) {
                std::string all;
                for (int l = 0; l < layers; ++l) {
                    if (item.layer >= 0 && item.layer != l) continue;
                    std::string one = body;
                    one.replace(one.find("@L"), 2, layer(l));
                    all += "      (shape " + one + ")\n";
                }
                return all;
            };
            std::string body;
            const double ox = static_cast<double>(at.x), oy = static_cast<double>(at.y);
            if (item.shape.kind == Shape::Kind::Capsule && item.shape.a.x == item.shape.b.x && item.shape.a.y == item.shape.b.y) {
                body = "(circle @L " + um(2 * item.shape.r) + " " + um(item.shape.a.x - ox) + " " + um(item.shape.a.y - oy) + ")";
            } else if (item.shape.kind == Shape::Kind::Capsule) {
                body = "(path @L " + um(2 * item.shape.r) + " " + um(item.shape.a.x - ox) + " " + um(item.shape.a.y - oy) + " " + um(item.shape.b.x - ox) + " " +
                       um(item.shape.b.y - oy) + ")";
            } else if (item.shape.kind == Shape::Kind::Rect) {
                body = "(rect @L " + um(item.shape.a.x - ox) + " " + um(item.shape.a.y - oy) + " " + um(item.shape.b.x - ox) + " " + um(item.shape.b.y - oy) + ")";
            } else {
                body = "(polygon @L 0";
                for (const Vec2& p : item.shape.points) body += " " + um(p.x - ox) + " " + um(p.y - oy);
                body += ")";
            }
            const std::string text = onLayers(body);
            auto known = stacks.find(text);
            if (known == stacks.end()) {
                known = stacks.emplace(text, static_cast<int>(stackTexts.size())).first;
                stackTexts.push_back(text);
            }
            // Pads of one name (two pads "1", pads without a name) are told apart.
            std::string pin = pad.name.empty() ? "~" : pad.name;
            const int again = used[pin]++;
            if (again > 0 || pad.name.empty()) pin += "@" + std::to_string(again + 1);
            image << "      (pin " << quoted("Pad_" + std::to_string(known->second)) << ' ' << quoted(pin) << ' ' << um(ox) << ' ' << um(oy) << ")\n";
            if (pad.net > 0 && !poured.count(pad.net)) pinsOfNet[pad.net].push_back(quoted(reference) + "-" + quoted(pin));
            any = true;
        }
        if (!any) continue;
        images << "    (image " << quoted(reference) << "\n" << image.str() << "    )\n";
        places << "    (component " << quoted(reference) << "\n      (place " << quoted(reference) << " 0 0 front 0)\n    )\n";
    }
    out << "  (placement\n" << places.str() << "  )\n  (library\n" << images.str();
    for (std::size_t i = 0; i < stackTexts.size(); ++i) {
        out << "    (padstack " << quoted("Pad_" + std::to_string(i)) << "\n" << stackTexts[i] << "      (attach off)\n    )\n";
    }
    for (const auto& [diameter, drill] : vias) {
        out << "    (padstack " << quoted(viaName(diameter, drill)) << "\n";
        for (int l = 0; l < layers; ++l) out << "      (shape (circle " << layer(l) << ' ' << um(static_cast<double>(diameter)) << "))\n";
        out << "      (attach off)\n    )\n";
    }
    // Blind and buried vias that stand on the board: a padstack with copper on their layers only. They are
    // not among the vias of the structure, so the router keeps them and makes none of its own.
    const auto partialName = [&](const Via& via) {
        return viaName(via.diameter, via.drill) + "_" + std::to_string(viaFirstLayer(board, via) + 1) + "-" + std::to_string(viaLastLayer(board, via) + 1);
    };
    {
        std::set<std::string> written;
        for (const Via& via : board.vias) {
            if (viaIsThrough(board, via) || via.net <= 0 || poured.count(via.net) || !written.insert(partialName(via)).second) continue;
            out << "    (padstack " << quoted(partialName(via)) << "\n";
            for (int l = viaFirstLayer(board, via); l <= viaLastLayer(board, via); ++l) {
                out << "      (shape (circle " << layer(l) << ' ' << um(static_cast<double>(via.diameter)) << "))\n";
            }
            out << "      (attach off)\n    )\n";
        }
    }
    out << "  )\n  (network\n";
    // Nets of one width, clearance and via make a class.
    std::map<std::tuple<Coord, Coord, Coord, Coord>, std::vector<int>> classes;
    for (std::size_t net = 1; net < board.nets.size(); ++net) {
        const int n = static_cast<int>(net);
        if (poured.count(n)) continue;
        const auto pins = pinsOfNet.find(n);
        out << "    (net " << quoted(board.nets[net].name) << "\n      (pins";
        if (pins != pinsOfNet.end()) {
            for (const std::string& pin : pins->second) out << ' ' << pin;
        }
        out << ")\n    )\n";
        classes[{board.trackWidthOf(n), board.clearanceOf(n), board.viaDiameterOf(n), board.viaDrillOf(n)}].push_back(n);
    }
    int number = 0;
    for (const auto& [key, nets] : classes) {
        const auto& [width, clearance, diameter, drill] = key;
        out << "    (class " << quoted(number == 0 ? "default" : "class" + std::to_string(number));
        for (int net : nets) out << ' ' << quoted(board.nets[static_cast<std::size_t>(net)].name);
        out << "\n      (circuit\n        (use_via " << quoted(viaName(diameter, drill)) << ")\n      )\n      (rule\n        (width " << um(static_cast<double>(width))
            << ")\n        (clearance " << um(static_cast<double>(clearance) + 100) << ")\n      )\n    )\n";
        ++number;
    }
    out << "  )\n  (wiring\n";
    for (const Track& track : board.tracks) {
        if (track.net <= 0 || poured.count(track.net)) continue;
        // An arc as the row of its points: one path.
        out << "    (wire (path " << layer(track.layer) << ' ' << um(static_cast<double>(track.width));
        for (const Point p : trackPoints(track)) out << ' ' << um(static_cast<double>(p.x)) << ' ' << um(static_cast<double>(p.y));
        out << ") (net " << quoted(board.nets[static_cast<std::size_t>(track.net)].name) << ") (type protect))\n";
    }
    for (const Via& via : board.vias) {
        if (via.net <= 0 || poured.count(via.net)) continue;
        out << "    (via " << quoted(viaIsThrough(board, via) ? viaName(board.viaDiameterOf(via.net), board.viaDrillOf(via.net)) : partialName(via)) << ' ' << um(static_cast<double>(via.position.x)) << ' '
            << um(static_cast<double>(via.position.y)) << " (net " << quoted(board.nets[static_cast<std::size_t>(via.net)].name) << ") (type protect))\n";
    }
    out << "  )\n)\n";
    return out.str();
}

static SessionReport readSession(Board& board, const std::string& session) {
    const Item file = parse(session);
    const Item* root = file.child("session");
    const Item* routes = root ? root->child("routes") : nullptr;
    const Item* network = routes ? routes->child("network_out") : nullptr;
    if (!network) throw std::runtime_error("This is no Specctra session with routed nets (network_out is missing)");
    // (resolution um 10): the numbers are tenths of a micrometre.
    double perUnit = 1000.0;
    if (const Item* resolution = routes->child("resolution")) {
        const std::string& unit = resolution->value(0);
        const double base = unit == "mm" ? 1e6 : unit == "mil" ? 25400.0 : unit == "inch" ? 25.4e6 : unit == "cm" ? 1e7 : 1000.0;
        const double steps = checkedNumber(resolution->value(1));
        perUnit = base / (steps > 0 ? steps : 1);
    }
    const auto length = [&](const std::string& text) { return checkedCoord(checkedNumber(text) * perUnit); };
    SessionReport report;
    for (const Item& net : network->items) {
        if (net.head() != "net") continue;
        const int index = board.findNet(net.value(0));
        if (index <= 0) {
            report.unknownNets.push_back(net.value(0));
            continue;
        }
        for (const Item& item : net.items) {
            if (item.head() == "wire") {
                const Item* path = item.child("path");
                if (!path) continue;
                const int layer = board.findLayer(path->value(0));
                if (layer < 0) continue;
                const Coord width = length(path->value(1));
                std::vector<Point> points;
                for (std::size_t n = 2; n + 2 < path->items.size(); n += 2) points.push_back({length(path->value(n)), length(path->value(n + 1))});
                // A piece lying on a track already there (one sent as protected, an arc sent as its chords) is not
                // laid a second time.
                const auto already = [&](Point from, Point to) {
                    const Point middle{(from.x + to.x) / 2, (from.y + to.y) / 2};
                    for (const Track& track : board.tracks) {
                        if (track.net != index || track.layer != layer) continue;
                        if (trackDistance(toVec(from), track) <= 2000 && trackDistance(toVec(to), track) <= 2000 && trackDistance(toVec(middle), track) <= 2000) return true;
                    }
                    return false;
                };
                for (std::size_t n = 0; n + 1 < points.size(); ++n) {
                    if (points[n] == points[n + 1] || already(points[n], points[n + 1])) continue;
                    board.tracks.push_back({index, layer, points[n], points[n + 1], width > 0 ? width : board.trackWidthOf(index)});
                    ++report.tracks;
                }
            } else if (item.head() == "via") {
                const Point at{length(item.value(1)), length(item.value(2))};
                const bool there = std::any_of(board.vias.begin(), board.vias.end(), [&](const Via& via) { return via.position == at; });
                if (!there) {
                    const auto [diameter, drill] = board.viaSizeAt(index, at);
                    board.vias.push_back({index, at, diameter, drill});
                    ++report.vias;
                }
            }
        }
    }
    return report;
}

SessionReport applySpecctraSession(Board& board, const std::string& session) {
    // On a copy: a session that turns out damaged half way through leaves the board as it was.
    Board made = board;
    const SessionReport report = readSession(made, session);
    checkBoard(made);
    board = std::move(made);
    return report;
}

}  // namespace ctrlboard::io
