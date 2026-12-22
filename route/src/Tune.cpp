#include "ctrlboard/route/Tune.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include "ctrlboard/core/Length.h"
#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/route/Shove.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using core::Coord;
using core::Point;

namespace {

const double kQuarter = 3.14159265358979323846 / 2;

// What a corner of size 1 takes off the way of a square one.
double cornerSaving(Corners corners) {
    if (corners == Corners::Cut) return 2 - std::sqrt(2.0);
    if (corners == Corners::Round) return 2 - kQuarter;
    return 0;
}

// A track laid along a row of points; its number stays with the first piece.
std::vector<core::Track> piecesOf(const core::Track& track, const std::vector<Point>& path) {
    std::vector<core::Track> pieces;
    core::Track piece = track;
    piece.bow = 0;
    for (std::size_t i = 1; i < path.size(); ++i) {
        if (path[i - 1] == path[i]) continue;
        piece.a = path[i - 1];
        piece.b = path[i];
        pieces.push_back(piece);
        piece.id = 0;
    }
    return pieces;
}

// How large the corners of a bump are that is `gap` wide and up to `high` high. Round ones are as large as they can be:
// the bump turns round in half a circle.
double cornerSize(Corners corners, double gap, double high) {
    if (corners == Corners::Square) return 0;
    return std::min(gap / 2, corners == Corners::Round ? high / 2 : high / 4);
}

// The shape of the bumps: how high, their corners, and for round ones how far each of these turns. Every bump adds
// `each` to the way. One that adds less than four quarter circles do is a gentle wave: arcs of the same radius that
// turn by less than a right angle (4 r (a - sin a) longer than the straight way).
struct Bump {
    double height = 0, cut = 0, turn = kQuarter;
};
Bump bumpFor(Corners corners, double each, double gap, double high) {
    Bump bump;
    bump.cut = cornerSize(corners, gap, high);
    const double shorter = 4 * cornerSaving(corners);
    bump.height = (each + shorter * bump.cut) / 2;
    if (bump.height >= 2 * bump.cut) return bump;
    if (corners == Corners::Round) {
        double low = 0, up = kQuarter;
        for (int i = 0; i < 60; ++i) {
            const double middle = (low + up) / 2;
            (4 * bump.cut * (middle - std::sin(middle)) < each ? low : up) = middle;
        }
        bump.turn = up;
        bump.height = 2 * bump.cut * (1 - std::cos(up));
    } else {
        // Corners as large as a bump of that length can have.
        bump.cut = each / (4 - shorter);
        bump.height = 2 * bump.cut;
    }
    return bump;
}

// A row of round bumps laid as straight tracks and arcs, from `begin` to `end`, the first bump rising at
// `first`; `off`: how far above the line the track runs all the way (for the two of a pair), its arcs round the same
// centres. `at` gives the point of the board for a distance along the line and a height over it.
template <typename At>
std::vector<core::Track> roundBumps(const core::Track& like, Point begin, Point end, int bumps, double first, double gap, const Bump& bump, double off, At at) {
    std::vector<core::Track> pieces;
    core::Track piece = like;
    Point last = begin;
    const auto near = [](Point a, Point b) { return std::abs(a.x - b.x) <= 4 && std::abs(a.y - b.y) <= 4; };
    const auto line = [&](Point to) {
        if (near(last, to)) return;   // where two arcs meet there is only rounding between them
        piece.a = last;
        piece.b = last = to;
        piece.bow = 0;
        pieces.push_back(piece);
        piece.id = 0;
    };
    const auto arc = [&](double along, double up, double fromAngle, double toAngle) {
        const double radius = toAngle > fromAngle ? bump.cut - off : bump.cut + off;
        const auto point = [&](double angle) { return at(along + radius * std::cos(angle), up + radius * std::sin(angle)); };
        line(point(fromAngle));
        const Point to = point(toAngle);
        if (near(last, to)) return;
        piece.a = last;
        piece.b = to;
        piece.bow = core::arcBow(last, to, point((fromAngle + toAngle) / 2));
        last = to;
        pieces.push_back(piece);
        piece.id = 0;
    };
    const double r = bump.cut, up = bump.height, q = kQuarter;
    for (int i = 0; i < bumps; ++i) {
        const double start = first + i * 2 * gap;
        if (bump.turn < q) {
            const double middle = start + gap / 2, reach = 2 * r * std::sin(bump.turn);
            arc(middle - reach, r, -q, -q + bump.turn);
            arc(middle, up - r, q + bump.turn, q - bump.turn);
            arc(middle + reach, r, -q - bump.turn, -q);
        } else {
            arc(start - r, r, -q, 0);                   // up from the track
            arc(start + r, up - r, 2 * q, q);           // over to the top
            arc(start + gap - r, up - r, q, 0);         // down again
            arc(start + gap + r, r, 2 * q, 3 * q);      // back on to the track
        }
    }
    line(end);
    if (!pieces.empty()) pieces.back().b = end;
    return pieces;
}

// The corners of a row of square or cut bumps, one after the other.
template <typename Put>
void cornered(int bumps, double first, double gap, const Bump& bump, Put put) {
    const double cut = bump.cut, height = bump.height;
    for (int i = 0; i < bumps; ++i) {
        const double start = first + i * 2 * gap;
        if (cut > 0) {
            put(start - cut, 0);
            put(start, cut);
            put(start, height - cut);
            put(start + cut, height);
            put(start + gap - cut, height);
            put(start + gap, height - cut);
            put(start + gap, cut);
            put(start + gap + cut, 0);
        } else {
            put(start, 0);
            put(start, height);
            put(start + gap, height);
            put(start + gap, 0);
        }
    }
}

// Whether a piece keeps the rules, along its arc when it is one.
bool pieceIsClear(const ClearanceCheck& check, const core::Track& piece) {
    const std::vector<Point> way = core::trackPoints(piece);
    for (std::size_t i = 1; i < way.size(); ++i) {
        if (!(way[i - 1] == way[i]) && !check.track(piece.net, piece.layer, way[i - 1], way[i], piece.width)) return false;
    }
    return true;
}

// Whether a piece of a meander keeps away from the other tracks of its own net: a bump that touched one would be a way
// round the meander, and the net no longer than before. Tracks that meet it end to end are its neighbours.
bool clearOfItsNet(const core::Board& board, const core::Track& piece) {
    const double own = static_cast<double>(board.clearanceOf(piece.net));
    const std::vector<Point> way = core::trackPoints(piece);
    for (const core::Track& other : board.tracks) {
        if (other.net != piece.net || other.layer != piece.layer) continue;
        if (other.a == piece.a || other.a == piece.b || other.b == piece.a || other.b == piece.b) continue;
        const std::vector<Point> along = core::trackPoints(other);
        for (std::size_t i = 1; i < way.size(); ++i) {
            const core::Shape shape = core::Shape::capsule(core::toVec(way[i - 1]), core::toVec(way[i]), static_cast<double>(piece.width) / 2);
            for (std::size_t k = 1; k < along.size(); ++k) {
                if (core::distance(shape, core::Shape::capsule(core::toVec(along[k - 1]), core::toVec(along[k]), static_cast<double>(other.width) / 2)) < own) return false;
            }
        }
    }
    return true;
}

// Makes room for the bumps of a meander on a board without its track: a line across all of them rises from the
// track to their tops in steps smaller than the distance it keeps, and takes what lies in its way along before
// it - a bump cannot be driven through a track, but the track can be lifted over it. `line` gives the line at a
// height. False when something in the way cannot be pushed, or the new pieces have no room even then.
template <typename Line>
bool pushAside(core::Board& board, const std::vector<core::Track>& pieces, double top, Line line, int& pushed) {
    if (pieces.empty()) return false;
    core::Track like = pieces.front();
    like.id = 0;
    like.bow = 0;
    const double step = 0.8 * static_cast<double>(like.width + board.clearanceOf(like.net));
    core::Board after = board;
    int moved = 0;
    const auto [left, right] = line(0);
    std::vector<core::Track> frame;   // the line where it was, with its way up at both ends: what was lifted must not slip back under it
    const auto isFrame = [&](const core::Track& track) {
        for (const core::Track& piece : frame) {
            if (track.net == piece.net && track.layer == piece.layer && ((track.a == piece.a && track.b == piece.b) || (track.a == piece.b && track.b == piece.a))) return true;
        }
        return false;
    };
    for (double up = 0;; up = std::min(top, up + step)) {
        const auto [from, to] = line(up);
        if (!trackIsClear(after, like.net, like.layer, from, to, like.width)) {
            core::Board with = after;
            with.tracks.insert(with.tracks.end(), frame.begin(), frame.end());
            Shove shove = shoveTracks(with, like.net, like.layer, from, to, like.width);
            if (!shove.ok) return false;
            std::erase_if(shove.tracks, isFrame);
            after.tracks = shove.tracks;
            after.vias = shove.vias;
            moved += shove.moved;
        }
        frame.clear();
        for (const auto& [a, b] : {std::pair{from, to}, std::pair{left, from}, std::pair{right, to}}) {
            if (a == b) continue;
            like.a = a;
            like.b = b;
            frame.push_back(like);
        }
        if (up >= top) break;
    }
    {
        const ClearanceCheck check(after);
        for (const core::Track& piece : pieces) {
            if (!pieceIsClear(check, piece)) return false;
        }
    }
    board = std::move(after);
    pushed = moved;
    return true;
}

}  // namespace

TuneResult tuneLength(core::Board& board, int index, Coord target, Coord amplitude, Coord spacing, Corners corners) {
    return tuneLengthAt(board, index, target, amplitude, spacing, corners, 0, -1);
}

TuneResult tuneLengthAt(core::Board& board, int index, Coord target, Coord amplitude, Coord spacing, Corners corners, int onSide, double around0, bool shove) {
    TuneResult result;
    if (index < 0 || index >= static_cast<int>(board.tracks.size())) {
        result.reason = "there is no such track";
        return result;
    }
    const core::Track track = board.tracks[static_cast<std::size_t>(index)];
    const double now = core::netLength(board, track.net);
    result.lengthMm = now / 1e6;
    if (track.bow != 0) {
        result.reason = "the track is an arc: pick a straight one";
        return result;
    }
    const double extra = static_cast<double>(target) - now;
    if (extra < 1'000) {
        result.reason = "the net is as long as asked for already";
        return result;
    }
    const double dx = static_cast<double>(track.b.x - track.a.x), dy = static_cast<double>(track.b.y - track.a.y);
    const double length = std::hypot(dx, dy);
    const double gap = static_cast<double>(spacing > 0 ? spacing : std::max<Coord>(3 * track.width, track.width + 2 * board.clearanceOf(track.net)));
    const double high = static_cast<double>(std::max<Coord>(amplitude, track.width));
    // Each bump stands on a piece of the track one gap long, with a gap before the next, and adds twice its height.
    // A corner cut at 45 degrees takes `cut` off both of its sides and lays a slanted piece in their
    // place: each of the four corners of a bump makes the way shorter by (2 - sqrt 2) * cut.
    // A round corner of that size is a quarter circle, an arc: shorter than the square one by (2 - pi / 2) * cut.
    const double shorter = 4 * cornerSaving(corners);
    const int bumps = static_cast<int>(std::ceil(extra / (2 * high - shorter * cornerSize(corners, gap, high))));
    const double needed = (2 * bumps + 1) * gap;
    if (length < needed) {
        const int room = std::max(0, static_cast<int>((length / gap - 1) / 2));
        result.reason = "the track is too short for the meander: it holds " + std::to_string(room) + " bumps, which adds " +
                        std::to_string(room * 2 * high / 1e6).substr(0, 5) + " mm at most; pick a longer track or a larger height";
        return result;
    }
    const Bump bump = bumpFor(corners, extra / bumps, gap, high);
    const double cut = bump.cut, height = bump.height;
    const double ux = dx / length, uy = dy / length;
    const auto build = [&](double side) {
        // side: +1 to the left of the direction of the track, -1 to the right.
        const double nx = -uy * side, ny = ux * side;
        // Around the point asked for (the middle of the track when none), as far as the track reaches.
        const double middle = around0 >= 0 ? std::clamp(around0, needed / 2, length - needed / 2) : length / 2;
        const double first = middle - needed / 2 + gap;
        const auto at = [&](double along, double up) {
            return Point{track.a.x + static_cast<Coord>(std::llround(ux * along + nx * up)), track.a.y + static_cast<Coord>(std::llround(uy * along + ny * up))};
        };
        if (corners == Corners::Round) return roundBumps(track, track.a, track.b, bumps, first, gap, bump, 0, at);
        std::vector<Point> path = {track.a};
        cornered(bumps, first, gap, bump, [&](double along, double up) { path.push_back(at(along, up)); });
        path.push_back(track.b);
        return piecesOf(track, path);
    };
    // The side that has room; the track itself is taken out while its replacement is looked at.
    core::Board without = board;
    without.tracks.erase(without.tracks.begin() + index);
    const ClearanceCheck check(without);
    // First a side with room as it is; then, when asked, one where the others can be pushed aside.
    for (const auto& [side, push] : {std::pair{1.0, false}, std::pair{-1.0, false}, std::pair{1.0, true}, std::pair{-1.0, true}}) {
        if ((onSide != 0 && side != static_cast<double>(onSide)) || (push && !shove)) continue;
        const std::vector<core::Track> pieces = build(side);
        core::Board around = without;
        bool clear = std::all_of(pieces.begin(), pieces.end(), [&](const core::Track& piece) { return pieceIsClear(check, piece); });
        int pushed = 0;
        if (!clear && push) {
            const double middle = around0 >= 0 ? std::clamp(around0, needed / 2, length - needed / 2) : length / 2;
            clear = pushAside(around, pieces, height, [&](double up) {
                const auto at = [&](double along) {
                    return Point{track.a.x + static_cast<Coord>(std::llround(ux * along - uy * side * up)), track.a.y + static_cast<Coord>(std::llround(uy * along + ux * side * up))};
                };
                return std::pair{at(middle - needed / 2 + gap - cut), at(middle + needed / 2 - gap + cut)};
            }, pushed);
        }
        // Clear of the other copper of its own net as well.
        if (!clear || !std::all_of(pieces.begin(), pieces.end(), [&](const core::Track& piece) { return clearOfItsNet(without, piece); })) continue;
        board.tracks = around.tracks;
        board.vias = around.vias;
        board.tracks.insert(board.tracks.end(), pieces.begin(), pieces.end());
        result.pushed = pushed;
        result.done = true;
        result.bumps = bumps;
        result.lengthMm = core::netLength(board, track.net) / 1e6;
        return result;
    }
    result.reason = onSide != 0 ? "there is no room for the meander on this side of the track" : "there is no room for the meander on either side of the track";
    return result;
}

namespace {

// The stretch where the track of the other net runs beside a track: parallel, on the same layer, the longest there is.
struct Beside {
    core::DiffPair pair;
    int other = -1;              // the track of the other net
    double from = 0, to = 0;     // along the first track, from its first end
    double across = 0;           // to the other track, signed: positive to the left
    std::string reason;
};
Beside besideOf(const core::Board& board, int index) {
    Beside found;
    const core::Track& first = board.tracks[static_cast<std::size_t>(index)];
    bool inPair = false;
    for (const core::DiffPair& known : core::findDiffPairs(board)) {
        if (known.positive == first.net || known.negative == first.net) found.pair = known, inPair = true;
    }
    if (!inPair) {
        found.reason = "the track is not of a differential pair";
        return found;
    }
    const int otherNet = first.net == found.pair.positive ? found.pair.negative : found.pair.positive;
    const double dx = static_cast<double>(first.b.x - first.a.x), dy = static_cast<double>(first.b.y - first.a.y), length = std::hypot(dx, dy);
    if (length <= 0) {
        found.reason = "the track has no length";
        return found;
    }
    const double ux = dx / length, uy = dy / length, nx = -uy, ny = ux;
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const core::Track& other = board.tracks[i];
        if (other.net != otherNet || other.layer != first.layer || other.teardrop || other.bow != 0) continue;
        const double ox = static_cast<double>(other.b.x - other.a.x), oy = static_cast<double>(other.b.y - other.a.y), span = std::hypot(ox, oy);
        if (span <= 0 || std::abs(ux * oy - uy * ox) / span > 1e-6) continue;   // not parallel
        const double side = static_cast<double>(other.a.x - first.a.x) * nx + static_cast<double>(other.a.y - first.a.y) * ny;
        const double between = std::abs(side) - static_cast<double>(first.width + other.width) / 2;
        if (between < 0 || between > static_cast<double>(std::max<Coord>(3 * board.clearanceBetween(first.net, otherNet), core::fromMm(0.6)))) continue;
        const double a = static_cast<double>(other.a.x - first.a.x) * ux + static_cast<double>(other.a.y - first.a.y) * uy;
        const double b = static_cast<double>(other.b.x - first.a.x) * ux + static_cast<double>(other.b.y - first.a.y) * uy;
        const double low = std::max(0.0, std::min(a, b)), high = std::min(length, std::max(a, b));
        if (high - low > found.to - found.from) found.other = static_cast<int>(i), found.from = low, found.to = high, found.across = side;
    }
    if (found.other < 0) found.reason = "no track of the other net of the pair runs beside it";
    return found;
}

}  // namespace

int pairPartner(const core::Board& board, int track) {
    if (track < 0 || track >= static_cast<int>(board.tracks.size()) || board.tracks[static_cast<std::size_t>(track)].bow != 0) return -1;
    return besideOf(board, track).other;
}

TuneResult tunePairLength(core::Board& board, int index, Coord target, Coord amplitude, Coord spacing, Corners corners) {
    TuneResult first = tunePairLengthAt(board, index, target, amplitude, spacing, corners, 0, -1);
    if (first.done || index < 0 || index >= static_cast<int>(board.tracks.size()) || board.tracks[static_cast<std::size_t>(index)].bow != 0) return first;
    const Beside beside = besideOf(board, index);
    if (beside.other < 0) return first;
    const auto length = [&](const core::Board& on) { return (core::netLength(on, beside.pair.positive) + core::netLength(on, beside.pair.negative)) / 2; };
    if (static_cast<double>(target) - length(board) < 1'000) return first;
    // Shared out: one stretch after another, the longest first, takes as much of what is missing as it holds.
    core::Board tried = board;
    const int net = board.tracks[static_cast<std::size_t>(index)].net;
    int bumps = 0;
    for (int round = 0; round < 8; ++round) {
        const double now = length(tried);
        if (static_cast<double>(target) - now < 1'000) {
            board = std::move(tried);
            TuneResult result;
            result.done = true;
            result.bumps = bumps;
            result.lengthMm = now / 1e6;
            return result;
        }
        std::vector<std::pair<double, int>> stretches;
        for (std::size_t i = 0; i < tried.tracks.size(); ++i) {
            const core::Track& track = tried.tracks[i];
            if (track.net != net || track.teardrop || track.locked || track.bow != 0 || track.a == track.b) continue;
            const Beside there = besideOf(tried, static_cast<int>(i));
            if (there.other >= 0 && there.to - there.from > 1e6) stretches.push_back({there.to - there.from, static_cast<int>(i)});
        }
        std::sort(stretches.begin(), stretches.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        if (stretches.size() > 6) stretches.resize(6);
        bool folded = false;
        double most = 0;
        core::Board best;
        int bestBumps = 0;
        for (const auto& [span, at] : stretches) {
            const double missing = static_cast<double>(target) - now;
            for (const double share : {1.0, 0.75, 0.5, 0.35, 0.25, 0.15}) {
                if (missing * share <= most || missing * share < 1'000) break;
                core::Board next = tried;
                const TuneResult tuned = tunePairLengthAt(next, at, static_cast<Coord>(std::llround(now + missing * share)), amplitude, spacing, corners, 0, -1);
                if (!tuned.done) continue;
                most = missing * share;
                best = std::move(next);
                bestBumps = tuned.bumps;
                folded = true;
                break;
            }
        }
        if (!folded) return first;
        tried = std::move(best);
        bumps += bestBumps;
    }
    return first;
}

TuneResult tunePairLengthAt(core::Board& board, int index, Coord target, Coord amplitude, Coord spacing, Corners corners, int onSide, double around, bool shove) {
    TuneResult result;
    if (index < 0 || index >= static_cast<int>(board.tracks.size())) {
        result.reason = "there is no such track";
        return result;
    }
    const core::Track first = board.tracks[static_cast<std::size_t>(index)];
    if (first.bow != 0) {
        result.reason = "the track is an arc: pick a straight one";
        return result;
    }
    const Beside beside = besideOf(board, index);
    if (beside.other < 0) {
        result.reason = beside.reason;
        return result;
    }
    const core::DiffPair pair = beside.pair;
    const int otherNet = first.net == pair.positive ? pair.negative : pair.positive;
    const double dx = static_cast<double>(first.b.x - first.a.x), dy = static_cast<double>(first.b.y - first.a.y), length = std::hypot(dx, dy);
    const double ux = dx / length, uy = dy / length, nx = -uy, ny = ux;
    const int partner = beside.other;
    const double from = beside.from, to = beside.to, across = beside.across;
    const core::Track second = board.tracks[static_cast<std::size_t>(partner)];
    const double before = (core::netLength(board, pair.positive) + core::netLength(board, pair.negative)) / 2;
    result.lengthMm = before / 1e6;
    const double extra = static_cast<double>(target) - before;
    if (extra < 1'000) {
        result.reason = "the pair is as long as asked for already";
        return result;
    }
    if (first.width != second.width) {
        result.reason = "the two tracks are not equally wide";
        return result;
    }
    // From the line between them to the middle of each track.
    const double half = std::abs(across) / 2;
    const double fat = 2 * half + static_cast<double>(first.width);
    const double gap = static_cast<double>(spacing > 0 ? spacing : static_cast<Coord>(std::llround(fat + static_cast<double>(board.clearanceOf(first.net)) + static_cast<double>(first.width))));
    if (gap < fat + static_cast<double>(board.clearanceBetween(first.net, otherNet))) {
        result.reason = "the bumps must be as wide as both tracks with their gap and the clearance";
        return result;
    }
    const double high = static_cast<double>(std::max<Coord>(amplitude, static_cast<Coord>(std::llround(2 * fat))));
    const double shorter = 4 * cornerSaving(corners);
    const int bumps = static_cast<int>(std::ceil(extra / (2 * high - shorter * cornerSize(corners, gap, high))));
    const double needed = (2 * bumps + 1) * gap;
    const double stretch = to - from;
    if (stretch < needed) {
        const int room = std::max(0, static_cast<int>((stretch / gap - 1) / 2));
        result.reason = "the stretch where the two run side by side is too short: it holds " + std::to_string(room) + " bumps, which adds " +
                        std::to_string(room * 2 * high / 1e6).substr(0, 5) + " mm at most; pick a longer stretch or a larger height";
        return result;
    }
    const Bump bump = bumpFor(corners, extra / bumps, gap, high);
    const double cut = bump.cut, height = bump.height;
    // Points of the line between the two, by how far along the first track and how far up from the line.
    const double mx = nx * across / 2, my = ny * across / 2;
    const auto centre = [&](double along, double up, double side) {
        return Point{first.a.x + static_cast<Coord>(std::llround(ux * along + mx + nx * up * side)), first.a.y + static_cast<Coord>(std::llround(uy * along + my + ny * up * side))};
    };
    // Around the point asked for, as far as the stretch reaches.
    const double start = (around >= 0 ? std::clamp(around, from + needed / 2, to - needed / 2) : (from + to) / 2) - needed / 2 + gap;
    const auto build = [&](double side) {
        std::vector<Point> path = {centre(from, 0, side)};
        cornered(bumps, start, gap, bump, [&](double along, double up) { path.push_back(centre(along, up, side)); });
        path.push_back(centre(to, 0, side));
        return path;
    };
    core::Board without = board;
    for (const int gone : {std::max(index, partner), std::min(index, partner)}) without.tracks.erase(without.tracks.begin() + gone);
    std::string trouble = onSide != 0 ? "there is no room for the meander of the pair on this side" : "there is no room for the meander of the pair on either side";
    for (const auto& [side, push] : {std::pair{1.0, false}, std::pair{-1.0, false}, std::pair{1.0, true}, std::pair{-1.0, true}}) {
        if ((onSide != 0 && side != static_cast<double>(onSide)) || (push && !shove)) continue;
        core::PairPaths paths;
        try {
            if (corners != Corners::Round) paths = core::offsetPair(build(side), static_cast<Coord>(std::llround(half)));
        } catch (const std::invalid_argument&) {
            trouble = "the two tracks cannot turn so tightly: give the bumps more height or width";
            continue;
        }
        // The first track is on the side of the line it was on; the left of the line looks the way the first track runs.
        const bool firstLeft = across < 0;
        const std::vector<Point>& mine = firstLeft ? paths.left : paths.right;
        const std::vector<Point>& theirs = firstLeft ? paths.right : paths.left;
        // Each track: from its own start to the meander, the meander, on to its own end.
        const auto laid = [&](const core::Track& track, const std::vector<Point>& path, double off) {
            const double sa = static_cast<double>(track.a.x - first.a.x) * ux + static_cast<double>(track.a.y - first.a.y) * uy;
            const double sb = static_cast<double>(track.b.x - first.a.x) * ux + static_cast<double>(track.b.y - first.a.y) * uy;
            const Point low = sa <= sb ? track.a : track.b, highEnd = sa <= sb ? track.b : track.a;
            if (corners == Corners::Round) {
                return roundBumps(track, low, highEnd, bumps, start, gap, bump, off, [&](double along, double up) { return centre(along, up, side); });
            }
            std::vector<Point> points = {low};
            points.insert(points.end(), path.begin(), path.end());
            points.push_back(highEnd);
            return piecesOf(track, points);
        };
        const std::vector<core::Track> newFirst = laid(first, mine, -across / 2 * side), newSecond = laid(second, theirs, across / 2 * side);
        bool clear = true;
        core::Board room = without;
        int pushed = 0;
        if (push) {
            std::vector<core::Track> all = newFirst;
            all.insert(all.end(), newSecond.begin(), newSecond.end());
            const double middle = around >= 0 ? std::clamp(around, from + needed / 2, to - needed / 2) : (from + to) / 2;
            // The top of the outer track: where the slanted corners of a bump meet, it stands a little over the height.
            double top = height + half;
            for (const core::Track& piece : all) {
                const double up = (static_cast<double>(piece.b.x - first.a.x) - mx) * nx + (static_cast<double>(piece.b.y - first.a.y) - my) * ny;
                top = std::max(top, up * side);
            }
            clear = pushAside(room, all, top, [&](double up) {
                return std::pair{centre(middle - needed / 2 + gap - half - cut, up, side), centre(middle + needed / 2 - gap + half + cut, up, side)};
            }, pushed);
        }
        const ClearanceCheck check(room);
        for (const std::vector<core::Track>* pieces : {&newFirst, &newSecond}) {
            // Against everything but the pair's own new copper, which is laid at its gap.
            clear = clear && std::all_of(pieces->begin(), pieces->end(), [&](const core::Track& piece) { return pieceIsClear(check, piece) && clearOfItsNet(without, piece); });
        }
        if (!clear) continue;
        board.tracks = room.tracks;
        board.vias = room.vias;
        result.pushed = pushed;
        board.tracks.insert(board.tracks.end(), newFirst.begin(), newFirst.end());
        board.tracks.insert(board.tracks.end(), newSecond.begin(), newSecond.end());
        result.done = true;
        result.bumps = bumps;
        result.lengthMm = (core::netLength(board, pair.positive) + core::netLength(board, pair.negative)) / 2 / 1e6;
        return result;
    }
    result.reason = trouble;
    return result;
}

namespace {

// How much longer a meander can make a straight track at most: as tuneLength() counts it.
double foldRoom(const core::Board& board, const core::Track& track, Coord amplitude, Corners corners) {
    const double length = std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
    const double gap = static_cast<double>(std::max<Coord>(3 * track.width, track.width + 2 * board.clearanceOf(track.net)));
    const double high = static_cast<double>(std::max<Coord>(amplitude, track.width));
    const double cut = cornerSize(corners, gap, high);
    const int bumps = std::max(0, static_cast<int>((length / gap - 1) / 2));
    return bumps * (2 * high - 4 * cornerSaving(corners) * cut);
}

// The length one track cannot hold is shared out: one track after another, the longest first, is folded
// as far as it has room until the net is as long as asked. All or nothing: `board` is changed only
// when the length is reached. Returns the bumps laid, 0 when it could not be done.
int foldSeveral(core::Board& board, int net, double wanted, Coord tolerance, Coord amplitude, Corners corners, double* reached) {
    core::Board tried = board;
    int bumps = 0;
    for (int round = 0; round < 8; ++round) {
        const double now = core::netLength(tried, net);
        if (wanted - now <= static_cast<double>(tolerance)) {
            board = std::move(tried);
            if (reached) *reached = now;
            return bumps;
        }
        // The straight track with the most room that can still be folded.
        std::vector<std::pair<double, int>> tracks;
        for (std::size_t i = 0; i < tried.tracks.size(); ++i) {
            const core::Track& track = tried.tracks[i];
            if (track.net != net || track.teardrop || track.locked) continue;
            const double room = foldRoom(tried, track, amplitude, corners);
            if (room > 1'000) tracks.emplace_back(room, static_cast<int>(i));
        }
        std::sort(tracks.begin(), tracks.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        if (tracks.size() > 6) tracks.resize(6);
        bool folded = false;
        for (const auto& [room, index] : tracks) {
            // As much of what is missing as this track holds; a hair less than its room, so that rounding does not ask for one bump more.
            const double share = std::min(wanted - now, room * 0.98);
            core::Board next = tried;
            const TuneResult tuned = tuneLength(next, index, static_cast<Coord>(std::llround(now + share)), amplitude, 0, corners);
            if (tuned.done) {
                tried = std::move(next);
                bumps += tuned.bumps;
                folded = true;
                break;
            }
        }
        if (!folded) return 0;
    }
    return 0;
}

}  // namespace

MatchResult matchLengths(core::Board& board, const std::vector<int>& nets, Coord tolerance, Coord target, Coord amplitude, Corners corners) {
    MatchResult result;
    double longest = static_cast<double>(target);
    for (int net : nets) longest = std::max(longest, core::netLength(board, net));
    result.targetMm = longest / 1e6;
    for (int net : nets) {
        MatchResult::Net entry;
        entry.net = net;
        const double before = core::netLength(board, net);
        entry.beforeMm = entry.lengthMm = before / 1e6;
        if (before <= 0) {
            entry.reason = "the net has no tracks";
            ++result.failed;
        } else if (longest - before <= static_cast<double>(tolerance)) {
            entry.done = true;
        } else {
            // Its straight tracks, the longest first: the first that has room for the meander takes it.
            std::vector<std::pair<double, int>> tracks;
            for (std::size_t i = 0; i < board.tracks.size(); ++i) {
                const core::Track& track = board.tracks[i];
                if (track.net != net || track.teardrop || track.locked || track.bow != 0) continue;
                tracks.emplace_back(std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y)), static_cast<int>(i));
            }
            std::sort(tracks.begin(), tracks.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            if (tracks.size() > 6) tracks.resize(6);
            entry.reason = "the net has no track that may be folded";
            for (const auto& [length, index] : tracks) {
                core::Board tried = board;
                const TuneResult tuned = tuneLength(tried, index, static_cast<Coord>(std::llround(longest)), amplitude, 0, corners);
                if (tuned.done) {
                    board = std::move(tried);
                    entry.done = true;
                    entry.lengthMm = tuned.lengthMm;
                    entry.bumps = tuned.bumps;
                    entry.reason.clear();
                    break;
                }
                entry.reason = tuned.reason;
            }
            if (!entry.done) {
                // No one track holds it all: several share it.
                double reached = before;
                const int bumps = foldSeveral(board, net, longest, tolerance, amplitude, corners, &reached);
                if (bumps > 0) {
                    entry.done = true;
                    entry.lengthMm = reached / 1e6;
                    entry.bumps = bumps;
                    entry.reason.clear();
                }
            }
            entry.done ? ++result.tuned : ++result.failed;
        }
        result.nets.push_back(entry);
    }
    return result;
}

}  // namespace ctrlboard::route
