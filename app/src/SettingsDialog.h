#pragma once

#include <vector>

#include <QDialog>
#include <QKeySequence>

#include "Settings.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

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

    // What was set, to be saved when the window is accepted.
    Settings settings() const;

private:
    QWidget* mousePage();
    QWidget* keyboardPage();
    void checkShortcuts();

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
};
