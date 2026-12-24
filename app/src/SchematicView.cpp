#include "SchematicView.h"

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/core/SchEdit.h"

#include <algorithm>
#include <functional>
#include <cmath>

#include <cstdio>
#include <QMimeData>
#include <QGuiApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QCursor>
#include <QMenu>
#include <QPainter>
#include <QWheelEvent>
#include <QApplication>
#include <QPointer>

#include "Appearance.h"

using namespace ctrlboard::core;

namespace {

constexpr Coord kGrid = kSchematicGrid / 2;
const QColor kAccent(0xff, 0x9d, 0x3c);

// Where a pin meets the body of its symbol, on the sheet.
Point pinBodyEnd(const SchSymbol& symbol, const SymbolPin& pin) {
    const Coord length = pin.length;
    const Point along = pin.angle == 0 ? Point{length, 0} : pin.angle == 90 ? Point{0, length} : pin.angle == 180 ? Point{-length, 0} : Point{0, -length};
    return symbolPoint(symbol, {pin.at.x + along.x, pin.at.y + along.y});
}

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
            for (Point corner : graphicCorners(graphic)) include(symbolPoint(symbol, corner));
        }
    }
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
}

bool onSegment(Point p, Point a, Point b) {
    return ctrlboard::core::crossOf(a, b, p) == 0 && p.x >= std::min(a.x, b.x) &&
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
    m_zoomTimer.setInterval(15);
    connect(&m_zoomTimer, &QTimer::timeout, this, &SchematicView::zoomStep);
    setAttribute(Qt::WA_OpaquePaintEvent);   // the paper fills it all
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

Schematic& SchematicView::sheet() {
    if (Schematic* found = m_session.board.schematic.sheetAt(m_path)) {
        return *found;
    }
    return m_session.board.schematic;
}

const Schematic& SchematicView::sheet() const {
    const Schematic* found = m_session.board.schematic.sheetAt(m_path);
    return found ? *found : m_session.board.schematic;
}

QString SchematicView::sheetName() const { return QString::fromStdString(sheetPathName(m_session.board.schematic, m_path)); }

void SchematicView::showAt(Point point) {
    m_autoFit = false;
    m_centreX = static_cast<double>(point.x) / 1e6;
    m_centreY = static_cast<double>(point.y) / 1e6;
    update();
}

void SchematicView::openSheet(const std::vector<int>& path) {
    if (!m_session.board.schematic.sheetAt(path) || path == m_path) {
        return;
    }
    wireFinish();
    m_path = path;
    m_session.editedSheet = m_path;
    m_selected.clear();
    m_autoFit = true;
    m_svg.clear();
    refresh();
    emit selectionChanged();
    emit sheetChanged();
}

void SchematicView::enterSheet(int box) {
    std::vector<int> path = m_path;
    path.push_back(box);
    openSheet(path);
}

void SchematicView::leaveSheet() {
    if (!m_path.empty()) {
        openSheet(std::vector<int>(m_path.begin(), m_path.end() - 1));
    }
}

QStringList SchematicView::sheetBoxNames() const {
    QStringList names;
    for (const SchSheetBox& box : sheet().boxes) names << QString::fromStdString(box.name);
    return names;
}

bool SchematicView::addSheet(Point at, const std::string& name, const std::string& repeats) {
    Schematic& schematic = sheet();
    if (name.empty() || name.find('/') != std::string::npos) {
        return false;
    }
    for (const SchSheetBox& box : schematic.boxes) {
        if (box.name == name) {
            return false;
        }
    }
    m_session.checkpoint();
    SchSheetBox box;
    box.name = name;
    box.position = at;
    for (const SchSheetBox& other : schematic.boxes) {
        if (!repeats.empty() && other.name == repeats) {
            box.copyOf = other.name;
            box.width = other.width;
            box.height = other.height;
            for (SheetPin pin : other.pins) {
                pin.at = {pin.at.x - other.position.x + at.x, pin.at.y - other.position.y + at.y};
                box.pins.push_back(pin);
            }
        }
    }
    const int index = schematic.addSheet(box);
    m_selected = {{Selection::Kind::Sheet, index}};
    emit selectionChanged();
    finishEdit();
    return true;
}

bool SchematicView::addSheetPin(int index, Point at, const std::string& name) { return addSheetPin(index, at, name, LabelShape::Bidirectional); }

bool SchematicView::addSheetPin(int index, Point at, const std::string& name, LabelShape shape) {
    Schematic& schematic = sheet();
    if (index < 0 || index >= static_cast<int>(schematic.boxes.size()) || name.empty()) {
        return false;
    }
    SchSheetBox& box = schematic.boxes[static_cast<std::size_t>(index)];
    for (const SheetPin& pin : box.pins) {
        if (pin.name == name || pin.at == at) {
            return false;
        }
    }
    m_session.checkpoint();
    box.pins.push_back({name, at, shape});
    finishEdit();
    return true;
}

// The box whose edge this grid point lies on, or -1.
int SchematicView::boxEdgeAt(Point point) const {
    const Schematic& schematic = sheet();
    for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
        const SchSheetBox& box = schematic.boxes[i];
        const Coord left = box.position.x, right = left + box.width, bottom = box.position.y, top = bottom + box.height;
        const bool onUpright = (point.x == left || point.x == right) && point.y > bottom && point.y < top;
        const bool onLevel = (point.y == bottom || point.y == top) && point.x > left && point.x < right;
        if (onUpright || onLevel) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void SchematicView::refresh() {
    // The sheet that was shown may be gone, for example after an undo.
    if (!m_session.board.schematic.sheetAt(m_path)) {
        m_path.clear();
        m_session.editedSheet.clear();
        m_selected.clear();
        m_autoFit = true;
        emit sheetChanged();
    }
    const Schematic& schematic = sheet();
    const std::vector<std::vector<int>> paths = sheetPaths(m_session.board.schematic);
    const int number = static_cast<int>(std::find(paths.begin(), paths.end(), m_path) - paths.begin()) + 1;
    // With a variant shown, the sheet is drawn as that variant builds it: parts left out crossed, its values.
    Schematic ofVariant;
    const Schematic* drawn = &schematic;
    if (m_session.board.findVariant(m_session.board.shownVariant) >= 0) {
        ofVariant = m_session.board.schematicOfVariant(m_session.board.shownVariant);
        if (const Schematic* same = ofVariant.sheetAt(m_path)) drawn = same;
    }
    const auto globals = globalNameSheets(m_session.board.schematic);
    const std::string svg = ctrlboard::io::renderSchematicSvg(*drawn, Appearance::style(), m_session.board.name, number, static_cast<int>(paths.size()), &globals);
    if (svg != m_svg) {
        m_svg = svg;
        m_netWires.clear();   // the numbers of the wires may be others now
        m_netPins.clear();
        m_markedPin = {-1, -1};
        ++m_svgSerial;
        m_sheetPicture.reset();
        m_renderer.load(QByteArray::fromStdString(svg));
        m_frame = ctrlboard::io::schematicFrame(schematic);
    }
    pruneSelection();
    if (m_floating && m_selected.empty()) m_floating = m_dragging = false;  // undone under the cursor
    findLooseEnds();
    if (m_autoFit) {
        fit();
    }
    update();
}

// As KiCad shows them on the screen (not on paper): a wire end that touches nothing gets a small square, a pin
// nothing is joined to a small circle. So a wire that stops short of a pin is seen at once.
void SchematicView::findLooseEnds() {
    const Schematic& schematic = sheet();
    m_looseWireEnds.clear();
    m_loosePins.clear();
    std::vector<Point> pins, silent;   // a pin that is not shown joins as well: that of a power symbol often is not
    for (const SchSymbol& symbol : schematic.symbols) {
        for (const SymbolPin& pin : symbol.symbol.pins) (pin.hidden ? silent : pins).push_back(pinPosition(symbol, pin));
    }
    std::vector<Point> boxPins;
    for (const SchSheetBox& box : schematic.boxes) {
        for (const SheetPin& pin : box.pins) boxPins.push_back(pin.at);
    }
    const auto has = [](const std::vector<Point>& points, Point p) { return std::find(points.begin(), points.end(), p) != points.end(); };
    const auto labelled = [&](Point p) {
        return std::any_of(schematic.labels.begin(), schematic.labels.end(), [&](const SchLabel& label) { return label.at == p; }) ||
               has(schematic.noConnects, p);
    };
    for (std::size_t w = 0; w < schematic.wires.size(); ++w) {
        const SchWire& wire = schematic.wires[w];
        for (Point end : {wire.a, wire.b}) {
            bool touches = has(pins, end) || has(silent, end) || has(boxPins, end) || labelled(end);
            for (std::size_t other = 0; other < schematic.wires.size() && !touches; ++other) {
                touches = other != w && onSegment(end, schematic.wires[other].a, schematic.wires[other].b);
            }
            // A net name somewhere along a wire lets it end there freely.
            for (const SchLabel& label : schematic.labels) {
                touches = touches || (!wire.bus && onSegment(label.at, wire.a, wire.b));
            }
            if (!touches) m_looseWireEnds.push_back(end);
        }
    }
    for (std::size_t i = 0; i < pins.size(); ++i) {
        const Point at = pins[i];
        bool joined = labelled(at) || has(boxPins, at) || has(silent, at);
        for (std::size_t other = 0; other < pins.size() && !joined; ++other) joined = other != i && pins[other] == at;
        for (const SchWire& wire : schematic.wires) joined = joined || (!wire.bus && onSegment(at, wire.a, wire.b));
        if (!joined) m_loosePins.push_back(at);
    }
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

void SchematicView::finishEdit() {
    m_session.editedSheet = m_path;
    m_session.notify();
}

// ---- state --------------------------------------------------------------------

void SchematicView::setTool(Tool tool) {
    if (m_floating) endFloating(true);
    wireFinish();
    m_corners.clear();
    m_tool = tool;
    cursorStyleChanged();
    emit toolChanged();
    emit hint(tool == Tool::Wire        ? tr("Wire: click to start, click for each corner. It ends on a pin or a wire, or with a double-click or Esc. Space turns the corner, Backspace takes a piece back.")
              : tool == Tool::Bus       ? tr("Bus: click to start, click for each corner, double-click or Esc ends.")
              : tool == Tool::Label     ? tr("Net name: click a wire or a pin. The name is written on the wire and known on this sheet.")
              : tool == Tool::GlobalLabel ? tr("Global net name: click a wire or a pin. The same name is the same net on every sheet.")
              : tool == Tool::HierLabel ? tr("Hierarchical net name: click a wire or a pin. It takes the signal to the pin of the same name on the box of this sheet.")
              : tool == Tool::Place     ? tr("Click to place the part, R turns it, Esc ends.")
              : tool == Tool::Text      ? tr("Text: click where the note goes.")
              : tool == Tool::Image     ? tr("Picture: click where its lower left corner goes, then choose the file.")
              : tool == Tool::Table     ? tr("Table: click where its upper left corner goes.")
              : tool == Tool::Line      ? tr("Line: click the start, then each corner; a double-click or Esc ends it. It is no part of the circuit.")
              : tool == Tool::Circle    ? tr("Circle: click the middle, then a point on the circle. It is no part of the circuit.")
              : tool == Tool::Arc       ? tr("Arc: click the start, the end, then a point the arc goes through. It is no part of the circuit.")
              : tool == Tool::Rect      ? tr("Frame: click one corner, then the opposite one. It is no part of the circuit.")
              : tool == Tool::Polygon   ? tr("Polygon: click each corner; a click on the first one, a double-click or Enter closes it, Backspace takes a corner back. It is no part of the circuit.")
              : tool == Tool::Sheet     ? tr("Sheet: click where the lower left corner of its box goes.")
              : tool == Tool::SheetPin  ? tr("Sheet pin: click the edge of a sheet box.")
              : tool == Tool::BusEntry  ? tr("Bus entry: click on the bus; a short slanted wire leaves it. R turns the way it points. Name the wire with a net name.")
              : tool == Tool::NoConnect ? tr("Not connected: click a pin that stays open; click again to take the mark away.")
                                        : QString());
    update();
}

void SchematicView::startPlacing(const SymbolDef& symbol, const std::string& value) {
    m_placingUnit = 1;
    m_placingReference.clear();
    m_placing = symbol;
    m_placingValue = value;
    m_placingRotation = 0;
    setTool(Tool::Place);
}

void SchematicView::setShownNet(const SchNetOnSheet& net) {
    m_netWires = net.wires;
    m_netPins.clear();
    for (const auto& [symbol, pin] : net.symbolPins) {
        if (symbol < static_cast<int>(sheet().symbols.size())) {
            const SchSymbol& part = sheet().symbols[static_cast<std::size_t>(symbol)];
            if (pin < static_cast<int>(part.symbol.pins.size())) m_netPins.push_back(pinPosition(part, part.symbol.pins[static_cast<std::size_t>(pin)]));
        }
    }
    update();
}

void SchematicView::clearShownNet() {
    if (!showsNet()) return;
    m_netWires.clear();
    m_netPins.clear();
    update();
}

void SchematicView::setMarkedPin(int symbol, int pin) {
    if (m_markedPin == std::pair{symbol, pin}) return;
    m_markedPin = {symbol, pin};
    update();
}

void SchematicView::select(Selection selection) {
    if (m_floating) endFloating(true);  // something else is picked: what hung on the cursor stays where it is
    m_selected.clear();
    if (selection.kind != Selection::Kind::None) {
        m_selected.push_back(selection);
    }
    emit selectionChanged();
    // A polygon tells how its corners are worked: nothing on the screen says it otherwise.
    if (selection.kind == Selection::Kind::Drawing && selection.index >= 0 && selection.index < static_cast<int>(sheet().drawings.size()) &&
        sheet().drawings[selection.index].kind == SymbolGraphic::Kind::Polygon) {
        emit hint(tr("Polygon: drag a corner to move it. Alt and a click on a side adds a corner, Alt and a click on a corner takes it away."));
    }
    update();
}

void SchematicView::selectSymbols(const std::vector<int>& indices) {
    m_selected.clear();
    for (int index : indices) {
        if (index >= 0 && index < static_cast<int>(sheet().symbols.size())) m_selected.push_back({Selection::Kind::Symbol, index});
    }
    if (!m_selected.empty()) {
        const Point at = sheet().symbols[static_cast<std::size_t>(m_selected.front().index)].position;
        if (!rect().adjusted(20, 20, -20, -20).contains(toScreen(at).toPoint())) showAt(at);
    }
    emit selectionChanged();
    update();
}

bool SchematicView::isSelected(Selection item) const {
    return std::find(m_selected.begin(), m_selected.end(), item) != m_selected.end();
}

bool SchematicView::zoomToSelection() {
    const Schematic& schematic = sheet();
    QRectF all;
    const auto include = [&](QRectF room) { all = all.isNull() ? room : all.united(room); };
    const auto point = [&](Point p) { include(QRectF(static_cast<double>(p.x), static_cast<double>(p.y), 1, 1)); };
    for (const Selection& item : m_selected) {
        const auto valid = [&](std::size_t size) { return item.index >= 0 && item.index < static_cast<int>(size); };
        switch (item.kind) {
            case Selection::Kind::Symbol: if (valid(schematic.symbols.size())) include(symbolBox(schematic.symbols[item.index])); break;
            case Selection::Kind::Wire: if (valid(schematic.wires.size())) point(schematic.wires[item.index].a), point(schematic.wires[item.index].b); break;
            case Selection::Kind::Label: if (valid(schematic.labels.size())) point(schematic.labels[item.index].at); break;
            case Selection::Kind::Text: if (valid(schematic.texts.size())) point(schematic.texts[item.index].at); break;
            case Selection::Kind::NoConnect: if (valid(schematic.noConnects.size())) point(schematic.noConnects[item.index]); break;
            case Selection::Kind::Sheet:
                if (valid(schematic.boxes.size())) {
                    const SchSheetBox& box = schematic.boxes[item.index];
                    point(box.position);
                    point({box.position.x + box.width, box.position.y + box.height});
                }
                break;
            default: {
                const QRectF room = objectBox(item);
                if (!room.isNull()) include(room);
            }
        }
    }
    if (all.isNull()) return false;
    all = all.normalized();
    m_centreX = all.center().x() / 1e6;
    m_centreY = all.center().y() / 1e6;
    const double w = std::max(5.0, all.width() / 1e6 * 1.4), h = std::max(5.0, all.height() / 1e6 * 1.4);
    m_scale = std::min(40.0, std::min(width() / w, height() / h));
    m_autoFit = false;
    update();
    return true;
}

void SchematicView::setProblems(std::vector<SchProblem> problems) {
    m_problems = std::move(problems);
    update();
}

void SchematicView::showPoint(Point at) {
    m_centreX = static_cast<double>(at.x) / 1e6;
    m_centreY = static_cast<double>(at.y) / 1e6;
    m_scale = std::max(m_scale, 8.0);
    m_autoFit = false;
    update();
}

void SchematicView::selectConnection() {
    const Schematic& schematic = sheet();
    std::vector<char> taken(schematic.wires.size(), 0);
    std::vector<int> todo;
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Wire && item.index < static_cast<int>(taken.size()) && !taken[item.index]) {
            taken[item.index] = 1;
            todo.push_back(item.index);
        }
    }
    if (todo.empty()) return;
    const auto joined = [&](const SchWire& a, const SchWire& b) {
        if (a.bus != b.bus) return false;
        return a.a == b.a || a.a == b.b || a.b == b.a || a.b == b.b || onSegment(a.a, b.a, b.b) || onSegment(a.b, b.a, b.b) ||
               onSegment(b.a, a.a, a.b) || onSegment(b.b, a.a, a.b);
    };
    while (!todo.empty()) {
        const int w = todo.back();
        todo.pop_back();
        for (std::size_t o = 0; o < schematic.wires.size(); ++o) {
            if (taken[o] || !joined(schematic.wires[w], schematic.wires[o])) continue;
            taken[o] = 1;
            todo.push_back(static_cast<int>(o));
            m_selected.push_back({Selection::Kind::Wire, static_cast<int>(o)});
        }
    }
    emit selectionChanged();
    update();
}

void SchematicView::selectAll() {
    if (m_floating) endFloating(true);  // what hangs on the cursor is put down first: it is no longer what moves
    const Schematic& schematic = sheet();
    m_selected.clear();
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) m_selected.push_back({Selection::Kind::Symbol, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.wires.size(); ++i) m_selected.push_back({Selection::Kind::Wire, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) m_selected.push_back({Selection::Kind::Label, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.texts.size(); ++i) m_selected.push_back({Selection::Kind::Text, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.drawings.size(); ++i) m_selected.push_back({Selection::Kind::Drawing, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.noConnects.size(); ++i) m_selected.push_back({Selection::Kind::NoConnect, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.images.size(); ++i) m_selected.push_back({Selection::Kind::Image, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.tables.size(); ++i) m_selected.push_back({Selection::Kind::Table, static_cast<int>(i)});
    emit selectionChanged();
    update();
}

// Takes out of the selection what is no longer in the schematic.
void SchematicView::pruneSelection() {
    const Schematic& schematic = sheet();
    const auto count = [&](Selection::Kind kind) {
        switch (kind) {
            case Selection::Kind::Symbol:
            case Selection::Kind::Reference:
            case Selection::Kind::Value: return schematic.symbols.size();
            case Selection::Kind::Wire: return schematic.wires.size();
            case Selection::Kind::Label: return schematic.labels.size();
            case Selection::Kind::Text: return schematic.texts.size();
            case Selection::Kind::Drawing: return schematic.drawings.size();
            case Selection::Kind::NoConnect: return schematic.noConnects.size();
            case Selection::Kind::Sheet: return schematic.boxes.size();
            case Selection::Kind::Image: return schematic.images.size();
            case Selection::Kind::Table: return schematic.tables.size();
            default: return std::size_t{0};
        }
    };
    const std::size_t before = m_selected.size();
    m_selected.erase(std::remove_if(m_selected.begin(), m_selected.end(),
                                    [&](const Selection& item) { return item.index < 0 || static_cast<std::size_t>(item.index) >= count(item.kind); }),
                     m_selected.end());
    if (m_selected.size() != before) {
        emit selectionChanged();
    }
}

// The room a note takes, in nanometres.
static QRectF textBox(const SchText& text) {
    const auto [low, high] = ctrlboard::core::noteRoom(text);
    return QRectF(static_cast<double>(low.x), static_cast<double>(low.y), static_cast<double>(high.x - low.x), static_cast<double>(high.y - low.y));
}

// Everything under the point, the one a click takes first.
std::vector<SchematicView::Selection> SchematicView::hitsAt(Point point) const {
    std::vector<Selection> hits;
    const Schematic& schematic = sheet();
    const double reach = 5 / m_scale * 1e6;
    const QPointF where(static_cast<double>(point.x), static_cast<double>(point.y));
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) {
        const Point at = schematic.labels[i].at;
        if (std::hypot(static_cast<double>(point.x - at.x), static_cast<double>(point.y - at.y)) <= reach + 0.6e6 ||
            labelBox(static_cast<int>(i)).contains(where)) {
            hits.push_back({Selection::Kind::Label, static_cast<int>(i)});
        }
    }
    for (std::size_t i = 0; i < schematic.noConnects.size(); ++i) {
        const Point at = schematic.noConnects[i];
        if (std::hypot(static_cast<double>(point.x - at.x), static_cast<double>(point.y - at.y)) <= reach + 0.5e6) {
            hits.push_back({Selection::Kind::NoConnect, static_cast<int>(i)});
        }
    }
    for (std::size_t i = 0; i < schematic.texts.size(); ++i) {
        if (textBox(schematic.texts[i]).adjusted(-0.3e6, -0.3e6, 0.3e6, 0.3e6).contains(where)) {
            hits.push_back({Selection::Kind::Text, static_cast<int>(i)});
        }
    }
    // Drawings are taken by their lines, not by what they enclose.
    for (std::size_t i = 0; i < schematic.drawings.size(); ++i) {
        const SymbolGraphic& drawing = schematic.drawings[i];
        const Vec2 p = toVec(point);
        double away = 1e300;
        if (drawing.kind == SymbolGraphic::Kind::Arc) {
            const std::vector<Point> curve = arcPoints(drawing.a, drawing.b, drawing.radius);
            for (std::size_t k = 1; k < curve.size(); ++k) away = std::min(away, pointSegmentDistance(p, toVec(curve[k - 1]), toVec(curve[k])));
        } else if (drawing.kind == SymbolGraphic::Kind::Line) {
            away = pointSegmentDistance(p, toVec(drawing.a), toVec(drawing.b));
        } else if (drawing.kind == SymbolGraphic::Kind::Rect) {
            const Point corners[4] = {drawing.a, {drawing.b.x, drawing.a.y}, drawing.b, {drawing.a.x, drawing.b.y}};
            for (int k = 0; k < 4; ++k) away = std::min(away, pointSegmentDistance(p, toVec(corners[k]), toVec(corners[(k + 1) % 4])));
        } else if (drawing.kind == SymbolGraphic::Kind::Polygon) {
            for (std::size_t k = 0; k < drawing.points.size(); ++k) {
                away = std::min(away, pointSegmentDistance(p, toVec(drawing.points[k]), toVec(drawing.points[(k + 1) % drawing.points.size()])));
            }
        } else {
            away = std::abs(std::hypot(p.x - static_cast<double>(drawing.a.x), p.y - static_cast<double>(drawing.a.y)) - static_cast<double>(drawing.radius));
        }
        if (away <= reach + 0.3e6) {
            hits.push_back({Selection::Kind::Drawing, static_cast<int>(i)});
        }
    }
    // The reference and the value of a part are taken on their own.
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) {
        for (const bool value : {false, true}) {
            const QRectF box = symbolTextBox(static_cast<int>(i), value);
            if (!box.isEmpty() && box.adjusted(-0.2e6, -0.2e6, 0.2e6, 0.2e6).contains(where)) {
                hits.push_back({value ? Selection::Kind::Value : Selection::Kind::Reference, static_cast<int>(i)});
            }
        }
    }
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) {
        const QRectF box = symbolBox(schematic.symbols[i]).adjusted(-0.5e6, -0.5e6, 0.5e6, 0.5e6);
        if (box.contains(where)) {
            hits.push_back({Selection::Kind::Symbol, static_cast<int>(i)});
        }
    }
    for (std::size_t i = 0; i < schematic.wires.size(); ++i) {
        if (pointSegmentDistance(toVec(point), toVec(schematic.wires[i].a), toVec(schematic.wires[i].b)) <= reach) {
            hits.push_back({Selection::Kind::Wire, static_cast<int>(i)});
        }
    }
    for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
        const SchSheetBox& box = schematic.boxes[i];
        if (QRectF(static_cast<double>(box.position.x), static_cast<double>(box.position.y), static_cast<double>(box.width),
                   static_cast<double>(box.height)).contains(where)) {
            hits.push_back({Selection::Kind::Sheet, static_cast<int>(i)});
        }
    }
    // Pictures and tables lie under everything: they are taken where nothing else is, the last drawn first.
    for (std::size_t i = schematic.tables.size(); i-- > 0;) {
        if (objectBox({Selection::Kind::Table, static_cast<int>(i)}).contains(where)) hits.push_back({Selection::Kind::Table, static_cast<int>(i)});
    }
    for (std::size_t i = schematic.images.size(); i-- > 0;) {
        if (objectBox({Selection::Kind::Image, static_cast<int>(i)}).contains(where)) hits.push_back({Selection::Kind::Image, static_cast<int>(i)});
    }
    return hits;
}

QString SchematicView::describe(Selection item) const {
    const Schematic& schematic = sheet();
    const auto i = static_cast<std::size_t>(item.index);
    switch (item.kind) {
        case Selection::Kind::Symbol: return tr("Part %1 (%2)").arg(QString::fromStdString(schematic.symbols[i].reference), QString::fromStdString(schematic.symbols[i].value));
        case Selection::Kind::Reference: return tr("Reference of %1").arg(QString::fromStdString(schematic.symbols[i].reference));
        case Selection::Kind::Value: return tr("Value of %1").arg(QString::fromStdString(schematic.symbols[i].reference));
        case Selection::Kind::Wire: return schematic.wires[i].bus ? tr("Bus") : tr("Wire");
        case Selection::Kind::Label: return tr("Net name %1").arg(QString::fromStdString(schematic.labels[i].net));
        case Selection::Kind::NoConnect: return tr("No connection");
        case Selection::Kind::Text: return tr("Text \"%1\"").arg(QString::fromStdString(schematic.texts[i].text));
        case Selection::Kind::Drawing: return tr("Drawing");
        case Selection::Kind::Sheet: return tr("Sheet %1").arg(QString::fromStdString(schematic.boxes[i].name));
        case Selection::Kind::Table: return tr("Table");
        case Selection::Kind::Image: return tr("Picture");
        default: return QString();
    }
}

SchematicView::Selection SchematicView::hit(Point point) const {
    const std::vector<Selection> hits = hitsAt(point);
    return hits.empty() ? Selection{} : hits.front();
}

// The room a picture or a table takes, in nanometres; empty for anything else.
QRectF SchematicView::objectBox(Selection item) const {
    const Schematic& schematic = sheet();
    if (item.kind == Selection::Kind::Image && item.index >= 0 && item.index < static_cast<int>(schematic.images.size())) {
        const SchImage& image = schematic.images[static_cast<std::size_t>(item.index)];
        return QRectF(static_cast<double>(image.at.x), static_cast<double>(image.at.y), static_cast<double>(image.width), static_cast<double>(image.height));
    }
    if (item.kind == Selection::Kind::Table && item.index >= 0 && item.index < static_cast<int>(schematic.tables.size())) {
        const auto [low, high] = schematic.tables[static_cast<std::size_t>(item.index)].room();  // as it lies, turned or not
        return QRectF(static_cast<double>(low.x), static_cast<double>(low.y), static_cast<double>(high.x - low.x), static_cast<double>(high.y - low.y));
    }
    return {};
}

// Everything that lies wholly inside the frame; drawn from right to left, everything it touches.
void SchematicView::selectInside(QRectF box, bool add, bool touching) {
    const Schematic& schematic = sheet();
    if (!add) {
        m_selected.clear();
    }
    const auto take = [&](Selection item) {
        if (!isSelected(item)) m_selected.push_back(item);
    };
    const auto inside = [&](Point p) { return box.contains(QPointF(static_cast<double>(p.x), static_cast<double>(p.y))); };
    const auto point = [](Point p) { return QPointF(static_cast<double>(p.x), static_cast<double>(p.y)); };
    // Does the straight piece from a to b run through the frame?
    const auto crosses = [&](Point a, Point b) {
        if (inside(a) || inside(b)) return true;
        const QLineF piece(point(a), point(b));
        const QLineF sides[4] = {{box.topLeft(), box.topRight()}, {box.topRight(), box.bottomRight()},
                                 {box.bottomRight(), box.bottomLeft()}, {box.bottomLeft(), box.topLeft()}};
        for (const QLineF& side : sides) {
            if (piece.intersects(side, nullptr) == QLineF::BoundedIntersection) return true;
        }
        return false;
    };
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) {
        const QRectF room = symbolBox(schematic.symbols[i]);
        if (touching ? box.intersects(room) : box.contains(room)) take({Selection::Kind::Symbol, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.wires.size(); ++i) {
        const SchWire& wire = schematic.wires[i];
        if (touching ? crosses(wire.a, wire.b) : inside(wire.a) && inside(wire.b)) take({Selection::Kind::Wire, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) {
        if (inside(schematic.labels[i].at)) take({Selection::Kind::Label, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.texts.size(); ++i) {
        if (inside(schematic.texts[i].at)) take({Selection::Kind::Text, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.drawings.size(); ++i) {
        const SymbolGraphic& drawing = schematic.drawings[i];
        const std::vector<Point> corners = graphicCorners(drawing);
        bool hit = !corners.empty() && std::all_of(corners.begin(), corners.end(), inside);
        for (std::size_t c = 0; touching && !hit && c + 1 < corners.size(); ++c) hit = crosses(corners[c], corners[c + 1]);
        if (hit) take({Selection::Kind::Drawing, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.noConnects.size(); ++i) {
        if (inside(schematic.noConnects[i])) take({Selection::Kind::NoConnect, static_cast<int>(i)});
    }
    for (Selection::Kind kind : {Selection::Kind::Image, Selection::Kind::Table}) {
        const std::size_t count = kind == Selection::Kind::Image ? schematic.images.size() : schematic.tables.size();
        for (std::size_t i = 0; i < count; ++i) {
            const QRectF room = objectBox({kind, static_cast<int>(i)});
            if (touching ? box.intersects(room) : inside({static_cast<Coord>(room.left()), static_cast<Coord>(room.top())}) && inside({static_cast<Coord>(room.right()), static_cast<Coord>(room.bottom())})) {
                take({kind, static_cast<int>(i)});
            }
        }
    }
    for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
        const SchSheetBox& sheetBox = schematic.boxes[i];
        const QRectF room(point(sheetBox.position), point({sheetBox.position.x + sheetBox.width, sheetBox.position.y + sheetBox.height}));
        if (touching ? box.intersects(room.normalized()) : inside(sheetBox.position) && inside({sheetBox.position.x + sheetBox.width, sheetBox.position.y + sheetBox.height})) {
            take({Selection::Kind::Sheet, static_cast<int>(i)});
        }
    }
    emit selectionChanged();
    update();
}

// Is there a pin or a wire at this point for a new wire to end on?
bool SchematicView::connectsAt(Point point) const {
    const Schematic& schematic = sheet();
    for (const SchSheetBox& box : schematic.boxes) {
        for (const SheetPin& pin : box.pins) {
            if (pin.at == point) {
                return true;
            }
        }
    }
    for (const SchSymbol& symbol : schematic.symbols) {
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pinPosition(symbol, pin) == point) {
                return true;
            }
        }
    }
    for (const SchWire& wire : schematic.wires) {
        if (!wire.bus && onSegment(point, wire.a, wire.b)) {
            return true;
        }
    }
    return false;
}

std::vector<Point> SchematicView::pinsOf(int symbol) const {
    const SchSymbol& part = sheet().symbols[symbol];
    std::vector<Point> pins;
    for (const SymbolPin& pin : part.symbol.pins) pins.push_back(pinPosition(part, pin));
    return pins;
}

// Does the pin that ends here stand upright? A wire leaves it that way.
bool SchematicView::pinUprightAt(Point point) const {
    for (const SchSymbol& symbol : sheet().symbols) {
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pinPosition(symbol, pin) == point) {
                return symbolPoint(symbol, pinInner(pin)).x == point.x;
            }
        }
    }
    return false;
}

void SchematicView::repin(int symbol, const std::vector<Point>& before) {
    Schematic& schematic = sheet();
    ctrlboard::core::followTurnedPins(schematic, symbol, before);
    tidy();
}

// Wires that became one, or nothing, take the selection of wires with them.
void SchematicView::tidy() {
    if (!tidyWires(sheet())) {
        return;
    }
    const auto before = m_selected.size();
    m_selected.erase(std::remove_if(m_selected.begin(), m_selected.end(), [](const Selection& item) { return item.kind == Selection::Kind::Wire; }),
                     m_selected.end());
    if (m_selected.size() != before) {
        emit selectionChanged();
    }
}

// The flag of a net name, in nanometres.
QRectF SchematicView::labelBox(int index) const {
    const Schematic& schematic = sheet();
    const SchLabel& label = schematic.labels[index];
    const LabelLayout layout = labelLayout(schematic, label, static_cast<Coord>(std::llround(Appearance::style().labelSize * 1e6)));
    return QRectF(QPointF(static_cast<double>(layout.low.x), static_cast<double>(layout.low.y)),
                  QPointF(static_cast<double>(layout.high.x), static_cast<double>(layout.high.y)));
}

// The room the reference or the value of a part takes, in nanometres.
QRectF SchematicView::symbolTextBox(int index, bool value) const {
    const SchSymbol& symbol = sheet().symbols[index];
    const SymbolTexts places = symbolTexts(symbol);
    if ((!value && !places.hasReference) || (value ? symbol.hideValue : symbol.hideReference)) {
        return {};
    }
    const std::string text = value ? symbol.value : referenceText(symbol);
    if (text.empty()) {
        return {};
    }
    const Coord own = value ? symbol.valueSize : symbol.referenceSize;
    const double size = own > 0 ? static_cast<double>(own) : value ? 1.5e6 : 1.8e6;
    const double width = size * (value ? 0.6 : 0.66) * static_cast<double>(text.size());
    const Point at = value ? places.value : places.reference;
    if (value ? symbol.valueUpright : symbol.referenceUpright) {
        // Written upwards from its start (a centred one: around it).
        return QRectF(static_cast<double>(at.x) - size, static_cast<double>(at.y) - 0.2 * size - (places.centred ? width / 2 : 0), 1.2 * size, width + 0.2 * size);
    }
    const double x = static_cast<double>(at.x) - (places.centred ? width / 2 : 0);
    return QRectF(x, static_cast<double>(at.y) - 0.2 * size, width, 1.2 * size);
}

// ---- editing ------------------------------------------------------------------

// Several things selected together (or wires among them) turn or mirror as one block around the middle of the
// block, on the grid, as in KiCad: a piece of circuit keeps its shape. Wires that are not selected but end on a
// pin that moved follow the pin.
bool SchematicView::transformBlock(bool mirror) {
    Schematic& schematic = sheet();
    int placed = 0;
    bool wires = false;
    std::vector<Point> points;
    for (const Selection& item : m_selected) {
        switch (item.kind) {
            case Selection::Kind::Symbol: ++placed; points.push_back(schematic.symbols[item.index].position); for (Point pin : pinsOf(item.index)) points.push_back(pin); break;
            case Selection::Kind::Wire: ++placed; wires = true; points.push_back(schematic.wires[item.index].a); points.push_back(schematic.wires[item.index].b); break;
            case Selection::Kind::Label: ++placed; points.push_back(schematic.labels[item.index].at); break;
            case Selection::Kind::Text: ++placed; points.push_back(schematic.texts[item.index].at); break;
            case Selection::Kind::NoConnect: ++placed; points.push_back(schematic.noConnects[item.index]); break;
            default: break;
        }
    }
    if (placed < 2 && !wires) return false;
    if (points.empty()) return false;
    Coord left = points.front().x, right = left, bottom = points.front().y, top = bottom;
    for (Point p : points) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        bottom = std::min(bottom, p.y);
        top = std::max(top, p.y);
    }
    const Point centre = snapped({(left + right) / 2, (bottom + top) / 2});
    const auto moved = [&](Point p) {
        return mirror ? Point{2 * centre.x - p.x, p.y} : Point{centre.x - (p.y - centre.y), centre.y + (p.x - centre.x)};
    };
    if (!m_floating) m_session.checkpoint();
    const Schematic was = schematic;
    bool followed = false;   // a wire that is not of the block went along
    std::vector<int> parts;
    std::vector<char> whole(was.wires.size(), 0);
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Symbol) parts.push_back(item.index);
        if (item.kind == Selection::Kind::Wire) whole[static_cast<std::size_t>(item.index)] = 1;
    }
    std::vector<std::pair<int, std::vector<Point>>> before;
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Symbol) before.push_back({item.index, pinsOf(item.index)});
    }
    for (const Selection& item : m_selected) {
        switch (item.kind) {
            case Selection::Kind::Symbol: {
                SchSymbol& symbol = schematic.symbols[item.index];
                symbol.position = moved(symbol.position);
                ctrlboard::core::turnPart(symbol, mirror);
                break;
            }
            case Selection::Kind::Wire: {
                SchWire& wire = schematic.wires[item.index];
                wire.a = moved(wire.a);
                wire.b = moved(wire.b);
                break;
            }
            case Selection::Kind::Label: {
                SchLabel& label = schematic.labels[item.index];
                const int now = labelDirection(schematic, label);
                label.at = moved(label.at);
                label.rotation = mirror ? (now == 0 ? 180 : now == 180 ? 0 : now) : (now + 90) % 360;
                break;
            }
            case Selection::Kind::Text: {
                SchText& text = schematic.texts[item.index];
                text.at = moved(text.at);
                if (!mirror) text.rotation = text.rotation == 90 ? 0 : 90;
                break;
            }
            case Selection::Kind::NoConnect: schematic.noConnects[item.index] = moved(schematic.noConnects[item.index]); break;
            default: break;
        }
    }
    // A pin of the block now stands where it was turned to: the wires of the block are there already; others
    // that ended on it follow.
    for (const auto& [index, pins] : before) {
        std::vector<Point> expected;
        for (Point pin : pins) expected.push_back(moved(pin));
        if (pinsOf(index) != expected) repin(index, pins);  // a symbol whose pins do not turn as points (should not happen)
        else {
            std::vector<Point> unmoved;
            for (std::size_t i = 0; i < pins.size(); ++i) unmoved.push_back(pins[i]);
            // Unselected wires still on the old places of the pins are carried to the new ones.
            for (std::size_t w = 0; w < schematic.wires.size(); ++w) {
                // (Those of the block have moved: one may now end where another pin stood.)
                if (std::any_of(m_selected.begin(), m_selected.end(), [&](const Selection& s) { return s.kind == Selection::Kind::Wire && s.index == static_cast<int>(w); })) continue;
                SchWire& wire = schematic.wires[w];
                for (std::size_t i = 0; i < unmoved.size(); ++i) {
                    if (wire.a == unmoved[i] && !(wire.b == expected[i])) wire.a = expected[i], followed = true;
                    else if (wire.b == unmoved[i] && !(wire.a == expected[i])) wire.b = expected[i], followed = true;
                }
            }
        }
    }
    // Drawn anew, level and upright, or as they are when there is no way.
    if (!m_dragNew || !m_floating) {
        if (keepJoined(schematic, was, parts, {}, whole, moved, followed)) dropWireSelection();
    }
    if (m_floating || m_dragging) {
        m_dragFrom = rect().contains(m_mouseAt) ? m_mouseAt : mapFromGlobal(QCursor::pos());
        beginDrag();
        refresh();
        return true;
    }
    tidy();
    finishEdit();
    return true;
}

void SchematicView::rotateSelected() {
    if (m_tool == Tool::Place) {
        m_placingRotation = (m_placingRotation + 90) % 360;
        update();
        return;
    }
    if (transformBlock(false)) return;
    Schematic& schematic = sheet();
    bool any = false;
    for (const Selection& item : m_selected) {
        any = any || item.kind == Selection::Kind::Symbol || item.kind == Selection::Kind::Text || item.kind == Selection::Kind::Reference ||
              item.kind == Selection::Kind::Value || item.kind == Selection::Kind::Drawing || item.kind == Selection::Kind::Label ||
              item.kind == Selection::Kind::Sheet || item.kind == Selection::Kind::Image || item.kind == Selection::Kind::Table;
    }
    if (!any) {
        return;
    }
    if (!m_floating) m_session.checkpoint();  // what hangs on the cursor turns within its paste or move
    // Several drawings turn together, as one: about the room they take all together.
    const std::vector<int> drawings = selectedDrawings();
    if (drawings.size() > 1) {
        const auto [low, high] = drawingsBox(drawings);
        (void)high;
        const auto turned = [](Point p) { return Point{-p.y, p.x}; };
        for (int index : drawings) {
            SymbolGraphic& drawing = schematic.drawings[static_cast<std::size_t>(index)];
            drawing.a = turned(drawing.a);
            if (drawing.kind != SymbolGraphic::Kind::Circle) drawing.b = turned(drawing.b);
            for (Point& corner : drawing.points) corner = turned(corner);
        }
        const Point now = drawingsBox(drawings).first;
        for (int index : drawings) moveGraphic(schematic.drawings[static_cast<std::size_t>(index)], {low.x - now.x, low.y - now.y});
    }
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Drawing && drawings.size() > 1) continue;
        if (item.kind == Selection::Kind::Symbol) {
            const std::vector<Point> before = pinsOf(item.index);
            SchSymbol& symbol = schematic.symbols[item.index];
            ctrlboard::core::turnPart(symbol, false);
            repin(item.index, before);
        } else if (item.kind == Selection::Kind::Label) {
            // A quarter turn to the left from the way it runs now: right, up, left, down.
            SchLabel& label = schematic.labels[item.index];
            label.rotation = (labelDirection(schematic, label) + 90) % 360;
        } else if (item.kind == Selection::Kind::Text) {
            schematic.texts[item.index].rotation = schematic.texts[item.index].rotation == 90 ? 0 : 90;
        } else if (item.kind == Selection::Kind::Sheet) {
            const Schematic was = schematic;
            turnSheetBox(schematic.boxes[static_cast<std::size_t>(item.index)]);
            if (keepJoined(schematic, was, item.index)) tidyWires(schematic);
        } else if (item.kind == Selection::Kind::Image) {
            turnImage(schematic.images[static_cast<std::size_t>(item.index)]);
        } else if (item.kind == Selection::Kind::Table) {
            schematic.tables[static_cast<std::size_t>(item.index)].turn();
        } else if (item.kind == Selection::Kind::Reference) {
            schematic.symbols[item.index].referenceUpright = !schematic.symbols[item.index].referenceUpright;
        } else if (item.kind == Selection::Kind::Value) {
            schematic.symbols[item.index].valueUpright = !schematic.symbols[item.index].valueUpright;
        } else if (item.kind == Selection::Kind::Drawing) {
            // A quarter turn to the left. The lower left corner of the room the drawing takes stays where it
            // is, so everything stays on the grid and four turns bring the drawing back exactly.
            SymbolGraphic& drawing = schematic.drawings[item.index];
            if (drawing.kind == SymbolGraphic::Kind::Circle) continue;
            const auto [low, high] = drawingBox(drawing);
            const auto turned = [](Point p) { return Point{-p.y, p.x}; };
            drawing.a = turned(drawing.a);
            drawing.b = turned(drawing.b);
            for (Point& corner : drawing.points) corner = turned(corner);
            const Point now = drawingBox(drawing).first;
            moveGraphic(drawing, {low.x - now.x, low.y - now.y});
        }
    }
    if (m_floating || m_dragging) {
        // It goes on hanging on the cursor (or being dragged) from where it is now.
        m_dragFrom = rect().contains(m_mouseAt) ? m_mouseAt : mapFromGlobal(QCursor::pos());
        beginDrag();
    }
    finishEdit();
}

// The room a drawing takes: its lower left and its upper right corner. Of an arc the two ends and the
// middle of the bow are taken, which is what moves when it is turned.
std::pair<Point, Point> SchematicView::drawingBox(const SymbolGraphic& drawing) {
    std::vector<Point> corners = graphicCorners(drawing);
    if (drawing.kind == SymbolGraphic::Kind::Arc) corners.push_back(arcMiddle(drawing.a, drawing.b, drawing.radius));
    if (drawing.kind == SymbolGraphic::Kind::Circle) corners = {{drawing.a.x - drawing.radius, drawing.a.y - drawing.radius}, {drawing.a.x + drawing.radius, drawing.a.y + drawing.radius}};
    if (corners.empty()) return {drawing.a, drawing.a};
    Point low = corners[0], high = corners[0];
    for (Point p : corners) low = {std::min(low.x, p.x), std::min(low.y, p.y)}, high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    return {low, high};
}

// The drawings of the sheet that are selected, each once.
std::vector<int> SchematicView::selectedDrawings() const {
    std::vector<int> found;
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Drawing && item.index >= 0 && item.index < static_cast<int>(sheet().drawings.size()) &&
            std::find(found.begin(), found.end(), item.index) == found.end()) {
            found.push_back(item.index);
        }
    }
    return found;
}

// The room several drawings take together.
std::pair<Point, Point> SchematicView::drawingsBox(const std::vector<int>& drawings) const {
    std::pair<Point, Point> box = drawingBox(sheet().drawings[static_cast<std::size_t>(drawings.front())]);
    for (int index : drawings) {
        const auto [low, high] = drawingBox(sheet().drawings[static_cast<std::size_t>(index)]);
        box.first = {std::min(box.first.x, low.x), std::min(box.first.y, low.y)};
        box.second = {std::max(box.second.x, high.x), std::max(box.second.y, high.y)};
    }
    return box;
}

void SchematicView::mirrorSelected() {
    if (transformBlock(true)) return;
    Schematic& schematic = sheet();
    bool any = false;
    for (const Selection& item : m_selected) {
        any = any || item.kind == Selection::Kind::Symbol || item.kind == Selection::Kind::Drawing || item.kind == Selection::Kind::Label;
    }
    if (!any) {
        return;
    }
    m_session.checkpoint();
    // Several drawings are mirrored together, within the room they take all together.
    const std::vector<int> drawings = selectedDrawings();
    if (drawings.size() > 1) {
        const auto [low, high] = drawingsBox(drawings);
        const auto flipped = [&](Point p) { return Point{low.x + high.x - p.x, p.y}; };
        for (int index : drawings) {
            SymbolGraphic& drawing = schematic.drawings[static_cast<std::size_t>(index)];
            drawing.a = flipped(drawing.a);
            if (drawing.kind != SymbolGraphic::Kind::Circle) drawing.b = flipped(drawing.b);
            for (Point& corner : drawing.points) corner = flipped(corner);
            if (drawing.kind == SymbolGraphic::Kind::Arc) drawing.radius = -drawing.radius;
        }
    }
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Drawing && drawings.size() > 1) continue;
        if (item.kind == Selection::Kind::Label) {
            // Left and right change places; a standing name stays.
            SchLabel& label = schematic.labels[item.index];
            const int now = labelDirection(schematic, label);
            label.rotation = now == 0 ? 180 : now == 180 ? 0 : now;
            continue;
        }
        if (item.kind == Selection::Kind::Drawing) {
            // Left and right change places within the room the drawing takes; an arc then bows the other way.
            SymbolGraphic& drawing = schematic.drawings[item.index];
            const auto [low, high] = drawingBox(drawing);
            const auto flipped = [&](Point p) { return Point{low.x + high.x - p.x, p.y}; };
            drawing.a = flipped(drawing.a);
            drawing.b = flipped(drawing.b);
            for (Point& corner : drawing.points) corner = flipped(corner);
            if (drawing.kind == SymbolGraphic::Kind::Arc) drawing.radius = -drawing.radius;
            continue;
        }
        if (item.kind != Selection::Kind::Symbol) continue;
        const std::vector<Point> before = pinsOf(item.index);
        ctrlboard::core::turnPart(schematic.symbols[item.index], true);
        repin(item.index, before);
    }
    finishEdit();
}

void SchematicView::deleteSelected() {
    Schematic& schematic = sheet();
    if (m_selected.empty()) {
        return;
    }
    // As KiCad: Delete in the middle of a move or a paste deletes what is moved; it is one step of undo with
    // the move, back to before it.
    const bool inMove = m_floating || (m_dragging && m_dragMoved);
    m_floating = false;
    if (m_dragging) {
        m_dragging = false;
        m_dragMoved = false;
        m_dragEnds = 15;
    }
    if (!inMove) m_session.checkpoint();
    // From the highest index down, so the others keep their place.
    std::vector<Selection> items = m_selected;
    std::sort(items.begin(), items.end(), [](const Selection& a, const Selection& b) { return a.index > b.index; });
    for (const Selection& item : items) {
        switch (item.kind) {
            case Selection::Kind::Symbol: schematic.symbols.erase(schematic.symbols.begin() + item.index); break;
            case Selection::Kind::Wire: schematic.wires.erase(schematic.wires.begin() + item.index); break;
            case Selection::Kind::Label: schematic.labels.erase(schematic.labels.begin() + item.index); break;
            case Selection::Kind::Text: schematic.texts.erase(schematic.texts.begin() + item.index); break;
            case Selection::Kind::Drawing: schematic.drawings.erase(schematic.drawings.begin() + item.index); break;
            case Selection::Kind::NoConnect: schematic.noConnects.erase(schematic.noConnects.begin() + item.index); break;
            case Selection::Kind::Image: schematic.images.erase(schematic.images.begin() + item.index); break;
            case Selection::Kind::Table: schematic.tables.erase(schematic.tables.begin() + item.index); break;
            case Selection::Kind::Sheet: schematic.removeSheet(item.index); break;  // with everything drawn on it
            default: break;
        }
    }
    m_selected.clear();
    emit selectionChanged();
    finishEdit();
}

void SchematicView::copySelected() {
    const Schematic& schematic = sheet();
    if (m_selected.empty()) {
        return;
    }
    m_clipboard = {};
    Coord minX = 0, maxY = 0;
    bool first = true;
    const auto note = [&](Point p) {
        minX = first ? p.x : std::min(minX, p.x);
        maxY = first ? p.y : std::max(maxY, p.y);
        first = false;
    };
    for (const Selection& item : m_selected) {
        switch (item.kind) {
            case Selection::Kind::Symbol: m_clipboard.symbols.push_back(schematic.symbols[item.index]); note(schematic.symbols[item.index].position); break;
            case Selection::Kind::Wire: m_clipboard.wires.push_back(schematic.wires[item.index]); note(schematic.wires[item.index].a); note(schematic.wires[item.index].b); break;
            case Selection::Kind::Label: m_clipboard.labels.push_back(schematic.labels[item.index]); note(schematic.labels[item.index].at); break;
            case Selection::Kind::Text: m_clipboard.texts.push_back(schematic.texts[item.index]); note(schematic.texts[item.index].at); break;
            case Selection::Kind::Drawing:
                m_clipboard.drawings.push_back(schematic.drawings[item.index]);
                for (Point corner : graphicCorners(schematic.drawings[item.index])) note(corner);
                break;
            case Selection::Kind::Sheet:
                if (item.index < static_cast<int>(std::min(schematic.boxes.size(), schematic.children.size()))) {
                    m_clipboard.boxes.push_back(schematic.boxes[item.index]);
                    m_clipboard.sheets.push_back(schematic.children[item.index]);
                    note(schematic.boxes[item.index].position);
                }
                break;
            case Selection::Kind::NoConnect: m_clipboard.noConnects.push_back(schematic.noConnects[item.index]); note(schematic.noConnects[item.index]); break;
            case Selection::Kind::Image: m_clipboard.images.push_back(schematic.images[item.index]); note(schematic.images[item.index].at); break;
            case Selection::Kind::Table: m_clipboard.tables.push_back(schematic.tables[item.index]); note(schematic.tables[item.index].at); break;
            default: break;
        }
    }
    m_clipboard.origin = snapped({minX, maxY});
    if (m_quietCopy) return;  // Duplicate: the clipboard of the system is left alone
    // Also on the clipboard of the system, so another window of the program can paste it (as KiCad does).
    Board carrier;
    carrier.name = std::to_string(m_clipboard.origin.x) + " " + std::to_string(m_clipboard.origin.y);
    Schematic& kept = carrier.schematic;
    kept.symbols = m_clipboard.symbols;
    kept.wires = m_clipboard.wires;
    kept.labels = m_clipboard.labels;
    kept.texts = m_clipboard.texts;
    kept.noConnects = m_clipboard.noConnects;
    kept.drawings = m_clipboard.drawings;
    kept.images = m_clipboard.images;
    kept.tables = m_clipboard.tables;
    kept.boxes = m_clipboard.boxes;
    kept.children = m_clipboard.sheets;
    try {
        auto* data = new QMimeData;
        data->setData(QStringLiteral("application/x-ctrlboard-schematic"), QByteArray::fromStdString(ctrlboard::io::writeBoard(carrier)));
        QGuiApplication::clipboard()->setMimeData(data);
    } catch (const std::exception&) {
    }
    emit hint(tr("Copied. Ctrl+V puts the copy at the cursor."));
}

// What another window of the program (or this one) put on the clipboard of the system.
void SchematicView::takeSystemClipboard() {
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    if (!data || !data->hasFormat(QStringLiteral("application/x-ctrlboard-schematic"))) return;
    try {
        const Board carrier = ctrlboard::io::readBoard(data->data(QStringLiteral("application/x-ctrlboard-schematic")).toStdString());
        Clipboard taken;
        const Schematic& kept = carrier.schematic;
        taken.symbols = kept.symbols;
        taken.wires = kept.wires;
        taken.labels = kept.labels;
        taken.texts = kept.texts;
        taken.noConnects = kept.noConnects;
        taken.drawings = kept.drawings;
        taken.images = kept.images;
        taken.tables = kept.tables;
        taken.boxes = kept.boxes;
        taken.sheets = kept.children;
        long long x = 0, y = 0;
        if (std::sscanf(carrier.name.c_str(), "%lld %lld", &x, &y) == 2) taken.origin = {static_cast<Coord>(x), static_cast<Coord>(y)};
        if (!taken.empty()) m_clipboard = std::move(taken);
    } catch (const std::exception&) {
    }
}

// The copy goes where the cursor is; parts get the next free references.
void SchematicView::paste() {
    if (!m_pasteOwn) takeSystemClipboard();
    if (m_clipboard.empty()) {
        return;
    }
    Schematic& schematic = sheet();
    m_session.checkpoint();
    const Point shift = {m_cursor.x - m_clipboard.origin.x, m_cursor.y - m_clipboard.origin.y};
    const auto moved = [&](Point p) { return Point{p.x + shift.x, p.y + shift.y}; };
    m_selected.clear();
    for (SchSymbol symbol : m_clipboard.symbols) {
        symbol.position = moved(symbol.position);
        symbol.reference = flattenSchematic(m_session.board.schematic).nextReference(symbol.symbol.prefix);
        schematic.symbols.push_back(symbol);
        m_selected.push_back({Selection::Kind::Symbol, static_cast<int>(schematic.symbols.size()) - 1});
    }
    for (SchWire wire : m_clipboard.wires) {
        wire.a = moved(wire.a);
        wire.b = moved(wire.b);
        schematic.wires.push_back(wire);
        m_selected.push_back({Selection::Kind::Wire, static_cast<int>(schematic.wires.size()) - 1});
    }
    for (SchLabel label : m_clipboard.labels) {
        label.at = moved(label.at);
        schematic.labels.push_back(label);
        m_selected.push_back({Selection::Kind::Label, static_cast<int>(schematic.labels.size()) - 1});
    }
    for (SchText text : m_clipboard.texts) {
        text.at = moved(text.at);
        schematic.texts.push_back(text);
        m_selected.push_back({Selection::Kind::Text, static_cast<int>(schematic.texts.size()) - 1});
    }
    for (SchImage image : m_clipboard.images) {
        image.at = moved(image.at);
        schematic.images.push_back(image);
        m_selected.push_back({Selection::Kind::Image, static_cast<int>(schematic.images.size()) - 1});
    }
    for (SchTable table : m_clipboard.tables) {
        table.at = moved(table.at);
        schematic.tables.push_back(table);
        m_selected.push_back({Selection::Kind::Table, static_cast<int>(schematic.tables.size()) - 1});
    }
    for (SymbolGraphic drawing : m_clipboard.drawings) {
        drawing.a = moved(drawing.a);
        if (drawing.kind != SymbolGraphic::Kind::Circle) drawing.b = moved(drawing.b);
        for (Point& corner : drawing.points) corner = moved(corner);
        schematic.drawings.push_back(drawing);
        m_selected.push_back({Selection::Kind::Drawing, static_cast<int>(schematic.drawings.size()) - 1});
    }
    // A sheet box comes with a copy of its sheet: a sheet of its own, its parts numbered anew.
    for (std::size_t i = 0; i < m_clipboard.boxes.size(); ++i) {
        SchSheetBox box = m_clipboard.boxes[i];
        const std::string wanted = box.name;
        for (int n = 2; std::any_of(schematic.boxes.begin(), schematic.boxes.end(), [&](const SchSheetBox& other) { return other.name == box.name; }); ++n) {
            box.name = wanted + " " + std::to_string(n);
        }
        box.position = moved(box.position);
        for (SheetPin& pin : box.pins) pin.at = moved(pin.at);
        box.copyOf.clear();
        const int index = schematic.addSheet(box);
        Schematic& made = schematic.children[static_cast<std::size_t>(index)];
        made = m_clipboard.sheets[i];
        if (made.sheet.title == wanted) made.sheet.title = box.name;
        std::map<std::string, std::string> renamed;  // the units of one part keep one reference
        const std::function<void(Schematic&)> number = [&](Schematic& inner) {
            for (SchSymbol& symbol : inner.symbols) {
                const std::string old = symbol.reference;
                const auto known = renamed.find(old);
                if (known == renamed.end()) {
                    const std::string prefix = symbol.symbol.prefix.empty() ? "U" : symbol.symbol.prefix;
                    renamed[old] = flattenSchematic(m_session.board.schematic).nextReference(prefix);
                }
                symbol.reference = renamed[old];
            }
            for (Schematic& child : inner.children) number(child);
        };
        number(made);
        m_selected.push_back({Selection::Kind::Sheet, index});
    }
    for (Point at : m_clipboard.noConnects) {
        schematic.noConnects.push_back(moved(at));
        m_selected.push_back({Selection::Kind::NoConnect, static_cast<int>(schematic.noConnects.size()) - 1});
    }
    emit selectionChanged();
    finishEdit();
    startFloating(false);
}

// What was pasted (or is moved with M) hangs on the cursor until a click puts it down, as in KiCad; Esc
// takes it back: a paste is undone, a move goes back where it was.
void SchematicView::startFloating(bool checkpoint) {
    if (m_selected.empty() || !isVisible()) return;
    if (checkpoint) m_session.checkpoint();
    m_floating = true;
    m_dragging = true;
    m_dragMoved = true;
    m_autoFit = false;
    m_dragFrom = rect().contains(m_mouseAt) ? m_mouseAt : mapFromGlobal(QCursor::pos());
    beginDrag();
    m_dragNew = !checkpoint;
    emit hint(tr("Click to put it down, R turns it, Esc takes it back."));
}

void SchematicView::endFloating(bool keep) {
    if (!m_floating) return;
    m_floating = false;
    m_dragging = false;
    m_dragEnds = 15;
    if (keep) {
        settleMove();
        tidy();
        finishEdit();
    } else {
        m_session.takeBack();
        m_selected.clear();
        emit selectionChanged();
        refresh();
    }
}

void SchematicView::duplicateSelected() {
    if (m_selected.empty()) {
        return;
    }
    const Clipboard kept = m_clipboard;
    const Point cursor = m_cursor;
    m_quietCopy = true;
    copySelected();
    m_quietCopy = false;
    m_cursor = {m_clipboard.origin.x + 4 * kGrid, m_clipboard.origin.y - 4 * kGrid};
    m_pasteOwn = true;  // the copy just made, not what is on the clipboard of the system
    paste();
    m_pasteOwn = false;
    m_cursor = cursor;
    m_clipboard = kept;
}

void SchematicView::addText(Point at, const std::string& text) {
    if (text.empty()) {
        return;
    }
    m_session.checkpoint();
    SchText note;
    note.text = text;
    note.at = snapped(at);
    sheet().texts.push_back(note);
    finishEdit();
}

void SchematicView::addLabel(Point at, const std::string& net, bool global) {
    if (net.empty()) {
        return;
    }
    SchLabel label;
    label.net = net;
    label.global = global;
    addLabel(at, label);
}

void SchematicView::floatLastLabel() {
    if (sheet().labels.empty() || m_floating) return;
    m_selected = {{Selection::Kind::Label, static_cast<int>(sheet().labels.size()) - 1}};
    emit selectionChanged();
    startFloating(false);  // addLabel has made the step of undo already
    update();
}

void SchematicView::addImage(Point at, SchImage image) {
    if (image.data.empty()) return;
    m_session.checkpoint();
    image.at = snapped(at);
    sheet().images.push_back(image);
    m_selected = {{Selection::Kind::Image, static_cast<int>(sheet().images.size()) - 1}};
    emit selectionChanged();
    finishEdit();
}

void SchematicView::addTable(Point at, SchTable table) {
    if (table.columns.empty() || table.rows.empty()) return;
    m_session.checkpoint();
    table.at = snapped(at);
    sheet().tables.push_back(table);
    m_selected = {{Selection::Kind::Table, static_cast<int>(sheet().tables.size()) - 1}};
    emit selectionChanged();
    finishEdit();
}

void SchematicView::addLabel(Point at, SchLabel label) {
    if (label.net.empty()) {
        return;
    }
    m_session.checkpoint();
    label.at = snapped(at);
    sheet().labels.push_back(label);
    finishEdit();
}

void SchematicView::wireClick(Point point) {
    Schematic& schematic = sheet();
    if (!m_wiring) {
        m_wiring = true;
        m_wireChanged = false;
        m_wireLast = point;
        m_wireSteps.clear();
        m_wireLevelFirst = !pinUprightAt(point);  // a wire leaves a pin the way the pin points
        m_postureSet = false;
        return;
    }
    if (point == m_wireLast) {
        wireFinish();  // a second click on the same place ends the wire
        return;
    }
    // Looked up before the new wire exists: its own end is not a place to land on.
    // A bus lands on nothing: it is ended with a double-click or Esc.
    const bool lands = !m_wireBus && connectsAt(point);
    if (!m_wireChanged) {
        m_session.checkpoint();
        m_wireChanged = true;
    }
    m_wireSteps.push_back({m_wireLast, schematic.wires.size(), m_wireLevelFirst});
    // Wires run level and upright: a slanted step becomes a corner.
    bool lastLevel = point.y == m_wireLast.y;
    if (point.x != m_wireLast.x && point.y != m_wireLast.y) {
        const Point corner = m_wireLevelFirst ? Point{point.x, m_wireLast.y} : Point{m_wireLast.x, point.y};
        schematic.wires.push_back({m_wireLast, corner, m_wireBus});
        m_wireLast = corner;
        lastLevel = !m_wireLevelFirst;
    }
    schematic.wires.push_back({m_wireLast, point, m_wireBus});
    m_wireLast = point;
    m_wireLevelFirst = !lastLevel;  // and goes on across the piece just drawn
    m_postureSet = false;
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
    m_wireSteps.clear();
    if (m_wireChanged) {
        tidy();
        finishEdit();
    }
    if (m_autoWire) {
        m_autoWire = false;
        setTool(Tool::Select);
    }
    update();
}

namespace {
// As the board: the picture follows the wheel at once and is drawn sharp beside it, by other threads; where there is no
// screen to show it on (the tests), it is drawn straight away.
bool sheetSmooth() {
    if (qEnvironmentVariableIsSet("CTRLBOARD_NO_SMOOTH_ZOOM")) return false;
    if (qEnvironmentVariableIsSet("CTRLBOARD_SMOOTH_ZOOM")) return true;
    return QGuiApplication::platformName() != QLatin1String("offscreen") && QGuiApplication::platformName() != QLatin1String("minimal");
}
}  // namespace

// ---- mouse and keys -----------------------------------------------------------

void SchematicView::wheelEvent(QWheelEvent* event) {
    // The point under the cursor stays where it is.
    m_autoFit = false;
    const QPointF anchor = m_wheelToCursor ? event->position() : QPointF(width() / 2.0, height() / 2.0);
    const double notches = event->angleDelta().y() / 120.0 * (m_wheelInvert ? -1 : 1);
    const double from = m_zoomTarget > 0 && m_zoomTimer.isActive() ? m_zoomTarget : m_scale;
    const double target = std::clamp(from * std::pow(1.0 + std::clamp(m_wheelStep, 1, 100) / 100.0, notches), 0.5, 200.0);
    if (!sheetSmooth()) {
        zoomAbout(anchor, target);
        return;
    }
    // As on the board: a notch of the wheel is spread over a few pictures.
    m_zoomTarget = target;
    m_zoomAnchor = anchor;
    if (!m_zoomTimer.isActive()) {
        m_zoomTimer.start();
        zoomStep();
    }
}

// One picture of the glide: a good part of the way that is left, the last bit at once.
void SchematicView::zoomStep() {
    if (m_zoomTarget <= 0) {
        m_zoomTimer.stop();
        return;
    }
    const double left = std::log(m_zoomTarget / m_scale);
    if (std::abs(left) < 0.01) {
        const double target = m_zoomTarget;
        m_zoomTarget = 0;
        m_zoomTimer.stop();
        zoomAbout(m_zoomAnchor, target);
        return;
    }
    zoomAbout(m_zoomAnchor, m_scale * std::exp(left * 0.45));
}

// Zooms to `scale` with the point under `anchor` staying where it is.
void SchematicView::zoomAbout(QPointF anchor, double scale) {
    const Point before = toSchematic(anchor);
    m_scale = scale;
    const Point after = toSchematic(anchor);
    m_centreX += toMm(before.x - after.x);
    m_centreY += toMm(before.y - after.y);
    update();
}

void SchematicView::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (m_floating) {
        endFloating(event->button() == Qt::LeftButton);
        return;
    }
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        if (event->button() == Qt::RightButton && m_wiring) {
            wireFinish();
            return;
        }
        if (event->button() == Qt::RightButton && m_tool != Tool::Select) {
            setTool(Tool::Select);
            return;
        }
        m_menuFrom = event->button() == Qt::RightButton && !busy() ? event->pos() : QPoint(-1, -1);
        m_panning = true;
        m_panFrom = event->pos();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    Schematic& schematic = sheet();
    const Point raw = toSchematic(event->position());
    const Point point = snapped(raw);
    // As KiCad: a click on the open end of a pin or of a wire (its circle or square) starts a wire there; when the
    // wire is finished the tool goes back to selecting.
    if (m_tool == Tool::Select && event->modifiers() == Qt::NoModifier) {
        const double reach = std::max(4.0, 0.5 * m_scale);
        for (const std::vector<Point>* ends : {&m_loosePins, &m_looseWireEnds}) {
            for (Point end : *ends) {
                if (QLineF(toScreen(end), event->position()).length() > reach) continue;
                setTool(Tool::Wire);
                m_autoWire = true;
                m_wireBus = false;
                wireClick(end);
                update();
                return;
            }
        }
    }
    switch (m_tool) {
        case Tool::Wire:
        case Tool::Bus:
            m_wireBus = m_tool == Tool::Bus;
            wireClick(point);
            return;
        case Tool::BusEntry: {
            // A short slanted wire from the bus to where the wire of the signal goes on.
            const Coord step = kSchematicGrid;
            const Point to{point.x + (m_entryTurn == 0 || m_entryTurn == 3 ? step : -step), point.y + (m_entryTurn < 2 ? step : -step)};
            m_session.checkpoint();
            schematic.wires.push_back({point, to, false});
            finishEdit();
            return;
        }
        case Tool::Label:
        case Tool::GlobalLabel:
        case Tool::HierLabel:
            emit labelRequested(point);
            return;
        case Tool::Text:
            emit textRequested(point);
            return;
        case Tool::Image:
            emit imageRequested(point);
            return;
        case Tool::Table:
            emit tableRequested(point);
            return;
        case Tool::Line:
        case Tool::Rect:
            // Two clicks: the start and the end of a line, or two opposite corners of a frame.
            if (!m_drawing) {
                m_drawing = true;
                m_drawFrom = point;
            } else if (!(point == m_drawFrom)) {
                m_session.checkpoint();
                sheet().drawings.push_back({m_tool == Tool::Line ? SymbolGraphic::Kind::Line : SymbolGraphic::Kind::Rect, m_drawFrom, point, 0, false});
                // A line goes on from its end, so a broken line is drawn click by click; a frame is done.
                m_drawing = m_tool == Tool::Line;
                m_drawFrom = point;
                finishEdit();
            }
            update();
            return;
        case Tool::Polygon:
            // A corner with each click; a click on the first corner closes the shape.
            if (m_corners.size() >= 3 && point == m_corners.front()) {
                closePolygon();
                return;
            }
            if (m_corners.empty() || !(point == m_corners.back())) m_corners.push_back(point);
            m_drawing = true;
            m_drawFrom = point;
            update();
            return;
        case Tool::Circle:
            // Two clicks: the middle and a point on the circle.
            if (!m_drawing) {
                m_drawing = true;
                m_drawFrom = point;
            } else if (!(point == m_drawFrom)) {
                m_session.checkpoint();
                SymbolGraphic circle;
                circle.kind = SymbolGraphic::Kind::Circle;
                circle.a = m_drawFrom;
                circle.radius = static_cast<Coord>(std::llround(std::hypot(static_cast<double>(point.x - m_drawFrom.x), static_cast<double>(point.y - m_drawFrom.y))));
                sheet().drawings.push_back(circle);
                m_drawing = false;
                finishEdit();
            }
            update();
            return;
        case Tool::Arc:
            // Three clicks: the start, the end, a point the arc goes through.
            if (!m_drawing) {
                m_drawing = true;
                m_arcHasEnd = false;
                m_drawFrom = point;
            } else if (!m_arcHasEnd) {
                if (!(point == m_drawFrom)) {
                    m_arcHasEnd = true;
                    m_arcEnd = point;
                }
            } else {
                const Coord bow = arcBow(m_drawFrom, m_arcEnd, point);
                if (bow != 0) {
                    m_session.checkpoint();
                    SymbolGraphic arc;
                    arc.kind = SymbolGraphic::Kind::Arc;
                    arc.a = m_drawFrom;
                    arc.b = m_arcEnd;
                    arc.radius = bow;
                    sheet().drawings.push_back(arc);
                    finishEdit();
                }
                m_drawing = m_arcHasEnd = false;
            }
            update();
            return;
        case Tool::Sheet:
            emit sheetRequested(point);
            return;
        case Tool::SheetPin: {
            const int box = boxEdgeAt(point);
            if (box < 0) {
                emit hint(tr("A sheet pin goes on the edge of a sheet box."));
            } else {
                emit sheetPinRequested(box, point);
            }
            return;
        }
        case Tool::NoConnect: {
            // On a pin: the mark is put there, or taken away when it is there already.
            bool onPin = false;
            for (const SchSymbol& symbol : schematic.symbols) {
                for (const SymbolPin& pin : symbol.symbol.pins) {
                    onPin = onPin || pinPosition(symbol, pin) == point;
                }
            }
            const auto found = std::find(schematic.noConnects.begin(), schematic.noConnects.end(), point);
            if (found == schematic.noConnects.end() && !onPin) {
                emit hint(tr("There is no pin here."));
                return;
            }
            m_session.checkpoint();
            if (found != schematic.noConnects.end()) {
                schematic.noConnects.erase(found);
            } else {
                schematic.noConnects.push_back(point);
            }
            finishEdit();
            return;
        }
        case Tool::Place: {
            SchSymbol part = makeSchSymbol(flattenSchematic(m_session.board.schematic), m_placing, m_placingUnit);  // references count over all sheets
            // The units of one part are placed one after the other and share its reference.
            if (m_placing.units > 1) {
                if (m_placingUnit > 1 && !m_placingReference.empty()) {
                    part.reference = m_placingReference;
                }
                m_placingReference = part.reference;
                m_placingUnit = m_placingUnit % m_placing.units + 1;
            }
            if (!m_placingValue.empty()) {
                part.value = m_placingValue;
            }
            // Without a footprint it would never reach the board.
            if (part.footprint.empty()) {
                if (const std::string usual = usualFootprint(m_placing); m_session.library.count(usual)) part.footprint = usual;
            }
            part.position = point;
            part.rotation = m_placingRotation;
            m_session.checkpoint();
            schematic.symbols.push_back(part);
            m_selected = {{Selection::Kind::Symbol, static_cast<int>(schematic.symbols.size()) - 1}};
            emit selectionChanged();
            finishEdit();
            return;
        }
        case Tool::Select:
            break;
    }
    // A corner of the one selected sheet box: it is dragged to change the size of the box.
    if (m_selected.size() == 1 && m_selected[0].kind == Selection::Kind::Sheet && m_selected[0].index < static_cast<int>(schematic.boxes.size())) {
        const SchSheetBox& box = schematic.boxes[m_selected[0].index];
        for (int corner = 0; corner < 4; ++corner) {
            const bool right = corner & 1, top = corner & 2;
            const QPointF at = toScreen({box.position.x + (right ? box.width : 0), box.position.y + (top ? box.height : 0)});
            if (QLineF(at, event->position()).length() <= 8) {
                m_resizing = true;
                m_resizeMoved = false;
                m_resizeBox = m_selected[0].index;
                m_resizeRight = right;
                m_resizeTop = top;
                m_resizeFrom = box;
                m_resizeWires = schematic.wires;
                return;
            }
        }
    }
    // With Alt on the one selected polygon: a click on a corner takes it away (three stay at least), a click
    // on a side puts a new corner there.
    if ((event->modifiers() & Qt::AltModifier) && m_selected.size() == 1 && m_selected[0].kind == Selection::Kind::Drawing &&
        m_selected[0].index < static_cast<int>(schematic.drawings.size()) &&
        schematic.drawings[m_selected[0].index].kind == SymbolGraphic::Kind::Polygon) {
        const std::vector<Point> corners = schematic.drawings[m_selected[0].index].points;
        for (std::size_t i = 0; i < corners.size(); ++i) {
            if (QLineF(toScreen(corners[i]), event->position()).length() <= 8) {
                if (corners.size() > 3) {
                    m_session.checkpoint();
                    SymbolGraphic& shape = sheet().drawings[m_selected[0].index];
                    shape.points.erase(shape.points.begin() + static_cast<std::ptrdiff_t>(i));
                    shape.a = shape.points.front();
                    finishEdit();
                } else {
                    emit hint(tr("A polygon keeps three corners at least."));
                }
                return;
            }
        }
        const Vec2 at = toVec(raw);
        std::size_t side = corners.size();
        double nearest = 8.0 / m_scale * 1e6;  // eight pixels
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const double away = pointSegmentDistance(at, toVec(corners[i]), toVec(corners[(i + 1) % corners.size()]));
            if (away <= nearest) {
                nearest = away;
                side = i;
            }
        }
        const Point fresh = snapped(raw);
        if (side < corners.size() && !(fresh == corners[side]) && !(fresh == corners[(side + 1) % corners.size()])) {
            m_session.checkpoint();
            SymbolGraphic& shape = sheet().drawings[m_selected[0].index];
            shape.points.insert(shape.points.begin() + static_cast<std::ptrdiff_t>(side + 1), fresh);
            finishEdit();
            return;
        }
    }
    // An end of the one selected line or arc, or a corner of the one selected frame: it is pulled by itself.
    m_dragEnds = 15;
    if (m_selected.size() == 1 && m_selected[0].kind == Selection::Kind::Drawing && m_selected[0].index < static_cast<int>(schematic.drawings.size())) {
        for (const auto& [at, ends] : handlesOf(schematic.drawings[m_selected[0].index])) {
            if (QLineF(toScreen(at), event->position()).length() <= 8) {
                m_dragEnds = ends;
                m_dragging = true;
                m_dragMoved = false;
                m_dragFrom = event->pos();
                beginDrag();
                return;
            }
        }
    }
    // As KiCad's Clarify Selection: Alt+click lists everything under the cursor to pick from.
    if (event->modifiers().testFlag(Qt::AltModifier)) {
        const std::vector<Selection> all = hitsAt(raw);
        if (all.size() > 1) {
            QMenu menu(this);
            menu.setObjectName(QStringLiteral("clarify"));
            menu.addSection(tr("Select"));
            std::vector<QAction*> rows;
            for (const Selection& choice : all) rows.push_back(menu.addAction(describe(choice)));
            const QAction* chosen = menu.exec(event->globalPosition().toPoint());
            for (std::size_t r = 0; r < rows.size(); ++r) {
                if (rows[r] == chosen) {
                    select(all[r]);
                    break;
                }
            }
            return;
        }
    }
    const Selection found = hit(raw);
    const bool adds = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
    if (found.kind == Selection::Kind::None) {
        // An empty place: a frame is drawn to select what lies inside it.
        m_banding = true;
        m_bandAdds = adds;
        m_bandFrom = m_bandTo = event->pos();
        m_bandOnFrame = !adds && ctrlboard::io::onSheetFrame(schematic, raw, static_cast<Coord>(4 / m_scale * 1e6));
        if (!adds) {
            select({});
        }
        return;
    }
    if (adds) {
        // Shift or Ctrl adds to the selection, or takes away what is in it.
        const auto at = std::find(m_selected.begin(), m_selected.end(), found);
        if (at != m_selected.end()) {
            m_selected.erase(at);
        } else {
            m_selected.push_back(found);
        }
        emit selectionChanged();
        update();
        return;
    }
    if (!isSelected(found)) {
        select(found);
    }
    if (found.kind == Selection::Kind::Symbol && found.index < static_cast<int>(schematic.symbols.size())) {
        // Which of its pins was clicked, anywhere along the pin.
        const SchSymbol& part = schematic.symbols[static_cast<std::size_t>(found.index)];
        double nearest = 6.0 / m_scale * 1e6;   // six pixels
        int on = -1;
        for (std::size_t p = 0; p < part.symbol.pins.size(); ++p) {
            const SymbolPin& pin = part.symbol.pins[p];
            if (pin.hidden || (pin.unit != 0 && part.symbol.units > 1 && pin.unit != part.unit)) continue;
            const double away = pointSegmentDistance(toVec(raw), toVec(pinPosition(part, pin)), toVec(pinBodyEnd(part, pin)));
            if (away < nearest) nearest = away, on = static_cast<int>(p);
        }
        emit pinPicked(found.index, on);
    }
    m_dragging = true;
    m_dragMoved = false;
    m_dragFrom = event->pos();
    beginDrag();
}

// Notes where everything selected is, and what else has to go along: the
// wires on the pins of the parts, the net names and marks that sit on them.
void SchematicView::beginDrag() {
    const Schematic& schematic = sheet();
    m_dragMovedItems.clear();
    m_dragDelta = {};
    if (!m_floating) m_dragNew = false;
    m_dragWires = schematic.wires;
    m_dragWhole.assign(schematic.wires.size(), 0);
    m_dragAnchors.clear();
    m_dragFixed.clear();
    std::vector<Selection> items = m_selected;
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Symbol) {
            for (Point pin : pinsOf(item.index)) m_dragAnchors.push_back(pin);
        } else if (item.kind == Selection::Kind::Wire) {
            m_dragWhole[item.index] = 1;
        } else if (item.kind == Selection::Kind::Sheet) {
            for (const SheetPin& pin : schematic.boxes[item.index].pins) m_dragAnchors.push_back(pin.at);
        }
    }
    const auto anchored = [&](Point p) { return std::find(m_dragAnchors.begin(), m_dragAnchors.end(), p) != m_dragAnchors.end(); };
    const auto carried = [&](Point p) {
        if (anchored(p)) return true;
        for (std::size_t w = 0; w < schematic.wires.size(); ++w) {
            if (m_dragWhole[w] && onSegment(p, schematic.wires[w].a, schematic.wires[w].b)) return true;
        }
        return false;
    };
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) {
        const Selection label{Selection::Kind::Label, static_cast<int>(i)};
        if (isSelected(label)) continue;
        if (carried(schematic.labels[i].at)) {
            items.push_back(label);
        } else {
            m_dragFixed.push_back(schematic.labels[i].at);
        }
    }
    for (std::size_t i = 0; i < schematic.noConnects.size(); ++i) {
        const Selection mark{Selection::Kind::NoConnect, static_cast<int>(i)};
        if (!isSelected(mark) && anchored(schematic.noConnects[i])) items.push_back(mark);
    }
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) {
        if (isSelected({Selection::Kind::Symbol, static_cast<int>(i)})) continue;
        for (Point pin : pinsOf(static_cast<int>(i))) m_dragFixed.push_back(pin);
    }
    for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
        if (isSelected({Selection::Kind::Sheet, static_cast<int>(i)})) continue;
        for (const SheetPin& pin : schematic.boxes[i].pins) m_dragFixed.push_back(pin.at);
    }
    for (const Selection& item : items) {
        Moved moved;
        moved.item = item;
        switch (item.kind) {
            case Selection::Kind::Symbol: moved.a = schematic.symbols[item.index].position; break;
            case Selection::Kind::Reference: moved.a = schematic.symbols[item.index].referenceShift; break;
            case Selection::Kind::Value: moved.a = schematic.symbols[item.index].valueShift; break;
            case Selection::Kind::Label: moved.a = schematic.labels[item.index].at; break;
            case Selection::Kind::Text: moved.a = schematic.texts[item.index].at; break;
            case Selection::Kind::Drawing:
                moved.a = schematic.drawings[item.index].a;
                moved.b = schematic.drawings[item.index].b;
                moved.pins = schematic.drawings[item.index].points;  // the corners of a polygon
                break;
            case Selection::Kind::NoConnect: moved.a = schematic.noConnects[item.index]; break;
            case Selection::Kind::Image: moved.a = schematic.images[item.index].at; break;
            case Selection::Kind::Table: moved.a = schematic.tables[item.index].at; break;
            case Selection::Kind::Sheet:
                moved.a = schematic.boxes[item.index].position;
                for (const SheetPin& pin : schematic.boxes[item.index].pins) moved.pins.push_back(pin.at);
                break;
            default: break;  // wires are worked out anew from where they were
        }
        m_dragMovedItems.push_back(moved);
    }
}

// The places a drawing can be pulled by, each with the coordinates it carries along (a corner of a polygon:
// 16 and its number). A circle has none: it is moved whole.
std::vector<std::pair<Point, int>> SchematicView::handlesOf(const SymbolGraphic& drawing) {
    switch (drawing.kind) {
        case SymbolGraphic::Kind::Line:
        case SymbolGraphic::Kind::Arc: return {{drawing.a, 3}, {drawing.b, 12}};
        case SymbolGraphic::Kind::Rect:
            return {{drawing.a, 3}, {drawing.b, 12}, {{drawing.a.x, drawing.b.y}, 9}, {{drawing.b.x, drawing.a.y}, 6}};
        case SymbolGraphic::Kind::Polygon: {
            std::vector<std::pair<Point, int>> corners;
            for (std::size_t i = 0; i < drawing.points.size(); ++i) corners.push_back({drawing.points[i], 16 + static_cast<int>(i)});
            return corners;
        }
        default: return {};
    }
}

void SchematicView::dragBy(Point delta) {
    Schematic& schematic = sheet();
    const auto shifted = [&](Point p) { return Point{p.x + delta.x, p.y + delta.y}; };
    for (const Moved& moved : m_dragMovedItems) {
        switch (moved.item.kind) {
            case Selection::Kind::Symbol: schematic.symbols[moved.item.index].position = shifted(moved.a); break;
            case Selection::Kind::Reference: schematic.symbols[moved.item.index].referenceShift = shifted(moved.a); break;
            case Selection::Kind::Value: schematic.symbols[moved.item.index].valueShift = shifted(moved.a); break;
            case Selection::Kind::Label: schematic.labels[moved.item.index].at = shifted(moved.a); break;
            case Selection::Kind::Text: schematic.texts[moved.item.index].at = shifted(moved.a); break;
            case Selection::Kind::Drawing:
            {
                SymbolGraphic& drawing = schematic.drawings[moved.item.index];
                const int ends = m_dragMovedItems.size() == 1 ? m_dragEnds : 15;
                if (drawing.kind == SymbolGraphic::Kind::Polygon) {
                    // 16 and up: one corner alone, counted from 16; else the whole shape.
                    for (std::size_t i = 0; i < drawing.points.size() && i < moved.pins.size(); ++i) {
                        const bool goes = ends < 16 || static_cast<std::size_t>(ends - 16) == i;
                        drawing.points[i] = goes ? shifted(moved.pins[i]) : moved.pins[i];
                    }
                    if (!drawing.points.empty()) drawing.a = drawing.points.front();
                    break;
                }
                drawing.a = {moved.a.x + ((ends & 1) ? delta.x : 0), moved.a.y + ((ends & 2) ? delta.y : 0)};
                drawing.b = {moved.b.x + ((ends & 4) ? delta.x : 0), moved.b.y + ((ends & 8) ? delta.y : 0)};
                break;
            }
            case Selection::Kind::NoConnect: schematic.noConnects[moved.item.index] = shifted(moved.a); break;
            case Selection::Kind::Image: schematic.images[moved.item.index].at = shifted(moved.a); break;
            case Selection::Kind::Table: schematic.tables[moved.item.index].at = shifted(moved.a); break;
            case Selection::Kind::Sheet: {
                SchSheetBox& box = schematic.boxes[moved.item.index];
                box.position = shifted(moved.a);
                for (std::size_t i = 0; i < box.pins.size() && i < moved.pins.size(); ++i) box.pins[i].at = shifted(moved.pins[i]);
                break;
            }
            default: break;
        }
    }
    schematic.wires = stretchWires(m_dragWires, m_dragWhole, m_dragAnchors, m_dragFixed, delta);
    m_dragDelta = delta;
}

// At the end of a move: wires that were stretched over each other would be joined. Those are drawn anew, so that
// everything is joined as it was.
void SchematicView::settleMove() {
    std::vector<int> symbols, boxes;
    for (const Moved& moved : m_dragMovedItems) {
        if (moved.item.kind == Selection::Kind::Symbol) symbols.push_back(moved.item.index);
        if (moved.item.kind == Selection::Kind::Sheet) boxes.push_back(moved.item.index);
    }
    const bool wires = std::find(m_dragWhole.begin(), m_dragWhole.end(), 1) != m_dragWhole.end();
    const Point delta = m_dragDelta;
    if (m_dragNew || delta == Point{} || (symbols.empty() && boxes.empty() && !wires)) return;
    Schematic after = sheet();
    dragBy({});
    const Schematic was = sheet();
    const bool redrawn = keepJoined(after, was, symbols, boxes, m_dragWhole, [delta](Point p) { return Point{p.x + delta.x, p.y + delta.y}; });
    sheet() = std::move(after);
    m_dragDelta = delta;
    if (redrawn) dropWireSelection();
}

// The wires have other numbers now.
void SchematicView::dropWireSelection() {
    const auto before = m_selected.size();
    m_selected.erase(std::remove_if(m_selected.begin(), m_selected.end(), [](const Selection& item) { return item.kind == Selection::Kind::Wire; }),
                     m_selected.end());
    if (m_selected.size() != before) emit selectionChanged();
}

// The dragged corner of a sheet box goes to `corner`. The box keeps room for its pins; the pins on the
// two edges that move go with them, and so do the wires on those pins.
void SchematicView::resizeTo(Point corner) {
    Schematic& schematic = sheet();
    if (m_resizeBox < 0 || m_resizeBox >= static_cast<int>(schematic.boxes.size())) {
        return;
    }
    const SchSheetBox& from = m_resizeFrom;
    const Coord grid = kSchematicGrid;
    Coord left = from.position.x, bottom = from.position.y, right = left + from.width, top = bottom + from.height;
    // How far each edge may come in: two grid steps of box, and past every pin on the edges across.
    Coord lowX = left + 2 * grid, highX = right - 2 * grid, lowY = bottom + 2 * grid, highY = top - 2 * grid;
    for (const SheetPin& pin : from.pins) {
        const bool level = pin.at.y == top || pin.at.y == bottom;   // on the top or the bottom edge
        const bool upright = pin.at.x == left || pin.at.x == right;
        if (level && !upright) {
            lowX = std::max(lowX, pin.at.x + grid);
            highX = std::min(highX, pin.at.x - grid);
        }
        if (upright && !level) {
            lowY = std::max(lowY, pin.at.y + grid);
            highY = std::min(highY, pin.at.y - grid);
        }
    }
    const Coord oldX = m_resizeRight ? right : left, oldY = m_resizeTop ? top : bottom;
    const Coord newX = m_resizeRight ? std::max(corner.x, lowX) : std::min(corner.x, highX);
    const Coord newY = m_resizeTop ? std::max(corner.y, lowY) : std::min(corner.y, highY);
    (m_resizeRight ? right : left) = newX;
    (m_resizeTop ? top : bottom) = newY;
    SchSheetBox& box = schematic.boxes[m_resizeBox];
    box = from;
    box.position = {left, bottom};
    box.width = right - left;
    box.height = top - bottom;
    std::vector<Point> sideways, updown;
    for (SheetPin& pin : box.pins) {
        if (pin.at.x == oldX && pin.at.y != oldY) {
            sideways.push_back(pin.at);
            pin.at.x = newX;
        } else if (pin.at.y == oldY) {
            updown.push_back(pin.at);
            pin.at.y = newY;
        }
    }
    const std::vector<char> none(m_resizeWires.size(), 0);
    std::vector<SchWire> wires = stretchWires(m_resizeWires, none, sideways, {}, {newX - oldX, 0});
    schematic.wires = stretchWires(wires, std::vector<char>(wires.size(), 0), updown, {}, {0, newY - oldY});
}

void SchematicView::mouseMoveEvent(QMouseEvent* event) {
    m_mouseAt = event->pos();
    m_cursor = snapped(toSchematic(event->position()));
    emit cursorMoved(toMm(m_cursor.x), toMm(m_cursor.y));
    m_cursorInside = true;
    // As in KiCad, the first piece of a wire goes the way the mouse first went from the last corner:
    // down and then left makes a wire that goes down first. Back on the corner, the choice is open again.
    if (m_wiring && !m_postureSet) {
        const Coord dx = std::abs(m_cursor.x - m_wireLast.x), dy = std::abs(m_cursor.y - m_wireLast.y);
        if (dx != dy) {
            m_wireLevelFirst = dx > dy;
            m_postureSet = true;
        }
    } else if (m_wiring && m_cursor == m_wireLast) {
        m_postureSet = false;
    }
    // What a tool is drawing and the drawn cross follow the mouse.
    if (m_tool != Tool::Select || Appearance::cursor() != Appearance::Cursor::Pointer) update();
    if (m_panning) {
        const QPoint delta = event->pos() - m_panFrom;
        m_panFrom = event->pos();
        m_autoFit = false;
        m_centreX -= delta.x() / m_scale;
        m_centreY += delta.y() / m_scale;
        update();
        return;
    }
    if (m_banding) {
        m_bandTo = event->pos();
        update();
        return;
    }
    if (m_tool == Tool::Select && !m_dragging && !m_resizing) {
        const bool over = ctrlboard::io::onSheetFrame(sheet(), toSchematic(event->position()), static_cast<Coord>(4 / m_scale * 1e6)) &&
                          hit(toSchematic(event->position())).kind == Selection::Kind::None;
        if (over != m_overFrame) {
            m_overFrame = over;
            if (over) emit hint(tr("A click on the frame or the title block: the sheet, its paper and the title block."));
            if (over) setCursor(Qt::PointingHandCursor);
            else cursorStyleChanged();
        }
    }
    if (m_resizing) {
        if (!m_resizeMoved) {
            m_session.checkpoint();
            m_resizeMoved = true;
            m_autoFit = false;
        }
        resizeTo(m_cursor);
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
            m_autoFit = false;  // the sheet stays put while things are moved
        }
        const Point by = snapped({fromMm(delta.x() / m_scale), -fromMm(delta.y() / m_scale)});
        if (by == m_dragDelta && m_dragDelta != Point{}) return;   // still the same place on the grid
        dragBy(by);
        // Shown on the way as it will be drawn; wires that are selected keep their numbers until the end.
        if (std::find(m_dragWhole.begin(), m_dragWhole.end(), 1) == m_dragWhole.end()) settleMove();
        refresh();
        return;
    }
    if (m_wiring || m_tool == Tool::Place) {
        update();
    }
}

void SchematicView::mouseReleaseEvent(QMouseEvent* event) {
    m_panning = false;
    if (event->button() == Qt::RightButton && m_menuFrom.x() >= 0) {
        const bool click = (event->pos() - m_menuFrom).manhattanLength() < 4;
        m_menuFrom = {-1, -1};
        if (!click) return;
        if (const Selection found = hit(toSchematic(event->position())); !isSelected(found)) select(found);
        emit menuWanted(event->globalPosition().toPoint());
        return;
    }
    if (event->button() == Qt::LeftButton && m_banding) {
        m_banding = false;
        const Point a = toSchematic(m_bandFrom), b = toSchematic(m_bandTo);
        if ((m_bandTo - m_bandFrom).manhattanLength() >= 4) {
            selectInside(QRectF(QPointF(static_cast<double>(a.x), static_cast<double>(a.y)), QPointF(static_cast<double>(b.x), static_cast<double>(b.y))).normalized(),
                         m_bandAdds, m_bandTo.x() < m_bandFrom.x());
        } else if (m_bandOnFrame) {
            // A click on the frame or the title block, not a drag from there: its settings.
            m_bandOnFrame = false;
            update();
            emit frameActivated();
            return;
        }
        m_bandOnFrame = false;
        update();
    }
    if (event->button() == Qt::LeftButton && m_resizing) {
        m_resizing = false;
        if (m_resizeMoved) {
            Schematic was = sheet();
            was.boxes[static_cast<std::size_t>(m_resizeBox)] = m_resizeFrom;
            was.wires = m_resizeWires;
            keepJoined(sheet(), was, m_resizeBox);
            tidy();
            finishEdit();
        }
    }
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        m_dragEnds = 15;
        if (m_dragMoved) {
            settleMove();
            tidy();
            finishEdit();
        }
    }
}

// The corners clicked so far become a polygon of the sheet; fewer than three are given up.
void SchematicView::closePolygon() {
    if (m_corners.size() >= 3) {
        m_session.checkpoint();
        SymbolGraphic shape;
        shape.kind = SymbolGraphic::Kind::Polygon;
        shape.a = m_corners.front();
        shape.points = m_corners;
        sheet().drawings.push_back(shape);
        m_corners.clear();
        m_drawing = false;
        finishEdit();
    } else {
        m_corners.clear();
        m_drawing = false;
    }
    update();
}

void SchematicView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (m_wiring) {
        wireFinish();
        return;
    }
    if (m_tool == Tool::Polygon) {
        closePolygon();  // the first click of the pair set the last corner
        return;
    }
    if (m_drawing) {
        m_drawing = false;  // a double-click ends a broken line
        update();
        return;
    }
    if (m_tool == Tool::Select) {
        const Selection found = hit(toSchematic(event->position()));
        if (found.kind == Selection::Kind::Symbol) {
            m_dragging = m_panning = false;
            emit symbolActivated(found.index);
        } else if (found.kind == Selection::Kind::Label || found.kind == Selection::Kind::Text || found.kind == Selection::Kind::Wire ||
                   found.kind == Selection::Kind::Reference || found.kind == Selection::Kind::Value) {
            m_dragging = m_panning = false;
            emit itemActivated(found);
        } else if (found.kind == Selection::Kind::Sheet) {
            // Into the sheet the box stands for.
            m_dragging = m_panning = m_banding = false;
            enterSheet(found.index);
        }
    }
}

bool SchematicView::moveSelectedBy(Point step) {
    if (m_selected.empty() || m_dragging || m_wiring || m_floating) return false;
    const auto onGrid = [](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / kGrid)) * kGrid; };
    step = {onGrid(step.x), onGrid(step.y)};
    if (step.x == 0 && step.y == 0) return false;
    m_session.checkpoint();
    beginDrag();
    dragBy(step);
    m_dragging = false;
    settleMove();
    tidy();
    finishEdit();
    return true;
}

bool SchematicView::busy() const { return m_floating || m_dragging || m_resizing || m_banding || m_drawing || m_wiring || !m_corners.empty(); }

// Ctrl+Z in the middle of something, as KiCad takes it: while drawing, the last piece or corner goes back;
// what hangs on the cursor is put back; in the middle of a drag nothing happens.
bool SchematicView::undoWhileBusy() {
    if (m_floating) {
        endFloating(false);
        return true;
    }
    if (m_dragging || m_resizing || m_banding) return true;
    if (stepBack()) return true;
    if (m_drawing) {
        m_drawing = false;
        update();
        return true;
    }
    return false;
}

bool SchematicView::stepBack() {
    if (m_tool == Tool::Polygon && !m_corners.empty()) {
        m_corners.pop_back();
        m_drawing = !m_corners.empty();
        if (m_drawing) m_drawFrom = m_corners.back();
        update();
        return true;
    }
    if (m_wiring) {
        // The last piece is taken back; with none left the wire is given up.
        if (m_wireSteps.empty()) {
            m_wiring = false;
        } else {
            sheet().wires.resize(m_wireSteps.back().wires);
            m_wireLast = m_wireSteps.back().from;
            m_wireLevelFirst = m_wireSteps.back().levelFirst;
            m_wireSteps.pop_back();
            refresh();
        }
        update();
        return true;
    }
    return false;
}

bool SchematicView::finishDrawing() {
    if (m_tool == Tool::Polygon && !m_corners.empty()) {
        closePolygon();
        return true;
    }
    if (m_wiring) {
        wireFinish();
        return true;
    }
    return false;
}

bool SchematicView::switchCorner() {
    if (!m_wiring) return false;
    m_wireLevelFirst = !m_wireLevelFirst;  // the corner goes to the other side
    m_postureSet = true;                     // and stays there whatever the mouse does
    update();
    return true;
}

void SchematicView::keyPressEvent(QKeyEvent* event) {
    // Arrows move what is selected one step of the grid, as in KiCad; the wires on its pins go along.
    const int arrow = event->key();
    if ((arrow == Qt::Key_Left || arrow == Qt::Key_Right || arrow == Qt::Key_Up || arrow == Qt::Key_Down) && m_tool == Tool::Select &&
        !m_selected.empty() && !m_dragging && !m_wiring) {
        const Point step = arrow == Qt::Key_Left ? Point{-kGrid, 0} : arrow == Qt::Key_Right ? Point{kGrid, 0} : arrow == Qt::Key_Up ? Point{0, kGrid} : Point{0, -kGrid};
        moveSelectedBy(step);
        return;
    }
    if (m_tool == Tool::BusEntry && event->key() == Qt::Key_R) {
        m_entryTurn = (m_entryTurn + 1) % 4;
        update();
        return;
    }
    // The keys of these are commands of the window (Tools -> While Drawing), which can be given other keys;
    // these are for when the command has none.
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && finishDrawing()) return;
    if (event->key() == Qt::Key_Backspace && stepBack()) return;
    if ((event->key() == Qt::Key_Slash || event->key() == Qt::Key_Space) && switchCorner()) return;
    if (event->key() == Qt::Key_Escape && m_floating) {
        endFloating(false);
        return;
    }
    if (event->key() == Qt::Key_M && event->modifiers() == Qt::NoModifier && m_tool == Tool::Select && !m_selected.empty() && !m_dragging) {
        startFloating(true);
        return;
    }
    // As KiCad: Esc in the middle of a drag puts everything back where it was.
    if (event->key() == Qt::Key_Escape && m_dragging) {
        m_dragging = false;
        m_dragEnds = 15;
        if (m_dragMoved) {
            m_dragMoved = false;
            m_session.takeBack();  // given up, not a step to redo
            m_session.notify();
        }
        update();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (m_wiring) {
            wireFinish();
        } else if (m_drawing) {
            m_drawing = false;
            m_corners.clear();
            update();
        } else if (m_tool != Tool::Select) {
            setTool(Tool::Select);
        } else {
            select({});
        }
        return;
    }

    if (event->matches(QKeySequence::Copy)) {
        copySelected();
        return;
    }
    if (event->matches(QKeySequence::Paste)) {
        paste();
        return;
    }
    if (event->matches(QKeySequence::SelectAll)) {
        selectAll();
        return;
    }
    if (event->key() == Qt::Key_D && (event->modifiers() & Qt::ControlModifier)) {
        duplicateSelected();
        return;
    }
    QWidget::keyPressEvent(event);
}

// ---- painting -----------------------------------------------------------------

namespace {
// The sheet is recorded at this many pixels per millimetre and scaled from there.
constexpr double kRecordScale = 10;

// The recorded sheet into a picture: `corner` is where its upper left corner lies, `k` the pixels of the widget to
// one of the recording.
void drawRecording(const DrawingList& picture, QImage& image, QPointF corner, double k, const QColor& paper) {
    const qreal ratio = image.devicePixelRatio();
    // On whole pixels, so that the lines of the grid of the sheet are all equally sharp while it is moved.
    corner = QPointF(std::round(corner.x() * ratio) / ratio, std::round(corner.y() * ratio) / ratio);
    DrawingList::inBands(image, [&](QPainter& painter, const QRectF& band) {
        painter.fillRect(band, paper);
        painter.translate(corner);
        painter.scale(k, k);
        const double edge = 2 / k;
        const QRectF seen = QRectF((band.left() - corner.x()) / k, (band.top() - corner.y()) / k, band.width() / k, band.height() / k).adjusted(-edge, -edge, edge, edge);
        picture.play(painter, seen, 1 / (k * ratio), true);
    });
}
}  // namespace

// The recording is made once for each state of the sheet.
void SchematicView::recordSheet() {
    if (m_sheetPicture) return;
    const double frameWidth = (m_frame.maxX - m_frame.minX) / 1e6, frameHeight = (m_frame.maxY - m_frame.minY) / 1e6;
    m_sheetPicture = std::make_shared<const DrawingList>(DrawingList::record(
        [&](QPainter& record) { m_renderer.render(&record, QRectF(0, 0, frameWidth * kRecordScale, frameHeight * kRecordScale)); }));
}

void SchematicView::drawSheet(QPainter& painter) {
    const qreal ratio = devicePixelRatioF();
    const QSize pixels(qRound(width() * ratio), qRound(height() * ratio));
    // The picture has the paper in it, so that it needs no blending: it is laid down as it is.
    const QColor paper = Appearance::colour(Appearance::style().paper);
    const bool sameSheet = !m_sheetImage.isNull() && m_sheetSerial == m_svgSerial && m_sheetPaper == paper && m_sheetImage.size() == pixels &&
                           !qEnvironmentVariableIsSet("CTRLBOARD_NO_PAINT_CACHE");
    const bool sameView = sameSheet && m_sheetScale == m_scale && m_sheetCentreX == m_centreX && m_sheetCentreY == m_centreY;
    const QPointF corner = toScreen({static_cast<Coord>(m_frame.minX), static_cast<Coord>(m_frame.maxY)});
    const QSizeF size((m_frame.maxX - m_frame.minX) / 1e6 * m_scale, (m_frame.maxY - m_frame.minY) / 1e6 * m_scale);
    if (sameSheet && !sameView && sheetSmooth()) {
        // Where the kept picture's corner is now, and how much larger: the paper around it is there already.
        const double grow = m_scale / m_sheetScale;
        const QPointF was(width() / 2.0 + (0 - width() / 2.0) * grow + (m_sheetCentreX - m_centreX) * m_scale,
                          height() / 2.0 + (0 - height() / 2.0) * grow - (m_sheetCentreY - m_centreY) * m_scale);
        if (!QRectF(was, QSizeF(width() * grow, height() * grow)).contains(QRectF(rect()))) painter.fillRect(rect(), paper);
        painter.save();
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter.translate(was);
        painter.scale(grow, grow);
        painter.drawImage(QPointF(0, 0), m_sheetImage);
        painter.restore();
        sharpenSheet();   // while the view still glides too: one picture after another
        return;
    }
    if (!sameView) {
        m_sheetImage = QImage(pixels, QImage::Format_RGB32);
        m_sheetImage.setDevicePixelRatio(ratio);
        m_sheetImage.fill(paper);
        m_sheetPaper = paper;
        recordSheet();
        drawRecording(*m_sheetPicture, m_sheetImage, corner, m_scale / kRecordScale, paper);
        m_sheetSerial = m_svgSerial;
        m_sheetScale = m_scale;
        m_sheetCentreX = m_centreX;
        m_sheetCentreY = m_centreY;
    }
    painter.drawImage(QPointF(0, 0), m_sheetImage);
}

// The sheet is drawn for the view as it is now by other threads, from a recording made once for each state of
// the sheet; the stretched picture stays until it is there.
void SchematicView::sharpenSheet() {
    if (m_sheetBusy || m_sheetImage.isNull() || !m_renderer.isValid()) return;
    if (m_sheetScale == m_scale && m_sheetCentreX == m_centreX && m_sheetCentreY == m_centreY) return;
    recordSheet();
    m_sheetBusy = true;
    const qreal ratio = devicePixelRatioF();
    const QSize pixels(qRound(width() * ratio), qRound(height() * ratio));
    const QPointF corner = toScreen({static_cast<Coord>(m_frame.minX), static_cast<Coord>(m_frame.maxY)});
    const double scale = m_scale, centreX = m_centreX, centreY = m_centreY;
    const int serial = m_svgSerial;
    const QColor paper = m_sheetPaper;
    std::shared_ptr<const DrawingList> picture = m_sheetPicture;
    QPointer<SchematicView> self(this);
    DrawingList::inBackground([=] {
        QImage image(pixels, QImage::Format_RGB32);
        image.setDevicePixelRatio(ratio);
        drawRecording(*picture, image, corner, scale / kRecordScale, paper);
        QMetaObject::invokeMethod(qApp, [image = std::move(image), self, scale, centreX, centreY, serial, pixels, paper]() mutable {
            if (!self) return;
            self->m_sheetBusy = false;
            const QSize now(qRound(self->width() * self->devicePixelRatioF()), qRound(self->height() * self->devicePixelRatioF()));
            if (serial == self->m_svgSerial && pixels == now && paper == self->m_sheetPaper) {
                self->m_sheetImage = std::move(image);
                self->m_sheetScale = scale;
                self->m_sheetCentreX = centreX;
                self->m_sheetCentreY = centreY;
            }
            self->update();
        }, Qt::QueuedConnection);
    });
}

void SchematicView::paintEvent(QPaintEvent*) {
    const Schematic& schematic = sheet();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // An empty sheet is drawn too: its paper, frame and title block are there from the start.
    const bool framed = !schematic.sheet.paper.empty();
    if (m_renderer.isValid() && (framed || !schematic.empty())) {
        drawSheet(painter);
    } else {
        painter.fillRect(rect(), Appearance::colour(Appearance::style().paper));
    }
    if (schematic.empty() && m_tool == Tool::Select) {
        painter.setPen(QColor(0x88, 0x88, 0x88));
        painter.drawText(rect(), Qt::AlignCenter, tr("The schematic is empty. A places a part, W draws a wire, L names a net."));
    }

    // The grid, when it is wide enough to be of use.
    if (m_scale * toMm(kSchematicGrid) >= 10) {
        QColor dots = Appearance::colour(Appearance::style().pinNumber);
        dots.setAlpha(90);
        painter.setPen(QPen(dots, 1.5));
        const Point low = toSchematic(QPointF(0, height())), high = toSchematic(QPointF(width(), 0));
        QVector<QPointF> points;
        for (Coord x = low.x / kSchematicGrid * kSchematicGrid - kSchematicGrid; x <= high.x; x += kSchematicGrid) {
            for (Coord y = low.y / kSchematicGrid * kSchematicGrid - kSchematicGrid; y <= high.y; y += kSchematicGrid) {
                points << toScreen({x, y});
            }
        }
        painter.drawPoints(points.constData(), static_cast<int>(points.size()));
    }

    // The net that is shown: its wires and its pins on this sheet, and the one pin marked.
    if (showsNet()) {
        QColor net = kAccent;
        net.setAlpha(110);
        painter.setPen(QPen(net, 7, Qt::SolidLine, Qt::RoundCap));
        for (int wire : m_netWires) {
            if (wire < static_cast<int>(schematic.wires.size())) painter.drawLine(toScreen(schematic.wires[wire].a), toScreen(schematic.wires[wire].b));
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(net);
        for (Point pin : m_netPins) painter.drawEllipse(toScreen(pin), 6, 6);
    }
    if (m_markedPin.first >= 0 && m_markedPin.first < static_cast<int>(schematic.symbols.size())) {
        const SchSymbol& part = schematic.symbols[static_cast<std::size_t>(m_markedPin.first)];
        if (m_markedPin.second >= 0 && m_markedPin.second < static_cast<int>(part.symbol.pins.size())) {
            const SymbolPin& pin = part.symbol.pins[static_cast<std::size_t>(m_markedPin.second)];
            painter.setPen(QPen(kAccent, 5, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(toScreen(pinPosition(part, pin)), toScreen(pinBodyEnd(part, pin)));
            painter.setPen(QPen(kAccent, 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(toScreen(pinPosition(part, pin)), 9, 9);
        }
    }

    // What is selected.
    painter.setBrush(Qt::NoBrush);
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Symbol && item.index < static_cast<int>(schematic.symbols.size())) {
            const QRectF box = symbolBox(schematic.symbols[item.index]);
            const QPointF a = toScreen({static_cast<Coord>(box.left()), static_cast<Coord>(box.bottom())});
            const QPointF b = toScreen({static_cast<Coord>(box.right()), static_cast<Coord>(box.top())});
            painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
            painter.drawRect(QRectF(a, b).normalized().adjusted(-5, -5, 5, 5));
        } else if (item.kind == Selection::Kind::Wire && item.index < static_cast<int>(schematic.wires.size())) {
            painter.setPen(QPen(kAccent, 3, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(toScreen(schematic.wires[item.index].a), toScreen(schematic.wires[item.index].b));
        } else if (item.kind == Selection::Kind::Label && item.index < static_cast<int>(schematic.labels.size())) {
            const QRectF box = labelBox(item.index);
            const QPointF a = toScreen({static_cast<Coord>(box.left()), static_cast<Coord>(box.bottom())});
            const QPointF b = toScreen({static_cast<Coord>(box.right()), static_cast<Coord>(box.top())});
            painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
            painter.drawRect(QRectF(a, b).normalized().adjusted(-3, -3, 3, 3));
        } else if ((item.kind == Selection::Kind::Reference || item.kind == Selection::Kind::Value) &&
                   item.index < static_cast<int>(schematic.symbols.size())) {
            const QRectF box = symbolTextBox(item.index, item.kind == Selection::Kind::Value);
            const QPointF a = toScreen({static_cast<Coord>(box.left()), static_cast<Coord>(box.bottom())});
            const QPointF b = toScreen({static_cast<Coord>(box.right()), static_cast<Coord>(box.top())});
            painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
            painter.drawRect(QRectF(a, b).normalized().adjusted(-3, -3, 3, 3));
        } else if (item.kind == Selection::Kind::NoConnect && item.index < static_cast<int>(schematic.noConnects.size())) {
            painter.setPen(QPen(kAccent, 1.5));
            painter.drawEllipse(toScreen(schematic.noConnects[item.index]), 7, 7);
        } else if (item.kind == Selection::Kind::Sheet && item.index < static_cast<int>(schematic.boxes.size())) {
            const SchSheetBox& box = schematic.boxes[item.index];
            painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
            painter.drawRect(QRectF(toScreen(box.position), toScreen({box.position.x + box.width, box.position.y + box.height})).normalized().adjusted(-5, -5, 5, 5));
            // The corners are handles: dragged, they change the size of the box.
            if (m_selected.size() == 1) {
                painter.setPen(QPen(kAccent, 1.5));
                painter.setBrush(palette().color(QPalette::Base));
                for (int corner = 0; corner < 4; ++corner) {
                    const QPointF at = toScreen({box.position.x + ((corner & 1) ? box.width : 0), box.position.y + ((corner & 2) ? box.height : 0)});
                    painter.drawRect(QRectF(at.x() - 4, at.y() - 4, 8, 8));
                }
                painter.setBrush(Qt::NoBrush);
            }
        } else if (item.kind == Selection::Kind::Drawing && item.index < static_cast<int>(schematic.drawings.size())) {
            const SymbolGraphic& drawing = schematic.drawings[item.index];
            painter.setPen(QPen(kAccent, 2.5));
            if (drawing.kind == SymbolGraphic::Kind::Arc) {
                QPolygonF curve;
                for (Point p : arcPoints(drawing.a, drawing.b, drawing.radius)) curve << toScreen(p);
                painter.drawPolyline(curve);
            } else if (drawing.kind == SymbolGraphic::Kind::Line) {
                painter.drawLine(toScreen(drawing.a), toScreen(drawing.b));
            } else if (drawing.kind == SymbolGraphic::Kind::Rect) {
                painter.drawRect(QRectF(toScreen(drawing.a), toScreen(drawing.b)).normalized());
            } else if (drawing.kind == SymbolGraphic::Kind::Polygon) {
                QPolygonF shape;
                for (Point corner : drawing.points) shape << toScreen(corner);
                painter.drawPolygon(shape);
            } else {
                const double r = static_cast<double>(drawing.radius) / 1e6 * m_scale;
                painter.drawEllipse(toScreen(drawing.a), r, r);
            }
            if (m_selected.size() == 1) {
                painter.setBrush(kAccent);
                for (const auto& [at, ends] : handlesOf(drawing)) {
                    const QPointF p = toScreen(at);
                    painter.drawRect(QRectF(p.x() - 3, p.y() - 3, 6, 6));
                }
                painter.setBrush(Qt::NoBrush);
            }
        } else if (item.kind == Selection::Kind::Image || item.kind == Selection::Kind::Table) {
            const QRectF box = objectBox(item);
            if (box.isEmpty()) continue;
            const QPointF a = toScreen({static_cast<Coord>(box.left()), static_cast<Coord>(box.bottom())});
            const QPointF b = toScreen({static_cast<Coord>(box.right()), static_cast<Coord>(box.top())});
            painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
            painter.drawRect(QRectF(a, b).normalized().adjusted(-2, -2, 2, 2));
        } else if (item.kind == Selection::Kind::Text && item.index < static_cast<int>(schematic.texts.size())) {
            const QRectF box = textBox(schematic.texts[item.index]);
            const QPointF a = toScreen({static_cast<Coord>(box.left()), static_cast<Coord>(box.bottom())});
            const QPointF b = toScreen({static_cast<Coord>(box.right()), static_cast<Coord>(box.top())});
            painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
            painter.drawRect(QRectF(a, b).normalized().adjusted(-3, -3, 3, 3));
        }
    }
    // The frame being drawn to select with.
    if (m_banding) {
        QColor fill = kAccent;
        fill.setAlpha(30);
        // As KiCad: a solid frame takes what is wholly inside, a dashed one (drawn to the left) what it touches.
        painter.setPen(QPen(kAccent, 1, m_bandTo.x() < m_bandFrom.x() ? Qt::DashLine : Qt::SolidLine));
        painter.setBrush(fill);
        painter.drawRect(QRect(m_bandFrom, m_bandTo).normalized());
        painter.setBrush(Qt::NoBrush);
    }

    if (m_tool == Tool::BusEntry) {
        // The entry as it will be placed at the cursor.
        const Coord step = kSchematicGrid;
        const Point to{m_cursor.x + (m_entryTurn == 0 || m_entryTurn == 3 ? step : -step), m_cursor.y + (m_entryTurn < 2 ? step : -step)};
        painter.setPen(QPen(Appearance::colour(Appearance::style().text), 1.2, Qt::DashLine));
        painter.drawLine(toScreen(m_cursor), toScreen(to));
    }

    if (m_drawing) {
        painter.setPen(QPen(Appearance::colour(Appearance::style().text), 1.2, Qt::DashLine));
        if (m_tool == Tool::Rect) {
            painter.drawRect(QRectF(toScreen(m_drawFrom), toScreen(m_cursor)).normalized());
        } else if (m_tool == Tool::Polygon) {
            QPolygonF shape;
            for (Point corner : m_corners) shape << toScreen(corner);
            shape << toScreen(m_cursor);
            painter.drawPolyline(shape);
        } else if (m_tool == Tool::Circle) {
            const QPointF middle = toScreen(m_drawFrom), on = toScreen(m_cursor);
            const double radius = std::hypot(on.x() - middle.x(), on.y() - middle.y());
            painter.drawEllipse(middle, radius, radius);
        } else if (m_tool == Tool::Arc && m_arcHasEnd) {
            QPolygonF curve;
            for (Point p : arcPoints(m_drawFrom, m_arcEnd, arcBow(m_drawFrom, m_arcEnd, m_cursor))) curve << toScreen(p);
            painter.drawPolyline(curve);
        } else {
            painter.drawLine(toScreen(m_drawFrom), toScreen(m_cursor));
        }
    }
    // Loose ends, on the screen only.
    {
        const double size = std::max(3.0, 0.4 * m_scale);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Appearance::colour(Appearance::style().wire), 1.2));
        for (Point end : m_looseWireEnds) painter.drawRect(QRectF(toScreen(end) - QPointF(size, size), QSizeF(2 * size, 2 * size)));
        painter.setPen(QPen(Appearance::colour(Appearance::style().pin), 1.2));
        for (Point at : m_loosePins) painter.drawEllipse(toScreen(at), size, size);
    }
    // The wire being drawn: from the last corner to the cursor.
    if (m_wiring) {
        painter.setPen(QPen(Appearance::colour(m_wireBus ? Appearance::style().bus : Appearance::style().wire), m_wireBus ? 3 : 1.5, Qt::DashLine));
        const Point corner = m_wireLevelFirst ? Point{m_cursor.x, m_wireLast.y} : Point{m_wireLast.x, m_cursor.y};
        painter.drawLine(toScreen(m_wireLast), toScreen(corner));
        painter.drawLine(toScreen(corner), toScreen(m_cursor));
    }
    if (m_tool != Tool::Select && m_tool != Tool::Place) {
        painter.setPen(QPen(kAccent, 1.5));
        if (m_tool == Tool::Wire && connectsAt(m_cursor)) {
            // A pin or a wire is here: the wire will join it.
            painter.setBrush(kAccent);
            painter.drawRect(QRectF(toScreen(m_cursor) - QPointF(4, 4), QSizeF(8, 8)));
            painter.setBrush(Qt::NoBrush);
        } else {
            painter.drawEllipse(toScreen(m_cursor), 4, 4);
        }
    }

    // The part about to be placed follows the cursor.
    if (m_tool == Tool::Place) {
        SchSymbol ghost;
        ghost.symbol = symbolUnit(m_placing, m_placingUnit);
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
            } else if (graphic.kind == SymbolGraphic::Kind::Polygon) {
                QPolygonF shape;
                for (Point corner : graphic.points) shape << toScreen(symbolPoint(ghost, corner));
                painter.drawPolygon(shape);
            } else if (graphic.kind == SymbolGraphic::Kind::Arc) {
                QPolygonF curve;
                for (Point p : arcPoints(graphic.a, graphic.b, graphic.radius)) curve << toScreen(symbolPoint(ghost, p));
                painter.drawPolyline(curve);
            } else if (graphic.kind == SymbolGraphic::Kind::Text) {
                QFont font = painter.font();
                font.setPixelSize(std::max(1, static_cast<int>(std::lround(toMm(graphic.radius) * m_scale))));
                painter.save();
                painter.setFont(font);
                painter.drawText(QRectF(a - QPointF(500, 200), QSizeF(1000, 400)), Qt::AlignCenter, QString::fromStdString(graphic.text));
                painter.restore();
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
    // The findings of the last check on this sheet: a warning sign where each is.
    if (!m_problems.empty()) {
        const std::string here = sheetPathName(m_session.board.schematic, m_path);
        painter.setPen(QPen(QColor(0xd9, 0x6a, 0x00), 1.6));
        for (const SchProblem& problem : m_problems) {
            if (problem.sheet != here) continue;
            const QPointF p = toScreen(problem.at);
            const QPolygonF sign({p + QPointF(0, -16), p + QPointF(9, 0), p + QPointF(-9, 0)});
            painter.setBrush(QColor(0xff, 0xb0, 0x20, 220));
            painter.drawPolygon(sign);
            painter.drawLine(p + QPointF(0, -11), p + QPointF(0, -5));
            painter.drawPoint(p + QPointF(0, -2.5));
        }
        painter.setBrush(Qt::NoBrush);
    }
    // The cross of the cursor, where the next click lands on the grid.
    if (m_cursorInside) {
        Appearance::paintCursor(painter, toScreen(m_cursor), rect(), Appearance::colour(Appearance::style().paper));
    }
}

void SchematicView::leaveEvent(QEvent* event) {
    m_cursorInside = false;
    if (Appearance::cursor() != Appearance::Cursor::Pointer) update();
    QWidget::leaveEvent(event);
}

void SchematicView::cursorStyleChanged() {
    // A drawn cross shows where a tool lands; without one the cross of the system does.
    setCursor(m_tool == Tool::Select || Appearance::cursor() != Appearance::Cursor::Pointer ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
}
