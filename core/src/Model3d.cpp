#include "ctrleda/core/Model3d.h"

#include "ctrleda/core/BoardShape.h"
#include "ctrleda/core/Checked.h"
#include "ctrleda/core/Copper.h"

#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace ctrleda::core {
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

// The footprint and pad of "J1.3"; null when there is none.
const Footprint* padOf(const Board& board, const std::string& name, const Pad*& found) {
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos) return nullptr;
    const int index = board.findFootprint(name.substr(0, dot));
    if (index < 0) return nullptr;
    const Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
    for (const Pad& pad : footprint.pads) {
        if (pad.name == name.substr(dot + 1)) {
            found = &pad;
            return &footprint;
        }
    }
    return nullptr;
}

// Moves what the anchor stands for; false when it cannot move.
bool moveAnchor(Board& board, const DimAnchor& anchor, char axis, double mm) {
    if (anchor.kind == DimAnchor::Kind::Footprint || anchor.kind == DimAnchor::Kind::Pad) {
        if (axis == 'z') {
            return false;
        }
        // A pad moves with its footprint.
        const std::string reference = anchor.kind == DimAnchor::Kind::Pad ? anchor.name.substr(0, anchor.name.rfind('.')) : anchor.name;
        Footprint& footprint = board.footprints[board.findFootprint(reference)];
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

namespace {
void smoothNormals(Mesh3& mesh) {
    const std::size_t count = mesh.triangles();
    std::vector<float> faces(count * 3);
    for (std::size_t t = 0; t < count; ++t) {
        const float* v = &mesh.vertices[t * 9];
        const double ux = v[3] - v[0], uy = v[4] - v[1], uz = v[5] - v[2];
        const double wx = v[6] - v[0], wy = v[7] - v[1], wz = v[8] - v[2];
        double nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
        const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (length > 0) nx /= length, ny /= length, nz /= length;
        faces[t * 3] = static_cast<float>(nx), faces[t * 3 + 1] = static_cast<float>(ny), faces[t * 3 + 2] = static_cast<float>(nz);
    }
    // The triangles that meet at each point (positions within a tenth of a micrometre are one point).
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> at;
    const auto key = [](const float* p) {
        const auto q = [](float value) { return static_cast<std::uint64_t>(std::llround(value * 1e4) & 0x1fffff); };
        return q(p[0]) | (q(p[1]) << 21) | (q(p[2]) << 42);
    };
    at.reserve(count * 2);
    for (std::size_t t = 0; t < count; ++t) {
        for (int k = 0; k < 3; ++k) at[key(&mesh.vertices[t * 9 + k * 3])].push_back(static_cast<std::uint32_t>(t));
    }
    constexpr double kSmooth = 0.766;  // cos 40°
    mesh.normals.assign(count * 9, 0.0f);
    for (std::size_t t = 0; t < count; ++t) {
        const float* own = &faces[t * 3];
        for (int k = 0; k < 3; ++k) {
            double sx = 0, sy = 0, sz = 0;
            for (const std::uint32_t other : at[key(&mesh.vertices[t * 9 + k * 3])]) {
                const float* n = &faces[other * 3];
                const double cosine = own[0] * n[0] + own[1] * n[1] + own[2] * n[2];
                if (cosine >= kSmooth) sx += n[0], sy += n[1], sz += n[2];
            }
            const double length = std::sqrt(sx * sx + sy * sy + sz * sz);
            float* out = &mesh.normals[t * 9 + k * 3];
            if (length > 0) {
                out[0] = static_cast<float>(sx / length), out[1] = static_cast<float>(sy / length), out[2] = static_cast<float>(sz / length);
            } else {
                out[0] = own[0], out[1] = own[1], out[2] = own[2];
            }
        }
    }
}
}  // namespace

std::shared_ptr<const Mesh3> finishMesh(Mesh3 mesh) {
    mesh.vertices.resize(mesh.vertices.size() / 9 * 9);
    mesh.colours.resize(mesh.triangles(), 0x8d99a8);
    // Triangles with two corners in one place, or with a corner that is no place at all, have no surface to
    // show, to collide or to give a direction to: they are left out.
    constexpr float most = static_cast<float>(kFurthest / kNmPerMm);
    std::size_t kept = 0;
    for (std::size_t t = 0; t < mesh.triangles(); ++t) {
        const float* v = mesh.vertices.data() + 9 * t;
        const auto same = [&](int a, int b) { return v[3 * a] == v[3 * b] && v[3 * a + 1] == v[3 * b + 1] && v[3 * a + 2] == v[3 * b + 2]; };
        if (!std::all_of(v, v + 9, [&](float c) { return c >= -most && c <= most; }) || same(0, 1) || same(1, 2) || same(2, 0)) continue;
        if (kept != t) {
            std::copy(v, v + 9, mesh.vertices.begin() + static_cast<std::ptrdiff_t>(9 * kept));
            mesh.colours[kept] = mesh.colours[t];
        }
        ++kept;
    }
    mesh.vertices.resize(9 * kept);
    mesh.colours.resize(kept);
    smoothNormals(mesh);
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const int axis = static_cast<int>(i % 3);
        if (i < 3) {
            mesh.min[axis] = mesh.max[axis] = mesh.vertices[i];
        }
        mesh.min[axis] = std::min(mesh.min[axis], mesh.vertices[i]);
        mesh.max[axis] = std::max(mesh.max[axis], mesh.vertices[i]);
    }
    return std::make_shared<const Mesh3>(std::move(mesh));
}

namespace {
constexpr double kDegree = 3.14159265358979323846 / 180;

// The same sums as where a STEP file is read with a placement (step/src/Step.cpp).
void turn(double& x, double& y, double& z, const double radians[3], bool back) {
    const auto aroundX = [&](double a) {
        const double t = y * std::cos(a) - z * std::sin(a);
        z = y * std::sin(a) + z * std::cos(a), y = t;
    };
    const auto aroundY = [&](double a) {
        const double t = x * std::cos(a) + z * std::sin(a);
        z = -x * std::sin(a) + z * std::cos(a), x = t;
    };
    const auto aroundZ = [&](double a) {
        const double t = x * std::cos(a) - y * std::sin(a);
        y = x * std::sin(a) + y * std::cos(a), x = t;
    };
    if (!back) {
        aroundX(radians[0]), aroundY(radians[1]), aroundZ(radians[2]);
    } else {
        aroundZ(-radians[2]), aroundY(-radians[1]), aroundX(-radians[0]);
    }
}

std::shared_ptr<const Mesh3> moved(const Mesh3& mesh, const ModelPlacement& placement, bool back) {
    Mesh3 result;
    result.vertices = mesh.vertices;
    result.colours = mesh.colours;
    result.source = mesh.source;
    const double radians[3] = {-placement.rotate[0] * kDegree, -placement.rotate[1] * kDegree, -placement.rotate[2] * kDegree};
    double scale[3];
    for (int i = 0; i < 3; ++i) {
        scale[i] = std::abs(placement.scale[i]) < 1e-3 ? (placement.scale[i] < 0 ? -1e-3 : 1e-3) : placement.scale[i];
    }
    for (std::size_t i = 0; i + 2 < result.vertices.size(); i += 3) {
        double x = result.vertices[i], y = result.vertices[i + 1], z = result.vertices[i + 2];
        if (!back) {
            x *= scale[0], y *= scale[1], z *= scale[2];
            turn(x, y, z, radians, false);
            x += placement.offset[0], y += placement.offset[1], z += placement.offset[2];
        } else {
            x -= placement.offset[0], y -= placement.offset[1], z -= placement.offset[2];
            turn(x, y, z, radians, true);
            x /= scale[0], y /= scale[1], z /= scale[2];
        }
        result.vertices[i] = static_cast<float>(x);
        result.vertices[i + 1] = static_cast<float>(y);
        result.vertices[i + 2] = static_cast<float>(z);
    }
    return finishMesh(std::move(result));
}
}  // namespace

std::shared_ptr<const Mesh3> fittedMesh(const Mesh3& mesh, int turn, bool mirrored) {
    Mesh3 result;
    result.vertices = mesh.vertices;
    result.colours = mesh.colours;
    result.source = mesh.source;
    if (mirrored) {
        for (std::size_t i = 0; i + 8 < result.vertices.size(); i += 9) {
            result.vertices[i] = -result.vertices[i], result.vertices[i + 3] = -result.vertices[i + 3];
            result.vertices[i + 6] = -result.vertices[i + 6];
            for (int k = 0; k < 3; ++k) std::swap(result.vertices[i + 3 + k], result.vertices[i + 6 + k]);
        }
    }
    // Pads turn counter-clockwise (Y goes up); a model's placement turns clockwise, as KiCad's does.
    ModelPlacement placement;
    placement.rotate[2] = -turn;
    return placedMesh(result, placement);
}

std::shared_ptr<const Mesh3> placedMesh(const Mesh3& mesh, const ModelPlacement& placement) { return moved(mesh, placement, false); }
std::shared_ptr<const Mesh3> unplacedMesh(const Mesh3& mesh, const ModelPlacement& placement) { return moved(mesh, placement, true); }

namespace {
Vec3 across(const EnclosurePlace& p) {   // the z of a place
    return {p.x[1] * p.y[2] - p.x[2] * p.y[1], p.x[2] * p.y[0] - p.x[0] * p.y[2], p.x[0] * p.y[1] - p.x[1] * p.y[0]};
}
}  // namespace

Vec3 neighbourPoint(const Board& board, const Footprint& enclosure, const EnclosurePlace& place, Vec3 l) {
    const Vec3 z = across(place);
    return modelPoint(board, enclosure, {place.origin[0] + place.x[0] * l.x + place.y[0] * l.y + z.x * l.z,
                                         place.origin[1] + place.x[1] * l.x + place.y[1] * l.y + z.y * l.z,
                                         place.origin[2] + place.x[2] * l.x + place.y[2] * l.y + z.z * l.z});
}

Vec3 modelPoint(const Board& board, const Footprint& footprint, Vec3 local) {
    // The model of an enclosure stands around the place the board has in it.
    if (footprint.place >= 0 && footprint.place < static_cast<int>(footprint.places.size())) {
        const EnclosurePlace& p = footprint.places[static_cast<std::size_t>(footprint.place)];
        const Vec3 d{local.x - p.origin[0], local.y - p.origin[1], local.z - p.origin[2]}, z = across(p);
        local = {d.x * p.x[0] + d.y * p.x[1] + d.z * p.x[2], d.x * p.y[0] + d.y * p.y[1] + d.z * p.y[2], d.x * z.x + d.y * z.y + d.z * z.z};
    }
    // On the back the model is turned over: left and right swap, and it hangs below the board.
    const bool front = footprint.side == Side::Front;
    const Vec3 t = turned({front ? local.x : -local.x, local.y, 0}, footprint.rotation);
    return {t.x + toMm(footprint.position.x), t.y + toMm(footprint.position.y),
            front ? toMm(board.thickness) + local.z : -local.z};
}

bool bodyBox(const Board& board, const Footprint& footprint, Box3& box) {
    if (!footprint.model || footprint.model->vertices.empty()) {
        return false;
    }
    const Mesh3& m = *footprint.model;
    const Vec3 middle = modelPoint(board, footprint, {(m.min[0] + m.max[0]) / 2.0, (m.min[1] + m.max[1]) / 2.0, (m.min[2] + m.max[2]) / 2.0});
    box.centre = middle;
    box.half = {(m.max[0] - m.min[0]) / 2.0, (m.max[1] - m.min[1]) / 2.0, (m.max[2] - m.min[2]) / 2.0};
    box.rotation = footprint.rotation;
    if (footprint.place >= 0 && footprint.place < static_cast<int>(footprint.places.size())) {
        // Turned as the place is: its size along the axes of the board.
        const EnclosurePlace& p = footprint.places[static_cast<std::size_t>(footprint.place)];
        const Vec3 h = box.half, z = across(p);
        const auto reach = [&](double x, double y, double w) { return std::abs(x) * h.x + std::abs(y) * h.y + std::abs(w) * h.z; };
        box.half = {reach(p.x[0], p.x[1], p.x[2]), reach(p.y[0], p.y[1], p.y[2]), reach(z.x, z.y, z.z)};
    }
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
    // A wall or the lid is a slab; what is left of it around its openings is a few smaller slabs.
    struct Rect { double u0, u1, v0, v1; };
    const auto pieces = [&](const char* side, Rect whole) {
        std::vector<Rect> left{whole};
        // The holes of the openings: a rectangle, or a round one as strips across it, each as wide as
        // the circle is where it is widest within the strip, so the circle is clear all round.
        std::vector<Rect> holes;
        for (const MechPart::Opening& opening : part.openings) {
            if (opening.side != side || opening.width <= 0 || opening.height <= 0) continue;
            const double mid = (whole.u0 + whole.u1) / 2;
            const bool isLid = std::string(side) == "lid";
            const double uc = mid + toMm(opening.along), vc = (isLid ? (whole.v0 + whole.v1) / 2 : 0) + toMm(opening.up);
            const double hu = toMm(opening.width) / 2, hv = toMm(opening.height) / 2;
            if (!opening.round) {
                holes.push_back({uc - hu, uc + hu, vc - hv, vc + hv});
                continue;
            }
            const int strips = std::clamp(static_cast<int>(std::ceil(2 * hv / 0.25)), 8, 64);
            for (int k = 0; k < strips; ++k) {
                const double v0 = vc - hv + 2 * hv * k / strips, v1 = vc - hv + 2 * hv * (k + 1) / strips;
                const double nearest = (v0 <= vc && vc <= v1) ? 0.0 : std::min(std::abs(v0 - vc), std::abs(v1 - vc));
                const double half = hu * std::sqrt(std::max(0.0, 1 - (nearest / hv) * (nearest / hv)));
                holes.push_back({uc - half, uc + half, v0, v1});
            }
        }
        for (const Rect& hole : holes) {
            std::vector<Rect> next;
            for (const Rect& r : left) {
                if (hole.u0 >= r.u1 || hole.u1 <= r.u0 || hole.v0 >= r.v1 || hole.v1 <= r.v0) {
                    next.push_back(r);
                    continue;
                }
                if (hole.u0 > r.u0) next.push_back({r.u0, hole.u0, r.v0, r.v1});
                if (hole.u1 < r.u1) next.push_back({hole.u1, r.u1, r.v0, r.v1});
                const double a = std::max(r.u0, hole.u0), b = std::min(r.u1, hole.u1);
                if (hole.v0 > r.v0) next.push_back({a, b, r.v0, hole.v0});
                if (hole.v1 < r.v1) next.push_back({a, b, hole.v1, r.v1});
            }
            left = next;
        }
        return left;
    };
    // The walls: u along the wall, v upwards.
    for (const Rect& r : pieces("left", {-sy / 2, sy / 2, w, sz})) add({-(sx - w) / 2, (r.u0 + r.u1) / 2, (r.v0 + r.v1) / 2}, {w / 2, (r.u1 - r.u0) / 2, (r.v1 - r.v0) / 2});
    for (const Rect& r : pieces("right", {-sy / 2, sy / 2, w, sz})) add({(sx - w) / 2, (r.u0 + r.u1) / 2, (r.v0 + r.v1) / 2}, {w / 2, (r.u1 - r.u0) / 2, (r.v1 - r.v0) / 2});
    for (const Rect& r : pieces("near", {-(sx / 2 - w), sx / 2 - w, w, sz})) add({(r.u0 + r.u1) / 2, -(sy - w) / 2, (r.v0 + r.v1) / 2}, {(r.u1 - r.u0) / 2, w / 2, (r.v1 - r.v0) / 2});
    for (const Rect& r : pieces("far", {-(sx / 2 - w), sx / 2 - w, w, sz})) add({(r.u0 + r.u1) / 2, (sy - w) / 2, (r.v0 + r.v1) / 2}, {(r.u1 - r.u0) / 2, w / 2, (r.v1 - r.v0) / 2});
    // The lid lies on the walls: u along X, v along Y.
    if (part.lid) {
        for (const Rect& r : pieces("lid", {-sx / 2, sx / 2, -sy / 2, sy / 2})) add({(r.u0 + r.u1) / 2, (r.v0 + r.v1) / 2, sz + w / 2}, {(r.u1 - r.u0) / 2, (r.v1 - r.v0) / 2, w / 2});
    }
    return boxes;
}

bool openingFor(const Board& board, const MechPart& enclosure, const Footprint& footprint, Coord spare, MechPart::Opening& opening) {
    Box3 body;
    if (enclosure.kind != MechPart::Kind::Box || enclosure.wall <= 0 || !bodyBox(board, footprint, body)) {
        return false;
    }
    // The body in the frame of the enclosure: its middle at the origin, its walls along the axes.
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    bool any = false;
    for (int corner = 0; corner < 4; ++corner) {
        const Vec3 own = turned({(corner & 1) ? body.half.x : -body.half.x, (corner & 2) ? body.half.y : -body.half.y, 0}, body.rotation);
        const Vec3 world{body.centre.x + own.x - toMm(enclosure.position.x), body.centre.y + own.y - toMm(enclosure.position.y), 0};
        const Vec3 local = turned(world, -enclosure.rotation);
        if (!any) {
            x0 = x1 = local.x;
            y0 = y1 = local.y;
            any = true;
        }
        x0 = std::min(x0, local.x), x1 = std::max(x1, local.x), y0 = std::min(y0, local.y), y1 = std::max(y1, local.y);
    }
    const double z0 = body.centre.z - body.half.z - toMm(enclosure.z), z1 = body.centre.z + body.half.z - toMm(enclosure.z);
    const double innerX = toMm(enclosure.sizeX) / 2 - toMm(enclosure.wall), innerY = toMm(enclosure.sizeY) / 2 - toMm(enclosure.wall);
    // How far the body is from the inside of each wall; a connector that reaches through a wall is less than nothing away.
    const double toLeft = x0 + innerX, toRight = innerX - x1, toNear = y0 + innerY, toFar = innerY - y1;
    const double nearest = std::min({toLeft, toRight, toNear, toFar});
    const double room = toMm(spare);
    const bool alongY = nearest == toLeft || nearest == toRight;
    opening.side = nearest == toLeft ? "left" : nearest == toRight ? "right" : nearest == toNear ? "near" : "far";
    opening.along = fromMm(alongY ? (y0 + y1) / 2 : (x0 + x1) / 2);
    opening.width = fromMm((alongY ? y1 - y0 : x1 - x0) + 2 * room);
    opening.up = fromMm((z0 + z1) / 2);
    opening.height = fromMm(z1 - z0 + 2 * room);
    return true;
}

int enclosureOf(const Board& board, const Footprint& footprint) {
    Box3 body;
    Vec3 middle;
    if (bodyBox(board, footprint, body)) {
        middle = body.centre;
    } else {
        middle = {toMm(footprint.position.x), toMm(footprint.position.y), 0};
    }
    int first = -1;
    for (std::size_t i = 0; i < board.parts.size(); ++i) {
        const MechPart& part = board.parts[i];
        if (part.kind != MechPart::Kind::Box || part.wall <= 0) continue;
        if (first < 0) first = static_cast<int>(i);
        const Vec3 local = turned({middle.x - toMm(part.position.x), middle.y - toMm(part.position.y), 0}, -part.rotation);
        const double z = middle.z - toMm(part.z);
        if (std::abs(local.x) < toMm(part.sizeX) / 2 && std::abs(local.y) < toMm(part.sizeY) / 2 && z > -1 && z < toMm(part.sizeZ) + toMm(part.wall)) {
            return static_cast<int>(i);
        }
    }
    return first;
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
    const bool hole = edge == "hole_min" || edge == "hole_max";
    const bool low = edge == "min" || edge == "inner_min" || edge == "hole_min";
    if (edge != "centre" && edge != "min" && edge != "max" && !inner && !hole) {
        throw std::runtime_error("The edge of a dimension is centre, min, max, inner_min, inner_max, hole_min or hole_max");
    }
    if (hole && anchor.kind != DimAnchor::Kind::Pad) {
        throw std::runtime_error("Only a pad has the edges of a hole");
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
        case DimAnchor::Kind::Pad: {
            const Pad* pad = nullptr;
            const Footprint* footprint = padOf(board, anchor.name, pad);
            if (!footprint) {
                throw std::runtime_error("There is no pad '" + anchor.name + "' on the board (reference.pad, J1.3)");
            }
            const Vec2 at = toVec(padPosition(*footprint, *pad));
            const bool through = pad->drill > 0;
            const double z = footprint->side == Side::Front ? toMm(board.thickness) : 0.0;
            centre = {at.x / 1e6, at.y / 1e6, through ? toMm(board.thickness) / 2 : z};
            if (hole) {
                if (pad->drill <= 0) throw std::runtime_error("The pad '" + anchor.name + "' has no hole");
                const double r = toMm(pad->drill) / 2;
                bounds = {{centre.x - r, centre.y - r, 0}, {centre.x + r, centre.y + r, toMm(board.thickness)}};
            } else {
                const Shape shape = padShape(*footprint, *pad);
                const Vec2 lowCorner = shape.min(), highCorner = shape.max();
                bounds = {{lowCorner.x / 1e6, lowCorner.y / 1e6, through ? 0.0 : z}, {highCorner.x / 1e6, highCorner.y / 1e6, through ? toMm(board.thickness) : z}};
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

Dimension dimensionBetween(const Board& board, DimAnchor first, Vec3 firstClick, DimAnchor second, Vec3 secondClick,
                           bool height) {
    Dimension dimension;
    dimension.axis = height ? 'z' : std::abs(secondClick.x - firstClick.x) >= std::abs(secondClick.y - firstClick.y) ? 'x' : 'y';
    const auto nearest = [&](DimAnchor anchor, Vec3 click) {
        const double wanted = axisOf(click, dimension.axis);
        double best = 0;
        std::string edge;
        for (const char* candidate : {"min", "centre", "max", "inner_min", "inner_max"}) {
            anchor.edge = candidate;
            double at;
            try {
                at = anchorPosition(board, anchor, dimension.axis);
            } catch (const std::exception&) {
                if (edge.empty() && std::string(candidate) == "max") {
                    throw;  // the thing itself is missing
                }
                continue;  // no walls: no inner edges
            }
            if (edge.empty() || std::abs(at - wanted) < best) {
                best = std::abs(at - wanted);
                edge = candidate;
            }
        }
        anchor.edge = edge;
        return anchor;
    };
    dimension.from = nearest(first, firstClick);
    dimension.to = nearest(second, secondClick);
    return dimension;
}

void dropBrokenDimensions(Board& board) {
    const auto gone = [&](const DimAnchor& anchor) {
        const Pad* pad = nullptr;
        return (anchor.kind == DimAnchor::Kind::Footprint && board.findFootprint(anchor.name) < 0) ||
               (anchor.kind == DimAnchor::Kind::Part && board.findPart(anchor.name) < 0) ||
               (anchor.kind == DimAnchor::Kind::Pad && !padOf(board, anchor.name, pad));
    };
    std::erase_if(board.dimensions, [&](const Dimension& d) { return gone(d.from) || gone(d.to); });
}

namespace {

// Whether a block, seen from above, covers some of the board inside its outline and outside its cut-outs.
bool onOutline(const Board& board, const Box3& box) {
    if (board.outline.size() < 3) return true;
    const double turn = box.rotation * 3.14159265358979323846 / 180.0, c = std::cos(turn), s = std::sin(turn);
    std::vector<Vec2> corners;
    for (const auto& [sx, sy] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{1, 1}, std::pair{-1, 1}}) {
        const double x = sx * box.half.x, y = sy * box.half.y;
        corners.push_back({(box.centre.x + x * c - y * s) * 1e6, (box.centre.y + x * s + y * c) * 1e6});
    }
    const auto inRect = [&](Vec2 p) {
        const double dx = p.x / 1e6 - box.centre.x, dy = p.y / 1e6 - box.centre.y;
        return std::abs(dx * c + dy * s) < box.half.x && std::abs(-dx * s + dy * c) < box.half.y;
    };
    const auto crosses = [&](const std::vector<Point>& polygon) {
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            const Vec2 a = toVec(polygon[i]), b = toVec(polygon[(i + 1) % polygon.size()]);
            for (std::size_t k = 0; k < 4; ++k) {
                if (segmentDistance(a, b, corners[k], corners[(k + 1) % 4]) <= 0) return true;
            }
        }
        return false;
    };
    // Wholly in a cut-out: it passes through the board without touching it.
    for (const std::vector<Point>& cutout : board.cutouts) {
        if (cutout.size() >= 3 && !crosses(cutout) && std::all_of(corners.begin(), corners.end(), [&](Vec2 p) { return insidePolygon(p, cutout); })) return false;
    }
    if (crosses(board.outline)) return true;
    if (std::any_of(corners.begin(), corners.end(), [&](Vec2 p) { return insidePolygon(p, board.outline); })) return true;
    return std::any_of(board.outline.begin(), board.outline.end(), [&](Point p) { return inRect(toVec(p)); });
}

}  // namespace

// Whether a triangle of a footprint's 3D model lies in a box (on the board, the model placed as it is drawn).
static bool modelHitsBox(const Board& board, const Footprint& footprint, const Box3& box) {
    if (!footprint.model) return false;
    const std::vector<float>& m = footprint.model->vertices;
    for (std::size_t i = 0; i + 8 < m.size(); i += 9) {
        Vec3 v[3];
        for (int k = 0; k < 3; ++k) {
            const Vec3 world = modelPoint(board, footprint, {m[i + 3 * k], m[i + 3 * k + 1], m[i + 3 * k + 2]});
            v[k] = turned(sub(world, box.centre), -box.rotation);
        }
        if (triangleInBox(v[0], v[1], v[2], box.half)) return true;
    }
    return false;
}

namespace {
struct Triangle {
    Vec3 v[3];
    Bounds3 b;
};
// The triangles of a footprint's model that reach into the room `within`, as they lie on the board, from low X to high.
std::vector<Triangle> trianglesIn(const Board& board, const Footprint& footprint, Bounds3 within) {
    std::vector<Triangle> out;
    // The rooms compared are a little smaller than the bodies: their outer faces count all the same.
    within.min = {within.min.x - 1, within.min.y - 1, within.min.z - 1};
    within.max = {within.max.x + 1, within.max.y + 1, within.max.z + 1};
    const std::vector<float>& m = footprint.model->vertices;
    for (std::size_t i = 0; i + 8 < m.size(); i += 9) {
        Triangle t;
        for (int k = 0; k < 3; ++k) {
            const Vec3 p = t.v[k] = modelPoint(board, footprint, {m[i + 3 * k], m[i + 3 * k + 1], m[i + 3 * k + 2]});
            if (k == 0) t.b = {p, p};
            t.b.min = {std::min(t.b.min.x, p.x), std::min(t.b.min.y, p.y), std::min(t.b.min.z, p.z)};
            t.b.max = {std::max(t.b.max.x, p.x), std::max(t.b.max.y, p.y), std::max(t.b.max.z, p.z)};
        }
        if (t.b.min.x < within.max.x && t.b.max.x > within.min.x && t.b.min.y < within.max.y && t.b.max.y > within.min.y && t.b.min.z < within.max.z && t.b.max.z > within.min.z) {
            out.push_back(t);
        }
    }
    std::sort(out.begin(), out.end(), [](const Triangle& a, const Triangle& b) { return a.b.min.x < b.b.min.x; });
    return out;
}
// Whether an edge of `a` goes through `b`. Surfaces that only lie on each other do not.
bool edgeThrough(const Triangle& a, const Triangle& b) {
    const auto cross = [](Vec3 u, Vec3 w) { return Vec3{u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x}; };
    const auto dot = [](Vec3 u, Vec3 w) { return u.x * w.x + u.y * w.y + u.z * w.z; };
    Vec3 n = cross(sub(b.v[1], b.v[0]), sub(b.v[2], b.v[0]));
    const double length = std::sqrt(dot(n, n));
    if (length < 1e-9) return false;
    n = {n.x / length, n.y / length, n.z / length};
    double far[3];
    for (int k = 0; k < 3; ++k) far[k] = dot(sub(a.v[k], b.v[0]), n);
    for (int k = 0; k < 3; ++k) {
        const double p = far[k], q = far[(k + 1) % 3];
        if (!((p > kTouch && q < -kTouch) || (p < -kTouch && q > kTouch))) continue;
        const double part = p / (p - q);
        const Vec3 from = a.v[k], to = a.v[(k + 1) % 3];
        const Vec3 at{from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part, from.z + (to.z - from.z) * part};
        bool inside = true;
        for (int e = 0; e < 3 && inside; ++e) {
            const Vec3 side = sub(b.v[(e + 1) % 3], b.v[e]);
            const double reach = std::sqrt(dot(side, side));
            inside = reach < 1e-9 || dot(cross(side, sub(at, b.v[e])), n) / reach > kTouch;
        }
        if (inside) return true;
    }
    return false;
}
// Whether the surfaces of two models go through each other.
bool modelsCross(const Board& board, const Footprint& first, const Footprint& second, const Bounds3& a, const Bounds3& b) {
    const std::vector<Triangle> one = trianglesIn(board, first, b), two = trianglesIn(board, second, a);
    std::size_t begin = 0;
    double widest = 0;
    for (const Triangle& t : two) widest = std::max(widest, t.b.max.x - t.b.min.x);
    for (const Triangle& t : one) {
        while (begin < two.size() && two[begin].b.min.x + widest < t.b.min.x) ++begin;
        for (std::size_t i = begin; i < two.size() && two[i].b.min.x < t.b.max.x; ++i) {
            const Triangle& o = two[i];
            if (o.b.max.x <= t.b.min.x || o.b.max.y <= t.b.min.y || o.b.min.y >= t.b.max.y || o.b.max.z <= t.b.min.z || o.b.min.z >= t.b.max.z) continue;
            if (edgeThrough(t, o) || edgeThrough(o, t)) return true;
        }
    }
    return false;
}
// Whether a piece of the surface of `first` lies in the solid `second`: two bodies that share their faces do not go
// through each other and are in each other all the same.
bool modelInside(const Board& board, const Footprint& first, const Footprint& second, const Bounds3& b) {
    const std::vector<Triangle> pieces = trianglesIn(board, first, b), body = trianglesIn(board, second, b);
    const Vec3 ray{0.5377, 0.6183, 0.5732};   // along no axis, so that it meets no edge
    const std::size_t step = std::max<std::size_t>(1, pieces.size() / 200);
    for (std::size_t i = 0; i < pieces.size(); i += step) {
        const Triangle& t = pieces[i];
        const Vec3 from{(t.v[0].x + t.v[1].x + t.v[2].x) / 3, (t.v[0].y + t.v[1].y + t.v[2].y) / 3, (t.v[0].z + t.v[1].z + t.v[2].z) / 3};
        int through = 0;
        bool onSurface = false;
        for (const Triangle& o : body) {
            const Vec3 u = sub(o.v[1], o.v[0]), w = sub(o.v[2], o.v[0]), s = sub(from, o.v[0]);
            const Vec3 h{ray.y * w.z - ray.z * w.y, ray.z * w.x - ray.x * w.z, ray.x * w.y - ray.y * w.x};
            const double d = u.x * h.x + u.y * h.y + u.z * h.z;
            if (std::abs(d) < 1e-12) continue;
            const double p = (s.x * h.x + s.y * h.y + s.z * h.z) / d;
            const Vec3 q{s.y * u.z - s.z * u.y, s.z * u.x - s.x * u.z, s.x * u.y - s.y * u.x};
            const double r = (ray.x * q.x + ray.y * q.y + ray.z * q.z) / d, along = (w.x * q.x + w.y * q.y + w.z * q.z) / d;
            if (p < 0 || r < 0 || p + r > 1) continue;
            if (std::abs(along) < 2 * kTouch) onSurface = true;
            else if (along > 0) ++through;
        }
        if (!onSurface && through % 2 == 1) return true;
    }
    return false;
}
}  // namespace

std::vector<Collision> findCollisions(const Board& board) {
    struct Solid {
        std::string name;
        std::vector<Box3> boxes;
        const MechPart* mesh = nullptr;
        bool onBoard = false;  // the board and what is soldered to it
        Bounds3 bounds;
        const Footprint* model = nullptr;   // a component with a 3D model: its true shape decides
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
            if (footprint.model && footprint.model->triangles() > 0) solid.model = &footprint;
            grow(solid);
            solids.push_back(solid);
        }
    }
    // The other boards in the enclosure, as they are: this board and its parts against them.
    std::vector<MechPart> others;
    for (const Footprint& footprint : board.footprints) {
        for (const EnclosureNeighbour& other : footprint.neighbours) {
            const auto place = std::find_if(footprint.places.begin(), footprint.places.end(), [&](const EnclosurePlace& p) { return p.name == other.place; });
            if (!other.mesh || place == footprint.places.end()) continue;
            auto points = std::make_shared<std::vector<float>>(other.mesh->vertices);
            for (std::size_t i = 0; i + 2 < points->size(); i += 3) {
                const Vec3 p = neighbourPoint(board, footprint, *place, {(*points)[i], (*points)[i + 1], (*points)[i + 2]});
                (*points)[i] = static_cast<float>(p.x), (*points)[i + 1] = static_cast<float>(p.y), (*points)[i + 2] = static_cast<float>(p.z);
            }
            MechPart part;
            part.name = other.place + " (" + other.file + ")";
            part.kind = MechPart::Kind::Mesh;
            part.mesh = points;
            others.push_back(part);
        }
    }
    for (const MechPart& part : others) solids.push_back({part.name, {}, &part, false, partBounds(part), nullptr});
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
            // What is meant to be in the enclosure is, the other boards too.
            const auto other = [&](const Solid& s) { return s.mesh && !others.empty() && s.mesh >= others.data() && s.mesh < others.data() + others.size(); };
            const auto around = [](const Solid& s) { return s.model && isEnclosure(*s.model); };
            if ((other(a) && around(b)) || (other(b) && around(a))) continue;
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
                        // The board is taken by its true outline, not by the box around it: a part in the
                        // notch of an L-shaped board, or passing through a cut-out, does not touch it.
                        if (!hit && overlap(first, second) && (a.name != "board" || onOutline(board, second))) {
                            mark(a.onBoard ? first : second);
                        }
                    }
                }
            }
            // The boxes touch; a component with a model touches only where a triangle of it lies in the
            // other's box. Of two components either way will do: one may stand inside the other, where
            // no triangle of the outer one reaches the inner one's box.
            if (hit && (a.model || b.model) && !a.mesh && !b.mesh && a.name != "board") {
                const auto shapeHits = [&](const Solid& shaped, const Solid& other) {
                    for (const Box3& box : other.boxes) {
                        if (modelHitsBox(board, *shaped.model, box)) return true;
                    }
                    return false;
                };
                // An enclosure is meant to have the others inside it: only its walls, floor and lid count.
                const bool boxA = a.model && isEnclosure(*a.model), boxB = b.model && isEnclosure(*b.model);
                hit = (a.model && !boxB && shapeHits(a, b)) || (b.model && !boxA && shapeHits(b, a));
                // With both shapes known they have to go through each other or be in each other, not only in the box around
                // the other; in an enclosure everything is.
                if (hit && a.model && b.model && a.model->model && b.model->model) {
                    hit = modelsCross(board, *a.model, *b.model, a.bounds, b.bounds) ||
                          (!boxA && !boxB && (modelInside(board, *a.model, *b.model, b.bounds) || modelInside(board, *b.model, *a.model, a.bounds)));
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

}  // namespace ctrleda::core
