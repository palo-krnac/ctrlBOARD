#include "ctrlboard/core/Arrange.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace ctrlboard::core {

PadBox padBounds(const Footprint& footprint) {
    PadBox box{footprint.position.x, footprint.position.x, footprint.position.y, footprint.position.y};
    for (const Pad& pad : footprint.pads) {
        const Point at = padPosition(footprint, pad);
        // A pad turned by a quarter with its footprint swaps width and height.
        const double turn = std::fmod(std::fabs(footprint.rotation + pad.rotation), 180.0);
        const bool quarter = std::fabs(turn - 90.0) < 45.0;
        const Coord w = (quarter ? pad.height : pad.width) / 2, h = (quarter ? pad.width : pad.height) / 2;
        box.left = std::min(box.left, at.x - w);
        box.right = std::max(box.right, at.x + w);
        box.bottom = std::min(box.bottom, at.y - h);
        box.top = std::max(box.top, at.y + h);
    }
    return box;
}

namespace {

std::vector<int> valid(const Board& board, const std::vector<int>& indices) {
    std::vector<int> result;
    for (int index : indices) {
        if (index >= 0 && index < static_cast<int>(board.footprints.size()) &&
            std::find(result.begin(), result.end(), index) == result.end()) {
            result.push_back(index);
        }
    }
    return result;
}

} // namespace

int alignFootprints(Board& board, const std::vector<int>& indices, Align align) {
    const std::vector<int> chosen = valid(board, indices);
    if (chosen.size() < 2) {
        return 0;
    }
    const auto edge = [&](const Footprint& footprint) -> Coord {
        const PadBox box = padBounds(footprint);
        switch (align) {
            case Align::Left: return box.left;
            case Align::Right: return box.right;
            case Align::Top: return box.top;
            case Align::Bottom: return box.bottom;
            case Align::CentreX: return footprint.position.x;
            default: return footprint.position.y;
        }
    };
    // Where to: the outermost edge, or for middles the middle of the first one chosen.
    Coord target = edge(board.footprints[chosen.front()]);
    for (int index : chosen) {
        const Coord value = edge(board.footprints[index]);
        if (align == Align::Left || align == Align::Bottom) target = std::min(target, value);
        if (align == Align::Right || align == Align::Top) target = std::max(target, value);
    }
    int moved = 0;
    for (int index : chosen) {
        Footprint& footprint = board.footprints[index];
        const Coord shift = target - edge(footprint);
        if (footprint.locked || shift == 0) {
            continue;
        }
        if (align == Align::Left || align == Align::Right || align == Align::CentreX) {
            footprint.position.x += shift;
        } else {
            footprint.position.y += shift;
        }
        ++moved;
    }
    return moved;
}

int distributeFootprints(Board& board, const std::vector<int>& indices, bool horizontal) {
    std::vector<int> chosen = valid(board, indices);
    if (chosen.size() < 3) {
        return 0;
    }
    const auto place = [&](int index) -> Coord& {
        return horizontal ? board.footprints[index].position.x : board.footprints[index].position.y;
    };
    std::stable_sort(chosen.begin(), chosen.end(), [&](int a, int b) { return place(a) < place(b); });
    const Coord first = place(chosen.front()), last = place(chosen.back());
    int moved = 0;
    for (std::size_t i = 1; i + 1 < chosen.size(); ++i) {
        const Coord target = first + static_cast<Coord>(std::llround(static_cast<double>(last - first) * static_cast<double>(i) /
                                                                     static_cast<double>(chosen.size() - 1)));
        if (!board.footprints[chosen[i]].locked && place(chosen[i]) != target) {
            place(chosen[i]) = target;
            ++moved;
        }
    }
    return moved;
}

std::vector<int> arrayFootprint(Board& board, int index, int columns, int rows, Coord dx, Coord dy) {
    if (index < 0 || index >= static_cast<int>(board.footprints.size())) {
        throw std::invalid_argument("no such footprint");
    }
    if (columns < 1 || rows < 1 || columns * rows > 10000) {
        throw std::invalid_argument("an array has 1 to 10000 places");
    }
    // The letters of the reference stay, the number goes on from the highest one in use.
    const std::string reference = board.footprints[index].reference;
    std::size_t letters = 0;
    while (letters < reference.size() && !(reference[letters] >= '0' && reference[letters] <= '9')) {
        ++letters;
    }
    const std::string prefix = reference.substr(0, letters);
    std::set<std::string> used;
    int highest = 0;
    for (const Footprint& footprint : board.footprints) {
        used.insert(footprint.reference);
        if (footprint.reference.compare(0, prefix.size(), prefix) == 0) {
            const std::string rest = footprint.reference.substr(prefix.size());
            if (!rest.empty() && rest.find_first_not_of("0123456789") == std::string::npos && rest.size() < 9) {
                highest = std::max(highest, std::stoi(rest));
            }
        }
    }
    std::vector<int> made;
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            if (row == 0 && column == 0) {
                continue;
            }
            Footprint copy = board.footprints[index];
            copy.locked = false;
            copy.position.x += dx * column;
            copy.position.y += dy * row;
            do {
                copy.reference = prefix + std::to_string(++highest);
            } while (used.count(copy.reference));
            used.insert(copy.reference);
            for (Pad& pad : copy.pads) {
                pad.net = 0;
            }
            board.footprints.push_back(std::move(copy));
            made.push_back(static_cast<int>(board.footprints.size()) - 1);
        }
    }
    return made;
}

} // namespace ctrlboard::core
