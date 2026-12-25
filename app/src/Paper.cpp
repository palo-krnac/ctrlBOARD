#include "Paper.h"

#include "Appearance.h"
#include "Findings.h"
#include "Folders.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSettings>
#include <QSvgRenderer>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "ctrlboard/core/Arrange.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Geometry.h"
#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/io/Fabrication.h"
#include "ctrlboard/io/Outputs.h"

using namespace ctrlboard;

namespace {

constexpr double kMargin = 10;    // round the drawing of a board
constexpr double kFooter = 7;     // the line below it

double mm(core::Coord value) { return static_cast<double>(value) / 1e6; }

// Letters of a height given in millimetres, whatever the device.
void letters(QPainter& painter, const QRectF& box, int flags, const QString& text, double height) {
    painter.save();
    QFont font = Appearance::font(100);
    painter.setFont(font);
    const double scale = height / 100;
    painter.translate(box.topLeft());
    painter.scale(scale, scale);
    painter.drawText(QRectF(0, 0, box.width() / scale, box.height() / scale), flags, text);
    painter.restore();
}

io::DrawingStyle sheetStyle(PaperOptions::Colours colours) {
    io::DrawingStyle style = Appearance::style();
    if (colours == PaperOptions::Colours::Screen) return style;
    // Lines meant for a dark sheet cannot be seen on white paper.
    if (QColor(QString::fromStdString(style.paper)).lightness() < 128) {
        const std::string font = style.font;
        style = io::drawingStyle("ctrlboard");
        style.font = font;
    }
    style.paper = "#ffffff";
    if (colours == PaperOptions::Colours::Black) {
        for (std::string* colour : {&style.wire, &style.symbol, &style.text, &style.pinNumber, &style.pin, &style.reference, &style.power, &style.labelText,
                                    &style.frame, &style.bus}) {
            *colour = "#000000";
        }
        for (std::string* colour : {&style.value, &style.pinName, &style.junction, &style.noConnect, &style.sheet, &style.notes, &style.netName, &style.hierLabel}) {
            if (!colour->empty()) *colour = "#000000";
        }
        style.symbolFill = style.label = "#ffffff";
        style.tintByKind = false;
    }
    return style;
}

// The board in the colours of the paper.
struct Inks {
    QColor ground, outline, silk, silkBack, pad, faint;
};

Inks inksOf(const io::DrawingStyle& style, PaperOptions::Colours colours) {
    const auto of = [](const std::string& hex) { return QColor(QString::fromStdString(hex)); };
    if (colours == PaperOptions::Colours::Screen) return {of(style.board), of(style.outline), of(style.silk), of(style.silkBack), of(style.throughPad), of(style.fab)};
    if (colours == PaperOptions::Colours::Black) return {Qt::white, Qt::black, Qt::black, QColor(0x99, 0x99, 0x99), Qt::black, QColor(0xd0, 0xd0, 0xd0)};
    return {Qt::white, Qt::black, QColor(0x22, 0x26, 0x2c), QColor(0x9a, 0xa0, 0xa8), of(style.throughPad).darker(115), QColor(0xd4, 0xd7, 0xdc)};
}

}  // namespace

std::vector<std::pair<QString, QString>> Paper::boardPages(const core::Board& board) {
    std::vector<std::pair<QString, QString>> pages = {{QStringLiteral("all"), QObject::tr("All layers together")},
                                                      {QStringLiteral("assembly-front"), QObject::tr("Assembly drawing, front")},
                                                      {QStringLiteral("assembly-back"), QObject::tr("Assembly drawing, back")}};
    const auto layer = [&](const QString& name) {
        QString key = name;
        pages.push_back({key.replace(QLatin1Char('.'), QLatin1Char('_')), name});
    };
    for (int i = 0; i < board.copperLayers; ++i) layer(QString::fromStdString(board.layerName(i)));
    for (const char* name : {"F.SilkS", "B.SilkS", "F.Mask", "B.Mask", "F.Paste", "B.Paste", "Edge.Cuts"}) layer(QString::fromLatin1(name));
    return pages;
}

Paper::Paper(const core::Board& board, const PaperOptions& options) : m_board(board), m_options(options), m_style(Appearance::style()) {
    // The sheets first, in their order, as in the tree of the project.
    const core::Schematic& root = m_board.schematic;
    if (options.sheets && !root.empty()) {
        const io::DrawingStyle style = sheetStyle(options.colours);
        const std::vector<std::vector<int>> paths = core::sheetPaths(root);
        const auto globals = core::globalNameSheets(root);
        int number = 0;
        for (const std::vector<int>& path : paths) {
            const core::Schematic* sheet = root.sheetAt(path);
            ++number;
            if (!sheet || (options.onlySheet && path != *options.onlySheet)) continue;
            Page page;
            page.svg = io::renderSchematicSvg(*sheet, style, m_board.name, number, static_cast<int>(paths.size()), &globals);
            const core::Schematic* above = path.empty() ? nullptr : root.sheetAt(std::vector<int>(path.begin(), path.end() - 1));
            const QString name = above ? QString::fromStdString(above->boxes[static_cast<std::size_t>(path.back())].name) : QString::fromStdString(m_board.name);
            page.title = QObject::tr("Sheet %1: %2").arg(number).arg(name);
            const QSvgRenderer renderer(QByteArray::fromStdString(page.svg));
            if (!renderer.isValid()) continue;
            page.natural = renderer.viewBoxF().isValid() ? renderer.viewBoxF().size() : QSizeF(renderer.defaultSize());
            m_pages.push_back(std::move(page));
        }
    }
    // Then the board, when there is one. Its room is that of its outline; without one, of its copper.
    bool any = false;
    const auto include = [&](double x, double y) {
        m_left = any ? std::min(m_left, x) : x, m_right = any ? std::max(m_right, x) : x;
        m_bottom = any ? std::min(m_bottom, y) : y, m_top = any ? std::max(m_top, y) : y;
        any = true;
    };
    for (core::Point p : m_board.outline) include(mm(p.x), mm(p.y));
    m_size = {m_right - m_left, m_top - m_bottom};
    // Connectors may stand over the edge.
    for (const core::Footprint& part : m_board.footprints) {
        if (part.pads.empty()) continue;
        const core::PadBox box = core::padBounds(part);
        include(mm(box.left), mm(box.bottom)), include(mm(box.right), mm(box.top));
    }
    // And so may the drawings of the parts: an antenna, the shell of a connector.
    const std::vector<core::PlacedGraphic> drawings = core::placedGraphics(m_board);
    for (const core::PlacedGraphic& placed : drawings) {
        const core::FootprintGraphic& g = *placed.graphic;
        if (placed.footprint < 0 || g.kind == core::FootprintGraphic::Kind::Text || (g.layer != core::DrawLayer::Silkscreen && g.layer != core::DrawLayer::Fabrication)) continue;
        const double grow = g.kind == core::FootprintGraphic::Kind::Circle ? mm(g.radius) : mm(g.width) / 2;
        for (core::Point p : placed.points) include(mm(p.x) - grow, mm(p.y) - grow), include(mm(p.x) + grow, mm(p.y) + grow);
    }
    if (m_size.isEmpty()) m_size = {m_right - m_left, m_top - m_bottom};
    if (!any || m_right - m_left < 0.1 || m_top - m_bottom < 0.1) return;
    if (m_board.footprints.empty() && m_board.tracks.empty() && m_board.outline.size() < 3) return;
    for (const auto& [key, name] : boardPages(m_board)) {
        if (!options.board.contains(key)) continue;
        // A side without parts has no assembly drawing, a layer with nothing on it no page.
        if (key.startsWith(QStringLiteral("assembly"))) {
            const core::Side side = key.endsWith(QStringLiteral("back")) ? core::Side::Back : core::Side::Front;
            if (std::none_of(m_board.footprints.begin(), m_board.footprints.end(), [&](const core::Footprint& part) { return part.side == side && !part.pads.empty(); })) continue;
        } else if (key != QStringLiteral("all") && made(key).empty()) {
            continue;
        }
        Page page;
        page.key = key;
        page.title = name;
        page.natural = {m_right - m_left, m_top - m_bottom};
        m_pages.push_back(std::move(page));
    }
}

const io::GerberImage& Paper::made(const QString& layer) const {
    const auto had = m_images.find(layer);
    if (had != m_images.end()) return had->second;
    if (m_files.empty()) {
        try {
            m_files = io::fabricationFiles(m_board, "board");
        } catch (const std::exception&) {
            // What the maker's files cannot be made of is told where they are made; here the page stays empty.
        }
        m_files.emplace("board", "");
    }
    const auto file = m_files.find("board-" + layer.toStdString() + ".gbr");
    return m_images[layer] = file == m_files.end() ? io::GerberImage{} : io::readGerber(file->second);
}

QSizeF Paper::size(int index) const {
    const Page& page = m_pages[static_cast<std::size_t>(index)];
    if (page.key.isEmpty() && m_options.page == PaperOptions::Page::Drawn) return page.natural;
    const QPageSize::PageSizeId id = m_options.page == PaperOptions::Page::A3 ? QPageSize::A3 : m_options.page == PaperOptions::Page::Letter ? QPageSize::Letter : QPageSize::A4;
    const QSizeF upright = QPageSize(id).size(QPageSize::Millimeter);
    return page.natural.width() > page.natural.height() ? upright.transposed() : upright;
}

double Paper::scaleOf(int index, QSizeF room) const {
    const Page& page = m_pages[static_cast<std::size_t>(index)];
    if (page.key.isEmpty()) return 0;
    const double most = std::min(room.width() / page.natural.width(), (room.height() - kFooter) / page.natural.height());
    return m_options.scale > 0 ? std::min(m_options.scale, most) : most;
}

void Paper::paint(QPainter& painter, int index, QSizeF paper, double margin) const {
    const Page& page = m_pages[static_cast<std::size_t>(index)];
    painter.setRenderHint(QPainter::Antialiasing);
    if (page.key.isEmpty()) {
        // As large as the page allows, in its proportions, in the middle.
        QSvgRenderer renderer(QByteArray::fromStdString(page.svg));
        const double scale = std::min(paper.width() / page.natural.width(), paper.height() / page.natural.height());
        const QSizeF drawn = page.natural * scale;
        renderer.render(&painter, QRectF(QPointF((paper.width() - drawn.width()) / 2, (paper.height() - drawn.height()) / 2), drawn));
        return;
    }
    const QRectF room(margin, margin, paper.width() - 2 * margin, paper.height() - 2 * margin);
    const double scale = scaleOf(index, room.size());
    const bool back = page.key.startsWith(QStringLiteral("B_")) || page.key == QStringLiteral("assembly-back");
    const bool mirrored = back && m_options.mirrorBack;
    painter.save();
    painter.translate(room.center().x(), room.top() + (room.height() - kFooter) / 2);
    painter.scale(mirrored ? -scale : scale, -scale);   // millimetres of the board, Y up
    painter.translate(-(m_left + m_right) / 2, -(m_bottom + m_top) / 2);
    paintBoard(painter, page);
    painter.restore();
    // What it is, how large and of when.
    const auto ratio = [](double value) {
        const QLocale locale;
        const auto short2 = [&](double number) {
            QString text = locale.toString(number, 'f', 2);
            while (text.endsWith(QLatin1Char('0'))) text.chop(1);
            if (!text.isEmpty() && !text.back().isDigit()) text.chop(1);
            return text;
        };
        return value >= 1 ? short2(value) + QStringLiteral(":1") : QStringLiteral("1:") + short2(1 / value);
    };
    const QRectF foot(room.left(), room.bottom() - kFooter + 2, room.width(), kFooter - 2);
    painter.setPen(Qt::black);
    letters(painter, foot, Qt::AlignLeft | Qt::AlignVCenter,
            QString::fromStdString(m_board.name) + QStringLiteral(" \u2013 ") + page.title + (mirrored ? QStringLiteral(" (") + QObject::tr("seen from the back") + QLatin1Char(')') : QString()), 3);
    letters(painter, foot, Qt::AlignRight | Qt::AlignVCenter,
            QStringLiteral("%1 x %2 mm   %3   %4").arg(m_size.width(), 0, 'f', 2).arg(m_size.height(), 0, 'f', 2).arg(ratio(scale), QLocale().toString(QDate::currentDate(), QLocale::ShortFormat)), 3);
}

void Paper::paintBoard(QPainter& painter, const Page& page) const {
    const Inks inks = inksOf(m_style, m_options.colours);
    const auto at = [](core::Point p) { return QPointF(mm(p.x), mm(p.y)); };
    const auto place = [](core::Vec2 p) { return QPointF(p.x / 1e6, p.y / 1e6); };
    const auto polygon = [&](const std::vector<core::Point>& points) {
        QPolygonF area;
        for (core::Point p : points) area << at(p);
        return area;
    };
    const auto layerInk = [&](int layer) {
        if (m_options.colours == PaperOptions::Colours::Black) return QColor(Qt::black);
        const QColor colour(QString::fromStdString(m_style.layer(layer, m_board.copperLayers)));
        // A light colour chosen for a dark canvas is made darker for paper.
        return m_options.colours == PaperOptions::Colours::White && colour.lightness() > 150 ? colour.darker(130) : colour;
    };
    const auto shape = [&](const core::Shape& s, const QColor& colour) {
        if (s.kind == core::Shape::Kind::Polygon) {
            QPolygonF area;
            for (core::Vec2 p : s.points) area << place(p);
            painter.setPen(Qt::NoPen);
            painter.setBrush(colour);
            painter.drawPolygon(area);
        } else if (s.kind == core::Shape::Kind::Rect) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(colour);
            painter.drawRoundedRect(QRectF(place(s.a), place(s.b)).normalized(), s.r / 1e6, s.r / 1e6);
        } else {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(colour, 2 * s.r / 1e6, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(place(s.a), place(s.b) + (s.a.x == s.b.x && s.a.y == s.b.y ? QPointF(1e-4, 0) : QPointF()));
        }
    };
    // As the maker gets it: what is drawn clear takes away what was there.
    const auto image = [&](const io::GerberImage& picture, const QColor& colour) {
        painter.setPen(Qt::NoPen);
        for (const io::GerberImage::Region& region : picture.regions) {
            painter.setBrush(region.clear ? inks.ground : colour);
            painter.drawPolygon(polygon(region.corners));
        }
        painter.setBrush(Qt::NoBrush);
        for (const io::GerberImage::Stroke& stroke : picture.strokes) {
            painter.setPen(QPen(stroke.clear ? inks.ground : colour, mm(stroke.width), Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(at(stroke.a), at(stroke.b));
        }
        painter.setPen(Qt::NoPen);
        for (const io::GerberImage::Flash& flash : picture.flashes) {
            painter.setBrush(flash.clear ? inks.ground : colour);
            const double w = mm(flash.width), h = mm(flash.height);
            const QRectF box(at(flash.at) - QPointF(w / 2, h / 2), QSizeF(w, h));
            const double round = flash.kind == io::GerberImage::Flash::Kind::Rect ? 0 : std::min(w, h) / 2;
            painter.drawRoundedRect(box, round, round);
        }
    };
    const auto outline = [&](double width) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(inks.outline, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (m_board.outline.size() >= 3) painter.drawPolygon(polygon(m_board.outline));
        for (const auto& cutout : m_board.cutouts) painter.drawPolygon(polygon(cutout));
    };
    const auto holes = [&] {
        // White, so that they can be drilled by the drawing.
        const auto hole = [&](QPointF a, QPointF b, double width) {
            if (width <= 0) return;
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(inks.ground, width, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(a, a == b ? b + QPointF(1e-4, 0) : b);
        };
        for (const core::Via& via : m_board.vias) hole(at(via.position), at(via.position), mm(via.drill));
        for (const core::Footprint& part : m_board.footprints) {
            for (const core::Pad& pad : part.pads) {
                if (pad.drill <= 0) continue;
                const core::PadHole drilled = core::padHole(part, pad);
                hole(at(drilled.a), at(drilled.b), mm(drilled.width));
                if (pad.type == core::PadType::Mechanical) {   // no copper round it: its edge
                    painter.setPen(QPen(inks.outline, 0.05));
                    painter.drawEllipse(at(core::padPosition(part, pad)), mm(drilled.width) / 2, mm(drilled.width) / 2);
                }
            }
        }
    };

    if (m_board.outline.size() >= 3) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(inks.ground);
        painter.drawPolygon(polygon(m_board.outline));
    }

    if (page.key == QStringLiteral("all")) {
        const std::vector<core::CopperItem> copper = core::collectCopper(m_board);
        image(made(QStringLiteral("B_SilkS")), inks.silkBack);
        // From the back to the front, the pours pale so that what lies under them is seen.
        for (int layer = m_board.copperLayers - 1; layer >= 0; --layer) {
            const bool black = m_options.colours == PaperOptions::Colours::Black;
            // Without colours the sides are told apart by the grey.
            const int grey = m_board.copperLayers > 1 ? 40 + 140 * layer / (m_board.copperLayers - 1) : 40;
            const QColor ink = black ? QColor(grey, grey, grey) : layerInk(layer);
            QColor pale = ink;
            pale.setAlphaF(0.25F);
            for (const core::Zone& zone : m_board.zones) {
                if (zone.layer != layer || zone.fill.empty()) continue;
                if (!zone.filled.empty()) {
                    QPainterPath area;
                    area.setFillRule(Qt::OddEvenFill);
                    for (const auto& ring : zone.filled) {
                        area.addPolygon(polygon(ring));
                        area.closeSubpath();
                    }
                    painter.fillPath(area, pale);
                } else {
                    const QColor solid((ink.red() + 3 * inks.ground.red()) / 4, (ink.green() + 3 * inks.ground.green()) / 4, (ink.blue() + 3 * inks.ground.blue()) / 4);
                    painter.setPen(QPen(solid, mm(zone.minWidth), Qt::SolidLine, Qt::RoundCap));
                    for (const auto& [a, b] : zone.fill) painter.drawLine(at(a), at(b));
                }
            }
            for (const core::CopperItem& item : copper) {
                if (item.layer == layer && item.kind != core::CopperItem::Kind::Zone && item.kind != core::CopperItem::Kind::Via) shape(item.shape, ink);
            }
        }
        for (const core::CopperItem& item : copper) {
            if (item.layer < 0 || item.kind == core::CopperItem::Kind::Via) {
                shape(item.shape, m_options.colours == PaperOptions::Colours::Black ? QColor(0x55, 0x55, 0x55)
                                  : item.kind == core::CopperItem::Kind::Via        ? QColor(QString::fromStdString(m_style.via)).darker(m_options.colours == PaperOptions::Colours::White ? 120 : 100)
                                                                                    : inks.pad);
            }
        }
        holes();
        image(made(QStringLiteral("F_SilkS")), inks.silk);
        outline(0.15);
        return;
    }

    if (page.key.startsWith(QStringLiteral("assembly"))) {
        // Where each part goes: its pads pale, its shape, its reference in the middle.
        const bool back = page.key.endsWith(QStringLiteral("back"));
        const bool mirrored = back && m_options.mirrorBack;
        outline(0.15);
        const std::vector<core::PlacedGraphic> drawings = core::placedGraphics(m_board);
        for (int index = 0; index < static_cast<int>(m_board.footprints.size()); ++index) {
            const core::Footprint& part = m_board.footprints[static_cast<std::size_t>(index)];
            if ((part.side == core::Side::Back) != back || part.pads.empty()) continue;
            for (const core::Pad& pad : part.pads) {
                if (pad.type != core::PadType::Mechanical) shape(core::padShape(part, pad), inks.faint);
            }
            const core::PadBox pads = core::padBounds(part);
            QRectF body(QPointF(mm(pads.left), mm(pads.bottom)), QPointF(mm(pads.right), mm(pads.top)));
            // The outline of its body from the fabrication layer, else from the silkscreen.
            const QColor ink = part.doNotPlace ? QColor(0x99, 0x99, 0x99) : inks.outline;
            painter.setPen(QPen(ink, 0.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            for (const core::DrawLayer wanted : {core::DrawLayer::Fabrication, core::DrawLayer::Silkscreen}) {
                bool drawn = false;
                for (const core::PlacedGraphic& placed : drawings) {
                    if (placed.footprint != index || placed.graphic->layer != wanted || placed.back != back || placed.points.empty()) continue;
                    const core::FootprintGraphic& g = *placed.graphic;
                    if (g.kind == core::FootprintGraphic::Kind::Text) continue;
                    if (g.kind == core::FootprintGraphic::Kind::Circle) {
                        painter.drawEllipse(at(placed.points[0]), mm(g.radius), mm(g.radius));
                        body |= QRectF(at(placed.points[0]) - QPointF(mm(g.radius), mm(g.radius)), QSizeF(2 * mm(g.radius), 2 * mm(g.radius)));
                    } else {
                        const QPolygonF line = polygon(placed.points);
                        if (g.kind == core::FootprintGraphic::Kind::Polygon) painter.drawPolygon(line);
                        else painter.drawPolyline(line);
                        body |= line.boundingRect();
                    }
                    drawn = true;
                }
                if (drawn) break;
                if (wanted == core::DrawLayer::Silkscreen) painter.drawRect(body);
            }
            if (part.doNotPlace) {
                painter.drawLine(body.topLeft(), body.bottomRight());
                painter.drawLine(body.topRight(), body.bottomLeft());
            }
            if (part.reference.empty()) continue;
            // As large as the part has room for, along its longer side, readable from the front of the paper.
            const QString name = QString::fromStdString(part.reference);
            const bool upright = body.height() > body.width() * 1.2;
            const double along = upright ? body.height() : body.width(), across = upright ? body.width() : body.height();
            const double height = std::clamp(std::min(across * 0.8, along / (0.62 * static_cast<double>(name.size()))), 0.4, 2.5);
            painter.save();
            painter.translate(body.center());
            painter.scale(mirrored ? -1 : 1, -1);
            if (upright) painter.rotate(-90);
            painter.setPen(ink);
            letters(painter, QRectF(-20, -height, 40, 2 * height), Qt::AlignCenter, name, height);
            painter.restore();
        }
        return;
    }

    // One layer as it is made.
    const bool copper = page.key.endsWith(QStringLiteral("_Cu"));
    QColor ink = inks.silk;
    if (copper) {
        QString name = page.key;
        ink = layerInk(m_board.findLayer(name.replace(QLatin1Char('_'), QLatin1Char('.')).toStdString()));
    } else if (page.key.startsWith(QStringLiteral("B_")) && m_options.colours == PaperOptions::Colours::Screen) {
        ink = inks.silkBack;
    }
    image(made(page.key), page.key == QStringLiteral("Edge_Cuts") ? inks.outline : ink);
    if (copper) holes();
    if (page.key != QStringLiteral("Edge_Cuts")) outline(0.1);
}

bool Paper::writePdf(const QString& path, QString* error) const {
    if (m_pages.empty()) {
        if (error) *error = QObject::tr("There is nothing to put on a page.");
        return false;
    }
    QPdfWriter writer(path);
    writer.setTitle(QString::fromStdString(m_board.name));
    writer.setCreator(QStringLiteral("ctrlBOARD"));
    writer.setResolution(600);
    QPainter painter;
    for (int i = 0; i < count(); ++i) {
        const QSizeF paper = size(i);
        // The size is given upright and turned: a viewer shows a wide page as wide.
        const bool wide = paper.width() > paper.height();
        writer.setPageLayout(QPageLayout(QPageSize(wide ? paper.transposed() : paper, QPageSize::Millimeter), wide ? QPageLayout::Landscape : QPageLayout::Portrait,
                                         QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter));
        if (i > 0) {
            writer.newPage();
        } else if (!painter.begin(&writer)) {
            if (error) *error = QObject::tr("The file cannot be written: %1").arg(path);
            return false;
        }
        painter.save();
        painter.scale(writer.resolution() / 25.4, writer.resolution() / 25.4);
        paint(painter, i, paper, kMargin);
        painter.restore();
    }
    return painter.end();
}

int Paper::print(QPrinter& printer) const {
    QPainter painter;
    int printed = 0;
    for (int i = 0; i < count(); ++i) {
        const QSizeF natural = m_pages[static_cast<std::size_t>(i)].natural;
        printer.setPageOrientation(natural.width() > natural.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
        if (i > 0) {
            printer.newPage();
        } else if (!painter.begin(&printer)) {
            return 0;
        }
        const QRectF page = printer.pageRect(QPrinter::Millimeter);
        painter.save();
        painter.scale(printer.resolution() / 25.4, printer.resolution() / 25.4);
        paint(painter, i, page.size(), 3);   // the printer keeps the margins of its paper itself
        painter.restore();
        ++printed;
    }
    if (printed > 0) painter.end();
    return printed;
}

// One page, whole, on a grey table.
class PaperPicture : public QWidget {
public:
    explicit PaperPicture(QWidget* parent) : QWidget(parent) { setMinimumSize(420, 380); }
    void show(const Paper* paper, int page) {
        m_paper = paper;
        m_page = page;
        m_drawn = {};
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(0x5b, 0x60, 0x68));
        if (!m_paper || m_page < 0 || m_page >= m_paper->count()) return;
        const QSizeF paper = m_paper->size(m_page);
        const double scale = std::min((width() - 24) / paper.width(), (height() - 24) / paper.height());
        const QSizeF drawn = paper * scale;
        if (m_drawn.isNull()) {
            m_drawn = QPixmap((drawn * devicePixelRatioF()).toSize().expandedTo(QSize(1, 1)));
            m_drawn.setDevicePixelRatio(devicePixelRatioF());
            m_drawn.fill(Qt::white);
            QPainter page(&m_drawn);
            page.scale(scale, scale);
            m_paper->paint(page, m_page, paper, kMargin);
        }
        painter.drawPixmap(QPointF((width() - drawn.width()) / 2, (height() - drawn.height()) / 2), m_drawn);
    }
    void resizeEvent(QResizeEvent*) override { m_drawn = {}; }

private:
    const Paper* m_paper = nullptr;
    int m_page = 0;
    QPixmap m_drawn;
};

PaperDialog::PaperDialog(const core::Board& board, std::vector<int> sheet, QString path, QWidget* parent)
    : QDialog(parent), m_board(board), m_sheet(std::move(sheet)), m_path(std::move(path)) {
    setObjectName(QStringLiteral("paper"));
    setWindowTitle(tr("Print and PDF"));
    QSettings stored;
    auto* row = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    row->addLayout(left);
    auto* form = new QFormLayout;
    left->addLayout(form);
    m_sheets = new QComboBox(this);
    m_sheets->setObjectName(QStringLiteral("sheets"));
    m_sheets->addItem(tr("All sheets"), 0);
    if (!m_board.schematic.children.empty()) m_sheets->addItem(tr("The sheet that is open"), 1);
    m_sheets->addItem(tr("None"), 2);
    if (m_board.schematic.empty()) {
        m_sheets->setCurrentIndex(m_sheets->count() - 1);
        m_sheets->setEnabled(false);
    }
    form->addRow(tr("Schematic"), m_sheets);
    left->addWidget(new QLabel(tr("Of the board, each on a page"), this));
    m_layers = new QListWidget(this);
    m_layers->setObjectName(QStringLiteral("boardPages"));
    const QStringList chosen = stored.value(QStringLiteral("paper/board"), PaperOptions().board).toStringList();
    const bool drawn = m_board.outline.size() >= 3 || !m_board.footprints.empty();
    for (const auto& [key, name] : Paper::boardPages(m_board)) {
        auto* item = new QListWidgetItem(name, m_layers);
        item->setData(Qt::UserRole, key);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(drawn && chosen.contains(key) ? Qt::Checked : Qt::Unchecked);
    }
    m_layers->setEnabled(drawn);
    left->addWidget(m_layers, 1);
    auto* more = new QFormLayout;
    left->addLayout(more);
    m_scale = new QComboBox(this);
    m_scale->setObjectName(QStringLiteral("scale"));
    m_scale->addItem(tr("As large as the page allows"), 0.0);
    for (double scale : {1.0, 2.0, 3.0, 5.0, 10.0}) m_scale->addItem(QStringLiteral("%1:1").arg(scale), scale);
    m_scale->setToolTip(tr("1:1 is the true size: parts can be tried on the paper. When printing, no fitting to the page may be set in the printer."));
    more->addRow(tr("Scale of the board"), m_scale);
    m_size = new QComboBox(this);
    m_size->setObjectName(QStringLiteral("page"));
    m_size->addItems({tr("Sheets in their size, board on A4"), QStringLiteral("A4"), QStringLiteral("A3"), QStringLiteral("Letter")});
    m_size->setToolTip(tr("Of the PDF; a printer uses the paper that is in it"));
    more->addRow(tr("Page"), m_size);
    m_colours = new QComboBox(this);
    m_colours->setObjectName(QStringLiteral("colours"));
    m_colours->addItems({tr("In colour on white"), tr("Black on white"), tr("As on the screen")});
    more->addRow(tr("Colours"), m_colours);
    m_mirror = new QCheckBox(tr("The back as it is seen from the back"), this);
    m_mirror->setObjectName(QStringLiteral("mirrorBack"));
    m_mirror->setChecked(stored.value(QStringLiteral("paper/mirror"), true).toBool());
    more->addRow(m_mirror);
    m_scale->setCurrentIndex(std::max(0, m_scale->findData(stored.value(QStringLiteral("paper/scale"), 0.0).toDouble())));
    m_size->setCurrentIndex(std::clamp(stored.value(QStringLiteral("paper/page"), 0).toInt(), 0, 3));
    m_colours->setCurrentIndex(std::clamp(stored.value(QStringLiteral("paper/colours"), 0).toInt(), 0, 2));

    auto* right = new QVBoxLayout;
    row->addLayout(right, 1);
    auto* turn = new QHBoxLayout;
    right->addLayout(turn);
    m_previous = new QToolButton(this);
    m_previous->setArrowType(Qt::LeftArrow);
    m_previous->setObjectName(QStringLiteral("previousPage"));
    m_next = new QToolButton(this);
    m_next->setArrowType(Qt::RightArrow);
    m_next->setObjectName(QStringLiteral("nextPage"));
    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("pageTitle"));
    m_title->setAlignment(Qt::AlignCenter);
    turn->addWidget(m_previous);
    turn->addWidget(m_title, 1);
    turn->addWidget(m_next);
    m_picture = new PaperPicture(this);
    right->addWidget(m_picture, 1);
    auto* buttons = new QHBoxLayout;
    right->addLayout(buttons);
    buttons->addStretch(1);
    m_save = new QPushButton(tr("Save PDF..."), this);
    m_save->setObjectName(QStringLiteral("savePdf"));
    m_print = new QPushButton(tr("Print..."), this);
    m_print->setObjectName(QStringLiteral("print"));
    auto* close = new QPushButton(tr("Close"), this);
    for (QPushButton* button : {m_save, m_print, close}) buttons->addWidget(button);
    connect(m_save, &QPushButton::clicked, this, &PaperDialog::savePdf);
    connect(m_print, &QPushButton::clicked, this, &PaperDialog::printIt);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_previous, &QToolButton::clicked, this, [this] { turnTo(m_page - 1); });
    connect(m_next, &QToolButton::clicked, this, [this] { turnTo(m_page + 1); });

    auto* soon = new QTimer(this);
    soon->setSingleShot(true);
    connect(soon, &QTimer::timeout, this, &PaperDialog::again);
    for (QComboBox* box : {m_sheets, m_scale, m_size, m_colours}) connect(box, &QComboBox::currentIndexChanged, soon, qOverload<>(&QTimer::start));
    connect(m_mirror, &QCheckBox::toggled, soon, qOverload<>(&QTimer::start));
    connect(m_layers, &QListWidget::itemChanged, soon, qOverload<>(&QTimer::start));
    connect(this, &QDialog::finished, this, [this] {
        QSettings kept;
        const PaperOptions now = options();
        if (m_layers->isEnabled()) kept.setValue(QStringLiteral("paper/board"), now.board);
        kept.setValue(QStringLiteral("paper/scale"), now.scale);
        kept.setValue(QStringLiteral("paper/page"), m_size->currentIndex());
        kept.setValue(QStringLiteral("paper/colours"), m_colours->currentIndex());
        kept.setValue(QStringLiteral("paper/mirror"), now.mirrorBack);
    });
    resize(1080, 700);
    soon->start();
}

PaperOptions PaperDialog::options() const {
    PaperOptions options;
    const int sheets = m_sheets->currentData().toInt();
    options.sheets = sheets != 2;
    if (sheets == 1) options.onlySheet = m_sheet;
    options.board.clear();
    for (int i = 0; i < m_layers->count(); ++i) {
        if (m_layers->item(i)->checkState() == Qt::Checked) options.board << m_layers->item(i)->data(Qt::UserRole).toString();
    }
    options.scale = m_scale->currentData().toDouble();
    options.page = static_cast<PaperOptions::Page>(m_size->currentIndex());
    options.colours = static_cast<PaperOptions::Colours>(m_colours->currentIndex());
    options.mirrorBack = m_mirror->isChecked();
    return options;
}

int PaperDialog::pages() const { return m_paper ? m_paper->count() : 0; }

void PaperDialog::again() {
    setCursor(Qt::WaitCursor);
    // The page that was shown stays, when it is still there.
    const QString shown = m_paper && m_page < m_paper->count() ? m_paper->title(m_page) : QString();
    m_picture->show(nullptr, 0);
    m_paper = std::make_unique<Paper>(m_board, options());
    int page = std::min(m_page, std::max(0, m_paper->count() - 1));
    for (int i = 0; i < m_paper->count(); ++i) {
        if (m_paper->title(i) == shown) page = i;
    }
    turnTo(page);
    unsetCursor();
}

void PaperDialog::turnTo(int page) {
    const int all = pages();
    m_page = std::clamp(page, 0, std::max(0, all - 1));
    m_picture->show(m_paper.get(), m_page);
    m_previous->setEnabled(m_page > 0);
    m_next->setEnabled(m_page + 1 < all);
    m_save->setEnabled(all > 0);
    m_print->setEnabled(all > 0);
    if (all == 0) {
        m_title->setText(tr("There is nothing to put on a page."));
        return;
    }
    QString text = tr("Page %1 of %2 – %3").arg(m_page + 1).arg(all).arg(m_paper->title(m_page));
    const QSizeF paper = m_paper->size(m_page);
    const double scale = m_paper->scaleOf(m_page, {paper.width() - 2 * kMargin, paper.height() - 2 * kMargin});
    const double wanted = options().scale;
    if (scale > 0 && wanted > 0 && scale < wanted - 1e-9) text += QStringLiteral(" – ") + tr("the scale does not fit this page");
    m_title->setText(text);
}

void PaperDialog::savePdf() {
    QString path = QFileDialog::getSaveFileName(this, tr("Save PDF"), m_path, tr("PDF (*.pdf)"));
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += QStringLiteral(".pdf");
    if (m_paper) again();
    QString error;
    if (!m_paper->writePdf(path, &error)) {
        QMessageBox::warning(this, tr("Save PDF"), error);
        return;
    }
    m_written = path;
    accept();
}

void PaperDialog::printIt() {
    again();
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(QString::fromStdString(m_board.name));
    if (m_paper->count() > 0 && m_paper->size(0).width() > m_paper->size(0).height()) printer.setPageOrientation(QPageLayout::Landscape);
    QPrintDialog dialog(&printer, this);
    dialog.setWindowTitle(tr("Print"));
    if (dialog.exec() != QDialog::Accepted) return;
    const int printed = m_paper->print(printer);
    if (printed == 0) QMessageBox::warning(this, tr("Print"), tr("The printer could not be started."));
    else m_title->setText(tr("Printed: %1 pages.").arg(printed));
}
