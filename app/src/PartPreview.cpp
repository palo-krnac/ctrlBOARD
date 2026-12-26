#include "PartPreview.h"

#include <algorithm>
#include <cmath>

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QSvgRenderer>

#include "Appearance.h"
#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Arrange.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/io/View3d.h"

using namespace ctrlboard;

PartPreview::PartPreview(QWidget* parent) : QWidget(parent) {
    m_symbol = new QSvgRenderer(this);
    m_footprint = new QSvgRenderer(this);
    setMinimumHeight(150);
    setToolTip(tr("3D: drag to turn, right button to move, wheel to zoom, double click to reset"));
}

void PartPreview::show(const core::SymbolDef* symbol, const core::Footprint* footprint, std::shared_ptr<const core::Mesh3> model) {
    m_hasSymbol = m_hasFootprint = m_noModel = false;
    // The same part shown again (its model was moved or turned in the editor) keeps the view it is looked at from.
    const bool sameAgain = m_scene && footprint && footprint->name == m_shownName;
    m_shownName = footprint ? footprint->name : std::string();
    m_scene.reset();
    m_solid = QPixmap();
    m_solid = QPixmap();
    if (symbol) {
        // The symbol alone on a sheet without a frame.
        core::Schematic sheet;
        sheet.frame = core::builtinFrame("None");
        sheet.sheet.paper = "auto";
        // A part of several units (a processor with its ports, a quad gate) shows its first: the units
        // lie over each other otherwise.
        core::SchSymbol placed;
        if (symbol->units > 1) {
            placed = core::makeSchSymbol(sheet, *symbol, 1);
        } else {
            placed.symbol = *symbol;
        }
        placed.reference = symbol->prefix + "?";
        placed.value = symbol->value;
        sheet.symbols.push_back(placed);
        m_hasSymbol = m_symbol->load(QByteArray::fromStdString(io::renderSchematicSvg(sheet, Appearance::style(), "", 1, 1)));
        if (m_hasSymbol) {
            // Only the symbol with its texts, not the sheet around it.
            QRectF area = m_symbol->boundsOnElement(QStringLiteral("symbols"));
            const QRectF texts = m_symbol->boundsOnElement(QStringLiteral("texts"));
            if (texts.isValid()) {
                area = area.united(texts);
            }
            m_symbolArea = area.isValid() && area.width() > 0 && area.height() > 0 ? area.adjusted(-2, -2, 2, 2) : m_symbol->viewBoxF();
        }
    }
    if (footprint) {
        core::Board board;
        core::Footprint placed = *footprint;
        placed.position = {0, 0};
        placed.rotation = 0;
        placed.side = core::Side::Front;
        placed.reference = "REF";
        if (!placed.model) {
            placed.model = std::move(model);
        }
        for (core::Pad& pad : placed.pads) {
            pad.net = 0;
        }
        board.footprints.push_back(placed);
        io::SvgOptions options;
        options.style = Appearance::style();
        options.airwires = false;
        options.references = false;
        m_hasFootprint = m_footprint->load(QByteArray::fromStdString(io::renderSvg(board, options)));

        // In 3D the part stands on a piece of board a little larger than itself.
        if (placed.model) {
            const core::PadBox box = core::padBounds(placed);
            const core::Coord minX = box.left, maxX = box.right, minY = box.bottom, maxY = box.top;
            const core::Coord rim = core::fromMm(1.5);
            board.outline = {{minX - rim, minY - rim}, {maxX + rim, minY - rim}, {maxX + rim, maxY + rim}, {minX - rim, maxY + rim}};
            // An enclosure shows the board it is made for.
            if (const std::vector<core::Point> drawn = core::isEnclosure(placed) ? core::boardOf(placed) : std::vector<core::Point>{}; !drawn.empty()) board.outline = drawn;
            io::SceneOptions sceneOptions;
            sceneOptions.style = Appearance::style();
            sceneOptions.dimensions = sceneOptions.labels = false;
            m_scene = std::make_shared<io::Scene>(io::buildScene(board, sceneOptions));
            if (sameAgain) renderSolid(true);
            else resetView();
        } else {
            m_noModel = true;
        }
    }
    update();
}

QRectF PartPreview::pane(int index) const {
    const double third = width() / 3.0;
    return QRectF(index * third + 2, 2, third - 4, height() - 4);
}

QRectF PartPreview::room(int index) const { return pane(index).adjusted(8, 22, -8, -8); }

void PartPreview::resetView() {
    m_yaw = -35;
    m_pitch = 40;
    m_zoom = 1;
    m_shift = {};
    renderSolid(true);
}

// The part as the camera stands now, in the size of its pane. While it is being turned the picture is
// drawn coarse, so it follows the hand; let go, it is drawn fine.
void PartPreview::renderSolid(bool fine) {
    if (!m_scene) return;
    const QRectF area = room(2);
    const int w = std::max(60, static_cast<int>(area.width())), h = std::max(60, static_cast<int>(area.height()));
    io::Camera camera = io::fitCamera(*m_scene, w, h, m_yaw, m_pitch);
    camera.scale *= m_zoom;
    if (!m_shift.isNull()) {
        const double depth = camera.project(camera.target).z;
        camera.target = camera.pointAt(w / 2.0 - m_shift.x(), h / 2.0 - m_shift.y(), depth);
    }
    const io::Frame frame = io::render(*m_scene, camera, 0x1b2028, fine ? 2 : 1);
    QImage image(frame.rgb.data(), frame.width, frame.height, frame.width * 3, QImage::Format_RGB888);
    m_solid = QPixmap::fromImage(image.copy());
    update();
}

void PartPreview::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    renderSolid(true);
}

void PartPreview::mousePressEvent(QMouseEvent* event) {
    if (!m_scene || !pane(2).contains(event->position())) return QWidget::mousePressEvent(event);
    m_dragging = event->button() == Qt::LeftButton ? 1 : 2;
    m_last = event->pos();
    setCursor(m_dragging == 1 ? Qt::ClosedHandCursor : Qt::SizeAllCursor);
}

void PartPreview::mouseMoveEvent(QMouseEvent* event) {
    if (!m_dragging) return QWidget::mouseMoveEvent(event);
    const QPoint by = event->pos() - m_last;
    m_last = event->pos();
    if (m_dragging == 1) {
        m_yaw += (std::abs(m_pitch) > 90 ? -1 : 1) * by.x() * 0.6;   // upside down the picture still follows the hand
        m_pitch = std::remainder(m_pitch + by.y() * 0.6, 360.0);   // from below too: the pads are there
    } else {
        m_shift += by;
    }
    renderSolid(false);
}

void PartPreview::mouseReleaseEvent(QMouseEvent* event) {
    if (!m_dragging) return QWidget::mouseReleaseEvent(event);
    m_dragging = 0;
    unsetCursor();
    renderSolid(true);
}

void PartPreview::mouseDoubleClickEvent(QMouseEvent* event) {
    if (m_scene && pane(2).contains(event->position())) resetView();
}

void PartPreview::wheelEvent(QWheelEvent* event) {
    if (!m_scene || !pane(2).contains(event->position())) return QWidget::wheelEvent(event);
    m_zoom = std::clamp(m_zoom * std::pow(1.2, event->angleDelta().y() / 120.0), 0.2, 40.0);
    renderSolid(true);
    event->accept();   // the wheel turns the part, not the list the preview stands in
}

void PartPreview::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const io::DrawingStyle& style = Appearance::style();
    const QString titles[3] = {tr("Symbol"), tr("Footprint"), tr("3D")};
    const QColor grounds[3] = {Appearance::colour(style.paper), Appearance::colour(style.canvas), QColor(0x1b, 0x20, 0x28)};
    for (int i = 0; i < 3; ++i) {
        const QRectF pane = this->pane(i);
        painter.setClipRect(pane);  // a long text of the footprint stays in its own part of the picture
        painter.fillRect(pane, grounds[i]);
        const QRectF room = this->room(i);
        const auto fitted = [&](QSizeF size) {
            size.scale(room.size(), Qt::KeepAspectRatio);
            return QRectF(room.center() - QPointF(size.width() / 2, size.height() / 2), size);
        };
        QString note;
        if (i == 0) {
            if (m_hasSymbol) {
                // The whole sheet is drawn, moved and cut so that only the symbol shows.
                const QRectF target = fitted(m_symbolArea.size());
                const double scale = target.width() / m_symbolArea.width();
                painter.save();
                painter.setClipRect(target);
                painter.translate(target.topLeft());
                painter.scale(scale, scale);
                painter.translate(-m_symbolArea.topLeft());
                m_symbol->render(&painter, m_symbol->viewBoxF());
                painter.restore();
            } else {
                note = tr("no symbol");
            }
        } else if (i == 1) {
            if (m_hasFootprint) m_footprint->render(&painter, fitted(m_footprint->viewBoxF().size()));
            else note = tr("no footprint");
        } else {
            if (!m_solid.isNull()) painter.drawPixmap(fitted(m_solid.size()), m_solid, QRectF(m_solid.rect()));
            else note = m_noModel ? tr("no 3D model") : tr("no footprint");
        }
        painter.setPen(i == 0 ? Appearance::colour(style.text) : QColor(0xc8, 0xd0, 0xdc));
        painter.drawText(pane.adjusted(8, 4, -8, 0), Qt::AlignLeft | Qt::AlignTop, titles[i]);
        if (!note.isEmpty()) {
            painter.drawText(room, Qt::AlignCenter | Qt::TextWordWrap, note);
        }
    }
}
