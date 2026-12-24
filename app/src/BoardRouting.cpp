// The board view: several tracks drawn at once, and what helps while one is drawn - finishing it by itself, its
// width, the box beside the mouse that says how long it is.
#include <algorithm>
#include <cmath>
#include <map>

#include <QApplication>
#include <QFontMetrics>
#include <QPainter>

#include "Appearance.h"
#include "BoardView.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Length.h"
#include "ctrlboard/route/Follow.h"
#include "ctrlboard/route/Router.h"
#include "ctrlboard/route/Tune.h"
#include "ctrlboard/route/Walk.h"

using namespace ctrlboard::core;
namespace route = ctrlboard::route;

namespace {

double apart(Point a, Point b) { return std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y)); }

// How far the copper of a pad goes from its middle, whichever way.
double reachOf(const Pad& pad) { return static_cast<double>(std::max(pad.width, pad.height)) / 2; }

int openOf(const Board& board, int net) {
    int open = 0;
    for (const Airwire& wire : findAirwires(board)) open += wire.net == net;
    return open;
}

QPointF millimetres(Point p) { return {toMm(p.x), toMm(p.y)}; }

}  // namespace

// ---- one track --------------------------------------------------------------

Coord BoardView::routeWidthNow() const { return m_routeWidth > 0 ? m_routeWidth : m_session.board.trackWidthOn(m_routeNet, m_activeLayer); }

bool BoardView::nextWidth(int direction) {
    if (!m_routing) return false;
    const Board& board = m_session.board;
    const Coord own = board.trackWidthOn(m_routeNet, m_activeLayer), now = routeWidthNow();
    std::set<Coord> widths{own};
    for (const double w : {0.1, 0.127, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6, 0.8, 1.0, 1.2, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0}) {
        if (fromMm(w) >= board.rules.minTrackWidth) widths.insert(fromMm(w));
    }
    Coord next = now;
    if (direction > 0) {
        if (const auto it = widths.upper_bound(now); it != widths.end()) next = *it;
    } else if (const auto it = widths.lower_bound(now); it != widths.begin()) {
        next = *std::prev(it);
    }
    m_routeWidth = next == own ? 0 : next;
    m_routePreview = routePath(m_cursor, &m_routeBlocked);
    emit hint(next == own ? tr("Track %1 mm wide, as the rules of its net say.").arg(toMm(next)) : tr("Track %1 mm wide, until it ends.").arg(toMm(next)));
    update();
    return true;
}

std::vector<Point> BoardView::routeLine(const std::vector<Point>& path) const {
    if (m_routeBows.empty() || m_routeBows.size() + 1 != path.size()) return path;
    route::FollowWay way;
    way.points = path;
    way.bows = m_routeBows;
    return way.line();
}

bool BoardView::switchHug() {
    m_hug = !m_hug;
    routingChanged();
    emit hint(m_hug ? tr("The track runs beside the track or the board edge that is near the mouse, round its corners and arcs. H switches it off.")
                    : tr("The track goes to the mouse again."));
    return m_hug;
}

void BoardView::scribbleDone() {
    // As few straight and slanted pieces as stay near the line drawn, on to the pad when it ended on one.
    m_scribbling = false;
    const RouteTarget target = routeTarget(m_cursor);
    const route::HandWay way = route::scribbleWay(m_session.board, m_routeNet, m_activeLayer, m_routeLast, m_scribble, target.point,
                                                  std::clamp(pixelsToNm(14), 0.25e6, 3e6), routeOptions(target));
    m_scribble.clear();
    if (way.points.size() < 2) {
        emit hint(tr("There is no way to there within the rules of the board: another layer (V sets a via), or something has to move."));
        update();
        return;
    }
    m_routeGiven = way;
    m_routeGiven->clear = true;   // what could be laid of it keeps the rules
    routeClick(way.clear ? m_cursor : way.points.back());
    m_routeGiven.reset();
    m_routeMoved = false;
    m_routePreview.clear();
    if (!way.clear) emit hint(tr("Laid as far as the rules let it: something is in the way further on."));
    update();
}

void BoardView::routingChanged() {
    if (m_routing) m_routePreview = routePath(m_cursor, &m_routeBlocked);
    if (m_bundling) m_bundleWay = bundleTo(m_cursor);
    update();
}

bool BoardView::completeRoute() {
    if (m_bundling) {
        bundleComplete();
        return true;
    }
    if (!m_routing) return false;
    const Board& board = m_session.board;
    const int net = m_routeNet, open = openOf(board, net);
    if (open == 0) {
        emit hint(tr("Everything of this net is connected already."));
        return true;
    }
    // The pads of the net that this track does not reach yet, the nearest first, along the board on this layer.
    std::vector<Point> pads;
    for (const Footprint& part : board.footprints) {
        for (const Pad& pad : part.pads) {
            const int layer = padLayer(board, part, pad);
            const Point at = padPosition(part, pad);
            if (pad.net == net && pad.type != PadType::Mechanical && (layer < 0 || layer == m_activeLayer) && !(at == m_routeLast)) pads.push_back(at);
        }
    }
    std::sort(pads.begin(), pads.end(), [&](Point a, Point b) { return apart(a, m_routeLast) < apart(b, m_routeLast); });
    if (pads.size() > 6) pads.resize(6);
    for (Point at : pads) {
        bool blocked = false;
        const std::vector<Point> way = routePath(at, &blocked);
        if (blocked || way.size() < 2 || !(way.back() == at)) continue;
        Board with = board;
        if (m_shoveValid) {
            with.tracks = m_shoved;
            with.vias = m_shovedVias;
        }
        for (std::size_t i = 1; i < way.size(); ++i) with.tracks.push_back({net, m_activeLayer, way[i - 1], way[i], routeWidthNow()});
        if (openOf(with, net) >= open) continue;   // it was connected already
        routeClick(at);
        m_routeMoved = false;
        return true;
    }
    // Not on this layer: the router looks for the way with vias, when little is left of the net.
    if (open <= 3) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        Board with = board;
        route::Options options;
        options.nets = {net};
        options.fanout = false;
        options.pairs = false;
        bool routed = false;
        try {
            route::autoroute(with, options);
            routed = openOf(with, net) < open;
        } catch (const std::exception&) {
        }
        QApplication::restoreOverrideCursor();
        if (routed) {
            if (!m_routeChanged) {
                m_session.checkpoint();
                m_routeChanged = true;
            }
            m_session.board = with;
            routeFinish();
            emit hint(tr("Finished by the router, with vias where they were needed."));
            return true;
        }
    }
    emit hint(tr("No way was found to finish this track: lay a part of it by hand, or change the layer."));
    return true;
}

// ---- several tracks ---------------------------------------------------------

void BoardView::bundlePress(Point at, bool more) {
    if (m_bundling) {
        m_cursor = at;
        bundleClick();
        return;
    }
    // A single pad (or the end of a track) is added or taken out; a frame is drawn from anywhere else.
    const Anchor anchor = anchorAt(at);
    if (anchor.found && anchor.net > 0) {
        const auto have = std::find_if(m_bundleLanes.begin(), m_bundleLanes.end(), [&](const route::BundleLane& lane) { return lane.net == anchor.net; });
        const bool same = have != m_bundleLanes.end() && have->start.at == anchor.point;
        if (have != m_bundleLanes.end()) m_bundleLanes.erase(have);
        if (!same) {
            double reach = 0;
            for (const Footprint& part : m_session.board.footprints) {
                for (const Pad& pad : part.pads) {
                    if (pad.net == anchor.net && padPosition(part, pad) == anchor.point) reach = reachOf(pad);
                }
            }
            if (m_bundleLanes.empty() && anchor.layer >= 0) setActiveLayer(anchor.layer);
            m_bundleLanes.push_back({anchor.net, {anchor.point, reach}, {}});
        }
        emit hint(tr("%1 tracks chosen: click more pads, or a free place to draw them.").arg(m_bundleLanes.size()));
        update();
        return;
    }
    if (m_bundleLanes.size() >= 2 && !more) {
        bundleBegin();
        m_cursor = at;
        m_bundleWay = bundleTo(at);
        update();
        return;
    }
    m_bundleBand = true;
    m_bandFrom = m_bandTo = m_mouseAt;
}

void BoardView::bundleBand() {
    // The frame let go: one pad of each net in it that still has something to connect.
    m_bundleBand = false;
    const QRect frame = QRect(m_bandFrom, m_bandTo).normalized();
    if (frame.width() < 4 && frame.height() < 4) {
        update();
        return;
    }
    const Board& board = m_session.board;
    const Point a = toBoard(frame.topLeft()), b = toBoard(frame.bottomRight());
    const Coord x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x), y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
    const auto within = [&](Point p) { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1; };
    std::set<int> open;
    for (const Airwire& wire : findAirwires(board)) open.insert(wire.net);
    struct Found {
        route::BundleLane lane;
        int layer;
        bool open;
    };
    std::vector<Found> found;
    for (const Footprint& part : board.footprints) {
        for (const Pad& pad : part.pads) {
            const Point at = padPosition(part, pad);
            if (pad.net > 0 && pad.type != PadType::Mechanical && within(at)) found.push_back({{pad.net, {at, reachOf(pad)}, {}}, padLayer(board, part, pad), open.count(pad.net) > 0});
        }
    }
    if (found.empty()) {
        // The free ends of tracks: a bundle laid before goes on.
        std::map<std::tuple<Coord, Coord, int>, int> ends;
        for (const Track& track : board.tracks) {
            ++ends[{track.a.x, track.a.y, track.layer}];
            ++ends[{track.b.x, track.b.y, track.layer}];
        }
        for (const Track& track : board.tracks) {
            for (Point end : {track.a, track.b}) {
                if (track.net > 0 && within(end) && ends[{end.x, end.y, track.layer}] == 1) found.push_back({{track.net, {end, 0}, {}}, track.layer, open.count(track.net) > 0});
            }
        }
    }
    // On the layer in front when there are any on it, else on the layer most of them are on.
    std::map<int, int> count;
    for (const Found& one : found) {
        if (one.layer >= 0) ++count[one.layer];
    }
    int layer = m_activeLayer;
    if (!count.empty() && !count.count(layer)) {
        layer = std::max_element(count.begin(), count.end(), [](const auto& x, const auto& y) { return x.second < y.second; })->first;
    }
    const bool anyOpen = std::any_of(found.begin(), found.end(), [&](const Found& one) { return one.open && (one.layer < 0 || one.layer == layer); });
    for (const Found& one : found) {
        if ((one.layer >= 0 && one.layer != layer) || (anyOpen && !one.open)) continue;
        if (std::none_of(m_bundleLanes.begin(), m_bundleLanes.end(), [&](const route::BundleLane& lane) { return lane.net == one.lane.net; })) m_bundleLanes.push_back(one.lane);
    }
    if (m_bundleLanes.size() < 2) {
        m_bundleLanes.clear();
        emit hint(tr("Draw the frame around two pads of different nets at least."));
        update();
        return;
    }
    setActiveLayer(layer);
    bundleBegin();
}

void BoardView::bundleBegin() {
    m_bundling = true;
    m_bundleChanged = false;
    m_bundleSteps.clear();
    m_bundleLeave = {0, 0};
    m_bundleSpacing = 0;
    m_posture = route::Posture::Any;
    m_postureFixed = false;
    m_bundleWay = {};
    emit hint(tr("%1 tracks: click each corner, a click on a pad of the target ends them all. V changes the side with vias, B and Shift+B the spacing, M makes them equally long, H runs them beside another track, F finishes, Backspace takes a corner back, Esc ends.")
                  .arg(m_bundleLanes.size()));
    update();
}

// The pads of these nets on the footprint, each lane with the one nearest to `near`; nothing without two.
bool BoardView::bundleEnds(int footprint, Point near, std::vector<route::BundleLane>& lanes) const {
    const Board& board = m_session.board;
    const Footprint& part = board.footprints[static_cast<std::size_t>(footprint)];
    int ends = 0;
    for (route::BundleLane& lane : lanes) {
        double nearest = 1e300;
        for (const Pad& pad : part.pads) {
            const int layer = padLayer(board, part, pad);
            const Point at = padPosition(part, pad);
            if (pad.net != lane.net || at == lane.start.at || pad.type == PadType::Mechanical || (layer >= 0 && layer != m_activeLayer) || apart(at, near) >= nearest) continue;
            nearest = apart(at, near);
            lane.end = route::BundleEnd{at, reachOf(pad)};
        }
        ends += lane.end.has_value();
    }
    return ends >= 2;
}

route::BundleWay BoardView::bundleTo(Point cursor, const std::vector<route::BundleLane>* given) const {
    const Board& board = m_session.board;
    std::vector<route::BundleLane> lanes = given ? *given : m_bundleLanes;
    if (!given) {
        // Over a pad of one of the nets, other than those they start from: all of them end on that part.
        const double reach = pixelsToNm(6);
        for (std::size_t f = 0; f < board.footprints.size(); ++f) {
            const Footprint& part = board.footprints[f];
            const bool over = std::any_of(part.pads.begin(), part.pads.end(), [&](const Pad& pad) {
                const Point at = padPosition(part, pad);
                return pad.net > 0 && distance(toVec(cursor), padShape(part, pad)) <= reach && std::any_of(m_bundleLanes.begin(), m_bundleLanes.end(), [&](const route::BundleLane& lane) {
                           return lane.net == pad.net && !(lane.start.at == at);
                       });
            });
            if (!over) continue;
            std::vector<route::BundleLane> landing = m_bundleLanes;
            if (bundleEnds(static_cast<int>(f), cursor, landing)) lanes = landing;
            break;
        }
    }
    route::BundleOptions options;
    options.leave = m_bundleLeave;
    options.spacing = m_bundleSpacing;
    options.posture = m_posture;
    options.fixed = m_postureFixed;
    options.shove = m_shove;
    options.walk = m_walk;
    options.hug = m_hug ? std::max(pixelsToNm(40), 1.5e6) : 0;
    route::BundleWay way = route::bundleWay(board, m_activeLayer, lanes, snapped(cursor), options);
    m_bundleLands = std::any_of(lanes.begin(), lanes.end(), [](const route::BundleLane& lane) { return lane.end.has_value(); });
    return way;
}

Point BoardView::bundleMiddle() const {
    double x = 0, y = 0;
    for (const route::BundleLane& lane : m_bundleLanes) {
        x += static_cast<double>(lane.start.at.x) / static_cast<double>(m_bundleLanes.size());
        y += static_cast<double>(lane.start.at.y) / static_cast<double>(m_bundleLanes.size());
    }
    return {static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))};
}

void BoardView::bundleMove() {
    if (!m_bundling) return;
    routePosture(m_cursor, bundleMiddle());
    m_bundleWay = bundleTo(m_cursor);
    update();
}

void BoardView::bundleRefuse(const route::BundleWay& way) {
    emit hint(way.reason == "crossed" ? tr("The pads there stand in another order: the tracks would cross. Turn one of the parts, swap pins, or take fewer tracks.")
              : !way.ok             ? tr("There is no room for the tracks to come together or to turn there.")
                                    : tr("There is no way to there within the rules of the board: another layer (V sets a via), or something has to move."));
}

bool BoardView::bundleLay(const route::BundleWay& way) {
    if (!way.ok || (!way.clear && m_walk)) {
        bundleRefuse(way);
        return false;
    }
    Board& board = m_session.board;
    if (!m_bundleChanged) {
        m_session.checkpoint();
        m_bundleChanged = true;
    }
    m_bundleSteps.push_back({board.tracks, board.vias, m_bundleLanes, m_bundleLeave, m_activeLayer});
    if (way.pushed) {
        board.tracks = way.tracks;
        board.vias = way.vias;
    }
    for (std::size_t i = 0; i < way.ways.size(); ++i) {
        for (std::size_t k = 1; k < way.ways[i].size(); ++k) {
            if (!(way.ways[i][k - 1] == way.ways[i][k])) layTrack(board, m_bundleLanes[i].net, m_activeLayer, way.ways[i][k - 1], way.ways[i][k]);
        }
        if (!way.ways[i].empty()) m_bundleLanes[i].start = {way.ways[i].back(), 0};
    }
    m_bundleLeave = way.last;
    m_posture = route::Posture::Any;
    m_postureFixed = false;
    m_bundleWay = {};
    return true;
}

void BoardView::bundleClick() {
    const route::BundleWay way = bundleTo(m_cursor);
    const bool lands = m_bundleLands;
    if (lands && way.clear && m_bundleMatch && bundleEvened(m_cursor)) {
        bundleFinish();
        return;
    }
    if (!bundleLay(way)) {
        m_bundleWay = way;
        update();
        return;
    }
    if (lands) bundleFinish();
    else update();
}

void BoardView::bundleVia(int toLayer) {
    Board& board = m_session.board;
    if (!m_bundling || board.copperLayers < 2) return;
    const int next = toLayer >= 0 ? toLayer : (m_activeLayer == 0 ? board.copperLayers - 1 : 0);
    if (next == m_activeLayer) return;
    // As far as the mouse is, then open to the vias in a row there.
    const route::BundleWay there = bundleTo(m_cursor);
    if (!there.ok) {
        bundleRefuse(there);
        return;
    }
    std::vector<route::BundleLane> lanes = m_bundleLanes;
    double x = 0, y = 0;
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        lanes[i].start = {there.ways[i].back(), 0};
        x += static_cast<double>(there.ways[i].back().x) / static_cast<double>(lanes.size());
        y += static_cast<double>(there.ways[i].back().y) / static_cast<double>(lanes.size());
    }
    const std::vector<route::BundleEnd> places = route::bundleVias(board, lanes, {static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))}, there.last);
    std::vector<route::BundleLane> toVias = m_bundleLanes;
    std::vector<Via> vias;
    const auto [spanFirst, spanLast] = viaSpanBetween(board, next, m_activeLayer);
    const route::ClearanceCheck check(board);
    bool room = true;
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        toVias[i].end = places[i];
        const auto [diameter, drill] = board.viaSizeAt(lanes[i].net, places[i].at);
        Via via{lanes[i].net, places[i].at, diameter, drill};
        if (!(spanFirst == 0 && spanLast == board.copperLayers - 1)) {
            setViaLayers(board, via, spanFirst, spanLast);
            sizeIfMicro(board, via);
        }
        for (int layer = 0; layer < board.copperLayers; ++layer) {
            if (viaOnLayer(board, via, layer)) room = room && check.track(via.net, layer, via.position, via.position, via.diameter > 0 ? via.diameter : diameter);
        }
        vias.push_back(via);
    }
    const route::BundleWay way = bundleTo(m_cursor, &toVias);
    if (!way.ok || !way.clear || !room) {
        emit hint(tr("There is no room for the vias of all the tracks here: a little further, where the board is free."));
        return;
    }
    if (!bundleLay(way)) return;
    board.vias.insert(board.vias.end(), vias.begin(), vias.end());
    for (std::size_t i = 0; i < m_bundleLanes.size(); ++i) m_bundleLanes[i].start = places[i];
    m_bundleLeave = {0, 0};   // on the other layer in either direction
    setActiveLayer(next);
    update();
}

bool BoardView::switchBundleMatch() {
    if (!m_bundling) return false;
    m_bundleMatch = !m_bundleMatch;
    emit hint(m_bundleMatch ? tr("Where the tracks end their nets are made equally long: the shorter ones are folded, and all run far enough apart for it. M switches it off.")
                            : tr("The tracks keep the lengths they have."));
    update();
    return true;
}

// Laid with more and more room between the tracks until the bumps that make the shorter nets longer fit. The best
// that was found is kept. False when nothing could be laid.
bool BoardView::bundleEvened(Point cursor) {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const Coord spacing = m_bundleSpacing;
    std::vector<int> nets;
    for (const route::BundleLane& lane : m_bundleLanes) nets.push_back(lane.net);
    std::optional<Board> best;
    int bestFailed = static_cast<int>(nets.size()) + 1;
    route::BundleWay bestWay;
    for (Coord more = 0; more <= fromMm(2.4) && bestFailed > 0; more += fromMm(0.2)) {
        m_bundleSpacing = spacing + more;
        const route::BundleWay way = bundleTo(cursor);
        if (!way.ok || !way.clear || !m_bundleLands) break;
        Board with = m_session.board;
        if (way.pushed) {
            with.tracks = way.tracks;
            with.vias = way.vias;
        }
        for (std::size_t i = 0; i < way.ways.size(); ++i) {
            for (std::size_t k = 1; k < way.ways[i].size(); ++k) {
                if (!(way.ways[i][k - 1] == way.ways[i][k])) layTrack(with, m_bundleLanes[i].net, m_activeLayer, way.ways[i][k - 1], way.ways[i][k]);
            }
        }
        const route::MatchResult matched = route::matchLengths(with, nets, fromMm(0.1), 0, fromMm(1.5), meanderCorners());
        if (matched.failed < bestFailed) {
            bestFailed = matched.failed;
            best = std::move(with);
            bestWay = way;
        }
    }
    m_bundleSpacing = spacing;
    QApplication::restoreOverrideCursor();
    if (!best) return false;
    if (!m_bundleChanged) {
        m_session.checkpoint();
        m_bundleChanged = true;
    }
    m_session.board.tracks = best->tracks;
    m_session.board.vias = best->vias;
    if (bestFailed == 0) emit hint(tr("Laid, and all %1 nets made equally long.").arg(nets.size()));
    else emit hint(tr("Laid; %1 of %2 nets have no room to be made as long as the longest.").arg(bestFailed).arg(nets.size()));
    return true;
}

bool BoardView::changeBundleSpacing(int direction) {
    if (!m_bundling) return false;
    m_bundleSpacing = std::clamp<Coord>(m_bundleSpacing + direction * fromMm(0.05), 0, fromMm(5));
    m_bundleWay = bundleTo(m_cursor);
    emit hint(m_bundleSpacing == 0 ? tr("The tracks run as close as the rules let them.") : tr("The tracks run %1 mm further apart than the rules ask.").arg(toMm(m_bundleSpacing)));
    update();
    return true;
}

void BoardView::bundleComplete() {
    // To the part that has pads of most of the nets, other than the pads they come from.
    const Board& board = m_session.board;
    int best = -1, most = 1;
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        std::set<int> nets;
        bool from = false;
        for (const Pad& pad : board.footprints[f].pads) {
            const Point at = padPosition(board.footprints[f], pad);
            const int layer = padLayer(board, board.footprints[f], pad);
            for (const route::BundleLane& lane : m_bundleLanes) {
                if (lane.net != pad.net) continue;
                from = from || lane.start.at == at || (!m_bundleSteps.empty() && std::any_of(m_bundleSteps.front().lanes.begin(), m_bundleSteps.front().lanes.end(), [&](const route::BundleLane& was) { return was.start.at == at; }));
                if (layer < 0 || layer == m_activeLayer) nets.insert(pad.net);
            }
        }
        if (!from && static_cast<int>(nets.size()) > most) most = static_cast<int>(nets.size()), best = static_cast<int>(f);
    }
    std::vector<route::BundleLane> lanes = m_bundleLanes;
    if (best < 0 || !bundleEnds(best, m_cursor, lanes)) {
        emit hint(tr("No part on this layer has pads of these nets to end on."));
        return;
    }
    if (m_bundleMatch) {
        // As a click on the pad of that part does it.
        for (const route::BundleLane& lane : lanes) {
            if (!lane.end) continue;
            if (bundleEvened(lane.end->at)) {
                bundleFinish();
                return;
            }
            break;
        }
    }
    const route::BundleWay way = bundleTo(m_cursor, &lanes);
    if (bundleLay(way)) bundleFinish();
}

void BoardView::bundleBack() {
    if (m_bundleSteps.empty()) {
        bundleFinish();
        return;
    }
    BundleStep step = std::move(m_bundleSteps.back());
    m_bundleSteps.pop_back();
    m_session.board.tracks = std::move(step.tracks);
    m_session.board.vias = std::move(step.vias);
    m_bundleLanes = std::move(step.lanes);
    m_bundleLeave = step.leave;
    setActiveLayer(step.layer);
    m_bundleWay = {};
    update();
}

void BoardView::bundleFinish() {
    m_bundling = false;
    m_bundleBand = false;
    m_bundleLanes.clear();
    m_bundleSteps.clear();
    m_bundleWay = {};
    if (m_bundleChanged) finishEdit();
    m_bundleChanged = false;
    update();
}

void BoardView::drawBundle(QPainter& painter) const {
    if (m_tool != Tool::Bundle) return;
    const Board& board = m_session.board;
    painter.save();
    painter.setBrush(Qt::NoBrush);
    QPen frame(QColor(0x4c, 0xc2, 0xff), 2);
    frame.setCosmetic(true);
    painter.setPen(frame);
    if (m_bundleSteps.empty()) {
        for (const route::BundleLane& lane : m_bundleLanes) {
            const double r = std::max(lane.start.reach / 1e6, pixelsToNm(7) / 1e6);
            painter.drawEllipse(millimetres(lane.start.at), r, r);
        }
    }
    if (m_bundling && m_bundleWay.ok) {
        if (m_bundleWay.pushed) {
            for (const Track& now : m_bundleWay.tracks) {
                if (std::any_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return t.net == now.net && t.layer == now.layer && t.a == now.a && t.b == now.b; })) continue;
                painter.setPen(QPen(QColor(255, 255, 255, 120), toMm(now.width), Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(millimetres(now.a), millimetres(now.b));
            }
        }
        QColor colour = layerColour(m_activeLayer, board.copperLayers);
        colour.setAlpha(190);
        if (!m_bundleWay.clear) colour = QColor(0xe5, 0x48, 0x4d, 200);
        for (std::size_t i = 0; i < m_bundleWay.ways.size() && i < m_bundleLanes.size(); ++i) {
            QPolygonF line;
            for (Point p : m_bundleWay.ways[i]) line << millimetres(p);
            painter.setPen(QPen(colour, toMm(board.trackWidthOn(m_bundleLanes[i].net, m_activeLayer)), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(line);
        }
    }
    painter.restore();
}

// ---- the box beside the mouse -------------------------------------------------

QStringList BoardView::routeFacts() const {
    const Board& board = m_session.board;
    const auto length = [](const std::vector<Point>& way) {
        double sum = 0;
        for (std::size_t i = 1; i < way.size(); ++i) sum += apart(way[i - 1], way[i]);
        return sum;
    };
    const auto mm = [](double nanometres) { return QString::number(nanometres / 1e6, 'f', 2); };
    QStringList facts;
    if (m_routing) {
        const double now = length(routeLine(m_routePreview));
        double laid = now;
        if (!m_routeSteps.empty()) {
            const double before = [&] {
                double sum = 0;
                for (const Track& t : m_routeSteps.front().tracks) sum += t.net == m_routeNet ? trackLength(t) : 0;
                return sum;
            }();
            double all = 0;
            for (const Track& t : board.tracks) all += t.net == m_routeNet ? trackLength(t) : 0;
            laid += all - before;
        }
        facts << QStringLiteral("%1   %2 mm").arg(QString::fromStdString(board.nets[static_cast<std::size_t>(m_routeNet)].name), QString::number(toMm(routeWidthNow())));
        facts << tr("Length %1 mm").arg(mm(laid));
        if (const Coord target = tuneTarget(m_routeNet); target > 0) facts << tr("Whole net %1 of %2 mm").arg(mm(netLength(board, m_routeNet) + now), mm(static_cast<double>(target)));
        if (m_scribbling) {
            facts << tr("Let go to lay it along the line drawn");
            return facts;
        }
        if (m_routeHugged) facts << tr("Beside what is near the mouse");
        const RouteTarget end = routeTarget(m_cursor);
        if (end.landing) {
            facts << (m_routeBlocked ? tr("No way within the rules") : tr("A click ends it here"));
        } else {
            double nearest = 1e300;
            for (const Footprint& part : board.footprints) {
                for (const Pad& pad : part.pads) {
                    const Point at = padPosition(part, pad);
                    if (pad.net == m_routeNet && !(at == m_routeStart) && !m_routePreview.empty()) nearest = std::min(nearest, apart(at, m_routePreview.back()));
                }
            }
            if (m_routeBlocked) facts << tr("No way within the rules");
            else if (!m_routePreview.empty() && apart(m_cursor, m_routePreview.back()) > 300'000 + static_cast<double>(m_grid)) facts << tr("No way further to the mouse; V changes the layer");
            else if (nearest < 1e299) facts << tr("To the pad %1 mm").arg(mm(nearest));
        }
    } else if (m_bundling) {
        facts << tr("%1 tracks").arg(m_bundleLanes.size());
        if (m_bundleWay.ok && !m_bundleWay.ways.empty()) {
            double shortest = 1e300, longest = 0;
            for (const std::vector<Point>& way : m_bundleWay.ways) shortest = std::min(shortest, length(way)), longest = std::max(longest, length(way));
            facts << tr("Length %1 to %2 mm").arg(mm(shortest), mm(longest));
        }
        if (m_bundleMatch) facts << tr("Made equally long where they end");
        if (m_hug) facts << tr("Beside what is near the mouse");
        if (m_bundleSpacing > 0) facts << tr("Spacing + %1 mm").arg(mm(static_cast<double>(m_bundleSpacing)));
        if (m_bundleWay.ok && !m_bundleWay.clear) facts << tr("No way within the rules");
        else if (m_bundleWay.reason == "crossed") facts << tr("The pads stand in another order");
        else if (m_bundleWay.ok && m_bundleLands) facts << tr("A click ends it here");
    }
    return facts;
}

void BoardView::drawRouteFacts(QPainter& painter) const {
    if (!m_routeFactsShown || !m_cursorInside) return;
    const QStringList facts = routeFacts();
    if (facts.isEmpty()) return;
    painter.save();
    QFont small = font();
    small.setPixelSize(12);
    painter.setFont(small);
    const QFontMetrics metrics(small);
    int wide = 0;
    for (const QString& fact : facts) wide = std::max(wide, metrics.horizontalAdvance(fact));
    QRect box(m_mouseAt + QPoint(18, 18), QSize(wide + 16, static_cast<int>(facts.size()) * metrics.lineSpacing() + 10));
    if (box.right() > width() - 4) box.moveRight(m_mouseAt.x() - 18);
    if (box.bottom() > height() - 46) box.moveBottom(m_mouseAt.y() - 18);
    painter.setPen(QPen(QColor(255, 255, 255, 60)));
    painter.setBrush(QColor(20, 22, 26, 215));
    painter.drawRoundedRect(box, 5, 5);
    painter.setPen(QColor(240, 240, 240));
    int y = box.top() + 5 + metrics.ascent();
    for (const QString& fact : facts) {
        painter.drawText(box.left() + 8, y, fact);
        y += metrics.lineSpacing();
    }
    painter.restore();
}
