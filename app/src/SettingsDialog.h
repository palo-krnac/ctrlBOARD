#pragma once

#include <map>
#include <string>
#include <vector>

#include <QDialog>
#include <QKeySequence>

#include "Settings.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QComboBox;
class QLabel;
class QListWidget;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QPushButton;
namespace ctrlboard::io {
struct DrawingStyle;
}

// The settings of the program in one window: a list of chapters down the
// left side, the chapter that is chosen on the right. Here: the mouse in the
// views and the keyboard shortcuts of every command.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    struct Command {
        QString id;              // the English name
        QString text;            // as shown
        QKeySequence usual;      // the shortcut it comes with
    };

    SettingsDialog(const Settings& settings, const std::vector<Command>& commands, QWidget* parent = nullptr);

    // Opens the chapter with this number: 0 the mouse, 1 the keyboard, 2 appearance and language,
    // 3 colours and lines, 4 profiles, 5 saving.
    void showChapter(int chapter);

    // Colours and sizes of the drawings, by their keys (see io::styleSettings): as a click on a
    // colour and a choice in its window, or a number typed in, would set them.
    void setColour(const std::string& key, const QColor& colour);
    void setSize(const std::string& key, double millimetres);
    QColor colour(const std::string& key) const;
    // Back to the colours as they come with the chosen drawing colours.
    void resetColours();

    // Profiles: every setting under a name, kept in a file of its own (see Settings::profileFolder).
    bool saveProfile(const QString& name);
    bool useProfile(const QString& name);
    bool removeProfile(const QString& name);
    bool exportProfile(const QString& name, const QString& path) const;
    // Brings a profile file in under its own name and uses it; the name, or empty when it is not a profile.
    QString importProfile(const QString& path);

signals:
    // Another look was chosen: shown at once, kept only when the window is accepted.
    void appearanceChosen(const QString& scheme, const QString& colours, const QString& font, const QString& changes);

public:
    // What was set, to be saved when the window is accepted.
    Settings settings() const;

private:
    QWidget* mousePage();
    QWidget* keyboardPage();
    QWidget* appearancePage();
    QWidget* coloursPage();
    QWidget* profilesPage();
    QWidget* savingPage();
    void buildPages();
    void checkShortcuts();
    void showColours();      // the buttons, the numbers and the picture as the style now is
    void lookChanged();      // tells the window, and draws the picture again
    ctrlboard::io::DrawingStyle currentStyle() const;
    void fillProfiles(const QString& select = QString());

    Settings m_settings;
    std::vector<Command> m_commands;
    QListWidget* m_chapters = nullptr;
    QStackedWidget* m_pages = nullptr;
    QComboBox* m_button[3] = {};
    QComboBox* m_modifier[3] = {};
    QDoubleSpinBox* m_rotateSpeed = nullptr;
    QSpinBox* m_wheelStep = nullptr;
    QCheckBox* m_invertWheel = nullptr;
    QCheckBox* m_zoomToCursor = nullptr;
    QTableWidget* m_keys = nullptr;
    QLabel* m_clash = nullptr;
    QComboBox* m_scheme = nullptr;
    QComboBox* m_colours = nullptr;
    QComboBox* m_font = nullptr;   // the font of the drawings: the stroke letterings first, then the fonts of the system
    QComboBox* m_language = nullptr;
    QSpinBox* m_autosave = nullptr;
    QString m_changes;   // the colours and sizes changed, as JSON
    std::map<std::string, QPushButton*> m_colourButtons;
    std::map<std::string, QDoubleSpinBox*> m_sizeBoxes;
    QLabel* m_preview = nullptr;
    QListWidget* m_profiles = nullptr;
    bool m_showing = false;   // the fields are being filled, not changed by hand
};
