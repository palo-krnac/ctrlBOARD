#include "Appearance.h"

#include <QCoreApplication>
#include <QDir>
#include <QFontDatabase>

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

void Appearance::apply(const QString& coloursId, const QString& fontFamily) {
    g_style = ctrlboard::io::drawingStyle(coloursId.toStdString());
    g_family = fontFamily.isEmpty() ? QString::fromStdString(g_style.font) : fontFamily;
    g_usedFamily = fontAvailable() ? g_family : QFont().family();
    // The picture of the schematic is drawn by a renderer that takes one font name.
    g_style.font = g_usedFamily.toStdString();
    g_style.singleFont = true;
}

const ctrlboard::io::DrawingStyle& Appearance::style() { return g_style; }

QColor Appearance::colour(const std::string& hex) { return QColor(QString::fromStdString(hex)); }

QFont Appearance::font(int pixelSize) {
    QFont font(g_usedFamily.isEmpty() ? QFont().family() : g_usedFamily);
    font.setPixelSize(pixelSize);
    return font;
}

bool Appearance::fontAvailable() { return QFontDatabase::families().contains(g_family, Qt::CaseInsensitive); }
