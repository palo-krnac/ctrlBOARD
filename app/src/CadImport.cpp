#include "CadImport.h"

#include "BoardView.h"
#include "Findings.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "ctrlboard/core/Arrange.h"
#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Geometry.h"
#include "ctrlboard/core/Zones.h"

using namespace ctrlboard;

namespace {

QPointF mm(core::Point p) { return {static_cast<double>(p.x) / 1e6, static_cast<double>(p.y) / 1e6}; }

QRectF roomOf(const std::vector<core::Point>& points) {
    if (points.empty()) return {};
    const core::OutlineSize size = core::outlineSize(points);
    return QRectF(mm(size.low), mm(size.high));
}

}  // namespace

// What was read: the outline and its openings, the lines that do not close with their ends, and the parts there are.
class CadPicture : public QWidget {
public:
    CadPicture(const core::Board& board, QWidget* parent) : QWidget(parent), m_board(board) { setMinimumSize(420, 340); }
    void show(const io::CadOutline* shapes, bool asOutline) {
        m_shapes = shapes;
        m_asOutline = asOutline;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor(0x10, 0x14, 0x1b));
        if (!m_shapes) return;
        QRectF room;
        const auto include = [&](const std::vector<core::Point>& points) {
            const QRectF own = roomOf(points).adjusted(-0.01, -0.01, 0.01, 0.01);
            room = room.isNull() ? own : room.united(own);
        };
        for (const auto& loop : m_shapes->loops) include(loop);
        for (const auto& line : m_shapes->open) include(line);
        if (room.isNull()) return;
        const double scale = std::min((width() - 40) / std::max(room.width(), 0.1), (height() - 40) / std::max(room.height(), 0.1));
        painter.translate(width() / 2.0, height() / 2.0);
        painter.scale(scale, -scale);
        painter.translate(-room.center());
        const auto pen = [&](const QColor& colour, double pixels) { painter.setPen(QPen(colour, pixels / scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); };
        // The parts, pale, to see whether they fall on the new board.
        painter.setBrush(Qt::NoBrush);
        pen(QColor(0x5a, 0x64, 0x72), 1);
        for (const core::Footprint& part : m_board.footprints) {
            if (part.pads.empty()) continue;
            const core::PadBox box = core::padBounds(part);
            painter.drawRect(QRectF(mm({box.left, box.bottom}), mm({box.right, box.top})));
        }
        const auto polygon = [](const std::vector<core::Point>& points) {
            QPolygonF shape;
            for (core::Point p : points) shape << mm(p);
            return shape;
        };
        for (std::size_t i = 0; i < m_shapes->loops.size(); ++i) {
            const QColor colour = !m_asOutline ? QColor(0x9a, 0xc4, 0xff) : i == 0 ? QColor(0xe6, 0xe0, 0x4a) : QColor(0x4a, 0xd6, 0xe6);
            pen(colour, m_asOutline && i == 0 ? 2.2 : 1.4);
            painter.setBrush(m_asOutline && i == 0 ? QColor(0xe6, 0xe0, 0x4a, 18) : QColor(Qt::transparent));
            painter.drawPolygon(polygon(m_shapes->loops[i]));
        }
        painter.setBrush(Qt::NoBrush);
        for (const auto& line : m_shapes->open) {
            pen(m_asOutline ? QColor(0xff, 0x6b, 0x6b) : QColor(0x9a, 0xc4, 0xff), 1.4);
            painter.drawPolyline(polygon(line));
            if (!m_asOutline) continue;
            for (core::Point end : {line.front(), line.back()}) painter.drawEllipse(mm(end), 4 / scale, 4 / scale);
        }
    }

private:
    const core::Board& m_board;
    const io::CadOutline* m_shapes = nullptr;
    bool m_asOutline = true;
};

CadImportDialog::CadImportDialog(const core::Board& board, io::CadDrawing drawing, const QString& name, QWidget* parent)
    : QDialog(parent), m_board(board), m_drawing(std::move(drawing)) {
    setObjectName(QStringLiteral("cadImport"));
    setWindowTitle(tr("From a CAD Drawing: %1").arg(name));
    auto* row = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    row->addLayout(left);
    auto* form = new QFormLayout;
    left->addLayout(form);
    m_target = new QComboBox(this);
    m_target->setObjectName(QStringLiteral("target"));
    m_target->addItem(tr("Outline of the board and its openings"));
    for (const BoardView::DrawRow& one : BoardView::drawRows()) {
        if (one.layer != core::DrawLayer::Edge) m_target->addItem(tr("Lines on %1").arg(BoardView::drawRowName(one)), BoardView::drawRowName(one));
    }
    form->addRow(tr("Take it as"), m_target);
    m_unit = new QComboBox(this);
    m_unit->setObjectName(QStringLiteral("unit"));
    const std::pair<QString, double> units[] = {{tr("millimetres"), 1}, {tr("centimetres"), 10}, {tr("metres"), 1000}, {tr("inches"), 25.4}, {tr("mils"), 0.0254}, {tr("feet"), 304.8}};
    if (m_drawing.unit > 0) {
        QString said = QLocale().toString(m_drawing.unit) + QStringLiteral(" mm");
        for (const auto& [title, size] : units) if (std::abs(size - m_drawing.unit) < 1e-9) said = title;
        m_unit->addItem(tr("%1, as the drawing says").arg(said), 0.0);
    }
    for (const auto& [title, size] : units) m_unit->addItem(title, size);
    m_unit->setToolTip(tr("If the size below is wrong, the drawing was made in another unit than it says"));
    form->addRow(tr("Unit of the drawing"), m_unit);
    m_place = new QComboBox(this);
    m_place->setObjectName(QStringLiteral("place"));
    m_place->addItems({tr("Lower left corner at 0, 0"), tr("Where it is in the drawing"), tr("In the middle of the board there is")});
    form->addRow(tr("Place"), m_place);
    m_join = new QDoubleSpinBox(this);
    m_join->setObjectName(QStringLiteral("join"));
    m_join->setDecimals(3);
    m_join->setRange(0.001, 5);
    m_join->setSingleStep(0.05);
    m_join->setSuffix(QStringLiteral(" mm"));
    m_join->setValue(0.01);
    m_join->setToolTip(tr("Ends of lines this near to each other are joined"));
    form->addRow(tr("Join gaps up to"), m_join);
    left->addWidget(new QLabel(tr("Layers of the drawing"), this));
    m_layers = new QListWidget(this);
    m_layers->setObjectName(QStringLiteral("cadLayers"));
    std::map<std::string, int> layers;
    for (const io::CadPiece& piece : m_drawing.pieces) ++layers[piece.layer];
    for (const auto& [layer, count] : layers) {
        auto* item = new QListWidgetItem(QStringLiteral("%1  (%2)").arg(QString::fromStdString(layer)).arg(count), m_layers);
        item->setData(Qt::UserRole, QString::fromStdString(layer));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(m_drawing.hidden.count(layer) ? Qt::Unchecked : Qt::Checked);
    }
    left->addWidget(m_layers, 1);

    auto* right = new QVBoxLayout;
    row->addLayout(right, 1);
    m_picture = new CadPicture(m_board, this);
    right->addWidget(m_picture, 1);
    m_said = new QLabel(this);
    m_said->setObjectName(QStringLiteral("said"));
    m_said->setWordWrap(true);
    m_said->setMinimumHeight(m_said->fontMetrics().lineSpacing() * 3);
    right->addWidget(m_said);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    right->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        again();   // with what was typed last
        if (m_ok->isEnabled()) accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* soon = new QTimer(this);
    soon->setSingleShot(true);
    soon->setInterval(80);
    connect(soon, &QTimer::timeout, this, &CadImportDialog::again);
    for (QComboBox* box : {m_target, m_unit, m_place}) connect(box, &QComboBox::currentIndexChanged, soon, qOverload<>(&QTimer::start));
    connect(m_join, &QDoubleSpinBox::valueChanged, soon, qOverload<>(&QTimer::start));
    connect(m_layers, &QListWidget::itemChanged, soon, qOverload<>(&QTimer::start));
    resize(980, 620);
    // Drawings are often not joined exactly: the smallest gap that gives the largest shape. (With a gap too small the
    // holes close and the outline round them does not.)
    double best = 0.01, largest = 0;
    for (const double gap : {0.01, 0.05, 0.1, 0.25, 0.5, 1.0}) {
        io::CadOptions tried = options();
        tried.join = core::fromMm(gap);
        const io::CadOutline shapes = tried.layers.empty() ? io::CadOutline{} : io::outlineOf(m_drawing, tried);
        if (shapes.loops.empty()) continue;
        const core::OutlineSize size = core::outlineSize(shapes.loops.front());
        const double box = core::toMm(size.width()) * core::toMm(size.height());
        if (box > largest * 1.05) largest = box, best = gap;
        if (shapes.open.empty()) break;
    }
    const QSignalBlocker quiet(m_join);
    m_join->setValue(best);
    again();
}

bool CadImportDialog::asOutline() const { return m_target->currentIndex() == 0; }

io::CadOptions CadImportDialog::options() const {
    io::CadOptions options;
    for (int i = 0; i < m_layers->count(); ++i) {
        if (m_layers->item(i)->checkState() == Qt::Checked) options.layers.insert(m_layers->item(i)->data(Qt::UserRole).toString().toStdString());
    }
    options.unit = m_unit->currentData().toDouble();
    options.join = core::fromMm(m_join->value());
    return options;
}

void CadImportDialog::again() {
    const io::CadOptions chosen = options();
    m_shapes = {};
    if (!chosen.layers.empty()) m_shapes = io::outlineOf(m_drawing, chosen);
    // Its place: by the box round the outline, for lines round all of them.
    std::vector<core::Point> all;
    if (asOutline() && !m_shapes.loops.empty()) {
        all = m_shapes.loops.front();
    } else {
        for (const auto& loop : m_shapes.loops) all.insert(all.end(), loop.begin(), loop.end());
        for (const auto& line : m_shapes.open) all.insert(all.end(), line.begin(), line.end());
    }
    const core::OutlineSize size = core::outlineSize(all);
    core::Point by;
    if (m_place->currentIndex() == 0) {
        by = {-size.low.x, -size.low.y};
    } else if (m_place->currentIndex() == 2 && m_board.outline.size() >= 3) {
        const core::OutlineSize there = core::outlineSize(m_board.outline);
        by = {(there.low.x + there.high.x) / 2 - (size.low.x + size.high.x) / 2, (there.low.y + there.high.y) / 2 - (size.low.y + size.high.y) / 2};
    }
    for (auto* lists : {&m_shapes.loops, &m_shapes.open}) {
        for (auto& points : *lists) for (core::Point& p : points) p = {p.x + by.x, p.y + by.y};
    }
    m_picture->show(&m_shapes, asOutline());

    const auto length = [](core::Coord value) { return QLocale().toString(core::toMm(value), 'f', 2); };
    QStringList said;
    if (all.empty()) {
        said << tr("There are no lines on the chosen layers.");
    } else if (asOutline() && m_shapes.loops.empty()) {
        said << tr("No line closes into a shape. A larger gap to join, or another layer, may help; the open ends are marked.");
    } else if (asOutline()) {
        core::Board tried;
        const int openings = io::applyOutline(tried, m_shapes);
        said << tr("The board: %1 x %2 mm, openings: %3.").arg(length(size.width()), length(size.height())).arg(openings);
        if (const int beside = static_cast<int>(m_shapes.loops.size()) - 1 - openings; beside > 0) said << tr("Shapes beside the board or inside an opening, left out: %1.").arg(beside);
        if (!m_shapes.open.empty()) said << tr("Lines that close no shape, left out: %1.").arg(m_shapes.open.size());
    } else {
        said << tr("%1 x %2 mm, closed shapes: %3, lines: %4.").arg(length(size.width()), length(size.height())).arg(m_shapes.loops.size()).arg(m_shapes.open.size());
    }
    if (m_shapes.skipped > 0) {
        QStringList kinds;
        for (const auto& [kind, count] : m_drawing.skipped) kinds << QString::fromStdString(kind);
        said << tr("Not read: %1 (%2).").arg(m_shapes.skipped).arg(kinds.join(QStringLiteral(", ")));
    }
    m_said->setText(said.join(QLatin1Char(' ')));
    m_ok->setEnabled(asOutline() ? !m_shapes.loops.empty() : !all.empty());
}

core::Board CadImportDialog::result(QString* note) const {
    core::Board board = m_board;
    if (asOutline()) {
        std::vector<core::Point> outline = m_shapes.loops.front();
        const std::string trouble = core::replaceOutline(board, outline);
        core::Board plain;
        io::applyOutline(plain, m_shapes);
        board.cutouts = plain.cutouts;
        // Lines on Edge.Cuts were an outline in the making: this one takes their place.
        std::erase_if(board.drawings, [](const core::FootprintGraphic& drawing) { return drawing.layer == core::DrawLayer::Edge && drawing.kind != core::FootprintGraphic::Kind::Text; });
        if (!trouble.empty() && note) *note = findings::inLanguage(trouble);
    } else {
        core::FootprintGraphic drawing;
        core::parseDrawLayer(m_target->currentData().toString().toStdString(), drawing.layer, drawing.back);
        drawing.width = core::fromMm(0.15);
        std::vector<core::FootprintGraphic> made;
        for (const auto& loop : m_shapes.loops) {
            drawing.kind = core::FootprintGraphic::Kind::Polygon;
            drawing.points = loop;
            made.push_back(drawing);
        }
        drawing.kind = core::FootprintGraphic::Kind::Line;
        drawing.points.clear();
        for (const auto& line : m_shapes.open) {
            for (std::size_t i = 1; i < line.size(); ++i) {
                drawing.a = line[i - 1], drawing.b = line[i];
                made.push_back(drawing);
            }
        }
        board.addGroupedDrawings(made);
    }
    if (!board.zones.empty()) core::fillZones(board);
    return board;
}
