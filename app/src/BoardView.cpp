#include "BoardView.h"
#include "Findings.h"
#include <QInputDialog>

#include <set>
#include <cstdio>
#include <QMimeData>
#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include "View3dGl.h"

#include <array>

#include <cstring>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/drc/Drc.h"
#include "ctrlboard/route/Follow.h"
#include "ctrlboard/route/Router.h"
#include "ctrlboard/route/Shove.h"
#include "ctrlboard/route/Walk.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QPainterPath>
#include <QPointer>
#include <QApplication>
#include <QWheelEvent>

#include "Appearance.h"
#include "LengthBox.h"
#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Length.h"
#include "ctrlboard/route/Tune.h"
#include "ctrlboard/core/Model3d.h"
#include "ctrlboard/core/Zones.h"

using namespace ctrlboard::core;

namespace {

// The way of a track in millimetres, an arc as its row of points.
QPainterPath trackPath(const Track& track) {
    QPainterPath path;
    const std::vector<Point> way = trackPoints(track);
    path.moveTo(toMm(way.front().x), toMm(way.front().y));
    for (std::size_t i = 1; i < way.size(); ++i) path.lineTo(toMm(way[i].x), toMm(way[i].y));
    return path;
}

}  // namespace

namespace {


QPointF mm(Vec2 p) { return {p.x / 1e6, p.y / 1e6}; }
QPointF mm(Point p) { return {toMm(p.x), toMm(p.y)}; }

void drawShape(QPainter& painter, const Shape& shape, const QColor& colour) {
    if (shape.kind == Shape::Kind::Polygon) {
        QPolygonF outline;
        for (Vec2 p : shape.points) outline << mm(p);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colour);
        painter.drawPolygon(outline);
        painter.setBrush(Qt::NoBrush);
        return;
    }
    if (shape.kind == Shape::Kind::Rect) {
        if (shape.r > 0) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colour);
            painter.drawRoundedRect(QRectF(mm(shape.a), mm(shape.b)).normalized(), shape.r / 1e6, shape.r / 1e6);
            painter.setBrush(Qt::NoBrush);
        } else {
            painter.fillRect(QRectF(mm(shape.a), mm(shape.b)), colour);
        }
        return;
    }
    QPen pen(colour, 2 * shape.r / 1e6, Qt::SolidLine, Qt::RoundCap);
    painter.setPen(pen);
    if (shape.a.x == shape.b.x && shape.a.y == shape.b.y) {
        painter.drawPoint(mm(shape.a));
    } else {
        painter.drawLine(mm(shape.a), mm(shape.b));
    }
}

constexpr double kHalfTurn = 3.14159265358979323846;

// A shape as one closed outline, always counter-clockwise, so that outlines of one colour filled together
// (non-zero winding) cover what each covers and never cancel where they overlap. Arcs in steps that stay
// within 2 µm of the true circle.
QPolygonF outlineOf(const Shape& shape) {
    const auto steps = [](double radius, double turn) {
        if (radius <= 0) return 1;
        const double step = 2 * std::acos(std::max(-1.0, 1 - 2000.0 / radius));   // the chord stays within 2 µm
        return std::clamp(static_cast<int>(std::ceil(turn / std::max(step, 1e-6))), 2, 90);
    };
    QPolygonF outline;
    const auto arc = [&](Vec2 centre, double radius, double from, double turn) {
        const int n = steps(radius, turn);
        for (int i = 0; i <= n; ++i) {
            const double angle = from + turn * i / n;
            outline << QPointF((centre.x + radius * std::cos(angle)) / 1e6, (centre.y + radius * std::sin(angle)) / 1e6);
        }
    };
    if (shape.kind == Shape::Kind::Polygon) {
        for (Vec2 p : shape.points) outline << mm(p);
        double area = 0;
        for (int i = 0, j = static_cast<int>(outline.size()) - 1; i < outline.size(); j = i++) {
            area += outline[j].x() * outline[i].y() - outline[i].x() * outline[j].y();
        }
        if (area < 0) std::reverse(outline.begin(), outline.end());
        return outline;
    }
    if (shape.kind == Shape::Kind::Rect) {
        const double x0 = std::min(shape.a.x, shape.b.x), x1 = std::max(shape.a.x, shape.b.x);
        const double y0 = std::min(shape.a.y, shape.b.y), y1 = std::max(shape.a.y, shape.b.y);
        const double r = std::min({shape.r, (x1 - x0) / 2, (y1 - y0) / 2});
        if (r <= 0) {
            outline << QPointF(x0 / 1e6, y0 / 1e6) << QPointF(x1 / 1e6, y0 / 1e6) << QPointF(x1 / 1e6, y1 / 1e6) << QPointF(x0 / 1e6, y1 / 1e6);
            return outline;
        }
        arc({x1 - r, y0 + r}, r, -kHalfTurn / 2, kHalfTurn / 2);
        arc({x1 - r, y1 - r}, r, 0, kHalfTurn / 2);
        arc({x0 + r, y1 - r}, r, kHalfTurn / 2, kHalfTurn / 2);
        arc({x0 + r, y0 + r}, r, kHalfTurn, kHalfTurn / 2);
        return outline;
    }
    // A capsule: around the far end, then around the near one.
    const double dx = shape.b.x - shape.a.x, dy = shape.b.y - shape.a.y;
    if (dx == 0 && dy == 0) {
        arc(shape.a, shape.r, 0, 2 * kHalfTurn);
        outline.removeLast();
        return outline;
    }
    const double along = std::atan2(dy, dx);
    arc(shape.b, shape.r, along - kHalfTurn / 2, kHalfTurn);
    arc(shape.a, shape.r, along + kHalfTurn / 2, kHalfTurn);
    return outline;
}

// A hole without copper: there is nothing round it to be seen by, so it gets a thin rim, as in KiCad. As wide at any
// zoom: the picture is kept and drawn again at another one.
void drawBareHole(QPainter& painter, const Shape& hole, const QColor& canvas) {
    QPen rim(QColor(0x1a, 0xc4, 0xd2), 1.4);
    rim.setCosmetic(true);
    painter.setPen(rim);
    painter.setBrush(canvas);
    painter.drawPolygon(outlineOf(hole));
    painter.setBrush(Qt::NoBrush);
}

bool isConvex(const QPolygonF& outline) {
    int sign = 0;
    const int n = static_cast<int>(outline.size());
    for (int i = 0; i < n; ++i) {
        const QPointF a = outline[i], b = outline[(i + 1) % n], c = outline[(i + 2) % n];
        const double cross = (b.x() - a.x()) * (c.y() - b.y()) - (b.y() - a.y()) * (c.x() - b.x());
        if (std::abs(cross) < 1e-12) continue;
        const int now = cross > 0 ? 1 : -1;
        if (sign != 0 && now != sign) return false;
        sign = now;
    }
    return true;
}

// A number that changes when any copper changes: where it is, how large, its layer and net, and which pad,
// track, via or piece of pour it is.
// `copper` is that of the board without its pours: those are gone through as they lie in memory, four numbers at
// a time, because there can be hundreds of thousands of strokes and this is asked for every picture.
std::size_t copperKey(const std::vector<CopperItem>& copper, const Board& board) {
    std::size_t key = 1469598103934665603ull;
    const auto mix = [&](double value) {
        std::int64_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        key = (key ^ static_cast<std::size_t>(bits)) * 1099511628211ull;
    };
    mix(board.copperLayers);
    mix(static_cast<double>(copper.size()));
    for (const CopperItem& item : copper) {
        for (double value : {static_cast<double>(item.kind), static_cast<double>(item.net), static_cast<double>(item.layer),
                             static_cast<double>(item.firstLayer), static_cast<double>(item.lastLayer), static_cast<double>(item.index),
                             static_cast<double>(item.padIndex), static_cast<double>(item.shape.kind), item.shape.a.x, item.shape.a.y,
                             item.shape.b.x, item.shape.b.y, item.shape.r, static_cast<double>(item.shape.points.size())}) {
            mix(value);
        }
        for (Vec2 p : item.shape.points) {
            mix(p.x);
            mix(p.y);
        }
    }
    for (const Zone& zone : board.zones) {
        mix(zone.net);
        mix(zone.layer);
        mix(static_cast<double>(zone.minWidth));
        mix(static_cast<double>(zone.fill.size()));
        std::uint64_t lanes[4] = {1, 2, 3, 4};
        for (const auto& [from, to] : zone.fill) {
            const std::uint64_t values[4] = {static_cast<std::uint64_t>(from.x), static_cast<std::uint64_t>(from.y), static_cast<std::uint64_t>(to.x), static_cast<std::uint64_t>(to.y)};
            for (int i = 0; i < 4; ++i) {
                lanes[i] = (lanes[i] ^ values[i]) * 0x9e3779b97f4a7c15ull;
                lanes[i] ^= lanes[i] >> 32;
            }
        }
        for (const std::uint64_t lane : lanes) key = (key ^ static_cast<std::size_t>(lane)) * 1099511628211ull;
    }
    return key == 0 ? 1 : key;
}

// The box around the pads of a footprint, in nanometres.
QRectF padBox(const Footprint& footprint) {
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    for (const Pad& pad : footprint.pads) {
        const Shape shape = padShape(footprint, pad);
        minX = std::min(minX, shape.min().x);
        minY = std::min(minY, shape.min().y);
        maxX = std::max(maxX, shape.max().x);
        maxY = std::max(maxY, shape.max().y);
    }
    if (minX > maxX) {
        minX = maxX = static_cast<double>(footprint.position.x);
        minY = maxY = static_cast<double>(footprint.position.y);
    }
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
}

}  // namespace

BoardView::BoardView(ctrlboard::mcp::Session& session, QWidget* parent) : QWidget(parent), m_session(session) {
    m_zoomTimer.setInterval(15);
    connect(&m_zoomTimer, &QTimer::timeout, this, [this] { zoomStep(); });
    setAttribute(Qt::WA_OpaquePaintEvent);   // the picture fills it all
    m_sharpen.setSingleShot(true);
    m_sharpen.setInterval(120);
    connect(&m_sharpen, &QTimer::timeout, this, [this] {
        m_fast = false;
        m_frameStale = true;
        update();
    });
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(320, 240);
}

QColor BoardView::layerColour(int layer, int layers) {
    return Appearance::colour(Appearance::style().layer(layer, layers));
}

// ---- view ---------------------------------------------------------------------

QPointF BoardView::toScreen(Point point) const {
    return {(toMm(point.x) - m_centreX) * m_scale * side() + width() / 2.0, height() / 2.0 - (toMm(point.y) - m_centreY) * m_scale};
}

Point BoardView::toBoard(QPointF screen) const {
    return {fromMm((screen.x() - width() / 2.0) / m_scale * side() + m_centreX),
            fromMm((height() / 2.0 - screen.y()) / m_scale + m_centreY)};
}

double BoardView::pixelsToNm(double pixels) const { return pixels / m_scale * 1e6; }

// The room the letters of a text of the board take, in nanometres; null for a text of nothing but spaces.
static QRectF textRoom(const FootprintGraphic& text) {
    PlacedGraphic placed;
    placed.graphic = &text;
    placed.back = text.back;
    placed.points = {text.a};
    placed.rotation = text.rotation;
    placed.text = text.text;
    double left = 1e300, right = -1e300, low = 1e300, high = -1e300;
    for (const auto& [from, to] : placedTextStrokes(placed)) {
        for (Point p : {from, to}) {
            left = std::min(left, static_cast<double>(p.x)), right = std::max(right, static_cast<double>(p.x));
            low = std::min(low, static_cast<double>(p.y)), high = std::max(high, static_cast<double>(p.y));
        }
    }
    if (left > right) return {};
    const double edge = static_cast<double>(text.size) * 0.15;
    return QRectF(QPointF(left - edge, low - edge), QPointF(right + edge, high + edge));
}

void BoardView::fit() {
    const Board& board = m_session.board;
    if (m_3d) {
        ctrlboard::io::SceneOptions options;
        options.labels = false;
        const ctrlboard::io::Scene scene = ctrlboard::io::buildScene(board, options);
        if (!scene.triangles.empty()) {
            const ctrlboard::io::Camera fitted = ctrlboard::io::fitCamera(scene, width(), height(), m_yaw, m_pitch);
            // The view turns around the middle of what is seen.
            m_centreX = fitted.target.x;
            m_centreY = fitted.target.y;
            m_centreZ = fitted.target.z;
            m_scale = fitted.scale;
            m_autoFit = true;
            m_frameStale = true;
            update();
            return;
        }
    }
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    const auto include = [&](Vec2 lo, Vec2 hi) {
        minX = std::min(minX, lo.x);
        minY = std::min(minY, lo.y);
        maxX = std::max(maxX, hi.x);
        maxY = std::max(maxY, hi.y);
    };
    for (Point p : board.outline) {
        include(toVec(p), toVec(p));
    }
    for (const CopperItem& item : collectCopper(board)) {
        include(item.shape.min(), item.shape.max());
    }
    // What is drawn on the board itself counts too: a dimension beside the board is to be seen.
    for (const FootprintGraphic& drawing : board.drawings) {
        if (drawing.kind == FootprintGraphic::Kind::Text) {
            const QRectF room = textRoom(drawing);
            if (!room.isNull()) include({room.left(), room.top()}, {room.right(), room.bottom()});
            continue;
        }
        const double reach = drawing.kind == FootprintGraphic::Kind::Circle ? static_cast<double>(drawing.radius) : 0.0;
        if (drawing.kind == FootprintGraphic::Kind::Polygon) {
            for (Point p : drawing.points) include(toVec(p), toVec(p));
        } else {
            include({drawing.a.x - reach, drawing.a.y - reach}, {drawing.a.x + reach, drawing.a.y + reach});
            if (drawing.kind == FootprintGraphic::Kind::Line) include(toVec(drawing.b), toVec(drawing.b));
            if (drawing.kind == FootprintGraphic::Kind::Arc) {
                for (Point p : ctrlboard::core::graphicPath(drawing)) include(toVec(p), toVec(p));
            }
        }
    }
    if (minX > maxX) {
        minX = minY = 0;
        maxX = 100e6;
        maxY = 80e6;
    }
    m_centreX = (minX + maxX) / 2e6;
    m_centreY = (minY + maxY) / 2e6;
    const double w = std::max(1.0, (maxX - minX) / 1e6);
    const double h = std::max(1.0, (maxY - minY) / 1e6);
    m_scale = 0.9 * std::min(width() / w, height() / h);
    m_autoFit = true;
    update();
}

bool BoardView::zoomToSelection() {
    if (m_3d) return false;
    const Board& board = m_session.board;
    QRectF all;
    const auto include = [&](QRectF room) { all = all.isNull() ? room : all.united(room); };
    const auto point = [&](Point p) { include(QRectF(static_cast<double>(p.x), static_cast<double>(p.y), 1, 1)); };
    if (m_selection.kind == Selection::Kind::Footprint) {
        for (int index : m_group) {
            if (index >= 0 && index < static_cast<int>(board.footprints.size())) include(padBox(board.footprints[static_cast<std::size_t>(index)]).normalized());
        }
    } else if (m_selection.kind == Selection::Kind::Track && m_selection.index < static_cast<int>(board.tracks.size())) {
        point(board.tracks[static_cast<std::size_t>(m_selection.index)].a);
        point(board.tracks[static_cast<std::size_t>(m_selection.index)].b);
    } else if (m_selection.kind == Selection::Kind::Via && m_selection.index < static_cast<int>(board.vias.size())) {
        point(board.vias[static_cast<std::size_t>(m_selection.index)].position);
    } else if (m_selection.kind == Selection::Kind::Drawing && m_selection.index < static_cast<int>(board.drawings.size())) {
        const FootprintGraphic& drawing = board.drawings[static_cast<std::size_t>(m_selection.index)];
        if (drawing.kind == FootprintGraphic::Kind::Text) {
            if (const QRectF room = textRoom(drawing); !room.isNull()) include(room);
        } else {
            point(drawing.a);
            point(drawing.b);
            for (Point p : drawing.points) point(p);
        }
    }
    if (all.isNull()) return false;
    all = all.normalized();
    m_centreX = all.center().x() / 1e6;
    m_centreY = all.center().y() / 1e6;
    const double w = std::max(2.0, all.width() / 1e6 * 1.4), h = std::max(2.0, all.height() / 1e6 * 1.4);
    m_scale = std::min(400.0, std::min(width() / w, height() / h));
    m_autoFit = false;
    m_frameStale = true;
    update();
    return true;
}

void BoardView::zoomTo(Point point) {
    m_centreX = toMm(point.x);
    m_centreY = toMm(point.y);
    m_scale = std::max(m_scale, 40.0);
    m_autoFit = false;
    update();
}

void BoardView::reveal(Point point) {
    if (m_3d || rect().adjusted(20, 20, -20, -20).contains(toScreen(point).toPoint())) return;
    m_centreX = toMm(point.x);
    m_centreY = toMm(point.y);
    m_autoFit = false;
    m_frameStale = true;
    update();
}

void BoardView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    m_frameStale = true;
    if (m_autoFit) {
        fit();
    }
}

void BoardView::setNavigation(const Settings& settings) { m_nav = settings; }

BoardView::Nav BoardView::navigationFor(Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers) const {
    const Qt::KeyboardModifiers held = modifiers & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
    const auto matches = [&](const MouseBinding& binding) {
        return buttons.testFlag(binding.button) && held == Qt::KeyboardModifiers(binding.modifier);
    };
    if (matches(m_nav.rotate)) return Nav::Rotate;
    if (matches(m_nav.pan)) return Nav::Pan;
    if (matches(m_nav.zoom)) return Nav::Zoom;
    // The right button alone slides the picture, unless the settings gave it another job.
    if (buttons == Qt::RightButton && held == Qt::NoModifier) return Nav::Pan;
    return Nav::None;
}

// By how much one turn of the wheel zooms.
double BoardView::wheelFactor(int angle) const {
    const double notches = angle / 120.0 * (m_nav.invertWheel ? -1 : 1);
    return std::pow(1.0 + std::clamp(m_nav.wheelStep, 1, 100) / 100.0, notches);
}

void BoardView::wheelEvent(QWheelEvent* event) {
    // The point under the cursor stays where it is, or the middle of the view.
    m_autoFit = false;
    const QPointF anchor = m_nav.zoomToCursor ? event->position() : QPointF(width() / 2.0, height() / 2.0);
    const double from = m_zoomTarget > 0 && m_zoomTimer.isActive() ? m_zoomTarget : m_scale;
    const double target = std::clamp(from * wheelFactor(event->angleDelta().y()), 0.5, 2000.0);
    if (!smoothZoom()) {
        zoomAbout(anchor, target);
        return;
    }
    // A notch of the wheel is spread over a few pictures, so the view glides instead of jumping.
    m_zoomTarget = target;
    m_zoomAnchor = anchor;
    if (!m_zoomTimer.isActive()) {
        m_zoomTimer.start();
        zoomStep();
    }
}

// Whether a notch of the wheel glides: not where nobody looks (the tests' offscreen platform), not when
// CTRLBOARD_NO_SMOOTH_ZOOM is set.
bool BoardView::smoothZoom() {
    if (qEnvironmentVariableIsSet("CTRLBOARD_NO_SMOOTH_ZOOM")) return false;
    if (qEnvironmentVariableIsSet("CTRLBOARD_SMOOTH_ZOOM")) return true;
    return QGuiApplication::platformName() != QLatin1String("offscreen") && QGuiApplication::platformName() != QLatin1String("minimal");
}

// One picture of the glide: a good part of the way that is left, the last bit at once.
void BoardView::zoomStep() {
    if (m_zoomTarget <= 0) {
        m_zoomTimer.stop();
        return;
    }
    const double left = std::log(m_zoomTarget / m_scale);
    if (std::abs(left) < 0.01) {
        zoomAbout(m_zoomAnchor, m_zoomTarget);
        m_zoomTarget = 0;
        m_zoomTimer.stop();
        return;
    }
    zoomAbout(m_zoomAnchor, m_scale * std::exp(left * 0.45));
}

// Zooms to `scale` with the point under `anchor` staying where it is.
void BoardView::zoomAbout(QPointF anchor, double scale) {
    if (m_3d) {
        // On the plane of the screen: that works from any side, also when the board is seen on its edge.
        const Vec3 before = camera().pointAt(anchor.x(), anchor.y(), 0);
        m_scale = scale;
        const Vec3 after = camera().pointAt(anchor.x(), anchor.y(), 0);
        m_centreX += before.x - after.x;
        m_centreY += before.y - after.y;
        m_centreZ += before.z - after.z;
        m_fast = m_frameStale = true;
        m_sharpen.start();
        update();
        return;
    }
    const Point before = toBoard(anchor);
    m_scale = scale;
    const Point after = toBoard(anchor);
    m_centreX += toMm(before.x - after.x);
    m_centreY += toMm(before.y - after.y);
    m_fast = m_viewMoved = true;  // the kept picture is stretched until the wheel rests
    m_sharpen.start();
    update();
}

// ---- state --------------------------------------------------------------------

void BoardView::setTool(Tool tool) {
    if (m_tool == tool) {
        return;
    }
    routeFinish();
    if (tool == Tool::Dimension && !m_3d) {
        set3d(true);  // dimensions live in the 3D view
    }
    if (m_pairing) pairFinish();
    if (m_bundling || !m_bundleLanes.empty()) bundleFinish();
    if (m_tuning) tuneFinish(false);
    m_tool = tool;
    m_keepoutCorners.clear();
    m_drawPoints.clear();
    m_dimensionStarted = false;
    cursorStyleChanged();
    emit toolChanged();
    emit hint(tool == Tool::Tune        ? tr("Tune length: click the track to fold into a meander. The mouse sets where its bumps stand and how high (their side and distance), "
                                             "a second click keeps it, Esc drops it. The net is made as long as its length group asks, or as you set; Shift+click sets another length.") +
                                              QStringLiteral(" ") + tr("A track of a differential pair is folded together with its partner, Ctrl+click takes it alone. With pushing on, other tracks step aside.") +
                                              QStringLiteral(" ") + tr("/ changes the corners of the bumps: rounded, cut at 45°, right-angled.")
              : tool == Tool::Pair        ? tr("Differential pair: click a pad or a track end of one of its two nets, then each corner of the way; both tracks are laid side by side. "
                                             "A click on a pad of the pair ends, Backspace takes a corner back, Esc ends. "
                                             "V places a via for each of the two tracks and goes on on the other side.")
              : tool == Tool::Bundle      ? tr("Several tracks: draw a frame around the pads they start from, or click the pads one by one and then a free place.")
              : tool == Tool::Route     ? tr("Track: click a pad, a via or the end of a track to start. V places a via, Shift+V one only to the next layer, a click on a copper layer in the layers panel one to that layer, Esc ends.")
              : tool == Tool::Keepout && m_areaKind == AreaKind::Cutout ? tr("Cutout: click each corner of the hole in the board; a double-click or Enter closes it, Backspace takes a corner back, Esc ends.")
              : tool == Tool::Keepout && m_areaKind == AreaKind::Pour ? tr("Copper pour: click each corner of its outline; a double-click or Enter closes it and its window opens. Backspace takes a corner back, Esc ends.")
              : tool == Tool::Keepout && m_areaKind == AreaKind::RuleArea ? tr("Area with its own rules: click each corner; a double-click or Enter closes it, then E sets its clearance, track width and vias.")
              : tool == Tool::Keepout   ? tr("Keepout area: click each corner; a double-click or Enter closes it, Backspace takes a corner back, Esc ends. "
                                             "It keeps copper out on every layer.")
              : tool == Tool::Draw && m_drawTarget != DrawTarget::Layer && m_drawKind == DrawKind::Rect ? tr("Rectangle: click one corner, then the opposite one. Its size is written beside the mouse; type a number to set it exactly. Esc ends.")
              : tool == Tool::Draw && m_drawTarget != DrawTarget::Layer && m_drawKind == DrawKind::Circle ? tr("Circle: click its middle, then its edge. Its diameter is written beside the mouse; type a number to set it exactly. Esc ends.")
              : tool == Tool::Draw && m_drawTarget != DrawTarget::Layer ? tr("Own shape: click each corner; a click on the first one, Enter or a double-click closes it. Type a number for the exact length of a side. Backspace takes a corner back, Esc ends.")
              : tool == Tool::Draw && m_drawKind == DrawKind::Dimension ? tr("Dimension on a layer: click the two points to measure between, then where the dimension line goes. An end put on a pad or on a corner of the board follows it. Esc ends.")
              : tool == Tool::Draw && m_drawKind == DrawKind::Arc ? tr("Arc on a layer: click its start, its end, then a point it passes. Esc ends.")
              : tool == Tool::Draw && m_drawKind == DrawKind::Polygon ? tr("Polygon on a layer: click each corner; a click on the first one, Enter or a double-click closes it, Backspace takes a corner back, Esc ends.")
              : tool == Tool::Draw && m_drawKind == DrawKind::Text ? tr("Text on a layer: click where it goes, then write it. Esc ends.")
              : tool == Tool::Draw && m_drawKind == DrawKind::Line ? tr("Line on a layer: click the start, then each corner; a double-click or Esc ends it.")
              : tool == Tool::Draw ? tr("Drawing on a layer: click the first point (a corner, or the middle of a circle), then the second. Esc ends.")
              : tool == Tool::Dimension ? tr("Dimension: click the first thing (a part, the enclosure or the board) near the edge to measure from. "
                                             "Hold Shift for a height.")
                                        : QString());
    update();
}

bool BoardView::layerVisible(int layer) const {
    return layer < 0 || layer >= static_cast<int>(m_hidden.size()) || !m_hidden[layer];
}

// Every drawing layer has a row of its own, as in KiCad; those that exist on both sides have two.
const std::vector<BoardView::DrawRow>& BoardView::drawRows() {
    static const std::vector<DrawRow> rows = {
        {DrawLayer::Silkscreen, false, false},  {DrawLayer::Silkscreen, true, false},  {DrawLayer::Fabrication, false, false},
        {DrawLayer::Fabrication, true, false},  {DrawLayer::Courtyard, false, false},  {DrawLayer::Courtyard, true, false},
        {DrawLayer::Adhesive, false, false},    {DrawLayer::Adhesive, true, false},    {DrawLayer::Paste, false, false},
        {DrawLayer::Paste, true, false},        {DrawLayer::Mask, false, false},       {DrawLayer::Mask, true, false},
        {DrawLayer::Drawings, false, false},    {DrawLayer::Comments, false, false},   {DrawLayer::Eco1, false, false},
        {DrawLayer::Eco2, false, false},        {DrawLayer::Edge, false, false},       {DrawLayer::Margin, false, false}};
    return rows;
}

QString BoardView::drawRowName(const DrawRow& row) { return QString::fromStdString(drawLayerName(row.layer, row.back)); }

QColor BoardView::drawRowColour(const DrawRow& row) {
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    switch (row.layer) {
        case DrawLayer::Silkscreen: return Appearance::colour(row.back ? style.silkBack : style.silk);
        case DrawLayer::Fabrication: return Appearance::colour(style.fab);
        case DrawLayer::Courtyard: return Appearance::colour(style.courtyard);
        case DrawLayer::Adhesive: return row.back ? QColor(0x3a, 0x55, 0xd8) : QColor(0xb4, 0x55, 0xe0);
        case DrawLayer::Paste: return row.back ? QColor(0x7f, 0xb5, 0xc0) : QColor(0xc9, 0xb8, 0xa0);
        case DrawLayer::Mask: return row.back ? QColor(0x2f, 0xa8, 0xa0) : QColor(0xc2, 0x4b, 0xd0);
        case DrawLayer::Comments: return QColor(0x5a, 0x8f, 0xd6);
        case DrawLayer::Eco1: return QColor(0x54, 0xc2, 0x6a);
        case DrawLayer::Eco2: return QColor(0xd6, 0xcf, 0x54);
        case DrawLayer::Edge: return QColor(0xe6, 0xe0, 0x4a);
        case DrawLayer::Margin: return QColor(0xe0, 0x55, 0xe0);
        default: return Appearance::colour(style.drawing);
    }
}

bool BoardView::drawRowVisible(int row) const {
    if (row < 0 || row >= static_cast<int>(drawRows().size())) {
        return true;
    }
    if (row >= static_cast<int>(m_hiddenDrawRows.size())) {
        // Not switched by hand yet: glue, paste and mask openings are off, they cover the pads.
        const DrawLayer layer = drawRows()[static_cast<std::size_t>(row)].layer;
        return layer != DrawLayer::Adhesive && layer != DrawLayer::Paste && layer != DrawLayer::Mask;
    }
    return !m_hiddenDrawRows[static_cast<std::size_t>(row)];
}

void BoardView::setDrawRowVisible(int row, bool visible) {
    if (row < 0 || row >= static_cast<int>(drawRows().size())) {
        return;
    }
    if (m_hiddenDrawRows.size() < drawRows().size()) {
        std::vector<bool> hidden;
        for (int i = 0; i < static_cast<int>(drawRows().size()); ++i) hidden.push_back(!drawRowVisible(i));
        m_hiddenDrawRows = hidden;
    }
    m_hiddenDrawRows[static_cast<std::size_t>(row)] = !visible;
    update();
}

// Whether the layer a drawing of a footprint is on is switched on.
bool BoardView::graphicVisible(const PlacedGraphic& placed) const {
    const std::vector<DrawRow>& rows = drawRows();
    int other = -1;
    for (std::size_t row = 0; row < rows.size(); ++row) {
        if (rows[row].other) {
            other = static_cast<int>(row);
        } else if (rows[row].layer == placed.graphic->layer && rows[row].back == placed.back) {
            return drawRowVisible(static_cast<int>(row));
        }
    }
    return drawRowVisible(other);
}

void BoardView::setLayerVisible(int layer, bool visible) {
    if (layer >= static_cast<int>(m_hidden.size())) {
        m_hidden.resize(layer + 1, false);
    }
    m_hidden[layer] = !visible;
    update();
}

void BoardView::setActiveLayer(int layer) {
    layer = std::clamp(layer, 0, std::max(0, m_session.board.copperLayers - 1));
    if (layer != m_activeLayer) {
        m_activeLayer = layer;
        emit activeLayerChanged();
        update();
    }
}

void BoardView::select(Selection selection) {
    if (selection.kind != m_selection.kind || selection.index != m_selection.index) {
        m_sceneStale = m_frameStale = true;
    }
    m_selection = selection;
    m_group.clear();
    m_trackSet.clear();
    m_viaSet.clear();
    if (selection.kind == Selection::Kind::Track) m_trackSet.push_back(selection.index);
    if (selection.kind == Selection::Kind::Via) m_viaSet.push_back(selection.index);
    if (selection.kind == Selection::Kind::Footprint) {
        m_group.push_back(selection.index);
    }
    emit selectionChanged();
    update();
}

// The tracks and vias selected together. The set is kept only while the selection is one of them: a track or
// via selected some other way (a new track, a drag) stands alone.
void BoardView::trueUpCopperSet() {
    const bool track = m_selection.kind == Selection::Kind::Track, via = m_selection.kind == Selection::Kind::Via;
    const std::vector<int>& own = track ? m_trackSet : m_viaSet;
    if ((!track && !via) || std::find(own.begin(), own.end(), m_selection.index) == own.end()) {
        m_trackSet.clear();
        m_viaSet.clear();
        if (track) m_trackSet.push_back(m_selection.index);
        if (via) m_viaSet.push_back(m_selection.index);
    }
    const auto valid = [](std::vector<int>& set, std::size_t size) {
        set.erase(std::remove_if(set.begin(), set.end(), [&](int i) { return i < 0 || i >= static_cast<int>(size); }), set.end());
    };
    valid(m_trackSet, m_session.board.tracks.size());
    valid(m_viaSet, m_session.board.vias.size());
}

bool BoardView::selectConnection() {
    trueUpCopperSet();
    const Board& board = m_session.board;
    if (m_trackSet.empty() && m_viaSet.empty()) return false;
    std::vector<char> tracks(board.tracks.size(), 0), vias(board.vias.size(), 0);
    std::vector<std::pair<bool, int>> todo;  // (is a via, index)
    for (int t : m_trackSet) if (t < static_cast<int>(tracks.size())) tracks[t] = 1, todo.push_back({false, t});
    for (int v : m_viaSet) if (v < static_cast<int>(vias.size())) vias[v] = 1, todo.push_back({true, v});
    if (todo.empty()) return false;
    // Copper joins end on end on one layer, and through a via on every layer; it goes no further than the net.
    while (!todo.empty()) {
        const auto [isVia, index] = todo.back();
        todo.pop_back();
        const int net = isVia ? board.vias[index].net : board.tracks[index].net;
        std::vector<std::pair<Point, int>> ends;  // the point and its layer (-1: every layer)
        if (isVia) ends.push_back({board.vias[index].position, -1});
        else ends.push_back({board.tracks[index].a, board.tracks[index].layer}), ends.push_back({board.tracks[index].b, board.tracks[index].layer});
        for (const auto& [at, layer] : ends) {
            for (std::size_t t = 0; t < board.tracks.size(); ++t) {
                const Track& track = board.tracks[t];
                if (tracks[t] || track.net != net || (layer >= 0 && track.layer != layer) || !(track.a == at || track.b == at)) continue;
                tracks[t] = 1;
                todo.push_back({false, static_cast<int>(t)});
            }
            for (std::size_t v = 0; v < board.vias.size(); ++v) {
                if (vias[v] || board.vias[v].net != net || !(board.vias[v].position == at)) continue;
                vias[v] = 1;
                todo.push_back({true, static_cast<int>(v)});
            }
        }
    }
    const auto keepFirst = [](std::vector<int>& set, const std::vector<char>& taken) {
        const int first = set.empty() ? -1 : set.front();
        set.clear();
        if (first >= 0) set.push_back(first);
        for (int i = 0; i < static_cast<int>(taken.size()); ++i) if (taken[i] && i != first) set.push_back(i);
    };
    keepFirst(m_trackSet, tracks);
    keepFirst(m_viaSet, vias);
    m_sceneStale = m_frameStale = true;
    emit selectionChanged();
    update();
    return true;
}

void BoardView::selectFootprints(std::vector<int> indices) {
    m_trackSet.clear();
    m_viaSet.clear();
    const int count = static_cast<int>(m_session.board.footprints.size());
    std::vector<int> group;
    for (int index : indices) {
        if (index >= 0 && index < count && std::find(group.begin(), group.end(), index) == group.end()) {
            group.push_back(index);
        }
    }
    m_selection = group.empty() ? Selection{} : Selection{Selection::Kind::Footprint, group.front()};
    m_group = std::move(group);
    m_sceneStale = m_frameStale = true;
    emit selectionChanged();
    update();
}

void BoardView::alignSelected(Align align) {
    if (m_group.size() < 2) {
        return;
    }
    m_session.checkpoint();
    alignFootprints(m_session.board, m_group, align);
    emit selectionChanged();
    finishEdit();
}

void BoardView::distributeSelected(bool horizontal) {
    if (m_group.size() < 3) {
        return;
    }
    m_session.checkpoint();
    distributeFootprints(m_session.board, m_group, horizontal);
    emit selectionChanged();
    finishEdit();
}

void BoardView::toggleLockSelected() {
    Board& board = m_session.board;
    // Several tracks and vias: anything unlocked among them, lock all; all locked, unlock all.
    trueUpCopperSet();
    if (m_trackSet.size() + m_viaSet.size() > 1) {
        bool lock = false;
        for (int t : m_trackSet) lock = lock || (t < static_cast<int>(board.tracks.size()) && !board.tracks[t].locked);
        for (int v : m_viaSet) lock = lock || (v < static_cast<int>(board.vias.size()) && !board.vias[v].locked);
        m_session.checkpoint();
        for (int t : m_trackSet) if (t < static_cast<int>(board.tracks.size())) board.tracks[t].locked = lock;
        for (int v : m_viaSet) if (v < static_cast<int>(board.vias.size())) board.vias[v].locked = lock;
        emit selectionChanged();
        finishEdit();
        return;
    }
    // A track or a via: locked, it is not deleted here and stays when the board is unrouted.
    if (m_selection.kind == Selection::Kind::Track && m_selection.index < static_cast<int>(board.tracks.size())) {
        m_session.checkpoint();
        board.tracks[m_selection.index].locked = !board.tracks[m_selection.index].locked;
        emit selectionChanged();
        finishEdit();
        return;
    }
    if (m_selection.kind == Selection::Kind::Via && m_selection.index < static_cast<int>(board.vias.size())) {
        m_session.checkpoint();
        board.vias[m_selection.index].locked = !board.vias[m_selection.index].locked;
        emit selectionChanged();
        finishEdit();
        return;
    }
    if (m_group.empty()) {
        return;
    }
    // Anything unlocked among them: lock all. All locked: unlock all.
    const bool lock = std::any_of(m_group.begin(), m_group.end(), [&](int index) { return !board.footprints[index].locked; });
    m_session.checkpoint();
    for (int index : m_group) {
        board.footprints[index].locked = lock;
    }
    emit selectionChanged();
    finishEdit();
}

void BoardView::arraySelected(int columns, int rows, double dxMm, double dyMm) {
    if (m_selection.kind != Selection::Kind::Footprint) {
        return;
    }
    m_session.checkpoint();
    std::vector<int> made = arrayFootprint(m_session.board, m_selection.index, columns, rows, fromMm(dxMm), fromMm(dyMm));
    made.insert(made.begin(), m_selection.index);
    finishEdit();
    selectFootprints(made);
}

void BoardView::setHighlightedNet(int net) {
    m_highlightedNet = net;
    update();
}

void BoardView::setMarkedPad(int footprint, const std::string& name) {
    if (m_markedPad == std::pair{footprint, name}) return;
    m_markedPad = {footprint, name};
    update();
}

void BoardView::setMarkers(std::vector<Point> markers) {
    m_markers = std::move(markers);
    update();
}

void BoardView::boardChanged() {
    const Board& board = m_session.board;
    const int count = m_selection.kind == Selection::Kind::Footprint ? static_cast<int>(board.footprints.size())
                      : m_selection.kind == Selection::Kind::Track   ? static_cast<int>(board.tracks.size())
                      : m_selection.kind == Selection::Kind::Via     ? static_cast<int>(board.vias.size())
                      : m_selection.kind == Selection::Kind::Part    ? static_cast<int>(board.parts.size())
                      : m_selection.kind == Selection::Kind::Dimension ? static_cast<int>(board.dimensions.size())
                      : m_selection.kind == Selection::Kind::Keepout ? static_cast<int>(board.keepouts.size())
                      : m_selection.kind == Selection::Kind::Drawing ? static_cast<int>(board.drawings.size())
                      : m_selection.kind == Selection::Kind::Cutout  ? static_cast<int>(board.cutouts.size())
                      : m_selection.kind == Selection::Kind::RuleArea ? static_cast<int>(board.ruleAreas.size())
                      : m_selection.kind == Selection::Kind::Zone    ? static_cast<int>(board.zones.size())
                      : m_selection.kind == Selection::Kind::Outline ? (board.outline.size() >= 3 ? 1 : 0)
                                                                     : 0;
    m_sceneStale = m_frameStale = true;
    const std::size_t before = m_group.size();
    m_group.erase(std::remove_if(m_group.begin(), m_group.end(), [&](int index) { return index >= static_cast<int>(board.footprints.size()); }),
                  m_group.end());
    if (m_selection.index >= count) {
        m_selection = {};
        m_group.clear();
        emit selectionChanged();
    } else if (m_group.size() != before) {
        emit selectionChanged();
    }
    if (m_highlightedNet >= static_cast<int>(board.nets.size())) {
        m_highlightedNet = 0;
    }
    if (m_activeLayer >= board.copperLayers) {
        m_activeLayer = 0;
        emit activeLayerChanged();
    }
    if (m_routing && m_routeNet >= static_cast<int>(board.nets.size())) {
        m_routing = false;
    }
    update();
}

void BoardView::finishEdit() {
    dropBrokenDimensions(m_session.board);
    if (m_session.board.teardrops) {
        m_session.teardropsFor = 0;   // laid anew by notify(), which pours the copper after them: once is enough
    } else if (!m_session.board.zones.empty()) {
        fillZones(m_session.board);
    }
    m_session.notify();
}

// ---- picking ------------------------------------------------------------------

// Everything under the point, the one a click takes first: pads (their part), vias, tracks (on the active layer
// first), bodies of parts, drawings, then the edges of areas and cutouts.
std::vector<BoardView::Selection> BoardView::hitsAt(Point point) const {
    std::vector<Selection> hits;
    const auto take = [&](Selection::Kind kind, int index) {
        if (m_unpickable.count(kind)) return;  // left out by the selection filter
        for (const Selection& had : hits) if (had.kind == kind && had.index == index) return;
        hits.push_back({kind, index});
    };
    const Board& board = m_session.board;
    const Vec2 p = toVec(point);
    const double reach = pixelsToNm(4);

    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        for (const Pad& pad : footprint.pads) {
            if (layerVisible(padLayer(board, footprint, pad)) && distance(p, padShape(footprint, pad)) <= reach) {
                take(Selection::Kind::Footprint, static_cast<int>(f));
                break;
            }
        }
    }
    for (std::size_t v = 0; v < board.vias.size(); ++v) {
        const Vec2 centre = toVec(board.vias[v].position);
        if (std::hypot(p.x - centre.x, p.y - centre.y) <= static_cast<double>(board.vias[v].diameter) / 2 + reach) {
            take(Selection::Kind::Via, static_cast<int>(v));
        }
    }
    // A track on the active layer comes before one below it.
    for (const bool active : {true, false}) {
        for (std::size_t t = 0; t < board.tracks.size(); ++t) {
            const Track& track = board.tracks[t];
            if ((track.layer == m_activeLayer) == active && layerVisible(track.layer) &&
                trackDistance(p, track) <= static_cast<double>(track.width) / 2 + reach) {
                take(Selection::Kind::Track, static_cast<int>(t));
            }
        }
    }
    // By its body: only on a side that is shown, as KiCad (a part under the board is not taken from above).
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const bool front = board.footprints[f].side == Side::Front;
        if (layerVisible(front ? 0 : board.copperLayers - 1) && padBox(board.footprints[f]).contains(QPointF(p.x, p.y))) {
            take(Selection::Kind::Footprint, static_cast<int>(f));
        }
    }
    // What is drawn on the board itself: a line, a circle or a polygon by its stroke, a text by its letters.
    for (std::size_t d = 0; d < board.drawings.size(); ++d) {
        const FootprintGraphic& drawing = board.drawings[d];
        const double near = reach + static_cast<double>(drawing.width) / 2;
        bool on = false;
        if (drawing.kind == FootprintGraphic::Kind::Line) {
            on = pointSegmentDistance(p, toVec(drawing.a), toVec(drawing.b)) <= near;
        } else if (drawing.kind == FootprintGraphic::Kind::Arc) {
            const std::vector<Point> path = ctrlboard::core::graphicPath(drawing);
            for (std::size_t i = 1; i < path.size() && !on; ++i) on = pointSegmentDistance(p, toVec(path[i - 1]), toVec(path[i])) <= near;
        } else if (drawing.kind == FootprintGraphic::Kind::Circle) {
            const double away = std::hypot(p.x - static_cast<double>(drawing.a.x), p.y - static_cast<double>(drawing.a.y));
            on = drawing.filled ? away <= static_cast<double>(drawing.radius) + near : std::abs(away - static_cast<double>(drawing.radius)) <= near;
        } else if (drawing.kind == FootprintGraphic::Kind::Polygon) {
            for (std::size_t i = 0; i < drawing.points.size() && !on; ++i) {
                on = pointSegmentDistance(p, toVec(drawing.points[i]), toVec(drawing.points[(i + 1) % drawing.points.size()])) <= near;
            }
        } else {
            PlacedGraphic placed;
            placed.graphic = &drawing;
            placed.back = drawing.back;
            placed.points = {drawing.a};
            placed.rotation = drawing.rotation;
            placed.text = drawing.text;
            for (const auto& [from, to] : placedTextStrokes(placed)) {
                on = on || pointSegmentDistance(p, toVec(from), toVec(to)) <= reach + static_cast<double>(drawing.size) / 4;
            }
        }
        if (on) take(Selection::Kind::Drawing, static_cast<int>(d));
    }
    // A keepout area is taken by its edge, so that what lies inside it can still be picked.
    for (std::size_t k = 0; k < board.keepouts.size(); ++k) {
        const std::vector<Point>& outline = board.keepouts[k].outline;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            if (pointSegmentDistance(p, toVec(outline[i]), toVec(outline[(i + 1) % outline.size()])) <= reach) {
                take(Selection::Kind::Keepout, static_cast<int>(k));
                break;
            }
        }
    }
    // Poured copper with an outline of its own, by its edge, on a layer that is shown.
    for (std::size_t k = 0; k < board.zones.size(); ++k) {
        const std::vector<Point>& outline = board.zones[k].outline;
        if (outline.size() < 3 || !layerVisible(board.zones[k].layer)) continue;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            if (pointSegmentDistance(p, toVec(outline[i]), toVec(outline[(i + 1) % outline.size()])) <= reach) {
                take(Selection::Kind::Zone, static_cast<int>(k));
                break;
            }
        }
    }
    // The same for areas with rules of their own and for holes cut out of the board.
    for (std::size_t k = 0; k < board.ruleAreas.size(); ++k) {
        const std::vector<Point>& outline = board.ruleAreas[k].outline;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            if (pointSegmentDistance(p, toVec(outline[i]), toVec(outline[(i + 1) % outline.size()])) <= reach) {
                take(Selection::Kind::RuleArea, static_cast<int>(k));
                break;
            }
        }
    }
    for (std::size_t k = 0; k < board.cutouts.size(); ++k) {
        const std::vector<Point>& outline = board.cutouts[k];
        for (std::size_t i = 0; i < outline.size(); ++i) {
            if (pointSegmentDistance(p, toVec(outline[i]), toVec(outline[(i + 1) % outline.size()])) <= reach) {
                take(Selection::Kind::Cutout, static_cast<int>(k));
                break;
            }
        }
    }
    for (std::size_t i = 0; i < board.outline.size(); ++i) {
        if (pointSegmentDistance(p, toVec(board.outline[i]), toVec(board.outline[(i + 1) % board.outline.size()])) <= reach) {
            take(Selection::Kind::Outline, 0);
            break;
        }
    }
    return hits;
}

void BoardView::setPickable(Selection::Kind kind, bool pickable) {
    if (pickable) m_unpickable.erase(kind);
    else m_unpickable.insert(kind);
    if (!pickable && m_selection.kind == kind) select({});
}

QString BoardView::describe(Selection item) const {
    const Board& board = m_session.board;
    const auto net = [&](int index) { return index >= 0 && index < static_cast<int>(board.nets.size()) ? QString::fromStdString(board.nets[static_cast<std::size_t>(index)].name) : QString(); };
    const auto i = static_cast<std::size_t>(item.index);
    switch (item.kind) {
        case Selection::Kind::Footprint: return tr("Part %1 (%2)").arg(QString::fromStdString(board.footprints[i].reference), QString::fromStdString(board.footprints[i].name));
        case Selection::Kind::Track: return tr("Track %1 on %2").arg(net(board.tracks[i].net), QString::fromStdString(board.layerName(board.tracks[i].layer)));
        case Selection::Kind::Via: return tr("Via %1").arg(net(board.vias[i].net));
        case Selection::Kind::Drawing: return board.drawings[i].text.empty() ? tr("Drawing") : tr("Text \"%1\"").arg(QString::fromStdString(board.drawings[i].text));
        case Selection::Kind::Keepout: return tr("Keepout area");
        case Selection::Kind::RuleArea: return tr("Rule area");
        case Selection::Kind::Zone: return board.zones[i].name.empty() ? tr("Copper pour %1 on %2").arg(net(board.zones[i].net), QString::fromStdString(board.layerName(board.zones[i].layer)))
                                                                       : tr("Copper pour %1").arg(QString::fromStdString(board.zones[i].name));
        case Selection::Kind::Cutout: return tr("Cutout");
        case Selection::Kind::Outline: return tr("Outline of the board");
        default: return QString();
    }
}

BoardView::Selection BoardView::clarify(const std::vector<Selection>& choices, QPoint where) {
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("clarify"));
    menu.addSection(tr("Select"));
    std::vector<QAction*> rows;
    for (const Selection& choice : choices) rows.push_back(menu.addAction(describe(choice)));
    // Pointing at a row shows which one it is.
    for (std::size_t r = 0; r < rows.size(); ++r) {
        connect(rows[r], &QAction::hovered, this, [this, choice = choices[r]] {
            m_hoverPick = choice;
            m_frameStale = true;
            update();
        });
    }
    QAction* chosen = menu.exec(where);
    m_hoverPick = {};
    m_frameStale = true;
    update();
    for (std::size_t r = 0; r < rows.size(); ++r) if (rows[r] == chosen) return choices[r];
    return {};
}

BoardView::Selection BoardView::hit(Point point) const {
    const std::vector<Selection> hits = hitsAt(point);
    return hits.empty() ? Selection{} : hits.front();
}

BoardView::Anchor BoardView::anchorAt(Point point) const {
    const Board& board = m_session.board;
    const Vec2 p = toVec(point);
    const double reach = pixelsToNm(6);
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.type != PadType::Mechanical && distance(p, padShape(footprint, pad)) <= reach) {
                return {true, padPosition(footprint, pad), pad.net, padLayer(board, footprint, pad)};
            }
        }
    }
    for (const Via& via : board.vias) {
        const Vec2 centre = toVec(via.position);
        if (std::hypot(p.x - centre.x, p.y - centre.y) <= static_cast<double>(via.diameter) / 2 + reach) {
            return {true, via.position, via.net, -1};
        }
    }
    for (const Track& track : board.tracks) {
        for (Point end : {track.a, track.b}) {
            const Vec2 e = toVec(end);
            if (layerVisible(track.layer) && std::hypot(p.x - e.x, p.y - e.y) <= static_cast<double>(track.width) / 2 + reach) {
                return {true, end, track.net, track.layer};
            }
        }
    }
    return {};
}

int BoardView::giveNetToPadAt(Point point, int net) {
    Board& board = m_session.board;
    const Vec2 p = toVec(point);
    const double reach = pixelsToNm(6);
    for (Footprint& footprint : board.footprints) {
        for (Pad& pad : footprint.pads) {
            if (pad.type == PadType::Mechanical || distance(p, padShape(footprint, pad)) > reach) continue;
            if (pad.net > 0) return 0;   // the first pad under the point has a net: it is the one anchorAt finds
            if (net <= 0) {
                // Named as KiCad names a net that has no name: after the part and its pad.
                const std::string base = "Net-(" + footprint.reference + "-Pad" + pad.name + ")";
                std::string name = base;
                for (int n = 2; board.findNet(name) > 0; ++n) name = base + "_" + std::to_string(n);
                net = board.addNet(name);
            }
            pad.net = net;
            return net;
        }
    }
    return 0;
}

Point BoardView::snapped(Point point) const {
    // The grid runs through the board's grid origin.
    const double step = static_cast<double>(m_grid);
    const Point o = m_session.board.gridOrigin;
    return {o.x + static_cast<Coord>(std::llround(static_cast<double>(point.x - o.x) / step) * step),
            o.y + static_cast<Coord>(std::llround(static_cast<double>(point.y - o.y) / step) * step)};
}

void BoardView::setGridOriginAtCursor(bool reset) {
    m_session.checkpoint();
    m_session.board.gridOrigin = reset ? Point{} : toBoard(rect().contains(m_mouseAt) ? m_mouseAt : rect().center());
    m_session.notify();
}

// Where a click of a drawing tool lands, as KiCad's grid helper decides: on a point of something near (a pad,
// a corner of the outline, the end of a track or drawing) when there is one within a few pixels, else on the
// grid; a line or polygon goes on from its last point at 0, 45 or 90 degrees unless Ctrl is held.
Point BoardView::drawPoint(Point cursor, bool freeAngle) const {
    const Point onGrid = snapped(cursor);
    // The corners drawn so far: a click on the first one closes a polygon.
    const double reach = m_scale > 0 ? 8.0 / m_scale * 1e6 : 0;
    for (Point corner : m_drawPoints) {
        if (std::hypot(static_cast<double>(corner.x - cursor.x), static_cast<double>(corner.y - cursor.y)) < reach) return corner;
    }
    bool landed = false;
    const Point found = caught(cursor, &landed);
    if (landed || !(found == onGrid)) return found;   // something there to land on, also when it lies on the grid
    if (m_drawKind == DrawKind::Dimension && m_drawPoints.size() >= 2) return onGrid;   // the height of a dimension
    const bool angled = (m_drawKind == DrawKind::Line || m_drawKind == DrawKind::Polygon) && !m_drawPoints.empty() && !freeAngle;
    if (!angled) return onGrid;
    // Along the nearest of the eight directions, its end on the grid where the direction meets it.
    const Point from = m_drawPoints.back();
    const double dx = static_cast<double>(onGrid.x - from.x), dy = static_cast<double>(onGrid.y - from.y);
    if (std::abs(dx) >= 2 * std::abs(dy)) return {onGrid.x, from.y};
    if (std::abs(dy) >= 2 * std::abs(dx)) return {from.x, onGrid.y};
    const double span = std::max(std::abs(dx), std::abs(dy));
    const double step = static_cast<double>(m_grid);
    const Coord along = static_cast<Coord>(std::llround(span / step) * step);
    return {from.x + (dx < 0 ? -along : along), from.y + (dy < 0 ? -along : along)};
}

Point BoardView::caught(Point point, bool* landed) const {
    const Board& board = m_session.board;
    // Eight pixels of the window, in nanometres.
    const double reach = m_scale > 0 ? 8.0 / m_scale * 1e6 : 0;
    double nearest = reach;
    Point best = snapped(point);
    const auto offer = [&](Point candidate) {
        const double away = std::hypot(static_cast<double>(candidate.x - point.x), static_cast<double>(candidate.y - point.y));
        if (away < nearest) {
            nearest = away;
            best = candidate;
            if (landed) *landed = true;
        }
    };
    for (Point corner : board.outline) offer(corner);
    for (const std::vector<Point>& cutout : board.cutouts) {
        for (Point corner : cutout) offer(corner);
    }
    for (const ctrlboard::core::Via& via : board.vias) offer(via.position);
    // The ends of tracks and of the drawings of the board, the corners of its polygons.
    for (const ctrlboard::core::Track& track : board.tracks) {
        offer(track.a);
        offer(track.b);
    }
    for (const FootprintGraphic& drawing : board.drawings) {
        if (drawing.kind == FootprintGraphic::Kind::Polygon) {
            for (Point corner : drawing.points) offer(corner);
        } else {
            offer(drawing.a);
            if (drawing.kind == FootprintGraphic::Kind::Circle) {
                // Its four outermost points, to measure across it.
                for (const auto& [x, y] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{-1, 0}, std::pair{0, -1}}) {
                    offer({drawing.a.x + x * drawing.radius, drawing.a.y + y * drawing.radius});
                }
            } else if (drawing.kind != FootprintGraphic::Kind::Text) {
                offer(drawing.b);
            }
        }
    }
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            offer(ctrlboard::core::padPosition(footprint, pad));
            const Shape shape = padShape(footprint, pad);
            const Vec2 low = shape.min(), high = shape.max();
            for (const Vec2& corner : {Vec2{low.x, low.y}, Vec2{high.x, low.y}, Vec2{high.x, high.y}, Vec2{low.x, high.y}}) {
                offer({static_cast<Coord>(std::llround(corner.x)), static_cast<Coord>(std::llround(corner.y))});
            }
        }
    }
    return best;
}

const std::vector<Coord>& BoardView::grids() {
    static const std::vector<Coord> list = {5'080'000, 2'540'000, 1'270'000, 1'000'000, 635'000, 500'000, 254'000, 250'000,
                                            127'000,   100'000,   50'000,    25'000,    10'000};
    return list;
}

void BoardView::setGrid(Coord grid) {
    if (grid > 0) {
        m_grid = grid;
        update();
    }
}

void BoardView::setGridVisible(bool visible) {
    m_gridVisible = visible;
    update();
}

namespace {

// The long axis of a pad on the board, (0, 0) for a pad about as wide as high.
Vec2 longAxis(const Footprint& footprint, const Pad& pad, double* half) {
    const double w = static_cast<double>(pad.width), h = static_cast<double>(pad.height);
    if (half) *half = std::max(w, h) / 2;
    if (std::max(w, h) < 1.2 * std::min(w, h)) return {0, 0};
    // Where a point on that axis of the pad comes to lie on the board: the turns and the side of the part are in it.
    const double angle = pad.rotation * 3.14159265358979323846 / 180 + (h > w ? 3.14159265358979323846 / 2 : 0);
    Pad further = pad;
    further.offset.x += static_cast<Coord>(std::llround(1e6 * std::cos(angle)));
    further.offset.y += static_cast<Coord>(std::llround(1e6 * std::sin(angle)));
    const Point a = padPosition(footprint, pad), b = padPosition(footprint, further);
    const double x = static_cast<double>(b.x - a.x), y = static_cast<double>(b.y - a.y), l = std::hypot(x, y);
    return l > 0 ? Vec2{x / l, y / l} : Vec2{0, 0};
}

}  // namespace

BoardView::RouteTarget BoardView::routeTarget(Point cursor) const {
    const Board& board = m_session.board;
    const Vec2 p = toVec(cursor);
    const double reach = pixelsToNm(6);
    RouteTarget target;
    // Copper of the net under the cursor, on the layer of the track: the pad whose middle is nearest, a via, the
    // end of a track, any point along one. Not the corner the track is being drawn from.
    double nearest = 1e300;
    const auto land = [&](Point at, double away, int footprint, int pad) {
        if (away >= nearest || at == m_routeLast) return;
        nearest = away;
        target.point = at;
        target.landing = true;
        target.footprint = footprint;
        target.pad = pad;
    };
    const auto offBy = [&](Point at) { return std::hypot(p.x - static_cast<double>(at.x), p.y - static_cast<double>(at.y)); };
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        for (std::size_t i = 0; i < footprint.pads.size(); ++i) {
            const Pad& pad = footprint.pads[i];
            if (pad.net != m_routeNet || pad.type == PadType::Mechanical) continue;
            const int layer = padLayer(board, footprint, pad);
            if (layer >= 0 && layer != m_activeLayer) continue;
            const Point at = padPosition(footprint, pad);
            if (distance(p, padShape(footprint, pad)) <= reach) land(at, offBy(at), static_cast<int>(f), static_cast<int>(i));
        }
    }
    if (!target.landing) {
        for (const Via& via : board.vias) {
            if (via.net == m_routeNet && viaOnLayer(board, via, m_activeLayer) && offBy(via.position) <= static_cast<double>(via.diameter) / 2 + reach) land(via.position, offBy(via.position), -1, -1);
        }
    }
    if (!target.landing) {
        // What was there before this track was begun: its own pieces are no place to end on.
        const std::vector<Track>& laid = m_routeSteps.empty() ? board.tracks : m_routeSteps.front().tracks;
        for (const Track& track : laid) {
            if (track.net != m_routeNet || track.layer != m_activeLayer) continue;
            for (Point end : {track.a, track.b}) {
                if (offBy(end) <= static_cast<double>(track.width) / 2 + reach) land(end, offBy(end), -1, -1);
            }
        }
        if (!target.landing) {
            for (const Track& track : laid) {
                if (track.net != m_routeNet || track.layer != m_activeLayer || track.bow != 0 || track.a == m_routeLast || track.b == m_routeLast) continue;
                const Vec2 a = toVec(track.a), b = toVec(track.b);
                const double length = std::hypot(b.x - a.x, b.y - a.y);
                if (length < 1) continue;
                const double along = ((p.x - a.x) * (b.x - a.x) + (p.y - a.y) * (b.y - a.y)) / length;
                if (along <= 0 || along >= length) continue;
                const Point on{static_cast<Coord>(std::llround(a.x + (b.x - a.x) * along / length)), static_cast<Coord>(std::llround(a.y + (b.y - a.y) * along / length))};
                if (offBy(on) <= static_cast<double>(track.width) / 2 + reach / 2) land(on, offBy(on), -1, -1);
            }
        }
    }
    if (target.landing) return target;

    const bool free = QGuiApplication::keyboardModifiers().testFlag(Qt::ControlModifier);   // as KiCad: Ctrl leaves the grid
    target.point = free ? cursor : snapped(cursor);
    if (free) return target;
    // In line with the last corner (level, upright or at 45 degrees), so that a straight track needs no aim; and
    // with the pads of the net near by, so that the next piece runs straight into one.
    double bestX = reach, bestY = reach;
    Point alignedX{}, alignedY{};
    bool hasX = false, hasY = false;
    const auto line = [&](Point at) {
        const double x = std::abs(p.x - static_cast<double>(at.x)), y = std::abs(p.y - static_cast<double>(at.y));
        if (x < bestX) bestX = x, alignedX = at, hasX = true;
        if (y < bestY) bestY = y, alignedY = at, hasY = true;
    };
    line(m_routeLast);
    const double near = std::min(pixelsToNm(400), 20e6);
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.net != m_routeNet || pad.type == PadType::Mechanical) continue;
            const Point at = padPosition(footprint, pad);
            if (offBy(at) <= near) line(at);
        }
    }
    for (const Via& via : board.vias) {
        if (via.net == m_routeNet && offBy(via.position) <= near) line(via.position);
    }
    if (hasX) target.point.x = alignedX.x, target.aligned.push_back(alignedX);
    if (hasY) target.point.y = alignedY.y, target.aligned.push_back(alignedY);
    if (!hasX || !hasY) {
        // On the slanted line through the last corner, with the coordinate that is on the grid (or in line) kept.
        const double dx = p.x - static_cast<double>(m_routeLast.x), dy = p.y - static_cast<double>(m_routeLast.y);
        if (std::abs(std::abs(dx) - std::abs(dy)) / 1.41421356237 < reach && std::hypot(dx, dy) > 2 * reach) {
            if (hasY) {
                const Coord m = std::abs(target.point.y - m_routeLast.y);
                target.point.x = m_routeLast.x + (dx < 0 ? -m : m);
            } else {
                const Coord m = std::abs(target.point.x - m_routeLast.x);
                target.point.y = m_routeLast.y + (dy < 0 ? -m : m);
            }
            target.aligned.push_back(m_routeLast);
        }
    }
    return target;
}

Point BoardView::trackDragBy(const Board& start, Point cursor) const {
    const Track& track = start.tracks[static_cast<std::size_t>(m_dragTrackIndex)];
    if (track.bow != 0) {
        // An arc: as far as the mouse went.
        const Point from = toBoard(m_dragFrom);
        return snapped({cursor.x - from.x, cursor.y - from.y});
    }
    // The line of the track goes through the grid point under the mouse - or, near one, through the middle of a
    // pad or a via of its net or the line of another of its tracks, so that no small step is left there.
    const Vec2 a = toVec(track.a), b = toVec(track.b);
    const double length = std::max(1.0, std::hypot(b.x - a.x, b.y - a.y));
    const Vec2 n{-(b.y - a.y) / length, (b.x - a.x) / length};
    const auto across = [&](Point p) { return (static_cast<double>(p.x) - a.x) * n.x + (static_cast<double>(p.y) - a.y) * n.y; };
    const double wanted = across(cursor);
    double best = across(snapped(cursor)), nearest = pixelsToNm(6);
    const auto offer = [&](Point p) {
        const double at = across(p);
        if (std::abs(at - wanted) < nearest) nearest = std::abs(at - wanted), best = at;
    };
    for (const Footprint& footprint : start.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.net == track.net) offer(padPosition(footprint, pad));
        }
    }
    for (const Via& via : start.vias) {
        if (via.net == track.net) offer(via.position);
    }
    for (std::size_t i = 0; i < start.tracks.size(); ++i) {
        const Track& other = start.tracks[i];
        // Parallel ones of the net on the layer: in one line with them.
        if (static_cast<int>(i) == m_dragTrackIndex || other.net != track.net || other.layer != track.layer) continue;
        const Vec2 d{static_cast<double>(other.b.x - other.a.x), static_cast<double>(other.b.y - other.a.y)};
        if (std::abs(d.x * n.x + d.y * n.y) < 1e-3 * std::hypot(d.x, d.y)) offer(other.a);
    }
    return {static_cast<Coord>(std::llround(n.x * best)), static_cast<Coord>(std::llround(n.y * best))};
}

void BoardView::routePosture(Point cursor, Point corner) {
    // As KiCad: the way the mouse leaves the corner says which piece comes first. Told while it is near the
    // corner; back there, it can be told anew.
    if (m_postureFixed) return;
    const double x = static_cast<double>(cursor.x - corner.x), y = static_cast<double>(cursor.y - corner.y);
    const double away = std::hypot(x, y) / std::max(1.0, pixelsToNm(1));
    if (away < 10) {
        m_posture = ctrlboard::route::Posture::Any;
    } else if (away < 45 || m_posture == ctrlboard::route::Posture::Any) {
        const int eighth = static_cast<int>(std::llround(std::atan2(y, x) / (3.14159265358979323846 / 4)));
        m_posture = eighth % 2 == 0 ? ctrlboard::route::Posture::Straight : ctrlboard::route::Posture::Diagonal;
    }
}

bool BoardView::switchPosture() {
    using ctrlboard::route::Posture;
    if (m_pairing) {
        const std::vector<Point> axis = pairAxisTo(m_cursor);
        const std::size_t at = m_pairAxis.size();
        const bool straight = axis.size() <= at || at == 0 || axis[at - 1].x == axis[at].x || axis[at - 1].y == axis[at].y;
        m_posture = straight ? Posture::Diagonal : Posture::Straight;
        m_postureFixed = true;
        update();
        return true;
    }
    if (m_bundling) {
        m_posture = m_posture == Posture::Diagonal ? Posture::Straight : Posture::Diagonal;
        m_postureFixed = true;
        m_bundleWay = bundleTo(m_cursor);
        update();
        return true;
    }
    if (!m_routing) return false;
    const std::vector<Point> now = routePath(m_cursor);
    const bool straight = now.size() < 2 || now[0].x == now[1].x || now[0].y == now[1].y;
    m_posture = straight ? Posture::Diagonal : Posture::Straight;
    m_postureFixed = true;
    m_routePreview = routePath(m_cursor, &m_routeBlocked);
    update();
    return true;
}

std::vector<Point> BoardView::routePath(Point cursor, bool* blocked) const {
    const Board& board = m_session.board;
    m_routeBows.clear();
    m_routeHugged = false;
    if (m_routeGiven) {
        m_routeWidths = m_routeGiven->widths;
        m_shoveValid = false;
        if (blocked) *blocked = !m_routeGiven->clear;
        return m_routeGiven->points;
    }
    const RouteTarget target = routeTarget(cursor);
    if (m_hug && !target.landing) {
        ctrlboard::route::FollowWay beside = ctrlboard::route::followWay(board, m_routeNet, m_activeLayer, m_routeLast, cursor, m_routeWidth, m_routeBefore, std::max(pixelsToNm(40), 1.5e6));
        if (beside.found && beside.clear) {
            m_routeHugged = true;
            m_routeWidths.assign(beside.bows.size(), 0);
            m_routeBows = std::move(beside.bows);
            m_shoveValid = false;
            if (blocked) *blocked = false;
            return beside.points;
        }
    }
    ctrlboard::route::HandWay way = ctrlboard::route::handWay(board, m_routeNet, m_activeLayer, m_routeLast, target.point, routeOptions(target));
    m_routeWidths = way.widths;
    m_shoveValid = way.pushed;
    if (way.pushed) {
        m_shoved = std::move(way.tracks);
        m_shovedVias = std::move(way.vias);
    }
    if (blocked) *blocked = !way.clear;
    return way.points;
}

ctrlboard::route::HandOptions BoardView::routeOptions(const RouteTarget& target) const {
    const Board& board = m_session.board;
    ctrlboard::route::HandOptions options;
    options.posture = m_posture;
    options.fixed = m_postureFixed;
    options.before = m_routeBefore;
    options.landing = target.landing;
    options.shove = m_shove;
    options.walk = m_walk;
    options.width = m_routeWidth;
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.net != m_routeNet || !(padPosition(footprint, pad) == m_routeLast)) continue;
            options.startAxis = longAxis(footprint, pad, &options.startHalf);
            options.padAtStart = true;
        }
    }
    if (target.pad >= 0) {
        const Footprint& footprint = board.footprints[static_cast<std::size_t>(target.footprint)];
        options.endAxis = longAxis(footprint, footprint.pads[static_cast<std::size_t>(target.pad)], &options.endHalf);
        options.padAtEnd = true;
    }
    return options;
}

// ---- mouse and keys -----------------------------------------------------------

void BoardView::mousePressEvent(QMouseEvent* event) {
    setFocus();
    m_mouseAt = event->pos();
    if (m_floating) {
        endFloating(event->button() == Qt::LeftButton);
        return;
    }
    if (m_3d) {
        press3d(event);
        return;
    }
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        if (event->button() == Qt::RightButton && m_routing) {
            routeFinish();
            return;
        }
        if (event->button() == Qt::RightButton && m_bundling) {
            bundleFinish();
            return;
        }
        m_menuFrom = event->button() == Qt::RightButton && m_tool == Tool::Select && !busy() ? event->pos() : QPoint(-1, -1);
        m_panning = true;
        m_panFrom = event->pos();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const Point point = toBoard(event->position());
    if (m_tool == Tool::Route) {
        m_cursor = point;
        routeClick(point);
        m_routeMoved = false;
        // Held and moved on, the way is drawn freely from here.
        m_scribblePressed = m_routing;
        m_scribbling = false;
        m_scribble = {point};
        return;
    }
    if (m_tool == Tool::Pair) {
        pairClick(point);
        return;
    }
    if (m_tool == Tool::Bundle) {
        bundlePress(point, event->modifiers().testFlag(Qt::ShiftModifier));
        return;
    }
    if (m_tool == Tool::Tune) {
        tuneClick(point, event->modifiers() & Qt::ShiftModifier, event->modifiers() & Qt::ControlModifier);
        return;
    }
    if (m_tool == Tool::Keepout) {
        const Point corner = snapped(point);
        if (m_keepoutCorners.empty() || !(m_keepoutCorners.back() == corner)) {
            m_keepoutCorners.push_back(corner);
        }
        update();
        return;
    }
    if (m_tool == Tool::Draw) {
        // The two ends of a dimension catch on what is measured; its third point and other drawings keep to the grid.
        m_cursor = point;   // also when the mouse has not moved since: the size beside it is measured from here
        drawClick(drawPoint(point, event->modifiers() & Qt::ControlModifier));
        return;
    }
    // A corner of the selected area is taken by its handle and dragged.
    if (const std::vector<Point>* corners = selectedCorners()) {
        const double reach = pixelsToNm(8);
        for (std::size_t i = 0; i < corners->size(); ++i) {
            if (std::hypot(static_cast<double>((*corners)[i].x - point.x), static_cast<double>((*corners)[i].y - point.y)) <= reach) {
                m_dragCorner = static_cast<int>(i);
                m_dragging = true;
                m_dragMoved = false;
                m_dragFrom = event->pos();
                return;
            }
        }
    }
    // As KiCad's Clarify Selection: Alt+click lists everything under the cursor to pick from.
    if (event->modifiers().testFlag(Qt::AltModifier)) {
        const std::vector<Selection> all = hitsAt(point);
        if (all.size() > 1) {
            const Selection picked = clarify(all, event->globalPosition().toPoint());
            if (picked.kind != Selection::Kind::None) select(picked);
            return;
        }
    }
    const Selection under = hit(point);
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    if (under.kind == Selection::Kind::None) {
        // On empty board a frame is drawn; with Shift it adds to what is selected.
        if (!shift) {
            select({});
        }
        m_banding = true;
        m_bandAdds = shift;
        m_bandFrom = m_bandTo = event->pos();
        // As KiCad's lasso: with Alt the frame is a free shape drawn by the mouse.
        m_lasso.clear();
        if (event->modifiers().testFlag(Qt::AltModifier)) m_lasso << event->pos();
        return;
    }
    if ((under.kind == Selection::Kind::Track || under.kind == Selection::Kind::Via) && shift &&
        (m_selection.kind == Selection::Kind::Track || m_selection.kind == Selection::Kind::Via)) {
        // Shift adds a track or a via to the tracks and vias selected, or takes it out.
        trueUpCopperSet();
        std::vector<int>& set = under.kind == Selection::Kind::Track ? m_trackSet : m_viaSet;
        const auto found = std::find(set.begin(), set.end(), under.index);
        if (found == set.end()) set.push_back(under.index);
        else set.erase(found);
        if (m_trackSet.empty() && m_viaSet.empty()) {
            select({});
        } else {
            m_selection = !m_trackSet.empty() ? Selection{Selection::Kind::Track, m_trackSet.front()} : Selection{Selection::Kind::Via, m_viaSet.front()};
            m_sceneStale = m_frameStale = true;
            emit selectionChanged();
            update();
        }
        return;
    }
    if (under.kind == Selection::Kind::Footprint && shift) {
        // Shift adds a footprint to the selection or takes it out.
        std::vector<int> group = m_group;
        const auto found = std::find(group.begin(), group.end(), under.index);
        if (found == group.end()) {
            group.insert(group.begin(), under.index);
        } else {
            group.erase(found);
        }
        selectFootprints(group);
        return;
    }
    const bool inGroup = under.kind == Selection::Kind::Footprint && std::find(m_group.begin(), m_group.end(), under.index) != m_group.end();
    if (inGroup && m_group.size() > 1) {
        // One of several selected: it becomes the first, the others stay selected and move with it.
        std::vector<int> group = m_group;
        group.erase(std::find(group.begin(), group.end(), under.index));
        group.insert(group.begin(), under.index);
        selectFootprints(group);
    } else if (under.kind == Selection::Kind::Footprint && pickGroup(m_session.board.footprints[under.index].group) != 0) {
        // A footprint of a group: the whole group, this one first.
        std::vector<int> group{under.index};
        for (std::size_t i = 0; i < m_session.board.footprints.size(); ++i) {
            if (static_cast<int>(i) != under.index &&
                m_session.board.inGroup(m_session.board.footprints[i].group, pickGroup(m_session.board.footprints[under.index].group))) group.push_back(static_cast<int>(i));
        }
        selectFootprints(group);
    } else {
        select(under);
    }
    if (under.kind == Selection::Kind::Footprint && under.index < static_cast<int>(m_session.board.footprints.size())) {
        const Footprint& footprint = m_session.board.footprints[static_cast<std::size_t>(under.index)];
        int on = -1;
        for (std::size_t p = 0; p < footprint.pads.size() && on < 0; ++p) {
            if (ctrlboard::core::distance(ctrlboard::core::toVec(point), padShape(footprint, footprint.pads[p])) <= 0) on = static_cast<int>(p);
        }
        emit padPicked(under.index, on);
    }
    if (m_selection.kind == Selection::Kind::Cutout) {
        m_dragging = true;
        m_dragMoved = false;
        m_dragFrom = event->pos();
        m_dragRing = m_session.board.cutouts[static_cast<std::size_t>(m_selection.index)];
    }
    if (m_selection.kind == Selection::Kind::Outline) {
        // The board stays where it is; a frame may start at its edge.
        m_banding = true;
        m_bandAdds = false;
        m_bandFrom = m_bandTo = event->pos();
        m_lasso.clear();
    }
    if (m_selection.kind == Selection::Kind::Drawing) {
        m_dragging = true;
        m_dragMoved = false;
        m_dragFrom = event->pos();
        m_dragDrawing = m_session.board.drawings[m_selection.index];
        // The others of its group go with it.
        m_dragDrawings.clear();
        for (std::size_t i = 0; i < m_session.board.drawings.size(); ++i) {
            const FootprintGraphic& other = m_session.board.drawings[i];
            if (static_cast<int>(i) == m_selection.index || (m_dragDrawing.group != 0 && other.group == m_dragDrawing.group)) m_dragDrawings.push_back({static_cast<int>(i), other});
        }
    }
    if (m_selection.kind == Selection::Kind::Track && !m_session.board.tracks[static_cast<std::size_t>(m_selection.index)].locked) {
        // A laid track is dragged across itself; the board as it was is the start of every step of the drag.
        m_dragging = true;
        m_dragMoved = false;
        m_dragFrom = event->pos();
        m_dragTrackIndex = m_selection.index;
        m_dragTracks = m_session.board.tracks;
        m_dragVias = m_session.board.vias;
        // Near one of its ends, where exactly one other track of its net goes on: the corner is dragged.
        m_dragTrackCorner = false;
        const Track& pressed = m_session.board.tracks[static_cast<std::size_t>(m_selection.index)];
        const double near = std::max(static_cast<double>(pressed.width), static_cast<double>(fromMm(6 / m_scale)));
        for (const bool atB : {false, true}) {
            const Point end = atB ? pressed.b : pressed.a;
            if (std::hypot(static_cast<double>(point.x - end.x), static_cast<double>(point.y - end.y)) > near) continue;
            const auto others = std::count_if(m_session.board.tracks.begin(), m_session.board.tracks.end(), [&](const Track& t) {
                return t.net == pressed.net && t.layer == pressed.layer && (t.a == end || t.b == end);
            });
            const bool onVia = std::any_of(m_session.board.vias.begin(), m_session.board.vias.end(), [&](const Via& v) { return v.position == end; });
            if (others == 2 && !onVia) {
                m_dragTrackCorner = true;
                m_dragCornerAtB = atB;
                break;
            }
        }
    }
    if (m_selection.kind == Selection::Kind::Footprint) beginFootprintDrag(event->pos());
}

// The selected footprints start to go with the mouse from this point; the tracks and vias of their group too.
void BoardView::beginFootprintDrag(QPoint from) {
    {
        m_dragging = true;
        m_dragMoved = false;
        m_dragFrom = from;
        m_dragOrigin = m_session.board.footprints[m_selection.index].position;
        m_groupOrigin.clear();
        for (int index : m_group) {
            m_groupOrigin.push_back(m_session.board.footprints[index].position);
        }
        // The tracks and vias of its group go with it.
        m_groupTracks.clear();
        m_groupVias.clear();
        m_groupAreas.clear();
        if (const int group = pickGroup(m_session.board.footprints[m_selection.index].group); group != 0) {
            for (std::size_t i = 0; i < m_session.board.tracks.size(); ++i) {
                if (m_session.board.inGroup(m_session.board.tracks[i].group, group)) m_groupTracks.push_back({static_cast<int>(i), m_session.board.tracks[i]});
            }
            for (std::size_t i = 0; i < m_session.board.vias.size(); ++i) {
                if (m_session.board.inGroup(m_session.board.vias[i].group, group)) m_groupVias.push_back({static_cast<int>(i), m_session.board.vias[i]});
            }
        }
        // And its areas; poured copper is poured again where it is put down.
        m_groupAreas.clear();
        if (const int group = pickGroup(m_session.board.footprints[m_selection.index].group); group != 0) {
            Board& board = m_session.board;
            for (std::size_t i = 0; i < board.zones.size(); ++i) {
                if (!board.inGroup(board.zones[i].group, group) || board.zones[i].outline.empty()) continue;
                m_groupAreas.push_back({0, static_cast<int>(i), board.zones[i].outline});
                board.zones[i].fill.clear();
                board.zones[i].filled.clear();
            }
            for (std::size_t i = 0; i < board.keepouts.size(); ++i) {
                if (board.inGroup(board.keepouts[i].group, group)) m_groupAreas.push_back({1, static_cast<int>(i), board.keepouts[i].outline});
            }
            for (std::size_t i = 0; i < board.ruleAreas.size(); ++i) {
                if (board.inGroup(board.ruleAreas[i].group, group)) m_groupAreas.push_back({2, static_cast<int>(i), board.ruleAreas[i].outline});
            }
        }
    }
}

void BoardView::mouseMoveEvent(QMouseEvent* event) {
    if (m_3d) {
        move3d(event);
        return;
    }
    m_cursor = toBoard(event->position());
    m_mouseAt = event->pos();
    emit cursorMoved(toMm(m_cursor.x), toMm(m_cursor.y));
    m_cursorInside = true;
    if (m_tuning && !m_panning) tuneMove(m_cursor);
    if ((m_tool == Tool::Keepout && !m_keepoutCorners.empty()) || (m_tool == Tool::Draw && !m_drawPoints.empty()) ||
        Appearance::cursor() != Appearance::Cursor::Pointer) {
        update();  // what is being drawn and the drawn cross follow the mouse
    }
    if (m_panning) {
        const QPoint delta = event->pos() - m_panFrom;
        m_panFrom = event->pos();
        m_autoFit = false;
        m_centreX -= delta.x() / m_scale * side();
        m_centreY += delta.y() / m_scale;
        m_fast = m_viewMoved = true;  // the kept picture is moved until the view rests
        m_sharpen.start();
        update();
        return;
    }
    if (m_dragging && m_dragCorner >= 0) {
        std::vector<Point>* corners = selectedCorners();
        if (!corners || m_dragCorner >= static_cast<int>(corners->size())) return;
        if (!m_dragMoved && (event->pos() - m_dragFrom).manhattanLength() < 4) return;
        if (!m_dragMoved) {
            m_session.checkpoint();
            m_dragMoved = true;
            corners = selectedCorners();
        }
        dragCornerTo(snapped(toBoard(event->pos())), event->modifiers().testFlag(Qt::ShiftModifier));
        update();
        return;
    }
    if (m_dragging && m_selection.kind == Selection::Kind::Cutout && m_selection.index < static_cast<int>(m_session.board.cutouts.size()) && !m_dragRing.empty()) {
        const QPoint delta = event->pos() - m_dragFrom;
        if (!m_dragMoved && delta.manhattanLength() < 4) return;
        if (!m_dragMoved) {
            m_session.checkpoint();
            m_dragMoved = true;
        }
        const Point first = m_dragRing.front();
        const Point to = snapped({first.x + fromMm(delta.x() / m_scale * side()), first.y - fromMm(delta.y() / m_scale)});
        std::vector<Point>& ring = m_session.board.cutouts[static_cast<std::size_t>(m_selection.index)];
        ring = m_dragRing;
        for (Point& corner : ring) corner = {corner.x + to.x - first.x, corner.y + to.y - first.y};
        update();
        return;
    }
    if (m_dragging && m_selection.kind == Selection::Kind::Drawing && m_selection.index < static_cast<int>(m_session.board.drawings.size())) {
        const QPoint delta = event->pos() - m_dragFrom;
        if (!m_dragMoved && delta.manhattanLength() < 4) {
            return;
        }
        if (!m_dragMoved) {
            m_session.checkpoint();
            m_dragMoved = true;
        }
        // Its first point snaps to the grid; the rest keeps its place relative to it.
        const Point first = m_dragDrawing.kind == FootprintGraphic::Kind::Polygon && !m_dragDrawing.points.empty() ? m_dragDrawing.points.front() : m_dragDrawing.a;
        const Point to = snapped({first.x + fromMm(delta.x() / m_scale * side()), first.y - fromMm(delta.y() / m_scale)});
        const Point shift{to.x - first.x, to.y - first.y};
        for (const auto& [index, was] : m_dragDrawings) {
            if (index >= static_cast<int>(m_session.board.drawings.size())) continue;
            FootprintGraphic moved = was;
            moved.a = {moved.a.x + shift.x, moved.a.y + shift.y};
            moved.b = {moved.b.x + shift.x, moved.b.y + shift.y};
            for (Point& corner : moved.points) corner = {corner.x + shift.x, corner.y + shift.y};
            m_session.board.drawings[static_cast<std::size_t>(index)] = moved;
        }
        update();
        return;
    }
    if (m_dragging && m_selection.kind == Selection::Kind::Track && m_dragTrackIndex >= 0) {
        const QPoint delta = event->pos() - m_dragFrom;
        if (!m_dragMoved && delta.manhattanLength() < 4) {
            return;
        }
        Board start = m_session.board;
        start.tracks = m_dragTracks;
        start.vias = m_dragVias;
        // A corner goes where the mouse is, on the grid; a track moves across itself, by a step of the grid.
        const ctrlboard::route::Drag drag =
            m_dragTrackCorner ? ctrlboard::route::dragCorner(start, m_dragTrackIndex, m_dragCornerAtB, snapped(toBoard(event->pos())), m_shove)
                              : ctrlboard::route::dragTrack(start, m_dragTrackIndex, trackDragBy(start, toBoard(event->pos())), m_shove);
        if (!drag.ok) {
            emit hint(tr("The track cannot go there: it would break the rules, or what is in the way cannot be pushed."));
            return;   // it stays where it was last allowed
        }
        if (!m_dragMoved) {
            m_session.checkpoint();
            m_dragMoved = true;
        }
        m_session.board.tracks = drag.tracks;
        m_session.board.vias = drag.vias;
        m_selection = {Selection::Kind::Track, static_cast<int>(drag.tracks.size()) - 1};
        emit selectionChanged();
        update();
        return;
    }
    if (m_dragging && m_selection.kind == Selection::Kind::Footprint &&
        m_selection.index < static_cast<int>(m_session.board.footprints.size())) {
        const QPoint delta = event->pos() - m_dragFrom;
        if (!m_dragMoved && delta.manhattanLength() < 4) {
            return;
        }
        if (!m_dragMoved) {
            m_session.checkpoint();
            m_dragMoved = true;
        }
        // The one under the mouse snaps to the grid; the others keep their place relative to it. Locked ones stay.
        const Point to = snapped({m_dragOrigin.x + fromMm(delta.x() / m_scale * side()), m_dragOrigin.y - fromMm(delta.y() / m_scale)});
        const Point shift{to.x - m_dragOrigin.x, to.y - m_dragOrigin.y};
        for (std::size_t i = 0; i < m_group.size() && i < m_groupOrigin.size(); ++i) {
            Footprint& footprint = m_session.board.footprints[m_group[i]];
            if (!footprint.locked) {
                footprint.position = {m_groupOrigin[i].x + shift.x, m_groupOrigin[i].y + shift.y};
            }
        }
        for (const auto& [index, was] : m_groupTracks) {
            if (index >= static_cast<int>(m_session.board.tracks.size()) || was.locked) continue;
            Track& track = m_session.board.tracks[static_cast<std::size_t>(index)];
            track.a = {was.a.x + shift.x, was.a.y + shift.y};
            track.b = {was.b.x + shift.x, was.b.y + shift.y};
        }
        for (const auto& [index, was] : m_groupVias) {
            if (index >= static_cast<int>(m_session.board.vias.size()) || was.locked) continue;
            m_session.board.vias[static_cast<std::size_t>(index)].position = {was.position.x + shift.x, was.position.y + shift.y};
        }
        for (const GroupArea& area : m_groupAreas) {
            Board& board = m_session.board;
            std::vector<Point>* outline = area.kind == 0 ? (area.index < static_cast<int>(board.zones.size()) ? &board.zones[static_cast<std::size_t>(area.index)].outline : nullptr)
                                        : area.kind == 1 ? (area.index < static_cast<int>(board.keepouts.size()) ? &board.keepouts[static_cast<std::size_t>(area.index)].outline : nullptr)
                                                         : (area.index < static_cast<int>(board.ruleAreas.size()) ? &board.ruleAreas[static_cast<std::size_t>(area.index)].outline : nullptr);
            if (!outline || outline->size() != area.outline.size()) continue;
            for (std::size_t k = 0; k < area.outline.size(); ++k) (*outline)[k] = {area.outline[k].x + shift.x, area.outline[k].y + shift.y};
        }
        emit selectionChanged();
        update();
        return;
    }
    if (m_banding) {
        m_bandTo = event->pos();
        if (!m_lasso.isEmpty() && (event->pos() - m_lasso.last()).manhattanLength() >= 3) m_lasso << event->pos();
        update();
        return;
    }
    if (m_routing) {
        m_routeMoved = true;
        if (m_scribblePressed && (event->buttons() & Qt::LeftButton)) {
            m_scribble.push_back(m_cursor);
            const Point first = m_scribble.front();
            if (!m_scribbling && std::hypot(static_cast<double>(m_cursor.x - first.x), static_cast<double>(m_cursor.y - first.y)) > pixelsToNm(25)) m_scribbling = true;
            if (m_scribbling) {
                m_routePreview = {m_routeLast, m_routeLast};
                m_routeWidths = {0};
                m_routeBows.clear();
                m_routeBlocked = false;
                update();
                return;
            }
        }
        routePosture(m_cursor, m_routeLast);
        m_routePreview = routePath(m_cursor, &m_routeBlocked);
        update();
    }
    if (m_pairing) {
        if (!m_pairAxis.empty()) routePosture(m_cursor, m_pairAxis.back());
        update();
    }
    if (m_bundleBand) {
        m_bandTo = event->pos();
        update();
    }
    if (m_bundling) bundleMove();
}

void BoardView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        m_panning = false;
    }
    if (event->button() == Qt::RightButton && m_menuFrom.x() >= 0) {
        const bool click = (event->pos() - m_menuFrom).manhattanLength() < 4;
        m_menuFrom = {-1, -1};
        if (!click || m_3d) return;
        // What is selected already stays so, with everything that is selected along with it.
        const Selection found = hit(toBoard(event->position()));
        const auto among = [&](const std::vector<int>& set) { return std::find(set.begin(), set.end(), found.index) != set.end(); };
        const bool there = found.kind != Selection::Kind::None &&
                           ((found.kind == m_selection.kind && found.index == m_selection.index) || (found.kind == Selection::Kind::Footprint && among(m_group)) ||
                            (found.kind == Selection::Kind::Track && among(selectedTracks())) || (found.kind == Selection::Kind::Via && among(selectedVias())));
        if (!there) select(found);
        emit menuWanted(event->globalPosition().toPoint());
        return;
    }
    if (event->button() == Qt::LeftButton) {
        m_orbiting = false;
    }
    if (event->button() == Qt::LeftButton && m_scribblePressed) {
        m_scribblePressed = false;
        if (m_scribbling) {
            scribbleDone();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && m_bundleBand) {
        m_bandTo = event->pos();
        bundleBand();
        return;
    }
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        m_dragCorner = -1;
        m_dragTrackIndex = -1;
        m_dragTrackCorner = false;
        m_dragTracks.clear();
        m_dragVias.clear();
        if (m_dragMoved) {
            finishEdit();
        }
    }
    if (event->button() == Qt::LeftButton && m_banding && m_lasso.size() >= 3) {
        // The lasso: every footprint whose middle lies inside the shape drawn.
        m_banding = false;
        std::vector<int> group = m_bandAdds ? m_group : std::vector<int>{};
        const Board& board = m_session.board;
        for (int f = 0; f < static_cast<int>(board.footprints.size()); ++f) {
            const bool front = board.footprints[f].side == Side::Front;
            const QRectF box = padBox(board.footprints[f]).normalized();
            const QPoint middle = toScreen(Point{static_cast<Coord>(box.center().x()), static_cast<Coord>(box.center().y())}).toPoint();
            if (layerVisible(front ? 0 : board.copperLayers - 1) && !m_unpickable.count(Selection::Kind::Footprint) && m_lasso.containsPoint(middle, Qt::OddEvenFill)) {
                group.push_back(f);
            }
        }
        m_lasso.clear();
        selectFootprints(group);
        update();
        return;
    }
    m_lasso.clear();
    if (event->button() == Qt::LeftButton && m_banding) {
        m_banding = false;
        const QRect frame = QRect(m_bandFrom, m_bandTo).normalized();
        if (frame.width() > 3 || frame.height() > 3) {
            // As KiCad: drawn to the right, every footprint whose pads lie wholly inside; drawn to the left,
            // every footprint whose pads it touches.
            const bool touching = m_bandTo.x() < m_bandFrom.x();
            const Point a = toBoard(frame.topLeft()), b = toBoard(frame.bottomRight());
            const QRectF area(QPointF(std::min(a.x, b.x), std::min(a.y, b.y)), QPointF(std::max(a.x, b.x), std::max(a.y, b.y)));
            std::vector<int> group = m_bandAdds ? m_group : std::vector<int>{};
            const Board& board = m_session.board;
            for (int f = 0; f < static_cast<int>(board.footprints.size()); ++f) {
                const bool front = board.footprints[f].side == Side::Front;
                if (layerVisible(front ? 0 : board.copperLayers - 1) && !m_unpickable.count(Selection::Kind::Footprint) && (touching ? padBox(board.footprints[f]).intersects(area) : area.contains(padBox(board.footprints[f])))) {
                    group.push_back(f);
                }
            }
            selectFootprints(group);
        }
        update();
    }
}

void BoardView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton) {
        m_panning = false;
        m_autoFit = true;
        fit();  // the whole board, as in ctrl3D
        return;
    }
    if (m_3d) {
        const Selection found = pick3d(event->pos());
        if (event->button() == Qt::LeftButton && found.kind == Selection::Kind::Dimension) {
            m_dragging = m_orbiting = false;
            emit dimensionActivated(found.index);
        }
        return;
    }
    if (event->button() == Qt::LeftButton && m_routing) {
        routeFinish();
        return;
    }
    if (event->button() == Qt::LeftButton && m_tool == Tool::Draw) {
        if (m_drawKind == DrawKind::Polygon) {
            drawFinish();
            return;
        }
        m_drawPoints.clear();  // a double-click ends a broken line
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && m_tool == Tool::Keepout) {
        keepoutFinish();
        return;
    }
    // Ctrl+double-click opens the group of the footprint (the first click picked it whole); a double-click
    // beside everything while a group is open goes out of it.
    if (event->button() == Qt::LeftButton && m_tool == Tool::Select && (event->modifiers() & Qt::ControlModifier) &&
        selection().kind == Selection::Kind::Footprint) {
        m_dragging = false;
        if (enterGroup()) return;
    }
    if (event->button() == Qt::LeftButton && m_tool == Tool::Select && selection().kind == Selection::Kind::None && m_enteredGroup != 0) {
        leaveGroup();
        return;
    }
    if (event->button() == Qt::LeftButton && m_tool == Tool::Select && selection().kind != Selection::Kind::None) {
        m_dragging = false;
        emit itemActivated();
    }
}

// A click with the Draw tool: the points gathered become a line, a frame, a circle or a dimension
// on the chosen drawing layer.
void BoardView::drawClick(Point point) {
    if (m_drawKind == DrawKind::Text) {
        setTool(Tool::Select);
        emit textWanted(point);
        return;
    }
    if (!m_drawPoints.empty() && m_drawPoints.back() == point) {
        return;
    }
    if (m_drawKind == DrawKind::Polygon) {
        // A click on the first corner closes it.
        if (m_drawPoints.size() >= 3 && point == m_drawPoints.front()) {
            drawFinish();
        } else {
            m_drawPoints.push_back(point);
            update();
        }
        return;
    }
    m_drawPoints.push_back(point);
    const std::size_t needed = m_drawKind == DrawKind::Dimension || m_drawKind == DrawKind::Arc ? 3 : 2;
    if (m_drawPoints.size() < needed) {
        update();
        return;
    }
    Board& board = m_session.board;
    std::vector<FootprintGraphic> made;
    FootprintGraphic drawing;
    drawing.layer = m_drawLayer;
    drawing.back = m_drawBack;
    drawing.width = m_drawWidth;
    const Point a = m_drawPoints[0], b = m_drawPoints[1];
    if (m_drawKind == DrawKind::Arc) {
        // One drawing: its two ends and how high it bows over the line between them, by way of the third point.
        drawing.a = a, drawing.b = b;
        drawing.radius = ctrlboard::core::arcBow(a, b, m_drawPoints[2]);
        drawing.kind = drawing.radius == 0 ? FootprintGraphic::Kind::Line : FootprintGraphic::Kind::Arc;  // the three on a line
        made.push_back(drawing);
    } else if (m_drawKind == DrawKind::Line) {
        drawing.kind = FootprintGraphic::Kind::Line;
        drawing.a = a;
        drawing.b = b;
        made.push_back(drawing);
    } else if (m_drawKind == DrawKind::Rect) {
        drawing.kind = FootprintGraphic::Kind::Polygon;
        drawing.points = {a, {b.x, a.y}, b, {a.x, b.y}};
        if (a.x != b.x && a.y != b.y) made.push_back(drawing);
    } else if (m_drawKind == DrawKind::Circle) {
        drawing.kind = FootprintGraphic::Kind::Circle;
        drawing.a = a;
        drawing.radius = static_cast<Coord>(std::llround(std::hypot(static_cast<double>(b.x - a.x), static_cast<double>(b.y - a.y))));
        made.push_back(drawing);
    } else {
        // How far the third point lies to the left of the way from the first to the second.
        const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length = std::hypot(dx, dy);
        const Point c = m_drawPoints[2];
        const double offset = length > 0 ? (dx * static_cast<double>(c.y - a.y) - dy * static_cast<double>(c.x - a.x)) / length : 0;
        // A dimension is one thing: moved and deleted whole. Its ends hold on to the footprint or the
        // corner of the outline they were put on.
        Board tried = board;
        if (addLayerDimension(tried, a, b, static_cast<Coord>(std::llround(offset)), m_drawLayer, m_drawBack) > 0) {
            m_session.checkpoint();
            board = std::move(tried);
            m_selection = {Selection::Kind::Drawing, static_cast<int>(board.drawings.size()) - 1};
            m_group.clear();
            emit selectionChanged();
            finishEdit();
        }
    }
    if (m_drawTarget != DrawTarget::Layer && (m_drawKind == DrawKind::Rect || m_drawKind == DrawKind::Circle)) {
        m_drawPoints.clear();
        shapeDrawn(m_drawKind == DrawKind::Rect ? ctrlboard::core::rectangleOutline(a, b) : ctrlboard::core::circleOutline(a, drawing.radius));
        return;
    }
    if (!made.empty() && m_drawLayer == DrawLayer::Edge) {
        // On the layer of the board's edge: as soon as the lines close, they are the outline or an opening.
        m_session.checkpoint();
        board.addGroupedDrawings(made);
        if (const ctrlboard::core::EdgeTaken taken = ctrlboard::core::outlineFromEdgeDrawings(board); taken != ctrlboard::core::EdgeNothing) {
            m_drawPoints.clear();
            finishEdit();
            edgeBecame(taken);
            return;
        }
        m_selection = {Selection::Kind::Drawing, static_cast<int>(board.drawings.size()) - 1};
        m_group.clear();
        emit selectionChanged();
        finishEdit();
    } else if (!made.empty()) {
        m_session.checkpoint();
        board.addGroupedDrawings(made);
        m_selection = {Selection::Kind::Drawing, static_cast<int>(board.drawings.size()) - 1};
        m_group.clear();
        emit selectionChanged();
        finishEdit();
    }
    // A line goes on from its end; everything else starts anew.
    m_drawPoints.clear();
    if (m_drawKind == DrawKind::Line) m_drawPoints.push_back(b);
    update();
}

void BoardView::drawFinish() {
    if (m_drawKind != DrawKind::Polygon) return;
    if (m_drawPoints.size() >= 3 && (m_drawTarget != DrawTarget::Layer || m_drawLayer == DrawLayer::Edge)) {
        const std::vector<Point> ring = std::move(m_drawPoints);
        m_drawPoints.clear();
        if (m_drawTarget != DrawTarget::Layer) {
            shapeDrawn(ring);
            return;
        }
        FootprintGraphic drawing;
        drawing.kind = FootprintGraphic::Kind::Polygon;
        drawing.layer = DrawLayer::Edge;
        drawing.points = ring;
        m_session.checkpoint();
        m_session.board.drawings.push_back(drawing);
        const ctrlboard::core::EdgeTaken taken = ctrlboard::core::outlineFromEdgeDrawings(m_session.board);
        finishEdit();
        if (taken != ctrlboard::core::EdgeNothing) edgeBecame(taken);
        update();
        return;
    }
    if (m_drawPoints.size() >= 3) {
        FootprintGraphic drawing;
        drawing.kind = FootprintGraphic::Kind::Polygon;
        drawing.layer = m_drawLayer;
        drawing.back = m_drawBack;
        drawing.width = m_drawWidth;
        drawing.points = m_drawPoints;
        m_session.checkpoint();
        m_session.board.drawings.push_back(drawing);
        m_selection = {Selection::Kind::Drawing, static_cast<int>(m_session.board.drawings.size()) - 1};
        m_group.clear();
        emit selectionChanged();
        finishEdit();
    }
    m_drawPoints.clear();
    update();
}

// Lines on Edge.Cuts have closed: what they are now is picked, and said.
void BoardView::edgeBecame(int taken) {
    const bool outline = taken == ctrlboard::core::EdgeOutline;
    m_group.clear();
    m_selection = {outline ? Selection::Kind::Outline : Selection::Kind::Cutout, outline ? 0 : static_cast<int>(m_session.board.cutouts.size()) - 1};
    emit selectionChanged();
    const ctrlboard::core::OutlineSize size = ctrlboard::core::outlineSize(outline ? m_session.board.outline : m_session.board.cutouts.back());
    const auto length = [](Coord value) { return QLocale().toString(ctrlboard::core::toMm(value), 'f', 2); };
    emit hint((outline ? tr("The outline of the board is closed: %1 x %2 mm.") : tr("An opening cut out of the board: %1 x %2 mm. The right button makes it the outline."))
                  .arg(length(size.width()), length(size.height())));
    update();
}

// The outline of the board, or an opening in it. An outline is drawn once: the mouse selects again afterwards.
void BoardView::shapeDrawn(const std::vector<Point>& ring) {
    if (ring.size() < 3) {
        update();
        return;
    }
    Board& board = m_session.board;
    m_session.checkpoint();
    std::string trouble;
    if (m_drawTarget == DrawTarget::Cutout) {
        board.cutouts.push_back(ring);
        m_selection = {Selection::Kind::Cutout, static_cast<int>(board.cutouts.size()) - 1};
    } else {
        trouble = ctrlboard::core::replaceOutline(board, ring);
        m_selection = {Selection::Kind::Outline, 0};
    }
    m_group.clear();
    emit selectionChanged();
    finishEdit();
    if (m_drawTarget != DrawTarget::Cutout) setTool(Tool::Select);
    if (!trouble.empty()) emit hint(tr("The new outline has no room for an edge connector: %1").arg(QString::fromStdString(trouble)));
    else if (m_drawTarget == DrawTarget::Outline) emit hint(tr("The outline of the board: drag a corner, or press E for its exact size."));
    update();
}

// A corner of a rectangle takes its neighbours along, so that it stays a rectangle; with Shift it goes alone.
void BoardView::dragCornerTo(Point point, bool alone) {
    std::vector<Point>* corners = selectedCorners();
    if (!corners || m_dragCorner < 0 || m_dragCorner >= static_cast<int>(corners->size())) return;
    const std::size_t at = static_cast<std::size_t>(m_dragCorner);
    const bool shape = m_selection.kind == Selection::Kind::Outline || m_selection.kind == Selection::Kind::Cutout;
    if (shape && !alone && ctrlboard::core::outlineSize(*corners).rectangle) {
        const Point was = (*corners)[at], opposite = (*corners)[(at + 2) % 4];
        if (point.x == opposite.x || point.y == opposite.y) return;   // nothing would be left of it
        for (std::size_t k : {(at + 1) % 4, (at + 3) % 4}) {
            Point& other = (*corners)[k];
            if (other.x == was.x) other.x = point.x;
            else other.y = point.y;
        }
    }
    (*corners)[at] = point;
}

QString BoardView::drawMeasure() const {
    if (m_tool != Tool::Draw || m_drawPoints.empty()) return QString();
    // The height of a dimension line changes nothing on what it measures: between its two points.
    const bool measured = m_drawKind == DrawKind::Dimension && m_drawPoints.size() >= 2;
    const Point a = measured ? m_drawPoints[0] : m_drawPoints.back();
    const Point b = measured ? m_drawPoints[1] : drawPoint(m_cursor, QGuiApplication::keyboardModifiers() & Qt::ControlModifier);
    const auto shown = [](double millimetres) { return LengthBox::tableText(std::round(millimetres * 1000) / 1000); };
    const double dx = toMm(b.x - a.x), dy = toMm(b.y - a.y), length = std::hypot(dx, dy);
    if (m_drawKind == DrawKind::Rect) return QStringLiteral("%1 \u00d7 %2 %3").arg(shown(std::abs(dx)), shown(std::abs(dy)), LengthBox::units());
    if (m_drawKind == DrawKind::Circle) return QStringLiteral("\u2300 %1 %2").arg(shown(2 * length), LengthBox::units());
    double angle = std::atan2(dy, dx) * 180 / 3.14159265358979323846;
    if (angle < 0) angle += 360;
    return QStringLiteral("%1 %2   %3\u00b0").arg(shown(length), LengthBox::units(), QLocale().toString(std::round(angle * 10) / 10));
}

// The width over the board and the height on its left, as dimensions; always readable, whatever the zoom.
void BoardView::paintBoardSize(QPainter& painter) {
    if (m_session.board.outline.size() < 3) return;
    const ctrlboard::core::OutlineSize size = ctrlboard::core::outlineSize(m_session.board.outline);
    const QPointF one = toScreen(size.low), two = toScreen(size.high);
    const QRectF box = QRectF(one, two).normalized();
    const QFont font = Appearance::font(12);
    const QFontMetricsF metrics(font);
    const auto shown = [](Coord length) { return LengthBox::tableText(std::round(toMm(length) * 1000) / 1000) + QLatin1Char(' ') + LengthBox::units(); };
    const QString wide = shown(size.width()), high = shown(size.height());
    if (box.width() < metrics.horizontalAdvance(wide) || box.height() < metrics.horizontalAdvance(high)) return;   // too small to write beside
    painter.save();
    painter.setFont(font);
    QColor colour = Appearance::colour(Appearance::style().drawing);
    const QPen line(colour, 1);
    const double away = 16;
    const auto written = [&](QPointF middle, const QString& text) {
        QRectF plate(0, 0, metrics.horizontalAdvance(text) + 10, metrics.height());
        plate.moveCenter(middle);
        painter.fillRect(plate, Appearance::colour(Appearance::style().canvas));
        painter.setPen(colour);
        painter.drawText(plate, Qt::AlignCenter, text);
    };
    const auto arrow = [&](QPointF tip, QPointF inwards) {
        const QPointF across(-inwards.y(), inwards.x());
        painter.drawLine(tip, tip + inwards * 7 + across * 3);
        painter.drawLine(tip, tip + inwards * 7 - across * 3);
    };
    painter.setPen(line);
    const double y = box.top() - away, x = box.left() - away;
    painter.drawLine(QPointF(box.left(), box.top() - 4), QPointF(box.left(), y - 4));
    painter.drawLine(QPointF(box.right(), box.top() - 4), QPointF(box.right(), y - 4));
    painter.drawLine(QPointF(box.left(), y), QPointF(box.right(), y));
    arrow({box.left(), y}, {1, 0});
    arrow({box.right(), y}, {-1, 0});
    painter.drawLine(QPointF(box.left() - 4, box.top()), QPointF(x - 4, box.top()));
    painter.drawLine(QPointF(box.left() - 4, box.bottom()), QPointF(x - 4, box.bottom()));
    painter.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
    arrow({x, box.top()}, {0, 1});
    arrow({x, box.bottom()}, {0, -1});
    written({box.center().x(), y}, wide);
    painter.translate(x, box.center().y());
    painter.rotate(-90);
    written({0, 0}, high);
    painter.restore();
}

// ---- currents and heat over the board -------------------------------------------------

void BoardView::setPowerMap(std::shared_ptr<const ctrlboard::io::PowerMap> map) {
    m_powerMap = std::move(map);
    m_powerImages.clear();
    if (m_powerMap) {
        for (const ctrlboard::io::PowerMap::Grid& grid : m_powerMap->grids) {
            QImage image(grid.columns, grid.rows, QImage::Format_ARGB32);
            for (int r = 0; r < grid.rows; ++r) {
                std::memcpy(image.scanLine(r), grid.colours.data() + static_cast<std::ptrdiff_t>(r) * grid.columns, static_cast<std::size_t>(grid.columns) * 4);
            }
            m_powerImages.push_back(std::move(image));
        }
    }
    update();
}

namespace {
QString powerFigure(const ctrlboard::io::PowerMap& map, double value) {
    const int decimals = std::abs(value) < 10 ? 2 : std::abs(value) < 100 ? 1 : 0;
    const QString number = QLocale().toString(value, 'f', decimals);
    return map.view == ctrlboard::io::PowerView::Drop ? number + QStringLiteral(" mV")
           : map.view == ctrlboard::io::PowerView::Density ? number + QStringLiteral(" A/mm\u00b2") : number + QStringLiteral(" \u00b0C");
}
}  // namespace

QString BoardView::powerText(Point place) const {
    if (!m_powerMap) return QString();
    const int layers = m_session.board.copperLayers;
    double value = 0;
    // The layer that lies on top, as it is seen; the heat has its one layer whether that is shown or not.
    for (int k = 0; k < layers; ++k) {
        const int layer = m_flipped ? layers - 1 - k : k;
        if (m_powerMap->view != ctrlboard::io::PowerView::Temperature && !layerVisible(layer)) continue;
        if (ctrlboard::io::powerValueAt(*m_powerMap, place, layer, value)) return powerFigure(*m_powerMap, value);
    }
    return QString();
}

// In board coordinates, over the picture of the board: that one darkened, so that the colours are what is seen.
void BoardView::paintPowerMap(QPainter& painter) {
    const Board& board = m_session.board;
    const bool heat = m_powerMap->view == ctrlboard::io::PowerView::Temperature;
    painter.save();
    if (!heat) {
        QPolygonF edge;
        for (Point p : board.outline) edge << mm(p);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(12, 16, 22, 175));
        painter.drawPolygon(edge);
    }
    for (int k = 0; k < board.copperLayers; ++k) {
        const int layer = m_flipped ? k : board.copperLayers - 1 - k;   // the nearest last
        if (!heat && !layerVisible(layer)) continue;
        painter.setOpacity(heat ? 0.72 : 1);
        for (std::size_t g = 0; g < m_powerMap->grids.size(); ++g) {
            const ctrlboard::io::PowerMap::Grid& grid = m_powerMap->grids[g];
            if (grid.layer != layer) continue;
            painter.setRenderHint(QPainter::SmoothPixmapTransform, heat);
            painter.drawImage(QRectF(toMm(grid.corner.x), toMm(grid.corner.y), grid.cell * grid.columns / 1e6, grid.cell * grid.rows / 1e6), m_powerImages[g]);
        }
        painter.setOpacity(1);
        painter.setBrush(Qt::NoBrush);
        for (const ctrlboard::io::PowerMap::Stroke& stroke : m_powerMap->strokes) {
            if (stroke.layer != layer) continue;
            painter.setPen(QPen(QColor::fromRgba(stroke.colour), toMm(stroke.width), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPolygonF line;
            for (Point p : stroke.points) line << mm(p);
            painter.drawPolyline(line);
        }
    }
    painter.setPen(Qt::NoPen);
    for (const ctrlboard::io::PowerMap::Dot& dot : m_powerMap->dots) {
        painter.setBrush(QColor::fromRgba(dot.colour));
        painter.drawEllipse(mm(dot.at), toMm(dot.diameter) / 2, toMm(dot.diameter) / 2);
    }
    painter.restore();
}

// The scale of its colours in the lower left corner, and what is under the mouse.
void BoardView::paintPowerScale(QPainter& painter) {
    painter.save();
    const QFont font = Appearance::font(12);
    const QFontMetrics metrics(font);
    painter.setFont(font);
    const QString name = m_powerMap->view == ctrlboard::io::PowerView::Drop ? tr("Voltage lost") : m_powerMap->view == ctrlboard::io::PowerView::Density ? tr("Current density") : tr("Temperature");
    const QRect plate(12, height() - 74, 236, 62);
    painter.setPen(QPen(QColor(255, 255, 255, 60), 1));
    painter.setBrush(QColor(16, 20, 26, 235));
    painter.drawRoundedRect(plate, 5, 5);
    painter.setPen(Qt::white);
    painter.drawText(plate.adjusted(10, 6, -10, 0), Qt::AlignLeft | Qt::AlignTop, name);
    if (m_cursorInside) painter.drawText(plate.adjusted(10, 6, -10, 0), Qt::AlignRight | Qt::AlignTop, powerText(m_cursor));
    const QRect bar(plate.left() + 10, plate.top() + 10 + metrics.height(), plate.width() - 20, 10);
    for (int x = 0; x < bar.width(); ++x) painter.fillRect(bar.left() + x, bar.top(), 1, bar.height(), QColor::fromRgba(ctrlboard::io::powerColour(static_cast<double>(x) / bar.width())));
    painter.drawText(QRect(bar.left(), bar.bottom() + 2, bar.width(), metrics.height()), Qt::AlignLeft | Qt::AlignTop, powerFigure(*m_powerMap, m_powerMap->low));
    painter.drawText(QRect(bar.left(), bar.bottom() + 2, bar.width(), metrics.height()), Qt::AlignRight | Qt::AlignTop, powerFigure(*m_powerMap, m_powerMap->high));
    painter.restore();
}

// Digits are commands of the window (2D, 3D); while something is drawn they are its size.
bool BoardView::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride && m_tool == Tool::Draw && !m_drawPoints.empty() && m_drawKind != DrawKind::Dimension && m_drawKind != DrawKind::Arc) {
        auto* key = static_cast<QKeyEvent*>(event);
        const bool plain = (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
        if (plain && key->text().size() == 1 && key->text().front().isDigit()) {
            event->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

// The corners clicked so far become a keepout area on every layer, when they are at least three.
void BoardView::keepoutFinish() {
    if (m_keepoutCorners.size() >= 3) {
        m_session.checkpoint();
        Board& board = m_session.board;
        if (m_areaKind == AreaKind::Cutout) {
            board.cutouts.push_back(m_keepoutCorners);
            m_selection = {Selection::Kind::Cutout, static_cast<int>(board.cutouts.size()) - 1};
        } else if (m_areaKind == AreaKind::Pour) {
            // Copper of the net that is lit (or GND, or the first net) on the layer worked on; its window opens next.
            Zone zone;
            zone.outline = m_keepoutCorners;
            zone.layer = m_activeLayer;
            int ground = 0;
            for (std::size_t n = 1; n < board.nets.size(); ++n) {
                if (board.nets[n].name == "GND") ground = static_cast<int>(n);
            }
            zone.net = m_highlightedNet > 0 ? m_highlightedNet : ground > 0 ? ground : (board.nets.size() > 1 ? 1 : 0);
            board.zones.push_back(zone);
            m_selection = {Selection::Kind::Zone, static_cast<int>(board.zones.size()) - 1};
            m_newPour = true;
        } else if (m_areaKind == AreaKind::RuleArea) {
            RuleArea area;
            area.name = "area " + std::to_string(board.ruleAreas.size() + 1);
            area.outline = m_keepoutCorners;
            board.ruleAreas.push_back(area);
            m_selection = {Selection::Kind::RuleArea, static_cast<int>(board.ruleAreas.size()) - 1};
        } else {
            board.keepouts.push_back({-1, m_keepoutCorners});
            m_selection = {Selection::Kind::Keepout, static_cast<int>(board.keepouts.size()) - 1};
        }
        m_group.clear();
        emit selectionChanged();
        finishEdit();
    }
    m_keepoutCorners.clear();
    update();
    if (m_newPour) {
        m_newPour = false;
        emit pourDrawn(m_selection.index);
    }
}

bool BoardView::stepBack() {
    // While a track is drawn, as KiCad's Backspace: the last piece (or via) laid goes, the track goes on from
    // where it was; with nothing laid yet the track is given up.
    if (m_routing) {
        if (m_routeSteps.empty()) {
            m_routing = false;
            setHighlightedNet(0);
            m_routePreview.clear();
            if (m_routeChanged) finishEdit();
            update();
            return true;
        }
        RouteStep step = std::move(m_routeSteps.back());
        m_routeSteps.pop_back();
        Board& board = m_session.board;
        board.tracks = std::move(step.tracks);
        board.vias = std::move(step.vias);
        m_routeLast = step.last;
        m_routeBefore = step.before;
        setActiveLayer(step.layer);
        m_routePreview.clear();
        m_shoveValid = false;
        finishEdit();
        m_routing = true;  // finishEdit may tidy; the track is still being drawn
        update();
        return true;
    }
    if (m_tool == Tool::Draw && m_drawKind == DrawKind::Polygon && !m_drawPoints.empty()) {
        m_drawPoints.pop_back();
        update();
        return true;
    }
    if (m_tool == Tool::Keepout && !m_keepoutCorners.empty()) {
        m_keepoutCorners.pop_back();
        update();
        return true;
    }
    if (m_pairing) {
        pairBack();
        return true;
    }
    if (m_bundling) {
        bundleBack();
        return true;
    }
    return false;
}

bool BoardView::finishDrawing() {
    if (m_tool == Tool::Keepout && !m_keepoutCorners.empty()) {
        keepoutFinish();
        return true;
    }
    if (m_tool == Tool::Draw && m_drawKind == DrawKind::Polygon && !m_drawPoints.empty()) {
        drawFinish();
        return true;
    }
    if (m_pairing) {
        pairFinish();
        return true;
    }
    if (m_tool == Tool::Bundle && !m_bundleLanes.empty()) {
        if (!m_bundling && m_bundleLanes.size() >= 2) bundleBegin();
        else bundleFinish();
        return true;
    }
    if (m_routing) {
        routeFinish();
        return true;
    }
    return false;
}

// What is selected moves by the step, as one step of undo: footprints with the tracks and vias of their
// group, a track, a via or a drawing. Locked things stay. False when nothing selected can move.
bool BoardView::moveSelectedBy(Point step) {
    if (m_dragging || m_routing) return false;
    Board& board = m_session.board;
    const auto by = [&](Point p) { return Point{p.x + step.x, p.y + step.y}; };
    m_session.checkpoint();
    if (m_selection.kind == Selection::Kind::Footprint) {
        std::set<int> groups;
        for (int index : m_group) {
            if (index < 0 || index >= static_cast<int>(board.footprints.size())) continue;
            Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
            if (footprint.locked) continue;
            footprint.position = by(footprint.position);
            // Its group and every group around it: copper of an outer group goes along too.
            for (int g = footprint.group, steps = 0; g != 0 && g != m_enteredGroup && steps < 1000; g = board.groupParents.count(g) ? board.groupParents.at(g) : 0, ++steps) groups.insert(g);
        }
        for (Track& track : board.tracks) {
            if (track.group != 0 && groups.count(track.group) && !track.locked) track.a = by(track.a), track.b = by(track.b);
        }
        for (Via& via : board.vias) {
            if (via.group != 0 && groups.count(via.group) && !via.locked) via.position = by(via.position);
        }
    } else if (m_selection.kind == Selection::Kind::Track && m_selection.index < static_cast<int>(board.tracks.size())) {
        Track& track = board.tracks[static_cast<std::size_t>(m_selection.index)];
        if (!track.locked) track.a = by(track.a), track.b = by(track.b);
    } else if (m_selection.kind == Selection::Kind::Via && m_selection.index < static_cast<int>(board.vias.size())) {
        Via& via = board.vias[static_cast<std::size_t>(m_selection.index)];
        if (!via.locked) via.position = by(via.position);
    } else if (m_selection.kind == Selection::Kind::Drawing && m_selection.index < static_cast<int>(board.drawings.size())) {
        FootprintGraphic& drawing = board.drawings[static_cast<std::size_t>(m_selection.index)];
        drawing.a = by(drawing.a);
        drawing.b = by(drawing.b);
        for (Point& corner : drawing.points) corner = by(corner);
    } else if (m_selection.kind == Selection::Kind::Cutout && m_selection.index < static_cast<int>(board.cutouts.size())) {
        for (Point& corner : board.cutouts[static_cast<std::size_t>(m_selection.index)]) corner = by(corner);
    } else {
        m_session.forgetCheckpoint();  // nothing that moves
        return false;
    }
    emit selectionChanged();
    finishEdit();
    return true;
}

void BoardView::keyPressEvent(QKeyEvent* event) {
    // Arrows move what is selected one step of the grid, as in KiCad: footprints (with the tracks and vias of
    // their group), a track, a via or a drawing. Locked things stay.
    const int arrow = event->key();
    if ((arrow == Qt::Key_Left || arrow == Qt::Key_Right || arrow == Qt::Key_Up || arrow == Qt::Key_Down) && !m_3d && m_tool == Tool::Select &&
        !m_dragging && !m_routing && m_selection.kind != Selection::Kind::None) {
        const Coord g = m_grid;
        Point step = arrow == Qt::Key_Left ? Point{-g, 0} : arrow == Qt::Key_Right ? Point{g, 0} : arrow == Qt::Key_Up ? Point{0, g} : Point{0, -g};
        if (m_flipped) step.x = -step.x;   // seen from below, left is the other way
        moveSelectedBy(step);
        return;
    }
    if (m_tool == Tool::Draw && !m_drawPoints.empty() && m_drawKind != DrawKind::Dimension && m_drawKind != DrawKind::Arc &&
        (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier && event->text().size() == 1 && event->text().front().isDigit()) {
        emit exactSizeWanted(event->text());
        return;
    }
    // The keys of these are commands of the window (Tools -> While Drawing), which can be given other keys;
    // these are for when the command has none.
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && finishDrawing()) return;
    if (event->key() == Qt::Key_Backspace && stepBack()) return;
    if (m_pairing && event->key() == Qt::Key_V) {
        pairVia();
        return;
    }
    if (m_bundling && event->key() == Qt::Key_V) {
        bundleVia();
        return;
    }
    if (m_bundling && event->key() == Qt::Key_B) {
        changeBundleSpacing(event->modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1);
        return;
    }
    if (event->key() == Qt::Key_F && event->modifiers() == Qt::NoModifier && completeRoute()) return;
    if (event->key() == Qt::Key_H && event->modifiers() == Qt::NoModifier && (m_routing || m_bundling)) {
        switchHug();
        return;
    }
    if (event->key() == Qt::Key_M && event->modifiers() == Qt::NoModifier && switchBundleMatch()) return;
    if (event->key() == Qt::Key_W && nextWidth(event->modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1)) return;
    if (event->key() == Qt::Key_Escape && m_floating) {
        endFloating(false);
        return;
    }
    if (event->key() == Qt::Key_Escape && !m_dragging && m_tool == Tool::Select && m_selection.kind == Selection::Kind::None && leaveGroup()) return;
    if (event->key() == Qt::Key_M && event->modifiers() == Qt::NoModifier && m_tool == Tool::Select && startMove()) return;
    if (event->key() == Qt::Key_U && event->modifiers() == Qt::NoModifier && m_tool == Tool::Select && selectConnection()) return;
    // As KiCad: Esc in the middle of a drag puts everything back where it was.
    if (event->key() == Qt::Key_Escape && m_dragging) {
        m_dragging = false;
        m_dragCorner = -1;
        m_dragTrackIndex = -1;
        m_dragTrackCorner = false;
        m_dragTracks.clear();
        m_dragVias.clear();
        if (m_dragMoved) {
            m_dragMoved = false;
            m_session.takeBack();  // given up, not a step to redo
            m_session.notify();
        }
        update();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (m_tuning) {
            tuneFinish(false);
        } else if (m_pairing) {
            pairFinish();
        } else if (m_tool == Tool::Bundle && !m_bundleLanes.empty()) {
            bundleFinish();
        } else if (m_routing && m_scribbling) {
            m_scribbling = m_scribblePressed = false;   // only the line drawn by hand is given up
            update();
        } else if (m_routing) {
            routeFinish();
        } else if (m_tool != Tool::Select) {
            setTool(Tool::Select);
        } else {
            select({});
        }
        return;
    }
    // The corners of the bumps: rounded, cut at 45 degrees, right-angled, and round again.
    if (event->key() == Qt::Key_Slash && m_tuning) {
        using ctrlboard::route::Corners;
        m_tuneCorners = m_tuneCorners == Corners::Round ? Corners::Cut : m_tuneCorners == Corners::Cut ? Corners::Square : Corners::Round;
        setMeanderCorners(m_tuneCorners);
        tuneMove(m_cursor);
        return;
    }
    // As KiCad: Ctrl+/ switches arc corners on and off while routing (or with the route tool).
    if (event->key() == Qt::Key_Slash && (event->modifiers() & Qt::ControlModifier) && (m_routing || m_tool == Tool::Route)) {
        m_arcCorners = !m_arcCorners;
        emit arcCornersChanged(m_arcCorners);
        emit hint(m_arcCorners ? tr("Corners of the track become arcs (Ctrl+/ for sharp corners again).") : tr("Sharp corners (Ctrl+/ for arcs)."));
        return;
    }
    if (event->key() == Qt::Key_V && m_routing) {
        routeVia(event->modifiers() & Qt::ShiftModifier);  // with Shift only to the next layer: a blind or buried via
        return;
    }
    QWidget::keyPressEvent(event);
}

// ---- editing ------------------------------------------------------------------

// ---- copy and paste ---------------------------------------------------------------

bool BoardView::copySelected() {
    const Board& board = m_session.board;
    Clipboard copied;
    if (m_selection.kind == Selection::Kind::Footprint && !m_group.empty()) {
        std::set<int> groups;
        for (int index : m_group) {
            if (index < 0 || index >= static_cast<int>(board.footprints.size())) continue;
            copied.footprints.push_back(board.footprints[static_cast<std::size_t>(index)]);
            for (int g = board.footprints[static_cast<std::size_t>(index)].group, steps = 0; g != 0 && g != m_enteredGroup && steps < 1000; g = board.groupParents.count(g) ? board.groupParents.at(g) : 0, ++steps) groups.insert(g);
        }
        // The tracks and vias of their groups go along, as they are moved along.
        for (const Track& track : board.tracks) {
            if (track.group != 0 && groups.count(track.group)) copied.tracks.push_back(track);
        }
        for (const Via& via : board.vias) {
            if (via.group != 0 && groups.count(via.group)) copied.vias.push_back(via);
        }
        copied.origin = copied.footprints.empty() ? Point{} : copied.footprints.front().position;
    } else if (m_selection.kind == Selection::Kind::Track && m_selection.index < static_cast<int>(board.tracks.size())) {
        copied.tracks.push_back(board.tracks[static_cast<std::size_t>(m_selection.index)]);
        copied.origin = copied.tracks.front().a;
    } else if (m_selection.kind == Selection::Kind::Via && m_selection.index < static_cast<int>(board.vias.size())) {
        copied.vias.push_back(board.vias[static_cast<std::size_t>(m_selection.index)]);
        copied.origin = copied.vias.front().position;
    } else if (m_selection.kind == Selection::Kind::Drawing && m_selection.index < static_cast<int>(board.drawings.size())) {
        copied.drawings.push_back(board.drawings[static_cast<std::size_t>(m_selection.index)]);
        copied.origin = copied.drawings.front().a;
    }
    if (copied.empty()) return false;
    for (Footprint& footprint : copied.footprints) footprint.group = 0, footprint.locked = false;
    for (Track& track : copied.tracks) track.group = 0, track.locked = false;
    for (Via& via : copied.vias) via.group = 0, via.locked = false;
    for (FootprintGraphic& drawing : copied.drawings) drawing.group = 0;
    m_clipboard = std::move(copied);
    if (m_quietCopy) return true;
    // Also on the clipboard of the system, with the names of the nets, so another window can paste it.
    Board carrier;
    carrier.name = std::to_string(m_clipboard.origin.x) + " " + std::to_string(m_clipboard.origin.y);
    carrier.nets = board.nets;
    carrier.footprints = m_clipboard.footprints;
    carrier.tracks = m_clipboard.tracks;
    carrier.vias = m_clipboard.vias;
    carrier.drawings = m_clipboard.drawings;
    try {
        auto* data = new QMimeData;
        data->setData(QStringLiteral("application/x-ctrlboard-board"), QByteArray::fromStdString(ctrlboard::io::writeBoard(carrier)));
        QGuiApplication::clipboard()->setMimeData(data);
    } catch (const std::exception&) {
    }
    return true;
}

// What a window of the program put on the clipboard of the system; its nets are found again by name.
void BoardView::takeSystemClipboard() {
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    if (!data || !data->hasFormat(QStringLiteral("application/x-ctrlboard-board"))) return;
    try {
        Board carrier = ctrlboard::io::readBoard(data->data(QStringLiteral("application/x-ctrlboard-board")).toStdString());
        Board& board = m_session.board;
        const auto net = [&](int index) {
            if (index <= 0 || index >= static_cast<int>(carrier.nets.size())) return 0;
            return board.addNet(carrier.nets[static_cast<std::size_t>(index)].name);
        };
        Clipboard taken;
        for (Footprint footprint : carrier.footprints) {
            for (Pad& pad : footprint.pads) pad.net = net(pad.net);
            taken.footprints.push_back(std::move(footprint));
        }
        for (Track track : carrier.tracks) {
            track.net = net(track.net);
            taken.tracks.push_back(track);
        }
        for (Via via : carrier.vias) {
            via.net = net(via.net);
            taken.vias.push_back(via);
        }
        taken.drawings = carrier.drawings;
        long long x = 0, y = 0;
        if (std::sscanf(carrier.name.c_str(), "%lld %lld", &x, &y) == 2) taken.origin = {static_cast<Coord>(x), static_cast<Coord>(y)};
        if (!taken.empty()) m_clipboard = std::move(taken);
    } catch (const std::exception&) {
    }
}

void BoardView::cutSelected() {
    if (copySelected()) deleteSelected();
}

void BoardView::duplicateSelected() {
    const Clipboard kept = m_clipboard;
    m_quietCopy = true;
    const bool copied = copySelected();
    m_quietCopy = false;
    if (!copied) return;
    m_pasteOwn = true;
    paste();
    m_pasteOwn = false;
    m_clipboard = kept;  // Duplicate leaves the clipboard as it was
}

void BoardView::paste() {
    if (m_3d) return;
    Board& board = m_session.board;
    m_session.checkpoint();
    if (!m_pasteOwn) takeSystemClipboard();  // may add nets: after the checkpoint, so undo takes them back too
    if (m_clipboard.empty()) {
        m_session.forgetCheckpoint();
        return;
    }
    const Point at = snapped(rect().contains(m_mouseAt) ? toBoard(QPointF(m_mouseAt)) : m_cursor);
    const Point shift{at.x - m_clipboard.origin.x, at.y - m_clipboard.origin.y};
    const auto moved = [&](Point p) { return Point{p.x + shift.x, p.y + shift.y}; };
    // A new reference for each part: its letters, then the number after the highest one on the board.
    const auto nextReference = [&](const std::string& reference) {
        std::string prefix;
        for (char c : reference) {
            if (std::isdigit(static_cast<unsigned char>(c))) break;
            prefix += c;
        }
        int highest = 0;
        for (const Footprint& footprint : board.footprints) {
            if (footprint.reference.rfind(prefix, 0) != 0) continue;
            const std::string rest = footprint.reference.substr(prefix.size());
            if (!rest.empty() && std::all_of(rest.begin(), rest.end(), [](unsigned char c) { return std::isdigit(c); })) {
                highest = std::max(highest, std::atoi(rest.c_str()));
            }
        }
        return prefix + std::to_string(highest + 1);
    };
    std::vector<int> pasted;
    for (Footprint footprint : m_clipboard.footprints) {
        footprint.position = moved(footprint.position);
        footprint.reference = nextReference(footprint.reference);
        board.footprints.push_back(std::move(footprint));
        pasted.push_back(static_cast<int>(board.footprints.size()) - 1);
    }
    m_groupTracks.clear();
    m_groupVias.clear();
    m_groupAreas.clear();
    for (Track track : m_clipboard.tracks) {
        track.a = moved(track.a);
        track.b = moved(track.b);
        track.id = 0;   // a dimension holds on to the one that was copied, not to the copy
        board.tracks.push_back(track);
        m_groupTracks.push_back({static_cast<int>(board.tracks.size()) - 1, track});
    }
    for (Via via : m_clipboard.vias) {
        via.position = moved(via.position);
        via.id = 0;
        board.vias.push_back(via);
        m_groupVias.push_back({static_cast<int>(board.vias.size()) - 1, via});
    }
    for (FootprintGraphic drawing : m_clipboard.drawings) {
        drawing.a = moved(drawing.a);
        drawing.b = moved(drawing.b);
        for (Point& corner : drawing.points) corner = moved(corner);
        drawing.id = 0;
        board.drawings.push_back(drawing);
    }
    if (pasted.empty()) {
        // A track, via or drawing alone: put where the mouse is, selected.
        if (!m_clipboard.tracks.empty()) m_selection = {Selection::Kind::Track, static_cast<int>(board.tracks.size()) - 1};
        else if (!m_clipboard.vias.empty()) m_selection = {Selection::Kind::Via, static_cast<int>(board.vias.size()) - 1};
        else m_selection = {Selection::Kind::Drawing, static_cast<int>(board.drawings.size()) - 1};
        m_group.clear();
        m_groupTracks.clear();
        m_groupVias.clear();
        m_groupAreas.clear();
        emit selectionChanged();
        finishEdit();
        return;
    }
    // Footprints hang on the cursor until a click.
    m_group = pasted;
    m_selection = {Selection::Kind::Footprint, pasted.front()};
    m_floating = true;
    m_dragging = true;
    m_dragMoved = true;
    m_autoFit = false;
    m_dragFrom = rect().contains(m_mouseAt) ? m_mouseAt : mapFromGlobal(QCursor::pos());
    m_dragOrigin = board.footprints[static_cast<std::size_t>(pasted.front())].position;
    m_groupOrigin.clear();
    for (int index : m_group) m_groupOrigin.push_back(board.footprints[static_cast<std::size_t>(index)].position);
    emit selectionChanged();
    emit hint(tr("Click to put it down, R turns it, Esc takes it back."));
    m_session.notify();
}

void BoardView::endFloating(bool keep) {
    if (!m_floating) return;
    m_floating = false;
    m_dragging = false;
    emit hint(QString());   // "click to put it down" is over
    m_groupTracks.clear();
    m_groupVias.clear();
    m_groupAreas.clear();
    if (keep) {
        finishEdit();
    } else if (m_floatingMove) {
        // A move given up: everything back where it was, still selected, nothing to redo.
        m_session.takeBack();
        m_session.notify();
    } else {
        m_session.takeBack();
        m_group.clear();
        m_selection = {};
        emit selectionChanged();
        m_session.notify();
    }
    m_floatingMove = false;
    update();
}

void BoardView::selectAll() {
    if (m_floating) endFloating(true);
    std::vector<int> all;
    const Board& board = m_session.board;
    for (int f = 0; f < static_cast<int>(board.footprints.size()); ++f) {
        const bool front = board.footprints[static_cast<std::size_t>(f)].side == Side::Front;
        if (layerVisible(front ? 0 : board.copperLayers - 1)) all.push_back(f);
    }
    selectFootprints(all);
}

bool BoardView::nearestCorner(Point& at) {
    std::vector<Point>* corners = selectedCorners();
    if (!corners || corners->empty()) return false;
    double best = std::numeric_limits<double>::max();
    for (Point corner : *corners) {
        const double away = std::hypot(static_cast<double>(corner.x - m_cursor.x), static_cast<double>(corner.y - m_cursor.y));
        if (away < best) best = away, at = corner;
    }
    return true;
}

bool BoardView::moveCornerTo(Point fromOrigin) {
    Point was;
    if (!nearestCorner(was)) return false;
    m_session.checkpoint();
    std::vector<Point>* corners = selectedCorners();   // again: the checkpoint may have copied the board
    for (Point& corner : *corners) {
        if (corner == was) {
            corner = {m_session.board.gridOrigin.x + fromOrigin.x, m_session.board.gridOrigin.y + fromOrigin.y};
            break;
        }
    }
    m_session.notify();
    return true;
}

// As KiCad's Get and Move Footprint: the footprint comes to the cursor and hangs on it until a click.
bool BoardView::getAndMove(int index) {
    if (m_floating || m_dragging || m_routing || m_3d || index < 0 || index >= static_cast<int>(m_session.board.footprints.size())) return false;
    if (m_session.board.footprints[static_cast<std::size_t>(index)].locked) return false;
    selectFootprints({index});
    m_session.checkpoint();
    const QPoint mouse = rect().contains(m_mouseAt) ? m_mouseAt : rect().center();
    m_session.board.footprints[static_cast<std::size_t>(index)].position = snapped(toBoard(mouse));
    beginFootprintDrag(mouse);
    m_floating = true;
    m_floatingMove = true;
    m_dragMoved = true;
    m_autoFit = false;
    m_session.notify();
    emit hint(tr("Click to put it down, R turns it, Esc takes it back."));
    return true;
}

bool BoardView::pickUpAtCursor(const std::vector<int>& indices) {
    if (m_floating || m_dragging || m_routing || m_3d || indices.empty()) return false;
    selectFootprints(indices);
    if (m_group.empty()) return false;
    Board& board = m_session.board;
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    for (int index : m_group) {
        const QRectF room = padBox(board.footprints[static_cast<std::size_t>(index)]).normalized();
        minX = std::min(minX, room.left()), maxX = std::max(maxX, room.right());
        minY = std::min(minY, room.top()), maxY = std::max(maxY, room.bottom());
    }
    m_session.checkpoint();
    const QPoint mouse = rect().contains(m_mouseAt) ? m_mouseAt : rect().center();
    const Point to = snapped(toBoard(mouse));
    const Point shift = snapped({to.x - static_cast<Coord>((minX + maxX) / 2), to.y - static_cast<Coord>((minY + maxY) / 2)});
    for (int index : m_group) {
        Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
        if (!footprint.locked) footprint.position = {footprint.position.x + shift.x, footprint.position.y + shift.y};
    }
    beginFootprintDrag(mouse);
    m_floating = true;
    m_floatingMove = true;
    m_dragMoved = true;
    m_autoFit = false;
    m_session.notify();
    emit hint(tr("Click to put it down, R turns it, Esc takes it back."));
    return true;
}

// As KiCad's M: the selected footprints hang on the cursor until a click puts them down; Esc takes them back.
bool BoardView::startMove() {
    if (m_floating || m_dragging || m_routing || m_3d || m_selection.kind != Selection::Kind::Footprint ||
        m_selection.index >= static_cast<int>(m_session.board.footprints.size())) {
        return false;
    }
    m_session.checkpoint();
    beginFootprintDrag(rect().contains(m_mouseAt) ? m_mouseAt : mapFromGlobal(QCursor::pos()));
    m_floating = true;
    m_floatingMove = true;
    m_dragMoved = true;
    m_autoFit = false;
    emit hint(tr("Click to put it down, R turns it, Esc takes it back."));
    return true;
}

void BoardView::rotateSelected() {
    if (m_selection.kind == Selection::Kind::Part) {
        m_session.checkpoint();
        MechPart& part = m_session.board.parts[m_selection.index];
        part.rotation = std::fmod(part.rotation + 90.0, 360.0);
        emit selectionChanged();
        finishEdit();
        return;
    }
    if (m_selection.kind != Selection::Kind::Footprint) {
        return;
    }
    if (!m_floating) m_session.checkpoint();  // what hangs on the cursor turns within its paste
    // A group that is selected whole turns as one block around the footprint that was picked, with the
    // tracks and vias that belong to it. Footprints picked one by one each turn where they stand.
    Board& board = m_session.board;
    const int group = pickGroup(board.footprints[m_selection.index].group);
    const auto members = std::count_if(board.footprints.begin(), board.footprints.end(), [&](const Footprint& f) { return board.inGroup(f.group, group); });
    const bool whole = group != 0 && static_cast<std::size_t>(members) == m_group.size() &&
                       std::all_of(m_group.begin(), m_group.end(), [&](int index) { return board.inGroup(board.footprints[index].group, group); });
    if (!whole || board.rotateGroup(group, board.footprints[m_selection.index].position) == 0) {
        for (int index : m_group) {
            Footprint& footprint = board.footprints[index];
            if (!footprint.locked) {
                footprint.rotation = std::fmod(footprint.rotation + 90.0, 360.0);
            }
        }
    }
    if (m_floating) {
        // It goes on hanging on the cursor from where it is now.
        m_dragFrom = rect().contains(m_mouseAt) ? m_mouseAt : mapFromGlobal(QCursor::pos());
        m_dragOrigin = board.footprints[static_cast<std::size_t>(m_selection.index)].position;
        m_groupOrigin.clear();
        for (int index : m_group) m_groupOrigin.push_back(board.footprints[static_cast<std::size_t>(index)].position);
        emit selectionChanged();
        update();
        return;
    }
    emit selectionChanged();
    finishEdit();
}

std::vector<Point>* BoardView::selectedCorners() {
    Board& board = m_session.board;
    const std::size_t index = static_cast<std::size_t>(std::max(0, m_selection.index));
    if (m_selection.kind == Selection::Kind::Keepout && index < board.keepouts.size()) return &board.keepouts[index].outline;
    if (m_selection.kind == Selection::Kind::Cutout && index < board.cutouts.size()) return board.cutouts[index].size() <= 40 ? &board.cutouts[index] : nullptr;
    if (m_selection.kind == Selection::Kind::Outline && board.outline.size() >= 3 && board.outline.size() <= 40) {
        // With an edge connector its tab would come apart; the size of the board is then changed in its window.
        const bool tabs = std::any_of(board.footprints.begin(), board.footprints.end(), [](const Footprint& f) { return f.locked && ctrlboard::core::isEdgeConnector(f); });
        return tabs ? nullptr : &board.outline;
    }
    if (m_selection.kind == Selection::Kind::RuleArea && index < board.ruleAreas.size()) return &board.ruleAreas[index].outline;
    if (m_selection.kind == Selection::Kind::Zone && index < board.zones.size() && board.zones[index].outline.size() >= 3) return &board.zones[index].outline;
    return nullptr;
}

std::vector<int> BoardView::keepoutsUnderSelection() const {
    std::vector<int> found;
    const Board& board = m_session.board;
    if (m_selection.kind != Selection::Kind::Footprint) return found;
    for (std::size_t k = 0; k < board.keepouts.size(); ++k) {
        const Keepout& keepout = board.keepouts[k];
        if (!keepout.parts || keepout.outline.size() < 3) continue;
        bool inside = false;
        for (int index : m_group) {
            if (index < 0 || index >= static_cast<int>(board.footprints.size())) continue;
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(index)];
            const QRectF box = padBox(footprint);
            // A corner or the middle of the part in the area, or a corner of the area in the part.
            for (const QPointF& corner : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight(), box.center()}) {
                inside = inside || ctrlboard::core::insidePolygon(Vec2{corner.x(), corner.y()}, keepout.outline);
            }
            for (Point p : keepout.outline) inside = inside || box.contains(QPointF(static_cast<double>(p.x), static_cast<double>(p.y)));
        }
        if (inside) found.push_back(static_cast<int>(k));
    }
    return found;
}

void BoardView::flipSelected() {
    Board& copper = m_session.board;
    // Tracks and vias selected together (Shift+click, U): to the other side as one block, about their middle.
    if (m_selection.kind == Selection::Kind::Track || m_selection.kind == Selection::Kind::Via) {
        trueUpCopperSet();
        Coord low = std::numeric_limits<Coord>::max(), high = std::numeric_limits<Coord>::min();
        for (int t : m_trackSet) low = std::min({low, copper.tracks[t].a.x, copper.tracks[t].b.x}), high = std::max({high, copper.tracks[t].a.x, copper.tracks[t].b.x});
        for (int v : m_viaSet) low = std::min(low, copper.vias[v].position.x), high = std::max(high, copper.vias[v].position.x);
        if (low > high) return;
        m_session.checkpoint();
        if (copper.flipBlock({}, m_trackSet, m_viaSet, snapped({(low + high) / 2, 0})) == 0) m_session.forgetCheckpoint();
        emit selectionChanged();
        finishEdit();
        return;
    }
    if (m_selection.kind != Selection::Kind::Footprint) {
        return;
    }
    m_session.checkpoint();
    // A group that is selected whole goes to the other side as one block, mirrored about the footprint
    // that was picked, with its tracks and vias. Footprints picked one by one each flip where they stand.
    Board& board = m_session.board;
    const int group = pickGroup(board.footprints[m_selection.index].group);
    const auto members = std::count_if(board.footprints.begin(), board.footprints.end(), [&](const Footprint& f) { return board.inGroup(f.group, group); });
    const bool whole = group != 0 && static_cast<std::size_t>(members) == m_group.size() &&
                       std::all_of(m_group.begin(), m_group.end(), [&](int index) { return board.inGroup(board.footprints[index].group, group); });
    if (!whole && m_group.size() > 1) {
        // Several footprints picked: as KiCad, one block mirrored about the middle of their pads, with the tracks
        // and vias that lie wholly among them, so a routed block keeps its routing.
        QRectF room;
        for (int index : m_group) room = room.isNull() ? padBox(board.footprints[index]).normalized() : room.united(padBox(board.footprints[index]).normalized());
        const auto inside = [&](Point p) { return room.contains(QPointF(static_cast<double>(p.x), static_cast<double>(p.y))); };
        std::vector<int> tracks, vias;
        for (int t = 0; t < static_cast<int>(board.tracks.size()); ++t) if (inside(board.tracks[t].a) && inside(board.tracks[t].b)) tracks.push_back(t);
        for (int v = 0; v < static_cast<int>(board.vias.size()); ++v) if (inside(board.vias[v].position)) vias.push_back(v);
        board.flipBlock(m_group, tracks, vias, snapped({static_cast<Coord>(room.center().x()), 0}));
    } else if (!whole || board.flipGroup(group, board.footprints[m_selection.index].position) == 0) {
        for (int index : m_group) {
            Footprint& footprint = board.footprints[index];
            if (!footprint.locked) {
                footprint.side = footprint.side == Side::Front ? Side::Back : Side::Front;
            }
        }
    }
    emit selectionChanged();
    finishEdit();
}

void BoardView::deleteSelected() {
    Board& board = m_session.board;
    if (m_selection.kind == Selection::Kind::None) {
        return;
    }
    // Several tracks and vias: all that are not locked go, as one step of undo.
    trueUpCopperSet();
    if (m_trackSet.size() + m_viaSet.size() > 1 && !m_floating && !m_dragging) {
        std::vector<int> tracks = m_trackSet, vias = m_viaSet;
        std::sort(tracks.rbegin(), tracks.rend());
        std::sort(vias.rbegin(), vias.rend());
        m_session.checkpoint();
        for (int t : tracks) if (t < static_cast<int>(board.tracks.size()) && !board.tracks[t].locked) board.tracks.erase(board.tracks.begin() + t);
        for (int v : vias) if (v < static_cast<int>(board.vias.size()) && !board.vias[v].locked) board.vias.erase(board.vias.begin() + v);
        m_selection = {};
        m_trackSet.clear();
        m_viaSet.clear();
        emit selectionChanged();
        finishEdit();
        return;
    }
    if ((m_selection.kind == Selection::Kind::Track && board.tracks[m_selection.index].locked) ||
        (m_selection.kind == Selection::Kind::Via && board.vias[m_selection.index].locked)) {
        return;  // locked: it stays
    }
    if (m_selection.kind == Selection::Kind::Outline) {
        emit hint(tr("A board needs its outline: draw another one in its place."));
        return;
    }
    // As KiCad: Delete in the middle of a move or a paste deletes what is moved; it is one step of undo with
    // the move, back to before it.
    bool inMove = false;
    if (m_floating) {
        m_floating = false;
        inMove = true;
    } else if (m_dragging) {
        inMove = m_dragMoved;
    }
    if (m_dragging) {
        m_dragging = false;
        m_dragMoved = false;
        m_dragCorner = -1;
        m_dragTrackIndex = -1;
        m_dragTrackCorner = false;
        m_dragTracks.clear();
        m_dragVias.clear();
        m_groupTracks.clear();
        m_groupVias.clear();
        m_groupAreas.clear();
    }
    if (!inMove) m_session.checkpoint();
    if (m_selection.kind == Selection::Kind::Footprint) {
        // From the highest index down, so that the others keep theirs. Locked ones stay.
        std::vector<int> group = m_group;
        std::sort(group.rbegin(), group.rend());
        for (int index : group) {
            // An edge connector is locked to the edge so that it is not moved off it; it goes with its tab.
            if (ctrlboard::core::isEdgeConnector(board.footprints[index])) {
                ctrlboard::core::removeEdgeConnector(board, index);
            } else if (!board.footprints[index].locked) {
                board.footprints.erase(board.footprints.begin() + index);
            }
        }
    } else if (m_selection.kind == Selection::Kind::Drawing) {
        // With the rest of its group: a dimension goes whole.
        const int group = board.drawings[m_selection.index].group;
        if (group != 0) {
            board.drawings.erase(std::remove_if(board.drawings.begin(), board.drawings.end(), [&](const FootprintGraphic& g) { return g.group == group; }), board.drawings.end());
        } else {
            board.drawings.erase(board.drawings.begin() + m_selection.index);
        }
    } else if (m_selection.kind == Selection::Kind::Keepout) {
        board.keepouts.erase(board.keepouts.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Cutout) {
        board.cutouts.erase(board.cutouts.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::RuleArea) {
        board.ruleAreas.erase(board.ruleAreas.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Zone) {
        board.zones.erase(board.zones.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Track) {
        board.tracks.erase(board.tracks.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Part) {
        board.parts.erase(board.parts.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Dimension) {
        board.dimensions.erase(board.dimensions.begin() + m_selection.index);
    } else {
        board.vias.erase(board.vias.begin() + m_selection.index);
    }
    m_selection = {};
    m_group.clear();
    emit selectionChanged();
    finishEdit();
}

void BoardView::routeClick(Point cursor) {
    Board& board = m_session.board;
    if (!m_routing) {
        Anchor anchor = anchorAt(cursor);
        if (anchor.found && anchor.net <= 0) {
            // A pad of no net, as on a board drawn without a schematic: the track starts a net of its own.
            m_session.checkpoint();
            m_routeChanged = true;
            anchor.net = giveNetToPadAt(cursor);
            if (anchor.net > 0) {
                emit hint(tr("This pad had no net: the track starts the net %1.").arg(QString::fromStdString(board.nets[static_cast<std::size_t>(anchor.net)].name)));
            }
        } else {
            m_routeChanged = false;
        }
        if (!anchor.found || anchor.net <= 0) {
            emit hint(tr("A track starts on a pad, a via or the end of a track that has a net."));
            return;
        }
        m_routing = true;
        m_routeSteps.clear();
        m_routeNet = anchor.net;
        m_routeLast = anchor.point;
        m_routeStart = anchor.point;
        m_routeBefore = {0, 0};
        m_routeWidth = 0;
        m_posture = ctrlboard::route::Posture::Any;
        m_postureFixed = false;
        if (anchor.layer >= 0) {
            setActiveLayer(anchor.layer);
        }
        m_routeStartLayer = m_activeLayer;
        // On from the end of a track it is as wide as that one (as in Altium); a narrowed bit beside a pad is no guide.
        const Coord own = board.trackWidthOn(m_routeNet, m_activeLayer);
        bool goesOn = false;
        const bool anchorIsPad = std::any_of(board.footprints.begin(), board.footprints.end(), [&](const Footprint& part) {
            return std::any_of(part.pads.begin(), part.pads.end(), [&](const Pad& pad) { return pad.net == m_routeNet && padPosition(part, pad) == m_routeLast; });
        });
        std::map<Coord, double> lengths;   // of the net, by width
        for (const Track& track : board.tracks) {
            if (track.net != m_routeNet || track.teardrop || (track.width == board.rules.neckWidthUsed() && track.width != own)) continue;
            lengths[track.width] += std::hypot(static_cast<double>(track.b.x - track.a.x), static_cast<double>(track.b.y - track.a.y));
            if (track.layer != m_activeLayer || !(track.a == m_routeLast || track.b == m_routeLast)) continue;
            if (anchorIsPad) continue;   // a stub in the pad is no guide
            goesOn = true;
            m_routeWidth = track.width == own ? 0 : track.width;
        }
        // Out of a pad or a via of a net that is drawn otherwise than its rules say, as on many boards from another program:
        // as wide as most of the net.
        double whole = 0;
        for (const auto& [width, length] : lengths) whole += length;
        if (!goesOn && whole > 0 && lengths[own] < whole / 5) {
            m_routeWidth = std::max_element(lengths.begin(), lengths.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
        }
        setHighlightedNet(m_routeNet);
        emit hint(tr("/ switches which piece comes first, V sets a via under the mouse, F finishes the track, W makes it wider, H runs it beside another one, Ctrl leaves the grid. With the button held the way is drawn freely."));
        return;
    }
    // A click on a pad of no net brings that pad into the net of the track, and the track ends there.
    if (const Anchor under = anchorAt(cursor); under.found && under.net <= 0) {
        if (!m_routeChanged) {
            m_session.checkpoint();
            m_routeChanged = true;
        }
        giveNetToPadAt(cursor, m_routeNet);
    }
    // Looked up before the new track exists: its own end is not a place to land on.
    const RouteTarget target = routeTarget(cursor);
    bool blocked = false;
    const std::vector<Point> path = routePath(cursor, &blocked);
    const Point end = path.back();
    if (end == m_routeLast) {
        return;
    }
    if (blocked && m_walk) {
        // As KiCad: what breaks a rule is shown in red and not laid. With walking around off it is laid as drawn.
        m_routePreview = path;
        m_routeBlocked = true;
        emit hint(tr("There is no way to there within the rules of the board: another layer (V sets a via), or something has to move."));
        update();
        return;
    }
    if (!m_routeChanged) {
        m_session.checkpoint();
        m_routeChanged = true;
    }
    m_routeSteps.push_back({board.tracks, board.vias, m_routeLast, m_activeLayer, m_routeBefore});
    const std::vector<Coord> widths = m_routeWidths, bows = m_routeBows;   // as routePath has just said
    const std::vector<Point> drawn = routeLine(path);
    if (m_shoveValid) {
        board.tracks = m_shoved;   // the tracks in the way, pushed aside
        board.vias = m_shovedVias; // and the vias, stepped aside
        m_shoveValid = false;
    }
    for (std::size_t i = 1; i < path.size(); ++i) {
        if (!(path[i - 1] == path[i])) {
            if (i <= bows.size() && bows[i - 1] != 0) {
                Track arc{m_routeNet, m_activeLayer, path[i - 1], path[i], routeWidthNow()};
                arc.bow = bows[i - 1];
                board.tracks.push_back(arc);
            } else if (i <= widths.size() && widths[i - 1] > 0) {
                // Narrowed beside a pad, between neighbours too close for its width.
                board.tracks.push_back({m_routeNet, m_activeLayer, path[i - 1], path[i], widths[i - 1]});
            } else {
                layTrack(board, m_routeNet, m_activeLayer, path[i - 1], path[i], m_routeWidth);   // parted where an area has a track width of its own
            }
        }
    }
    if (m_arcCorners) {
        // The corners of what was laid, and the one where it meets what was laid before, become arcs.
        std::vector<Point> corners;
        corners.push_back(m_routeLast);
        for (std::size_t i = 1; i + 1 < path.size(); ++i) corners.push_back(path[i]);
        std::vector<std::size_t> touching;
        for (std::size_t i = 0; i < board.tracks.size(); ++i) {
            const Track& track = board.tracks[i];
            if (track.net != m_routeNet || track.layer != m_activeLayer) continue;
            if (std::any_of(corners.begin(), corners.end(), [&](Point c) { return track.a == c || track.b == c; })) touching.push_back(i);
        }
        const Coord width = routeWidthNow();
        ctrlboard::route::roundCorners(board, touching, m_arcRadius > 0 ? m_arcRadius : std::max<Coord>(3 * width, fromMm(0.5)));
    }
    for (std::size_t i = drawn.size() - 1; i > 0; --i) {
        if (drawn[i - 1] == drawn[i]) continue;
        const double x = static_cast<double>(drawn[i].x - drawn[i - 1].x), y = static_cast<double>(drawn[i].y - drawn[i - 1].y), l = std::hypot(x, y);
        m_routeBefore = {x / l, y / l};
        break;
    }
    m_posture = ctrlboard::route::Posture::Any;
    m_postureFixed = false;
    m_routeLast = end;
    m_routePreview.clear();
    if (blocked) {
        emit hint(tr("This piece of track breaks a rule of the board: there is no way around here. Ctrl+Z takes it back."));
    }
    // Ending on a pad, via or track end of the net finishes the track.
    if (target.landing && target.point == end) {
        if (m_removeOldWay && !m_routeSteps.empty()) {
            std::vector<Track> mine;
            for (const Track& track : board.tracks) {
                const auto& old = m_routeSteps.front().tracks;
                if (track.net == m_routeNet && std::none_of(old.begin(), old.end(), [&](const Track& was) {
                        return was.net == track.net && was.layer == track.layer && was.width == track.width && was.a == track.a && was.b == track.b;
                    })) mine.push_back(track);
            }
            const int gone = ctrlboard::route::removeOldWay(board, m_routeNet, mine, m_routeStart, m_routeStartLayer, end, m_activeLayer);
            if (gone > 0) emit hint(tr("The old way was taken off. Ctrl+Z brings it back."));
        }
        routeFinish();
    } else {
        update();
    }
}

// ---- a differential pair in one stroke ----------------------------------------------

namespace {


// `to` moved on to the nearest of the eight directions from `from`.
Point alongEighth(Point from, Point to) {
    const double dx = static_cast<double>(to.x - from.x), dy = static_cast<double>(to.y - from.y);
    const double length = std::hypot(dx, dy);
    if (length <= 0) return from;
    const double step = 3.14159265358979323846 / 4;
    const double angle = std::round(std::atan2(dy, dx) / step) * step;
    const double ux = std::cos(angle), uy = std::sin(angle);
    const double reach = dx * ux + dy * uy;
    return {from.x + static_cast<Coord>(std::llround(ux * reach)), from.y + static_cast<Coord>(std::llround(uy * reach))};
}

}  // namespace

bool BoardView::pairPads(const Anchor& anchor, Point pads[2]) const {
    // The pad of the other net of the pair that lies nearest, no further than 5 mm: the two the pair starts from or ends on.
    const Board& board = m_session.board;
    const int other = anchor.net == m_pairNets[0] ? m_pairNets[1] : m_pairNets[0];
    double nearest = 5e6;
    Point found{};
    bool any = false, onPad = false;
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) {
            if (pad.net == anchor.net && padPosition(footprint, pad) == anchor.point) onPad = true;
            if (pad.net != other) continue;
            const Point at = padPosition(footprint, pad);
            const double away = std::hypot(static_cast<double>(at.x - anchor.point.x), static_cast<double>(at.y - anchor.point.y));
            if (away > 0 && away < nearest) {
                nearest = away;
                found = at;
                any = true;
            }
        }
    }
    if (!any || !onPad) return false;   // the end of a track is no pad: the pair goes on from where it is
    pads[anchor.net == m_pairNets[0] ? 0 : 1] = anchor.point;
    pads[anchor.net == m_pairNets[0] ? 1 : 0] = found;
    return true;
}

std::vector<Point> BoardView::pairAxisTo(Point cursor, const Point* endPads) const {
    std::vector<Point> axis = m_pairAxis;
    if (!axis.empty()) {
        // As with one track: a straight and a slanted piece up to the mouse, or up to between the two pads the
        // pair ends on, which it reaches (and leaves) square to the line between them.
        const Point from = axis.back();
        Point to = snapped(cursor);
        ctrlboard::route::HandOptions options;
        options.posture = m_posture;
        options.fixed = m_postureFixed;
        const auto square = [](const Point pads[2], ctrlboard::core::Vec2& direction, double& half) {
            const double x = static_cast<double>(pads[1].x - pads[0].x), y = static_cast<double>(pads[1].y - pads[0].y), l = std::hypot(x, y);
            if (l > 0) direction = {-y / l, x / l};
            half = l;   // room for the two to come together
        };
        if (axis.size() >= 2) {
            const Point before = axis[axis.size() - 2];
            const double x = static_cast<double>(from.x - before.x), y = static_cast<double>(from.y - before.y), l = std::hypot(x, y);
            options.before = {x / l, y / l};
        } else if (m_pairFromPads) {
            square(m_pairPads, options.startAxis, options.startHalf);
        }
        if (endPads) {
            to = {(endPads[0].x + endPads[1].x) / 2, (endPads[0].y + endPads[1].y) / 2};
            square(endPads, options.endAxis, options.endHalf);
        } else {
            // Nearly in line with the last corner: exactly.
            const double reach = pixelsToNm(6);
            if (std::abs(static_cast<double>(cursor.x - from.x)) < reach) to.x = from.x;
            if (std::abs(static_cast<double>(cursor.y - from.y)) < reach) to.y = from.y;
        }
        if (to == from) return axis;
        // The first shape whose corners leave room for both tracks.
        const Board& board = m_session.board;
        const Coord width = board.trackWidthOn(m_pairNets[0], m_activeLayer);
        const Coord out = (pairGapOn(board, m_pairNets[0], m_pairNets[1], m_activeLayer, width) + width) / 2;
        for (const std::vector<Point>& shape : ctrlboard::route::handShapes(from, to, options)) {
            std::vector<Point> whole = axis;
            whole.insert(whole.end(), shape.begin() + 1, shape.end());
            try {
                offsetPair(whole, out);
                return whole;
            } catch (const std::invalid_argument&) {
                // too sharp or too short for two
            }
        }
        if (endPads) {
            axis.push_back(to);
        } else if (const Point next = alongEighth(from, to); !(next == from)) {
            axis.push_back(next);
        }
    }
    return axis;
}

bool BoardView::pairEnds(Point cursor, Point pads[2]) const {
    const Anchor anchor = anchorAt(cursor);
    return anchor.found && (anchor.net == m_pairNets[0] || anchor.net == m_pairNets[1]) && pairPads(anchor, pads) && !(m_pairFromPads && pads[0] == m_pairPads[0]);
}

bool BoardView::pairLay(const std::vector<Point>& axis, const Point* endPads, bool* pushedAll) {
    Board& board = m_session.board;
    if (axis.size() < 2) return false;
    // As wide and as far apart as the class of the pair asks for on this layer.
    const Coord width = board.trackWidthOn(m_pairNets[0], m_activeLayer);
    PairPaths paths;
    try {
        paths = offsetPair(axis, (pairGapOn(board, m_pairNets[0], m_pairNets[1], m_activeLayer, width) + width) / 2);
    } catch (const std::invalid_argument&) {
        return false;
    }
    // The positive track goes on the side its pad is on; without pads, on the left.
    bool positiveLeft = true;
    if (m_pairFromPads) {
        const double dx = static_cast<double>(axis[1].x - axis[0].x), dy = static_cast<double>(axis[1].y - axis[0].y);
        positiveLeft = dx * static_cast<double>(m_pairPads[0].y - axis[0].y) - dy * static_cast<double>(m_pairPads[0].x - axis[0].x) >= 0;
    }
    m_pairPositiveLeft = positiveLeft;
    if (!m_pairChanged) {
        m_session.checkpoint();
        m_pairChanged = true;
        m_pairBaseTracks = board.tracks;
        m_pairBaseVias = board.vias;
    }
    // The stroke so far is laid anew, so every corner is a corner of both.
    std::vector<Track> laid;
    for (int half = 0; half < 2; ++half) {
        const std::vector<Point>& path = (half == 0) == positiveLeft ? paths.left : paths.right;
        const int net = m_pairNets[half];
        const auto piece = [&](Point a, Point b) {
            if (!(a == b)) laid.push_back({net, m_activeLayer, a, b, width});
        };
        if (m_pairFromPads) piece(m_pairPads[half], path.front());
        for (std::size_t i = 1; i < path.size(); ++i) piece(path[i - 1], path[i]);
        if (endPads) piece(path.back(), endPads[half]);
    }
    board.tracks = m_pairBaseTracks;
    board.vias = m_pairBaseVias;
    if (m_shove) {
        // Both tracks push what is in their way aside; where that cannot be done they are laid as they are
        // and the rule check shows what is in the way.
        const ctrlboard::route::Shove pushed = ctrlboard::route::shoveMany(board, laid);
        if (pushed.ok) {
            board.tracks = pushed.tracks;
            board.vias = pushed.vias;
        }
        if (pushedAll) *pushedAll = pushed.ok;
    }
    board.tracks.insert(board.tracks.end(), laid.begin(), laid.end());
    return true;
}

void BoardView::pairClick(Point cursor) {
    Board& board = m_session.board;
    const Anchor anchor = anchorAt(cursor);
    if (!m_pairing) {
        const std::vector<DiffPair> pairs = findDiffPairs(board);
        const auto pair = std::find_if(pairs.begin(), pairs.end(), [&](const DiffPair& known) {
            return anchor.found && (known.positive == anchor.net || known.negative == anchor.net);
        });
        if (pair == pairs.end()) {
            emit hint(tr("A pair starts on a pad or a track end of a net of a differential pair: two nets of one name ending in P and N, + and -, or DP and DM."));
            return;
        }
        m_pairing = true;
        m_posture = ctrlboard::route::Posture::Any;
        m_postureFixed = false;
        m_pairChanged = false;
        m_pairNets[0] = pair->positive;
        m_pairNets[1] = pair->negative;
        // Between the two pads when the other one is near; else where the click was.
        m_pairFromPads = pairPads(anchor, m_pairPads);
        m_pairAxis = {m_pairFromPads ? Point{(m_pairPads[0].x + m_pairPads[1].x) / 2, (m_pairPads[0].y + m_pairPads[1].y) / 2} : anchor.point};
        if (anchor.layer >= 0) setActiveLayer(anchor.layer);
        setHighlightedNet(anchor.net);
        update();
        return;
    }
    // A click on a pad of the pair with the other pad beside it ends the stroke between the two.
    Point endPads[2];
    const bool ends = pairEnds(cursor, endPads);
    std::vector<Point> axis = pairAxisTo(cursor, ends ? endPads : nullptr);
    if (axis.size() == m_pairAxis.size()) return;
    m_posture = ctrlboard::route::Posture::Any;
    m_postureFixed = false;
    // A piece that runs into something: as with one track, what is in the way is pushed aside when that
    // is on and goes; else, with walking around on, the piece goes round it, both tracks together.
    if (m_walk) {
        const Coord width = board.trackWidthOn(m_pairNets[0], m_activeLayer);
        const Coord fat = pairGapOn(board, m_pairNets[0], m_pairNets[1], m_activeLayer, width) + 2 * width;
        const Point from = m_pairAxis.back(), to = axis.back();
        // Checked against the board as it was before this stroke; the stroke itself is laid again anyway.
        Board before = board;
        if (m_pairChanged) {
            before.tracks = m_pairBaseTracks;
            before.vias = m_pairBaseVias;
        }
        bool pushedAll = false;
        bool clear = true;
        for (std::size_t i = m_pairAxis.size(); clear && i < axis.size(); ++i) {
            clear = ctrlboard::route::pairIsClear(before, m_pairNets[0], m_pairNets[1], m_activeLayer, axis[i - 1], axis[i], fat);
        }
        if (!clear &&
            !(m_shove && pairLay(axis, ends ? endPads : nullptr, &pushedAll) && pushedAll)) {
            // Out of the pads and on to them square to the line between the two, so that each track comes to its own
            // pad without running past the other; the way around lies between.
            const auto squareTo = [](const Point pads[2], Point middle, Point other) {
                const double x = static_cast<double>(pads[1].x - pads[0].x), y = static_cast<double>(pads[1].y - pads[0].y), l = std::max(1.0, std::hypot(x, y));
                const double sign = -y * static_cast<double>(other.x - middle.x) + x * static_cast<double>(other.y - middle.y) < 0 ? -1 : 1;
                const double out = l + 250'000;
                return Point{middle.x + static_cast<Coord>(std::llround(-y / l * out * sign)), middle.y + static_cast<Coord>(std::llround(x / l * out * sign))};
            };
            const Point leave = m_pairFromPads && m_pairAxis.size() == 1 ? squareTo(m_pairPads, from, to) : from;
            const Point arrive = ends ? squareTo(endPads, to, from) : to;
            for (const auto& [first, last] : {std::pair{leave, arrive}, std::pair{from, arrive}, std::pair{leave, to}, std::pair{from, to}}) {
                const std::vector<Point> around = ctrlboard::route::walkAroundPair(before, m_pairNets[0], m_pairNets[1], m_activeLayer, first, last, fat);
                if (around.size() < 2) continue;
                std::vector<Point> walked = m_pairAxis;
                walked.insert(walked.end(), around.begin(), around.end());
                walked.push_back(to);
                // Corners on a straight run and points twice are no corners.
                for (std::size_t i = 1; i < walked.size();) {
                    const Point p = walked[i - 1], q = walked[i];
                    const bool twice = p == q;
                    const bool on = !twice && i + 1 < walked.size() && !(q == walked[i + 1]) && (q.x - p.x) * (walked[i + 1].y - q.y) == (q.y - p.y) * (walked[i + 1].x - q.x) &&
                                    static_cast<double>(q.x - p.x) * static_cast<double>(walked[i + 1].x - q.x) + static_cast<double>(q.y - p.y) * static_cast<double>(walked[i + 1].y - q.y) > 0;
                    if (twice || on) walked.erase(walked.begin() + static_cast<std::ptrdiff_t>(i));
                    else ++i;
                }
                if (pairLay(walked, ends ? endPads : nullptr)) {
                    m_pairAxis = walked;
                    if (ends) pairFinish();
                    else update();
                    return;
                }
            }
        }
    }
    if (!pairLay(axis, ends ? endPads : nullptr)) {
        emit hint(tr("The two tracks cannot turn like this here: the corner is too sharp or the piece before it too short."));
        return;
    }
    m_pairAxis = axis;
    if (ends) {
        pairFinish();
    } else {
        update();
    }
}

void BoardView::pairVia(int toLayer, bool blind) {
    Board& board = m_session.board;
    if (board.copperLayers < 2) return;
    const int next = toLayer >= 0 ? toLayer : (m_activeLayer == 0 ? board.copperLayers - 1 : 0);
    if (next == m_activeLayer) return;
    // Shift+V: just these two layers; otherwise the shortest span of the rules that joins them.
    const auto [first, last] = blind ? std::pair{std::min(next, m_activeLayer), std::max(next, m_activeLayer)} : viaSpanBetween(board, next, m_activeLayer);
    const bool partial = !(first == 0 && last == board.copperLayers - 1);
    if (m_pairAxis.size() < 2) {
        emit hint(tr("Lay a piece of the pair first: the two vias go at its end."));
        return;
    }
    // The two vias stand at the end of the line, one to each side of it and as far apart as the
    // rules ask of two vias of different nets; each track turns out to its own.
    const Point end = m_pairAxis.back();
    const Point before = m_pairAxis[m_pairAxis.size() - 2];
    const double dx = static_cast<double>(end.x - before.x), dy = static_cast<double>(end.y - before.y), length = std::hypot(dx, dy);
    // Of the area with rules of its own the pair ends in, else of the nets.
    const std::pair<Coord, Coord> sizes[2] = {board.viaSizeAt(m_pairNets[0], end), board.viaSizeAt(m_pairNets[1], end)};
    const Coord diameter = std::max(sizes[0].first, sizes[1].first);
    const Coord drill = std::max(sizes[0].second, sizes[1].second);
    const Coord apart = std::max(diameter + board.clearanceBetween(m_pairNets[0], m_pairNets[1]), drill + board.rules.holeToHole);
    const double out = static_cast<double>(apart) / 2 + 500;   // half a micrometre spare for the rounding
    const double nx = -dy / length * out, ny = dx / length * out;
    const double sign = m_pairPositiveLeft ? 1 : -1;
    Point vias[2] = {{end.x + static_cast<Coord>(std::llround(nx * sign)), end.y + static_cast<Coord>(std::llround(ny * sign))},
                     {end.x - static_cast<Coord>(std::llround(nx * sign)), end.y - static_cast<Coord>(std::llround(ny * sign))}};
    if (!pairLay(m_pairAxis, vias)) return;
    for (int half = 0; half < 2; ++half) {
        Via via{m_pairNets[half], vias[half], sizes[half].first, sizes[half].second};
        if (partial) {
            setViaLayers(board, via, first, last);
            sizeIfMicro(board, via);
        }
        board.vias.push_back(via);
    }
    // The pair goes on from the two vias on the other layer; what is laid so far stays as it is.
    setActiveLayer(next);
    m_pairPads[0] = vias[0];
    m_pairPads[1] = vias[1];
    m_pairFromPads = true;
    m_pairAxis = {end};
    m_pairBaseTracks = board.tracks;
    m_pairBaseVias = board.vias;
    update();
}

void BoardView::pairBack() {
    if (m_pairAxis.size() < 2) return;
    m_pairAxis.pop_back();
    if (m_pairAxis.size() >= 2) {
        pairLay(m_pairAxis, nullptr);
    } else if (m_pairChanged) {
        m_session.board.tracks = m_pairBaseTracks;
        m_session.board.vias = m_pairBaseVias;
    }
    update();
}

void BoardView::pairFinish() {
    if (!m_pairing) return;
    m_pairing = false;
    m_pairAxis.clear();
    setHighlightedNet(0);
    if (m_pairChanged) finishEdit();
    m_pairChanged = false;
    update();
}

Coord BoardView::tuneTarget(int net) const {
    const Board& board = m_session.board;
    for (const Board::LengthGroup& group : board.lengthGroups) {
        const std::vector<int> nets = lengthGroupNets(board, group);
        if (std::find(nets.begin(), nets.end(), net) == nets.end()) continue;
        if (group.target > 0) return group.target;
        const LengthGroupState state = lengthGroupState(board, group);
        if (state.reference > 0) return static_cast<Coord>(std::llround(state.reference));
    }
    const auto set = m_tuneTargets.find(net);
    return set == m_tuneTargets.end() ? 0 : set->second;
}

double BoardView::tunedLength() const {
    const Board& board = m_session.board;
    const double own = netLength(board, m_tuneBase[static_cast<std::size_t>(m_tuneTrack)].net);
    return m_tunePair > 0 ? (own + netLength(board, m_tunePair)) / 2 : own;
}

void BoardView::tuneClick(Point cursor, bool askTarget, bool alone) {
    Board& board = m_session.board;
    if (m_tuning) {
        tuneFinish(m_tuneFolded);
        return;
    }
    // The track under the mouse, on the layers shown.
    int index = -1;
    for (const Selection& hit : hitsAt(cursor)) {
        if (hit.kind == Selection::Kind::Track) {
            index = hit.index;
            break;
        }
    }
    if (index < 0 || index >= static_cast<int>(board.tracks.size())) {
        emit hint(tr("Tune length: click a track of the net to make longer."));
        return;
    }
    const Track& track = board.tracks[static_cast<std::size_t>(index)];
    // A track of a differential pair with its partner beside it: both are folded together; with Ctrl it alone.
    const int partner = alone ? -1 : ctrlboard::route::pairPartner(board, index);
    m_tunePair = partner >= 0 ? board.tracks[static_cast<std::size_t>(partner)].net : 0;
    const double now = m_tunePair > 0 ? (netLength(board, track.net) + netLength(board, m_tunePair)) / 2 : netLength(board, track.net);
    QString net = QString::fromStdString(board.nets[static_cast<std::size_t>(track.net)].name);
    if (m_tunePair > 0) net += QStringLiteral(" + ") + QString::fromStdString(board.nets[static_cast<std::size_t>(m_tunePair)].name);
    Coord target = askTarget ? 0 : tuneTarget(track.net);
    if (target <= 0) {
        bool ok = false;
        const auto set = m_tuneTargets.find(track.net);
        const double suggested = set != m_tuneTargets.end() ? toMm(set->second) : std::ceil(now / 1e6 + 1);
        QInputDialog dialog(this);
        dialog.setObjectName(QStringLiteral("tuneTarget"));
        dialog.setWindowTitle(tr("Tune Length"));
        dialog.setLabelText(tr("Length of %1 (now %2 mm), mm:").arg(net).arg(now / 1e6, 0, 'f', 3));
        dialog.setInputMode(QInputDialog::DoubleInput);
        dialog.setDoubleDecimals(3);
        dialog.setDoubleRange(0.001, 100000);
        dialog.setDoubleValue(suggested);
        ok = dialog.exec() == QDialog::Accepted;
        if (!ok) return;
        target = fromMm(dialog.doubleValue());
        m_tuneTargets[track.net] = target;
    }
    m_tuning = true;
    m_tuneFolded = false;
    m_tuneTrack = index;
    m_tuneLength = target;
    m_tuneCorners = meanderCorners();
    m_tuneBase = board.tracks;
    m_tuneVias = board.vias;
    setHighlightedNet(track.net);
    tuneMove(cursor);
}

ctrlboard::route::Corners BoardView::meanderCorners() {
    using ctrlboard::route::Corners;
    return static_cast<Corners>(std::clamp(QSettings().value(QStringLiteral("board/meanderCorners"), static_cast<int>(Corners::Round)).toInt(), 0, 2));
}

void BoardView::setMeanderCorners(ctrlboard::route::Corners corners) { QSettings().setValue(QStringLiteral("board/meanderCorners"), static_cast<int>(corners)); }

void BoardView::tuneMove(Point cursor) {
    Board& board = m_session.board;
    board.tracks = m_tuneBase;
    board.vias = m_tuneVias;
    m_tuneFolded = false;
    const Track track = m_tuneBase[static_cast<std::size_t>(m_tuneTrack)];
    QString net = QString::fromStdString(board.nets[static_cast<std::size_t>(track.net)].name);
    if (m_tunePair > 0) net += QStringLiteral(" + ") + QString::fromStdString(board.nets[static_cast<std::size_t>(m_tunePair)].name);
    const double now = tunedLength();
    // Where along the track the mouse is, and how far to which side of it.
    const double dx = static_cast<double>(track.b.x - track.a.x), dy = static_cast<double>(track.b.y - track.a.y), length = std::hypot(dx, dy);
    if (length <= 0) return;
    const double px = static_cast<double>(cursor.x - track.a.x), py = static_cast<double>(cursor.y - track.a.y);
    const double along = (px * dx + py * dy) / length, across = (-px * dy + py * dx) / length;
    const Coord height = std::max<Coord>(static_cast<Coord>(std::llround(std::abs(across))), 2 * track.width);
    const int onSide = across >= 0 ? 1 : -1;
    const ctrlboard::route::TuneResult result =
        m_tunePair > 0 ? ctrlboard::route::tunePairLengthAt(board, m_tuneTrack, m_tuneLength, height, 0, m_tuneCorners, onSide, std::clamp(along, 0.0, length), m_shove)
                       : ctrlboard::route::tuneLengthAt(board, m_tuneTrack, m_tuneLength, height, 0, m_tuneCorners, onSide, std::clamp(along, 0.0, length), m_shove);
    if (result.done) {
        m_tuneFolded = true;
        emit hint(tr("%1: %2 mm of %3 mm, %4 bumps up to %5 mm high. Click keeps it, Esc drops it.")
                      .arg(net).arg(result.lengthMm, 0, 'f', 3).arg(toMm(m_tuneLength), 0, 'f', 3).arg(result.bumps).arg(toMm(height), 0, 'f', 2));
    } else if (now + 1000 >= static_cast<double>(m_tuneLength)) {
        emit hint(tr("%1 is %2 mm, as long as %3 mm already. Esc ends.").arg(net).arg(now / 1e6, 0, 'f', 3).arg(toMm(m_tuneLength), 0, 'f', 3));
    } else {
        emit hint(tr("%1: %2 mm of %3 mm - %4. Move the mouse further from the track (higher bumps) or to its other side.")
                      .arg(net).arg(now / 1e6, 0, 'f', 3).arg(toMm(m_tuneLength), 0, 'f', 3).arg(findings::inLanguage(result.reason)));
    }
    update();
}

void BoardView::tuneFinish(bool keep) {
    if (!m_tuning) return;
    m_tuning = false;
    Board& board = m_session.board;
    if (keep) {
        std::vector<Track> folded = std::move(board.tracks);
        std::vector<Via> vias = std::move(board.vias);
        board.tracks = m_tuneBase;
        board.vias = m_tuneVias;
        m_session.checkpoint();
        board.tracks = std::move(folded);
        board.vias = std::move(vias);
        finishEdit();
    } else {
        board.tracks = m_tuneBase;
        board.vias = m_tuneVias;
    }
    m_tuneBase.clear();
    m_tuneVias.clear();
    m_tuneFolded = false;
    setHighlightedNet(0);
    update();
}

bool BoardView::routeToCursor() {
    // As KiCad: the via goes where the mouse is, the track up to there is laid with it. Not when the mouse has
    // not moved since the last corner, or is somewhere else (on the list of layers).
    if (!m_routing || !m_routeMoved || !m_cursorInside) return m_routing;
    routeClick(m_cursor);
    m_routeMoved = false;
    return m_routing;   // the click may have ended the track on a pad of its net
}

void BoardView::routeVia(bool toNextLayer) {
    Board& board = m_session.board;
    if (board.copperLayers < 2) {
        return;
    }
    if (!routeToCursor()) return;
    m_routeBefore = {0, 0};   // on the new layer it may leave in any direction
    if (!m_routeChanged) {
        m_session.checkpoint();
        m_routeChanged = true;
    }
    m_routeSteps.push_back({board.tracks, board.vias, m_routeLast, m_activeLayer, m_routeBefore});
    const auto [viaDiameter, viaDrill] = board.viaSizeAt(m_routeNet, m_routeLast);
    Via via{m_routeNet, m_routeLast, viaDiameter, viaDrill};
    if (toNextLayer && board.copperLayers > 2) {
        // Only to the layer below (from the back to the one above it): a blind or buried via.
        const int next = m_activeLayer + 1 < board.copperLayers ? m_activeLayer + 1 : m_activeLayer - 1;
        setViaLayers(board, via, m_activeLayer, next);
        sizeIfMicro(board, via);   // a micro via, when the rules have one
        board.vias.push_back(via);
        setActiveLayer(next);
    } else {
        board.vias.push_back(via);
        // Front and back swap; from an inner layer the track goes to the front.
        setActiveLayer(m_activeLayer == 0 ? board.copperLayers - 1 : 0);
    }
    update();
}

void BoardView::viaWhileDrawing(bool toNextLayer) {
    if (m_pairing) {
        const Board& board = m_session.board;
        if (toNextLayer && board.copperLayers > 2) pairVia(m_activeLayer + 1 < board.copperLayers ? m_activeLayer + 1 : m_activeLayer - 1, true);
        else pairVia();
    } else if (m_bundling) {
        bundleVia(toNextLayer && m_session.board.copperLayers > 2 ? (m_activeLayer + 1 < m_session.board.copperLayers ? m_activeLayer + 1 : m_activeLayer - 1) : -1);
    } else if (m_routing) {
        routeVia(toNextLayer);
    }
}

void BoardView::changeLayer(int layer) {
    Board& board = m_session.board;
    layer = std::clamp(layer, 0, std::max(0, board.copperLayers - 1));
    if (layer == m_activeLayer) return;
    if (m_pairing) {
        pairVia(layer);
        return;
    }
    if (m_bundling) {
        bundleVia(layer);
        return;
    }
    if (!m_routing) {
        setActiveLayer(layer);
        return;
    }
    if (!routeToCursor()) {
        setActiveLayer(layer);
        return;
    }
    m_routeBefore = {0, 0};
    if (!m_routeChanged) {
        m_session.checkpoint();
        m_routeChanged = true;
    }
    // To any layer at once: the shortest blind or buried via of the rules that joins both layers, else a
    // through via. A via of the net already standing there that joins both is used.
    const auto [viaDiameter, viaDrill] = board.viaSizeAt(m_routeNet, m_routeLast);
    Via via{m_routeNet, m_routeLast, viaDiameter, viaDrill};
    const auto [spanFirst, spanLast] = viaSpanBetween(board, layer, m_activeLayer);
    if (!(spanFirst == 0 && spanLast == board.copperLayers - 1)) {
        setViaLayers(board, via, spanFirst, spanLast);
        sizeIfMicro(board, via);
    }
    const int first = std::min(layer, m_activeLayer), last = std::max(layer, m_activeLayer);
    m_routeSteps.push_back({board.tracks, board.vias, m_routeLast, m_activeLayer, m_routeBefore});
    // A via of the net already standing there that joins both layers is used.
    const bool there = std::any_of(board.vias.begin(), board.vias.end(), [&](const Via& v) {
        return v.net == m_routeNet && v.position == m_routeLast && viaOnLayer(board, v, first) && viaOnLayer(board, v, last);
    });
    if (!there) board.vias.push_back(via);
    setActiveLayer(layer);
    update();
}

void BoardView::drawRouteGuides(QPainter& painter, const std::vector<Point>& path, bool blocked) const {
    const Board& board = m_session.board;
    painter.save();
    painter.setBrush(Qt::NoBrush);
    const auto thin = [](QColor colour, double pixels, Qt::PenStyle style = Qt::SolidLine) {
        QPen pen(colour, pixels, style);
        pen.setCosmetic(true);
        return pen;
    };
    const QColor ink = Appearance::colour(Appearance::style().canvas).lightness() < 128 ? QColor(255, 255, 255) : QColor(0, 0, 0);
    const auto inked = [&](int alpha) { return QColor(ink.red(), ink.green(), ink.blue(), alpha); };
    if (path.size() >= 2 && !(path.front() == path.back())) {
        // The clearance the track asks for, as a frame around it.
        QPainterPath middle(mm(path.front()));
        for (std::size_t i = 1; i < path.size(); ++i) middle.lineTo(mm(path[i]));
        QPainterPathStroker stroker;
        stroker.setWidth(toMm(routeWidthNow() + 2 * board.clearanceOf(m_routeNet)));
        stroker.setCapStyle(Qt::RoundCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        stroker.setCurveThreshold(0.01);
        painter.setPen(thin(blocked ? QColor(0xe5, 0x48, 0x4d) : inked(150), 1));
        painter.drawPath(stroker.createStroke(middle).simplified());
    }
    const RouteTarget target = routeTarget(m_cursor);
    if (target.landing) {
        // Where a click ends it: the pad in a frame, or a ring around the via or the track.
        painter.setPen(thin(inked(255), 2));
        if (target.pad >= 0) {
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(target.footprint)];
            const Shape shape = padShape(footprint, footprint.pads[static_cast<std::size_t>(target.pad)]);
            const Vec2 low = shape.min(), high = shape.max();
            const double room = pixelsToNm(3) / 1e6;
            painter.drawRect(QRectF(QPointF(low.x / 1e6 - room, low.y / 1e6 - room), QPointF(high.x / 1e6 + room, high.y / 1e6 + room)));
        } else {
            const double radius = pixelsToNm(9) / 1e6;
            painter.drawEllipse(mm(target.point), radius, radius);
        }
    } else {
        // What the end is in line with.
        painter.setPen(thin(QColor(0x4c, 0xc2, 0xff, 200), 1, Qt::DashLine));
        for (Point at : target.aligned) {
            if (!(at == m_routeLast)) painter.drawLine(mm(at), mm(target.point));
        }
    }
    painter.restore();
}

void BoardView::routeFinish() {
    if (!m_routing) {
        return;
    }
    m_routing = false;
    m_scribbling = m_scribblePressed = false;
    setHighlightedNet(0);
    if (m_routeChanged) {
        finishEdit();
    }
    update();
}

// ---- painting -----------------------------------------------------------------

const std::vector<Airwire>& BoardView::airwires() const {
    return copperPicture(copperKey(collectCopper(m_session.board, false), m_session.board)).airwires;
}

const BoardView::CopperPicture& BoardView::copperPicture(std::size_t key) const {
    return copperPicture(m_session.board, key, m_copperPicture, true);
}

namespace {

// Tracks that follow each other end to end with an arc among them - a meander, a rounded way - each row as one shape.
// Drawn piece by piece their copper lies over itself at every joint and all along the arcs, which shows as soon as it
// is half transparent. `taken`: the tracks that are in a row.
struct TrackRow {
    int first = -1;   // one of its tracks: net, layer
    QPainterPath shape;
};
std::vector<TrackRow> rowsWithArcs(const Board& board, std::vector<char>& taken) {
    std::vector<TrackRow> rows;
    taken.assign(board.tracks.size(), 0);
    if (std::none_of(board.tracks.begin(), board.tracks.end(), [](const Track& track) { return track.bow != 0; })) return rows;
    std::map<std::tuple<int, int, Coord, Coord>, std::vector<int>> ends;
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const Track& track = board.tracks[i];
        for (const Point end : {track.a, track.b}) ends[{track.net, track.layer, end.x, end.y}].push_back(static_cast<int>(i));
    }
    for (std::size_t i = 0; i < board.tracks.size(); ++i) {
        const Track& arc = board.tracks[i];
        if (arc.bow == 0 || arc.teardrop || taken[i]) continue;
        taken[i] = 1;
        std::vector<Point> way = trackPoints(arc);
        for (int direction = 0; direction < 2; ++direction) {
            for (;;) {
                const std::vector<int>& here = ends[{arc.net, arc.layer, way.back().x, way.back().y}];
                if (here.size() != 2) break;   // an end, or a branch
                const int next = taken[static_cast<std::size_t>(here[0])] ? here[1] : here[0];
                const Track& track = board.tracks[static_cast<std::size_t>(next)];
                if (taken[static_cast<std::size_t>(next)] || track.teardrop || track.width != arc.width) break;
                taken[static_cast<std::size_t>(next)] = 1;
                std::vector<Point> more = trackPoints(track);
                if (!(more.front() == way.back())) std::reverse(more.begin(), more.end());
                way.insert(way.end(), more.begin() + 1, more.end());
            }
            std::reverse(way.begin(), way.end());
        }
        QPainterPath line(mm(way.front()));
        for (std::size_t k = 1; k < way.size(); ++k) line.lineTo(mm(way[k]));
        QPainterPathStroker stroker;
        stroker.setWidth(toMm(arc.width));
        stroker.setCapStyle(Qt::RoundCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        stroker.setCurveThreshold(0.001);
        TrackRow row;
        row.first = static_cast<int>(i);
        row.shape = stroker.createStroke(line);
        row.shape.setFillRule(Qt::WindingFill);
        rows.push_back(std::move(row));
    }
    return rows;
}

}  // namespace

const BoardView::CopperPicture& BoardView::copperPicture(const Board& board, std::size_t key, CopperPicture& m_copperPicture,
                                                         bool withAirwires) const {
    if (key == m_copperPicture.key && m_highlightedNet == m_copperPicture.highlighted) return m_copperPicture;
    if (key != m_copperPicture.key) m_copperPicture.airwires = withAirwires ? findAirwires(board) : std::vector<Airwire>{};
    m_copperPicture.key = key;
    m_copperPicture.highlighted = m_highlightedNet;
    m_copperPicture.layers.clear();
    // Poured copper whose outlines are known is drawn as one surface; strokes laid over each other would show.
    const auto outlined = [&](const CopperItem& item) {
        return item.kind == CopperItem::Kind::Zone && item.index >= 0 && item.index < static_cast<int>(board.zones.size()) &&
               !board.zones[static_cast<std::size_t>(item.index)].filled.empty();
    };
    std::vector<char> inRow;
    for (TrackRow& row : rowsWithArcs(board, inRow)) {
        const Track& track = board.tracks[static_cast<std::size_t>(row.first)];
        CopperPicture::Piece piece;
        piece.path = std::move(row.shape);
        piece.box = piece.path.boundingRect();
        m_copperPicture.layers[track.layer][m_highlightedNet > 0 && track.net == m_highlightedNet ? 3 : 2].push_back(std::move(piece));
    }
    for (const CopperItem& item : collectCopper(board)) {
        if (item.kind == CopperItem::Kind::Track && item.index >= 0 && item.index < static_cast<int>(inRow.size()) && inRow[static_cast<std::size_t>(item.index)]) continue;
        if (item.layer < 0 || item.kind == CopperItem::Kind::Via || outlined(item)) continue;   // through-hole copper is drawn by itself
        const int group = (item.kind == CopperItem::Kind::Zone ? 0 : 2) + (m_highlightedNet > 0 && item.net == m_highlightedNet ? 1 : 0);
        CopperPicture::Piece piece;
        piece.outline = outlineOf(item.shape);
        piece.box = piece.outline.boundingRect();
        piece.convex = item.shape.kind != Shape::Kind::Polygon || isConvex(piece.outline);
        m_copperPicture.layers[item.layer][static_cast<std::size_t>(group)].push_back(std::move(piece));
    }
    for (const Zone& zone : board.zones) {
        if (zone.filled.empty() || zone.fill.empty() || zone.layer < 0 || zone.layer >= board.copperLayers) continue;
        CopperPicture::Piece piece;
        piece.path.setFillRule(Qt::OddEvenFill);
        for (const std::vector<Point>& ring : zone.filled) {
            QPolygonF polygon;
            for (Point p : ring) polygon << QPointF(toMm(p.x), toMm(p.y));
            if (!polygon.isEmpty()) polygon << polygon.front();
            piece.path.addPolygon(polygon);
        }
        piece.box = piece.path.boundingRect();
        const int group = m_highlightedNet > 0 && zone.net == m_highlightedNet ? 1 : 0;
        m_copperPicture.layers[zone.layer][static_cast<std::size_t>(group)].push_back(std::move(piece));
    }
    return m_copperPicture;
}

bool BoardView::calm() const {
    return m_calmRouting && (m_tool == Tool::Route || m_tool == Tool::Pair || m_tool == Tool::Tune || m_tool == Tool::Bundle);
}

bool BoardView::facesBack() const { return m_flipped || (m_activeLayer > 0 && m_activeLayer == m_session.board.copperLayers - 1); }

// How strongly a drawing that is no copper is seen, 0 to 1. What belongs to the side that is not worked on is faint,
// and while tracks are drawn everything is: on a dense board the texts would hide the copper.
double BoardView::presence(DrawLayer layer, bool back) const {
    if (layer == DrawLayer::Edge) return 1;
    if (calm()) return 0.16;
    const bool sided = layer == DrawLayer::Silkscreen || layer == DrawLayer::Fabrication || layer == DrawLayer::Courtyard || layer == DrawLayer::Adhesive ||
                       layer == DrawLayer::Paste || layer == DrawLayer::Mask;
    if (!sided || back == facesBack()) return 1;
    return layer == DrawLayer::Silkscreen ? 0.5 : 0.22;
}

// A drawing of a footprint or of the board in its place: lines, arcs, circles and polygons; texts are drawn apart.
void BoardView::drawPlacedGraphic(QPainter& painter, const PlacedGraphic& placed) const {
    const FootprintGraphic& g = *placed.graphic;
    if (g.kind == FootprintGraphic::Kind::Text) return;
    if (!graphicVisible(placed)) return;
    QColor colour = drawRowColour({placed.graphic->layer, placed.back, false});
    colour.setAlphaF(static_cast<float>(presence(placed.graphic->layer, placed.back)));
    const QPen pen(colour, std::max(toMm(g.width), 0.05), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    if (g.kind == FootprintGraphic::Kind::Line) {
        painter.setPen(pen);
        painter.drawLine(mm(placed.points[0]), mm(placed.points[1]));
    } else if (g.kind == FootprintGraphic::Kind::Arc) {
        QPolygonF way;
        for (Point p : placed.points) way << mm(p);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(way);
    } else if (g.kind == FootprintGraphic::Kind::Circle) {
        painter.setPen(g.filled ? Qt::NoPen : pen);
        painter.setBrush(g.filled ? QBrush(colour) : QBrush(Qt::NoBrush));
        painter.drawEllipse(mm(placed.points[0]), toMm(g.radius), toMm(g.radius));
    } else {
        QPolygonF polygon;
        for (Point p : placed.points) polygon << mm(p);
        painter.setPen(g.filled ? Qt::NoPen : pen);
        painter.setBrush(g.filled ? QBrush(colour) : QBrush(Qt::NoBrush));
        painter.drawPolygon(polygon);
    }
    painter.setBrush(Qt::NoBrush);
}

// The board as it is without the parts being dragged (and the tracks and vias that go with them), made once
// when a drag begins: the picture kept under the drag is drawn from it.
void BoardView::makeStill() {
    const Board& board = m_session.board;
    DragStill still;
    still.valid = true;
    std::vector<char> moving(board.footprints.size(), 0);
    for (int f : m_group) {
        if (f >= 0 && f < static_cast<int>(moving.size())) moving[static_cast<std::size_t>(f)] = 1;
    }
    std::set<int> tracks, vias;
    for (const auto& [index, was] : m_groupTracks) tracks.insert(index);
    for (const auto& [index, was] : m_groupVias) vias.insert(index);
    // The missing connections drawn last, before the drag: those that do not touch a part being dragged stay.
    for (const Airwire& wire : m_copperPicture.airwires) {
        const auto stays = [&](int f) { return f < 0 || f >= static_cast<int>(moving.size()) || !moving[static_cast<std::size_t>(f)]; };
        if (stays(wire.fromFootprint) && stays(wire.toFootprint)) still.airwires.push_back(wire);
    }
    // A net poured over a good part of the board is met wherever the part is put down; one with small areas only
    // (a power stage, copper drawn as shapes) has its place, and the lines lead there.
    std::set<int> poured;
    const auto extent = [](const std::vector<Point>& ring) {
        if (ring.empty()) return 0.0;
        double left = 1e300, right = -1e300, low = 1e300, high = -1e300;
        for (Point p : ring) {
            left = std::min(left, static_cast<double>(p.x)), right = std::max(right, static_cast<double>(p.x));
            low = std::min(low, static_cast<double>(p.y)), high = std::max(high, static_cast<double>(p.y));
        }
        return (right - left) * (high - low);
    };
    const double whole = extent(board.outline);
    for (const Zone& zone : board.zones) {
        if (!zone.solid && (zone.outline.empty() || extent(zone.outline) >= whole / 4)) poured.insert(zone.net);
    }
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        if (moving[f]) continue;
        for (const Pad& pad : board.footprints[f].pads) {
            if (pad.net > 0 && !poured.count(pad.net)) still.padsOfNet[pad.net].push_back(padPosition(board.footprints[f], pad));
        }
    }
    still.board = board;
    Board& rest = still.board;
    for (std::size_t f = rest.footprints.size(); f-- > 0;) {
        if (moving[f]) rest.footprints.erase(rest.footprints.begin() + static_cast<std::ptrdiff_t>(f));
    }
    for (std::size_t t = rest.tracks.size(); t-- > 0;) {
        if (tracks.count(static_cast<int>(t))) rest.tracks.erase(rest.tracks.begin() + static_cast<std::ptrdiff_t>(t));
    }
    for (std::size_t v = rest.vias.size(); v-- > 0;) {
        if (vias.count(static_cast<int>(v))) rest.vias.erase(rest.vias.begin() + static_cast<std::ptrdiff_t>(v));
    }
    still.copper = collectCopper(rest, false);
    still.copperKey = copperKey(still.copper, rest);
    m_still = std::move(still);
}

// The parts being dragged, with their tracks and vias, over the kept picture of the rest.
void BoardView::drawMoving(QPainter& painter, const std::vector<CopperItem>& copper, const std::vector<PlacedGraphic>& drawings,
                           const std::vector<int>& order) const {
    const Board& board = m_session.board;
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    const QColor canvas = Appearance::colour(style.canvas);
    std::vector<char> moving(board.footprints.size(), 0);
    for (int f : m_group) {
        if (f >= 0 && f < static_cast<int>(moving.size())) moving[static_cast<std::size_t>(f)] = 1;
    }
    std::set<int> tracks, vias;
    for (const auto& [index, was] : m_groupTracks) tracks.insert(index);
    for (const auto& [index, was] : m_groupVias) vias.insert(index);
    const auto isMoving = [&](const CopperItem& item) {
        switch (item.kind) {
            case CopperItem::Kind::Pad: return item.index >= 0 && item.index < static_cast<int>(moving.size()) && moving[static_cast<std::size_t>(item.index)] != 0;
            case CopperItem::Kind::Track: return tracks.count(item.index) > 0;
            case CopperItem::Kind::Via: return vias.count(item.index) > 0;
            default: return false;
        }
    };
    const auto fade = [&](QColor colour, bool picked) {
        if (picked) colour = colour.lighter(170);
        else if (m_highlightedNet > 0) colour.setAlpha(colour.alpha() / 2);
        return colour;
    };
    for (int layer : order) {
        QColor colour = layerColour(layer, board.copperLayers);
        colour.setAlpha(225);
        for (const CopperItem& item : copper) {
            if (item.layer != layer || !isMoving(item)) continue;
            drawShape(painter, item.shape, fade(colour, m_highlightedNet > 0 && item.net == m_highlightedNet));
        }
    }
    for (const CopperItem& item : copper) {
        if (item.layer >= 0 || !isMoving(item)) continue;
        const bool via = item.kind == CopperItem::Kind::Via;
        QColor colour = Appearance::colour(via ? style.via : style.throughPad);
        if (m_highlightedNet > 0 && item.net != m_highlightedNet) colour.setAlpha(120);
        drawShape(painter, item.shape, colour);
        const double drill = via ? static_cast<double>(board.vias[static_cast<std::size_t>(item.index)].drill)
                                 : static_cast<double>(board.footprints[static_cast<std::size_t>(item.index)].pads[static_cast<std::size_t>(item.padIndex)].drill);
        if (!via && drill > 0 && padSlot(board.footprints[static_cast<std::size_t>(item.index)].pads[static_cast<std::size_t>(item.padIndex)])) {
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(item.index)];
            const PadHole hole = padHole(footprint, footprint.pads[static_cast<std::size_t>(item.padIndex)]);
            drawShape(painter, Shape::capsule(toVec(hole.a), toVec(hole.b), static_cast<double>(hole.width) / 2), canvas);
        } else if (drill > 0) {
            const Vec2 centre = {(item.shape.min().x + item.shape.max().x) / 2, (item.shape.min().y + item.shape.max().y) / 2};
            drawShape(painter, Shape::circle(centre, drill / 2), canvas);
        }
    }
    // Holes without copper.
    for (int f : m_group) {
        if (f < 0 || f >= static_cast<int>(board.footprints.size())) continue;
        const Footprint& footprint = board.footprints[static_cast<std::size_t>(f)];
        for (const Pad& pad : footprint.pads) {
            if (pad.type != PadType::Mechanical || pad.drill <= 0) continue;
            drawBareHole(painter, Shape::circle(toVec(padPosition(footprint, pad)), static_cast<double>(pad.drill) / 2), canvas);
        }
    }
    for (const PlacedGraphic& placed : drawings) {
        if (placed.footprint >= 0 && placed.footprint < static_cast<int>(moving.size()) && moving[static_cast<std::size_t>(placed.footprint)]) {
            drawPlacedGraphic(painter, placed);
        }
    }
}

// Everything the picture kept by paintEvent depends on: the copper, the rest of the board that is drawn
// into it, what is shown and how, and the view. A change of any of it draws the picture again.
std::size_t BoardView::baseDrawingKey(const Board& board, std::size_t key) const {
    const auto mix = [&](double value) {
        std::int64_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        key = (key ^ static_cast<std::size_t>(bits)) * 1099511628211ull;
    };
    const auto point = [&](Point p) {
        mix(static_cast<double>(p.x));
        mix(static_cast<double>(p.y));
    };
    mix(width());
    mix(height());
    mix(devicePixelRatioF());
    mix(m_highlightedNet);
    mix(m_activeLayer);
    mix(calm() ? 1 : 0);
    mix(m_gridVisible ? 1 : 0);
    mix(static_cast<double>(m_grid));
    mix(static_cast<double>(m_session.board.gridOrigin.x));
    mix(static_cast<double>(m_session.board.gridOrigin.y));
    for (bool hidden : m_hidden) mix(hidden ? 1 : 0);
    mix(-1);
    for (bool hidden : m_hiddenDrawRows) mix(hidden ? 1 : 0);
    mix(-2);
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    for (const std::string* colour : {&style.canvas, &style.board, &style.outline, &style.front, &style.back, &style.inner[0], &style.inner[1],
                                      &style.inner[2], &style.inner[3], &style.via, &style.throughPad, &style.boardText, &style.silk,
                                      &style.silkBack, &style.fab, &style.courtyard}) {
        mix(static_cast<double>(std::hash<std::string>{}(*colour)));
    }
    for (Point p : board.outline) point(p);
    mix(-3);
    for (const std::vector<Point>& cutout : board.cutouts) {
        for (Point p : cutout) point(p);
        mix(-4);
    }
    // The drawings of the footprints and of the board, and the holes without copper.
    for (const Footprint& footprint : board.footprints) {
        point(footprint.position);
        mix(footprint.rotation);
        mix(static_cast<double>(footprint.side));
        mix(footprint.doNotPlace ? 1 : 0);
        for (const Pad& pad : footprint.pads) {
            point(pad.offset);
            mix(pad.rotation);
            mix(static_cast<double>(pad.drillHeight));
            mix(static_cast<double>(pad.width));
            mix(static_cast<double>(pad.height));
            mix(static_cast<double>(pad.drill));
            mix(static_cast<double>(pad.type));
        }
        mix(-5);
        for (const FootprintGraphic& graphic : footprint.graphics) {
            mix(static_cast<double>(graphic.kind));
            mix(static_cast<double>(graphic.layer));
            mix(graphic.back ? 1 : 0);
            point(graphic.a);
            point(graphic.b);
            mix(static_cast<double>(graphic.width));
            mix(static_cast<double>(graphic.radius));
            mix(graphic.filled ? 1 : 0);
            for (Point p : graphic.points) point(p);
        }
    }
    // The texts written into the picture.
    const auto words = [&](const std::string& text) { mix(static_cast<double>(std::hash<std::string>{}(text) >> 12)); };
    const auto lettering = [&](const FootprintGraphic& text) {
        words(text.font);
        mix(static_cast<double>(text.size));
        mix(text.rotation);
        mix(text.stretch);
        mix(text.align * 3 + text.valign);
        mix(text.mirrored ? 1 : 0);
    };
    for (const Footprint& footprint : board.footprints) {
        words(footprint.reference);
        for (const Pad& pad : footprint.pads) {
            words(pad.name);
            mix(pad.net);
        }
        for (const FootprintGraphic& graphic : footprint.graphics) {
            if (graphic.kind != FootprintGraphic::Kind::Text) continue;
            words(graphicText(footprint, graphic));
            lettering(graphic);
        }
    }
    for (const Net& net : board.nets) words(net.name);
    words(Appearance::font(12).family().toStdString());
    for (const FootprintGraphic& graphic : board.drawings) {
        if (graphic.kind == FootprintGraphic::Kind::Text) {
            words(graphic.text);
            lettering(graphic);
        }
        mix(static_cast<double>(graphic.kind));
        mix(static_cast<double>(graphic.layer));
        mix(graphic.back ? 1 : 0);
        point(graphic.a);
        point(graphic.b);
        mix(static_cast<double>(graphic.width));
        mix(static_cast<double>(graphic.radius));
        mix(graphic.filled ? 1 : 0);
        for (Point p : graphic.points) point(p);
    }
    return key == 0 ? 1 : key;
}

// What lies on the board, in millimetres (Y up), without the grid that goes between: the board itself, then
// the copper and the drawings of the footprints. The kept picture of the view is drawn with them, straight or
// from what they wrote down into a BoardDrawing.
void BoardView::drawBoardUnder(QPainter& under, const Board& kept) {
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    if (kept.outline.size() >= 3) {
        QPolygonF outline;
        for (Point p : kept.outline) outline << mm(p);
        under.setBrush(Appearance::colour(style.board));
        under.setPen(QPen(Appearance::colour(style.outline), 0));
        under.drawPolygon(outline);
        // Where the board is cut through, the background shows.
        under.setBrush(Appearance::colour(style.canvas));
        for (const std::vector<Point>& cutout : kept.cutouts) {
            QPolygonF opening;
            for (Point p : cutout) opening << mm(p);
            under.drawPolygon(opening);
        }
    }
}

// Only what lies in `seen` (millimetres), when it is given.
void BoardView::drawBoardOver(QPainter& over, const Board& kept, const std::vector<CopperItem>& keptCopper, const CopperPicture& picture,
                              const std::vector<int>& order, const std::vector<PlacedGraphic>& drawings, const QRectF& seen) const {
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    const QColor canvas = Appearance::colour(style.canvas);
    const bool all = seen.isNull();
    // The net picked is lighter; with one picked, the others fade.
    const auto colourOf = [&](bool picked, int layer, int alpha) {
        QColor colour = layerColour(layer, kept.copperLayers);
        if (picked) {
            colour = colour.lighter(170);
        } else if (m_highlightedNet > 0) {
            alpha = alpha / 2;
        }
        colour.setAlpha(alpha);
        return colour;
    };
    for (int layer : order) {
        const auto found = picture.layers.find(layer);
        if (found == picture.layers.end()) continue;
        // Pour first, then pads and tracks; of each the other nets, then the net picked on top.
        for (int group = 0; group < 4; ++group) {
            const auto& pieces = found->second[static_cast<std::size_t>(group)];
            if (pieces.empty()) continue;
            over.setPen(Qt::NoPen);
            over.setBrush(colourOf(group % 2 == 1, layer, group < 2 ? 90 : 225));
            for (const CopperPicture::Piece& piece : pieces) {
                if (!all && !seen.intersects(piece.box)) continue;   // outside the window
                if (!piece.path.isEmpty()) {
                    // One surface where strokes lay over each other: a little stronger, to look as before.
                    if (group < 2) over.setBrush(colourOf(group % 2 == 1, layer, 150));
                    over.drawPath(piece.path);
                    over.setBrush(colourOf(group % 2 == 1, layer, group < 2 ? 90 : 225));
                } else if (piece.convex) {
                    over.drawConvexPolygon(piece.outline);
                } else {
                    over.drawPolygon(piece.outline);
                }
            }
        }
        over.setBrush(Qt::NoBrush);
    }

    // Copper on every layer: through-hole pads and vias, with their holes.
    for (const CopperItem& item : keptCopper) {
        if (item.layer >= 0) {
            continue;
        }
        const Vec2 low = item.shape.min(), high = item.shape.max();
        if (!all && !seen.intersects(QRectF(QPointF(low.x / 1e6, low.y / 1e6), QPointF(high.x / 1e6, high.y / 1e6)))) continue;   // outside the window
        const bool via = item.kind == CopperItem::Kind::Via;
        QColor colour = Appearance::colour(via ? style.via : style.throughPad);
        if (m_highlightedNet > 0 && item.net != m_highlightedNet) {
            colour.setAlpha(120);
        }
        drawShape(over, item.shape, colour);
        if (via && item.lastLayer >= 0) {
            // A blind or buried via shows the two layers it joins: a half in the colour of each.
            const Vec2 middle = {(item.shape.min().x + item.shape.max().x) / 2, (item.shape.min().y + item.shape.max().y) / 2};
            const double radius = (item.shape.max().x - item.shape.min().x) / 2;
            const QRectF box(mm(Vec2{middle.x - radius, middle.y + radius}), mm(Vec2{middle.x + radius, middle.y - radius}));
            over.setPen(Qt::NoPen);
            for (int half = 0; half < 2; ++half) {
                QColor part = layerColour(half == 0 ? item.firstLayer : item.lastLayer, kept.copperLayers);
                part.setAlpha(colour.alpha());
                over.setBrush(part);
                over.drawPie(box.normalized(), (half == 0 ? 90 : 270) * 16, 180 * 16);
            }
            over.setBrush(Qt::NoBrush);
        }
        const double drill = via ? static_cast<double>(kept.vias[item.index].drill)
                                 : static_cast<double>(kept.footprints[item.index].pads[item.padIndex].drill);
        if (!via && drill > 0 && padSlot(kept.footprints[item.index].pads[item.padIndex])) {
            const PadHole hole = padHole(kept.footprints[item.index], kept.footprints[item.index].pads[item.padIndex]);
            drawShape(over, Shape::capsule(toVec(hole.a), toVec(hole.b), static_cast<double>(hole.width) / 2), canvas);
        } else if (drill > 0) {
            const Vec2 centre = {(item.shape.min().x + item.shape.max().x) / 2, (item.shape.min().y + item.shape.max().y) / 2};
            drawShape(over, Shape::circle(centre, drill / 2), canvas);
        }
    }
    for (const Shape& hole : mechanicalHoles(kept)) {
        drawBareHole(over, hole, canvas);
    }

    for (const PlacedGraphic& placed : drawings) drawPlacedGraphic(over, placed);
    over.setBrush(Qt::NoBrush);
}

// The view's job of drawing the kept picture: everything it needs, taken from the view, so it can be drawn by
// another thread while the view goes on.
BoardView::BaseJob BoardView::baseJob() const {
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    BaseJob job;
    job.ratio = devicePixelRatioF();
    job.size = size();
    job.canvas = Appearance::colour(style.canvas);
    job.scale = m_scale;
    job.centreX = m_centreX;
    job.centreY = m_centreY;
    job.side = side();
    job.grid = m_gridVisible ? toMm(m_grid) : 0;
    job.dots = Appearance::colour(style.boardText);
    job.origin = QPointF(toMm(m_session.board.gridOrigin.x), toMm(m_session.board.gridOrigin.y));
    job.drawing = m_boardDrawing;
    return job;
}

// The picture of the board as `job` sees it: the board, the grid over it, then the copper and the drawings.
QImage BoardView::drawBase(const BaseJob& job, const std::function<void(QPainter&, const QRectF&)>& under, const std::function<void(QPainter&, const QRectF&)>& over,
                           const std::vector<Label>& labels, bool bands) {
    QImage image(QSize(qRound(job.size.width() * job.ratio), qRound(job.size.height() * job.ratio)), QImage::Format_RGB32);
    image.setDevicePixelRatio(job.ratio);
    const auto place = [&job](QPointF p) {
        return QPointF((p.x() - job.centreX) * job.scale * job.side + job.size.width() / 2.0, job.size.height() / 2.0 - (p.y() - job.centreY) * job.scale);
    };
    const auto draw = [&](QPainter& base, const QRectF& band) {
    base.fillRect(band, job.canvas);
    base.setRenderHint(QPainter::Antialiasing);
    base.save();
    base.translate(job.size.width() / 2.0, job.size.height() / 2.0);
    base.scale(job.scale * job.side, -job.scale);
    base.translate(-job.centreX, -job.centreY);
    // What the band shows, in millimetres (Y up), with a margin: nothing else is drawn.
    const double top = job.centreY + (job.size.height() / 2.0 - band.top()) / job.scale, bottom = job.centreY + (job.size.height() / 2.0 - band.bottom()) / job.scale;
    const double edge = 2 / job.scale;
    const QRectF seen(QPointF(job.centreX - job.size.width() / 2.0 / job.scale - edge, bottom - edge), QPointF(job.centreX + job.size.width() / 2.0 / job.scale + edge, top + edge));
    under(base, seen);
    // The grid: dots, thinned out until they stand far enough apart to be of use.
    if (job.grid > 0) {
        double step = job.grid;
        for (int i = 0; step * job.scale < 12; ++i) step *= i % 3 == 1 ? 2.5 : 2.0;   // 1, 2, 5, 10, 20, 50 ... steps
        QColor dots = job.dots;
        dots.setAlpha(130);
        QPen pen(dots, 0);
        pen.setWidthF(1.5 / job.scale);
        pen.setCapStyle(Qt::RoundCap);
        base.setPen(pen);
        const double left = job.centreX - job.size.width() / 2.0 / job.scale, right = job.centreX + job.size.width() / 2.0 / job.scale;
        const double low = bottom, high = top;
        // Through the grid origin of the board.
        const double ox = job.origin.x(), oy = job.origin.y();
        QVector<QPointF> points;
        for (double x = ox + std::floor((left - ox) / step) * step; x <= right; x += step) {
            for (double y = oy + std::floor((low - oy) / step) * step; y <= high; y += step) {
                points << QPointF(x, y);
            }
        }
        base.drawPoints(points.constData(), static_cast<int>(points.size()));
    }
    // The grid origin, when it is not the corner of the board: a cross in a circle, as KiCad marks it.
    if (job.origin != QPointF(0, 0)) {
        QColor mark = job.dots;
        mark.setAlpha(200);
        base.setPen(QPen(mark, 1.2 / job.scale));
        base.setBrush(Qt::NoBrush);
        const double r = 6.0 / job.scale;
        base.drawEllipse(job.origin, r, r);
        base.drawLine(job.origin - QPointF(r * 1.6, 0), job.origin + QPointF(r * 1.6, 0));
        base.drawLine(job.origin - QPointF(0, r * 1.6), job.origin + QPointF(0, r * 1.6));
    }
    over(base, seen);
    base.restore();
    drawLabels(base, labels, job.scale, place, band);
    };
    if (bands) {
        DrawingList::inBands(image, draw);
    } else {
        QPainter base(&image);
        draw(base, QRectF(QPointF(0, 0), QSizeF(job.size)));
    }
    return image;
}

QImage BoardView::drawBase(const BaseJob& job) {
    const double pixel = 1 / (job.scale * job.ratio);
    return drawBase(job, [&](QPainter& p, const QRectF& seen) { job.drawing->under.play(p, seen, pixel); },
                    [&](QPainter& p, const QRectF& seen) { job.drawing->over.play(p, seen, pixel); }, job.drawing->labels, true);
}

std::vector<BoardView::Label> BoardView::boardLabels(const Board& board, const std::vector<PlacedGraphic>& drawings, const std::vector<char>* only) const {
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    const auto wanted = [&](int footprint) {
        return !only || (footprint >= 0 && footprint < static_cast<int>(only->size()) && (*only)[static_cast<std::size_t>(footprint)]);
    };
    std::vector<Label> labels;
    // The pads say what they are: their number and the net they belong to, once they are large enough to read.
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        if (!wanted(static_cast<int>(f))) continue;
        const Footprint& footprint = board.footprints[f];
        for (const Pad& pad : footprint.pads) {
            if (pad.drill == 0 && !layerVisible(footprint.side == Side::Back ? board.copperLayers - 1 : 0)) continue;
            const Shape shape = padShape(footprint, pad);
            const Vec2 low = shape.min(), high = shape.max();
            Label label;
            label.kind = Label::Kind::Pad;
            label.at = QPointF((low.x + high.x) / 2e6, (low.y + high.y) / 2e6);
            label.width = (high.x - low.x) / 1e6;
            label.height = (high.y - low.y) / 1e6;
            label.words = QString::fromStdString(pad.name);
            if (pad.net > 0 && pad.net < static_cast<int>(board.nets.size())) label.net = QString::fromStdString(board.nets[static_cast<std::size_t>(pad.net)].name);
            if (label.words.isEmpty() && label.net.isEmpty()) continue;
            label.colour = pad.drill > 0 ? QColor(255, 255, 255, 235) : QColor(0x10, 0x14, 0x1c, 230);  // over a hole: light
            labels.push_back(std::move(label));
        }
    }
    // Texts of the footprints: reference, value and notes, at their own size.
    for (const PlacedGraphic& placed : drawings) {
        const FootprintGraphic& g = *placed.graphic;
        if (g.kind != FootprintGraphic::Kind::Text || placed.text.empty() || !graphicVisible(placed) || (only && !wanted(placed.footprint))) continue;
        Label label;
        label.at = mm(placed.points[0]);
        label.height = toMm(g.size);
        // As it will be made: its lettering, where it begins and ends, mirrored on the back, with its pen.
        for (const auto& [from, to] : placedTextStrokes(placed)) {
            const QLineF stroke(mm(from), mm(to));
            label.strokes << stroke;
            const QRectF box = QRectF(stroke.p1(), stroke.p2()).normalized().adjusted(-0.01, -0.01, 0.01, 0.01);
            label.room = label.room.isNull() ? box : label.room.united(box);
        }
        if (label.strokes.isEmpty()) continue;
        label.pen = toMm(textPenWidth(g));
        // Notes that are not printed on the board (values on the fabrication layer, comments) stay behind what is made:
        // a fine pen.
        const bool made = g.layer == DrawLayer::Silkscreen || g.layer == DrawLayer::Mask || g.layer == DrawLayer::Paste || g.layer == DrawLayer::Adhesive;
        if (!made && g.font.empty()) label.pen = std::min(label.pen, label.height * 0.07);
        label.colour = Appearance::colour(g.layer == DrawLayer::Silkscreen ? (placed.back ? style.silkBack : style.silk)
                                          : g.layer == DrawLayer::Fabrication ? style.fab : style.drawing);
        label.colour.setAlphaF(static_cast<float>(presence(g.layer, placed.back)));
        labels.push_back(std::move(label));
    }
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        if (!wanted(static_cast<int>(f)) || hasSilkReference(board.footprints[f])) continue;  // the footprint writes its reference itself
        const QRectF box = padBox(board.footprints[f]);
        Label label;
        label.kind = Label::Kind::Reference;
        label.at = QPointF((box.left() + box.right()) / 2e6, box.bottom() / 1e6);
        label.words = QString::fromStdString(board.footprints[f].reference);
        label.colour = Appearance::colour(style.boardText);
        labels.push_back(std::move(label));
    }
    return labels;
}

void BoardView::drawLabels(QPainter& painter, const std::vector<Label>& labels, double scale, const std::function<QPointF(QPointF)>& place, const QRectF& seen) {
    painter.setBrush(Qt::NoBrush);
    for (const Label& label : labels) {
        const QPointF at = place(label.at);
        if (label.kind == Label::Kind::Pad) {
            const double w = label.width * scale, h = label.height * scale;
            const bool upright = h > w * 1.3;
            const double along = upright ? h : w, across = upright ? w : h;
            if (across < 11 || along < 16 || !seen.intersects(QRectF(at.x() - w / 2, at.y() - h / 2, w, h))) continue;
            painter.save();
            painter.translate(at);
            if (upright) painter.rotate(-90);
            painter.setPen(label.colour);
            const auto write = [&](const QString& words, const QRectF& room) {
                if (words.isEmpty()) return;
                // As large as fits: by the height of the room and by the length of the words.
                const double size = std::min(room.height() * 0.8, room.width() / (0.62 * static_cast<double>(words.size())));
                if (size < 5) return;
                painter.setFont(Appearance::font(static_cast<int>(std::min(size, 28.0))));
                painter.drawText(room, Qt::AlignCenter, words);
            };
            if (label.net.isEmpty()) {
                write(label.words, QRectF(-along / 2 + 1, -across / 2, along - 2, across));
            } else {
                write(label.words, QRectF(-along / 2 + 1, -across / 2, along - 2, across * 0.45));
                write(label.net, QRectF(-along / 2 + 1, -across * 0.08, along - 2, across * 0.55));
            }
            painter.restore();
        } else if (label.kind == Label::Kind::Text) {
            if (label.height * scale < 4) continue;  // too small to read
            const double pen = std::max(1.0, label.pen * scale);
            const QRectF room = QRectF(place(label.room.topLeft()), place(label.room.bottomRight())).normalized().adjusted(-pen, -pen, pen, pen);
            if (!seen.intersects(room)) continue;
            QVector<QLineF> strokes;
            strokes.reserve(label.strokes.size());
            for (const QLineF& stroke : label.strokes) strokes << QLineF(place(stroke.p1()), place(stroke.p2()));
            painter.setPen(QPen(label.colour, pen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawLines(strokes);
        } else if (scale > 6) {
            const QFont font = Appearance::font(static_cast<int>(std::clamp(scale * 0.9, 9.0, 16.0)));
            const QRectF room(at.x() - 100, at.y() - font.pixelSize() - 6, 200, font.pixelSize() + 4);
            if (!seen.intersects(room)) continue;
            painter.setPen(label.colour);
            painter.setFont(font);
            painter.drawText(room, Qt::AlignHCenter | Qt::AlignBottom, label.words);
        }
    }
}

// Draws the kept picture of the view as it is now by another thread; it takes the place of the stretched one
// when it is done. One at a time: when the view has moved on meanwhile, the next one is begun then.
void BoardView::drawBaseLater() {
    if (m_baseBusy) return;
    if (m_baseScale == m_scale && m_baseCentreX == m_centreX && m_baseCentreY == m_centreY) return;
    m_baseBusy = true;
    const BaseJob job = baseJob();
    const std::size_t key = m_baseKey;
    const bool flipped = m_flipped;
    QPointer<BoardView> self(this);
    DrawingList::inBackground([job, key, flipped, self] {
        QImage image = drawBase(job);
        QMetaObject::invokeMethod(qApp, [image = std::move(image), job, key, flipped, self]() mutable {
            if (!self) return;
            self->m_baseBusy = false;
            if (key == self->m_baseKey && flipped == self->m_flipped && job.size == self->size() && job.ratio == self->devicePixelRatioF()) {
                self->m_base = std::move(image);
                self->m_baseScale = job.scale;
                self->m_baseCentreX = job.centreX;
                self->m_baseCentreY = job.centreY;
                self->m_baseFlipped = flipped;
            }
            // When the view has moved on, the next picture is begun from paintEvent. The board is not looked at for it;
            // the picture after the rest does that, so that a change made meanwhile is never missed.
            self->m_viewMoved = true;
            self->m_sharpen.start();
            self->update();
        }, Qt::QueuedConnection);
    });
}

// A picture of the whole board, drawn by another thread whenever the board changes: while the view is zoomed
// out or panned, it fills what the kept picture of the window does not reach.
void BoardView::drawOverviewLater() {
    if (m_overviewBusy || !m_boardDrawing) return;
    QRectF box = m_boardDrawing->under.isEmpty() ? m_boardDrawing->over.bounds() : m_boardDrawing->under.bounds().united(m_boardDrawing->over.bounds());
    if (box.isEmpty()) return;
    box.adjust(-box.width() * 0.5, -box.height() * 0.5, box.width() * 0.5, box.height() * 0.5);   // the empty room around it too
    BaseJob job = baseJob();
    job.ratio = 1;
    job.scale = std::min(2400.0 / box.width(), 2400.0 / box.height());
    job.size = QSize(std::max(1, qRound(box.width() * job.scale)), std::max(1, qRound(box.height() * job.scale)));
    job.centreX = box.center().x();
    job.centreY = box.center().y();
    m_overviewBusy = true;
    const std::size_t key = m_boardDrawingKey;
    const bool flipped = m_flipped;
    QPointer<BoardView> self(this);
    DrawingList::inBackground([job, key, flipped, self] {
        QImage image = drawBase(job);
        QMetaObject::invokeMethod(qApp, [image = std::move(image), job, key, flipped, self]() mutable {
            if (!self) return;
            self->m_overviewBusy = false;
            self->m_overview = std::move(image);
            self->m_overviewKey = key;
            self->m_overviewScale = job.scale;
            self->m_overviewCentreX = job.centreX;
            self->m_overviewCentreY = job.centreY;
            self->m_overviewFlipped = flipped;
        }, Qt::QueuedConnection);
    });
}

int BoardView::pickGroup(int itemGroup) const { return m_session.board.groupWithin(itemGroup, m_enteredGroup); }

bool BoardView::enterGroup() {
    const Board& board = m_session.board;
    if (m_selection.kind != Selection::Kind::Footprint || m_selection.index < 0 || m_selection.index >= static_cast<int>(board.footprints.size())) return false;
    const int group = pickGroup(board.footprints[static_cast<std::size_t>(m_selection.index)].group);
    if (group == 0) return false;
    m_enteredGroup = group;
    const int picked = m_selection.index;
    select({});
    selectFootprints({picked});
    // The picked footprint again, now at the level inside: its inner group or itself.
    if (const int inner = pickGroup(board.footprints[static_cast<std::size_t>(picked)].group); inner != 0) {
        std::vector<int> members{picked};
        for (std::size_t i = 0; i < board.footprints.size(); ++i) {
            if (static_cast<int>(i) != picked && board.inGroup(board.footprints[i].group, inner)) members.push_back(static_cast<int>(i));
        }
        selectFootprints(members);
    }
    emit groupEntered(m_enteredGroup);
    update();
    return true;
}

bool BoardView::leaveGroup() {
    if (m_enteredGroup == 0) return false;
    const auto parent = m_session.board.groupParents.find(m_enteredGroup);
    m_enteredGroup = parent == m_session.board.groupParents.end() ? 0 : parent->second;
    // A group that no longer is (undone, deleted) is left as well.
    emit groupEntered(m_enteredGroup);
    update();
    return true;
}

void BoardView::paintEvent(QPaintEvent*) {
    if (m_3d) {
        paint3d();
        return;
    }
    const Board& board = m_session.board;
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    const QColor canvas = Appearance::colour(style.canvas);
    // What changes seldom - the board, the grid, the copper and the drawings of the footprints - is drawn
    // into a picture kept while none of it changes; moving the mouse, picking and drawing a track then only
    // draw what lies on top of it.
    // While parts are dragged, the picture is of the board without them, and they are drawn over it.
    const bool dragging = m_dragging && m_dragMoved && m_selection.kind == Selection::Kind::Footprint && !m_group.empty();
    // The view glides or is pushed along: the board is as it was in the picture before, so nothing of it is gone
    // through again. The picture that follows when the view rests looks at everything.
    const bool moving = m_viewMoved && !dragging && !m_base.isNull() && m_baseKey != 0 && m_copperPicture.key != 0 && m_highlightedNet == m_copperPicture.highlighted && smoothZoom() &&
                        m_boardDrawing && m_boardDrawingKey == m_baseKey && !qEnvironmentVariableIsSet("CTRLBOARD_NO_PAINT_CACHE");
    m_viewMoved = false;
    const std::vector<CopperItem> copper = moving ? std::vector<CopperItem>{} : collectCopper(board, false);
    if (!dragging) {
        m_still = DragStill{};
    } else if (!m_still.valid) {
        makeStill();
    }
    const Board& kept = dragging ? m_still.board : board;
    const std::vector<CopperItem>& keptCopper = dragging ? m_still.copper : copper;
    const qreal ratio = devicePixelRatioF();
    const QSize pixels(qRound(width() * ratio), qRound(height() * ratio));
    const std::size_t copperNow = dragging ? m_still.copperKey : moving ? 0 : copperKey(copper, board);
    const std::size_t baseKey = moving ? m_baseKey : baseDrawingKey(kept, copperNow) ^ (dragging ? 0x9e3779b97f4a7c15ull : 0);
    const bool sameView = m_baseScale == m_scale && m_baseCentreX == m_centreX && m_baseCentreY == m_centreY && m_baseFlipped == m_flipped;
    const bool sameContent = baseKey == m_baseKey && m_base.size() == pixels && !qEnvironmentVariableIsSet("CTRLBOARD_NO_PAINT_CACHE");
    // While the view is panned or zoomed, the kept picture is moved and stretched with it; it is drawn anew
    // when the view rests (m_sharpen). On screen that new picture is drawn beside, by another thread, and the
    // stretched one stays until it is there: the window never waits for a large board to be drawn.
    const bool later = sameContent && !sameView && m_baseFlipped == m_flipped && smoothZoom();
    const bool stretched = sameContent && !sameView && (m_fast || later);
    const bool rebuild = !sameContent || (!sameView && !stretched);

    const CopperPicture& picture = dragging ? copperPicture(kept, copperNow, m_still.picture, false) : moving ? m_copperPicture : copperPicture(copperNow);
    // Back to front, the active layer last so it lies on top.
    std::vector<int> order;
    for (int layer = kept.copperLayers - 1; layer >= 0; --layer) {
        if (layer != m_activeLayer && layerVisible(layer)) {
            order.push_back(layer);
        }
    }
    if (layerVisible(m_activeLayer)) {
        order.push_back(m_activeLayer);
    }
    // Silkscreen, fabrication outlines and courtyards of the footprints.
    const bool record = smoothZoom() && !dragging && stretched && (!m_boardDrawing || m_boardDrawingKey != baseKey);
    const std::vector<PlacedGraphic> drawings = rebuild || record || dragging ? placedGraphics(board) : std::vector<PlacedGraphic>{};
    const std::vector<PlacedGraphic> keptDrawings = dragging ? placedGraphics(kept) : std::vector<PlacedGraphic>{};
    if (rebuild) {
        m_base = drawBase(baseJob(), [&](QPainter& p, const QRectF&) { drawBoardUnder(p, kept); },
                          [&](QPainter& p, const QRectF& seen) { drawBoardOver(p, kept, keptCopper, picture, order, dragging ? keptDrawings : drawings, seen); },
                          boardLabels(kept, dragging ? keptDrawings : drawings), false);
        m_baseKey = baseKey;
        m_baseScale = m_scale;
        m_baseCentreX = m_centreX;
        m_baseCentreY = m_centreY;
        m_baseFlipped = m_flipped;
    }
    // For the pictures drawn by another thread: what lies on the board, written down once while it stays the same.
    // Made when the view begins to move, not on every change of the board.
    const bool wanted = smoothZoom() && !dragging && stretched;
    if (record) {
        auto drawing = std::make_shared<BoardDrawing>();
        drawing->under = DrawingList::record([&](QPainter& p) { drawBoardUnder(p, kept); });
        drawing->over = DrawingList::record([&](QPainter& p) { drawBoardOver(p, kept, keptCopper, picture, order, drawings, QRectF()); });
        drawing->labels = boardLabels(kept, drawings);
        m_boardDrawing = std::move(drawing);
        m_boardDrawingKey = baseKey;
    }
    if (wanted) drawBaseLater();   // while the view still glides too: one picture after another
    if (wanted && m_overviewKey != baseKey) drawOverviewLater();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Board coordinates: millimetres, Y up.
    painter.save();
    painter.translate(width() / 2.0, height() / 2.0);
    painter.scale(m_scale * side(), -m_scale);
    painter.translate(-m_centreX, -m_centreY);
    // The picture under everything else, in pixels of the widget.
    painter.save();
    painter.resetTransform();
    if (stretched) {
        // Where the board was in the kept picture, to where it is now; around it, what the picture of the whole
        // board shows, so that zooming out does not show empty edges.
        const double k = m_scale / m_baseScale;
        const QPointF middle(width() / 2.0 + (m_baseCentreX - m_centreX) * m_scale * side(), height() / 2.0 - (m_baseCentreY - m_centreY) * m_scale);
        const bool covers = QRectF(middle.x() - width() / 2.0 * k, middle.y() - height() / 2.0 * k, width() * k, height() * k).contains(QRectF(rect()));
        if (!covers) painter.fillRect(rect(), canvas);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        if (!covers && !m_overview.isNull() && m_overviewKey == m_baseKey && m_overviewFlipped == m_flipped) {
            painter.save();
            const double o = m_scale / m_overviewScale;
            painter.translate(width() / 2.0 + (m_overviewCentreX - m_centreX) * m_scale * side(), height() / 2.0 - (m_overviewCentreY - m_centreY) * m_scale);
            painter.scale(o, o);
            painter.translate(-m_overview.width() / m_overview.devicePixelRatio() / 2.0, -m_overview.height() / m_overview.devicePixelRatio() / 2.0);
            painter.drawImage(QPointF(0, 0), m_overview);
            painter.restore();
        }
        painter.translate(middle);
        painter.scale(k, k);
        painter.translate(-width() / 2.0, -height() / 2.0);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    }
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.drawImage(QPointF(0, 0), m_base);
    painter.restore();
    if (dragging) {
        drawMoving(painter, copper, drawings, order);
        QColor fill = Appearance::colour(style.courtyard);
        fill.setAlpha(90);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        // Only the parts moved and those they run into: the clashes the rest of the board has already are not
        // news while moving one part.
        const std::vector<ctrlboard::drc::CourtyardClash> clashes = ctrlboard::drc::courtyardClashes(board);
        const auto roomOf = [](const ctrlboard::drc::CourtyardClash& clash) {
            QPolygonF room;
            for (const Vec2& corner : clash.corners) room << QPointF(corner.x / 1e6, corner.y / 1e6);
            return room;
        };
        std::vector<QRectF> moving;
        for (const ctrlboard::drc::CourtyardClash& clash : clashes) {
            if (std::find(m_group.begin(), m_group.end(), clash.footprint) != m_group.end()) moving.push_back(roomOf(clash).boundingRect());
        }
        for (const ctrlboard::drc::CourtyardClash& clash : clashes) {
            const QPolygonF room = roomOf(clash);
            const bool moved = std::find(m_group.begin(), m_group.end(), clash.footprint) != m_group.end();
            if (moved || std::any_of(moving.begin(), moving.end(), [&](const QRectF& box) { return box.intersects(room.boundingRect()); })) {
                painter.drawPolygon(room);
            }
        }
        painter.setBrush(Qt::NoBrush);
    }

    // Parts that are not placed - marked so, or left out of the shown variant - are crossed out.
    {
        const int variant = board.findVariant(board.shownVariant);
        QPen cross(QColor(0xd6, 0x45, 0x45), 2);
        cross.setCosmetic(true);
        painter.setPen(cross);
        for (const Footprint& footprint : board.footprints) {
            if (!footprint.doNotPlace && !(variant >= 0 && board.variants[static_cast<std::size_t>(variant)].notPlaced.count(footprint.reference))) continue;
            const QRectF box = padBox(footprint);  // in nanometres
            painter.drawLine(box.topLeft() / 1e6, box.bottomRight() / 1e6);
            painter.drawLine(box.topRight() / 1e6, box.bottomLeft() / 1e6);
        }
    }

    QColor airwireColour = Appearance::colour(style.airwire);
    airwireColour.setAlpha(170);
    QPen airwire(airwireColour, 0, Qt::DashLine);
    painter.setPen(airwire);
    for (const Airwire& wire : dragging ? m_still.airwires : picture.airwires) {
        painter.drawLine(mm(wire.from), mm(wire.to));
    }
    if (dragging) {
        // The pads being dragged reach for the nearest pad of their net that stays; the exact missing
        // connections are found again when the drag ends.
        for (int f : m_group) {
            if (f < 0 || f >= static_cast<int>(board.footprints.size())) continue;
            const Footprint& footprint = board.footprints[static_cast<std::size_t>(f)];
            for (const Pad& pad : footprint.pads) {
                const auto found = m_still.padsOfNet.find(pad.net);
                if (pad.net <= 0 || found == m_still.padsOfNet.end()) continue;
                const Point from = padPosition(footprint, pad);
                const Point* nearest = nullptr;
                double best = 1e300;
                for (const Point& other : found->second) {
                    const double d = std::hypot(static_cast<double>(other.x - from.x), static_cast<double>(other.y - from.y));
                    if (d < best) {
                        best = d;
                        nearest = &other;
                    }
                }
                if (nearest) painter.drawLine(mm(from), mm(*nearest));
            }
        }
    }

    // The track being drawn.
    if (m_routing) {
        QColor colour = layerColour(m_activeLayer, board.copperLayers);
        colour.setAlpha(170);
        std::vector<Point> path = m_routePreview;
        bool blocked = m_routeBlocked;
        if (path.size() < 2 || !(path.front() == m_routeLast)) {
            path = routePath(m_cursor, &blocked);
        }
        if (blocked) {
            colour = QColor(0xe5, 0x48, 0x4d, 200);  // no way within the rules
        }
        // The tracks it would push aside: where they go, and where they were faintly.
        if (m_shoveValid && !blocked) {
            const auto same = [](const Track& x, const Track& y) { return x.net == y.net && x.layer == y.layer && x.a == y.a && x.b == y.b; };
            for (const Track& now : m_shoved) {
                if (std::any_of(board.tracks.begin(), board.tracks.end(), [&](const Track& t) { return same(t, now); })) continue;
                QColor pushed = layerColour(now.layer, board.copperLayers);
                pushed.setAlpha(200);
                painter.setPen(QPen(pushed, toMm(now.width), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.drawLine(mm(now.a), mm(now.b));
            }
            // Vias that step aside: where they go.
            for (std::size_t i = 0; i < m_shovedVias.size() && i < board.vias.size(); ++i) {
                if (m_shovedVias[i].position == board.vias[i].position) continue;
                const Via& now = m_shovedVias[i];
                const double radius = toMm(now.diameter > 0 ? now.diameter : board.viaDiameterOf(now.net)) / 2;
                painter.setPen(QPen(QColor(255, 255, 255, 200), radius * 0.3));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(mm(now.position), radius, radius);
            }
            for (const Track& was : board.tracks) {
                if (std::any_of(m_shoved.begin(), m_shoved.end(), [&](const Track& t) { return same(t, was); })) continue;
                painter.setPen(QPen(QColor(255, 255, 255, 90), toMm(was.width) * 0.4, Qt::DashLine, Qt::RoundCap));
                painter.drawLine(mm(was.a), mm(was.b));
            }
        }
        const double width = toMm(routeWidthNow());
        const bool even = std::all_of(m_routeWidths.begin(), m_routeWidths.end(), [](Coord w) { return w == 0; });
        if (even || m_routeWidths.size() + 1 != path.size()) {
            painter.setPen(QPen(colour, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPolygonF line;
            for (Point p : routeLine(path)) line << mm(p);
            painter.drawPolyline(line);
        } else {
            for (std::size_t i = 1; i < path.size(); ++i) {
                painter.setPen(QPen(colour, m_routeWidths[i - 1] > 0 ? toMm(m_routeWidths[i - 1]) : width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.drawLine(mm(path[i - 1]), mm(path[i]));
            }
        }
        if (m_scribbling) {
            // The line as the hand draws it.
            QPen pen(QColor(255, 255, 255, 210), 2, Qt::DotLine);
            pen.setCosmetic(true);
            painter.setPen(pen);
            QPolygonF line;
            for (Point p : m_scribble) line << mm(p);
            painter.drawPolyline(line);
        } else {
            drawRouteGuides(painter, routeLine(path), blocked);
        }
    }

    // The pair being laid: what the next click would add, both tracks.
    if (m_pairing) {
        Point endPads[2];
        const bool ends = pairEnds(m_cursor, endPads);
        const std::vector<Point> axis = pairAxisTo(m_cursor, ends ? endPads : nullptr);
        if (axis.size() > m_pairAxis.size()) {
            QColor colour = layerColour(m_activeLayer, board.copperLayers);
            colour.setAlpha(170);
            const Coord width = board.trackWidthOn(m_pairNets[0], m_activeLayer);
            try {
                const PairPaths paths = offsetPair(std::vector<Point>(axis.begin() + static_cast<std::ptrdiff_t>(m_pairAxis.size()) - 1, axis.end()), (pairGapOn(board, m_pairNets[0], m_pairNets[1], m_activeLayer, width) + width) / 2);
                painter.setPen(QPen(colour, toMm(width), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                for (const std::vector<Point>* path : {&paths.left, &paths.right}) {
                    QPolygonF line;
                    for (Point p : *path) line << mm(p);
                    painter.drawPolyline(line);
                }
            } catch (const std::invalid_argument&) {
                // nothing to show for a piece of no length
            }
        }
    }

    if (m_powerMap) paintPowerMap(painter);
    drawBundle(painter);

    // Copper pours with an outline of their own: a thin dashed frame in the colour of their layer, where
    // their edge is taken to select them.
    for (const Zone& zone : board.zones) {
        if (zone.outline.size() < 3 || !layerVisible(zone.layer)) continue;
        QPolygonF outline;
        for (Point p : zone.outline) outline << mm(p);
        QColor colour = layerColour(zone.layer, board.copperLayers);
        colour.setAlpha(200);
        painter.setPen(QPen(colour, 0, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(outline);
    }
    // Areas with rules of their own: dashed frames in the accent colour, with their name.
    for (const RuleArea& area : board.ruleAreas) {
        if (area.outline.size() < 3 || (area.layer >= 0 && !layerVisible(area.layer))) continue;
        QPolygonF outline;
        for (Point p : area.outline) outline << mm(p);
        painter.setPen(QPen(QColor(0x4c, 0xc2, 0xff), 0, Qt::DashDotLine));
        painter.setBrush(QColor(0x4c, 0xc2, 0xff, 18));
        painter.drawPolygon(outline);
    }
    // Areas kept free of copper: dashed red frames, lightly filled.
    const std::vector<int> entering = m_dragging ? keepoutsUnderSelection() : std::vector<int>{};
    for (const Keepout& keepout : board.keepouts) {
        if (keepout.outline.size() < 3 || (keepout.layer >= 0 && !layerVisible(keepout.layer))) {
            continue;
        }
        QPolygonF area;
        for (Point p : keepout.outline) {
            area << mm(p);
        }
        // A part dragged into an area closed to parts: the area lights up.
        const bool entered = std::find(entering.begin(), entering.end(), static_cast<int>(&keepout - board.keepouts.data())) != entering.end();
        QPen pen(QColor(0xe5, 0x48, 0x4d), 0, entered ? Qt::SolidLine : Qt::DashLine);
        painter.setPen(pen);
        painter.setBrush(QColor(0xe5, 0x48, 0x4d, entered ? 120 : 36));
        painter.drawPolygon(area);
    }
    // The selected keepout area, and the one being drawn up to the cursor.
    if (m_selection.kind == Selection::Kind::Keepout && m_selection.index < static_cast<int>(board.keepouts.size())) {
        QPolygonF area;
        for (Point p : board.keepouts[m_selection.index].outline) area << mm(p);
        painter.setPen(QPen(QColor(255, 255, 255, 220), 0, Qt::SolidLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(area);
    }
    if ((m_selection.kind == Selection::Kind::Cutout && m_selection.index < static_cast<int>(board.cutouts.size())) ||
        (m_selection.kind == Selection::Kind::RuleArea && m_selection.index < static_cast<int>(board.ruleAreas.size())) ||
        (m_selection.kind == Selection::Kind::Zone && m_selection.index < static_cast<int>(board.zones.size()))) {
        QPolygonF area;
        for (Point p : m_selection.kind == Selection::Kind::Cutout ? board.cutouts[m_selection.index]
                       : m_selection.kind == Selection::Kind::Zone ? board.zones[m_selection.index].outline : board.ruleAreas[m_selection.index].outline) area << mm(p);
        painter.setPen(QPen(QColor(255, 255, 255, 220), 0, Qt::SolidLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(area);
    }
    if (m_selection.kind == Selection::Kind::Outline) {
        QPolygonF edge;
        for (Point p : board.outline) edge << mm(p);
        painter.setPen(QPen(QColor(255, 255, 255, 220), 0, Qt::SolidLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(edge);
    }
    // The selected drawing of the board: its points marked.
    if (m_selection.kind == Selection::Kind::Drawing && m_selection.index < static_cast<int>(board.drawings.size())) {
        const FootprintGraphic& drawing = board.drawings[m_selection.index];
        painter.setPen(QPen(QColor(255, 255, 255, 220), 0, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        if (drawing.kind == FootprintGraphic::Kind::Line) {
            painter.drawLine(mm(drawing.a), mm(drawing.b));
        } else if (drawing.kind == FootprintGraphic::Kind::Arc) {
            QPolygonF way;
            for (Point p : ctrlboard::core::graphicPath(drawing)) way << mm(p);
            painter.drawPolyline(way);
        } else if (drawing.kind == FootprintGraphic::Kind::Circle) {
            painter.drawEllipse(mm(drawing.a), toMm(drawing.radius), toMm(drawing.radius));
        } else if (drawing.kind == FootprintGraphic::Kind::Polygon) {
            QPolygonF outline;
            for (Point p : drawing.points) outline << mm(p);
            painter.drawPolygon(outline);
        } else {
            const QRectF room = textRoom(drawing);
            painter.drawRect(QRectF(room.topLeft() / 1e6, room.bottomRight() / 1e6));
        }
    }
    // The corners of the selected area as handles to drag.
    if (const std::vector<Point>* corners = const_cast<BoardView*>(this)->selectedCorners()) {
        const double half = 4.0 / m_scale;
        painter.setPen(QPen(QColor(255, 255, 255, 230), 0));
        painter.setBrush(QColor(0x4c, 0xc2, 0xff));
        for (Point corner : *corners) painter.drawRect(QRectF(mm(corner) - QPointF(half, half), QSizeF(2 * half, 2 * half)));
        painter.setBrush(Qt::NoBrush);
    }
    // Where an outline on Edge.Cuts is still open.
    for (const Point end : ctrlboard::core::openEdgeEnds(m_session.board)) {
        const double pixel = pixelsToNm(1) / 1e6;
        painter.setPen(QPen(QColor(0xff, 0x4d, 0x4f), 1.6 * pixel));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(mm(end), 6 * pixel, 6 * pixel);
    }
    if (m_tool == Tool::Draw && !m_drawPoints.empty()) {
        const QPointF first = mm(m_drawPoints[0]), now = mm(drawPoint(m_cursor, QGuiApplication::keyboardModifiers() & Qt::ControlModifier));
        painter.setPen(QPen(QColor(255, 255, 255, 200), 0, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        if (m_drawKind == DrawKind::Rect) {
            painter.drawRect(QRectF(first, now).normalized());
        } else if (m_drawKind == DrawKind::Circle) {
            const double radius = std::hypot(now.x() - first.x(), now.y() - first.y());
            painter.drawEllipse(first, radius, radius);
        } else if (m_drawKind == DrawKind::Polygon) {
            QPolygonF corners;
            for (Point p : m_drawPoints) corners << mm(p);
            corners << now;
            painter.drawPolyline(corners);
        } else if (m_drawPoints.size() >= 2) {
            // An arc and a dimension are shown as they will be with the third point where the mouse is.
            const Point a = m_drawPoints[0], b = m_drawPoints[1], c = drawPoint(m_cursor, QGuiApplication::keyboardModifiers() & Qt::ControlModifier);
            const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y), length = std::hypot(dx, dy);
            if (m_drawKind == DrawKind::Arc) {
                FootprintGraphic arc;
                arc.kind = FootprintGraphic::Kind::Arc;
                arc.a = a, arc.b = b;
                arc.radius = ctrlboard::core::arcBow(a, b, c);
                QPolygonF way;
                if (arc.radius != 0) {
                    for (Point p : ctrlboard::core::graphicPath(arc)) way << mm(p);
                } else {
                    way << mm(a) << mm(b);
                }
                painter.drawPolyline(way);
            } else if (length > 0) {
                const double offset = (dx * static_cast<double>(c.y - a.y) - dy * static_cast<double>(c.x - a.x)) / length;
                const QPointF aside(-dy / length * offset / 1e6, dx / length * offset / 1e6);
                painter.drawLine(first, first + aside);
                painter.drawLine(mm(b), mm(b) + aside);
                painter.drawLine(first + aside, mm(b) + aside);
            }
        } else {
            painter.drawLine(first, now);
        }
    }
    if (m_tool == Tool::Keepout && !m_keepoutCorners.empty()) {
        QPolygonF line;
        for (Point p : m_keepoutCorners) line << mm(p);
        line << mm(snapped(m_cursor));
        painter.setPen(QPen(QColor(0xe5, 0x48, 0x4d), 0, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(line);
    }

    // The pad of the pin picked in the schematic: filled bright, with a ring around it.
    if (m_markedPad.first >= 0 && m_markedPad.first < static_cast<int>(board.footprints.size())) {
        const Footprint& footprint = board.footprints[static_cast<std::size_t>(m_markedPad.first)];
        QPen ring(QColor(0xff, 0x9d, 0x3c), 2.5);
        ring.setCosmetic(true);
        for (const Pad& pad : footprint.pads) {
            if (pad.name != m_markedPad.second) continue;
            const Shape shape = padShape(footprint, pad);
            drawShape(painter, shape, QColor(0xff, 0x9d, 0x3c, 200));
            const Vec2 low = shape.min(), high = shape.max();
            painter.setPen(ring);
            painter.setBrush(Qt::NoBrush);
            const double edge = 0.25;
            painter.drawRect(QRectF(low.x / 1e6 - edge, low.y / 1e6 - edge, (high.x - low.x) / 1e6 + 2 * edge, (high.y - low.y) / 1e6 + 2 * edge));
        }
    }
    // An open group: a dashed frame around all of it, so it is plain what a click picks inside.
    if (m_enteredGroup != 0) {
        QRectF room;
        for (const Footprint& footprint : board.footprints) {
            if (!board.inGroup(footprint.group, m_enteredGroup)) continue;
            const QRectF box = padBox(footprint).normalized();
            room = room.isNull() ? box : room.united(box);
        }
        if (!room.isNull()) {
            QPen frame(QColor(120, 200, 255), 1.5, Qt::DashLine);
            frame.setCosmetic(true);
            painter.setPen(frame);
            painter.setBrush(Qt::NoBrush);
            const double edge = 1.0;
            painter.drawRect(QRectF(room.left() / 1e6 - edge, room.top() / 1e6 - edge, room.width() / 1e6 + 2 * edge, room.height() / 1e6 + 2 * edge));
        }
    }

    // What is selected, outlined in white and lit up: its pads brighter and its room tinted, so it stands out
    // on a crowded board as in KiCad (a thin line alone was lost among the drawings).
    QPen marker(Qt::white, 2);
    marker.setCosmetic(true);
    painter.setBrush(Qt::NoBrush);
    if (m_selection.kind == Selection::Kind::Footprint && m_selection.index < static_cast<int>(board.footprints.size())) {
        const double grow = 0.25;
        for (int index : m_group) {
            if (index >= static_cast<int>(board.footprints.size())) {
                continue;
            }
            const Footprint& footprint = board.footprints[index];
            // A locked footprint has a dashed frame.
            QPen pen = marker;
            if (footprint.locked) {
                pen.setStyle(Qt::DashLine);
                pen.setColor(QColor(255, 190, 80));
            }
            for (const Pad& pad : footprint.pads) drawShape(painter, padShape(footprint, pad), QColor(255, 255, 255, 110));
            const QRectF box = padBox(footprint);
            painter.setPen(pen);
            painter.setBrush(QColor(255, 255, 255, 28));
            painter.drawRect(QRectF(box.left() / 1e6 - grow, box.top() / 1e6 - grow, box.width() / 1e6 + 2 * grow,
                                    box.height() / 1e6 + 2 * grow));
            painter.setBrush(Qt::NoBrush);
        }
    } else if (m_selection.kind == Selection::Kind::Track || m_selection.kind == Selection::Kind::Via) {
        // Every track and via selected; a locked one in the colour of locked parts.
        trueUpCopperSet();
        for (int t : m_trackSet) {
            if (t >= static_cast<int>(board.tracks.size())) continue;
            const Track& track = board.tracks[t];
            QPen pen(track.locked ? QColor(255, 190, 80, 220) : QColor(255, 255, 255, 200), toMm(track.width), Qt::SolidLine, Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            painter.setPen(pen);
            painter.drawPath(trackPath(track));
        }
        for (int v : m_viaSet) {
            if (v >= static_cast<int>(board.vias.size())) continue;
            const Via& via = board.vias[v];
            painter.setPen(marker);
            painter.drawEllipse(mm(via.position), toMm(via.diameter) / 2 + 0.1, toMm(via.diameter) / 2 + 0.1);
        }
    }
    // The row of the Alt+click menu pointed at: shown in yellow on the board.
    if (m_hoverPick.kind != Selection::Kind::None) {
        const QColor pick(255, 220, 60, 230);
        const auto i = static_cast<std::size_t>(m_hoverPick.index);
        painter.setBrush(Qt::NoBrush);
        if (m_hoverPick.kind == Selection::Kind::Track && i < board.tracks.size()) {
            painter.setPen(QPen(pick, toMm(board.tracks[i].width) + 0.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(trackPath(board.tracks[i]));
        } else if (m_hoverPick.kind == Selection::Kind::Via && i < board.vias.size()) {
            painter.setPen(QPen(pick, 2.0 / m_scale));
            painter.drawEllipse(mm(board.vias[i].position), toMm(board.vias[i].diameter) / 2 + 0.15, toMm(board.vias[i].diameter) / 2 + 0.15);
        } else if (m_hoverPick.kind == Selection::Kind::Footprint && i < board.footprints.size()) {
            const QRectF box = padBox(board.footprints[i]).normalized();
            painter.setPen(QPen(pick, 2.0 / m_scale));
            painter.drawRect(QRectF(box.left() / 1e6, box.top() / 1e6, box.width() / 1e6, box.height() / 1e6));
        }
    }
    // The openings in the solder mask and in the paste stencil, when their layers are switched on:
    // each pad's own, as the fabrication files will have them.
    {
        const std::vector<DrawRow>& rows = drawRows();
        for (std::size_t row = 0; row < rows.size(); ++row) {
            const bool mask = rows[row].layer == DrawLayer::Mask, paste = rows[row].layer == DrawLayer::Paste;
            if ((!mask && !paste) || rows[row].other || !drawRowVisible(static_cast<int>(row))) continue;
            QColor colour = drawRowColour(rows[row]);
            colour.setAlpha(140);
            for (const Footprint& footprint : board.footprints) {
                for (const Pad& pad : footprint.pads) {
                    const bool onBack = (footprint.side == Side::Back) != pad.opposite;
                    if (pad.type == PadType::Smd && onBack != rows[row].back) continue;
                    if (paste && !board.hasPaste(footprint, pad)) continue;
                    const Coord grow = mask ? board.maskExpansionOf(footprint, pad) : -board.pasteShrinkOf(footprint, pad);
                    if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) {
                        std::vector<Vec2> corners;
                        for (Point p : padCorners(footprint, pad, grow)) corners.push_back(toVec(p));
                        drawShape(painter, Shape::polygon(corners), colour);
                    } else {
                        Pad opening = pad;
                        opening.width += 2 * grow;
                        opening.height += 2 * grow;
                        if (opening.width > 0 && opening.height > 0) drawShape(painter, padShape(footprint, opening), colour);
                    }
                }
            }
        }
    }
    painter.restore();

    // The texts of the parts being dragged: those of the rest are in the kept picture. And of the parts picked: the
    // light laid over them would dim the ones in the picture.
    if (m_selection.kind == Selection::Kind::Footprint && !m_group.empty()) {
        std::vector<char> picked(board.footprints.size(), 0);
        for (int f : m_group) {
            if (f >= 0 && f < static_cast<int>(picked.size())) picked[static_cast<std::size_t>(f)] = 1;
        }
        drawLabels(painter, boardLabels(board, dragging ? drawings : placedGraphics(board), &picked), m_scale,
                   [this](QPointF p) { return QPointF((p.x() - m_centreX) * m_scale * side() + width() / 2.0, height() / 2.0 - (p.y() - m_centreY) * m_scale); }, QRectF(rect()));
    }
    QPen ring(QColor(0xff, 0x45, 0x45), 2);
    painter.setPen(ring);
    painter.setBrush(Qt::NoBrush);
    for (Point point : m_markers) {
        painter.drawEllipse(toScreen(point), 9, 9);
    }
    if (m_banding && !m_lasso.isEmpty()) {
        painter.setPen(QPen(QColor(255, 255, 255, 200), 1, Qt::DashLine));
        painter.setBrush(QColor(255, 255, 255, 30));
        painter.drawPolygon(m_lasso);
    } else if (m_banding) {
        painter.setPen(QPen(QColor(255, 255, 255, 200), 1, m_bandTo.x() < m_bandFrom.x() ? Qt::DashLine : Qt::SolidLine));
        painter.setBrush(QColor(255, 255, 255, 30));
        painter.drawRect(QRect(m_bandFrom, m_bandTo).normalized());
    }
    // The cross of the cursor, where the next click lands on the grid.
    if (m_bundleBand) {
        painter.setPen(QPen(QColor(0x4c, 0xc2, 0xff), 1, Qt::DashLine));
        painter.setBrush(QColor(0x4c, 0xc2, 0xff, 30));
        painter.drawRect(QRect(m_bandFrom, m_bandTo).normalized());
    }
    drawRouteFacts(painter);
    if (m_showBoardSize) paintBoardSize(painter);
    if (m_powerMap) paintPowerScale(painter);
    if (const QString measure = drawMeasure(); !measure.isEmpty()) {
        const QFont font = Appearance::font(13);
        const QFontMetrics metrics(font);
        QRect plate(0, 0, metrics.horizontalAdvance(measure) + 14, metrics.height() + 6);
        plate.moveTopLeft(toScreen(m_cursor).toPoint() + QPoint(18, 18));
        if (plate.right() > width()) plate.moveRight(toScreen(m_cursor).toPoint().x() - 12);
        if (plate.bottom() > height()) plate.moveBottom(toScreen(m_cursor).toPoint().y() - 12);
        painter.setFont(font);
        painter.setPen(QPen(QColor(0x4c, 0xc2, 0xff), 1));
        painter.setBrush(QColor(20, 24, 30, 235));
        painter.drawRoundedRect(plate, 4, 4);
        painter.setPen(Qt::white);
        painter.drawText(plate, Qt::AlignCenter, measure);
    }
    if (m_cursorInside) {
        Appearance::paintCursor(painter, toScreen(snapped(m_cursor)), rect(), canvas);
    }
}

void BoardView::leaveEvent(QEvent* event) {
    m_cursorInside = false;
    if (Appearance::cursor() != Appearance::Cursor::Pointer) update();
    QWidget::leaveEvent(event);
}

void BoardView::cursorStyleChanged() {
    // A drawn cross shows where a tool lands; without one the cross of the system does.
    setCursor(m_tool == Tool::Select || Appearance::cursor() != Appearance::Cursor::Pointer ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
}

// ---- the 3D view ----------------------------------------------------------------

void BoardView::set3d(bool on) {
    if (m_3d == on) {
        return;
    }
    routeFinish();
    if (m_tool != Tool::Dimension || !on) {
        setTool(Tool::Select);
    }
    m_3d = on;
    m_centreZ = toMm(m_session.board.thickness) / 2;
    if (!on && (m_selection.kind == Selection::Kind::Part || m_selection.kind == Selection::Kind::Dimension)) {
        select({});
    }
    m_sceneStale = m_frameStale = true;
    if (m_autoFit) {
        fit();
    }
    emit view3dChanged();
    emit hint(on ? tr("3D: the middle button turns the view, with Ctrl or the right button it slides, with Shift it zooms; the wheel zooms. "
                      "Drag a part to move it, double-click a dimension to give it a value.")
                 : QString());
    update();
}

void BoardView::setViewAngle(double yaw, double pitch) {
    m_yaw = yaw;
    m_pitch = std::remainder(pitch, 360.0);
    m_frameStale = true;
    if (m_autoFit) {
        fit();
    }
    update();
}

ctrlboard::io::Camera BoardView::camera() const {
    ctrlboard::io::Camera camera;
    camera.target = {m_centreX, m_centreY, m_centreZ};
    camera.yaw = m_yaw;
    camera.pitch = m_pitch;
    camera.scale = m_scale;
    camera.width = std::max(1, width());
    camera.height = std::max(1, height());
    return camera;
}

void BoardView::setSection(const ctrlboard::io::Section& section) {
    if (section == m_section) return;
    m_section = section;
    m_cutStale = m_frameStale = m_fast = true;
    m_sharpen.start();
    emit sectionChanged();
    update();
}

void BoardView::setOpacity(const ctrlboard::io::Opacity& opacity) {
    if (opacity == m_opacity) return;
    m_opacity = opacity;
    if (!m_sceneStale) {
        ctrlboard::io::setOpacity(m_scene, m_opacity);
        ++m_sceneGeneration;
    }
    m_cutStale = m_frameStale = m_fast = true;
    m_sharpen.start();
    emit opacityChanged();
    update();
}

ctrlboard::core::Bounds3 BoardView::sceneBounds() {
    buildScene3d();
    return m_scene.bounds;
}

void BoardView::slide3d(QPointF by) {
    const Vec3 middle = camera().pointAt(width() / 2.0 - by.x(), height() / 2.0 - by.y(), 0);
    m_centreX = middle.x;
    m_centreY = middle.y;
    m_centreZ = middle.z;
}

// The scene as the board is now, and the cut of it.
void BoardView::buildScene3d() {
    using namespace ctrlboard::io;
    if (m_sceneStale) {
        SceneOptions options;
        options.style = Appearance::style();
        options.labels = false;  // written below in the drawing font
        options.selected = m_selection.kind == Selection::Kind::Footprint   ? pickId(Pick::Footprint, m_selection.index)
                           : m_selection.kind == Selection::Kind::Part      ? pickId(Pick::Part, m_selection.index)
                           : m_selection.kind == Selection::Kind::Dimension ? pickId(Pick::Dimension, m_selection.index)
                                                                            : 0;
        // With a variant shown, the board is built as that variant: its parts not placed are not there.
        const Board& shown = m_session.board;
        options.opacity = m_opacity;
        m_cutter.reset();
        m_scene = shown.findVariant(shown.shownVariant) >= 0 ? buildScene(shown.withVariant(shown.shownVariant), options) : buildScene(shown, options);
        m_sceneStale = false;
        m_cutStale = true;
        ++m_sceneGeneration;
    }
    if (m_section.on && m_cutStale) {
        if (!m_cutter) m_cutter = std::make_unique<Cutter>(m_scene, m_session.board);
        m_cutScene = m_cutter->cut(m_section);
        ++m_sceneGeneration;
    }
    if (!m_section.on && m_cutStale) {
        m_cutScene = {};
        ++m_sceneGeneration;
    }
    m_cutStale = false;
}

void BoardView::renderFrame(int samples) {
    using namespace ctrlboard::io;
    buildScene3d();
    m_frameSize = size();
    m_frameStale = false;
    // Drawn by the graphics card when it can; what is where for the mouse is then found when it is asked for.
    if (m_gl && GlRenderer::wanted()) {
        QImage picture = m_gl->render(shownScene(), m_sceneGeneration, camera(), colourOf(Appearance::style().canvas), devicePixelRatioF());
        if (!picture.isNull()) {
            m_image = std::move(picture);
            m_pickStale = true;
            return;
        }
        qWarning("ctrlBOARD: the 3D view is drawn without the graphics card (%s)", qPrintable(m_gl->problem()));
        m_gl.reset();
    }
    // Without the card: lit flat while the view moves, lit fully with shadows when it rests.
    m_frame = ctrlboard::io::render(shownScene(), camera(), colourOf(Appearance::style().canvas), samples, samples > 1);
    m_frameSamples = samples;
    m_image = QImage(m_frame.rgb.data(), m_frame.width, m_frame.height, m_frame.width * 3, QImage::Format_RGB888);
    m_pickStale = false;
}

// What is where in the 3D view, point by point, for the mouse: drawn by io::render, also when the picture
// itself comes from the graphics card.
void BoardView::ensurePickFrame() {
    if (m_frameStale || m_frameSize != size()) renderFrame(m_fast ? 1 : 2);
    if (m_pickStale || m_frame.width != width() || m_frame.height != height()) {
        m_frame = ctrlboard::io::render(shownScene(), camera(), ctrlboard::io::colourOf(Appearance::style().canvas), 1, false);
        m_pickStale = false;
    }
}

void BoardView::paint3d() {
    const Board& board = m_session.board;
    if (m_frameStale || m_frameSize != size()) {
        renderFrame(m_fast ? 1 : 2);
    }
    QPainter painter(this);
    painter.drawImage(0, 0, m_image);
    painter.setRenderHint(QPainter::Antialiasing);
    const ctrlboard::io::Camera view = camera();
    const ctrlboard::io::DrawingStyle& style = Appearance::style();

    // References above the bodies.
    const QFont font = Appearance::font(static_cast<int>(std::clamp(m_scale * 0.9, 9.0, 16.0)));
    painter.setFont(font);
    painter.setPen(Appearance::colour(style.boardText));
    if (m_scale > 6) {
        for (const ctrlboard::io::PartName& name : ctrlboard::io::partNamesInSight(board, view, m_opacity, m_section)) {
            const Vec3 p = view.project(name.at);
            painter.drawText(QRectF(p.x - 100, p.y - font.pixelSize() / 2.0 - 2, 200, font.pixelSize() + 4), Qt::AlignCenter,
                             QString::fromStdString(board.footprints[static_cast<std::size_t>(name.footprint)].reference));
        }
    }

    // Values of the dimensions.
    m_dimensionLabels.assign(board.dimensions.size(), QRect());
    const QFont valueFont = Appearance::font(13);
    painter.setFont(valueFont);
    const QFontMetrics metrics(valueFont);
    for (std::size_t i = 0; i < board.dimensions.size(); ++i) {
        const ctrlboard::io::DimensionDrawing d = ctrlboard::io::dimensionDrawing(board, static_cast<int>(i));
        if (!d.valid) {
            continue;
        }
        const Vec3 p = view.project({(d.from.x + d.to.x) / 2, (d.from.y + d.to.y) / 2, (d.from.z + d.to.z) / 2});
        const QString text = QString::fromStdString(d.text);
        QRect plate(0, 0, metrics.horizontalAdvance(text) + 12, metrics.height() + 4);
        plate.moveCenter(QPoint(static_cast<int>(p.x), static_cast<int>(p.y)));
        const bool selected = m_selection.kind == Selection::Kind::Dimension && m_selection.index == static_cast<int>(i);
        const QColor colour = selected ? QColor(0xff, 0x9d, 0x3c) : QColor(0xff, 0xd8, 0x66);
        painter.setPen(QPen(colour, 1));
        painter.setBrush(Appearance::colour(style.canvas));
        painter.drawRect(plate);
        painter.drawText(plate, Qt::AlignCenter, text);
        m_dimensionLabels[i] = plate;
    }

    QPen ring(QColor(0xff, 0x45, 0x45), 2);
    painter.setPen(ring);
    painter.setBrush(Qt::NoBrush);
    for (Point point : m_markers) {
        const Vec3 p = view.project({toMm(point.x), toMm(point.y), toMm(board.thickness)});
        painter.drawEllipse(QPointF(p.x, p.y), 9, 9);
    }
}

BoardView::Selection BoardView::pick3d(QPoint point) {
    using namespace ctrlboard::io;
    ensurePickFrame();
    for (std::size_t i = 0; i < m_dimensionLabels.size(); ++i) {
        if (m_dimensionLabels[i].contains(point)) {
            return {Selection::Kind::Dimension, static_cast<int>(i)};
        }
    }
    if (point.x() < 0 || point.y() < 0 || point.x() >= m_frame.width || point.y() >= m_frame.height) {
        return {};
    }
    // A thin line is easy to miss: look around the point too.
    std::uint32_t id = m_frame.ids[static_cast<std::size_t>(point.y()) * m_frame.width + point.x()];
    for (int dy = -3; dy <= 3 && pickKind(id) != Pick::Dimension; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            const int x = point.x() + dx, y = point.y() + dy;
            if (x >= 0 && y >= 0 && x < m_frame.width && y < m_frame.height &&
                pickKind(m_frame.ids[static_cast<std::size_t>(y) * m_frame.width + x]) == Pick::Dimension) {
                id = m_frame.ids[static_cast<std::size_t>(y) * m_frame.width + x];
            }
        }
    }
    switch (pickKind(id)) {
        case Pick::Footprint: return {Selection::Kind::Footprint, pickIndex(id)};
        case Pick::Part: return {Selection::Kind::Part, pickIndex(id)};
        case Pick::Dimension: return {Selection::Kind::Dimension, pickIndex(id)};
        default: return {};
    }
}

void BoardView::press3d(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        m_panning = true;  // what the drag does is decided while it goes: by the buttons and keys held
        m_upsideDown = std::abs(m_pitch) > 90;
        m_panFrom = event->pos();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (m_tool == Tool::Dimension) {
        dimensionClick(event->pos(), event->modifiers().testFlag(Qt::ShiftModifier));
        return;
    }
    const Board& board = m_session.board;
    const Selection found = pick3d(event->pos());
    select(found);
    m_dragFrom = m_panFrom = event->pos();
    m_upsideDown = std::abs(m_pitch) > 90;
    // What is locked stays - an enclosure around the board is - and so does everything when the board is seen
    // nearly on its edge, where a pixel would be centimetres: the drag turns the view.
    const bool fixed = (found.kind == Selection::Kind::Footprint &&
                        (board.footprints[found.index].locked || ctrlboard::core::isEnclosure(board.footprints[found.index]))) ||
                       std::abs(std::sin(m_pitch * 3.14159265358979 / 180)) < 0.1;
    if (!fixed && (found.kind == Selection::Kind::Footprint || found.kind == Selection::Kind::Part)) {
        m_dragging = true;
        m_dragMoved = false;
        m_dragOrigin = found.kind == Selection::Kind::Footprint ? board.footprints[found.index].position
                                                                : board.parts[found.index].position;
        m_dragStart3d = camera().unproject(event->position().x(), event->position().y(), toMm(board.thickness));
    } else if (fixed || found.kind == Selection::Kind::None) {
        m_orbiting = true;
    }
}

void BoardView::move3d(QMouseEvent* event) {
    Board& board = m_session.board;
    const double top = toMm(board.thickness);
    const Vec3 here = camera().unproject(event->position().x(), event->position().y(), top);
    m_cursor = {fromMm(here.x), fromMm(here.y)};
    emit cursorMoved(here.x, here.y);
    const auto moving = [this] {
        m_autoFit = false;
        m_fast = m_frameStale = true;
        m_sharpen.start();
        update();
    };
    const Nav navigation = m_panning ? navigationFor(event->buttons(), event->modifiers()) : Nav::None;
    if (navigation == Nav::Pan) {
        slide3d(event->pos() - m_panFrom);
        m_panFrom = event->pos();
        moving();
        return;
    }
    if (navigation == Nav::Zoom) {
        const QPoint delta = event->pos() - m_panFrom;
        m_panFrom = event->pos();
        m_scale = std::clamp(m_scale * std::pow(1.01, -delta.y()), 0.5, 2000.0);
        moving();
        return;
    }
    if (m_panning && navigation == Nav::None) {
        m_panFrom = event->pos();
        return;
    }
    if (m_orbiting || navigation == Nav::Rotate) {
        const QPoint delta = event->pos() - m_panFrom;
        m_panFrom = event->pos();
        // All the way round, over the top and from below; upside down the picture still follows the hand.
        m_yaw = std::fmod(m_yaw + (m_upsideDown ? -1 : 1) * delta.x() * m_nav.rotateSpeed, 360.0);
        m_pitch = std::remainder(m_pitch + delta.y() * m_nav.rotateSpeed, 360.0);
        const bool keep = m_autoFit;
        moving();
        m_autoFit = keep;
        return;
    }
    if (!m_dragging) {
        return;
    }
    if (!m_dragMoved && (event->pos() - m_dragFrom).manhattanLength() < 4) {
        return;
    }
    if (!m_dragMoved) {
        m_session.checkpoint();
        m_dragMoved = true;
    }
    const Point target = snapped({m_dragOrigin.x + fromMm(here.x - m_dragStart3d.x), m_dragOrigin.y + fromMm(here.y - m_dragStart3d.y)});
    if (m_selection.kind == Selection::Kind::Footprint && m_selection.index < static_cast<int>(board.footprints.size())) {
        board.footprints[m_selection.index].position = target;
    } else if (m_selection.kind == Selection::Kind::Part && m_selection.index < static_cast<int>(board.parts.size())) {
        board.parts[m_selection.index].position = target;
    }
    m_sceneStale = true;
    const bool keep = m_autoFit;
    moving();
    m_autoFit = keep;
    emit selectionChanged();
}

// One click of the Dimension tool: the first names where the dimension
// starts, the second where it ends, and the dimension is made.
void BoardView::dimensionClick(QPoint point, bool height) {
    using namespace ctrlboard::io;
    Board& board = m_session.board;
    ensurePickFrame();
    if (point.x() < 0 || point.y() < 0 || point.x() >= m_frame.width || point.y() >= m_frame.height) {
        return;
    }
    const std::size_t at = static_cast<std::size_t>(point.y()) * m_frame.width + point.x();
    const std::uint32_t id = m_frame.ids[at];
    DimAnchor anchor;
    switch (pickKind(id)) {
        case Pick::Footprint:
            anchor.kind = DimAnchor::Kind::Footprint;
            anchor.name = board.footprints[pickIndex(id)].reference;
            break;
        case Pick::Part:
            anchor.kind = DimAnchor::Kind::Part;
            anchor.name = board.parts[pickIndex(id)].name;
            break;
        case Pick::Board:
            anchor.kind = DimAnchor::Kind::Board;
            break;
        default:
            emit hint(tr("Dimension: click a part, the enclosure or the board."));
            return;
    }
    // Where the click landed: on what is drawn there, or on the board plane when it went through glass.
    const float depth = m_frame.depth[at];
    const Vec3 where = std::isfinite(depth) && pickKind(id) != Pick::Part ? camera().pointAt(point.x(), point.y(), depth)
                                                                           : camera().unproject(point.x(), point.y(), toMm(board.thickness));
    if (!m_dimensionStarted) {
        m_dimensionStarted = true;
        m_dimensionFrom = anchor;
        m_dimensionFromPoint = where;
        emit hint(tr("Dimension: now click the second thing. It is the one that moves when the dimension gets a value."));
        return;
    }
    Dimension dimension;
    try {
        dimension = dimensionBetween(board, m_dimensionFrom, m_dimensionFromPoint, anchor, where, height);
    } catch (const std::exception& problem) {
        emit hint(findings::inLanguage(problem.what()));
        return;
    }
    if (dimension.from.kind == dimension.to.kind && dimension.from.name == dimension.to.name && dimension.from.edge == dimension.to.edge) {
        emit hint(tr("Dimension: the two ends are the same place. Click another thing or another edge."));
        return;
    }
    for (int n = 1;; ++n) {
        dimension.name = "D" + std::to_string(n);
        if (board.findDimension(dimension.name) < 0) {
            break;
        }
    }
    m_session.checkpoint();
    board.dimensions.push_back(dimension);
    setTool(Tool::Select);
    m_selection = {Selection::Kind::Dimension, static_cast<int>(board.dimensions.size()) - 1};
    emit selectionChanged();
    finishEdit();
    emit hint(tr("Dimension %1 added. Double-click it to give it a value.").arg(QString::fromStdString(dimension.name)));
}

bool BoardView::setDimensionValue(int index, double mm, QString* error) {
    Board& board = m_session.board;
    if (index < 0 || index >= static_cast<int>(board.dimensions.size())) {
        return false;
    }
    m_session.checkpoint();
    try {
        setDimension(board, board.dimensions[index], mm);
    } catch (const std::exception& problem) {
        m_session.forgetCheckpoint();
        if (error) {
            *error = findings::inLanguage(problem.what());
        }
        return false;
    }
    emit selectionChanged();
    finishEdit();
    return true;
}
