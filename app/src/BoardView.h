#pragma once

#include <memory>
#include <QImage>
#include "ctrlboard/io/PowerMap.h"

#include <array>
#include <map>
#include <set>
#include <vector>

#include <QColor>
#include <QStringList>
#include <QPointF>
#include <QWidget>

#include <QImage>
#include "DrawingList.h"
#include <memory>
#include <optional>
#include <functional>
#include <memory>
#include <QPainterPath>
#include <QTimer>

#include "Settings.h"
#include "ctrlboard/route/Tune.h"
#include "ctrlboard/route/Bundle.h"
#include "ctrlboard/route/Hand.h"
#include "ctrlboard/core/Arrange.h"
#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/io/View3d.h"
#include "View3dGl.h"
#include "ctrlboard/mcp/Session.h"

// The picture of the board: pan, zoom, select, move parts, draw tracks.
// Every edit goes through the session, so it can be undone and an AI agent
// working over MCP sees it at once.
class BoardView : public QWidget {
    Q_OBJECT

public:
    double scale() const { return m_scale; }  // pixels per millimetre
    enum class Tool { Select, Route, Dimension, Keepout, Draw, Pair, Tune, Bundle };
    // The corners a meander gets - rounded unless the user chose others -, the same for the tool and the windows, and kept.
    static ctrlboard::route::Corners meanderCorners();
    static void setMeanderCorners(ctrlboard::route::Corners corners);

    // The Tune tool folds a track into a meander with the mouse: a click on a track starts, the mouse sets
    // where the bumps stand and how high they go (its distance from the track, on its side), a second click
    // keeps them, Esc drops them. The net is made as long as its length group asks, or as the target
    // length set for it (asked for at the first click on a net with no group; Shift+click asks again).
    bool isTuning() const { return m_tuning; }
    void setTuneTarget(int net, ctrlboard::core::Coord length) { m_tuneTargets[net] = length; }
    ctrlboard::core::Coord tuneTarget(int net) const;   // of the net's length group, else the one set; 0 = none
    // The Pair tool lays both tracks of a differential pair in one stroke: a click on a pad or a
    // track end of one of its nets starts between the two, every further click is a corner of the
    // line between the tracks, a click on a pad of the pair or Esc ends.
    bool layingPair() const { return m_pairing; }
    // The picture on the screen is drawn for the view as it is, not stretched from one before.
    bool isSharp() const { return m_baseScale == m_scale && m_baseCentreX == m_centreX && m_baseCentreY == m_centreY; }
    bool isRouting() const { return m_routing; }   // a track is being drawn
    // The Bundle tool draws several tracks at once, as Altium's multi-routing and Allegro's group routing: a frame
    // around pads (or ends of tracks) takes one of each net, every click is a corner of all, a click on a pad of
    // the part they lead to ends them there.
    bool layingBundle() const { return m_bundling; }
    int bundleSize() const { return static_cast<int>(m_bundleLanes.size()); }
    bool changeBundleSpacing(int direction);   // B, Shift+B; false when no bundle is being laid
    // F while drawing: the track (or all of the bundle) finished by the program, on this layer when there is a way,
    // else by the router. False when nothing is being drawn.
    bool completeRoute();
    // The next wider (1) or narrower (-1) width for the track being drawn. False when none is.
    bool nextWidth(int direction);
    // H while drawing: the track (or the bundle) runs beside a track or the board's edge near the mouse, round its
    // corners and arcs (Allegro's contour hug).
    bool switchHug();
    bool hugging() const { return m_hug; }
    // M while several are drawn: their nets are made equally long where they end.
    bool switchBundleMatch();
    bool isScribbling() const { return m_scribbling; }   // the way is being drawn with the button held
    void routingChanged();   // pushing or walking around was switched: what is shown is worked out again
    ctrlboard::core::Coord routeWidthNow() const;
    // When a net is drawn anew the old way goes, as in Altium and KiCad.
    void setRemoveOldWay(bool on) { m_removeOldWay = on; }
    // The box beside the mouse while drawing: net, width, length, how far to the pad.
    void setCalmRouting(bool on) { m_calmRouting = on; update(); }   // texts and outlines fade while tracks are drawn
    void setRouteFactsShown(bool on) { m_routeFactsShown = on; update(); }
    QStringList routeFacts() const;
    bool isDragging() const { return m_dragging; } // the mouse is moving something
    // In the middle of something that counts tracks and parts by their numbers, or whose Esc takes the last edit
    // back: nobody else may change the board now.
    bool busy() const { return m_dragging || m_floating || m_routing || m_tuneFolded || m_pairing || m_bundling || m_dimensionStarted; }
    bool moveSelectedBy(ctrlboard::core::Point step);  // KiCad's Move Exactly and the arrow keys
    void selectAll();  // every footprint on a side that is shown
    // Several tracks and vias selected at once (Shift+click, or KiCad's Select Connection, U): they are
    // deleted and locked together. The first one is selection() as well.
    std::vector<int> selectedTracks() { trueUpCopperSet(); return m_trackSet; }
    std::vector<int> selectedVias() { trueUpCopperSet(); return m_viaSet; }
    bool selectConnection();  // the copper joined to the selected track or via, on its net
    bool zoomToSelection();  // KiCad's Zoom to Selection
    bool startMove();  // KiCad's M: the selected footprints hang on the cursor
    bool getAndMove(int index);
    // As KiCad's Move Corner To: the corner of the selected outline, area or drawing nearest the cursor goes to
    // this place (from the grid origin). False when nothing selected has corners.
    bool moveCornerTo(ctrlboard::core::Point fromOrigin);
    bool nearestCorner(ctrlboard::core::Point& at);  // where that corner is now
    void setGridOriginAtCursor(bool reset);  // KiCad's Grid Origin: here, or back to the corner of the board
    // As KiCad after Update PCB: these footprints come to the cursor as one bunch, keeping their places among
    // themselves, and hang on it until a click; Esc leaves them where they were.
    bool pickUpAtCursor(const std::vector<int>& indices);  // KiCad's Get and Move Footprint: it comes to the cursor
    // What the Draw tool makes on a drawing layer: a line (click by click), a frame or a circle
    // (two clicks), or a dimension (two points, then where its line goes).
    // An arc is three clicks - its start, its end, a point it passes; a polygon is a click for each
    // corner, closed by a click on the first one, by Enter or by a double-click.
    enum class DrawKind { Line, Rect, Circle, Dimension, Arc, Polygon, Text };
    void setDrawing(DrawKind kind, ctrlboard::core::DrawLayer layer, bool back, ctrlboard::core::Coord width = 150'000) {
        m_drawKind = kind;
        m_drawLayer = layer;
        m_drawBack = back;
        m_drawWidth = width;
        m_drawTarget = DrawTarget::Layer;
        m_drawPoints.clear();
    }
    // Where a frame, a circle or a polygon goes: on the drawing layer, or it becomes the outline of the board or an
    // opening cut out of it.
    enum class DrawTarget { Layer, Outline, Cutout };
    void setDrawTarget(DrawTarget target) { m_drawTarget = target; }
    DrawTarget drawTarget() const { return m_drawTarget; }
    DrawKind drawKind() const { return m_drawKind; }
    ctrlboard::core::DrawLayer drawingLayer() const { return m_drawLayer; }
    bool drawingBack() const { return m_drawBack; }
    ctrlboard::core::Coord drawingWidth() const { return m_drawWidth; }
    // The layer and the line width of what is drawn from now on, also in the middle of it.
    void setDrawingLayer(ctrlboard::core::DrawLayer layer, bool back) { m_drawLayer = layer, m_drawBack = back; }
    void setDrawingWidth(ctrlboard::core::Coord width) { m_drawWidth = width; }
    const std::vector<ctrlboard::core::Point>& drawnPoints() const { return m_drawPoints; }
    // The next point of what is drawn, at an exact place.
    void drawTo(ctrlboard::core::Point point) { drawClick(point); }
    // The size of what is being drawn, as it is written beside the mouse: "50 × 30 mm", "⌀ 20 mm". Empty: nothing drawn.
    QString drawMeasure() const;
    // Where the next point would go now, with the mouse where it is.
    ctrlboard::core::Point drawingTo() const { return drawPoint(m_cursor, false); }
    // The width and the height of the board, written along its edges.
    // The currents or the heat of the board in colours, laid over it with their scale; null takes them off.
    void setPowerMap(std::shared_ptr<const ctrlboard::io::PowerMap> map);
    const ctrlboard::io::PowerMap* powerMap() const { return m_powerMap.get(); }
    // What the map says under a place, "12.4 mV"; empty where it says nothing.
    QString powerText(ctrlboard::core::Point place) const;
    bool showBoardSize() const { return m_showBoardSize; }
    void setShowBoardSize(bool on) { m_showBoardSize = on, update(); }
    // The corners of the selected area or outline that can be dragged; none when it has too many (a circle).
    bool hasCorners() { return selectedCorners() != nullptr; }
    // Closes the polygon being drawn, when it has three corners at least.
    void drawFinish();
    // What the corners clicked with the Keepout tool become: a keepout area, a hole cut out of the
    // board, or an area with rules of its own.
    enum class AreaKind { Keepout, Cutout, RuleArea, Pour };
    void setAreaKind(AreaKind kind) { m_areaKind = kind; }
    AreaKind areaKind() const { return m_areaKind; }

    struct Selection {
        enum class Kind { None, Footprint, Track, Via, Part, Dimension, Keepout, Drawing, Cutout, RuleArea, Zone, Outline };
        Kind kind = Kind::None;
        int index = -1;
    };

    explicit BoardView(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);

    void fit();

    // The same board as a solid thing: bodies, enclosure, dimensions.
    // Straight from above it is the 2D picture; the view keeps its place
    // and zoom when it is switched.
    bool is3d() const { return m_3d; }
    void set3d(bool on);
    // Any angle: past 90 degrees of pitch the board goes on turning over.
    void setViewAngle(double yaw, double pitch);
    // The cut through the 3D picture and how much of each kind of thing is seen through.
    const ctrlboard::io::Section& section() const { return m_section; }
    void setSection(const ctrlboard::io::Section& section);
    const ctrlboard::io::Opacity& opacity() const { return m_opacity; }
    void setOpacity(const ctrlboard::io::Opacity& opacity);
    // What there is to cut: the room the 3D picture takes, mm.
    ctrlboard::core::Bounds3 sceneBounds();
    // Gives a dimension a value: the thing at its end moves. False with a
    // message in `error` when nothing can move.
    bool setDimensionValue(int index, double mm, QString* error = nullptr);
    // What is at a point of the widget in the 3D view.
    Selection pick3d(QPoint point);
    ctrlboard::io::Camera camera() const;
    void zoomTo(ctrlboard::core::Point point);
    // Brings the point into the window when it is outside, at the same zoom; nothing in 3D.
    void reveal(ctrlboard::core::Point point);
    // Where a dimension catches on: the corner of the outline, the middle or a corner of a pad, a via
    // within a few pixels of the point; else the point on the grid.
    ctrlboard::core::Point drawPoint(ctrlboard::core::Point cursor, bool freeAngle) const;
    ctrlboard::core::Point caught(ctrlboard::core::Point point, bool* landed = nullptr) const;
    // The areas closed to parts that a selected footprint stands in; they light up while it is dragged.
    std::vector<int> keepoutsUnderSelection() const;

    // How the mouse turns, slides and zooms the picture.
    void setNavigation(const Settings& settings);

    // Drawing a track: where the straight piece to the cursor would break a rule, the program
    // looks for a way around what is in its way.
    bool walkAround() const { return m_walk; }
    void setWalkAround(bool on) { m_walk = on; }
    // A track drawn by hand pushes tracks of other nets aside (before it looks for a way around them).
    bool shoveTracks() const { return m_shove; }
    void setShoveTracks(bool on) { m_shove = on; }
    // While a track is drawn: the straight piece first or the slanted one, as KiCad's "/". Until the next corner.
    bool switchPosture();
    // The way a click would lay now, the last corner first (empty when no track is drawn).
    std::vector<ctrlboard::core::Point> routeShown() const { return m_routing ? routePath(m_cursor) : std::vector<ctrlboard::core::Point>{}; }
    // Corners of a track being laid become arcs of `radius` (0: three times the width of the track), as KiCad's
    // arc corner mode; Ctrl+/ switches it while routing.
    bool arcCorners() const { return m_arcCorners; }
    void setArcCorners(bool on) { m_arcCorners = on; }
    void setArcRadius(ctrlboard::core::Coord radius) { m_arcRadius = radius; }

    // The grid parts and track corners land on, in nanometres, and whether it is drawn.
    ctrlboard::core::Coord grid() const { return m_grid; }
    void setGrid(ctrlboard::core::Coord grid);
    bool gridVisible() const { return m_gridVisible; }
    void setGridVisible(bool visible);
    // The grids offered, as KiCad has them, in nanometres.
    static const std::vector<ctrlboard::core::Coord>& grids();

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);

    bool layerVisible(int layer) const;
    void setLayerVisible(int layer, bool visible);
    // The drawing layers of the footprints: silkscreen, fabrication outline, courtyard, each on
    // the front and on the back. The rest (drawings, comments...) is switched as one, with `other`.
    struct DrawRow {
        ctrlboard::core::DrawLayer layer;
        bool back;
        bool other;  // every layer that has no row of its own
    };
    static const std::vector<DrawRow>& drawRows();
    static QString drawRowName(const DrawRow& row);
    static QColor drawRowColour(const DrawRow& row);
    bool drawRowVisible(int row) const;
    void setDrawRowVisible(int row, bool visible);
    int activeLayer() const { return m_activeLayer; }
    void setActiveLayer(int layer);
    // A via where the track or pair being drawn has come to (V; with toNextLayer to the next layer only).
    // Nothing when nothing is being drawn.
    void viaWhileDrawing(bool toNextLayer);
    // Another copper layer to work on. While a track is drawn a via takes it there: a blind or buried one
    // when the rules list one between the two layers, else a through via. Not while a pair is drawn.
    void changeLayer(int layer);
    // While drawing (a polygon, an area, a pair): the last corner or piece is taken back. False when nothing was being drawn.
    bool stepBack();
    // The polygon or area drawn is closed, the track or pair being laid is finished. False when nothing was being drawn.
    bool finishDrawing();

    Selection selection() const { return m_selection; }
    // The connections still missing: worked out once for each state of the copper, for the drawing and for the list of nets.
    const std::vector<ctrlboard::core::Airwire>& airwires() const;
    void select(Selection selection);
    // All the footprints selected: the one of selection() and those added with Shift or with a frame.
    std::vector<int> selectedFootprints() const { return m_group; }
    void selectFootprints(std::vector<int> indices);
    // As KiCad's Enter Group: the group of the selected footprint is opened, and a click then picks what lies
    // just inside it (an inner group, or a footprint alone). Leaving goes one level out. False when nothing changes.
    bool enterGroup();
    bool leaveGroup();
    int enteredGroup() const { return m_enteredGroup; }
    // Lining up, spreading, locking and repeating what is selected.
    void alignSelected(ctrlboard::core::Align align);
    void distributeSelected(bool horizontal);
    void toggleLockSelected();
    void arraySelected(int columns, int rows, double dxMm, double dyMm);
    // The net drawn brighter than the rest; 0 = none.
    void setHighlightedNet(int net);
    int highlightedNet() const { return m_highlightedNet; }
    // The pads of this name on a footprint marked, as the pin picked in the schematic; -1: none.
    void setMarkedPad(int footprint, const std::string& name = {});
    std::pair<int, std::string> markedPad() const { return m_markedPad; }
    // Places marked with a ring, for example the findings of a rule check.
    void setMarkers(std::vector<ctrlboard::core::Point> markers);

    void rotateSelected();
    void flipSelected();
    void deleteSelected();
    // Copy, cut, paste and duplicate, as in KiCad: footprints with the tracks and vias of their group, or the
    // one track, via or drawing selected. Pasted footprints get new references and keep their nets; they hang
    // on the cursor until a click puts them down, Esc takes them back.
    bool copySelected();
    void cutSelected();
    void paste();
    void duplicateSelected();
    bool carrying() const { return m_floating; }

    // The board was replaced or changed from outside: drop what no longer exists.
    void boardChanged();

    static QColor layerColour(int layer, int layers);

    // Between board coordinates and pixels of this widget.
    QPointF toScreen(ctrlboard::core::Point point) const;
    // The board seen from below, as KiCad's View -> Flip Board View: left and right change places.
    void setFlipped(bool flipped) { m_flipped = flipped; update(); }
    bool flipped() const { return m_flipped; }
    ctrlboard::core::Point toBoard(QPointF screen) const;

signals:
    // A footprint was clicked: on this pad of it, or beside its pads (-1).
    void padPicked(int footprint, int pad);
    void groupEntered(int group);  // 0 = none open
    void arcCornersChanged(bool on);
    void selectionChanged();
    void cursorMoved(double xMm, double yMm);
    void toolChanged();
    void activeLayerChanged();
    void hint(const QString& text);
    void view3dChanged();
    void sectionChanged();
    void opacityChanged();
    // A dimension was double-clicked: ask for its value.
    void dimensionActivated(int index);
    // A footprint, a track or a via was double-clicked: show what it is.
    void itemActivated();
    // The right button was clicked, not dragged; what lies there is selected. The menu goes to this place of the screen.
    void menuWanted(const QPoint& global);
    // A copper pour was just drawn with the mouse (its index): its window is to open.
    void pourDrawn(int index);
    void textWanted(ctrlboard::core::Point at);   // the place of a new text was clicked
    // A digit was typed while something is drawn: its exact size is to be asked for, starting with that digit.
    void exactSizeWanted(const QString& typed);

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void beginFootprintDrag(QPoint from);

public:
    // The cursor chosen in View -> Cursor has changed.
    void cursorStyleChanged();

protected:
    void leaveEvent(QEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // The copper of each layer as filled outlines, made once and kept while the copper stays the same: a
    // board of thousands of pieces of pour is drawn by filling a few outlines instead of stroking each piece.
    // Also the missing connections, which take finding which copper touches which.
    struct CopperPicture {
        std::size_t key = 0;   // what the copper was (see copperKey); 0 = nothing kept
        int highlighted = -1;
        // By layer: [pour, pads and tracks] x [other nets, the net picked], each piece's outline and whether
        // it is convex (drawn the quick way).
        struct Piece {
            QPolygonF outline;
            QRectF box;
            bool convex = true;
            QPainterPath path;  // poured copper with its holes, or a row of tracks with arcs: drawn in place of the outline
        };
        std::map<int, std::array<std::vector<Piece>, 4>> layers;
        std::vector<ctrlboard::core::Airwire> airwires;
    };
    mutable CopperPicture m_copperPicture;
    // The picture of what changes seldom, drawn by paintEvent and kept while baseDrawingKey stays the same.
    QImage m_base;
    // What lies on the board, written down once while it stays the same (see drawBoardOver); the kept picture is
    // drawn from it, by another thread when only the view moved.
    // The texts that belong to the board - the numbers and nets of pads, the texts and references of the parts - as
    // they are written into the kept picture, each at the size the zoom gives it.
    struct Label {
        enum class Kind { Pad, Text, Reference } kind = Kind::Text;
        QPointF at;            // millimetres: the middle; of a reference the middle of the upper edge of its part
        QString words, net;    // of a pad: its number and its net
        double width = 0, height = 0;   // of the pad, of the text its height (millimetres)
        QColor colour;
        // Of a text: the strokes it is made with - on the board as here - in millimetres, and the width of their pen.
        QVector<QLineF> strokes;
        double pen = 0;
        QRectF room;
    };
    std::vector<Label> boardLabels(const ctrlboard::core::Board& board, const std::vector<ctrlboard::core::PlacedGraphic>& drawings, const std::vector<char>* only = nullptr) const;
    // `place`: millimetres of the board to pixels of the widget; `seen`: the pixels wanted.
    static void drawLabels(QPainter& painter, const std::vector<Label>& labels, double scale, const std::function<QPointF(QPointF)>& place, const QRectF& seen);
    struct BoardDrawing {
        DrawingList under, over;
        std::vector<Label> labels;
    };
    std::shared_ptr<const BoardDrawing> m_boardDrawing;
    std::size_t m_boardDrawingKey = 0;
    struct BaseJob {
        QSize size;
        qreal ratio = 1;
        QColor canvas, dots;
        double scale = 1, centreX = 0, centreY = 0, side = 1, grid = 0;
        QPointF origin;
        std::shared_ptr<const BoardDrawing> drawing;
    };
    BaseJob baseJob() const;
    // `seen` for the two: the part of the board wanted, millimetres.
    static QImage drawBase(const BaseJob& job, const std::function<void(QPainter&, const QRectF& seen)>& under, const std::function<void(QPainter&, const QRectF& seen)>& over,
                           const std::vector<Label>& labels, bool bands);
    static QImage drawBase(const BaseJob& job);   // from its drawing
    bool m_viewMoved = false;   // only the view changed since the last picture: the board need not be looked at again
    void drawBaseLater();
    void drawOverviewLater();
    static void drawBoardUnder(QPainter& under, const ctrlboard::core::Board& kept);
    void drawBoardOver(QPainter& over, const ctrlboard::core::Board& kept, const std::vector<ctrlboard::core::CopperItem>& keptCopper, const CopperPicture& picture,
                       const std::vector<int>& order, const std::vector<ctrlboard::core::PlacedGraphic>& drawings, const QRectF& seen) const;
    bool m_baseBusy = false, m_overviewBusy = false, m_overviewFlipped = false;
    // The whole board, smaller: shown around the stretched picture while the view moves.
    QImage m_overview;
    std::size_t m_overviewKey = 0;
    double m_overviewScale = 1, m_overviewCentreX = 0, m_overviewCentreY = 0;
    std::size_t m_baseKey = 0;
    double m_baseScale = 0, m_baseCentreX = 0, m_baseCentreY = 0;  // the view the kept picture was drawn in
    std::size_t baseDrawingKey(const ctrlboard::core::Board& board, std::size_t copperKey) const;
    const CopperPicture& copperPicture(const ctrlboard::core::Board& board, std::size_t key,
                                       CopperPicture& cache, bool withAirwires) const;
    // While parts are dragged: the board without them (the picture under the drag is drawn from it), the
    // missing connections that do not touch them, and the pads of each net that stay, for the lines the
    // dragged pads reach out with.
    struct DragStill {
        bool valid = false;
        ctrlboard::core::Board board;
        std::vector<ctrlboard::core::CopperItem> copper;   // without the pours
        std::size_t copperKey = 0;
        CopperPicture picture;
        std::vector<ctrlboard::core::Airwire> airwires;
        std::map<int, std::vector<ctrlboard::core::Point>> padsOfNet;
    };
    DragStill m_still;
    void makeStill();
    void drawMoving(QPainter& painter, const std::vector<ctrlboard::core::CopperItem>& copper,
                    const std::vector<ctrlboard::core::PlacedGraphic>& drawings, const std::vector<int>& order) const;
    void drawPlacedGraphic(QPainter& painter, const ctrlboard::core::PlacedGraphic& placed) const;
    const CopperPicture& copperPicture(std::size_t key) const;

    // Something a track can start or end on.
    struct Anchor {
        bool found = false;
        ctrlboard::core::Point point;
        int net = 0;
        int layer = -1;  // -1 = any layer
    };

    double pixelsToNm(double pixels) const;

    bool m_calmRouting = true;
    bool calm() const;
    bool facesBack() const;
    double presence(ctrlboard::core::DrawLayer layer, bool back) const;
    QPoint m_menuFrom{-1, -1};  // where the right button went down, while it may still be a click
    Selection hit(ctrlboard::core::Point point) const;
    std::vector<Selection> hitsAt(ctrlboard::core::Point point) const;
public:
    // As KiCad's Selection Filter: kinds of things that a click or a frame does not take.
    void setPickable(Selection::Kind kind, bool pickable);
    bool pickable(Selection::Kind kind) const { return !m_unpickable.count(kind); }
private:
    std::set<Selection::Kind> m_unpickable;
    QString describe(Selection item) const;                                      // "Track GND on F.Cu"
    Selection clarify(const std::vector<Selection>& choices, QPoint where);       // the menu of Alt+click
    Selection m_hoverPick;                                                         // the row of that menu pointed at
    Anchor anchorAt(ctrlboard::core::Point point) const;
    // A pad under the point that belongs to no net gets one: a new net named after the pad, or `net`
    // when that is given. So a track can be drawn between parts placed without a schematic, as in KiCad.
    // Returns the net, or 0 when there is no such pad.
    int giveNetToPadAt(ctrlboard::core::Point point, int net = 0);
    ctrlboard::core::Point snapped(ctrlboard::core::Point point) const;
    // The corners of the track from the last corner to this cursor position, the last corner first.
    std::vector<ctrlboard::core::Point> routePath(ctrlboard::core::Point cursor, bool* blocked = nullptr) const;
    // Where the track being drawn ends for this cursor position: on a pad, a via or a track of its net under the
    // cursor; else on the grid, caught by the lines through the last corner and through the pads of the net near by.
    struct RouteTarget {
        ctrlboard::core::Point point;
        bool landing = false;                                  // on copper of the net: the track is done there
        int footprint = -1, pad = -1;                          // the pad it lands on
        std::vector<ctrlboard::core::Point> aligned;           // what it is in line with, for the guides
    };
    RouteTarget routeTarget(ctrlboard::core::Point cursor) const;
    // How far the track being dragged goes across itself for this cursor position.
    ctrlboard::core::Point trackDragBy(const ctrlboard::core::Board& start, ctrlboard::core::Point cursor) const;
    void routePosture(ctrlboard::core::Point cursor, ctrlboard::core::Point corner);          // which piece comes first follows the hand
    bool routeToCursor();                                      // lays what is shown up to the cursor, for a via there
    void drawRouteGuides(QPainter& painter, const std::vector<ctrlboard::core::Point>& path, bool blocked) const;

    void finishEdit();
    void routeClick(ctrlboard::core::Point cursor);
    void routeVia(bool toNextLayer = false);
    void routeFinish();
    void pairClick(ctrlboard::core::Point cursor);
    void tuneClick(ctrlboard::core::Point cursor, bool askTarget, bool alone);
    void tuneMove(ctrlboard::core::Point cursor);
    void tuneFinish(bool keep);
    void pairFinish();
    void pairBack();
    // Two vias side by side at the end of the pair; it goes on on `toLayer` (-1: from the front to the back
    // and back again). To a layer the rules have a blind or buried span for, or with `blind`, the vias
    // join only the two layers.
    void pairVia(int toLayer = -1, bool blind = false);
    // The line between the two tracks with the place under the cursor as its next corner.
    std::vector<ctrlboard::core::Point> pairAxisTo(ctrlboard::core::Point cursor, const ctrlboard::core::Point* endPads = nullptr) const;
    bool pairEnds(ctrlboard::core::Point cursor, ctrlboard::core::Point pads[2]) const;   // the two pads the pair would end on here
    // Lays the pair along the line anew; false (and nothing changed) when it cannot turn like that.
    // `pushedAll`: false when shoving was on and could not clear the way for both tracks (they are laid anyway).
    bool pairLay(const std::vector<ctrlboard::core::Point>& axis, const ctrlboard::core::Point* endPads, bool* pushedAll = nullptr);
    bool pairPads(const Anchor& anchor, ctrlboard::core::Point pads[2]) const;

    void paint3d();
    void renderFrame(int samples);
    void buildScene3d();
    const ctrlboard::io::Scene& shownScene() const { return m_section.on ? m_cutScene : m_scene; }
    // Slides the 3D picture by pixels: across the screen, however the board is turned.
    void slide3d(QPointF by);
    void press3d(QMouseEvent* event);
    void dimensionClick(QPoint point, bool height);
    void move3d(QMouseEvent* event);

    ctrlboard::mcp::Session& m_session;

    bool m_3d = false;
    ctrlboard::core::Coord m_grid = 50'000;
    bool m_gridVisible = true;
    // The tracks and vias of the group being dragged, as they were when the drag began.
    std::vector<std::pair<int, ctrlboard::core::Track>> m_groupTracks;
    std::vector<std::pair<int, ctrlboard::core::Via>> m_groupVias;
    // The areas of the group being dragged: which list (0 poured copper, 1 keepouts, 2 rule areas), the index, the outline before.
    struct GroupArea {
        int kind = 0;
        int index = 0;
        std::vector<ctrlboard::core::Point> outline;
    };
    std::vector<GroupArea> m_groupAreas;
    // A laid track being dragged across itself: its place, and the tracks and vias as they were.
    int m_dragTrackIndex = -1;
    // Pressed on a corner of the track (where it meets exactly one other of its net): that corner is dragged.
    bool m_dragTrackCorner = false;
    bool m_dragCornerAtB = false;
    std::vector<ctrlboard::core::Track> m_dragTracks;
    std::vector<ctrlboard::core::Via> m_dragVias;
    bool m_cursorInside = false;  // the mouse is over the view: the drawn cross is shown
    bool m_walk = true;
    bool m_shove = true;
    bool m_arcCorners = false;
    ctrlboard::core::Coord m_arcRadius = 0;
    // What the tracks would be after the push of the track being drawn, as routePath has just worked out.
    mutable bool m_shoveValid = false;
    mutable std::vector<ctrlboard::core::Track> m_shoved;
    mutable std::vector<ctrlboard::core::Via> m_shovedVias;
    std::vector<ctrlboard::core::Point> m_routePreview;  // what a click would lay now
    bool m_routeBlocked = false;                         // no way within the rules: shown in red
    // Set by routePath: the piece leaves or reaches a pad narrowed, between neighbours too close for its width.
    mutable std::vector<ctrlboard::core::Coord> m_routeWidths;   // of each piece routePath gave; 0: the net's own
    ctrlboard::route::Posture m_posture = ctrlboard::route::Posture::Any;
    bool m_postureFixed = false;   // switched with /
    bool m_routeMoved = false;     // the mouse moved since the last click: a via goes where it is
    ctrlboard::core::Vec2 m_routeBefore{0, 0};   // the direction of the piece laid last
    ctrlboard::core::Coord m_routeWidth = 0;     // chosen for this track; 0: the net's own
    ctrlboard::core::Point m_routeStart;         // where this track began
    int m_routeStartLayer = 0;
    bool m_removeOldWay = true;
    bool m_hug = false;
    bool m_bundleMatch = false;
    mutable bool m_routeHugged = false;                          // routePath followed something
    mutable std::vector<ctrlboard::core::Coord> m_routeBows;     // of each piece routePath gave; empty: all straight
    std::vector<ctrlboard::core::Point> routeLine(const std::vector<ctrlboard::core::Point>& path) const;   // with its arcs in short pieces
    // The way drawn freely with the button held (Allegro's scribble), laid when it is let go.
    bool m_scribblePressed = false, m_scribbling = false;
    std::vector<ctrlboard::core::Point> m_scribble;
    std::optional<ctrlboard::route::HandWay> m_routeGiven;       // what routePath gives, whatever the cursor
    void scribbleDone();
    ctrlboard::route::HandOptions routeOptions(const RouteTarget& target) const;
    bool bundleEvened(ctrlboard::core::Point cursor);            // the last stroke of the bundle laid with equal lengths
    bool m_routeFactsShown = true;
    // Several tracks at once.
    struct BundleStep {
        std::vector<ctrlboard::core::Track> tracks;
        std::vector<ctrlboard::core::Via> vias;
        std::vector<ctrlboard::route::BundleLane> lanes;
        ctrlboard::core::Vec2 leave;
        int layer = 0;
    };
    bool m_bundling = false, m_bundleBand = false, m_bundleChanged = false;
    mutable bool m_bundleLands = false;                       // bundleTo found the pads they end on
    std::vector<ctrlboard::route::BundleLane> m_bundleLanes;  // from where each goes on
    std::vector<BundleStep> m_bundleSteps;
    ctrlboard::core::Vec2 m_bundleLeave{0, 0};
    ctrlboard::core::Coord m_bundleSpacing = 0;
    ctrlboard::route::BundleWay m_bundleWay;                  // what a click would lay
    void bundlePress(ctrlboard::core::Point at, bool more);
    void bundleBand();
    void bundleBegin();
    void bundleMove();
    void bundleClick();
    void bundleVia(int toLayer = -1);
    void bundleComplete();
    void bundleBack();
    void bundleFinish();
    void bundleRefuse(const ctrlboard::route::BundleWay& way);
    bool bundleLay(const ctrlboard::route::BundleWay& way);
    bool bundleEnds(int footprint, ctrlboard::core::Point near, std::vector<ctrlboard::route::BundleLane>& lanes) const;
    ctrlboard::route::BundleWay bundleTo(ctrlboard::core::Point cursor, const std::vector<ctrlboard::route::BundleLane>* given = nullptr) const;
    ctrlboard::core::Point bundleMiddle() const;
    void drawBundle(QPainter& painter) const;
    void drawRouteFacts(QPainter& painter) const;
    // The pair being laid: its nets, the line between its tracks, the pads it started from
    // (positive, negative) and where in the list of tracks this stroke begins.
    // The meander being folded: the track (its index in m_tuneBase), the tracks as they were and the length aimed at.
    bool m_newPour = false;   // keepoutFinish made a pour: pourDrawn follows
    bool m_tuning = false;
    bool m_tuneFolded = false;   // the tracks now hold a meander that a click would keep
    int m_tuneTrack = -1;
    ctrlboard::core::Coord m_tuneLength = 0;
    ctrlboard::route::Corners m_tuneCorners = ctrlboard::route::Corners::Round;   // of its bumps; / changes them
    std::vector<ctrlboard::core::Track> m_tuneBase;
    std::vector<ctrlboard::core::Via> m_tuneVias;   // the vias as they were: pushing moves them
    int m_tunePair = 0;          // the other net of the pair folded together with this one; 0 = the net alone
    double tunedLength() const;  // of the net, or of the pair, as the board is now
    std::map<int, ctrlboard::core::Coord> m_tuneTargets;   // set by the user, by net
    bool m_pairing = false;
    bool m_pairChanged = false;
    bool m_pairFromPads = false;
    bool m_pairPositiveLeft = true;   // as the last piece was laid
    int m_pairNets[2] = {0, 0};
    ctrlboard::core::Point m_pairPads[2];
    std::vector<ctrlboard::core::Point> m_pairAxis;
    // The tracks and vias before the stroke of the pair since its start or its last vias: each click lays the
    // stroke anew on them, pushing what is in its way aside when pushing is on.
    std::vector<ctrlboard::core::Track> m_pairBaseTracks;
    std::vector<ctrlboard::core::Via> m_pairBaseVias;
    double m_yaw = -30, m_pitch = 50;
    double m_centreZ = 0;          // the height the 3D view turns around, mm
    bool m_upsideDown = false;     // when the turning began: left and right of the hand change places
    ctrlboard::io::Section m_section;
    ctrlboard::io::Opacity m_opacity;
    ctrlboard::io::Frame m_frame;
    QImage m_image;
    QSize m_frameSize;                    // the size of the view m_image was drawn for
    bool m_pickStale = true;              // m_frame does not hold the picture shown (it came from the card)
    unsigned m_sceneGeneration = 0;       // counts the scenes built, for the card to know when to take a new one
    std::unique_ptr<GlRenderer> m_gl = GlRenderer::wanted() ? std::make_unique<GlRenderer>() : nullptr;
    void ensurePickFrame();
    bool m_frameStale = true;
    int m_frameSamples = 0;
    bool m_orbiting = false;
    enum class Nav { None, Rotate, Pan, Zoom };
    Nav navigationFor(Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers) const;
    double wheelFactor(int angle) const;
    Settings m_nav;
    // The Dimension tool: the thing clicked first and where.
    bool m_dimensionStarted = false;
    ctrlboard::core::DimAnchor m_dimensionFrom;
    ctrlboard::core::Vec3 m_dimensionFromPoint;
    bool m_fast = false;                  // the view is moving: draw quickly, smooth later
    ctrlboard::io::Scene m_scene;
    ctrlboard::io::Scene m_cutScene;                   // m_scene cut by m_section
    std::unique_ptr<ctrlboard::io::Cutter> m_cutter;   // for m_scene as it is
    bool m_cutStale = true;
    bool m_sceneStale = true;
    std::vector<QRect> m_dimensionLabels; // where the values of the dimensions are written
    QTimer m_zoomTimer;                   // the glide of a notch of the wheel
    double m_zoomTarget = 0;              // the scale the glide goes to; 0 = none
    QPointF m_zoomAnchor;
    void zoomStep();
    void zoomAbout(QPointF anchor, double scale);
    static bool smoothZoom();
    QTimer m_sharpen;                     // draws the smooth picture once the view rests
    ctrlboard::core::Vec3 m_dragStart3d;  // where on the board plane the drag began
    ctrlboard::core::Coord m_dragOriginZ = 0;
    double m_scale = 10;            // pixels per millimetre
    double m_centreX = 0, m_centreY = 0;  // board point at the middle of the widget, in mm
    bool m_autoFit = true;          // keep the whole board in view until the user pans or zooms

    Tool m_tool = Tool::Select;
    std::vector<bool> m_hidden;
    std::vector<bool> m_hiddenDrawRows;
    bool graphicVisible(const ctrlboard::core::PlacedGraphic& placed) const;
    int m_activeLayer = 0;
    Selection m_selection;
    std::vector<int> m_group;                       // footprints selected together
    int m_enteredGroup = 0;                         // the group opened with enterGroup(); 0 = none
    int pickGroup(int itemGroup) const;             // the group a click picks along with an item
    struct Clipboard {
        std::vector<ctrlboard::core::Footprint> footprints;
        std::vector<ctrlboard::core::Track> tracks;
        std::vector<ctrlboard::core::Via> vias;
        std::vector<ctrlboard::core::FootprintGraphic> drawings;
        ctrlboard::core::Point origin;
        bool empty() const { return footprints.empty() && tracks.empty() && vias.empty() && drawings.empty(); }
    };
    Clipboard m_clipboard;
    bool m_floating = false;   // pasted footprints hang on the cursor until a click
    bool m_floatingMove = false;
    std::vector<int> m_trackSet, m_viaSet;  // tracks and vias selected together
    void trueUpCopperSet();  // ... or footprints already on the board, picked up with M
    bool m_flipped = false, m_baseFlipped = false;
    double side() const { return m_flipped ? -1.0 : 1.0; }
    QPoint m_mouseAt{-1, -1};  // where the mouse was last seen over the view
    void endFloating(bool keep);
    bool m_quietCopy = false, m_pasteOwn = false;
    void takeSystemClipboard();
    std::vector<ctrlboard::core::Point> m_groupOrigin;  // where they stood when the drag began
    bool m_banding = false;                         // a selection frame is being drawn
    bool m_bandAdds = false;                        // the frame adds to what is selected
    QPoint m_bandFrom, m_bandTo;
    QPolygon m_lasso;                               // Alt+drag on empty board: a free shape instead of a frame
    int m_highlightedNet = 0;
    std::pair<int, std::string> m_markedPad{-1, {}};
    std::vector<ctrlboard::core::Point> m_markers;

    QPoint m_panFrom;
    bool m_panning = false;
    bool m_dragging = false;
    bool m_dragMoved = false;
    int m_dragCorner = -1;  // the corner of the selected area that is being dragged
    // The corners of the selected keepout, cut-out or area with rules; nothing when none is selected.
    std::vector<ctrlboard::core::Point>* selectedCorners();
    QPoint m_dragFrom;
    ctrlboard::core::Point m_dragOrigin;
    std::vector<std::pair<int, ctrlboard::core::FootprintGraphic>> m_dragDrawings;  // it and the others of its group, as they were
    ctrlboard::core::FootprintGraphic m_dragDrawing;  // the drawing of the board being dragged, as it was

    std::vector<ctrlboard::core::Point> m_keepoutCorners;  // of the keepout area being drawn
    void keepoutFinish();
    DrawKind m_drawKind = DrawKind::Line;
    ctrlboard::core::DrawLayer m_drawLayer = ctrlboard::core::DrawLayer::Drawings;
    bool m_drawBack = false;
    ctrlboard::core::Coord m_drawWidth = 150'000;
    std::vector<ctrlboard::core::Point> m_drawPoints;  // the points clicked so far with the Draw tool
    void drawClick(ctrlboard::core::Point point);
    DrawTarget m_drawTarget = DrawTarget::Layer;
    bool m_showBoardSize = true;
    std::shared_ptr<const ctrlboard::io::PowerMap> m_powerMap;
    std::vector<QImage> m_powerImages;   // of its grids
    void paintPowerMap(QPainter& painter);
    void paintPowerScale(QPainter& painter);
    void shapeDrawn(const std::vector<ctrlboard::core::Point>& ring);   // with a target that is no layer
public:
    void edgeBecame(int taken);   // core::EdgeTaken: lines on Edge.Cuts are the outline or an opening now
private:
    void dragCornerTo(ctrlboard::core::Point point, bool alone);
    void paintBoardSize(QPainter& painter);
    std::vector<ctrlboard::core::Point> m_dragRing;   // the cutout being dragged, as it was
    AreaKind m_areaKind = AreaKind::Keepout;
    bool m_routing = false;
    // What the board was before each piece of the track being drawn: Backspace (or Ctrl+Z) takes one back.
    struct RouteStep {
        std::vector<ctrlboard::core::Track> tracks;
        std::vector<ctrlboard::core::Via> vias;
        ctrlboard::core::Point last;
        int layer = 0;
        ctrlboard::core::Vec2 before{0, 0};
    };
    std::vector<RouteStep> m_routeSteps;
    bool m_routeChanged = false;
    int m_routeNet = 0;
    ctrlboard::core::Point m_routeLast;
    ctrlboard::core::Point m_cursor;
};
