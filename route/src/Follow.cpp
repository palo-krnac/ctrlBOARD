#include "ctrlboard/route/Follow.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "WalkField.h"

namespace ctrlboard::route {

using namespace detail;
using core::Board;
using core::Track;
using core::toVec;

namespace {

double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
Vec2 minus(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
Vec2 plus(Vec2 a, Vec2 b, double k) { return {a.x + b.x * k, a.y + b.y * k}; }
double size(Vec2 a) { return std::hypot(a.x, a.y); }
Vec2 leftOf(Vec2 d) { return {-d.y, d.x}; }
Vec2 unit(Vec2 a) {
    const double l = size(a);
    return l > 0 ? Vec2{a.x / l, a.y / l} : Vec2{0, 0};
}
Point rounded(Vec2 p) { return {static_cast<Coord>(std::llround(p.x)), static_cast<Coord>(std::llround(p.y))}; }

// One piece of a contour, from a to b; `centre` and `radius` for an arc, `turn` +1 when it goes round to the left.
struct Piece {
    Vec2 a, b;
    bool arc = false;
    Vec2 centre{};
    double radius = 0;
    int turn = 0;
};

Vec2 directionAt(const Piece& piece, Vec2 p) {
    if (!piece.arc) return unit(minus(piece.b, piece.a));
    const Vec2 r = unit(minus(p, piece.centre));
    return piece.turn > 0 ? leftOf(r) : Vec2{r.y, -r.x};
}

double sweepOf(const Piece& piece, Vec2 to) {
    // The angle from a to `to` the way the arc goes, 0 to 2 pi.
    const Vec2 u = minus(piece.a, piece.centre), v = minus(to, piece.centre);
    double angle = std::atan2(v.y, v.x) - std::atan2(u.y, u.x);
    if (piece.turn < 0) angle = -angle;
    while (angle < -1e-9) angle += 2 * 3.14159265358979323846;
    return angle;
}

// The point of the piece nearest to p, and how far along it lies (nm).
std::pair<Vec2, double> nearestOn(const Piece& piece, Vec2 p) {
    if (!piece.arc) {
        const Vec2 d = minus(piece.b, piece.a);
        const double l = size(d);
        const double along = l > 0 ? std::clamp(dot(minus(p, piece.a), d) / l, 0.0, l) : 0;
        return {plus(piece.a, unit(d), along), along};
    }
    const double whole = sweepOf(piece, piece.b), at = sweepOf(piece, p);
    if (at <= whole) return {plus(piece.centre, unit(minus(p, piece.centre)), piece.radius), at * piece.radius};
    if (size(minus(p, piece.a)) < size(minus(p, piece.b))) return {piece.a, 0};
    return {piece.b, whole * piece.radius};
}

double lengthOf(const Piece& piece) { return piece.arc ? sweepOf(piece, piece.b) * piece.radius : size(minus(piece.b, piece.a)); }

Vec2 pointAt(const Piece& piece, double along) {
    if (!piece.arc) return plus(piece.a, unit(minus(piece.b, piece.a)), along);
    const double angle = along / piece.radius * piece.turn;
    const Vec2 r = minus(piece.a, piece.centre);
    return {piece.centre.x + r.x * std::cos(angle) - r.y * std::sin(angle), piece.centre.y + r.x * std::sin(angle) + r.y * std::cos(angle)};
}

Piece pieceOf(const Track& track, bool turned) {
    Piece piece;
    piece.a = toVec(turned ? track.b : track.a);
    piece.b = toVec(turned ? track.a : track.b);
    core::TrackArc arc;
    if (track.bow != 0 && core::trackArc(track, arc)) {
        const Vec2 middle = toVec(core::arcMiddle(track.a, track.b, track.bow));
        // The circle through its ends and its middle.
        const Vec2 chord = minus(piece.b, piece.a);
        const double c = size(chord), h = std::abs(static_cast<double>(track.bow));
        const double radius = (c * c / 4 + h * h) / (2 * h);
        const Vec2 half{(piece.a.x + piece.b.x) / 2, (piece.a.y + piece.b.y) / 2};
        const Vec2 towards = unit(minus(half, middle));
        piece.arc = true;
        piece.radius = radius;
        piece.centre = plus(middle, towards, radius);
        const Vec2 r = minus(piece.a, piece.centre), m = minus(middle, piece.centre);
        piece.turn = r.x * m.y - r.y * m.x > 0 ? 1 : -1;
    }
    return piece;
}

// The contour moved to its left by `by`. False when nothing sensible is left of it.
std::vector<Piece> beside(const std::vector<Piece>& line, double by, bool closed) {
    std::vector<Piece> out;
    for (const Piece& piece : line) {
        Piece moved = piece;
        if (piece.arc) {
            // To the left of an arc that turns left is towards its middle.
            moved.radius = piece.radius - by * piece.turn;
            if (moved.radius < 1000) continue;
            moved.a = plus(piece.centre, unit(minus(piece.a, piece.centre)), moved.radius);
            moved.b = plus(piece.centre, unit(minus(piece.b, piece.centre)), moved.radius);
        } else {
            const Vec2 n = leftOf(unit(minus(piece.b, piece.a)));
            moved.a = plus(piece.a, n, by);
            moved.b = plus(piece.b, n, by);
        }
        out.push_back(moved);
    }
    // The corners between straight pieces: where the moved lines meet.
    const std::size_t count = out.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (i + 1 == count && !closed) break;
        Piece &one = out[i], &two = out[(i + 1) % count];
        if (one.arc || two.arc || &one == &two) continue;
        const Vec2 u = unit(minus(one.b, one.a)), v = unit(minus(two.b, two.a));
        const double cross = u.x * v.y - u.y * v.x;
        if (std::abs(cross) < 1e-9) continue;
        const Vec2 w = minus(two.a, one.a);
        const Vec2 corner = plus(one.a, u, (w.x * v.y - w.y * v.x) / cross);
        one.b = corner;
        two.a = corner;
    }
    // A short piece on the inside of a bend is turned round by the corners beside it: it goes, and those meet.
    for (bool again = true; again && out.size() >= 3;) {
        again = false;
        for (std::size_t i = 1; i + 1 < out.size(); ++i) {
            Piece &before = out[i - 1], &here = out[i], &after = out[i + 1];
            if (here.arc || before.arc || after.arc) continue;
            const Vec2 u = unit(minus(before.b, before.a)), v = unit(minus(after.b, after.a)), d = minus(here.b, here.a);
            if (dot(d, u) >= -1 || dot(d, v) >= -1) continue;
            const double cross = u.x * v.y - u.y * v.x;
            if (std::abs(cross) < 1e-9) continue;
            const Vec2 w = minus(after.a, before.a);
            const Vec2 corner = plus(before.a, u, (w.x * v.y - w.y * v.x) / cross);
            before.b = corner;
            after.a = corner;
            out.erase(out.begin() + static_cast<std::ptrdiff_t>(i));
            again = true;
            break;
        }
    }
    return out;
}

struct Contour {
    std::vector<Piece> line;
    bool closed = false;
    double away = 1e300;   // from the cursor
    double keep = 0;       // from its middle line to that of the new track
};

// The track of another net on the layer nearest to the cursor with those that go on from it, or the board's edge.
Contour contourNear(const Board& board, int net, int layer, Vec2 cursor, double half, double reach) {
    Contour contour;
    int nearest = -1;
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const Track& track = board.tracks[i];
        if (track.layer != layer || track.net == net) continue;
        const double away = core::trackDistance(cursor, track) - static_cast<double>(track.width) / 2;
        if (away < contour.away) contour.away = away, nearest = static_cast<int>(i);
    }
    double edge = 1e300;
    for (std::size_t i = 0; i < board.outline.size(); ++i) {
        edge = std::min(edge, core::pointSegmentDistance(cursor, toVec(board.outline[i]), toVec(board.outline[(i + 1) % board.outline.size()])));
    }
    if (std::min(edge, contour.away) > reach) return {};
    if (edge < contour.away) {
        contour.away = edge;
        contour.closed = true;
        contour.keep = half + static_cast<double>(board.rules.edgeClearance) + 1000;
        for (std::size_t i = 0; i < board.outline.size(); ++i) {
            Piece piece;
            piece.a = toVec(board.outline[i]);
            piece.b = toVec(board.outline[(i + 1) % board.outline.size()]);
            if (size(minus(piece.b, piece.a)) > 1) contour.line.push_back(piece);
        }
        return contour;
    }
    if (nearest < 0) return {};
    const Track& first = board.tracks[static_cast<std::size_t>(nearest)];
    double widest = static_cast<double>(first.width);
    std::set<std::size_t> used{static_cast<std::size_t>(nearest)};
    contour.line.push_back(pieceOf(first, false));
    for (const bool forwards : {true, false}) {
        Point end = forwards ? first.b : first.a;
        for (int guard = 0; guard < 2000; ++guard) {
            int next = -1, meeting = 0;
            for (std::size_t i = 0; i < board.tracks.size(); ++i) {
                const Track& track = board.tracks[i];
                if (used.count(i) || track.net != first.net || track.layer != layer || (!(track.a == end) && !(track.b == end))) continue;
                next = static_cast<int>(i);
                ++meeting;
            }
            if (meeting != 1) break;   // its end, or a branch
            used.insert(static_cast<std::size_t>(next));
            const Track& track = board.tracks[static_cast<std::size_t>(next)];
            widest = std::max(widest, static_cast<double>(track.width));
            const bool startsHere = track.a == end;
            end = startsHere ? track.b : track.a;
            if (forwards) contour.line.push_back(pieceOf(track, !startsHere));
            else contour.line.insert(contour.line.begin(), pieceOf(track, startsHere));
        }
    }
    contour.keep = half + widest / 2 + static_cast<double>(board.clearanceBetween(net, first.net)) + 4000;   // four micrometres over: an arc followed in short pieces cuts its corners
    return contour;
}

// Where along the whole line (nm from its beginning) the point nearest to p lies.
double placeOf(const std::vector<Piece>& line, Vec2 p) {
    double best = 1e300, place = 0, sum = 0;
    for (const Piece& piece : line) {
        const auto [at, along] = nearestOn(piece, p);
        if (size(minus(at, p)) < best) best = size(minus(at, p)), place = sum + along;
        sum += lengthOf(piece);
    }
    return place;
}

Coord bowOf(const Piece& piece, Vec2 a, Vec2 b) {
    const double c = size(minus(b, a)) / 2;
    if (!piece.arc || c < 1) return 0;
    Piece part = piece;
    part.a = a;
    const double sweep = sweepOf(part, b);
    double height = piece.radius - std::sqrt(std::max(0.0, piece.radius * piece.radius - c * c));
    if (sweep > 3.14159265358979323846) height = 2 * piece.radius - height;
    // The sign that puts the middle of the arc where it is.
    const Vec2 middle = pointAt(part, sweep * piece.radius / 2);
    const Coord bow = static_cast<Coord>(std::llround(height));
    const Point way = core::arcMiddle(rounded(a), rounded(b), bow), other = core::arcMiddle(rounded(a), rounded(b), -bow);
    return size(minus(toVec(way), middle)) <= size(minus(toVec(other), middle)) ? bow : -bow;
}

}  // namespace

std::vector<Point> FollowWay::line() const {
    std::vector<Point> out;
    for (std::size_t i = 1; i < points.size(); ++i) {
        Track track;
        track.a = points[i - 1];
        track.b = points[i];
        track.bow = i <= bows.size() ? bows[i - 1] : 0;
        const std::vector<Point> way = core::trackPoints(track);
        out.insert(out.end(), way.begin() + (out.empty() ? 0 : 1), way.end());
    }
    return out;
}

FollowWay followWay(const Board& board, int net, int layer, Point from, Point cursor, Coord width, Vec2 before, double reach) {
    FollowWay result;
    if (width <= 0) width = board.trackWidthOn(net, layer);
    const Contour contour = contourNear(board, net, layer, toVec(cursor), static_cast<double>(width) / 2, reach);
    if (contour.line.empty()) return result;
    result.found = true;
    // On the side the cursor is on; along the edge of the board inside it.
    double best = 1e300, left = 1;
    for (const Piece& piece : contour.line) {
        const auto [at, along] = nearestOn(piece, toVec(cursor));
        const double away = size(minus(toVec(cursor), at));
        if (away < best) best = away, left = dot(leftOf(directionAt(piece, at)), minus(toVec(cursor), at)) >= 0 ? 1 : -1;
    }
    if (contour.closed && !core::insidePolygon(toVec(cursor), board.outline)) left = -left;
    std::vector<Piece> line = beside(contour.line, left * contour.keep, contour.closed);
    if (line.empty()) return result;
    double whole = 0;
    for (const Piece& piece : line) whole += lengthOf(piece);
    if (contour.closed) {
        // Begun as far from the two as can be, so that the way between them does not run over the beginning.
        const double here = placeOf(line, toVec(from)), there = placeOf(line, toVec(cursor));
        const double middle = std::abs(here - there) <= whole / 2 ? std::fmod((here + there) / 2 + whole / 2, whole) : (here + there) / 2;
        double sum = 0;
        for (std::size_t i = 0; i < line.size(); ++i) {
            const double l = lengthOf(line[i]);
            if (sum + l >= middle) {
                std::rotate(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(i), line.end());
                Piece rest = line.front();
                const Vec2 cut = pointAt(rest, middle - sum);
                rest.b = cut;
                line.front().a = cut;
                line.push_back(rest);
                break;
            }
            sum += l;
        }
    }
    const double goal = placeOf(line, toVec(cursor)), start = placeOf(line, toVec(from));
    // The part of the line from one place to another, either way.
    const auto part = [&](double a, double b, std::vector<Point>& points, std::vector<Coord>& bows) {
        std::vector<Piece> way = line;
        double low = a, high = b;
        if (b < a) {
            std::reverse(way.begin(), way.end());
            for (Piece& piece : way) std::swap(piece.a, piece.b), piece.turn = -piece.turn;
            low = whole - a, high = whole - b;
        }
        double sum = 0;
        for (const Piece& piece : way) {
            const double l = lengthOf(piece), x0 = std::max(0.0, low - sum), x1 = std::min(l, high - sum);
            sum += l;
            if (x1 - x0 < 1) continue;
            const Vec2 p = pointAt(piece, x0), q = pointAt(piece, x1);
            if (points.empty()) points.push_back(rounded(p));
            else if (size(minus(toVec(points.back()), p)) > 3) points.push_back(rounded(p)), bows.push_back(0);
            points.push_back(rounded(q));
            bows.push_back(bowOf(piece, p, q));
        }
    };
    const Field field = fieldOf(board, net, layer, 0, width);
    const auto free = [&](const FollowWay& way) {
        const std::vector<Point> points = way.line();
        for (std::size_t i = 1; i < points.size(); ++i) {
            if (!segmentFree(field, toVec(points[i - 1]), toVec(points[i]))) return false;
        }
        return points.size() >= 2;
    };
    // On to the line: straight across, or slanted ahead, further along where that is not free.
    double aside = 1e300;
    for (const Piece& piece : line) aside = std::min(aside, size(minus(nearestOn(piece, toVec(from)).first, toVec(from))));
    const double ahead = goal >= start ? 1 : -1;
    for (const double k : {1.0, 1.5, 2.0, 3.0, 0.5, 0.0, 5.0}) {
        const double entry = start + ahead * (aside < 5 ? 0 : k * aside);
        if ((goal - entry) * ahead < 0) continue;
        std::vector<Point> points;
        std::vector<Coord> bows;
        part(entry, goal, points, bows);
        if (points.empty()) continue;
        const std::vector<Point> run = FollowWay{true, true, points, bows}.line();
        const Vec2 on = unit(minus(toVec(run[1]), toVec(run[0])));
        FollowWay way;
        way.found = true;
        if (aside < 5) {
            if (dot(before, on) < -1e-6) break;
            way.points = points;
            way.points.front() = from;
            way.bows = bows;
        } else {
            HandOptions options;
            options.before = before;
            options.walk = true;
            options.width = width;
            options.landing = true;
            const HandWay reachIt = handWay(board, net, layer, from, points.front(), options);
            if (!reachIt.clear || reachIt.points.size() < 2) continue;
            const Vec2 arrives = unit(minus(toVec(reachIt.points.back()), toVec(reachIt.points[reachIt.points.size() - 2])));
            if (dot(arrives, on) < -1e-6) continue;
            way.points = reachIt.points;
            way.bows.assign(reachIt.points.size() - 1, 0);
            way.points.insert(way.points.end(), points.begin() + 1, points.end());
            way.bows.insert(way.bows.end(), bows.begin(), bows.end());
        }
        // Two straight pieces in one line are one.
        for (std::size_t i = 1; i + 1 < way.points.size();) {
            const Vec2 u = unit(minus(toVec(way.points[i]), toVec(way.points[i - 1]))), v = unit(minus(toVec(way.points[i + 1]), toVec(way.points[i])));
            if (way.bows[i - 1] == 0 && way.bows[i] == 0 && (way.points[i] == way.points[i - 1] || dot(u, v) > 1 - 1e-12)) {
                way.points.erase(way.points.begin() + static_cast<std::ptrdiff_t>(i));
                way.bows.erase(way.bows.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
        way.clear = free(way);
        if (way.clear) return way;
        if (result.points.empty()) result = way;
    }
    return result;
}

HandWay scribbleWay(const Board& board, int net, int layer, Point from, const std::vector<Point>& drawn, Point to, double tolerance, const HandOptions& options) {
    // The line without points on top of each other, ending where the track is to end.
    std::vector<Point> trail{from};
    const auto apart = [](Point a, Point b) { return std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y)); };
    for (Point p : drawn) {
        while (apart(trail.back(), p) > 400'000) {
            const double k = 200'000 / apart(trail.back(), p);
            trail.push_back({trail.back().x + static_cast<Coord>(std::llround(k * static_cast<double>(p.x - trail.back().x))), trail.back().y + static_cast<Coord>(std::llround(k * static_cast<double>(p.y - trail.back().y)))});
        }
        if (apart(trail.back(), p) >= 100'000) trail.push_back(p);
    }
    while (trail.size() > 1 && apart(trail.back(), to) < 300'000) trail.pop_back();
    trail.push_back(to);
    const Field field = fieldOf(board, net, layer, 0, options.width);
    HandWay result;
    result.points = {from};
    result.clear = true;
    Vec2 before = options.before;
    const auto near = [&](const std::vector<Point>& way, std::size_t i, std::size_t j) {
        for (std::size_t t = i; t <= j; ++t) {
            double away = 1e300;
            for (std::size_t k = 1; k < way.size(); ++k) away = std::min(away, core::pointSegmentDistance(toVec(trail[t]), toVec(way[k - 1]), toVec(way[k])));
            if (away > tolerance) return false;
        }
        // And the corner of the way near the line.
        for (std::size_t k = 1; k + 1 < way.size(); ++k) {
            double away = 1e300;
            for (std::size_t t = i + 1; t <= j; ++t) away = std::min(away, core::pointSegmentDistance(toVec(way[k]), toVec(trail[t - 1]), toVec(trail[t])));
            if (away > tolerance) return false;
        }
        return true;
    };
    const auto add = [&](const std::vector<Point>& way, const std::vector<Coord>& widths) {
        for (std::size_t k = 1; k < way.size(); ++k) {
            if (way[k] == way[k - 1]) continue;
            before = unit(minus(toVec(way[k]), toVec(way[k - 1])));
            result.points.push_back(way[k]);
            result.widths.push_back(k <= widths.size() ? widths[k - 1] : 0);
        }
    };
    std::size_t i = 0;
    while (i + 1 < trail.size()) {
        const Point here = result.points.back();
        bool found = false;
        HandOptions shape = options;
        shape.before = before;
        shape.posture = Posture::Any;
        for (std::size_t j = trail.size() - 1; j > i && !found; --j) {
            if (j + 1 < trail.size()) shape.endAxis = {0, 0};
            else shape.endAxis = options.endAxis;
            for (const std::vector<Point>& way : handShapes(here, trail[j], shape)) {
                if ((before.x != 0 || before.y != 0) && dot(before, unit(minus(toVec(way[1]), toVec(way[0])))) < -1e-6) continue;
                if (!near(way, i, j)) continue;
                bool free = true;
                for (std::size_t k = 1; free && k < way.size(); ++k) free = segmentFree(field, toVec(way[k - 1]), toVec(way[k]));
                if (!free) continue;
                add(way, {});
                i = j;
                found = true;
                break;
            }
            shape.startAxis = {0, 0};
        }
        if (found) continue;
        // Something lies on the line: around it, to the first place beyond.
        for (std::size_t j = i + 1; j < trail.size() && !found; ++j) {
            const bool last = j + 1 == trail.size();
            if (!last && !pointFree(field, toVec(trail[j]))) continue;
            HandOptions around = options;
            around.before = before;
            around.walk = true;
            around.shove = false;
            around.landing = true;
            around.padAtStart = options.padAtStart && result.points.size() == 1;
            around.padAtEnd = options.padAtEnd && last;
            const HandWay way = handWay(board, net, layer, here, trail[j], around);
            if (!way.clear || apart(here, trail[j]) < 200'000) continue;
            add(way.points, way.widths);
            i = j;
            found = true;
        }
        if (!found) {
            result.clear = false;
            return result;
        }
    }
    return result;
}

}  // namespace ctrlboard::route
