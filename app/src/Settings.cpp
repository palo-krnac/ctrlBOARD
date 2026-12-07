#include "Settings.h"

#include <QSettings>

Settings Settings::load() {
    Settings settings;
    const QSettings stored;
    settings.scheme = stored.value(QStringLiteral("scheme"), settings.scheme).toString();
    settings.language = stored.value(QStringLiteral("language"), settings.language).toString();
    settings.drawingColours = stored.value(QStringLiteral("drawing/colours"), settings.drawingColours).toString();
    settings.drawingFont = stored.value(QStringLiteral("drawing/font"), settings.drawingFont).toString();
    // The font that was the default before the program had one of its own built in.
    if (settings.drawingFont == QStringLiteral("TGL 0-17")) {
        settings.drawingFont = Settings{}.drawingFont;
    }
    settings.mcpPort = stored.value(QStringLiteral("mcp/port"), settings.mcpPort).toInt();
    settings.mcpEnabled = stored.value(QStringLiteral("mcp/enabled"), settings.mcpEnabled).toBool();
    return settings;
}

void Settings::save() const {
    QSettings stored;
    stored.setValue(QStringLiteral("scheme"), scheme);
    stored.setValue(QStringLiteral("language"), language);
    stored.setValue(QStringLiteral("drawing/colours"), drawingColours);
    stored.setValue(QStringLiteral("drawing/font"), drawingFont);
    stored.setValue(QStringLiteral("mcp/port"), mcpPort);
    stored.setValue(QStringLiteral("mcp/enabled"), mcpEnabled);
}
