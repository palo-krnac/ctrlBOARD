#pragma once

#include <string>
#include <vector>

#include <QPoint>
#include <QSvgRenderer>
#include <QWidget>

#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/mcp/Session.h"

// The schematic of the open board: pan, zoom, place parts, draw wires, put
// net names on them. Every edit goes through the session, so it can be
// undone and an AI agent working over MCP sees it at once, and a schematic
// the agent draws appears here as it grows.
class SchematicView : public QWidget {
    Q_OBJECT

public:
    enum class Tool { Select, Wire, Label, Place };

    struct Selection {
        enum class Kind { None, Symbol, Wire, Label };
        Kind kind = Kind::None;
        int index = -1;
    };

    explicit SchematicView(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    // The schematic may have changed: draw it again when it did.
    void refresh();
    void fit();

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    // Parts of this symbol are placed with each click until Esc. A power
    // symbol gets `value` as the name of its net.
    void startPlacing(const ctrlboard::core::SymbolDef& symbol, const std::string& value = {});

    Selection selection() const { return m_selection; }
    void select(Selection selection);
    void rotateSelected();
    void mirrorSelected();
    void deleteSelected();
    void addLabel(ctrlboard::core::Point at, const std::string& net);

    // Between schematic coordinates and pixels of this widget.
    QPointF toScreen(ctrlboard::core::Point point) const;
    ctrlboard::core::Point toSchematic(QPointF screen) const;
    // The nearest point of the 1.27 mm grid everything sits on.
    static ctrlboard::core::Point snapped(ctrlboard::core::Point point);

signals:
    void selectionChanged();
    void toolChanged();
    void hint(const QString& text);
    void cursorMoved(double xMm, double yMm);
    // The Label tool was clicked here: ask for the name of the net.
    void labelRequested(ctrlboard::core::Point at);
    // A part was double-clicked: edit it.
    void symbolActivated(int index);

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
    // A wire end that sits on a pin of a part and follows it.
    struct Attached {
        int wire = 0;
        bool second = false;  // the b end
        int pin = 0;
    };

    Selection hit(ctrlboard::core::Point point) const;
    bool connectsAt(ctrlboard::core::Point point) const;
    std::vector<Attached> attachedTo(int symbol) const;
    void follow(int symbol, const std::vector<Attached>& attached);
    void wireClick(ctrlboard::core::Point point);
    void wireFinish();
    void finishEdit();

    ctrlboard::mcp::Session& m_session;
    std::string m_svg;
    QSvgRenderer m_renderer;
    ctrlboard::io::SchematicFrame m_frame;
    double m_scale = 6;                   // pixels per millimetre
    double m_centreX = 0, m_centreY = 0;  // schematic point at the middle of the widget, in mm
    bool m_autoFit = true;

    Tool m_tool = Tool::Select;
    Selection m_selection;
    ctrlboard::core::Point m_cursor;

    bool m_panning = false;
    QPoint m_panFrom;
    bool m_dragging = false;
    bool m_dragMoved = false;
    QPoint m_dragFrom;
    ctrlboard::core::Point m_dragOrigin;
    std::vector<Attached> m_dragAttached;

    bool m_wiring = false;
    bool m_wireChanged = false;
    ctrlboard::core::Point m_wireLast;

    ctrlboard::core::SymbolDef m_placing;
    std::string m_placingValue;
    int m_placingRotation = 0;
};
