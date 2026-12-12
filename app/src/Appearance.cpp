#include "Appearance.h"
#include <cmath>
#include <algorithm>
#include <QSettings>
#include <QPen>
#include <QPainter>

#include <QCoreApplication>
#include <QDir>
#include <QFontDatabase>

#include "ctrlboard/core/StrokeFont.h"

namespace {

ctrlboard::io::DrawingStyle g_style = ctrlboard::io::drawingStyle();
QString g_family;      // the font asked for
QString g_usedFamily;  // the font that is used: the one asked for, or a stand-in

}  // namespace

void Appearance::loadFonts() {
    for (const QString& folder : {QStringLiteral(":/fonts"), QCoreApplication::applicationDirPath() + QStringLiteral("/fonts")}) {
        for (const QString& name : QDir(folder).entryList({QStringLiteral("*.ttf"), QStringLiteral("*.otf")}, QDir::Files)) {
            QFontDatabase::addApplicationFont(QDir(folder).filePath(name));
        }
    }
}

ctrlboard::io::DrawingStyle Appearance::styleOf(const QString& coloursId, const QString& changes) {
    return ctrlboard::io::styleWithChanges(ctrlboard::io::drawingStyle(coloursId.toStdString()), changes.toStdString());
}

void Appearance::apply(const QString& coloursId, const QString& fontFamily, const QString& changes) {
    g_style = styleOf(coloursId, changes);
    g_family = fontFamily.isEmpty() ? QString::fromStdString(g_style.font) : fontFamily;
    ctrlboard::core::StrokeFace face = ctrlboard::core::StrokeFace::Osifont;
    if (ctrlboard::core::strokeFaceNamed(g_family.toStdString(), face)) {
        // A lettering of strokes: the pictures write their texts as strokes in it, and so does the
        // silkscreen. What the window writes itself (names, numbers on the canvas) is in osifont.
        ctrlboard::core::setStrokeFace(face);
        g_usedFamily = QStringLiteral("osifont");
        g_style.font = g_family.toStdString();
    } else {
        // A font of the system: the silkscreen keeps the strokes of osifont, as a board needs strokes.
        ctrlboard::core::setStrokeFace(ctrlboard::core::StrokeFace::Osifont);
        g_usedFamily = fontAvailable() ? g_family : QFont().family();
        // The picture of the schematic is drawn by a renderer that takes one font name.
        g_style.font = g_usedFamily.toStdString();
    }
    g_style.singleFont = true;
}

const ctrlboard::io::DrawingStyle& Appearance::style() { return g_style; }

QColor Appearance::colour(const std::string& hex) { return QColor(QString::fromStdString(hex)); }

QFont Appearance::font(int pixelSize) {
    QFont font(g_usedFamily.isEmpty() ? QFont().family() : g_usedFamily);
    font.setPixelSize(pixelSize);
    return font;
}

bool Appearance::fontAvailable() {
    ctrlboard::core::StrokeFace face;
    return ctrlboard::core::strokeFaceNamed(g_family.toStdString(), face) || QFontDatabase::families().contains(g_family, Qt::CaseInsensitive);
}

namespace {
int g_cursor = -1;  // not read from the settings yet
}

Appearance::Cursor Appearance::cursor() {
    if (g_cursor < 0) {
        g_cursor = std::clamp(QSettings().value(QStringLiteral("view/cursor"), 0).toInt(), 0, 2);
    }
    return static_cast<Cursor>(g_cursor);
}

void Appearance::setCursor(Cursor cursor) {
    g_cursor = static_cast<int>(cursor);
    QSettings().setValue(QStringLiteral("view/cursor"), g_cursor);
}

void Appearance::paintCursor(QPainter& painter, QPointF at, const QRect& view, const QColor& background) {
    const Cursor chosen = cursor();
    if (chosen == Cursor::Pointer) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(background.lightness() < 128 ? QColor(255, 255, 255, 200) : QColor(0, 0, 0, 200), 1));
    const double x = std::round(at.x()), y = std::round(at.y());
    if (chosen == Cursor::FullCross) {
        painter.drawLine(QPointF(view.left(), y), QPointF(view.right(), y));
        painter.drawLine(QPointF(x, view.top()), QPointF(x, view.bottom()));
    } else {
        const double arm = 14;
        painter.drawLine(QPointF(x - arm, y), QPointF(x + arm, y));
        painter.drawLine(QPointF(x, y - arm), QPointF(x, y + arm));
    }
    painter.restore();
}
