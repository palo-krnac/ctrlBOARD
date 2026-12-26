#include "ctrlboard/io/View3d.h"

#include <algorithm>
#include <unordered_map>
#include <mutex>
#include <memory>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Zones.h"

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint32_t kAccent = 0xff9d3c;
// The board as it comes from the factory.
constexpr std::uint32_t kMask = 0x1c6b3a;        // green solder mask
constexpr std::uint32_t kMaskCopper = 0x2f9150;  // copper seen through the mask
constexpr std::uint32_t kMaskPour = 0x257d44;
constexpr std::uint32_t kLaminate = 0xc8b47c;    // the cut edge of the board
constexpr std::uint32_t kBare = 0x8a7b4e;        // the board without mask, in the opening around a pad
constexpr std::uint32_t kTin = 0xc9cdd2;         // pads, leads, shields
constexpr std::uint32_t kHole = 0x0c0f14;
constexpr std::uint32_t kDimension = 0xffd866;

Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 mul(Vec3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Basis {
    Vec3 right, up, forward;
};
Basis basisOf(const Camera& camera);
}  // namespace

void cameraAxes(const Camera& camera, Vec3& right, Vec3& up, Vec3& forward) {
    const Basis b = basisOf(camera);
    right = b.right, up = b.up, forward = b.forward;
}

namespace {
Basis basisOf(const Camera& camera) {
    const double yaw = camera.yaw * kPi / 180.0;
    const double pitch = camera.pitch * kPi / 180.0;
    Basis b;
    b.forward = {std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), -std::sin(pitch)};
    b.right = {std::cos(yaw), -std::sin(yaw), 0};
    b.up = cross(b.right, b.forward);
    return b;
}

std::uint32_t scaled(std::uint32_t colour, double k) {
    const auto channel = [&](int shift) {
        return static_cast<std::uint32_t>(std::clamp(((colour >> shift) & 0xff) * k, 0.0, 255.0));
    };
    return (channel(16) << 16) | (channel(8) << 8) | channel(0);
}

// Builds the triangles of a scene.
struct Builder {
    Scene& scene;
    Surface surface = Surface::Other;   // of what is being built

    void triangle(Vec3 a, Vec3 b, Vec3 c, std::uint32_t colour, std::uint32_t id, float opacity = 1) {
        Triangle t{a, b, c, colour, opacity, id};
        t.surface = surface;
        t.ownOpacity = opacity;
        scene.triangles.push_back(t);
    }
    void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, std::uint32_t colour, std::uint32_t id, float opacity = 1) {
        triangle(a, b, c, colour, id, opacity);
        triangle(a, c, d, colour, id, opacity);
    }
    // A convex flat shape at height z.
    void fan(const std::vector<Vec2>& points, double z, std::uint32_t colour, std::uint32_t id) {
        for (std::size_t i = 1; i + 1 < points.size(); ++i) {
            triangle({points[0].x, points[0].y, z}, {points[i].x, points[i].y, z},
                     {points[i + 1].x, points[i + 1].y, z}, colour, id);
        }
    }
    // How many straight sides a circle of radius r (mm) needs so that no side stands off the true circle by
    // more than 4 µm: a small via stays a few triangles, a 3 mm hole looks round up close.
    static int sidesFor(double r) {
        const double step = 2 * std::acos(std::max(-1.0, 1 - 0.004 / std::max(r, 1e-3)));
        return std::clamp(static_cast<int>(std::ceil(2 * kPi / step)), 12, 160);
    }
    void disc(Vec2 centre, double r, double z, std::uint32_t colour, std::uint32_t id, int sides = 0) {
        if (sides <= 0) sides = sidesFor(r);
        std::vector<Vec2> points;
        for (int i = 0; i < sides; ++i) {
            const double a = 2 * kPi * i / sides;
            points.push_back({centre.x + r * std::cos(a), centre.y + r * std::sin(a)});
        }
        fan(points, z, colour, id);
    }
    // A piece of copper (Shape, in nm) at height z.
    void copper(const Shape& shape, double z, std::uint32_t colour, std::uint32_t id, bool roundEnds) {
        if (shape.kind == Shape::Kind::Polygon) {
            std::vector<Vec2> corners;
            for (Vec2 p : shape.points) corners.push_back({toMm(p.x), toMm(p.y)});
            fan(corners, z, colour, id);
            return;
        }
        const Vec2 a = {toMm(shape.a.x), toMm(shape.a.y)}, b = {toMm(shape.b.x), toMm(shape.b.y)};
        if (shape.kind == Shape::Kind::Rect) {
            fan({a, {b.x, a.y}, b, {a.x, b.y}}, z, colour, id);
            return;
        }
        const double r = toMm(shape.r);
        const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
        if (length > 1e-9) {
            const double nx = -dy / length * r, ny = dx / length * r;
            fan({{a.x + nx, a.y + ny}, {a.x - nx, a.y - ny}, {b.x - nx, b.y - ny}, {b.x + nx, b.y + ny}}, z, colour, id);
        }
        if (roundEnds || length <= 1e-9) {
            disc(a, r, z, colour, id);
            if (length > 1e-9) {
                disc(b, r, z, colour, id);
            }
        }
    }
    void box(const Box3& box, std::uint32_t colour, std::uint32_t id, float opacity, std::uint32_t edge) {
        const double a = box.rotation * kPi / 180.0;
        const double c = std::cos(a), s = std::sin(a);
        Vec3 p[8];
        for (int i = 0; i < 8; ++i) {
            const double x = (i & 1 ? 1 : -1) * box.half.x, y = (i & 2 ? 1 : -1) * box.half.y;
            p[i] = {box.centre.x + x * c - y * s, box.centre.y + x * s + y * c,
                    box.centre.z + (i & 4 ? 1 : -1) * box.half.z};
        }
        const int faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& f : faces) {
            quad(p[f[0]], p[f[1]], p[f[2]], p[f[3]], colour, id, opacity);
        }
        if (edge != 0) {
            const int edges[12][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
            for (const auto& e : edges) {
                scene.lines.push_back({p[e[0]], p[e[1]], edge, 1, id});
            }
        }
    }
};

double area2(const std::vector<Vec2>& p) {
    double sum = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Vec2 a = p[i], b = p[(i + 1) % p.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum;
}

// Cuts a polygon without holes into triangles (ear clipping).
std::vector<int> triangulate(const std::vector<Vec2>& p) {
    std::vector<int> index(p.size());
    for (std::size_t i = 0; i < p.size(); ++i) {
        index[i] = static_cast<int>(i);
    }
    if (area2(p) < 0) {
        std::reverse(index.begin(), index.end());
    }
    const auto turn = [&](int a, int b, int c) {
        return (p[b].x - p[a].x) * (p[c].y - p[a].y) - (p[b].y - p[a].y) * (p[c].x - p[a].x);
    };
    std::vector<int> out;
    int guard = static_cast<int>(p.size() * p.size()) + 8;
    std::size_t from = 0;  // go on round the outline where the last ear was cut, not from its start
    while (index.size() > 3 && guard-- > 0) {
        bool cut = false;
        for (std::size_t k = 0; k < index.size(); ++k) {
            const std::size_t i = (from + k) % index.size();
            const int a = index[(i + index.size() - 1) % index.size()], b = index[i], c = index[(i + 1) % index.size()];
            if (turn(a, b, c) <= 0) {
                continue;
            }
            bool empty = true;
            for (int other : index) {
                // A corner that lies on a corner of the ear (the two sides of a seam to an opening) is not in its way.
                const auto same = [&](int one, int two) { return p[one].x == p[two].x && p[one].y == p[two].y; };
                if (other != a && other != b && other != c && !same(other, a) && !same(other, b) && !same(other, c) &&
                    turn(a, b, other) >= 0 && turn(b, c, other) >= 0 && turn(c, a, other) >= 0) {
                    empty = false;
                    break;
                }
            }
            if (empty) {
                out.insert(out.end(), {a, b, c});
                index.erase(index.begin() + static_cast<std::ptrdiff_t>(i));
                from = i == 0 ? 0 : i - 1;
                cut = true;
                break;
            }
        }
        if (!cut) {
            index.erase(index.begin());  // a damaged outline: drop a corner and go on
        }
    }
    if (index.size() == 3) {
        out.insert(out.end(), index.begin(), index.end());
    }
    return out;
}

// The triangles of a pour's surface (mm, three corners each). Worked out once for each fill: the scene is
// built again on every change of the board, the copper of a pour changes only when it is poured again.
std::shared_ptr<const std::vector<Vec2>> pourTriangles(const Zone& zone) {
    if (zone.filled.empty()) return nullptr;
    std::uint64_t key = 1469598103934665603ull;
    const auto mix = [&](std::uint64_t v) { key = (key ^ v) * 1099511628211ull; };
    for (const auto& ring : zone.filled) {
        mix(ring.size());
        for (const Point& p : ring) mix(static_cast<std::uint64_t>(p.x)), mix(static_cast<std::uint64_t>(p.y));
    }
    static std::mutex lock;
    static std::unordered_map<std::uint64_t, std::shared_ptr<const std::vector<Vec2>>> made;
    {
        const std::lock_guard<std::mutex> hold(lock);
        if (const auto found = made.find(key); found != made.end()) return found->second;
    }
    auto triangles = std::make_shared<std::vector<Vec2>>();
    for (const auto& piece : zoneSurfaces(zone, fromMm(1.5))) {
        std::vector<Vec2> corners;
        corners.reserve(piece.size());
        for (const Point& p : piece) corners.push_back({toMm(p.x), toMm(p.y)});
        const std::vector<int> cut = triangulate(corners);
        for (int k : cut) triangles->push_back(corners[static_cast<std::size_t>(k)]);
    }
    const std::lock_guard<std::mutex> hold(lock);
    if (made.size() > 256) made.clear();
    made[key] = triangles;
    return triangles;
}

// ---- PNG ----

struct BitWriter {
    std::string out;
    std::uint32_t buffer = 0;
    int count = 0;
    void bits(std::uint32_t value, int n) {  // low bit first
        buffer |= value << count;
        count += n;
        while (count >= 8) {
            out += static_cast<char>(buffer & 0xff);
            buffer >>= 8;
            count -= 8;
        }
    }
    void code(std::uint32_t value, int n) {  // Huffman codes go high bit first
        std::uint32_t reversed = 0;
        for (int i = 0; i < n; ++i) {
            reversed |= ((value >> i) & 1) << (n - 1 - i);
        }
        bits(reversed, n);
    }
    void symbol(int s) {  // the fixed code of deflate
        if (s < 144) code(0x30 + s, 8);
        else if (s < 256) code(0x190 + s - 144, 9);
        else if (s < 280) code(s - 256, 7);
        else code(0xc0 + s - 280, 8);
    }
    void finish() {
        if (count > 0) {
            out += static_cast<char>(buffer & 0xff);
        }
    }
};

// zlib data: runs of equal bytes are packed, which suits flat pictures.
std::string deflate(const std::string& data) {
    static const int kBase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int kExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    BitWriter w;
    w.out += "\x78\x01";
    w.bits(1, 1);
    w.bits(1, 2);
    std::size_t i = 0;
    while (i < data.size()) {
        std::size_t run = 0;
        if (i > 0) {
            while (run < 258 && i + run < data.size() && data[i + run] == data[i - 1]) {
                ++run;
            }
        }
        if (run >= 3) {
            int k = 28;
            while (kBase[k] > static_cast<int>(run)) {
                --k;
            }
            w.symbol(257 + k);
            w.bits(static_cast<std::uint32_t>(run) - kBase[k], kExtra[k]);
            w.code(0, 5);  // distance 1
            i += run;
        } else {
            w.symbol(static_cast<unsigned char>(data[i]));
            ++i;
        }
    }
    w.symbol(256);
    w.finish();
    std::uint32_t a = 1, b = 0;
    for (unsigned char c : data) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    const std::uint32_t adler = (b << 16) | a;
    for (int shift = 24; shift >= 0; shift -= 8) {
        w.out += static_cast<char>((adler >> shift) & 0xff);
    }
    return w.out;
}

std::uint32_t crc32(const std::string& data) {
    static std::uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t c = n;
            for (int k = 0; k < 8; ++k) {
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            }
            table[n] = c;
        }
        ready = true;
    }
    std::uint32_t c = 0xffffffffu;
    for (unsigned char byte : data) {
        c = table[(c ^ byte) & 0xff] ^ (c >> 8);
    }
    return c ^ 0xffffffffu;
}

std::string be32(std::uint32_t value) {
    std::string out;
    for (int shift = 24; shift >= 0; shift -= 8) {
        out += static_cast<char>((value >> shift) & 0xff);
    }
    return out;
}

std::string chunk(const std::string& type, const std::string& data) {
    return be32(static_cast<std::uint32_t>(data.size())) + type + data + be32(crc32(type + data));
}

}  // namespace

std::uint32_t colourOf(const std::string& text) {
    if (text.size() == 7 && text[0] == '#') {
        return static_cast<std::uint32_t>(std::strtoul(text.c_str() + 1, nullptr, 16));
    }
    return 0x8d99a8;
}

Vec3 Camera::project(Vec3 point) const {
    const Basis b = basisOf(*this);
    const Vec3 d = sub(point, target);
    return {width / 2.0 + dot(d, b.right) * scale, height / 2.0 - dot(d, b.up) * scale, dot(d, b.forward)};
}

Vec3 Camera::pointAt(double x, double y, double depth) const {
    const Basis b = basisOf(*this);
    const double across = (x - width / 2.0) / scale, along = (height / 2.0 - y) / scale;
    return add(target, add(add(mul(b.right, across), mul(b.up, along)), mul(b.forward, depth)));
}

Vec3 Camera::unproject(double x, double y, double z) const {
    const Basis b = basisOf(*this);
    const double across = (x - width / 2.0) / scale, along = (height / 2.0 - y) / scale;
    const Vec3 onScreen = add(target, add(mul(b.right, across), mul(b.up, along)));
    if (std::abs(b.forward.z) < 1e-6) {
        return onScreen;  // seen exactly from the side: the look never meets that height
    }
    const double step = (z - onScreen.z) / b.forward.z;
    return add(onScreen, mul(b.forward, step));
}

DimensionDrawing dimensionDrawing(const Board& board, int index) {
    DimensionDrawing drawing;
    if (index < 0 || index >= static_cast<int>(board.dimensions.size())) {
        return drawing;
    }
    const Dimension& dimension = board.dimensions[index];
    try {
        const Bounds3 a = anchorBounds(board, dimension.from), b = anchorBounds(board, dimension.to);
        const double from = anchorPosition(board, dimension.from, dimension.axis);
        const double to = anchorPosition(board, dimension.to, dimension.axis);
        // Dimensions along the same axis are stacked, so they do not lie on each other.
        int level = 0;
        for (int i = 0; i < index; ++i) {
            level += board.dimensions[i].axis == dimension.axis ? 1 : 0;
        }
        const double away = 3.0 + 2.5 * level;
        const double top = toMm(board.thickness);
        const auto mid = [](double lo, double hi) { return (lo + hi) / 2; };
        if (dimension.axis == 'x') {
            const double y = std::min(a.min.y, b.min.y) - away;
            drawing.from = {from, y, top}, drawing.to = {to, y, top};
            drawing.fromRef = {from, mid(a.min.y, a.max.y), top}, drawing.toRef = {to, mid(b.min.y, b.max.y), top};
        } else if (dimension.axis == 'y') {
            const double x = std::min(a.min.x, b.min.x) - away;
            drawing.from = {x, from, top}, drawing.to = {x, to, top};
            drawing.fromRef = {mid(a.min.x, a.max.x), from, top}, drawing.toRef = {mid(b.min.x, b.max.x), to, top};
        } else {
            const double x = std::max(a.max.x, b.max.x) + away, y = std::min(a.min.y, b.min.y);
            drawing.from = {x, y, from}, drawing.to = {x, y, to};
            drawing.fromRef = {mid(a.min.x, a.max.x), y, from}, drawing.toRef = {mid(b.min.x, b.max.x), y, to};
        }
        char text[32];
        std::snprintf(text, sizeof text, "%.2f", to - from);
        drawing.text = text;
        drawing.valid = true;
    } catch (const std::exception&) {
        drawing.valid = false;
    }
    return drawing;
}

Scene buildScene(const Board& board, const SceneOptions& options) {
    Scene scene;
    Builder build{scene};
    const DrawingStyle& style = options.style;
    const double top = toMm(board.thickness);
    const auto tint = [&](std::uint32_t colour, std::uint32_t id) { return id != 0 && id == options.selected ? kAccent : colour; };

    // The board.
    build.surface = Surface::Board;
    if (board.outline.size() >= 3) {
        std::vector<Vec2> outline;
        for (Point p : board.outline) {
            outline.push_back({toMm(p.x), toMm(p.y)});
        }
        const std::uint32_t id = pickId(Pick::Board, 0);
        const std::uint32_t colour = options.realistic ? kMask : colourOf(style.board);
        // The walls of the openings, then the openings are let into the outline: each is joined to it
        // by a seam from its nearest corner, so that one polygon without holes is left to cut up.
        if (area2(outline) < 0) std::reverse(outline.begin(), outline.end());
        const std::vector<Vec2> rim = outline;
        for (const std::vector<Point>& opening : board.cutouts) {
            std::vector<Vec2> hole;
            for (Point p : opening) hole.push_back({toMm(p.x), toMm(p.y)});
            if (hole.size() < 3) continue;
            for (std::size_t i = 0; i < hole.size(); ++i) {
                const Vec2 a = hole[i], b = hole[(i + 1) % hole.size()];
                build.quad({a.x, a.y, 0}, {b.x, b.y, 0}, {b.x, b.y, top}, {a.x, a.y, top}, options.realistic ? kLaminate : scaled(colour, 1.5), id);
            }
            if (area2(hole) > 0) std::reverse(hole.begin(), hole.end());  // the other way round than the outline
            std::size_t from = 0, to = 0;
            double nearest = 1e300;
            for (std::size_t i = 0; i < outline.size(); ++i) {
                for (std::size_t j = 0; j < hole.size(); ++j) {
                    const double away = std::hypot(outline[i].x - hole[j].x, outline[i].y - hole[j].y);
                    if (away < nearest) nearest = away, from = i, to = j;
                }
            }
            std::vector<Vec2> joined(outline.begin(), outline.begin() + static_cast<std::ptrdiff_t>(from) + 1);
            for (std::size_t k = 0; k <= hole.size(); ++k) joined.push_back(hole[(to + k) % hole.size()]);
            joined.insert(joined.end(), outline.begin() + static_cast<std::ptrdiff_t>(from), outline.end());
            outline = joined;
        }
        const std::vector<int> cut = triangulate(outline);
        for (std::size_t i = 0; i + 2 < cut.size(); i += 3) {
            const Vec2 a = outline[cut[i]], b = outline[cut[i + 1]], c = outline[cut[i + 2]];
            build.triangle({a.x, a.y, top}, {b.x, b.y, top}, {c.x, c.y, top}, colour, id);
            build.triangle({a.x, a.y, 0}, {b.x, b.y, 0}, {c.x, c.y, 0}, colour, id);
        }
        for (std::size_t i = 0; i < rim.size(); ++i) {
            const Vec2 a = rim[i], b = rim[(i + 1) % rim.size()];
            build.quad({a.x, a.y, 0}, {b.x, b.y, 0}, {b.x, b.y, top}, {a.x, a.y, top}, options.realistic ? kLaminate : scaled(colour, 1.5), id);
        }
    }

    // Copper of the two outer layers, a hair above the board.
    const int bottomLayer = board.copperLayers - 1;
    const std::uint32_t pad = colourOf(style.throughPad);
    // Poured copper whose outlines are known is drawn as its surface (smooth edges, few triangles), not by
    // its strokes.
    std::vector<std::shared_ptr<const std::vector<Vec2>>> pours(board.zones.size());
    for (std::size_t z = 0; z < board.zones.size(); ++z) {
        const Zone& zone = board.zones[z];
        if (zone.layer != 0 && zone.layer != bottomLayer) continue;
        pours[z] = pourTriangles(zone);
        if (!pours[z] || pours[z]->empty()) continue;
        const int side = zone.layer == 0 ? 0 : 1;
        if (side == 1 && bottomLayer == 0) continue;
        std::uint32_t colour = colourOf(style.layer(zone.layer, board.copperLayers));
        colour = options.realistic ? kMaskPour : scaled(colour, 0.72);
        // Under an opening drawn in the solder mask the copper is bare: gold fingers, a place for a heat sink.
        if (options.realistic && zone.solid) {
            const bool open = std::any_of(board.drawings.begin(), board.drawings.end(), [&](const FootprintGraphic& g) {
                if (g.layer != DrawLayer::Mask || g.back != (side == 1) || !g.filled || g.points.size() < 3) return false;
                return std::all_of(zone.outline.begin(), zone.outline.end(), [&](Point p) {
                    if (insidePolygon(toVec(p), g.points)) return true;
                    for (std::size_t i = 0; i < g.points.size(); ++i) {   // on its edge, as when both are one shape
                        if (pointSegmentDistance(toVec(p), toVec(g.points[i]), toVec(g.points[(i + 1) % g.points.size()])) < 50'000) return true;
                    }
                    return false;
                });
            });
            if (open) colour = kTin;
        }
        const double z0 = side == 0 ? top + 0.006 : -0.006;
        const std::vector<Vec2>& corners = *pours[z];
        for (std::size_t i = 0; i + 2 < corners.size(); i += 3) {
            const Vec2 a = corners[i], b = corners[i + 1], c = corners[i + 2];
            build.triangle({a.x, a.y, z0}, {b.x, b.y, z0}, {c.x, c.y, z0}, colour, 0);
        }
    }
    for (const CopperItem& item : collectCopper(board)) {
        build.surface = item.kind == CopperItem::Kind::Zone ? Surface::Board : Surface::Other;
        if (item.kind == CopperItem::Kind::Zone && item.index >= 0 && item.index < static_cast<int>(pours.size()) &&
            pours[static_cast<std::size_t>(item.index)] && !pours[static_cast<std::size_t>(item.index)]->empty()) {
            continue;
        }
        std::uint32_t id = 0;
        if (item.kind == CopperItem::Kind::Pad) {
            id = pickId(Pick::Footprint, item.index);
        }
        for (int side = 0; side < 2; ++side) {
            const int layer = side == 0 ? 0 : bottomLayer;
            if ((side == 1 && bottomLayer == 0) || !item.onLayer(layer)) {   // a blind via has copper on the face it starts on only
                continue;
            }
            std::uint32_t colour = colourOf(style.layer(layer, board.copperLayers));
            double lift = 0.012;
            switch (item.kind) {
                case CopperItem::Kind::Pad: colour = options.realistic ? kTin : pad, lift = 0.02; break;
                case CopperItem::Kind::Via: colour = options.realistic ? kMaskCopper : colourOf(style.via), lift = 0.02; break;
                case CopperItem::Kind::Zone: colour = options.realistic ? kMaskPour : scaled(colour, 0.72), lift = 0.006; break;
                case CopperItem::Kind::Track: colour = options.realistic ? kMaskCopper : colour; break;
            }
            // The opening of the solder mask around a pad: the bare board shows in a narrow ring.
            if (options.realistic && item.kind == CopperItem::Kind::Pad && item.index >= 0 && item.index < static_cast<int>(board.footprints.size())) {
                const Footprint& footprint = board.footprints[static_cast<std::size_t>(item.index)];
                if (item.padIndex >= 0 && item.padIndex < static_cast<int>(footprint.pads.size())) {
                    const double grow = static_cast<double>(board.maskExpansionOf(footprint, footprint.pads[static_cast<std::size_t>(item.padIndex)]));
                    if (grow > 0) {
                        Shape opening = item.shape;
                        if (opening.kind == Shape::Kind::Capsule) {
                            opening.r += grow;
                        } else if (opening.kind == Shape::Kind::Rect) {
                            opening.a = {opening.a.x - grow, opening.a.y - grow};
                            opening.b = {opening.b.x + grow, opening.b.y + grow};
                            if (opening.r > 0) opening.r += grow;
                        } else if (!opening.points.empty()) {
                            Vec2 middle{0, 0};
                            for (const Vec2& p : opening.points) middle.x += p.x / static_cast<double>(opening.points.size()), middle.y += p.y / static_cast<double>(opening.points.size());
                            for (Vec2& p : opening.points) {
                                const double away = std::hypot(p.x - middle.x, p.y - middle.y);
                                if (away > 0) p = {p.x + (p.x - middle.x) / away * grow * 1.3, p.y + (p.y - middle.y) / away * grow * 1.3};
                            }
                        }
                        build.copper(opening, side == 0 ? top + 0.016 : -0.016, kBare, id, true);
                    }
                }
            }
            build.copper(item.shape, side == 0 ? top + lift : -lift, colour, id, item.kind != CopperItem::Kind::Zone);
        }
    }
    build.surface = Surface::Other;
    const auto hole = [&](Vec2 centre, double r) {
        build.disc(centre, r, top + 0.03, kHole, 0);
        build.disc(centre, r, -0.03, kHole, 0);
    };
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& p : footprint.pads) {
            if (p.drill <= 0) continue;
            const PadHole drilled = padHole(footprint, p);
            if (drilled.slot()) {
                const Shape slot = Shape::capsule(toVec(drilled.a), toVec(drilled.b), static_cast<double>(drilled.width) / 2);
                build.copper(slot, top + 0.03, kHole, 0, true);
                build.copper(slot, -0.03, kHole, 0, true);
            } else {
                hole({toMm(drilled.a.x), toMm(drilled.a.y)}, toMm(drilled.width) / 2);
            }
        }
    }
    for (const Via& via : board.vias) {
        const Vec2 at{toMm(via.position.x), toMm(via.position.y)};
        const double r = toMm(via.drill) / 2;
        if (viaIsThrough(board, via)) {
            hole(at, r);
            continue;
        }
        // A blind via is a hole seen from the face it starts on only; of a buried one nothing is seen.
        if (viaFirstLayer(board, via) == 0) build.disc(at, r, top + 0.03, kHole, 0);
        if (viaLastLayer(board, via) == board.copperLayers - 1) build.disc(at, r, -0.03, kHole, 0);
    }

    // The silkscreen, printed on the board: lines, circles, outlines of
    // polygons and texts as flat ribbons.
    {
        const std::uint32_t ink = options.realistic ? 0xf1f1ea : colourOf(style.silk);
        const auto ribbon = [&](Point from, Point to, Coord width, bool back) {
            const double ax = toMm(from.x), ay = toMm(from.y), bx = toMm(to.x), by = toMm(to.y);
            const double length = std::hypot(bx - ax, by - ay);
            const double half = std::max(toMm(width), 0.1) / 2;
            if (length < 1e-6) {
                // A dot: of an i, of a full stop.
                const double z = back ? -0.025 : top + 0.025;
                build.quad({ax - half, ay - half, z}, {ax + half, ay - half, z}, {ax + half, ay + half, z}, {ax - half, ay + half, z}, ink, 0);
                return;
            }
            const double nx = -(by - ay) / length * half, ny = (bx - ax) / length * half;
            const double z = back ? -0.025 : top + 0.025;
            build.quad({ax + nx, ay + ny, z}, {bx + nx, by + ny, z}, {bx - nx, by - ny, z}, {ax - nx, ay - ny, z}, ink, 0);
        };
        for (const PlacedGraphic& placed : placedGraphics(board)) {
            const FootprintGraphic& g = *placed.graphic;
            if (g.layer != DrawLayer::Silkscreen) continue;
            if (g.kind == FootprintGraphic::Kind::Line) {
                ribbon(placed.points[0], placed.points[1], g.width, placed.back);
            } else if (g.kind == FootprintGraphic::Kind::Arc) {
                for (std::size_t i = 1; i < placed.points.size(); ++i) ribbon(placed.points[i - 1], placed.points[i], g.width, placed.back);
            } else if (g.kind == FootprintGraphic::Kind::Circle) {
                if (g.filled) build.disc({toMm(placed.points[0].x), toMm(placed.points[0].y)}, toMm(g.radius), placed.back ? -0.025 : top + 0.025, ink, 0);
                Point previous = {placed.points[0].x + g.radius, placed.points[0].y};
                const int sides = Builder::sidesFor(toMm(g.radius));
                for (int i = 1; i <= sides; ++i) {
                    const double a = 2 * 3.14159265358979323846 * i / sides;
                    const Point next = {placed.points[0].x + toCoord(g.radius * std::cos(a)),
                                        placed.points[0].y + toCoord(g.radius * std::sin(a))};
                    ribbon(previous, next, g.width, placed.back);
                    previous = next;
                }
            } else if (g.kind == FootprintGraphic::Kind::Polygon) {
                if (g.filled && placed.points.size() >= 3) {
                    std::vector<Vec2> corners;
                    for (const Point& p : placed.points) corners.push_back({toMm(p.x), toMm(p.y)});
                    const double z = placed.back ? -0.025 : top + 0.025;
                    const std::vector<int> cut = triangulate(corners);
                    for (std::size_t i = 0; i + 2 < cut.size(); i += 3) {
                        const auto at = [&](std::size_t k) { const Vec2 p = corners[static_cast<std::size_t>(cut[i + k])]; return Vec3{p.x, p.y, z}; };
                        build.triangle(at(0), at(1), at(2), ink, 0);
                    }
                }
                for (std::size_t i = 0; i < placed.points.size(); ++i) {
                    ribbon(placed.points[i], placed.points[(i + 1) % placed.points.size()], g.width, placed.back);
                }
            } else if (g.kind == FootprintGraphic::Kind::Text) {
                for (const auto& [from, to] : placedTextStrokes(placed)) {
                    ribbon(from, to, textPenWidth(g), placed.back);
                }
            }
        }
    }

    const std::size_t firstModel = scene.triangles.size();
    // The components: each one that has a 3D model, as its model. One without a model is not drawn.
    for (std::size_t i = 0; i < board.footprints.size(); ++i) {
        const Footprint& footprint = board.footprints[i];
        if (!footprint.model || footprint.doNotPlace) {
            continue;  // a part that is not placed is not on the built board
        }
        const std::uint32_t id = pickId(Pick::Footprint, static_cast<int>(i));
        const Mesh3& m = *footprint.model;
        const bool smooth = m.normals.size() == m.vertices.size();
        // A box around the board is of glass: what is in it is what is looked at.
        const float opacity = isEnclosure(footprint) ? 0.28f : 1.0f;
        build.surface = isEnclosure(footprint) ? Surface::Enclosure : Surface::Body;
        // Directions turn with the part but do not move: the difference of two placed points.
        const Vec3 origin = modelPoint(board, footprint, {0, 0, 0});
        const auto direction = [&](const float* n) { return sub(modelPoint(board, footprint, {n[0], n[1], n[2]}), origin); };
        for (std::size_t t = 0; t < m.triangles(); ++t) {
            const float* v = &m.vertices[t * 9];
            build.triangle(modelPoint(board, footprint, {v[0], v[1], v[2]}), modelPoint(board, footprint, {v[3], v[4], v[5]}),
                           modelPoint(board, footprint, {v[6], v[7], v[8]}), tint(m.colours[t], id), id, opacity);
            if (smooth) {
                Triangle& added = scene.triangles.back();
                const float* n = &m.normals[t * 9];
                added.na = direction(n), added.nb = direction(n + 3), added.nc = direction(n + 6);
            }
        }
    }

    // The other boards in the same enclosure.
    for (std::size_t i = 0; i < board.footprints.size(); ++i) {
        const Footprint& box = board.footprints[i];
        for (const EnclosureNeighbour& other : box.neighbours) {
            const auto place = std::find_if(box.places.begin(), box.places.end(), [&](const EnclosurePlace& p) { return p.name == other.place; });
            if (!other.mesh || place == box.places.end() || box.doNotPlace) continue;
            build.surface = Surface::Neighbour;
            const Mesh3& m = *other.mesh;
            const Vec3 origin = neighbourPoint(board, box, *place, {0, 0, 0});
            const auto at = [&](const float* v) { return neighbourPoint(board, box, *place, {v[0], v[1], v[2]}); };
            for (std::size_t t = 0; t < m.triangles(); ++t) {
                const float* v = &m.vertices[t * 9];
                build.triangle(at(v), at(v + 3), at(v + 6), m.colours[t], 0);
                if (m.normals.size() == m.vertices.size()) {
                    const float* n = &m.normals[t * 9];
                    Triangle& added = scene.triangles.back();
                    added.na = sub(at(n), origin), added.nb = sub(at(n + 3), origin), added.nc = sub(at(n + 6), origin);
                }
            }
        }
    }

    // Mechanical parts.
    if (options.parts) {
        for (std::size_t i = 0; i < board.parts.size(); ++i) {
            const MechPart& part = board.parts[i];
            const std::uint32_t id = pickId(Pick::Part, static_cast<int>(i));
            const std::uint32_t colour = tint(colourOf(part.colour), id);
            build.surface = part.kind == MechPart::Kind::Box && part.wall > 0 ? Surface::Enclosure : Surface::Mechanical;
            const float opacity = static_cast<float>(std::clamp(part.opacity, 0.1, 1.0));
            if (part.kind == MechPart::Kind::Mesh && part.mesh) {
                const std::vector<float>& m = *part.mesh;
                const bool coloured = part.meshColours && part.meshColours->size() >= m.size() / 9;
                for (std::size_t k = 0; k + 8 < m.size(); k += 9) {
                    build.triangle(partPoint(part, {m[k], m[k + 1], m[k + 2]}), partPoint(part, {m[k + 3], m[k + 4], m[k + 5]}),
                                   partPoint(part, {m[k + 6], m[k + 7], m[k + 8]}),
                                   coloured ? tint((*part.meshColours)[k / 9], id) : colour, id, opacity);
                }
            } else {
                for (const Box3& box : partBoxes(part)) {
                    build.box(box, colour, id, opacity, scaled(colour, 1.3));
                }
            }
        }
    }

    // What each surface is made of. The board's own surfaces by their colours; the components by theirs:
    // grey and pale ones are tin, nickel or silver, yellow-brown ones gold or brass, the rest plastic.
    for (std::size_t t = 0; t < scene.triangles.size(); ++t) {
        Triangle& triangle = scene.triangles[t];
        const std::uint32_t c = triangle.colour;
        if (t < firstModel || (triangle.surface == Surface::Neighbour && (c == kMask || c == kMaskCopper || c == kMaskPour || c == kLaminate))) {
            triangle.material = c == kMask || c == kMaskCopper || c == kMaskPour ? Material::Mask
                                : c == kTin                                       ? Material::Metal
                                                                                  : Material::Matte;
            continue;
        }
        const double r = ((c >> 16) & 0xff) / 255.0, g = ((c >> 8) & 0xff) / 255.0, b = (c & 0xff) / 255.0;
        const double high = std::max({r, g, b}), low = std::min({r, g, b});
        const double saturation = high > 0 ? (high - low) / high : 0;
        const bool pale = saturation < 0.14 && high > 0.55;
        const bool golden = r >= g && g > b && saturation > 0.25 && saturation < 0.75 && high > 0.45 && (r - g) < 0.35;
        triangle.material = pale || golden ? Material::Metal : Material::Plastic;
    }

    build.surface = Surface::Other;
    if (options.opacity != Opacity{}) setOpacity(scene, options.opacity);

    // Dimensions.
    if (options.dimensions) {
        for (std::size_t i = 0; i < board.dimensions.size(); ++i) {
            const DimensionDrawing d = dimensionDrawing(board, static_cast<int>(i));
            if (!d.valid) {
                continue;
            }
            const std::uint32_t id = pickId(Pick::Dimension, static_cast<int>(i));
            const std::uint32_t colour = tint(kDimension, id);
            scene.lines.push_back({d.from, d.to, colour, 1.6f, id});
            scene.lines.push_back({d.fromRef, d.from, colour, 1, id});
            scene.lines.push_back({d.toRef, d.to, colour, 1, id});
            if (options.labels) {
                scene.labels.push_back({mul(add(d.from, d.to), 0.5), d.text, colour, id});
            }
        }
    }

    bool any = false;
    const auto take = [&](Vec3 p) {
        if (!any) {
            scene.bounds = {p, p};
            any = true;
            return;
        }
        Bounds3& b = scene.bounds;
        b.min = {std::min(b.min.x, p.x), std::min(b.min.y, p.y), std::min(b.min.z, p.z)};
        b.max = {std::max(b.max.x, p.x), std::max(b.max.y, p.y), std::max(b.max.z, p.z)};
    };
    for (const Triangle& t : scene.triangles) {
        take(t.a), take(t.b), take(t.c);
    }
    for (const Line& line : scene.lines) {
        take(line.a), take(line.b);
    }
    return scene;
}

void setOpacity(Scene& scene, const Opacity& opacity) {
    for (Triangle& t : scene.triangles) {
        const double wanted = t.surface == Surface::Board       ? opacity.board
                              : t.surface == Surface::Body      ? opacity.bodies
                              : t.surface == Surface::Enclosure ? opacity.enclosure
                              : t.surface == Surface::Neighbour ? opacity.neighbours
                                                                : -1;
        t.opacity = wanted < 0 ? t.ownOpacity : static_cast<float>(std::min(wanted, 1.0));
    }
}

std::vector<PartName> partNamesInSight(const core::Board& board, const Camera& camera, const Opacity& opacity, const Section& section) {
    const Vec3 forward = basisOf(camera).forward;
    const Vec3 toEye = mul(forward, -1);
    struct Body {
        core::Box3 box;
        double cosine, sine;
        int footprint;
    };
    std::vector<Body> bodies;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        core::Box3 box;
        if (!core::bodyBox(board, board.footprints[f], box)) continue;
        // What is around the board or is not drawn hides no names and has none on it.
        if (core::isEnclosure(board.footprints[f]) || (opacity.bodies >= 0 && opacity.bodies < 0.02)) continue;
        const double turn = box.rotation * 3.14159265358979323846 / 180;
        bodies.push_back({box, std::cos(turn), std::sin(turn), static_cast<int>(f)});
    }
    // Whether the look from `from` to the eye goes through the body (a little smaller than it is: a name at the
    // very edge of a neighbour stays).
    const auto through = [&](const Body& body, Vec3 from) {
        const auto local = [&](Vec3 v) { return Vec3{v.x * body.cosine + v.y * body.sine, v.y * body.cosine - v.x * body.sine, v.z}; };
        const Vec3 start = local({from.x - body.box.centre.x, from.y - body.box.centre.y, from.z - body.box.centre.z}), way = local(toEye);
        double enter = 1e-6, leave = 1e300;
        for (const auto& [p, d, h] : {std::array<double, 3>{start.x, way.x, body.box.half.x}, std::array<double, 3>{start.y, way.y, body.box.half.y},
                                      std::array<double, 3>{start.z, way.z, body.box.half.z}}) {
            const double half = h * 0.95;
            if (std::abs(d) < 1e-9) {
                if (std::abs(p) > half) return false;
                continue;
            }
            const double one = (-half - p) / d, other = (half - p) / d;
            enter = std::max(enter, std::min(one, other));
            leave = std::min(leave, std::max(one, other));
        }
        return enter < leave;
    };
    std::vector<PartName> names;
    for (const Body& body : bodies) {
        const bool back = board.footprints[static_cast<std::size_t>(body.footprint)].side == core::Side::Back;
        if (!board.outline.empty() && (back ? toEye.z > 0 : toEye.z < 0)) continue;
        const Vec3 at{body.box.centre.x, body.box.centre.y, body.box.centre.z + (back ? -body.box.half.z : body.box.half.z)};
        if (section.on && !section.keeps(at)) continue;
        bool hidden = false;
        for (const Body& other : bodies) {
            if (other.footprint != body.footprint && through(other, at)) {
                hidden = true;
                break;
            }
        }
        if (!hidden) names.push_back({body.footprint, at});
    }
    return names;
}

Camera fitCamera(const Scene& scene, int width, int height, double yaw, double pitch) {
    Camera camera;
    camera.width = width, camera.height = height, camera.yaw = yaw, camera.pitch = pitch;
    const Bounds3& b = scene.bounds;
    camera.target = {(b.min.x + b.max.x) / 2, (b.min.y + b.max.y) / 2, (b.min.z + b.max.z) / 2};
    camera.scale = 1;
    double reachX = 1e-6, reachY = 1e-6;
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner = {i & 1 ? b.max.x : b.min.x, i & 2 ? b.max.y : b.min.y, i & 4 ? b.max.z : b.min.z};
        const Vec3 p = camera.project(corner);
        reachX = std::max(reachX, std::abs(p.x - width / 2.0));
        reachY = std::max(reachY, std::abs(p.y - height / 2.0));
    }
    camera.scale = std::max(0.01, std::min(width * 0.45 / reachX, height * 0.45 / reachY));
    return camera;
}

Frame render(const Scene& scene, const Camera& camera, std::uint32_t background, int samples, bool lit) {
    const int ss = std::clamp(samples, 1, 3);
    const int w = std::max(1, camera.width) * ss, h = std::max(1, camera.height) * ss;
    std::vector<unsigned char> colour(static_cast<std::size_t>(w) * h * 3);
    std::vector<float> depth(static_cast<std::size_t>(w) * h, std::numeric_limits<float>::infinity());
    std::vector<std::uint32_t> ids(static_cast<std::size_t>(w) * h, 0);
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
        colour[i * 3] = (background >> 16) & 0xff, colour[i * 3 + 1] = (background >> 8) & 0xff, colour[i * 3 + 2] = background & 0xff;
    }

    // A triangle in one colour, or with a colour at each corner blended across it (rgbB, rgbC; a smooth
    // surface lit corner by corner).
    const auto fill = [&](Vec3 a, Vec3 b, Vec3 c, std::uint32_t rgb, float opacity, std::uint32_t id, bool solid, bool onTop,
                          std::uint32_t rgbB = 0xffffffff, std::uint32_t rgbC = 0xffffffff) {
        const bool blend = rgbB != 0xffffffff;
        const double ra = (rgb >> 16) & 0xff, ga = (rgb >> 8) & 0xff, ba = rgb & 0xff;
        const double rb = blend ? (rgbB >> 16) & 0xff : ra, gb = blend ? (rgbB >> 8) & 0xff : ga, bb = blend ? rgbB & 0xff : ba;
        const double rc = blend ? (rgbC >> 16) & 0xff : ra, gc = blend ? (rgbC >> 8) & 0xff : ga, bc = blend ? rgbC & 0xff : ba;
        const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-9) {
            return;
        }
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))));
        const int x1 = std::min(w - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))));
        const int y1 = std::min(h - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))));
        const double inv = 1.0 / area;
        const unsigned char r0 = (rgb >> 16) & 0xff, g0 = (rgb >> 8) & 0xff, b0 = rgb & 0xff;
        // The three weights of a point change by a fixed step from point to point.
        const double step0 = -(c.y - b.y) * inv, step1 = -(a.y - c.y) * inv;
        const float zStep = static_cast<float>(step0 * a.z + step1 * b.z - (step0 + step1) * c.z);
        const float infinity = std::numeric_limits<float>::infinity();
        for (int y = y0; y <= y1; ++y) {
            const double py = y + 0.5, px = x0 + 0.5;
            double w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * inv;
            double w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * inv;
            float z = static_cast<float>(w0 * a.z + w1 * b.z + (1 - w0 - w1) * c.z);
            std::size_t at = static_cast<std::size_t>(y) * w + x0;
            bool entered = false;
            for (int x = x0; x <= x1; ++x, w0 += step0, w1 += step1, z += zStep, ++at) {
                if (w0 < 0 || w1 < 0 || w0 + w1 > 1) {
                    if (entered) {
                        break;  // a triangle is crossed once per line
                    }
                    continue;
                }
                entered = true;
                if (!onTop && z >= depth[at]) {
                    continue;
                }
                unsigned char* out = &colour[at * 3];
                unsigned char r = r0, g = g0, bl = b0;
                if (blend) {
                    const double w2 = 1 - w0 - w1;
                    r = static_cast<unsigned char>(std::clamp(w0 * ra + w1 * rb + w2 * rc, 0.0, 255.0));
                    g = static_cast<unsigned char>(std::clamp(w0 * ga + w1 * gb + w2 * gc, 0.0, 255.0));
                    bl = static_cast<unsigned char>(std::clamp(w0 * ba + w1 * bb + w2 * bc, 0.0, 255.0));
                }
                if (solid) {
                    out[0] = r, out[1] = g, out[2] = bl;
                    depth[at] = onTop ? -infinity : z;
                    ids[at] = id;
                } else {
                    out[0] = static_cast<unsigned char>(out[0] + (r - out[0]) * opacity);
                    out[1] = static_cast<unsigned char>(out[1] + (g - out[1]) * opacity);
                    out[2] = static_cast<unsigned char>(out[2] + (bl - out[2]) * opacity);
                    if (ids[at] == 0) {
                        ids[at] = id;
                    }
                }
            }
        }
    };
    const auto screen = [&](Vec3 p) {
        Vec3 s = camera.project(p);
        s.x *= ss, s.y *= ss;
        return s;
    };
    const Vec3 light = {0.33, -0.44, 0.83};
    const auto litBy = [&](Vec3 n, std::uint32_t rgb) {
        const double length = std::sqrt(dot(n, n));
        const double lit = length > 0 ? std::abs(dot(n, light)) / length : 1;
        return scaled(rgb, 0.55 + 0.5 * lit);
    };
    const auto shade = [&](const Triangle& t) { return litBy(cross(sub(t.b, t.a), sub(t.c, t.a)), t.colour); };
    const auto smooth = [](const Triangle& t) { return dot(t.na, t.na) > 0 && dot(t.nb, t.nb) > 0 && dot(t.nc, t.nc) > 0; };
    // fill() weighs the corners a, b, c with w0, w1 and the rest: the colours go in that order.
    const auto draw = [&](const Triangle& t, float opacity, bool solid) {
        if (smooth(t)) {
            fill(screen(t.a), screen(t.b), screen(t.c), litBy(t.na, t.colour), opacity, t.id, solid, false,
                 litBy(t.nb, t.colour), litBy(t.nc, t.colour));
        } else {
            fill(screen(t.a), screen(t.b), screen(t.c), shade(t), opacity, t.id, solid, false);
        }
    };

    // Lit as the graphics card lights it (View3dGl.cpp, kFragment): a key light high above the board from the
    // left of the view, which casts the shadows, a weaker fill from the right, a sky above and the shine of each
    // material, in linear light; the shadows from a picture of the depths seen from the key light.
    const Basis view = basisOf(camera);
    const Bounds3& box = scene.bounds;
    const Vec3 centre = mul(add(box.min, box.max), 0.5);
    const auto unit = [](Vec3 v) {
        const double l = std::sqrt(dot(v, v));
        return l > 0 ? mul(v, 1 / l) : v;
    };
    Vec3 away{view.forward.x, view.forward.y, 0};
    if (dot(away, away) < 1e-9) away = view.up;
    away = unit(Vec3{away.x, away.y, 0});
    const Vec3 toLight = unit(Vec3{-0.60 * view.right.x + 0.35 * away.x, -0.60 * view.right.y + 0.35 * away.y, 0.62});
    const Vec3 lf = mul(toLight, -1);
    Vec3 lr = cross(lf, Vec3{0, 0, 1});
    if (dot(lr, lr) < 1e-6) lr = cross(lf, Vec3{0, 1, 0});
    lr = unit(lr);
    const Vec3 lu = unit(cross(lr, lf));
    double reachR = 1e-3, reachU = 1e-3, reachF = 1e-3;
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner = sub(Vec3{i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y, i & 4 ? box.max.z : box.min.z}, centre);
        reachR = std::max(reachR, std::abs(dot(corner, lr)));
        reachU = std::max(reachU, std::abs(dot(corner, lu)));
        reachF = std::max(reachF, std::abs(dot(corner, lf)));
    }
    constexpr int kShadow = 1024;
    // A point in the picture of the key light: across, down in pixels, and its depth 0 ... 1.
    const auto lightOf = [&](Vec3 p) {
        const Vec3 d = sub(p, centre);
        return Vec3{(dot(d, lr) / reachR * 0.5 + 0.5) * kShadow, (dot(d, lu) / reachU * 0.5 + 0.5) * kShadow,
                    dot(d, lf) / (reachF * 1.02) * 0.5 + 0.5};
    };
    std::vector<float> shadow;
    if (lit) {
        shadow.assign(static_cast<std::size_t>(kShadow) * kShadow, std::numeric_limits<float>::infinity());
        for (const Triangle& t : scene.triangles) {
            if (t.opacity < 0.999f) continue;   // what is seen through casts no shadow
            const Vec3 a = lightOf(t.a), b = lightOf(t.b), c = lightOf(t.c);
            const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            if (std::abs(area) < 1e-12) continue;
            const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))));
            const int x1 = std::min(kShadow - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))));
            const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))));
            const int y1 = std::min(kShadow - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))));
            const double inv = 1 / area, step0 = -(c.y - b.y) * inv, step1 = -(a.y - c.y) * inv;
            for (int y = y0; y <= y1; ++y) {
                const double px = x0 + 0.5, py = y + 0.5;
                double w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * inv;
                double w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * inv;
                float* row = &shadow[static_cast<std::size_t>(y) * kShadow];
                for (int x = x0; x <= x1; ++x, w0 += step0, w1 += step1) {
                    if (w0 < 0 || w1 < 0 || w0 + w1 > 1) continue;
                    row[x] = std::min(row[x], static_cast<float>(w0 * a.z + w1 * b.z + (1 - w0 - w1) * c.z));
                }
            }
        }
    }
    const auto sunAt = [&](Vec3 l) {
        // Soft edges: nine looks around the point.
        if (l.x < 0 || l.y < 0 || l.x >= kShadow || l.y >= kShadow) return 1.0;
        int seen = 0;
        for (int i = -1; i <= 1; ++i) {
            for (int j = -1; j <= 1; ++j) {
                const int x = std::clamp(static_cast<int>(l.x + i * 1.5), 0, kShadow - 1), y = std::clamp(static_cast<int>(l.y + j * 1.5), 0, kShadow - 1);
                seen += l.z - 0.0015 <= shadow[static_cast<std::size_t>(y) * kShadow + x] ? 1 : 0;
            }
        }
        return 0.25 + 0.75 * seen / 9.0;
    };
    const auto toView = [&](Vec3 n) { return Vec3{dot(n, view.right), dot(n, view.up), -dot(n, view.forward)}; };
    const Vec3 key = unit(toView(toLight)), fillLight = unit(Vec3{0.62, -0.25, 0.74});
    const Vec3 keyHalf = unit(add(key, Vec3{0, 0, 1})), fillHalf = unit(add(fillLight, Vec3{0, 0, 1}));
    std::array<unsigned char, 4096> gamma{};
    for (std::size_t i = 0; i < gamma.size(); ++i) gamma[i] = static_cast<unsigned char>(std::lround(std::pow(i / 4095.0, 1 / 2.2) * 255));
    std::array<double, 256> linear{};
    for (std::size_t i = 0; i < linear.size(); ++i) linear[i] = std::pow(i / 255.0, 2.2);
    // One point: its colour from its normal (seen from the camera), its material and the key light it gets.
    const auto shadePoint = [&](Vec3 n, double r, double g, double b, Material m, double sun, unsigned char* out, float opacity) {
        n = unit(n);
        if (n.z < 0) n = mul(n, -1);
        double ks = 0.04, shine = 10;
        if (m == Material::Mask) ks = 0.35, shine = 90;
        else if (m == Material::Metal) ks = 1.0, shine = 42;
        else if (m == Material::Plastic) ks = 0.30, shine = 40;
        const bool metal = m == Material::Metal;
        const double sky = 0.5 + 0.5 * n.y;
        const double diffuse = 0.80 * std::max(dot(n, key), 0.0) * sun + 0.22 * std::max(dot(n, fillLight), 0.0);
        const double ambient = 0.10 + (0.22 - 0.10) * sky;
        const double hk = std::max(dot(n, keyHalf), 0.0), hf = std::max(dot(n, fillHalf), 0.0);
        const double spec = (hk > 0.5 ? std::pow(hk, shine) * sun : 0.0) + (hf > 0.5 ? 0.30 * std::pow(hf, shine) : 0.0);
        const double light = ambient + diffuse * (metal ? 0.75 : 1.0);
        const double base[3] = {r, g, b};
        for (int k = 0; k < 3; ++k) {
            const double shineColour = metal ? base[k] + (1 - base[k]) * 0.35 : 1.0;
            double v = base[k] * light + ks * spec * shineColour;
            if (metal) v += base[k] * 0.28 * sky;
            if (m == Material::Mask) v += 0.05 * (1 - n.z) * (1 - n.z) * (1 - n.z) * (1 - n.z);
            const unsigned char c = gamma[static_cast<std::size_t>(std::clamp(v, 0.0, 1.0) * 4095)];
            out[k] = opacity >= 1 ? c : static_cast<unsigned char>(out[k] + (c - out[k]) * opacity);
        }
    };
    struct Seen {
        std::array<float, 3> normal{}, light{};
        std::uint32_t colour = 0;
        Material material = Material::Matte;
        bool set = false;
    };
    std::vector<Seen> gbuffer(lit ? static_cast<std::size_t>(w) * h : 0);
    const auto drawLit = [&](const Triangle& t, float opacity, bool solid) {
        const Vec3 a = screen(t.a), b = screen(t.b), c = screen(t.c);
        const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-9) return;
        const Vec3 face = cross(sub(t.b, t.a), sub(t.c, t.a));
        const bool round = smooth(t);
        const Vec3 na = toView(round ? t.na : face), nb = toView(round ? t.nb : face), nc = toView(round ? t.nc : face);
        const Vec3 la = lightOf(t.a), lb = lightOf(t.b), lc = lightOf(t.c);
        const double r = linear[(t.colour >> 16) & 0xff], g = linear[(t.colour >> 8) & 0xff], bl = linear[t.colour & 0xff];
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))));
        const int x1 = std::min(w - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))));
        const int y1 = std::min(h - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))));
        const double inv = 1.0 / area;
        const double step0 = -(c.y - b.y) * inv, step1 = -(a.y - c.y) * inv;
        for (int y = y0; y <= y1; ++y) {
            bool entered = false;
            const double px0 = x0 + 0.5, py = y + 0.5;
            double w0 = ((b.x - px0) * (c.y - py) - (b.y - py) * (c.x - px0)) * inv - step0;
            double w1 = ((c.x - px0) * (a.y - py) - (c.y - py) * (a.x - px0)) * inv - step1;
            for (int x = x0; x <= x1; ++x) {
                w0 += step0, w1 += step1;
                const double w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) {
                    if (entered) break;
                    continue;
                }
                entered = true;
                const std::size_t at = static_cast<std::size_t>(y) * w + x;
                const float z = static_cast<float>(w0 * a.z + w1 * b.z + w2 * c.z);
                if (z >= depth[at]) continue;
                const Vec3 n = add(add(mul(na, w0), mul(nb, w1)), mul(nc, w2));
                const Vec3 l = add(add(mul(la, w0), mul(lb, w1)), mul(lc, w2));
                if (solid) {
                    // Kept and lit once the nearest surface of the point is known.
                    depth[at] = z;
                    ids[at] = t.id;
                    Seen& seen = gbuffer[at];
                    seen.normal = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)};
                    seen.light = {static_cast<float>(l.x), static_cast<float>(l.y), static_cast<float>(l.z)};
                    seen.colour = t.colour;
                    seen.material = t.material;
                    seen.set = true;
                } else {
                    shadePoint(n, r, g, bl, t.material, sunAt(l), &colour[at * 3], opacity);
                    if (ids[at] == 0) ids[at] = t.id;
                }
            }
        }
    };

    std::vector<const Triangle*> glass;
    for (const Triangle& t : scene.triangles) {
        if (t.opacity < 0.999f) {
            if (t.opacity >= 0.01f) glass.push_back(&t);
            continue;
        }
        if (lit) {
            drawLit(t, 1, true);
        } else {
            draw(t, 1, true);
        }
    }
    for (std::size_t at = 0; at < gbuffer.size(); ++at) {
        const Seen& seen = gbuffer[at];
        if (!seen.set) continue;
        const std::uint32_t c = seen.colour;
        shadePoint(Vec3{seen.normal[0], seen.normal[1], seen.normal[2]}, linear[(c >> 16) & 0xff], linear[(c >> 8) & 0xff], linear[c & 0xff],
                   seen.material, sunAt(Vec3{seen.light[0], seen.light[1], seen.light[2]}), &colour[at * 3], 1.0f);
    }
    const auto drawLine = [&](const Line& line) {
        Vec3 a = screen(line.a), b = screen(line.b);
        const bool onTop = pickKind(line.id) == Pick::Dimension;
        const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
        if (length < 1e-6) {
            return;
        }
        const double half = std::max(0.5, line.width * ss / 2.0);
        const double nx = -dy / length * half, ny = dx / length * half;
        a.z -= 0.05, b.z -= 0.05;
        const Vec3 p0 = {a.x + nx, a.y + ny, a.z}, p1 = {a.x - nx, a.y - ny, a.z};
        const Vec3 p2 = {b.x - nx, b.y - ny, b.z}, p3 = {b.x + nx, b.y + ny, b.z};
        fill(p0, p1, p2, line.colour, 1, line.id, true, onTop);
        fill(p0, p2, p3, line.colour, 1, line.id, true, onTop);
    };
    for (const Line& line : scene.lines) {
        if (pickKind(line.id) != Pick::Dimension) {
            drawLine(line);
        }
    }
    // See-through parts go last, the farthest first.
    const auto far = [&](const Triangle* t) { return dot(add(add(t->a, t->b), t->c), view.forward); };
    std::sort(glass.begin(), glass.end(), [&](const Triangle* a, const Triangle* b) { return far(a) > far(b); });
    for (const Triangle* t : glass) {
        if (lit) {
            drawLit(*t, t->opacity, false);
        } else {
            draw(*t, t->opacity, false);
        }
    }
    for (const Line& line : scene.lines) {
        if (pickKind(line.id) == Pick::Dimension) {
            drawLine(line);
        }
    }

    Frame frame;
    frame.width = std::max(1, camera.width), frame.height = std::max(1, camera.height);
    frame.rgb.resize(static_cast<std::size_t>(frame.width) * frame.height * 3);
    frame.ids.resize(static_cast<std::size_t>(frame.width) * frame.height);
    frame.depth.resize(static_cast<std::size_t>(frame.width) * frame.height);
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            int sum[3] = {0, 0, 0};
            std::uint32_t id = 0;
            for (int sy = 0; sy < ss; ++sy) {
                for (int sx = 0; sx < ss; ++sx) {
                    const std::size_t at = static_cast<std::size_t>(y * ss + sy) * w + (x * ss + sx);
                    sum[0] += colour[at * 3], sum[1] += colour[at * 3 + 1], sum[2] += colour[at * 3 + 2];
                    // A thin dimension line wins, so it can be clicked.
                    if (id == 0 || pickKind(ids[at]) == Pick::Dimension) {
                        id = ids[at];
                    }
                }
            }
            const std::size_t at = static_cast<std::size_t>(y) * frame.width + x;
            for (int k = 0; k < 3; ++k) {
                frame.rgb[at * 3 + k] = static_cast<unsigned char>(sum[k] / (ss * ss));
            }
            frame.ids[at] = id;
            frame.depth[at] = depth[static_cast<std::size_t>(y * ss) * w + (x * ss)];
        }
    }

    // Values of the dimensions, in plain seven-segment digits on a dark plate.
    const auto dot = [&](int x, int y, std::uint32_t rgb, std::uint32_t id) {
        if (x < 0 || y < 0 || x >= frame.width || y >= frame.height) {
            return;
        }
        const std::size_t at = static_cast<std::size_t>(y) * frame.width + x;
        frame.rgb[at * 3] = (rgb >> 16) & 0xff, frame.rgb[at * 3 + 1] = (rgb >> 8) & 0xff, frame.rgb[at * 3 + 2] = rgb & 0xff;
        frame.ids[at] = id;
    };
    const auto bar = [&](int x0, int y0, int x1, int y1, std::uint32_t rgb, std::uint32_t id) {
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                dot(x, y, rgb, id);
            }
        }
    };
    // Segments: top, top right, bottom right, bottom, bottom left, top left, middle.
    static const unsigned char kDigits[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    for (const Label& label : scene.labels) {
        const Vec3 p = camera.project(label.at);
        const int advance = 9, tall = 12;
        const int wide = static_cast<int>(label.text.size()) * advance;
        int x = static_cast<int>(p.x) - wide / 2;
        const int y = static_cast<int>(p.y) - tall / 2;
        bar(x - 4, y - 4, x + wide + 2, y + tall + 4, 0x12161d, label.id);
        for (char c : label.text) {
            if (c >= '0' && c <= '9') {
                const unsigned char on = kDigits[c - '0'];
                if (on & 0x01) bar(x, y, x + 6, y + 1, label.colour, label.id);
                if (on & 0x02) bar(x + 5, y, x + 6, y + 6, label.colour, label.id);
                if (on & 0x04) bar(x + 5, y + 6, x + 6, y + tall, label.colour, label.id);
                if (on & 0x08) bar(x, y + tall - 1, x + 6, y + tall, label.colour, label.id);
                if (on & 0x10) bar(x, y + 6, x + 1, y + tall, label.colour, label.id);
                if (on & 0x20) bar(x, y, x + 1, y + 6, label.colour, label.id);
                if (on & 0x40) bar(x, y + 5, x + 6, y + 6, label.colour, label.id);
            } else if (c == '.') {
                bar(x + 2, y + tall - 1, x + 3, y + tall, label.colour, label.id);
            } else if (c == '-') {
                bar(x, y + 5, x + 6, y + 6, label.colour, label.id);
            }
            x += advance;
        }
    }
    return frame;
}

std::string encodePng(const Frame& frame) {
    // Each line is stored as its difference from the line above: flat areas become zeros.
    std::string raw;
    raw.reserve(static_cast<std::size_t>(frame.height) * (frame.width * 3 + 1));
    const std::size_t stride = static_cast<std::size_t>(frame.width) * 3;
    for (int y = 0; y < frame.height; ++y) {
        raw += static_cast<char>(y == 0 ? 0 : 2);
        for (std::size_t i = 0; i < stride; ++i) {
            const unsigned char here = frame.rgb[y * stride + i];
            const unsigned char above = y == 0 ? 0 : frame.rgb[(y - 1) * stride + i];
            raw += static_cast<char>(here - above);
        }
    }
    std::string header = be32(static_cast<std::uint32_t>(frame.width)) + be32(static_cast<std::uint32_t>(frame.height));
    header += std::string("\x08\x02\x00\x00\x00", 5);
    return std::string("\x89PNG\r\n\x1a\n", 8) + chunk("IHDR", header) + chunk("IDAT", deflate(raw)) + chunk("IEND", "");
}

}  // namespace ctrlboard::io
