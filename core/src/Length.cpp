#include "ctrlboard/core/Length.h"

#include "ctrlboard/core/Copper.h"

#include <algorithm>

#include <cmath>
#include <stdexcept>
#include <map>

namespace ctrlboard::core {

double netLength(const Board& board, int net) {
    double length = 0;
    for (const Track& track : board.tracks) {
        if (track.net == net && !track.teardrop) {
            length += trackLength(track);
        }
    }
    return length;
}

std::vector<DiffPair> findDiffPairs(const Board& board) {
    // The endings of the two halves, the longer ones first so that "DP" is not taken for "P".
    static const std::pair<const char*, const char*> endings[] = {{"_DP", "_DM"}, {"_D+", "_D-"}, {"DP", "DM"}, {"D+", "D-"}, {"_P", "_N"},
                                                                 {"_+", "_-"},   {"+", "-"},     {"P", "N"}};
    const auto upper = [](std::string text) {
        for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return text;
    };
    std::map<std::string, int> byName;
    for (std::size_t net = 1; net < board.nets.size(); ++net) {
        byName[upper(board.nets[net].name)] = static_cast<int>(net);
    }
    std::vector<DiffPair> pairs;
    std::vector<char> taken(board.nets.size(), 0);
    for (std::size_t net = 1; net < board.nets.size(); ++net) {
        if (taken[net]) continue;
        const std::string name = upper(board.nets[net].name);
        for (const auto& [plus, minus] : endings) {
            const std::string ending = plus;
            if (name.size() <= ending.size() || name.compare(name.size() - ending.size(), ending.size(), ending) != 0) {
                continue;
            }
            const std::string stem = name.substr(0, name.size() - ending.size());
            // A bare letter is only an ending after something that is not a letter going on: "CLKP" yes, "STOP" is no pair
            // unless there is a "STON" too, which the lookup below decides.
            const auto other = byName.find(stem + minus);
            if (other == byName.end() || taken[static_cast<std::size_t>(other->second)] || other->second == static_cast<int>(net)) {
                continue;
            }
            DiffPair pair;
            pair.positive = static_cast<int>(net);
            pair.negative = other->second;
            // The shared name as it is written on the board, without the ending and a trailing underscore.
            pair.name = board.nets[net].name.substr(0, stem.size());
            while (!pair.name.empty() && (pair.name.back() == '_' || pair.name.back() == '-')) pair.name.pop_back();
            taken[net] = taken[static_cast<std::size_t>(other->second)] = 1;
            pairs.push_back(pair);
            break;
        }
    }
    return pairs;
}

std::vector<int> lengthGroupNets(const Board& board, const Board::LengthGroup& group) {
    std::vector<int> nets;
    for (std::size_t net = 1; net < board.nets.size(); ++net) {
        for (const std::string& pattern : group.nets) {
            if (matchesPattern(board.nets[net].name, pattern)) {
                nets.push_back(static_cast<int>(net));
                break;
            }
        }
    }
    return nets;
}

LengthGroupState lengthGroupState(const Board& board, const Board::LengthGroup& group) {
    LengthGroupState state;
    for (int net : lengthGroupNets(board, group)) {
        const double length = netLength(board, net);
        if (length > 0) state.nets.push_back({net, length, true});
    }
    if (state.nets.empty()) return state;
    state.reference = static_cast<double>(group.target);
    if (group.target <= 0) {
        for (const LengthGroupState::Net& net : state.nets) state.reference = std::max(state.reference, net.length);
    }
    for (LengthGroupState::Net& net : state.nets) {
        net.fits = std::abs(net.length - state.reference) <= static_cast<double>(group.tolerance) + 1.0;  // a nanometre of rounding
        state.off += net.fits ? 0 : 1;
    }
    return state;
}

namespace {

// The stretch of a track that has another beside it, along the first from its start, and how far apart the two are,
// copper to copper: two straight ones that are parallel, or two arcs round the same centre.
struct Stretch {
    double from = 0, to = 0, between = 0;
};
bool runsBeside(const Track& p, const Track& n, Stretch& stretch) {
    const double half = static_cast<double>(p.width + n.width) / 2;
    TrackArc one, other;
    const bool bent = trackArc(p, one);
    if (bent != trackArc(n, other)) return false;
    if (bent) {
        if (std::hypot(one.centreX - other.centreX, one.centreY - other.centreY) > std::max(2'000.0, 0.02 * one.radius)) return false;
        const double span = std::abs(one.sweep), width = std::abs(other.sweep);
        // The middle of the other arc seen from the middle of this one, in the direction this one runs.
        const double middle = std::remainder(other.start + other.sweep / 2 - one.start - one.sweep / 2, 2 * 3.14159265358979323846) * (one.sweep < 0 ? -1 : 1);
        stretch.from = std::max(0.0, span / 2 + middle - width / 2) * one.radius;
        stretch.to = std::min(span, span / 2 + middle + width / 2) * one.radius;
        stretch.between = std::abs(one.radius - other.radius) - half;
        return true;
    }
    const double px = static_cast<double>(p.b.x - p.a.x), py = static_cast<double>(p.b.y - p.a.y), length = std::hypot(px, py);
    const double nx = static_cast<double>(n.b.x - n.a.x), ny = static_cast<double>(n.b.y - n.a.y), span = std::hypot(nx, ny);
    if (length <= 0 || span <= 0) return false;
    const double ux = px / length, uy = py / length;
    if (std::abs(ux * ny - uy * nx) / span > 0.02) return false;  // not parallel
    const double a = static_cast<double>(n.a.x - p.a.x) * ux + static_cast<double>(n.a.y - p.a.y) * uy;
    const double b = static_cast<double>(n.b.x - p.a.x) * ux + static_cast<double>(n.b.y - p.a.y) * uy;
    stretch.from = std::max(0.0, std::min(a, b));
    stretch.to = std::min(length, std::max(a, b));
    stretch.between = std::abs(static_cast<double>(n.a.x - p.a.x) * -uy + static_cast<double>(n.a.y - p.a.y) * ux) - half;
    return true;
}

// The point so far along a track from its start.
Point pointAlong(const Track& track, double along) {
    TrackArc arc;
    if (trackArc(track, arc)) {
        const double angle = arc.start + (arc.sweep < 0 ? -1 : 1) * along / arc.radius;
        return {static_cast<Coord>(std::llround(arc.centreX + arc.radius * std::cos(angle))), static_cast<Coord>(std::llround(arc.centreY + arc.radius * std::sin(angle)))};
    }
    const double x = static_cast<double>(track.b.x - track.a.x), y = static_cast<double>(track.b.y - track.a.y), length = std::hypot(x, y);
    return {track.a.x + static_cast<Coord>(std::llround(x / length * along)), track.a.y + static_cast<Coord>(std::llround(y / length * along))};
}

}  // namespace

DiffPairCoupling diffPairCoupling(const Board& board, const DiffPair& pair, Coord gap) {
    DiffPairCoupling result;
    if (gap <= 0) return result;
    const double wanted = static_cast<double>(gap), allowed = std::max(10'000.0, wanted / 10), reach = 3 * wanted;
    double furthest = 0;
    // The piece of a track that leaves a pad is not held to the gap: there the two come out of pads
    // that stand as far apart as the part has them, before they close up to the pair.
    std::vector<Shape> pads;
    for (const Footprint& part : board.footprints) {
        for (const Pad& pad : part.pads) {
            if (pad.net == pair.positive || pad.net == pair.negative) pads.push_back(padShape(part, pad));
        }
    }
    const auto leavesPad = [&](const Track& track) {
        for (const Shape& pad : pads) {
            if (distance(toVec(track.a), pad) <= 0 || distance(toVec(track.b), pad) <= 0) return true;
        }
        return false;
    };
    for (const Track& p : board.tracks) {
        if (p.net != pair.positive || p.teardrop || leavesPad(p)) continue;
        if (p.a == p.b) continue;
        for (const Track& n : board.tracks) {
            if (n.net != pair.negative || n.teardrop || n.layer != p.layer || leavesPad(n)) continue;
            Stretch stretch;
            if (!runsBeside(p, n, stretch)) continue;
            const auto [from, to, between] = stretch;
            if (to - from < 1'000) continue;
            if (between > reach) continue;  // they only pass each other at a distance
            result.coupled += to - from;
            if (std::abs(between - wanted) > allowed) {
                result.off += to - from;
                if (std::abs(between - wanted) > furthest) {
                    furthest = std::abs(between - wanted);
                    result.worst = between;
                    result.at = pointAlong(p, (from + to) / 2);
                }
            }
        }
    }
    return result;
}

DiffPairUncoupled diffPairUncoupled(const Board& board, const DiffPair& pair, Coord reach) {
    DiffPairUncoupled result;
    double longest = 0;
    for (const auto& [one, other] : {std::pair{pair.positive, pair.negative}, std::pair{pair.negative, pair.positive}}) {
        double apart = 0;
        for (const Track& p : board.tracks) {
            if (p.net != one || p.teardrop) continue;
            const double length = trackLength(p);
            if (length <= 0) continue;
            // The stretches of p that have the other net beside them, put together.
            std::vector<std::pair<double, double>> beside;
            for (const Track& n : board.tracks) {
                if (n.net != other || n.teardrop || n.layer != p.layer) continue;
                Stretch stretch;
                if (!runsBeside(p, n, stretch) || stretch.between > static_cast<double>(reach)) continue;
                if (stretch.to > stretch.from) beside.push_back({stretch.from, stretch.to});
            }
            std::sort(beside.begin(), beside.end());
            // The gaps between them are apart.
            double reached = 0;
            const auto gapUpTo = [&](double until) {
                if (until - reached > 1'000) {
                    apart += until - reached;
                    if (until - reached > longest) {
                        longest = until - reached;
                        result.at = pointAlong(p, (reached + until) / 2);
                    }
                }
            };
            for (const auto& [from, to] : beside) {
                if (from > reached) gapUpTo(from);
                reached = std::max(reached, to);
            }
            gapUpTo(length);
        }
        result.length = std::max(result.length, apart);
    }
    return result;
}

PairPaths offsetPair(const std::vector<Point>& centre, Coord distance) {
    // The corners of the line: no point twice, none in the middle of a straight run.
    std::vector<Point> line;
    for (const Point& point : centre) {
        if (!line.empty() && line.back() == point) continue;
        if (line.size() >= 2) {
            const Point& a = line[line.size() - 2];
            const Point& b = line.back();
            const double cross = static_cast<double>(b.x - a.x) * static_cast<double>(point.y - b.y) - static_cast<double>(b.y - a.y) * static_cast<double>(point.x - b.x);
            const double dot = static_cast<double>(b.x - a.x) * static_cast<double>(point.x - b.x) + static_cast<double>(b.y - a.y) * static_cast<double>(point.y - b.y);
            if (cross == 0 && dot > 0) {
                line.back() = point;
                continue;
            }
            if (cross == 0) throw std::invalid_argument("the line turns back on itself");
        }
        line.push_back(point);
    }
    if (line.size() < 2) throw std::invalid_argument("the line needs two different points at least");
    if (distance <= 0) throw std::invalid_argument("the two tracks need a distance between them");

    struct Unit { double x, y; };
    std::vector<Unit> along;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double dx = static_cast<double>(line[i].x - line[i - 1].x), dy = static_cast<double>(line[i].y - line[i - 1].y);
        const double length = std::hypot(dx, dy);
        along.push_back({dx / length, dy / length});
    }
    const double d = static_cast<double>(distance);
    const auto side = [&](double sign) {
        std::vector<Point> path;
        for (std::size_t i = 0; i < line.size(); ++i) {
            double ox, oy;
            if (i == 0 || i == line.size() - 1) {
                const Unit& u = along[i == 0 ? 0 : along.size() - 1];
                ox = -u.y * d * sign;   // straight to the side at the two ends
                oy = u.x * d * sign;
            } else {
                // Where the two lines beside the pieces before and after the corner meet.
                const Unit& u = along[i - 1];
                const Unit& v = along[i];
                const double cosine = u.x * v.x + u.y * v.y;
                if (cosine < -0.9) throw std::invalid_argument("a corner of the line is too sharp for two tracks to stay side by side");
                const double nx = -(u.y + v.y), ny = u.x + v.x;   // the normal of the bisector, not yet of unit length
                const double scale = d * sign / (1 + cosine);
                ox = nx * scale;
                oy = ny * scale;
            }
            path.push_back({line[i].x + static_cast<Coord>(std::llround(ox)), line[i].y + static_cast<Coord>(std::llround(oy))});
        }
        // On the inside of a corner a short piece would have to run backwards.
        for (std::size_t i = 1; i < path.size(); ++i) {
            const double dx = static_cast<double>(path[i].x - path[i - 1].x), dy = static_cast<double>(path[i].y - path[i - 1].y);
            if (dx * along[i - 1].x + dy * along[i - 1].y <= 0) throw std::invalid_argument("a piece of the line is too short for the inner track to get round its corners");
        }
        return path;
    };
    PairPaths paths;
    paths.left = side(1);
    paths.right = side(-1);
    return paths;
}

int routePairAlong(Board& board, const DiffPair& pair, const std::vector<Point>& centre, int layer, Coord gap, Coord width, bool positiveLeft) {
    if (gap <= 0 || width <= 0) throw std::invalid_argument("the gap and the width of the tracks must be more than nothing");
    if (layer < 0 || layer >= board.copperLayers) throw std::invalid_argument("there is no such copper layer");
    const PairPaths paths = offsetPair(centre, (gap + width) / 2);
    int added = 0;
    const auto lay = [&](int net, const std::vector<Point>& path) {
        for (std::size_t i = 1; i < path.size(); ++i) {
            board.tracks.push_back({net, layer, path[i - 1], path[i], width});
            ++added;
        }
    };
    lay(pair.positive, positiveLeft ? paths.left : paths.right);
    lay(pair.negative, positiveLeft ? paths.right : paths.left);
    return added;
}

}  // namespace ctrlboard::core
