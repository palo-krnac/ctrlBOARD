#include "ctrlboard/io/Fabrication.h"

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Zones.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

// How much larger than the pad the opening in the solder mask is, on each side.
// Width of the line that draws the board outline.
constexpr Coord kOutlineWidth = 100'000;  // 0.1 mm

std::string mm(Coord value) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.6f", toMm(value));
    return buffer;
}

// One Gerber layer. Coordinates are written in the 4.6 format, which is
// exactly the nanometres the board is stored in.
class Gerber {
public:
    Gerber(const std::string& function, bool negative) {
        m_head << "%TF.GenerationSoftware,ctrlBOARD,ctrlBOARD," << CTRLBOARD_VERSION << "*%\n"
               << "%TF.FileFunction," << function << "*%\n"
               << "%TF.FilePolarity," << (negative ? "Negative" : "Positive") << "*%\n"
               << "%FSLAX46Y46*%\n"
               << "%MOMM*%\n"
               << "%LPD*%\n"
               << "G01*\n"
               << "G75*\n";  // arcs are given with the way to their centre and may span more than a quarter
    }

    void line(Point a, Point b, Coord width) {
        select("C," + mm(width));
        m_body << xy(a) << "D02*\n" << xy(b) << "D01*\n";
    }

    // An arc from a to b around a centre: one circular stroke, not a row of short lines.
    void arc(Point a, Point b, Point centre, bool clockwise, Coord width) {
        select("C," + mm(width));
        m_body << xy(a) << "D02*\n" << (clockwise ? "G02*\n" : "G03*\n") << xy(b) << "I" << (centre.x - a.x) << "J" << (centre.y - a.y) << "D01*\n"
               << "G01*\n";
    }

    void circle(Point centre, Coord diameter) {
        select("C," + mm(diameter));
        m_body << xy(centre) << "D03*\n";
    }

    void rect(Point centre, Coord width, Coord height) {
        select("R," + mm(width) + "X" + mm(height));
        m_body << xy(centre) << "D03*\n";
    }

    // A filled polygon.
    void region(const std::vector<Point>& corners) {
        m_body << "G36*\n" << xy(corners.back()) << "D02*\n";
        for (Point p : corners) {
            m_body << xy(p) << "D01*\n";
        }
        m_body << "G37*\n";
    }

    // The copper of a pad, grown by `grow` on every side.
    void pad(const Footprint& footprint, const Pad& pad, Coord grow) {
        const Point centre = padPosition(footprint, pad);
        const Coord w = pad.width + 2 * grow;
        const Coord h = pad.height + 2 * grow;
        if (w <= 0 || h <= 0) return;  // shrunk away: the pad has no opening of its own
        const double angle = padRotation(footprint, pad);
        const double radians = angle * 3.14159265358979323846 / 180.0;

        if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) {
            region(padCorners(footprint, pad, grow));
            return;
        }
        if (pad.shape == PadShape::Circle || (pad.shape == PadShape::Oval && w == h)) {
            circle(centre, std::min(w, h));
            return;
        }
        if (pad.shape == PadShape::Oval) {
            // A stadium is a stroke with a round aperture, exact at any angle.
            const double half = static_cast<double>(std::max(w, h) - std::min(w, h)) / 2;
            const double direction = radians + (w >= h ? 0.0 : 3.14159265358979323846 / 2);
            const Point d = {toCoord(std::cos(direction) * half),
                             toCoord(std::sin(direction) * half)};
            line({centre.x - d.x, centre.y - d.y}, {centre.x + d.x, centre.y + d.y}, std::min(w, h));
            return;
        }
        const double quarter = std::fmod(angle, 180.0);
        const bool level = std::abs(quarter) < 1e-6, upright = std::abs(quarter - 90.0) < 1e-6;
        // Round corners: the radius of the pad itself, grown with the pad.
        const Coord corner = pad.shape == PadShape::RoundRect
                                 ? toCoord(std::clamp(pad.cornerRatio, 0.0, 0.5) * static_cast<double>(std::min(pad.width, pad.height))) + grow
                                 : 0;
        if ((level || upright) && corner > 0 && 2 * corner < std::min(w, h)) {
            // Two rectangles that cross and a circle in each corner.
            const Coord across = level ? w : h, along = level ? h : w;
            rect(centre, across, along - 2 * corner);
            rect(centre, across - 2 * corner, along);
            for (const auto& [sx, sy] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{1, 1}, std::pair{-1, 1}}) {
                circle({centre.x + sx * (across / 2 - corner), centre.y + sy * (along / 2 - corner)}, 2 * corner);
            }
        } else if ((level || upright) && corner > 0) {
            // Corners as large as half the short side: a stadium.
            const Coord across = level ? w : h, along = level ? h : w;
            const Coord half = (std::max(across, along) - std::min(across, along)) / 2;
            const Point d = across >= along ? Point{half, 0} : Point{0, half};
            line({centre.x - d.x, centre.y - d.y}, {centre.x + d.x, centre.y + d.y}, std::min(across, along));
        } else if (level) {
            rect(centre, w, h);
        } else if (upright) {
            rect(centre, h, w);
        } else {
            const auto turned = [&](double x, double y) {
                return Point{centre.x + toCoord(x * std::cos(radians) - y * std::sin(radians)), centre.y + toCoord(x * std::sin(radians) + y * std::cos(radians))};
            };
            const auto box = [&](double across, double along) {
                region({turned(-across / 2, -along / 2), turned(across / 2, -along / 2), turned(across / 2, along / 2), turned(-across / 2, along / 2)});
            };
            const double wide = static_cast<double>(w), high = static_cast<double>(h), radius = std::min(static_cast<double>(corner), std::min(wide, high) / 2);
            if (radius <= 0) {
                box(wide, high);
                return;
            }
            // The same as straight: two rectangles that cross, those that are left of them, and a circle in each corner.
            if (high - 2 * radius > 1) box(wide, high - 2 * radius);
            if (wide - 2 * radius > 1) box(wide - 2 * radius, high);
            for (const auto& [sx, sy] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{1, 1}, std::pair{-1, 1}}) {
                circle(turned(sx * (wide / 2 - radius), sy * (high / 2 - radius)), 2 * toCoord(radius));
            }
        }
    }

    std::string text() const {
        std::ostringstream out;
        out << m_head.str();
        for (const auto& [code, definition] : m_definitions) {
            out << "%ADD" << code << definition << "*%\n";
        }
        out << m_body.str() << "M02*\n";
        return out.str();
    }

private:
    static std::string xy(Point p) { return "X" + std::to_string(p.x) + "Y" + std::to_string(p.y); }

    void select(const std::string& definition) {
        auto it = m_apertures.find(definition);
        if (it == m_apertures.end()) {
            const int code = 10 + static_cast<int>(m_apertures.size());
            it = m_apertures.emplace(definition, code).first;
            m_definitions[code] = definition;
        }
        if (it->second != m_current) {
            m_current = it->second;
            m_body << "D" << m_current << "*\n";
        }
    }

    std::ostringstream m_head;
    std::ostringstream m_body;
    std::map<std::string, int> m_apertures;
    std::map<int, std::string> m_definitions;
    int m_current = 0;
};

struct Hole {
    Point at;
    Coord diameter;
    std::optional<Point> to;  // a slot: milled from `at` to `to` with a bit of `diameter` (G85)
};

// `first`..`last` are the copper layers the holes go through, counted from 1; `copperLayers` the board has.
std::string excellon(std::vector<Hole> holes, bool plated, int first, int last, int copperLayers) {
    std::sort(holes.begin(), holes.end(), [](const Hole& a, const Hole& b) {
        const Point ae = a.to.value_or(a.at), be = b.to.value_or(b.at);
        return std::tie(a.diameter, a.at.x, a.at.y, ae.x, ae.y) < std::tie(b.diameter, b.at.x, b.at.y, be.x, be.y);
    });
    std::map<Coord, int> tools;
    for (const Hole& hole : holes) {
        tools.try_emplace(hole.diameter, static_cast<int>(tools.size()) + 1);
    }
    std::ostringstream out;
    out << "M48\n"
        << "; DRILL file {ctrlBOARD " << CTRLBOARD_VERSION << "}\n"
        << "; FORMAT={-:-/ absolute / metric / decimal}\n"
        << "; #@! TF.GenerationSoftware,ctrlBOARD,ctrlBOARD," << CTRLBOARD_VERSION << "\n"
        << "; #@! TF.FileFunction," << (plated ? "Plated" : "NonPlated") << "," << first << "," << last << ","
        << (!plated ? "NPTH" : first == 1 && last == copperLayers ? "PTH" : first == 1 || last == copperLayers ? "Blind" : "Buried") << "\n"
        << "FMAT,2\n"
        << "METRIC\n"
        << ";TYPE=" << (plated ? "PLATED" : "NON_PLATED") << "\n";
    for (const auto& [diameter, tool] : tools) {
        char buffer[48];
        std::snprintf(buffer, sizeof buffer, "T%dC%.3f\n", tool, toMm(diameter));
        out << buffer;
    }
    out << "%\nG90\nG05\n";
    int current = 0;
    for (const Hole& hole : holes) {
        const int tool = tools[hole.diameter];
        if (tool != current) {
            current = tool;
            out << "T" << tool << "\n";
        }
        char buffer[96];
        if (hole.to) {
            // A slot as KiCad writes it: start, G85, end; the bit runs between them.
            std::snprintf(buffer, sizeof buffer, "X%.4fY%.4fG85X%.4fY%.4f\n", toMm(hole.at.x), toMm(hole.at.y), toMm(hole.to->x), toMm(hole.to->y));
        } else {
            std::snprintf(buffer, sizeof buffer, "X%.4fY%.4f\n", toMm(hole.at.x), toMm(hole.at.y));
        }
        out << buffer;
    }
    out << "M30\n";
    return out.str();
}

std::string fileLayer(std::string layer) {
    std::replace(layer.begin(), layer.end(), '.', '_');
    return layer;
}

}  // namespace

std::map<std::string, std::string> fabricationFiles(const Board& board, const std::string& name) {
    std::map<std::string, std::string> files;
    const int last = board.copperLayers - 1;

    for (int layer = 0; layer <= last; ++layer) {
        const std::string position = layer == 0 ? "Top" : layer == last ? "Bot" : "Inr";
        Gerber gerber("Copper,L" + std::to_string(layer + 1) + "," + position, false);
        for (const Footprint& footprint : board.footprints) {
            for (const Pad& pad : footprint.pads) {
                const int padOn = padLayer(board, footprint, pad);
                if (pad.type != PadType::Mechanical && (padOn < 0 || padOn == layer)) {
                    gerber.pad(footprint, pad, 0);
                }
            }
        }
        for (const Track& track : board.tracks) {
            if (track.layer != layer) continue;
            TrackArc arc;
            if (trackArc(track, arc)) {
                // One circular stroke (G02/G03) around its centre.
                gerber.arc(track.a, track.b, {toCoord(arc.centreX), toCoord(arc.centreY)}, arc.sweep < 0, track.width);
            } else {
                gerber.line(track.a, track.b, track.width);
            }
        }
        for (const Via& via : board.vias) {
            if (viaOnLayer(board, via, layer)) gerber.circle(via.position, via.diameter);
        }
        for (const Zone& zone : board.zones) {
            if (zone.layer != layer) continue;
            // As filled regions where the outlines of the copper are known, else as its strokes.
            const std::vector<std::vector<Point>> surfaces = zoneSurfaces(zone);
            for (const auto& surface : surfaces) {
                if (surface.size() >= 3) gerber.region(surface);
            }
            if (surfaces.empty()) {
                for (const auto& [from, to] : zone.fill) gerber.line(from, to, zone.minWidth);
            }
        }
        files[name + "-" + fileLayer(board.layerName(layer)) + ".gbr"] = gerber.text();
    }

    // Mask and paste, front and back. Vias stay covered by the mask unless the rules open them.
    for (const bool front : {true, false}) {
        const char* side = front ? "Top" : "Bot";
        Gerber mask(std::string("Soldermask,") + side, true);
        Gerber paste(std::string("Paste,") + side, false);
        for (const Footprint& footprint : board.footprints) {
            for (const Pad& pad : footprint.pads) {
                const bool surfaceMount = pad.type == PadType::Smd;
                const bool onThisSide = surfaceMount ? ((footprint.side == Side::Front) != pad.opposite) == front : true;
                if (!onThisSide) {
                    continue;
                }
                mask.pad(footprint, pad, board.maskExpansionOf(footprint, pad));
                if (board.hasPaste(footprint, pad)) {
                    paste.pad(footprint, pad, -board.pasteShrinkOf(footprint, pad));
                }
            }
        }
        // Openings in the mask and the stencil that the footprint draws itself (solder-mask-defined pads,
        // a stencil split into windows).
        for (const PlacedGraphic& placed : placedGraphics(board)) {
            const FootprintGraphic& g = *placed.graphic;
            if ((g.layer != DrawLayer::Mask && g.layer != DrawLayer::Paste) || placed.back == front) continue;
            Gerber& into = g.layer == DrawLayer::Mask ? mask : paste;
            if (g.kind == FootprintGraphic::Kind::Polygon && placed.points.size() >= 3) {
                if (g.filled || g.width <= 0) {
                    into.region(placed.points);
                    // The stroke around a filled polygon widens it, as in KiCad.
                    if (g.width > 0) {
                        for (std::size_t i = 0; i < placed.points.size(); ++i) into.line(placed.points[i], placed.points[(i + 1) % placed.points.size()], g.width);
                    }
                } else {
                    for (std::size_t i = 0; i < placed.points.size(); ++i) into.line(placed.points[i], placed.points[(i + 1) % placed.points.size()], g.width);
                }
            } else if (g.kind == FootprintGraphic::Kind::Circle && !placed.points.empty()) {
                into.circle(placed.points[0], 2 * g.radius + (g.filled ? 0 : g.width));
            } else if ((g.kind == FootprintGraphic::Kind::Line || g.kind == FootprintGraphic::Kind::Arc) && placed.points.size() >= 2) {
                for (std::size_t i = 1; i < placed.points.size(); ++i) into.line(placed.points[i - 1], placed.points[i], std::max<Coord>(g.width, 1000));
            }
        }
        if (!board.rules.viasCovered) {
            for (const Via& via : board.vias) {
                // A blind or buried via is open only on the face it reaches.
                if (viaOnLayer(board, via, front ? 0 : board.copperLayers - 1)) mask.circle(via.position, via.diameter + 2 * board.rules.maskExpansion);
            }
        }
        files[name + (front ? "-F_Mask.gbr" : "-B_Mask.gbr")] = mask.text();
        files[name + (front ? "-F_Paste.gbr" : "-B_Paste.gbr")] = paste.text();
    }

    // Silkscreen, front and back: lines, circles, polygons and texts of the footprints.
    // Texts are drawn with strokes of a pen (StrokeFont.h).
    const std::vector<PlacedGraphic> drawings = placedGraphics(board);
    for (const bool front : {true, false}) {
        Gerber silk(front ? "Legend,Top" : "Legend,Bot", false);
        bool any = false;
        for (const PlacedGraphic& placed : drawings) {
            const FootprintGraphic& g = *placed.graphic;
            if (g.layer != DrawLayer::Silkscreen || placed.back == front) continue;
            const Coord width = std::max<Coord>(g.width, 100'000);
            if (g.kind == FootprintGraphic::Kind::Line) {
                silk.line(placed.points[0], placed.points[1], width);
                any = true;
            } else if (g.kind == FootprintGraphic::Kind::Arc) {
                Point centre;
                Coord radius = 0;
                bool clockwise = false;
                if (arcOfPath(placed.points, centre, radius, clockwise)) {
                    silk.arc(placed.points.front(), placed.points.back(), centre, clockwise, width);
                } else {
                    for (std::size_t i = 1; i < placed.points.size(); ++i) silk.line(placed.points[i - 1], placed.points[i], width);
                }
                any = true;
            } else if (g.kind == FootprintGraphic::Kind::Circle) {
                if (g.filled) {
                    silk.circle(placed.points[0], 2 * g.radius);
                } else {
                    Point previous = {placed.points[0].x + g.radius, placed.points[0].y};
                    for (int i = 1; i <= 32; ++i) {
                        const double a = 2 * 3.14159265358979323846 * i / 32;
                        const Point next = {placed.points[0].x + toCoord(g.radius * std::cos(a)),
                                            placed.points[0].y + toCoord(g.radius * std::sin(a))};
                        silk.line(previous, next, width);
                        previous = next;
                    }
                }
                any = true;
            } else if (g.kind == FootprintGraphic::Kind::Polygon) {
                if (g.filled) {
                    silk.region(placed.points);
                } else {
                    for (std::size_t i = 0; i < placed.points.size(); ++i) {
                        silk.line(placed.points[i], placed.points[(i + 1) % placed.points.size()], width);
                    }
                }
                any = true;
            } else if (g.kind == FootprintGraphic::Kind::Text) {
                for (const auto& [from, to] : placedTextStrokes(placed)) {
                    silk.line(from, to, textPenWidth(g));
                    any = true;
                }
            }
        }
        if (any) files[name + (front ? "-F_SilkS.gbr" : "-B_SilkS.gbr")] = silk.text();
    }

    Gerber outline("Profile,NP", false);
    for (std::size_t i = 0; i < board.outline.size() && board.outline.size() >= 3; ++i) {
        outline.line(board.outline[i], board.outline[(i + 1) % board.outline.size()], kOutlineWidth);
    }
    for (const std::vector<Point>& cutout : board.cutouts) {
        for (std::size_t i = 0; i < cutout.size() && cutout.size() >= 3; ++i) {
            outline.line(cutout[i], cutout[(i + 1) % cutout.size()], kOutlineWidth);
        }
    }
    files[name + "-Edge_Cuts.gbr"] = outline.text();

    std::vector<Hole> plated;
    std::vector<Hole> nonPlated;
    // Blind and buried vias are drilled apart from the holes through the board: a file for each pair of layers.
    std::map<std::pair<int, int>, std::vector<Hole>> partial;
    for (const Via& via : board.vias) {
        if (viaIsThrough(board, via)) {
            plated.push_back({via.position, via.drill});
        } else {
            partial[{viaFirstLayer(board, via), viaLastLayer(board, via)}].push_back({via.position, via.drill});
        }
    }
    for (const auto& [span, holes] : partial) {
        files[name + "-PTH-" + fileLayer(board.layerName(span.first)) + "-" + fileLayer(board.layerName(span.second)) + ".drl"] =
            excellon(holes, true, span.first + 1, span.second + 1, board.copperLayers);
    }
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.drill <= 0) {
                continue;
            }
            const PadHole hole = padHole(footprint, pad);
            Hole drilled{hole.a, hole.width, std::nullopt};
            if (hole.slot()) drilled.to = hole.b;
            (pad.type == PadType::Mechanical ? nonPlated : plated).push_back(drilled);
        }
    }
    files[name + "-PTH.drl"] = excellon(plated, true, 1, board.copperLayers, board.copperLayers);
    files[name + "-NPTH.drl"] = excellon(nonPlated, false, 1, board.copperLayers, board.copperLayers);
    // What the board house must know of the vias beyond the drill files: vias in pads are filled and capped
    // (or the solder runs down them), micro vias are drilled by laser.
    {
        std::map<Coord, int> inPads;                          // by drill
        std::map<std::pair<int, int>, std::map<Coord, int>> micro;   // by layers, then by drill
        const std::vector<CopperItem> copper = collectCopper(board);
        for (const Via& via : board.vias) {
            if (viaIsMicro(board, via)) ++micro[{viaFirstLayer(board, via), viaLastLayer(board, via)}][via.drill];
            const bool inPad = std::any_of(copper.begin(), copper.end(), [&](const CopperItem& item) {
                return item.kind == CopperItem::Kind::Pad && item.layer >= 0 && item.net == via.net && viaOnLayer(board, via, item.layer) &&
                       distance(toVec(via.position), item.shape) <= 0;
            });
            if (inPad) ++inPads[via.drill];
        }
        if (!inPads.empty() || !micro.empty()) {
            const auto mm = [](Coord value) {
                char buffer[32];
                std::snprintf(buffer, sizeof buffer, "%.3f", toMm(value));
                return std::string(buffer);
            };
            std::ostringstream text;
            text << "Notes on the vias of " << name << " for the board house\n\n";
            if (!inPads.empty()) {
                int all = 0;
                for (const auto& [drill, count] : inPads) all += count;
                text << "Vias in pads: " << all << ". Fill them and cap them flat (IPC-4761 type VII), so that no solder runs down.\n";
                for (const auto& [drill, count] : inPads) text << "  " << count << " x drill " << mm(drill) << " mm\n";
                text << "\n";
            }
            for (const auto& [span, drills] : micro) {
                int all = 0;
                for (const auto& [drill, count] : drills) all += count;
                text << "Micro vias from " << board.layerName(span.first) << " to " << board.layerName(span.second) << ": " << all
                     << ", laser drilled (drill file " << name << "-PTH-" << fileLayer(board.layerName(span.first)) << "-" << fileLayer(board.layerName(span.second)) << ".drl).\n";
                for (const auto& [drill, count] : drills) text << "  " << count << " x drill " << mm(drill) << " mm\n";
            }
            files[name + "-via-notes.txt"] = text.str();
        }
    }
    if (!board.stackup.empty() && stackupProblem(board.stackup, board.copperLayers).empty()) {
        // The build the board was designed for, for the board house to read. Only one the designer
        // set: the usual build is an assumption of the program, not something to ask of the maker.
        const auto number = [](double value) {
            char buffer[32];
            std::snprintf(buffer, sizeof buffer, "%.6g", value);
            return std::string(buffer);
        };
        std::ostringstream text;
        text << "Layer build of " << name << ", from the front to the back\n";
        text << "Thickness of the board: " << number(toMm(board.thickness)) << " mm\n\n";
        for (const Board::StackLayer& layer : board.stackup) {
            text << (layer.copper ? "copper      " : "dielectric  ") << number(toMm(layer.thickness)) << " mm";
            if (!layer.copper) text << "  er " << number(layer.epsilon);
            if (!layer.name.empty()) text << "  " << layer.name;
            text << "\n";
        }
        files[name + "-stackup.txt"] = text.str();
    }
    return files;
}

}  // namespace ctrlboard::io
