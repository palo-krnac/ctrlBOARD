#pragma once

#include <vector>

#include <QColor>
#include <QPointF>
#include <QWidget>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/mcp/Session.h"

// The picture of the board: pan, zoom, select, move parts, draw tracks.
// Every edit goes through the session, so it can be undone and an AI agent
// working over MCP sees it at once.
class BoardView : public QWidget {
    Q_OBJECT

public:
    enum class Tool { Select, Route };

    struct Selection {
        enum class Kind { None, Footprint, Track, Via };
        Kind kind = Kind::None;
        int index = -1;
    };

    explicit BoardView(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    void fit();
    void zoomTo(ctrlboard::core::Point point);

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);

    bool layerVisible(int layer) const;
    void setLayerVisible(int layer, bool visible);
    int activeLayer() const { return m_activeLayer; }
    void setActiveLayer(int layer);

    Selection selection() const { return m_selection; }
    void select(Selection selection);
    // The net drawn brighter than the rest; 0 = none.
    void setHighlightedNet(int net);
    // Places marked with a ring, for example the findings of a rule check.
    void setMarkers(std::vector<ctrlboard::core::Point> markers);

    void rotateSelected();
    void flipSelected();
    void deleteSelected();

    // The board was replaced or changed from outside: drop what no longer exists.
    void boardChanged();

    static QColor layerColour(int layer, int layers);

    // Between board coordinates and pixels of this widget.
    QPointF toScreen(ctrlboard::core::Point point) const;
    ctrlboard::core::Point toBoard(QPointF screen) const;

signals:
    void selectionChanged();
    void cursorMoved(double xMm, double yMm);
    void toolChanged();
    void activeLayerChanged();
    void hint(const QString& text);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // Something a track can start or end on.
    struct Anchor {
        bool found = false;
        ctrlboard::core::Point point;
        int net = 0;
        int layer = -1;  // -1 = any layer
    };

    double pixelsToNm(double pixels) const;

    Selection hit(ctrlboard::core::Point point) const;
    Anchor anchorAt(ctrlboard::core::Point point) const;
    ctrlboard::core::Point snapped(ctrlboard::core::Point point) const;
    ctrlboard::core::Point routeEnd(ctrlboard::core::Point cursor) const;

    void finishEdit();
    void routeClick(ctrlboard::core::Point cursor);
    void routeVia();
    void routeFinish();

    ctrlboard::mcp::Session& m_session;
    double m_scale = 10;            // pixels per millimetre
    double m_centreX = 0, m_centreY = 0;  // board point at the middle of the widget, in mm
    bool m_autoFit = true;          // keep the whole board in view until the user pans or zooms

    Tool m_tool = Tool::Select;
    std::vector<bool> m_hidden;
    int m_activeLayer = 0;
    Selection m_selection;
    int m_highlightedNet = 0;
    std::vector<ctrlboard::core::Point> m_markers;

    QPoint m_panFrom;
    bool m_panning = false;
    bool m_dragging = false;
    bool m_dragMoved = false;
    QPoint m_dragFrom;
    ctrlboard::core::Point m_dragOrigin;

    bool m_routing = false;
    bool m_routeChanged = false;
    int m_routeNet = 0;
    ctrlboard::core::Point m_routeLast;
    ctrlboard::core::Point m_cursor;
};
