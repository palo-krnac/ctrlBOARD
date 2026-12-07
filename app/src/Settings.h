#pragma once

#include <QString>
#include <QStringList>

// User settings, kept between sessions with QSettings.
struct Settings {
    QString scheme = QStringLiteral("dark");    // colour scheme id, see Theme
    QString language = QStringLiteral("auto");  // "auto" or a language code such as "en"
    QString drawingColours = QStringLiteral("ctrlboard");  // colours of the schematic and the board, see io/Style.h
    QString drawingFont = QStringLiteral("TGL 31034-1");      // font of the drawings
    // Where the libraries are read from. A folder that is not written from the root of a
    // disk is taken from where the program is installed, so "libraries" is the folder that
    // comes with the program wherever that was put; a copy of the program on a stick or in
    // another place finds its parts without being told.
    QStringList libraryFolders = {QStringLiteral("libraries")};
    // A folder of the list as a full path.
    static QString libraryFolderPath(const QString& folder);
    // A folder as it is kept in the list: relative when it lies where the program is installed.
    static QString libraryFolderEntry(const QString& path);
    int mcpPort = 8765;                         // where the MCP server listens on this computer
    bool mcpEnabled = true;

    static Settings load();
    void save() const;
};
