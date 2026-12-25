#include "ctrlboard/core/Teardrops.h"

#include <algorithm>
#include <cmath>

#include "BoxGrid.h"
#include "ctrlboard/core/Copper.h"

namespace ctrlboard::core {

int removeTeardrops(Board& board) {
    const std::size_t before = board.tracks.size();
    board.tracks.erase(std::remove_if(board.tracks.begin(), board.tracks.end(), [](const Track& track) { return track.teardrop; }),
                       board.tracks.end());
    return static_cast<int>(before - board.tracks.size());
}

int addTeardrops(Board& board) {
    removeTeardrops(board);
    const std::vector<CopperItem> copper = collectCopper(board);
    const std::vector<Shape> holes = mechanicalHoles(board);
    // Only the copper around an end is looked at: a large board has tens of thousands of pieces.
    BoxGrid grid(1e6, copper.size());
    for (std::size_t i = 0; i < copper.size(); ++i) grid.add(static_cast<int>(i), copper[i].shape.min(), copper[i].shape.max());
    const double widest = static_cast<double>(board.widestClearance());
    std::vector<Track> added;
    int ends = 0;
    const std::size_t count = board.tracks.size();
    for (std::size_t t = 0; t < count; ++t) {
        const Track track = board.tracks[t];
        const double length = std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
        if (length < 1 || track.width <= 0 || track.bow != 0) {   // arcs get none
            continue;
        }
        for (int end = 0; end < 2; ++end) {
            const Point at = end == 0 ? track.a : track.b;
            const Point other = end == 0 ? track.b : track.a;
            // The pad or via of the net this end sits in, and half its narrower side.
            double half = 0;
            Vec2 middle{};
            for (const int i : grid.around(toVec(at), toVec(at))) {
                const CopperItem& item = copper[static_cast<std::size_t>(i)];
                if (item.net != track.net || !item.onLayer(track.layer) ||
                    (item.kind != CopperItem::Kind::Pad && item.kind != CopperItem::Kind::Via)) {
                    continue;
                }
                if (distance(toVec(at), item.shape) > 0) {
                    continue;
                }
                double size = 0;
                if (item.kind == CopperItem::Kind::Via) {
                    size = static_cast<double>(board.vias[item.index].diameter) / 2;
                } else {
                    const Pad& pad = board.footprints[item.index].pads[item.padIndex];
                    size = static_cast<double>(std::min(pad.width, pad.height)) / 2;
                }
                if (size > half) {
                    half = size;
                    middle = {(item.shape.min().x + item.shape.max().x) / 2, (item.shape.min().y + item.shape.max().y) / 2};
                }
            }
            const double width = static_cast<double>(track.width);
            // As in KiCad no longer than 1 mm and no wider than 2 mm: on a large pad more would only take room.
            const double most = std::min(half, 1e6);
            const double reach = most - width / 2;     // how far sideways a strand may end and stay in the pad
            if (reach < width * 0.2) {
                continue;  // the track is about as wide as the pad already
            }
            // The strands start on the track, one pad width away from the pad middle, and fan out to its width.
            const double ux = static_cast<double>(other.x - at.x) / length, uy = static_cast<double>(other.y - at.y) / length;
            const double back = std::min(length, std::hypot(middle.x - static_cast<double>(at.x), middle.y - static_cast<double>(at.y)) + half + most);
            const Point from{at.x + static_cast<Coord>(std::llround(ux * back)), at.y + static_cast<Coord>(std::llround(uy * back))};
            const int perSide = std::max(1, static_cast<int>(std::ceil(reach / (width * 0.45))));
            std::vector<Track> fan;
            bool clear = true;
            for (int k = -perSide; k <= perSide && clear; ++k) {
                if (k == 0) {
                    continue;
                }
                const double off = reach * k / perSide;
                Track strand = track;
                strand.teardrop = true;
                strand.a = from;
                strand.b = {static_cast<Coord>(std::llround(middle.x - uy * off)), static_cast<Coord>(std::llround(middle.y + ux * off))};
                const Shape shape = Shape::capsule(toVec(strand.a), toVec(strand.b), width / 2);
                const Vec2 low = shape.min(), high = shape.max();
                for (const int i : grid.around({low.x - widest, low.y - widest}, {high.x + widest, high.y + widest})) {
                    const CopperItem& item = copper[static_cast<std::size_t>(i)];
                    if (item.net != track.net && item.onLayer(track.layer) &&
                        distance(shape, item.shape) < static_cast<double>(board.clearanceBetween(track.net, item.net))) {
                        clear = false;
                        break;
                    }
                }
                for (const Shape& hole : holes) {
                    clear = clear && distance(shape, hole) >= static_cast<double>(board.rules.holeClearance);
                }
                for (std::size_t e = 0; clear && e < board.outline.size() && board.outline.size() >= 3; ++e) {
                    const Shape side = Shape::capsule(toVec(board.outline[e]), toVec(board.outline[(e + 1) % board.outline.size()]), 0);
                    clear = distance(shape, side) >= static_cast<double>(board.rules.edgeClearance);
                }
                fan.push_back(strand);
            }
            if (clear && !fan.empty()) {
                added.insert(added.end(), fan.begin(), fan.end());
                ++ends;
            }
        }
    }
    board.tracks.insert(board.tracks.end(), added.begin(), added.end());
    return ends;
}

}  // namespace ctrlboard::core
