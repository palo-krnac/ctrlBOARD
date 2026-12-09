#include "ctrlboard/route/Tune.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "ctrlboard/core/Length.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using core::Coord;
using core::Point;

TuneResult tuneLength(core::Board& board, int index, Coord target, Coord amplitude, Coord spacing, bool cutCorners) {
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
    const double shorter = 4 * (2 - std::sqrt(2.0));
    double cut = cutCorners ? std::min(gap / 2, high / 4) : 0;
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

MatchResult matchLengths(core::Board& board, const std::vector<int>& nets, Coord tolerance, Coord target, Coord amplitude, bool cutCorners) {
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
                const TuneResult tuned = tuneLength(tried, index, static_cast<Coord>(std::llround(longest)), amplitude, 0, cutCorners);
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
            entry.done ? ++result.tuned : ++result.failed;
        }
        result.nets.push_back(entry);
    }
    return result;
}

}  // namespace ctrlboard::route
