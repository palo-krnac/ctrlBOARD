#include "ctrlboard/core/Arrange.h"

#include "ctrlboard/core/Copper.h"
#include "clipper2/clipper.h"

#include <string>
#include <map>
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>
#include <tuple>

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

namespace {

// The room a footprint takes around its place, as it stands now: its pads and its courtyard.
struct Room {
    Coord left = 0, right = 0, bottom = 0, top = 0;  // relative to the position of the footprint
};

Room roomOf(const Footprint& footprint) {
    const PadBox pads = padBounds(footprint);
    Room room{pads.left - footprint.position.x, pads.right - footprint.position.x, pads.bottom - footprint.position.y, pads.top - footprint.position.y};
    for (const FootprintGraphic& graphic : footprint.graphics) {
        if (graphic.layer != DrawLayer::Courtyard) continue;
        std::vector<Point> points = graphic.points;
        if (graphic.kind == FootprintGraphic::Kind::Line || graphic.kind == FootprintGraphic::Kind::Arc) points = graphicPath(graphic);
        if (graphic.kind == FootprintGraphic::Kind::Circle) {
            points = {{graphic.a.x - graphic.radius, graphic.a.y - graphic.radius}, {graphic.a.x + graphic.radius, graphic.a.y + graphic.radius},
                      {graphic.a.x - graphic.radius, graphic.a.y + graphic.radius}, {graphic.a.x + graphic.radius, graphic.a.y - graphic.radius}};
        }
        for (Point local : points) {
            const Point at = footprintPoint(footprint, local);
            room.left = std::min(room.left, at.x - footprint.position.x);
            room.right = std::max(room.right, at.x - footprint.position.x);
            room.bottom = std::min(room.bottom, at.y - footprint.position.y);
            room.top = std::max(room.top, at.y - footprint.position.y);
        }
    }
    return room;
}

}  // namespace

namespace {

// Whether points lie inside a polygon, asked very often: squares no side of it runs through are answered once.
class Inside {
public:
    explicit Inside(const std::vector<Point>& polygon) : m_polygon(polygon) {
        if (polygon.size() < 3) return;
        Coord right = polygon[0].x, top = polygon[0].y;
        m_left = right, m_bottom = top;
        for (Point p : polygon) {
            m_left = std::min(m_left, p.x), right = std::max(right, p.x);
            m_bottom = std::min(m_bottom, p.y), top = std::max(top, p.y);
        }
        m_step = std::max<Coord>({fromMm(0.5), (right - m_left) / 400, (top - m_bottom) / 400});
        m_across = static_cast<int>((right - m_left) / m_step) + 1;
        m_up = static_cast<int>((top - m_bottom) / m_step) + 1;
        m_squares.assign(static_cast<std::size_t>(m_across) * static_cast<std::size_t>(m_up), 0);
        const double half = static_cast<double>(m_step) / 2;
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            const Vec2 a = toVec(polygon[i]), b = toVec(polygon[(i + 1) % polygon.size()]);
            const auto column = [&](double x) { return static_cast<int>((x - static_cast<double>(m_left)) / static_cast<double>(m_step)); };
            const auto row = [&](double y) { return static_cast<int>((y - static_cast<double>(m_bottom)) / static_cast<double>(m_step)); };
            for (int y = std::max(0, row(std::min(a.y, b.y)) - 1); y <= std::min(m_up - 1, row(std::max(a.y, b.y)) + 1); ++y) {
                for (int x = std::max(0, column(std::min(a.x, b.x)) - 1); x <= std::min(m_across - 1, column(std::max(a.x, b.x)) + 1); ++x) {
                    // Nearer to its middle than its corners are: the side may run through it.
                    if (pointSegmentDistance(middleOf(x, y), a, b) <= half * 1.4143) m_squares[at(x, y)] = kMixed;
                }
            }
        }
        for (int y = 0; y < m_up; ++y) {
            for (int x = 0; x < m_across; ++x) {
                char& square = m_squares[at(x, y)];
                if (square != kMixed) square = insidePolygon(middleOf(x, y), polygon) ? kIn : kOut;
            }
        }
    }
    bool operator()(Point p) const {
        if (m_squares.empty() || p.x < m_left || p.y < m_bottom) return false;
        const Coord x = (p.x - m_left) / m_step, y = (p.y - m_bottom) / m_step;
        if (x >= m_across || y >= m_up) return false;
        const char square = m_squares[at(static_cast<int>(x), static_cast<int>(y))];
        return square == kMixed ? insidePolygon(toVec(p), m_polygon) : square == kIn;
    }

private:
    static constexpr char kOut = 0, kIn = 1, kMixed = 2;
    std::size_t at(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(m_across) + static_cast<std::size_t>(x); }
    Vec2 middleOf(int x, int y) const {
        return {static_cast<double>(m_left + x * m_step) + static_cast<double>(m_step) / 2, static_cast<double>(m_bottom + y * m_step) + static_cast<double>(m_step) / 2};
    }
    std::vector<Point> m_polygon;
    Coord m_left = 0, m_bottom = 0, m_step = 1;
    int m_across = 0, m_up = 0;
    std::vector<char> m_squares;
};

PlaceResult placeOnce(Board& board, const PlaceOptions& options) {
    PlaceResult result;
    result.channel = options.channel;
    std::vector<double> rotations;   // as they were
    for (const Footprint& footprint : board.footprints) rotations.push_back(footprint.rotation);
    if (board.outline.size() < 3) {
        return result;
    }
    Coord left = board.outline[0].x, right = left, bottom = board.outline[0].y, top = bottom;
    for (Point p : board.outline) {
        left = std::min(left, p.x), right = std::max(right, p.x);
        bottom = std::min(bottom, p.y), top = std::max(top, p.y);
    }
    const Inside onBoard(board.outline);
    std::vector<Inside> closed;   // openings, and areas where no part may stand
    for (const std::vector<Point>& cutout : board.cutouts) {
        if (cutout.size() >= 3) closed.emplace_back(cutout);
    }
    for (const Keepout& keepout : board.keepouts) {
        if (keepout.parts && keepout.outline.size() >= 3) closed.emplace_back(keepout.outline);
    }
    const Coord edge = board.rules.edgeClearance + fromMm(0.3);
    const Coord grid = std::max<Coord>(options.grid, fromMm(0.05));
    const std::size_t count = board.footprints.size();

    std::vector<Room> rooms(count);
    std::vector<char> movable(count, 0), standing(count, 0);
    for (std::size_t i = 0; i < count; ++i) {
        const Footprint& footprint = board.footprints[i];
        rooms[i] = roomOf(footprint);
        movable[i] = !footprint.locked && !footprint.pads.empty() && (!options.onlyOutside || !onBoard(footprint.position));
        if (movable[i] && onBoard(footprint.position)) {
            // Its middle on the board, a corner of its room over the edge: a connector at the edge. No place
            // inside the board would do for it, so it is not taken from the one it has.
            const Point at = footprint.position;
            const Room& room = rooms[i];
            for (Point corner : {Point{at.x + room.left, at.y + room.bottom}, Point{at.x + room.right, at.y + room.bottom},
                                 Point{at.x + room.right, at.y + room.top}, Point{at.x + room.left, at.y + room.top}}) {
                if (!onBoard(corner)) {
                    movable[i] = 0;
                    result.atEdge.push_back(footprint.reference);
                    break;
                }
            }
        }
        standing[i] = !movable[i] && onBoard(footprint.position);
    }
    // Which parts a part is wired to, and by how many nets. Nets with many pins (ground, supply) pull nowhere.
    std::vector<std::map<int, int>> wired(count);
    {
        std::vector<std::vector<int>> members(board.nets.size());
        for (std::size_t i = 0; i < count; ++i) {
            for (const Pad& pad : board.footprints[i].pads) {
                if (pad.net > 0 && pad.net < static_cast<int>(members.size()) &&
                    std::find(members[pad.net].begin(), members[pad.net].end(), static_cast<int>(i)) == members[pad.net].end()) {
                    members[pad.net].push_back(static_cast<int>(i));
                }
            }
        }
        for (const std::vector<int>& net : members) {
            if (net.size() < 2 || net.size() > 8) continue;
            for (int a : net) {
                for (int b : net) {
                    if (a != b) ++wired[static_cast<std::size_t>(a)][b];
                }
            }
        }
    }
    // Pins joined to each other: those of the nets that pull, and a pin of a part on supply nets only with the
    // supply pin of a chip it was given.
    struct Pin {
        int part = 0, pad = 0;
    };
    std::vector<std::vector<Pin>> joined;
    {
        std::vector<std::vector<Pin>> pins(board.nets.size());
        std::vector<std::set<int>> partsOf(board.nets.size());
        for (std::size_t i = 0; i < count; ++i) {
            const Footprint& part = board.footprints[i];
            for (std::size_t p = 0; p < part.pads.size(); ++p) {
                const int net = part.pads[p].net;
                if (net <= 0 || net >= static_cast<int>(pins.size())) continue;
                pins[static_cast<std::size_t>(net)].push_back({static_cast<int>(i), static_cast<int>(p)});
                partsOf[static_cast<std::size_t>(net)].insert(static_cast<int>(i));
            }
        }
        const auto large = [&](int net) { return partsOf[static_cast<std::size_t>(net)].size() > 8; };
        for (std::size_t net = 1; net < pins.size(); ++net) {
            if (partsOf[net].size() >= 2 && !large(static_cast<int>(net))) joined.push_back(pins[net]);
        }
        std::map<std::pair<int, int>, int> served;   // how many small parts a supply pin of a chip has
        for (std::size_t i = 0; i < count; ++i) {
            const Footprint& part = board.footprints[i];
            if (!movable[i] || part.pads.size() != 2) continue;
            const int a = part.pads[0].net, b = part.pads[1].net;
            if (a <= 0 || b <= 0 || a == b || a >= static_cast<int>(pins.size()) || b >= static_cast<int>(pins.size()) || !wired[i].empty()) continue;
            if (!large(a) && !large(b)) continue;
            // The net on fewer parts is the supply, the other the ground.
            const int supplyPad = partsOf[static_cast<std::size_t>(a)].size() <= partsOf[static_cast<std::size_t>(b)].size() ? 0 : 1;
            const int supply = supplyPad == 0 ? a : b, ground = supplyPad == 0 ? b : a;
            const Pin* best = nullptr;
            int fewest = 0;
            for (const Pin& pin : pins[static_cast<std::size_t>(supply)]) {
                const Footprint& chip = board.footprints[static_cast<std::size_t>(pin.part)];
                if (chip.pads.size() < 5 || !partsOf[static_cast<std::size_t>(ground)].count(pin.part) || !(movable[static_cast<std::size_t>(pin.part)] || standing[static_cast<std::size_t>(pin.part)])) continue;
                const auto known = served.find({pin.part, pin.pad});
                const int has = known == served.end() ? 0 : known->second;
                // The least served pin; among those the chip with the most pins.
                if (!best || has < fewest || (has == fewest && chip.pads.size() > board.footprints[static_cast<std::size_t>(best->part)].pads.size())) best = &pin, fewest = has;
            }
            if (!best) continue;
            ++served[{best->part, best->pad}];
            joined.push_back({*best, {static_cast<int>(i), supplyPad}});
            ++wired[i][best->part];
        }
    }
    // The largest first: they are the hardest to find room for, and the small parts gather around them.
    std::vector<int> order;
    for (std::size_t i = 0; i < count; ++i) {
        if (movable[i]) order.push_back(static_cast<int>(i));
    }
    const auto area = [&](int i) {
        const Room& room = rooms[static_cast<std::size_t>(i)];
        return static_cast<double>(room.right - room.left) * static_cast<double>(room.top - room.bottom);
    };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return area(a) > area(b); });

    std::vector<char> through(count, 0);
    for (std::size_t i = 0; i < count; ++i) {
        through[i] = std::any_of(board.footprints[i].pads.begin(), board.footprints[i].pads.end(), [](const Pad& pad) { return pad.type != PadType::Smd; });
    }
    const auto fits = [&](int index, Point at, bool amongParts = true) {
        const Room& room = rooms[static_cast<std::size_t>(index)];
        const Coord l = at.x + room.left, r = at.x + room.right, b = at.y + room.bottom, t = at.y + room.top;
        if (l - edge < left || r + edge > right || b - edge < bottom || t + edge > top) return false;
        for (std::size_t other = 0; amongParts && other < count; ++other) {
            if (static_cast<int>(other) == index || !standing[other]) continue;
            const Footprint& there = board.footprints[other];
            const Room& taken = rooms[other];
            if (l < there.position.x + taken.right + options.channel && r > there.position.x + taken.left - options.channel &&
                b < there.position.y + taken.top + options.channel && t > there.position.y + taken.bottom - options.channel) {
                // Parts on opposite sides share the room, unless one of them goes through the board.
                if (there.side == board.footprints[static_cast<std::size_t>(index)].side || through[other] || through[static_cast<std::size_t>(index)]) return false;
            }
        }
        for (Point corner : {Point{l, b}, Point{r, b}, Point{r, t}, Point{l, t}}) {
            if (!onBoard(corner)) return false;
        }
        for (const Inside& shut : closed) {
            for (Point corner : {Point{l, b}, Point{r, b}, Point{r, t}, Point{l, t}, at}) {
                if (shut(corner)) return false;
            }
        }
        return true;
    };
    const auto snap = [&](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / static_cast<double>(grid))) * grid; };
    std::vector<char> occupied;   // kept between calls for its memory
    // The place nearest to where the part wants to be: rings of the grid around that point, outwards.
    const auto settle = [&](int index, Point wanted, Point& found) {
        const Point centre{snap(wanted.x), snap(wanted.y)};
        // A part whose place is far from its middle may have it outside the board.
        const Room& own = rooms[static_cast<std::size_t>(index)];
        const Coord reach = std::max({own.right, own.top, -own.left, -own.bottom, Coord{0}});
        const Coord span = std::max({right - left, top - bottom, std::abs(centre.x - left), std::abs(centre.x - right), std::abs(centre.y - bottom), std::abs(centre.y - top)});
        const int rings = static_cast<int>((span + reach) / grid) + 2;
        // The places of the grid where the part would stand in the room of another: a rectangle for each of them.
        const auto below = [&](Coord v) { return v >= 0 ? v / grid : -((-v + grid - 1) / grid); };
        const Coord firstX = below(left - reach - centre.x) + 1, lastX = below(right + reach - centre.x);
        const Coord firstY = below(bottom - reach - centre.y) + 1, lastY = below(top + reach - centre.y);
        if (firstX > lastX || firstY > lastY) return false;
        const std::size_t across = static_cast<std::size_t>(lastX - firstX + 1);
        occupied.assign(across * static_cast<std::size_t>(lastY - firstY + 1), 0);
        const Side side = board.footprints[static_cast<std::size_t>(index)].side;
        for (std::size_t other = 0; other < count; ++other) {
            if (static_cast<int>(other) == index || !standing[other]) continue;
            const Footprint& there = board.footprints[other];
            if (there.side != side && !through[other] && !through[static_cast<std::size_t>(index)]) continue;
            const Room& taken = rooms[other];
            // As in fits(): strictly between the two sides.
            const Coord x0 = std::max(firstX, below(there.position.x + taken.left - options.channel - own.right - centre.x) + 1);
            const Coord x1 = std::min(lastX, below(there.position.x + taken.right + options.channel - own.left - centre.x - 1));
            const Coord y0 = std::max(firstY, below(there.position.y + taken.bottom - options.channel - own.top - centre.y) + 1);
            const Coord y1 = std::min(lastY, below(there.position.y + taken.top + options.channel - own.bottom - centre.y - 1));
            if (x0 > x1) continue;
            for (Coord y = y0; y <= y1; ++y) {
                const auto row = occupied.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y - firstY) * across);
                std::fill(row + static_cast<std::ptrdiff_t>(x0 - firstX), row + static_cast<std::ptrdiff_t>(x1 - firstX + 1), char{1});
            }
        }
        for (int ring = 0; ring <= rings; ++ring) {
            double nearest = 1e300;
            bool any = false;
            const auto look = [&](Coord dx, Coord dy) {
                if (dx < firstX || dx > lastX || dy < firstY || dy > lastY || occupied[static_cast<std::size_t>(dy - firstY) * across + static_cast<std::size_t>(dx - firstX)]) return;
                const Point at{centre.x + dx * grid, centre.y + dy * grid};
                const double away = std::hypot(static_cast<double>(at.x - wanted.x), static_cast<double>(at.y - wanted.y));
                if (away >= nearest || !fits(index, at, false)) return;
                nearest = away;
                found = at;
                any = true;
            };
            // The rim of the ring only, and of that what lies on the board.
            for (Coord dx = std::max<Coord>(-ring, firstX); dx <= std::min<Coord>(ring, lastX); ++dx) {
                if (std::abs(dx) == ring) {
                    for (Coord dy = std::max<Coord>(-ring, firstY); dy <= std::min<Coord>(ring, lastY); ++dy) look(dx, dy);
                } else {
                    look(dx, -ring);
                    look(dx, ring);
                }
            }
            if (any) return true;
        }
        return false;
    };
    const auto wantedPlace = [&](int index, Point fallback) {
        double x = 0, y = 0, weight = 0;
        for (const auto& [other, nets] : wired[static_cast<std::size_t>(index)]) {
            if (!standing[static_cast<std::size_t>(other)]) continue;
            x += static_cast<double>(board.footprints[static_cast<std::size_t>(other)].position.x) * nets;
            y += static_cast<double>(board.footprints[static_cast<std::size_t>(other)].position.y) * nets;
            weight += nets;
        }
        return weight > 0 ? Point{static_cast<Coord>(x / weight), static_cast<Coord>(y / weight)} : fallback;
    };

    const Point middle{(left + right) / 2, (bottom + top) / 2};
    std::vector<char> done(count, 0);
    // Rooms no place was found for: nothing that size is looked for again, the board only gets fuller.
    std::vector<std::tuple<Side, bool, Coord, Coord>> hopeless;
    const auto noHope = [&](int index) {
        const Room& room = rooms[static_cast<std::size_t>(index)];
        for (const auto& [side, bored, w, h] : hopeless) {
            if (side == board.footprints[static_cast<std::size_t>(index)].side && (!bored || through[static_cast<std::size_t>(index)]) && room.right - room.left >= w && room.top - room.bottom >= h) return true;
        }
        return false;
    };
    const auto smdOnly = [](const Footprint& f) { return std::all_of(f.pads.begin(), f.pads.end(), [](const Pad& pad) { return pad.type == PadType::Smd; }); };
    for (int index : order) {
        Footprint& part = board.footprints[static_cast<std::size_t>(index)];
        const Point wanted = wantedPlace(index, middle);
        bool anchored = false;
        for (const auto& [other, nets] : wired[static_cast<std::size_t>(index)]) anchored = anchored || standing[static_cast<std::size_t>(other)];
        const double rotationWas = part.rotation;
        const Side sideWas = part.side;
        // Where it wants to stand: by what it is wired to. A connector or header wired to nothing that
        // stands yet belongs to an edge of the board, not to its middle; the edge is chosen by where it comes nearest.
        std::vector<Point> wishes{wanted};
        if (!anchored && !smdOnly(part)) wishes = {{middle.x, bottom}, {middle.x, top}, {left, middle.y}, {right, middle.y}};
        // As it stands; then turned; then, with no room at all, the same on the other side.
        bool has = false;
        Point best{};
        double bestScore = 1e300, bestRotation = rotationWas;
        Side bestSide = sideWas;
        for (int flip = 0; flip < (options.bothSides && smdOnly(part) ? 2 : 1) && !has; ++flip) {
            part.side = flip ? (sideWas == Side::Front ? Side::Back : Side::Front) : sideWas;
            for (int turn = 0; turn < (options.rotate ? 2 : 1); ++turn) {
                part.rotation = rotationWas + 90.0 * turn;
                rooms[static_cast<std::size_t>(index)] = roomOf(part);
                if (noHope(index)) continue;
                for (Point wish : wishes) {
                    Point found;
                    if (!settle(index, wish, found)) {
                        const Room& room = rooms[static_cast<std::size_t>(index)];
                        hopeless.emplace_back(part.side, static_cast<bool>(through[static_cast<std::size_t>(index)]), room.right - room.left, room.top - room.bottom);
                        break;   // no place anywhere: from another wish neither
                    }
                    // Turned only for a real gain - more than a step of the grid nearer. A surface-mount part
                    // wired to nothing that stands yet is turned only when it has no room otherwise.
                    double score = std::hypot(static_cast<double>(found.x - wish.x), static_cast<double>(found.y - wish.y));
                    if (wishes.size() > 1) {
                        // At an edge: how far the middle of its room stands from that edge.
                        const Room& room = rooms[static_cast<std::size_t>(index)];
                        const double cx = static_cast<double>(found.x) + static_cast<double>(room.left + room.right) / 2;
                        const double cy = static_cast<double>(found.y) + static_cast<double>(room.bottom + room.top) / 2;
                        score = wish.y == bottom ? cy - static_cast<double>(bottom) : wish.y == top ? static_cast<double>(top) - cy
                              : wish.x == left ? cx - static_cast<double>(left) : static_cast<double>(right) - cx;
                    }
                    if (turn) score += anchored || wishes.size() > 1 ? static_cast<double>(grid) : 1e15;
                    if (score < bestScore) {
                        has = true;
                        best = found, bestScore = score, bestRotation = part.rotation, bestSide = part.side;
                    }
                }
            }
        }
        if (has) {
            part.rotation = std::fmod(bestRotation, 360.0);
            part.side = bestSide;
            rooms[static_cast<std::size_t>(index)] = roomOf(part);
            part.position = best;
            standing[static_cast<std::size_t>(index)] = 1;
            done[static_cast<std::size_t>(index)] = wishes.size() > 1 ? 2 : 1;  // 2: stands at an edge and stays there
            ++result.placed;
            if (part.side != sideWas) ++result.flipped;
        } else {
            part.rotation = rotationWas;
            part.side = sideWas;
            rooms[static_cast<std::size_t>(index)] = roomOf(part);
            result.noRoom.push_back(part.reference);
        }
    }
    // Once more with everything on the board: each part is taken up and put down nearest to all it is wired to.
    for (int pass = 0; pass < 2; ++pass) {
        for (int index : order) {
            if (done[static_cast<std::size_t>(index)] != 1) continue;
            const Point was = board.footprints[static_cast<std::size_t>(index)].position;
            standing[static_cast<std::size_t>(index)] = 0;
            Point found;
            board.footprints[static_cast<std::size_t>(index)].position = settle(index, wantedPlace(index, was), found) ? found : was;
            standing[static_cast<std::size_t>(index)] = 1;
        }
    }

    // ---- shorter connections that cross less ----------------------------------------
    // The pins of a net are joined by the shortest tree; a crossing counts as 3 mm, about what the via it costs does.
    struct Wire {
        Vec2 a, b;
        Vec2 low, high;
    };
    const double kCrossing = 3e6;
    std::vector<std::vector<int>> netsOf(count);
    for (std::size_t n = 0; n < joined.size(); ++n) {
        for (const Pin& pin : joined[n]) {
            std::vector<int>& mine = netsOf[static_cast<std::size_t>(pin.part)];
            if (mine.empty() || mine.back() != static_cast<int>(n)) mine.push_back(static_cast<int>(n));
        }
    }
    const auto wiresOf = [&](int net) {
        std::vector<Wire> wires;
        std::vector<Vec2> at;
        std::vector<int> part;
        for (const Pin& pin : joined[static_cast<std::size_t>(net)]) {
            if (!standing[static_cast<std::size_t>(pin.part)]) continue;
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(pin.part)];
            at.push_back(toVec(padPosition(footprint, footprint.pads[static_cast<std::size_t>(pin.pad)])));
            part.push_back(pin.part);
        }
        const std::size_t size = at.size();
        if (size < 2) return wires;
        std::vector<double> away(size, 1e300);
        std::vector<std::size_t> from(size, 0);
        std::vector<char> in(size, 0);
        away[0] = 0;
        for (std::size_t step = 0; step < size; ++step) {
            std::size_t next = size;
            for (std::size_t k = 0; k < size; ++k) {
                if (!in[k] && (next == size || away[k] < away[next])) next = k;
            }
            in[next] = 1;
            // Two pins of one part are no connection the place of parts could change.
            if (step > 0 && part[next] != part[from[next]]) {
                const Vec2 a = at[from[next]], b = at[next];
                wires.push_back({a, b, {std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)}});
            }
            for (std::size_t k = 0; k < size; ++k) {
                const double d = part[k] == part[next] ? 0 : std::hypot(at[k].x - at[next].x, at[k].y - at[next].y);
                if (!in[k] && d < away[k]) away[k] = d, from[k] = next;
            }
        }
        return wires;
    };
    const auto lengthOf = [](const std::vector<Wire>& wires) {
        double sum = 0;
        for (const Wire& w : wires) sum += std::hypot(w.b.x - w.a.x, w.b.y - w.a.y);
        return sum;
    };
    long long work = 0;   // crossings looked at: a bound on the time that is the same on every computer
    const auto crossingsOf = [&](const std::vector<Wire>& one, const std::vector<Wire>& other) {
        int found = 0;
        for (const Wire& p : one) {
            for (const Wire& q : other) {
                ++work;
                if (p.low.x >= q.high.x || q.low.x >= p.high.x || p.low.y >= q.high.y || q.low.y >= p.high.y) continue;
                const auto side = [](Vec2 a, Vec2 b, Vec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
                if (side(p.a, p.b, q.a) * side(p.a, p.b, q.b) < 0 && side(q.a, q.b, p.a) * side(q.a, q.b, p.b) < 0) ++found;
            }
        }
        return found;
    };
    std::vector<std::vector<Wire>> wires(joined.size());
    for (std::size_t n = 0; n < joined.size(); ++n) wires[n] = wiresOf(static_cast<int>(n));
    // What the wires of some nets cost, among themselves and against all others.
    const auto costOf = [&](const std::vector<int>& nets) {
        double cost = 0;
        for (std::size_t k = 0; k < nets.size(); ++k) {
            const std::vector<Wire>& mine = wires[static_cast<std::size_t>(nets[k])];
            cost += lengthOf(mine);
            for (std::size_t n = 0; n < wires.size(); ++n) {
                const auto place = std::lower_bound(nets.begin(), nets.end(), static_cast<int>(n));
                const bool own = place != nets.end() && *place == static_cast<int>(n);
                if (own && place - nets.begin() <= static_cast<std::ptrdiff_t>(k)) continue;   // each pair once
                cost += kCrossing * crossingsOf(mine, wires[n]);
            }
        }
        return cost;
    };
    const auto refresh = [&](const std::vector<int>& nets) {
        for (int n : nets) wires[static_cast<std::size_t>(n)] = wiresOf(n);
    };
    // Tries a change of one or two parts: kept when the cost falls by a tenth of a millimetre at least.
    struct Stand {
        int part;
        Point position;
        double rotation;
        Side side;
    };
    const auto put = [&](const Stand& stand) {
        Footprint& part = board.footprints[static_cast<std::size_t>(stand.part)];
        const bool turned = part.rotation != stand.rotation || part.side != stand.side;
        part.position = stand.position;
        part.rotation = stand.rotation;
        part.side = stand.side;
        if (turned) rooms[static_cast<std::size_t>(stand.part)] = roomOf(part);
    };
    const auto standOf = [&](int index) {
        const Footprint& part = board.footprints[static_cast<std::size_t>(index)];
        return Stand{index, part.position, part.rotation, part.side};
    };
    const auto attempt = [&](const std::vector<Stand>& next, const std::vector<int>& nets, double before) {
        std::vector<Stand> was;
        for (const Stand& stand : next) was.push_back(standOf(stand.part));
        for (const Stand& stand : next) put(stand);
        bool good = true;
        for (const Stand& stand : next) good = good && fits(stand.part, stand.position);
        if (good) {
            refresh(nets);
            if (costOf(nets) < before - 1e5) return true;
        }
        for (const Stand& stand : was) put(stand);
        if (good) refresh(nets);
        return false;
    };
    const long long kMostWork = 400'000'000;
    for (int pass = 0; options.improve && pass < 6 && work < kMostWork; ++pass) {
        bool better = false;
        for (int index : order) {
            const std::size_t at = static_cast<std::size_t>(index);
            if (done[at] != 1 || netsOf[at].empty() || work >= kMostWork) continue;
            // To where its pins would be nearest to those they are joined to, and turned in place or there.
            const std::vector<int> nets = netsOf[at];
            for (int turn = 0; turn < (options.rotate ? 4 : 1); ++turn) {
                const Stand now = standOf(index);
                const double before = costOf(nets);
                Stand next = now;
                next.rotation = std::fmod(now.rotation + 90.0 * turn, 360.0);
                if (turn > 0 && attempt({next}, nets, before)) {
                    better = true;
                    continue;
                }
                put(next);
                std::vector<Coord> xs, ys;
                for (int n : nets) {
                    for (const Pin& mine : joined[static_cast<std::size_t>(n)]) {
                        if (mine.part != index) continue;
                        const Footprint& part = board.footprints[at];
                        const Point from = padPosition(part, part.pads[static_cast<std::size_t>(mine.pad)]);
                        for (const Pin& other : joined[static_cast<std::size_t>(n)]) {
                            if (other.part == index || !standing[static_cast<std::size_t>(other.part)]) continue;
                            const Footprint& there = board.footprints[static_cast<std::size_t>(other.part)];
                            const Point to = padPosition(there, there.pads[static_cast<std::size_t>(other.pad)]);
                            xs.push_back(to.x - (from.x - part.position.x));
                            ys.push_back(to.y - (from.y - part.position.y));
                        }
                    }
                }
                if (!xs.empty()) {
                    std::nth_element(xs.begin(), xs.begin() + static_cast<std::ptrdiff_t>(xs.size() / 2), xs.end());
                    std::nth_element(ys.begin(), ys.begin() + static_cast<std::ptrdiff_t>(ys.size() / 2), ys.end());
                    standing[at] = 0;
                    const bool found = settle(index, {xs[xs.size() / 2], ys[ys.size() / 2]}, next.position);
                    standing[at] = 1;
                    put(now);
                    if (found && attempt({next}, nets, before)) better = true;
                } else {
                    put(now);
                }
            }
            // In exchange for another part: each takes the place of the other.
            for (int other : order) {
                const std::size_t there = static_cast<std::size_t>(other);
                if (other <= index || done[there] != 1 || work >= kMostWork) continue;
                Stand one = standOf(index), two = standOf(other);
                if (one.side != two.side) continue;
                std::swap(one.position, two.position);
                // Not looked at when the two could not stand so: most pairs of unlike parts.
                std::vector<int> both = nets;
                both.insert(both.end(), netsOf[there].begin(), netsOf[there].end());
                std::sort(both.begin(), both.end());
                both.erase(std::unique(both.begin(), both.end()), both.end());
                const std::vector<Stand> was{standOf(index), standOf(other)};
                put(one), put(two);
                const bool room = fits(index, one.position) && fits(other, two.position);
                put(was[0]), put(was[1]);
                if (room && attempt({one, two}, both, costOf(both))) better = true;
            }
        }
        if (!better) break;
    }
    for (std::size_t k = 0; k < count; ++k) result.turned += done[k] != 0 && board.footprints[k].rotation != rotations[k];
    for (std::size_t n = 0; n < wires.size(); ++n) {
        result.wiresMm += lengthOf(wires[n]) / 1e6;
        for (std::size_t m = n + 1; m < wires.size(); ++m) result.crossings += crossingsOf(wires[n], wires[m]);
    }
    return result;
}

}  // namespace

PlaceResult autoPlace(Board& board, const PlaceOptions& options) {
    Board best = board;
    PlaceOptions now = options;
    PlaceResult result = placeOnce(best, now);
    // Not all found room: everything once more, closer together. The first try that places the most is kept.
    const Coord narrowest = std::min(options.channel, std::max(board.rules.courtyardClearance, Coord{0}));
    for (int attempt = 0; attempt < 2 && options.tighten && !result.noRoom.empty() && now.channel > narrowest; ++attempt) {
        now.channel = attempt == 0 ? std::max(narrowest, options.channel / 2) : narrowest;
        now.grid = std::min(options.grid, attempt == 0 ? fromMm(0.25) : fromMm(0.1));
        Board tried = board;
        PlaceResult closer = placeOnce(tried, now);
        if (closer.placed > result.placed) {
            result = std::move(closer);
            best = std::move(tried);
        }
    }
    board = std::move(best);
    return result;
}

namespace {

// A rectilinear outline without repeated corners or corners in the middle of a straight side.
std::vector<Point> tidyOutline(const std::vector<Point>& corners) {
    std::vector<Point> kept;
    for (Point p : corners) {
        if (kept.empty() || kept.back() != p) kept.push_back(p);
    }
    while (kept.size() > 1 && kept.front() == kept.back()) kept.pop_back();
    bool changed = true;
    while (changed && kept.size() > 3) {
        changed = false;
        for (std::size_t i = 0; i < kept.size(); ++i) {
            const Point a = kept[(i + kept.size() - 1) % kept.size()], b = kept[i], c = kept[(i + 1) % kept.size()];
            if ((a.x == b.x && b.x == c.x) || (a.y == b.y && b.y == c.y)) {
                kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
                break;
            }
        }
    }
    return kept;
}

// The slots round the boards of a panel with tabs, as cut-outs, and the mouse bites of the tabs.
// The slots form a lattice: strips along the rows and columns, crossing in squares. Every edge of a
// board has a tab at least, so the lattice falls apart into crosses (a square with an arm up to the
// nearest tab each way) and the pieces between two tabs of an edge.
// The tabs of a strip are given from the start of each of its edges: `rowTabs[j]` for the strips along
// the rows (j = 0 below the first row of boards), `columnTabs[i]` for those along the columns.
void addTabs(Board& panel, PanelResult& result, const PanelOptions& options, Coord w, Coord h,
             const std::vector<std::vector<Coord>>& rowTabs, const std::vector<std::vector<Coord>>& columnTabs) {
    const Coord frame = options.rail, g = options.gap, half = options.tabWidth / 2;
    const int columns = options.columns, rows = options.rows;
    const auto columnX = [&](int i) { return frame + static_cast<Coord>(i) * (w + g); };  // left side of vertical strip i
    const auto rowY = [&](int j) { return frame + static_cast<Coord>(j) * (h + g); };     // low side of horizontal strip j
    for (int j = 0; j <= rows; ++j) {
        for (int i = 0; i <= columns; ++i) {
            const Coord x0 = columnX(i), x1 = x0 + g, y0 = rowY(j), y1 = y0 + g;
            // Each arm reaches from the square to the nearest tab of its edge.
            const std::vector<Coord>& across = rowTabs[static_cast<std::size_t>(j)];
            const std::vector<Coord>& along = columnTabs[static_cast<std::size_t>(i)];
            const Coord left = i > 0 ? w - across.back() - half : 0, right = i < columns ? across.front() - half : 0;
            const Coord down = j > 0 ? h - along.back() - half : 0, up = j < rows ? along.front() - half : 0;
            panel.cutouts.push_back(tidyOutline({{x0, y0 - down}, {x1, y0 - down}, {x1, y0}, {x1 + right, y0}, {x1 + right, y1}, {x1, y1},
                                                 {x1, y1 + up}, {x0, y1 + up}, {x0, y1}, {x0 - left, y1}, {x0 - left, y0}, {x0, y0}}));
        }
    }
    // The pieces of slot between two tabs of an edge.
    const auto between = [&](const std::vector<Coord>& middles, auto&& piece) {
        for (std::size_t k = 0; k + 1 < middles.size(); ++k) piece(middles[k] + half, middles[k + 1] - half);
    };
    int number = 0;
    // A tab across a strip, `across` the direction of the strip; the rows of holes lie along the board edges it joins.
    const auto tab = [&](Point middle, bool horizontalStrip, bool boardBefore, bool boardAfter) {
        ++result.tabs;
        Footprint bites;
        bites.name = "MouseBites";
        bites.reference = "MB" + std::to_string(++number);
        bites.position = middle;
        const int count = static_cast<int>((options.tabWidth - options.biteDrill) / options.biteSpacing) + 1;
        const Coord first = -static_cast<Coord>(count - 1) * options.biteSpacing / 2;
        for (const auto& [wanted, edge] : {std::pair{boardBefore, -g / 2}, std::pair{boardAfter, g - g / 2}}) {
            if (!wanted) continue;
            for (int k = 0; k < count; ++k) {
                Pad hole;
                hole.name = std::to_string(bites.pads.size() + 1);
                hole.type = PadType::Mechanical;
                hole.shape = PadShape::Circle;
                hole.width = hole.height = hole.drill = options.biteDrill;
                const Coord along = first + static_cast<Coord>(k) * options.biteSpacing;
                hole.offset = horizontalStrip ? Point{along, edge} : Point{edge, along};
                bites.pads.push_back(hole);
                ++result.bites;
            }
        }
        panel.footprints.push_back(std::move(bites));
    };
    for (int j = 0; j <= rows; ++j) {
        for (int i = 0; i < columns; ++i) {
            const Coord start = columnX(i) + g, y0 = rowY(j);
            const std::vector<Coord>& middles = rowTabs[static_cast<std::size_t>(j)];
            between(middles, [&](Coord a, Coord b) { panel.cutouts.push_back({{start + a, y0}, {start + b, y0}, {start + b, y0 + g}, {start + a, y0 + g}}); });
            for (Coord middle : middles) tab({start + middle, y0 + g / 2}, true, j > 0, j < rows);
        }
    }
    for (int i = 0; i <= columns; ++i) {
        for (int j = 0; j < rows; ++j) {
            const Coord start = rowY(j) + g, x0 = columnX(i);
            const std::vector<Coord>& middles = columnTabs[static_cast<std::size_t>(i)];
            between(middles, [&](Coord a, Coord b) { panel.cutouts.push_back({{x0, start + a}, {x0 + g, start + a}, {x0 + g, start + b}, {x0, start + b}}); });
            for (Coord middle : middles) tab({x0 + g / 2, start + middle}, false, i > 0, i < columns);
        }
    }
}

// Where a ray from `start` going `dir` (one of the four axis directions) first meets the outline: the
// distance, or -1 when it does not within `reach`.
Coord rayToOutline(const std::vector<Point>& outline, Point start, int dx, int dy, Coord reach) {
    double best = -1;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Point a = outline[i], b = outline[(i + 1) % outline.size()];
        double along = -1;
        if (dy != 0) {  // a vertical ray at x = start.x
            if ((a.x < start.x && b.x < start.x) || (a.x > start.x && b.x > start.x)) continue;
            double y;
            if (a.x == b.x) y = dy > 0 ? std::min(a.y, b.y) : std::max(a.y, b.y);
            else y = a.y + static_cast<double>(b.y - a.y) * static_cast<double>(start.x - a.x) / static_cast<double>(b.x - a.x);
            along = (y - static_cast<double>(start.y)) * dy;
        } else {        // a horizontal ray at y = start.y
            if ((a.y < start.y && b.y < start.y) || (a.y > start.y && b.y > start.y)) continue;
            double x;
            if (a.y == b.y) x = dx > 0 ? std::min(a.x, b.x) : std::max(a.x, b.x);
            else x = a.x + static_cast<double>(b.x - a.x) * static_cast<double>(start.y - a.y) / static_cast<double>(b.y - a.y);
            along = (x - static_cast<double>(start.x)) * dx;
        }
        if (along >= -1 && along <= static_cast<double>(reach) && (best < 0 || along < best)) best = std::max(0.0, along);
    }
    return best < 0 ? -1 : static_cast<Coord>(std::llround(best));
}

bool insidePaths(const Clipper2Lib::Paths64& paths, Point p) {
    bool inside = false;
    for (const Clipper2Lib::Path64& path : paths) {
        if (Clipper2Lib::PointInPolygon(Clipper2Lib::Point64(p.x, p.y), path) == Clipper2Lib::PointInPolygonResult::IsInside) inside = !inside;
    }
    return inside;
}

// The slots and tabs of a panel for a board whose outline is not a rectangle. A slot `gap` wide is milled
// along the outline of every copy; the copies hang on tabs that start on their edge, square to a side of
// the box round the board, and reach across the slot to what stays: the frame, the material left between
// the copies or the next copy. Every tab has its holes along the board edges it joins, each hole on the
// edge where its own line meets it. Material the slots leave without any hold falls out and is milled too.
std::string addTabsAround(Board& panel, PanelResult& result, const PanelOptions& options, const Board& board,
                          const std::vector<Point>& offsets, const std::vector<Shape>& copper, Coord left, Coord bottom, Coord right, Coord top) {
    using Clipper2Lib::Path64;
    using Clipper2Lib::Paths64;
    const auto path = [](const std::vector<Point>& points, Point by) {
        Path64 out;
        for (Point p : points) out.emplace_back(p.x + by.x, p.y + by.y);
        return out;
    };
    const Coord g = options.gap;
    Paths64 boards;
    for (Point by : offsets) boards.push_back(path(board.outline, by));
    boards = Clipper2Lib::Union(boards, Clipper2Lib::FillRule::NonZero);
    const Paths64 grown = Clipper2Lib::InflatePaths(boards, static_cast<double>(g), Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2.0, 5'000);
    const Paths64 inner{path({{options.rail, options.rail}, {result.width - options.rail, options.rail},
                              {result.width - options.rail, result.height - options.rail}, {options.rail, result.height - options.rail}}, {0, 0})};
    const Paths64 slots = Clipper2Lib::Difference(Clipper2Lib::Intersect(grown, inner, Clipper2Lib::FillRule::NonZero), boards, Clipper2Lib::FillRule::NonZero);

    const double reach = static_cast<double>(board.rules.holeClearance) + static_cast<double>(options.biteDrill) / 2 + 2.0;
    // The copper near the side being tried: holes are no deeper in than `deepest`, so only that band counts.
    std::vector<const Shape*> nearSide;
    const auto clearOfCopper = [&](Point hole, Point by) {
        const Vec2 at = toVec(Point{hole.x - by.x, hole.y - by.y});
        for (const Shape* shape : nearSide) {
            if (distance(at, *shape) < reach) return false;
        }
        return true;
    };
    const auto copyAt = [&](Point p) {
        for (std::size_t c = 0; c < offsets.size(); ++c) {
            if (insidePolygon(toVec(Point{p.x - offsets[c].x, p.y - offsets[c].y}), board.outline)) return static_cast<int>(c);
        }
        return -1;
    };
    Paths64 tabs;
    int number = 0;
    std::vector<bool> held(offsets.size(), false);
    const Coord deepest = fromMm(5);  // a tab reaches no farther in than this from the box round the board
    const Coord step = fromMm(0.05);
    for (std::size_t c = 0; c < offsets.size(); ++c) {
        const int column = static_cast<int>(c) % options.columns, row = static_cast<int>(c) / options.columns;
        const Point by = offsets[c];
        // The sides of the box, with the inward direction. Between two copies only the left or lower one
        // puts tabs: one tab joins both.
        struct Side {
            Point start;
            int alongX, alongY, inX, inY;
            Coord length;
        };
        std::vector<Side> sides{{{left, top}, 1, 0, 0, -1, right - left}, {{right, bottom}, 0, 1, -1, 0, top - bottom}};
        if (row == 0) sides.push_back({{left, bottom}, 1, 0, 0, 1, right - left});
        if (column == 0) sides.push_back({{left, bottom}, 0, 1, 1, 0, top - bottom});
        for (const Side& side : sides) {
            {
                // The band of the board along this side, as deep as a tab reaches and as far as a hole keeps clear.
                const double margin = reach + static_cast<double>(deepest);
                const double edge = side.inY != 0 ? static_cast<double>(side.start.y) : static_cast<double>(side.start.x);
                nearSide.clear();
                for (const Shape& shape : copper) {
                    const Vec2 low = shape.min(), high = shape.max();
                    const double from = side.inY != 0 ? low.y : low.x, to = side.inY != 0 ? high.y : high.x;
                    const double inward = side.inX + side.inY;  // +1 or -1
                    const bool near = inward > 0 ? from <= edge + margin : to >= edge - margin;
                    if (near) nearSide.push_back(&shape);
                }
            }
            int wantedCount = options.tabsPerEdge > 0 ? options.tabsPerEdge : 1 + static_cast<int>(side.length / fromMm(60));
            const Coord room = options.tabWidth + fromMm(1);
            wantedCount = std::min<int>(wantedCount, static_cast<int>((side.length - fromMm(1)) / room));
            Coord lastEnd = -fromMm(1);
            for (int k = 0; k < wantedCount; ++k) {
                const Coord wanted = static_cast<Coord>(std::llround(static_cast<double>(side.length) * (k + 0.5) / wantedCount));
                // The width of this tab: as asked, or narrower (fewer holes) where copper comes near the edge
                // everywhere along the side, before it is put on the copper.
                Coord tabHalf = options.tabWidth / 2, tabFirst = 0;
                int tabCount = 0;
                const auto useWidth = [&](Coord width) {
                    tabHalf = width / 2;
                    tabCount = static_cast<int>((width - options.biteDrill) / options.biteSpacing) + 1;
                    tabFirst = -static_cast<Coord>(tabCount - 1) * options.biteSpacing / 2;
                };
                std::vector<Coord> widths{options.tabWidth};
                const Coord narrowest = std::max<Coord>(fromMm(2), options.biteDrill + 2 * options.biteSpacing);
                for (const double part : {0.75, 0.5}) {
                    const Coord width = static_cast<Coord>(std::llround(static_cast<double>(options.tabWidth) * part));
                    if (width >= narrowest && width < widths.back()) widths.push_back(width);
                }
                useWidth(options.tabWidth);
                // Where along the side the tab can go: hits the board everywhere across its width, not deep, holes clear.
                const auto tryAt = [&](Coord middle, bool needClear, std::vector<Point>& near, Coord& depth) {
                    if (middle - tabHalf < lastEnd + fromMm(1) || middle - tabHalf < fromMm(0.5) || middle + tabHalf > side.length - fromMm(0.5)) return false;
                    near.clear();
                    depth = 0;
                    Coord shallow = deepest;
                    for (int q = -1; q <= tabCount; ++q) {
                        // the two sides of the tab, then each hole
                        const Coord lateral = q < 0 ? -tabHalf : q == tabCount ? tabHalf : tabFirst + static_cast<Coord>(q) * options.biteSpacing;
                        const Point from{side.start.x + side.alongX * (middle + lateral), side.start.y + side.alongY * (middle + lateral)};
                        const Coord d = rayToOutline(board.outline, from, side.inX, side.inY, deepest);
                        if (d < 0) return false;
                        depth = std::max(depth, d);
                        shallow = std::min(shallow, d);
                        if (q >= 0 && q < tabCount) {
                            const Point hole{from.x + side.inX * d + by.x, from.y + side.inY * d + by.y};
                            if (needClear && !clearOfCopper(hole, by)) return false;
                            near.push_back(hole);
                        }
                    }
                    return true;
                };
                std::vector<Point> near;
                Coord depth = 0, chosen = wanted;
                bool found = false;
                for (const Coord width : widths) {
                    useWidth(width);
                    found = tryAt(wanted, true, near, depth);
                    for (Coord shift = fromMm(0.25); !found && shift < side.length; shift += fromMm(0.25)) {
                        for (const Coord tried : {wanted - shift, wanted + shift}) {
                            if (tryAt(tried, true, near, depth)) {
                                chosen = tried, found = true;
                                break;
                            }
                        }
                    }
                    if (found) {
                        if (width < options.tabWidth) ++result.narrowTabs;
                        break;
                    }
                }
                if (!found) {
                    useWidth(options.tabWidth);
                    // No place with the holes clear: the nearest where the tab meets the board, told as on copper.
                    for (Coord shift = 0; !found && shift < side.length; shift += fromMm(0.25)) {
                        for (const Coord tried : {wanted - shift, wanted + shift}) {
                            if (tryAt(tried, false, near, depth)) {
                                chosen = tried, found = true;
                                ++result.tabsOnCopper;
                                break;
                            }
                        }
                    }
                }
                if (!found) continue;
                lastEnd = chosen + tabHalf;
                // Out from the box across the slot to what stays.
                const Point middleOnBox{side.start.x + side.alongX * chosen + by.x, side.start.y + side.alongY * chosen + by.y};
                // From the board edge at the middle of the tab, outwards while in the slot; `out` is from the box.
                const Coord edgeIn = std::max<Coord>(0, rayToOutline(board.outline, {middleOnBox.x - by.x, middleOnBox.y - by.y}, side.inX, side.inY, deepest));
                Coord out = -edgeIn;
                while (out < g + fromMm(10) && insidePaths(slots, {middleOnBox.x - side.inX * (out + step), middleOnBox.y - side.inY * (out + step)})) out += step;
                out = std::max<Coord>(out + step, 0);
                // The tab, from inside the board to inside what holds it.
                const Coord inEnd = depth + fromMm(0.3), outEnd = out + fromMm(0.3);
                const auto at = [&](Coord lateral, Coord in) {
                    return Point{middleOnBox.x + side.alongX * lateral + side.inX * in, middleOnBox.y + side.alongY * lateral + side.inY * in};
                };
                tabs.push_back(path({at(-tabHalf, inEnd), at(tabHalf, inEnd), at(tabHalf, -outEnd), at(-tabHalf, -outEnd)}, {0, 0}));
                held[c] = true;
                // The holes: on this board's edge, and on the next copy's if the tab holds on to it.
                Footprint bites;
                bites.name = "MouseBites";
                bites.reference = "MB" + std::to_string(++number);
                bites.position = middleOnBox;
                std::vector<Point> holes = near;
                const int other = copyAt({middleOnBox.x - side.inX * (out + fromMm(0.2)), middleOnBox.y - side.inY * (out + fromMm(0.2))});
                if (other >= 0 && other != static_cast<int>(c)) {
                    held[static_cast<std::size_t>(other)] = true;
                    const Point otherBy = offsets[static_cast<std::size_t>(other)];
                    for (int q = 0; q < tabCount; ++q) {
                        const Coord lateral = tabFirst + static_cast<Coord>(q) * options.biteSpacing;
                        const Point from{middleOnBox.x + side.alongX * lateral - side.inX * (out - g - fromMm(1)) - otherBy.x,
                                         middleOnBox.y + side.alongY * lateral - side.inY * (out - g - fromMm(1)) - otherBy.y};
                        const Coord d = rayToOutline(board.outline, {from.x, from.y}, -side.inX, -side.inY, g + fromMm(12));
                        if (d >= 0) holes.push_back({from.x - side.inX * d + otherBy.x, from.y - side.inY * d + otherBy.y});
                    }
                }
                for (Point hole : holes) {
                    Pad pad;
                    pad.name = std::to_string(bites.pads.size() + 1);
                    pad.type = PadType::Mechanical;
                    pad.shape = PadShape::Circle;
                    pad.width = pad.height = pad.drill = options.biteDrill;
                    pad.offset = {hole.x - middleOnBox.x, hole.y - middleOnBox.y};
                    bites.pads.push_back(pad);
                    ++result.bites;
                }
                ++result.tabs;
                panel.footprints.push_back(std::move(bites));
            }
        }
    }
    for (std::size_t c = 0; c < held.size(); ++c) {
        if (!held[c]) return "board " + std::to_string(c + 1) + " of the panel has no place for a tab: its edge is more than 5 mm in from the box round it everywhere, or the edges are too short";
    }
    const Paths64 cut = Clipper2Lib::Difference(slots, tabs, Clipper2Lib::FillRule::NonZero);
    // Kept apart into pieces; a piece with holes has material in it that nothing holds - an island between the
    // slots. It falls out, so it is milled with the slot. A board in such a hole would hang on nothing.
    Clipper2Lib::PolyTree64 tree;
    Clipper2Lib::Clipper64 clipper;
    clipper.AddSubject(cut);
    clipper.Execute(Clipper2Lib::ClipType::Union, Clipper2Lib::FillRule::NonZero, tree);
    std::string trouble;
    const std::function<void(const Clipper2Lib::PolyPath64&)> walk = [&](const Clipper2Lib::PolyPath64& node) {
        for (std::size_t i = 0; i < node.Count(); ++i) {
            const Clipper2Lib::PolyPath64& piece = *node.Child(i);
            std::vector<Point> outline;
            for (const auto& p : piece.Polygon()) outline.push_back({p.x, p.y});
            panel.cutouts.push_back(outline);
            for (std::size_t h = 0; h < piece.Count(); ++h) {
                const Clipper2Lib::PolyPath64& hole = *piece.Child(h);
                for (Point by : offsets) {
                    for (Point corner : board.outline) {
                        const Point p{corner.x + by.x, corner.y + by.y};
                        if (Clipper2Lib::PointInPolygon(Clipper2Lib::Point64(p.x, p.y), hole.Polygon()) == Clipper2Lib::PointInPolygonResult::IsInside) {
                            trouble = "a board of the panel would hang on nothing: no tab of it reaches the frame";
                        }
                    }
                }
                walk(hole);  // islands in the island
            }
        }
    };
    walk(tree);
    return trouble;
}

}  // namespace

namespace {
PanelResult makePanelWith(const Board& board, const PanelOptions& options, Board& panel, bool aroundOutline);
}

PanelResult makePanel(const Board& board, const PanelOptions& options, Board& panel) {
    PanelResult result = makePanelWith(board, options, panel, false);
    // A rectangle whose edges have copper near them all along: the slot milled along the outline lets every
    // tab go its own way and be narrower where it must. Taken when it puts fewer tabs on the copper.
    if (result.done && options.parting == PanelOptions::Parting::Tabs && result.tabsOnCopper > 0) {
        Board other;
        const PanelResult around = makePanelWith(board, options, other, true);
        if (around.done && around.tabsOnCopper < result.tabsOnCopper) {
            panel = std::move(other);
            return around;
        }
    }
    return result;
}

namespace {

PanelResult makePanelWith(const Board& board, const PanelOptions& options, Board& panel, bool aroundOutline) {
    PanelResult result;
    if (options.columns < 1 || options.rows < 1 || options.columns > 400 || options.rows > 400 || options.columns * options.rows > 400 || options.gap < 0 || options.rail < 0) {
        result.reason = "columns and rows must be 1 at least, 400 boards at most, gap and rail not negative";
        return result;
    }
    if (board.outline.size() < 3) {
        result.reason = "the board has no outline";
        return result;
    }
    Coord left = board.outline[0].x, right = left, bottom = board.outline[0].y, top = bottom;
    for (Point p : board.outline) left = std::min(left, p.x), right = std::max(right, p.x), bottom = std::min(bottom, p.y), top = std::max(top, p.y);
    // A rectangle has the exact lattice of straight slots; any other outline a slot milled along it.
    bool rectangular = board.outline.size() == 4;
    for (Point p : board.outline) {
        if ((p.x != left && p.x != right) || (p.y != bottom && p.y != top)) rectangular = false;
    }
    if (aroundOutline) rectangular = false;
    if (!rectangular && options.parting == PanelOptions::Parting::VCut) {
        result.reason = "V-cuts run straight across the whole panel, so only a rectangular board can be parted so; put this one on tabs";
        return result;
    }
    const Coord w = right - left, h = top - bottom;
    const bool tabs = options.parting == PanelOptions::Parting::Tabs;
    // With tabs the rails are a frame round the panel, and a slot runs round every board.
    const Coord frame = tabs ? options.rail : 0;
    const Coord slot = tabs ? options.gap : 0;
    const Coord panelWidth = tabs ? 2 * frame + options.columns * w + (options.columns + 1) * slot
                                  : options.columns * w + (options.columns - 1) * options.gap;
    // The copper of the board, for the mouse bites to keep clear of.
    std::vector<Shape> copper;
    if (tabs) {
        for (const Footprint& footprint : board.footprints) {
            for (const Pad& pad : footprint.pads) {
                if (pad.type != PadType::Mechanical) copper.push_back(padShape(footprint, pad));
            }
        }
        for (const Track& track : board.tracks) {
            const std::vector<Point> way = trackPoints(track);
            for (std::size_t i = 1; i < way.size(); ++i) copper.push_back(Shape::capsule(toVec(way[i - 1]), toVec(way[i]), static_cast<double>(track.width) / 2));
        }
        for (const Via& via : board.vias) copper.push_back(Shape::capsule(toVec(via.position), toVec(via.position), static_cast<double>(via.diameter) / 2));
    }
    const int biteCount = options.biteSpacing > 0 ? static_cast<int>((options.tabWidth - options.biteDrill) / options.biteSpacing) + 1 : 0;
    // Are the holes of a tab at `middle` along an edge clear of the copper? `edges` are the board edges the tab
    // joins: for each, where it starts and which way it runs.
    struct Edge {
        Point start;
        bool horizontal;
    };
    const auto clearAt = [&](Coord middle, const std::vector<Edge>& edges) {
        const double reach = static_cast<double>(board.rules.holeClearance) + static_cast<double>(options.biteDrill) / 2 + 2.0;
        for (const Edge& edge : edges) {
            for (int k = 0; k < biteCount; ++k) {
                const Coord along = middle - static_cast<Coord>(biteCount - 1) * options.biteSpacing / 2 + static_cast<Coord>(k) * options.biteSpacing;
                const Vec2 hole = toVec(edge.horizontal ? Point{edge.start.x + along, edge.start.y} : Point{edge.start.x, edge.start.y + along});
                for (const Shape& shape : copper) {
                    if (distance(hole, shape) < reach) return false;
                }
            }
        }
        return true;
    };
    // Where the tabs of an edge of `length` are: their middles from the start of the edge. Evenly spread,
    // each moved along the edge as little as it takes for its holes to keep clear of the copper.
    std::string tabTrouble;
    int tabsOnCopper = 0;
    const auto tabsAlong = [&](Coord length, const std::vector<Edge>& edges) {
        std::vector<Coord> middles;
        int count = options.tabsPerEdge > 0 ? options.tabsPerEdge : 1 + static_cast<int>(length / fromMm(60));
        // Between two tabs, and from a corner to a tab, there is 1 mm of slot at least.
        const Coord room = options.tabWidth + fromMm(1);
        count = std::min<int>(count, static_cast<int>((length - fromMm(1)) / room));
        if (count < 1) {
            tabTrouble = "an edge of " + std::to_string(toMm(length)).substr(0, 5) + " mm is too short for tabs " + std::to_string(toMm(options.tabWidth)).substr(0, 4) + " mm wide";
            return middles;
        }
        const Coord half = options.tabWidth / 2;
        for (int k = 0; k < count; ++k) {
            const Coord wanted = static_cast<Coord>(std::llround(static_cast<double>(length) * (k + 0.5) / count));
            // Between the tab before and the end of the edge, leaving room for the tabs after it.
            const Coord low = middles.empty() ? fromMm(1) + half : middles.back() + room;
            const Coord high = length - fromMm(1) - half - static_cast<Coord>(count - 1 - k) * room;
            Coord chosen = std::clamp(wanted, low, std::max(low, high));
            bool clear = edges.empty() || clearAt(chosen, edges);
            for (Coord step = fromMm(0.25); !clear && step <= length; step += fromMm(0.25)) {
                for (const Coord tried : {wanted - step, wanted + step}) {
                    if (tried < low || tried > high || !clearAt(tried, edges)) continue;
                    chosen = tried, clear = true;
                    break;
                }
                if (wanted - step < low && wanted + step > high) break;
            }
            if (!clear) ++tabsOnCopper;
            middles.push_back(chosen);
        }
        return middles;
    };
    if (tabs) {
        if (options.gap < fromMm(1) || options.gap > fromMm(10)) {
            result.reason = "with tabs the slot (gap) is 1 to 10 mm wide";
            return result;
        }
        if (options.rail < fromMm(3)) {
            result.reason = "with tabs the rails are a frame round the panel, 3 mm wide at least";
            return result;
        }
        if (options.tabWidth < fromMm(1) || options.tabWidth > fromMm(20) || options.tabsPerEdge < 0 || options.tabsPerEdge > 20) {
            result.reason = "tabs are 1 to 20 mm wide, at most 20 on an edge";
            return result;
        }
        if (options.biteDrill < fromMm(0.2) || options.biteDrill > fromMm(1.5) || options.biteSpacing <= options.biteDrill ||
            options.biteSpacing > fromMm(3) || options.biteDrill > options.tabWidth) {
            result.reason = "mouse bites are holes of 0.2 to 1.5 mm, set farther apart than they are wide (at most 3 mm) and not wider than the tab";
            return result;
        }
        if (rectangular) {
            tabsAlong(w, {});
            tabsAlong(h, {});
        }
        if (!tabTrouble.empty()) {
            result.reason = tabTrouble;
            return result;
        }
    }
    if (options.toolingHole < 0 || options.toolingHole > fromMm(10)) {
        result.reason = "a tooling hole is 10 mm at most";
        return result;
    }
    if (options.fiducials && options.rail < fromMm(3)) {
        result.reason = "marks for the cameras need rails of 3 mm at least";
        return result;
    }
    if (options.toolingHole > 0 && options.rail < options.toolingHole + fromMm(2)) {
        result.reason = "tooling holes need rails 2 mm wider than the hole";
        return result;
    }
    if ((options.fiducials || options.toolingHole > 0) && panelWidth < fromMm(30)) {
        result.reason = "marks and tooling holes need a panel 30 mm wide at least";
        return result;
    }
    result.width = panelWidth;
    result.height = tabs ? 2 * frame + options.rows * h + (options.rows + 1) * slot
                         : options.rows * h + (options.rows - 1) * options.gap + 2 * options.rail;

    panel = board;
    panel.name = board.name + " panel " + std::to_string(options.columns) + "x" + std::to_string(options.rows);
    panel.outline = {{0, 0}, {result.width, 0}, {result.width, result.height}, {0, result.height}};
    panel.cutouts.clear();
    panel.footprints.clear();
    panel.tracks.clear();
    panel.vias.clear();
    panel.zones.clear();
    panel.keepouts.clear();
    panel.ruleAreas.clear();
    panel.drawings.clear();
    panel.parts.clear();
    panel.dimensions.clear();
    panel.schematic = Schematic{};
    panel.nets.resize(1);

    int copy = 0, groups = 0;
    std::vector<Point> offsets;
    // Wholly outside the box round the board: beside it, not on it.
    const auto offBoard = [&](const std::vector<Point>& points) {
        return !points.empty() && std::all_of(points.begin(), points.end(), [&](Point p) { return p.x < left || p.x > right || p.y < bottom || p.y > top; }) &&
               (std::all_of(points.begin(), points.end(), [&](Point p) { return p.x < left; }) || std::all_of(points.begin(), points.end(), [&](Point p) { return p.x > right; }) ||
                std::all_of(points.begin(), points.end(), [&](Point p) { return p.y < bottom; }) || std::all_of(points.begin(), points.end(), [&](Point p) { return p.y > top; }));
    };
    for (const FootprintGraphic& drawing : board.drawings) groups = std::max(groups, drawing.group);
    for (int row = 0; row < options.rows; ++row) {
        for (int column = 0; column < options.columns; ++column, ++copy) {
            const Point by = tabs ? Point{frame + slot + column * (w + slot) - left, frame + slot + row * (h + slot) - bottom}
                                  : Point{column * (w + options.gap) - left, options.rail + row * (h + options.gap) - bottom};
            offsets.push_back(by);
            const auto moved = [&](Point p) { return Point{p.x + by.x, p.y + by.y}; };
            const auto movedAll = [&](std::vector<Point> points) {
                for (Point& p : points) p = moved(p);
                return points;
            };
            // The nets of this copy.
            std::vector<int> netOf(board.nets.size(), 0);
            for (std::size_t net = 1; net < board.nets.size(); ++net) {
                Net named = board.nets[net];
                if (copy > 0) named.name += "#" + std::to_string(copy + 1);
                panel.nets.push_back(named);
                netOf[net] = static_cast<int>(panel.nets.size()) - 1;
            }
            const auto net = [&](int old) { return old > 0 && old < static_cast<int>(netOf.size()) ? netOf[static_cast<std::size_t>(old)] : 0; };
            for (Footprint footprint : board.footprints) {
                footprint.position = moved(footprint.position);
                for (Pad& pad : footprint.pads) pad.net = net(pad.net);
                panel.footprints.push_back(std::move(footprint));
            }
            for (Track track : board.tracks) {
                // Copper drawn beside the board (notes on the layers, a logo) is not made: it would lie outside the panel.
                if (track.net == 0 && offBoard({track.a, track.b})) continue;
                track.net = net(track.net);
                track.a = moved(track.a), track.b = moved(track.b);
                panel.tracks.push_back(track);
            }
            for (Via via : board.vias) {
                via.net = net(via.net);
                via.position = moved(via.position);
                panel.vias.push_back(via);
            }
            for (Zone zone : board.zones) {
                zone.net = net(zone.net);
                // A pour over the whole board is a pour over this copy of it.
                zone.outline = zone.outline.empty() ? movedAll(board.outline) : movedAll(zone.outline);
                for (auto& [from, to] : zone.fill) from = moved(from), to = moved(to);
                for (std::vector<Point>& ring : zone.filled) ring = movedAll(ring);
                panel.zones.push_back(std::move(zone));
            }
            for (Keepout keepout : board.keepouts) {
                keepout.outline = movedAll(keepout.outline);
                panel.keepouts.push_back(std::move(keepout));
            }
            for (RuleArea area : board.ruleAreas) {
                area.outline = movedAll(area.outline);
                panel.ruleAreas.push_back(std::move(area));
            }
            for (const std::vector<Point>& cutout : board.cutouts) panel.cutouts.push_back(movedAll(cutout));
            for (FootprintGraphic drawing : board.drawings) {
                const bool onePlace = drawing.kind == FootprintGraphic::Kind::Text || drawing.kind == FootprintGraphic::Kind::Circle;
                if (offBoard(!drawing.points.empty() ? drawing.points : onePlace ? std::vector<Point>{drawing.a} : std::vector<Point>{drawing.a, drawing.b})) continue;
                drawing.a = moved(drawing.a), drawing.b = moved(drawing.b);
                drawing.points = movedAll(drawing.points);
                if (drawing.group != 0) drawing.group += copy * (groups + 1);
                panel.drawings.push_back(std::move(drawing));
            }
        }
    }
    if (tabs && !rectangular) {
        const std::string trouble = addTabsAround(panel, result, options, board, offsets, copper, left, bottom, right, top);
        if (!trouble.empty()) {
            result = PanelResult{};
            result.reason = trouble;
            return result;
        }
    } else if (tabs) {
        // The board edges by name: below (lowest y), above, left, right.
        const Edge below{{left, bottom}, true}, above{{left, top}, true}, leftEdge{{left, bottom}, false}, rightEdge{{right, bottom}, false};
        std::vector<std::vector<Coord>> rowTabs, columnTabs;
        for (int j = 0; j <= options.rows; ++j) {
            std::vector<Edge> edges;
            if (j > 0) edges.push_back(above);           // the board below the strip ends here
            if (j < options.rows) edges.push_back(below);  // the board above it starts here
            rowTabs.push_back(tabsAlong(w, edges));
        }
        for (int i = 0; i <= options.columns; ++i) {
            std::vector<Edge> edges;
            if (i > 0) edges.push_back(rightEdge);
            if (i < options.columns) edges.push_back(leftEdge);
            columnTabs.push_back(tabsAlong(h, edges));
        }
        result.tabsOnCopper = tabsOnCopper;
        addTabs(panel, result, options, w, h, rowTabs, columnTabs);
    } else {
    // Where the panel is cut: a line across it at every edge of a board that is not an edge of the panel.
    FootprintGraphic cut;
    cut.kind = FootprintGraphic::Kind::Line;
    cut.layer = DrawLayer::Drawings;
    cut.width = fromMm(0.1);
    std::set<Coord> across, along;
    for (int row = 0; row < options.rows; ++row) {
        across.insert(options.rail + row * (h + options.gap));
        across.insert(options.rail + row * (h + options.gap) + h);
    }
    for (int column = 0; column < options.columns; ++column) {
        along.insert(column * (w + options.gap));
        along.insert(column * (w + options.gap) + w);
    }
    for (Coord y : across) {
        if (y <= 0 || y >= result.height) continue;
        cut.a = {0, y}, cut.b = {result.width, y};
        panel.drawings.push_back(cut);
    }
    for (Coord x : along) {
        if (x <= 0 || x >= result.width) continue;
        cut.a = {x, 0}, cut.b = {x, result.height};
        panel.drawings.push_back(cut);
    }
    if (options.rail >= fromMm(3)) {
        FootprintGraphic note;
        note.kind = FootprintGraphic::Kind::Text;
        note.layer = DrawLayer::Drawings;
        note.text = "V-CUT";
        note.size = fromMm(1.5);
        note.a = {result.width / 2, options.rail / 2};
        panel.drawings.push_back(note);
    }
    }
    // For the assembly line, in the rails: holes for the pins nearest to the corners, the marks inside them.
    // Three marks, not four: the corner without one tells which way round the panel lies.
    const Coord low = options.rail / 2, high = result.height - options.rail / 2;
    if (options.toolingHole > 0) {
        const Coord inset = fromMm(5);
        int number = 0;
        for (const Point at : {Point{inset, low}, Point{result.width - inset, low}, Point{inset, high}, Point{result.width - inset, high}}) {
            Footprint hole;
            hole.name = "ToolingHole";
            hole.reference = "PH" + std::to_string(++number);
            hole.position = at;
            Pad pad;
            pad.type = PadType::Mechanical;
            pad.shape = PadShape::Circle;
            pad.width = pad.height = pad.drill = options.toolingHole;
            hole.pads.push_back(pad);
            panel.footprints.push_back(std::move(hole));
        }
    }
    if (options.fiducials) {
        const Coord inset = options.toolingHole > 0 ? fromMm(5) + options.toolingHole / 2 + fromMm(4) : fromMm(5);
        const bool backToo = std::any_of(board.footprints.begin(), board.footprints.end(), [](const Footprint& f) { return f.side == Side::Back; });
        int number = 0;
        for (const Side side : {Side::Front, Side::Back}) {
            if (side == Side::Back && !backToo) continue;
            for (const Point at : {Point{inset, low}, Point{result.width - inset, low}, Point{inset, high}}) {
                Footprint mark;
                mark.name = "Fiducial_1mm_Mask2mm";
                mark.reference = "FID" + std::to_string(++number);
                mark.position = at;
                mark.side = side;
                Pad dot;
                dot.type = PadType::Smd;
                dot.shape = PadShape::Circle;
                dot.width = dot.height = fromMm(1);
                dot.maskExpansion = fromMm(0.5);
                dot.noPaste = true;
                mark.pads.push_back(dot);
                panel.footprints.push_back(std::move(mark));
            }
        }
    }
    result.boards = copy;
    result.done = true;
    return result;
}

}  // namespace

int tidySilkTexts(Board& board, int* stuck) {
    int moved = 0, noRoom = 0;
    const double gapWanted = static_cast<double>(board.rules.silkClearance);
    // The letters of the other texts printed on the same side: of other footprints and of the board itself.
    struct Lettering {
        std::vector<Shape> strokes;
        Vec2 low{1e300, 1e300}, high{-1e300, -1e300};
    };
    std::vector<Lettering> others;
    // The silkscreen drawings of each side - outlines of parts, lines, arcs, circles and polygons, of the
    // footprints and of the board - as strokes: a text is not printed across them either.
    std::vector<Lettering> drawn[2];
    const auto collectDrawn = [&] {
        drawn[0].clear();
        drawn[1].clear();
        for (const PlacedGraphic& placed : placedGraphics(board)) {
            const FootprintGraphic& graphic = *placed.graphic;
            if (graphic.layer != DrawLayer::Silkscreen || graphic.kind == FootprintGraphic::Kind::Text || placed.points.empty()) continue;
            const double half = static_cast<double>(std::max<Coord>(graphic.width, 1000)) / 2;
            std::vector<Point> ring = placed.points;
            bool closed = graphic.kind == FootprintGraphic::Kind::Polygon;
            if (graphic.kind == FootprintGraphic::Kind::Circle) {
                // The ring of the circle as short pieces.
                ring.clear();
                const Point c = placed.points[0];
                for (int k = 0; k < 48; ++k) {
                    const double angle = 2 * 3.14159265358979323846 * k / 48;
                    ring.push_back({c.x + static_cast<Coord>(std::llround(static_cast<double>(graphic.radius) * std::cos(angle))),
                                    c.y + static_cast<Coord>(std::llround(static_cast<double>(graphic.radius) * std::sin(angle)))});
                }
                closed = true;
            }
            Lettering lines;
            for (std::size_t k = 0; k + 1 < ring.size() || (closed && k < ring.size()); ++k) {
                const Point from = ring[k], to = ring[(k + 1) % ring.size()];
                lines.strokes.push_back(Shape::capsule(toVec(from), toVec(to), half));
                for (const Vec2& p : {toVec(from), toVec(to)}) {
                    lines.low = {std::min(lines.low.x, p.x - half), std::min(lines.low.y, p.y - half)};
                    lines.high = {std::max(lines.high.x, p.x + half), std::max(lines.high.y, p.y + half)};
                }
            }
            if (!lines.strokes.empty()) drawn[placed.back ? 1 : 0].push_back(std::move(lines));
        }
    };
    collectDrawn();
    // Is the text, as it would be printed, clear of every pad of its side and of the other texts?
    const auto clear = [&](const PlacedGraphic& placed) {
        const double half = static_cast<double>(textPenWidth(*placed.graphic)) / 2;
        std::vector<Shape> strokes;
        Vec2 low{1e300, 1e300}, high{-1e300, -1e300};
        for (const auto& [from, to] : placedTextStrokes(placed)) {
            strokes.push_back(Shape::capsule(toVec(from), toVec(to), half));
            for (const Vec2& p : {toVec(from), toVec(to)}) low = {std::min(low.x, p.x), std::min(low.y, p.y)}, high = {std::max(high.x, p.x), std::max(high.y, p.y)};
        }
        if (strokes.empty()) return true;
        if (board.outline.size() >= 3) {
            for (const Vec2& corner : {low, high, Vec2{low.x, high.y}, Vec2{high.x, low.y}}) {
                if (!insidePolygon(corner, board.outline)) return false;
            }
        }
        const double reach = gapWanted + half;
        for (const Footprint& other : board.footprints) {
            for (const Pad& pad : other.pads) {
                const bool sameSide = pad.type == PadType::ThroughHole || (other.side == Side::Back) == placed.back;
                if (pad.type == PadType::Mechanical || !sameSide) continue;
                const Shape copper = padShape(other, pad);
                const Vec2 a = copper.min(), b = copper.max();
                if (a.x > high.x + reach || b.x < low.x - reach || a.y > high.y + reach || b.y < low.y - reach) continue;
                for (const Shape& stroke : strokes) {
                    if (distance(stroke, copper) < gapWanted) return false;
                }
            }
        }
        for (const std::vector<Lettering>* list : {&others, &drawn[placed.back ? 1 : 0]}) {
            for (const Lettering& other : *list) {
                if (other.low.x > high.x + half || other.high.x < low.x - half || other.low.y > high.y + half || other.high.y < low.y - half) continue;
                for (const Shape& stroke : strokes) {
                    for (const Shape& theirs : other.strokes) {
                        if (distance(stroke, theirs) <= 0) return false;  // ink on ink
                    }
                }
            }
        }
        return true;
    };
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        Footprint& footprint = board.footprints[f];
        for (FootprintGraphic& graphic : footprint.graphics) {
            if (graphic.kind != FootprintGraphic::Kind::Text || graphic.layer != DrawLayer::Silkscreen || graphic.text.empty()) continue;
            // As it is placed now; the list is made anew because the footprints change as texts move.
            PlacedGraphic placed;
            bool known = false;
            const std::vector<PlacedGraphic> all = placedGraphics(board);
            for (const PlacedGraphic& candidate : all) {
                if (candidate.graphic == &graphic) placed = candidate, known = true;
            }
            if (!known || placed.points.empty()) continue;
            // The texts it must not be printed over: those of the same side that are not of this footprint.
            others.clear();
            for (const PlacedGraphic& candidate : all) {
                const FootprintGraphic& theirs = *candidate.graphic;
                if (theirs.kind != FootprintGraphic::Kind::Text || theirs.layer != DrawLayer::Silkscreen || candidate.text.empty() || candidate.points.empty() ||
                    candidate.back != placed.back || candidate.footprint == static_cast<int>(f)) {
                    continue;
                }
                Lettering lettering;
                const double pen = static_cast<double>(textPenWidth(theirs)) / 2;
                for (const auto& [from, to] : placedTextStrokes(candidate)) {
                    lettering.strokes.push_back(Shape::capsule(toVec(from), toVec(to), pen));
                    for (const Vec2& p : {toVec(from), toVec(to)}) {
                        lettering.low = {std::min(lettering.low.x, p.x - pen), std::min(lettering.low.y, p.y - pen)};
                        lettering.high = {std::max(lettering.high.x, p.x + pen), std::max(lettering.high.y, p.y + pen)};
                    }
                }
                if (!lettering.strokes.empty()) others.push_back(std::move(lettering));
            }
            if (clear(placed)) continue;
            // Outwards in steps, to the four sides and the corners: the nearest clear place wins.
            const Point from = placed.points[0];
            const Coord step = fromMm(0.25);
            bool found = false;
            Point best = from;
            for (int ring = 1; ring <= 32 && !found; ++ring) {
                for (const auto& [dx, dy] : {std::pair{0, 1}, std::pair{0, -1}, std::pair{1, 0}, std::pair{-1, 0}, std::pair{1, 1}, std::pair{-1, 1}, std::pair{1, -1}, std::pair{-1, -1}}) {
                    placed.points[0] = {from.x + dx * ring * step, from.y + dy * ring * step};
                    if (clear(placed)) {
                        best = placed.points[0];
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                ++noRoom;
                continue;
            }
            // The step on the board as a step in the footprint: its axes as they lie on the board.
            const Point origin = footprintPoint(footprint, graphic.a);
            const Point alongX = footprintPoint(footprint, {graphic.a.x + 1'000'000, graphic.a.y});
            const Point alongY = footprintPoint(footprint, {graphic.a.x, graphic.a.y + 1'000'000});
            const double xx = static_cast<double>(alongX.x - origin.x) / 1e6, xy = static_cast<double>(alongX.y - origin.y) / 1e6;
            const double yx = static_cast<double>(alongY.x - origin.x) / 1e6, yy = static_cast<double>(alongY.y - origin.y) / 1e6;
            const double sx = static_cast<double>(best.x - from.x), sy = static_cast<double>(best.y - from.y);
            graphic.a = {graphic.a.x + static_cast<Coord>(std::llround(sx * xx + sy * xy)), graphic.a.y + static_cast<Coord>(std::llround(sx * yx + sy * yy))};
            ++moved;
        }
    }
    if (stuck) *stuck = noRoom;
    return moved;
}

} // namespace ctrlboard::core
