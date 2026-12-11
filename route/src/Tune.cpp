#include "ctrlboard/route/Tune.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "ctrlboard/core/Length.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using core::Coord;
using core::Point;

namespace {

const int kArcPieces = 6;  // straight pieces of a round corner

// What a corner of size 1 takes off the way of a square one.
double cornerSaving(Corners corners) {
    if (corners == Corners::Cut) return 2 - std::sqrt(2.0);
    if (corners == Corners::Round) return 2 - 2 * kArcPieces * std::sin(3.14159265358979323846 / (4 * kArcPieces));
    return 0;
}

}  // namespace

TuneResult tuneLength(core::Board& board, int index, Coord target, Coord amplitude, Coord spacing, Corners corners) {
    TuneResult result;
    if (index < 0 || index >= static_cast<int>(board.tracks.size())) {
        result.reason = "there is no such track";
        return result;
    }
    const core::Track track = board.tracks[static_cast<std::size_t>(index)];
    const double now = core::netLength(board, track.net);
    result.lengthMm = now / 1e6;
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
    // A round corner of that size is a quarter circle laid as kArcPieces chords: shorter than the square one by
    // (2 - 2 n sin(pi / 4n)) * cut.
    const double shorter = 4 * cornerSaving(corners);
    double cut = corners != Corners::Square ? std::min(gap / 2, high / 4) : 0;
    const int bumps = static_cast<int>(std::ceil(extra / (2 * high - shorter * cut)));
    const double needed = (2 * bumps + 1) * gap;
    if (length < needed) {
        const int room = std::max(0, static_cast<int>((length / gap - 1) / 2));
        result.reason = "the track is too short for the meander: it holds " + std::to_string(room) + " bumps, which adds " +
                        std::to_string(room * 2 * high / 1e6).substr(0, 5) + " mm at most; pick a longer track or a larger height";
        return result;
    }
    double height = (extra / bumps + shorter * cut) / 2;
    if (height < 2 * cut) {
        // Bumps too low for corners of that size: smaller ones, as large as a bump of that length can have.
        cut = extra / bumps / (4 - shorter);
        height = 2 * cut;
    }
    const double ux = dx / length, uy = dy / length;
    const auto build = [&](double side) {
        // side: +1 to the left of the direction of the track, -1 to the right.
        const double nx = -uy * side, ny = ux * side;
        const double first = (length - needed) / 2 + gap;
        std::vector<Point> path = {track.a};
        const auto put = [&](double along, double up) {
            path.push_back({track.a.x + static_cast<Coord>(std::llround(ux * along + nx * up)), track.a.y + static_cast<Coord>(std::llround(uy * along + ny * up))});
        };
        // A quarter circle from (fromAlong, fromUp) round the centre to its end, the first point left out.
        const auto arc = [&](double centreAlong, double centreUp, double fromAngle, double toAngle) {
            for (int piece = 1; piece <= kArcPieces; ++piece) {
                const double angle = fromAngle + (toAngle - fromAngle) * piece / kArcPieces;
                put(centreAlong + cut * std::cos(angle), centreUp + cut * std::sin(angle));
            }
        };
        const double quarter = 3.14159265358979323846 / 2;
        for (int i = 0; i < bumps; ++i) {
            const double start = first + i * 2 * gap;
            if (cut > 0 && corners == Corners::Round) {
                put(start - cut, 0);
                arc(start - cut, cut, -quarter, 0);                       // up from the track
                put(start, height - cut);
                arc(start + cut, height - cut, 2 * quarter, quarter);     // over to the top
                put(start + gap - cut, height);
                arc(start + gap - cut, height - cut, quarter, 0);         // down again
                put(start + gap, cut);
                arc(start + gap + cut, cut, 2 * quarter, 3 * quarter);    // back on to the track
            } else if (cut > 0) {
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
        path.push_back(track.b);
        return path;
    };
    // The side that has room; the track itself is taken out while its replacement is looked at.
    core::Board without = board;
    without.tracks.erase(without.tracks.begin() + index);
    for (const double side : {1.0, -1.0}) {
        const std::vector<Point> path = build(side);
        bool clear = true;
        for (std::size_t i = 1; i < path.size() && clear; ++i) {
            clear = path[i - 1] == path[i] || trackIsClear(without, track.net, track.layer, path[i - 1], path[i]);
        }
        // Clear of the other copper of its own net as well: a bump that touched another track of the net
        // would be a way round the meander, and the net no longer than before. Tracks that meet a piece
        // end to end are its neighbours.
        const double own = static_cast<double>(board.clearanceOf(track.net));
        for (std::size_t i = 1; i < path.size() && clear; ++i) {
            if (path[i - 1] == path[i]) continue;
            const core::Shape piece = core::Shape::capsule(core::toVec(path[i - 1]), core::toVec(path[i]), static_cast<double>(track.width) / 2);
            for (const core::Track& other : without.tracks) {
                if (other.net != track.net || other.layer != track.layer) continue;
                if (other.a == path[i - 1] || other.a == path[i] || other.b == path[i - 1] || other.b == path[i]) continue;
                if (core::distance(piece, core::Shape::capsule(core::toVec(other.a), core::toVec(other.b), static_cast<double>(other.width) / 2)) < own) {
                    clear = false;
                    break;
                }
            }
        }
        if (!clear) continue;
        core::Track piece = track;
        board.tracks.erase(board.tracks.begin() + index);
        for (std::size_t i = 1; i < path.size(); ++i) {
            if (path[i - 1] == path[i]) continue;
            piece.a = path[i - 1];
            piece.b = path[i];
            board.tracks.push_back(piece);
        }
        result.done = true;
        result.bumps = bumps;
        result.lengthMm = core::netLength(board, track.net) / 1e6;
        return result;
    }
    result.reason = "there is no room for the meander on either side of the track";
    return result;
}

namespace {

// How much longer a meander can make a straight track at most: as tuneLength() counts it.
double foldRoom(const core::Board& board, const core::Track& track, Coord amplitude, Corners corners) {
    const double length = std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
    const double gap = static_cast<double>(std::max<Coord>(3 * track.width, track.width + 2 * board.clearanceOf(track.net)));
    const double high = static_cast<double>(std::max<Coord>(amplitude, track.width));
    const double cut = corners != Corners::Square ? std::min(gap / 2, high / 4) : 0;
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
                if (track.net != net || track.teardrop || track.locked) continue;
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
