#include "ctrlboard/io/CadDrawing.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

#include "Cad.h"
#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Checked.h"

namespace ctrlboard::io {

using core::Coord;
using core::Point;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr std::size_t kMostPieces = 200'000;

// How many straight pieces an arc takes so that they leave it by `stray` at most.
int piecesOf(double radius, double sweep, double stray) {
    radius = std::abs(radius);
    if (!(radius > 0) || !(stray > 0)) return 2;
    const double step = 2 * std::acos(std::max(0.0, 1 - stray / std::max(radius, 2 * stray)));
    return std::clamp(static_cast<int>(std::ceil(std::abs(sweep) / std::max(step, 0.01))), 2, 2000);
}

double area(const std::vector<Point>& loop) {
    double sum = 0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const Point& a = loop[i];
        const Point& b = loop[(i + 1) % loop.size()];
        sum += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
    }
    return sum / 2;
}

bool inside(const std::vector<Point>& loop, Point p) {
    bool in = false;
    for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
        if ((loop[i].y > p.y) != (loop[j].y > p.y) &&
            static_cast<double>(p.x) < static_cast<double>(loop[j].x - loop[i].x) * static_cast<double>(p.y - loop[i].y) / static_cast<double>(loop[j].y - loop[i].y) + static_cast<double>(loop[i].x)) {
            in = !in;
        }
    }
    return in;
}
}  // namespace

namespace cad {

Way line(CadPoint a, CadPoint b) {
    return [=](double) { return std::vector<CadPoint>{a, b}; };
}

Way arc(CadPoint centre, double radius, double from, double sweep) {
    return [=](double stray) {
        std::vector<CadPoint> way;
        const int n = piecesOf(radius, sweep, stray);
        for (int i = 0; i <= n; ++i) {
            const double angle = from + sweep * i / n;
            way.push_back({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)});
        }
        return way;
    };
}

Way ellipse(CadPoint centre, CadPoint major, double ratio, double from, double to, bool mirrored) {
    while (to <= from) to += 2 * kPi;
    return [=](double stray) {
        std::vector<CadPoint> way;
        const CadPoint minor{(mirrored ? major.y : -major.y) * ratio, (mirrored ? -major.x : major.x) * ratio};
        const int n = piecesOf(std::hypot(major.x, major.y), to - from, stray) * (ratio < 0.5 ? 2 : 1);
        for (int i = 0; i <= n; ++i) {
            const double t = from + (to - from) * i / n, c = std::cos(t), s = std::sin(t);
            way.push_back({centre.x + c * major.x + s * minor.x, centre.y + c * major.y + s * minor.y});
        }
        return way;
    };
}

Way polyline(std::vector<CadPoint> corners, std::vector<double> bulges, bool closed) {
    bulges.resize(corners.size(), 0);
    return [corners = std::move(corners), bulges = std::move(bulges), closed](double stray) {
        std::vector<CadPoint> way;
        if (corners.empty()) return way;
        way.push_back(corners[0]);
        const std::size_t sides = closed ? corners.size() : corners.size() - 1;
        for (std::size_t i = 0; i < sides; ++i) {
            const CadPoint a = corners[i], b = corners[(i + 1) % corners.size()];
            const double bulge = bulges[i], chord = std::hypot(b.x - a.x, b.y - a.y);
            if (std::abs(bulge) > 1e-9 && chord > 0) {
                // The piece to the next corner is an arc, bulge = tan(angle / 4).
                const double sweep = 4 * std::atan(bulge), radius = chord / (2 * std::sin(std::abs(sweep) / 2));
                const double toCentre = radius * std::cos(sweep / 2) * (bulge > 0 ? 1 : -1);
                const CadPoint centre{(a.x + b.x) / 2 - (b.y - a.y) / chord * toCentre, (a.y + b.y) / 2 + (b.x - a.x) / chord * toCentre};
                const double from = std::atan2(a.y - centre.y, a.x - centre.x);
                const int n = piecesOf(radius, sweep, stray);
                for (int k = 1; k < n; ++k) {
                    const double angle = from + sweep * k / n;
                    way.push_back({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)});
                }
            }
            way.push_back(b);
        }
        return way;
    };
}

Way spline(int degree, std::vector<double> knots, std::vector<CadPoint> control, std::vector<double> weights, std::vector<CadPoint> through, CadPoint start, CadPoint end) {
    const std::size_t n = control.size();
    if (degree >= 1 && degree <= 25 && n > static_cast<std::size_t>(degree) && knots.size() >= n + static_cast<std::size_t>(degree) + 1) {
        if (weights.size() != n) weights.assign(n, 1);
        return [=](double stray) {
            const std::size_t p = static_cast<std::size_t>(degree);
            const auto at = [&](double t, std::size_t span) {
                // De Boor in homogeneous coordinates.
                std::vector<std::array<double, 3>> d(p + 1);
                for (std::size_t j = 0; j <= p; ++j) {
                    const std::size_t k = span - p + j;
                    d[j] = {control[k].x * weights[k], control[k].y * weights[k], weights[k]};
                }
                for (std::size_t r = 1; r <= p; ++r) {
                    for (std::size_t j = p; j >= r; --j) {
                        const double low = knots[span - p + j], high = knots[span + 1 + j - r], share = high > low ? (t - low) / (high - low) : 0;
                        for (int c = 0; c < 3; ++c) d[j][static_cast<std::size_t>(c)] = (1 - share) * d[j - 1][static_cast<std::size_t>(c)] + share * d[j][static_cast<std::size_t>(c)];
                    }
                }
                const double w = std::abs(d[p][2]) > 1e-12 ? d[p][2] : 1;
                return CadPoint{d[p][0] / w, d[p][1] / w};
            };
            std::vector<CadPoint> way;
            for (std::size_t span = p; span < n; ++span) {
                const double from = knots[span], to = knots[span + 1];
                if (!(to > from)) continue;
                if (way.empty()) way.push_back(at(from, span));
                // Halved until the middle of a piece lies on the curve.
                const std::function<void(double, CadPoint, double, CadPoint, int)> halve = [&](double t0, CadPoint a, double t1, CadPoint b, int depth) {
                    const double middle = (t0 + t1) / 2;
                    const CadPoint m = at(middle, span);
                    const double chord = std::hypot(b.x - a.x, b.y - a.y);
                    const double off = chord > 0 ? std::abs((b.x - a.x) * (m.y - a.y) - (b.y - a.y) * (m.x - a.x)) / chord : std::hypot(m.x - a.x, m.y - a.y);
                    if (depth < 2 || (off > stray && depth < 12)) {
                        halve(t0, a, middle, m, depth + 1);
                        halve(middle, m, t1, b, depth + 1);
                    } else {
                        way.push_back(b);
                    }
                };
                const CadPoint start = way.back();
                halve(from, start, to, at(to, span), 0);
            }
            return way;
        };
    }
    // Only the points it goes through, as AutoCAD draws it: a cubic curve measured along its chords, at each end with the
    // direction that is given, else free.
    through.erase(std::unique(through.begin(), through.end(), [](CadPoint a, CadPoint b) { return a.x == b.x && a.y == b.y; }), through.end());
    return [through, start, end](double stray) {
        const std::size_t m = through.size();
        if (m < 2 || (m == 2 && start.x == 0 && start.y == 0 && end.x == 0 && end.y == 0)) return through;
        std::vector<double> t(m, 0);
        for (std::size_t i = 1; i < m; ++i) t[i] = t[i - 1] + std::max(1e-12, std::hypot(through[i].x - through[i - 1].x, through[i].y - through[i - 1].y));
        const auto unit = [](CadPoint p) {
            const double length = std::hypot(p.x, p.y);
            return length > 0 ? CadPoint{p.x / length, p.y / length} : CadPoint{};
        };
        const CadPoint first = unit(start), last = unit(end);
        const bool firstGiven = first.x != 0 || first.y != 0, lastGiven = last.x != 0 || last.y != 0;
        // The second derivatives at the points, one axis at a time.
        const auto bends = [&](double CadPoint::*axis) {
            std::vector<double> diagonal(m, 1), above(m, 0), bend(m, 0);
            const auto slope = [&](std::size_t i) { return (through[i + 1].*axis - through[i].*axis) / (t[i + 1] - t[i]); };
            if (firstGiven) diagonal[0] = 2 * (t[1] - t[0]), above[0] = t[1] - t[0], bend[0] = 6 * (slope(0) - first.*axis);
            for (std::size_t i = 1; i < m; ++i) {
                double below = 0;
                if (i + 1 < m) {
                    below = t[i] - t[i - 1], diagonal[i] = 2 * (t[i + 1] - t[i - 1]), above[i] = t[i + 1] - t[i];
                    bend[i] = 6 * (slope(i) - slope(i - 1));
                } else if (lastGiven) {
                    below = t[i] - t[i - 1], diagonal[i] = 2 * below, bend[i] = 6 * (last.*axis - slope(i - 1));
                }
                const double share = below / diagonal[i - 1];
                diagonal[i] -= share * above[i - 1];
                bend[i] -= share * bend[i - 1];
            }
            for (std::size_t i = m; i-- > 0;) bend[i] = (bend[i] - (i + 1 < m ? above[i] * bend[i + 1] : 0)) / diagonal[i];
            return bend;
        };
        const std::vector<double> bx = bends(&CadPoint::x), by = bends(&CadPoint::y);
        std::vector<CadPoint> way{through[0]};
        for (std::size_t i = 0; i + 1 < m; ++i) {
            const double h = t[i + 1] - t[i], most = std::max(std::hypot(bx[i], by[i]), std::hypot(bx[i + 1], by[i + 1]));
            const int steps = std::clamp(static_cast<int>(std::ceil(h * std::sqrt(most / (8 * std::max(stray, 1e-12))))), 1, 2000);
            for (int k = 1; k <= steps; ++k) {
                const double b = static_cast<double>(k) / steps, a = 1 - b, ca = (a * a * a - a) * h * h / 6, cb = (b * b * b - b) * h * h / 6;
                way.push_back({a * through[i].x + b * through[i + 1].x + ca * bx[i] + cb * bx[i + 1], a * through[i].y + b * through[i + 1].y + ca * by[i] + cb * by[i + 1]});
            }
        }
        return way;
    };
}

Way mirrored(Way way) {
    return [way = std::move(way)](double stray) {
        std::vector<CadPoint> points = way(stray);
        for (CadPoint& p : points) p.x = -p.x;
        return points;
    };
}

double unitOf(int code) {
    switch (code) {
    case 1: return 25.4;
    case 2: return 304.8;
    case 4: return 1;
    case 5: return 10;
    case 6: return 1000;
    case 8: return 25.4e-6;
    case 9: return 0.0254;
    case 10: return 914.4;
    case 13: return 0.001;
    case 14: return 100;
    default: return 0;
    }
}

namespace {
// x' = a x + c y + e, y' = b x + d y + f
struct Transform {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    CadPoint operator()(CadPoint p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
    Transform after(const Transform& first) const {
        return {a * first.a + c * first.b, b * first.a + d * first.b, a * first.c + c * first.d, b * first.c + d * first.d,
                a * first.e + c * first.f + e, b * first.e + d * first.f + f};
    }
    double growth() const { return std::max(std::hypot(a, b), std::hypot(c, d)); }
    bool plain() const { return a == 1 && b == 0 && c == 0 && d == 1 && e == 0 && f == 0; }
};

void put(CadDrawing& drawing, const std::vector<Entity>& entities, const std::map<std::string, Block>& blocks, const Transform& to, const std::string& layer, int depth) {
    for (const Entity& entity : entities) {
        if (drawing.pieces.size() >= kMostPieces) throw std::runtime_error("the drawing has too many lines");
        // Layer 0 inside a block is the layer the block is put on.
        const std::string on = depth > 0 && entity.layer == "0" ? layer : entity.layer;
        if (entity.way) {
            if (to.plain()) {
                drawing.pieces.push_back({on, entity.closed, entity.way});
            } else {
                drawing.pieces.push_back({on, entity.closed, [way = entity.way, to](double stray) {
                    std::vector<CadPoint> points = way(stray / std::max(to.growth(), 1e-9));
                    for (CadPoint& p : points) p = to(p);
                    return points;
                }});
            }
            continue;
        }
        const auto block = blocks.find(entity.insert.block);
        if (block == blocks.end() || depth >= 16) continue;
        const Insert& in = entity.insert;
        const int columns = std::clamp(in.columns, 1, 1000), rows = std::clamp(in.rows, 1, 1000);
        for (int row = 0; row < rows; ++row) {
            for (int column = 0; column < columns; ++column) {
                const double cos = std::cos(in.turn), sin = std::sin(in.turn), dx = column * in.columnGap, dy = row * in.rowGap;
                Transform own{cos * in.sx, sin * in.sx, -sin * in.sy, cos * in.sy, 0, 0};
                const CadPoint base = own(block->second.base);
                own.e = in.at.x - base.x + cos * dx - sin * dy, own.f = in.at.y - base.y + sin * dx + cos * dy;
                if (in.mirrored) own = Transform{-1, 0, 0, 1, 0, 0}.after(own);
                put(drawing, block->second.entities, blocks, to.after(own), on, depth + 1);
            }
        }
    }
}
}  // namespace

void place(CadDrawing& drawing, const std::vector<Entity>& entities, const std::map<std::string, Block>& blocks) {
    put(drawing, entities, blocks, Transform{}, "0", 0);
}

}  // namespace cad

// ---- DXF -------------------------------------------------------------------------

namespace {

struct Pair {
    int code = 0;
    std::string value;
};

std::string trimmed(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

std::vector<Pair> pairs(const std::string& text) {
    std::vector<Pair> out;
    std::istringstream in(text);
    std::string code, value;
    while (std::getline(in, code) && std::getline(in, value)) {
        try {
            out.push_back({std::stoi(trimmed(code)), trimmed(value)});
        } catch (const std::exception&) {
            throw std::runtime_error("not a DXF drawing: a group code is no number");
        }
    }
    return out;
}

double number(const std::string& s) { return core::checkedNumber(s); }

// The entities between two places of the file: of the drawing, or of one block.
std::vector<cad::Entity> entitiesOf(const std::vector<Pair>& all, std::size_t from, std::size_t to, std::map<std::string, int>& skipped) {
    std::vector<cad::Entity> found;
    std::size_t i = from;
    while (i < to) {
        if (all[i].code != 0) {
            ++i;
            continue;
        }
        const std::string kind = all[i].value;
        std::size_t end = i + 1;
        while (end < to && all[end].code != 0) ++end;
        cad::Entity entity;
        entity.layer = "0";
        bool paper = false;
        double normal = 1;
        for (std::size_t k = i + 1; k < end; ++k) {
            if (all[k].code == 8) entity.layer = all[k].value;
            if (all[k].code == 67 && number(all[k].value) != 0) paper = true;   // on a sheet for printing, not in the model
            if (all[k].code == 60 && number(all[k].value) != 0) paper = true;   // not shown
            if (all[k].code == 230) normal = number(all[k].value);
        }
        const auto first = [&](int code, double otherwise = 0) {
            for (std::size_t k = i + 1; k < end; ++k) {
                if (all[k].code == code) return number(all[k].value);
            }
            return otherwise;
        };
        const auto every = [&](int code) {
            std::vector<double> values;
            for (std::size_t k = i + 1; k < end; ++k) if (all[k].code == code) values.push_back(number(all[k].value));
            return values;
        };
        const auto points = [&](int x) {
            const std::vector<double> xs = every(x), ys = every(x + 10);
            std::vector<CadPoint> list;
            for (std::size_t k = 0; k < std::min(xs.size(), ys.size()); ++k) list.push_back({xs[k], ys[k]});
            return list;
        };
        const auto keep = [&](cad::Way way, bool closed, bool planar) {
            if (paper) return;
            entity.way = planar && normal < 0 ? cad::mirrored(std::move(way)) : std::move(way);
            entity.closed = closed;
            found.push_back(entity);
        };
        if (kind == "LINE") {
            keep(cad::line({first(10), first(20)}, {first(11), first(21)}), false, false);
        } else if (kind == "CIRCLE") {
            if (first(40) > 0) keep(cad::arc({first(10), first(20)}, first(40), 0, 2 * kPi), true, true);
        } else if (kind == "ARC") {
            const double a = first(50) * kPi / 180;
            double sweep = std::fmod(first(51) * kPi / 180 - a, 2 * kPi);
            if (sweep <= 0) sweep += 2 * kPi;
            if (first(40) > 0) keep(cad::arc({first(10), first(20)}, first(40), a, sweep), false, true);
        } else if (kind == "ELLIPSE") {
            const double a = first(41), b = first(42, 2 * kPi);
            keep(cad::ellipse({first(10), first(20)}, {first(11), first(21)}, first(40, 1), a, b, normal < 0), std::abs(b - a - 2 * kPi) < 1e-6, false);
        } else if (kind == "SPLINE") {
            keep(cad::spline(static_cast<int>(first(71, 3)), every(40), points(10), every(41), points(11), {first(12), first(22)}, {first(13), first(23)}), (static_cast<int>(first(70)) & 1) != 0, false);
        } else if (kind == "LWPOLYLINE") {
            std::vector<CadPoint> corners;
            std::vector<double> bulges;
            for (std::size_t k = i + 1; k < end; ++k) {
                if (all[k].code == 10) corners.push_back({number(all[k].value), 0}), bulges.push_back(0);
                else if (all[k].code == 20 && !corners.empty()) corners.back().y = number(all[k].value);
                else if (all[k].code == 42 && !bulges.empty()) bulges.back() = number(all[k].value);
            }
            const bool closed = (static_cast<int>(first(70)) & 1) != 0;
            if (corners.size() >= 2) keep(cad::polyline(std::move(corners), std::move(bulges), closed), closed, true);
        } else if (kind == "POLYLINE") {
            // The old form: the corners follow as VERTEX entities up to SEQEND.
            const int flags = static_cast<int>(first(70));
            std::vector<CadPoint> corners;
            std::vector<double> bulges;
            std::size_t k = end;
            while (k < to && all[k].code == 0 && all[k].value == "VERTEX") {
                std::size_t next = k + 1;
                CadPoint p;
                double bulge = 0;
                int kindOf = 0;
                for (; next < to && all[next].code != 0; ++next) {
                    if (all[next].code == 10) p.x = number(all[next].value);
                    if (all[next].code == 20) p.y = number(all[next].value);
                    if (all[next].code == 42) bulge = number(all[next].value);
                    if (all[next].code == 70) kindOf = static_cast<int>(number(all[next].value));
                }
                if (!(kindOf & 16)) corners.push_back(p), bulges.push_back(bulge);   // 16: of the frame a curve was fitted to
                k = next;
            }
            if (k < to && all[k].code == 0 && all[k].value == "SEQEND") {
                for (++k; k < to && all[k].code != 0; ++k) {}
            }
            end = k;
            if (flags & (16 | 64)) ++skipped["MESH"];
            else if (corners.size() >= 2) keep(cad::polyline(std::move(corners), std::move(bulges), flags & 1), (flags & 1) != 0, !(flags & 8));
        } else if (kind == "INSERT") {
            for (std::size_t k = i + 1; k < end; ++k) if (all[k].code == 2) entity.insert.block = all[k].value;
            entity.insert.at = {first(10), first(20)};
            entity.insert.sx = first(41, 1), entity.insert.sy = first(42, 1);
            entity.insert.turn = first(50) * kPi / 180;
            entity.insert.mirrored = normal < 0;
            entity.insert.columns = static_cast<int>(first(70, 1)), entity.insert.rows = static_cast<int>(first(71, 1));
            entity.insert.columnGap = first(44), entity.insert.rowGap = first(45);
            if (!paper) found.push_back(entity);
        } else if (kind != "ENDSEC" && kind != "EOF" && kind != "SEQEND" && kind != "ATTRIB" && kind != "VIEWPORT") {
            if (!paper) ++skipped[kind];
        }
        i = end;
    }
    return found;
}

}  // namespace

CadDrawing readDxf(const std::string& text) {
    if (text.rfind("AutoCAD Binary DXF", 0) == 0) throw std::runtime_error("this is a binary DXF: save the drawing as an ASCII DXF or as DWG");
    const std::vector<Pair> all = pairs(text);
    if (all.empty() || std::none_of(all.begin(), all.end(), [](const Pair& p) { return p.code == 0 && (p.value == "SECTION" || p.value == "EOF"); })) {
        throw std::runtime_error("not a DXF drawing");
    }
    CadDrawing drawing;
    for (std::size_t i = 0; i + 1 < all.size(); ++i) {
        if (all[i].code == 9 && all[i].value == "$INSUNITS") {
            drawing.unit = cad::unitOf(static_cast<int>(number(all[i + 1].value)));
            break;
        }
    }
    std::vector<cad::Entity> entities;
    std::map<std::string, cad::Block> blocks;
    std::map<std::string, int> unseen;
    for (std::size_t i = 0; i + 1 < all.size(); ++i) {
        if (!(all[i].code == 0 && all[i].value == "SECTION" && all[i + 1].code == 2)) continue;
        std::size_t end = i + 2;
        while (end < all.size() && !(all[end].code == 0 && all[end].value == "ENDSEC")) ++end;
        if (all[i + 1].value == "ENTITIES") {
            entities = entitiesOf(all, i + 2, end, drawing.skipped);
        } else if (all[i + 1].value == "TABLES") {
            for (std::size_t k = i + 2; k < end; ++k) {
                if (!(all[k].code == 0 && all[k].value == "LAYER")) continue;
                std::string name;
                bool hidden = false;
                for (std::size_t n = k + 1; n < end && all[n].code != 0; ++n) {
                    if (all[n].code == 2) name = all[n].value;
                    if (all[n].code == 70 && (static_cast<int>(number(all[n].value)) & 1)) hidden = true;
                    if (all[n].code == 62 && number(all[n].value) < 0) hidden = true;
                }
                if (hidden) drawing.hidden.insert(name);
            }
        } else if (all[i + 1].value == "BLOCKS") {
            for (std::size_t k = i + 2; k < end; ++k) {
                if (!(all[k].code == 0 && all[k].value == "BLOCK")) continue;
                cad::Block block;
                std::string name;
                std::size_t n = k + 1;
                for (; n < end && all[n].code != 0; ++n) {
                    if (all[n].code == 2) name = all[n].value;
                    if (all[n].code == 10) block.base.x = number(all[n].value);
                    if (all[n].code == 20) block.base.y = number(all[n].value);
                }
                std::size_t last = n;
                while (last < end && !(all[last].code == 0 && all[last].value == "ENDBLK")) ++last;
                block.entities = entitiesOf(all, n, last, unseen);
                blocks[name] = std::move(block);
                k = last;
            }
        }
        i = end;
    }
    cad::place(drawing, entities, blocks);
    return drawing;
}

CadDrawing readCad(const std::string& contents) {
    // "AC1015" and the like: a DWG says its version at its beginning.
    if (contents.size() > 6 && contents[0] == 'A' && contents[1] == 'C' && contents[2] >= '0' && contents[2] <= '9' && contents[5] >= '0' && contents[5] <= '9') return readDwg(contents);
    return readDxf(contents);
}

// ---- the outline -----------------------------------------------------------------

CadOutline outlineOf(const CadDrawing& drawing, const CadOptions& options) {
    CadOutline result;
    std::set<std::string> layers;
    const double unit = options.unit > 0 ? options.unit : drawing.unit > 0 ? drawing.unit : 1;
    for (const auto& [kind, count] : drawing.skipped) result.skipped += count;

    struct Run {
        std::vector<Point> way;
        bool used = false;
    };
    std::vector<Run> runs;
    const auto close = [&](std::vector<Point> loop) {
        while (loop.size() > 1 && std::abs(loop.front().x - loop.back().x) <= options.join && std::abs(loop.front().y - loop.back().y) <= options.join) loop.pop_back();
        if (loop.size() >= 3 && std::abs(area(loop)) > 1e10) result.loops.push_back(std::move(loop));   // a hundredth of a square millimetre
    };
    std::set<std::tuple<Coord, Coord, Coord, Coord, Coord, Coord>> seen;
    for (const CadPiece& piece : drawing.pieces) {
        layers.insert(piece.layer);
        if (!options.layers.empty() && !options.layers.count(piece.layer)) continue;
        std::vector<Point> way;
        for (const CadPoint& p : piece.way(0.005 / unit)) {
            const double x = p.x * unit, y = p.y * unit;
            if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > 1e5 || std::abs(y) > 1e5) {   // 100 m away: no part of a board
                way.clear();
                ++result.skipped;
                break;
            }
            const Point q{core::fromMm(x), core::fromMm(y)};
            if (way.empty() || !(way.back() == q)) way.push_back(q);
        }
        if (way.size() < 2) continue;
        // Drawn twice, one line over the other, it is one line.
        const auto micron = [](Coord value) { return (value + (value < 0 ? -500 : 500)) / 1000; };
        Point a = way.front(), b = way.back();
        const Point m = way[way.size() / 2], n = way[(way.size() - 1) / 2];
        if (std::tie(b.x, b.y) < std::tie(a.x, a.y)) std::swap(a, b);
        if (!seen.insert({micron(a.x), micron(a.y), micron(b.x), micron(b.y), micron((m.x + n.x) / 2), micron((m.y + n.y) / 2)}).second) continue;
        if (piece.closed) close(std::move(way));
        else runs.push_back({std::move(way), false});
    }

    // The open pieces are joined end to end, each to the nearest free end within reach.
    const Coord cell = std::max<Coord>(options.join, 1000);
    const auto cellOf = [&](Point p) { return std::pair{p.x >= 0 ? p.x / cell : -((-p.x) / cell) - 1, p.y >= 0 ? p.y / cell : -((-p.y) / cell) - 1}; };
    struct Hash {
        std::size_t operator()(const std::pair<Coord, Coord>& key) const { return static_cast<std::size_t>(key.first * 73856093 ^ key.second * 19349663); }
    };
    std::unordered_multimap<std::pair<Coord, Coord>, std::pair<std::size_t, bool>, Hash> ends;   // run, its front
    for (std::size_t r = 0; r < runs.size(); ++r) {
        ends.insert({cellOf(runs[r].way.front()), {r, true}});
        ends.insert({cellOf(runs[r].way.back()), {r, false}});
    }
    const auto distance = [](Point a, Point b) { return std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y)); };
    const auto next = [&](Point from, std::vector<Point>& way) {
        const auto [cx, cy] = cellOf(from);
        double nearest = static_cast<double>(options.join) + 0.5;
        std::size_t best = runs.size();
        bool front = false;
        for (Coord dx = -1; dx <= 1; ++dx) {
            for (Coord dy = -1; dy <= 1; ++dy) {
                const auto [first, last] = ends.equal_range({cx + dx, cy + dy});
                for (auto it = first; it != last; ++it) {
                    const auto [run, isFront] = it->second;
                    if (runs[run].used) continue;
                    const double away = distance(from, isFront ? runs[run].way.front() : runs[run].way.back());
                    if (away < nearest || (away == nearest && run < best)) nearest = away, best = run, front = isFront;
                }
            }
        }
        if (best == runs.size()) return false;
        runs[best].used = true;
        way = runs[best].way;
        if (!front) std::reverse(way.begin(), way.end());
        return true;
    };
    for (Run& run : runs) {
        if (run.used) continue;
        run.used = true;
        std::vector<Point> chain = run.way;
        bool closed = false;
        for (int side = 0; side < 2 && !closed; ++side) {
            std::vector<Point> piece;
            while (!(closed = chain.size() > 2 && distance(chain.front(), chain.back()) <= static_cast<double>(options.join)) && next(chain.back(), piece)) {
                chain.insert(chain.end(), piece.begin() + (piece.front() == chain.back() ? 1 : 0), piece.end());
            }
            if (!closed) std::reverse(chain.begin(), chain.end());
        }
        if (closed) close(std::move(chain));
        else result.open.push_back(std::move(chain));
    }
    std::stable_sort(result.loops.begin(), result.loops.end(),
                     [](const std::vector<Point>& a, const std::vector<Point>& b) { return std::abs(area(a)) > std::abs(area(b)); });
    result.layers.assign(layers.begin(), layers.end());
    return result;
}

int applyOutline(core::Board& board, const CadOutline& drawing) {
    if (drawing.loops.empty()) {
        throw std::runtime_error("the drawing has no closed shape to take as the outline of the board");
    }
    core::replaceOutline(board, drawing.loops.front());
    board.cutouts.clear();
    for (std::size_t i = 1; i < drawing.loops.size(); ++i) {
        const Point p = drawing.loops[i].front();
        if (!inside(drawing.loops.front(), p)) continue;
        if (std::any_of(board.cutouts.begin(), board.cutouts.end(), [&](const std::vector<Point>& cutout) { return inside(cutout, p); })) continue;
        board.cutouts.push_back(drawing.loops[i]);
    }
    return static_cast<int>(board.cutouts.size());
}

}  // namespace ctrlboard::io
