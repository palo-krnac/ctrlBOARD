#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

// Boxes sorted into the squares of a grid, to find those near a place without looking at all of them.
class BoxGrid {
public:
    BoxGrid(double cell, std::size_t count) : m_cell(cell) { m_seen.assign(count, 0); }

    void add(int index, Vec2 low, Vec2 high) {
        const Range r = range(low, high);
        // One that covers a great many squares is kept apart and offered every time.
        if (static_cast<double>(r.x1 - r.x0 + 1) * static_cast<double>(r.y1 - r.y0 + 1) > 4096) {
            m_large.push_back(index);
            return;
        }
        for (std::int64_t x = r.x0; x <= r.x1; ++x) {
            for (std::int64_t y = r.y0; y <= r.y1; ++y) m_cells[key(x, y)].push_back(index);
        }
    }

    // The boxes that may meet the one given, each once, in the order of their numbers.
    const std::vector<int>& around(Vec2 low, Vec2 high) {
        return around(low, high, [](int) { return true; });
    }
    // Only those `wanted` says yes to: asked before they are put in order, which is what takes the time.
    template <typename Wanted>
    const std::vector<int>& around(Vec2 low, Vec2 high, const Wanted& wanted) {
        m_found.clear();
        for (int index : m_large) if (wanted(index)) m_found.push_back(index);
        if (++m_round == 0) {
            std::fill(m_seen.begin(), m_seen.end(), 0u);
            m_round = 1;
        }
        const Range r = range(low, high);
        for (std::int64_t x = r.x0; x <= r.x1; ++x) {
            for (std::int64_t y = r.y0; y <= r.y1; ++y) {
                const auto cell = m_cells.find(key(x, y));
                if (cell == m_cells.end()) continue;
                for (int index : cell->second) {
                    if (m_seen[static_cast<std::size_t>(index)] == m_round) continue;
                    m_seen[static_cast<std::size_t>(index)] = m_round;
                    if (wanted(index)) m_found.push_back(index);
                }
            }
        }
        std::sort(m_found.begin(), m_found.end());
        return m_found;
    }

private:
    struct Range { std::int64_t x0, y0, x1, y1; };
    Range range(Vec2 low, Vec2 high) const {
        const auto square = [&](double v) { return static_cast<std::int64_t>(std::floor(v / m_cell)); };
        return {square(low.x), square(low.y), square(high.x), square(high.y)};
    }
    static std::uint64_t key(std::int64_t x, std::int64_t y) {
        return (static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ull) ^ (static_cast<std::uint64_t>(y) * 0xC2B2AE3D27D4EB4Full);
    }

    double m_cell;
    std::unordered_map<std::uint64_t, std::vector<int>> m_cells;
    std::vector<int> m_large, m_found;
    std::vector<unsigned> m_seen;
    unsigned m_round = 0;
};

}  // namespace ctrlboard::core
