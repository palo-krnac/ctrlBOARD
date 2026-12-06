#pragma once

#include <string>

#include <QPoint>
#include <QSvgRenderer>
#include <QWidget>

#include "ctrlboard/mcp/Session.h"

// The schematic of the open board, as a picture that can be panned and
// zoomed. It follows the session, so a schematic an AI agent draws over MCP
// appears here as it grows. Editing with the mouse is not here yet.
class SchematicView : public QWidget {
    Q_OBJECT

public:
    explicit SchematicView(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    // The schematic may have changed: draw it again when it did.
    void refresh();
    void fit();

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    ctrlboard::mcp::Session& m_session;
    std::string m_svg;
    QSvgRenderer m_renderer;
    double m_zoom = 1;       // 1 = the whole schematic fits the widget
    QPointF m_offset;        // pan, in pixels
    bool m_panning = false;
    QPoint m_panFrom;
};
