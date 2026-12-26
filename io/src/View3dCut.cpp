#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <unordered_map>

#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/io/View3d.h"

// The 3D picture cut by a plane: what is on one side goes, and the faces of the cut are closed.

namespace ctrlboard::io {
namespace {

using namespace ctrlboard::core;

constexpr std::uint32_t kLaminate = 0xc8b47c;
constexpr std::uint32_t kTin = 0xc9cdd2;

// A piece of the line in which the plane meets a surface: along the plane (u, v).
struct Edge {
    double u0, v0, u1, v1;
    std::uint32_t colour;
};

double along(Vec3 p, int axis) { return axis == 0 ? p.x : axis == 1 ? p.y : p.z; }
Vec3 mixed(Vec3 a, Vec3 b, double k) { return {a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k}; }

struct Caps {
    int axis;
    double at;
    std::vector<Triangle>& out;

    Vec3 place(double u, double v) const {
        return axis == 0 ? Vec3{at, u, v} : axis == 1 ? Vec3{u, at, v} : Vec3{u, v, at};
    }

    // Fills what the edges go round (inside is where an odd number of them lies to the left), in slabs from
    // corner to corner. Slabs between the same two edges are drawn as one.
    void fill(const std::vector<Edge>& edges, std::uint32_t id, Surface surface, std::uint32_t only = 0) {
        std::vector<Edge> up;
        std::vector<double> levels;
        for (Edge e : edges) {
            if (std::abs(e.v1 - e.v0) < 1e-7) continue;
            if (e.v1 < e.v0) std::swap(e.u0, e.u1), std::swap(e.v0, e.v1);
            up.push_back(e);
            levels.push_back(e.v0), levels.push_back(e.v1);
        }
        std::sort(levels.begin(), levels.end());
        levels.erase(std::unique(levels.begin(), levels.end(), [](double a, double b) { return b - a < 1e-6; }), levels.end());
        std::sort(up.begin(), up.end(), [](const Edge& a, const Edge& b) { return a.v0 < b.v0; });
        const auto u = [](const Edge& e, double v) { return e.u0 + (e.u1 - e.u0) * std::clamp((v - e.v0) / (e.v1 - e.v0), 0.0, 1.0); };
        struct Open {
            std::size_t left, right;
            double from;
        };
        std::vector<Open> open, next;
        const auto close = [&](const Open& o, double to) {
            const Edge &l = up[o.left], &r = up[o.right];
            const Vec3 a = place(u(l, o.from), o.from), b = place(u(r, o.from), o.from), c = place(u(r, to), to), d = place(u(l, to), to);
            const std::uint32_t colour = only != 0 ? only : l.colour;
            for (const auto& t : {std::array<Vec3, 3>{a, b, c}, std::array<Vec3, 3>{a, c, d}}) {
                Triangle cap;
                cap.a = t[0], cap.b = t[1], cap.c = t[2];
                cap.colour = colour, cap.id = id, cap.surface = surface;
                out.push_back(cap);
            }
        };
        std::vector<std::size_t> active;
        std::vector<std::pair<double, std::size_t>> order;
        std::size_t coming = 0;
        for (std::size_t s = 0; s + 1 < levels.size(); ++s) {
            const double low = levels[s], middle = (levels[s] + levels[s + 1]) / 2;
            while (coming < up.size() && up[coming].v0 < middle) active.push_back(coming++);
            std::erase_if(active, [&](std::size_t i) { return up[i].v1 < middle; });
            order.clear();
            for (std::size_t i : active) order.push_back({u(up[i], middle), i});
            std::sort(order.begin(), order.end());
            next.clear();
            // An odd number: the surface is open here, there is no inside.
            if (order.size() % 2 == 0) {
                for (std::size_t k = 0; k + 1 < order.size(); k += 2) {
                    if (order[k + 1].first - order[k].first < 1e-7) continue;
                    const auto same = std::find_if(open.begin(), open.end(), [&](const Open& o) { return o.left == order[k].second && o.right == order[k + 1].second; });
                    if (same != open.end()) {
                        next.push_back(*same);
                        open.erase(same);
                    } else {
                        next.push_back({order[k].second, order[k + 1].second, low});
                    }
                }
            }
            for (const Open& o : open) close(o, low);
            open.swap(next);
        }
        for (const Open& o : open) close(o, levels.back());
    }
};

// A shade lighter: the face of a cut is told from the wall beside it, and black plastic is seen at all.
std::uint32_t cutColour(std::uint32_t c) {
    const auto channel = [&](int shift) {
        const double v = (c >> shift) & 0xff;
        return static_cast<std::uint32_t>(std::lround(v + (255 - v) * 0.28));
    };
    return (channel(16) << 16) | (channel(8) << 8) | channel(0);
}

}  // namespace

// Triangles that share corners bound one solid. A cut through two solids that reach into each other is
// filled for each by itself.
void Cutter::findSolids() {
    const std::vector<Triangle>& all = m_scene.triangles;
    m_solids.assign(all.size(), -1);
    std::vector<int> parent;
    const auto root = [&](int i) {
        while (parent[static_cast<std::size_t>(i)] != i) i = parent[static_cast<std::size_t>(i)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(i)])];
        return i;
    };
    std::unordered_map<std::uint64_t, int> corners;
    std::uint32_t part = 0;
    for (std::size_t t = 0; t < all.size(); ++t) {
        const Surface s = all[t].surface;
        if (s != Surface::Body && s != Surface::Enclosure && s != Surface::Mechanical && s != Surface::Neighbour) continue;
        if (const std::uint32_t mine = all[t].id ^ static_cast<std::uint32_t>(s) << 28; mine != part) corners.clear(), part = mine;   // the parts come one after another
        int mine = -1;
        for (const Vec3& p : {all[t].a, all[t].b, all[t].c}) {
            const auto cell = [](double v) { return static_cast<std::uint64_t>(std::llround(v * 2000) + (1 << 20)) & 0x1fffff; };
            const auto [found, fresh] = corners.try_emplace((cell(p.x) << 42) | (cell(p.y) << 21) | cell(p.z), static_cast<int>(parent.size()));
            if (fresh) parent.push_back(found->second);
            const int other = root(found->second);
            if (mine < 0) mine = other;
            else if (other != mine) parent[static_cast<std::size_t>(other)] = mine;
        }
        m_solids[t] = mine;
    }
    for (int& solid : m_solids) {
        if (solid >= 0) solid = root(solid);
    }
}

Scene Cutter::cut(const Section& section) {
    if (!section.on) return m_scene;
    if (m_solids.size() != m_scene.triangles.size()) findSolids();
    const int axis = std::clamp(section.axis, 0, 2);
    const bool above = (axis == 1) != section.flip;   // what lies above the plane stays
    const double at = section.at;
    const auto depth = [&](Vec3 p) { return above ? along(p, axis) - at : at - along(p, axis); };
    const auto flat = [&](Vec3 p) { return axis == 0 ? std::pair{p.y, p.z} : axis == 1 ? std::pair{p.x, p.z} : std::pair{p.x, p.y}; };

    Scene out;
    out.bounds = m_scene.bounds;
    out.labels = m_scene.labels;
    out.triangles.reserve(m_scene.triangles.size());
    std::map<int, std::pair<const Triangle*, std::vector<Edge>>> met;   // for each solid
    const auto keep = [&](const Triangle& t, std::size_t index) {
        const Vec3 p[3] = {t.a, t.b, t.c}, n[3] = {t.na, t.nb, t.nc};
        const double d[3] = {depth(p[0]), depth(p[1]), depth(p[2])};
        const bool in[3] = {d[0] >= 0, d[1] >= 0, d[2] >= 0};
        const int inside = in[0] + in[1] + in[2];
        if (inside == 3) {
            out.triangles.push_back(t);
            return;
        }
        if (inside == 0) return;
        // The corner that is alone on its side, and the two points where the plane meets its sides.
        const int alone = in[0] == in[1] ? 2 : in[0] == in[2] ? 1 : 0;
        const int b = (alone + 1) % 3, c = (alone + 2) % 3;
        const double kb = d[alone] / (d[alone] - d[b]), kc = d[alone] / (d[alone] - d[c]);
        const Vec3 pb = mixed(p[alone], p[b], kb), pc = mixed(p[alone], p[c], kc);
        const Vec3 nb = mixed(n[alone], n[b], kb), nc = mixed(n[alone], n[c], kc);
        const auto piece = [&](Vec3 a1, Vec3 b1, Vec3 c1, Vec3 n1, Vec3 n2, Vec3 n3) {
            Triangle cut = t;
            cut.a = a1, cut.b = b1, cut.c = c1, cut.na = n1, cut.nb = n2, cut.nc = n3;
            out.triangles.push_back(cut);
        };
        if (inside == 1) {
            piece(p[alone], pb, pc, n[alone], nb, nc);
        } else {
            piece(pb, p[b], p[c], nb, n[b], n[c]);
            piece(pb, p[c], pc, nb, n[c], nc);
        }
        if (index < m_solids.size() && m_solids[index] >= 0) {
            auto& [first, edges] = met[m_solids[index]];
            if (!first) first = &t;
            const auto [u0, v0] = flat(pb);
            const auto [u1, v1] = flat(pc);
            edges.push_back({u0, v0, u1, v1, cutColour(t.colour)});
        }
    };
    for (std::size_t i = 0; i < m_scene.triangles.size(); ++i) {
        if (m_scene.triangles[i].opacity >= 0.01f) keep(m_scene.triangles[i], i);
    }
    for (const Line& line : m_scene.lines) {
        if (pickKind(line.id) == Pick::Dimension) {
            out.lines.push_back(line);
            continue;
        }
        const double a = depth(line.a), b = depth(line.b);
        if (a < 0 && b < 0) continue;
        Line cut = line;
        if (a < 0) cut.a = mixed(line.a, line.b, a / (a - b));
        if (b < 0) cut.b = mixed(line.a, line.b, a / (a - b));
        out.lines.push_back(cut);
    }

    Caps caps{axis, at, out.triangles};
    for (const auto& [solid, found] : met) caps.fill(found.second, found.first->id, found.first->surface);

    // The board: its outline with the openings and the holes in it. Laminate, the walls of plated holes tin.
    const double top = toMm(m_board.thickness);
    const std::uint32_t id = pickId(Pick::Board, 0);
    if (m_board.outline.size() < 3 || (m_scene.triangles.empty() ? false : m_scene.triangles.front().opacity < 0.01f)) return out;
    struct Hole {
        std::vector<Vec2> ring;
        bool plated;
    };
    std::vector<Hole> holes;
    const auto drill = [&](Vec2 a, Vec2 b, double r, bool plated) {
        // Only the holes the plane goes through; the others stay as they are drawn.
        const double low = axis == 0 ? std::min(a.x, b.x) : std::min(a.y, b.y), high = axis == 0 ? std::max(a.x, b.x) : std::max(a.y, b.y);
        if (axis != 2 && (at < low - r || at > high + r)) return;
        Hole hole{{}, plated};
        const double turn = std::atan2(b.y - a.y, b.x - a.x);
        constexpr int kHalf = 16;
        for (int end = 0; end < 2; ++end) {
            const Vec2 c = end == 0 ? b : a;
            for (int i = 0; i <= kHalf; ++i) {
                const double w = turn + 3.14159265358979 * (end - 0.5 + static_cast<double>(i) / kHalf);
                hole.ring.push_back({c.x + r * std::cos(w), c.y + r * std::sin(w)});
            }
        }
        holes.push_back(std::move(hole));
    };
    for (const Footprint& footprint : m_board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.drill <= 0) continue;
            const PadHole h = padHole(footprint, pad);
            drill({toMm(h.a.x), toMm(h.a.y)}, {toMm(h.b.x), toMm(h.b.y)}, toMm(h.width) / 2, pad.type != PadType::Mechanical);
        }
    }
    for (const Via& via : m_board.vias) {
        if (!viaIsThrough(m_board, via)) continue;
        const Vec2 c{toMm(via.position.x), toMm(via.position.y)};
        drill(c, c, toMm(via.drill) / 2, true);
    }
    // The walls of the holes the plane goes through: seen in the half that stays.
    for (const Hole& hole : holes) {
        if (axis == 2 && (at <= 0 || at >= top)) break;
        for (std::size_t i = 0; i < hole.ring.size(); ++i) {
            const Vec2 a = hole.ring[i], b = hole.ring[(i + 1) % hole.ring.size()];
            if (std::hypot(a.x - b.x, a.y - b.y) < 1e-6) continue;
            Triangle wall;
            wall.colour = hole.plated ? kTin : kLaminate;
            wall.material = hole.plated ? Material::Metal : Material::Matte;
            wall.surface = Surface::Board, wall.id = id;
            wall.a = {a.x, a.y, 0}, wall.b = {b.x, b.y, 0}, wall.c = {b.x, b.y, top};
            keep(wall, m_solids.size());
            wall.b = {b.x, b.y, top}, wall.c = {a.x, a.y, top};
            keep(wall, m_solids.size());
        }
    }
    std::vector<std::vector<Vec2>> rings;
    const auto ringOf = [](const std::vector<Point>& points) {
        std::vector<Vec2> ring;
        for (Point p : points) ring.push_back({toMm(p.x), toMm(p.y)});
        return ring;
    };
    rings.push_back(ringOf(m_board.outline));
    for (const auto& opening : m_board.cutouts) rings.push_back(ringOf(opening));
    for (const Hole& hole : holes) rings.push_back(hole.ring);
    if (axis == 2) {
        if (at <= 0 || at >= top) return out;
        std::vector<Edge> edges;
        for (const auto& ring : rings) {
            for (std::size_t i = 0; i < ring.size(); ++i) {
                const Vec2 a = ring[i], b = ring[(i + 1) % ring.size()];
                edges.push_back({a.x, a.y, b.x, b.y, kLaminate});
            }
        }
        caps.fill(edges, id, Surface::Board);
        return out;
    }
    // Across the board: the stretches of the line that lie in the outline and in none of the openings.
    const auto crossings = [&](const std::vector<Vec2>& ring) {
        std::vector<double> found;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const Vec2 a = ring[i], b = ring[(i + 1) % ring.size()];
            const double da = (axis == 0 ? a.x : a.y) - at, db = (axis == 0 ? b.x : b.y) - at;
            if ((da >= 0) == (db >= 0)) continue;
            const double k = da / (da - db);
            found.push_back(axis == 0 ? a.y + (b.y - a.y) * k : a.x + (b.x - a.x) * k);
        }
        std::sort(found.begin(), found.end());
        return found;
    };
    std::vector<std::pair<double, double>> solid;
    const std::vector<double> rim = crossings(rings[0]);
    for (std::size_t i = 0; i + 1 < rim.size(); i += 2) solid.push_back({rim[i], rim[i + 1]});
    for (std::size_t r = 1; r < rings.size(); ++r) {
        const std::vector<double> gap = crossings(rings[r]);
        for (std::size_t i = 0; i + 1 < gap.size(); i += 2) {
            std::vector<std::pair<double, double>> left;
            for (const auto& [from, to] : solid) {
                if (gap[i + 1] <= from || gap[i] >= to) {
                    left.push_back({from, to});
                    continue;
                }
                if (gap[i] > from) left.push_back({from, gap[i]});
                if (gap[i + 1] < to) left.push_back({gap[i + 1], to});
            }
            solid.swap(left);
        }
    }
    for (const auto& [from, to] : solid) caps.fill({{from, 0, from, top, kLaminate}, {to, 0, to, top, kLaminate}}, id, Surface::Board);
    return out;
}

}  // namespace ctrlboard::io
