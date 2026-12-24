#include "ctrlboard/route/Router.h"
#include "ctrlboard/route/Fanout.h"
#include "ctrlboard/route/PairRoute.h"
#include "ctrlboard/core/Length.h"

#include <algorithm>
#include <cstdlib>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <stdexcept>
#include <unordered_map>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Zones.h"

namespace ctrlboard::route {
namespace {

using core::Board;
using core::Coord;
using core::CopperItem;
using core::Point;
using core::Shape;
using core::Vec2;

// What may be on a grid cell.
constexpr std::uint8_t kFree = 0;
constexpr std::uint8_t kSoft = 1;  // blocked by a track or via this run made: it can be taken out
constexpr std::uint8_t kHard = 2;  // blocked by a pad, the board edge or the user's own copper

constexpr float kSoftPenalty = 40.0f;  // cost of pushing through a cell another routed net uses
constexpr float kAcross = 2.0f;   // a step across the direction a layer is for
constexpr float kAslant = 1.25f;  // a diagonal step on such a layer
constexpr float kPourLayerCost = 2.5f;  // a track on a layer with another net's pour costs this much more
constexpr float kHistoryStep = 3.0f;   // added to a cell each time nets fight over it
constexpr float kHistoryMax = 30.0f;
constexpr float kNegotiateGrowth = 1.4f;  // the price of overlapping another net grows so much each round
constexpr float kNegotiateMax = 2000.0f;
constexpr float kReservePenalty = 6.0f;  // a step through the way out of another net's pad between close neighbours
constexpr double kReserveLength = 0.8e6;  // that way out reaches this far from the end of the pad, nm
constexpr float kTurn45 = 0.3f;
constexpr float kTurn90 = 1.0f;
constexpr double kSlack = 2.0;
constexpr double kWindowMargin = 8e6;   // routeNet: room around the pads of a net in its first try, nm  // nanometres kept beyond every rule, against rounding

const int kDx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
const int kDy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

// A place where new copper may join a conductor: a pad, the end of a track, a via.
struct Attach {
    Point point;
    int layer = -1;  // -1 = every layer from firstLayer to lastLayer
    int firstLayer = 0, lastLayer = 1 << 20;   // a blind or buried via reaches only its own layers
    bool isPad = false;
    Shape pad;
    std::string name;
};

// One conductor of a net: copper that is already joined together.
struct Island {
    std::vector<int> members;  // indices into the copper list
    std::vector<Attach> points;
    bool hasPad = false;
    bool hasZone = false;
};

// A grid node a search may start from or end at.
struct Seed {
    int node = 0;
    int attach = -1;  // index into the attach list, -1 = the node is already on a routed track
    float cost = 0;   // length of the short track from the attach point to the node, in cells
    bool neck = false;  // that short track is laid at the narrowest width the board allows
};

class Router {
public:
    // `keepPours`: the poured copper stays as it is (straightening, which does not route).
    Router(Board& board, const Options& options, bool keepPours = false) : m_board(board), m_options(options), m_holes(core::mechanicalHoles(board)) {
        m_grid = options.grid;
        if (m_grid < core::fromMm(0.01)) {
            throw std::runtime_error("The routing grid must be at least 0.01 mm");
        }
        m_layers = board.copperLayers;
        // The blind and buried vias of the rules that are not through vias, first layer before last.
        if (options.blindVias) {
            for (auto [from, to] : board.rules.viaSpans) {
                if (from > to) std::swap(from, to);
                if (from < 0 || to >= m_layers || from == to || (from == 0 && to == m_layers - 1)) continue;
                if (std::find(m_spans.begin(), m_spans.end(), std::pair{from, to}) == m_spans.end()) m_spans.push_back({from, to});
            }
        }
        m_madeTrack.assign(board.tracks.size(), 0);
        m_madeVia.assign(board.vias.size(), 0);
        for (const core::Zone& zone : board.zones) {
            m_zoneNets.insert(zone.net);
        }
        // Poured copper gives way to tracks: it is taken out while the signal
        // nets are routed and poured again around them afterwards.
        if (!keepPours) core::clearZoneFills(board);
        setExtent();
        m_history.assign(static_cast<std::size_t>(m_cells) * m_layers, 0.0f);
        reserveWaysOut();
    }

    Result run() {
        const auto started = std::chrono::steady_clock::now();
        Result result;

        std::vector<int> nets = m_options.nets;
        if (nets.empty()) {
            for (int net = 1; net < static_cast<int>(m_board.nets.size()); ++net) {
                nets.push_back(net);
            }
        }
        // Short nets first: they have the fewest ways around an obstacle.
        std::map<int, double> span = netSpans();
        std::erase_if(nets, [&](int net) { return !span.count(net); });
        std::stable_sort(nets.begin(), nets.end(), [&](int a, int b) { return span[a] < span[b]; });

        // Nets with poured copper are joined to their pour after the signal nets.
        std::vector<int> signals;
        for (int net : nets) {
            if (!m_zoneNets.count(net)) {
                signals.push_back(net);
            }
        }

        // Power pins first: every pad of a net with a pour gets its short track
        // and via into the pour while there is still room next to it.
        if (!m_zoneNets.empty()) {
            for (int net : m_zoneNets) {
                // Stop is felt here too: on a large board this takes a good while.
                if (!progressSays(0, static_cast<int>(signals.size()))) break;
                pour(true);
                std::string ignored;
                joinPadsToPour(net, ignored);
            }
            unpour();
        }

        const int budget = m_options.maxRipups >= 0 ? m_options.maxRipups
                                                    : std::max(50, 10 * static_cast<int>(signals.size()));
        m_budget = budget;
        std::deque<int> queue(signals.begin(), signals.end());
        std::map<int, std::string> failed;
        m_total = static_cast<int>(signals.size());
        if (m_options.negotiateRounds > 0) {
            // The nets that still overlap after the rounds go to the queue, taken out, the rest stays.
            queue = negotiate(signals, failed, result);
        }
        routeQueue(queue, failed, result);
        if (m_stopped) result.stopped = true;

        // Nets that failed get one more try: the board may have changed since.
        for (auto it = failed.begin(); it != failed.end() && !result.stopped;) {
            std::string reason;
            if (routeNet(it->first, false, reason)) {
                it = failed.erase(it);
            } else {
                ++it;
            }
        }

        if (!result.stopped) {
            optimize(signals, failed);
        }
        routeZoneNets(failed, result);
        // Straightened last, when nothing is routed any more: straight tracks would take room the
        // pours still need. Poured copper is poured again around them; should that leave a pad of a
        // pour cut off, the tracks stay as they were.
        if (!result.stopped && m_options.smooth) {
            const auto openByNet = [&] {
                std::map<int, int> count;
                for (const core::Airwire& wire : core::findAirwires(m_board)) ++count[wire.net];
                return count;
            };
            const std::map<int, int> before = openByNet();
            const std::vector<core::Track> tracks = m_board.tracks;
            const std::vector<core::Via> vias = m_board.vias;
            const std::vector<char> made = m_madeTrack;
            if (smooth(signals, failed)) {
                // A net that has more open connections than before (its pour was cut off) gets its tracks back.
                // Settled only when the copper is poured around the tracks as they are in the end, and a net that got its
                // old tracks back does not run into one that was laid where they had been.
                const std::vector<char> madeVias = m_madeVia;
                bool settled = false;
                for (int round = 0; round < 12; ++round) {
                    if (!m_board.zones.empty()) pour(false);
                    std::set<int> worse;
                    for (const auto& [net, count] : openByNet()) {
                        const auto was = before.find(net);
                        if (count > (was == before.end() ? 0 : was->second)) worse.insert(net);
                    }
                    if (worse.empty()) {
                        settled = true;
                        break;
                    }
                    for (std::size_t t = m_board.tracks.size(); t-- > 0;) {
                        if (worse.count(m_board.tracks[t].net)) {
                            m_board.tracks.erase(m_board.tracks.begin() + static_cast<std::ptrdiff_t>(t));
                            m_madeTrack.erase(m_madeTrack.begin() + static_cast<std::ptrdiff_t>(t));
                        }
                    }
                    for (std::size_t t = 0; t < tracks.size(); ++t) {
                        if (worse.count(tracks[t].net)) {
                            m_board.tracks.push_back(tracks[t]);
                            m_madeTrack.push_back(made[t]);
                        }
                    }
                    for (std::size_t v = 0; v < vias.size(); ++v) {
                        if (worse.count(vias[v].net)) m_board.vias[v] = vias[v];
                    }
                    if (std::any_of(worse.begin(), worse.end(), [&](int net) { return meetsOthers(net); })) break;
                }
                if (!settled) {
                    m_board.tracks = tracks;
                    m_board.vias = vias;
                    m_madeTrack = made;
                    m_madeVia = madeVias;
                    if (!m_board.zones.empty()) pour(false);
                }
            }
        }

        std::set<int> open;
        for (const core::Airwire& wire : core::findAirwires(m_board)) {
            open.insert(wire.net);
        }
        for (int net : nets) {
            NetResult entry;
            entry.net = net;
            entry.routed = !open.count(net);
            for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
                if (m_madeTrack[t] && m_board.tracks[t].net == net) {
                    const Vec2 a = core::toVec(m_board.tracks[t].a);
                    const Vec2 b = core::toVec(m_board.tracks[t].b);
                    entry.lengthMm += std::hypot(a.x - b.x, a.y - b.y) / 1e6;
                }
            }
            for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
                entry.vias += m_madeVia[v] && m_board.vias[v].net == net;
            }
            if (!entry.routed) {
                entry.reason = failed.count(net) ? failed[net] : "no free path was found";
                ++result.failed;
            } else {
                ++result.routed;
            }
            result.nets.push_back(entry);
        }
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return result;
    }

private:
    int m_total = 0;  // nets in the queue at the start, for the progress call
    int m_lastDone = 0, m_lastAll = 0;   // what the progress call was last told
    bool m_stopped = false;              // the progress call asked to stop

    // Asks through the progress call with what it was told last; once asked to stop, stays stopped.
    bool stopAsked() {
        if (!m_stopped && m_options.progress && !m_options.progress(m_lastDone, m_lastAll)) m_stopped = true;
        return m_stopped;
    }
    bool progressSays(int done, int all) {
        m_lastDone = done;
        m_lastAll = all;
        if (m_stopped) return false;
        if (m_options.progress && !m_options.progress(done, all)) m_stopped = true;
        return !m_stopped;
    }

    // Whether a track or via the run laid for a net comes too close to other copper (poured copper gives way).
    bool meetsOthers(int net) {
        islandsOf(net);
        for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
            const core::Track& track = m_board.tracks[t];
            if (m_madeTrack[t] && track.net == net && !stubClear(net, track.layer, core::toVec(track.a), core::toVec(track.b), false, track.width)) return true;
        }
        for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
            const core::Via& via = m_board.vias[v];
            if (!m_madeVia[v] || via.net != net) continue;
            for (int layer = core::viaFirstLayer(m_board, via); layer <= core::viaLastLayer(m_board, via); ++layer) {
                if (!stubClear(net, layer, core::toVec(via.position), core::toVec(via.position), false, via.diameter)) return true;
            }
        }
        return false;
    }

    // Routes the nets in the queue. A net that finds no way is routed through
    // other nets' tracks; those nets are taken out and queued again.
    void routeQueue(std::deque<int>& queue, std::map<int, std::string>& failed, Result& result) {
        while (!queue.empty()) {
            if (!progressSays(std::max(0, m_total - static_cast<int>(queue.size())), m_total)) {
                result.stopped = true;
                for (int left : queue) failed[left] = "routing was stopped";
                return;
            }
            const int net = queue.front();
            queue.pop_front();
            std::string reason;
            // While nets may still be taken out, a free way that is a long detour is not looked for:
            // going through other nets and routing them again is usually shorter for both, and
            // searching the whole board for a way that is not there was most of the router's time.
            m_boundDetours = result.ripups < m_budget;
            const bool free = routeNet(net, false, reason);
            m_boundDetours = false;
            if (free) {
                failed.erase(net);
                continue;
            }
            if (result.ripups < m_budget) {
                const std::size_t firstTrack = m_board.tracks.size();
                const std::size_t firstVia = m_board.vias.size();
                std::string softReason;
                if (routeNet(net, true, softReason)) {
                    for (int victim : victimsOf(net, firstTrack, firstVia)) {
                        removeMade(victim);
                        ++result.ripups;
                        if (std::find(queue.begin(), queue.end(), victim) == queue.end()) {
                            queue.push_back(victim);
                        }
                    }
                    failed.erase(net);
                    continue;
                }
                reason = softReason;
            }
            failed[net] = reason;
        }
    }

    // A pad between neighbours too close for a track to pass (the pins of a fine-pitch QFP or SOIC) can only
    // be left along its length, out from the part or in under it. The cells of those two ways, as far as
    // kReserveLength from its ends, are kept for its net: other nets may cross them, at a price, so that they
    // do not run along the row of pads and wall the pins in. Where two pads' ways overlap, neither is kept.
    void reserveWaysOut() {
        const double needed = 2 * static_cast<double>(m_board.rules.clearance) + static_cast<double>(m_board.rules.minTrackWidth);
        std::map<int, std::vector<const CopperItem*>> byPart;
        const std::vector<CopperItem> copper = core::collectCopper(m_board);
        for (const CopperItem& item : copper) {
            if (item.kind == CopperItem::Kind::Pad && item.net > 0 && item.layer >= 0) byPart[item.index].push_back(&item);
        }
        std::vector<int> owner(static_cast<std::size_t>(m_cells) * m_layers, 0);
        bool any = false;
        const double g = static_cast<double>(m_grid);
        for (const auto& [part, pads] : byPart) {
            if (pads.size() < 8) continue;
            for (const CopperItem* pad : pads) {
                const Vec2 lo = pad->shape.min(), hi = pad->shape.max();
                const double w = hi.x - lo.x, h = hi.y - lo.y;
                const bool alongX = w > h;
                if (std::max(w, h) < 1.8 * std::min(w, h)) continue;  // not a long pad
                // The nearest pad beside it, across its length.
                double gap = 1e300;
                for (const CopperItem* other : pads) {
                    if (other == pad || other->layer != pad->layer) continue;
                    const Vec2 olo = other->shape.min(), ohi = other->shape.max();
                    const bool overlapAlong = alongX ? (olo.x < hi.x && ohi.x > lo.x) : (olo.y < hi.y && ohi.y > lo.y);
                    if (!overlapAlong) continue;
                    gap = std::min(gap, alongX ? std::max(olo.y - hi.y, lo.y - ohi.y) : std::max(olo.x - hi.x, lo.x - ohi.x));
                }
                if (gap >= needed) continue;
                any = true;
                const double r = kReserveLength;
                const std::array<std::array<double, 4>, 2> ways = alongX
                    ? std::array<std::array<double, 4>, 2>{{{hi.x, lo.y, hi.x + r, hi.y}, {lo.x - r, lo.y, lo.x, hi.y}}}
                    : std::array<std::array<double, 4>, 2>{{{lo.x, hi.y, hi.x, hi.y + r}, {lo.x, lo.y - r, hi.x, lo.y}}};
                for (const auto& way : ways) {
                    const int x0 = std::max(0, static_cast<int>(std::ceil((way[0] - static_cast<double>(m_originX)) / g)));
                    const int x1 = std::min(m_width - 1, static_cast<int>(std::floor((way[2] - static_cast<double>(m_originX)) / g)));
                    const int y0 = std::max(0, static_cast<int>(std::ceil((way[1] - static_cast<double>(m_originY)) / g)));
                    const int y1 = std::min(m_height - 1, static_cast<int>(std::floor((way[3] - static_cast<double>(m_originY)) / g)));
                    for (int y = y0; y <= y1; ++y) {
                        for (int x = x0; x <= x1; ++x) {
                            int& at = owner[static_cast<std::size_t>(pad->layer) * m_cells + y * m_width + x];
                            at = at == 0 || at == pad->net ? pad->net : -1;
                        }
                    }
                }
            }
        }
        if (any) m_reserve = std::move(owner);
    }

    // Negotiated congestion (Options::negotiateRounds). Returns the nets to route one by one afterwards:
    // those that still overlap another net (their copper taken out) and those that found no way at all.
    std::deque<int> negotiate(const std::vector<int>& signals, std::map<int, std::string>& failed, Result& result) {
        std::vector<int> todo = signals;
        std::set<int> overlapping;
        m_softPenalty = 1.0f;
        for (int round = 0; round < m_options.negotiateRounds && !todo.empty() && !result.stopped; ++round) {
            for (std::size_t done = 0; done < todo.size(); ++done) {
                const int net = todo[done];
                if (!progressSays(static_cast<int>(done), static_cast<int>(todo.size()))) {
                    result.stopped = true;
                    break;
                }
                removeMade(net);
                std::string reason;
                // The way that costs least, overlaps counted at their price; a net that has none even so
                // waits for the queue.
                if (!routeNet(net, true, reason)) {
                    failed[net] = reason;
                } else {
                    failed.erase(net);
                }
            }
            overlapping = overlappingNets();
            if (overlapping.empty()) break;
            todo.assign(overlapping.begin(), overlapping.end());
            // Routed again in the order of the first round: short nets first.
            std::sort(todo.begin(), todo.end(), [&](int a, int b) {
                return std::find(signals.begin(), signals.end(), a) < std::find(signals.begin(), signals.end(), b);
            });
            m_softPenalty = std::min(kNegotiateMax, m_softPenalty * kNegotiateGrowth);
        }
        m_softPenalty = kSoftPenalty;
        std::deque<int> queue;
        for (int net : overlapping) {
            removeMade(net);
            queue.push_back(net);
        }
        for (const auto& [net, reason] : failed) {
            if (!overlapping.count(net)) queue.push_back(net);
        }
        return queue;
    }

    // Nets of this run whose copper lies closer to another net's than the rules allow.
    std::set<int> overlappingNets() const {
        const std::vector<CopperItem> copper = core::collectCopper(m_board);
        std::vector<const CopperItem*> made;
        for (const CopperItem& item : copper) {
            if (isSoft(item)) made.push_back(&item);
        }
        // Pieces by the 1 mm squares they reach into, with the widest gap of the rules around them.
        const Coord widest = m_board.widestClearance();
        const double square = 1e6, reach = static_cast<double>(widest);
        std::unordered_map<long long, std::vector<std::size_t>> squares;
        const auto key = [](long long x, long long y) { return (x << 32) ^ (y & 0xffffffffLL); };
        for (std::size_t i = 0; i < made.size(); ++i) {
            const Vec2 lo = made[i]->shape.min(), hi = made[i]->shape.max();
            for (long long y = static_cast<long long>(std::floor((lo.y - reach) / square)); y <= static_cast<long long>(std::floor((hi.y + reach) / square)); ++y) {
                for (long long x = static_cast<long long>(std::floor((lo.x - reach) / square)); x <= static_cast<long long>(std::floor((hi.x + reach) / square)); ++x) {
                    squares[key(x, y)].push_back(i);
                }
            }
        }
        std::set<int> out;
        std::set<std::pair<std::size_t, std::size_t>> checked;
        for (const auto& [where, items] : squares) {
            for (std::size_t a = 0; a < items.size(); ++a) {
                for (std::size_t b = a + 1; b < items.size(); ++b) {
                    const CopperItem& one = *made[items[a]];
                    const CopperItem& two = *made[items[b]];
                    if (one.net == two.net || (out.count(one.net) && out.count(two.net)) || !one.sharesLayer(two)) continue;
                    if (!checked.insert({std::min(items[a], items[b]), std::max(items[a], items[b])}).second) continue;
                    if (core::distance(one.shape, two.shape) < static_cast<double>(gapTo(one.net, two, two.layer)) - kSlack) {
                        out.insert(one.net);
                        out.insert(two.net);
                    }
                }
            }
        }
        return out;
    }

    // ---- grid ------------------------------------------------------------

    void setExtent() {
        double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
        const auto include = [&](Vec2 lo, Vec2 hi) {
            minX = std::min(minX, lo.x);
            minY = std::min(minY, lo.y);
            maxX = std::max(maxX, hi.x);
            maxY = std::max(maxY, hi.y);
        };
        if (m_board.outline.size() >= 3) {
            for (Point p : m_board.outline) {
                include(core::toVec(p), core::toVec(p));
            }
        } else {
            for (const CopperItem& item : core::collectCopper(m_board)) {
                include(item.shape.min(), item.shape.max());
            }
            const double margin = 5e6;  // room to route around the parts of a board without an outline
            minX -= margin;
            minY -= margin;
            maxX += margin;
            maxY += margin;
        }
        if (minX > maxX) {
            minX = minY = 0;
            maxX = maxY = 0;
        }
        const double g = static_cast<double>(m_grid);
        m_originX = static_cast<Coord>(std::floor(minX / g)) * m_grid;
        m_originY = static_cast<Coord>(std::floor(minY / g)) * m_grid;
        m_width = static_cast<int>(std::floor((maxX - static_cast<double>(m_originX)) / g)) + 1;
        m_height = static_cast<int>(std::floor((maxY - static_cast<double>(m_originY)) / g)) + 1;
        if (static_cast<double>(m_width) * m_height * m_layers > 60e6) {
            throw std::runtime_error("The board is too large for a " + std::to_string(core::toMm(m_grid)) +
                                     " mm routing grid; use a coarser grid");
        }
        m_cells = m_width * m_height;

        // Cells inside the outline, row by row.
        m_inside.assign(m_cells, m_board.outline.size() >= 3 ? 0 : 1);
        if (m_board.outline.size() >= 3) {
            const std::size_t count = m_board.outline.size();
            for (int y = 0; y < m_height; ++y) {
                const double py = cellY(y);
                std::vector<double> crossings;
                for (std::size_t i = 0; i < count; ++i) {
                    const Vec2 a = core::toVec(m_board.outline[i]);
                    const Vec2 b = core::toVec(m_board.outline[(i + 1) % count]);
                    if ((a.y > py) != (b.y > py)) {
                        crossings.push_back(a.x + (b.x - a.x) * (py - a.y) / (b.y - a.y));
                    }
                }
                std::sort(crossings.begin(), crossings.end());
                for (std::size_t c = 0; c + 1 < crossings.size(); c += 2) {
                    const int from = std::max(0, static_cast<int>(std::ceil((crossings[c] - static_cast<double>(m_originX)) / g)));
                    const int to = std::min(m_width - 1, static_cast<int>(std::floor((crossings[c + 1] - static_cast<double>(m_originX)) / g)));
                    for (int x = from; x <= to; ++x) {
                        m_inside[y * m_width + x] = 1;
                    }
                }
            }
        }
        findAreaCells();
    }

    double cellX(int x) const { return static_cast<double>(m_originX + static_cast<Coord>(x) * m_grid); }
    double cellY(int y) const { return static_cast<double>(m_originY + static_cast<Coord>(y) * m_grid); }
    Point cellPoint(int cell) const {
        return {m_originX + static_cast<Coord>(cell % m_width) * m_grid,
                m_originY + static_cast<Coord>(cell / m_width) * m_grid};
    }

    bool isMade(const CopperItem& item) const {
        if (item.kind == CopperItem::Kind::Track) {
            return item.index < static_cast<int>(m_madeTrack.size()) && m_madeTrack[item.index];
        }
        if (item.kind == CopperItem::Kind::Via) {
            return item.index < static_cast<int>(m_madeVia.size()) && m_madeVia[item.index];
        }
        return false;
    }

    // Copper this run made may be taken out again to let another net through.
    // The copper of nets with a pour is the exception: their short tracks and
    // vias into the pour are placed first and stay.
    bool isSoft(const CopperItem& item) const { return isMade(item) && !m_zoneNets.count(item.net); }

    // ---- areas with a track width or a via of their own ----------------------

    // Which width a cell takes on each layer: 0 = that of the net, 2i + 1 = inside area width i, 2i + 2 = along the
    // edge of such an area, where the track changes and the wider of the two is kept free. And which via.
    void findAreaCells() {
        for (const core::RuleArea& area : m_board.ruleAreas) {
            if (area.outline.size() < 3) continue;
            m_areaClearances = m_areaClearances || area.clearance > 0;
            if (area.trackWidth > 0 && m_areaWidths.size() < 100 && std::find(m_areaWidths.begin(), m_areaWidths.end(), area.trackWidth) == m_areaWidths.end()) m_areaWidths.push_back(area.trackWidth);
            const std::pair via{area.viaDiameter, area.viaDrill};
            if (area.viaDiameter > 0 && area.viaDrill > 0 && m_areaVias.size() < 200 && std::find(m_areaVias.begin(), m_areaVias.end(), via) == m_areaVias.end()) m_areaVias.push_back(via);
        }
        if (!m_areaVias.empty()) {
            m_viaClass.assign(static_cast<std::size_t>(m_cells), 0);
            for (int cell = 0; cell < m_cells; ++cell) {
                for (const core::RuleArea& area : m_board.ruleAreas) {
                    if (area.viaDiameter <= 0 || area.viaDrill <= 0 || area.outline.size() < 3 || !core::insidePolygon({cellX(cell % m_width), cellY(cell / m_width)}, area.outline)) continue;
                    m_viaClass[static_cast<std::size_t>(cell)] = static_cast<std::uint8_t>(1 + (std::find(m_areaVias.begin(), m_areaVias.end(), std::pair{area.viaDiameter, area.viaDrill}) - m_areaVias.begin()));
                    break;
                }
            }
            m_viaBoxes.assign(m_areaVias.size() + 1, {});
            for (int cell = 0; cell < m_cells; ++cell) m_viaBoxes[m_viaClass[static_cast<std::size_t>(cell)]].add(cell % m_width, cell / m_width);
        }
        if (m_areaWidths.empty()) return;
        m_widthClass.assign(static_cast<std::size_t>(m_cells) * m_layers, 0);
        m_widthBoxes.assign(static_cast<std::size_t>(m_layers) * (2 * m_areaWidths.size() + 1), {});
        std::vector<std::uint8_t> own(static_cast<std::size_t>(m_cells));
        for (int layer = 0; layer < m_layers; ++layer) {
            for (int cell = 0; cell < m_cells; ++cell) {
                own[static_cast<std::size_t>(cell)] = 0;
                for (const core::RuleArea& area : m_board.ruleAreas) {
                    if (area.trackWidth <= 0 || area.outline.size() < 3 || (area.layer >= 0 && area.layer != layer) || !core::insidePolygon({cellX(cell % m_width), cellY(cell / m_width)}, area.outline)) continue;
                    own[static_cast<std::size_t>(cell)] = static_cast<std::uint8_t>(1 + (std::find(m_areaWidths.begin(), m_areaWidths.end(), area.trackWidth) - m_areaWidths.begin()));
                    break;
                }
            }
            for (int y = 0; y < m_height; ++y) {
                for (int x = 0; x < m_width; ++x) {
                    const std::uint8_t mine = own[static_cast<std::size_t>(y * m_width + x)];
                    bool edge = false;
                    std::uint8_t widest = mine;
                    for (int ny = std::max(0, y - 1); ny <= std::min(m_height - 1, y + 1); ++ny) {
                        for (int nx = std::max(0, x - 1); nx <= std::min(m_width - 1, x + 1); ++nx) {
                            const std::uint8_t other = own[static_cast<std::size_t>(ny * m_width + nx)];
                            if (other == mine) continue;
                            edge = true;
                            if (other != 0 && (widest == 0 || m_areaWidths[other - 1u] > m_areaWidths[widest - 1u])) widest = other;
                        }
                    }
                    if (widest != 0) m_widthClass[static_cast<std::size_t>(layer) * m_cells + static_cast<std::size_t>(y * m_width + x)] = static_cast<std::uint8_t>(2 * (widest - 1) + (edge ? 2 : 1));
                }
            }
            for (int cell = 0; cell < m_cells; ++cell) {
                const std::size_t kind = m_widthClass[static_cast<std::size_t>(layer) * m_cells + static_cast<std::size_t>(cell)];
                m_widthBoxes[static_cast<std::size_t>(layer) * (2 * m_areaWidths.size() + 1) + kind].add(cell % m_width, cell / m_width);
            }
        }
    }

    // Whether a cell belongs to the width (or via) being marked just now.
    bool counts(int cell) const { return !m_only || m_only[cell] == m_onlyClass; }
    // The cells of each class lie in a box: what is nowhere near it need not be looked at.
    struct CellBox {
        int x0 = std::numeric_limits<int>::max(), y0 = std::numeric_limits<int>::max(), x1 = -1, y1 = -1;
        void add(int x, int y) { x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y); }
    };
    bool beside(const Shape& shape, double reach) const {
        if (!m_onlyBox) return false;
        const Vec2 low = shape.min(), high = shape.max();
        return m_onlyBox->x1 < 0 || cellX(m_onlyBox->x0) > high.x + reach || cellX(m_onlyBox->x1) < low.x - reach || cellY(m_onlyBox->y0) > high.y + reach || cellY(m_onlyBox->y1) < low.y - reach;
    }

    // Calls put(half) for every half width tracks have on a layer, the marks of each going only to its cells.
    template <typename Put>
    void perTrack(int layer, double half, Put put) {
        if (m_areaWidths.empty()) {
            put(half);
            return;
        }
        m_only = &m_widthClass[static_cast<std::size_t>(layer) * m_cells];
        m_onlyClass = 0;
        put(half);
        for (std::size_t i = 0; i < m_areaWidths.size(); ++i) {
            const double inside = static_cast<double>(m_areaWidths[i]) / 2;
            m_onlyClass = static_cast<std::uint8_t>(2 * i + 1);
            m_onlyBox = &m_widthBoxes[static_cast<std::size_t>(layer) * (2 * m_areaWidths.size() + 1) + m_onlyClass];
            put(inside);
            m_onlyClass = static_cast<std::uint8_t>(2 * i + 2);
            ++m_onlyBox;
            put(std::max(inside, half));
        }
        m_onlyBox = nullptr;
        m_only = nullptr;
    }
    // The same for vias: put(half its diameter, half its drill).
    template <typename Put>
    void perVia(int net, Put put) {
        const double half = static_cast<double>(m_board.viaDiameterOf(net)) / 2, drill = static_cast<double>(m_board.viaDrillOf(net)) / 2;
        if (m_areaVias.empty()) {
            put(half, drill);
            return;
        }
        m_only = m_viaClass.data();
        m_onlyClass = 0;
        put(half, drill);
        for (std::size_t i = 0; i < m_areaVias.size(); ++i) {
            m_onlyClass = static_cast<std::uint8_t>(i + 1);
            m_onlyBox = &m_viaBoxes[i + 1];
            put(static_cast<double>(m_areaVias[i].first) / 2, static_cast<double>(m_areaVias[i].second) / 2);
        }
        m_onlyBox = nullptr;
        m_only = nullptr;
    }

    // Raises every cell of `grid` whose centre is closer than `reach` to the shape.
    void mark(std::uint8_t* grid, const Shape& shape, double reach, std::uint8_t level) {
        if (beside(shape, reach)) return;
        const double g = static_cast<double>(m_grid);
        const int x0 = std::max(0, static_cast<int>(std::floor((shape.min().x - reach - static_cast<double>(m_originX)) / g)));
        const int x1 = std::min(m_width - 1, static_cast<int>(std::ceil((shape.max().x + reach - static_cast<double>(m_originX)) / g)));
        const int y0 = std::max(0, static_cast<int>(std::floor((shape.min().y - reach - static_cast<double>(m_originY)) / g)));
        const int y1 = std::min(m_height - 1, static_cast<int>(std::ceil((shape.max().y + reach - static_cast<double>(m_originY)) / g)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                std::uint8_t& cell = grid[y * m_width + x];
                if (cell < level && counts(y * m_width + x) && core::distance({cellX(x), cellY(y)}, shape) < reach) {
                    cell = level;
                }
            }
        }
    }

    // The width of a new track of a net on a layer (Board::trackWidthOn), looked up once for each.
    core::Coord widthOn(int net, int layer) const {
        const auto found = m_widthOn.find({net, layer});
        if (found != m_widthOn.end()) return found->second;
        return m_widthOn[{net, layer}] = m_board.trackWidthOn(net, layer);
    }

    // The gap copper of `net` keeps from a piece of other copper. The clearance of every net is looked up
    // once: finding the class of a net by its name for every pair of pieces was a good part of the run.
    core::Coord gapTo(int net, const CopperItem& item, int layer) const {
        if (m_areaClearances) return m_board.clearanceAround(net, item.net, item.shape, layer);
        if (!m_board.rules.pairClearances.empty()) {
            const auto key = std::minmax(net, item.net);
            const auto found = m_pairGap.find(key);
            if (found != m_pairGap.end()) return found->second;
            return m_pairGap[key] = m_board.clearanceBetween(net, item.net);
        }
        if (m_netClearance.size() != m_board.nets.size()) {
            m_netClearance.resize(m_board.nets.size());
            for (std::size_t i = 0; i < m_netClearance.size(); ++i) m_netClearance[i] = m_board.clearanceOf(static_cast<int>(i));
        }
        const auto of = [&](int which) {
            return which >= 0 && which < static_cast<int>(m_netClearance.size()) ? m_netClearance[static_cast<std::size_t>(which)] : m_board.clearanceOf(which);
        };
        return std::max(of(net), of(item.net));
    }

    // The cells mark() would raise for a pad and a reach, worked out once: the pads do not move while
    // the board is routed, and the grids are filled anew for every net.
    const std::vector<int>& padCells(std::size_t pad, const Shape& shape, double reach) {
        if (m_padCells.size() <= pad) m_padCells.resize(pad + 1);
        const auto found = m_padCells[pad].find(reach);
        if (found != m_padCells[pad].end()) return found->second;
        std::vector<int>& cells = m_padCells[pad][reach];
        const double g = static_cast<double>(m_grid);
        const int x0 = std::max(0, static_cast<int>(std::floor((shape.min().x - reach - static_cast<double>(m_originX)) / g)));
        const int x1 = std::min(m_width - 1, static_cast<int>(std::ceil((shape.max().x + reach - static_cast<double>(m_originX)) / g)));
        const int y0 = std::max(0, static_cast<int>(std::floor((shape.min().y - reach - static_cast<double>(m_originY)) / g)));
        const int y1 = std::min(m_height - 1, static_cast<int>(std::ceil((shape.max().y + reach - static_cast<double>(m_originY)) / g)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                if (core::distance({cellX(x), cellY(y)}, shape) < reach) cells.push_back(y * m_width + x);
            }
        }
        return cells;
    }
    void markPad(std::uint8_t* grid, std::size_t pad, const Shape& shape, double reach, std::uint8_t level) {
        if (beside(shape, reach)) return;
        for (int cell : padCells(pad, shape, reach)) {
            if (grid[cell] < level && counts(cell)) grid[cell] = level;
        }
    }
    // The same for a track or a via, known by where it lies and how wide it is: one taken out to let
    // another net through and laid again later is not worked out a second time.
    void markLaid(std::uint8_t* grid, const CopperItem& item, double reach, std::uint8_t level) { markCapsule(grid, item.shape, reach, level); }
    void markCapsule(std::uint8_t* grid, const Shape& capsule, double reach, std::uint8_t level) {
        if (beside(capsule, reach)) return;
        // Tracks, vias and holes are capsules: two ends and a radius say all of the shape.
        if (capsule.kind != Shape::Kind::Capsule) {
            mark(grid, capsule, reach, level);
            return;
        }
        std::array<double, 6> key{capsule.a.x, capsule.a.y, capsule.b.x, capsule.b.y, capsule.r, reach};
        auto found = m_laidCells.find(key);
        if (found == m_laidCells.end()) {
            std::vector<int> cells;
            const double g = static_cast<double>(m_grid);
            const Shape& shape = capsule;
            const int x0 = std::max(0, static_cast<int>(std::floor((shape.min().x - reach - static_cast<double>(m_originX)) / g)));
            const int x1 = std::min(m_width - 1, static_cast<int>(std::ceil((shape.max().x + reach - static_cast<double>(m_originX)) / g)));
            const int y0 = std::max(0, static_cast<int>(std::floor((shape.min().y - reach - static_cast<double>(m_originY)) / g)));
            const int y1 = std::min(m_height - 1, static_cast<int>(std::ceil((shape.max().y + reach - static_cast<double>(m_originY)) / g)));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    if (core::distance({cellX(x), cellY(y)}, shape) < reach) cells.push_back(y * m_width + x);
                }
            }
            found = m_laidCells.emplace(key, std::move(cells)).first;
        }
        for (int cell : found->second) {
            if (grid[cell] < level && counts(cell)) grid[cell] = level;
        }
    }

    // Fills the grids with everything the tracks and vias of `net` must keep away from.
    void buildGrids(int net) {
        m_net = net;
        const double g = static_cast<double>(m_grid);
        // A net whose class asks for an impedance is as wide on each layer as that takes there.
        std::vector<double> halfOn(static_cast<std::size_t>(m_layers));
        for (int layer = 0; layer < m_layers; ++layer) halfOn[static_cast<std::size_t>(layer)] = static_cast<double>(widthOn(net, layer)) / 2;
        const double halfVia = static_cast<double>(m_board.viaDiameterOf(net)) / 2;
        const double edge = static_cast<double>(m_board.rules.edgeClearance);
        const double holeGap = static_cast<double>(m_board.rules.holeClearance);

        // A track is checked at cell centres only. Between two neighbouring
        // centres it can come closer to an obstacle than at either of them,
        // by at most this much, so the reach is widened to make up for it.
        const auto widened = [&](double reach) { return std::sqrt(reach * reach + g * g / 2) + kSlack; };

        // A track across another net's pour cuts the pour apart, so it costs
        // more there: signals keep to the other layers where they can.
        // Only where the pour is: a pour over a part of the board leaves the rest of its layer
        // as cheap as any other, so the signals use it.
        m_layerCost.assign(m_layers, 1.0f);
        // What the rules say each layer is for: a power layer is as dear as one under a pour.
        m_layerUse.assign(m_layers, core::LayerUse::Any);
        for (int layer = 0; layer < m_layers && layer < static_cast<int>(m_board.rules.layerUse.size()); ++layer) {
            m_layerUse[layer] = m_board.rules.layerUse[static_cast<std::size_t>(layer)];
            if (m_layerUse[layer] == core::LayerUse::Power) m_layerCost[layer] = kPourLayerCost;
        }
        if (m_zoneCells.size() != m_board.zones.size()) {
            // Which cells each pour covers; worked out once, the outlines do not change while routing.
            m_zoneCells.assign(m_board.zones.size(), {});
            m_zoneWhole.assign(m_board.zones.size(), 0);
            for (std::size_t z = 0; z < m_board.zones.size(); ++z) {
                const core::Zone& zone = m_board.zones[z];
                if (zone.outline.size() < 3) {
                    m_zoneWhole[z] = 1;  // the whole board
                    continue;
                }
                for (int cell = 0; cell < m_cells; ++cell) {
                    if (core::insidePolygon({cellX(cell % m_width), cellY(cell / m_width)}, zone.outline)) m_zoneCells[z].push_back(cell);
                }
                // A pour that covers nearly all cells is taken as the whole layer: nothing to tell apart.
                if (m_zoneCells[z].size() * 10 > static_cast<std::size_t>(m_cells) * 9) {
                    m_zoneWhole[z] = 1;
                    m_zoneCells[z].clear();
                }
            }
        }
        m_pour.clear();
        for (std::size_t z = 0; z < m_board.zones.size(); ++z) {
            const core::Zone& zone = m_board.zones[z];
            if (zone.net == net || zone.layer < 0 || zone.layer >= m_layers) continue;
            if (m_zoneWhole[z]) {
                m_layerCost[zone.layer] = kPourLayerCost;
                continue;
            }
            if (m_pour.empty()) m_pour.assign(static_cast<std::size_t>(m_cells) * m_layers, 0);
            for (int cell : m_zoneCells[z]) m_pour[static_cast<std::size_t>(zone.layer) * m_cells + cell] = 1;
        }

        // What does not depend on the net but for the width of its track and via - the edge of the board, holes
        // without copper, cutouts and keepouts - is worked out once for each such pair and copied after that.
        std::vector<double> sizes = halfOn;
        sizes.push_back(halfVia);
        // With blind vias a via has a grid of its own on each layer as well: what is in the way of a via there.
        const bool spans = !m_spans.empty();
        const auto viaOn = [&](int layer) { return &m_viaOn[static_cast<std::size_t>(layer) * m_cells]; };
        // Marks what keeps a via away on every layer: the through grid and, with blind vias, each layer's.
        const auto markVia = [&](const Shape& shape, double reach, std::uint8_t level, int onlyLayer) {
            if (onlyLayer < 0) mark(m_via.data(), shape, reach, level);
            if (!spans) return;
            for (int layer = 0; layer < m_layers; ++layer) {
                if (onlyLayer < 0 || onlyLayer == layer) mark(viaOn(layer), shape, reach, level);
            }
        };
        if (const auto base = m_baseGrids.find(sizes); base != m_baseGrids.end()) {
            m_track = base->second.track;
            m_via = base->second.via;
            m_viaOn = base->second.viaOn;
        } else {
            m_track.assign(static_cast<std::size_t>(m_cells) * m_layers, kFree);
            m_via.assign(m_cells, kFree);
            m_viaOn.assign(spans ? static_cast<std::size_t>(m_cells) * m_layers : 0, kFree);
            for (int cell = 0; cell < m_cells; ++cell) {
                if (!m_inside[cell]) {
                    m_via[cell] = kHard;
                    for (int layer = 0; spans && layer < m_layers; ++layer) viaOn(layer)[cell] = kHard;
                    for (int layer = 0; layer < m_layers; ++layer) {
                        m_track[static_cast<std::size_t>(layer) * m_cells + cell] = kHard;
                    }
                }
            }
            for (std::size_t i = 0; i < m_board.outline.size() && m_board.outline.size() >= 3; ++i) {
                const Shape side = Shape::capsule(core::toVec(m_board.outline[i]),
                    core::toVec(m_board.outline[(i + 1) % m_board.outline.size()]), 0);
                for (int layer = 0; layer < m_layers; ++layer) {
                    perTrack(layer, halfOn[static_cast<std::size_t>(layer)], [&](double half) { mark(&m_track[static_cast<std::size_t>(layer) * m_cells], side, widened(edge + half), kHard); });
                }
                perVia(net, [&](double halfVia, double) { markVia(side, edge + halfVia + kSlack, kHard, -1); });
            }
            for (const Shape& hole : core::mechanicalHoles(m_board)) {
                for (int layer = 0; layer < m_layers; ++layer) {
                    perTrack(layer, halfOn[static_cast<std::size_t>(layer)], [&](double half) { mark(&m_track[static_cast<std::size_t>(layer) * m_cells], hole, widened(holeGap + half), kHard); });
                }
                perVia(net, [&](double halfVia, double) { markVia(hole, holeGap + halfVia + kSlack, kHard, -1); });
            }
            // The openings cut through the board: nothing inside, and the edge clearance around them.
            for (const std::vector<Point>& cutout : m_board.cutouts) {
                if (cutout.size() < 3) {
                    continue;
                }
                const double edgeGap = static_cast<double>(m_board.rules.edgeClearance);
                for (int cell = 0; cell < m_cells; ++cell) {
                    if (m_inside[cell] && core::insidePolygon({cellX(cell % m_width), cellY(cell / m_width)}, cutout)) {
                        m_via[cell] = kHard;
                        for (int layer = 0; spans && layer < m_layers; ++layer) viaOn(layer)[cell] = kHard;
                        for (int layer = 0; layer < m_layers; ++layer) {
                            m_track[static_cast<std::size_t>(layer) * m_cells + cell] = kHard;
                        }
                    }
                }
                for (std::size_t i = 0; i < cutout.size(); ++i) {
                    const Shape side = Shape::capsule(core::toVec(cutout[i]), core::toVec(cutout[(i + 1) % cutout.size()]), 0);
                    for (int layer = 0; layer < m_layers; ++layer) {
                        perTrack(layer, halfOn[static_cast<std::size_t>(layer)], [&](double half) { mark(&m_track[static_cast<std::size_t>(layer) * m_cells], side, widened(edgeGap + half), kHard); });
                    }
                    perVia(net, [&](double halfVia, double) { markVia(side, edgeGap + halfVia + kSlack, kHard, -1); });
                }
            }
            // Areas the user keeps free of copper.
            for (const core::Keepout& keepout : m_board.keepouts) {
                if (keepout.outline.size() < 3 || (!keepout.keepsTracks() && !keepout.keepsVias())) {
                    continue;
                }
                const bool tracks = keepout.keepsTracks(), vias = keepout.keepsVias();
                for (int cell = 0; cell < m_cells; ++cell) {
                    if (m_inside[cell] && core::insidePolygon({cellX(cell % m_width), cellY(cell / m_width)}, keepout.outline)) {
                        if (vias) m_via[cell] = kHard;
                        for (int layer = 0; layer < m_layers; ++layer) {
                            if (keepout.layer < 0 || keepout.layer == layer) {
                                if (tracks) m_track[static_cast<std::size_t>(layer) * m_cells + cell] = kHard;
                                if (spans && vias) viaOn(layer)[cell] = kHard;
                            }
                        }
                    }
                }
                for (std::size_t i = 0; i < keepout.outline.size(); ++i) {
                    const Shape side = Shape::capsule(core::toVec(keepout.outline[i]), core::toVec(keepout.outline[(i + 1) % keepout.outline.size()]), 0);
                    for (int layer = 0; tracks && layer < m_layers; ++layer) {
                        if (keepout.layer < 0 || keepout.layer == layer) {
                            perTrack(layer, halfOn[static_cast<std::size_t>(layer)], [&](double half) { mark(&m_track[static_cast<std::size_t>(layer) * m_cells], side, widened(half), kHard); });
                        }
                    }
                    if (vias) perVia(net, [&](double halfVia, double) { mark(m_via.data(), side, halfVia + kSlack, kHard); });
                    for (int layer = 0; spans && vias && layer < m_layers; ++layer) {
                        if (keepout.layer < 0 || keepout.layer == layer) perVia(net, [&](double halfVia, double) { mark(viaOn(layer), side, halfVia + kSlack, kHard); });
                    }
                }
            }
            m_baseGrids[sizes] = {m_track, m_via, m_viaOn};
        }
        // Outside the window nothing is free, and copper that lies there is not marked.
        Vec2 windowLow{-1e300, -1e300}, windowHigh{1e300, 1e300};
        if (windowed()) {
            for (int y = 0; y < m_height; ++y) {
                const bool row = y >= m_winY0 && y <= m_winY1;
                for (int x = 0; x < m_width; ++x) {
                    if (row && x >= m_winX0 && x <= m_winX1) {
                        x = m_winX1;
                        continue;
                    }
                    const int cell = y * m_width + x;
                    m_via[cell] = kHard;
                    for (int layer = 0; spans && layer < m_layers; ++layer) viaOn(layer)[cell] = kHard;
                    for (int layer = 0; layer < m_layers; ++layer) m_track[static_cast<std::size_t>(layer) * m_cells + cell] = kHard;
                }
            }
            windowLow = {cellX(m_winX0) - g, cellY(m_winY0) - g};
            windowHigh = {cellX(m_winX1) + g, cellY(m_winY1) + g};
        }
        // The farthest any copper reaches into the grids of this net.
        double farthest = halfVia;
        for (double half : halfOn) farthest = std::max(farthest, half);
        for (const auto& [diameter, drill] : m_areaVias) farthest = std::max(farthest, static_cast<double>(diameter) / 2);
        for (const core::Coord width : m_areaWidths) farthest = std::max(farthest, static_cast<double>(width) / 2);
        if (windowed()) {
            const core::Coord widest = m_board.widestClearance();
            farthest = widened(static_cast<double>(widest) + farthest + static_cast<double>(m_board.rules.holeToHole)) + g;
        }
        std::size_t padNumber = 0;   // pads come in one order every time: the footprints stay as they are
        for (const CopperItem& item : m_copper) {
            if (item.kind == CopperItem::Kind::Zone) {
                continue;  // poured copper gives way: it is poured again around the tracks
            }
            const bool isPad = item.kind == CopperItem::Kind::Pad;
            const std::size_t pad = isPad ? padNumber++ : 0;
            if (windowed()) {
                const Vec2 low = item.shape.min(), high = item.shape.max();
                if (high.x + farthest < windowLow.x || low.x - farthest > windowHigh.x || high.y + farthest < windowLow.y || low.y - farthest > windowHigh.y) {
                    continue;
                }
            }
            if (item.net == net) {
                // No via inside a surface-mount pad, not even of the same net:
                // solder would run into the hole.
                if (isPad && item.layer >= 0) {
                    perVia(net, [&](double halfVia, double) { markPad(m_via.data(), pad, item.shape, halfVia + kSlack, kHard); });
                    // A buried via under it is no via in the pad: only the pad's own layer.
                    if (spans && item.layer < m_layers) perVia(net, [&](double halfVia, double) { markPad(viaOn(item.layer), pad, item.shape, halfVia + kSlack, kHard); });
                }
                continue;
            }
            const std::uint8_t level = isSoft(item) ? kSoft : kHard;
            // Between two nets the larger clearance of their classes counts.
            // An area with a wider clearance around this copper is kept; a tighter one is used for copper wholly inside it.
            const double clearance = static_cast<double>(gapTo(net, item, item.layer));
            for (int layer = 0; layer < m_layers; ++layer) {
                if (item.onLayer(layer)) {
                    if (isPad) {
                        perTrack(layer, halfOn[static_cast<std::size_t>(layer)], [&](double half) { markPad(&m_track[static_cast<std::size_t>(layer) * m_cells], pad, item.shape, widened(clearance + half), level); });
                    } else {
                        perTrack(layer, halfOn[static_cast<std::size_t>(layer)], [&](double half) { markLaid(&m_track[static_cast<std::size_t>(layer) * m_cells], item, widened(clearance + half), level); });
                    }
                }
            }
            if (isPad) {
                perVia(net, [&](double halfVia, double) { markPad(m_via.data(), pad, item.shape, clearance + halfVia + kSlack, level); });
            } else {
                perVia(net, [&](double halfVia, double) { markLaid(m_via.data(), item, clearance + halfVia + kSlack, level); });
            }
            for (int layer = 0; spans && layer < m_layers; ++layer) {
                if (!item.onLayer(layer)) continue;
                if (isPad) {
                    perVia(net, [&](double halfVia, double) { markPad(viaOn(layer), pad, item.shape, clearance + halfVia + kSlack, level); });
                } else {
                    perVia(net, [&](double halfVia, double) { markLaid(viaOn(layer), item, clearance + halfVia + kSlack, level); });
                }
            }
        }
        // A new via keeps the wall between drilled holes from every hole there is, of any net:
        // the holes of vias and of through-hole pads.
        const double wall = static_cast<double>(m_board.rules.holeToHole);
        if (wall > 0) {
            // Holes are kept apart on every layer: a blind hole and a through one near it are drilled into one board.
            const auto markHole = [&](const Shape& hole) {
                perVia(net, [&](double, double ownDrill) {
                    markCapsule(m_via.data(), hole, wall + ownDrill + kSlack, kHard);
                    for (int layer = 0; spans && layer < m_layers; ++layer) markCapsule(viaOn(layer), hole, wall + ownDrill + kSlack, kHard);
                });
            };
            for (const core::Via& via : m_board.vias) {
                markHole(Shape::circle(core::toVec(via.position), static_cast<double>(via.drill) / 2));
            }
            for (const core::Footprint& footprint : m_board.footprints) {
                for (const core::Pad& pad : footprint.pads) {
                    if (pad.drill > 0) markHole(Shape::circle(core::toVec(core::padPosition(footprint, pad)), static_cast<double>(pad.drill) / 2));
                }
            }
        }
    }

    // ---- joining a conductor ---------------------------------------------

    // True when a short track from an attach point to a cell centre keeps the rules.
    // The width a track may narrow to where it leaves a pad between close neighbours (neck-down):
    // the narrowest track of the rules, when the net is drawn wider than that; 0 = no narrowing.
    core::Coord neckWidth(int net) const {
        const core::Coord narrowest = m_board.rules.neckWidthUsed();
        return narrowest > 0 && narrowest < m_board.trackWidthOf(net) ? narrowest : 0;
    }

    bool stubClear(int net, int layer, Vec2 a, Vec2 b, bool soft, core::Coord width = 0) const {
        if (width <= 0 && !m_areaWidths.empty()) {
            // Parted where an area has a width of its own, as addTrack() lays it.
            const auto rounded = [](Vec2 p) { return Point{static_cast<core::Coord>(std::llround(p.x)), static_cast<core::Coord>(std::llround(p.y))}; };
            const std::vector<core::Track> pieces = core::trackPieces(m_board, net, layer, rounded(a), rounded(b), widthOn(net, layer));
            for (const core::Track& piece : pieces) {
                if (!stubClear(net, layer, core::toVec(piece.a), core::toVec(piece.b), soft, piece.width)) return false;
            }
            if (!pieces.empty()) return true;
        }
        const double half = static_cast<double>(width > 0 ? width : widthOn(net, layer)) / 2;
        const Shape stub = Shape::capsule(a, b, half);
        const bool boxed = m_copperLow.size() == m_copper.size();
        const double lowX = std::min(a.x, b.x) - half, highX = std::max(a.x, b.x) + half, lowY = std::min(a.y, b.y) - half, highY = std::max(a.y, b.y) + half;
        const auto inTheWay = [&](std::size_t i) {
            const CopperItem& item = m_copper[i];
            if (item.net == net || !item.onLayer(layer) || (soft && isSoft(item)) ||
                item.kind == CopperItem::Kind::Zone) {
                return false;
            }
            const double gap = static_cast<double>(gapTo(net, item, layer)) + kSlack;
            if (boxed && (m_copperLow[i].x > highX + gap || m_copperHigh[i].x < lowX - gap || m_copperLow[i].y > highY + gap || m_copperHigh[i].y < lowY - gap)) {
                return false;  // too far to matter
            }
            return core::distance(stub, item.shape) < gap;
        };
        if (boxed && m_binned == m_copper.size() && m_binsAcross > 0) {
            // Only the pieces sorted into the squares the short track lies over: each was put into every square
            // within its box widened by the largest clearance there is, so none that matters is missed.
            const int x0 = binOf(lowX, m_originX, m_binsAcross), x1 = binOf(highX, m_originX, m_binsAcross);
            const int y0 = binOf(lowY, m_originY, m_binsDown), y1 = binOf(highY, m_originY, m_binsDown);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    for (int i : m_bins[static_cast<std::size_t>(y) * m_binsAcross + x]) {
                        if (inTheWay(static_cast<std::size_t>(i))) return false;
                    }
                }
            }
        } else {
            for (std::size_t i = 0; i < m_copper.size(); ++i) {
                if (inTheWay(i)) return false;
            }
        }
        for (const Shape& hole : m_holes) {
            if (core::distance(stub, hole) < static_cast<double>(m_board.rules.holeClearance) + kSlack) {
                return false;
            }
        }
        // The grid knows the cutouts and the areas kept free of tracks at its cells; a short track between a pad and
        // a cell may cross one that lies between them.
        const auto crosses = [&](const std::vector<Point>& outline, double gap) {
            if (outline.size() < 3) return false;
            if (core::insidePolygon(a, outline) || core::insidePolygon(b, outline)) return true;
            for (std::size_t i = 0; i < outline.size(); ++i) {
                if (core::segmentDistance(a, b, core::toVec(outline[i]), core::toVec(outline[(i + 1) % outline.size()])) < gap + half + kSlack) return true;
            }
            return false;
        };
        for (const std::vector<Point>& cutout : m_board.cutouts) {
            if (crosses(cutout, static_cast<double>(m_board.rules.edgeClearance))) return false;
        }
        for (const core::Keepout& keepout : m_board.keepouts) {
            if (keepout.keepsTracks() && (keepout.layer < 0 || keepout.layer == layer) && crosses(keepout.outline, 0)) return false;
        }
        if (m_board.outline.size() >= 3) {
            const double edge = static_cast<double>(m_board.rules.edgeClearance);
            for (std::size_t i = 0; i < m_board.outline.size(); ++i) {
                const Shape side = Shape::capsule(core::toVec(m_board.outline[i]),
                    core::toVec(m_board.outline[(i + 1) % m_board.outline.size()]), 0);
                if (core::distance(stub, side) < edge + kSlack) {
                    return false;
                }
            }
        }
        return true;
    }

    // The attach points of one conductor (a set of copper items of the net).
    std::vector<Attach> attachPoints(const std::vector<int>& members) const {
        std::vector<Attach> points;
        for (int index : members) {
            const CopperItem& item = m_copper[index];
            if (item.kind == CopperItem::Kind::Pad) {
                const core::Footprint& footprint = m_board.footprints[item.index];
                const core::Pad& pad = footprint.pads[item.padIndex];
                points.push_back({core::padPosition(footprint, pad), item.layer, 0, 1 << 20, true, item.shape,
                                  footprint.reference + "." + pad.name});
            } else if (item.kind == CopperItem::Kind::Zone) {
                continue;  // poured copper is joined anywhere on it, see zoneSeeds
            } else if (item.kind == CopperItem::Kind::Track) {
                const core::Track& track = m_board.tracks[item.index];
                points.push_back({track.a, track.layer, 0, 1 << 20, false, {}, "track"});
                points.push_back({track.b, track.layer, 0, 1 << 20, false, {}, "track"});
            } else {
                const core::Via& via = m_board.vias[item.index];
                points.push_back({via.position, -1, core::viaFirstLayer(m_board, via), core::viaLastLayer(m_board, via), false, {}, "via"});
            }
        }
        return points;
    }

    // Grid nodes from which a track can reach the attach points.
    // `first` is the index the points have in m_attach.
    std::vector<Seed> seedsOf(int net, const std::vector<Attach>& points, int first, bool soft) const {
        const double g = static_cast<double>(m_grid);
        const std::uint8_t allowed = soft ? kSoft : kFree;
        std::vector<Seed> seeds;
        std::set<int> seen;
        for (std::size_t p = 0; p < points.size(); ++p) {
            const Attach& attach = points[p];
            const Vec2 at = core::toVec(attach.point);
            const double fx = (at.x - static_cast<double>(m_originX)) / g;
            const double fy = (at.y - static_cast<double>(m_originY)) / g;
            std::vector<std::pair<int, int>> cells = {
                {static_cast<int>(std::floor(fx)), static_cast<int>(std::floor(fy))},
                {static_cast<int>(std::ceil(fx)), static_cast<int>(std::floor(fy))},
                {static_cast<int>(std::floor(fx)), static_cast<int>(std::ceil(fy))},
                {static_cast<int>(std::ceil(fx)), static_cast<int>(std::ceil(fy))}};
            if (attach.isPad) {
                // Any cell on the pad will do; on large pads every few cells is enough.
                const int x0 = static_cast<int>(std::ceil((attach.pad.min().x - static_cast<double>(m_originX)) / g));
                const int x1 = static_cast<int>(std::floor((attach.pad.max().x - static_cast<double>(m_originX)) / g));
                const int y0 = static_cast<int>(std::ceil((attach.pad.min().y - static_cast<double>(m_originY)) / g));
                const int y1 = static_cast<int>(std::floor((attach.pad.max().y - static_cast<double>(m_originY)) / g));
                const int step = std::max(1, std::max(x1 - x0, y1 - y0) / 16);
                for (int y = y0; y <= y1; y += step) {
                    for (int x = x0; x <= x1; x += step) {
                        if (core::distance({cellX(x), cellY(y)}, attach.pad) <= 0) {
                            cells.emplace_back(x, y);
                        }
                    }
                }
            }
            const std::size_t had = seeds.size();
            const auto tryCells = [&](const std::vector<std::pair<int, int>>& candidates, bool neckOnly) {
            for (const auto& [x, y] : candidates) {
                if (x < 0 || y < 0 || x >= m_width || y >= m_height) {
                    continue;
                }
                const int cell = y * m_width + x;
                for (int layer = 0; layer < m_layers; ++layer) {
                    if ((attach.layer >= 0 && attach.layer != layer) || layer < attach.firstLayer || layer > attach.lastLayer) {
                        continue;
                    }
                    const int node = layer * m_cells + cell;
                    if (m_track[node] > allowed || seen.count(node)) {
                        continue;
                    }
                    // At full width when there is room; from a pad between close neighbours at the
                    // narrowest width allowed, which costs a little so that full width is taken where it fits.
                    bool neck = false;
                    if (neckOnly || !stubClear(net, layer, at, {cellX(x), cellY(y)}, soft)) {
                        const core::Coord narrow = attach.isPad ? neckWidth(net) : 0;
                        if (narrow <= 0 || std::hypot(at.x - cellX(x), at.y - cellY(y)) > static_cast<double>(m_board.rules.neckLengthUsed()) || !stubClear(net, layer, at, {cellX(x), cellY(y)}, soft, narrow)) {
                            continue;
                        }
                        neck = true;
                    }
                    seen.insert(node);
                    const float stub = static_cast<float>(std::hypot(at.x - cellX(x), at.y - cellY(y)) / g);
                    seeds.push_back({node, first + static_cast<int>(p), stub + (neck ? 0.5f : 0.0f), neck});
                }
            }
                    };
            tryCells(cells, false);
            // A pad no full-width track can leave (close neighbours on both sides): the free cells a
            // little way off, reached by a narrow track from the middle of the pad.
            if (seeds.size() == had && attach.isPad && neckWidth(net) > 0) {
                const double reach = 1.5 * static_cast<double>(m_board.trackWidthOf(net)) + static_cast<double>(m_board.clearanceOf(net));
                const int x0 = static_cast<int>(std::floor((attach.pad.min().x - reach - static_cast<double>(m_originX)) / g));
                const int x1 = static_cast<int>(std::ceil((attach.pad.max().x + reach - static_cast<double>(m_originX)) / g));
                const int y0 = static_cast<int>(std::floor((attach.pad.min().y - reach - static_cast<double>(m_originY)) / g));
                const int y1 = static_cast<int>(std::ceil((attach.pad.max().y + reach - static_cast<double>(m_originY)) / g));
                std::vector<std::pair<int, int>> ring;
                for (int y = y0; y <= y1; ++y) {
                    for (int x = x0; x <= x1; ++x) {
                        const double away = core::distance({cellX(x), cellY(y)}, attach.pad);
                        if (away > 0 && away <= reach) ring.emplace_back(x, y);
                    }
                }
                tryCells(ring, true);
            }
        }
        return seeds;
    }

    // ---- search ----------------------------------------------------------

    // Cheapest path from any source to any target, as nodes from source to target.
    std::vector<int> search(const std::vector<Seed>& sources, const std::vector<Seed>& targets, bool soft) {
        const std::uint8_t allowed = soft ? kSoft : kFree;
        const float viaCost = static_cast<float>(m_options.viaCostMm * 1e6 / static_cast<double>(m_grid));
        // How many steps apart two vias of one track must be: their holes and the wall between them.
        core::Coord drill = m_board.rules.viaDrill;
        for (const core::NetClass& netClass : m_board.rules.classes) drill = std::max(drill, netClass.viaDrill);
        const int viaReach = static_cast<int>(std::ceil(static_cast<double>(drill + m_board.rules.holeToHole) / static_cast<double>(m_grid))) + 1;
        const std::size_t nodes = static_cast<std::size_t>(m_cells) * m_layers;
        // A turn costs something, so the cheapest way to a cell is not always the start of the cheapest way on from it:
        // one a little dearer may already run in the direction it goes on in. Each cell is therefore kept once for each
        // direction it is reached in (and once for a start or a via). On a very large grid the memory for that is not
        // taken and a cell is kept once, as cheap as it was reached first.
        const int ways = (m_options.directions || m_everyDirection) && nodes <= kMostTurnNodes ? 9 : 1;
        const std::size_t states = nodes * static_cast<std::size_t>(ways);
        const auto stateOf = [ways](int node, int direction) { return ways == 1 ? node : node * ways + (direction >= 0 ? direction : 8); };

        // The arrays are as large as the board and a search usually touches a small part of them: a node
        // is made new the first time a search touches it, not all of them before every search.
        if (m_stamp.size() != states) {
            m_stamp.assign(states, 0);
            m_nodeStamp.assign(nodes, 0);
            m_cheapest.resize(nodes);
            m_cost.resize(states);
            m_parent.resize(states);
            m_direction.resize(states);
            m_targetCost.resize(nodes);
            m_finished.resize(nodes);
            m_generation = 0;
        }
        if (++m_generation == 0) {
            std::fill(m_stamp.begin(), m_stamp.end(), 0u);
            std::fill(m_nodeStamp.begin(), m_nodeStamp.end(), 0u);
            m_generation = 1;
        }
        const auto touchNode = [&](int node) {
            if (m_nodeStamp[node] == m_generation) return;
            m_nodeStamp[node] = m_generation;
            m_cheapest[node] = std::numeric_limits<float>::infinity();
            m_targetCost[node] = -1.0f;
            m_finished[node] = 0;
        };
        const auto touch = [&](int state) {
            if (m_stamp[state] == m_generation) return;
            m_stamp[state] = m_generation;
            m_cost[state] = std::numeric_limits<float>::infinity();
            m_parent[state] = -1;
            m_direction[state] = -1;
            touchNode(state / ways);
        };

        int minX = m_width, minY = m_height, maxX = -1, maxY = -1;
        for (const Seed& seed : targets) {
            touchNode(seed.node);
            m_targetCost[seed.node] = seed.cost;
            const int cell = seed.node % m_cells;
            minX = std::min(minX, cell % m_width);
            maxX = std::max(maxX, cell % m_width);
            minY = std::min(minY, cell / m_width);
            maxY = std::max(maxY, cell / m_width);
        }
        const auto estimate = [&](int cell) {
            const int x = cell % m_width;
            const int y = cell / m_width;
            const int dx = std::max({minX - x, 0, x - maxX});
            const int dy = std::max({minY - y, 0, y - maxY});
            return static_cast<float>(std::max(dx, dy)) + 0.41421356f * static_cast<float>(std::min(dx, dy));
        };

        using Entry = std::pair<float, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
        float nearest = std::numeric_limits<float>::infinity();
        for (const Seed& seed : sources) {
            const int state = stateOf(seed.node, -1);
            touch(state);
            if (seed.cost < m_cost[state]) {
                m_cost[state] = seed.cost;
                m_cheapest[seed.node] = std::min(m_cheapest[seed.node], seed.cost);
                open.emplace(seed.cost + estimate(seed.node % m_cells), state);
            }
            nearest = std::min(nearest, seed.cost + estimate(seed.node % m_cells));
        }
        // The longest way a bounded search still takes: three times the straight one and 25 mm more,
        // with room for some vias.
        const float bound = !soft && m_boundDetours ? 3.0f * nearest + static_cast<float>(25e6 / static_cast<double>(m_grid)) + 4 * viaCost
                                                    : std::numeric_limits<float>::infinity();

        // Reaches a state at a cost. A way dearer than the cheapest to its cell by more than the sharpest turn cannot be
        // the start of a better one: the cheapest turns and is ahead.
        const auto reach = [&](int node, int direction, float cost, int from) {
            const int state = stateOf(node, direction);
            touch(state);
            if (cost >= m_cost[state] || (ways > 1 && cost >= m_cheapest[node] + kTurn90)) return;
            m_cost[state] = cost;
            m_cheapest[node] = std::min(m_cheapest[node], cost);
            m_parent[state] = from;
            m_direction[state] = static_cast<std::int8_t>(direction);
            open.emplace(cost + estimate(node % m_cells), state);
        };

        int found = -1;
        int popped = 0;
        while (!open.empty()) {
            // A long search asks the window now and then whether to go on: Stop is felt within a moment,
            // not only between two nets.
            if ((++popped & 0xFFFF) == 0 && stopAsked()) break;
            const auto [priority, entry] = open.top();
            open.pop();
            if (entry < 0) {
                found = -1 - entry;  // the cheapest way to a pad, its last short track included
                break;
            }
            if (priority > bound) break;
            const int state = entry;
            const int node = state / ways;
            const int cell = node % m_cells;
            const int layer = node / m_cells;
            const float cost = m_cost[state];
            if (priority > cost + estimate(cell) + 1e-2f) {
                continue;  // an older, worse entry for this node
            }
            if (ways > 1 && cost >= m_cheapest[node] + kTurn90) continue;   // a cheaper way got there since
            if (m_targetCost[node] >= 0 && !m_finished[node]) {
                // Reaching the cell is not the end: the short track from here
                // to the pad counts too, so pads are entered the short way.
                m_finished[node] = 1;
                open.emplace(cost + m_targetCost[node], -1 - state);
            }
            const int x = cell % m_width;
            const int y = cell / m_width;
            const int came = m_direction[state];
            for (int d = 0; d < 8; ++d) {
                const int nx = x + kDx[d];
                const int ny = y + kDy[d];
                if (nx < 0 || ny < 0 || nx >= m_width || ny >= m_height) {
                    continue;
                }
                const int next = layer * m_cells + ny * m_width + nx;
                const std::uint8_t level = m_track[next];
                if (level > allowed) {
                    continue;
                }
                float step = ((d & 1) ? 1.41421356f : 1.0f) * (!m_pour.empty() && m_pour[next] ? kPourLayerCost : m_layerCost[layer]);
                // Against the direction of the layer: across it at twice the price, aslant a little dearer.
                if (m_layerUse[layer] == core::LayerUse::Horizontal && kDy[d] != 0) step *= kDx[d] != 0 ? kAslant : kAcross;
                else if (m_layerUse[layer] == core::LayerUse::Vertical && kDx[d] != 0) step *= kDy[d] != 0 ? kAslant : kAcross;
                if (level == kSoft) {
                    step += m_softPenalty;
                }
                if (!m_reserve.empty() && m_reserve[next] > 0 && m_reserve[next] != m_net) {
                    step += kReservePenalty;
                }
                step += m_history[next];
                if (came >= 0 && came != d) {
                    const int turn = std::min(std::abs(came - d), 8 - std::abs(came - d));
                    step += turn == 1 ? kTurn45 : kTurn90;
                }
                reach(next, d, cost + step, state);
            }
            // Change layer through a via - not right after one: one via takes the track to any layer it joins.
            const bool afterVia = m_direction[state] == kByVia;
            // Not a second via a step or two after the last one of this very track: the two holes
            // would be drilled into each other. The way back is short, so this costs little.
            const auto viaNearBy = [&]() {
                for (int back = state, steps = 0; steps < viaReach && m_parent[back] >= 0; ++steps) {
                    const int before = m_parent[back];
                    const int there = before / ways % m_cells;
                    if (there == back / ways % m_cells && there != cell) return true;  // a layer change close by
                    back = before;
                }
                return false;
            };
            // Blind and buried vias: the layers they join must be free there, the others need not be.
            if (!m_spans.empty() && !afterVia) {
                bool checkedNear = false, near = false;
                for (const auto& [first, last] : m_spans) {
                    if (layer < first || layer > last) continue;
                    bool free = true, soft = false;
                    for (int other = first; other <= last && free; ++other) {
                        const std::uint8_t track = m_track[other * m_cells + cell], hole = m_viaOn[static_cast<std::size_t>(other) * m_cells + cell];
                        free = track <= allowed && hole <= allowed;
                        soft = soft || hole == kSoft;
                    }
                    if (!free) continue;
                    if (!checkedNear) near = viaNearBy(), checkedNear = true;
                    if (near) break;
                    const float step = viaCost + (soft ? kSoftPenalty : 0.0f);
                    for (int other = first; other <= last; ++other) {
                        const int next = other * m_cells + cell;
                        if (other == layer) continue;
                        reach(next, kByVia, cost + step, state);
                    }
                }
            }
            if (m_layers > 1 && !afterVia && m_via[cell] <= allowed) {
                bool free = true;
                for (int other = 0; other < m_layers && free; ++other) {
                    free = m_track[other * m_cells + cell] <= allowed;
                }
                if (free && viaNearBy()) free = false;
                if (free) {
                    const float step = viaCost + (m_via[cell] == kSoft ? kSoftPenalty : 0.0f);
                    for (int other = 0; other < m_layers; ++other) {
                        const int next = other * m_cells + cell;
                        if (other == layer) continue;
                        reach(next, kByVia, cost + step, state);
                    }
                }
            }
        }

        std::vector<int> path;
        for (int state = found; state >= 0; state = m_parent[state]) {
            path.push_back(state / ways);
        }
        std::reverse(path.begin(), path.end());
        return path;
    }

    // ---- writing copper ----------------------------------------------------

    void addTrack(int net, int layer, Point a, Point b, core::Coord width = 0) {
        if (a == b) {
            return;
        }
        if (width <= 0 && !m_areaWidths.empty()) {
            for (const core::Track& piece : core::trackPieces(m_board, net, layer, a, b, widthOn(net, layer))) {
                m_board.tracks.push_back(piece);
                m_madeTrack.push_back(1);
            }
            return;
        }
        m_board.tracks.push_back({net, layer, a, b, width > 0 ? width : widthOn(net, layer)});
        m_madeTrack.push_back(1);
    }

    // Turns a path of grid nodes into tracks and vias.
    void emitPath(int net, const std::vector<int>& path) {
        std::size_t start = 0;
        for (std::size_t i = 1; i <= path.size(); ++i) {
            const bool end = i == path.size();
            const bool layerChange = !end && path[i] / m_cells != path[i - 1] / m_cells;
            bool bend = false;
            if (!end && !layerChange && i >= start + 2) {
                const Point p0 = cellPoint(path[i - 2] % m_cells);
                const Point p1 = cellPoint(path[i - 1] % m_cells);
                const Point p2 = cellPoint(path[i] % m_cells);
                bend = (p1.x - p0.x) != (p2.x - p1.x) || (p1.y - p0.y) != (p2.y - p1.y);
            }
            if (end || layerChange || bend) {
                addTrack(net, path[start] / m_cells, cellPoint(path[start] % m_cells), cellPoint(path[i - 1] % m_cells));
                start = i - 1;
            }
            if (layerChange) {
                // A via of the net that already stands there is used, not drilled a second time.
                const Point at = cellPoint(path[i] % m_cells);
                // A blind or buried one only when it joins both layers of this change.
                const int above = static_cast<int>(path[i - 1] / m_cells), below = static_cast<int>(path[i] / m_cells);
                const bool there = std::any_of(m_board.vias.begin(), m_board.vias.end(), [&](const core::Via& via) {
                    return via.net == net && via.position == at && core::viaOnLayer(m_board, via, above) && core::viaOnLayer(m_board, via, below);
                });
                if (!there) {
                    const auto [diameter, drilled] = m_board.viaSizeAt(net, at);
                    core::Via via{net, at, diameter, drilled};
                    // The shortest blind or buried via of the rules that joins both layers and has room
                    // there, else a through via.
                    const int cell = path[i] % m_cells;
                    int bestFirst = 0, bestLast = m_layers - 1;
                    for (const auto& [first, last] : m_spans) {
                        if (first > std::min(above, below) || last < std::max(above, below) || last - first >= bestLast - bestFirst) continue;
                        bool free = true;
                        for (int layer = first; layer <= last && free; ++layer) {
                            free = m_track[layer * m_cells + cell] <= kSoft && m_viaOn[static_cast<std::size_t>(layer) * m_cells + cell] <= kSoft;
                        }
                        if (free) bestFirst = first, bestLast = last;
                    }
                    if (bestFirst != 0 || bestLast != m_layers - 1) {
                        core::setViaLayers(m_board, via, bestFirst, bestLast);
                        core::sizeIfMicro(m_board, via);
                    }
                    m_board.vias.push_back(via);
                    m_madeVia.push_back(1);
                    // The next connection of this net keeps the wall between holes from this via too;
                    // the grids are built once for a net, before its first connection.
                    if (m_board.rules.holeToHole > 0) {
                        const double wall = static_cast<double>(m_board.rules.holeToHole);
                        const Shape hole = Shape::circle(core::toVec(at), static_cast<double>(drilled) / 2);
                        perVia(net, [&](double, double drill) {
                            mark(m_via.data(), hole, wall + drill + kSlack, kHard);
                            for (int layer = 0; !m_spans.empty() && layer < m_layers; ++layer) mark(&m_viaOn[static_cast<std::size_t>(layer) * m_cells], hole, wall + drill + kSlack, kHard);
                        });
                    }
                }
                start = i;
            }
        }
    }

    void truncate(std::size_t tracks, std::size_t vias) {
        m_board.tracks.resize(tracks);
        m_madeTrack.resize(tracks);
        m_board.vias.resize(vias);
        m_madeVia.resize(vias);
    }

    // Takes out everything this run routed for the net.
    void removeMade(int net) {
        std::size_t kept = 0;
        for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
            if (!(m_madeTrack[t] && m_board.tracks[t].net == net)) {
                m_board.tracks[kept] = m_board.tracks[t];
                m_madeTrack[kept++] = m_madeTrack[t];
            }
        }
        m_board.tracks.resize(kept);
        m_madeTrack.resize(kept);
        kept = 0;
        for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
            if (!(m_madeVia[v] && m_board.vias[v].net == net)) {
                m_board.vias[kept] = m_board.vias[v];
                m_madeVia[kept++] = m_madeVia[v];
            }
        }
        m_board.vias.resize(kept);
        m_madeVia.resize(kept);
    }

    // Routed nets whose copper is now too close to the copper just added for `net`.
    std::set<int> victimsOf(int net, std::size_t firstTrack, std::size_t firstVia) const {
        const std::vector<CopperItem> copper = core::collectCopper(m_board);
        std::vector<const CopperItem*> added;
        for (const CopperItem& item : copper) {
            if ((item.kind == CopperItem::Kind::Track && item.index >= static_cast<int>(firstTrack)) ||
                (item.kind == CopperItem::Kind::Via && item.index >= static_cast<int>(firstVia))) {
                added.push_back(&item);
            }
        }
        std::set<int> victims;
        for (const CopperItem& item : copper) {
            if (item.net == net || !isSoft(item) || victims.count(item.net)) {
                continue;
            }
            for (const CopperItem* fresh : added) {
                if (fresh->sharesLayer(item) &&
                    core::distance(fresh->shape, item.shape) < static_cast<double>(gapTo(net, item, item.layer)) + kSlack) {
                    victims.insert(item.net);
                    break;
                }
            }
        }
        return victims;
    }

    // ---- one net -----------------------------------------------------------

    // The conductors of a net as the board is now. Also refreshes m_copper.
    std::vector<Island> islandsOf(int net) {

        const core::Connectivity connectivity = core::findConnectivity(m_board, net);
        m_copper = connectivity.items;
        // The box around each piece, so that what is far from a short track is passed over at once.
        m_copperLow.resize(m_copper.size());
        m_copperHigh.resize(m_copper.size());
        m_zoneItems.clear();
        for (std::size_t i = 0; i < m_copper.size(); ++i) {
            if (m_copper[i].kind == CopperItem::Kind::Zone) m_zoneItems.push_back(i);
            m_copperLow[i] = m_copper[i].shape.min();
            m_copperHigh[i] = m_copper[i].shape.max();
        }
        // The pieces sorted into squares of the board, for the checks of short tracks, widened by the
        // widest clearance of the nets, of rules between nets and of areas with rules of their own.
        m_binned = 0;
        {
            const double reach = static_cast<double>(m_board.widestClearance()) + kSlack;
            m_binsAcross = std::max(1, static_cast<int>(std::ceil(static_cast<double>(m_width) * static_cast<double>(m_grid) / kBin)));
            m_binsDown = std::max(1, static_cast<int>(std::ceil(static_cast<double>(m_height) * static_cast<double>(m_grid) / kBin)));
            m_bins.assign(static_cast<std::size_t>(m_binsAcross) * m_binsDown, {});
            m_zoneBins.assign(m_bins.size(), {});
            for (std::size_t i = 0; i < m_copper.size(); ++i) {
                std::vector<std::vector<int>>& bins = m_copper[i].kind == CopperItem::Kind::Zone ? m_zoneBins : m_bins;
                const int x0 = binOf(m_copperLow[i].x - reach, m_originX, m_binsAcross), x1 = binOf(m_copperHigh[i].x + reach, m_originX, m_binsAcross);
                const int y0 = binOf(m_copperLow[i].y - reach, m_originY, m_binsDown), y1 = binOf(m_copperHigh[i].y + reach, m_originY, m_binsDown);
                for (int y = y0; y <= y1; ++y) {
                    for (int x = x0; x <= x1; ++x) bins[static_cast<std::size_t>(y) * m_binsAcross + x].push_back(static_cast<int>(i));
                }
            }
            m_binned = m_copper.size();
        }
        std::map<int, Island> groups;
        for (std::size_t i = 0; i < m_copper.size(); ++i) {
            if (m_copper[i].net != net) {
                continue;
            }
            Island& island = groups[connectivity.group[i]];
            island.members.push_back(static_cast<int>(i));
            island.hasPad = island.hasPad || m_copper[i].kind == CopperItem::Kind::Pad;
            island.hasZone = island.hasZone || m_copper[i].kind == CopperItem::Kind::Zone;
        }
        std::vector<Island> islands;
        for (auto& [group, island] : groups) {
            island.points = attachPoints(island.members);
            islands.push_back(std::move(island));
        }
        return islands;
    }

    // Grid nodes on the poured copper of an island: a track may join it anywhere.
    void zoneSeeds(const Island& island, bool soft, std::vector<Seed>& seeds) const {
        const double g = static_cast<double>(m_grid);
        const std::uint8_t allowed = soft ? kSoft : kFree;
        std::vector<std::uint8_t> seen(static_cast<std::size_t>(m_cells) * m_layers, 0);
        for (int index : island.members) {
            const CopperItem& item = m_copper[index];
            if (item.kind != CopperItem::Kind::Zone) {
                continue;
            }
            const Shape& shape = item.shape;
            const int x0 = std::max(0, static_cast<int>(std::ceil((shape.min().x - static_cast<double>(m_originX)) / g)));
            const int x1 = std::min(m_width - 1, static_cast<int>(std::floor((shape.max().x - static_cast<double>(m_originX)) / g)));
            const int y0 = std::max(0, static_cast<int>(std::ceil((shape.min().y - static_cast<double>(m_originY)) / g)));
            const int y1 = std::min(m_height - 1, static_cast<int>(std::floor((shape.max().y - static_cast<double>(m_originY)) / g)));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const int node = item.layer * m_cells + y * m_width + x;
                    if (!seen[node] && m_track[node] <= allowed && core::distance({cellX(x), cellY(y)}, shape) <= 0) {
                        seen[node] = 1;
                        seeds.push_back({node, -1, 0});
                    }
                }
            }
        }
    }

    // Adds the island's attach points to m_attach and returns its seeds.
    std::vector<Seed> seedsOfIsland(int net, const Island& island, bool soft) {
        const int first = static_cast<int>(m_attach.size());
        m_attach.insert(m_attach.end(), island.points.begin(), island.points.end());
        std::vector<Seed> seeds = seedsOf(net, island.points, first, soft);
        if (island.hasZone) {
            zoneSeeds(island, soft, seeds);
        }
        return seeds;
    }

    // Searches from the sources to the targets and writes the copper.
    // Returns the path, empty when there is none.
    std::vector<int> connect(int net, const std::vector<Seed>& sources, const std::vector<Seed>& targets, bool soft) {
        const std::vector<int> path = search(sources, targets, soft);
        if (path.empty()) {
            return path;
        }
        // Cells where this net pushed through another: every net pays more to
        // use them from now on, so the nets settle on different ways.
        for (int node : path) {
            if (m_track[node] == kSoft) {
                m_history[node] = std::min(kHistoryMax, m_history[node] + kHistoryStep);
            }
        }
        // Short tracks from the attach points to the grid, then the path itself.
        const auto stub = [&](const std::vector<Seed>& seeds, int node) {
            const Seed* cheapest = nullptr;
            for (const Seed& seed : seeds) {
                if (seed.node == node && (!cheapest || seed.cost < cheapest->cost)) {
                    cheapest = &seed;
                }
            }
            if (cheapest && cheapest->attach >= 0) {
                // From the attach point to the grid at 45 or 90 degrees: a straight piece and a slanted
                // one, whichever order is clear; only when neither is, the short direct way.
                const Point from = m_attach[cheapest->attach].point, to = cellPoint(node % m_cells);
                const int layer = node / m_cells;
                const core::Coord dx = to.x - from.x, dy = to.y - from.y;
                const core::Coord slant = std::min(std::abs(dx), std::abs(dy));
                const core::Coord width = cheapest->neck ? neckWidth(net) : 0;  // 0 = the width of the net
                if (slant != 0 && std::abs(dx) != std::abs(dy)) {
                    const Point diagonal{dx < 0 ? -slant : slant, dy < 0 ? -slant : slant};
                    const Point straightFirst{to.x - diagonal.x, to.y - diagonal.y}, slantFirst{from.x + diagonal.x, from.y + diagonal.y};
                    for (const Point elbow : {straightFirst, slantFirst}) {
                        if (stubClear(net, layer, core::toVec(from), core::toVec(elbow), soft, width) && stubClear(net, layer, core::toVec(elbow), core::toVec(to), soft, width)) {
                            addTrack(net, layer, from, elbow, width);
                            addTrack(net, layer, elbow, to, width);
                            return;
                        }
                    }
                }
                addTrack(net, layer, from, to, width);
            }
        };
        stub(sources, path.front());
        stub(targets, path.back());
        emitPath(net, path);
        return path;
    }

    std::string unreachable(int net, const Island& island) const {
        const std::string name = island.points.empty() ? "the poured copper" : island.points.front().name;
        return name + " cannot be reached: there is no room for a " + widthText(net) +
               " track with the clearance rule";
    }

    // Joins the conductors of the net that hold a pad into one. With
    // `keepPartial` a pad that cannot be reached is skipped and the rest is
    // kept; without it a failure leaves the board as it was.
    bool routeNet(int net, bool soft, std::string& reason, bool keepPartial = false) {
        // First in a window around the pads of the net, then, if that does not do, on the whole board.
        if (routeNetIn(net, soft, reason, keepPartial, true)) return true;
        return m_windowFailed && routeNetIn(net, soft, reason, keepPartial, false);
    }

    bool routeNetIn(int net, bool soft, std::string& reason, bool keepPartial, bool inWindow) {
        m_windowFailed = false;
        std::vector<Island> islands = islandsOf(net);
        std::erase_if(islands, [](const Island& island) { return !island.hasPad; });
        if (islands.size() < 2) {
            return true;
        }
        m_winX1 = -1;
        if (inWindow) {
            double lowX = 1e300, lowY = 1e300, highX = -1e300, highY = -1e300;
            for (const Island& island : islands) {
                for (const Attach& attach : island.points) {
                    lowX = std::min(lowX, static_cast<double>(attach.point.x)), highX = std::max(highX, static_cast<double>(attach.point.x));
                    lowY = std::min(lowY, static_cast<double>(attach.point.y)), highY = std::max(highY, static_cast<double>(attach.point.y));
                }
            }
            if (lowX <= highX) {
                // Room around the pads: 8 mm, or half the size of the net when that is more.
                const double margin = std::max(kWindowMargin, 0.5 * std::max(highX - lowX, highY - lowY));
                const double g = static_cast<double>(m_grid);
                m_winX0 = std::max(0, static_cast<int>(std::floor((lowX - margin - static_cast<double>(m_originX)) / g)));
                m_winY0 = std::max(0, static_cast<int>(std::floor((lowY - margin - static_cast<double>(m_originY)) / g)));
                m_winX1 = std::min(m_width - 1, static_cast<int>(std::ceil((highX + margin - static_cast<double>(m_originX)) / g)));
                m_winY1 = std::min(m_height - 1, static_cast<int>(std::ceil((highY + margin - static_cast<double>(m_originY)) / g)));
                if (m_winX0 == 0 && m_winY0 == 0 && m_winX1 == m_width - 1 && m_winY1 == m_height - 1) m_winX1 = -1;   // the whole board anyway
            }
        }
        struct Whole { int& x1; ~Whole() { x1 = -1; } } whole{m_winX1};
        const bool window = windowed();

        buildGrids(net);
        const std::size_t firstTrack = m_board.tracks.size();
        const std::size_t firstVia = m_board.vias.size();
        bool complete = true;

        // Grow from the largest conductor: with poured copper that is the pour.
        std::size_t largest = 0;
        for (std::size_t i = 1; i < islands.size(); ++i) {
            if (islands[i].members.size() > islands[largest].members.size()) {
                largest = i;
            }
        }
        std::swap(islands[0], islands[largest]);

        m_attach.clear();
        std::vector<Seed> tree = seedsOfIsland(net, islands.front(), soft);
        std::vector<Point> joined;
        for (const Attach& attach : islands.front().points) {
            joined.push_back(attach.point);
        }
        if (tree.empty()) {
            reason = unreachable(net, islands.front());
            m_windowFailed = window;
            return false;
        }
        islands.erase(islands.begin());

        while (!islands.empty()) {
            // Nearest island next.
            std::size_t nearest = 0;
            double best = 1e300;
            for (std::size_t i = 0; i < islands.size(); ++i) {
                for (const Attach& attach : islands[i].points) {
                    for (Point p : joined) {
                        const double d = std::hypot(static_cast<double>(attach.point.x - p.x),
                                                    static_cast<double>(attach.point.y - p.y));
                        if (d < best) {
                            best = d;
                            nearest = i;
                        }
                    }
                }
            }
            const Island island = islands[nearest];
            islands.erase(islands.begin() + static_cast<std::ptrdiff_t>(nearest));

            const std::vector<Seed> targets = seedsOfIsland(net, island, soft);
            std::vector<int> path;
            if (targets.empty()) {
                reason = unreachable(net, island);
            } else {
                path = connect(net, tree, targets, soft);
                if (path.empty()) {
                    reason = "no free path to " + (island.points.empty() ? std::string("the poured copper") : island.points.front().name);
                }
            }
            if (path.empty()) {
                if (window) {
                    // Perhaps only the window was too small: the caller tries the whole board.
                    truncate(firstTrack, firstVia);
                    m_windowFailed = true;
                    return false;
                }
                if (!keepPartial) {
                    truncate(firstTrack, firstVia);
                    return false;
                }
                complete = false;
                continue;
            }
            for (int node : path) {
                tree.push_back({node, -1, 0});
            }
            tree.insert(tree.end(), targets.begin(), targets.end());
            for (const Attach& attach : island.points) {
                joined.push_back(attach.point);
            }
        }
        return complete;
    }

    // ---- poured copper -------------------------------------------------------

    // Pours the copper; not again when nothing it runs around has changed since: on a board with several pours that is
    // most of the time a small job takes.
    void pour(bool keepLoosePieces) {
        std::size_t key = 1469598103934665603ull;
        const auto mix = [&](std::int64_t value) { key = (key ^ static_cast<std::size_t>(value)) * 1099511628211ull; };
        mix(keepLoosePieces ? 1 : 2);
        for (const core::Track& t : m_board.tracks) {
            for (std::int64_t value : {t.a.x, t.a.y, t.b.x, t.b.y, t.width, t.bow, static_cast<Coord>(t.layer), static_cast<Coord>(t.net)}) mix(value);
        }
        mix(3);
        for (const core::Via& v : m_board.vias) {
            for (std::int64_t value : {v.position.x, v.position.y, v.diameter, v.drill, static_cast<Coord>(core::viaFirstLayer(m_board, v)),
                                       static_cast<Coord>(core::viaLastLayer(m_board, v)), static_cast<Coord>(v.net)}) mix(value);
        }
        if (m_poured && m_pouredKey == key) return;
        core::fillZones(m_board, keepLoosePieces);
        m_poured = true;
        m_pouredKey = key;
    }
    void unpour() {
        core::clearZoneFills(m_board);
        m_poured = false;
    }
    bool m_poured = false;
    std::size_t m_pouredKey = 0;

    // Joins every pad of the net that is not on its poured copper to the
    // nearest copper of the net: usually a short track and a via into the pour.
    void joinPadsToPour(int net, std::string& reason) {
        const std::vector<Island> islands = islandsOf(net);
        if (std::none_of(islands.begin(), islands.end(), [](const Island& island) { return island.hasZone; })) {
            return;
        }
        // Every pad on the pour already: nothing to look for.
        if (std::none_of(islands.begin(), islands.end(), [](const Island& island) { return island.hasPad && !island.hasZone; })) return;
        buildGrids(net);
        m_attach.clear();
        std::vector<std::vector<Seed>> seeds;
        for (const Island& island : islands) {
            seeds.push_back(seedsOfIsland(net, island, false));
        }
        for (std::size_t i = 0; i < islands.size(); ++i) {
            if (!islands[i].hasPad || islands[i].hasZone) {
                continue;
            }
            if (seeds[i].empty()) {
                reason = unreachable(net, islands[i]);
                continue;
            }
            std::vector<Seed> targets;
            for (std::size_t j = 0; j < islands.size(); ++j) {
                if (j != i) {
                    targets.insert(targets.end(), seeds[j].begin(), seeds[j].end());
                }
            }
            if (connect(net, seeds[i], targets, false).empty()) {
                reason = "no free path from " + islands[i].points.front().name + " to the poured copper";
            }
        }
    }

    // Pours the zones and joins the pads of their nets to them. Where a pad
    // or a piece of the pour is walled in by signal tracks, the way is forced
    // through them and those signals are routed again around it.
    void routeZoneNets(std::map<int, std::string>& failed, Result& result) {
        if (m_zoneNets.empty()) {
            return;
        }
        // Stopped: the pours are poured again around what is routed, and nothing more is joined to them.
        if (result.stopped) {
            pour(false);
            return;
        }
        // Signal nets with open connections.
        const auto openSignals = [&] {
            std::set<int> open;
            for (const core::Airwire& wire : core::findAirwires(m_board)) {
                if (!m_zoneNets.count(wire.net)) open.insert(wire.net);
            }
            return static_cast<int>(open.size());
        };
        for (int pass = 0; pass < 4; ++pass) {
            bool added = false;
            bool rerouted = false;
            int asked = 0;
            for (int net : m_zoneNets) {
                // The window may stop it here too: joining the pours takes a while on a large board.
                if (!progressSays(asked++, static_cast<int>(m_zoneNets.size()))) {
                    result.stopped = true;
                    pour(false);
                    return;
                }
                // Pour with the loose pieces kept: they are what the pads join to.
                pour(true);
                const std::size_t tracks = m_board.tracks.size();
                const std::size_t vias = m_board.vias.size();
                std::string reason;
                joinPadsToPour(net, reason);
                bool complete = routeNet(net, false, reason, true);
                if (!complete && result.ripups < m_budget) {
                    // Forced through signals, which are routed again at once. Should that leave more signals
                    // open than before, the board goes back as it was: a pad of a pour left unjoined is one
                    // open connection, a handful of signals cut off for it are more.
                    const std::vector<core::Track> savedTracks = m_board.tracks;
                    const std::vector<core::Via> savedVias = m_board.vias;
                    const std::vector<char> savedMadeTracks = m_madeTrack, savedMadeVias = m_madeVia;
                    const std::map<int, std::string> savedFailed = failed;
                    const int openBefore = openSignals();
                    const std::size_t firstTrack = m_board.tracks.size();
                    const std::size_t firstVia = m_board.vias.size();
                    std::string softReason;
                    complete = routeNet(net, true, softReason, true);
                    std::deque<int> pushed;
                    for (int victim : victimsOf(net, firstTrack, firstVia)) {
                        removeMade(victim);
                        ++result.ripups;
                        pushed.push_back(victim);
                    }
                    const std::size_t pushedCount = pushed.size();
                    unpour();
                    const int budget = m_budget;
                    m_budget = std::min(m_budget, result.ripups + 25 * static_cast<int>(pushed.size()) + 25);
                    routeQueue(pushed, failed, result);
                    m_budget = budget;
                    const int openAfter = openSignals();
                    if (openAfter > openBefore) {
                        m_board.tracks = savedTracks;
                        m_board.vias = savedVias;
                        m_madeTrack = savedMadeTracks;
                        m_madeVia = savedMadeVias;
                        failed = savedFailed;
                        complete = false;
                    } else {
                        rerouted = rerouted || pushedCount > 0;
                        if (!complete) reason = softReason;
                    }
                }
                if (complete) {
                    failed.erase(net);
                } else {
                    failed[net] = reason;
                }
                added = added || tracks != m_board.tracks.size() || vias != m_board.vias.size();
            }
            unpour();
            pour(false);
            if (!added && !rerouted) {
                break;
            }
        }
    }

    // ---- tidying up -----------------------------------------------------------

    // Length of the copper this run made for the net, a via counted as its cost.
    double costOf(int net) const {
        double cost = 0;
        for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
            if (m_madeTrack[t] && m_board.tracks[t].net == net) {
                cost += std::hypot(static_cast<double>(m_board.tracks[t].a.x - m_board.tracks[t].b.x),
                                   static_cast<double>(m_board.tracks[t].a.y - m_board.tracks[t].b.y)) / 1e6;
            }
        }
        for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
            if (m_madeVia[v] && m_board.vias[v].net == net) {
                cost += m_options.viaCostMm;
            }
        }
        return cost;
    }

    // Routes every finished net once more with all the others in place. Nets
    // routed early went around nets that have since moved; now they take the
    // shorter way. A net keeps its old copper unless the new one is better.
    // ---- smoothing ------------------------------------------------------------

    // True when a straight piece of track keeps every rule stubClear checks and stays out of poured copper.
    bool pieceClear(int net, int layer, Vec2 a, Vec2 b, core::Coord width) const {
        if (!stubClear(net, layer, a, b, false, width)) return false;
        if (!m_areaWidths.empty()) {
            // A track moved to a shorter way does not run into an area that asks for another width.
            const auto rounded = [](Vec2 p) { return Point{static_cast<core::Coord>(std::llround(p.x)), static_cast<core::Coord>(std::llround(p.y))}; };
            for (const core::Track& piece : core::trackPieces(m_board, net, layer, rounded(a), rounded(b), width)) {
                if (piece.width != width) return false;
            }
        }
        const double half = static_cast<double>(width) / 2;
        // Not into the poured copper of another net as it lies now: a pour cut apart could leave its pads
        // without a way to each other. Where the old tracks were, the pour is poured again.
        if (m_copperLow.size() == m_copper.size()) {
            const Shape piece = Shape::capsule(a, b, half);
            const double lowX = std::min(a.x, b.x) - half, highX = std::max(a.x, b.x) + half, lowY = std::min(a.y, b.y) - half, highY = std::max(a.y, b.y) + half;
            const auto inPour = [&](std::size_t i) {
                const CopperItem& item = m_copper[i];
                if (item.net == net || !item.onLayer(layer)) return false;
                const double gap = static_cast<double>(gapTo(net, item, layer)) + kSlack;
                if (m_copperLow[i].x > highX + gap || m_copperHigh[i].x < lowX - gap || m_copperLow[i].y > highY + gap || m_copperHigh[i].y < lowY - gap) return false;
                return core::distance(piece, item.shape) < gap;
            };
            if (m_binned == m_copper.size() && m_binsAcross > 0) {
                const int x0 = binOf(lowX, m_originX, m_binsAcross), x1 = binOf(highX, m_originX, m_binsAcross);
                const int y0 = binOf(lowY, m_originY, m_binsDown), y1 = binOf(highY, m_originY, m_binsDown);
                for (int y = y0; y <= y1; ++y) {
                    for (int x = x0; x <= x1; ++x) {
                        for (int i : m_zoneBins[static_cast<std::size_t>(y) * m_binsAcross + x]) {
                            if (inPour(static_cast<std::size_t>(i))) return false;
                        }
                    }
                }
            } else {
                for (const std::size_t i : m_zoneItems) {
                    if (inPour(i)) return false;
                }
            }
        }
        return true;
    }

    // Straightens the tracks the run laid: a path on the grid goes in steps of 45 degrees from cell to
    // cell, and where it had to wind round something it keeps little jogs and stairs once that is
    // behind it. Each run of tracks of one width on one layer, with nothing else of the net at its
    // corners, is laid again from corner to corner the shortest way at 0, 45 and 90 degrees - straight,
    // or with one bend - wherever that keeps the rules. It is never longer than before.
public:
    // Straightens the given tracks of the board (straighten()): they are taken as the router's own.
    int straightenTracks(const std::vector<std::size_t>& tracks, int* viasMoved) {
        std::set<int> nets;
        for (std::size_t t : tracks) {
            if (t < m_madeTrack.size()) {
                m_madeTrack[t] = 1;
                nets.insert(m_board.tracks[t].net);
            }
        }
        const std::size_t before = m_board.tracks.size();
        for (int net : nets) {
            islandsOf(net);
            smoothNet(net);
            const int slid = slideVias(net);
            if (viasMoved) *viasMoved += slid;
        }
        return static_cast<int>(before) - static_cast<int>(m_board.tracks.size());
    }

private:
    // True when a track changed.
    bool smooth(const std::vector<int>& nets, const std::map<int, std::string>& failed) {
        bool changed = false;
        for (int net : nets) {
            if (failed.count(net)) continue;
            bool any = false;
            for (std::size_t t = 0; t < m_board.tracks.size() && !any; ++t) any = m_madeTrack[t] && m_board.tracks[t].net == net;
            if (!any) continue;
            islandsOf(net);   // the copper as it is now, for the checks
            changed = smoothNet(net) || changed;
            changed = slideVias(net) > 0 || changed;
        }
        return changed;
    }

    // Moves the vias of a net that only join two of its tracks to where the way through them is shorter: the
    // tracks on both sides are laid anew at 0, 45 and 90 degrees from their next corners to the new place. A
    // via that is locked, on a pad, on poured copper of its net or with a branch on it stays, and so do those
    // of differential pairs and length groups. Returns how many were moved.
    int slideVias(int net) {
        if (!m_heldNets) {
            m_heldNets.emplace();
            for (const core::Zone& zone : m_board.zones) m_heldNets->insert(zone.net);
            for (const Board::LengthGroup& group : m_board.lengthGroups) {
                for (int held : core::lengthGroupNets(m_board, group)) m_heldNets->insert(held);
            }
            for (const core::DiffPair& pair : core::findDiffPairs(m_board)) m_heldNets->insert(pair.positive), m_heldNets->insert(pair.negative);
        }
        if (m_heldNets->count(net)) return 0;
        std::set<std::size_t> movedVias;
        for (int round = 0; round < 8; ++round) {
            bool any = false;
            for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
                if (m_board.vias[v].net != net || !slideVia(v)) continue;
                any = true;
                movedVias.insert(v);
                islandsOf(net);
            }
            if (!any) break;
            if (smoothNet(net)) islandsOf(net);   // the runs meet the via elsewhere now: what they left is tidied
        }
        return static_cast<int>(movedVias.size());
    }

    static double lengthOf(const std::vector<Point>& points) {
        double sum = 0;
        for (std::size_t k = 1; k < points.size(); ++k) sum += std::hypot(static_cast<double>(points[k].x - points[k - 1].x), static_cast<double>(points[k].y - points[k - 1].y));
        return sum;
    }

    // The ways from a to b at 0, 45 and 90 degrees: straight, or with one bend, each way round.
    static std::vector<std::vector<Point>> waysBetween(Point a, Point b) {
        const Coord dx = b.x - a.x, dy = b.y - a.y, slant = std::min(std::abs(dx), std::abs(dy));
        if (a == b) return {{a}};
        if (dx == 0 || dy == 0 || std::abs(dx) == std::abs(dy)) return {{a, b}};
        const Point diagonal{dx < 0 ? -slant : slant, dy < 0 ? -slant : slant};
        return {{a, {a.x + diagonal.x, a.y + diagonal.y}, b}, {a, {b.x - diagonal.x, b.y - diagonal.y}, b}};
    }

    bool viaRoomAt(std::size_t index, Point at) const {
        const core::Via& via = m_board.vias[index];
        if (!m_areaVias.empty() && m_board.viaSizeAt(via.net, at) != m_board.viaSizeAt(via.net, via.position)) return false;   // another size is asked there
        const core::Coord diameter = via.diameter > 0 ? via.diameter : m_board.viaDiameterOf(via.net);
        const core::Coord drill = via.drill > 0 ? via.drill : m_board.viaDrillOf(via.net);
        for (int layer = 0; layer < m_layers; ++layer) {
            if (core::viaOnLayer(m_board, via, layer) && !pieceClear(via.net, layer, core::toVec(at), core::toVec(at), diameter)) return false;
        }
        const Shape ring = Shape::circle(core::toVec(at), static_cast<double>(diameter) / 2);
        for (const core::Keepout& keepout : m_board.keepouts) {
            if (!keepout.keepsVias() || keepout.outline.size() < 3 || (keepout.layer >= 0 && !core::viaOnLayer(m_board, via, keepout.layer))) continue;
            if (core::insidePolygon(core::toVec(at), keepout.outline)) return false;
            for (std::size_t i = 0; i < keepout.outline.size(); ++i) {
                if (core::distance(ring, Shape::capsule(core::toVec(keepout.outline[i]), core::toVec(keepout.outline[(i + 1) % keepout.outline.size()]), 0)) < kSlack) return false;
            }
        }
        // The wall between holes, to those of its own net too; not into a pad of its own net either.
        const Shape hole = Shape::circle(core::toVec(at), static_cast<double>(drill) / 2);
        const double wall = static_cast<double>(m_board.rules.holeToHole) + kSlack;
        for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
            const core::Via& other = m_board.vias[v];
            const double half = static_cast<double>(other.drill > 0 ? other.drill : m_board.viaDrillOf(other.net)) / 2;
            if (v != index && core::distance(hole, Shape::circle(core::toVec(other.position), half)) < wall) return false;
        }
        for (const core::Footprint& footprint : m_board.footprints) {
            for (const core::Pad& pad : footprint.pads) {
                if (pad.drill > 0) {
                    const core::PadHole bored = core::padHole(footprint, pad);
                    if (core::distance(hole, Shape::capsule(core::toVec(bored.a), core::toVec(bored.b), static_cast<double>(bored.width) / 2)) < wall) return false;
                }
                if (pad.net == via.net && core::distance(ring, core::padShape(footprint, pad)) <= 0) return false;
            }
        }
        return true;
    }

    // One via: from the next corners on both sides (up to four along each run), the shortest way through a new place.
    bool slideVia(std::size_t index) {
        const core::Via via = m_board.vias[index];
        if (via.locked) return false;
        for (const CopperItem& item : m_copper) {
            if (item.net == via.net && item.kind == CopperItem::Kind::Pad && core::distance(Shape::circle(core::toVec(via.position), 0), item.shape) <= 1.0) return false;
        }
        const auto meeting = [&](int layer, Point p) {
            std::vector<std::size_t> found;
            for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
                const core::Track& track = m_board.tracks[t];
                if (track.net == via.net && (layer < 0 || track.layer == layer) && core::trackDistance(core::toVec(p), track) <= 1.0) found.push_back(t);
            }
            return found;
        };
        const auto movable = [&](std::size_t t) {
            const core::Track& track = m_board.tracks[t];
            return m_madeTrack[t] && track.bow == 0 && !track.locked && !track.teardrop;
        };
        const auto endsAt = [&](std::size_t t, Point p) { return m_board.tracks[t].a == p || m_board.tracks[t].b == p; };
        const std::vector<std::size_t> here = meeting(-1, via.position);
        if (here.size() != 2 || m_board.tracks[here[0]].layer == m_board.tracks[here[1]].layer) return false;
        // The run on each side, corner by corner away from the via.
        struct Side {
            int layer = 0;
            core::Coord width = 0;
            std::vector<std::size_t> run;
            std::vector<Point> corners;
        };
        Side sides[2];
        for (int s = 0; s < 2; ++s) {
            std::size_t track = here[static_cast<std::size_t>(s)];
            if (!movable(track) || !endsAt(track, via.position)) return false;
            Side& side = sides[s];
            side.layer = m_board.tracks[track].layer;
            side.width = m_board.tracks[track].width;
            Point from = via.position;
            while (side.run.size() < 4) {
                const core::Track& piece = m_board.tracks[track];
                const Point far = piece.a == from ? piece.b : piece.a;
                side.run.push_back(track);
                side.corners.push_back(far);
                const std::vector<std::size_t> next = meeting(side.layer, far);
                if (next.size() != 2) break;
                const std::size_t on = next[0] == track ? next[1] : next[0];
                const bool plain = movable(on) && endsAt(on, far) && m_board.tracks[on].width == side.width &&
                                   std::none_of(m_board.vias.begin(), m_board.vias.end(), [&](const core::Via& other) {
                                       return other.net == via.net && std::hypot(static_cast<double>(other.position.x - far.x), static_cast<double>(other.position.y - far.y)) <= 1.0;
                                   }) &&
                                   std::none_of(m_copper.begin(), m_copper.end(), [&](const CopperItem& item) {
                                       return item.net == via.net && item.kind == CopperItem::Kind::Pad && item.onLayer(side.layer) &&
                                              core::distance(Shape::circle(core::toVec(far), 0), item.shape) <= 1.0;
                                   });
                if (!plain || std::find(side.run.begin(), side.run.end(), on) != side.run.end()) break;
                from = far;
                track = on;
            }
        }
        const auto wayClear = [&](const Side& side, const std::vector<Point>& way) {
            for (std::size_t k = 1; k < way.size(); ++k) {
                if (!(way[k] == way[k - 1]) && !pieceClear(via.net, side.layer, core::toVec(way[k - 1]), core::toVec(way[k]), side.width)) return false;
            }
            return true;
        };
        const auto reachOf = [&](const Side& side, std::size_t count) {
            std::vector<Point> old{via.position};
            old.insert(old.end(), side.corners.begin(), side.corners.begin() + static_cast<std::ptrdiff_t>(count));
            return lengthOf(old);
        };
        // From the farthest corners inwards; the first pair of corners that gives a shorter way is taken.
        for (std::size_t sum = sides[0].corners.size() + sides[1].corners.size(); sum >= 2; --sum) {
            for (std::size_t i = std::min(sides[0].corners.size(), sum - 1); i >= 1 && sum - i <= sides[1].corners.size(); --i) {
                const std::size_t j = sum - i;
                const Point a = sides[0].corners[i - 1], b = sides[1].corners[j - 1];
                const double was = reachOf(sides[0], i) + reachOf(sides[1], j);
                // Places for the via: along the shortest ways between the corners, and (from the farthest corners)
                // on a coarse lattice around them, for where the shortest way is taken. The shortest first, of
                // equal ones the nearest to where the via was.
                struct Place {
                    double length, away;
                    Point at;
                };
                std::vector<Place> places;
                const auto offer = [&](Point at) {
                    const double now = lengthOf(waysBetween(a, at).front()) + lengthOf(waysBetween(at, b).front());
                    if (now > was - 50'000 || at == a || at == b) return;   // for less than 0.05 mm no via is moved
                    places.push_back({std::round(now / 1000), std::hypot(static_cast<double>(at.x - via.position.x), static_cast<double>(at.y - via.position.y)), at});
                };
                for (const std::vector<Point>& way : waysBetween(a, b)) {
                    for (std::size_t k = 1; k < way.size(); ++k) {
                        const Coord dx = way[k].x - way[k - 1].x, dy = way[k].y - way[k - 1].y;
                        for (int step = 0; step <= 16; ++step) {
                            // Whole steps of the longer side, so that a slanted piece stays at 45 degrees.
                            const Coord far = std::max(std::abs(dx), std::abs(dy)) * step / 16;
                            offer({way[k - 1].x + (dx > 0 ? far : dx < 0 ? -far : 0), way[k - 1].y + (dy > 0 ? far : dy < 0 ? -far : 0)});
                        }
                    }
                }
                if (i == sides[0].corners.size() && j == sides[1].corners.size()) {
                    const Coord lowX = std::min({a.x, b.x, via.position.x}), highX = std::max({a.x, b.x, via.position.x});
                    const Coord lowY = std::min({a.y, b.y, via.position.y}), highY = std::max({a.y, b.y, via.position.y});
                    const Coord step = std::max<Coord>(core::fromMm(0.1), std::max(highX - lowX, highY - lowY) / 16 / 50'000 * 50'000);
                    for (Coord y = lowY; y <= highY; y += step) {
                        for (Coord x = lowX; x <= highX; x += step) offer({x, y});
                    }
                }
                std::sort(places.begin(), places.end(), [](const Place& x, const Place& y) { return x.length != y.length ? x.length < y.length : x.away < y.away; });
                // On a full board most places have no room, and there are thousands of vias: of many places every
                // few along the list are tried.
                const std::size_t stride = std::max<std::size_t>(1, places.size() / 80);
                for (std::size_t p = 0; p < places.size(); p += stride) {
                    const Place& place = places[p];
                    const Point at = place.at;
                    std::vector<Point> first, second;
                    for (const std::vector<Point>& way : waysBetween(a, at)) {
                        if (first.empty() && wayClear(sides[0], way)) first = way;
                    }
                    if (first.empty()) continue;
                    for (const std::vector<Point>& way : waysBetween(b, at)) {
                        if (second.empty() && wayClear(sides[1], way)) second = way;
                    }
                    if (second.empty() || !viaRoomAt(index, at)) continue;
                    {
                        // Laid: the old pieces go, the new ones come at the end; group and number stay with the first.
                        m_board.vias[index].position = at;
                        std::vector<std::size_t> drop;
                        std::vector<core::Track> laid;
                        for (int s = 0; s < 2; ++s) {
                            const std::vector<Point>& points = s == 0 ? first : second;
                            const std::size_t count = s == 0 ? i : j;
                            drop.insert(drop.end(), sides[s].run.begin(), sides[s].run.begin() + static_cast<std::ptrdiff_t>(count));
                            core::Track piece = m_board.tracks[sides[s].run[count - 1]];
                            for (std::size_t k = 1; k < points.size(); ++k) {
                                if (points[k] == points[k - 1]) continue;
                                piece.a = points[k - 1];
                                piece.b = points[k];
                                laid.push_back(piece);
                                piece.id = 0;
                            }
                        }
                        std::sort(drop.begin(), drop.end());
                        for (std::size_t k = drop.size(); k-- > 0;) {
                            m_board.tracks.erase(m_board.tracks.begin() + static_cast<std::ptrdiff_t>(drop[k]));
                            m_madeTrack.erase(m_madeTrack.begin() + static_cast<std::ptrdiff_t>(drop[k]));
                        }
                        for (const core::Track& piece : laid) {
                            m_board.tracks.push_back(piece);
                            m_madeTrack.push_back(1);
                        }
                        return true;
                    }
                }
            }
        }
        return false;
    }

    bool smoothNet(int net) {
        // Points where something else of the net is: pads, vias, tracks of other widths or not made here.
        std::map<std::pair<int, std::pair<Coord, Coord>>, int> ends;   // (layer, point) -> made track ends there
        std::set<std::pair<int, std::pair<Coord, Coord>>> fixed;
        const auto key = [](int layer, Point p) { return std::make_pair(layer, std::make_pair(p.x, p.y)); };
        std::vector<std::size_t> mine;
        for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
            const core::Track& track = m_board.tracks[t];
            if (track.net != net) continue;
            if (m_madeTrack[t] && track.bow == 0) {   // an arc stays as it is, its ends too
                mine.push_back(t);
                ++ends[key(track.layer, track.a)];
                ++ends[key(track.layer, track.b)];
            } else {
                fixed.insert(key(track.layer, track.a));
                fixed.insert(key(track.layer, track.b));
            }
        }
        for (const core::Via& via : m_board.vias) {
            if (via.net != net) continue;
            for (int layer = 0; layer < m_layers; ++layer) fixed.insert(key(layer, via.position));
        }
        const auto atPad = [&](int layer, Point p) {
            for (const CopperItem& item : m_copper) {
                if (item.net == net && item.kind == CopperItem::Kind::Pad && item.onLayer(layer) &&
                    core::distance(Shape::circle(core::toVec(p), 0), item.shape) <= 1.0) {
                    return true;
                }
            }
            return false;
        };
        // A corner a run may pass through: two tracks of the run and nothing else.
        const auto through = [&](int layer, Point p) {
            const auto found = ends.find(key(layer, p));
            return found != ends.end() && found->second == 2 && !fixed.count(key(layer, p)) && !atPad(layer, p);
        };
        std::vector<char> used(m_board.tracks.size(), 0);
        std::vector<std::size_t> drop;
        std::vector<core::Track> laid;
        for (std::size_t start : mine) {
            if (used[start]) continue;
            const core::Track first = m_board.tracks[start];
            // Grow the run both ways from this track while the corners are plain.
            std::deque<Point> points{first.a, first.b};
            std::vector<std::size_t> run{start};
            used[start] = 1;
            for (int side = 0; side < 2; ++side) {
                while (true) {
                    const Point end = side == 0 ? points.back() : points.front();
                    if (!through(first.layer, end)) break;
                    std::size_t next = SIZE_MAX;
                    for (std::size_t t : mine) {
                        const core::Track& track = m_board.tracks[t];
                        if (!used[t] && track.layer == first.layer && track.width == first.width && (track.a == end || track.b == end)) {
                            next = t;
                            break;
                        }
                    }
                    if (next == SIZE_MAX) break;
                    used[next] = 1;
                    run.push_back(next);
                    const core::Track& track = m_board.tracks[next];
                    const Point other = track.a == end ? track.b : track.a;
                    if (side == 0) points.push_back(other);
                    else points.push_front(other);
                }
            }
            if (points.size() < 3) continue;
            std::vector<Point> path(points.begin(), points.end());
            // What else of the net touches the run between its ends - a track branching off the middle of a
            // piece, a via on it - stays where it is: the run is split there. A pad of the net under the
            // middle of the run leaves the run as it is.
            const auto onRun = [&](Point p, std::size_t k) {
                return core::pointSegmentDistance(core::toVec(p), core::toVec(path[k]), core::toVec(path[k + 1])) <= 1.0;
            };
            std::vector<Point> others;
            for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
                const core::Track& track = m_board.tracks[t];
                if (track.net != net || track.layer != first.layer || std::find(run.begin(), run.end(), t) != run.end()) continue;
                others.push_back(track.a);
                others.push_back(track.b);
            }
            for (const core::Via& via : m_board.vias) {
                if (via.net == net) others.push_back(via.position);
            }
            bool padUnder = false;
            for (const CopperItem& item : m_copper) {
                if (padUnder || item.net != net || item.kind != CopperItem::Kind::Pad || !item.onLayer(first.layer)) continue;
                const bool atEnd = core::distance(Shape::circle(core::toVec(path.front()), 0), item.shape) <= 1.0 ||
                                   core::distance(Shape::circle(core::toVec(path.back()), 0), item.shape) <= 1.0;
                if (atEnd) continue;
                for (std::size_t k = 0; k + 1 < path.size() && !padUnder; ++k) {
                    padUnder = core::distance(Shape::capsule(core::toVec(path[k]), core::toVec(path[k + 1]), 0), item.shape) <= 1.0;
                }
            }
            if (padUnder) continue;
            std::vector<char> anchor(path.size(), 0);
            anchor.front() = anchor.back() = 1;
            {
                std::vector<Point> split{path.front()};
                std::vector<char> fixedHere{1};
                for (std::size_t k = 0; k + 1 < path.size(); ++k) {
                    std::vector<Point> inside;
                    for (Point p : others) {
                        if (p != path[k] && p != path[k + 1] && onRun(p, k)) inside.push_back(p);
                    }
                    std::sort(inside.begin(), inside.end(), [&](Point u, Point v) {
                        return std::hypot(static_cast<double>(u.x - path[k].x), static_cast<double>(u.y - path[k].y)) <
                               std::hypot(static_cast<double>(v.x - path[k].x), static_cast<double>(v.y - path[k].y));
                    });
                    inside.erase(std::unique(inside.begin(), inside.end()), inside.end());
                    for (Point p : inside) {
                        split.push_back(p);
                        fixedHere.push_back(1);
                    }
                    split.push_back(path[k + 1]);
                    const bool touched = std::find(others.begin(), others.end(), path[k + 1]) != others.end();
                    fixedHere.push_back(k + 2 == path.size() || touched ? 1 : 0);
                }
                path = std::move(split);
                anchor = std::move(fixedHere);
            }
            // Greedy: from each corner, the farthest corner reachable straight or with one bend.
            std::vector<Point> better{path.front()};
            const auto octilinear = [](Point a, Point b) {
                const Coord dx = std::abs(b.x - a.x), dy = std::abs(b.y - a.y);
                return dx == 0 || dy == 0 || dx == dy;
            };
            const auto clear = [&](Point a, Point b) { return pieceClear(net, first.layer, core::toVec(a), core::toVec(b), first.width); };
            std::size_t i = 0;
            while (i + 1 < path.size()) {
                std::size_t reached = i + 1;
                std::vector<Point> via;   // the corner between, when the way has a bend
                std::size_t farthest = i + 1;
                while (farthest + 1 < path.size() && !anchor[farthest]) ++farthest;   // not past a point that stays
                for (std::size_t j = farthest; j > i + 1; --j) {
                    const Point a = path[i], b = path[j];
                    if (octilinear(a, b)) {
                        if (clear(a, b)) {
                            reached = j;
                            via.clear();
                            break;
                        }
                        continue;
                    }
                    const Coord dx = b.x - a.x, dy = b.y - a.y, slant = std::min(std::abs(dx), std::abs(dy));
                    const Point diagonal{dx < 0 ? -slant : slant, dy < 0 ? -slant : slant};
                    bool done = false;
                    for (const Point elbow : {Point{a.x + diagonal.x, a.y + diagonal.y}, Point{b.x - diagonal.x, b.y - diagonal.y}}) {
                        if (clear(a, elbow) && clear(elbow, b)) {
                            reached = j;
                            via = {elbow};
                            done = true;
                            break;
                        }
                    }
                    if (done) break;
                }
                better.insert(better.end(), via.begin(), via.end());
                better.push_back(path[reached]);
                i = reached;
            }
            // Fewer pieces in a straight line: drop corners that do not turn.
            std::vector<Point> corners{better.front()};
            for (std::size_t k = 1; k + 1 < better.size(); ++k) {
                const Point a = corners.back(), b = better[k], c = better[k + 1];
                const long double cross = static_cast<long double>(b.x - a.x) * (c.y - b.y) - static_cast<long double>(b.y - a.y) * (c.x - b.x);
                const long double dot = static_cast<long double>(b.x - a.x) * (c.x - b.x) + static_cast<long double>(b.y - a.y) * (c.y - b.y);
                if (cross == 0 && dot > 0) continue;
                if (b != a) corners.push_back(b);
            }
            corners.push_back(better.back());
            const auto length = [](const std::vector<Point>& points) {
                double sum = 0;
                for (std::size_t k = 1; k < points.size(); ++k) sum += std::hypot(static_cast<double>(points[k].x - points[k - 1].x), static_cast<double>(points[k].y - points[k - 1].y));
                return sum;
            };
            if (corners.size() >= path.size() && length(corners) >= length(path) - 1) continue;   // nothing gained
            drop.insert(drop.end(), run.begin(), run.end());
            for (std::size_t k = 1; k < corners.size(); ++k) {
                if (corners[k] == corners[k - 1]) continue;
                core::Track piece{net, first.layer, corners[k - 1], corners[k], first.width};
                piece.group = first.group;
                if (k == 1) piece.id = first.id;
                laid.push_back(piece);
            }
        }
        if (drop.empty()) return false;
        std::sort(drop.begin(), drop.end());
        for (std::size_t k = drop.size(); k-- > 0;) {
            m_board.tracks.erase(m_board.tracks.begin() + static_cast<std::ptrdiff_t>(drop[k]));
            m_madeTrack.erase(m_madeTrack.begin() + static_cast<std::ptrdiff_t>(drop[k]));
        }
        for (const core::Track& track : laid) {
            m_board.tracks.push_back(track);
            m_madeTrack.push_back(1);
        }
        return true;
    }

    void optimize(const std::vector<int>& nets, const std::map<int, std::string>& failed) {
        std::fill(m_history.begin(), m_history.end(), 0.0f);
        for (int pass = 0; pass < m_options.optimizePasses; ++pass) {
            bool improved = false;
            for (int net : nets) {
                if (failed.count(net)) {
                    continue;
                }
                std::vector<core::Track> tracks;
                std::vector<core::Via> vias;
                for (std::size_t t = 0; t < m_board.tracks.size(); ++t) {
                    if (m_madeTrack[t] && m_board.tracks[t].net == net) {
                        tracks.push_back(m_board.tracks[t]);
                    }
                }
                for (std::size_t v = 0; v < m_board.vias.size(); ++v) {
                    if (m_madeVia[v] && m_board.vias[v].net == net) {
                        vias.push_back(m_board.vias[v]);
                    }
                }
                if (tracks.empty() && vias.empty()) {
                    continue;
                }
                const double before = costOf(net);
                removeMade(net);
                std::string reason;
                // The slower search that finds the fewest turns: here a net is laid again only when it gets better.
                m_everyDirection = true;
                const bool routed = routeNet(net, false, reason);
                m_everyDirection = false;
                if (routed && costOf(net) < before - 0.05) {
                    improved = true;
                    continue;
                }
                removeMade(net);
                for (const core::Track& track : tracks) {
                    m_board.tracks.push_back(track);
                    m_madeTrack.push_back(1);
                }
                for (const core::Via& via : vias) {
                    m_board.vias.push_back(via);
                    m_madeVia.push_back(1);
                }
            }
            if (!improved) {
                break;
            }
        }
    }

    std::string widthText(int net) const {
        char buffer[32];
        std::snprintf(buffer, sizeof buffer, "%.3f mm", core::toMm(m_board.trackWidthOf(net)));
        return buffer;
    }

    // Half the perimeter of the box around the pads of each net with open connections.
    std::map<int, double> netSpans() const {
        std::map<int, double> spans;
        std::map<int, std::array<double, 4>> boxes;
        for (const core::Airwire& wire : core::findAirwires(m_board)) {
            auto [it, isNew] = boxes.try_emplace(wire.net, std::array<double, 4>{1e300, 1e300, -1e300, -1e300});
            for (Point p : {wire.from, wire.to}) {
                it->second[0] = std::min(it->second[0], static_cast<double>(p.x));
                it->second[1] = std::min(it->second[1], static_cast<double>(p.y));
                it->second[2] = std::max(it->second[2], static_cast<double>(p.x));
                it->second[3] = std::max(it->second[3], static_cast<double>(p.y));
            }
        }
        for (const auto& [net, box] : boxes) {
            spans[net] = (box[2] - box[0]) + (box[3] - box[1]);
        }
        return spans;
    }

    Board& m_board;
    Options m_options;
    Coord m_grid = 0;
    Coord m_originX = 0, m_originY = 0;
    int m_width = 0, m_height = 0, m_layers = 0, m_cells = 0;

    std::vector<char> m_madeTrack;  // parallel to board.tracks: 1 = added by this run
    std::vector<char> m_madeVia;    // parallel to board.vias
    std::vector<std::uint8_t> m_inside;
    std::vector<std::uint8_t> m_track;  // per layer and cell: may a track centre be here
    std::vector<std::uint8_t> m_via;    // per cell: may a via centre be here
    std::vector<std::uint8_t> m_viaOn;  // the same per layer and cell, for blind and buried vias (only with m_spans)
    std::vector<std::pair<int, int>> m_spans;   // the blind and buried vias of the rules, first and last layer
    static constexpr std::int8_t kByVia = -2;   // m_direction of a node reached through a via
    std::vector<CopperItem> m_copper;   // the copper of the board when the current net started
    std::vector<std::size_t> m_zoneItems;   // the pieces of poured copper among m_copper
    std::optional<std::set<int>> m_heldNets;   // nets whose vias slideVias() leaves: pairs, length groups, pours
    std::vector<Vec2> m_copperLow, m_copperHigh;  // the boxes around those pieces
    // Those pieces by the square of the board they reach into (with the largest clearance around them).
    static constexpr double kBin = 2'000'000;  // 2 mm
    std::vector<std::vector<int>> m_bins;
    std::vector<std::vector<int>> m_zoneBins;   // the same for the pieces of poured copper
    int m_binsAcross = 0, m_binsDown = 0;
    std::size_t m_binned = 0;  // how many pieces were sorted; not all of m_copper when it has changed since
    static int binOf(double at, core::Coord origin, int count) {
        return std::clamp(static_cast<int>(std::floor((at - static_cast<double>(origin)) / kBin)), 0, count - 1);
    }
    std::vector<Shape> m_holes;         // holes without copper; they do not change while routing
    std::vector<Attach> m_attach;
    int m_budget = 0;                // how many more times a net may be taken out
    bool m_boundDetours = false;     // a free search gives up past a detour (search)
    // The part of the grid a net is routed in, in cells (inclusive). Outside it every cell is blocked, so
    // filling the grids and searching cost only what the net needs. The whole board when x1 < 0.
    int m_winX0 = 0, m_winY0 = 0, m_winX1 = -1, m_winY1 = -1;
    bool windowed() const { return m_winX1 >= 0; }
    bool m_windowFailed = false;     // the last routeNetIn failed in its window
    std::vector<core::LayerUse> m_layerUse;  // per layer: what the rules say it is for
    std::vector<float> m_layerCost;  // per layer: how much dearer a track is there for the current net
    std::vector<int> m_reserve;      // per node: the net whose pad's way out this is (reserveWaysOut), 0 none, -1 two
    int m_net = 0;                   // the net being routed
    float m_softPenalty = kSoftPenalty;  // what a step over another net's copper costs (negotiate raises it)
    std::vector<std::uint8_t> m_pour;                 // per node: another net's pour covers this cell (empty when none does in part)
    std::vector<std::vector<int>> m_zoneCells;        // the cells each pour with an outline of its own covers
    mutable std::map<std::pair<int, int>, core::Coord> m_widthOn;  // by net and layer
    mutable std::map<std::pair<int, int>, core::Coord> m_pairGap;  // the clearance of two nets, with rules between pairs of nets
    std::vector<core::Coord> m_areaWidths;                          // the track widths areas ask for (findAreaCells)
    std::vector<std::pair<core::Coord, core::Coord>> m_areaVias;    // and their vias: diameter, drill
    std::vector<std::uint8_t> m_widthClass, m_viaClass;             // which of them a cell has
    const std::uint8_t* m_only = nullptr;                           // marks go only to cells of this class
    std::uint8_t m_onlyClass = 0;
    bool m_areaClearances = false;                                  // an area has a clearance of its own
    const CellBox* m_onlyBox = nullptr;                             // where the cells of that class are
    std::vector<CellBox> m_widthBoxes, m_viaBoxes;                  // by layer and class; by class
    mutable std::vector<core::Coord> m_netClearance;  // of every net, by its class; the rules do not change while routing
    std::vector<std::map<double, std::vector<int>>> m_padCells;  // for each pad and reach, the cells it blocks
    struct KeyHash {
        std::size_t operator()(const std::array<double, 6>& key) const noexcept {
            std::size_t h = 1469598103934665603ull;
            for (double v : key) { h ^= std::hash<double>{}(v); h *= 1099511628211ull; }
            return h;
        }
    };
    std::unordered_map<std::array<double, 6>, std::vector<int>, KeyHash> m_laidCells;   // markLaid: cells of a capsule and a reach
    struct BaseGrids {
        std::vector<std::uint8_t> track, via, viaOn;
    };
    std::map<std::vector<double>, BaseGrids> m_baseGrids;  // by half track on each layer and half via
    std::vector<std::uint8_t> m_zoneWhole;            // the pour covers the whole board
    std::set<int> m_zoneNets;        // nets with poured copper
    std::vector<float> m_history;    // per node: extra cost of cells nets have fought over

    // By state: a node, or a node and the direction it was reached in (search).
    std::vector<float> m_cost;
    std::vector<int> m_parent;
    std::vector<std::int8_t> m_direction;
    std::vector<float> m_cheapest;    // per node: the cheapest way to it so far, in whatever direction
    std::vector<std::uint32_t> m_nodeStamp;   // per node: the search that last touched it
    static constexpr std::size_t kMostTurnNodes = 12'000'000;   // about 1.4 GB with a state for each direction
    std::vector<float> m_targetCost;  // per node: cost of ending here, -1 = not a target
    std::vector<std::uint8_t> m_finished;
    std::vector<std::uint32_t> m_stamp;   // per state: the search that last touched it
    std::uint32_t m_generation = 0;
    bool m_everyDirection = false;        // this search keeps a cell once for each direction (Options::directions)
};

}  // namespace

int straighten(Board& board, const std::vector<std::size_t>& tracks, int* viasMoved) {
    if (viasMoved) *viasMoved = 0;
    Router router(board, Options{}, true);
    return router.straightenTracks(tracks, viasMoved);
}

Result autoroute(Board& board, const Options& options) {
    int pairs = 0;
    std::vector<std::string> notes;
    // Ball grids first: their inner balls reach the other layers through vias of their own.
    int fanoutVias = 0;
    std::vector<std::string> fanoutNotes;
    std::vector<std::pair<std::string, FanoutResult>> fanouts;
    if (options.fanout && options.nets.empty()) {
        for (int f = 0; f < static_cast<int>(board.footprints.size()); ++f) {
            if (!isBallGrid(board, f)) continue;
            const FanoutResult done = fanoutForRouting(board, f);
            fanoutVias += done.vias;
            std::string note = board.footprints[static_cast<std::size_t>(f)].reference + ": " + std::to_string(done.vias) + " vias";
            for (const std::string& line : done.notes) note += "; " + line;
            fanoutNotes.push_back(note);
            fanouts.emplace_back(board.footprints[static_cast<std::size_t>(f)].reference, done);
        }
    }
    if (options.pairs) {
        const auto wanted = [&](int net) { return options.nets.empty() || std::find(options.nets.begin(), options.nets.end(), net) != options.nets.end(); };
        std::set<int> open;
        for (const core::Airwire& wire : core::findAirwires(board)) open.insert(wire.net);
        for (const core::DiffPair& pair : core::findDiffPairs(board)) {
            if (!wanted(pair.positive) || !wanted(pair.negative) || !open.count(pair.positive) || !open.count(pair.negative)) continue;
            // Only a pair with nothing laid yet: what is there was laid on purpose.
            if (std::any_of(board.tracks.begin(), board.tracks.end(), [&](const core::Track& t) { return t.net == pair.positive || t.net == pair.negative; })) continue;
            const PairRouteResult done = routeDiffPair(board, pair);
            if (done.done) {
                ++pairs;
            } else {
                notes.push_back(pair.name + ": " + done.reason);
            }
        }
    }
    Router router(board, options);
    Result result = router.run();
    // What found no way is looked for once more on a finer grid: between tracks laid as close as the rules allow, a
    // track fits that the cells of the first grid miss.
    double wide = 0, high = 0;
    if (board.outline.size() >= 3) {
        const auto [x0, x1] = std::minmax_element(board.outline.begin(), board.outline.end(), [](Point a, Point b) { return a.x < b.x; });
        const auto [y0, y1] = std::minmax_element(board.outline.begin(), board.outline.end(), [](Point a, Point b) { return a.y < b.y; });
        wide = static_cast<double>(x1->x - x0->x), high = static_cast<double>(y1->y - y0->y);
    }
    for (Coord grid = options.grid / 2; options.refine && wide > 0 && !result.stopped && result.failed > 0 && grid >= core::fromMm(0.02); grid /= 2) {
        const double cells = wide / static_cast<double>(grid) * high / static_cast<double>(grid) * board.copperLayers;
        if (cells > 30e6) break;
        Options finer = options;
        finer.grid = grid;
        finer.pairs = finer.fanout = false;
        finer.nets.clear();
        for (const NetResult& net : result.nets) {
            if (!net.routed) finer.nets.push_back(net.net);
        }
        if (finer.nets.size() > 25) break;   // the board is too full, not the grid too coarse
        Router again(board, finer);
        const Result more = again.run();
        for (NetResult& net : result.nets) {
            const auto found = std::find_if(more.nets.begin(), more.nets.end(), [&](const NetResult& other) { return other.net == net.net; });
            if (net.routed || found == more.nets.end()) continue;
            net.lengthMm += found->lengthMm;
            net.vias += found->vias;
            net.routed = found->routed;
            net.reason = found->reason;
        }
        result.routed = static_cast<int>(std::count_if(result.nets.begin(), result.nets.end(), [](const NetResult& net) { return net.routed; }));
        result.failed = static_cast<int>(result.nets.size()) - result.routed;
        result.ripups += more.ripups;
        result.seconds += more.seconds;
        result.stopped = more.stopped;
    }
    result.pairs = pairs;
    result.pairNotes = notes;
    result.fanoutVias = fanoutVias;
    result.fanoutNotes = fanoutNotes;
    result.fanouts = fanouts;
    return result;
}

}  // namespace ctrlboard::route
