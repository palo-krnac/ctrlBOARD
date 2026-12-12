#include "Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>

Settings Settings::load() {
    Settings settings;
    const QSettings stored;
    settings.scheme = stored.value(QStringLiteral("scheme"), settings.scheme).toString();
    settings.language = stored.value(QStringLiteral("language"), settings.language).toString();
    settings.drawingColours = stored.value(QStringLiteral("drawing/colours"), settings.drawingColours).toString();
    settings.drawingFont = stored.value(QStringLiteral("drawing/font"), settings.drawingFont).toString();
    // The fonts that were the default before: TGL 0-17 before the program had one built in, TGL 31034-1
    // before osifont, which has every letter of the languages of the program (č, ľ, ť ...) and Ω, µ, ±.
    // One chosen again after the change is kept.
    if (settings.drawingFont == QStringLiteral("TGL 0-17") ||
        (settings.drawingFont == QStringLiteral("TGL 31034-1") && !stored.value(QStringLiteral("drawing/fontChosen")).toBool())) {
        settings.drawingFont = Settings{}.drawingFont;
    }
    settings.libraryFolders = stored.value(QStringLiteral("libraries/folders"), settings.libraryFolders).toStringList();
    settings.mcpPort = stored.value(QStringLiteral("mcp/port"), settings.mcpPort).toInt();
    settings.mcpEnabled = stored.value(QStringLiteral("mcp/enabled"), settings.mcpEnabled).toBool();
    const auto binding = [&](const QString& key, MouseBinding fallback) {
        MouseBinding result;
        result.button = static_cast<Qt::MouseButton>(stored.value(key + QStringLiteral("/button"), static_cast<int>(fallback.button)).toInt());
        result.modifier = static_cast<Qt::KeyboardModifier>(stored.value(key + QStringLiteral("/modifier"), static_cast<int>(fallback.modifier)).toInt());
        return result;
    };
    settings.rotate = binding(QStringLiteral("mouse/rotate"), settings.rotate);
    settings.pan = binding(QStringLiteral("mouse/pan"), settings.pan);
    settings.zoom = binding(QStringLiteral("mouse/zoom"), settings.zoom);
    settings.rotateSpeed = stored.value(QStringLiteral("mouse/rotateSpeed"), settings.rotateSpeed).toDouble();
    settings.wheelStep = stored.value(QStringLiteral("mouse/wheelStep"), settings.wheelStep).toInt();
    settings.invertWheel = stored.value(QStringLiteral("mouse/invertWheel"), settings.invertWheel).toBool();
    settings.zoomToCursor = stored.value(QStringLiteral("mouse/zoomToCursor"), settings.zoomToCursor).toBool();
    const QVariantMap keys = stored.value(QStringLiteral("shortcuts")).toMap();
    for (auto it = keys.begin(); it != keys.end(); ++it) {
        settings.shortcuts[it.key()] = QKeySequence(it.value().toString(), QKeySequence::PortableText);
    }
    return settings;
}

void Settings::save() const {
    QSettings stored;
    stored.setValue(QStringLiteral("scheme"), scheme);
    stored.setValue(QStringLiteral("language"), language);
    stored.setValue(QStringLiteral("drawing/colours"), drawingColours);
    stored.setValue(QStringLiteral("drawing/font"), drawingFont);
    stored.setValue(QStringLiteral("drawing/fontChosen"), true);   // chosen with osifont already the default
    stored.setValue(QStringLiteral("libraries/folders"), libraryFolders);
    stored.setValue(QStringLiteral("mcp/port"), mcpPort);
    stored.setValue(QStringLiteral("mcp/enabled"), mcpEnabled);
    const auto binding = [&](const QString& key, MouseBinding value) {
        stored.setValue(key + QStringLiteral("/button"), static_cast<int>(value.button));
        stored.setValue(key + QStringLiteral("/modifier"), static_cast<int>(value.modifier));
    };
    binding(QStringLiteral("mouse/rotate"), rotate);
    binding(QStringLiteral("mouse/pan"), pan);
    binding(QStringLiteral("mouse/zoom"), zoom);
    stored.setValue(QStringLiteral("mouse/rotateSpeed"), rotateSpeed);
    stored.setValue(QStringLiteral("mouse/wheelStep"), wheelStep);
    stored.setValue(QStringLiteral("mouse/invertWheel"), invertWheel);
    stored.setValue(QStringLiteral("mouse/zoomToCursor"), zoomToCursor);
    QVariantMap keys;
    for (const auto& [command, sequence] : shortcuts) {
        keys[command] = sequence.toString(QKeySequence::PortableText);
    }
    stored.setValue(QStringLiteral("shortcuts"), keys);
}

QString Settings::libraryFolderPath(const QString& folder) {
    return QDir::cleanPath(QDir::isAbsolutePath(folder) ? folder : QDir(QCoreApplication::applicationDirPath()).filePath(folder));
}

QString Settings::libraryFolderEntry(const QString& path) {
    const QString clean = QDir::cleanPath(path);
    const QString relative = QDir(QCoreApplication::applicationDirPath()).relativeFilePath(clean);
    // Inside the folder of the program: kept relative, so it moves with the program.
    return QDir::isAbsolutePath(clean) && !relative.startsWith(QStringLiteral("..")) && !QDir::isAbsolutePath(relative) ? relative : clean;
}
