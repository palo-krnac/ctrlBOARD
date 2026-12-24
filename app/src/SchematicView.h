#pragma once

#include <string>
#include <vector>

#include <QPoint>
#include <QSvgRenderer>
#include <QImage>
#include "DrawingList.h"
#include <QTimer>
#include <memory>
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
    // The picture on the screen is drawn for the view as it is, not stretched from one before.
    bool isSharp() const { return m_sheetScale == m_scale && m_sheetCentreX == m_centreX && m_sheetCentreY == m_centreY; }
    enum class Tool { Select, Wire, Bus, Label, Place, Text, NoConnect, Sheet, SheetPin, Line, Rect, Circle, Arc, BusEntry, Polygon, GlobalLabel, HierLabel, Image, Table };
    static bool isLabelTool(Tool tool) { return tool == Tool::Label || tool == Tool::GlobalLabel || tool == Tool::HierLabel; }

    struct Selection {
        // Reference and Value are the two texts of a part; their index is the part's.
        enum class Kind { None, Symbol, Wire, Label, Text, NoConnect, Sheet, Reference, Value, Drawing, Image, Table };
        Kind kind = Kind::None;
        int index = -1;
        bool operator==(const Selection& other) const { return kind == other.kind && index == other.index; }
    };

    explicit SchematicView(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    // The schematic may have changed: draw it again when it did.
    void refresh();
    void fit();

    // The sheet that is shown and edited: the top one, or a sheet inside it.
    ctrlboard::core::Schematic& sheet();
    const ctrlboard::core::Schematic& sheet() const;
    const std::vector<int>& sheetPath() const { return m_path; }
    QString sheetName() const;
    void openSheet(const std::vector<int>& path);
    void showAt(ctrlboard::core::Point point);  // brings the point to the middle of the window
    void enterSheet(int box);
    void leaveSheet();
    // A box for a new sheet with its lower left corner here; false when the name is taken.
    // `repeats`: the name of a box of this sheet whose drawing the new sheet uses once more; empty for a sheet of its own.
    QStringList sheetBoxNames() const;  // the boxes of the sheet that is shown
    bool addSheet(ctrlboard::core::Point at, const std::string& name, const std::string& repeats = {});
    bool addSheetPin(int box, ctrlboard::core::Point at, const std::string& name);

    // The wheel: percent of zoom per notch, turned round or not, about the cursor or the middle.
    void setWheel(int step, bool invert, bool toCursor) { m_wheelStep = step; m_wheelInvert = invert; m_wheelToCursor = toCursor; }

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    // Parts of this symbol are placed with each click until Esc. A power
    // symbol gets `value` as the name of its net.
    void startPlacing(const ctrlboard::core::SymbolDef& symbol, const std::string& value = {});

    // The one selected thing; nothing when several are selected.
    Selection selection() const { return m_selected.size() == 1 ? m_selected.front() : Selection{}; }
    const std::vector<Selection>& selected() const { return m_selected; }
    // KiCad's Move Exactly and the arrow keys: what is selected moves by the step (on the grid), wires stretch.
    bool moveSelectedBy(ctrlboard::core::Point step);
    void select(Selection selection);
    void selectAll();
    // The net shown on the sheet that is open (its wires and pins in a wide pale stroke), and one pin marked, as
    // KiCad's highlighting from the board; both go when another sheet is opened or the drawing changes.
    void setShownNet(const ctrlboard::core::SchNetOnSheet& net);
    void clearShownNet();
    bool showsNet() const { return !m_netWires.empty() || !m_netPins.empty(); }
    const std::vector<int>& shownNetWires() const { return m_netWires; }
    void setMarkedPin(int symbol, int pin);   // -1: none
    std::pair<int, int> markedPin() const { return m_markedPin; }
    // The findings of the schematic check: each is marked on its sheet, as KiCad's ERC markers.
    void setProblems(std::vector<ctrlboard::core::SchProblem> problems);
    void showPoint(ctrlboard::core::Point at);  // the view comes to the point, closer
    // As KiCad: the net name just given hangs on the cursor until a click puts it down; Esc takes it back.
    void floatLastLabel();
    bool zoomToSelection();  // KiCad's Zoom to Selection
    // As KiCad's Select Connection: the wires joined to the selected wires (end on end, or an end on a wire), on and on.
    void selectConnection();
    // These symbols of the sheet that is shown, selected; the first brought into the window when it is outside.
    void selectSymbols(const std::vector<int>& indices);
    void copySelected();
    void paste();
    void duplicateSelected();
    void addText(ctrlboard::core::Point at, const std::string& text);
    void rotateSelected();
    void mirrorSelected();
    void deleteSelected();
    void addLabel(ctrlboard::core::Point at, const std::string& net, bool global = false);
    // A net name as it is given, put on the grid point nearest to `at`.
    void addLabel(ctrlboard::core::Point at, ctrlboard::core::SchLabel label);
    // A picture or a table put on the sheet: its lower left (picture) or upper left (table) corner goes to the grid point at `at`.
    void addImage(ctrlboard::core::Point at, ctrlboard::core::SchImage image);
    void addTable(ctrlboard::core::Point at, ctrlboard::core::SchTable table);
    bool addSheetPin(int box, ctrlboard::core::Point at, const std::string& name, ctrlboard::core::LabelShape shape);

    // Between schematic coordinates and pixels of this widget.
    QPointF toScreen(ctrlboard::core::Point point) const;
    ctrlboard::core::Point toSchematic(QPointF screen) const;
    // The nearest point of the 1.27 mm grid everything sits on.
    static ctrlboard::core::Point snapped(ctrlboard::core::Point point);
    static std::pair<ctrlboard::core::Point, ctrlboard::core::Point> drawingBox(const ctrlboard::core::SymbolGraphic& drawing);
    std::vector<int> selectedDrawings() const;
    std::pair<ctrlboard::core::Point, ctrlboard::core::Point> drawingsBox(const std::vector<int>& drawings) const;

signals:
    void selectionChanged();
    // A part was clicked: on this pin of it, or beside its pins (-1).
    void pinPicked(int symbol, int pin);
    void toolChanged();
    void hint(const QString& text);
    void cursorMoved(double xMm, double yMm);
    // The Label tool was clicked here: ask for the name of the net.
    void labelRequested(ctrlboard::core::Point at);
    void imageRequested(ctrlboard::core::Point at);
    void tableRequested(ctrlboard::core::Point at);
    // The Text tool was clicked here: ask for the note.
    void textRequested(ctrlboard::core::Point at);
    // The Sheet tool was clicked here: ask for the name of the new sheet.
    void sheetRequested(ctrlboard::core::Point at);
    // The Sheet Pin tool was clicked on the edge of this box: ask for the name of the pin.
    void sheetPinRequested(int box, ctrlboard::core::Point at);
    // Another sheet is shown.
    void sheetChanged();
    // A part was double-clicked: edit it.
    void symbolActivated(int index);
    // The frame of the sheet or its title block was clicked: its settings are asked for.
    void frameActivated();
    // The right button was clicked, not dragged; what lies there is selected. The menu goes to this place of the screen.
    void menuWanted(const QPoint& global);
    // A net name, a text or a wire was double-clicked: show what it is.
    void itemActivated(SchematicView::Selection item);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

public:
    // The cursor chosen in View -> Cursor has changed.
    void cursorStyleChanged();
    // While drawing a wire or a polygon: the last piece or corner is taken back. False when nothing was being drawn.
    bool stepBack();
    // Something is being drawn, dragged or carried: Ctrl+Z works on that (undoWhileBusy) and Redo waits.
    bool busy() const;
    bool undoWhileBusy();
    // The polygon is closed, the wire finished. False when nothing was being drawn.
    bool finishDrawing();
    // The corner of the wire being drawn goes to the other side. False when no wire is being drawn.
    bool switchCorner();

protected:
    void leaveEvent(QEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

    // The way the slanted entry of the Bus Entry tool points: 0 to 3, a quarter turn each; R turns it.
    int busEntryTurn() const { return m_entryTurn; }

private:
    int m_entryTurn = 0;
    // What is moved by a drag, with where it started.
    struct Moved {
        Selection item;
        ctrlboard::core::Point a, b;
        std::vector<ctrlboard::core::Point> pins;  // of a sheet box
    };
    struct Clipboard {
        std::vector<ctrlboard::core::SchSymbol> symbols;
        std::vector<ctrlboard::core::SchWire> wires;
        std::vector<ctrlboard::core::SchLabel> labels;
        std::vector<ctrlboard::core::SchText> texts;
        std::vector<ctrlboard::core::Point> noConnects;
        std::vector<ctrlboard::core::SymbolGraphic> drawings;
        std::vector<ctrlboard::core::SchImage> images;
        std::vector<ctrlboard::core::SchTable> tables;
        std::vector<ctrlboard::core::SchSheetBox> boxes;  // each with the sheet it stands for
        std::vector<ctrlboard::core::Schematic> sheets;
        ctrlboard::core::Point origin;
        bool empty() const { return symbols.empty() && wires.empty() && labels.empty() && texts.empty() && noConnects.empty() && drawings.empty() && images.empty() && tables.empty() && boxes.empty(); }
    };

    Selection hit(ctrlboard::core::Point point) const;
    std::vector<Selection> hitsAt(ctrlboard::core::Point point) const;
    QString describe(Selection item) const;  // "Net name SDA", for the menu of Alt+click
    int boxEdgeAt(ctrlboard::core::Point point) const;
    bool isSelected(Selection item) const;
    bool connectsAt(ctrlboard::core::Point point) const;
    bool pinUprightAt(ctrlboard::core::Point point) const;
    std::vector<ctrlboard::core::Point> pinsOf(int symbol) const;
    // The pins of a part went elsewhere (it was turned or mirrored): what sat on them follows.
    void repin(int symbol, const std::vector<ctrlboard::core::Point>& before);
    QRectF labelBox(int label) const;
    QRectF objectBox(Selection item) const;
    QRectF symbolTextBox(int symbol, bool value) const;
    void tidy();
    void findLooseEnds();
    bool transformBlock(bool mirror);
    QPoint m_mouseAt{-1, -1};  // where the mouse was last seen over the view
    bool m_floating = false;  // what was pasted or is moved with M hangs on the cursor until a click
    void startFloating(bool checkpoint);
    bool m_quietCopy = false, m_pasteOwn = false;
    void takeSystemClipboard();
    void endFloating(bool keep);
    std::vector<ctrlboard::core::Point> m_looseWireEnds, m_loosePins;
    void beginDrag();
    void dragBy(ctrlboard::core::Point delta);
    void settleMove();
    QPoint m_menuFrom{-1, -1};  // where the right button went down, while it may still be a click
    void dropWireSelection();
    // touching: a frame drawn from right to left takes what it touches, as KiCad; else what is wholly inside.
    void selectInside(QRectF box, bool add, bool touching = false);
    void pruneSelection();
    void wireClick(ctrlboard::core::Point point);
    void wireFinish();
    void finishEdit();

    ctrlboard::mcp::Session& m_session;
    std::vector<int> m_path;  // the boxes to go through from the top sheet to the one shown
    std::vector<ctrlboard::core::SchProblem> m_problems;
    std::string m_svg;
    QSvgRenderer m_renderer;
    // The sheet as drawn for the view: painted again only when the sheet or the view changes, so moving the
    // mouse costs nothing. While the view is zoomed or panned the picture is stretched with it, and drawn
    // anew by other threads beside it, from a recording of the sheet (m_sheetPicture).
    void drawSheet(QPainter& painter);
    void sharpenSheet();
    void recordSheet();
    QImage m_sheetImage;
    QColor m_sheetPaper;   // the colour of the paper in it
    int m_svgSerial = 0, m_sheetSerial = -1;
    double m_sheetScale = 0, m_sheetCentreX = 0, m_sheetCentreY = 0;
    std::shared_ptr<const DrawingList> m_sheetPicture;
    bool m_sheetBusy = false;
    void zoomStep();
    void zoomAbout(QPointF anchor, double scale);
    QTimer m_zoomTimer;        // the glide of a notch of the wheel
    double m_zoomTarget = 0;   // the scale the glide goes to; 0 = none
    QPointF m_zoomAnchor;
    ctrlboard::io::SchematicFrame m_frame;
    double m_scale = 6;                   // pixels per millimetre
    double m_centreX = 0, m_centreY = 0;  // schematic point at the middle of the widget, in mm
    bool m_autoFit = true;
    int m_wheelStep = 15;
    bool m_wheelInvert = false, m_wheelToCursor = true;

    Tool m_tool = Tool::Select;
    std::vector<Selection> m_selected;
    std::vector<int> m_netWires;
    std::vector<ctrlboard::core::Point> m_netPins;
    std::pair<int, int> m_markedPin{-1, -1};
    ctrlboard::core::Point m_cursor;
public:
    ctrlboard::core::Point cursorPoint() const { return m_cursor; }
private:
    Clipboard m_clipboard;

    // Selecting with a frame.
    bool m_banding = false;
    bool m_bandAdds = false;
    bool m_bandOnFrame = false;   // the empty place pressed is on the frame of the sheet
    bool m_overFrame = false;     // the mouse is over the frame: said once in the status bar
    QPoint m_bandFrom, m_bandTo;

    bool m_panning = false;
    bool m_cursorInside = false;  // the mouse is over the view: the drawn cross is shown
    QPoint m_panFrom;
    // A corner of the selected sheet box is dragged: the box changes its size, the pins on the moved edges go along.
    bool m_resizing = false, m_resizeMoved = false;
    int m_resizeBox = -1;
    bool m_resizeRight = false, m_resizeTop = false;
    ctrlboard::core::SchSheetBox m_resizeFrom;
    std::vector<ctrlboard::core::SchWire> m_resizeWires;
    void resizeTo(ctrlboard::core::Point corner);
    bool m_dragging = false;
    // Which coordinates of the one drawing dragged follow the cursor: 1 a.x, 2 a.y, 4 b.x, 8 b.y. All of
    // them move the drawing; fewer pull one of its ends or corners.
    int m_dragEnds = 15;
    static std::vector<std::pair<ctrlboard::core::Point, int>> handlesOf(const ctrlboard::core::SymbolGraphic& drawing);
    bool m_dragMoved = false;
    QPoint m_dragFrom;
    std::vector<Moved> m_dragMovedItems;
    // The wires as they were when the drag began, and what of them goes along.
    std::vector<ctrlboard::core::SchWire> m_dragWires;
    ctrlboard::core::Point m_dragDelta;  // how far it is by now
    bool m_dragNew = false;              // what is moved was just pasted: it was joined to nothing
    std::vector<char> m_dragWhole;
    std::vector<ctrlboard::core::Point> m_dragAnchors, m_dragFixed;

    bool m_wiring = false;
    bool m_postureSet = false;
    bool m_autoWire = false;  // the wire was started by a click on an open end: then back to selecting  // the way of the next piece of wire is chosen (by the mouse or by the key)
    bool m_drawing = false;                 // a line or a frame is being drawn: its first point is set
    ctrlboard::core::Point m_drawFrom;
    std::vector<ctrlboard::core::Point> m_corners;  // a polygon is being drawn: the corners clicked so far
    void closePolygon();
    bool m_arcHasEnd = false;               // an arc: its start and its end are set, the bow follows the cursor
    ctrlboard::core::Point m_arcEnd;
    bool m_wireChanged = false;
    bool m_wireBus = false;
    ctrlboard::core::Point m_wireLast;
    bool m_wireLevelFirst = true;  // the piece from the last point runs level, then upright
    struct WireStep {
        ctrlboard::core::Point from;
        std::size_t wires = 0;
        bool levelFirst = true;
    };
    std::vector<WireStep> m_wireSteps;  // one for each click, for Backspace

    ctrlboard::core::SymbolDef m_placing;
    std::string m_placingValue;
    int m_placingRotation = 0;
    int m_placingUnit = 1;            // of a part of several units: the one placed next
    std::string m_placingReference;   // and the reference its units share
};
