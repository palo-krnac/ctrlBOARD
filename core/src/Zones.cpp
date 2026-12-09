#include "ctrlboard/core/Zones.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>

#include "ctrlboard/core/Copper.h"

namespace ctrlboard::core {
namespace {

constexpr double kSlack = 2.0;  // nanometres kept beyond every rule, against rounding

int findRoot(std::vector<int>& parent, int i) {
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

// A grid of cells over the zone; a cell is free when a stroke may pass its centre.
struct Raster {
    Coord pitch = 0;
    Coord originX = 0, originY = 0;
    int width = 0, height = 0;
    std::vector<std::uint8_t> free;

    double x(int ix) const { return static_cast<double>(originX + static_cast<Coord>(ix) * pitch); }
    double y(int iy) const { return static_cast<double>(originY + static_cast<Coord>(iy) * pitch); }

    // Marks the cells inside the polygon as free (`inside`) or clears those outside.
    void keepInside(const std::vector<Point>& polygon, bool first) {
        const double p = static_cast<double>(pitch);
        std::vector<std::uint8_t> row(width);
        for (int iy = 0; iy < height; ++iy) {
            std::fill(row.begin(), row.end(), 0);
            std::vector<double> crossings;
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const Vec2 a = toVec(polygon[i]);
                const Vec2 b = toVec(polygon[(i + 1) % polygon.size()]);
                if ((a.y > y(iy)) != (b.y > y(iy))) {
                    crossings.push_back(a.x + (b.x - a.x) * (y(iy) - a.y) / (b.y - a.y));
                }
            }
            std::sort(crossings.begin(), crossings.end());
            for (std::size_t c = 0; c + 1 < crossings.size(); c += 2) {
                const int from = std::max(0, static_cast<int>(std::ceil((crossings[c] - static_cast<double>(originX)) / p)));
                const int to = std::min(width - 1, static_cast<int>(std::floor((crossings[c + 1] - static_cast<double>(originX)) / p)));
                for (int ix = from; ix <= to; ++ix) {
                    row[ix] = 1;
                }
            }
            for (int ix = 0; ix < width; ++ix) {
                std::uint8_t& cell = free[static_cast<std::size_t>(iy) * width + ix];
                cell = first ? row[ix] : (cell && row[ix]);
            }
        }
    }

    // Clears every cell inside the polygon.
    void clearInside(const std::vector<Point>& polygon) {
        for (int iy = 0; iy < height; ++iy) {
            std::vector<double> crossings;
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const Vec2 a = toVec(polygon[i]);
                const Vec2 b = toVec(polygon[(i + 1) % polygon.size()]);
                if ((a.y > y(iy)) != (b.y > y(iy))) {
                    crossings.push_back(a.x + (b.x - a.x) * (y(iy) - a.y) / (b.y - a.y));
                }
            }
            std::sort(crossings.begin(), crossings.end());
            for (std::size_t c = 0; c + 1 < crossings.size(); c += 2) {
                const int from = std::max(0, static_cast<int>(std::ceil((crossings[c] - static_cast<double>(originX)) / static_cast<double>(pitch))));
                const int to = std::min(width - 1, static_cast<int>(std::floor((crossings[c + 1] - static_cast<double>(originX)) / static_cast<double>(pitch))));
                for (int ix = from; ix <= to; ++ix) {
                    free[static_cast<std::size_t>(iy) * width + ix] = 0;
                }
            }
        }
    }

    // Clears every cell whose centre is closer than `reach` to the shape. With
    // `spokes`, cells within `spoke` of the upright or the level line through
    // that point are left alone: the four spokes of a thermal relief.
    void block(const Shape& shape, double reach, const Vec2* spokes = nullptr, double spoke = 0) {
        const double p = static_cast<double>(pitch);
        const int x0 = std::max(0, static_cast<int>(std::floor((shape.min().x - reach - static_cast<double>(originX)) / p)));
        const int x1 = std::min(width - 1, static_cast<int>(std::ceil((shape.max().x + reach - static_cast<double>(originX)) / p)));
        const int y0 = std::max(0, static_cast<int>(std::floor((shape.min().y - reach - static_cast<double>(originY)) / p)));
        const int y1 = std::min(height - 1, static_cast<int>(std::ceil((shape.max().y + reach - static_cast<double>(originY)) / p)));
        for (int iy = y0; iy <= y1; ++iy) {
            for (int ix = x0; ix <= x1; ++ix) {
                std::uint8_t& cell = free[static_cast<std::size_t>(iy) * width + ix];
                if (cell && distance({x(ix), y(iy)}, shape) < reach) {
                    if (spokes && (std::fabs(x(ix) - spokes->x) <= spoke || std::fabs(y(iy) - spokes->y) <= spoke)) {
                        continue;
                    }
                    cell = 0;
                }
            }
        }
    }
};

struct Run {
    int row = 0;
    int from = 0;
    int to = 0;
};

void fillZone(Board& board, std::size_t index, bool keepLoosePieces) {
    Zone& zone = board.zones[index];
    zone.fill.clear();
    const bool boardOutline = board.outline.size() >= 3;
    const std::vector<Point>& area = zone.outline.size() >= 3 ? zone.outline : board.outline;
    if (area.size() < 3 || zone.minWidth <= 0 || zone.layer < 0 || zone.layer >= board.copperLayers) {
        return;
    }

    Coord minX = area[0].x, maxX = area[0].x, minY = area[0].y, maxY = area[0].y;
    for (Point p : area) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }

    // Rows half a stroke apart: neighbouring strokes overlap and the fill is solid.
    Raster raster;
    const double radius = static_cast<double>(zone.minWidth) / 2;
    raster.pitch = std::max<Coord>(zone.minWidth / 2, 10'000);
    raster.originX = (minX / raster.pitch) * raster.pitch;
    raster.originY = (minY / raster.pitch) * raster.pitch;
    raster.width = static_cast<int>((maxX - raster.originX) / raster.pitch) + 1;
    raster.height = static_cast<int>((maxY - raster.originY) / raster.pitch) + 1;
    if (static_cast<double>(raster.width) * raster.height > 60e6) {
        return;  // too fine for this area; the zone stays empty and the DRC reports its net as open
    }
    raster.free.assign(static_cast<std::size_t>(raster.width) * raster.height, 0);
    raster.keepInside(area, true);
    if (boardOutline && &area != &board.outline) {
        raster.keepInside(board.outline, false);
    }

    // A stroke is checked at cell centres. Between two neighbouring centres it
    // can be closer to an obstacle than at either, by at most this much.
    const double pitch = static_cast<double>(raster.pitch);
    const auto widened = [&](double reach) { return std::sqrt(reach * reach + pitch * pitch / 4) + kSlack; };

    const double edge = static_cast<double>(board.rules.edgeClearance);
    for (std::size_t i = 0; i < area.size(); ++i) {
        // The copper reaches the zone outline but does not go over it.
        raster.block(Shape::capsule(toVec(area[i]), toVec(area[(i + 1) % area.size()]), 0),
                     &area == &board.outline ? widened(edge + radius) : radius);
    }
    if (boardOutline && &area != &board.outline) {
        for (std::size_t i = 0; i < board.outline.size(); ++i) {
            raster.block(Shape::capsule(toVec(board.outline[i]), toVec(board.outline[(i + 1) % board.outline.size()]), 0),
                         widened(edge + radius));
        }
    }
    for (const Shape& hole : mechanicalHoles(board)) {
        raster.block(hole, widened(static_cast<double>(board.rules.holeClearance) + radius));
    }
    for (const std::vector<Point>& cutout : board.cutouts) {
        if (cutout.size() < 3) continue;
        raster.clearInside(cutout);
        for (std::size_t i = 0; i < cutout.size(); ++i) {
            raster.block(Shape::capsule(toVec(cutout[i]), toVec(cutout[(i + 1) % cutout.size()]), 0), widened(edge + radius));
        }
    }
    for (const Keepout& keepout : board.keepouts) {
        if (keepout.copper && (keepout.layer < 0 || keepout.layer == zone.layer) && keepout.outline.size() >= 3) {
            raster.clearInside(keepout.outline);
            for (std::size_t i = 0; i < keepout.outline.size(); ++i) {
                raster.block(Shape::capsule(toVec(keepout.outline[i]), toVec(keepout.outline[(i + 1) % keepout.outline.size()]), 0), widened(radius));
            }
        }
    }
    const std::vector<CopperItem> copper = collectCopper(board);
    for (const CopperItem& item : copper) {
        if (item.net != zone.net && item.onLayer(zone.layer)) {
            // An area with a wider clearance around this copper is kept; a tighter one is not used by the pour.
            const Vec2 low = item.shape.min(), high = item.shape.max();
            const Point middle{static_cast<Coord>((low.x + high.x) / 2), static_cast<Coord>((low.y + high.y) / 2)};
            const Coord gap = std::max(board.clearanceBetween(zone.net, item.net), board.clearanceAt(zone.net, item.net, middle, zone.layer));
            raster.block(item.shape, widened(static_cast<double>(gap) + radius));
        } else if (item.net == zone.net && item.onLayer(zone.layer) && item.kind == CopperItem::Kind::Pad &&
                   zone.padConnection != Zone::PadConnection::Solid) {
            if (zone.padConnection == Zone::PadConnection::None) {
                raster.block(item.shape, widened(static_cast<double>(board.rules.clearance) + radius));
            } else {
                // Four spokes through the middle of the pad stay; the rest of a ring around it is cleared.
                const Vec2 middle{(item.shape.min().x + item.shape.max().x) / 2, (item.shape.min().y + item.shape.max().y) / 2};
                const double spoke = std::max(static_cast<double>(zone.spokeWidth) / 2 - radius, pitch * 0.51);
                raster.block(item.shape, widened(static_cast<double>(zone.thermalGap) + radius), &middle, spoke);
            }
        }
    }

    // Runs of free cells in each row become strokes.
    std::vector<Run> runs;
    std::vector<int> rowStart(raster.height + 1, 0);
    for (int iy = 0; iy < raster.height; ++iy) {
        rowStart[iy] = static_cast<int>(runs.size());
        for (int ix = 0; ix < raster.width; ++ix) {
            if (!raster.free[static_cast<std::size_t>(iy) * raster.width + ix]) {
                continue;
            }
            int end = ix;
            while (end + 1 < raster.width && raster.free[static_cast<std::size_t>(iy) * raster.width + end + 1]) {
                ++end;
            }
            runs.push_back({iy, ix, end});
            ix = end;
        }
    }
    rowStart[raster.height] = static_cast<int>(runs.size());
    const auto shapeOf = [&](const Run& run) {
        return Shape::capsule({raster.x(run.from), raster.y(run.row)}, {raster.x(run.to), raster.y(run.row)}, radius);
    };

    // Join the strokes that touch, then keep only the pieces that reach a
    // pad, track or via of the net: copper joined to nothing is left out.
    const int count = static_cast<int>(runs.size());
    std::vector<int> parent(count);
    std::iota(parent.begin(), parent.end(), 0);
    for (int iy = 0; iy + 1 < raster.height; ++iy) {
        for (int a = rowStart[iy]; a < rowStart[iy + 1]; ++a) {
            for (int b = rowStart[iy + 1]; b < rowStart[iy + 2]; ++b) {
                if (runs[b].from > runs[a].to + 2) {
                    break;
                }
                if (runs[b].to + 2 >= runs[a].from && distance(shapeOf(runs[a]), shapeOf(runs[b])) <= 1.0) {
                    parent[findRoot(parent, a)] = findRoot(parent, b);
                }
            }
        }
    }
    std::vector<std::uint8_t> anchored(count, 0);
    for (const CopperItem& item : copper) {
        if (item.net != zone.net || !item.onLayer(zone.layer) || item.kind == CopperItem::Kind::Zone) {
            continue;
        }
        const int y0 = std::max(0, static_cast<int>(std::floor((item.shape.min().y - radius - static_cast<double>(raster.originY)) / pitch)));
        const int y1 = std::min(raster.height - 1, static_cast<int>(std::ceil((item.shape.max().y + radius - static_cast<double>(raster.originY)) / pitch)));
        for (int iy = y0; iy <= y1; ++iy) {
            for (int r = rowStart[iy]; r < rowStart[iy + 1]; ++r) {
                if (distance(shapeOf(runs[r]), item.shape) <= 1.0) {
                    anchored[findRoot(parent, r)] = 1;
                }
            }
        }
    }
    for (int r = 0; r < count; ++r) {
        if (keepLoosePieces || zone.keepIslands || anchored[findRoot(parent, r)]) {
            zone.fill.push_back({{raster.originX + static_cast<Coord>(runs[r].from) * raster.pitch,
                                  raster.originY + static_cast<Coord>(runs[r].row) * raster.pitch},
                                 {raster.originX + static_cast<Coord>(runs[r].to) * raster.pitch,
                                  raster.originY + static_cast<Coord>(runs[r].row) * raster.pitch}});
        }
    }
}

}  // namespace

void clearZoneFills(Board& board) {
    for (Zone& zone : board.zones) {
        zone.fill.clear();
    }
}

void fillZones(Board& board, bool keepLoosePieces) {
    clearZoneFills(board);
    for (std::size_t i = 0; i < board.zones.size(); ++i) {
        fillZone(board, i, keepLoosePieces);
    }
}

}  // namespace ctrlboard::core
