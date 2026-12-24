#include "Shapes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "Appearance.h"
#include "BoardView.h"
#include "LengthBox.h"
#include "LibraryEditor.h"
#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Zones.h"

using namespace ctrlboard::core;

namespace shapes {
namespace {

QString tr(const char* text) { return QCoreApplication::translate("Shapes", text); }
QString text(const std::string& value) { return QString::fromStdString(value); }

LengthBox* length(QWidget* parent, const char* name, double value, double low, double high, double step = 1) {
    auto* box = new LengthBox(parent);
    box->setObjectName(QString::fromLatin1(name));
    box->setRange(low, high);
    box->setSingleStep(step);
    box->setValue(value);
    return box;
}

QDialogButtonBox* buttonsFor(QDialog& dialog) {
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return buttons;
}

// The board as it will be: its shape, and the pads of what is looked at.
class Picture : public QWidget {
public:
    explicit Picture(QWidget* parent) : QWidget(parent) { setMinimumSize(300, 240); }
    void show(const Board& board, const std::vector<Footprint>& parts, bool close = false) {
        m_outline = board.outline;
        m_cutouts = board.cutouts;
        m_parts = parts;
        m_close = close;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), Appearance::colour(Appearance::style().canvas));
        // The whole board, or closely what is looked at.
        QRectF room;
        const auto take = [&](Point p, double around) {
            const QRectF one(toMm(p.x) - around, toMm(p.y) - around, 2 * around + 0.001, 2 * around + 0.001);
            room = room.isNull() ? one : room.united(one);
        };
        if (m_close) {
            for (const Footprint& part : m_parts) for (const Pad& pad : part.pads) take(padPosition(part, pad), toMm(std::max(pad.width, pad.height)) + 2);
        } else {
            for (Point p : m_outline) take(p, 1);
        }
        if (room.isNull()) return;
        const double scale = std::min(width() / room.width(), height() / room.height()) * 0.94;
        painter.translate(width() / 2.0, height() / 2.0);
        painter.scale(scale, -scale);
        painter.translate(-room.center());
        const auto ring = [](const std::vector<Point>& points) {
            QPolygonF polygon;
            for (Point p : points) polygon << QPointF(toMm(p.x), toMm(p.y));
            return polygon;
        };
        QPainterPath board;
        board.addPolygon(ring(m_outline));
        board.closeSubpath();
        for (const std::vector<Point>& cutout : m_cutouts) {
            QPainterPath hole;
            hole.addPolygon(ring(cutout));
            hole.closeSubpath();
            board = board.subtracted(hole);
        }
        painter.setPen(QPen(BoardView::drawRowColour({DrawLayer::Edge, false, false}), 0));
        painter.setBrush(QColor(0x1d, 0x5c, 0x3a));
        painter.drawPath(board);
        painter.setPen(Qt::NoPen);
        for (const Footprint& part : m_parts) {
            for (const Pad& pad : part.pads) {
                if (pad.opposite) continue;   // under those of the front
                painter.save();
                const Point at = padPosition(part, pad);
                painter.translate(toMm(at.x), toMm(at.y));
                painter.rotate(part.rotation);
                const double w = toMm(pad.width), h = toMm(pad.height);
                painter.setBrush(QColor(0xe0, 0xb0, 0x40));
                if (pad.shape == PadShape::Circle) painter.drawEllipse(QPointF(0, 0), w / 2, w / 2);
                else painter.drawRect(QRectF(-w / 2, -h / 2, w, h));
                if (pad.drill > 0) {
                    painter.setBrush(Appearance::colour(Appearance::style().canvas));
                    painter.drawEllipse(QPointF(0, 0), toMm(pad.drill) / 2, toMm(pad.drill) / 2);
                }
                painter.restore();
            }
        }
    }

private:
    std::vector<Point> m_outline;
    std::vector<std::vector<Point>> m_cutouts;
    std::vector<Footprint> m_parts;
    bool m_close = false;
};

// The radius of the corners when the shape is a rectangle with round corners; -1 when it is not.
Coord cornerRadius(const std::vector<Point>& ring) {
    const OutlineSize size = outlineSize(ring);
    if (size.rectangle) return 0;
    Coord radius = -1;
    for (Point p : ring) if (p.y == size.low.y && (radius < 0 || p.x - size.low.x < radius)) radius = p.x - size.low.x;
    if (radius <= 0) return -1;
    std::vector<Point> same = rectangleOutline(size.low, size.high, radius);
    if (same.size() != ring.size()) return -1;
    const auto within = [](Point a, Point b) { return std::abs(a.x - b.x) <= 2 && std::abs(a.y - b.y) <= 2; };
    return std::all_of(ring.begin(), ring.end(), [&](Point p) { return std::any_of(same.begin(), same.end(), [&](Point q) { return within(p, q); }); }) ? radius : -1;
}

bool crosses(const std::vector<Point>& ring) {
    const auto side = [](Point a, Point b, Point c) {
        const double value = toMm(b.x - a.x) * toMm(c.y - a.y) - toMm(b.y - a.y) * toMm(c.x - a.x);
        return value > 1e-9 ? 1 : value < -1e-9 ? -1 : 0;
    };
    const std::size_t n = ring.size();
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue;
            const Point a = ring[i], b = ring[(i + 1) % n], c = ring[j], d = ring[(j + 1) % n];
            if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) return true;
        }
    }
    return false;
}

// Rows of a form that come and go: hidden with their labels.
void showRow(QFormLayout* form, QWidget* field, bool on) {
    field->setVisible(on);
    if (QWidget* label = form->labelForField(field)) label->setVisible(on);
}

}  // namespace

QString inWords(const std::string& trouble) {
    double needs = 0, has = 0;
    QStringList lines;
    for (const QString& line : text(trouble).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        // "J1: ..." when several connectors are spoken of.
        const qsizetype colon = line.indexOf(QStringLiteral(": The "));
        const QString before = colon > 0 ? line.left(colon + 2) : QString(), rest = colon > 0 ? line.mid(colon + 2) : line;
        QString said;
        if (std::sscanf(rest.toUtf8().constData(), "The connector needs %lf mm of a straight edge there, the edge has %lf mm", &needs, &has) == 2) {
            const auto shown = [](double mm) { return LengthBox::tableText(mm) + QLatin1Char(' ') + LengthBox::units(); };
            said = tr("The connector needs %1 of a straight edge there, the edge has %2.").arg(shown(needs), shown(has));
        } else {
            static const std::pair<const char*, const char*> known[] = {
                {"The board has no outline", QT_TRANSLATE_NOOP("Shapes", "The board has no outline.")},
                {"The board has no straight edge on that side", QT_TRANSLATE_NOOP("Shapes", "The board has no straight edge on that side.")},
                {"An edge connector has 1 to 500 contacts on a side", QT_TRANSLATE_NOOP("Shapes", "An edge connector has 1 to 500 contacts on a side.")},
                {"The fingers have no size", QT_TRANSLATE_NOOP("Shapes", "The fingers have no size.")},
                {"The fingers touch: they are wider than their pitch allows", QT_TRANSLATE_NOOP("Shapes", "The fingers touch: they are wider than their pitch allows.")},
                {"The outermost fingers stand over the side of the tab", QT_TRANSLATE_NOOP("Shapes", "The outermost fingers stand over the side of the tab.")},
                {"The tab is shorter than its fingers", QT_TRANSLATE_NOOP("Shapes", "The tab is shorter than its fingers.")},
                {"The corners of the tab are cut off too far", QT_TRANSLATE_NOOP("Shapes", "The corners of the tab are cut off too far.")},
                {"The key must stand between two contacts", QT_TRANSLATE_NOOP("Shapes", "The key must stand between two contacts.")},
                {"The key has no width", QT_TRANSLATE_NOOP("Shapes", "The key has no width.")},
                {"The key cuts into the fingers beside it", QT_TRANSLATE_NOOP("Shapes", "The key cuts into the fingers beside it.")}};
            said = rest;
            for (const auto& [english, words] : known) if (rest == QLatin1String(english)) said = tr(words);
            if (rest.endsWith(QStringLiteral(" is on the edge already"))) said = tr("%1 is on the edge already.").arg(rest.left(rest.indexOf(QLatin1Char(' '))));
            if (rest.endsWith(QStringLiteral(" is another part of the board"))) said = tr("%1 is another part of the board.").arg(rest.left(rest.indexOf(QLatin1Char(' '))));
        }
        lines << before + said;
    }
    return lines.join(QLatin1Char('\n'));
}

// ---- the outline and the cutouts ------------------------------------------------------

bool editShape(QWidget* parent, ctrlboard::mcp::Session& session, int cutout, QString* note) {
    Board& board = session.board;
    if (cutout >= static_cast<int>(board.cutouts.size())) return false;
    const std::vector<Point> before = cutout >= 0 ? board.cutouts[static_cast<std::size_t>(cutout)] : outlineWithoutTabs(board);
    const OutlineSize size = outlineSize(before);
    const Coord round = before.empty() ? 0 : cornerRadius(before);

    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("boardShape"));
    dialog.setWindowTitle(cutout >= 0 ? tr("Cutout") : tr("Size and Shape of the Board"));
    auto* columns = new QHBoxLayout;
    auto* form = new QFormLayout;
    auto* shape = new QComboBox(&dialog);
    shape->setObjectName(QStringLiteral("shape"));
    shape->addItems({tr("Rectangle"), tr("Circle"), tr("Own shape")});
    shape->setCurrentIndex(size.circle ? 1 : round >= 0 ? 0 : 2);
    const double startWidth = before.empty() ? 100 : toMm(size.width()), startHeight = before.empty() ? 80 : toMm(size.height());
    auto* width = length(&dialog, "width", startWidth, 0.1, 2000);
    auto* height = length(&dialog, "height", startHeight, 0.1, 2000);
    auto* diameter = length(&dialog, "diameter", size.circle ? startWidth : std::min(startWidth, startHeight), 0.1, 2000);
    auto* radius = length(&dialog, "radius", round > 0 ? toMm(round) : 0, 0, 1000, 0.5);
    // Where it lies: the lower left corner of a rectangle, the middle of a circle.
    auto* x = length(&dialog, "x", 0, -2000, 2000);
    auto* y = length(&dialog, "y", 0, -2000, 2000);
    auto* corners = new QTableWidget(0, 2, &dialog);
    corners->setObjectName(QStringLiteral("corners"));
    corners->setHorizontalHeaderLabels({tr("X (%1)").arg(LengthBox::units()), tr("Y (%1)").arg(LengthBox::units())});
    corners->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    corners->setMinimumHeight(170);
    const auto addCorner = [corners](int row, double cx, double cy) {
        corners->insertRow(row);
        corners->setItem(row, 0, new QTableWidgetItem(LengthBox::tableText(cx)));
        corners->setItem(row, 1, new QTableWidgetItem(LengthBox::tableText(cy)));
    };
    for (Point p : before.empty() ? rectangleOutline({0, 0}, {fromMm(100), fromMm(80)}) : before) addCorner(corners->rowCount(), toMm(p.x), toMm(p.y));
    auto* rows = new QWidget(&dialog);
    auto* rowButtons = new QHBoxLayout(rows);
    rowButtons->setContentsMargins(0, 0, 0, 0);
    auto* more = new QPushButton(tr("Add a Corner"), rows);
    more->setObjectName(QStringLiteral("addCorner"));
    auto* less = new QPushButton(tr("Remove the Corner"), rows);
    less->setObjectName(QStringLiteral("removeCorner"));
    rowButtons->addWidget(more);
    rowButtons->addWidget(less);
    form->addRow(tr("Shape"), shape);
    form->addRow(tr("Width"), width);
    form->addRow(tr("Height"), height);
    form->addRow(tr("Diameter"), diameter);
    form->addRow(tr("Radius of the corners"), radius);
    form->addRow(tr("Left edge at X"), x);
    form->addRow(tr("Lower edge at Y"), y);
    form->addRow(tr("Corners"), corners);
    form->addRow(QString(), rows);
    auto* picture = new Picture(&dialog);
    columns->addLayout(form);
    columns->addWidget(picture, 1);
    auto* trouble = new QLabel(&dialog);
    trouble->setObjectName(QStringLiteral("trouble"));
    trouble->setWordWrap(true);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addLayout(columns, 1);
    layout->addWidget(trouble);
    QDialogButtonBox* buttons = buttonsFor(dialog);
    layout->addWidget(buttons);

    const auto ring = [&]() -> std::vector<Point> {
        if (shape->currentIndex() == 1) return circleOutline({fromMm(x->value()), fromMm(y->value())}, fromMm(diameter->value() / 2));
        if (shape->currentIndex() == 0) {
            const Point low{fromMm(x->value()), fromMm(y->value())};
            return rectangleOutline(low, {low.x + fromMm(width->value()), low.y + fromMm(height->value())}, fromMm(radius->value()));
        }
        std::vector<Point> own;
        for (int row = 0; row < corners->rowCount(); ++row) {
            bool xFine = false, yFine = false;
            const double cx = LengthBox::tableValue(corners->item(row, 0) ? corners->item(row, 0)->text() : QString(), &xFine);
            const double cy = LengthBox::tableValue(corners->item(row, 1) ? corners->item(row, 1)->text() : QString(), &yFine);
            if (!xFine || !yFine) return {};
            own.push_back({fromMm(cx), fromMm(cy)});
        }
        return roundedOutline(own, fromMm(radius->value()));
    };
    std::vector<Point> made;
    std::string unfit;
    const auto refresh = [&] {
        const int kind = shape->currentIndex();
        showRow(form, width, kind == 0);
        showRow(form, height, kind == 0);
        showRow(form, diameter, kind == 1);
        showRow(form, radius, kind != 1);
        showRow(form, x, kind != 2);
        showRow(form, y, kind != 2);
        showRow(form, corners, kind == 2);
        showRow(form, rows, kind == 2);
        if (auto* label = qobject_cast<QLabel*>(form->labelForField(x))) label->setText(kind == 1 ? tr("Middle at X") : tr("Left edge at X"));
        if (auto* label = qobject_cast<QLabel*>(form->labelForField(y))) label->setText(kind == 1 ? tr("Middle at Y") : tr("Lower edge at Y"));
        made = ring();
        QString wrong;
        if (made.size() < 3) wrong = tr("The shape needs three corners at least, and every one its X and Y.");
        else if (crosses(made)) wrong = tr("The sides of the shape cross each other.");
        Board tried = board;
        unfit.clear();
        if (wrong.isEmpty()) {
            if (cutout >= 0) tried.cutouts[static_cast<std::size_t>(cutout)] = made;
            else unfit = replaceOutline(tried, made);
        }
        std::vector<Footprint> edge;
        for (const Footprint& part : tried.footprints) if (isEdgeConnector(part)) edge.push_back(part);
        picture->show(tried, edge);
        trouble->setText(!wrong.isEmpty() ? wrong : unfit.empty() ? QString() : inWords(unfit) + QLatin1Char('\n') + tr("The connector would come off the edge."));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(wrong.isEmpty());
    };
    // Another kind of shape starts where the last one is.
    const auto place = [&](int kind) {
        const Vec2 centre{static_cast<double>(size.low.x + size.high.x) / 2e6, static_cast<double>(size.low.y + size.high.y) / 2e6};
        x->setValue(kind == 1 ? centre.x : toMm(size.low.x));
        y->setValue(kind == 1 ? centre.y : toMm(size.low.y));
    };
    place(shape->currentIndex());
    QObject::connect(shape, &QComboBox::currentIndexChanged, &dialog, [&](int kind) {
        place(kind);
        refresh();
    });
    for (LengthBox* box : {width, height, diameter, radius, x, y}) QObject::connect(box, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    QObject::connect(corners, &QTableWidget::itemChanged, &dialog, refresh);
    QObject::connect(more, &QPushButton::clicked, &dialog, [&] {
        // Between the corner chosen and the next one.
        const int row = corners->currentRow() >= 0 ? corners->currentRow() : corners->rowCount() - 1, next = corners->rowCount() > 0 ? (row + 1) % corners->rowCount() : 0;
        const auto value = [&](int r, int c) { return r >= 0 && corners->item(r, c) ? LengthBox::tableValue(corners->item(r, c)->text()) : 0.0; };
        const double cx = (value(row, 0) + value(next, 0)) / 2, cy = (value(row, 1) + value(next, 1)) / 2;
        {
            const QSignalBlocker quiet(corners);
            addCorner(row + 1, cx, cy);
        }
        corners->setCurrentCell(row + 1, 0);
        refresh();
    });
    QObject::connect(less, &QPushButton::clicked, &dialog, [&] {
        if (corners->currentRow() >= 0 && corners->rowCount() > 3) corners->removeRow(corners->currentRow());
        refresh();
    });
    refresh();
    width->selectAll();
    if (dialog.exec() != QDialog::Accepted || made.size() < 3) return false;
    session.checkpoint();
    if (cutout >= 0) board.cutouts[static_cast<std::size_t>(cutout)] = made;
    else unfit = replaceOutline(board, made);
    if (note) *note = inWords(unfit);
    if (!board.zones.empty()) fillZones(board);
    session.notify();
    return true;
}

// ---- screw holes --------------------------------------------------------------------------

bool addScrewHoles(QWidget* parent, ctrlboard::mcp::Session& session, std::vector<int>& atMouse) {
    Board& board = session.board;
    QSettings settings;
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("screwHoles"));
    dialog.setWindowTitle(tr("Screw Holes"));
    auto* form = new QFormLayout;
    auto* screw = new QComboBox(&dialog);
    screw->setObjectName(QStringLiteral("screw"));
    for (const ScrewSize& one : screwSizes()) screw->addItem(QString::fromLatin1(one.name));
    screw->addItem(tr("Own size"));
    auto* hole = length(&dialog, "hole", 3.2, 0.3, 100, 0.1);
    auto* head = length(&dialog, "head", 6.4, 0.5, 200, 0.1);
    auto* kind = new QComboBox(&dialog);
    kind->setObjectName(QStringLiteral("kind"));
    kind->addItems({tr("Bare hole, no copper"), tr("With a copper ring"), tr("With a copper ring and vias in it")});
    auto* net = new QComboBox(&dialog);
    net->setObjectName(QStringLiteral("net"));
    net->addItem(tr("none"), 0);
    for (std::size_t n = 1; n < board.nets.size(); ++n) {
        if (board.nets[n].name.empty()) continue;
        net->addItem(text(board.nets[n].name), static_cast<int>(n));
        if (board.nets[n].name == "GND") net->setCurrentIndex(net->count() - 1);
    }
    auto* mouse = new QRadioButton(tr("One hole, placed with the mouse"), &dialog);
    mouse->setObjectName(QStringLiteral("atMouse"));
    auto* inCorners = new QRadioButton(tr("In the corners of the board"), &dialog);
    inCorners->setObjectName(QStringLiteral("inCorners"));
    auto* away = length(&dialog, "away", settings.value(QStringLiteral("holes/away"), 4).toDouble(), 0.2, 500, 0.5);
    form->addRow(tr("Screw"), screw);
    form->addRow(tr("Diameter of the hole"), hole);
    form->addRow(tr("Diameter of the head or washer"), head);
    form->addRow(tr("Kind"), kind);
    form->addRow(tr("Net of the ring"), net);
    form->addRow(mouse);
    form->addRow(inCorners);
    form->addRow(tr("Middle of the hole from the edges"), away);
    auto* picture = new Picture(&dialog);
    auto* columns = new QHBoxLayout;
    columns->addLayout(form);
    columns->addWidget(picture, 1);
    auto* trouble = new QLabel(&dialog);
    trouble->setObjectName(QStringLiteral("trouble"));
    trouble->setWordWrap(true);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addLayout(columns, 1);
    layout->addWidget(trouble);
    QDialogButtonBox* buttons = buttonsFor(dialog);
    layout->addWidget(buttons);

    std::vector<Footprint> made;
    const auto refresh = [&] {
        const bool own = screw->currentIndex() >= static_cast<int>(screwSizes().size());
        if (!own) {
            const ScrewSize& one = screwSizes()[static_cast<std::size_t>(screw->currentIndex())];
            const QSignalBlocker quietHole(hole), quietHead(head);
            hole->setValue(one.hole);
            head->setValue(one.head);
        }
        hole->setEnabled(own);
        head->setEnabled(own);
        net->setEnabled(kind->currentIndex() > 0);
        away->setEnabled(inCorners->isChecked());
        made.clear();
        QString wrong;
        if (head->value() < hole->value() + 0.3) wrong = tr("The head must be larger than the hole.");
        const std::vector<Point> places = inCorners->isChecked() ? cornerPlaces(board, fromMm(away->value())) : std::vector<Point>{{}};
        if (wrong.isEmpty() && places.empty()) wrong = tr("No corner of the board has room for a hole that far from its edges.");
        if (wrong.isEmpty()) {
            Board counted = board;
            for (Point at : places) {
                Footprint one = screwHole(own ? "" : screwSizes()[static_cast<std::size_t>(screw->currentIndex())].name, hole->value(), head->value(), static_cast<ScrewHole>(kind->currentIndex()));
                one.reference = freeReference(counted, "H");
                one.position = at;
                for (Pad& pad : one.pads) if (pad.type != PadType::Mechanical) pad.net = net->currentData().toInt();
                counted.footprints.push_back(one);
                made.push_back(one);
            }
        }
        Board shown;
        if (inCorners->isChecked()) shown = board;
        picture->show(shown, made, !inCorners->isChecked());
        trouble->setText(wrong);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(wrong.isEmpty());
    };
    screw->setCurrentIndex(std::clamp(settings.value(QStringLiteral("holes/screw"), 3).toInt(), 0, screw->count() - 1));
    if (screw->currentIndex() == screw->count() - 1) {
        hole->setValue(settings.value(QStringLiteral("holes/hole"), 3.2).toDouble());
        head->setValue(settings.value(QStringLiteral("holes/head"), 6.4).toDouble());
    }
    kind->setCurrentIndex(std::clamp(settings.value(QStringLiteral("holes/kind"), 0).toInt(), 0, 2));
    (settings.value(QStringLiteral("holes/corners"), true).toBool() ? inCorners : mouse)->setChecked(true);
    for (QComboBox* box : {screw, kind, net}) QObject::connect(box, &QComboBox::currentIndexChanged, &dialog, refresh);
    for (LengthBox* box : {hole, head, away}) QObject::connect(box, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    QObject::connect(mouse, &QRadioButton::toggled, &dialog, refresh);
    refresh();
    if (dialog.exec() != QDialog::Accepted || made.empty()) return false;
    settings.setValue(QStringLiteral("holes/screw"), screw->currentIndex());
    settings.setValue(QStringLiteral("holes/hole"), hole->value());
    settings.setValue(QStringLiteral("holes/head"), head->value());
    settings.setValue(QStringLiteral("holes/kind"), kind->currentIndex());
    settings.setValue(QStringLiteral("holes/corners"), inCorners->isChecked());
    settings.setValue(QStringLiteral("holes/away"), away->value());
    session.checkpoint();
    if (mouse->isChecked()) {
        // In the middle of the board until the mouse takes it.
        const OutlineSize size = outlineSize(board.outline);
        made.front().position = {(size.low.x + size.high.x) / 2, (size.low.y + size.high.y) / 2};
        atMouse.push_back(static_cast<int>(board.footprints.size()));
    }
    board.footprints.insert(board.footprints.end(), made.begin(), made.end());
    if (!board.zones.empty()) fillZones(board);
    session.notify();
    return true;
}

// ---- connectors on the edge ------------------------------------------------------------------

QString addEdgeConnector(QWidget* parent, ctrlboard::mcp::Session& session) {
    Board& board = session.board;
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("edgeConnector"));
    dialog.setWindowTitle(tr("Edge Connector"));
    auto* form = new QFormLayout;
    auto* type = new QComboBox(&dialog);
    type->setObjectName(QStringLiteral("type"));
    type->addItems({QStringLiteral("PCI Express x1"), QStringLiteral("PCI Express x4"), QStringLiteral("PCI Express x8"), QStringLiteral("PCI Express x16"), tr("Own")});
    // Those on the board or in the library that were made before can be taken again.
    std::vector<EdgeConnector> had;
    for (const auto& [name, part] : session.library) {
        EdgeConnector one;
        if (!edgeConnectorOf(part, one) || name.rfind("PCIe_x", 0) == 0) continue;
        if (const auto symbol = session.symbols.find(name); symbol != session.symbols.end()) {
            std::map<std::string, std::string> names;
            for (const SymbolPin& pin : symbol->second.pins) names[pin.number] = pin.name;
            for (int position = 1; position <= one.positions; ++position) {
                const std::string number = std::to_string(position);
                if (one.bothSides) one.names.push_back(names["A" + number]), one.names.push_back(names["B" + number]);
                else one.names.push_back(names[number]);
            }
        }
        had.push_back(one);
        type->addItem(text(name));
    }
    auto* name = new QLineEdit(&dialog);
    name->setObjectName(QStringLiteral("name"));
    auto* positions = new QSpinBox(&dialog);
    positions->setObjectName(QStringLiteral("positions"));
    positions->setRange(1, 500);
    auto* both = new QCheckBox(tr("Contacts on both sides of the board"), &dialog);
    both->setObjectName(QStringLiteral("bothSides"));
    auto* pitch = length(&dialog, "pitch", 2.54, 0.2, 50, 0.1);
    auto* fingerWidth = length(&dialog, "fingerWidth", 1.5, 0.05, 50, 0.1);
    auto* fingerLength = length(&dialog, "fingerLength", 7, 0.2, 100, 0.5);
    auto* toTip = length(&dialog, "toTip", 1, 0, 50, 0.1);
    auto* margin = length(&dialog, "margin", 1.5, 0.05, 100, 0.1);
    auto* depth = length(&dialog, "depth", 9, 0.2, 200, 0.5);
    auto* chamfer = length(&dialog, "chamfer", 0.5, 0, 50, 0.1);
    auto* keyAfter = new QSpinBox(&dialog);
    keyAfter->setObjectName(QStringLiteral("keyAfter"));
    keyAfter->setRange(0, 499);
    keyAfter->setSpecialValueText(tr("no key"));
    auto* keyWidth = length(&dialog, "keyWidth", 1, 0, 50, 0.1);
    auto* keyExtra = length(&dialog, "keyExtra", 0, 0, 100, 0.1);
    auto* side = new QComboBox(&dialog);
    side->setObjectName(QStringLiteral("side"));
    side->addItems({tr("Bottom"), tr("Top"), tr("Left"), tr("Right")});
    auto* shift = length(&dialog, "shift", 0, -1000, 1000);
    auto* reference = new QComboBox(&dialog);
    reference->setObjectName(QStringLiteral("reference"));
    auto* thickness = new QCheckBox(tr("Make the board 1.57 mm thick, as PCI Express asks"), &dialog);
    thickness->setObjectName(QStringLiteral("thickness"));
    thickness->setChecked(true);
    form->addRow(tr("Connector"), type);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Contacts on a side"), positions);
    form->addRow(both);
    form->addRow(tr("Pitch"), pitch);
    form->addRow(tr("Width of a finger"), fingerWidth);
    form->addRow(tr("Length of a finger"), fingerLength);
    form->addRow(tr("From the fingers to the end of the tab"), toTip);
    form->addRow(tr("From the last finger to the side of the tab"), margin);
    form->addRow(tr("Depth of the tab"), depth);
    form->addRow(tr("Cut corners of the tab"), chamfer);
    form->addRow(tr("Key after the contact"), keyAfter);
    form->addRow(tr("Width of the key"), keyWidth);
    form->addRow(tr("Extra room for the key"), keyExtra);
    auto* place = new QFormLayout;
    place->addRow(tr("Side of the board"), side);
    place->addRow(tr("From the middle of the side"), shift);
    place->addRow(tr("Reference"), reference);
    place->addRow(thickness);
    auto* picture = new Picture(&dialog);
    picture->setMinimumSize(420, 200);
    auto* signalTable = new QTableWidget(0, 2, &dialog);
    signalTable->setObjectName(QStringLiteral("signals"));
    signalTable->setHorizontalHeaderLabels({tr("Contact"), tr("Signal")});
    signalTable->horizontalHeader()->setStretchLastSection(true);
    signalTable->verticalHeader()->hide();
    signalTable->setMinimumHeight(150);
    auto* right = new QVBoxLayout;
    right->addWidget(picture, 2);
    right->addLayout(place);
    right->addWidget(signalTable, 1);
    auto* columns = new QHBoxLayout;
    columns->addLayout(form);
    columns->addLayout(right, 1);
    auto* trouble = new QLabel(&dialog);
    trouble->setObjectName(QStringLiteral("trouble"));
    trouble->setWordWrap(true);
    auto* advice = new QLabel(tr("Ask the maker of the board for gold on the fingers (hard gold for a card that is plugged in often) and for a bevelled edge."), &dialog);
    advice->setWordWrap(true);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addLayout(columns, 1);
    layout->addWidget(trouble);
    layout->addWidget(advice);
    QDialogButtonBox* buttons = buttonsFor(dialog);
    layout->addWidget(buttons);

    constexpr int kOwn = 4;
    EdgeConnector connector = pciExpress(1);
    Board tried;
    bool filling = false;
    const auto contact = [&](int row) {
        return connector.bothSides ? (row % 2 == 0 ? QStringLiteral("A") : QStringLiteral("B")) + QString::number(row / 2 + 1) : QString::number(row + 1);
    };
    const auto fill = [&] {
        filling = true;
        name->setText(text(connector.name));
        positions->setValue(connector.positions);
        both->setChecked(connector.bothSides);
        pitch->setValue(toMm(connector.pitch));
        fingerWidth->setValue(toMm(connector.fingerWidth));
        fingerLength->setValue(toMm(connector.fingerLength));
        toTip->setValue(toMm(connector.toTip));
        margin->setValue(toMm(connector.sideMargin));
        depth->setValue(toMm(connector.depth));
        chamfer->setValue(toMm(connector.chamfer));
        keyAfter->setValue(connector.keyAfter);
        keyWidth->setValue(toMm(connector.keyWidth));
        keyExtra->setValue(toMm(connector.keyExtra));
        filling = false;
    };
    const auto refresh = [&] {
        if (filling) return;
        const bool own = type->currentIndex() == kOwn;
        for (QWidget* field : std::initializer_list<QWidget*>{name, positions, both, pitch, fingerWidth, fingerLength, toTip, margin, depth, chamfer, keyAfter, keyWidth, keyExtra}) field->setEnabled(own);
        if (own) {
            connector.name = name->text().trimmed().toStdString();
            if (connector.positions != positions->value() || connector.bothSides != both->isChecked()) connector.shortFingers.clear();
            if (connector.bothSides != both->isChecked()) connector.names.clear();
            connector.positions = positions->value();
            connector.bothSides = both->isChecked();
            connector.pitch = fromMm(pitch->value());
            connector.fingerWidth = fromMm(fingerWidth->value());
            connector.fingerLength = fromMm(fingerLength->value());
            connector.toTip = fromMm(toTip->value());
            connector.sideMargin = fromMm(margin->value());
            connector.depth = fromMm(depth->value());
            connector.chamfer = fromMm(chamfer->value());
            connector.keyAfter = keyAfter->value();
            connector.keyWidth = fromMm(keyWidth->value());
            connector.keyExtra = keyAfter->value() > 0 ? fromMm(keyExtra->value()) : 0;
            keyWidth->setEnabled(keyAfter->value() > 0);
            keyExtra->setEnabled(keyAfter->value() > 0);
        }
        connector.names.resize(static_cast<std::size_t>(connector.positions * (connector.bothSides ? 2 : 1)));
        thickness->setVisible(connector.name.rfind("PCIe_x", 0) == 0 && std::abs(board.thickness - 1'570'000) > 130'000 && board.stackup.empty());
        {
            const QSignalBlocker quiet(signalTable);
            signalTable->setRowCount(static_cast<int>(connector.names.size()));
            for (int row = 0; row < signalTable->rowCount(); ++row) {
                auto* which = new QTableWidgetItem(contact(row));
                which->setFlags(Qt::ItemIsEnabled);
                auto* signal = new QTableWidgetItem(text(connector.names[static_cast<std::size_t>(row)]));
                if (!own) signal->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                signalTable->setItem(row, 0, which);
                signalTable->setItem(row, 1, signal);
            }
        }
        // A connector that came from the schematic and lies beside the board goes to the edge with its nets.
        {
            const QSignalBlocker quiet(reference);
            const QString was = reference->currentText();
            reference->clear();
            for (const Footprint& part : board.footprints) if (part.name == connector.name && !part.locked) reference->addItem(text(part.reference));
            reference->addItem(text(freeReference(board, "J")));
            if (const int again = reference->findText(was); again >= 0) reference->setCurrentIndex(again);
        }
        tried = board;
        QString wrong;
        if (connector.name.empty()) wrong = tr("The connector needs a name.");
        else if (own && session.library.count(connector.name) && !session.ownFootprints.count(connector.name)) wrong = tr("The library has a part of that name already.");
        else wrong = inWords(ctrlboard::core::addEdgeConnector(tried, connector, static_cast<BoardSide>(side->currentIndex()), fromMm(shift->value()), reference->currentText().toStdString()));
        std::vector<Footprint> parts;
        if (const int at = tried.findFootprint(reference->currentText().toStdString()); wrong.isEmpty() && at >= 0) parts.push_back(tried.footprints[static_cast<std::size_t>(at)]);
        picture->show(tried, parts, !parts.empty());
        trouble->setText(wrong);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(wrong.isEmpty());
    };
    const auto choose = [&](int index) {
        const int lanes[] = {1, 4, 8, 16};
        if (index < kOwn) {
            connector = pciExpress(lanes[index]);
        } else if (index > kOwn) {
            connector = had[static_cast<std::size_t>(index - kOwn - 1)];
        } else {
            // One's own starts from what was shown last.
            std::string free = "MyEdgeConnector";
            for (int n = 2; session.library.count(free); ++n) free = "MyEdgeConnector" + std::to_string(n);
            connector.name = free;
        }
        fill();
        refresh();
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, &dialog, choose);
    QObject::connect(name, &QLineEdit::textChanged, &dialog, refresh);
    for (QSpinBox* box : {positions, keyAfter}) QObject::connect(box, &QSpinBox::valueChanged, &dialog, refresh);
    for (LengthBox* box : {pitch, fingerWidth, fingerLength, toTip, margin, depth, chamfer, keyWidth, keyExtra, shift}) QObject::connect(box, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    QObject::connect(both, &QCheckBox::toggled, &dialog, refresh);
    for (QComboBox* box : {side, reference}) QObject::connect(box, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(signalTable, &QTableWidget::itemChanged, &dialog, [&](QTableWidgetItem* item) {
        if (item->column() == 1 && item->row() < static_cast<int>(connector.names.size())) connector.names[static_cast<std::size_t>(item->row())] = item->text().trimmed().toStdString();
    });
    choose(0);
    if (dialog.exec() != QDialog::Accepted) return {};
    const QString placedAs = reference->currentText();
    session.checkpoint();
    board = tried;
    if (thickness->isVisibleTo(&dialog) && thickness->isChecked()) board.thickness = 1'570'000;
    if (!board.zones.empty()) fillZones(board);
    if (type->currentIndex() == kOwn) {
        // Kept among the user's own parts, with a symbol for the schematic.
        session.library[connector.name] = edgeFootprint(connector);
        session.symbols[connector.name] = edgeSymbol(connector);
        session.ownFootprints.insert(connector.name);
        session.ownSymbols.insert(connector.name);
        const QString path = LibraryEditor::ownLibraryPath();
        QDir().mkpath(QFileInfo(path).absolutePath());
        session.saveOwnLibrary(path.toStdString());
    }
    session.notify();
    return placedAs;
}

int moveToEdge(QWidget* parent, ctrlboard::mcp::Session& session, const std::vector<int>& footprints) {
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("toEdge"));
    dialog.setWindowTitle(tr("Move to the Board Edge"));
    auto* form = new QFormLayout(&dialog);
    auto* over = length(&dialog, "over", QSettings().value(QStringLiteral("board/overEdge"), 0).toDouble(), -100, 100, 0.1);
    form->addRow(tr("Over the edge"), over);
    auto* words = new QLabel(tr("The part goes to the nearest edge of the board and turns so that the side a plug goes into looks out. "
                                "A number below zero leaves it that far inside the board."), &dialog);
    words->setWordWrap(true);
    form->addRow(words);
    form->addRow(buttonsFor(dialog));
    if (dialog.exec() != QDialog::Accepted) return -1;
    QSettings().setValue(QStringLiteral("board/overEdge"), over->value());
    Board tried = session.board;
    int moved = 0;
    for (int index : footprints) moved += putAtEdge(tried, index, fromMm(over->value())) ? 1 : 0;
    if (moved == 0) return 0;
    session.checkpoint();
    session.board = std::move(tried);
    if (!session.board.zones.empty()) fillZones(session.board);
    session.notify();
    return moved;
}

// ---- the exact size of what is drawn ------------------------------------------------------------

bool askSize(QWidget* parent, BoardView& view, const QString& typed) {
    if (view.tool() != BoardView::Tool::Draw || view.drawnPoints().empty()) return false;
    const Point from = view.drawnPoints().back(), to = view.drawingTo();
    const double dx = toMm(to.x - from.x), dy = toMm(to.y - from.y);
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("exactSize"));
    dialog.setWindowTitle(tr("Exact Size"));
    auto* form = new QFormLayout(&dialog);
    LengthBox* first = nullptr;
    LengthBox* second = nullptr;
    QDoubleSpinBox* angle = nullptr;
    const BoardView::DrawKind kind = view.drawKind();
    if (kind == BoardView::DrawKind::Rect) {
        first = length(&dialog, "width", std::abs(dx), 0, 2000);
        second = length(&dialog, "height", std::abs(dy), 0, 2000);
        form->addRow(tr("Width"), first);
        form->addRow(tr("Height"), second);
    } else if (kind == BoardView::DrawKind::Circle) {
        first = length(&dialog, "diameter", 2 * std::hypot(dx, dy), 0, 2000);
        form->addRow(tr("Diameter"), first);
    } else {
        first = length(&dialog, "length", std::hypot(dx, dy), 0, 5000);
        angle = new QDoubleSpinBox(&dialog);
        angle->setObjectName(QStringLiteral("angle"));
        angle->setRange(-360, 360);
        angle->setDecimals(2);
        angle->setSuffix(QStringLiteral("\u00b0"));
        angle->setValue(std::atan2(dy, dx) * 180 / 3.14159265358979323846);
        form->addRow(tr("Length"), first);
        form->addRow(tr("Angle"), angle);
    }
    form->addRow(buttonsFor(dialog));
    first->setFocus();
    // What was typed begins the number; the rest of it is typed on.
    QTimer::singleShot(0, first, [first, typed] {
        auto* line = first->findChild<QLineEdit*>();
        if (!line) return;
        line->selectAll();
        if (!typed.isEmpty()) line->insert(typed);
    });
    if (dialog.exec() != QDialog::Accepted) return false;
    Point next = from;
    if (kind == BoardView::DrawKind::Rect) {
        next = {from.x + fromMm(dx < 0 ? -first->value() : first->value()), from.y + fromMm(dy < 0 ? -second->value() : second->value())};
    } else if (kind == BoardView::DrawKind::Circle) {
        next.x += fromMm(first->value() / 2);
    } else {
        const double turn = angle->value() * 3.14159265358979323846 / 180;
        next = {from.x + fromMm(first->value() * std::cos(turn)), from.y + fromMm(first->value() * std::sin(turn))};
    }
    if (next == from || (kind == BoardView::DrawKind::Rect && (next.x == from.x || next.y == from.y))) return false;
    view.drawTo(next);
    return true;
}

}  // namespace shapes
