#pragma once

#include <QKeyEvent>

#include <map>
#include <set>
#include <vector>

#include <QString>
#include <QWidget>

#include "ctrlboard/core/BasicLibrary.h"
#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/mcp/Session.h"

class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QTreeWidget;
class QPushButton;
class QTableWidget;
class PartCanvas;
class QTreeWidgetItem;

// The library editor: footprints and schematic symbols are made and changed
// here. What is saved becomes one of the user's own parts and is written to
// the user's library file; the libraries that come with the program are
// never changed, saving one of their parts makes a copy of it.
class LibraryEditor : public QWidget {
    Q_OBJECT

public:
    enum class Kind { Footprint, Symbol };

    explicit LibraryEditor(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    // Where the user's own parts are kept.
    static QString ownLibraryPath();

    // How the list is grouped, and what it lists.
    enum class Grouping { Category, Library, None };
    Grouping grouping() const { return m_grouping; }
    void setGrouping(Grouping grouping);
    // Footprints only: list those with a 3D model, to look through the models by category.
    void setModelsOnly(bool only);
    bool modelsOnly() const { return m_modelsOnly; }
    QTreeWidget* tree() const { return m_tree; }
    // What the symbol being edited is as a part: its footprint, the fit of pins and pads, the 3D model.
    QString partState() const;
    // Asks for a footprint from the libraries, listed by category. Empty when none was chosen.
    QString chooseFootprint(const QString& current);

    Kind kind() const { return m_kind; }
    void setKind(Kind kind);
    // The units of View -> Units have changed.
    void unitsChanged();
    // The list follows the libraries of the session.
    void refreshList();
    void fit();

    bool open(const QString& name);       // a part of the current kind from the library
    void startNew(const QString& name);   // an empty part of the current kind
    const ctrlboard::core::Footprint& footprint() const { return m_footprint; }
    const ctrlboard::core::SymbolDef& symbol() const { return m_symbol; }
    bool changed() const { return m_changed; }
    // Undo and redo of the part being edited, as in KiCad's footprint and symbol editors: each change of
    // the tables, the fields or the drawing is a step (keys typed one after another are one).
    bool undo();
    bool redo();

    // Footprint: adds pads in a pattern. Symbol: replaces it by a box with these pins.
    void addPads(const ctrlboard::core::PadPattern& pattern);
    void makeBox(const std::vector<ctrlboard::core::BoxPin>& pins);
    void addRow();              // one more pad or pin
    void removeSelectedRow();
    // What is selected in the picture: pins or pads and drawings together. Turned a quarter to the left, mirrored,
    // copied, taken away, moved by steps of the grid.
    enum class Turn { Left, MirrorHorizontal, MirrorVertical };
    bool turnSelected(Turn turn);
    bool duplicateSelected();
    void deleteSelected();
    bool moveSelectedBy(ctrlboard::core::Point by);
    // The tools beside the picture: a pin or pad with each click, or a drawing with the mouse.
    void startTool(int draw);
    // Before another part takes the place of the one being edited: false when the user wants to stay with it.
    bool letGo();
    void addGraphic(ctrlboard::core::SymbolGraphic::Kind kind);
    // Footprint: a drawing on one of its layers. A rectangle is four lines.
    enum class Drawing { Line, Rectangle, Circle, Text };
    void addDrawing(Drawing drawing);
    // Footprint: a courtyard around the pads and what is drawn on the fabrication layer, with room to spare.
    void makeCourtyard();
    QTableWidget* graphicsTable() const { return m_graphics; }
    PartCanvas* canvas() const { return m_canvas; }
    class PartPreview* preview() const { return m_preview; }
    // The 3D model of the footprint; nothing removes it.
    void setModel(std::shared_ptr<const ctrlboard::core::Mesh3> model);

    // Puts the part into the library as the user's own and writes the
    // user's library file. False with a message when it cannot be saved.
    bool save(QString* error = nullptr);
    // Removes one of the user's own parts from the library.
    bool removeOwn(const QString& name);
    // Puts a part of the current kind into another category (its field "category") and writes it into the
    // user's library; a part that comes with the program becomes the user's own copy, as when it is saved.
    // In the list a part is dragged onto the name of a category for this.
    bool moveToCategory(const QString& name, const QString& category, QString* error = nullptr);
    // What dropping one row of the list on another does: the part goes into the category of the row it lands on.
    bool dropOn(QTreeWidgetItem* dragged, QTreeWidgetItem* over);

    QTableWidget* table() const { return m_rows; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool tableKey(QTableWidget* table, QKeyEvent* key);

signals:
    void saved(const QString& name);

private:
    void loadPart();     // working copy -> the fields and tables
    void readTables();   // the fields and tables -> working copy
    bool m_reshaped = false;   // readTables made a drawing a polygon: the table shows its corners anew
    void labelColumns();
    void fillRows();
    void fillGraphics();
    void refreshPreview();
    void fillFields();
    void markChanged();
    void showPartState();
    void buildTools(class QToolBar* bar);
    void nextGhost();
    void editSelected();
    void selectionMenu(const QPoint& global);
    void showHint();
    void askPattern();
    void askIpc();
    void askBox();

    ctrlboard::mcp::Session& m_session;
    Kind m_kind = Kind::Footprint;
    ctrlboard::core::Footprint m_footprint;
    ctrlboard::core::SymbolDef m_symbol;
    bool m_changed = false;
    bool m_loading = false;
    struct Shown {
        ctrlboard::core::Footprint footprint;
        ctrlboard::core::SymbolDef symbol;
    };
    Shown m_shown;  // the part as it was after the last step
    std::vector<Shown> m_undo, m_redo;
    qint64 m_lastStep = 0;  // when (ms) the last step was kept: typing goes into one step
    bool m_restoring = false;
    void restore(Shown shown);
    std::size_t m_listedFootprints = 0, m_listedSymbols = 0;

    QComboBox* m_kindBox = nullptr;
    QLineEdit* m_filter = nullptr;
    QTreeWidget* m_tree = nullptr;
    QComboBox* m_groupBox = nullptr;
    QLabel* m_partState = nullptr;
    QPushButton* m_chooseFootprint = nullptr;
    Grouping m_grouping = Grouping::Category;
    bool m_modelsOnly = false;
    QLabel* m_count = nullptr;
    PartCanvas* m_canvas = nullptr;
    struct Turned {
        std::set<int> items, shapes;
        ctrlboard::core::Point low, high, middle;
    } m_turned;   // what was turned last, how much room it takes now, and round which place
    std::map<int, class QAction*> m_tools;   // by PartCanvas::Draw
    std::vector<QAction*> m_footprintTools;  // those a symbol has no use for
    QAction* m_patternTool = nullptr;
    QComboBox* m_drawLayerBox = nullptr;     // the layer the tools draw on, of a footprint
    QLabel* m_drawLayerLabel = nullptr;
    QLabel* m_hint = nullptr;                // what the tool in hand does
    class QScrollArea* m_fieldsScroll = nullptr;
    QLabel* m_unitShownLabel = nullptr;
    QComboBox* m_unitShown = nullptr;
    QLineEdit* m_name = nullptr;
    QLabel* m_model = nullptr;
    QWidget* m_modelButtons = nullptr;
    QLabel* m_placementLabel = nullptr;
    QWidget* m_placementBox = nullptr;       // offset, rotation and scale of the model, X Y Z each
    class QDoubleSpinBox* m_placement[9] = {};
    std::shared_ptr<const ctrlboard::core::Mesh3> m_modelSource;   // the model before its placement
    void showPlacement();
    void applyPlacement();
    QLineEdit* m_prefix = nullptr;
    class PartPreview* m_preview = nullptr;  // symbol, footprint and 3D model of the part being edited
    QCheckBox* m_byMouse = nullptr;          // the + buttons of the drawings start drawing with the mouse
    QCheckBox* m_pinNames = nullptr;         // the names and the numbers of the pins are written
    QCheckBox* m_pinNumbers = nullptr;
    QDoubleSpinBox* m_pinNameOffset = nullptr;
    QLabel* m_pinNameOffsetLabel = nullptr;
    QLineEdit* m_symbolFootprint = nullptr;
    QLineEdit* m_value = nullptr;
    QLabel* m_heightLabel = nullptr;
    QLabel* m_prefixLabel = nullptr;
    QLabel* m_footprintLabel = nullptr;
    QLabel* m_valueLabel = nullptr;
    QTableWidget* m_rows = nullptr;
    QTableWidget* m_graphics = nullptr;
    QLabel* m_graphicsLabel = nullptr;
    QWidget* m_graphicsButtons = nullptr;
    QTableWidget* m_fields = nullptr;
    QPushButton* m_pattern = nullptr;
    QPushButton* m_ipc = nullptr;      // a whole footprint by IPC-7351 from the drawing of the package
    QPushButton* m_addText = nullptr;
    QPushButton* m_addShape = nullptr;  // "+ Arc" of a symbol, "+ Polygon" of a footprint
    QPushButton* m_addFootprintArc = nullptr;
    QPushButton* m_addSymbolPolygon = nullptr;
    QPushButton* m_addCourtyard = nullptr;
    QLabel* m_state = nullptr;
};

// The drawing of the part being edited: pads of a footprint or pins and
// lines of a symbol. A pad or pin is picked with a click and moved by dragging.
class PartCanvas : public QWidget {
    Q_OBJECT

public:
    PartCanvas(ctrlboard::core::Footprint& footprint, ctrlboard::core::SymbolDef& symbol, QWidget* parent = nullptr);

    void setSymbolMode(bool symbol);
    // Of a symbol of several units: the one that is drawn and can be picked; 0 = all of them, over each other.
    void setShownUnit(int unit) { m_shownUnit = unit; update(); }
    int shownUnit() const { return m_shownUnit; }
    void fit();
    int selected() const { return m_selected; }
    // The drawing of a footprint that is marked, by its row in the table; -1 for none.
    void setSelectedGraphic(int index);
    void setSelected(int index);
    QPointF toScreen(ctrlboard::core::Point point) const;
    ctrlboard::core::Point toPart(QPointF screen) const;

    // Drawing with the mouse: the next two clicks are the ends of a line, two opposite corners of a
    // rectangle, or the middle of a circle and a point on it. It goes on until Esc or a right click.
    // An arc of a symbol takes three clicks: its start, its end, a point it goes through. A polygon of a
    // footprint takes a click for each corner; a click on the first corner, a double click or Enter closes it,
    // Backspace takes the last corner away.
    // Pin puts down a pin or a pad with each click (R turns it before that), Text asks what to write.
    enum class Draw { None, Line, Rectangle, Circle, Arc, Polygon, Pin, Text };
    void setDraw(Draw draw, ctrlboard::core::DrawLayer layer = ctrlboard::core::DrawLayer::Silkscreen, bool back = false, ctrlboard::core::Coord width = 120'000);
    Draw draw() const { return m_draw; }
    // What the next click of the tool Pin puts down.
    void setGhost(const ctrlboard::core::SymbolPin& pin, const ctrlboard::core::Pad& pad);
    const ctrlboard::core::SymbolPin& ghostPin() const { return m_ghostPin; }
    const ctrlboard::core::Pad& ghostPad() const { return m_ghostPad; }
    // Everything that is selected: rows of the pins or pads, and rows of the drawings.
    const std::set<int>& items() const { return m_items; }
    const std::set<int>& shapes() const { return m_shapes; }
    void setSelection(std::set<int> items, std::set<int> shapes);
    void selectAll();
    ctrlboard::core::Coord grid() const { return m_symbolMode ? ctrlboard::core::kSchematicGrid / 2 : 50'000; }

signals:
    void picked(int index);
    void moved();
    void pickedGraphic(int index);  // a drawing of the part was clicked
    void movedGraphic();            // a drawing was dragged to another place
    void drawn();      // a drawing was added to the part
    void drawEnded();  // drawing with the mouse was left
    void placed(ctrlboard::core::Point at);      // the tool Pin was clicked there
    void textWanted(ctrlboard::core::Point at);  // the tool Text was clicked there
    void movedSeveral();                         // several things were dragged together
    void selectionChanged();
    void activated();                            // a double-click on something
    void menuWanted(const QPoint& global);       // the right button was clicked, not dragged
    void toolWanted(int draw);                   // by its key
    void turnWanted(int turn);
    void duplicateWanted();
    void deleteWanted();
    void nudgeWanted(ctrlboard::core::Point by);
    void editWanted();
    void pointed(ctrlboard::core::Point at);     // the mouse is over this place of the part

protected:
    bool event(QEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void paintTool(QPainter& painter) const;
    void paintPin(QPainter& painter, const ctrlboard::core::SymbolPin& pin, bool selected) const;
    std::set<int> m_items, m_shapes;
    bool m_band = false;                            // a frame is drawn to select what is in it
    QPoint m_bandTo;
    bool m_bandAdds = false;
    bool m_group = false;                           // several things are dragged together
    ctrlboard::core::Footprint m_groupFootprint;
    ctrlboard::core::SymbolDef m_groupSymbol;
    QPoint m_menuFrom{-1, -1};                      // where the right button went down, while it may be a click
    bool m_pointerIn = false;
    ctrlboard::core::SymbolPin m_ghostPin;
    ctrlboard::core::Pad m_ghostPad;
    bool m_arcHasEnd = false;                       // an arc: start and end are set, the bow follows the cursor
    ctrlboard::core::Point m_arcEnd;
    std::vector<ctrlboard::core::Point> m_corners;  // a polygon: the corners clicked so far
    void closePolygon();
    int hit(ctrlboard::core::Point point) const;
    int hitGraphic(ctrlboard::core::Point point) const;
    int m_dragGraphic = -1;  // the drawing that is being dragged
    int m_dragCorner = -1;   // the corner of a polygon pad that is pulled, or -1: the pad itself is moved
    int m_dragEnds = 15;     // which of its coordinates follow the cursor: 1 a.x, 2 a.y, 4 b.x, 8 b.y
    ctrlboard::core::FootprintGraphic m_graphicWas;
    ctrlboard::core::SymbolGraphic m_symbolGraphicWas;
    Draw m_draw = Draw::None;
    ctrlboard::core::DrawLayer m_drawLayer = ctrlboard::core::DrawLayer::Silkscreen;
    bool m_drawBack = false;
    ctrlboard::core::Coord m_drawWidth = 120'000;
    bool m_drawStarted = false;
    ctrlboard::core::Point m_drawFrom, m_drawTo;
    ctrlboard::core::Point snappedPoint(QPointF screen) const;

    ctrlboard::core::Footprint& m_footprint;
    ctrlboard::core::SymbolDef& m_symbol;
    bool m_symbolMode = false;
    double m_scale = 30;
    double m_centreX = 0, m_centreY = 0;
    bool m_autoFit = true;
    int m_shownUnit = 0;
    bool shown(int unit) const { return m_shownUnit == 0 || unit == 0 || unit == m_shownUnit; }
    int m_selected = -1;
    int m_selectedGraphic = -1;
    bool m_panning = false, m_dragging = false, m_dragMoved = false;
    QPoint m_from;
    ctrlboard::core::Point m_origin;
};
