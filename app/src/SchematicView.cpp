#include "SchematicView.h"

#include <algorithm>
#include <cmath>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include "Appearance.h"

using namespace ctrlboard::core;

namespace {

constexpr Coord kGrid = kSchematicGrid / 2;
const QColor kAccent(0xff, 0x9d, 0x3c);

// The room a placed part takes in the schematic, in nanometres.
QRectF symbolBox(const SchSymbol& symbol) {
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    const auto include = [&](Point p) {
        minX = std::min(minX, static_cast<double>(p.x)), maxX = std::max(maxX, static_cast<double>(p.x));
        minY = std::min(minY, static_cast<double>(p.y)), maxY = std::max(maxY, static_cast<double>(p.y));
    };
    include(symbol.position);
    for (const SymbolPin& pin : symbol.symbol.pins) {
        include(pinPosition(symbol, pin));
    }
    for (const SymbolGraphic& graphic : symbol.symbol.graphics) {
        if (graphic.kind == SymbolGraphic::Kind::Circle) {
            const Point c = symbolPoint(symbol, graphic.a);
            include({c.x - graphic.radius, c.y - graphic.radius});
            include({c.x + graphic.radius, c.y + graphic.radius});
        } else {
            include(symbolPoint(symbol, graphic.a));
            include(symbolPoint(symbol, graphic.b));
        }
    }
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
}

bool onSegment(Point p, Point a, Point b) {
    return (b.x - a.x) * (p.y - a.y) == (b.y - a.y) * (p.x - a.x) && p.x >= std::min(a.x, b.x) &&
           p.x <= std::max(a.x, b.x) && p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y);
}

// The far end of a pin: where it meets the body.
Point pinInner(const SymbolPin& pin) {
    switch (((pin.angle % 360) + 360) % 360) {
        case 90: return {pin.at.x, pin.at.y + pin.length};
        case 180: return {pin.at.x - pin.length, pin.at.y};
        case 270: return {pin.at.x, pin.at.y - pin.length};
        default: return {pin.at.x + pin.length, pin.at.y};
    }
}

}  // namespace

SchematicView::SchematicView(ctrlboard::mcp::Session& session, QWidget* parent) : QWidget(parent), m_session(session) {
    setMinimumSize(320, 240);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    refresh();
}

Point SchematicView::snapped(Point point) {
    const auto snap = [](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / kGrid)) * kGrid; };
    return {snap(point.x), snap(point.y)};
}

QPointF SchematicView::toScreen(Point point) const {
    return {width() / 2.0 + (toMm(point.x) - m_centreX) * m_scale, height() / 2.0 - (toMm(point.y) - m_centreY) * m_scale};
}

Point SchematicView::toSchematic(QPointF screen) const {
    return {fromMm(m_centreX + (screen.x() - width() / 2.0) / m_scale), fromMm(m_centreY - (screen.y() - height() / 2.0) / m_scale)};
}

void SchematicView::refresh() {
    const Schematic& schematic = m_session.board.schematic;
    const std::string svg = ctrlboard::io::renderSchematicSvg(schematic, Appearance::style(), m_session.board.name);
    if (svg != m_svg) {
        m_svg = svg;
        m_renderer.load(QByteArray::fromStdString(svg));
        m_frame = ctrlboard::io::schematicFrame(schematic);
    }
    const int count = m_selection.kind == Selection::Kind::Symbol  ? static_cast<int>(schematic.symbols.size())
                      : m_selection.kind == Selection::Kind::Wire  ? static_cast<int>(schematic.wires.size())
                      : m_selection.kind == Selection::Kind::Label ? static_cast<int>(schematic.labels.size())
                                                                   : 0;
    if (m_selection.index >= count) {
        m_selection = {};
        emit selectionChanged();
    }
    if (m_autoFit) {
        fit();
    }
    update();
}

void SchematicView::fit() {
    m_centreX = (m_frame.minX + m_frame.maxX) / 2e6;
    m_centreY = (m_frame.minY + m_frame.maxY) / 2e6;
    const double w = std::max(1.0, (m_frame.maxX - m_frame.minX) / 1e6), h = std::max(1.0, (m_frame.maxY - m_frame.minY) / 1e6);
    // A small schematic is not blown up to fill the window.
    m_scale = std::min(14.0, std::min(width() / w, height() / h));
    m_autoFit = true;
    update();
}

void SchematicView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_autoFit) {
        fit();
    }
}

void SchematicView::finishEdit() { m_session.notify(); }

// ---- state --------------------------------------------------------------------

void SchematicView::setTool(Tool tool) {
    wireFinish();
    m_tool = tool;
    setCursor(tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    emit toolChanged();
    emit hint(tool == Tool::Wire    ? tr("Wire: click to start, click for each corner. It ends on a pin or a wire, or with a double-click or Esc.")
              : tool == Tool::Label ? tr("Net name: click a wire or a pin.")
              : tool == Tool::Place ? tr("Click to place the part, R turns it, Esc ends.")
                                    : QString());
    update();
}

void SchematicView::startPlacing(const SymbolDef& symbol, const std::string& value) {
    m_placing = symbol;
    m_placingValue = value;
    m_placingRotation = 0;
    setTool(Tool::Place);
}

void SchematicView::select(Selection selection) {
    m_selection = selection;
    emit selectionChanged();
    update();
}

SchematicView::Selection SchematicView::hit(Point point) const {
    const Schematic& schematic = m_session.board.schematic;
    const double reach = 5 / m_scale * 1e6;
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) {
        const Point at = schematic.labels[i].at;
        if (std::hypot(static_cast<double>(point.x - at.x), static_cast<double>(point.y - at.y)) <= reach + 0.6e6) {
            return {Selection::Kind::Label, static_cast<int>(i)};
        }
    }
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) {
        const QRectF box = symbolBox(schematic.symbols[i]).adjusted(-0.5e6, -0.5e6, 0.5e6, 0.5e6);
        if (box.contains(QPointF(static_cast<double>(point.x), static_cast<double>(point.y)))) {
            return {Selection::Kind::Symbol, static_cast<int>(i)};
        }
    }
    for (std::size_t i = 0; i < schematic.wires.size(); ++i) {
        if (pointSegmentDistance(toVec(point), toVec(schematic.wires[i].a), toVec(schematic.wires[i].b)) <= reach) {
            return {Selection::Kind::Wire, static_cast<int>(i)};
        }
    }
    return {};
}

// Is there a pin or a wire at this point for a new wire to end on?
bool SchematicView::connectsAt(Point point) const {
    const Schematic& schematic = m_session.board.schematic;
    for (const SchSymbol& symbol : schematic.symbols) {
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pinPosition(symbol, pin) == point) {
                return true;
            }
        }
    }
    for (const SchWire& wire : schematic.wires) {
        if (onSegment(point, wire.a, wire.b)) {
            return true;
        }
    }
    return false;
}

std::vector<SchematicView::Attached> SchematicView::attachedTo(int symbol) const {
    const Schematic& schematic = m_session.board.schematic;
    const SchSymbol& part = schematic.symbols[symbol];
    std::vector<Attached> attached;
    for (std::size_t p = 0; p < part.symbol.pins.size(); ++p) {
        const Point at = pinPosition(part, part.symbol.pins[p]);
        for (std::size_t w = 0; w < schematic.wires.size(); ++w) {
            if (schematic.wires[w].a == at) attached.push_back({static_cast<int>(w), false, static_cast<int>(p)});
            if (schematic.wires[w].b == at) attached.push_back({static_cast<int>(w), true, static_cast<int>(p)});
        }
    }
    return attached;
}

void SchematicView::follow(int symbol, const std::vector<Attached>& attached) {
    Schematic& schematic = m_session.board.schematic;
    const SchSymbol& part = schematic.symbols[symbol];
    for (const Attached& end : attached) {
        const Point at = pinPosition(part, part.symbol.pins[end.pin]);
        (end.second ? schematic.wires[end.wire].b : schematic.wires[end.wire].a) = at;
    }
}

// ---- editing ------------------------------------------------------------------

void SchematicView::rotateSelected() {
    if (m_tool == Tool::Place) {
        m_placingRotation = (m_placingRotation + 90) % 360;
        update();
        return;
    }
    if (m_selection.kind != Selection::Kind::Symbol) {
        return;
    }
    m_session.checkpoint();
    const std::vector<Attached> attached = attachedTo(m_selection.index);
    SchSymbol& symbol = m_session.board.schematic.symbols[m_selection.index];
    symbol.rotation = (symbol.rotation + 90) % 360;
    follow(m_selection.index, attached);
    finishEdit();
}

void SchematicView::mirrorSelected() {
    if (m_selection.kind != Selection::Kind::Symbol) {
        return;
    }
    m_session.checkpoint();
    const std::vector<Attached> attached = attachedTo(m_selection.index);
    SchSymbol& symbol = m_session.board.schematic.symbols[m_selection.index];
    symbol.mirror = !symbol.mirror;
    follow(m_selection.index, attached);
    finishEdit();
}

void SchematicView::deleteSelected() {
    Schematic& schematic = m_session.board.schematic;
    if (m_selection.kind == Selection::Kind::None) {
        return;
    }
    m_session.checkpoint();
    if (m_selection.kind == Selection::Kind::Symbol) {
        schematic.symbols.erase(schematic.symbols.begin() + m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Wire) {
        schematic.wires.erase(schematic.wires.begin() + m_selection.index);
    } else {
        schematic.labels.erase(schematic.labels.begin() + m_selection.index);
    }
    m_selection = {};
    emit selectionChanged();
    finishEdit();
}

void SchematicView::addLabel(Point at, const std::string& net) {
    if (net.empty()) {
        return;
    }
    m_session.checkpoint();
    m_session.board.schematic.labels.push_back({net, snapped(at)});
    finishEdit();
}

void SchematicView::wireClick(Point point) {
    Schematic& schematic = m_session.board.schematic;
    if (!m_wiring) {
        m_wiring = true;
        m_wireChanged = false;
        m_wireLast = point;
        return;
    }
    if (point == m_wireLast) {
        return;
    }
    // Looked up before the new wire exists: its own end is not a place to land on.
    const bool lands = connectsAt(point);
    if (!m_wireChanged) {
        m_session.checkpoint();
        m_wireChanged = true;
    }
    // Wires run level and upright: a slanted step becomes a corner.
    if (point.x != m_wireLast.x && point.y != m_wireLast.y) {
        const Point corner = {point.x, m_wireLast.y};
        schematic.wires.push_back({m_wireLast, corner});
        m_wireLast = corner;
    }
    schematic.wires.push_back({m_wireLast, point});
    m_wireLast = point;
    if (lands) {
        wireFinish();
    } else {
        refresh();
    }
}

void SchematicView::wireFinish() {
    if (!m_wiring) {
        return;
    }
    m_wiring = false;
    if (m_wireChanged) {
        finishEdit();
    }
    update();
}

// ---- mouse and keys -----------------------------------------------------------

void SchematicView::wheelEvent(QWheelEvent* event) {
    // The point under the cursor stays where it is.
    m_autoFit = false;
    const Point before = toSchematic(event->position());
    m_scale = std::clamp(m_scale * std::pow(1.0015, event->angleDelta().y()), 0.5, 200.0);
    const Point after = toSchematic(event->position());
    m_centreX += toMm(before.x - after.x);
    m_centreY += toMm(before.y - after.y);
    update();
}

void SchematicView::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        if (event->button() == Qt::RightButton && m_wiring) {
            wireFinish();
            return;
        }
        if (event->button() == Qt::RightButton && m_tool != Tool::Select) {
            setTool(Tool::Select);
            return;
        }
        m_panning = true;
        m_panFrom = event->pos();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    Schematic& schematic = m_session.board.schematic;
    const Point raw = toSchematic(event->position());
    const Point point = snapped(raw);
    switch (m_tool) {
        case Tool::Wire:
            wireClick(point);
            return;
        case Tool::Label:
            emit labelRequested(point);
            return;
        case Tool::Place: {
            SchSymbol part = makeSchSymbol(schematic, m_placing);
            if (!m_placingValue.empty()) {
                part.value = m_placingValue;
            }
            part.position = point;
            part.rotation = m_placingRotation;
            m_session.checkpoint();
            schematic.symbols.push_back(part);
            m_selection = {Selection::Kind::Symbol, static_cast<int>(schematic.symbols.size()) - 1};
            emit selectionChanged();
            finishEdit();
            return;
        }
        case Tool::Select:
            break;
    }
    select(hit(raw));
    // An empty place: the sheet is moved, as with the right button.
    if (m_selection.kind == Selection::Kind::None) {
        m_panning = true;
        m_panFrom = event->pos();
        return;
    }
    m_dragging = true;
    m_dragMoved = false;
    m_dragFrom = event->pos();
    if (m_selection.kind == Selection::Kind::Symbol) {
        m_dragOrigin = schematic.symbols[m_selection.index].position;
        m_dragAttached = attachedTo(m_selection.index);
    } else if (m_selection.kind == Selection::Kind::Label) {
        m_dragOrigin = schematic.labels[m_selection.index].at;
    } else {
        m_dragging = false;
    }
}

void SchematicView::mouseMoveEvent(QMouseEvent* event) {
    m_cursor = snapped(toSchematic(event->position()));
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
    if (m_dragging) {
        const QPoint delta = event->pos() - m_dragFrom;
        if (!m_dragMoved && delta.manhattanLength() < 4) {
            return;
        }
        if (!m_dragMoved) {
            m_session.checkpoint();
            m_dragMoved = true;
            m_autoFit = false;  // the sheet stays put while a part is moved
        }
        Schematic& schematic = m_session.board.schematic;
        const Point target = snapped({m_dragOrigin.x + fromMm(delta.x() / m_scale), m_dragOrigin.y - fromMm(delta.y() / m_scale)});
        if (m_selection.kind == Selection::Kind::Symbol) {
            schematic.symbols[m_selection.index].position = target;
            follow(m_selection.index, m_dragAttached);
        } else {
            schematic.labels[m_selection.index].at = target;
        }
        refresh();
        return;
    }
    if (m_wiring || m_tool == Tool::Place) {
        update();
    }
}

void SchematicView::mouseReleaseEvent(QMouseEvent* event) {
    m_panning = false;
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        if (m_dragMoved) {
            finishEdit();
        }
    }
}

void SchematicView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (m_wiring) {
        wireFinish();
        return;
    }
    if (m_tool == Tool::Select) {
        const Selection found = hit(toSchematic(event->position()));
        if (found.kind == Selection::Kind::Symbol) {
            m_dragging = m_panning = false;
            emit symbolActivated(found.index);
        }
    }
}

void SchematicView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (m_wiring) {
            wireFinish();
        } else if (m_tool != Tool::Select) {
            setTool(Tool::Select);
        } else {
            select({});
        }
        return;
    }
    QWidget::keyPressEvent(event);
}

// ---- painting -----------------------------------------------------------------

void SchematicView::paintEvent(QPaintEvent*) {
    const Schematic& schematic = m_session.board.schematic;
    QPainter painter(this);
    painter.fillRect(rect(), Appearance::colour(Appearance::style().paper));
    painter.setRenderHint(QPainter::Antialiasing);

    if (m_renderer.isValid() && !schematic.empty()) {
        const QPointF corner = toScreen({static_cast<Coord>(m_frame.minX), static_cast<Coord>(m_frame.maxY)});
        m_renderer.render(&painter, QRectF(corner, QSizeF((m_frame.maxX - m_frame.minX) / 1e6 * m_scale,
                                                         (m_frame.maxY - m_frame.minY) / 1e6 * m_scale)));
    } else if (m_tool == Tool::Select) {
        painter.setPen(QColor(0x88, 0x88, 0x88));
        painter.drawText(rect(), Qt::AlignCenter, tr("The schematic is empty. A places a part, W draws a wire, L names a net."));
    }

    // The grid, when it is wide enough to be of use.
    if (m_scale * toMm(kSchematicGrid) >= 10) {
        QColor dots = Appearance::colour(Appearance::style().pinNumber);
        dots.setAlpha(90);
        painter.setPen(QPen(dots, 1.5));
        const Point low = toSchematic(QPointF(0, height())), high = toSchematic(QPointF(width(), 0));
        for (Coord x = low.x / kSchematicGrid * kSchematicGrid - kSchematicGrid; x <= high.x; x += kSchematicGrid) {
            for (Coord y = low.y / kSchematicGrid * kSchematicGrid - kSchematicGrid; y <= high.y; y += kSchematicGrid) {
                painter.drawPoint(toScreen({x, y}));
            }
        }
    }

    // What is selected.
    painter.setBrush(Qt::NoBrush);
    if (m_selection.kind == Selection::Kind::Symbol && m_selection.index < static_cast<int>(schematic.symbols.size())) {
        const QRectF box = symbolBox(schematic.symbols[m_selection.index]);
        const QPointF a = toScreen({static_cast<Coord>(box.left()), static_cast<Coord>(box.bottom())});
        const QPointF b = toScreen({static_cast<Coord>(box.right()), static_cast<Coord>(box.top())});
        painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
        painter.drawRect(QRectF(a, b).normalized().adjusted(-5, -5, 5, 5));
    } else if (m_selection.kind == Selection::Kind::Wire && m_selection.index < static_cast<int>(schematic.wires.size())) {
        painter.setPen(QPen(kAccent, 3, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(toScreen(schematic.wires[m_selection.index].a), toScreen(schematic.wires[m_selection.index].b));
    } else if (m_selection.kind == Selection::Kind::Label && m_selection.index < static_cast<int>(schematic.labels.size())) {
        painter.setPen(QPen(kAccent, 1.5));
        painter.drawEllipse(toScreen(schematic.labels[m_selection.index].at), 7, 7);
    }

    // The wire being drawn: from the last corner to the cursor.
    if (m_wiring) {
        painter.setPen(QPen(Appearance::colour(Appearance::style().wire), 1.5, Qt::DashLine));
        const Point corner = {m_cursor.x, m_wireLast.y};
        painter.drawLine(toScreen(m_wireLast), toScreen(corner));
        painter.drawLine(toScreen(corner), toScreen(m_cursor));
    }
    if (m_tool == Tool::Wire || m_tool == Tool::Label) {
        painter.setPen(QPen(kAccent, 1.5));
        painter.drawEllipse(toScreen(m_cursor), 4, 4);
    }

    // The part about to be placed follows the cursor.
    if (m_tool == Tool::Place) {
        SchSymbol ghost;
        ghost.symbol = m_placing;
        ghost.position = m_cursor;
        ghost.rotation = m_placingRotation;
        QColor colour = Appearance::colour(Appearance::style().symbol);
        colour.setAlpha(150);
        painter.setPen(QPen(colour, 1.5));
        for (const SymbolGraphic& graphic : ghost.symbol.graphics) {
            const QPointF a = toScreen(symbolPoint(ghost, graphic.a)), b = toScreen(symbolPoint(ghost, graphic.b));
            if (graphic.kind == SymbolGraphic::Kind::Line) {
                painter.drawLine(a, b);
            } else if (graphic.kind == SymbolGraphic::Kind::Rect) {
                painter.drawRect(QRectF(a, b).normalized());
            } else {
                painter.drawEllipse(a, toMm(graphic.radius) * m_scale, toMm(graphic.radius) * m_scale);
            }
        }
        for (const SymbolPin& pin : ghost.symbol.pins) {
            if (!pin.hidden) {
                painter.drawLine(toScreen(symbolPoint(ghost, pin.at)), toScreen(symbolPoint(ghost, pinInner(pin))));
            }
        }
    }
}
