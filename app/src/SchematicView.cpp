#include "SchematicView.h"

#include <algorithm>
#include <cmath>

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include "Appearance.h"
#include "ctrlboard/io/Outputs.h"

SchematicView::SchematicView(ctrlboard::mcp::Session& session, QWidget* parent) : QWidget(parent), m_session(session) {
    setMinimumSize(320, 240);
    refresh();
}

void SchematicView::refresh() {
    const std::string svg = ctrlboard::io::renderSchematicSvg(m_session.board.schematic, Appearance::style());
    if (svg != m_svg) {
        m_svg = svg;
        m_renderer.load(QByteArray::fromStdString(svg));
        update();
    }
}

void SchematicView::fit() {
    m_zoom = 1;
    m_offset = {};
    update();
}

void SchematicView::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), Appearance::colour(Appearance::style().paper));
    if (!m_renderer.isValid() || m_session.board.schematic.empty()) {
        painter.setPen(QColor(0x88, 0x88, 0x88));
        painter.drawText(rect(), Qt::AlignCenter, tr("The schematic is empty."));
        return;
    }
    // The picture keeps its proportions and sits in the middle.
    const QSizeF size = m_renderer.defaultSize();
    const double scale = std::min(width() / size.width(), height() / size.height()) * m_zoom;
    const QSizeF shown = size * scale;
    const QPointF corner((width() - shown.width()) / 2 + m_offset.x(), (height() - shown.height()) / 2 + m_offset.y());
    painter.setRenderHint(QPainter::Antialiasing);
    m_renderer.render(&painter, QRectF(corner, shown));
}

void SchematicView::wheelEvent(QWheelEvent* event) {
    // The point under the cursor stays where it is.
    const double factor = std::pow(1.0015, event->angleDelta().y());
    const double zoom = std::clamp(m_zoom * factor, 0.2, 40.0);
    const QPointF centre(width() / 2.0, height() / 2.0);
    const QPointF fromCentre = event->position() - centre - m_offset;
    m_offset -= fromCentre * (zoom / m_zoom - 1);
    m_zoom = zoom;
    update();
}

void SchematicView::mousePressEvent(QMouseEvent* event) {
    m_panning = true;
    m_panFrom = event->pos();
}

void SchematicView::mouseMoveEvent(QMouseEvent* event) {
    if (m_panning) {
        m_offset += event->pos() - m_panFrom;
        m_panFrom = event->pos();
        update();
    }
}

void SchematicView::mouseReleaseEvent(QMouseEvent*) { m_panning = false; }
