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

}  // namespace ctrlboard::core
