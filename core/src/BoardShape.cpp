#include "ctrleda/core/BoardShape.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <set>
#include <sstream>

#include "ctrleda/core/Geometry.h"

namespace ctrleda::core {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kChord = 5'000;   // nm a straight piece may leave the round by

double length(Vec2 v) { return std::hypot(v.x, v.y); }
Point rounded(Vec2 v) { return {toCoord(v.x), toCoord(v.y)}; }

int piecesOfCircle(double radius) {
    if (radius <= kChord) return 16;
    const int pieces = static_cast<int>(std::ceil(kPi / std::acos(1 - kChord / radius)));
    return std::clamp((pieces + 3) / 4 * 4, 16, 720);
}

double area(const std::vector<Point>& ring) {
    double twice = 0;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        twice += static_cast<double>(ring[j].x) * static_cast<double>(ring[i].y) - static_cast<double>(ring[i].x) * static_cast<double>(ring[j].y);
    }
    return twice / 2;
}

void tidy(std::vector<Point>& ring) {
    ring.erase(std::unique(ring.begin(), ring.end()), ring.end());
    while (ring.size() > 1 && ring.front() == ring.back()) ring.pop_back();
}

std::string trimmed(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.3f", value);
    std::string result = text;
    while (result.back() == '0') result.pop_back();
    if (result.back() == '.') result.pop_back();
    return result;
}

Coord fingerX(const EdgeConnector& connector, int position) {
    return (position - 1) * connector.pitch + (connector.keyAfter > 0 && position > connector.keyAfter ? connector.keyExtra : 0);
}

}  // namespace

std::vector<Point> rectangleOutline(Point a, Point b, Coord radius) {
    const Point low{std::min(a.x, b.x), std::min(a.y, b.y)}, high{std::max(a.x, b.x), std::max(a.y, b.y)};
    if (low.x == high.x || low.y == high.y) return {};
    const std::vector<Point> corners = {low, {high.x, low.y}, high, {low.x, high.y}};
    return radius > 0 ? roundedOutline(corners, radius) : corners;
}

std::vector<Point> circleOutline(Point centre, Coord radius) {
    if (radius <= 0) return {};
    const int pieces = piecesOfCircle(static_cast<double>(radius));
    std::vector<Point> ring;
    for (int i = 0; i < pieces; ++i) {
        const double angle = 2 * kPi * i / pieces;
        ring.push_back({centre.x + toCoord(static_cast<double>(radius) * std::cos(angle)), centre.y + toCoord(static_cast<double>(radius) * std::sin(angle))});
    }
    return ring;
}

std::vector<Point> roundedOutline(const std::vector<Point>& given, Coord radius) {
    std::vector<Point> corners = given;
    tidy(corners);
    if (radius <= 0 || corners.size() < 3) return corners;
    std::vector<Point> ring;
    const std::size_t n = corners.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 at = toVec(corners[i]), before = toVec(corners[(i + n - 1) % n]), after = toVec(corners[(i + 1) % n]);
        const Vec2 in{before.x - at.x, before.y - at.y}, out{after.x - at.x, after.y - at.y};
        const double inLength = length(in), outLength = length(out);
        const double cosine = std::clamp((in.x * out.x + in.y * out.y) / (inLength * outLength), -1.0, 1.0);
        const double angle = std::acos(cosine);   // between the two sides
        if (angle < 1e-3 || angle > kPi - 1e-3) {
            ring.push_back(corners[i]);
            continue;
        }
        // How far from the corner the arc begins: half of the shorter side at most, the other half is for the next corner.
        const double most = std::min(inLength, outLength) / 2;
        const double cut = std::min(static_cast<double>(radius) / std::tan(angle / 2), most), r = cut * std::tan(angle / 2);
        const Vec2 u{in.x / inLength, in.y / inLength}, v{out.x / outLength, out.y / outLength};
        const Vec2 start{at.x + u.x * cut, at.y + u.y * cut}, end{at.x + v.x * cut, at.y + v.y * cut};
        const Vec2 half{u.x + v.x, u.y + v.y};
        const double away = r / std::sin(angle / 2) / length(half);
        const Vec2 centre{at.x + half.x * away, at.y + half.y * away};
        const double from = std::atan2(start.y - centre.y, start.x - centre.x);
        double sweep = std::atan2(end.y - centre.y, end.x - centre.x) - from;
        while (sweep > kPi) sweep -= 2 * kPi;
        while (sweep < -kPi) sweep += 2 * kPi;
        const int pieces = std::max(1, static_cast<int>(std::ceil(piecesOfCircle(r) * std::abs(sweep) / (2 * kPi))));
        ring.push_back(rounded(start));
        for (int k = 1; k < pieces; ++k) {
            const double now = from + sweep * k / pieces;
            ring.push_back(rounded({centre.x + r * std::cos(now), centre.y + r * std::sin(now)}));
        }
        ring.push_back(rounded(end));
    }
    tidy(ring);
    return ring;
}

OutlineSize outlineSize(const std::vector<Point>& outline) {
    OutlineSize size;
    if (outline.empty()) return size;
    size.low = size.high = outline.front();
    for (Point p : outline) {
        size.low = {std::min(size.low.x, p.x), std::min(size.low.y, p.y)};
        size.high = {std::max(size.high.x, p.x), std::max(size.high.y, p.y)};
    }
    const auto atCorner = [&](Point p) { return (p.x == size.low.x || p.x == size.high.x) && (p.y == size.low.y || p.y == size.high.y); };
    size.rectangle = outline.size() == 4 && std::all_of(outline.begin(), outline.end(), atCorner) &&
                     std::abs(area(outline)) > 0.999 * static_cast<double>(size.width()) * static_cast<double>(size.height());
    if (outline.size() >= 16 && std::abs(size.width() - size.height()) < 2000) {
        const Vec2 centre{static_cast<double>(size.low.x + size.high.x) / 2, static_cast<double>(size.low.y + size.high.y) / 2};
        const double radius = static_cast<double>(size.width()) / 2;
        size.circle = std::all_of(outline.begin(), outline.end(), [&](Point p) {
            return std::abs(std::hypot(static_cast<double>(p.x) - centre.x, static_cast<double>(p.y) - centre.y) - radius) < 2000;
        });
    }
    return size;
}

namespace {
// Ends of lines on Edge.Cuts this near to each other are one place.
constexpr Coord kEdgeJoin = 10'000;
bool joined(Point a, Point b) { return std::abs(a.x - b.x) <= kEdgeJoin && std::abs(a.y - b.y) <= kEdgeJoin; }
bool edgeLine(const FootprintGraphic& drawing) {
    return drawing.layer == DrawLayer::Edge && (drawing.kind == FootprintGraphic::Kind::Line || drawing.kind == FootprintGraphic::Kind::Arc);
}

// Does the board itself lie in the ring: has it parts or copper, and the middle of all of it inside?
bool holdsTheBoard(const Board& board, const std::vector<Point>& ring) {
    bool any = false;
    const auto in = [&](Point p) { any = true; return insidePolygon(toVec(p), ring); };
    for (const Footprint& part : board.footprints) {
        for (const Pad& pad : part.pads) if (!in(padPosition(part, pad))) return false;
    }
    for (const Track& track : board.tracks) if (!in(track.a) || !in(track.b)) return false;
    for (const Via& via : board.vias) if (!in(via.position)) return false;
    return any;
}
}  // namespace

std::vector<Point> openEdgeEnds(const Board& board) {
    std::vector<Point> ends;
    for (const FootprintGraphic& drawing : board.drawings) {
        if (edgeLine(drawing) && !joined(drawing.a, drawing.b)) ends.push_back(drawing.a), ends.push_back(drawing.b);
    }
    std::vector<Point> open;
    for (std::size_t i = 0; i < ends.size(); ++i) {
        bool met = false;
        for (std::size_t k = 0; k < ends.size() && !met; ++k) met = k != i && joined(ends[i], ends[k]);
        if (!met) open.push_back(ends[i]);
    }
    return open;
}

std::string outlineFromCutout(Board& board, int cutout) {
    if (cutout < 0 || cutout >= static_cast<int>(board.cutouts.size())) return {};
    const std::vector<Point> ring = board.cutouts[static_cast<std::size_t>(cutout)];
    board.cutouts.erase(board.cutouts.begin() + cutout);
    const std::string trouble = replaceOutline(board, ring);
    // An opening beside the new board opens nothing any more.
    std::erase_if(board.cutouts, [&](const std::vector<Point>& other) {
        return std::none_of(other.begin(), other.end(), [&](Point p) { return insidePolygon(toVec(p), board.outline); });
    });
    return trouble;
}

EdgeTaken outlineFromEdgeDrawings(Board& board) {
    struct Piece {
        std::vector<Point> way;
        std::vector<std::size_t> drawings;
    };
    std::vector<Piece> open, closed;
    for (std::size_t i = 0; i < board.drawings.size(); ++i) {
        const FootprintGraphic& drawing = board.drawings[i];
        if (drawing.layer != DrawLayer::Edge || drawing.kind == FootprintGraphic::Kind::Text) continue;
        if (drawing.kind == FootprintGraphic::Kind::Circle) {
            if (drawing.radius > 0) closed.push_back({circleOutline(drawing.a, drawing.radius), {i}});
        } else if (drawing.kind == FootprintGraphic::Kind::Polygon) {
            if (drawing.points.size() >= 3) closed.push_back({drawing.points, {i}});
        } else {
            open.push_back({graphicPath(drawing), {i}});
        }
    }
    const auto same = joined;
    while (!open.empty()) {
        Piece chain = std::move(open.back());
        open.pop_back();
        for (bool grew = true; grew && !same(chain.way.front(), chain.way.back());) {
            grew = false;
            for (std::size_t k = 0; k < open.size() && !grew; ++k) {
                std::vector<Point> way = open[k].way;
                if (!same(chain.way.back(), way.front())) std::reverse(way.begin(), way.end());
                if (!same(chain.way.back(), way.front())) continue;
                chain.way.insert(chain.way.end(), way.begin() + 1, way.end());
                chain.drawings.insert(chain.drawings.end(), open[k].drawings.begin(), open[k].drawings.end());
                open.erase(open.begin() + static_cast<std::ptrdiff_t>(k));
                grew = true;
            }
        }
        if (chain.way.size() < 4 || !same(chain.way.front(), chain.way.back())) continue;   // not closed (yet)
        chain.way.pop_back();
        closed.push_back(std::move(chain));
    }
    closed.erase(std::remove_if(closed.begin(), closed.end(), [](Piece& piece) {
                     tidy(piece.way);
                     return piece.way.size() < 3 || std::abs(area(piece.way)) < 1e10;   // a hundredth of a square millimetre
                 }), closed.end());
    if (closed.empty()) return EdgeNothing;
    std::sort(closed.begin(), closed.end(), [](const Piece& a, const Piece& b) { return std::abs(area(a.way)) > std::abs(area(b.way)); });
    // Drawn inside the board there is, it is an opening in it; around or beside it, it is the new outline.
    std::size_t first = 0;
    const bool inside = board.outline.size() >= 3 && !board.outlineIsPreset() && !holdsTheBoard(board, closed[0].way) &&
                        std::abs(area(closed[0].way)) < std::abs(area(board.outline)) &&
                        std::all_of(closed[0].way.begin(), closed[0].way.end(), [&](Point p) { return insidePolygon(toVec(p), board.outline); });
    if (!inside) {
        replaceOutline(board, closed[0].way);
        first = 1;
    }
    for (std::size_t i = first; i < closed.size(); ++i) board.cutouts.push_back(closed[i].way);
    std::set<std::size_t> used;
    for (const Piece& piece : closed) used.insert(piece.drawings.begin(), piece.drawings.end());
    std::vector<FootprintGraphic> left;
    for (std::size_t i = 0; i < board.drawings.size(); ++i) {
        if (!used.count(i)) left.push_back(board.drawings[i]);
    }
    board.drawings = std::move(left);
    return inside ? EdgeOpening : EdgeOutline;
}

bool isEnclosure(const Footprint& footprint) {
    const auto category = footprint.fields.find("category");
    return category != footprint.fields.end() && category->second == "Enclosures";
}

namespace {
bool drawsBoard(const Footprint& footprint, DrawLayer layer) {
    return std::any_of(footprint.graphics.begin(), footprint.graphics.end(),
                       [&](const FootprintGraphic& g) { return g.layer == layer && g.kind != FootprintGraphic::Kind::Text; });
}
}  // namespace

std::vector<Point> boardOf(const Footprint& footprint) {
    const DrawLayer layer = isEnclosure(footprint) && !drawsBoard(footprint, DrawLayer::Edge) ? DrawLayer::Drawings : DrawLayer::Edge;
    // Its drawings on a board of their own, where they close as those of a board do.
    Board alone;
    alone.outline.clear();
    for (const FootprintGraphic& graphic : footprint.graphics) {
        if (graphic.layer != layer || graphic.kind == FootprintGraphic::Kind::Text) continue;
        const bool ring = graphic.kind == FootprintGraphic::Kind::Circle || graphic.kind == FootprintGraphic::Kind::Polygon;
        std::vector<Point> way = graphic.kind == FootprintGraphic::Kind::Circle    ? circleOutline(graphic.a, graphic.radius)
                                 : graphic.kind == FootprintGraphic::Kind::Polygon ? graphic.points
                                                                                   : graphicPath(graphic);
        for (Point& p : way) p = footprintPoint(footprint, p);
        FootprintGraphic drawing;
        drawing.layer = DrawLayer::Edge;
        if (ring) {
            drawing.kind = FootprintGraphic::Kind::Polygon;
            drawing.points = way;
            alone.drawings.push_back(drawing);
            continue;
        }
        drawing.kind = FootprintGraphic::Kind::Line;
        for (std::size_t i = 1; i < way.size(); ++i) {
            drawing.a = way[i - 1], drawing.b = way[i];
            alone.drawings.push_back(drawing);
        }
    }
    return outlineFromEdgeDrawings(alone) == EdgeNothing ? std::vector<Point>{} : alone.outline;
}

bool outlineFromFootprint(Board& board, int footprint, std::string* trouble) {
    if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size())) return false;
    const std::vector<Point> ring = boardOf(board.footprints[static_cast<std::size_t>(footprint)]);
    if (ring.empty()) return false;
    const std::string said = replaceOutline(board, ring);
    if (trouble) *trouble = said;
    return true;
}

bool seatEnclosures(Board& board) {
    bool any = false;
    for (std::size_t i = 0; i < board.footprints.size(); ++i) {
        if (!isEnclosure(board.footprints[i]) || !drawsBoard(board.footprints[i], DrawLayer::Edge)) continue;
        Footprint& footprint = board.footprints[i];
        if (board.outline.size() >= 3 && !insidePolygon(toVec(footprint.position), board.outline)) {
            const OutlineSize size = outlineSize(board.outline);
            footprint.position = {(size.low.x + size.high.x) / 2, (size.low.y + size.high.y) / 2};
        }
        any = outlineFromFootprint(board, static_cast<int>(i)) || any;
        for (FootprintGraphic& graphic : footprint.graphics) if (graphic.layer == DrawLayer::Edge) graphic.layer = DrawLayer::Drawings;
        footprint.locked = true;
        if (const auto mpn = footprint.fields.find("mpn"); footprint.value.empty() && mpn != footprint.fields.end()) footprint.value = mpn->second;   // for the bill of materials
    }
    return any;
}

FittingsReport putFittings(Board& board, int footprint, const std::map<std::string, Footprint>& library) {
    FittingsReport report;
    if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size())) return report;
    const Footprint box = board.footprints[static_cast<std::size_t>(footprint)];
    const std::vector<EnclosureFitting> wanted = box.place < static_cast<int>(box.places.size()) ? box.places[static_cast<std::size_t>(box.place)].fittings
                                                                                                  : std::vector<EnclosureFitting>{};
    std::set<std::size_t> kept;
    const auto waits = [&](std::size_t i) {
        const Footprint& part = board.footprints[i];
        if (kept.count(i) || isEnclosure(part)) return false;
        return part.fitted || (!part.locked && board.outline.size() >= 3 && !insidePolygon(toVec(part.position), board.outline));
    };
    const auto put = [&](Footprint& part, const EnclosureFitting& fitting) {
        part.position = footprintPoint(box, fitting.at);
        part.rotation = std::fmod(box.rotation + fitting.rotation + 720.0, 360.0);
        part.side = fitting.side;
        part.locked = part.fitted = true;
    };
    std::vector<const EnclosureFitting*> open;
    // The same part under the same reference first, then any that is the same part.
    for (const bool byName : {true, false}) {
        std::vector<const EnclosureFitting*> left;
        const auto one = [&](const EnclosureFitting& fitting) {
            for (std::size_t i = 0; i < board.footprints.size(); ++i) {
                Footprint& part = board.footprints[i];
                if (part.name != fitting.footprint || (byName && part.reference != fitting.reference) || !waits(i)) continue;
                put(part, fitting);
                kept.insert(i);
                return;
            }
            left.push_back(&fitting);
        };
        if (byName) for (const EnclosureFitting& fitting : wanted) one(fitting);
        else for (const EnclosureFitting* fitting : open) one(*fitting);
        open = left;
    }
    // Wired in the schematic, maybe before the board was brought in line with it.
    std::set<std::string> wired;
    for (const SchNet& net : findSchematicNets(board.schematic).nets) {
        if (net.pins.size() > 1) for (const auto& [reference, pin] : net.pins) wired.insert(reference);
    }
    for (std::size_t i = board.footprints.size(); i-- > 0;) {
        Footprint& part = board.footprints[i];
        if (!part.fitted || kept.count(i)) continue;
        if (wired.count(part.reference) || std::any_of(part.pads.begin(), part.pads.end(), [](const Pad& pad) { return pad.net > 0; })) {
            part.fitted = part.locked = false;
            continue;
        }
        report.removed.push_back(part.reference);
        board.footprints.erase(board.footprints.begin() + static_cast<std::ptrdiff_t>(i));
    }
    for (const EnclosureFitting* fitting : open) {
        const auto found = library.find(fitting->footprint);
        if (found == library.end()) {
            report.missing.push_back(fitting->footprint);
            continue;
        }
        Footprint part = found->second;
        const std::string letters = fitting->reference.substr(0, fitting->reference.find_first_of("0123456789?"));
        const Schematic all = flattenSchematic(board.schematic);
        const bool free = !fitting->reference.empty() && letters.size() < fitting->reference.size() && fitting->reference.back() != '?' &&
                          board.findFootprint(fitting->reference) < 0 && all.findSymbol(fitting->reference) < 0;
        part.reference = free ? fitting->reference : freeReference(board, letters.empty() ? "J" : letters);
        if (!fitting->value.empty()) part.value = fitting->value;
        put(part, *fitting);
        report.added.push_back(part.reference);
        board.footprints.push_back(part);
    }
    return report;
}

Footprint enclosureWithFittings(const Board& board, int footprint, const std::vector<int>& parts, const std::string& name) {
    const Footprint& from = board.footprints.at(static_cast<std::size_t>(footprint));
    Footprint made = from;
    made.name = name;
    // As it lies in a library: at the origin, belonging to no board.
    const double angle = -from.rotation * std::numbers::pi / 180.0, c = std::cos(angle), s = std::sin(angle);
    const auto local = [&](Point p) {
        const double x = static_cast<double>(p.x - from.position.x), y = static_cast<double>(p.y - from.position.y);
        return Point{static_cast<Coord>(std::llround(x * c - y * s)), static_cast<Coord>(std::llround(x * s + y * c))};
    };
    if (made.places.empty()) {
        EnclosurePlace place;
        place.name = "PCB1";
        place.rings.push_back(board.outline);
        place.rings.insert(place.rings.end(), board.cutouts.begin(), board.cutouts.end());
        for (std::vector<Point>& ring : place.rings) for (Point& p : ring) p = local(p);
        for (const Pad& pad : from.pads) if (pad.type == PadType::Mechanical) place.holes.push_back({pad.offset, pad.drill});
        made.places.push_back(place);
        made.place = 0;
    }
    std::vector<EnclosureFitting>& fittings = made.places[static_cast<std::size_t>(made.place)].fittings;
    fittings.clear();
    for (int index : parts) {
        if (index == footprint) continue;
        const Footprint& part = board.footprints.at(static_cast<std::size_t>(index));
        fittings.push_back({part.name, part.reference, part.value, local(part.position), std::fmod(part.rotation - from.rotation + 720.0, 360.0), part.side});
    }
    for (FootprintGraphic& graphic : made.graphics) {
        if (graphic.layer == DrawLayer::Drawings && graphic.kind != FootprintGraphic::Kind::Text) graphic.layer = DrawLayer::Edge;
    }
    for (Pad& pad : made.pads) pad.net = 0;
    made.position = {}, made.rotation = 0;
    made.reference.clear();
    made.neighbours.clear();
    made.schematicFields.clear();
    made.locked = made.fitted = false;
    made.group = 0;
    return made;
}

bool boughtWithNeighbour(const Footprint& enclosure) {
    for (int i = 0; i < enclosure.place && i < static_cast<int>(enclosure.places.size()); ++i) {
        const std::string& name = enclosure.places[static_cast<std::size_t>(i)].name;
        if (std::any_of(enclosure.neighbours.begin(), enclosure.neighbours.end(), [&](const EnclosureNeighbour& other) { return other.place == name; })) return true;
    }
    return false;
}

int enclosureFootprint(const Board& board) {
    const auto found = std::find_if(board.footprints.begin(), board.footprints.end(), isEnclosure);
    return found == board.footprints.end() ? -1 : static_cast<int>(found - board.footprints.begin());
}

bool takePlace(Board& board, int footprint, int place, std::string* trouble) {
    if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size())) return false;
    Footprint& box = board.footprints[static_cast<std::size_t>(footprint)];
    if (place < 0 || place >= static_cast<int>(box.places.size())) return false;
    const EnclosurePlace& taken = box.places[static_cast<std::size_t>(place)];
    box.place = place;
    if (taken.thickness > 0) board.thickness = taken.thickness;
    std::erase_if(box.neighbours, [&](const EnclosureNeighbour& other) { return other.place == taken.name; });
    std::erase_if(box.graphics, [](const FootprintGraphic& g) {
        return g.kind != FootprintGraphic::Kind::Text && (g.layer == DrawLayer::Edge || g.layer == DrawLayer::Drawings);
    });
    std::erase_if(box.pads, [](const Pad& pad) { return pad.type == PadType::Mechanical; });
    for (const auto& [at, width] : taken.holes) {
        Pad hole;
        hole.type = PadType::Mechanical, hole.shape = PadShape::Circle;
        hole.offset = at;
        hole.width = hole.height = hole.drill = width;
        box.pads.push_back(hole);
    }
    for (const std::vector<Point>& ring : taken.rings) {
        FootprintGraphic edge;
        edge.layer = DrawLayer::Edge, edge.kind = FootprintGraphic::Kind::Polygon;
        edge.points = ring;
        edge.width = 50'000;
        box.graphics.push_back(edge);
    }
    const bool done = outlineFromFootprint(board, footprint, trouble);
    Footprint& now = board.footprints[static_cast<std::size_t>(footprint)];
    board.cutouts.clear();
    for (std::size_t i = 1; i < now.places[static_cast<std::size_t>(place)].rings.size(); ++i) {
        std::vector<Point> opening;
        for (Point p : now.places[static_cast<std::size_t>(place)].rings[i]) opening.push_back(footprintPoint(now, p));
        board.cutouts.push_back(opening);
    }
    for (FootprintGraphic& graphic : now.graphics) if (graphic.layer == DrawLayer::Edge) graphic.layer = DrawLayer::Drawings;
    now.locked = true;
    if (const auto mpn = now.fields.find("mpn"); now.value.empty() && mpn != now.fields.end()) now.value = mpn->second;
    return done;
}

Board boardForPlace(const Board& board, int footprint, int place, const std::string& file) {
    Board made;
    made.rules = board.rules;
    made.copperLayers = board.copperLayers;
    made.thickness = board.thickness;
    if (footprint < 0 || footprint >= static_cast<int>(board.footprints.size())) return made;
    const Footprint& from = board.footprints[static_cast<std::size_t>(footprint)];
    if (place < 0 || place >= static_cast<int>(from.places.size())) return made;
    Footprint box = from;
    for (Pad& pad : box.pads) pad.net = 0;
    box.neighbours.push_back({from.places[static_cast<std::size_t>(from.place)].name, file, nullptr});
    made.footprints.push_back(box);
    (void)takePlace(made, 0, place);
    return made;
}

// ---- card-edge connectors --------------------------------------------------------

EdgeConnector pciExpress(int lanes) {
    if (lanes != 4 && lanes != 8 && lanes != 16) lanes = 1;
    EdgeConnector connector;
    connector.name = "PCIe_x" + std::to_string(lanes) + "_CardEdge";
    connector.positions = lanes == 1 ? 18 : lanes == 4 ? 32 : lanes == 8 ? 49 : 82;
    connector.keyAfter = 11;
    connector.keyExtra = 2'000'000;
    connector.keyWidth = 1'900'000;
    // A: the solder side of the card, B: its component side. As the slot names them: PET is sent by the slot.
    std::vector<std::string> a(static_cast<std::size_t>(connector.positions) + 1, "GND"), b = a;
    const auto put = [](std::vector<std::string>& side, std::size_t from, std::initializer_list<const char*> names) {
        for (const char* name : names) side[from++] = name;
    };
    put(a, 1, {"~{PRSNT1}", "+12V", "+12V", "GND", "TCK", "TDI", "TDO", "TMS", "+3V3", "+3V3", "~{PERST}", "GND", "REFCLK+", "REFCLK-", "GND", "PER0+", "PER0-", "GND"});
    put(b, 1, {"+12V", "+12V", "+12V", "GND", "SMCLK", "SMDAT", "GND", "+3V3", "~{TRST}", "+3V3AUX", "~{WAKE}", "~{CLKREQ}", "GND", "PET0+", "PET0-", "GND", "~{PRSNT2}", "GND"});
    const auto lane = [&](int number, std::size_t send, std::size_t receive) {
        const std::string n = std::to_string(number);
        b[send] = "PET" + n + "+", b[send + 1] = "PET" + n + "-";
        a[receive] = "PER" + n + "+", a[receive + 1] = "PER" + n + "-";
    };
    connector.shortFingers = {"A1", "B17"};
    if (lanes >= 4) {
        for (int k = 0; k < 3; ++k) lane(1 + k, static_cast<std::size_t>(19 + 4 * k), static_cast<std::size_t>(21 + 4 * k));
        a[19] = "RSVD", a[32] = "RSVD", b[30] = "RSVD", b[31] = "~{PRSNT2}";
        connector.shortFingers.push_back("B31");
    }
    if (lanes >= 8) {
        for (int k = 0; k < 4; ++k) lane(4 + k, static_cast<std::size_t>(33 + 4 * k), static_cast<std::size_t>(35 + 4 * k));
        a[33] = "RSVD", b[48] = "~{PRSNT2}";
        connector.shortFingers.push_back("B48");
    }
    if (lanes >= 16) {
        for (int k = 0; k < 8; ++k) lane(8 + k, static_cast<std::size_t>(50 + 4 * k), static_cast<std::size_t>(52 + 4 * k));
        a[50] = "RSVD", b[81] = "~{PRSNT2}", b[82] = "RSVD";
        connector.shortFingers.push_back("B81");
    }
    for (std::size_t i = 1; i < a.size(); ++i) connector.names.push_back(a[i]), connector.names.push_back(b[i]);
    return connector;
}

EdgeConnector edgeFingers(int positions, Coord pitch) {
    EdgeConnector connector;
    connector.positions = std::clamp(positions, 1, 200);
    connector.pitch = std::clamp<Coord>(pitch, 400'000, 10'000'000);
    connector.fingerWidth = connector.pitch * 6 / 10;
    connector.fingerLength = std::clamp<Coord>(connector.pitch * 3, 3'000'000, 7'500'000);
    connector.toTip = 1'000'000;
    connector.sideMargin = connector.fingerWidth / 2 + std::max<Coord>(500'000, connector.pitch * 3 / 10);
    connector.depth = connector.fingerLength + connector.toTip + 1'000'000;
    char count[8];
    std::snprintf(count, sizeof count, "%02d", connector.positions);
    connector.name = std::string("EdgeFingers_2x") + count + "_P" + trimmed(toMm(connector.pitch)) + "mm";
    return connector;
}

namespace {

// The measures as one text in a field of the footprint, whole nanometres: "n=18 p=1000000 ... short=A1,B17".
std::string measuresOf(const EdgeConnector& c) {
    std::string text = "n=" + std::to_string(c.positions) + " p=" + std::to_string(c.pitch) + " w=" + std::to_string(c.fingerWidth) + " l=" + std::to_string(c.fingerLength) +
                       " t=" + std::to_string(c.toTip) + " m=" + std::to_string(c.sideMargin) + " d=" + std::to_string(c.depth) + " c=" + std::to_string(c.chamfer) +
                       " k=" + std::to_string(c.keyAfter) + " e=" + std::to_string(c.keyExtra) + " s=" + std::to_string(c.keyWidth) + " b=" + (c.bothSides ? "1" : "0");
    std::string shorter;
    for (const std::string& finger : c.shortFingers) shorter += (shorter.empty() ? "" : ",") + finger;
    return shorter.empty() ? text : text + " short=" + shorter;
}

struct Finger {
    std::string name;
    int position = 1;
    bool back = false;
    std::size_t signal = 0;   // its place in EdgeConnector::names
};

std::vector<Finger> fingersOf(const EdgeConnector& connector) {
    std::vector<Finger> fingers;
    for (int position = 1; position <= connector.positions; ++position) {
        const std::string number = std::to_string(position);
        const std::size_t at = static_cast<std::size_t>(position - 1);
        if (!connector.bothSides) {
            fingers.push_back({number, position, false, at});
        } else {
            fingers.push_back({"B" + number, position, false, 2 * at + 1});
            fingers.push_back({"A" + number, position, true, 2 * at});
        }
    }
    return fingers;
}

}  // namespace

bool edgeConnectorOf(const Footprint& footprint, EdgeConnector& connector) {
    const auto field = footprint.fields.find("edge_connector");
    if (field == footprint.fields.end()) return false;
    EdgeConnector read;
    read.name = footprint.name;
    std::istringstream text(field->second);
    std::set<std::string> seen;
    for (std::string part; text >> part;) {
        const std::size_t equals = part.find('=');
        if (equals == std::string::npos) return false;
        const std::string key = part.substr(0, equals), value = part.substr(equals + 1);
        seen.insert(key);
        if (key == "short") {
            std::istringstream list(value);
            for (std::string finger; std::getline(list, finger, ',');) read.shortFingers.push_back(finger);
            continue;
        }
        const Coord number = static_cast<Coord>(std::strtoll(value.c_str(), nullptr, 10));
        if (number < 0 || number > 2'000'000'000) return false;
        if (key == "n") read.positions = static_cast<int>(number);
        else if (key == "p") read.pitch = number;
        else if (key == "w") read.fingerWidth = number;
        else if (key == "l") read.fingerLength = number;
        else if (key == "t") read.toTip = number;
        else if (key == "m") read.sideMargin = number;
        else if (key == "d") read.depth = number;
        else if (key == "c") read.chamfer = number;
        else if (key == "k") read.keyAfter = static_cast<int>(number);
        else if (key == "e") read.keyExtra = number;
        else if (key == "s") read.keyWidth = number;
        else if (key == "b") read.bothSides = number != 0;
    }
    if (!seen.count("n") || !edgeConnectorTrouble(read).empty()) return false;
    connector = read;
    return true;
}

std::string edgeConnectorTrouble(const EdgeConnector& c) {
    const Coord gap = 100'000;   // what every maker can do between two fingers
    if (c.positions < 1 || c.positions > 500) return "An edge connector has 1 to 500 contacts on a side";
    if (c.fingerWidth <= 0 || c.fingerLength <= 0) return "The fingers have no size";
    if (c.positions > 1 && c.fingerWidth + gap > c.pitch) return "The fingers touch: they are wider than their pitch allows";
    if (c.sideMargin < c.fingerWidth / 2) return "The outermost fingers stand over the side of the tab";
    if (c.toTip < 0 || c.depth < c.fingerLength + c.toTip) return "The tab is shorter than its fingers";
    if (c.chamfer < 0 || c.chamfer > c.depth / 2 || c.chamfer > c.sideMargin + fingerX(c, c.positions) / 2) return "The corners of the tab are cut off too far";
    if (c.keyAfter > 0) {
        if (c.keyAfter >= c.positions) return "The key must stand between two contacts";
        if (c.keyWidth <= 0) return "The key has no width";
        if (c.keyWidth + c.fingerWidth + 2 * gap > c.pitch + c.keyExtra) return "The key cuts into the fingers beside it";
        const Coord before = fingerX(c, c.keyAfter) + (c.pitch + c.keyExtra) / 2 - c.keyWidth / 2 + c.sideMargin;
        const Coord behind = fingerX(c, c.positions) - fingerX(c, c.keyAfter + 1) + (c.pitch + c.keyExtra) / 2 - c.keyWidth / 2 + c.sideMargin;
        if (2 * c.chamfer > std::min(before, behind) || c.keyWidth / 2 + c.chamfer > c.depth) return "The corners of the tab are cut off too far";
    }
    return {};
}

Footprint edgeFootprint(const EdgeConnector& connector) {
    Footprint footprint;
    footprint.name = connector.name;
    footprint.fields = {{"license", "CC0-1.0"}, {"source", "ctrlEDA basic library"}, {"category", "Connectors"}, {"edge_connector", measuresOf(connector)}};
    // The specification takes the fingers for its origin: their middle is y = 0.
    for (const Finger& finger : fingersOf(connector)) {
        Pad pad;
        pad.name = finger.name;
        pad.opposite = finger.back;
        pad.noPaste = true;
        pad.width = connector.fingerWidth;
        pad.height = connector.fingerLength;
        pad.offset = {fingerX(connector, finger.position), 0};
        if (std::find(connector.shortFingers.begin(), connector.shortFingers.end(), pad.name) != connector.shortFingers.end()) {
            // Shorter by a quarter at the tip (1.1 mm of 4.3 for PCI Express).
            const Coord less = connector.fingerLength * 11 / 43;
            pad.height -= less;
            pad.offset.y += less / 2;
        }
        footprint.pads.push_back(pad);
    }
    const std::vector<Point> tab = edgeTab(connector);
    for (const bool back : {false, true}) {
        for (std::size_t i = 0; i + 1 < tab.size(); ++i) {
            FootprintGraphic line;
            line.layer = DrawLayer::Fabrication;
            line.back = back;
            line.a = tab[i], line.b = tab[i + 1];
            line.width = 100'000;
            footprint.graphics.push_back(line);
        }
        FootprintGraphic room;
        room.kind = FootprintGraphic::Kind::Polygon;
        room.layer = DrawLayer::Courtyard;
        room.back = back;
        room.width = 50'000;
        const Coord left = tab.front().x - 250'000, right = tab.back().x + 250'000, top = tab.front().y, low = -connector.fingerLength / 2 - connector.toTip - 250'000;
        room.points = {{left, low}, {right, low}, {right, top}, {left, top}};
        footprint.graphics.push_back(room);
    }
    // One opening in the solder mask over all fingers: strips of mask between them would come off in the socket.
    for (const bool back : {false, true}) {
        if (back && !connector.bothSides) continue;
        FootprintGraphic bare;
        bare.kind = FootprintGraphic::Kind::Polygon;
        bare.layer = DrawLayer::Mask;
        bare.back = back;
        bare.width = 0;
        bare.filled = true;
        const Coord low = -connector.fingerLength / 2 - connector.toTip, high = connector.fingerLength / 2;
        bare.points = {{tab.front().x, low}, {tab.back().x, low}, {tab.back().x, high}, {tab.front().x, high}};
        footprint.graphics.push_back(bare);
    }
    FootprintGraphic text;
    text.kind = FootprintGraphic::Kind::Text;
    text.a = {(tab.front().x + tab.back().x) / 2, tab.front().y + 1'000'000};
    text.size = 1'000'000;
    text.width = 150'000;
    text.text = "${REFERENCE}";
    footprint.graphics.push_back(text);
    return footprint;
}

SymbolDef edgeSymbol(const EdgeConnector& connector) {
    std::vector<BoxPin> pins;
    for (const Finger& finger : fingersOf(connector)) {
        pins.push_back({finger.name, finger.signal < connector.names.size() ? connector.names[finger.signal] : std::string(), finger.back ? "right" : "left"});
    }
    SymbolDef symbol = makeBoxSymbol(connector.name, "J", pins);
    symbol.footprint = connector.name;
    symbol.fields = {{"license", "CC0-1.0"}, {"source", "ctrlEDA basic library"}, {"category", "Connectors"}};
    return symbol;
}

std::vector<Point> edgeTab(const EdgeConnector& connector) {
    const Coord left = -connector.sideMargin, right = fingerX(connector, connector.positions) + connector.sideMargin;
    const Coord tip = -connector.fingerLength / 2 - connector.toTip, base = tip + connector.depth, c = connector.chamfer;
    std::vector<Point> tab = {{left, base}, {left, tip + c}, {left + c, tip}};
    if (connector.keyAfter > 0 && connector.keyAfter < connector.positions) {
        // The slot in the middle between the two fingers beside it, its end round, as deep as the tab.
        const Coord middle = (fingerX(connector, connector.keyAfter) + fingerX(connector, connector.keyAfter + 1)) / 2, r = connector.keyWidth / 2;
        tab.push_back({middle - r - c, tip});
        tab.push_back({middle - r, tip + c});
        for (int k = 0; k <= 16; ++k) {
            const double angle = kPi - kPi * k / 16;
            tab.push_back({middle + toCoord(static_cast<double>(r) * std::cos(angle)), base - r + toCoord(static_cast<double>(r) * std::sin(angle))});
        }
        tab.push_back({middle + r, tip + c});
        tab.push_back({middle + r + c, tip});
    }
    tab.insert(tab.end(), {{right - c, tip}, {right, tip + c}, {right, base}});
    return tab;
}

bool isEdgeConnector(const Footprint& footprint) { return footprint.fields.count("edge_connector") > 0; }

namespace {

constexpr std::array<double, 4> kSideTurns = {0, 180, 270, 90};   // of a connector on the bottom, top, left, right

Point turned(Point v, double degrees) {
    const double radians = degrees * kPi / 180, x = static_cast<double>(v.x), y = static_cast<double>(v.y);
    return {toCoord(x * std::cos(radians) - y * std::sin(radians)), toCoord(x * std::sin(radians) + y * std::cos(radians))};
}

std::vector<Point> placed(const std::vector<Point>& points, Point position, double degrees) {
    std::vector<Point> result;
    for (Point p : points) {
        const Point at = turned(p, degrees);
        result.push_back({position.x + at.x, position.y + at.y});
    }
    return result;
}

// The area of the fingers: they go into a socket, and poured copper between them would be bared with them.
std::vector<Point> fingerRoom(const EdgeConnector& connector) {
    const std::vector<Point> tab = edgeTab(connector);
    const Coord top = connector.fingerLength / 2 + 300'000, tip = -connector.fingerLength / 2 - connector.toTip;
    return {{tab.front().x, tip}, {tab.back().x, tip}, {tab.back().x, top}, {tab.front().x, top}};
}

// On the board's edge: its tab as it lies in the outline. Empty when it does not lie there.
std::vector<Point> tabInOutline(const Board& board, const Footprint& footprint) {
    EdgeConnector connector;
    if (!edgeConnectorOf(footprint, connector)) return {};
    std::vector<Point> tab = placed(edgeTab(connector), footprint.position, footprint.rotation);
    const auto there = [&](Point p) { return std::find(board.outline.begin(), board.outline.end(), p) != board.outline.end(); };
    return std::all_of(tab.begin() + 1, tab.end() - 1, there) ? tab : std::vector<Point>{};
}

void takeTabOut(std::vector<Point>& outline, const std::vector<Point>& tab) {
    outline.erase(std::remove_if(outline.begin(), outline.end(), [&](Point p) { return std::find(tab.begin() + 1, tab.end() - 1, p) != tab.end() - 1; }), outline.end());
    // Its two ends go too, unless they are corners of the board.
    for (Point end : {tab.front(), tab.back()}) {
        const auto at = std::find(outline.begin(), outline.end(), end);
        if (at == outline.end() || outline.size() < 4) continue;
        const std::size_t i = static_cast<std::size_t>(at - outline.begin()), n = outline.size();
        const Point before = outline[(i + n - 1) % n], after = outline[(i + 1) % n];
        const double cross = toMm(end.x - before.x) * toMm(after.y - before.y) - toMm(end.y - before.y) * toMm(after.x - before.x);
        if (std::abs(cross) < 1e-6) outline.erase(at);
    }
}

// `at`: where along the side the middle of the tab goes (x on the bottom and the top, y on the left and the right);
// without it the middle of the longest straight piece, `shift` from it.
std::string putOnEdge(Board& board, const EdgeConnector& connector, BoardSide side, const Coord* at, Coord shift, const std::string& reference) {
    if (board.outline.size() < 3) return "The board has no outline";
    if (const std::string wrong = edgeConnectorTrouble(connector); !wrong.empty()) return wrong;
    const int there = board.findFootprint(reference);
    if (there >= 0 && board.footprints[static_cast<std::size_t>(there)].name != connector.name) return reference + " is another part of the board";
    if (there >= 0 && !tabInOutline(board, board.footprints[static_cast<std::size_t>(there)]).empty()) return reference + " is on the edge already";
    const std::array<Vec2, 4> outwards = {Vec2{0, -1}, Vec2{0, 1}, Vec2{-1, 0}, Vec2{1, 0}};
    const Vec2 out = outwards[static_cast<std::size_t>(side)];
    const double turn = kSideTurns[static_cast<std::size_t>(side)];
    const std::vector<Point> plain = outlineWithoutTabs(board);
    const OutlineSize size = outlineSize(plain);
    // The furthest out the board goes on that side, the tabs already there left out.
    double edge = -1e300;
    for (Point p : plain) edge = std::max(edge, static_cast<double>(p.x) * out.x + static_cast<double>(p.y) * out.y);
    const double middleOut = (static_cast<double>(size.low.x + size.high.x) * out.x + static_cast<double>(size.low.y + size.high.y) * out.y) / 2;
    const auto run = [&](Point p) { return static_cast<double>(out.x == 0 ? p.x : p.y); };
    int best = -1;
    double reach = -1e300, longest = 0;
    const std::size_t n = board.outline.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Point p = board.outline[i], q = board.outline[(i + 1) % n];
        const double far = static_cast<double>(p.x) * out.x + static_cast<double>(p.y) * out.y, long_ = std::abs(run(q) - run(p));
        if (!(out.x == 0 ? p.y == q.y : p.x == q.x) || long_ < 1 || far > edge + 0.5 || far < middleOut) continue;
        if (at && (static_cast<double>(*at) < std::min(run(p), run(q)) || static_cast<double>(*at) > std::max(run(p), run(q)))) continue;
        if (best < 0 || far > reach + 0.5 || (far > reach - 0.5 && long_ > longest)) best = static_cast<int>(i), reach = far, longest = long_;
    }
    if (best < 0) return "The board has no straight edge on that side";
    const Point p = board.outline[static_cast<std::size_t>(best)], q = board.outline[(static_cast<std::size_t>(best) + 1) % n];

    const std::vector<Point> tab = edgeTab(connector);
    const Point base = turned({(tab.front().x + tab.back().x) / 2, tab.front().y}, turn);
    Point middle{(p.x + q.x) / 2, (p.y + q.y) / 2};
    (out.x == 0 ? middle.x : middle.y) = at ? *at : (out.x == 0 ? middle.x : middle.y) + shift;
    const Point position{middle.x - base.x, middle.y - base.y};
    std::vector<Point> way = placed(tab, position, turn);
    if ((run(way.front()) < run(way.back())) != (run(p) < run(q))) std::reverse(way.begin(), way.end());   // from p to q, as the outline goes
    const double low = std::min(run(p), run(q)), high = std::max(run(p), run(q));
    if (std::min(run(way.front()), run(way.back())) < low - 0.5 || std::max(run(way.front()), run(way.back())) > high + 0.5) {
        return "The connector needs " + trimmed(toMm(tab.back().x - tab.front().x)) + " mm of a straight edge there, the edge has " + trimmed(longest / 1e6) + " mm";
    }
    Footprint footprint = edgeFootprint(connector);
    footprint.reference = reference;
    footprint.position = position;
    footprint.rotation = turn;
    footprint.locked = true;   // it belongs to the outline: moved alone it would hang in the air
    if (there >= 0) {
        Footprint& old = board.footprints[static_cast<std::size_t>(there)];
        for (Pad& pad : footprint.pads) {
            for (const Pad& had : old.pads) {
                if (had.name == pad.name) pad.net = had.net;
            }
        }
        footprint.value = old.value;
        footprint.fields.insert(old.fields.begin(), old.fields.end());
        footprint.schematicFields = old.schematicFields;
        old = footprint;
    } else {
        board.footprints.push_back(footprint);
    }
    board.outline.insert(board.outline.begin() + best + 1, way.begin(), way.end());
    tidy(board.outline);
    Keepout around;
    around.outline = placed(fingerRoom(connector), position, turn);
    around.tracks = false;
    board.keepouts.push_back(around);
    return {};
}

}  // namespace

std::string addEdgeConnector(Board& board, const EdgeConnector& connector, BoardSide side, Coord shift, const std::string& reference) {
    return putOnEdge(board, connector, side, nullptr, shift, reference);
}

std::vector<Point> outlineWithoutTabs(const Board& board) {
    std::vector<Point> outline = board.outline;
    for (const Footprint& footprint : board.footprints) {
        const std::vector<Point> tab = tabInOutline(board, footprint);
        if (!tab.empty()) takeTabOut(outline, tab);
    }
    return outline;
}

std::string replaceOutline(Board& board, const std::vector<Point>& outline) {
    struct There {
        std::string reference;
        EdgeConnector connector;
        BoardSide side = BoardSide::Bottom;
        Coord fromMiddle = 0;
    };
    std::vector<There> connectors;
    const OutlineSize before = outlineSize(outlineWithoutTabs(board)), after = outlineSize(outline);
    const auto middle = [](const OutlineSize& size, BoardSide side) {
        return side == BoardSide::Bottom || side == BoardSide::Top ? (size.low.x + size.high.x) / 2 : (size.low.y + size.high.y) / 2;
    };
    for (Footprint& footprint : board.footprints) {
        const std::vector<Point> tab = tabInOutline(board, footprint);
        if (tab.empty()) continue;
        There one;
        one.reference = footprint.reference;
        edgeConnectorOf(footprint, one.connector);
        for (std::size_t k = 0; k < kSideTurns.size(); ++k) if (std::abs(footprint.rotation - kSideTurns[k]) < 1) one.side = static_cast<BoardSide>(k);
        const bool level = one.side == BoardSide::Bottom || one.side == BoardSide::Top;
        one.fromMiddle = (level ? tab.front().x + tab.back().x : tab.front().y + tab.back().y) / 2 - middle(before, one.side);
        connectors.push_back(one);
        const std::vector<Point> room = placed(fingerRoom(one.connector), footprint.position, footprint.rotation);
        board.keepouts.erase(std::remove_if(board.keepouts.begin(), board.keepouts.end(), [&](const Keepout& keepout) { return keepout.outline == room; }), board.keepouts.end());
        footprint.locked = false;
    }
    board.outline = outline;
    std::string trouble;
    for (const There& one : connectors) {
        const Coord at = middle(after, one.side) + one.fromMiddle;
        const std::string why = putOnEdge(board, one.connector, one.side, &at, 0, one.reference);
        if (!why.empty()) trouble += (trouble.empty() ? "" : "\n") + one.reference + ": " + why;
    }
    return trouble;
}

void removeEdgeConnector(Board& board, int index) {
    if (index < 0 || index >= static_cast<int>(board.footprints.size())) return;
    const Footprint footprint = board.footprints[static_cast<std::size_t>(index)];
    const std::vector<Point> tab = tabInOutline(board, footprint);
    if (!tab.empty()) {
        takeTabOut(board.outline, tab);
        EdgeConnector connector;
        edgeConnectorOf(footprint, connector);
        const std::vector<Point> room = placed(fingerRoom(connector), footprint.position, footprint.rotation);
        board.keepouts.erase(std::remove_if(board.keepouts.begin(), board.keepouts.end(), [&](const Keepout& keepout) { return keepout.outline == room; }), board.keepouts.end());
    }
    board.footprints.erase(board.footprints.begin() + index);
}

// ---- holes and parts at the edge ----------------------------------------------------

const std::vector<ScrewSize>& screwSizes() {
    // The holes as KiCad has them (ISO 273, a little wider for the small ones); heads of cheese-head screws, ISO 14580.
    static const std::vector<ScrewSize> sizes = {{"M1.6", 1.8, 3.2}, {"M2", 2.2, 4.4}, {"M2.5", 2.7, 5.4}, {"M3", 3.2, 6.4}, {"M3.5", 3.7, 7.4},
                                                 {"M4", 4.3, 8.6},   {"M5", 5.3, 10.6}, {"M6", 6.4, 12.8}, {"M8", 8.4, 16.8}, {"M10", 10.5, 21}};
    return sizes;
}

Footprint screwHole(const std::string& screw, double hole, double head, ScrewHole kind) {
    Footprint footprint;
    footprint.name = "MountingHole_" + trimmed(hole) + "mm" + (screw.empty() ? "" : "_" + screw) +
                     (kind == ScrewHole::Bare ? "" : kind == ScrewHole::Ring ? "_Pad" : "_Pad_Via");
    footprint.fields = {{"license", "CC0-1.0"}, {"source", "ctrlEDA basic library"}};
    head = std::max(head, hole + 0.6);
    Pad pad;
    pad.shape = PadShape::Circle;
    pad.drill = fromMm(hole);
    pad.noPaste = true;
    if (kind == ScrewHole::Bare) {
        pad.type = PadType::Mechanical;
        pad.width = pad.height = pad.drill;
    } else {
        pad.name = "1";
        pad.type = PadType::ThroughHole;
        pad.width = pad.height = fromMm(head);
    }
    footprint.pads.push_back(pad);
    if (kind == ScrewHole::RingWithVias) {
        // Eight in the middle of the ring; they carry the current and hold the ring when the screw is tightened.
        const double ring = (head - hole) / 2, drill = std::clamp(ring / 3, 0.2, 0.5), away = (head + hole) / 4;
        for (int k = 0; k < 8; ++k) {
            Pad via = pad;
            via.drill = fromMm(drill);
            via.width = via.height = fromMm(std::min(drill + 0.3, ring));
            via.offset = {fromMm(away * std::cos(kPi * k / 4)), fromMm(away * std::sin(kPi * k / 4))};
            footprint.pads.push_back(via);
        }
    }
    // The room of the head on both sides.
    for (const bool back : {false, true}) {
        FootprintGraphic room;
        room.kind = FootprintGraphic::Kind::Circle;
        room.layer = DrawLayer::Courtyard;
        room.back = back;
        room.radius = fromMm(head / 2 + 0.25);
        room.width = 50'000;
        footprint.graphics.push_back(room);
    }
    return footprint;
}

std::vector<Point> cornerPlaces(const Board& board, Coord fromEdge) {
    std::vector<Point> places;
    if (board.outline.size() < 3) return places;
    const OutlineSize size = outlineSize(board.outline);
    if (size.width() <= 2 * fromEdge || size.height() <= 2 * fromEdge) return places;
    for (Point at : {Point{size.low.x + fromEdge, size.low.y + fromEdge}, Point{size.high.x - fromEdge, size.low.y + fromEdge},
                     Point{size.high.x - fromEdge, size.high.y - fromEdge}, Point{size.low.x + fromEdge, size.high.y - fromEdge}}) {
        if (insidePolygon(toVec(at), board.outline)) places.push_back(at);
    }
    return places;
}

std::string freeReference(const Board& board, const std::string& letters) {
    std::set<std::string> used;
    for (const Footprint& footprint : board.footprints) used.insert(footprint.reference);
    const Schematic all = flattenSchematic(board.schematic);
    for (const SchSymbol& symbol : all.symbols) used.insert(symbol.reference);
    for (int number = 1;; ++number) {
        const std::string reference = letters + std::to_string(number);
        if (!used.count(reference)) return reference;
    }
}

bool putAtEdge(Board& board, int index, Coord over) {
    if (index < 0 || index >= static_cast<int>(board.footprints.size()) || board.outline.size() < 3) return false;
    Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
    if (footprint.locked) return false;
    struct Box {
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        void add(double x, double y, double r = 0) { x0 = std::min(x0, x - r), y0 = std::min(y0, y - r), x1 = std::max(x1, x + r), y1 = std::max(y1, y + r); }
        bool any() const { return x1 >= x0; }
    };
    // In the footprint's own coordinates: its pads, and its body as drawn (for lack of that its courtyard).
    Box pads, body, yard;
    for (const Pad& pad : footprint.pads) pads.add(static_cast<double>(pad.offset.x), static_cast<double>(pad.offset.y), static_cast<double>(std::max(pad.width, pad.height)) / 2);
    for (const FootprintGraphic& graphic : footprint.graphics) {
        if (graphic.kind == FootprintGraphic::Kind::Text || (graphic.layer != DrawLayer::Fabrication && graphic.layer != DrawLayer::Courtyard)) continue;
        Box& box = graphic.layer == DrawLayer::Fabrication ? body : yard;
        if (graphic.kind == FootprintGraphic::Kind::Circle) box.add(static_cast<double>(graphic.a.x), static_cast<double>(graphic.a.y), static_cast<double>(graphic.radius));
        else for (Point p : graphic.kind == FootprintGraphic::Kind::Polygon ? graphic.points : graphicPath(graphic)) box.add(static_cast<double>(p.x), static_cast<double>(p.y));
    }
    if (!body.any()) body = yard.any() ? yard : pads;
    if (!body.any()) return false;
    // The nearest straight piece, by the middle of the body as it stands.
    const auto world = [&](double x, double y) {
        if (footprint.side == Side::Back) x = -x;
        const double radians = footprint.rotation * kPi / 180;
        return Vec2{static_cast<double>(footprint.position.x) + x * std::cos(radians) - y * std::sin(radians), static_cast<double>(footprint.position.y) + x * std::sin(radians) + y * std::cos(radians)};
    };
    const Vec2 centre = world((body.x0 + body.x1) / 2, (body.y0 + body.y1) / 2);
    const std::size_t n = board.outline.size();
    double nearest = 1e300;
    Vec2 a, b;
    const double least = std::min(body.x1 - body.x0, body.y1 - body.y0) / 2;   // the short pieces of a round corner are no place to stand on
    for (const bool any : {false, true}) {
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2 p = toVec(board.outline[i]), q = toVec(board.outline[(i + 1) % n]);
            if (length({q.x - p.x, q.y - p.y}) < (any ? 1 : least)) continue;
            const double gap = pointSegmentDistance(centre, p, q);
            if (gap < nearest) nearest = gap, a = p, b = q;
        }
        if (nearest < 1e299) break;
    }
    if (nearest > 1e299) return false;
    const double long_ = length({b.x - a.x, b.y - a.y});
    const Vec2 along{(b.x - a.x) / long_, (b.y - a.y) / long_};
    const double turnsLeft = area(board.outline) > 0 ? 1 : -1;
    const Vec2 out{along.y * turnsLeft, -along.x * turnsLeft};
    // Where the plug goes in: the side of the body its pads are furthest from.
    const double size = std::max(body.x1 - body.x0, body.y1 - body.y0);
    const std::array<double, 4> free = {pads.y0 - body.y0, body.x1 - pads.x1, body.y1 - pads.y1, pads.x0 - body.x0};   // down, right, up, left
    const std::size_t front = static_cast<std::size_t>(std::max_element(free.begin(), free.end()) - free.begin());
    const std::size_t behind = (front + 2) % 4;
    if (pads.any() && free[front] - free[behind] > 0.1 * size) {
        std::array<double, 4> direction = {270, 0, 90, 180};
        double own = direction[front];
        if (footprint.side == Side::Back) own = 180 - own;
        footprint.rotation = std::fmod(std::atan2(out.y, out.x) * 180 / kPi - own + 720, 360);
        // To the nearest hundredth of a degree: a straight edge gives a straight number.
        footprint.rotation = std::round(footprint.rotation * 100) / 100;
        if (footprint.rotation >= 360) footprint.rotation = 0;
    }
    double furthest = -1e300;
    for (const auto& [x, y] : {std::pair{body.x0, body.y0}, std::pair{body.x1, body.y0}, std::pair{body.x1, body.y1}, std::pair{body.x0, body.y1}}) {
        const Vec2 at = world(x, y);
        furthest = std::max(furthest, (at.x - a.x) * out.x + (at.y - a.y) * out.y);
    }
    const double move = static_cast<double>(over) - furthest;
    footprint.position = {footprint.position.x + toCoord(out.x * move), footprint.position.y + toCoord(out.y * move)};
    return true;
}

}  // namespace ctrleda::core
