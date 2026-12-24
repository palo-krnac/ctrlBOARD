#include "SettingsDialog.h"

#include "Recovery.h"

#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/io/Style.h"

#include <QCoreApplication>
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
#include <QColorDialog>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QScrollArea>
#include <QSvgRenderer>
#include <QDir>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(const Settings& settings, const std::vector<Command>& commands, QWidget* parent)
    : QDialog(parent), m_settings(settings), m_commands(commands) {
    setObjectName(QStringLiteral("settings"));
    setWindowTitle(tr("Settings"));
    resize(960, 680);
    auto* layout = new QVBoxLayout(this);
    auto* row = new QHBoxLayout;
    m_chapters = new QListWidget(this);
    m_chapters->setObjectName(QStringLiteral("chapters"));
    m_chapters->setFixedWidth(190);
    m_pages = new QStackedWidget(this);
    row->addWidget(m_chapters);
    row->addWidget(m_pages, 1);
    layout->addLayout(row, 1);
    m_changes = m_settings.drawingChanges;
    m_chapters->addItem(tr("Mouse"));
    m_chapters->addItem(tr("Keyboard Shortcuts"));
    m_chapters->addItem(tr("Appearance and Language"));
    m_chapters->addItem(tr("Colours and Lines"));
    m_chapters->addItem(tr("Profiles"));
    m_chapters->addItem(tr("Saving"));
    buildPages();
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
        m_colours->addItem(QCoreApplication::translate("Style", ctrlboard::io::drawingStyle(id).name.c_str()), QString::fromStdString(id));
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
    connect(m_scheme, &QComboBox::activated, this, [this] { lookChanged(); });
    // Other drawing colours: the changes made to the ones before go with them.
    connect(m_colours, &QComboBox::activated, this, [this] {
        m_changes.clear();
        showColours();
        lookChanged();
    });
    connect(m_font, &QComboBox::activated, this, [this] { lookChanged(); });
    return page;
}

namespace {

// What each setting of the drawings is called, in the order shown; 0 schematic, 1 board.
struct ColourName {
    const char* key;
    const char* name;
    int group;
};
const ColourName kColourNames[] = {
    {"paper", QT_TRANSLATE_NOOP("SettingsDialog", "Paper"), 0},
    {"frame", QT_TRANSLATE_NOOP("SettingsDialog", "Frame and title block"), 0},
    {"wire", QT_TRANSLATE_NOOP("SettingsDialog", "Wires"), 0},
    {"junction", QT_TRANSLATE_NOOP("SettingsDialog", "Junctions"), 0},
    {"bus", QT_TRANSLATE_NOOP("SettingsDialog", "Buses"), 0},
    {"symbol", QT_TRANSLATE_NOOP("SettingsDialog", "Outlines of the bodies"), 0},
    {"symbolFill", QT_TRANSLATE_NOOP("SettingsDialog", "Inside of the bodies"), 0},
    {"pin", QT_TRANSLATE_NOOP("SettingsDialog", "Pins"), 0},
    {"pinName", QT_TRANSLATE_NOOP("SettingsDialog", "Names of the pins"), 0},
    {"pinNumber", QT_TRANSLATE_NOOP("SettingsDialog", "Numbers of the pins"), 0},
    {"reference", QT_TRANSLATE_NOOP("SettingsDialog", "References (R1, U3)"), 0},
    {"value", QT_TRANSLATE_NOOP("SettingsDialog", "Values"), 0},
    {"power", QT_TRANSLATE_NOOP("SettingsDialog", "Power symbols"), 0},
    {"netName", QT_TRANSLATE_NOOP("SettingsDialog", "Net names"), 0},
    {"label", QT_TRANSLATE_NOOP("SettingsDialog", "Flags of global net names"), 0},
    {"labelText", QT_TRANSLATE_NOOP("SettingsDialog", "Letters and edges of the flags"), 0},
    {"hierLabel", QT_TRANSLATE_NOOP("SettingsDialog", "Hierarchical net names"), 0},
    {"noConnect", QT_TRANSLATE_NOOP("SettingsDialog", "Pins left open (×)"), 0},
    {"sheet", QT_TRANSLATE_NOOP("SettingsDialog", "Sheets inside the sheet"), 0},
    {"notes", QT_TRANSLATE_NOOP("SettingsDialog", "Notes and drawings"), 0},
    {"text", QT_TRANSLATE_NOOP("SettingsDialog", "Other texts"), 0},
    {"wireWidth", QT_TRANSLATE_NOOP("SettingsDialog", "Width of the wires"), 0},
    {"busWidth", QT_TRANSLATE_NOOP("SettingsDialog", "Width of the buses"), 0},
    {"symbolWidth", QT_TRANSLATE_NOOP("SettingsDialog", "Width of the outlines"), 0},
    {"pinWidth", QT_TRANSLATE_NOOP("SettingsDialog", "Width of the pins"), 0},
    {"powerWidth", QT_TRANSLATE_NOOP("SettingsDialog", "Width of the power symbols"), 0},
    {"junctionSize", QT_TRANSLATE_NOOP("SettingsDialog", "Dot where wires join"), 0},
    {"referenceSize", QT_TRANSLATE_NOOP("SettingsDialog", "Size of the references"), 0},
    {"valueSize", QT_TRANSLATE_NOOP("SettingsDialog", "Size of the values"), 0},
    {"pinNameSize", QT_TRANSLATE_NOOP("SettingsDialog", "Size of the pin names"), 0},
    {"pinNumberSize", QT_TRANSLATE_NOOP("SettingsDialog", "Size of the pin numbers"), 0},
    {"labelSize", QT_TRANSLATE_NOOP("SettingsDialog", "Size of the net names"), 0},
    {"canvas", QT_TRANSLATE_NOOP("SettingsDialog", "Around the board"), 1},
    {"board", QT_TRANSLATE_NOOP("SettingsDialog", "Board"), 1},
    {"outline", QT_TRANSLATE_NOOP("SettingsDialog", "Board outline"), 1},
    {"front", QT_TRANSLATE_NOOP("SettingsDialog", "Front copper"), 1},
    {"back", QT_TRANSLATE_NOOP("SettingsDialog", "Back copper"), 1},
    {"inner1", QT_TRANSLATE_NOOP("SettingsDialog", "Inner copper 1"), 1},
    {"inner2", QT_TRANSLATE_NOOP("SettingsDialog", "Inner copper 2"), 1},
    {"inner3", QT_TRANSLATE_NOOP("SettingsDialog", "Inner copper 3"), 1},
    {"inner4", QT_TRANSLATE_NOOP("SettingsDialog", "Inner copper 4"), 1},
    {"via", QT_TRANSLATE_NOOP("SettingsDialog", "Vias"), 1},
    {"throughPad", QT_TRANSLATE_NOOP("SettingsDialog", "Through-hole pads"), 1},
    {"airwire", QT_TRANSLATE_NOOP("SettingsDialog", "Connections to route"), 1},
    {"boardText", QT_TRANSLATE_NOOP("SettingsDialog", "Texts on the board"), 1},
    {"silk", QT_TRANSLATE_NOOP("SettingsDialog", "Silkscreen, front"), 1},
    {"silkBack", QT_TRANSLATE_NOOP("SettingsDialog", "Silkscreen, back"), 1},
    {"fab", QT_TRANSLATE_NOOP("SettingsDialog", "Fabrication outlines"), 1},
    {"courtyard", QT_TRANSLATE_NOOP("SettingsDialog", "Courtyards"), 1},
    {"drawing", QT_TRANSLATE_NOOP("SettingsDialog", "Drawings"), 1},
};

// A colour of the style by its key, as it is drawn: one not set is the colour it falls back on.
std::string colourOf(const ctrlboard::io::DrawingStyle& style, const std::string& key) {
    using S = ctrlboard::io::DrawingStyle;
    if (key.size() == 6 && key.rfind("inner", 0) == 0) return style.inner[key[5] - '1'];
    if (key == "value" || key == "pinName" || key == "notes") return S::orElse(key == "value" ? style.value : key == "pinName" ? style.pinName : style.notes, style.text);
    if (key == "junction") return S::orElse(style.junction, style.wire);
    if (key == "noConnect") return S::orElse(style.noConnect, style.pin);
    if (key == "sheet") return S::orElse(style.sheet, style.symbol);
    if (key == "netName") return S::orElse(style.netName, style.label);
    if (key == "hierLabel") return S::orElse(style.hierLabel, S::orElse(style.sheet, style.symbol));
    for (const ctrlboard::io::StyleSetting& setting : ctrlboard::io::styleSettings()) {
        if (key == setting.key && setting.colour) return style.*setting.colour;
    }
    return "#000000";
}

// A small schematic that shows every colour: a resistor, a capacitor and an LED, a chip with named
// pins, power, ground, a net name and a pin left open.
ctrlboard::core::Schematic sampleSchematic() {
    using namespace ctrlboard::core;
    Schematic schematic;
    schematic.frame = builtinFrame("None");
    const auto place = [&](const SymbolDef& symbol, const std::string& reference, const std::string& value, double x, double y, int rotation = 0) {
        SchSymbol part;
        part.symbol = symbol;
        part.reference = reference;
        part.value = value;
        part.position = {fromMm(x), fromMm(y)};
        part.rotation = rotation;
        schematic.symbols.push_back(part);
        return schematic.symbols.size() - 1;
    };
    const auto& basic = builtinSymbols();
    SymbolDef chip;
    chip.name = "SENSOR";
    chip.prefix = "U";
    chip.graphics.push_back({SymbolGraphic::Kind::Rect, {fromMm(-5.08), fromMm(-5.08)}, {fromMm(5.08), fromMm(5.08)}});
    chip.pins = {{"1", "VCC", {fromMm(-7.62), fromMm(2.54)}, 0, fromMm(2.54)},
                 {"2", "GND", {fromMm(-7.62), fromMm(-2.54)}, 0, fromMm(2.54)},
                 {"3", "OUT", {fromMm(7.62), fromMm(2.54)}, 180, fromMm(2.54)},
                 {"4", "NC", {fromMm(7.62), fromMm(-2.54)}, 180, fromMm(2.54)}};
    const std::size_t u = place(chip, "U1", "SENSOR", 0, 0);
    const std::size_t r = place(basic.at("R"), "R1", "10k", 15.24, 0);
    const std::size_t c = place(basic.at("C"), "C1", "100nF", -15.24, -2.54);
    place(basic.at("LED"), "D1", "red", 25.4, 0);
    const std::size_t power = place(basic.at("PWR"), "#PWR1", "+3V3", -12.7, 10.16);
    place(basic.at("GND"), "#PWR2", "GND", -12.7, -10.16);
    const auto pinAt = [&](std::size_t part, int index) {
        const SchSymbol& symbol = schematic.symbols[part];
        return pinPosition(symbol, symbol.symbol.pins[static_cast<std::size_t>(index)]);
    };
    const Point vcc = pinAt(u, 0), gnd = pinAt(u, 1), out = pinAt(u, 2), open = pinAt(u, 3);
    const Point rTop = pinAt(r, 0);
    schematic.wires.push_back({vcc, {pinAt(power, 0).x, vcc.y}});
    schematic.wires.push_back({{pinAt(power, 0).x, vcc.y}, pinAt(power, 0)});
    schematic.wires.push_back({gnd, {pinAt(power, 0).x, gnd.y}});
    schematic.wires.push_back({{pinAt(power, 0).x, gnd.y}, {pinAt(power, 0).x, fromMm(-10.16)}});
    schematic.wires.push_back({pinAt(c, 0), {pinAt(c, 0).x, vcc.y}});
    schematic.wires.push_back({pinAt(c, 1), {pinAt(c, 1).x, gnd.y}});
    schematic.wires.push_back({out, {rTop.x, out.y}});
    schematic.wires.push_back({{rTop.x, out.y}, rTop});
    schematic.noConnects.push_back(open);
    schematic.labels.push_back({"SIGNAL", {out.x + fromMm(2.54), out.y}, false});
    SchLabel global{"VBUS", {fromMm(-25.4), fromMm(7.62)}, true};
    global.shape = LabelShape::Input;
    global.rotation = 0;
    schematic.labels.push_back(global);
    schematic.wires.push_back({{fromMm(-25.4), fromMm(7.62)}, {pinAt(power, 0).x - fromMm(7.62), fromMm(7.62)}});
    SchLabel out2{"LED", {pinAt(r, 1).x, pinAt(r, 1).y - fromMm(5.08)}};
    out2.hierarchical = true;
    out2.shape = LabelShape::Output;
    schematic.wires.push_back({pinAt(r, 1), out2.at});
    schematic.labels.push_back(out2);
    schematic.wires.push_back({{fromMm(-25.4), fromMm(-7.62)}, {fromMm(-17.78), fromMm(-7.62)}, true});
    schematic.texts.push_back({"Note", {fromMm(-25.4), fromMm(-12.7)}});
    return schematic;
}

}  // namespace

ctrlboard::io::DrawingStyle SettingsDialog::currentStyle() const {
    return ctrlboard::io::styleWithChanges(ctrlboard::io::drawingStyle(m_colours->currentData().toString().toStdString()), m_changes.toStdString());
}

QWidget* SettingsDialog::coloursPage() {
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    // The picture first: every change is seen at once.
    m_preview = new QLabel(page);
    m_preview->setObjectName(QStringLiteral("colourPreview"));
    m_preview->setMinimumHeight(190);
    m_preview->setAlignment(Qt::AlignCenter);
    column->addWidget(m_preview);
    auto* scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* inside = new QWidget(scroll);
    auto* groups = new QHBoxLayout(inside);
    QFormLayout* forms[2];
    const QString titles[2] = {tr("Schematic"), tr("Board")};
    for (int g = 0; g < 2; ++g) {
        auto* box = new QGroupBox(titles[g], inside);
        forms[g] = new QFormLayout(box);
        groups->addWidget(box, 1, Qt::AlignTop);
    }
    m_colourButtons.clear();
    m_sizeBoxes.clear();
    for (const ColourName& entry : kColourNames) {
        const std::string key = entry.key;
        const QString name = tr(entry.name);
        bool isNumber = false;
        for (const ctrlboard::io::StyleSetting& setting : ctrlboard::io::styleSettings()) {
            if (key == setting.key) isNumber = setting.number != nullptr;
        }
        if (isNumber) {
            auto* box = new QDoubleSpinBox(inside);
            box->setObjectName(QStringLiteral("size:") + QString::fromStdString(key));
            box->setRange(0.05, 10);
            if (key == "pinWidth" || key == "powerWidth") {   // 0: as thick as what they belong to
                box->setRange(0, 10);
                box->setSpecialValueText(key == "pinWidth" ? tr("as the outlines") : tr("as the wires"));
            }
            box->setDecimals(3);
            box->setSingleStep(key.find("Width") != std::string::npos ? 0.05 : 0.1);
            box->setSuffix(QStringLiteral(" mm"));
            connect(box, &QDoubleSpinBox::valueChanged, this, [this, key](double value) {
                if (!m_showing) setSize(key, value);
            });
            m_sizeBoxes[key] = box;
            forms[entry.group]->addRow(name, box);
        } else {
            auto* button = new QPushButton(inside);
            button->setObjectName(QStringLiteral("colour:") + QString::fromStdString(key));
            button->setMinimumWidth(110);
            connect(button, &QPushButton::clicked, this, [this, key, name] {
                const QColor chosen = QColorDialog::getColor(colour(key), this, name);
                if (chosen.isValid()) setColour(key, chosen);
            });
            m_colourButtons[key] = button;
            forms[entry.group]->addRow(name, button);
        }
    }
    scroll->setWidget(inside);
    column->addWidget(scroll, 1);
    auto* reset = new QPushButton(tr("Back to the Colours as They Come"), page);
    reset->setObjectName(QStringLiteral("resetColours"));
    connect(reset, &QPushButton::clicked, this, &SettingsDialog::resetColours);
    column->addWidget(reset, 0, Qt::AlignLeft);
    return page;
}

void SettingsDialog::showColours() {
    if (!m_preview) return;
    const ctrlboard::io::DrawingStyle style = currentStyle();
    m_showing = true;
    for (const auto& [key, button] : m_colourButtons) {
        const QColor shown(QString::fromStdString(colourOf(style, key)));
        QPixmap swatch(28, 14);
        swatch.fill(shown);
        button->setIcon(QIcon(swatch));
        button->setText(shown.name());
    }
    for (const auto& [key, box] : m_sizeBoxes) {
        for (const ctrlboard::io::StyleSetting& setting : ctrlboard::io::styleSettings()) {
            if (key == setting.key && setting.number) box->setValue(style.*setting.number);
        }
    }
    m_showing = false;
    // The small schematic in these colours, in the font chosen.
    ctrlboard::io::DrawingStyle drawn = style;
    drawn.font = m_font ? m_font->currentData().toString().toStdString() : style.font;
    drawn.singleFont = true;
    QSvgRenderer renderer(QByteArray::fromStdString(ctrlboard::io::renderSchematicSvg(sampleSchematic(), drawn)));
    const QSize size(std::max(360, m_preview->width() - 8), std::max(170, m_preview->height() - 8));
    QSizeF picture = renderer.defaultSize();
    picture.scale(size, Qt::KeepAspectRatio);
    QImage image(picture.toSize() * devicePixelRatio(), QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(devicePixelRatio());
    image.fill(QColor(QString::fromStdString(style.paper)));
    QPainter painter(&image);
    renderer.render(&painter, QRectF(QPointF(0, 0), picture));
    painter.end();
    m_preview->setPixmap(QPixmap::fromImage(image));
}

void SettingsDialog::lookChanged() {
    showColours();
    emit appearanceChosen(m_scheme->currentData().toString(), m_colours->currentData().toString(), m_font->currentData().toString(), m_changes);
}

QColor SettingsDialog::colour(const std::string& key) const { return QColor(QString::fromStdString(colourOf(currentStyle(), key))); }

void SettingsDialog::setColour(const std::string& key, const QColor& chosen) {
    ctrlboard::io::DrawingStyle style = currentStyle();
    const std::string hex = chosen.name().toStdString();
    if (key.size() == 6 && key.rfind("inner", 0) == 0) {
        style.inner[key[5] - '1'] = hex;
    } else {
        for (const ctrlboard::io::StyleSetting& setting : ctrlboard::io::styleSettings()) {
            if (key == setting.key && setting.colour) style.*setting.colour = hex;
        }
    }
    m_changes = QString::fromStdString(ctrlboard::io::styleChanges(style, ctrlboard::io::drawingStyle(m_colours->currentData().toString().toStdString())));
    lookChanged();
}

void SettingsDialog::setSize(const std::string& key, double millimetres) {
    ctrlboard::io::DrawingStyle style = currentStyle();
    for (const ctrlboard::io::StyleSetting& setting : ctrlboard::io::styleSettings()) {
        if (key == setting.key && setting.number) style.*setting.number = millimetres;
    }
    m_changes = QString::fromStdString(ctrlboard::io::styleChanges(style, ctrlboard::io::drawingStyle(m_colours->currentData().toString().toStdString())));
    lookChanged();
}

void SettingsDialog::resetColours() {
    m_changes.clear();
    lookChanged();
}

QWidget* SettingsDialog::profilesPage() {
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    auto* hint = new QLabel(tr("A profile keeps every setting - the look, the colours, the font, the mouse, the shortcuts, the "
                               "libraries - under a name. Save several, change between them, take them to another computer."),
                            page);
    hint->setWordWrap(true);
    column->addWidget(hint);
    m_profiles = new QListWidget(page);
    m_profiles->setObjectName(QStringLiteral("profiles"));
    column->addWidget(m_profiles, 1);
    auto* buttons = new QHBoxLayout;
    const auto button = [&](const QString& text, const char* name) {
        auto* b = new QPushButton(text, page);
        b->setObjectName(QString::fromLatin1(name));
        buttons->addWidget(b);
        return b;
    };
    const auto selected = [this] { return m_profiles->currentItem() ? m_profiles->currentItem()->text() : QString(); };
    connect(button(tr("Save as a Profile..."), "saveProfile"), &QPushButton::clicked, this, [this, selected] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Profile"), tr("Name of the profile:"), QLineEdit::Normal, selected(), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        if (QFileInfo::exists(Settings::profilePath(name)) &&
            QMessageBox::question(this, tr("Profile"), tr("The profile %1 is there already. Write over it?").arg(name)) != QMessageBox::Yes) {
            return;
        }
        saveProfile(name);
    });
    connect(button(tr("Use"), "useProfile"), &QPushButton::clicked, this, [this, selected] {
        if (!selected().isEmpty()) useProfile(selected());
    });
    connect(m_profiles, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) { useProfile(item->text()); });
    connect(button(tr("Delete"), "removeProfile"), &QPushButton::clicked, this, [this, selected] {
        const QString name = selected();
        if (!name.isEmpty() && QMessageBox::question(this, tr("Profile"), tr("Delete the profile %1? It cannot be taken back.").arg(name)) == QMessageBox::Yes) {
            removeProfile(name);
        }
    });
    connect(button(tr("Export..."), "exportProfile"), &QPushButton::clicked, this, [this, selected] {
        const QString name = selected().isEmpty() ? tr("ctrlBOARD settings") : selected();
        const QString path = QFileDialog::getSaveFileName(this, tr("Export the Profile"), QDir::home().filePath(name + QStringLiteral(".ctrlprofile")),
                                                          tr("ctrlBOARD profile (*.ctrlprofile)"));
        if (!path.isEmpty() && !exportProfile(selected(), path)) QMessageBox::warning(this, tr("Profile"), tr("The file could not be written."));
    });
    connect(button(tr("Import..."), "importProfile"), &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Import a Profile"), QDir::homePath(), tr("ctrlBOARD profile (*.ctrlprofile)"));
        if (!path.isEmpty() && importProfile(path).isEmpty()) QMessageBox::warning(this, tr("Profile"), tr("This is not a profile of ctrlBOARD."));
    });
    buttons->addStretch(1);
    column->addLayout(buttons);
    auto* where = new QLabel(tr("Kept in %1").arg(QDir::toNativeSeparators(Settings::profileFolder())), page);
    where->setObjectName(QStringLiteral("settingsHint"));
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    column->addWidget(where);
    fillProfiles();
    return page;
}

void SettingsDialog::fillProfiles(const QString& select) {
    if (!m_profiles) return;
    m_profiles->clear();
    m_profiles->addItems(Settings::profileNames());
    const QList<QListWidgetItem*> found = m_profiles->findItems(select, Qt::MatchExactly);
    if (!found.isEmpty()) m_profiles->setCurrentItem(found.first());
}

bool SettingsDialog::saveProfile(const QString& name) {
    QFile file(Settings::profilePath(name));
    if (name.trimmed().isEmpty() || !file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    file.write(settings().toJson());
    file.close();
    fillProfiles(QFileInfo(file.fileName()).completeBaseName());
    return true;
}

bool SettingsDialog::useProfile(const QString& name) {
    QFile file(Settings::profilePath(name));
    Settings read;
    if (!file.open(QIODevice::ReadOnly) || !Settings::fromJson(file.readAll(), read)) return false;
    m_settings = read;
    m_changes = read.drawingChanges;
    buildPages();
    fillProfiles(name);
    lookChanged();
    return true;
}

bool SettingsDialog::removeProfile(const QString& name) {
    const bool removed = QFile::remove(Settings::profilePath(name));
    fillProfiles();
    return removed;
}

bool SettingsDialog::exportProfile(const QString& name, const QString& path) const {
    // A profile as it is kept, or, with none chosen, the settings in this window.
    QByteArray text;
    if (!name.isEmpty()) {
        QFile kept(Settings::profilePath(name));
        if (!kept.open(QIODevice::ReadOnly)) return false;
        text = kept.readAll();
    } else {
        text = settings().toJson();
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return file.write(text) == text.size();
}

QString SettingsDialog::importProfile(const QString& path) {
    QFile file(path);
    Settings read;
    if (!file.open(QIODevice::ReadOnly)) return QString();
    const QByteArray text = file.readAll();
    if (!Settings::fromJson(text, read)) return QString();
    const QString name = QFileInfo(path).completeBaseName();
    QFile kept(Settings::profilePath(name));
    if (!kept.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QString();
    kept.write(text);
    kept.close();
    useProfile(name);
    return name;
}

// Saving: how often a copy of unsaved work is kept for the case the program ends without saving it.
QWidget* SettingsDialog::savingPage() {
    auto* page = new QWidget(this);
    auto* form = new QFormLayout(page);
    m_autosave = new QSpinBox(page);
    m_autosave->setObjectName(QStringLiteral("autosaveMinutes"));
    m_autosave->setRange(0, 60);
    m_autosave->setSuffix(tr(" min"));
    m_autosave->setSpecialValueText(tr("Never"));
    m_autosave->setValue(m_settings.autosaveMinutes);
    form->addRow(tr("Copy of unsaved changes every"), m_autosave);
    auto* about = new QLabel(tr("The copy is kept in %1 and deleted when the board is saved or closed. If ctrlBOARD ends without "
                                "saving (a crash, a power cut), it offers the copy at the next start.")
                                 .arg(QDir::toNativeSeparators(Recovery::folder())), page);
    about->setWordWrap(true);
    form->addRow(about);
    auto* whole = new QLabel(tr("A board is saved whole or not at all: the file is written beside the old one and takes its place only when it is complete."), page);
    whole->setWordWrap(true);
    form->addRow(whole);
    return page;
}

// The chapters, made anew from m_settings: when the window opens and when a profile is used.
void SettingsDialog::buildPages() {
    const int shown = m_pages->currentIndex();
    while (m_pages->count() > 0) {
        QWidget* old = m_pages->widget(0);
        m_pages->removeWidget(old);
        old->deleteLater();
    }
    m_preview = nullptr;
    m_profiles = nullptr;
    m_pages->addWidget(mousePage());
    m_pages->addWidget(keyboardPage());
    m_pages->addWidget(appearancePage());
    m_pages->addWidget(coloursPage());
    m_pages->addWidget(profilesPage());
    m_pages->addWidget(savingPage());
    if (shown >= 0) m_pages->setCurrentIndex(shown);
    showColours();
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
    preset->addItem(tr("ctrlBOARD up to 0.7"), QStringLiteral("before"));
    connect(preset, &QComboBox::activated, this, [this, preset](int index) {
        const QString program = preset->itemData(index).toString();
        if (program.isEmpty()) return;
        std::map<QString, QKeySequence> keys;
        if (program == QLatin1String("kicad")) {
            // KiCad: F flips a part to the other side, Home fits the view, Alt+3 opens the 3D view. The keys
            // for tracks, wires, rotating, properties, vias (V), layers (+, -, Page Up, Page Down) and the
            // schematic tools are the same here as there.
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
                // * takes the track being drawn to the next signal layer, with a via.
                {QStringLiteral("Next Copper Layer"), QKeySequence(Qt::Key_Asterisk)},
                {QStringLiteral("3D"), QKeySequence(Qt::Key_3)},
            };
        } else if (program == QLatin1String("before")) {
            // The keys ctrlBOARD came with before it took those of KiCad.
            keys = {
                {QStringLiteral("Flip / Mirror"), QKeySequence(Qt::Key_B)},
                {QStringLiteral("Fit"), QKeySequence(Qt::Key_F)},
                {QStringLiteral("3D"), QKeySequence(Qt::Key_3)},
                {QStringLiteral("Schematic tool: sch-bus"), QKeySequence(Qt::SHIFT | Qt::Key_B)},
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
    result.drawingChanges = m_changes;
    result.language = m_language->currentData().toString();
    result.autosaveMinutes = m_autosave->value();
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
