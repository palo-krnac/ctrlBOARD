#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/route/Router.h"
#include "ctrlboard/route/Walk.h"

namespace ctrlboard::route {

using namespace ctrlboard::core;

int roundCorners(Board& board, const std::vector<std::size_t>& tracks, Coord radius) {
    if (radius <= 0) return 0;
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kStep = 15.0 * kPi / 180.0;   // one piece of the arc for every 15 degrees of turn at most
    // The tracks to round, by net: each net is worked against the others as they are then.
    std::map<int, std::vector<Track>> byNet;
    std::vector<Track> rest;
    std::set<std::size_t> chosen(tracks.begin(), tracks.end());
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        if (chosen.count(i) && !board.tracks[i].locked && !board.tracks[i].teardrop) {
            byNet[board.tracks[i].net].push_back(board.tracks[i]);
        } else {
            rest.push_back(board.tracks[i]);
        }
    }
    const auto anchored = [&](int net, Point p) {
        for (const Via& via : board.vias) {
            if (via.position == p) return true;
        }
        for (const Footprint& part : board.footprints) {
            for (const Pad& pad : part.pads) {
                if (pad.net == net && distance(toVec(p), padShape(part, pad)) <= 0) return true;
            }
        }
        return false;
    };
    int rounded = 0;
    std::vector<Track> result = rest;
    for (auto& [net, mine] : byNet) {
        // The board as it is now, without this net's tracks that may change: what the arcs must keep clear of.
        Board others = board;
        others.tracks = result;
        for (const auto& [otherNet, list] : byNet) {
            if (otherNet != net) others.tracks.insert(others.tracks.end(), list.begin(), list.end());
        }
        const ClearanceCheck check(others);
        std::vector<Track> pieces = mine;   // the net's tracks, changed as corners are rounded
        std::vector<bool> arc(pieces.size(), false);
        for (bool again = true; again;) {
            again = false;
            for (std::size_t i = 0; i < pieces.size() && !again; ++i) {
                if (arc[i]) continue;
                for (const bool atB : {false, true}) {
                    const Point corner = atB ? pieces[i].b : pieces[i].a;
                    // Exactly two tracks of the net there - this one and one more of the list - and nothing else.
                    int other = -1, count = 0;
                    for (std::size_t j = 0; j < pieces.size(); ++j) {
                        if (pieces[j].layer == pieces[i].layer && (pieces[j].a == corner || pieces[j].b == corner)) {
                            ++count;
                            if (j != i) other = static_cast<int>(j);
                        }
                    }
                    for (const Track& t : others.tracks) {
                        if (t.net == net && t.layer == pieces[i].layer && (t.a == corner || t.b == corner)) ++count;
                    }
                    if (count != 2 || other < 0 || arc[static_cast<std::size_t>(other)] || pieces[static_cast<std::size_t>(other)].width != pieces[i].width) continue;
                    if (anchored(net, corner)) continue;
                    const Track first = pieces[i], second = pieces[static_cast<std::size_t>(other)];
                    const Point farA = first.a == corner ? first.b : first.a, farB = second.a == corner ? second.b : second.a;
                    const double ax = static_cast<double>(farA.x - corner.x), ay = static_cast<double>(farA.y - corner.y);
                    const double bx = static_cast<double>(farB.x - corner.x), by = static_cast<double>(farB.y - corner.y);
                    const double la = std::hypot(ax, ay), lb = std::hypot(bx, by);
                    if (la < 1000 || lb < 1000) continue;
                    const double ux = ax / la, uy = ay / la, vx = bx / lb, vy = by / lb;
                    const double between = std::acos(std::clamp(ux * vx + uy * vy, -1.0, 1.0));   // the angle inside the corner
                    if (between > kPi - 0.02 || between < 0.2) continue;   // straight on, or turned back on itself
                    // How far from the corner the arc meets each track: at most half of the shorter one.
                    double r = static_cast<double>(radius), along = r / std::tan(between / 2);
                    const double room = std::min(la, lb) / 2;
                    if (along > room) {
                        along = room;
                        r = along * std::tan(between / 2);
                    }
                    if (r < 10'000) continue;   // less than 10 um: not worth it
                    // The middle of the arc lies on the bisector, r / sin(half) from the corner.
                    double mx = ux + vx, my = uy + vy;
                    const double ml = std::hypot(mx, my);
                    mx /= ml, my /= ml;
                    const double reach = r / std::sin(between / 2);
                    const double cx = static_cast<double>(corner.x) + mx * reach, cy = static_cast<double>(corner.y) + my * reach;
                    const Point start{static_cast<Coord>(std::llround(static_cast<double>(corner.x) + ux * along)), static_cast<Coord>(std::llround(static_cast<double>(corner.y) + uy * along))};
                    const Point end{static_cast<Coord>(std::llround(static_cast<double>(corner.x) + vx * along)), static_cast<Coord>(std::llround(static_cast<double>(corner.y) + vy * along))};
                    const double turn = kPi - between;
                    const int steps = std::max(2, static_cast<int>(std::ceil(turn / kStep - 1e-9)));
                    double a0 = std::atan2(static_cast<double>(start.y) - cy, static_cast<double>(start.x) - cx);
                    double a1 = std::atan2(static_cast<double>(end.y) - cy, static_cast<double>(end.x) - cx);
                    double sweep = a1 - a0;
                    while (sweep > kPi) sweep -= 2 * kPi;
                    while (sweep < -kPi) sweep += 2 * kPi;
                    std::vector<Point> way = {start};
                    for (int k = 1; k < steps; ++k) {
                        const double a = a0 + sweep * k / steps;
                        way.push_back({static_cast<Coord>(std::llround(cx + r * std::cos(a))), static_cast<Coord>(std::llround(cy + r * std::sin(a)))});
                    }
                    way.push_back(end);
                    bool clear = true;
                    for (std::size_t k = 1; k < way.size() && clear; ++k) clear = check.track(net, first.layer, way[k - 1], way[k], first.width);
                    if (!clear) continue;
                    // The two tracks end where the arc starts and ends; the arc between them.
                    Track shortFirst = first, shortSecond = second;
                    shortFirst.a = farA, shortFirst.b = start;
                    shortSecond.a = end, shortSecond.b = farB;
                    const std::size_t hi = std::max(i, static_cast<std::size_t>(other)), lo = std::min(i, static_cast<std::size_t>(other));
                    pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(hi));
                    arc.erase(arc.begin() + static_cast<std::ptrdiff_t>(hi));
                    pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(lo));
                    arc.erase(arc.begin() + static_cast<std::ptrdiff_t>(lo));
                    pieces.push_back(shortFirst);
                    arc.push_back(false);
                    pieces.push_back(shortSecond);
                    arc.push_back(false);
                    for (std::size_t k = 1; k < way.size(); ++k) {
                        Track piece = first;
                        piece.a = way[k - 1];
                        piece.b = way[k];
                        pieces.push_back(piece);
                        arc.push_back(true);
                    }
                    ++rounded;
                    again = true;   // the list has changed: look again from the start
                    break;
                }
            }
        }
        mine = pieces;
        result.insert(result.end(), pieces.begin(), pieces.end());
    }
    if (rounded > 0) board.tracks = result;
    return rounded;
}

}  // namespace ctrlboard::route
