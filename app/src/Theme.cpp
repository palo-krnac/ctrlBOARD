#include "Theme.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPushButton>
#include <QProxyStyle>
#include <QStyleFactory>

namespace {

// The buttons of the dialogs carry words only, on every system: Linux would put its own coloured pictures on them.
class PlainButtons : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;
    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget, QStyleHintReturn* data) const override {
        return hint == SH_DialogButtonBox_ButtonsHaveIcons ? 0 : QProxyStyle::styleHint(hint, option, widget, data);
    }
};

// The arrows of the program, drawn as thin open chevrons rather than filled triangles: on drop-down
// lists, number fields, sub-menus, trees and the headers of tables. Each is a small picture in the
// colours of the scheme (and a sharper one for screens of twice the density), which the style sheet
// names. Returns the rules that use them.
QString arrowRules(const QColor& text, const QColor& dim) {
    const QString folder = QDir::temp().filePath(QStringLiteral("ctrlboard-arrows"));
    QDir().mkpath(folder);
    const auto picture = [&](const QString& name, const QColor& colour, int turn) {
        const QString base = QStringLiteral("%1/%2-%3").arg(folder, name, colour.name().mid(1));
        for (int scale : {1, 2}) {
            const int size = 12 * scale;
            QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.translate(size / 2.0, size / 2.0);
            painter.rotate(turn);   // drawn pointing down, turned to its side
            QPen pen(colour, 1.3 * scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(pen);
            QPainterPath chevron;
            chevron.moveTo(-3.4 * scale, -1.6 * scale);
            chevron.lineTo(0, 1.8 * scale);
            chevron.lineTo(3.4 * scale, -1.6 * scale);
            painter.drawPath(chevron);
            painter.end();
            image.save(base + (scale == 2 ? QStringLiteral("@2x.png") : QStringLiteral(".png")));
        }
        return base + QStringLiteral(".png");
    };
    const QString down = picture(QStringLiteral("down"), text, 0), up = picture(QStringLiteral("up"), text, 180);
    const QString right = picture(QStringLiteral("right"), text, -90), left = picture(QStringLiteral("left"), text, 90);
    const QString downDim = picture(QStringLiteral("down"), dim, 0), upDim = picture(QStringLiteral("up"), dim, 180);
    const QString rightDim = picture(QStringLiteral("right"), dim, -90);
    return QStringLiteral(R"(
        QComboBox { padding-right: 22px; }
        QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 20px; border: 0; }
        QComboBox::down-arrow { image: url(%1); width: 12px; height: 12px; }
        QComboBox::down-arrow:disabled { image: url(%5); }
        QAbstractSpinBox { padding-right: 20px; }
        QAbstractSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 18px; border: 0; }
        QAbstractSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 18px; border: 0; }
        QAbstractSpinBox::up-arrow { image: url(%2); width: 10px; height: 10px; }
        QAbstractSpinBox::down-arrow { image: url(%1); width: 10px; height: 10px; }
        QAbstractSpinBox::up-arrow:disabled, QAbstractSpinBox::up-arrow:off { image: url(%6); }
        QAbstractSpinBox::down-arrow:disabled, QAbstractSpinBox::down-arrow:off { image: url(%5); }
        QMenu::right-arrow { image: url(%3); width: 12px; height: 12px; }
        QMenu::right-arrow:disabled { image: url(%7); }
        QTreeView::branch:has-children:closed { image: url(%3); }
        QTreeView::branch:has-children:open { image: url(%1); }
        QToolButton::menu-indicator { image: url(%1); width: 10px; height: 10px; }
        QToolButton::menu-arrow { image: url(%1); }
        QTabBar QToolButton::right-arrow { image: url(%3); }
        QTabBar QToolButton::left-arrow { image: url(%4); }
        QScrollBar::up-arrow, QScrollBar::down-arrow, QScrollBar::left-arrow, QScrollBar::right-arrow { image: none; }
    )")
        .arg(down, up, right, left, downDim, upDim, rightDim);
}

struct Scheme {
    const char* id;
    const char* name;  // translated for display
    bool dark;
    const char* background;
    const char* panel;
    const char* raised;  // buttons and input fields
    const char* foreground;
    const char* border;
    const char* disabled;
    const char* accent;
    const char* accentText;
    const char* extra = nullptr;   // rules of its own, after the common ones
};

// The first two are the plain black-and-white ones: their accent is the
// text colour itself, so the active tool shows by inversion.
const Scheme kSchemes[] = {
    {"light", QT_TRANSLATE_NOOP("Theme", "Light (black and white)"), false, "#ffffff", "#f3f3f3", "#ffffff",
     "#111111", "#c9c9c9", "#9b9b9b", "#111111", "#ffffff"},
    {"dark", QT_TRANSLATE_NOOP("Theme", "Dark (black and white)"), true, "#1c1c1c", "#262626", "#303030",
     "#ededed", "#444444", "#6f6f6f", "#ededed", "#1c1c1c"},
    {"graphite", QT_TRANSLATE_NOOP("Theme", "Graphite"), true, "#24272b", "#2f3338", "#3a3f45",
     "#e4e7ea", "#484e55", "#7b838c", "#3d8bd9", "#ffffff"},
    {"steel", QT_TRANSLATE_NOOP("Theme", "Steel"), false, "#f7f8fa", "#e7eaee", "#ffffff",
     "#1d2530", "#b9c0c9", "#8e97a3", "#2f6fb5", "#ffffff"},
    {"midnight", QT_TRANSLATE_NOOP("Theme", "Midnight"), true, "#151b26", "#1d2533", "#273144",
     "#dfe6f2", "#34425a", "#6c7b93", "#4aa3c7", "#0d1118"},
    {"sand", QT_TRANSLATE_NOOP("Theme", "Sand"), false, "#fbf9f4", "#efebe2", "#ffffff",
     "#2a2520", "#cbc4b6", "#9c9486", "#a8672c", "#ffffff"},
    // ctrlBOARD's workshop: mid grey panels on a near-black frame, a black menu bar with an orange line under
    // it, panel titles in thin dark bars, headers of sections in lighter grey, and one orange for what is
    // chosen - the selected button of a row, the selected line of a list, the bars of the status.
    {"workshop", QT_TRANSLATE_NOOP("Theme", "Workshop"), true, "#353535", "#3d3d3d", "#4b4b4b",
     "#e6e6e6", "#262626", "#8a8a8a", "#f28c1e", "#1a1a1a", R"(
        QMainWindow { background: #262626; }
        QMenuBar { background: #121212; color: #e6e6e6; border: 0; border-bottom: 2px solid #f28c1e; padding: 1px 4px; }
        QMenuBar::item { padding: 4px 9px; }
        QDockWidget::title { background: #2b2b2b; color: #d8d8d8; padding: 4px 8px; border: 0; }
        QHeaderView::section { background: #4d4d4d; color: #e6e6e6; border: 0; border-right: 1px solid #3a3a3a;
                               padding: 3px 6px; font-weight: 600; }
        QToolBar#mainBar { background: #2b2b2b; border-bottom: 1px solid #1c1c1c; }
        QToolBar#boardTools, QToolBar#schematicTools { background: #2b2b2b; border-right: 1px solid #1c1c1c; }
        QStatusBar { background: #2b2b2b; border-top: 1px solid #1c1c1c; color: #cfcfcf; }
        QTreeWidget, QListWidget, QTableWidget { background: #3a3a3a; alternate-background-color: #404040; }
        QLineEdit, QAbstractSpinBox, QComboBox, QKeySequenceEdit { background: #2a2a2a; border-color: #555555; }
        QPushButton { background: #555555; border-color: #555555; }
        QPushButton:checked { background: #f28c1e; border-color: #f28c1e; color: #1a1a1a; }
        QProgressBar { background: #2a2a2a; border: 0; height: 12px; text-align: right; color: #e6e6e6; }
        QProgressBar::chunk { background: #f28c1e; }
        QMainWindow::separator { background: #262626; }
        QFrame#layerBar, QFrame#view3dBar { background: rgba(43, 43, 43, 230); border: 1px solid #1c1c1c; }
        QFrame#layerBar QToolButton, QFrame#view3dBar QToolButton { background: #4b4b4b; color: #e6e6e6; border: 0; padding: 2px 7px; font-size: 11px; }
        QFrame#layerBar QToolButton:hover, QFrame#view3dBar QToolButton:hover { background: #5a5a5a; }
        QFrame#layerBar QToolButton:checked, QFrame#view3dBar QToolButton:checked { background: #f28c1e; color: #1a1a1a; }
        QPushButton[chip="true"] { background: #4b4b4b; border: 0; padding: 2px 6px; font-size: 11px; }
        QPushButton[chip="true"]:checked { background: #f28c1e; color: #1a1a1a; }
        QLabel#statusHeader { background: #4d4d4d; color: #e6e6e6; font-weight: 600; padding: 3px 6px; }
    )"},
};

const Scheme* g_scheme = &kSchemes[0];

}  // namespace

QStringList Theme::schemeIds() {
    QStringList ids;
    for (const Scheme& scheme : kSchemes) {
        ids << QString::fromLatin1(scheme.id);
    }
    return ids;
}

QString Theme::schemeName(const QString& id) {
    for (const Scheme& scheme : kSchemes) {
        if (id == QLatin1String(scheme.id)) {
            return QCoreApplication::translate("Theme", scheme.name);
        }
    }
    return id;
}

Theme::Mode Theme::mode() { return g_scheme->dark ? Mode::Dark : Mode::Light; }

QColor Theme::background() { return QColor(g_scheme->background); }
QColor Theme::panel()      { return QColor(g_scheme->panel); }
QColor Theme::foreground() { return QColor(g_scheme->foreground); }
QColor Theme::border()     { return QColor(g_scheme->border); }
QColor Theme::disabled()   { return QColor(g_scheme->disabled); }
namespace {
// Buttons are at least as wide as "Cancel" and never narrower than their own text. (A least width in the style
// sheet would do the first and undo the second: with one, a layout may squeeze a button down to it.)
class ButtonWidths : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Show) {
            if (auto* button = qobject_cast<QPushButton*>(object); button && !button->property("chip").toBool() && button->minimumWidth() == 0 &&
                button->text().size() > 1 && button->text() != QLatin1String("...") && button->sizeHint().width() < kLeast) {
                button->setMinimumWidth(kLeast);
            }
        }
        return false;
    }

private:
    static constexpr int kLeast = 94;
};
}  // namespace

QColor Theme::accent()     { return QColor(g_scheme->accent); }
QColor Theme::accentText() { return QColor(g_scheme->accentText); }

void Theme::apply(QApplication& app, const QString& schemeId) {
    g_scheme = &kSchemes[0];
    for (const Scheme& scheme : kSchemes) {
        if (schemeId == QLatin1String(scheme.id)) {
            g_scheme = &scheme;
        }
    }
    const QColor raised(g_scheme->raised);

    app.setStyle(new PlainButtons(QStyleFactory::create("Fusion")));
    if (!app.findChild<QObject*>(QStringLiteral("buttonWidths"))) {
        auto* widths = new ButtonWidths(&app);
        widths->setObjectName(QStringLiteral("buttonWidths"));
        app.installEventFilter(widths);
    }

    QPalette palette;
    palette.setColor(QPalette::Window, panel());
    palette.setColor(QPalette::WindowText, foreground());
    palette.setColor(QPalette::Base, background());
    palette.setColor(QPalette::AlternateBase, panel());
    palette.setColor(QPalette::Text, foreground());
    palette.setColor(QPalette::Button, raised);
    palette.setColor(QPalette::ButtonText, foreground());
    palette.setColor(QPalette::ToolTipBase, background());
    palette.setColor(QPalette::ToolTipText, foreground());
    palette.setColor(QPalette::Highlight, accent());
    palette.setColor(QPalette::HighlightedText, accentText());
    palette.setColor(QPalette::Link, background().lightness() < 128 ? QColor(0x6c, 0xb0, 0xff) : QColor(0x0b, 0x5c, 0xc4));
    palette.setColor(QPalette::LinkVisited, palette.color(QPalette::Link));
    palette.setColor(QPalette::PlaceholderText, disabled());
    palette.setColor(QPalette::Disabled, QPalette::WindowText, disabled());
    palette.setColor(QPalette::Disabled, QPalette::Text, disabled());
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabled());
    app.setPalette(palette);

    // %1 background, %2 panel, %3 text, %4 border, %5 disabled, %6 accent,
    // %7 text on the accent, %8 buttons and fields.
    const QString qss = QString::fromLatin1(R"(
        QMainWindow, QMenuBar, QStatusBar, QDialog { background: %2; color: %3; }
        QMenuBar { border-bottom: 1px solid %4; padding: 2px 4px; }
        QMenuBar::item { padding: 5px 10px; border-radius: 0px; }
        QMenuBar::item:selected, QMenu::item:selected { background: %6; color: %7; }
        QMenu { background: %1; color: %3; border: 1px solid %4; padding: 6px; }
        /* The icons stand in a column of their own, clear of the edge and of the text. */
        QMenu::item { padding: 6px 28px 6px 22px; border-radius: 0px; }
        QMenu::icon { left: 9px; }
        QMenu::indicator { left: 9px; width: 14px; height: 14px; }
        QMenu::right-arrow { right: 8px; }
        QMenu::item:disabled { color: %5; }
        QMenu::separator { height: 1px; background: %4; margin: 5px 4px; }
        QDockWidget { color: %3; }
        QDockWidget::title { background: %2; padding: 6px 8px; border-bottom: 1px solid %4; text-align: left; }
        QTabWidget::pane { border: 0; border-top: 1px solid %4; background: %2; }
        QTabBar::tab { background: %2; color: %3; padding: 6px 14px; border: 0; }
        QTabBar::tab:selected { border-bottom: 2px solid %6; font-weight: 600; }
        QTabBar::tab:hover:!selected { border-bottom: 2px solid %4; }
        QToolBar { background: %2; border: 0; spacing: 3px; padding: 3px; }
        QToolBar#mainBar { border-bottom: 1px solid %4; padding: 1px 6px; spacing: 1px; }
        QToolBar#mainBar QToolButton { padding: 3px 5px; }
        QToolBar#boardTools, QToolBar#schematicTools { border-right: 1px solid %4; padding: 4px 3px; }
        QToolBar::separator:horizontal { background: %4; width: 1px; margin: 6px 5px; }
        QToolBar::separator:vertical { background: %4; height: 1px; margin: 5px 6px; }
        QToolButton { color: %3; border: 1px solid transparent; border-radius: 0px; padding: 4px 7px; }
        QToolButton:hover { border-color: %4; background: %8; }
        QToolButton:pressed, QToolButton:checked, QToolButton[atWork="true"] { background: %6; color: %7; border-color: %6; }
        QToolButton:disabled { color: %5; }
        QTreeWidget, QListWidget, QTableWidget { background: %1; color: %3; border: 0; outline: 0; }
        QTreeWidget::item, QListWidget::item { padding: 2px 0; }
        QTreeWidget::item:selected, QListWidget::item:selected, QTableWidget::item:selected {
            background: %6; color: %7; }
        QHeaderView::section { background: %2; color: %3; border: 0; border-bottom: 1px solid %4;
                               padding: 4px 6px; }
        /* The edges the panels are sized by: seen, and lit when the mouse is over them. */
        QMainWindow::separator { background: %4; width: 5px; height: 5px; border: 0; }
        QMainWindow::separator:hover, QSplitter::handle:hover { background: %6; }
        QSplitter::handle { background: %4; }
        QSplitter::handle:horizontal { width: 5px; }
        QSplitter::handle:vertical { height: 5px; }
        QStatusBar { border-top: 1px solid %4; }
        QLineEdit, QAbstractSpinBox, QComboBox, QKeySequenceEdit {
            background: %8; color: %3; border: 1px solid %4; border-radius: 0px; padding: 3px 6px;
            selection-background-color: %6; selection-color: %7; }
        QLineEdit:focus, QAbstractSpinBox:focus, QComboBox:focus { border-color: %6; }
        QComboBox QAbstractItemView { background: %1; color: %3; border: 1px solid %4;
                                      selection-background-color: %6; selection-color: %7; }
        QPushButton { background: %8; color: %3; border: 1px solid %4; border-radius: 0px;
                      padding: 5px 14px; }
        QPushButton[chip="true"] { padding: 3px 5px; font-size: 11px; }
        QPushButton:hover { border-color: %6; }
        QPushButton:default { border-color: %6; }
        QPushButton:pressed { background: %6; color: %7; }
        QPushButton:disabled { color: %5; }
        QGroupBox { border: 1px solid %4; border-radius: 0px; margin-top: 10px; padding: 10px 8px 8px 8px; }
        QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: %3; }
        QScrollBar:vertical { background: %2; width: 12px; margin: 0; }
        QScrollBar:horizontal { background: %2; height: 12px; margin: 0; }
        QScrollBar::handle { background: %4; border-radius: 0px; min-height: 24px; min-width: 24px;
                             margin: 2px; }
        QScrollBar::handle:hover { background: %5; }
        QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
        QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
        QToolTip { background: %1; color: %3; border: 1px solid %4; padding: 4px; }
        QListWidget#settingsMenu { background: %2; border-right: 1px solid %4; padding: 6px 0; }
        QListWidget#settingsMenu::item { padding: 9px 16px; border-left: 3px solid transparent; }
        QListWidget#settingsMenu::item:selected { background: %1; color: %3;
                                                  border-left: 3px solid %6; font-weight: 600; }
        QFrame#layerBar, QFrame#view3dBar { background: %2; border: 1px solid %4; }
        QFrame#layerBar QToolButton, QFrame#view3dBar QToolButton { padding: 2px 7px; }
        QFrame#contextBar { background: %2; border: 1px solid %4; border-radius: 0px; }
        QLabel#settingsTitle { font-size: 16px; font-weight: 600; }
        QLabel#settingsHint { color: %5; }
    )")
        .arg(background().name(), panel().name(), foreground().name(), border().name(),
             disabled().name(), accent().name(), accentText().name(), raised.name());
    app.setStyleSheet(qss + arrowRules(foreground(), disabled()) + QString::fromLatin1(g_scheme->extra ? g_scheme->extra : ""));
}
