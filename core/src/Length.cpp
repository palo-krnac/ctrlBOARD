#include "ctrlboard/core/Length.h"

#include <algorithm>

#include <cmath>
#include <map>

namespace ctrlboard::core {

double netLength(const Board& board, int net) {
    double length = 0;
    for (const Track& track : board.tracks) {
        if (track.net == net && !track.teardrop) {
            length += std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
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

DiffPairCoupling diffPairCoupling(const Board& board, const DiffPair& pair, Coord gap) {
    DiffPairCoupling result;
    if (gap <= 0) return result;
    const double wanted = static_cast<double>(gap), allowed = std::max(10'000.0, wanted / 10), reach = 3 * wanted;
    double furthest = 0;
    for (const Track& p : board.tracks) {
        if (p.net != pair.positive || p.teardrop) continue;
        const double px = static_cast<double>(p.b.x - p.a.x), py = static_cast<double>(p.b.y - p.a.y), length = std::hypot(px, py);
        if (length <= 0) continue;
        const double ux = px / length, uy = py / length;
        for (const Track& n : board.tracks) {
            if (n.net != pair.negative || n.teardrop || n.layer != p.layer) continue;
            const double nx = static_cast<double>(n.b.x - n.a.x), ny = static_cast<double>(n.b.y - n.a.y), other = std::hypot(nx, ny);
            if (other <= 0 || std::abs(ux * ny - uy * nx) / other > 0.02) continue;  // not parallel
            // The stretch of p that has n beside it: n laid along p.
            const double a = (static_cast<double>(n.a.x - p.a.x) * ux + static_cast<double>(n.a.y - p.a.y) * uy);
            const double b = (static_cast<double>(n.b.x - p.a.x) * ux + static_cast<double>(n.b.y - p.a.y) * uy);
            const double from = std::max(0.0, std::min(a, b)), to = std::min(length, std::max(a, b));
            if (to - from < 1'000) continue;
            // How far n lies to the side of p, copper to copper.
            const double across = std::abs(static_cast<double>(n.a.x - p.a.x) * -uy + static_cast<double>(n.a.y - p.a.y) * ux);
            const double between = across - static_cast<double>(p.width + n.width) / 2;
            if (between > reach) continue;  // they only pass each other at a distance
            result.coupled += to - from;
            if (std::abs(between - wanted) > allowed) {
                result.off += to - from;
                if (std::abs(between - wanted) > furthest) {
                    furthest = std::abs(between - wanted);
                    result.worst = between;
                    const double middle = (from + to) / 2;
                    result.at = {p.a.x + static_cast<Coord>(std::llround(ux * middle)), p.a.y + static_cast<Coord>(std::llround(uy * middle))};
                }
            }
        }
    }
    return result;
}

}  // namespace ctrlboard::core
