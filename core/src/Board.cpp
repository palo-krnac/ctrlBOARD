#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Calc.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/core/OutlineFont.h"
#include "ctrlboard/core/StrokeFont.h"

#include <type_traits>
#include <cctype>

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <cstdio>
#include <functional>

namespace ctrlboard::core {

Board::Board() { nets.push_back({}); }

int Board::addNet(const std::string& netName) {
    const int existing = findNet(netName);
    if (existing >= 0) {
        return existing;
    }
    nets.push_back({netName, 0});
    return static_cast<int>(nets.size()) - 1;
}

int Board::findNet(const std::string& netName) const {
    for (std::size_t i = 1; i < nets.size(); ++i) {
        if (nets[i].name == netName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findFootprint(const std::string& reference) const {
    for (std::size_t i = 0; i < footprints.size(); ++i) {
        if (footprints[i].reference == reference) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Coord Board::clearanceAt(int a, int b, Point where, int layer) const {
    Coord clearance = clearanceBetween(a, b);
    for (const RuleArea& area : ruleAreas) {
        if (area.clearance > 0 && area.outline.size() >= 3 && (area.layer < 0 || layer < 0 || area.layer == layer) && insidePolygon(toVec(where), area.outline)) {
            clearance = area.clearance;
        }
    }
    return clearance;
}

Coord Board::clearanceAround(int a, int b, const Shape& shape, int layer) const {
    const Coord usual = clearanceBetween(a, b);
    if (ruleAreas.empty()) return usual;
    const Vec2 low = shape.min(), high = shape.max();
    const Vec2 middle{(low.x + high.x) / 2, (low.y + high.y) / 2};
    const double grow = static_cast<double>(usual);
    const Vec2 corners[4] = {{low.x - grow, low.y - grow}, {high.x + grow, low.y - grow}, {high.x + grow, high.y + grow}, {low.x - grow, high.y + grow}};
    Coord wider = 0, tighter = 0;
    for (const RuleArea& area : ruleAreas) {
        if (area.clearance <= 0 || area.outline.size() < 3 || !(area.layer < 0 || layer < 0 || area.layer == layer)) continue;
        if (area.clearance >= usual) {
            if (insidePolygon(middle, area.outline)) wider = std::max(wider, area.clearance);
        } else if (std::all_of(std::begin(corners), std::end(corners), [&](const Vec2& corner) { return insidePolygon(corner, area.outline); })) {
            tighter = tighter > 0 ? std::min(tighter, area.clearance) : area.clearance;
        }
    }
    return wider > 0 ? wider : tighter > 0 ? tighter : usual;
}

int Board::topGroup(int group) const {
    for (int steps = 0; group != 0 && steps < 1000; ++steps) {
        const auto parent = groupParents.find(group);
        if (parent == groupParents.end() || parent->second == 0 || parent->second == group) break;
        group = parent->second;
    }
    return group;
}

bool Board::inGroup(int itemGroup, int group) const {
    if (itemGroup == 0 || group == 0) return false;
    for (int steps = 0; itemGroup != 0 && steps < 1000; ++steps) {
        if (itemGroup == group) return true;
        const auto parent = groupParents.find(itemGroup);
        if (parent == groupParents.end()) return false;
        itemGroup = parent->second;
    }
    return false;
}

int Board::groupWithin(int itemGroup, int entered) const {
    if (entered == 0 || !inGroup(itemGroup, entered)) return topGroup(itemGroup);
    if (itemGroup == entered) return 0;
    for (int steps = 0; steps < 1000; ++steps) {
        const auto parent = groupParents.find(itemGroup);
        if (parent == groupParents.end() || parent->second == entered) break;
        itemGroup = parent->second;
    }
    return itemGroup;
}

int Board::groupAround(const std::vector<int>& footprintIndices, int within) {
    const int around = freeGroup();
    for (int index : footprintIndices) {
        if (index < 0 || index >= static_cast<int>(footprints.size())) continue;
        Footprint& footprint = footprints[static_cast<std::size_t>(index)];
        const int top = groupWithin(footprint.group, within);
        if (top == 0) footprint.group = around;
        else if (top != around) groupParents[top] = around;
    }
    if (within != 0) groupParents[around] = within;
    return around;
}

int Board::ungroupLevel(int group) {
    if (group == 0) return 0;
    const auto own = groupParents.find(group);
    const int up = own == groupParents.end() ? 0 : own->second;
    int touched = 0;
    for (auto it = groupParents.begin(); it != groupParents.end();) {
        if (it->second == group && it->first != group) {
            ++touched;
            if (up == 0) {
                it = groupParents.erase(it);
                continue;
            }
            it->second = up;
        }
        ++it;
    }
    for (Footprint& footprint : footprints) {
        if (footprint.group == group) footprint.group = up, ++touched;
    }
    if (up == 0) {
        touched += ungroupCopper(group);
    } else {
        const auto lift = [&](auto& items) {
            for (auto& item : items) {
                if (item.group == group) item.group = up, ++touched;
            }
        };
        lift(tracks);
        lift(vias);
        lift(zones);
        lift(keepouts);
        lift(ruleAreas);
    }
    groupParents.erase(group);
    return touched;
}

int Board::freeGroup() const {
    int highest = 0;
    for (const auto& [child, parent] : groupParents) highest = std::max({highest, child, parent});
    for (const Footprint& footprint : footprints) highest = std::max(highest, footprint.group);
    for (const Track& track : tracks) highest = std::max(highest, track.group);
    for (const Via& via : vias) highest = std::max(highest, via.group);
    for (const FootprintGraphic& drawing : drawings) highest = std::max(highest, drawing.group);
    return highest + 1;
}

namespace {

// Every corner of the areas of a group (poured copper, keepouts, areas with rules of their own) put through
// `move`; with `mirror` they go to the mirrored layer as well. Poured copper is emptied, to be poured again.
template <typename Move>
int moveAreas(Board& board, int group, Move move, bool mirror) {
    int count = 0;
    const auto layer = [&](int was) { return was < 0 || !mirror ? was : board.copperLayers - 1 - was; };
    for (Zone& zone : board.zones) {
        if (!board.inGroup(zone.group, group) || zone.outline.empty()) continue;
        for (Point& p : zone.outline) p = move(p);
        if (mirror) std::reverse(zone.outline.begin(), zone.outline.end());
        zone.layer = layer(zone.layer);
        zone.fill.clear();
        zone.filled.clear();
        ++count;
    }
    for (Keepout& keepout : board.keepouts) {
        if (!board.inGroup(keepout.group, group)) continue;
        for (Point& p : keepout.outline) p = move(p);
        if (mirror) std::reverse(keepout.outline.begin(), keepout.outline.end());
        keepout.layer = layer(keepout.layer);
        ++count;
    }
    for (RuleArea& area : board.ruleAreas) {
        if (!board.inGroup(area.group, group)) continue;
        for (Point& p : area.outline) p = move(p);
        if (mirror) std::reverse(area.outline.begin(), area.outline.end());
        area.layer = layer(area.layer);
        ++count;
    }
    return count;
}

}  // namespace

int Board::groupCopper(int group) {
    if (group == 0) return 0;
    // The box around the pads of the footprints of the group.
    bool any = false;
    double minX = 0, minY = 0, maxX = 0, maxY = 0;
    for (const Footprint& footprint : footprints) {
        if (!inGroup(footprint.group, group)) continue;
        for (const Pad& pad : footprint.pads) {
            const Shape shape = padShape(footprint, pad);
            const Vec2 low = shape.min(), high = shape.max();
            minX = any ? std::min(minX, low.x) : low.x;
            minY = any ? std::min(minY, low.y) : low.y;
            maxX = any ? std::max(maxX, high.x) : high.x;
            maxY = any ? std::max(maxY, high.y) : high.y;
            any = true;
        }
    }
    if (!any) return 0;
    const auto inside = [&](Point p) {
        return static_cast<double>(p.x) >= minX && static_cast<double>(p.x) <= maxX && static_cast<double>(p.y) >= minY && static_cast<double>(p.y) <= maxY;
    };
    int joined = 0;
    for (Track& track : tracks) {
        if (track.group == 0 && inside(track.a) && inside(track.b)) {
            track.group = group;
            ++joined;
        }
    }
    for (Via& via : vias) {
        if (via.group == 0 && inside(via.position)) {
            via.group = group;
            ++joined;
        }
    }
    // Areas that lie wholly within the box: the pour under a part, its keepout, its rules.
    const auto within = [&](const std::vector<Point>& outline) {
        return !outline.empty() && std::all_of(outline.begin(), outline.end(), inside);
    };
    for (Zone& zone : zones) {
        if (zone.group == 0 && within(zone.outline)) zone.group = group, ++joined;
    }
    for (Keepout& keepout : keepouts) {
        if (keepout.group == 0 && within(keepout.outline)) keepout.group = group, ++joined;
    }
    for (RuleArea& area : ruleAreas) {
        if (area.group == 0 && within(area.outline)) area.group = group, ++joined;
    }
    return joined;
}

int Board::ungroupCopper(int group) {
    if (group == 0) return 0;
    int left = 0;
    for (Track& track : tracks) {
        if (track.group == group) track.group = 0, ++left;
    }
    for (Via& via : vias) {
        if (via.group == group) via.group = 0, ++left;
    }
    for (Zone& zone : zones) {
        if (zone.group == group) zone.group = 0, ++left;
    }
    for (Keepout& keepout : keepouts) {
        if (keepout.group == group) keepout.group = 0, ++left;
    }
    for (RuleArea& area : ruleAreas) {
        if (area.group == group) area.group = 0, ++left;
    }
    return left;
}

Board::Route Board::routeOf(std::size_t start) const {
    Route route;
    if (start >= tracks.size()) return route;
    const int net = tracks[start].net;
    const auto inPad = [&](Point p) {
        for (const Footprint& footprint : footprints) {
            for (const Pad& pad : footprint.pads) {
                if (pad.net == net && distance(toVec(p), padShape(footprint, pad)) <= 0.0) return true;
            }
        }
        return false;
    };
    // The via of the net at a point, or -1.
    const auto viaAt = [&](Point p) {
        for (std::size_t i = 0; i < vias.size(); ++i) {
            if (vias[i].net == net && vias[i].position == p) return static_cast<int>(i);
        }
        return -1;
    };
    std::vector<bool> taken(tracks.size(), false), viaTaken(vias.size(), false);
    std::vector<std::size_t> open{start};
    taken[start] = true;
    while (!open.empty()) {
        const std::size_t at = open.back();
        open.pop_back();
        route.tracks.push_back(at);
        for (Point end : {tracks[at].a, tracks[at].b}) {
            if (inPad(end)) continue;
            const int via = viaAt(end);
            // The tracks that meet here: on the layer of this one, or on any layer the via joins.
            std::vector<std::size_t> meeting;
            for (std::size_t i = 0; i < tracks.size(); ++i) {
                const Track& other = tracks[i];
                if (i == at || other.net != net || other.teardrop || (other.a != end && other.b != end)) continue;
                const bool joined = other.layer == tracks[at].layer ||
                                    (via >= 0 && viaOnLayer(*this, vias[static_cast<std::size_t>(via)], other.layer) &&
                                     viaOnLayer(*this, vias[static_cast<std::size_t>(via)], tracks[at].layer));
                if (joined) meeting.push_back(i);
            }
            if (meeting.size() != 1) continue;  // the end of the route, or a branch
            if (via >= 0 && !viaTaken[static_cast<std::size_t>(via)]) {
                viaTaken[static_cast<std::size_t>(via)] = true;
                route.vias.push_back(static_cast<std::size_t>(via));
            }
            if (!taken[meeting[0]]) {
                taken[meeting[0]] = true;
                open.push_back(meeting[0]);
            }
        }
    }
    std::sort(route.tracks.begin(), route.tracks.end());
    std::sort(route.vias.begin(), route.vias.end());
    return route;
}

int Board::setCopperGroup(const std::vector<std::size_t>& trackIndices, const std::vector<std::size_t>& viaIndices, int group) {
    int changed = 0;
    for (std::size_t index : trackIndices) {
        if (index < tracks.size() && !tracks[index].teardrop && tracks[index].group != group) tracks[index].group = group, ++changed;
    }
    for (std::size_t index : viaIndices) {
        if (index < vias.size() && vias[index].group != group) vias[index].group = group, ++changed;
    }
    return changed;
}

int Board::moveGroup(int group, Point by) {
    if (group == 0 || (by.x == 0 && by.y == 0)) return 0;
    int moved = 0;
    for (Footprint& footprint : footprints) {
        if (inGroup(footprint.group, group) && !footprint.locked) {
            footprint.position = {footprint.position.x + by.x, footprint.position.y + by.y};
            ++moved;
        }
    }
    for (Track& track : tracks) {
        if (inGroup(track.group, group) && !track.locked) {
            track.a = {track.a.x + by.x, track.a.y + by.y};
            track.b = {track.b.x + by.x, track.b.y + by.y};
            ++moved;
        }
    }
    for (Via& via : vias) {
        if (inGroup(via.group, group) && !via.locked) {
            via.position = {via.position.x + by.x, via.position.y + by.y};
            ++moved;
        }
    }
    moved += moveAreas(*this, group, [&](Point p) { return Point{p.x + by.x, p.y + by.y}; }, false);
    return moved;
}

int Board::rotateGroup(int group, Point around) {
    if (group == 0) return 0;
    for (const Footprint& footprint : footprints) {
        if (inGroup(footprint.group, group) && footprint.locked) return 0;
    }
    const auto turned = [&](Point p) { return Point{around.x - (p.y - around.y), around.y + (p.x - around.x)}; };
    int count = 0;
    for (Footprint& footprint : footprints) {
        if (!inGroup(footprint.group, group)) continue;
        footprint.position = turned(footprint.position);
        footprint.rotation = std::fmod(footprint.rotation + 90.0, 360.0);
        ++count;
    }
    if (count == 0) return 0;
    for (Track& track : tracks) {
        if (inGroup(track.group, group) && !track.locked) {
            track.a = turned(track.a);
            track.b = turned(track.b);
            ++count;
        }
    }
    for (Via& via : vias) {
        if (inGroup(via.group, group) && !via.locked) {
            via.position = turned(via.position);
            ++count;
        }
    }
    count += moveAreas(*this, group, turned, false);
    return count;
}

int Board::flipGroup(int group, Point around) {
    if (group == 0) return 0;
    for (const Footprint& footprint : footprints) {
        if (inGroup(footprint.group, group) && footprint.locked) return 0;
    }
    const auto mirrored = [&](Point p) { return Point{2 * around.x - p.x, p.y}; };
    int count = 0;
    for (Footprint& footprint : footprints) {
        if (!inGroup(footprint.group, group)) continue;
        footprint.position = mirrored(footprint.position);
        footprint.side = footprint.side == Side::Front ? Side::Back : Side::Front;
        // Seen in a mirror a turn goes the other way round.
        footprint.rotation = std::fmod(360.0 - std::fmod(footprint.rotation, 360.0), 360.0);
        ++count;
    }
    if (count == 0) return 0;
    for (Track& track : tracks) {
        if (inGroup(track.group, group) && !track.locked) {
            track.a = mirrored(track.a);
            track.b = mirrored(track.b);
            track.bow = -track.bow;   // an arc mirrored bends the other way
            track.layer = copperLayers - 1 - track.layer;
            ++count;
        }
    }
    for (Via& via : vias) {
        if (inGroup(via.group, group) && !via.locked) {
            via.position = mirrored(via.position);
            if (!viaIsThrough(*this, via)) {
                // A blind or buried via goes to the other side with the tracks it joins.
                const int first = copperLayers - 1 - viaLastLayer(*this, via), last = copperLayers - 1 - viaFirstLayer(*this, via);
                via.from = first;
                via.to = last;
            }
            ++count;
        }
    }
    count += moveAreas(*this, group, mirrored, true);
    return count;
}

int Board::flipBlock(const std::vector<int>& footprintIndices, const std::vector<int>& trackIndices, const std::vector<int>& viaIndices, Point around) {
    const auto mirrored = [&](Point p) { return Point{2 * around.x - p.x, p.y}; };
    int count = 0;
    for (int index : footprintIndices) {
        if (index < 0 || index >= static_cast<int>(footprints.size())) continue;
        Footprint& footprint = footprints[static_cast<std::size_t>(index)];
        if (footprint.locked) continue;
        footprint.position = mirrored(footprint.position);
        footprint.side = footprint.side == Side::Front ? Side::Back : Side::Front;
        footprint.rotation = std::fmod(360.0 - std::fmod(footprint.rotation, 360.0), 360.0);
        ++count;
    }
    for (int index : trackIndices) {
        if (index < 0 || index >= static_cast<int>(tracks.size())) continue;
        Track& track = tracks[static_cast<std::size_t>(index)];
        if (track.locked) continue;
        track.a = mirrored(track.a);
        track.b = mirrored(track.b);
        track.bow = -track.bow;
        track.layer = copperLayers - 1 - track.layer;
        ++count;
    }
    for (int index : viaIndices) {
        if (index < 0 || index >= static_cast<int>(vias.size())) continue;
        Via& via = vias[static_cast<std::size_t>(index)];
        if (via.locked) continue;
        via.position = mirrored(via.position);
        if (!viaIsThrough(*this, via)) {
            const int first = copperLayers - 1 - viaLastLayer(*this, via), last = copperLayers - 1 - viaFirstLayer(*this, via);
            via.from = first;
            via.to = last;
        }
        ++count;
    }
    return count;
}

void Board::addGroupedDrawings(std::vector<FootprintGraphic> made) {
    const int group = made.size() > 1 ? freeGroup() : 0;
    for (FootprintGraphic& drawing : made) {
        drawing.group = group;
        drawings.push_back(std::move(drawing));
    }
}

namespace {

// The point at a share of the way along a row of points, and the share at which a point lies nearest to it.
Point pointOnWay(const std::vector<Point>& way, double share) {
    if (way.empty()) return {};
    const auto piece = [&](std::size_t i) { return std::hypot(static_cast<double>(way[i].x - way[i - 1].x), static_cast<double>(way[i].y - way[i - 1].y)); };
    double total = 0;
    for (std::size_t i = 1; i < way.size(); ++i) total += piece(i);
    double left = total * std::clamp(share, 0.0, 1.0);
    for (std::size_t i = 1; i < way.size(); ++i) {
        const double length = piece(i);
        if (left <= length || i + 1 == way.size()) {
            const double u = length > 0 ? std::min(1.0, left / length) : 0;
            return {way[i - 1].x + static_cast<Coord>(std::llround(static_cast<double>(way[i].x - way[i - 1].x) * u)),
                    way[i - 1].y + static_cast<Coord>(std::llround(static_cast<double>(way[i].y - way[i - 1].y) * u))};
        }
        left -= length;
    }
    return way.back();
}

double shareOfWay(const std::vector<Point>& way, Point point) {
    double total = 0, best = 0, nearest = 1e300;
    for (std::size_t i = 1; i < way.size(); ++i) {
        const double dx = static_cast<double>(way[i].x - way[i - 1].x), dy = static_cast<double>(way[i].y - way[i - 1].y), length = std::hypot(dx, dy);
        if (length <= 0) continue;
        const double u = std::clamp((static_cast<double>(point.x - way[i - 1].x) * dx + static_cast<double>(point.y - way[i - 1].y) * dy) / (length * length), 0.0, 1.0);
        const double away = std::hypot(static_cast<double>(way[i - 1].x - point.x) + dx * u, static_cast<double>(way[i - 1].y - point.y) + dy * u);
        if (away < nearest) nearest = away, best = total + length * u;
        total += length;
    }
    return total > 0 ? best / total : 0;
}

// The point of a drawing a dimension holds on to (see DimensionEnd::drawing); false when it no longer has it.
bool drawingPoint(const FootprintGraphic& drawing, int side, double along, Point& now) {
    switch (drawing.kind) {
        case FootprintGraphic::Kind::Line: now = pointOnWay({drawing.a, drawing.b}, along); return true;
        case FootprintGraphic::Kind::Arc: now = pointOnWay(arcPoints(drawing.a, drawing.b, drawing.radius), along); return true;
        case FootprintGraphic::Kind::Circle: {
            now = drawing.a;
            if (side != 0) {
                const double angle = along * 2 * 3.14159265358979323846, radius = static_cast<double>(drawing.radius);
                now.x += static_cast<Coord>(std::llround(radius * std::cos(angle)));
                now.y += static_cast<Coord>(std::llround(radius * std::sin(angle)));
            }
            return true;
        }
        case FootprintGraphic::Kind::Polygon: {
            const std::size_t count = drawing.points.size();
            if (side < 0 || static_cast<std::size_t>(side) >= count) return false;   // it has fewer corners now
            now = pointOnWay({drawing.points[static_cast<std::size_t>(side)], drawing.points[(static_cast<std::size_t>(side) + 1) % count]}, along);
            return true;
        }
        case FootprintGraphic::Kind::Text: now = drawing.a; return true;
    }
    return false;
}

// Whether a point lies on a drawing, on what part of it, and the exact place there.
bool drawingAt(const FootprintGraphic& drawing, Point point, int& side, double& along, Point& at) {
    side = 0;
    along = 0;
    const double reach = static_cast<double>(drawing.width) / 2 + 1000.0;   // on its stroke, a micrometre more
    const auto near = [&](Point p) { return std::hypot(static_cast<double>(p.x - point.x), static_cast<double>(p.y - point.y)); };
    const auto onWay = [&](const std::vector<Point>& way) {
        along = shareOfWay(way, point);
        at = pointOnWay(way, along);
        return near(at) <= reach;
    };
    switch (drawing.kind) {
        case FootprintGraphic::Kind::Line: return !(drawing.a == drawing.b) && onWay({drawing.a, drawing.b});
        case FootprintGraphic::Kind::Arc: return onWay(arcPoints(drawing.a, drawing.b, drawing.radius));
        case FootprintGraphic::Kind::Circle: {
            if (near(drawing.a) <= 1000.0) {
                at = drawing.a;
                return true;
            }
            if (std::abs(near(drawing.a) - static_cast<double>(drawing.radius)) > reach) return false;
            along = std::atan2(static_cast<double>(point.y - drawing.a.y), static_cast<double>(point.x - drawing.a.x)) / (2 * 3.14159265358979323846);
            if (along < 0) along += 1;
            side = 1;
            return drawingPoint(drawing, side, along, at);
        }
        case FootprintGraphic::Kind::Polygon:
            for (std::size_t i = 0; i < drawing.points.size(); ++i) {
                if (!onWay({drawing.points[i], drawing.points[(i + 1) % drawing.points.size()]})) continue;
                side = static_cast<int>(i);
                return true;
            }
            return false;
        case FootprintGraphic::Kind::Text: at = drawing.a; return near(at) <= 1000.0;
    }
    return false;
}

// Where an end of a dimension is now; false when what it held on to is gone.
bool endNow(const Board& board, const DimensionEnd& end, Point& now) {
    if (!end.footprint.empty()) {
        const int index = board.findFootprint(end.footprint);
        if (index < 0) return false;
        now = footprintPoint(board.footprints[static_cast<std::size_t>(index)], end.local);
        return true;
    }
    if (end.via > 0) {
        for (const Via& via : board.vias) {
            if (via.id == end.via) {
                now = via.position;
                return true;
            }
        }
        return false;  // deleted, or ripped up and laid anew by the router: the end stays where it was
    }
    if (end.track > 0) {
        for (const Track& track : board.tracks) {
            if (track.id != end.track) continue;
            const double t = std::clamp(end.along, 0.0, 1.0);
            if (track.bow != 0) {
                now = pointOnWay(trackPoints(track), t);   // along the arc: the point at that share of its way
                return true;
            }
            now = {track.a.x + static_cast<Coord>(std::llround(static_cast<double>(track.b.x - track.a.x) * t)),
                   track.a.y + static_cast<Coord>(std::llround(static_cast<double>(track.b.y - track.a.y) * t))};
            return true;
        }
        return false;  // deleted or laid anew: the end stays where it was
    }
    if (end.drawing > 0) {
        for (const FootprintGraphic& drawing : board.drawings) {
            if (drawing.id == end.drawing) return drawingPoint(drawing, end.side, end.along, now);
        }
        return false;  // deleted
    }
    if (end.outline >= 0) {
        if (end.cutout >= static_cast<int>(board.cutouts.size())) return false;
        const std::vector<Point>& ring = end.cutout >= 0 ? board.cutouts[static_cast<std::size_t>(end.cutout)] : board.outline;
        if (end.outline >= static_cast<int>(ring.size())) return false;
        // A ring with another number of corners was redrawn: its corners may have other numbers now.
        if (end.corners > 0 && end.corners != static_cast<int>(ring.size()) && !(ring[static_cast<std::size_t>(end.outline)] == end.at)) return false;
        now = ring[static_cast<std::size_t>(end.outline)];
        return true;
    }
    now = end.at;
    return true;
}

// A point of the board in the footprint's own coordinates: footprintPoint() the other way round.
Point footprintLocal(const Footprint& footprint, Point onBoard) {
    const double x = static_cast<double>(onBoard.x - footprint.position.x), y = static_cast<double>(onBoard.y - footprint.position.y);
    const double angle = -footprint.rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle), s = std::sin(angle);
    const Coord lx = static_cast<Coord>(std::llround(x * c - y * s)), ly = static_cast<Coord>(std::llround(x * s + y * c));
    return {footprint.side == Side::Back ? -lx : lx, ly};
}

}  // namespace

namespace {
DimensionEnd solidEndAt(const Board& board, Point point);
}  // namespace

DimensionEnd dimensionEndAt(const Board& board, Point point) {
    DimensionEnd end = solidEndAt(board, point);
    if (end.held()) return end;
    // Drawings: of a footprint - the end holds on to that footprint -, then of the board.
    int side = 0;
    double along = 0;
    Point at;
    for (const PlacedGraphic& placed : placedGraphics(board)) {
        const FootprintGraphic& drawing = *placed.graphic;
        if (drawing.kind == FootprintGraphic::Kind::Text && placed.footprint >= 0) continue;
        if (placed.footprint >= 0) {
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(placed.footprint)];
            if (footprint.reference.empty() || board.findFootprint(footprint.reference) != placed.footprint) continue;
            FootprintGraphic there = drawing;   // where it lies on the board
            if (placed.points.empty()) continue;
            there.a = placed.points.front();
            there.b = placed.points.back();
            if (drawing.kind == FootprintGraphic::Kind::Polygon) there.points = placed.points;
            if (drawing.kind == FootprintGraphic::Kind::Arc && footprint.side == Side::Back) there.radius = -drawing.radius;
            if (!drawingAt(there, point, side, along, at)) continue;
            end.at = at;
            end.footprint = footprint.reference;
            end.local = footprintLocal(footprint, end.at);
            return end;
        }
        const std::size_t index = static_cast<std::size_t>(&drawing - board.drawings.data());
        const bool ofDimension = drawing.group != 0 && std::any_of(board.layerDimensions.begin(), board.layerDimensions.end(),
                                                                   [&](const LayerDimension& other) { return other.group == drawing.group; });
        if (ofDimension || !drawingAt(drawing, point, side, along, at)) continue;
        end.at = at;
        end.drawing = drawing.id;
        end.drawingIndex = static_cast<int>(index);
        end.side = side;
        end.along = along;
        return end;
    }
    return end;
}

namespace {

DimensionEnd solidEndAt(const Board& board, Point point) {
    DimensionEnd end;
    end.at = point;
    for (const Footprint& footprint : board.footprints) {
        if (footprint.reference.empty() || board.findFootprint(footprint.reference) != static_cast<int>(&footprint - board.footprints.data())) {
            continue;  // a name that is there twice tells no footprint apart
        }
        bool on = footprint.position == point;
        for (std::size_t i = 0; !on && i < footprint.pads.size(); ++i) {
            const Shape shape = padShape(footprint, footprint.pads[i]);
            const Vec2 low = shape.min(), high = shape.max();
            on = static_cast<double>(point.x) >= low.x - 1 && static_cast<double>(point.x) <= high.x + 1 &&
                 static_cast<double>(point.y) >= low.y - 1 && static_cast<double>(point.y) <= high.y + 1;
        }
        if (on) {
            end.footprint = footprint.reference;
            end.local = footprintLocal(footprint, point);
            end.at = footprintPoint(footprint, end.local);
            return end;
        }
    }
    for (std::size_t i = 0; i < board.vias.size(); ++i) {
        const Via& via = board.vias[i];
        const double dx = static_cast<double>(point.x - via.position.x), dy = static_cast<double>(point.y - via.position.y);
        if (std::hypot(dx, dy) <= static_cast<double>(via.diameter) / 2.0 + 1.0) {
            end.via = via.id;
            end.viaIndex = static_cast<int>(i);
            end.at = via.position;  // the centre: a via is measured from the middle of its hole
            return end;
        }
    }
    // On a track: where along it (an arc by the share of its length).
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const Track& track = board.tracks[i];
        if (track.teardrop || track.a == track.b) continue;
        if (trackDistance(toVec(point), track) > static_cast<double>(track.width) / 2.0 + 1.0) continue;
        const double dx = static_cast<double>(track.b.x - track.a.x), dy = static_cast<double>(track.b.y - track.a.y);
        const double t = track.bow != 0 ? shareOfWay(trackPoints(track), point)
                                        : std::clamp((static_cast<double>(point.x - track.a.x) * dx + static_cast<double>(point.y - track.a.y) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
        end.track = track.id;
        end.trackIndex = static_cast<int>(i);
        end.along = t;
        if (track.bow != 0) end.at = pointOnWay(trackPoints(track), t);
        else end.at = {track.a.x + static_cast<Coord>(std::llround(dx * t)), track.a.y + static_cast<Coord>(std::llround(dy * t))};
        return end;
    }
    for (std::size_t i = 0; i < board.outline.size(); ++i) {
        if (board.outline[i] == point) {
            end.outline = static_cast<int>(i);
            end.corners = static_cast<int>(board.outline.size());
            return end;
        }
    }
    for (std::size_t c = 0; c < board.cutouts.size(); ++c) {
        for (std::size_t i = 0; i < board.cutouts[c].size(); ++i) {
            if (board.cutouts[c][i] == point) {
                end.cutout = static_cast<int>(c);
                end.outline = static_cast<int>(i);
                end.corners = static_cast<int>(board.cutouts[c].size());
                return end;
            }
        }
    }
    return end;
}

}  // namespace

int addLayerDimension(Board& board, Point a, Point b, Coord offset, DrawLayer layer, bool back, Coord textSize, bool follow) {
    LayerDimension dimension;
    dimension.a = follow ? dimensionEndAt(board, a) : DimensionEnd{{}, {}, -1, a};
    dimension.b = follow ? dimensionEndAt(board, b) : DimensionEnd{{}, {}, -1, b};
    // A via held on to gets its number now: the first free one.
    for (DimensionEnd* end : {&dimension.a, &dimension.b}) {
        if (end->viaIndex < 0 || end->viaIndex >= static_cast<int>(board.vias.size())) continue;
        Via& via = board.vias[static_cast<std::size_t>(end->viaIndex)];
        if (via.id <= 0) {
            int highest = 0;
            for (const Via& other : board.vias) highest = std::max(highest, other.id);
            via.id = highest + 1;
        }
        end->via = via.id;
        end->viaIndex = -1;
    }
    for (DimensionEnd* end : {&dimension.a, &dimension.b}) {
        if (end->drawingIndex < 0 || end->drawingIndex >= static_cast<int>(board.drawings.size())) continue;
        FootprintGraphic& drawing = board.drawings[static_cast<std::size_t>(end->drawingIndex)];
        if (drawing.id <= 0) {
            int highest = 0;
            for (const FootprintGraphic& other : board.drawings) highest = std::max(highest, other.id);
            drawing.id = highest + 1;
        }
        end->drawing = drawing.id;
        end->drawingIndex = -1;
    }
    // A track held on to gets its number the same way.
    for (DimensionEnd* end : {&dimension.a, &dimension.b}) {
        if (end->trackIndex < 0 || end->trackIndex >= static_cast<int>(board.tracks.size())) continue;
        Track& track = board.tracks[static_cast<std::size_t>(end->trackIndex)];
        if (track.id <= 0) {
            int highest = 0;
            for (const Track& other : board.tracks) highest = std::max(highest, other.id);
            track.id = highest + 1;
        }
        end->track = track.id;
        end->trackIndex = -1;
    }
    const std::vector<FootprintGraphic> made = dimensionDrawings(dimension.a.at, dimension.b.at, offset, layer, back, textSize);
    if (made.empty()) {
        return 0;
    }
    board.addGroupedDrawings(made);
    if (dimension.a.held() || dimension.b.held()) {
        dimension.group = board.drawings.back().group;
        dimension.offset = offset;
        dimension.layer = layer;
        dimension.back = back;
        dimension.textSize = textSize;
        board.layerDimensions.push_back(dimension);
    }
    return static_cast<int>(made.size());
}

int refreshLayerDimensions(Board& board) {
    int drawn = 0;
    for (std::size_t d = 0; d < board.layerDimensions.size();) {
        LayerDimension& dimension = board.layerDimensions[d];
        const auto drop = [&] { board.layerDimensions.erase(board.layerDimensions.begin() + static_cast<std::ptrdiff_t>(d)); };
        std::vector<std::size_t> own;
        for (std::size_t i = 0; i < board.drawings.size(); ++i) {
            if (dimension.group != 0 && board.drawings[i].group == dimension.group) own.push_back(i);
        }
        // What it looked like when it was drawn last: the drawings may only have been moved as a whole since.
        const std::vector<FootprintGraphic> was = dimensionDrawings(dimension.a.at, dimension.b.at, dimension.offset, dimension.layer, dimension.back, dimension.textSize);
        bool same = !own.empty() && own.size() == was.size();
        Point moved{0, 0};
        for (std::size_t i = 0; same && i < own.size(); ++i) {
            const FootprintGraphic& now = board.drawings[own[i]];
            if (i == 0) moved = {now.a.x - was[0].a.x, now.a.y - was[0].a.y};
            same = now.kind == was[i].kind && now.a.x - was[i].a.x == moved.x && now.a.y - was[i].a.y == moved.y &&
                   (now.kind != FootprintGraphic::Kind::Line || (now.b.x - was[i].b.x == moved.x && now.b.y - was[i].b.y == moved.y));
        }
        // Turned or mirrored as a whole (alone, or with what it measures): the drawings are the old ones under
        // one turn, maybe with a mirror. The ends keep holding; the dimension line goes to the side of the ends
        // and at the distance where its middle was put.
        bool turned = false;
        Vec2 lineMiddle{0, 0};
        if (!same && !own.empty() && own.size() == was.size() && was.size() > 2) {
            const FootprintGraphic& before = was[2];
            const FootprintGraphic& after = board.drawings[own[2]];
            const Vec2 wasWay{static_cast<double>(before.b.x - before.a.x), static_cast<double>(before.b.y - before.a.y)};
            const Vec2 nowWay{static_cast<double>(after.b.x - after.a.x), static_cast<double>(after.b.y - after.a.y)};
            for (const bool mirror : {false, true}) {
                if (turned || after.kind != FootprintGraphic::Kind::Line) break;
                const double sx = mirror ? -1.0 : 1.0;
                const double turn = std::atan2(nowWay.y, nowWay.x) - std::atan2(wasWay.y, sx * wasWay.x);
                const double c = std::cos(turn), sn = std::sin(turn);
                const auto map = [&](Point p) {
                    const double x = sx * static_cast<double>(p.x), y = static_cast<double>(p.y);
                    return Vec2{x * c - y * sn, x * sn + y * c};
                };
                const Vec2 shift{static_cast<double>(after.a.x) - map(before.a).x, static_cast<double>(after.a.y) - map(before.a).y};
                const auto near = [&](Point from, Point to) {
                    const Vec2 m = map(from);
                    return std::hypot(m.x + shift.x - static_cast<double>(to.x), m.y + shift.y - static_cast<double>(to.y)) <= 20.0;
                };
                bool fits = std::abs(std::hypot(wasWay.x, wasWay.y) - std::hypot(nowWay.x, nowWay.y)) <= 20.0;
                for (std::size_t i = 0; fits && i < own.size(); ++i) {
                    const FootprintGraphic& now = board.drawings[own[i]];
                    fits = now.kind == was[i].kind && near(was[i].a, now.a) && (now.kind != FootprintGraphic::Kind::Line || near(was[i].b, now.b));
                }
                if (fits) {
                    turned = true;
                    lineMiddle = {(static_cast<double>(after.a.x) + static_cast<double>(after.b.x)) / 2.0, (static_cast<double>(after.a.y) + static_cast<double>(after.b.y)) / 2.0};
                }
            }
        }
        if (!same && !turned) {
            drop();  // deleted, taken apart or redrawn by hand: plain drawings from now on
            continue;
        }
        if (turned) moved = {0, 0};
        // The layer and the size of the number may have been changed in the window: they stay.
        dimension.layer = board.drawings[own.front()].layer;
        dimension.back = board.drawings[own.front()].back;
        Coord offset = dimension.offset;
        if (moved.x != 0 || moved.y != 0) {
            // Moved as a whole: the ends stay where they hold; the line lies that much further away.
            const double dx = static_cast<double>(dimension.b.at.x - dimension.a.at.x), dy = static_cast<double>(dimension.b.at.y - dimension.a.at.y);
            const double length = std::hypot(dx, dy);
            offset += static_cast<Coord>(std::llround((-dy * static_cast<double>(moved.x) + dx * static_cast<double>(moved.y)) / length));
        }
        // A footprint that got another name but stands where it stood is still the one held on to.
        for (DimensionEnd* end : {&dimension.a, &dimension.b}) {
            if (end->footprint.empty() || board.findFootprint(end->footprint) >= 0) continue;
            const Footprint* found = nullptr;
            int count = 0;
            for (const Footprint& footprint : board.footprints) {
                if (!footprint.reference.empty() && footprintPoint(footprint, end->local) == end->at) {
                    found = &footprint;
                    ++count;
                }
            }
            if (count == 1) end->footprint = found->reference;
        }
        // A ring that got or lost a corner: the corner held on to has another number when it still is where it was.
        for (DimensionEnd* end : {&dimension.a, &dimension.b}) {
            if (end->outline < 0 || end->corners <= 0 || end->cutout >= static_cast<int>(board.cutouts.size())) continue;
            const std::vector<Point>& ring = end->cutout >= 0 ? board.cutouts[static_cast<std::size_t>(end->cutout)] : board.outline;
            if (static_cast<int>(ring.size()) == end->corners) continue;
            const auto same = std::find(ring.begin(), ring.end(), end->at);
            if (same != ring.end()) {
                end->outline = static_cast<int>(same - ring.begin());
                end->corners = static_cast<int>(ring.size());
            }
        }
        // A via or track that is gone (ripped up and laid anew by the router gets a new one): one laid where the
        // end was is taken in its place. When there is none yet, the end waits where it was for one.
        for (DimensionEnd* end : {&dimension.a, &dimension.b}) {
            if (end->via > 0 && std::none_of(board.vias.begin(), board.vias.end(), [&](const Via& via) { return via.id == end->via; })) {
                for (Via& via : board.vias) {
                    if (std::hypot(static_cast<double>(via.position.x - end->at.x), static_cast<double>(via.position.y - end->at.y)) > static_cast<double>(via.diameter) / 2.0 + 1.0) continue;
                    if (via.id <= 0) {
                        int highest = 0;
                        for (const Via& other : board.vias) highest = std::max(highest, other.id);
                        via.id = highest + 1;
                    }
                    end->via = via.id;
                    break;
                }
            }
            if (end->track > 0 && std::none_of(board.tracks.begin(), board.tracks.end(), [&](const Track& track) { return track.id == end->track; })) {
                for (Track& track : board.tracks) {
                    if (track.teardrop || track.a == track.b || track.bow != 0) continue;
                    if (trackDistance(toVec(end->at), track) > static_cast<double>(track.width) / 2.0 + 1.0) continue;
                    if (track.id <= 0) {
                        int highest = 0;
                        for (const Track& other : board.tracks) highest = std::max(highest, other.id);
                        track.id = highest + 1;
                    }
                    const double dx = static_cast<double>(track.b.x - track.a.x), dy = static_cast<double>(track.b.y - track.a.y);
                    end->track = track.id;
                    end->along = std::clamp((static_cast<double>(end->at.x - track.a.x) * dx + static_cast<double>(end->at.y - track.a.y) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
                    break;
                }
            }
        }
        const auto waiting = [&](const DimensionEnd& end) {
            return (end.via > 0 && std::none_of(board.vias.begin(), board.vias.end(), [&](const Via& via) { return via.id == end.via; })) ||
                   (end.track > 0 && std::none_of(board.tracks.begin(), board.tracks.end(), [&](const Track& track) { return track.id == end.track; }));
        };
        Point a = dimension.a.at, b = dimension.b.at;
        if (!endNow(board, dimension.a, a) && !waiting(dimension.a)) dimension.a = DimensionEnd{{}, {}, -1, dimension.a.at};
        if (!endNow(board, dimension.b, b) && !waiting(dimension.b)) dimension.b = DimensionEnd{{}, {}, -1, dimension.b.at};
        if (turned && !(a == b)) {
            // The side and the distance of the dimension line from where its middle went.
            const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length = std::hypot(dx, dy);
            offset = static_cast<Coord>(std::llround((-(lineMiddle.x - static_cast<double>(a.x)) * dy + (lineMiddle.y - static_cast<double>(a.y)) * dx) / length));
        }
        const bool changed = !(a == dimension.a.at) || !(b == dimension.b.at) || moved.x != 0 || moved.y != 0 || turned;
        if (changed && !(a == b)) {
            std::vector<FootprintGraphic> made = dimensionDrawings(a, b, offset, dimension.layer, dimension.back, dimension.textSize);
            for (std::size_t i = 0; i < made.size(); ++i) {
                made[i].group = dimension.group;
                made[i].width = made[i].kind == FootprintGraphic::Kind::Line ? board.drawings[own[i]].width : made[i].width;
                board.drawings[own[i]] = made[i];  // the same places in the list: what is selected stays selected
            }
            dimension.a.at = a;
            dimension.b.at = b;
            dimension.offset = offset;
            ++drawn;
        }
        if (!dimension.a.held() && !dimension.b.held()) {
            drop();  // nothing left to follow
            continue;
        }
        ++d;
    }
    return drawn;
}

Coord Board::minTrackWidthAt(Point where, int layer) const {
    Coord width = rules.minTrackWidth;
    for (const RuleArea& area : ruleAreas) {
        if (area.minTrackWidth > 0 && area.outline.size() >= 3 && (area.layer < 0 || layer < 0 || area.layer == layer) && insidePolygon(toVec(where), area.outline)) {
            width = area.minTrackWidth;
        }
    }
    return width;
}

int Board::findLengthGroup(const std::string& groupName) const {
    for (std::size_t i = 0; i < lengthGroups.size(); ++i) {
        if (lengthGroups[i].name == groupName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findVariant(const std::string& variantName) const {
    for (std::size_t i = 0; i < variants.size(); ++i) {
        if (variants[i].name == variantName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::setPartField(const std::vector<std::string>& references, const std::string& fieldName, const std::string& text) {
    if (fieldName.empty()) return 0;
    const std::set<std::string> wanted(references.begin(), references.end());
    std::set<std::string> changed;
    const auto give = [&](std::map<std::string, std::string>& fields, const std::string& reference) {
        const auto had = fields.find(fieldName);
        if (text.empty() ? had == fields.end() : had != fields.end() && had->second == text) return;
        if (text.empty()) fields.erase(had);
        else fields[fieldName] = text;
        changed.insert(reference);
    };
    std::set<std::string> drawn;
    const std::function<void(Schematic&)> sheet = [&](Schematic& on) {
        for (SchSymbol& symbol : on.symbols) {
            if (symbol.symbol.power || !wanted.count(symbol.reference)) continue;
            give(symbol.fields, symbol.reference);
            drawn.insert(symbol.reference);
        }
        for (Schematic& child : on.children) sheet(child);
    };
    sheet(schematic);
    for (Footprint& footprint : footprints) {
        if (!wanted.count(footprint.reference)) continue;
        give(footprint.fields, footprint.reference);
        // As if the board had just been brought in line with the schematic.
        if (!text.empty() && drawn.count(footprint.reference)) footprint.schematicFields.insert(fieldName);
        else footprint.schematicFields.erase(fieldName);
    }
    return static_cast<int>(changed.size());
}

Board Board::withVariant(const std::string& variantName) const {
    Board built = *this;
    const int index = findVariant(variantName);
    if (index < 0) {
        return built;
    }
    const Variant& variant = variants[static_cast<std::size_t>(index)];
    for (Footprint& footprint : built.footprints) {
        if (variant.notPlaced.count(footprint.reference)) footprint.doNotPlace = true;
        const auto value = variant.values.find(footprint.reference);
        if (value != variant.values.end()) footprint.value = value->second;
        const auto fields = variant.fields.find(footprint.reference);
        if (fields != variant.fields.end()) {
            for (const auto& [name, text] : fields->second) footprint.fields[name] = text;
        }
    }
    built.schematic = schematicOfVariant(variantName);
    return built;
}

Schematic Board::schematicOfVariant(const std::string& variantName) const {
    Schematic built = schematic;
    const int index = findVariant(variantName);
    if (index < 0) {
        return built;
    }
    const Variant& variant = variants[static_cast<std::size_t>(index)];
    const auto apply = [&](auto&& self, Schematic& sheet) -> void {
        for (SchSymbol& symbol : sheet.symbols) {
            if (variant.notPlaced.count(symbol.reference)) symbol.doNotPlace = true;
            const auto value = variant.values.find(symbol.reference);
            if (value != variant.values.end()) symbol.value = value->second;
            const auto fields = variant.fields.find(symbol.reference);
            if (fields != variant.fields.end()) {
                for (const auto& [name, text] : fields->second) symbol.fields[name] = text;
            }
        }
        for (Schematic& child : sheet.children) self(self, child);
    };
    apply(apply, built);
    return built;
}

int Board::findPart(const std::string& partName) const {
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].name == partName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Board::findDimension(const std::string& dimensionName) const {
    for (std::size_t i = 0; i < dimensions.size(); ++i) {
        if (dimensions[i].name == dimensionName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Coord Board::trackWidthOn(int net, int layer) const {
    if (net > 0 && net < static_cast<int>(nets.size()) && nets[net].trackWidth > 0) return nets[net].trackWidth;
    const NetClass* netClass = classOf(net);
    if (netClass && netClass->trackWidth <= 0 && netClass->impedance > 0) {
        const Coord fits = widthForImpedance(*this, layer, netClass->impedance, netClass->coplanarGap);
        if (fits > 0) return fits;
    }
    return trackWidthOf(net);
}

Coord Board::trackWidthOf(int net) const {
    if (net > 0 && net < static_cast<int>(nets.size()) && nets[net].trackWidth > 0) {
        return nets[net].trackWidth;
    }
    const NetClass* netClass = classOf(net);
    return netClass && netClass->trackWidth > 0 ? netClass->trackWidth : rules.trackWidth;
}

const NetClass* Board::classOf(int net) const {
    if (net <= 0 || net >= static_cast<int>(nets.size())) {
        return nullptr;
    }
    for (const NetClass& netClass : rules.classes) {
        for (const std::string& pattern : netClass.patterns) {
            if (matchesPattern(nets[net].name, pattern)) {
                return &netClass;
            }
        }
    }
    return nullptr;
}

Coord Board::clearanceOf(int net) const {
    const NetClass* netClass = classOf(net);
    return netClass && netClass->clearance > 0 ? netClass->clearance : rules.clearance;
}

Coord Board::clearanceBetween(int a, int b) const {
    if (!rules.pairClearances.empty() && a > 0 && b > 0 && a < static_cast<int>(nets.size()) && b < static_cast<int>(nets.size())) {
        const auto fits = [&](const std::string& side, int net) {
            if (side.empty() || side[0] != '@') return matchesPattern(nets[static_cast<std::size_t>(net)].name, side);
            const NetClass* netClass = classOf(net);
            return netClass && matchesPattern(netClass->name, side.substr(1));
        };
        for (const PairClearance& rule : rules.pairClearances) {
            if (rule.clearance > 0 && ((fits(rule.a, a) && fits(rule.b, b)) || (fits(rule.a, b) && fits(rule.b, a)))) return rule.clearance;
        }
    }
    return std::max(clearanceOf(a), clearanceOf(b));
}

Coord Board::widestClearance() const {
    Coord widest = rules.clearance;
    for (const NetClass& netClass : rules.classes) widest = std::max(widest, netClass.clearance);
    for (const PairClearance& rule : rules.pairClearances) widest = std::max(widest, rule.clearance);
    for (const RuleArea& area : ruleAreas) widest = std::max(widest, area.clearance);
    return widest;
}

std::pair<Coord, Coord> Board::viaSizeAt(int net, Point at) const {
    for (const RuleArea& area : ruleAreas) {
        if (area.viaDiameter <= 0 || area.viaDrill <= 0 || area.outline.size() < 3) continue;
        if (insidePolygon(toVec(at), area.outline)) return {area.viaDiameter, area.viaDrill};
    }
    return {viaDiameterOf(net), viaDrillOf(net)};
}

std::string pairClearanceText(const std::vector<PairClearance>& rules) {
    std::string text;
    for (const PairClearance& rule : rules) {
        // In micrometres and finer, without zeros at the end and without the locale's comma.
        std::string mm = std::to_string(rule.clearance / 1'000'000), part = std::to_string(1'000'000 + rule.clearance % 1'000'000).substr(1);
        while (!part.empty() && part.back() == '0') part.pop_back();
        text += rule.a + " : " + rule.b + " = " + mm + (part.empty() ? "" : "." + part) + "\n";
    }
    return text;
}

bool parsePairClearances(const std::string& text, std::vector<PairClearance>& rules, std::string* problem, int* badLine) {
    std::vector<PairClearance> read;
    const auto trimmed = [](const std::string& part) {
        const std::size_t first = part.find_first_not_of(" \t\r"), last = part.find_last_not_of(" \t\r");
        return first == std::string::npos ? std::string() : part.substr(first, last - first + 1);
    };
    int number = 0;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1;
        ++number;
        // '#' only at the start of a line or after a space: a net may be called CS#.
        for (std::size_t hash = line.find('#'); hash != std::string::npos; hash = line.find('#', hash + 1)) {
            if (hash == 0 || line[hash - 1] == ' ' || line[hash - 1] == '\t') {
                line.resize(hash);
                break;
            }
        }
        line = trimmed(line);
        if (line.empty()) continue;
        const auto refuse = [&](const std::string& why) {
            if (badLine) *badLine = number;
            if (problem) *problem = "line " + std::to_string(number) + ": " + why;
            return false;
        };
        const std::size_t equals = line.rfind('='), colon = line.find(" : ");
        if (equals == std::string::npos || colon == std::string::npos || colon > equals) return refuse("write it as  NETS : NETS = clearance in mm");
        PairClearance rule{trimmed(line.substr(0, colon)), trimmed(line.substr(colon + 3, equals - colon - 3)), 0};
        std::string value = trimmed(line.substr(equals + 1));
        if (value.size() > 2 && value.compare(value.size() - 2, 2, "mm") == 0) value = trimmed(value.substr(0, value.size() - 2));
        // Read by hand: the same whatever decimal sign the system uses.
        double mm = 0, scale = 0;
        bool digits = false, fine = true;
        for (const char c : value) {
            if (c >= '0' && c <= '9') {
                digits = true;
                if (scale > 0) mm += (c - '0') * scale, scale /= 10;
                else mm = mm * 10 + (c - '0');
            } else if ((c == '.' || c == ',') && scale == 0) {
                scale = 0.1;
            } else {
                fine = false;
            }
        }
        if (rule.a.empty() || rule.b.empty()) return refuse("both sides need the name of a net, a pattern or @class");
        if (!fine || !digits || mm <= 0 || mm > 100) return refuse("the clearance must be a number of mm above 0 and up to 100");
        rule.clearance = fromMm(mm);
        read.push_back(rule);
    }
    rules = std::move(read);
    return true;
}

Coord Board::viaDiameterOf(int net) const {
    const NetClass* netClass = classOf(net);
    return netClass && netClass->viaDiameter > 0 ? netClass->viaDiameter : rules.viaDiameter;
}

Coord Board::viaDrillOf(int net) const {
    const NetClass* netClass = classOf(net);
    return netClass && netClass->viaDrill > 0 ? netClass->viaDrill : rules.viaDrill;
}

bool matchesPattern(const std::string& name, const std::string& pattern) {
    // The usual two-pointer match with a way back to the last '*'.
    const auto same = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    };
    std::size_t n = 0, p = 0, star = std::string::npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || same(pattern[p], name[n]))) {
            ++n;
            ++p;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = n;
        } else if (star != std::string::npos) {
            p = star + 1;
            n = ++mark;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

const char* severityName(Severity severity) {
    return severity == Severity::Error ? "error" : severity == Severity::Warning ? "warning" : "ignore";
}

Severity parseSeverity(const std::string& name) {
    return name == "warning" ? Severity::Warning : name == "ignore" ? Severity::Ignore : Severity::Error;
}

std::string Board::layerName(int layer) const {
    if (layer <= 0) {
        return "F.Cu";
    }
    if (layer >= copperLayers - 1) {
        return "B.Cu";
    }
    return "In" + std::to_string(layer) + ".Cu";
}

int Board::findLayer(const std::string& layerName_) const {
    for (int layer = 0; layer < copperLayers; ++layer) {
        if (layerName(layer) == layerName_) {
            return layer;
        }
    }
    return -1;
}

void Board::setRectangularOutline(Coord width, Coord height) {
    outline = {{0, 0}, {width, 0}, {width, height}, {0, height}};
}

Point padPosition(const Footprint& footprint, const Pad& pad) {
    // A footprint on the back is seen mirrored left to right.
    const double x = static_cast<double>(footprint.side == Side::Back ? -pad.offset.x : pad.offset.x);
    const double y = static_cast<double>(pad.offset.y);
    const double angle = footprint.rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {footprint.position.x + static_cast<Coord>(std::llround(x * c - y * s)),
            footprint.position.y + static_cast<Coord>(std::llround(x * s + y * c))};
}

PadFit padFit(const Footprint& from, const Footprint& to, double tolerance) {
    // A pad or two more on one side (an exposed pad drawn as one pad or as none, a mounting pad left out)
    // still fits: the pads of the side with fewer must each find their place on the other.
    const std::size_t fewer = std::min(from.pads.size(), to.pads.size()), more = std::max(from.pads.size(), to.pads.size());
    if (fewer < 2 || more - fewer > 2) {
        return {};
    }
    // Pads whose name is on one pad of each side are matched by name, the others to the nearest pad.
    std::map<std::string, int> fromNames, toNames;
    for (const Pad& pad : from.pads) ++fromNames[pad.name];
    for (const Pad& pad : to.pads) ++toNames[pad.name];
    const auto named = [&](const std::string& name) {
        if (name.empty()) return false;
        const auto a = fromNames.find(name), b = toNames.find(name);
        return a != fromNames.end() && b != toNames.end() && a->second == 1 && b->second == 1;
    };
    for (const bool mirrored : {false, true}) {
        for (const int turn : {0, 90, 180, 270}) {
            const double angle = turn * 3.14159265358979323846 / 180.0;
            const double c = std::round(std::cos(angle)), s = std::round(std::sin(angle));
            std::vector<bool> used(to.pads.size(), false);
            bool fits = true;
            // Each pad of `from` turned onto `to`; with fewer pads on `to`, each of those taken back onto `from`
            // instead (the inverse: turned back, then mirrored).
            const bool forward = from.pads.size() <= to.pads.size();
            const std::vector<Pad>& own = forward ? from.pads : to.pads;
            const std::vector<Pad>& other = forward ? to.pads : from.pads;
            used.assign(other.size(), false);
            for (const Pad& pad : own) {
                double x, y;
                if (forward) {
                    const double px = mirrored ? -static_cast<double>(pad.offset.x) : static_cast<double>(pad.offset.x);
                    x = px * c - pad.offset.y * s, y = px * s + pad.offset.y * c;
                } else {
                    const double bx = pad.offset.x * c + pad.offset.y * s, by = -pad.offset.x * s + pad.offset.y * c;
                    x = mirrored ? -bx : bx, y = by;
                }
                int best = -1;
                double bestDistance = tolerance;
                const bool byName = named(pad.name);
                for (std::size_t i = 0; i < other.size(); ++i) {
                    if (used[i] || (byName ? other[i].name != pad.name : named(other[i].name))) continue;
                    const double d = std::hypot(other[i].offset.x - x, other[i].offset.y - y);
                    if (d <= bestDistance) best = static_cast<int>(i), bestDistance = d;
                }
                if (best < 0) {
                    fits = false;
                    break;
                }
                used[static_cast<std::size_t>(best)] = true;
            }
            if (fits) return {turn, mirrored};
        }
    }
    return {};
}

Point footprintPoint(const Footprint& footprint, Point local) {
    const double x = static_cast<double>(footprint.side == Side::Back ? -local.x : local.x);
    const double y = static_cast<double>(local.y);
    const double angle = footprint.rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return {footprint.position.x + static_cast<Coord>(std::llround(x * c - y * s)),
            footprint.position.y + static_cast<Coord>(std::llround(x * s + y * c))};
}

namespace {
const char* const kDrawLayerNames[] = {"SilkS", "Fab", "CrtYd", "Adhes", "Paste", "Mask",
                                       "Dwgs.User", "Cmts.User", "Eco1.User", "Eco2.User", "Edge.Cuts", "Margin"};
constexpr int kSidedLayers = 6;  // the first six exist as F.* and B.*
}  // namespace

std::string drawLayerName(DrawLayer layer, bool back) {
    const int index = static_cast<int>(layer);
    if (index < kSidedLayers) {
        return std::string(back ? "B." : "F.") + kDrawLayerNames[index];
    }
    return kDrawLayerNames[index];
}

bool parseDrawLayer(const std::string& name, DrawLayer& layer, bool& back) {
    for (int index = 0; index < 12; ++index) {
        const std::string plain = kDrawLayerNames[index];
        if (index < kSidedLayers) {
            if (name == "F." + plain || name == "B." + plain) {
                layer = static_cast<DrawLayer>(index);
                back = name[0] == 'B';
                return true;
            }
        } else if (name == plain) {
            layer = static_cast<DrawLayer>(index);
            back = false;
            return true;
        }
    }
    // KiCad's numbered user layers (User.1 to User.9 and more) are drawings for the reader.
    if (name.rfind("User.", 0) == 0) {
        layer = DrawLayer::Drawings;
        back = false;
        return true;
    }
    // Older KiCad files: F.SilkS was F.Silkscreen in some versions, F.CrtYd F.Courtyard.
    if (name == "F.Silkscreen" || name == "B.Silkscreen") {
        layer = DrawLayer::Silkscreen;
        back = name[0] == 'B';
        return true;
    }
    if (name == "F.Courtyard" || name == "B.Courtyard") {
        layer = DrawLayer::Courtyard;
        back = name[0] == 'B';
        return true;
    }
    return false;
}

std::string graphicText(const Footprint& footprint, const FootprintGraphic& graphic) {
    if (graphic.text == "${REFERENCE}" || graphic.text == "REF**" || graphic.text == "%R") {
        return footprint.reference.empty() ? "REF**" : footprint.reference;
    }
    if (graphic.text == "${VALUE}" || graphic.text == "%V") {
        return footprint.value.empty() ? footprint.name : footprint.value;
    }
    // Among other words, as "3x${VALUE}" beside three parts alike; fields of the part by their names as well.
    std::string filled;
    std::size_t from = 0;
    for (std::size_t open; (open = graphic.text.find("${", from)) != std::string::npos;) {
        const std::size_t close = graphic.text.find('}', open);
        if (close == std::string::npos) break;
        const std::string name = graphic.text.substr(open + 2, close - open - 2);
        const auto field = footprint.fields.find(name);
        filled += graphic.text.substr(from, open - from);
        if (name == "REFERENCE") filled += footprint.reference.empty() ? "REF**" : footprint.reference;
        else if (name == "VALUE") filled += footprint.value.empty() ? footprint.name : footprint.value;
        else if (field != footprint.fields.end()) filled += field->second;
        else filled += graphic.text.substr(open, close + 1 - open);
        from = close + 1;
    }
    return filled + graphic.text.substr(from);
}

std::vector<Board::StackLayer> defaultStackup(int copperLayers, Coord thickness) {
    const int coppers = std::max(1, copperLayers);
    const Coord foil = 35'000;
    std::vector<Board::StackLayer> stack;
    const int between = coppers - 1;
    // What is left for the dielectrics; never less than 50 um each.
    const Coord rest = std::max<Coord>(thickness - coppers * foil, between * Coord{50'000});
    const bool prepregs = coppers >= 4 && rest > 2 * Coord{200'000} + (between - 2) * Coord{50'000};
    const Coord prepreg = 200'000;
    for (int layer = 0; layer < coppers; ++layer) {
        const std::string name = layer == 0 ? "F.Cu" : layer == coppers - 1 ? "B.Cu" : "In" + std::to_string(layer) + ".Cu";
        stack.push_back({true, name, foil, 0});
        if (coppers == 1) {
            // One layer of copper lies on its base.
            stack.push_back({false, "core", std::max<Coord>(thickness - foil, 50'000), 4.5});
            break;
        }
        if (layer == between) break;
        const bool outer = layer == 0 || layer == between - 1;
        Coord height;
        if (prepregs && outer) {
            height = prepreg;
        } else {
            const int cores = prepregs ? between - 2 : between;
            const Coord forCores = prepregs ? rest - 2 * prepreg : rest;
            const int index = prepregs ? layer - 1 : layer;
            // The last core takes what rounding left, so the layers add up exactly.
            height = index == cores - 1 ? forCores - (forCores / cores) * (cores - 1) : forCores / cores;
        }
        stack.push_back({false, prepregs && outer ? "prepreg" : "core", height, 4.5});
    }
    return stack;
}

std::string stackupProblem(const std::vector<Board::StackLayer>& stack, int copperLayers) {
    if (stack.empty()) return "the build has no layers";
    if (copperLayers == 1) {
        // A board of one layer: its copper and the base it lies on.
        if (stack.size() != 2 || !stack[0].copper || stack[1].copper) return "a board of one layer is its copper and then its base";
        if (stack[0].thickness <= 0 || stack[1].thickness <= 0) return "every layer needs a thickness";
        if (stack[1].epsilon < 1) return "every dielectric needs a permittivity of 1 at least";
        return {};
    }
    int coppers = 0;
    for (std::size_t i = 0; i < stack.size(); ++i) {
        const Board::StackLayer& layer = stack[i];
        if (layer.copper != (i % 2 == 0)) return "copper and dielectric must take turns, with copper on both faces";
        if (layer.thickness <= 0) return "every layer needs a thickness";
        if (!layer.copper && layer.epsilon < 1) return "every dielectric needs a permittivity of 1 at least";
        coppers += layer.copper ? 1 : 0;
    }
    if (!stack.back().copper) return "copper and dielectric must take turns, with copper on both faces";
    if (coppers != copperLayers) return "the build has " + std::to_string(coppers) + " copper layers, the board has " + std::to_string(copperLayers);
    return {};
}

std::vector<Board::StackLayer> stackupOf(const Board& board) {
    if (!board.stackup.empty() && stackupProblem(board.stackup, board.copperLayers).empty()) return board.stackup;
    return defaultStackup(board.copperLayers, board.thickness);
}

void setStackup(Board& board, const std::vector<Board::StackLayer>& stack) {
    if (stack.empty()) {
        board.stackup.clear();
        return;
    }
    const std::string problem = stackupProblem(stack, board.copperLayers);
    if (!problem.empty()) throw std::invalid_argument(problem);
    board.stackup = stack;
    Coord whole = 0;
    for (const Board::StackLayer& layer : stack) whole += layer.thickness;
    board.thickness = whole;
}

int viaFirstLayer(const Board& board, const Via& via) {
    const int last = std::max(0, board.copperLayers - 1);
    return viaIsThrough(board, via) ? 0 : std::clamp(via.from, 0, last);
}

int viaLastLayer(const Board& board, const Via& via) {
    const int last = std::max(0, board.copperLayers - 1);
    return viaIsThrough(board, via) ? last : std::clamp(via.to, 0, last);
}

bool viaIsThrough(const Board& board, const Via& via) {
    // Anything that is not a proper part of the board counts as through, so a file from a board
    // with other layers cannot leave a via joining nothing.
    const int last = board.copperLayers - 1;
    if (via.to < 0 || via.from < 0 || via.from >= via.to || via.to > last) return true;
    return via.from == 0 && via.to == last;
}

bool viaOnLayer(const Board& board, const Via& via, int layer) {
    return layer >= viaFirstLayer(board, via) && layer <= viaLastLayer(board, via);
}

bool trackArc(const Track& track, TrackArc& arc) {
    const double cx = static_cast<double>(track.b.x - track.a.x), cy = static_cast<double>(track.b.y - track.a.y);
    const double length = std::hypot(cx, cy), height = std::abs(static_cast<double>(track.bow));
    if (track.bow == 0 || length <= 0) return false;
    const double radius = (length * length / 4 + height * height) / (2 * height);
    const double sign = track.bow > 0 ? 1.0 : -1.0;
    const Point middle = arcMiddle(track.a, track.b, track.bow);
    const double nx = -cy / length * sign, ny = cx / length * sign;
    arc.centreX = static_cast<double>(middle.x) - nx * radius;
    arc.centreY = static_cast<double>(middle.y) - ny * radius;
    arc.radius = radius;
    arc.start = std::atan2(static_cast<double>(track.a.y) - arc.centreY, static_cast<double>(track.a.x) - arc.centreX);
    arc.sweep = -sign * 4 * std::atan(2 * height / length);   // to the left of the way: clockwise, as arcPoints
    return true;
}

std::vector<Point> trackPoints(const Track& track) {
    TrackArc arc;
    if (!trackArc(track, arc)) return {track.a, track.b};
    // Chords no further than a micrometre from the arc: each spans 2 acos(1 - 1 um / r).
    const double step = 2 * std::acos(std::max(-1.0, 1 - 1000.0 / arc.radius));
    const int steps = std::clamp(static_cast<int>(std::ceil(std::abs(arc.sweep) / std::max(step, 1e-6))), 2, 720);
    std::vector<Point> points = {track.a};
    for (int i = 1; i < steps; ++i) {
        const double angle = arc.start + arc.sweep * i / steps;
        points.push_back({static_cast<Coord>(std::llround(arc.centreX + arc.radius * std::cos(angle))),
                          static_cast<Coord>(std::llround(arc.centreY + arc.radius * std::sin(angle)))});
    }
    points.push_back(track.b);
    return points;
}

double trackLength(const Track& track) {
    TrackArc arc;
    if (trackArc(track, arc)) return arc.radius * std::abs(arc.sweep);
    return std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
}

double trackDistance(Vec2 point, const Track& track) {
    TrackArc arc;
    if (!trackArc(track, arc)) return pointSegmentDistance(point, toVec(track.a), toVec(track.b));
    // Within the angle the arc spans: how far from its circle; else from the nearer end.
    const double pi = 3.14159265358979323846;
    double turn = std::atan2(point.y - arc.centreY, point.x - arc.centreX) - arc.start;
    if (arc.sweep >= 0) {
        while (turn < 0) turn += 2 * pi;
        while (turn >= 2 * pi) turn -= 2 * pi;
    } else {
        while (turn > 0) turn -= 2 * pi;
        while (turn <= -2 * pi) turn += 2 * pi;
    }
    if (std::abs(turn) <= std::abs(arc.sweep)) return std::abs(std::hypot(point.x - arc.centreX, point.y - arc.centreY) - arc.radius);
    return std::min(std::hypot(point.x - static_cast<double>(track.a.x), point.y - static_cast<double>(track.a.y)),
                    std::hypot(point.x - static_cast<double>(track.b.x), point.y - static_cast<double>(track.b.y)));
}

Point trackMiddle(const Track& track) {
    if (track.bow != 0) return arcMiddle(track.a, track.b, track.bow);
    return {track.a.x + (track.b.x - track.a.x) / 2, track.a.y + (track.b.y - track.a.y) / 2};
}

std::pair<int, int> viaSpanBetween(const Board& board, int a, int b) {
    const int last = std::max(1, board.copperLayers - 1);
    const int low = std::min(a, b), high = std::max(a, b);
    std::pair<int, int> best{0, last};
    for (auto [from, to] : board.rules.viaSpans) {
        if (from > to) std::swap(from, to);
        if (from < 0 || to > last || from == to || from > low || to < high) continue;
        if (to - from < best.second - best.first) best = {from, to};
    }
    return best;
}

void setViaLayers(const Board& board, Via& via, int from, int to) {
    if (from > to) std::swap(from, to);
    const int last = board.copperLayers - 1;
    if (from < 0 || to > last) throw std::invalid_argument("the via would leave the copper layers of the board");
    if (from == to) throw std::invalid_argument("a via joins at least two layers");
    if (from == 0 && to == last) {
        via.from = 0;
        via.to = -1;
    } else {
        via.from = from;
        via.to = to;
    }
}

bool viaIsMicro(const Board& board, const Via& via) {
    return board.rules.microViaDiameter > 0 && board.rules.microViaDrill > 0 && !viaIsThrough(board, via) &&
           viaLastLayer(board, via) - viaFirstLayer(board, via) == 1;
}

void sizeIfMicro(const Board& board, Via& via) {
    if (!viaIsMicro(board, via)) return;
    via.diameter = board.rules.microViaDiameter;
    via.drill = board.rules.microViaDrill;
}

TrackSurround trackSurround(const Board& board, int copperLayer) {
    TrackSurround around;
    const std::vector<Board::StackLayer> stack = stackupOf(board);
    const int coppers = static_cast<int>((stack.size() + 1) / 2);
    if (copperLayer < 0 || copperLayer >= coppers) return around;
    const std::size_t at = static_cast<std::size_t>(copperLayer) * 2;
    around.copper = stack[at].thickness;
    if (coppers == 1) return around;
    if (copperLayer == 0 || copperLayer == coppers - 1) {
        const Board::StackLayer& under = stack[copperLayer == 0 ? at + 1 : at - 1];
        around.height = under.thickness;
        around.epsilon = under.epsilon;
        return around;
    }
    const Board::StackLayer& above = stack[at - 1];
    const Board::StackLayer& below = stack[at + 1];
    around.stripline = true;
    around.height = above.thickness + stack[at].thickness + below.thickness;
    around.nearer = std::min(above.thickness, below.thickness);
    around.epsilon = (above.epsilon * static_cast<double>(above.thickness) + below.epsilon * static_cast<double>(below.thickness)) /
                     static_cast<double>(above.thickness + below.thickness);
    return around;
}

std::vector<Track> trackPieces(const Board& board, int net, int layer, Point a, Point b, Coord usual) {
    std::vector<Track> pieces;
    if (a == b) return pieces;
    const auto counts = [&](const RuleArea& area) { return area.trackWidth > 0 && area.outline.size() >= 3 && (area.layer < 0 || area.layer == layer); };
    // Where the track crosses the edge of such an area: as parts of its length.
    const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y);
    std::vector<double> cuts{0.0, 1.0};
    for (const RuleArea& area : board.ruleAreas) {
        if (!counts(area)) continue;
        for (std::size_t i = 0; i < area.outline.size(); ++i) {
            const Point p = area.outline[i], q = area.outline[(i + 1) % area.outline.size()];
            const double ex = static_cast<double>(q.x - p.x), ey = static_cast<double>(q.y - p.y);
            const double cross = dx * ey - dy * ex;
            if (cross == 0) continue;  // along the edge: no crossing
            const double px = static_cast<double>(p.x - a.x), py = static_cast<double>(p.y - a.y);
            const double t = (px * ey - py * ex) / cross, u = (px * dy - py * dx) / cross;
            if (t > 0 && t < 1 && u >= 0 && u <= 1) cuts.push_back(t);
        }
    }
    std::sort(cuts.begin(), cuts.end());
    const auto at = [&](double t) {
        if (t <= 0) return a;
        if (t >= 1) return b;
        return Point{a.x + static_cast<Coord>(std::llround(dx * t)), a.y + static_cast<Coord>(std::llround(dy * t))};
    };
    const auto widthAt = [&](double t) {
        const Vec2 middle{static_cast<double>(a.x) + dx * t, static_cast<double>(a.y) + dy * t};
        for (const RuleArea& area : board.ruleAreas) {
            if (counts(area) && insidePolygon(middle, area.outline)) return area.trackWidth;
        }
        return usual;
    };
    // Pieces of one width that follow each other stay one track.
    Point from = a;
    Coord wide = 0;
    for (std::size_t i = 1; i < cuts.size(); ++i) {
        if (cuts[i] - cuts[i - 1] <= 0) continue;
        const Coord here = widthAt((cuts[i - 1] + cuts[i]) / 2);
        if (wide != 0 && here != wide) {
            const Point split = at(cuts[i - 1]);
            if (!(from == split)) pieces.push_back({net, layer, from, split, wide});
            from = split;
        }
        wide = here;
    }
    if (!(from == b)) pieces.push_back({net, layer, from, b, wide != 0 ? wide : usual});
    return pieces;
}

int layTrack(Board& board, int net, int layer, Point a, Point b, Coord width) {
    if (a == b) return 0;
    if (width > 0) {
        board.tracks.push_back({net, layer, a, b, width});
        return 1;
    }
    const std::vector<Track> pieces = trackPieces(board, net, layer, a, b, board.trackWidthOn(net, layer));
    board.tracks.insert(board.tracks.end(), pieces.begin(), pieces.end());
    return static_cast<int>(pieces.size());
}

double trackImpedance(const Board& board, int copperLayer, Coord width, Coord coplanar) {
    const TrackSurround around = trackSurround(board, copperLayer);
    if (around.height <= 0 || width <= 0) return 0;
    const double w = toMm(width), t = toMm(around.copper);
    if (!around.stripline && coplanar > 0) return calc::coplanar(w, toMm(coplanar), toMm(around.height), t, around.epsilon);
    if (!around.stripline) return calc::microstrip(w, toMm(around.height), t, around.epsilon);
    const double nearer = toMm(around.nearer), farther = toMm(around.height) - t - nearer;
    return farther > nearer ? calc::asymmetricStripline(w, nearer, farther, t, around.epsilon) : calc::stripline(w, toMm(around.height), t, around.epsilon);
}

Coord widthForImpedance(const Board& board, int copperLayer, double ohms, Coord coplanar) {
    // A wider track has less impedance: halve the range until a micrometre is left.
    Coord narrow = 20'000, wide = 20'000'000;
    if (ohms <= 0 || trackImpedance(board, copperLayer, narrow, coplanar) < ohms || trackImpedance(board, copperLayer, wide, coplanar) > ohms) return 0;
    while (wide - narrow > 1'000) {
        const Coord middle = (narrow + wide) / 2;
        (trackImpedance(board, copperLayer, middle, coplanar) > ohms ? narrow : wide) = middle;
    }
    return (narrow + wide) / 2 / 1'000 * 1'000;
}

double pairImpedance(const Board& board, int copperLayer, Coord width, Coord gap, Coord coplanar) {
    const TrackSurround around = trackSurround(board, copperLayer);
    const double single = trackImpedance(board, copperLayer, width);
    if (single <= 0 || gap <= 0) return 0;
    if (!around.stripline && coplanar > 0) return calc::differentialCoplanar(toMm(width), toMm(gap), toMm(coplanar), toMm(around.height), toMm(around.copper), around.epsilon);
    return around.stripline ? calc::differentialStripline(single, toMm(gap), toMm(around.height)) : calc::differentialMicrostrip(single, toMm(gap), toMm(around.height));
}

Coord pairGapForImpedance(const Board& board, int copperLayer, Coord width, double ohms, Coord coplanar) {
    // Tracks further apart have more impedance between them: halve the range until a micrometre is left.
    Coord near = 50'000, far = 5'000'000;
    if (ohms <= 0 || pairImpedance(board, copperLayer, width, near, coplanar) <= 0 || pairImpedance(board, copperLayer, width, near, coplanar) > ohms ||
        pairImpedance(board, copperLayer, width, far, coplanar) < ohms) {
        return 0;
    }
    while (far - near > 1'000) {
        const Coord middle = (near + far) / 2;
        (pairImpedance(board, copperLayer, width, middle, coplanar) < ohms ? near : far) = middle;
    }
    return (near + far) / 2 / 1'000 * 1'000;
}

Coord pairGapOn(const Board& board, int positive, int negative, int copperLayer, Coord width) {
    const NetClass* netClass = board.classOf(positive);
    if (netClass && netClass->diffImpedance > 0) {
        const Coord fits = pairGapForImpedance(board, copperLayer, width, netClass->diffImpedance, netClass->coplanarGap);
        if (fits > 0) return fits;
    }
    return board.rules.diffPairGap > 0 ? board.rules.diffPairGap : board.clearanceBetween(positive, negative);
}

Coord coplanarGapOf(const Board& board, int net) {
    const NetClass* netClass = board.classOf(net);
    return netClass ? netClass->coplanarGap : 0;
}

double impedanceOf(const Board& board, int net) {
    const NetClass* netClass = board.classOf(net);
    return netClass ? netClass->impedance : 0;
}

std::vector<Point> graphicPath(const FootprintGraphic& graphic) {
    if (graphic.kind == FootprintGraphic::Kind::Line) return {graphic.a, graphic.b};
    if (graphic.kind == FootprintGraphic::Kind::Arc) return arcPoints(graphic.a, graphic.b, graphic.radius);
    return {};
}

bool arcCentre(const FootprintGraphic& graphic, Point& centre, Coord& radius) {
    const double cx = static_cast<double>(graphic.b.x - graphic.a.x), cy = static_cast<double>(graphic.b.y - graphic.a.y);
    const double length = std::hypot(cx, cy), height = std::abs(static_cast<double>(graphic.radius));
    if (graphic.kind != FootprintGraphic::Kind::Arc || length <= 0 || height <= 0) return false;
    const double r = (length * length / 4 + height * height) / (2 * height);
    const Point middle = arcMiddle(graphic.a, graphic.b, graphic.radius);
    // From the middle of the arc towards the line from a to b, one radius away.
    const double mx = (static_cast<double>(graphic.a.x) + static_cast<double>(graphic.b.x)) / 2, my = (static_cast<double>(graphic.a.y) + static_cast<double>(graphic.b.y)) / 2;
    const double ux = (mx - static_cast<double>(middle.x)) / height, uy = (my - static_cast<double>(middle.y)) / height;
    centre = {static_cast<Coord>(std::llround(static_cast<double>(middle.x) + ux * r)), static_cast<Coord>(std::llround(static_cast<double>(middle.y) + uy * r))};
    radius = static_cast<Coord>(std::llround(r));
    return true;
}

bool arcOfPath(const std::vector<Point>& path, Point& centre, Coord& radius, bool& clockwise) {
    if (path.size() < 3) return false;
    const Point a = path.front(), m = path[path.size() / 2], b = path.back();
    const double ax = static_cast<double>(a.x), ay = static_cast<double>(a.y), bx = static_cast<double>(b.x), by = static_cast<double>(b.y);
    const double mx = static_cast<double>(m.x), my = static_cast<double>(m.y);
    const double d = 2 * (ax * (my - by) + mx * (by - ay) + bx * (ay - my));
    const double turn = (mx - ax) * (by - my) - (my - ay) * (bx - mx);  // left of the way: counter-clockwise
    if (std::abs(d) < 1e3 || turn == 0) return false;
    const double ux = ((ax * ax + ay * ay) * (my - by) + (mx * mx + my * my) * (by - ay) + (bx * bx + by * by) * (ay - my)) / d;
    const double uy = ((ax * ax + ay * ay) * (bx - mx) + (mx * mx + my * my) * (ax - bx) + (bx * bx + by * by) * (mx - ax)) / d;
    centre = {static_cast<Coord>(std::llround(ux)), static_cast<Coord>(std::llround(uy))};
    radius = static_cast<Coord>(std::llround(std::hypot(ax - ux, ay - uy)));
    clockwise = turn < 0;
    return radius > 0;
}

std::vector<PlacedGraphic> placedGraphics(const Board& board) {
    std::vector<PlacedGraphic> result;
    for (std::size_t index = 0; index < board.footprints.size(); ++index) {
        const Footprint& footprint = board.footprints[index];
        for (const FootprintGraphic& graphic : footprint.graphics) {
            PlacedGraphic placed;
            placed.graphic = &graphic;
            placed.footprint = static_cast<int>(index);
            placed.back = onBack(footprint, graphic);
            switch (graphic.kind) {
                case FootprintGraphic::Kind::Line:
                    placed.points = {footprintPoint(footprint, graphic.a), footprintPoint(footprint, graphic.b)};
                    break;
                case FootprintGraphic::Kind::Arc:
                    // Seen from the other side the arc bows the other way.
                    placed.points = arcPoints(footprintPoint(footprint, graphic.a), footprintPoint(footprint, graphic.b),
                                              footprint.side == Side::Back ? -graphic.radius : graphic.radius);
                    break;
                case FootprintGraphic::Kind::Circle:
                    placed.points = {footprintPoint(footprint, graphic.a)};
                    break;
                case FootprintGraphic::Kind::Polygon:
                    for (Point p : graphic.points) placed.points.push_back(footprintPoint(footprint, p));
                    break;
                case FootprintGraphic::Kind::Text: {
                    placed.points = {footprintPoint(footprint, graphic.a)};
                    placed.text = graphicText(footprint, graphic);
                    // A text stays readable: never upside down.
                    double angle = std::fmod(footprint.rotation + (footprint.side == Side::Back ? -graphic.rotation : graphic.rotation), 360.0);
                    if (angle < 0) angle += 360.0;
                    if (angle > 90.0 && angle <= 270.0) angle -= 180.0;
                    placed.rotation = angle;
                    break;
                }
            }
            result.push_back(std::move(placed));
        }
    }
    // What is drawn on the board itself lies where it is written.
    for (const FootprintGraphic& graphic : board.drawings) {
        PlacedGraphic placed;
        placed.graphic = &graphic;
        placed.back = graphic.back;
        switch (graphic.kind) {
            case FootprintGraphic::Kind::Line: placed.points = {graphic.a, graphic.b}; break;
            case FootprintGraphic::Kind::Arc: placed.points = arcPoints(graphic.a, graphic.b, graphic.radius); break;
            case FootprintGraphic::Kind::Polygon: placed.points = graphic.points; break;
            case FootprintGraphic::Kind::Circle: placed.points = {graphic.a}; break;
            case FootprintGraphic::Kind::Text:
                placed.points = {graphic.a};
                placed.text = graphic.text;
                placed.rotation = graphic.rotation;
                break;
        }
        result.push_back(std::move(placed));
    }
    return result;
}

std::vector<std::pair<Point, Point>> placedTextStrokes(const PlacedGraphic& placed) {
    if (!placed.graphic || placed.graphic->kind != FootprintGraphic::Kind::Text || placed.points.empty() || placed.text.empty()) {
        return {};
    }
    // On the back the text reads right when the board is turned over: seen from the front it is
    // flipped, along the same line it is written on.
    const Coord height = placed.graphic->size > 0 ? placed.graphic->size : fromMm(1.0);
    const double stretch = placed.graphic->stretch > 0 ? placed.graphic->stretch : 1.0;
    const int align = placed.graphic->align;
    const bool mirrored = placed.back != placed.graphic->mirrored;
    const int valign = placed.graphic->valign;
    const std::string& font = placed.graphic->font;
    const auto write = [&](Point centre, double rotation) {
        return font.empty() ? textStrokes(placed.text, centre, height, rotation, mirrored)
                            : outlineTextStrokes(placed.text, font, centre, height, rotation, mirrored, outlinePen(height));
    };
    if (std::abs(stretch - 1) > 1e-6 || align != 0 || valign != 0) {
        // Narrower or wider letters, or a text that begins or ends at its place: laid out flat around
        // the origin, squeezed along the line, moved along it, then turned and put in place.
        std::vector<std::pair<Point, Point>> strokes = write({0, 0}, 0);
        double shift = 0;
        if (align != 0 && !strokes.empty()) {
            Coord low = strokes[0].first.x, high = low;
            for (const auto& [from, to] : strokes) low = std::min({low, from.x, to.x}), high = std::max({high, from.x, to.x});
            // A mirrored text begins at its right end.
            const bool startsLeft = (align < 0) != mirrored;
            shift = -static_cast<double>(startsLeft ? low : high) * stretch;
        }
        // Up and down: one line stands on its place or hangs under it by half the height of its letters;
        // several lines by the room all of them take.
        double rise = 0;
        if (valign != 0 && !strokes.empty()) {
            if (placed.text.find('\n') == std::string::npos) {
                rise = (valign < 0 ? 0.5 : -0.5) * static_cast<double>(height);
            } else {
                Coord low = strokes[0].first.y, high = low;
                for (const auto& [from, to] : strokes) low = std::min({low, from.y, to.y}), high = std::max({high, from.y, to.y});
                rise = -static_cast<double>(valign < 0 ? low : high);
            }
        }
        const double turn = placed.rotation * 3.14159265358979323846 / 180.0, c = std::cos(turn), s = std::sin(turn);
        const auto put = [&](Point p) {
            const double x = static_cast<double>(p.x) * stretch + shift, y = static_cast<double>(p.y) + rise;
            return Point{placed.points[0].x + static_cast<Coord>(std::llround(x * c - y * s)), placed.points[0].y + static_cast<Coord>(std::llround(x * s + y * c))};
        };
        for (auto& [from, to] : strokes) from = put(from), to = put(to);
        return strokes;
    }
    return write(placed.points[0], placed.rotation);
}

const std::vector<RuleProfile>& ruleProfiles() {
    static const std::vector<RuleProfile> profiles = {
        // jlcpcb.com/capabilities/pcb-capabilities, December 2026, 1 oz copper: track and gap 0.10 mm,
        // via-to-via 0.2 mm, copper to a routed edge 0.2 mm, copper to a hole without copper 0.2 mm,
        // silkscreen to pad 0.15 mm, mask opening as large as the pad. Vias and rings are the
        // preferred sizes (hole 0.2 mm, ring 0.15 mm), not the smallest at extra cost.
        {"jlcpcb", "JLCPCB", "jlcpcb.com/capabilities/pcb-capabilities (12/2026), 1 oz copper, preferred via sizes",
         fromMm(0.10), fromMm(0.10), fromMm(0.50), fromMm(0.20), fromMm(0.15), fromMm(0.20), fromMm(0.20), fromMm(0.20), fromMm(0.20), fromMm(0.15), 0},
        // pcbway.com/pcb_prototype/PCB_Manufacturing_tolerances.html and capabilities, 1 oz copper,
        // normal values: track and gap 0.12 mm, copper to the outline 0.3 mm, copper to a hole without
        // copper 0.2 mm, ring 0.15 mm, drill 0.2 mm without extra charge, via hole to hole 11 mil.
        {"pcbway", "PCBWay", "pcbway.com manufacturing tolerances and capabilities (12/2026), 1 oz copper, normal values",
         fromMm(0.12), fromMm(0.12), fromMm(0.50), fromMm(0.20), fromMm(0.15), fromMm(0.20), fromMm(0.28), fromMm(0.20), fromMm(0.30), fromMm(0.15), fromMm(0.05)},
        // The same table of PCBWay for thicker outer copper: track and gap 0.15 mm at 2 oz, 0.2 mm at 3 oz. The
        // rest is not given by copper weight and is as for 1 oz.
        {"pcbway-2oz", "PCBWay, 2 oz copper", "pcbway.com manufacturing tolerances (12/2026), 70 um outer copper, normal values",
         fromMm(0.15), fromMm(0.15), fromMm(0.50), fromMm(0.20), fromMm(0.15), fromMm(0.20), fromMm(0.28), fromMm(0.20), fromMm(0.30), fromMm(0.15), fromMm(0.05)},
        {"pcbway-3oz", "PCBWay, 3 oz copper", "pcbway.com manufacturing tolerances (12/2026), 105 um outer copper, normal values",
         fromMm(0.20), fromMm(0.20), fromMm(0.50), fromMm(0.20), fromMm(0.15), fromMm(0.20), fromMm(0.28), fromMm(0.20), fromMm(0.30), fromMm(0.15), fromMm(0.05)},
        // community.aisler.net, "2 Layer 1.6mm HASL Design Rules" and "PCB Design Rules": track 0.2 mm,
        // gap 0.15 mm, via drill 0.3 mm with a ring of 0.2 mm, holes for leads from 0.5 mm, drills
        // 0.3 mm apart, copper 0.25 mm from a hole without copper and 0.3 mm from the edge, mask
        // expansion 0.05 mm. The pages give no gap of silkscreen to pads: 0.15 mm, its narrowest line.
        {"aisler-hasl", "AISLER 2 layers, HASL", "community.aisler.net design rules (read 12/2026), 35 um copper, HASL finish",
         fromMm(0.15), fromMm(0.20), fromMm(0.70), fromMm(0.30), fromMm(0.20), fromMm(0.50), fromMm(0.30), fromMm(0.25), fromMm(0.30), fromMm(0.15), fromMm(0.05)},
        // The same board with ENIG finish ("complex"): track and gap 0.125 mm, via drill 0.25 mm; the
        // ring is kept at 0.175 mm, the value AISLER asks for where it may widen a drill.
        {"aisler-enig", "AISLER 2 layers, ENIG", "community.aisler.net design rules (read 12/2026), 35 um copper, ENIG finish",
         fromMm(0.125), fromMm(0.125), fromMm(0.60), fromMm(0.25), fromMm(0.175), fromMm(0.50), fromMm(0.30), fromMm(0.25), fromMm(0.30), fromMm(0.15), fromMm(0.05)},
        // community.aisler.net, "4 Layer 1.6mm ENIG Design Rules" (updated 07/07/2025): track and gap
        // 0.125 mm, via drill 0.25 mm with a ring of 0.1 mm, holes for leads from 0.5 mm, drills 0.3 mm
        // apart, copper 0.25 mm from a hole without copper and 0.3 mm from the edge, silkscreen 0.125 mm
        // from a pad, mask expansion 0.05 mm.
        {"aisler-4l-enig", "AISLER 4 layers, ENIG", "community.aisler.net 4 Layer 1.6mm ENIG design rules (read 12/2026), 35 um copper",
         fromMm(0.125), fromMm(0.125), fromMm(0.45), fromMm(0.25), fromMm(0.10), fromMm(0.50), fromMm(0.30), fromMm(0.25), fromMm(0.30), fromMm(0.125), fromMm(0.05)},
        // jlcpcb.com/capabilities, 4 and 6 layers, 1 oz copper: track and gap 0.09 mm, via hole 0.2 mm in a
        // via of 0.45 mm (0.4 mm is their limit), track 0.254 mm from a hole without copper; the rest as
        // for two layers.
        {"jlcpcb-4l", "JLCPCB 4 and 6 layers", "jlcpcb.com/capabilities (12/2026), 4-6 layers, 1 oz copper, preferred via 0.45/0.2 mm",
         fromMm(0.09), fromMm(0.09), fromMm(0.45), fromMm(0.20), fromMm(0.125), fromMm(0.20), fromMm(0.20), fromMm(0.254), fromMm(0.20), fromMm(0.15), 0},
        // elecrow.com, "Readme before ordering PCB online" V1.2 and their PCB questions page: track 6 mil,
        // via to track 6 mil, via hole 0.3 mm with a ring of 0.15 mm, holes 10 mil apart, inner copper
        // 0.3 mm from a drill, silkscreen lines 0.15 mm. They give no distance of copper to the edge and no
        // mask opening: 0.3 mm and 0.05 mm are put here as the usual careful values.
        {"elecrow", "Elecrow", "elecrow.com Readme before ordering PCB online V1.2 (read 12/2026); edge 0.3 mm and mask 0.05 mm are not from Elecrow",
         fromMm(0.15), fromMm(0.15), fromMm(0.60), fromMm(0.30), fromMm(0.15), fromMm(0.30), fromMm(0.254), fromMm(0.30), fromMm(0.30), fromMm(0.15), fromMm(0.05)},
        // eurocircuits.com, PCB configurator defaults and services overview: outer track and isolation
        // 0.150 mm, outer annular ring 0.125 mm measured from the tool, which is 0.1 mm larger than the
        // finished hole; smallest finished hole 0.25 mm - so a via of 0.6 mm and 0.175 mm of copper around
        // the finished hole. Soldermask clearance 0.10 mm (conventional imaging). The pages read give no
        // distance of copper to the edge or to holes without copper: 0.25 mm each is put here.
        {"eurocircuits", "Eurocircuits (pooling, class 6)", "eurocircuits.com configurator defaults and services overview (read 12/2026); edge and hole clearances 0.25 mm are not from Eurocircuits",
         fromMm(0.15), fromMm(0.15), fromMm(0.60), fromMm(0.25), fromMm(0.175), fromMm(0.25), fromMm(0.25), fromMm(0.25), fromMm(0.25), fromMm(0.15), fromMm(0.10)},
    };
    return profiles;
}

bool applyRuleProfile(Rules& rules, const std::string& id) {
    for (const RuleProfile& profile : ruleProfiles()) {
        if (profile.id != id) continue;
        rules.clearance = profile.clearance;
        rules.minTrackWidth = profile.minTrackWidth;
        rules.minViaDiameter = profile.minViaDiameter;
        rules.minViaDrill = profile.minViaDrill;
        rules.minAnnularRing = profile.minAnnularRing;
        rules.minHole = profile.minHole;
        rules.holeToHole = profile.holeToHole;
        rules.holeClearance = profile.holeClearance;
        rules.edgeClearance = profile.edgeClearance;
        rules.silkClearance = profile.silkClearance;
        rules.maskExpansion = profile.maskExpansion;
        rules.trackWidth = std::max(rules.trackWidth, profile.minTrackWidth);
        rules.viaDrill = std::max(rules.viaDrill, profile.minViaDrill);
        rules.viaDiameter = std::max({rules.viaDiameter, profile.minViaDiameter, rules.viaDrill + 2 * profile.minAnnularRing});
        return true;
    }
    return false;
}

std::vector<FootprintGraphic> dimensionDrawings(Point a, Point b, Coord offset, DrawLayer layer, bool back, Coord textSize) {
    const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length = std::hypot(dx, dy);
    if (length <= 0) {
        return {};
    }
    const double ux = dx / length, uy = dy / length, nx = -uy, ny = ux;  // along the way, and to its left
    const Coord pen = std::max<Coord>(textSize * 12 / 100, 100'000);
    const auto point = [](double x, double y) { return Point{static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))}; };
    const auto line = [&](Point from, Point to) {
        FootprintGraphic graphic;
        graphic.kind = FootprintGraphic::Kind::Line;
        graphic.layer = layer;
        graphic.back = back;
        graphic.width = pen;
        graphic.a = from;
        graphic.b = to;
        return graphic;
    };
    const double off = static_cast<double>(offset), side = off >= 0 ? 1.0 : -1.0, over = static_cast<double>(textSize) * 0.6;
    const Point from = point(a.x + nx * off, a.y + ny * off), to = point(b.x + nx * off, b.y + ny * off);
    std::vector<FootprintGraphic> made;
    // The extension lines start a little off what is measured and end a little past the dimension line.
    made.push_back(line(point(a.x + nx * side * over * 0.5, a.y + ny * side * over * 0.5), point(from.x + nx * side * over, from.y + ny * side * over)));
    made.push_back(line(point(b.x + nx * side * over * 0.5, b.y + ny * side * over * 0.5), point(to.x + nx * side * over, to.y + ny * side * over)));
    made.push_back(line(from, to));
    const double head = std::min(static_cast<double>(textSize), length / 3);
    for (const auto& [tip, way] : {std::pair{from, 1.0}, std::pair{to, -1.0}}) {
        for (double wing : {0.35, -0.35}) {
            made.push_back(line(tip, point(tip.x + (ux * way + nx * wing) * head, tip.y + (uy * way + ny * wing) * head)));
        }
    }
    FootprintGraphic text;
    text.kind = FootprintGraphic::Kind::Text;
    text.layer = layer;
    text.back = back;
    text.size = textSize;
    char written[32];
    std::snprintf(written, sizeof written, "%.2f", length / 1e6);
    text.text = written;
    double angle = std::atan2(dy, dx) * 180.0 / 3.14159265358979323846;
    if (angle > 90.0 + 1e-9 || angle <= -90.0 + 1e-9) angle += 180.0;  // never upside down
    text.rotation = angle;
    // Over the dimension line, on the side away from what is measured.
    const double lift = static_cast<double>(textSize) * 0.9;
    text.a = point((from.x + to.x) / 2.0 + nx * side * lift, (from.y + to.y) / 2.0 + ny * side * lift);
    made.push_back(text);
    return made;
}

Coord textPenWidth(const FootprintGraphic& graphic) {
    const Coord height = graphic.size > 0 ? graphic.size : fromMm(1.0);
    if (!graphic.font.empty()) return outlinePen(height);
    return graphic.width > 0 ? graphic.width : std::max<Coord>(height * 15 / 100, 80'000);
}

bool hasSilkReference(const Footprint& footprint) {
    for (const FootprintGraphic& graphic : footprint.graphics) {
        if (graphic.kind == FootprintGraphic::Kind::Text && graphic.layer == DrawLayer::Silkscreen &&
            (graphic.text == "${REFERENCE}" || graphic.text == "REF**" || graphic.text == "%R")) {
            return true;
        }
    }
    return false;
}

std::vector<Point> padCorners(const Footprint& footprint, const Pad& pad, Coord grow) {
    std::vector<Vec2> local;
    if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) {
        for (Point p : pad.outline) local.push_back(toVec(p));
    } else {
        const double w = static_cast<double>(pad.width) / 2, h = static_cast<double>(pad.height) / 2;
        local = {{-w, -h}, {w, -h}, {w, h}, {-w, h}};
    }
    if (grow != 0) {
        // Every edge moves out by `grow`; the corners go where the moved edges meet.
        double area = 0;
        for (std::size_t i = 0; i < local.size(); ++i) {
            const Vec2 a = local[i], b = local[(i + 1) % local.size()];
            area += a.x * b.y - b.x * a.y;
        }
        const double turn = area >= 0 ? 1.0 : -1.0;  // counter-clockwise: outside is to the right of the way
        std::vector<Vec2> grown;
        const std::size_t n = local.size();
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2 before = local[(i + n - 1) % n], here = local[i], after = local[(i + 1) % n];
            const double l1 = std::hypot(here.x - before.x, here.y - before.y), l2 = std::hypot(after.x - here.x, after.y - here.y);
            if (l1 <= 0 || l2 <= 0) {
                grown.push_back(here);
                continue;
            }
            const Vec2 n1 = {(here.y - before.y) / l1 * turn, -(here.x - before.x) / l1 * turn};
            const Vec2 n2 = {(after.y - here.y) / l2 * turn, -(after.x - here.x) / l2 * turn};
            const double along = 1 + n1.x * n2.x + n1.y * n2.y;
            const double reach = along > 0.2 ? static_cast<double>(grow) / along : static_cast<double>(grow) / 0.2;  // a sharp corner is not thrown far out
            grown.push_back({here.x + (n1.x + n2.x) * reach, here.y + (n1.y + n2.y) * reach});
        }
        local = grown;
    }
    const Point centre = padPosition(footprint, pad);
    const bool back = footprint.side == Side::Back;
    const double angle = padRotation(footprint, pad) * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle), s = std::sin(angle);
    std::vector<Point> corners;
    for (Vec2 p : local) {
        const double x = back ? -p.x : p.x;  // a footprint on the back is seen mirrored left to right
        corners.push_back({centre.x + static_cast<Coord>(std::llround(x * c - p.y * s)), centre.y + static_cast<Coord>(std::llround(x * s + p.y * c))});
    }
    return corners;
}

double padRotation(const Footprint& footprint, const Pad& pad) {
    const double own = footprint.side == Side::Back ? -pad.rotation : pad.rotation;
    double angle = std::fmod(footprint.rotation + own, 360.0);
    if (angle < 0) {
        angle += 360.0;
    }
    return angle;
}

PadHole padHole(const Footprint& footprint, const Pad& pad) {
    PadHole hole;
    const Point centre = padPosition(footprint, pad);
    hole.a = hole.b = centre;
    hole.width = padDrillWidth(pad);
    if (!padSlot(pad)) {
        return hole;
    }
    // From the middle to the middle of one round end, along the longer side of the hole, turned as the
    // pad's corners are (padCorners).
    const double half = static_cast<double>(std::max(pad.drill, pad.drillHeight) - hole.width) / 2;
    const double lx = pad.drill > pad.drillHeight ? half : 0, ly = pad.drill > pad.drillHeight ? 0 : half;
    const bool back = footprint.side == Side::Back;
    const double angle = padRotation(footprint, pad) * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle), s = std::sin(angle);
    const double x = back ? -lx : lx;
    const Coord dx = static_cast<Coord>(std::llround(x * c - ly * s)), dy = static_cast<Coord>(std::llround(x * s + ly * c));
    hole.a = {centre.x - dx, centre.y - dy};
    hole.b = {centre.x + dx, centre.y + dy};
    return hole;
}

int padLayer(const Board& board, const Footprint& footprint, const Pad& pad) {
    if (pad.type != PadType::Smd) {
        return -1;
    }
    return (footprint.side == Side::Front) != pad.opposite ? 0 : board.copperLayers - 1;
}

void renameParts(Board& board, const std::map<std::string, std::string>& changed) {
    const auto after = [&](const std::string& reference) {
        const auto found = changed.find(reference);
        return found == changed.end() ? reference : found->second;
    };
    std::set<std::string> given, used;
    for (const Footprint& footprint : board.footprints) {
        used.insert(after(footprint.reference));
        used.insert(footprint.reference);
        if (changed.count(footprint.reference)) given.insert(after(footprint.reference));
    }
    for (const auto& [from, to] : changed) used.insert(to);
    const Schematic all = flattenSchematic(board.schematic);
    for (const SchSymbol& symbol : all.symbols) used.insert(symbol.reference);
    std::map<std::string, std::string> names = changed;
    for (const Footprint& footprint : board.footprints) {
        const std::string& reference = footprint.reference;
        if (changed.count(reference) || !given.count(reference)) continue;
        std::string letters = reference;
        while (!letters.empty() && letters.back() >= '0' && letters.back() <= '9') letters.pop_back();
        int number = 1;
        while (used.count(letters + std::to_string(number))) ++number;
        names[reference] = letters + std::to_string(number);
        used.insert(names[reference]);
    }
    const auto rename = [&](std::string& reference) {
        if (const auto found = names.find(reference); found != names.end()) reference = found->second;
    };
    for (Footprint& footprint : board.footprints) rename(footprint.reference);
    for (LayerDimension& dimension : board.layerDimensions) rename(dimension.a.footprint), rename(dimension.b.footprint);
    const auto rekeyed = [&](const auto& map) {
        std::decay_t<decltype(map)> made;
        for (const auto& [reference, value] : map) {
            std::string name = reference;
            rename(name);
            made[name] = value;
        }
        return made;
    };
    for (Board::Variant& variant : board.variants) {
        std::set<std::string> left;
        for (std::string reference : variant.notPlaced) {
            rename(reference);
            left.insert(reference);
        }
        variant.notPlaced = left;
        variant.values = rekeyed(variant.values);
        variant.fields = rekeyed(variant.fields);
    }
}

void followReference(Board& board, const std::string& from, const std::string& to) {
    if (from.empty() || to.empty() || from == to) return;
    if (flattenSchematic(board.schematic).findSymbol(from) >= 0) return;
    renameParts(board, {{from, to}});
}

}  // namespace ctrlboard::core
