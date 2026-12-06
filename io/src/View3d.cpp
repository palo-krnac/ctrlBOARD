#include "ctrlboard/io/View3d.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "ctrlboard/core/Copper.h"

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
constexpr std::uint32_t kTin = 0xc9cdd2;         // pads, leads, shields
constexpr std::uint32_t kGold = 0xd6ad3c;        // pins of connectors
constexpr std::uint32_t kSilk = 0xf2f4f1;        // white print
constexpr std::uint32_t kPlastic = 0x1b1c1f;     // chips, headers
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
Basis basisOf(const Camera& camera) {
    const double yaw = camera.yaw * kPi / 180.0;
    const double pitch = std::clamp(camera.pitch, 5.0, 90.0) * kPi / 180.0;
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

    void triangle(Vec3 a, Vec3 b, Vec3 c, std::uint32_t colour, std::uint32_t id, float opacity = 1) {
        scene.triangles.push_back({a, b, c, colour, opacity, id});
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
    void disc(Vec2 centre, double r, double z, std::uint32_t colour, std::uint32_t id, int sides = 14) {
        std::vector<Vec2> points;
        for (int i = 0; i < sides; ++i) {
            const double a = 2 * kPi * i / sides;
            points.push_back({centre.x + r * std::cos(a), centre.y + r * std::sin(a)});
        }
        fan(points, z, colour, id);
    }
    // A piece of copper (Shape, in nm) at height z.
    void copper(const Shape& shape, double z, std::uint32_t colour, std::uint32_t id, bool roundEnds) {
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

std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

// Size of a pad along the axes of its footprint, in mm.
void padSize(const Pad& pad, double& w, double& h) {
    const double a = pad.rotation * kPi / 180.0;
    const double c = std::abs(std::cos(a)), s = std::abs(std::sin(a));
    w = c * toMm(pad.width) + s * toMm(pad.height);
    h = s * toMm(pad.width) + c * toMm(pad.height);
}

// A component the way it looks in real life: a chip resistor is black with
// tinned ends, a ceramic capacitor tan, a chip black with leads, a header
// black with gold pins. Worked out from the reference, the name of the
// footprint and the shape of its pads; real models come later.
void component(Builder& build, const Board& board, const Footprint& footprint, std::uint32_t id, bool selected) {
    const double height = toMm(bodyHeight(footprint));
    if (height <= 0) {
        return;
    }
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    bool through = false;
    int copper = 0;
    for (const Pad& pad : footprint.pads) {
        if (pad.type == PadType::Mechanical) {
            continue;
        }
        double w, h;
        padSize(pad, w, h);
        const double x = toMm(pad.offset.x), y = toMm(pad.offset.y);
        minX = std::min(minX, x - w / 2), maxX = std::max(maxX, x + w / 2);
        minY = std::min(minY, y - h / 2), maxY = std::max(maxY, y + h / 2);
        through = through || pad.type == PadType::ThroughHole;
        ++copper;
    }
    if (copper == 0) {
        return;
    }
    const double top = toMm(board.thickness);
    const bool front = footprint.side == Side::Front;
    // A block given in the frame of the footprint, heights above its side of the board.
    const auto block = [&](double x0, double y0, double x1, double y1, double z0, double z1, std::uint32_t colour,
                           std::uint32_t edge = 0) {
        if (x1 - x0 <= 0 || y1 - y0 <= 0 || z1 - z0 <= 0) {
            return;
        }
        Pad middle;
        middle.offset = {fromMm((x0 + x1) / 2), fromMm((y0 + y1) / 2)};
        const Point centre = padPosition(footprint, middle);
        const double zc = front ? top + (z0 + z1) / 2 : -(z0 + z1) / 2;
        build.box({{toMm(centre.x), toMm(centre.y), zc}, {(x1 - x0) / 2, (y1 - y0) / 2, (z1 - z0) / 2}, footprint.rotation},
                  selected ? kAccent : colour, id, 1, edge);
    };

    std::string prefix;
    for (char c : footprint.reference) {
        if (!std::isalpha(static_cast<unsigned char>(c))) break;
        prefix += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    const std::string name = upper(footprint.name), value = upper(footprint.value);
    const auto has = [](const std::string& text, const char* word) { return text.find(word) != std::string::npos; };

    // White print around the part, as on a real board.
    {
        const double g = 0.2, z = 0.035, t = 0.12;
        const std::uint32_t silk = kSilk;
        const auto print = [&](double x0, double y0, double x1, double y1) {
            Pad middle;
            middle.offset = {fromMm((x0 + x1) / 2), fromMm((y0 + y1) / 2)};
            const Point centre = padPosition(footprint, middle);
            build.box({{toMm(centre.x), toMm(centre.y), front ? top + z : -z}, {(x1 - x0) / 2, (y1 - y0) / 2, 0.004}, footprint.rotation},
                      silk, id, 1, 0);
        };
        print(minX - g - t, maxY + g, maxX + g + t, maxY + g + t);
        print(minX - g - t, minY - g - t, maxX + g + t, minY - g);
        if (copper > 2 || through) {
            print(minX - g - t, minY - g, minX - g, maxY + g);
            print(maxX + g, minY - g, maxX + g + t, maxY + g);
        }
    }

    if (through) {
        // Pin header or another part with legs: a plastic base, a post on each pad.
        const bool header = has(name, "HEADER") || prefix == "J" || prefix == "P";
        const double base = header ? 2.5 : height;
        block(minX, minY, maxX, maxY, 0, base, header ? kPlastic : 0x26486b, header ? 0x4a4c52 : 0x4f7399);
        for (const Pad& pad : footprint.pads) {
            if (pad.type != PadType::ThroughHole) {
                continue;
            }
            const double x = toMm(pad.offset.x), y = toMm(pad.offset.y);
            const double post = std::clamp(toMm(pad.drill) * 0.32, 0.2, 0.4);
            if (header) {
                block(x - post, y - post, x + post, y + post, base, height, kGold);
            }
            // The leg comes out on the other side.
            block(x - post, y - post, x + post, y + post, -top - 1.4, -top, header ? kGold : kTin);
        }
        return;
    }

    if (copper == 2) {
        // A chip part: two tinned ends and the body between them.
        const Pad* ends[2] = {nullptr, nullptr};
        for (const Pad& pad : footprint.pads) {
            if (pad.type != PadType::Mechanical) {
                (ends[0] ? ends[1] : ends[0]) = &pad;
            }
        }
        const bool alongX = std::abs(ends[0]->offset.x - ends[1]->offset.x) >= std::abs(ends[0]->offset.y - ends[1]->offset.y);
        const bool led = prefix == "LED" || has(name, "LED") || has(value, "LED");
        std::uint32_t body = 0x232326;                                   // resistor: black
        if (prefix == "C") body = (maxX - minX) > 3.4 || (maxY - minY) > 3.4 ? 0xd9a23c : 0xb89a6c;  // tantalum yellow, ceramic tan
        else if (prefix == "L" || prefix == "FB") body = 0x4b4d52;
        else if (led) {
            body = has(value, "RED") || has(name, "RED") ? 0xff5a4f
                   : has(value, "GREEN") || has(name, "GREEN") ? 0x54e07a
                   : has(value, "BLUE") || has(name, "BLUE") ? 0x4f8dff
                   : has(value, "YELLOW") || has(name, "YELLOW") ? 0xffd84a
                                                                 : 0xf4f1df;
        } else if (prefix == "D") body = 0x1b1c1f;
        else if (prefix == "F") body = 0x3d7a55;
        else if (prefix == "Y" || prefix == "X") body = kTin;
        // The ends take a fifth of the length each; the body is a bit narrower than the pads.
        const double inset = 0.08;
        if (alongX) {
            const double cap = (maxX - minX) * 0.2, y0 = minY + inset, y1 = maxY - inset;
            block(minX, y0, minX + cap, y1, 0, height, kTin);
            block(maxX - cap, y0, maxX, y1, 0, height, kTin);
            block(minX + cap, y0, maxX - cap, y1, 0, height, body, scaled(body, 1.35));
            if (prefix == "D" && !led) {
                block(minX + cap, y0, minX + cap + (maxX - minX) * 0.1, y1, height, height + 0.01, kSilk);  // cathode mark
            }
        } else {
            const double cap = (maxY - minY) * 0.2, x0 = minX + inset, x1 = maxX - inset;
            block(x0, minY, x1, minY + cap, 0, height, kTin);
            block(x0, maxY - cap, x1, maxY, 0, height, kTin);
            block(x0, minY + cap, x1, maxY - cap, 0, height, body, scaled(body, 1.35));
        }
        return;
    }

    // A chip or a module. Pads that point outwards carry leads; the body sits between them.
    double bx0 = minX, by0 = minY, bx1 = maxX, by1 = maxY;
    const bool module = has(name, "ESP32") || has(name, "ESP8266") || has(name, "WROOM") || has(name, "MODULE");
    const bool connector = prefix == "J" || prefix == "P" || has(name, "USB");
    const double lead = std::min(height * 0.45, 0.6);
    if (!module && !connector) {
        for (const Pad& pad : footprint.pads) {
            if (pad.type != PadType::Smd) {
                continue;
            }
            double w, h;
            padSize(pad, w, h);
            const double x = toMm(pad.offset.x), y = toMm(pad.offset.y);
            // A pad on the outer row, longer across the edge than along it.
            const bool left = x - w / 2 <= minX + 1e-6 && w > h, right = x + w / 2 >= maxX - 1e-6 && w > h;
            const bool low = y - h / 2 <= minY + 1e-6 && h > w, high = y + h / 2 >= maxY - 1e-6 && h > w;
            if (left) bx0 = std::max(bx0, minX + w * 0.75);
            if (right) bx1 = std::min(bx1, maxX - w * 0.75);
            if (low) by0 = std::max(by0, minY + h * 0.75);
            if (high) by1 = std::min(by1, maxY - h * 0.75);
            if (left || right || low || high) {
                block(x - w / 2, y - h / 2, x + w / 2, y + h / 2, 0, lead, kTin);
            }
        }
    }
    if (bx1 - bx0 < 0.3 || by1 - by0 < 0.3) {
        bx0 = minX, by0 = minY, bx1 = maxX, by1 = maxY;
    }
    if (module) {
        // A radio module: its own small board with a metal shield on it.
        block(bx0, by0, bx1, by1, 0, 0.8, 0x1d2f2a, 0x35524a);
        block(bx0 + 0.6, by0 + 0.6, bx1 - 0.6, by1 - (by1 - by0) * 0.28, 0.8, height, kTin, 0xe6e9ec);
    } else if (connector || prefix == "SW" || prefix == "Y" || prefix == "X") {
        block(bx0, by0, bx1, by1, 0, height, kTin, 0xe6e9ec);
    } else {
        block(bx0, by0, bx1, by1, 0, height, kPlastic, 0x4a4c52);
        // The mark of pin 1.
        const Pad& first = footprint.pads.front();
        const double x = std::clamp(toMm(first.offset.x), bx0 + 0.45, bx1 - 0.45), y = std::clamp(toMm(first.offset.y), by0 + 0.45, by1 - 0.45);
        Pad mark;
        mark.offset = {fromMm(x), fromMm(y)};
        const Point at = padPosition(footprint, mark);
        build.disc({toMm(at.x), toMm(at.y)}, std::min(0.25, (bx1 - bx0) * 0.08), front ? top + height + 0.01 : -height - 0.01,
                   selected ? kAccent : 0x8c9096, id, 10);
    }
}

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
    while (index.size() > 3 && guard-- > 0) {
        bool cut = false;
        for (std::size_t i = 0; i < index.size(); ++i) {
            const int a = index[(i + index.size() - 1) % index.size()], b = index[i], c = index[(i + 1) % index.size()];
            if (turn(a, b, c) <= 0) {
                continue;
            }
            bool empty = true;
            for (int other : index) {
                if (other != a && other != b && other != c && turn(a, b, other) >= 0 && turn(b, c, other) >= 0 &&
                    turn(c, a, other) >= 0) {
                    empty = false;
                    break;
                }
            }
            if (empty) {
                out.insert(out.end(), {a, b, c});
                index.erase(index.begin() + static_cast<std::ptrdiff_t>(i));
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

Vec3 Camera::unproject(double x, double y, double z) const {
    const Basis b = basisOf(*this);
    const double across = (x - width / 2.0) / scale, along = (height / 2.0 - y) / scale;
    const Vec3 onScreen = add(target, add(mul(b.right, across), mul(b.up, along)));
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
    if (board.outline.size() >= 3) {
        std::vector<Vec2> outline;
        for (Point p : board.outline) {
            outline.push_back({toMm(p.x), toMm(p.y)});
        }
        const std::uint32_t id = pickId(Pick::Board, 0);
        const std::uint32_t colour = options.realistic ? kMask : colourOf(style.board);
        const std::vector<int> cut = triangulate(outline);
        for (std::size_t i = 0; i + 2 < cut.size(); i += 3) {
            const Vec2 a = outline[cut[i]], b = outline[cut[i + 1]], c = outline[cut[i + 2]];
            build.triangle({a.x, a.y, top}, {b.x, b.y, top}, {c.x, c.y, top}, colour, id);
            build.triangle({a.x, a.y, 0}, {b.x, b.y, 0}, {c.x, c.y, 0}, colour, id);
        }
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const Vec2 a = outline[i], b = outline[(i + 1) % outline.size()];
            build.quad({a.x, a.y, 0}, {b.x, b.y, 0}, {b.x, b.y, top}, {a.x, a.y, top}, options.realistic ? kLaminate : scaled(colour, 1.5), id);
        }
    }

    // Copper of the two outer layers, a hair above the board.
    const int bottomLayer = board.copperLayers - 1;
    const std::uint32_t pad = colourOf(style.throughPad);
    for (const CopperItem& item : collectCopper(board)) {
        std::uint32_t id = 0;
        if (item.kind == CopperItem::Kind::Pad) {
            id = pickId(Pick::Footprint, item.index);
        }
        for (int side = 0; side < 2; ++side) {
            const int layer = side == 0 ? 0 : bottomLayer;
            if ((side == 1 && bottomLayer == 0) || (item.layer >= 0 && item.layer != layer)) {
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
            build.copper(item.shape, side == 0 ? top + lift : -lift, colour, id, item.kind != CopperItem::Kind::Zone);
        }
    }
    const auto hole = [&](Vec2 centre, double r) {
        build.disc(centre, r, top + 0.03, kHole, 0);
        build.disc(centre, r, -0.03, kHole, 0);
    };
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& p : footprint.pads) {
            if (p.drill > 0) {
                const Point at = padPosition(footprint, p);
                hole({toMm(at.x), toMm(at.y)}, toMm(p.drill) / 2);
            }
        }
    }
    for (const Via& via : board.vias) {
        hole({toMm(via.position.x), toMm(via.position.y)}, toMm(via.drill) / 2);
    }

    // The components.
    for (std::size_t i = 0; i < board.footprints.size(); ++i) {
        const std::uint32_t id = pickId(Pick::Footprint, static_cast<int>(i));
        if (options.realistic) {
            component(build, board, board.footprints[i], id, id == options.selected);
            continue;
        }
        Box3 box;
        if (bodyBox(board, board.footprints[i], box)) {
            build.box(box, tint(0x39414d, id), id, 1, 0x77818f);
        }
    }

    // Mechanical parts.
    if (options.parts) {
        for (std::size_t i = 0; i < board.parts.size(); ++i) {
            const MechPart& part = board.parts[i];
            const std::uint32_t id = pickId(Pick::Part, static_cast<int>(i));
            const std::uint32_t colour = tint(colourOf(part.colour), id);
            const float opacity = static_cast<float>(std::clamp(part.opacity, 0.1, 1.0));
            if (part.kind == MechPart::Kind::Mesh && part.mesh) {
                const std::vector<float>& m = *part.mesh;
                for (std::size_t k = 0; k + 8 < m.size(); k += 9) {
                    build.triangle(partPoint(part, {m[k], m[k + 1], m[k + 2]}), partPoint(part, {m[k + 3], m[k + 4], m[k + 5]}),
                                   partPoint(part, {m[k + 6], m[k + 7], m[k + 8]}), colour, id, opacity);
                }
            } else {
                for (const Box3& box : partBoxes(part)) {
                    build.box(box, colour, id, opacity, scaled(colour, 1.3));
                }
            }
        }
    }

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

Frame render(const Scene& scene, const Camera& camera, std::uint32_t background, int samples) {
    const int ss = std::clamp(samples, 1, 3);
    const int w = std::max(1, camera.width) * ss, h = std::max(1, camera.height) * ss;
    std::vector<unsigned char> colour(static_cast<std::size_t>(w) * h * 3);
    std::vector<float> depth(static_cast<std::size_t>(w) * h, std::numeric_limits<float>::infinity());
    std::vector<std::uint32_t> ids(static_cast<std::size_t>(w) * h, 0);
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
        colour[i * 3] = (background >> 16) & 0xff, colour[i * 3 + 1] = (background >> 8) & 0xff, colour[i * 3 + 2] = background & 0xff;
    }

    const auto fill = [&](Vec3 a, Vec3 b, Vec3 c, std::uint32_t rgb, float opacity, std::uint32_t id, bool solid, bool onTop) {
        const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-9) {
            return;
        }
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))));
        const int x1 = std::min(w - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))));
        const int y1 = std::min(h - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))));
        const double inv = 1.0 / area;
        const unsigned char r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, bl = rgb & 0xff;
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
    const auto shade = [&](const Triangle& t) {
        const Vec3 n = cross(sub(t.b, t.a), sub(t.c, t.a));
        const double length = std::sqrt(dot(n, n));
        const double lit = length > 0 ? std::abs(dot(n, light)) / length : 1;
        return scaled(t.colour, 0.55 + 0.5 * lit);
    };

    std::vector<const Triangle*> glass;
    for (const Triangle& t : scene.triangles) {
        if (t.opacity < 0.999f) {
            glass.push_back(&t);
            continue;
        }
        fill(screen(t.a), screen(t.b), screen(t.c), shade(t), 1, t.id, true, false);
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
    const Basis basis = basisOf(camera);
    const auto far = [&](const Triangle* t) { return dot(add(add(t->a, t->b), t->c), basis.forward); };
    std::sort(glass.begin(), glass.end(), [&](const Triangle* a, const Triangle* b) { return far(a) > far(b); });
    for (const Triangle* t : glass) {
        fill(screen(t->a), screen(t->b), screen(t->c), shade(*t), t->opacity, t->id, false, false);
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
