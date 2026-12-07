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

void SchematicView::openSheet(const std::vector<int>& path) {
    if (!m_session.board.schematic.sheetAt(path) || path == m_path) {
        return;
    }
    wireFinish();
    m_path = path;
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

bool SchematicView::addSheet(Point at, const std::string& name) {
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
    const int index = schematic.addSheet(box);
    m_selected = {{Selection::Kind::Sheet, index}};
    emit selectionChanged();
    finishEdit();
    return true;
}

bool SchematicView::addSheetPin(int index, Point at, const std::string& name) {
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
    box.pins.push_back({name, at});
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
        m_selected.clear();
        m_autoFit = true;
        emit sheetChanged();
    }
    const Schematic& schematic = sheet();
    const std::vector<std::vector<int>> paths = sheetPaths(m_session.board.schematic);
    const int number = static_cast<int>(std::find(paths.begin(), paths.end(), m_path) - paths.begin()) + 1;
    const std::string svg = ctrlboard::io::renderSchematicSvg(schematic, Appearance::style(), m_session.board.name, number, static_cast<int>(paths.size()));
    if (svg != m_svg) {
        m_svg = svg;
        m_renderer.load(QByteArray::fromStdString(svg));
        m_frame = ctrlboard::io::schematicFrame(schematic);
    }
    pruneSelection();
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
    emit hint(tool == Tool::Wire        ? tr("Wire: click to start, click for each corner. It ends on a pin or a wire, or with a double-click or Esc.")
              : tool == Tool::Bus       ? tr("Bus: click to start, click for each corner, double-click or Esc ends.")
              : tool == Tool::Label     ? tr("Net name: click a wire or a pin.")
              : tool == Tool::Place     ? tr("Click to place the part, R turns it, Esc ends.")
              : tool == Tool::Text      ? tr("Text: click where the note goes.")
              : tool == Tool::Sheet     ? tr("Sheet: click where the lower left corner of its box goes.")
              : tool == Tool::SheetPin  ? tr("Sheet pin: click the edge of a sheet box.")
              : tool == Tool::NoConnect ? tr("Not connected: click a pin that stays open; click again to take the mark away.")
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
    m_selected.clear();
    if (selection.kind != Selection::Kind::None) {
        m_selected.push_back(selection);
    }
    emit selectionChanged();
    update();
}

bool SchematicView::isSelected(Selection item) const {
    return std::find(m_selected.begin(), m_selected.end(), item) != m_selected.end();
}

void SchematicView::selectAll() {
    const Schematic& schematic = sheet();
    m_selected.clear();
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) m_selected.push_back({Selection::Kind::Symbol, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.wires.size(); ++i) m_selected.push_back({Selection::Kind::Wire, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) m_selected.push_back({Selection::Kind::Label, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.texts.size(); ++i) m_selected.push_back({Selection::Kind::Text, static_cast<int>(i)});
    for (std::size_t i = 0; i < schematic.noConnects.size(); ++i) m_selected.push_back({Selection::Kind::NoConnect, static_cast<int>(i)});
    emit selectionChanged();
    update();
}

// Takes out of the selection what is no longer in the schematic.
void SchematicView::pruneSelection() {
    const Schematic& schematic = sheet();
    const auto count = [&](Selection::Kind kind) {
        switch (kind) {
            case Selection::Kind::Symbol: return schematic.symbols.size();
            case Selection::Kind::Wire: return schematic.wires.size();
            case Selection::Kind::Label: return schematic.labels.size();
            case Selection::Kind::Text: return schematic.texts.size();
            case Selection::Kind::NoConnect: return schematic.noConnects.size();
            case Selection::Kind::Sheet: return schematic.boxes.size();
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
    const double length = static_cast<double>(text.size) * 0.62 * static_cast<double>(std::max<std::size_t>(1, text.text.size()));
    const double x = static_cast<double>(text.at.x), y = static_cast<double>(text.at.y), h = static_cast<double>(text.size);
    return text.rotation == 90 ? QRectF(x - h, y, h, length) : QRectF(x, y, length, h);
}

SchematicView::Selection SchematicView::hit(Point point) const {
    const Schematic& schematic = sheet();
    const double reach = 5 / m_scale * 1e6;
    const QPointF where(static_cast<double>(point.x), static_cast<double>(point.y));
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) {
        const Point at = schematic.labels[i].at;
        if (std::hypot(static_cast<double>(point.x - at.x), static_cast<double>(point.y - at.y)) <= reach + 0.6e6) {
            return {Selection::Kind::Label, static_cast<int>(i)};
        }
    }
    for (std::size_t i = 0; i < schematic.noConnects.size(); ++i) {
        const Point at = schematic.noConnects[i];
        if (std::hypot(static_cast<double>(point.x - at.x), static_cast<double>(point.y - at.y)) <= reach + 0.5e6) {
            return {Selection::Kind::NoConnect, static_cast<int>(i)};
        }
    }
    for (std::size_t i = 0; i < schematic.texts.size(); ++i) {
        if (textBox(schematic.texts[i]).adjusted(-0.3e6, -0.3e6, 0.3e6, 0.3e6).contains(where)) {
            return {Selection::Kind::Text, static_cast<int>(i)};
        }
    }
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) {
        const QRectF box = symbolBox(schematic.symbols[i]).adjusted(-0.5e6, -0.5e6, 0.5e6, 0.5e6);
        if (box.contains(where)) {
            return {Selection::Kind::Symbol, static_cast<int>(i)};
        }
    }
    for (std::size_t i = 0; i < schematic.wires.size(); ++i) {
        if (pointSegmentDistance(toVec(point), toVec(schematic.wires[i].a), toVec(schematic.wires[i].b)) <= reach) {
            return {Selection::Kind::Wire, static_cast<int>(i)};
        }
    }
    for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
        const SchSheetBox& box = schematic.boxes[i];
        if (QRectF(static_cast<double>(box.position.x), static_cast<double>(box.position.y), static_cast<double>(box.width),
                   static_cast<double>(box.height)).contains(where)) {
            return {Selection::Kind::Sheet, static_cast<int>(i)};
        }
    }
    return {};
}

// Everything that lies wholly inside the frame.
void SchematicView::selectInside(QRectF box, bool add) {
    const Schematic& schematic = sheet();
    if (!add) {
        m_selected.clear();
    }
    const auto take = [&](Selection item) {
        if (!isSelected(item)) m_selected.push_back(item);
    };
    const auto inside = [&](Point p) { return box.contains(QPointF(static_cast<double>(p.x), static_cast<double>(p.y))); };
    for (std::size_t i = 0; i < schematic.symbols.size(); ++i) {
        if (box.contains(symbolBox(schematic.symbols[i]))) take({Selection::Kind::Symbol, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.wires.size(); ++i) {
        if (inside(schematic.wires[i].a) && inside(schematic.wires[i].b)) take({Selection::Kind::Wire, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.labels.size(); ++i) {
        if (inside(schematic.labels[i].at)) take({Selection::Kind::Label, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.texts.size(); ++i) {
        if (inside(schematic.texts[i].at)) take({Selection::Kind::Text, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.noConnects.size(); ++i) {
        if (inside(schematic.noConnects[i])) take({Selection::Kind::NoConnect, static_cast<int>(i)});
    }
    for (std::size_t i = 0; i < schematic.boxes.size(); ++i) {
        const SchSheetBox& sheetBox = schematic.boxes[i];
        if (inside(sheetBox.position) && inside({sheetBox.position.x + sheetBox.width, sheetBox.position.y + sheetBox.height})) {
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

std::vector<SchematicView::Attached> SchematicView::attachedTo(int symbol) const {
    const Schematic& schematic = sheet();
    const SchSymbol& part = schematic.symbols[symbol];
    std::vector<Attached> attached;
    for (std::size_t p = 0; p < part.symbol.pins.size(); ++p) {
        const Point at = pinPosition(part, part.symbol.pins[p]);
        for (std::size_t w = 0; w < schematic.wires.size(); ++w) {
            const SchWire& wire = schematic.wires[w];
            if (wire.bus) continue;
            for (const bool second : {false, true}) {
                if ((second ? wire.b : wire.a) == at) {
                    Attached end;
                    end.wire = static_cast<int>(w);
                    end.second = second;
                    end.symbol = symbol;
                    end.pin = static_cast<int>(p);
                    end.level = wire.a.y == wire.b.y;
                    end.fixed = second ? wire.a : wire.b;
                    attached.push_back(end);
                }
            }
        }
    }
    return attached;
}

// The wire ends go where their pins are now.
void SchematicView::follow(const std::vector<Attached>& attached) {
    Schematic& schematic = sheet();
    for (const Attached& end : attached) {
        const SchSymbol& part = schematic.symbols[end.symbol];
        const Point at = pinPosition(part, part.symbol.pins[end.pin]);
        (end.second ? schematic.wires[end.wire].b : schematic.wires[end.wire].a) = at;
    }
}

// As follow(), and the wires keep their right angles: where a moved end no
// longer lines up with the end that stays, a corner wire joins the two.
void SchematicView::followSquare(std::vector<Attached>& attached) {
    Schematic& schematic = sheet();
    for (Attached& end : attached) {
        const SchSymbol& part = schematic.symbols[end.symbol];
        const Point at = pinPosition(part, part.symbol.pins[end.pin]);
        Point& moved = end.second ? schematic.wires[end.wire].b : schematic.wires[end.wire].a;
        Point& other = end.second ? schematic.wires[end.wire].a : schematic.wires[end.wire].b;
        moved = at;
        if (end.otherMoves) {
            continue;
        }
        const bool straight = at.x == end.fixed.x || at.y == end.fixed.y;
        if (end.corner < 0 && straight) {
            other = end.fixed;
            continue;
        }
        const Point corner = straight ? end.fixed : end.level ? Point{end.fixed.x, at.y} : Point{at.x, end.fixed.y};
        if (end.corner < 0) {
            schematic.wires.push_back({corner, end.fixed});
            end.corner = static_cast<int>(schematic.wires.size()) - 1;
        }
        other = corner;
        schematic.wires[end.corner].a = corner;
        schematic.wires[end.corner].b = end.fixed;
    }
}

// Wires of no length, left over where a corner closed again, go away.
void SchematicView::dropEmptyWires() {
    Schematic& schematic = sheet();
    for (int w = static_cast<int>(schematic.wires.size()) - 1; w >= 0; --w) {
        if (!(schematic.wires[w].a == schematic.wires[w].b)) {
            continue;
        }
        schematic.wires.erase(schematic.wires.begin() + w);
        for (auto it = m_selected.begin(); it != m_selected.end();) {
            if (it->kind == Selection::Kind::Wire && it->index == w) {
                it = m_selected.erase(it);
                continue;
            }
            if (it->kind == Selection::Kind::Wire && it->index > w) --it->index;
            ++it;
        }
    }
}

// ---- editing ------------------------------------------------------------------

void SchematicView::rotateSelected() {
    if (m_tool == Tool::Place) {
        m_placingRotation = (m_placingRotation + 90) % 360;
        update();
        return;
    }
    Schematic& schematic = sheet();
    bool any = false;
    for (const Selection& item : m_selected) {
        any = any || item.kind == Selection::Kind::Symbol || item.kind == Selection::Kind::Text;
    }
    if (!any) {
        return;
    }
    m_session.checkpoint();
    for (const Selection& item : m_selected) {
        if (item.kind == Selection::Kind::Symbol) {
            const std::vector<Attached> attached = attachedTo(item.index);
            SchSymbol& symbol = schematic.symbols[item.index];
            symbol.rotation = (symbol.rotation + 90) % 360;
            follow(attached);
        } else if (item.kind == Selection::Kind::Text) {
            schematic.texts[item.index].rotation = schematic.texts[item.index].rotation == 90 ? 0 : 90;
        }
    }
    finishEdit();
}

void SchematicView::mirrorSelected() {
    Schematic& schematic = sheet();
    bool any = false;
    for (const Selection& item : m_selected) {
        any = any || item.kind == Selection::Kind::Symbol;
    }
    if (!any) {
        return;
    }
    m_session.checkpoint();
    for (const Selection& item : m_selected) {
        if (item.kind != Selection::Kind::Symbol) continue;
        const std::vector<Attached> attached = attachedTo(item.index);
        schematic.symbols[item.index].mirror = !schematic.symbols[item.index].mirror;
        follow(attached);
    }
    finishEdit();
}

void SchematicView::deleteSelected() {
    Schematic& schematic = sheet();
    if (m_selected.empty()) {
        return;
    }
    m_session.checkpoint();
    // From the highest index down, so the others keep their place.
    std::vector<Selection> items = m_selected;
    std::sort(items.begin(), items.end(), [](const Selection& a, const Selection& b) { return a.index > b.index; });
    for (const Selection& item : items) {
        switch (item.kind) {
            case Selection::Kind::Symbol: schematic.symbols.erase(schematic.symbols.begin() + item.index); break;
            case Selection::Kind::Wire: schematic.wires.erase(schematic.wires.begin() + item.index); break;
            case Selection::Kind::Label: schematic.labels.erase(schematic.labels.begin() + item.index); break;
            case Selection::Kind::Text: schematic.texts.erase(schematic.texts.begin() + item.index); break;
            case Selection::Kind::NoConnect: schematic.noConnects.erase(schematic.noConnects.begin() + item.index); break;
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
            case Selection::Kind::NoConnect: m_clipboard.noConnects.push_back(schematic.noConnects[item.index]); note(schematic.noConnects[item.index]); break;
            default: break;
        }
    }
    m_clipboard.origin = snapped({minX, maxY});
    emit hint(tr("Copied. Ctrl+V puts the copy at the cursor."));
}

// The copy goes where the cursor is; parts get the next free references.
void SchematicView::paste() {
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
    for (Point at : m_clipboard.noConnects) {
        schematic.noConnects.push_back(moved(at));
        m_selected.push_back({Selection::Kind::NoConnect, static_cast<int>(schematic.noConnects.size()) - 1});
    }
    emit selectionChanged();
    finishEdit();
}

void SchematicView::duplicateSelected() {
    if (m_selected.empty()) {
        return;
    }
    const Clipboard kept = m_clipboard;
    const Point cursor = m_cursor;
    copySelected();
    m_cursor = {m_clipboard.origin.x + 4 * kGrid, m_clipboard.origin.y - 4 * kGrid};
    paste();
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

void SchematicView::addLabel(Point at, const std::string& net) {
    if (net.empty()) {
        return;
    }
    m_session.checkpoint();
    sheet().labels.push_back({net, snapped(at)});
    finishEdit();
}

void SchematicView::wireClick(Point point) {
    Schematic& schematic = sheet();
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
    // A bus lands on nothing: it is ended with a double-click or Esc.
    const bool lands = !m_wireBus && connectsAt(point);
    if (!m_wireChanged) {
        m_session.checkpoint();
        m_wireChanged = true;
    }
    // Wires run level and upright: a slanted step becomes a corner.
    if (point.x != m_wireLast.x && point.y != m_wireLast.y) {
        const Point corner = {point.x, m_wireLast.y};
        schematic.wires.push_back({m_wireLast, corner, m_wireBus});
        m_wireLast = corner;
    }
    schematic.wires.push_back({m_wireLast, point, m_wireBus});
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
    Schematic& schematic = sheet();
    const Point raw = toSchematic(event->position());
    const Point point = snapped(raw);
    switch (m_tool) {
        case Tool::Wire:
        case Tool::Bus:
            m_wireBus = m_tool == Tool::Bus;
            wireClick(point);
            return;
        case Tool::Label:
            emit labelRequested(point);
            return;
        case Tool::Text:
            emit textRequested(point);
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
            SchSymbol part = makeSchSymbol(flattenSchematic(m_session.board.schematic), m_placing);  // references count over all sheets
            if (!m_placingValue.empty()) {
                part.value = m_placingValue;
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
    const Selection found = hit(raw);
    const bool adds = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
    if (found.kind == Selection::Kind::None) {
        // An empty place: a frame is drawn to select what lies inside it.
        m_banding = true;
        m_bandAdds = adds;
        m_bandFrom = m_bandTo = event->pos();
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
    m_dragging = true;
    m_dragMoved = false;
    m_dragFrom = event->pos();
    beginDrag();
}

// Notes where everything selected is, and which wire ends hang on the parts.
void SchematicView::beginDrag() {
    const Schematic& schematic = sheet();
    m_dragMovedItems.clear();
    m_dragAttached.clear();
    for (const Selection& item : m_selected) {
        Moved moved;
        moved.item = item;
        switch (item.kind) {
            case Selection::Kind::Symbol: moved.a = schematic.symbols[item.index].position; break;
            case Selection::Kind::Wire: moved.a = schematic.wires[item.index].a; moved.b = schematic.wires[item.index].b; break;
            case Selection::Kind::Label: moved.a = schematic.labels[item.index].at; break;
            case Selection::Kind::Text: moved.a = schematic.texts[item.index].at; break;
            case Selection::Kind::NoConnect: moved.a = schematic.noConnects[item.index]; break;
            case Selection::Kind::Sheet:
                moved.a = schematic.boxes[item.index].position;
                for (const SheetPin& pin : schematic.boxes[item.index].pins) moved.pins.push_back(pin.at);
                break;
            default: break;
        }
        m_dragMovedItems.push_back(moved);
    }
    for (const Selection& item : m_selected) {
        if (item.kind != Selection::Kind::Symbol) continue;
        for (Attached end : attachedTo(item.index)) {
            if (isSelected({Selection::Kind::Wire, end.wire})) {
                continue;  // the wire is moved as a whole
            }
            m_dragAttached.push_back(end);
        }
    }
    // A wire between two moved parts is carried along at both ends.
    for (Attached& end : m_dragAttached) {
        for (const Attached& other : m_dragAttached) {
            end.otherMoves = end.otherMoves || (other.wire == end.wire && other.second != end.second);
        }
    }
}

void SchematicView::dragBy(Point delta) {
    Schematic& schematic = sheet();
    const auto shifted = [&](Point p) { return Point{p.x + delta.x, p.y + delta.y}; };
    for (const Moved& moved : m_dragMovedItems) {
        switch (moved.item.kind) {
            case Selection::Kind::Symbol: schematic.symbols[moved.item.index].position = shifted(moved.a); break;
            case Selection::Kind::Wire:
                schematic.wires[moved.item.index].a = shifted(moved.a);
                schematic.wires[moved.item.index].b = shifted(moved.b);
                break;
            case Selection::Kind::Label: schematic.labels[moved.item.index].at = shifted(moved.a); break;
            case Selection::Kind::Text: schematic.texts[moved.item.index].at = shifted(moved.a); break;
            case Selection::Kind::NoConnect: schematic.noConnects[moved.item.index] = shifted(moved.a); break;
            case Selection::Kind::Sheet: {
                SchSheetBox& box = schematic.boxes[moved.item.index];
                box.position = shifted(moved.a);
                for (std::size_t i = 0; i < box.pins.size() && i < moved.pins.size(); ++i) box.pins[i].at = shifted(moved.pins[i]);
                break;
            }
            default: break;
        }
    }
    followSquare(m_dragAttached);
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
    if (m_banding) {
        m_bandTo = event->pos();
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
        dragBy(snapped({fromMm(delta.x() / m_scale), -fromMm(delta.y() / m_scale)}));
        refresh();
        return;
    }
    if (m_wiring || m_tool == Tool::Place) {
        update();
    }
}

void SchematicView::mouseReleaseEvent(QMouseEvent* event) {
    m_panning = false;
    if (event->button() == Qt::LeftButton && m_banding) {
        m_banding = false;
        const Point a = toSchematic(m_bandFrom), b = toSchematic(m_bandTo);
        if ((m_bandTo - m_bandFrom).manhattanLength() >= 4) {
            selectInside(QRectF(QPointF(static_cast<double>(a.x), static_cast<double>(a.y)), QPointF(static_cast<double>(b.x), static_cast<double>(b.y))).normalized(),
                         m_bandAdds);
        }
        update();
    }
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        if (m_dragMoved) {
            dropEmptyWires();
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
        } else if (found.kind == Selection::Kind::Sheet) {
            // Into the sheet the box stands for.
            m_dragging = m_panning = m_banding = false;
            enterSheet(found.index);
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

void SchematicView::paintEvent(QPaintEvent*) {
    const Schematic& schematic = sheet();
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
            painter.setPen(QPen(kAccent, 1.5));
            painter.drawEllipse(toScreen(schematic.labels[item.index].at), 7, 7);
        } else if (item.kind == Selection::Kind::NoConnect && item.index < static_cast<int>(schematic.noConnects.size())) {
            painter.setPen(QPen(kAccent, 1.5));
            painter.drawEllipse(toScreen(schematic.noConnects[item.index]), 7, 7);
        } else if (item.kind == Selection::Kind::Sheet && item.index < static_cast<int>(schematic.boxes.size())) {
            const SchSheetBox& box = schematic.boxes[item.index];
            painter.setPen(QPen(kAccent, 1.5, Qt::DashLine));
            painter.drawRect(QRectF(toScreen(box.position), toScreen({box.position.x + box.width, box.position.y + box.height})).normalized().adjusted(-5, -5, 5, 5));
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
        painter.setPen(QPen(kAccent, 1, Qt::DashLine));
        painter.setBrush(fill);
        painter.drawRect(QRect(m_bandFrom, m_bandTo).normalized());
        painter.setBrush(Qt::NoBrush);
    }

    // The wire being drawn: from the last corner to the cursor.
    if (m_wiring) {
        painter.setPen(QPen(Appearance::colour(m_wireBus ? Appearance::style().bus : Appearance::style().wire), m_wireBus ? 3 : 1.5, Qt::DashLine));
        const Point corner = {m_cursor.x, m_wireLast.y};
        painter.drawLine(toScreen(m_wireLast), toScreen(corner));
        painter.drawLine(toScreen(corner), toScreen(m_cursor));
    }
    if (m_tool != Tool::Select && m_tool != Tool::Place) {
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
