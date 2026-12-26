#pragma once

#include <map>

#include <QKeySequence>
#include <QString>
#include <QStringList>

// What a mouse drag in a view does, and with which button and key.
struct MouseBinding {
    Qt::MouseButton button = Qt::MiddleButton;
    Qt::KeyboardModifier modifier = Qt::NoModifier;  // none, Ctrl, Shift or Alt
    bool operator==(const MouseBinding&) const = default;
};

// User settings, kept between sessions with QSettings.
struct Settings {
    // Up to version 0.8.0 the program was called ctrlBOARD. At the first start under the new name its settings are taken
    // over and the folders with the user's parts, library packs, plugins and copies for recovery take the new name too.
    static void takeOver(const QString& formerName = QStringLiteral("ctrlBOARD"));
    // The mouse in the views, as in ctrl3D: the middle button turns the 3D view, with Ctrl it
    // slides the picture, with Shift it zooms. The right button alone always slides it.
    MouseBinding rotate{Qt::MiddleButton, Qt::NoModifier};
    MouseBinding pan{Qt::MiddleButton, Qt::ControlModifier};
    MouseBinding zoom{Qt::MiddleButton, Qt::ShiftModifier};
    double rotateSpeed = 0.5;  // degrees per pixel
    int wheelStep = 15;        // percent of zoom per notch of the wheel
    bool invertWheel = false;
    bool zoomToCursor = true;  // the point under the cursor stays put while zooming
    // Keyboard shortcuts the user changed, by the English name of the command. An empty
    // sequence means the command has none. Commands not listed keep their own.
    std::map<QString, QKeySequence> shortcuts;

    QString scheme = QStringLiteral("workshop");    // colour scheme id, see Theme
    QString language = QStringLiteral("auto");  // "auto" or a language code such as "en"
    QString drawingColours = QStringLiteral("workshop");  // colours of the schematic and the board, see io/Style.h
    QString drawingFont = QStringLiteral("osifont");          // font of the drawings: ISO 3098, built in
    // Colours, lines and sizes changed from the drawing colours chosen, as JSON (see io::styleChanges); empty: none.
    QString drawingChanges;
    // Where the libraries are read from. A folder that is not written from the root of a
    // disk is taken from where the program is installed, so "libraries" is the folder that
    // comes with the program wherever that was put; a copy of the program on a stick or in
    // another place finds its parts without being told.
    QStringList libraryFolders = {QStringLiteral("libraries")};
    // A folder of the list as a full path.
    static QString libraryFolderPath(const QString& folder);
    // A folder as it is kept in the list: relative when it lies where the program is installed.
    static QString libraryFolderEntry(const QString& path);
    // Minutes between copies of unsaved work, offered after a crash at the next start (see Recovery); 0: none.
    int autosaveMinutes = 2;
    int mcpPort = 8765;                         // where the MCP server listens on this computer
    bool mcpEnabled = true;
    // The key AI agents must send to be let in, made at the first call and kept with the settings of this user.
    // It is not part of a profile: a profile goes to other computers and other people.
    static QString agentKey();
    static QString newAgentKey();   // another one: those who have the old one are let in no more

    static Settings load();
    void save() const;

    // A profile: every setting, in a file of its own, to be kept, used again, carried to another computer.
    QByteArray toJson() const;
    // The settings of a profile; false when the text is not a profile of ctrlEDA.
    static bool fromJson(const QByteArray& json, Settings& settings);
    // Where the profiles are kept (CTRLEDA_PROFILES, if set), the names of those there, and each by its name.
    static QString profileFolder();
    static QStringList profileNames();
    static QString profilePath(const QString& name);
};
