#include "ctrlboard/core/Model3d.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace ctrlboard::core {
namespace {

constexpr double kPi = 3.14159265358979323846;
// Things that only touch (a board resting on a floor) do not collide.
constexpr double kTouch = 0.02;

Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 turned(Vec3 p, double degrees) {
    const double a = degrees * kPi / 180.0;
    const double c = std::cos(a), s = std::sin(a);
    return {p.x * c - p.y * s, p.x * s + p.y * c, p.z};
}

bool hasCopper(const Footprint& footprint) {
    for (const Pad& pad : footprint.pads) {
        if (pad.type != PadType::Mechanical) {
            return true;
        }
    }
    return false;
}

// Size of the pads of a footprint in its own frame, in mm.
bool padExtent(const Footprint& footprint, double& minX, double& minY, double& maxX, double& maxY) {
    bool any = false;
    for (const Pad& pad : footprint.pads) {
        const double a = pad.rotation * kPi / 180.0;
        const double c = std::abs(std::cos(a)), s = std::abs(std::sin(a));
        const double w = toMm(pad.width), h = toMm(pad.height);
        const double ex = (c * w + s * h) / 2, ey = (s * w + c * h) / 2;
        const double x = toMm(pad.offset.x), y = toMm(pad.offset.y);
        if (!any) {
            minX = x - ex, maxX = x + ex, minY = y - ey, maxY = y + ey;
            any = true;
        } else {
            minX = std::min(minX, x - ex), maxX = std::max(maxX, x + ex);
            minY = std::min(minY, y - ey), maxY = std::max(maxY, y + ey);
        }
    }
    return any;
}

// Do two blocks share room? Both are turned around the vertical axis only,
// so it is a test of two rectangles and of two height ranges.
bool overlap(const Box3& a, const Box3& b) {
    if (std::abs(a.centre.z - b.centre.z) >= a.half.z + b.half.z) {
        return false;
    }
    const Vec3 d = sub(b.centre, a.centre);
    for (const Box3* box : {&a, &b}) {
        for (int axis = 0; axis < 2; ++axis) {
            const Vec3 n = turned(axis == 0 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, box->rotation);
            double reach = 0;
            for (const Box3* other : {&a, &b}) {
                const Vec3 ux = turned({1, 0, 0}, other->rotation);
                const Vec3 uy = turned({0, 1, 0}, other->rotation);
                reach += std::abs(dot(ux, n)) * other->half.x + std::abs(dot(uy, n)) * other->half.y;
            }
            if (std::abs(dot(d, n)) >= reach) {
                return false;
            }
        }
    }
    return true;
}

// Triangle against a block centred at the origin with its sides along the
// axes (Akenine-Möller's separating axis test).
bool triangleInBox(Vec3 v0, Vec3 v1, Vec3 v2, Vec3 half) {
    const Vec3 v[3] = {v0, v1, v2};
    const double h[3] = {half.x, half.y, half.z};
    const auto comp = [](Vec3 p, int i) { return i == 0 ? p.x : i == 1 ? p.y : p.z; };
    for (int i = 0; i < 3; ++i) {
        const double lo = std::min({comp(v0, i), comp(v1, i), comp(v2, i)});
        const double hi = std::max({comp(v0, i), comp(v1, i), comp(v2, i)});
        if (lo >= h[i] || hi <= -h[i]) {
            return false;
        }
    }
    const Vec3 e[3] = {sub(v1, v0), sub(v2, v1), sub(v0, v2)};
    const Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (const Vec3& edge : e) {
        for (const Vec3& unit : axes) {
            const Vec3 n = cross(unit, edge);
            if (dot(n, n) < 1e-18) {
                continue;
            }
            const double p0 = dot(v[0], n), p1 = dot(v[1], n), p2 = dot(v[2], n);
            const double r = h[0] * std::abs(n.x) + h[1] * std::abs(n.y) + h[2] * std::abs(n.z);
            if (std::min({p0, p1, p2}) >= r || std::max({p0, p1, p2}) <= -r) {
                return false;
            }
        }
    }
    const Vec3 n = cross(e[0], e[1]);
    const double r = h[0] * std::abs(n.x) + h[1] * std::abs(n.y) + h[2] * std::abs(n.z);
    return std::abs(dot(n, v0)) < r;
}

bool meshHitsBox(const MechPart& part, const Box3& box) {
    if (!part.mesh) {
        return false;
    }
    const std::vector<float>& m = *part.mesh;
    for (std::size_t i = 0; i + 8 < m.size(); i += 9) {
        Vec3 v[3];
        for (int k = 0; k < 3; ++k) {
            const Vec3 world = partPoint(part, {m[i + 3 * k], m[i + 3 * k + 1], m[i + 3 * k + 2]});
            v[k] = turned(sub(world, box.centre), -box.rotation);
        }
        if (triangleInBox(v[0], v[1], v[2], box.half)) {
            return true;
        }
    }
    return false;
}

Box3 shrunk(Box3 box) {
    box.half = {std::max(0.0, box.half.x - kTouch), std::max(0.0, box.half.y - kTouch),
                std::max(0.0, box.half.z - kTouch)};
    return box;
}

double axisOf(Vec3 p, char axis) { return axis == 'x' ? p.x : axis == 'y' ? p.y : p.z; }

MechPart& partOf(Board& board, const std::string& name) {
    const int index = board.findPart(name);
    if (index < 0) {
        throw std::runtime_error("There is no mechanical part '" + name + "'");
    }
    return board.parts[index];
}

// Moves what the anchor stands for; false when it cannot move.
bool moveAnchor(Board& board, const DimAnchor& anchor, char axis, double mm) {
    if (anchor.kind == DimAnchor::Kind::Footprint) {
        if (axis == 'z') {
            return false;
        }
        Footprint& footprint = board.footprints[board.findFootprint(anchor.name)];
        (axis == 'x' ? footprint.position.x : footprint.position.y) += fromMm(mm);
        return true;
    }
    if (anchor.kind == DimAnchor::Kind::Part) {
        MechPart& part = partOf(board, anchor.name);
        (axis == 'x' ? part.position.x : axis == 'y' ? part.position.y : part.z) += fromMm(mm);
        return true;
    }
    return false;
}

}  // namespace

Coord bodyHeight(const Footprint& footprint) {
    if (footprint.height > 0) {
        return footprint.height;
    }
    const auto field = footprint.fields.find("height");
    if (field != footprint.fields.end()) {
        const double mm = std::strtod(field->second.c_str(), nullptr);
        if (mm > 0) {
            return fromMm(mm);
        }
    }
    if (!hasCopper(footprint)) {
        return 0;
    }
    bool through = false;
    for (const Pad& pad : footprint.pads) {
        through = through || pad.type == PadType::ThroughHole;
    }
    if (through) {
        return fromMm(footprint.name.find("Header") != std::string::npos ? 8.5 : 5.0);
    }
    double minX = 0, minY = 0, maxX = 0, maxY = 0;
    padExtent(footprint, minX, minY, maxX, maxY);
    const double longest = std::max(maxX - minX, maxY - minY);
    if (footprint.pads.size() == 2) {
        // Chip parts grow taller with their length.
        return fromMm(longest < 1.4 ? 0.35 : longest < 2.0 ? 0.45 : longest < 2.6 ? 0.55 : longest < 4 ? 0.65 : 1.2);
    }
    return fromMm(1.0);
}

bool bodyBox(const Board& board, const Footprint& footprint, Box3& box) {
    const double height = toMm(bodyHeight(footprint));
    double minX = 0, minY = 0, maxX = 0, maxY = 0;
    if (height <= 0 || !padExtent(footprint, minX, minY, maxX, maxY)) {
        return false;
    }
    Pad middle;
    middle.offset = {fromMm((minX + maxX) / 2), fromMm((minY + maxY) / 2)};
    const Point centre = padPosition(footprint, middle);
    const double top = toMm(board.thickness);
    box.centre = {toMm(centre.x), toMm(centre.y),
                  footprint.side == Side::Front ? top + height / 2 : -height / 2};
    box.half = {(maxX - minX) / 2, (maxY - minY) / 2, height / 2};
    box.rotation = footprint.rotation;
    return true;
}

Vec3 partPoint(const MechPart& part, Vec3 local) {
    const Vec3 t = turned(local, part.rotation);
    return {t.x + toMm(part.position.x), t.y + toMm(part.position.y), t.z + toMm(part.z)};
}

std::vector<Box3> partBoxes(const MechPart& part) {
    std::vector<Box3> boxes;
    if (part.kind != MechPart::Kind::Box) {
        return boxes;
    }
    const double sx = toMm(part.sizeX), sy = toMm(part.sizeY), sz = toMm(part.sizeZ), w = toMm(part.wall);
    const auto add = [&](Vec3 centre, Vec3 half) {
        boxes.push_back({partPoint(part, centre), half, part.rotation});
    };
    if (w <= 0 || 2 * w >= sx || 2 * w >= sy || w >= sz) {
        add({0, 0, sz / 2}, {sx / 2, sy / 2, sz / 2});
        return boxes;
    }
    add({0, 0, w / 2}, {sx / 2, sy / 2, w / 2});                                  // floor
    add({-(sx - w) / 2, 0, (sz + w) / 2}, {w / 2, sy / 2, (sz - w) / 2});         // left
    add({(sx - w) / 2, 0, (sz + w) / 2}, {w / 2, sy / 2, (sz - w) / 2});          // right
    add({0, -(sy - w) / 2, (sz + w) / 2}, {sx / 2 - w, w / 2, (sz - w) / 2});     // near
    add({0, (sy - w) / 2, (sz + w) / 2}, {sx / 2 - w, w / 2, (sz - w) / 2});      // far
    return boxes;
}

Bounds3 boxBounds(const Box3& box) {
    const double a = box.rotation * kPi / 180.0;
    const double c = std::abs(std::cos(a)), s = std::abs(std::sin(a));
    const double ex = c * box.half.x + s * box.half.y, ey = s * box.half.x + c * box.half.y;
    return {{box.centre.x - ex, box.centre.y - ey, box.centre.z - box.half.z},
            {box.centre.x + ex, box.centre.y + ey, box.centre.z + box.half.z}};
}

Bounds3 partBounds(const MechPart& part) {
    Bounds3 bounds;
    bool any = false;
    const auto take = [&](Vec3 p) {
        if (!any) {
            bounds = {p, p};
            any = true;
            return;
        }
        bounds.min = {std::min(bounds.min.x, p.x), std::min(bounds.min.y, p.y), std::min(bounds.min.z, p.z)};
        bounds.max = {std::max(bounds.max.x, p.x), std::max(bounds.max.y, p.y), std::max(bounds.max.z, p.z)};
    };
    if (part.kind == MechPart::Kind::Mesh && part.mesh) {
        const std::vector<float>& m = *part.mesh;
        for (std::size_t i = 0; i + 2 < m.size(); i += 3) {
            take(partPoint(part, {m[i], m[i + 1], m[i + 2]}));
        }
    } else {
        const double sx = toMm(part.sizeX) / 2, sy = toMm(part.sizeY) / 2, sz = toMm(part.sizeZ);
        const Bounds3 b = boxBounds({partPoint(part, {0, 0, sz / 2}), {sx, sy, sz / 2}, part.rotation});
        take(b.min);
        take(b.max);
    }
    if (!any) {
        const Vec3 p = partPoint(part, {});
        bounds = {p, p};
    }
    return bounds;
}

Bounds3 boardBounds(const Board& board) {
    Bounds3 bounds;
    bounds.max.z = toMm(board.thickness);
    for (std::size_t i = 0; i < board.outline.size(); ++i) {
        const double x = toMm(board.outline[i].x), y = toMm(board.outline[i].y);
        if (i == 0) {
            bounds.min.x = bounds.max.x = x;
            bounds.min.y = bounds.max.y = y;
        }
        bounds.min.x = std::min(bounds.min.x, x), bounds.max.x = std::max(bounds.max.x, x);
        bounds.min.y = std::min(bounds.min.y, y), bounds.max.y = std::max(bounds.max.y, y);
    }
    return bounds;
}

Bounds3 anchorBounds(const Board& board, const DimAnchor& anchor) {
    DimAnchor outer = anchor;
    outer.edge = "min";
    Bounds3 bounds;
    bounds.min = {anchorPosition(board, outer, 'x'), anchorPosition(board, outer, 'y'), anchorPosition(board, outer, 'z')};
    outer.edge = "max";
    bounds.max = {anchorPosition(board, outer, 'x'), anchorPosition(board, outer, 'y'), anchorPosition(board, outer, 'z')};
    return bounds;
}

double anchorPosition(const Board& board, const DimAnchor& anchor, char axis) {
    if (axis != 'x' && axis != 'y' && axis != 'z') {
        throw std::runtime_error("The axis of a dimension is x, y or z");
    }
    const std::string& edge = anchor.edge;
    const bool inner = edge == "inner_min" || edge == "inner_max";
    const bool low = edge == "min" || edge == "inner_min";
    if (edge != "centre" && edge != "min" && edge != "max" && !inner) {
        throw std::runtime_error("The edge of a dimension is centre, min, max, inner_min or inner_max");
    }
    Bounds3 bounds;
    Vec3 centre;
    switch (anchor.kind) {
        case DimAnchor::Kind::Board:
            if (board.outline.empty()) {
                throw std::runtime_error("The board has no outline yet");
            }
            bounds = boardBounds(board);
            centre = {(bounds.min.x + bounds.max.x) / 2, (bounds.min.y + bounds.max.y) / 2,
                      (bounds.min.z + bounds.max.z) / 2};
            break;
        case DimAnchor::Kind::Footprint: {
            const int index = board.findFootprint(anchor.name);
            if (index < 0) {
                throw std::runtime_error("There is no footprint '" + anchor.name + "' on the board");
            }
            const Footprint& footprint = board.footprints[index];
            Box3 box;
            centre = {toMm(footprint.position.x), toMm(footprint.position.y),
                      footprint.side == Side::Front ? toMm(board.thickness) : 0.0};
            if (bodyBox(board, footprint, box)) {
                bounds = boxBounds(box);
                centre.z = box.centre.z;
            } else {
                bounds = {centre, centre};
            }
            break;
        }
        case DimAnchor::Kind::Part: {
            const int index = board.findPart(anchor.name);
            if (index < 0) {
                throw std::runtime_error("There is no mechanical part '" + anchor.name + "'");
            }
            const MechPart& part = board.parts[index];
            bounds = partBounds(part);
            centre = {(bounds.min.x + bounds.max.x) / 2, (bounds.min.y + bounds.max.y) / 2,
                      (bounds.min.z + bounds.max.z) / 2};
            if (inner) {
                if (part.kind != MechPart::Kind::Box || part.wall <= 0) {
                    throw std::runtime_error("'" + anchor.name + "' has no walls; use min or max");
                }
                const double w = toMm(part.wall);
                bounds.min = {bounds.min.x + w, bounds.min.y + w, bounds.min.z + w};
                bounds.max = {bounds.max.x - w, bounds.max.y - w, bounds.max.z};
            }
            break;
        }
    }
    if (inner && anchor.kind != DimAnchor::Kind::Part) {
        throw std::runtime_error("Only a hollow mechanical part has inner edges");
    }
    return edge == "centre" ? axisOf(centre, axis) : axisOf(low ? bounds.min : bounds.max, axis);
}

double measure(const Board& board, const Dimension& dimension) {
    return anchorPosition(board, dimension.to, dimension.axis) -
           anchorPosition(board, dimension.from, dimension.axis);
}

void setDimension(Board& board, const Dimension& dimension, double mm) {
    const double change = mm - measure(board, dimension);
    if (moveAnchor(board, dimension.to, dimension.axis, change)) {
        return;
    }
    if (moveAnchor(board, dimension.from, dimension.axis, -change)) {
        return;
    }
    throw std::runtime_error(dimension.axis == 'z'
                                 ? "Only a mechanical part can move in height; put it at the 'to' end"
                                 : "Neither end of this dimension can move");
}

void dropBrokenDimensions(Board& board) {
    const auto gone = [&](const DimAnchor& anchor) {
        return (anchor.kind == DimAnchor::Kind::Footprint && board.findFootprint(anchor.name) < 0) ||
               (anchor.kind == DimAnchor::Kind::Part && board.findPart(anchor.name) < 0);
    };
    std::erase_if(board.dimensions, [&](const Dimension& d) { return gone(d.from) || gone(d.to); });
}

std::vector<Collision> findCollisions(const Board& board) {
    struct Solid {
        std::string name;
        std::vector<Box3> boxes;
        const MechPart* mesh = nullptr;
        bool onBoard = false;  // the board and what is soldered to it
        Bounds3 bounds;
    };
    std::vector<Solid> solids;
    const auto grow = [](Solid& solid) {
        for (std::size_t i = 0; i < solid.boxes.size(); ++i) {
            const Bounds3 b = boxBounds(solid.boxes[i]);
            if (i == 0) {
                solid.bounds = b;
                continue;
            }
            solid.bounds.min = {std::min(solid.bounds.min.x, b.min.x), std::min(solid.bounds.min.y, b.min.y),
                                std::min(solid.bounds.min.z, b.min.z)};
            solid.bounds.max = {std::max(solid.bounds.max.x, b.max.x), std::max(solid.bounds.max.y, b.max.y),
                                std::max(solid.bounds.max.z, b.max.z)};
        }
    };
    if (!board.outline.empty()) {
        const Bounds3 b = boardBounds(board);
        Solid solid{"board", {}, nullptr, true, {}};
        solid.boxes.push_back(shrunk({{(b.min.x + b.max.x) / 2, (b.min.y + b.max.y) / 2, (b.min.z + b.max.z) / 2},
                                      {(b.max.x - b.min.x) / 2, (b.max.y - b.min.y) / 2, (b.max.z - b.min.z) / 2},
                                      0}));
        grow(solid);
        solids.push_back(solid);
    }
    for (const Footprint& footprint : board.footprints) {
        Box3 box;
        if (bodyBox(board, footprint, box)) {
            Solid solid{footprint.reference, {shrunk(box)}, nullptr, true, {}};
            grow(solid);
            solids.push_back(solid);
        }
    }
    for (const MechPart& part : board.parts) {
        Solid solid{part.name, {}, nullptr, false, {}};
        if (part.kind == MechPart::Kind::Mesh) {
            solid.mesh = &part;
            solid.bounds = partBounds(part);
        } else {
            for (const Box3& box : partBoxes(part)) {
                solid.boxes.push_back(shrunk(box));
            }
            grow(solid);
        }
        solids.push_back(solid);
    }

    std::vector<Collision> found;
    for (std::size_t i = 0; i < solids.size(); ++i) {
        for (std::size_t j = i + 1; j < solids.size(); ++j) {
            const Solid& a = solids[i];
            const Solid& b = solids[j];
            // A component stands on its board, and two meshes are not compared.
            if ((a.name == "board" && b.onBoard) || (a.mesh && b.mesh)) {
                continue;
            }
            if (a.bounds.min.x >= b.bounds.max.x || b.bounds.min.x >= a.bounds.max.x ||
                a.bounds.min.y >= b.bounds.max.y || b.bounds.min.y >= a.bounds.max.y ||
                a.bounds.min.z >= b.bounds.max.z || b.bounds.min.z >= a.bounds.max.z) {
                continue;
            }
            bool hit = false;
            Vec3 at;
            const auto mark = [&](const Box3& box) {
                hit = true;
                at = box.centre;
            };
            if (a.mesh || b.mesh) {
                const Solid& mesh = a.mesh ? a : b;
                for (const Box3& box : (a.mesh ? b : a).boxes) {
                    if (meshHitsBox(*mesh.mesh, box)) {
                        mark(box);
                        break;
                    }
                }
            } else {
                for (const Box3& first : a.boxes) {
                    for (const Box3& second : b.boxes) {
                        if (!hit && overlap(first, second)) {
                            mark(a.onBoard ? first : second);
                        }
                    }
                }
            }
            if (hit) {
                found.push_back({a.name, b.name, at});
            }
        }
    }
    return found;
}

MechPart makeEnclosure(const Board& board, const std::string& name, Coord gap, Coord wall, Coord height,
                       Coord standoff) {
    if (board.outline.empty()) {
        throw std::runtime_error("The board has no outline yet");
    }
    const Bounds3 b = boardBounds(board);
    MechPart part;
    part.name = name;
    part.kind = MechPart::Kind::Box;
    part.position = {fromMm((b.min.x + b.max.x) / 2), fromMm((b.min.y + b.max.y) / 2)};
    part.sizeX = fromMm(b.max.x - b.min.x) + 2 * (gap + wall);
    part.sizeY = fromMm(b.max.y - b.min.y) + 2 * (gap + wall);
    part.sizeZ = height;
    part.wall = wall;
    part.z = -(wall + standoff);
    part.opacity = 0.45;
    return part;
}

}  // namespace ctrlboard::core
