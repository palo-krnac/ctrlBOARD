#pragma once

#include <QString>

// User settings, kept between sessions with QSettings.
struct Settings {
    QString scheme = QStringLiteral("dark");    // colour scheme id, see Theme
    QString language = QStringLiteral("auto");  // "auto" or a language code such as "en"
    QString drawingColours = QStringLiteral("ctrlboard");  // colours of the schematic and the board, see io/Style.h
    QString drawingFont = QStringLiteral("TGL 31034-1");      // font of the drawings
    int mcpPort = 8765;                         // where the MCP server listens on this computer
    bool mcpEnabled = true;

    static Settings load();
    void save() const;
};
