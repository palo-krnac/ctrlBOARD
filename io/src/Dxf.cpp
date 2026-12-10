#include "ctrlboard/io/Dxf.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <stdexcept>

namespace ctrlboard::io {

using core::Coord;
using core::Point;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Pair {
    int code = 0;
    std::string value;
};

struct P2 {
    double x = 0, y = 0;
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

double number(const std::string& s) {
    try {
        return std::stod(s);
    } catch (const std::exception&) {
        return 0;
    }
}

// An arc as short straight pieces; the chord strays from the arc by the given length at most
// (0.01 mm, in the units of the drawing).
void arcPoints(std::vector<P2>& out, P2 centre, double radius, double from, double sweep, double stray) {
    if (radius <= 0) return;
    const double step = 2 * std::acos(std::max(0.0, 1 - stray / std::max(radius, 2 * stray)));
    const int n = std::max(2, static_cast<int>(std::ceil(std::abs(sweep) / std::max(step, 0.02))));
    for (int i = 1; i <= n; ++i) {
        const double a = from + sweep * i / n;
        out.push_back({centre.x + radius * std::cos(a), centre.y + radius * std::sin(a)});
    }
}

// A polyline corner with a bulge: the piece to the next corner is an arc, bulge = tan(angle / 4).
void bulged(std::vector<P2>& out, P2 a, P2 b, double bulge, double stray) {
    if (std::abs(bulge) < 1e-9) {
        out.push_back(b);
        return;
    }
    const double chord = std::hypot(b.x - a.x, b.y - a.y);
    if (chord < 1e-9) return;
    const double sweep = 4 * std::atan(bulge);
    const double radius = chord / (2 * std::sin(std::abs(sweep) / 2));
    const double toCentre = radius * std::cos(sweep / 2) * (bulge > 0 ? 1 : -1);
    const P2 mid{(a.x + b.x) / 2, (a.y + b.y) / 2};
    const P2 normal{-(b.y - a.y) / chord, (b.x - a.x) / chord};
    const P2 centre{mid.x + normal.x * toCentre, mid.y + normal.y * toCentre};
    arcPoints(out, centre, radius, std::atan2(a.y - centre.y, a.x - centre.x), sweep, stray);
    out.back() = b;
}

double area(const std::vector<Point>& loop) {
    double sum = 0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const Point& a = loop[i];
        const Point& b = loop[(i + 1) % loop.size()];
        sum += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    return sum / 2;
}

bool inside(const std::vector<Point>& loop, Point p) {
    bool in = false;
    for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
        if ((loop[i].y > p.y) != (loop[j].y > p.y) &&
            p.x < static_cast<double>(loop[j].x - loop[i].x) * (p.y - loop[i].y) / static_cast<double>(loop[j].y - loop[i].y) + loop[i].x) {
            in = !in;
        }
    }
    return in;
}

}  // namespace

DxfOutline readDxfOutline(const std::string& text, const std::string& layer) {
    const std::vector<Pair> all = pairs(text);
    if (all.empty() || std::none_of(all.begin(), all.end(), [](const Pair& p) { return p.code == 0 && (p.value == "SECTION" || p.value == "EOF"); })) {
        throw std::runtime_error("not a DXF drawing");
    }
    // The unit of the drawing.
    double unit = 1;
    for (std::size_t i = 0; i + 1 < all.size(); ++i) {
        if (all[i].code == 9 && all[i].value == "$INSUNITS") {
            const int code = static_cast<int>(number(all[i + 1].value));
            unit = code == 1 ? 25.4 : code == 2 ? 304.8 : code == 5 ? 10 : code == 6 ? 1000 : code == 8 ? 25.4e-6 : code == 9 ? 0.0254 : code == 13 ? 0.001 : 1;
        }
    }
    // Only the entities of the drawing itself: what is inside a block is a part drawn elsewhere.
    std::size_t from = 0, to = all.size();
    for (std::size_t i = 0; i + 1 < all.size(); ++i) {
        if (all[i].code == 0 && all[i].value == "SECTION" && all[i + 1].code == 2 && all[i + 1].value == "ENTITIES") {
            from = i + 2;
            for (to = from; to < all.size() && !(all[to].code == 0 && all[to].value == "ENDSEC"); ++to) {}
            break;
        }
    }

    const double stray = 0.01 / unit;
    DxfOutline result;
    std::set<std::string> layers;
    std::vector<std::vector<P2>> runs;  // open pieces and closed shapes alike, in drawing units
    std::vector<bool> closedRun;
    const auto keep = [&](std::vector<P2> run, bool closed, const std::string& on) {
        layers.insert(on);
        if ((!layer.empty() && on != layer) || run.size() < 2) return;
        runs.push_back(std::move(run));
        closedRun.push_back(closed);
    };
    std::size_t i = from;
    while (i < to) {
        if (all[i].code != 0) {
            ++i;
            continue;
        }
        const std::string kind = all[i].value;
        std::size_t end = i + 1;
        while (end < to && all[end].code != 0) ++end;
        std::string on = "0";
        for (std::size_t k = i + 1; k < end; ++k) {
            if (all[k].code == 8) on = all[k].value;
        }
        const auto first = [&](int code, double otherwise = 0) {
            for (std::size_t k = i + 1; k < end; ++k) {
                if (all[k].code == code) return number(all[k].value);
            }
            return otherwise;
        };
        if (kind == "LINE") {
            keep({{first(10), first(20)}, {first(11), first(21)}}, false, on);
        } else if (kind == "CIRCLE") {
            std::vector<P2> run{{first(10) + first(40), first(20)}};
            arcPoints(run, {first(10), first(20)}, first(40), 0, 2 * kPi, stray);
            run.pop_back();
            keep(run, true, on);
        } else if (kind == "ARC") {
            const double a = first(50) * kPi / 180;
            double sweep = first(51) * kPi / 180 - a;
            while (sweep <= 0) sweep += 2 * kPi;
            const P2 centre{first(10), first(20)};
            std::vector<P2> run{{centre.x + first(40) * std::cos(a), centre.y + first(40) * std::sin(a)}};
            arcPoints(run, centre, first(40), a, sweep, stray);
            keep(run, false, on);
        } else if (kind == "LWPOLYLINE") {
            std::vector<P2> corners;
            std::vector<double> bulges;
            for (std::size_t k = i + 1; k < end; ++k) {
                if (all[k].code == 10) {
                    corners.push_back({number(all[k].value), 0});
                    bulges.push_back(0);
                } else if (all[k].code == 20 && !corners.empty()) {
                    corners.back().y = number(all[k].value);
                } else if (all[k].code == 42 && !bulges.empty()) {
                    bulges.back() = number(all[k].value);
                }
            }
            const bool closed = (static_cast<int>(first(70)) & 1) != 0;
            if (corners.size() >= 2) {
                std::vector<P2> run{corners[0]};
                for (std::size_t c = 0; c + 1 < corners.size(); ++c) bulged(run, corners[c], corners[c + 1], bulges[c], stray);
                if (closed) {
                    bulged(run, corners.back(), corners[0], bulges.back(), stray);
                    run.pop_back();
                }
                keep(run, closed, on);
            }
        } else if (kind == "POLYLINE") {
            // The old form: the corners follow as VERTEX entities up to SEQEND.
            const bool closed = (static_cast<int>(first(70)) & 1) != 0;
            std::vector<P2> corners;
            std::vector<double> bulges;
            std::size_t k = end;
            while (k < to && all[k].code == 0 && all[k].value == "VERTEX") {
                std::size_t next = k + 1;
                P2 p;
                double bulge = 0;
                for (; next < to && all[next].code != 0; ++next) {
                    if (all[next].code == 10) p.x = number(all[next].value);
                    if (all[next].code == 20) p.y = number(all[next].value);
                    if (all[next].code == 42) bulge = number(all[next].value);
                }
                corners.push_back(p);
                bulges.push_back(bulge);
                k = next;
            }
            if (k < to && all[k].code == 0 && all[k].value == "SEQEND") {
                for (++k; k < to && all[k].code != 0; ++k) {}
            }
            end = k;
            if (corners.size() >= 2) {
                std::vector<P2> run{corners[0]};
                for (std::size_t c = 0; c + 1 < corners.size(); ++c) bulged(run, corners[c], corners[c + 1], bulges[c], stray);
                if (closed) {
                    bulged(run, corners.back(), corners[0], bulges.back(), stray);
                    run.pop_back();
                }
                keep(run, closed, on);
            }
        } else if (kind != "ENDSEC" && kind != "EOF" && kind != "SEQEND") {
            ++result.skipped;
        }
        i = end;
    }

    // Join the open pieces end to end; two ends within a hundredth of a millimetre are one point.
    const double near = stray;
    const auto same = [&](P2 a, P2 b) { return std::hypot(a.x - b.x, a.y - b.y) <= near; };
    std::vector<std::vector<P2>> shapes;
    std::vector<bool> used(runs.size(), false);
    for (std::size_t r = 0; r < runs.size(); ++r) {
        if (closedRun[r]) {
            shapes.push_back(runs[r]);
            used[r] = true;
        }
    }
    for (std::size_t r = 0; r < runs.size(); ++r) {
        if (used[r]) continue;
        used[r] = true;
        std::vector<P2> chain = runs[r];
        bool grew = true;
        while (grew && !same(chain.front(), chain.back())) {
            grew = false;
            for (std::size_t o = 0; o < runs.size(); ++o) {
                if (used[o]) continue;
                std::vector<P2> piece = runs[o];
                if (same(chain.back(), piece.back())) std::reverse(piece.begin(), piece.end());
                if (same(chain.back(), piece.front())) {
                    chain.insert(chain.end(), piece.begin() + 1, piece.end());
                    used[o] = grew = true;
                    break;
                }
                if (same(chain.front(), piece.front())) std::reverse(piece.begin(), piece.end());
                if (same(chain.front(), piece.back())) {
                    chain.insert(chain.begin(), piece.begin(), piece.end() - 1);
                    used[o] = grew = true;
                    break;
                }
            }
        }
        if (chain.size() >= 4 && same(chain.front(), chain.back())) {
            chain.pop_back();
            shapes.push_back(chain);
        } else {
            ++result.open;
        }
    }
    for (const std::vector<P2>& shape : shapes) {
        std::vector<Point> loop;
        for (const P2& p : shape) {
            const Point q{core::fromMm(p.x * unit), core::fromMm(p.y * unit)};
            if (loop.empty() || !(loop.back() == q)) loop.push_back(q);
        }
        if (loop.size() >= 2 && loop.front() == loop.back()) loop.pop_back();
        if (loop.size() >= 3 && std::abs(area(loop)) > 0) result.loops.push_back(loop);
    }
    std::stable_sort(result.loops.begin(), result.loops.end(),
                     [](const std::vector<Point>& a, const std::vector<Point>& b) { return std::abs(area(a)) > std::abs(area(b)); });
    result.layers.assign(layers.begin(), layers.end());
    return result;
}

int applyDxfOutline(core::Board& board, const DxfOutline& drawing) {
    if (drawing.loops.empty()) {
        throw std::runtime_error("the drawing has no closed shape to take as the outline of the board");
    }
    board.outline = drawing.loops.front();
    board.cutouts.clear();
    for (std::size_t i = 1; i < drawing.loops.size(); ++i) {
        if (inside(board.outline, drawing.loops[i].front())) board.cutouts.push_back(drawing.loops[i]);
    }
    return static_cast<int>(board.cutouts.size());
}

}  // namespace ctrlboard::io
