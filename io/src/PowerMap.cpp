#include "ctrlboard/io/PowerMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::io {

using namespace core;

std::uint32_t powerColour(double share) {
    static const std::array<std::array<double, 3>, 6> stops = {{{48, 74, 190}, {36, 146, 222}, {42, 190, 140}, {190, 214, 60}, {250, 160, 40}, {222, 40, 36}}};
    share = share == share ? std::clamp(share, 0.0, 1.0) : 0.0;
    const double at = share * static_cast<double>(stops.size() - 1);
    const std::size_t k = std::min(static_cast<std::size_t>(at), stops.size() - 2);
    std::uint32_t colour = 0xff;
    for (int c = 0; c < 3; ++c) {
        const std::size_t i = static_cast<std::size_t>(c);
        colour = colour << 8 | static_cast<std::uint32_t>(std::lround(stops[k][i] + (stops[k + 1][i] - stops[k][i]) * (at - static_cast<double>(k))));
    }
    return colour;
}

PowerMap powerMap(const Board& board, const PowerReport& report, PowerView view, const std::string& net, int layer) {
    PowerMap map;
    map.view = view;
    if (view == PowerView::Temperature) {
        const BoardHeat& heat = report.heat;
        if (heat.celsius.empty()) return map;
        layer = std::clamp(layer, 0, heat.layers - 1);
        map.low = board.cooling.ambient, map.high = std::max(heat.hottest, map.low + 1);
        PowerMap::Grid grid;
        grid.layer = layer, grid.corner = heat.corner, grid.cell = heat.cell, grid.columns = heat.columns, grid.rows = heat.rows;
        grid.colours.reserve(static_cast<std::size_t>(heat.columns) * static_cast<std::size_t>(heat.rows));
        for (int r = 0; r < heat.rows; ++r) {
            for (int c = 0; c < heat.columns; ++c) {
                const double t = heat.at(c, r, layer);
                grid.colours.push_back(t == t ? powerColour((t - map.low) / (map.high - map.low)) : 0);
                grid.values.push_back(static_cast<float>(t));
            }
        }
        map.grids.push_back(std::move(grid));
        return map;
    }
    const bool density = view == PowerView::Density;
    const auto lost = [](const NetFlow& flow, double volts) { return std::abs(flow.nominal - volts) * 1000; };
    double high = 0;
    std::vector<float> all;
    for (const NetFlow& flow : report.flows) {
        if (!net.empty() && flow.net != net) continue;
        for (const NetFlow::Piece& piece : flow.pieces) high = std::max(high, density ? piece.density : std::max(lost(flow, piece.fromVolts), lost(flow, piece.toVolts)));
        for (const NetFlow::Sheet& sheet : flow.sheets) {
            if (density) {
                for (float v : sheet.density) if (v == v) all.push_back(v);
            } else {
                for (float v : sheet.volts) if (v == v) high = std::max(high, lost(flow, v));
            }
        }
    }
    if (!all.empty()) {
        // The very corners of pads would take the whole scale: one square in a thousand may be above it.
        const std::size_t k = all.size() - 1 - all.size() / 1000;
        std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(k), all.end());
        high = std::max(high, static_cast<double>(all[k]));
    }
    map.high = high > 0 ? high : 1;
    const auto colour = [&](double value) { return powerColour(value / map.high); };
    for (const NetFlow& flow : report.flows) {
        if (!net.empty() && flow.net != net) continue;
        for (const NetFlow::Sheet& sheet : flow.sheets) {
            PowerMap::Grid grid;
            grid.layer = sheet.layer, grid.corner = sheet.corner, grid.cell = sheet.cell, grid.columns = sheet.columns, grid.rows = sheet.rows;
            grid.colours.reserve(sheet.volts.size());
            for (std::size_t i = 0; i < sheet.volts.size(); ++i) {
                const bool there = sheet.volts[i] == sheet.volts[i];
                const double value = there ? density ? static_cast<double>(sheet.density[i]) : lost(flow, sheet.volts[i]) : 0;
                grid.colours.push_back(there ? colour(value) : 0);
                grid.values.push_back(static_cast<float>(value));
            }
            map.grids.push_back(std::move(grid));
        }
        for (const NetFlow::Piece& piece : flow.pieces) {
            const Track& track = board.tracks[static_cast<std::size_t>(piece.track)];
            if (density || piece.points.size() > 2) {
                const double value = density ? piece.density : (lost(flow, piece.fromVolts) + lost(flow, piece.toVolts)) / 2;
                map.strokes.push_back({track.layer, piece.points, track.width, colour(value), static_cast<float>(value)});
                continue;
            }
            // The voltage falls along it: in steps no eye sees.
            const double from = lost(flow, piece.fromVolts), to = lost(flow, piece.toVolts);
            const int steps = std::clamp(static_cast<int>(std::ceil(std::abs(to - from) / map.high * 40)), 1, 40);
            const auto at = [&](int k) { return Point{piece.a.x + (piece.b.x - piece.a.x) * k / steps, piece.a.y + (piece.b.y - piece.a.y) * k / steps}; };
            for (int k = 0; k < steps; ++k) {
                const double value = from + (to - from) * (k + 0.5) / steps;
                map.strokes.push_back({track.layer, {at(k), at(k + 1)}, track.width, colour(value), static_cast<float>(value)});
            }
        }
        for (const NetFlow::Hole& hole : flow.vias) {
            if (!density) break;
            const Via& via = board.vias[static_cast<std::size_t>(hole.via)];
            const double wall = 3.14159265358979323846 * (toMm(via.drill > 0 ? via.drill : board.viaDrillOf(via.net)) + 0.02) * 0.02;
            map.dots.push_back({via.position, via.diameter > 0 ? via.diameter : board.viaDiameterOf(via.net), colour(hole.amperes / wall), static_cast<float>(hole.amperes / wall)});
        }
    }
    return map;
}

bool powerValueAt(const PowerMap& map, Point place, int layer, double& value) {
    for (const PowerMap::Dot& dot : map.dots) {
        if (std::hypot(static_cast<double>(dot.at.x - place.x), static_cast<double>(dot.at.y - place.y)) <= static_cast<double>(dot.diameter) / 2) {
            value = dot.value;
            return true;
        }
    }
    for (const PowerMap::Stroke& stroke : map.strokes) {
        if (stroke.layer != layer) continue;
        for (std::size_t i = 1; i < stroke.points.size(); ++i) {
            if (pointSegmentDistance(toVec(place), toVec(stroke.points[i - 1]), toVec(stroke.points[i])) <= static_cast<double>(stroke.width) / 2) {
                value = stroke.value;
                return true;
            }
        }
    }
    for (const PowerMap::Grid& grid : map.grids) {
        if (grid.layer != layer) continue;
        const double c = std::floor(static_cast<double>(place.x - grid.corner.x) / grid.cell), r = std::floor(static_cast<double>(place.y - grid.corner.y) / grid.cell);
        if (c < 0 || r < 0 || c >= grid.columns || r >= grid.rows) continue;
        const std::size_t at = static_cast<std::size_t>(r) * static_cast<std::size_t>(grid.columns) + static_cast<std::size_t>(c);
        if (!grid.colours[at]) continue;
        value = grid.values[at];
        return true;
    }
    return false;
}

Frame powerPicture(const Board& board, const PowerMap& map, int width, int layer) {
    Frame frame;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (Point p : board.outline) {
        x0 = std::min(x0, static_cast<double>(p.x)), y0 = std::min(y0, static_cast<double>(p.y));
        x1 = std::max(x1, static_cast<double>(p.x)), y1 = std::max(y1, static_cast<double>(p.y));
    }
    if (x1 <= x0 || y1 <= y0) return frame;
    const int legend = 26;
    frame.width = std::clamp(width, 100, 4000);
    const double scale = (x1 - x0) / (frame.width - 20);   // nm for a point
    const int tall = std::clamp(static_cast<int>((y1 - y0) / scale) + 20, 20, 4000);
    frame.height = tall + legend;
    frame.rgb.assign(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height) * 3, 0x16);
    const auto put = [&](int x, int y, std::uint32_t colour) {
        if (x < 0 || y < 0 || x >= frame.width || y >= frame.height) return;
        const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.width) + static_cast<std::size_t>(x)) * 3;
        frame.rgb[at] = static_cast<unsigned char>(colour >> 16), frame.rgb[at + 1] = static_cast<unsigned char>(colour >> 8), frame.rgb[at + 2] = static_cast<unsigned char>(colour);
    };
    const auto place = [&](int x, int y) { return Vec2{x0 + (x - 10 + 0.5) * scale, y1 - (y - 10 + 0.5) * scale}; };
    for (int y = 0; y < tall; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            const Vec2 at = place(x, y);
            const bool hole = std::any_of(board.cutouts.begin(), board.cutouts.end(), [&](const auto& cutout) { return insidePolygon(at, cutout); });
            if (insidePolygon(at, board.outline) && !hole) put(x, y, 0x2c3440);
        }
    }
    const auto shape = [&](const Shape& s, std::uint32_t colour) {
        const Vec2 low = s.min(), high = s.max();
        for (int y = static_cast<int>((y1 - high.y) / scale) + 9; y <= static_cast<int>((y1 - low.y) / scale) + 11; ++y) {
            for (int x = static_cast<int>((low.x - x0) / scale) + 9; x <= static_cast<int>((high.x - x0) / scale) + 11; ++x) {
                if (distance(place(x, y), s) <= scale / 2) put(x, y, colour);
            }
        }
    };
    for (int l = board.copperLayers - 1; l >= 0; --l) {
        if (layer >= 0 && l != layer) continue;
        for (const PowerMap::Grid& grid : map.grids) {
            if (grid.layer != l) continue;
            for (int y = 0; y < tall; ++y) {
                for (int x = 0; x < frame.width; ++x) {
                    const Vec2 at = place(x, y);
                    const int c = static_cast<int>(std::floor((at.x - static_cast<double>(grid.corner.x)) / grid.cell)), r = static_cast<int>(std::floor((at.y - static_cast<double>(grid.corner.y)) / grid.cell));
                    if (c < 0 || r < 0 || c >= grid.columns || r >= grid.rows) continue;
                    if (const std::uint32_t colour = grid.colours[static_cast<std::size_t>(r) * static_cast<std::size_t>(grid.columns) + static_cast<std::size_t>(c)]) put(x, y, colour);
                }
            }
        }
        for (const PowerMap::Stroke& stroke : map.strokes) {
            if (stroke.layer != l) continue;
            for (std::size_t i = 1; i < stroke.points.size(); ++i) shape(Shape::capsule(toVec(stroke.points[i - 1]), toVec(stroke.points[i]), static_cast<double>(stroke.width) / 2), stroke.colour);
        }
    }
    for (const PowerMap::Dot& dot : map.dots) shape(Shape::circle(toVec(dot.at), static_cast<double>(dot.diameter) / 2), dot.colour);
    // The scale at the bottom, low on the left.
    for (int x = 10; x < frame.width - 10; ++x) for (int y = tall + 4; y < tall + legend - 8; ++y) put(x, y, powerColour((x - 10.0) / (frame.width - 20)));
    return frame;
}

std::string powerCsv(const Board& board, const PowerReport& report) {
    std::ostringstream out;
    const auto cell = [](const std::string& text) {
        if (text.find_first_of(",\"\n") == std::string::npos) return text;
        std::string quoted = "\"";
        for (char c : text) quoted += c == '"' ? std::string("\"\"") : std::string(1, c);
        return quoted + "\"";
    };
    const auto number = [](double value, int decimals) {
        char text[64];
        std::snprintf(text, sizeof text, "%.*f", decimals, value);
        return std::string(text);
    };
    out << "Supply,Voltage (V),Return,Sources,Lost in its copper (W)\n";
    for (std::size_t i = 0; i < board.rails.size() && i < report.flows.size(); ++i) {
        std::string sources;
        for (const std::string& source : board.rails[i].sources) sources += (sources.empty() ? "" : " ") + source;
        out << cell(board.rails[i].net) << ',' << number(board.rails[i].voltage, 3) << ',' << cell(board.rails[i].returnNet) << ',' << cell(sources) << ',' << number(report.flows[i].watts, 4) << '\n';
    }
    out << "\nLoad,Supply,Current (A),Voltage at it (V),Lost there (mV),Lost back (mV)\n";
    for (const PowerReport::Load& load : report.loads) {
        out << cell(load.at) << ',' << cell(load.net) << ',' << number(load.amperes, 3) << ',' << number(load.volts, 4) << ',' << number(load.dropSupply * 1000, 2) << ',' << number(load.dropReturn * 1000, 2) << '\n';
    }
    out << "\nPart,Heat (W),Board under it (C),Junction (C)\n";
    for (const PowerReport::Part& part : report.parts) out << cell(part.reference) << ',' << number(part.watts, 3) << ',' << number(part.board, 1) << ',' << (part.junction > part.board ? number(part.junction, 1) : "") << '\n';
    out << "\nFinding,Net,X (mm),Y (mm)\n";
    for (const PowerFinding& finding : report.findings) out << cell(finding.message) << ',' << cell(finding.net) << ',' << number(toMm(finding.at.x), 3) << ',' << number(toMm(finding.at.y), 3) << '\n';
    return out.str();
}

}  // namespace ctrlboard::io
