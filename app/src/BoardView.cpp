#include "BoardView.h"

#include <algorithm>
#include <cmath>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Zones.h"

using namespace ctrlboard::core;

namespace {

constexpr double kSnapNm = 50'000;  // parts and track corners land on a 0.05 mm grid
const QColor kCanvas(0x10, 0x14, 0x1a);
const QColor kBoard(0x16, 0x30, 0x1f);
const QColor kOutline(0xe8, 0xd4, 0x4d);

QPointF mm(Vec2 p) { return {p.x / 1e6, p.y / 1e6}; }
QPointF mm(Point p) { return {toMm(p.x), toMm(p.y)}; }

void drawShape(QPainter& painter, const Shape& shape, const QColor& colour) {
    if (shape.kind == Shape::Kind::Rect) {
        painter.fillRect(QRectF(mm(shape.a), mm(shape.b)), colour);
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
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(320, 240);
}

QColor BoardView::layerColour(int layer, int layers) {
    static const QColor inner[] = {QColor(0xc2, 0xa0, 0x00), QColor(0x2e, 0x9e, 0x4f), QColor(0xb0, 0x5c, 0xc8),
                                   QColor(0xd9, 0x7a, 0x1e)};
    if (layer == 0) {
        return QColor(0xd0, 0x31, 0x2d);
    }
    if (layer == layers - 1) {
        return QColor(0x2f, 0x6f, 0xd6);
    }
    return inner[(layer - 1) % 4];
}

// ---- view ---------------------------------------------------------------------

QPointF BoardView::toScreen(Point point) const {
    return {(toMm(point.x) - m_centreX) * m_scale + width() / 2.0, height() / 2.0 - (toMm(point.y) - m_centreY) * m_scale};
}

Point BoardView::toBoard(QPointF screen) const {
    return {fromMm((screen.x() - width() / 2.0) / m_scale + m_centreX),
            fromMm((height() / 2.0 - screen.y()) / m_scale + m_centreY)};
}

double BoardView::pixelsToNm(double pixels) const { return pixels / m_scale * 1e6; }

void BoardView::fit() {
    const Board& board = m_session.board;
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

void BoardView::zoomTo(Point point) {
    m_centreX = toMm(point.x);
    m_centreY = toMm(point.y);
    m_scale = std::max(m_scale, 40.0);
    m_autoFit = false;
    update();
}

void BoardView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_autoFit) {
        fit();
    }
}

void BoardView::wheelEvent(QWheelEvent* event) {
    // The point under the cursor stays where it is.
    m_autoFit = false;
    const Point before = toBoard(event->position());
    m_scale = std::clamp(m_scale * std::pow(1.0015, event->angleDelta().y()), 0.5, 2000.0);
    const Point after = toBoard(event->position());
    m_centreX += toMm(before.x - after.x);
    m_centreY += toMm(before.y - after.y);
    update();
}

// ---- state --------------------------------------------------------------------

void BoardView::setTool(Tool tool) {
    if (m_tool == tool) {
        return;
    }
    routeFinish();
    m_tool = tool;
    setCursor(tool == Tool::Route ? Qt::CrossCursor : Qt::ArrowCursor);
    emit toolChanged();
    emit hint(tool == Tool::Route ? tr("Track: click a pad, a via or the end of a track to start. V places a via, Esc ends.")
                                  : QString());
    update();
}

bool BoardView::layerVisible(int layer) const {
    return layer < 0 || layer >= static_cast<int>(m_hidden.size()) || !m_hidden[layer];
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
    m_selection = selection;
    emit selectionChanged();
    update();
}

void BoardView::setHighlightedNet(int net) {
    m_highlightedNet = net;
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
                                                                     : 0;
    if (m_selection.index >= count) {
        m_selection = {};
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
    if (!m_session.board.zones.empty()) {
        fillZones(m_session.board);
    }
    m_session.notify();
}

// ---- picking ------------------------------------------------------------------

BoardView::Selection BoardView::hit(Point point) const {
    const Board& board = m_session.board;
    const Vec2 p = toVec(point);
    const double reach = pixelsToNm(4);

    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        const Footprint& footprint = board.footprints[f];
        for (const Pad& pad : footprint.pads) {
            if (layerVisible(padLayer(board, footprint, pad)) && distance(p, padShape(footprint, pad)) <= reach) {
                return {Selection::Kind::Footprint, static_cast<int>(f)};
            }
        }
    }
    for (std::size_t v = 0; v < board.vias.size(); ++v) {
        const Vec2 centre = toVec(board.vias[v].position);
        if (std::hypot(p.x - centre.x, p.y - centre.y) <= static_cast<double>(board.vias[v].diameter) / 2 + reach) {
            return {Selection::Kind::Via, static_cast<int>(v)};
        }
    }
    // A track on the active layer wins over one below it.
    int found = -1;
    for (std::size_t t = 0; t < board.tracks.size(); ++t) {
        const Track& track = board.tracks[t];
        if (layerVisible(track.layer) &&
            pointSegmentDistance(p, toVec(track.a), toVec(track.b)) <= static_cast<double>(track.width) / 2 + reach &&
            (found < 0 || track.layer == m_activeLayer)) {
            found = static_cast<int>(t);
        }
    }
    if (found >= 0) {
        return {Selection::Kind::Track, found};
    }
    for (std::size_t f = 0; f < board.footprints.size(); ++f) {
        if (padBox(board.footprints[f]).contains(QPointF(p.x, p.y))) {
            return {Selection::Kind::Footprint, static_cast<int>(f)};
        }
    }
    return {};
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

Point BoardView::snapped(Point point) const {
    return {static_cast<Coord>(std::llround(static_cast<double>(point.x) / kSnapNm) * kSnapNm),
            static_cast<Coord>(std::llround(static_cast<double>(point.y) / kSnapNm) * kSnapNm)};
}

// Where a track from the last corner ends for this cursor position: on a pad
// or via of the net when the cursor is over one, else along the nearest of
// the eight directions.
Point BoardView::routeEnd(Point cursor) const {
    const Anchor anchor = anchorAt(cursor);
    if (anchor.found && anchor.net == m_routeNet) {
        return anchor.point;
    }
    const double dx = static_cast<double>(cursor.x - m_routeLast.x);
    const double dy = static_cast<double>(cursor.y - m_routeLast.y);
    const double angle = std::round(std::atan2(dy, dx) / (3.14159265358979323846 / 4)) * (3.14159265358979323846 / 4);
    const double length = dx * std::cos(angle) + dy * std::sin(angle);
    const double step = kSnapNm * ((std::abs(std::cos(angle)) > 0.01 && std::abs(std::sin(angle)) > 0.01) ? 1.41421356237 : 1.0);
    const double snappedLength = std::round(length / step) * step;
    return {m_routeLast.x + static_cast<Coord>(std::llround(std::cos(angle) * snappedLength)),
            m_routeLast.y + static_cast<Coord>(std::llround(std::sin(angle) * snappedLength))};
}

// ---- mouse and keys -----------------------------------------------------------

void BoardView::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        if (event->button() == Qt::RightButton && m_routing) {
            routeFinish();
            return;
        }
        m_panning = true;
        m_panFrom = event->pos();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const Point point = toBoard(event->position());
    if (m_tool == Tool::Route) {
        routeClick(point);
        return;
    }
    select(hit(point));
    if (m_selection.kind == Selection::Kind::Footprint) {
        m_dragging = true;
        m_dragMoved = false;
        m_dragFrom = event->pos();
        m_dragOrigin = m_session.board.footprints[m_selection.index].position;
    }
}

void BoardView::mouseMoveEvent(QMouseEvent* event) {
    m_cursor = toBoard(event->position());
    emit cursorMoved(toMm(m_cursor.x), toMm(m_cursor.y));
    if (m_panning) {
        const QPoint delta = event->pos() - m_panFrom;
        m_panFrom = event->pos();
        m_autoFit = false;
        m_centreX -= delta.x() / m_scale;
        m_centreY += delta.y() / m_scale;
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
        m_session.board.footprints[m_selection.index].position =
            snapped({m_dragOrigin.x + fromMm(delta.x() / m_scale), m_dragOrigin.y - fromMm(delta.y() / m_scale)});
        emit selectionChanged();
        update();
        return;
    }
    if (m_routing) {
        update();
    }
}

void BoardView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        m_panning = false;
    }
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        if (m_dragMoved) {
            finishEdit();
        }
    }
}

void BoardView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_routing) {
        routeFinish();
    }
}

void BoardView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (m_routing) {
            routeFinish();
        } else if (m_tool == Tool::Route) {
            setTool(Tool::Select);
        } else {
            select({});
        }
        return;
    }
    if (event->key() == Qt::Key_V && m_routing) {
        routeVia();
        return;
    }
    QWidget::keyPressEvent(event);
}

// ---- editing ------------------------------------------------------------------

void BoardView::rotateSelected() {
    if (m_selection.kind != Selection::Kind::Footprint) {
        return;
    }
    m_session.checkpoint();
    Footprint& footprint = m_session.board.footprints[m_selection.index];
    footprint.rotation = std::fmod(footprint.rotation + 90.0, 360.0);
    emit selectionChanged();
    finishEdit();
}

void BoardView::flipSelected() {
    if (m_selection.kind != Selection::Kind::Footprint) {
        return;
    }
    m_session.checkpoint();
    Footprint& footprint = m_session.board.footprints[m_selection.index];
    footprint.side = footprint.side == Side::Front ? Side::Back : Side::Front;
    emit selectionChanged();
    finishEdit();
}

void BoardView::deleteSelected() {
    Board& board = m_session.board;
    if (m_selection.kind == Selection::Kind::None) {
        return;
    }
    m_session.checkpoint();
    if (m_selection.kind == Selection::Kind::Footprint) {
        board.footprints.erase(board.footprints.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Track) {
        board.tracks.erase(board.tracks.begin() + m_selection.index);
    } else {
        board.vias.erase(board.vias.begin() + m_selection.index);
    }
    m_selection = {};
    emit selectionChanged();
    finishEdit();
}

void BoardView::routeClick(Point cursor) {
    Board& board = m_session.board;
    if (!m_routing) {
        const Anchor anchor = anchorAt(cursor);
        if (!anchor.found || anchor.net <= 0) {
            emit hint(tr("A track starts on a pad, a via or the end of a track that has a net."));
            return;
        }
        m_routing = true;
        m_routeChanged = false;
        m_routeNet = anchor.net;
        m_routeLast = anchor.point;
        if (anchor.layer >= 0) {
            setActiveLayer(anchor.layer);
        }
        setHighlightedNet(m_routeNet);
        return;
    }
    // Looked up before the new track exists: its own end is not a place to land on.
    const Anchor target = anchorAt(cursor);
    const Point end = routeEnd(cursor);
    if (end == m_routeLast) {
        return;
    }
    if (!m_routeChanged) {
        m_session.checkpoint();
        m_routeChanged = true;
    }
    board.tracks.push_back({m_routeNet, m_activeLayer, m_routeLast, end, board.trackWidthOf(m_routeNet)});
    m_routeLast = end;
    // Ending on a pad, via or track end of the net finishes the track.
    if (target.found && target.net == m_routeNet && target.point == end) {
        routeFinish();
    } else {
        update();
    }
}

void BoardView::routeVia() {
    Board& board = m_session.board;
    if (board.copperLayers < 2) {
        return;
    }
    if (!m_routeChanged) {
        m_session.checkpoint();
        m_routeChanged = true;
    }
    board.vias.push_back({m_routeNet, m_routeLast, board.rules.viaDiameter, board.rules.viaDrill});
    // Front and back swap; from an inner layer the track goes to the front.
    setActiveLayer(m_activeLayer == 0 ? board.copperLayers - 1 : 0);
    update();
}

void BoardView::routeFinish() {
    if (!m_routing) {
        return;
    }
    m_routing = false;
    setHighlightedNet(0);
    if (m_routeChanged) {
        finishEdit();
    }
    update();
}

// ---- painting -----------------------------------------------------------------

void BoardView::paintEvent(QPaintEvent*) {
    const Board& board = m_session.board;
    QPainter painter(this);
    painter.fillRect(rect(), kCanvas);
    painter.setRenderHint(QPainter::Antialiasing);

    // Board coordinates: millimetres, Y up.
    painter.save();
    painter.translate(width() / 2.0, height() / 2.0);
    painter.scale(m_scale, -m_scale);
    painter.translate(-m_centreX, -m_centreY);

    if (board.outline.size() >= 3) {
        QPolygonF outline;
        for (Point p : board.outline) {
            outline << mm(p);
        }
        painter.setBrush(kBoard);
        QPen pen(kOutline, 0);
        painter.setPen(pen);
        painter.drawPolygon(outline);
    }

    const std::vector<CopperItem> copper = collectCopper(board);
    const auto colourOf = [&](const CopperItem& item, int layer, int alpha) {
        QColor colour = layerColour(layer, board.copperLayers);
        if (m_highlightedNet > 0 && item.net == m_highlightedNet) {
            colour = colour.lighter(170);
        } else if (m_highlightedNet > 0) {
            alpha = alpha / 2;
        }
        colour.setAlpha(alpha);
        return colour;
    };

    // Back to front, the active layer last so it lies on top.
    std::vector<int> order;
    for (int layer = board.copperLayers - 1; layer >= 0; --layer) {
        if (layer != m_activeLayer && layerVisible(layer)) {
            order.push_back(layer);
        }
    }
    if (layerVisible(m_activeLayer)) {
        order.push_back(m_activeLayer);
    }
    for (int layer : order) {
        for (const CopperItem& item : copper) {
            if (item.kind == CopperItem::Kind::Zone && item.layer == layer) {
                drawShape(painter, item.shape, colourOf(item, layer, 90));
            }
        }
        for (const CopperItem& item : copper) {
            if (item.layer == layer && item.kind != CopperItem::Kind::Zone && item.kind != CopperItem::Kind::Via) {
                drawShape(painter, item.shape, colourOf(item, layer, 225));
            }
        }
    }

    // Copper on every layer: through-hole pads and vias, with their holes.
    for (const CopperItem& item : copper) {
        if (item.layer >= 0) {
            continue;
        }
        const bool via = item.kind == CopperItem::Kind::Via;
        QColor colour = via ? QColor(0xc8, 0xc8, 0xc8) : QColor(0xd9, 0xa5, 0x20);
        if (m_highlightedNet > 0 && item.net != m_highlightedNet) {
            colour.setAlpha(120);
        }
        drawShape(painter, item.shape, colour);
        const double drill = via ? static_cast<double>(board.vias[item.index].drill)
                                 : static_cast<double>(board.footprints[item.index].pads[item.padIndex].drill);
        if (drill > 0) {
            const Vec2 centre = {(item.shape.min().x + item.shape.max().x) / 2, (item.shape.min().y + item.shape.max().y) / 2};
            drawShape(painter, Shape::circle(centre, drill / 2), kCanvas);
        }
    }
    for (const Shape& hole : mechanicalHoles(board)) {
        drawShape(painter, hole, kCanvas);
    }

    // Missing connections.
    QPen airwire(QColor(255, 255, 255, 170), 0, Qt::DashLine);
    painter.setPen(airwire);
    for (const Airwire& wire : findAirwires(board)) {
        painter.drawLine(mm(wire.from), mm(wire.to));
    }

    // The track being drawn.
    if (m_routing) {
        QColor colour = layerColour(m_activeLayer, board.copperLayers);
        colour.setAlpha(170);
        QPen pen(colour, toMm(board.trackWidthOf(m_routeNet)), Qt::SolidLine, Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(mm(m_routeLast), mm(routeEnd(m_cursor)));
    }

    // What is selected, outlined in white.
    QPen marker(Qt::white, 0);
    painter.setBrush(Qt::NoBrush);
    if (m_selection.kind == Selection::Kind::Footprint && m_selection.index < static_cast<int>(board.footprints.size())) {
        const QRectF box = padBox(board.footprints[m_selection.index]);
        const double grow = 0.25;
        painter.setPen(marker);
        painter.drawRect(QRectF(box.left() / 1e6 - grow, box.top() / 1e6 - grow, box.width() / 1e6 + 2 * grow,
                                box.height() / 1e6 + 2 * grow));
    } else if (m_selection.kind == Selection::Kind::Track && m_selection.index < static_cast<int>(board.tracks.size())) {
        const Track& track = board.tracks[m_selection.index];
        QPen pen(QColor(255, 255, 255, 200), toMm(track.width), Qt::SolidLine, Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(mm(track.a), mm(track.b));
    } else if (m_selection.kind == Selection::Kind::Via && m_selection.index < static_cast<int>(board.vias.size())) {
        const Via& via = board.vias[m_selection.index];
        painter.setPen(marker);
        painter.drawEllipse(mm(via.position), toMm(via.diameter) / 2 + 0.1, toMm(via.diameter) / 2 + 0.1);
    }
    painter.restore();

    // Texts and marks are drawn in pixels, so they keep their size.
    painter.setPen(QColor(0xf2, 0xf2, 0xf2));
    QFont font = painter.font();
    font.setPixelSize(static_cast<int>(std::clamp(m_scale * 0.9, 9.0, 16.0)));
    painter.setFont(font);
    if (m_scale > 6) {
        for (const Footprint& footprint : board.footprints) {
            const QRectF box = padBox(footprint);
            const QPointF top = toScreen({static_cast<Coord>((box.left() + box.right()) / 2), static_cast<Coord>(box.bottom())});
            painter.drawText(QRectF(top.x() - 100, top.y() - font.pixelSize() - 6, 200, font.pixelSize() + 4),
                             Qt::AlignHCenter | Qt::AlignBottom, QString::fromStdString(footprint.reference));
        }
    }
    QPen ring(QColor(0xff, 0x45, 0x45), 2);
    painter.setPen(ring);
    painter.setBrush(Qt::NoBrush);
    for (Point point : m_markers) {
        painter.drawEllipse(toScreen(point), 9, 9);
    }
}
