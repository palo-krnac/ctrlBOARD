#include "PartPreview.h"

#include <QPainter>
#include <QSvgRenderer>

#include "Appearance.h"
#include "ctrlboard/core/Arrange.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/io/View3d.h"

using namespace ctrlboard;

PartPreview::PartPreview(QWidget* parent) : QWidget(parent) {
    m_symbol = new QSvgRenderer(this);
    m_footprint = new QSvgRenderer(this);
    setMinimumHeight(200);
}

void PartPreview::show(const core::SymbolDef* symbol, const core::Footprint* footprint, std::shared_ptr<const core::Mesh3> model) {
    m_hasSymbol = m_hasFootprint = m_noModel = false;
    m_solid = QPixmap();
    if (symbol) {
        // The symbol alone on a sheet without a frame.
        core::Schematic sheet;
        sheet.frame = core::builtinFrame("None");
        sheet.sheet.paper = "auto";
        core::SchSymbol placed;
        placed.symbol = *symbol;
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
            io::SceneOptions sceneOptions;
            sceneOptions.style = Appearance::style();
            sceneOptions.dimensions = sceneOptions.labels = false;
            const io::Scene scene = io::buildScene(board, sceneOptions);
            const int w = 440, h = 400;
            const io::Frame frame = io::render(scene, io::fitCamera(scene, w, h, -35, 40), 0x1b2028, 2);
            QImage image(frame.rgb.data(), frame.width, frame.height, frame.width * 3, QImage::Format_RGB888);
            m_solid = QPixmap::fromImage(image.copy());
        } else {
            m_noModel = true;
        }
    }
    update();
}

void PartPreview::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const io::DrawingStyle& style = Appearance::style();
    const double third = width() / 3.0;
    const QString titles[3] = {tr("Symbol"), tr("Footprint"), tr("3D")};
    const QColor grounds[3] = {Appearance::colour(style.paper), Appearance::colour(style.canvas), QColor(0x1b, 0x20, 0x28)};
    for (int i = 0; i < 3; ++i) {
        const QRectF pane(i * third + 2, 2, third - 4, height() - 4);
        painter.fillRect(pane, grounds[i]);
        const QRectF room = pane.adjusted(8, 22, -8, -8);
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
            painter.drawText(room, Qt::AlignCenter, note);
        }
    }
}
