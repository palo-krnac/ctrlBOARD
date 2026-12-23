#include "Settings.h"

#include "McpHttpServer.h"

#include <algorithm>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>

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
    settings.drawingChanges = stored.value(QStringLiteral("drawing/changes"), settings.drawingChanges).toString();
    // The workshop became the look of the program: the window and the drawings take it once, whatever was chosen
    // before; chosen again afterwards, another stays.
    if (!stored.value(QStringLiteral("look/workshop")).toBool()) {
        settings.scheme = Settings{}.scheme;
        settings.drawingColours = Settings{}.drawingColours;
        QSettings().setValue(QStringLiteral("look/workshop"), true);
    }
    settings.libraryFolders = stored.value(QStringLiteral("libraries/folders"), settings.libraryFolders).toStringList();
    settings.autosaveMinutes = std::clamp(stored.value(QStringLiteral("saving/autosaveMinutes"), settings.autosaveMinutes).toInt(), 0, 60);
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
    stored.setValue(QStringLiteral("drawing/changes"), drawingChanges);
    stored.setValue(QStringLiteral("libraries/folders"), libraryFolders);
    stored.setValue(QStringLiteral("saving/autosaveMinutes"), autosaveMinutes);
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

QString Settings::agentKey() {
    const QString kept = QSettings().value(QStringLiteral("mcp/key")).toString();
    return kept.size() >= 32 ? kept : newAgentKey();
}

QString Settings::newAgentKey() {
    const QString key = McpHttpServer::newKey();
    QSettings().setValue(QStringLiteral("mcp/key"), key);
    return key;
}

QByteArray Settings::toJson() const {
    QJsonObject json;
    json[QStringLiteral("format")] = QStringLiteral("ctrlBOARD profile");
    json[QStringLiteral("version")] = 1;
    json[QStringLiteral("scheme")] = scheme;
    json[QStringLiteral("language")] = language;
    QJsonObject drawing;
    drawing[QStringLiteral("colours")] = drawingColours;
    drawing[QStringLiteral("font")] = drawingFont;
    drawing[QStringLiteral("changes")] = drawingChanges.isEmpty() ? QJsonObject() : QJsonDocument::fromJson(drawingChanges.toUtf8()).object();
    json[QStringLiteral("drawing")] = drawing;
    const auto binding = [](MouseBinding value) {
        return QJsonObject{{QStringLiteral("button"), static_cast<int>(value.button)}, {QStringLiteral("modifier"), static_cast<int>(value.modifier)}};
    };
    QJsonObject mouse;
    mouse[QStringLiteral("rotate")] = binding(rotate);
    mouse[QStringLiteral("pan")] = binding(pan);
    mouse[QStringLiteral("zoom")] = binding(zoom);
    mouse[QStringLiteral("rotateSpeed")] = rotateSpeed;
    mouse[QStringLiteral("wheelStep")] = wheelStep;
    mouse[QStringLiteral("invertWheel")] = invertWheel;
    mouse[QStringLiteral("zoomToCursor")] = zoomToCursor;
    json[QStringLiteral("mouse")] = mouse;
    QJsonObject keys;
    for (const auto& [command, sequence] : shortcuts) keys[command] = sequence.toString(QKeySequence::PortableText);
    json[QStringLiteral("shortcuts")] = keys;
    json[QStringLiteral("libraryFolders")] = QJsonArray::fromStringList(libraryFolders);
    json[QStringLiteral("saving")] = QJsonObject{{QStringLiteral("autosaveMinutes"), autosaveMinutes}};
    json[QStringLiteral("mcp")] = QJsonObject{{QStringLiteral("port"), mcpPort}, {QStringLiteral("enabled"), mcpEnabled}};
    return QJsonDocument(json).toJson(QJsonDocument::Indented);
}

bool Settings::fromJson(const QByteArray& text, Settings& settings) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text, &error);
    const QJsonObject json = document.object();
    if (error.error != QJsonParseError::NoError || json.value(QStringLiteral("format")).toString() != QStringLiteral("ctrlBOARD profile")) {
        return false;
    }
    Settings read;  // what a profile leaves out stays as it comes
    read.scheme = json.value(QStringLiteral("scheme")).toString(read.scheme);
    read.language = json.value(QStringLiteral("language")).toString(read.language);
    const QJsonObject drawing = json.value(QStringLiteral("drawing")).toObject();
    read.drawingColours = drawing.value(QStringLiteral("colours")).toString(read.drawingColours);
    read.drawingFont = drawing.value(QStringLiteral("font")).toString(read.drawingFont);
    const QJsonObject changes = drawing.value(QStringLiteral("changes")).toObject();
    read.drawingChanges = changes.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(changes).toJson(QJsonDocument::Compact));
    const QJsonObject mouse = json.value(QStringLiteral("mouse")).toObject();
    const auto binding = [&](const QString& key, MouseBinding fallback) {
        const QJsonObject one = mouse.value(key).toObject();
        MouseBinding result;
        result.button = static_cast<Qt::MouseButton>(one.value(QStringLiteral("button")).toInt(static_cast<int>(fallback.button)));
        result.modifier = static_cast<Qt::KeyboardModifier>(one.value(QStringLiteral("modifier")).toInt(static_cast<int>(fallback.modifier)));
        return result;
    };
    read.rotate = binding(QStringLiteral("rotate"), read.rotate);
    read.pan = binding(QStringLiteral("pan"), read.pan);
    read.zoom = binding(QStringLiteral("zoom"), read.zoom);
    read.rotateSpeed = mouse.value(QStringLiteral("rotateSpeed")).toDouble(read.rotateSpeed);
    read.wheelStep = mouse.value(QStringLiteral("wheelStep")).toInt(read.wheelStep);
    read.invertWheel = mouse.value(QStringLiteral("invertWheel")).toBool(read.invertWheel);
    read.zoomToCursor = mouse.value(QStringLiteral("zoomToCursor")).toBool(read.zoomToCursor);
    const QJsonObject keys = json.value(QStringLiteral("shortcuts")).toObject();
    for (auto it = keys.begin(); it != keys.end(); ++it) {
        read.shortcuts[it.key()] = QKeySequence(it.value().toString(), QKeySequence::PortableText);
    }
    if (json.contains(QStringLiteral("libraryFolders"))) {
        read.libraryFolders.clear();
        for (const QJsonValue& folder : json.value(QStringLiteral("libraryFolders")).toArray()) read.libraryFolders << folder.toString();
    }
    const QJsonObject mcp = json.value(QStringLiteral("mcp")).toObject();
    read.mcpPort = mcp.value(QStringLiteral("port")).toInt(read.mcpPort);
    read.mcpEnabled = mcp.value(QStringLiteral("enabled")).toBool(read.mcpEnabled);
    read.autosaveMinutes = std::clamp(json.value(QStringLiteral("saving")).toObject().value(QStringLiteral("autosaveMinutes")).toInt(read.autosaveMinutes), 0, 60);
    settings = read;
    return true;
}

QString Settings::profileFolder() {
    const QString chosen = qEnvironmentVariable("CTRLBOARD_PROFILES");
    const QString folder = !chosen.isEmpty() ? chosen : QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("profiles"));
    QDir().mkpath(folder);
    return folder;
}

QStringList Settings::profileNames() {
    QStringList names;
    for (const QFileInfo& file : QDir(profileFolder()).entryInfoList({QStringLiteral("*.ctrlprofile")}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
        names << file.completeBaseName();
    }
    return names;
}

QString Settings::profilePath(const QString& name) {
    // A name is kept as it is written, but for what a file name cannot hold.
    QString safe = name.trimmed();
    for (const QChar bad : QStringLiteral("\\/:*?\"<>|")) safe.replace(bad, QLatin1Char('-'));
    return QDir(profileFolder()).filePath(safe + QStringLiteral(".ctrlprofile"));
}
