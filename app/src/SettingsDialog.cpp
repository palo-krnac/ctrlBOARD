#include "SettingsDialog.h"

#include <algorithm>
#include <map>

#include "Theme.h"
#include "Translator.h"
#include "ctrlboard/io/Style.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(const Settings& settings, const std::vector<Command>& commands, QWidget* parent)
    : QDialog(parent), m_settings(settings), m_commands(commands) {
    setObjectName(QStringLiteral("settings"));
    setWindowTitle(tr("Settings"));
    resize(860, 600);
    auto* layout = new QVBoxLayout(this);
    auto* row = new QHBoxLayout;
    m_chapters = new QListWidget(this);
    m_chapters->setObjectName(QStringLiteral("chapters"));
    m_chapters->setFixedWidth(190);
    m_pages = new QStackedWidget(this);
    row->addWidget(m_chapters);
    row->addWidget(m_pages, 1);
    layout->addLayout(row, 1);
    m_chapters->addItem(tr("Mouse"));
    m_pages->addWidget(mousePage());
    m_chapters->addItem(tr("Keyboard Shortcuts"));
    m_pages->addWidget(keyboardPage());
    m_chapters->addItem(tr("Appearance and Language"));
    m_pages->addWidget(appearancePage());
    connect(m_chapters, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    m_chapters->setCurrentRow(0);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void SettingsDialog::showChapter(int chapter) {
    m_chapters->setCurrentRow(std::clamp(chapter, 0, m_chapters->count() - 1));
}

QWidget* SettingsDialog::appearancePage() {
    auto* page = new QWidget(this);
    auto* form = new QFormLayout(page);
    m_scheme = new QComboBox(page);
    m_scheme->setObjectName(QStringLiteral("scheme"));
    for (const QString& id : Theme::schemeIds()) {
        m_scheme->addItem(Theme::schemeName(id), id);
    }
    m_scheme->setCurrentIndex(std::max(0, m_scheme->findData(m_settings.scheme)));
    m_colours = new QComboBox(page);
    m_colours->setObjectName(QStringLiteral("drawingColours"));
    for (const std::string& id : ctrlboard::io::drawingStyleIds()) {
        m_colours->addItem(QString::fromStdString(ctrlboard::io::drawingStyle(id).name), QString::fromStdString(id));
    }
    m_colours->setCurrentIndex(std::max(0, m_colours->findData(m_settings.drawingColours)));
    // The two letterings of strokes, as KiCad writes its texts, then every font of the system.
    m_font = new QComboBox(page);
    m_font->setObjectName(QStringLiteral("drawingFont"));
    m_font->addItem(tr("osifont, strokes (ISO 3098)"), QStringLiteral("osifont"));
    m_font->addItem(tr("KiCad, strokes (newstroke)"), QStringLiteral("KiCad"));
    m_font->insertSeparator(m_font->count());
    for (const QString& family : QFontDatabase::families()) {
        if (family.compare(QStringLiteral("osifont"), Qt::CaseInsensitive) != 0) m_font->addItem(family, family);
    }
    if (m_font->findData(m_settings.drawingFont) < 0) m_font->addItem(m_settings.drawingFont, m_settings.drawingFont);
    m_font->setCurrentIndex(m_font->findData(m_settings.drawingFont));
    m_language = new QComboBox(page);
    m_language->setObjectName(QStringLiteral("language"));
    m_language->addItem(tr("Language of the system"), QStringLiteral("auto"));
    for (const QString& code : TableTranslator::available()) {
        m_language->addItem(TableTranslator::nativeName(code), code);
    }
    m_language->setCurrentIndex(std::max(0, m_language->findData(m_settings.language)));
    form->addRow(tr("Window colours"), m_scheme);
    form->addRow(tr("Drawing colours"), m_colours);
    form->addRow(tr("Drawing font"), m_font);
    form->addRow(tr("Language"), m_language);
    form->addRow(new QLabel(tr("The language changes when ctrlBOARD is started again."), page));
    const auto chosen = [this] { emit appearanceChosen(m_scheme->currentData().toString(), m_colours->currentData().toString(), m_font->currentData().toString()); };
    connect(m_scheme, &QComboBox::activated, this, chosen);
    connect(m_colours, &QComboBox::activated, this, chosen);
    connect(m_font, &QComboBox::activated, this, chosen);
    return page;
}

QWidget* SettingsDialog::mousePage() {
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    auto* drags = new QGroupBox(tr("Dragging in the 3D view"), page);
    auto* form = new QFormLayout(drags);
    const QString names[3] = {tr("Turn the view"), tr("Slide the picture"), tr("Zoom")};
    const MouseBinding* bindings[3] = {&m_settings.rotate, &m_settings.pan, &m_settings.zoom};
    for (int i = 0; i < 3; ++i) {
        m_button[i] = new QComboBox(drags);
        m_button[i]->setObjectName(QStringLiteral("button%1").arg(i));
        m_button[i]->addItem(tr("Middle button"), static_cast<int>(Qt::MiddleButton));
        m_button[i]->addItem(tr("Right button"), static_cast<int>(Qt::RightButton));
        m_button[i]->setCurrentIndex(std::max(0, m_button[i]->findData(static_cast<int>(bindings[i]->button))));
        m_modifier[i] = new QComboBox(drags);
        m_modifier[i]->setObjectName(QStringLiteral("modifier%1").arg(i));
        m_modifier[i]->addItem(tr("alone"), static_cast<int>(Qt::NoModifier));
        m_modifier[i]->addItem(tr("with Ctrl"), static_cast<int>(Qt::ControlModifier));
        m_modifier[i]->addItem(tr("with Shift"), static_cast<int>(Qt::ShiftModifier));
        m_modifier[i]->addItem(tr("with Alt"), static_cast<int>(Qt::AltModifier));
        m_modifier[i]->setCurrentIndex(std::max(0, m_modifier[i]->findData(static_cast<int>(bindings[i]->modifier))));
        auto* pair = new QHBoxLayout;
        pair->addWidget(m_button[i]);
        pair->addWidget(m_modifier[i]);
        form->addRow(names[i], pair);
    }
    m_rotateSpeed = new QDoubleSpinBox(drags);
    m_rotateSpeed->setObjectName(QStringLiteral("rotateSpeed"));
    m_rotateSpeed->setRange(0.05, 3.0);
    m_rotateSpeed->setSingleStep(0.05);
    m_rotateSpeed->setSuffix(tr(" ° per pixel"));
    m_rotateSpeed->setValue(m_settings.rotateSpeed);
    form->addRow(tr("Turning speed"), m_rotateSpeed);
    auto* note = new QLabel(tr("The right button alone always slides the picture, and a drag with the left button over an empty place "
                               "turns the 3D view. A double-click with the middle button shows the whole board."), drags);
    note->setWordWrap(true);
    form->addRow(note);
    column->addWidget(drags);

    auto* wheel = new QGroupBox(tr("Wheel"), page);
    auto* wheelForm = new QFormLayout(wheel);
    m_wheelStep = new QSpinBox(wheel);
    m_wheelStep->setObjectName(QStringLiteral("wheelStep"));
    m_wheelStep->setRange(2, 60);
    m_wheelStep->setSuffix(QStringLiteral(" %"));
    m_wheelStep->setValue(m_settings.wheelStep);
    m_invertWheel = new QCheckBox(tr("Turn the wheel the other way round"), wheel);
    m_invertWheel->setObjectName(QStringLiteral("invertWheel"));
    m_invertWheel->setChecked(m_settings.invertWheel);
    m_zoomToCursor = new QCheckBox(tr("Zoom to the place under the cursor"), wheel);
    m_zoomToCursor->setObjectName(QStringLiteral("zoomToCursor"));
    m_zoomToCursor->setChecked(m_settings.zoomToCursor);
    wheelForm->addRow(tr("Zoom per notch"), m_wheelStep);
    wheelForm->addRow(m_invertWheel);
    wheelForm->addRow(m_zoomToCursor);
    column->addWidget(wheel);

    auto* back = new QPushButton(tr("As It Came"), page);
    connect(back, &QPushButton::clicked, this, [this] {
        const Settings fresh;
        const MouseBinding usual[3] = {fresh.rotate, fresh.pan, fresh.zoom};
        for (int i = 0; i < 3; ++i) {
            m_button[i]->setCurrentIndex(m_button[i]->findData(static_cast<int>(usual[i].button)));
            m_modifier[i]->setCurrentIndex(m_modifier[i]->findData(static_cast<int>(usual[i].modifier)));
        }
        m_rotateSpeed->setValue(fresh.rotateSpeed);
        m_wheelStep->setValue(fresh.wheelStep);
        m_invertWheel->setChecked(fresh.invertWheel);
        m_zoomToCursor->setChecked(fresh.zoomToCursor);
    });
    column->addWidget(back, 0, Qt::AlignLeft);
    column->addStretch(1);
    return page;
}

QWidget* SettingsDialog::keyboardPage() {
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    auto* filter = new QLineEdit(page);
    filter->setPlaceholderText(tr("Search a command"));
    column->addWidget(filter);
    m_keys = new QTableWidget(static_cast<int>(m_commands.size()), 3, page);
    m_keys->setObjectName(QStringLiteral("shortcuts"));
    m_keys->setHorizontalHeaderLabels({tr("Command"), tr("Shortcut"), tr("Comes with")});
    m_keys->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_keys->verticalHeader()->hide();
    m_keys->setSelectionMode(QAbstractItemView::NoSelection);
    for (int row = 0; row < m_keys->rowCount(); ++row) {
        const Command& command = m_commands[static_cast<std::size_t>(row)];
        auto* name = new QTableWidgetItem(command.text);
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        m_keys->setItem(row, 0, name);
        const auto found = m_settings.shortcuts.find(command.id);
        auto* edit = new QKeySequenceEdit(found != m_settings.shortcuts.end() ? found->second : command.usual, m_keys);
        connect(edit, &QKeySequenceEdit::keySequenceChanged, this, [this] { checkShortcuts(); });
        m_keys->setCellWidget(row, 1, edit);
        auto* usual = new QTableWidgetItem(command.usual.toString(QKeySequence::NativeText));
        usual->setFlags(usual->flags() & ~Qt::ItemIsEditable);
        m_keys->setItem(row, 2, usual);
    }
    m_keys->setColumnWidth(1, 200);
    column->addWidget(m_keys, 1);
    connect(filter, &QLineEdit::textChanged, this, [this](const QString& words) {
        for (int row = 0; row < m_keys->rowCount(); ++row) {
            m_keys->setRowHidden(row, !m_keys->item(row, 0)->text().contains(words.trimmed(), Qt::CaseInsensitive));
        }
    });
    m_clash = new QLabel(page);
    m_clash->setObjectName(QStringLiteral("clash"));
    m_clash->setWordWrap(true);
    column->addWidget(m_clash);
    auto* note = new QLabel(tr("Click a shortcut and press the new keys. Backspace leaves the command without one."), page);
    note->setWordWrap(true);
    column->addWidget(note);
    // Keys as people know them from another program: put into the table, kept only on OK. Commands the
    // preset does not name go back to the keys they came with.
    auto* preset = new QComboBox(page);
    preset->setObjectName(QStringLiteral("preset"));
    preset->addItem(tr("Keys as in..."));
    preset->addItem(QStringLiteral("KiCad"), QStringLiteral("kicad"));
    preset->addItem(QStringLiteral("Altium Designer"), QStringLiteral("altium"));
    preset->addItem(QStringLiteral("EAGLE"), QStringLiteral("eagle"));
    connect(preset, &QComboBox::activated, this, [this, preset](int index) {
        const QString program = preset->itemData(index).toString();
        if (program.isEmpty()) return;
        std::map<QString, QKeySequence> keys;
        if (program == QLatin1String("kicad")) {
            // KiCad: F flips a part to the other side, Home fits the view, Alt+3 opens the 3D view. The keys
            // for tracks, wires, rotating, properties and the schematic tools are the same here as there.
            keys = {
                {QStringLiteral("Flip / Mirror"), QKeySequence(Qt::Key_F)},
                {QStringLiteral("Fit"), QKeySequence(Qt::Key_Home)},
                {QStringLiteral("Properties..."), QKeySequence(Qt::Key_E)},
                {QStringLiteral("Rotate"), QKeySequence(Qt::Key_R)},
                {QStringLiteral("3D"), QKeySequence(Qt::ALT | Qt::Key_3)},
                {QStringLiteral("Lock / Unlock"), QKeySequence(Qt::Key_L)},
            };
        } else if (program == QLatin1String("altium")) {
            // Altium Designer: Space turns, L puts a part on the other side, V then F fits the view,
            // P then P places a part, P then N a net name, T D R runs the rule check; 2 and 3 are the same.
            keys = {
                {QStringLiteral("Rotate"), QKeySequence(Qt::Key_Space)},
                {QStringLiteral("Flip / Mirror"), QKeySequence(Qt::Key_L)},
                {QStringLiteral("Lock / Unlock"), QKeySequence()},
                {QStringLiteral("Fit"), QKeySequence(Qt::Key_V, Qt::Key_F)},
                {QStringLiteral("Place Part..."), QKeySequence(Qt::Key_P, Qt::Key_P)},
                {QStringLiteral("Net Name"), QKeySequence(Qt::Key_P, Qt::Key_N)},
                {QStringLiteral("Check Rules"), QKeySequence(Qt::Key_T, Qt::Key_D, Qt::Key_R)},
                {QStringLiteral("Properties..."), QKeySequence(Qt::Key_F11)},
                {QStringLiteral("Check Collisions"), QKeySequence(Qt::SHIFT | Qt::Key_F11)},
            };
        } else {
            // EAGLE: Alt+F2 fits the window, F9 and F10 undo and redo; the checks move to Shift.
            keys = {
                {QStringLiteral("Fit"), QKeySequence(Qt::ALT | Qt::Key_F2)},
                {QStringLiteral("Undo"), QKeySequence(Qt::Key_F9)},
                {QStringLiteral("Redo"), QKeySequence(Qt::Key_F10)},
                {QStringLiteral("Autoroute"), QKeySequence(Qt::SHIFT | Qt::Key_F9)},
                {QStringLiteral("Check Rules"), QKeySequence(Qt::SHIFT | Qt::Key_F10)},
            };
        }
        for (int row = 0; row < m_keys->rowCount(); ++row) {
            const Command& command = m_commands[static_cast<std::size_t>(row)];
            const auto found = keys.find(command.id);
            qobject_cast<QKeySequenceEdit*>(m_keys->cellWidget(row, 1))->setKeySequence(found != keys.end() ? found->second : command.usual);
        }
        checkShortcuts();
    });
    column->addWidget(preset, 0, Qt::AlignLeft);
    auto* back = new QPushButton(tr("All As They Came"), page);
    connect(back, &QPushButton::clicked, this, [this] {
        for (int row = 0; row < m_keys->rowCount(); ++row) {
            qobject_cast<QKeySequenceEdit*>(m_keys->cellWidget(row, 1))->setKeySequence(m_commands[static_cast<std::size_t>(row)].usual);
        }
    });
    column->addWidget(back, 0, Qt::AlignLeft);
    checkShortcuts();
    return page;
}

// Two commands on the same keys: said, not forbidden (some work in one view only).
void SettingsDialog::checkShortcuts() {
    QStringList clashes;
    for (int a = 0; a < m_keys->rowCount(); ++a) {
        const QKeySequence first = qobject_cast<QKeySequenceEdit*>(m_keys->cellWidget(a, 1))->keySequence();
        if (first.isEmpty()) continue;
        for (int b = a + 1; b < m_keys->rowCount(); ++b) {
            if (qobject_cast<QKeySequenceEdit*>(m_keys->cellWidget(b, 1))->keySequence() == first) {
                clashes << tr("%1: %2 and %3").arg(first.toString(QKeySequence::NativeText), m_keys->item(a, 0)->text(), m_keys->item(b, 0)->text());
            }
        }
    }
    m_clash->setText(clashes.isEmpty() ? QString() : tr("The same keys twice — ") + clashes.join(QStringLiteral("; ")));
}

Settings SettingsDialog::settings() const {
    Settings result = m_settings;
    MouseBinding* bindings[3] = {&result.rotate, &result.pan, &result.zoom};
    for (int i = 0; i < 3; ++i) {
        bindings[i]->button = static_cast<Qt::MouseButton>(m_button[i]->currentData().toInt());
        bindings[i]->modifier = static_cast<Qt::KeyboardModifier>(m_modifier[i]->currentData().toInt());
    }
    result.scheme = m_scheme->currentData().toString();
    result.drawingColours = m_colours->currentData().toString();
    result.drawingFont = m_font->currentData().toString();
    result.language = m_language->currentData().toString();
    result.rotateSpeed = m_rotateSpeed->value();
    result.wheelStep = m_wheelStep->value();
    result.invertWheel = m_invertWheel->isChecked();
    result.zoomToCursor = m_zoomToCursor->isChecked();
    result.shortcuts.clear();
    for (int row = 0; row < m_keys->rowCount(); ++row) {
        const Command& command = m_commands[static_cast<std::size_t>(row)];
        const QKeySequence keys = qobject_cast<QKeySequenceEdit*>(m_keys->cellWidget(row, 1))->keySequence();
        if (keys != command.usual) {
            result.shortcuts[command.id] = keys;
        }
    }
    return result;
}
