#include "FarModels.h"
#include "Folders.h"
#include "Properties.h"

#include "LengthBox.h"

#include <set>
#include <QCompleter>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QToolButton>
#include "Icons.h"
#include "ctrleda/core/Zones.h"
#include "IconChoice.h"
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidgetItem>
#include <QSpinBox>
#include <QFileDialog>
#include <QFile>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "PartPreview.h"
#include "ctrleda/core/Board.h"
#include "ctrleda/core/SchEdit.h"

using namespace ctrleda::core;

namespace properties {
namespace {

QString tr(const char* text) { return QCoreApplication::translate("Properties", text); }
QString text(const std::string& value) { return QString::fromStdString(value); }

// A dialog with tabs and OK / Cancel under them.
struct Window {
    QDialog dialog;
    QTabWidget* tabs;
    explicit Window(QWidget* parent, const QString& title) : dialog(parent) {
        dialog.setObjectName(QStringLiteral("properties"));
        dialog.setWindowTitle(title);
        auto* layout = new QVBoxLayout(&dialog);
        tabs = new QTabWidget(&dialog);
        tabs->setObjectName(QStringLiteral("propertyTabs"));
        layout->addWidget(tabs);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    }
    QFormLayout* page(const QString& title) {
        auto* widget = new QWidget(tabs);
        auto* form = new QFormLayout(widget);
        tabs->addTab(widget, title);
        return form;
    }
    bool run() { return dialog.exec() == QDialog::Accepted; }
};

QDoubleSpinBox* length(QWidget* parent, const char* name, Coord value, double low = -2000, double high = 2000) {
    auto* box = new LengthBox(parent);  // shown in the units of View -> Units, read in millimetres
    box->setObjectName(QString::fromLatin1(name));
    box->setRange(low, high);
    box->setSingleStep(1.27);
    box->setValue(toMm(value));
    return box;
}

QLineEdit* line(QWidget* parent, const char* name, const std::string& value) {
    auto* edit = new QLineEdit(text(value), parent);
    edit->setObjectName(QString::fromLatin1(name));
    return edit;
}

// A colour written as #rrggbb or picked; empty = the colour told by `empty`.
QHBoxLayout* colourField(QWidget* parent, const std::string& value, const QString& empty, QLineEdit*& colour) {
    colour = new QLineEdit(text(value), parent);
    colour->setObjectName(QStringLiteral("colour"));
    colour->setPlaceholderText(empty);
    auto* pick = new QPushButton(tr("Choose..."), parent);
    QObject::connect(pick, &QPushButton::clicked, colour, [colour = colour, parent] {
        const QColor chosen = QColorDialog::getColor(QColor(colour->text()).isValid() ? QColor(colour->text()) : QColor(0x1e, 0x90, 0xff), parent);
        if (chosen.isValid()) colour->setText(chosen.name());
    });
    auto* row = new QHBoxLayout;
    row->addWidget(colour, 1);
    row->addWidget(pick);
    return row;
}
std::string colourIn(const QLineEdit* colour) {
    const QString written = colour->text().trimmed();
    return written.startsWith(QLatin1Char('#')) && QColor(written).isValid() ? QColor(written).name().toStdString() : std::string();
}

// Name and content of free fields, with an empty row at the end to add one.
QTableWidget* fieldTable(QWidget* parent, const std::map<std::string, std::string>& fields) {
    auto* table = new QTableWidget(static_cast<int>(fields.size()) + 1, 2, parent);
    table->setObjectName(QStringLiteral("fields"));
    table->setHorizontalHeaderLabels({tr("Field"), tr("Content")});
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->hide();
    int row = 0;
    for (const auto& [key, content] : fields) {
        table->setItem(row, 0, new QTableWidgetItem(text(key)));
        table->setItem(row, 1, new QTableWidgetItem(text(content)));
        ++row;
    }
    table->setItem(row, 0, new QTableWidgetItem);
    table->setItem(row, 1, new QTableWidgetItem);
    // Typing into the last row makes a new empty one.
    QObject::connect(table, &QTableWidget::itemChanged, table, [table](QTableWidgetItem* item) {
        if (item->row() == table->rowCount() - 1 && !item->text().trimmed().isEmpty()) {
            const int next = table->rowCount();
            table->blockSignals(true);
            table->setRowCount(next + 1);
            table->setItem(next, 0, new QTableWidgetItem);
            table->setItem(next, 1, new QTableWidgetItem);
            table->blockSignals(false);
        }
    });
    return table;
}

std::map<std::string, std::string> fieldsOf(const QTableWidget* table) {
    std::map<std::string, std::string> fields;
    for (int row = 0; row < table->rowCount(); ++row) {
        const QString key = table->item(row, 0) ? table->item(row, 0)->text().trimmed() : QString();
        if (!key.isEmpty()) {
            fields[key.toStdString()] = table->item(row, 1) ? table->item(row, 1)->text().trimmed().toStdString() : std::string();
        }
    }
    return fields;
}

QTableWidgetItem* fixedItem(const QString& content) {
    auto* item = new QTableWidgetItem(content);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

const PinType kPinTypes[] = {PinType::Unspecified, PinType::Input, PinType::Output, PinType::Bidirectional, PinType::TriState,
                             PinType::Passive, PinType::PowerIn, PinType::PowerOut, PinType::OpenCollector, PinType::NoConnect};

QString pinTypeText(PinType type) {
    switch (type) {
        case PinType::Input: return tr("Input");
        case PinType::Output: return tr("Output");
        case PinType::Bidirectional: return tr("Bidirectional");
        case PinType::TriState: return tr("Tri-state");
        case PinType::Passive: return tr("Passive");
        case PinType::PowerIn: return tr("Power input");
        case PinType::PowerOut: return tr("Power output");
        case PinType::OpenCollector: return tr("Open collector");
        case PinType::NoConnect: return tr("Not connected");
        default: return tr("Unspecified");
    }
}

// The net a point of the sheet belongs to, for showing.
QString netAt(const Schematic& sheet, Point at) {
    // A label put on the point for a moment tells which net it falls into.
    Schematic probe = sheet;
    probe.children.clear();
    probe.boxes.clear();
    const std::string mark = "\x01probe";
    for (const SchLabel& label : sheet.labels) {
        if (label.at == at) return text(label.net);
    }
    const SchConnectivity before = findSchematicNets(probe);
    for (const SchNet& net : before.nets) {
        for (const auto& [reference, pin] : net.pins) {
            const int index = probe.findSymbol(reference);
            if (index < 0) continue;
            for (const SymbolPin& symbolPin : probe.symbols[static_cast<std::size_t>(index)].symbol.pins) {
                if (symbolPin.number == pin && pinPosition(probe.symbols[static_cast<std::size_t>(index)], symbolPin) == at) return text(net.name);
            }
        }
    }
    (void)mark;
    return QString();
}

}  // namespace

bool editSymbol(QWidget* parent, ctrleda::mcp::Session& session, Schematic& sheet, int index, int tab) {
    if (index < 0 || index >= static_cast<int>(sheet.symbols.size())) {
        return false;
    }
    const SchSymbol part = sheet.symbols[static_cast<std::size_t>(index)];
    const bool power = part.symbol.power;
    Window window(parent, tr("Part %1").arg(text(part.reference)));
    window.dialog.resize(720, 560);

    // General
    QFormLayout* general = window.page(tr("General"));
    auto* reference = line(&window.dialog, "reference", part.reference);
    auto* value = line(&window.dialog, "value", part.value);
    auto* footprint = new QComboBox(&window.dialog);
    footprint->setObjectName(QStringLiteral("footprint"));
    footprint->setEditable(true);
    footprint->setInsertPolicy(QComboBox::NoInsert);
    footprint->setMinimumWidth(320);
    // The footprints that fit the symbol come first, as KiCad filters them: as many pads as the symbol has
    // pins and a name of its kind (R_0603 for a resistor R); then the rest. Typing finds a name anywhere in it.
    {
        const std::string prefix = part.symbol.prefix.empty() ? part.symbol.name : part.symbol.prefix;
        std::set<std::string> pinNumbers;
        for (const ctrleda::core::SymbolPin& pin : part.symbol.pins) pinNumbers.insert(pin.number);
        std::vector<std::string> fitting, others;
        for (const auto& [name, entry] : session.library) {
            std::set<std::string> padNumbers;
            for (const ctrleda::core::Pad& pad : entry.pads) {
                if (!pad.name.empty()) padNumbers.insert(pad.name);
            }
            const bool kind = !prefix.empty() && name.rfind(prefix + "_", 0) == 0;
            const bool pins = !pinNumbers.empty() && padNumbers.size() == pinNumbers.size();
            (kind && pins ? fitting : others).push_back(name);
        }
        for (const std::string& name : fitting) footprint->addItem(text(name));
        if (!fitting.empty() && !others.empty()) footprint->insertSeparator(footprint->count());
        for (const std::string& name : others) footprint->addItem(text(name));
        auto* finder = new QCompleter(footprint->model(), footprint);
        finder->setCaseSensitivity(Qt::CaseInsensitive);
        finder->setFilterMode(Qt::MatchContains);
        finder->setCompletionMode(QCompleter::PopupCompletion);
        footprint->setCompleter(finder);
    }
    footprint->setCurrentText(text(part.footprint));
    auto* x = length(&window.dialog, "x", part.position.x);
    auto* y = length(&window.dialog, "y", part.position.y);
    // The turn and the mirror as a row of buttons, as a drawing program has them.
    auto* rotation = new IconChoice({{QString(), tr("Not turned"), QStringLiteral("0°")}, {QString(), tr("Turned by 90°"), QStringLiteral("90°")},
                                     {QString(), tr("Turned by 180°"), QStringLiteral("180°")}, {QString(), tr("Turned by 270°"), QStringLiteral("270°")}},
                                    &window.dialog);
    rotation->setObjectName(QStringLiteral("rotation"));
    rotation->setCurrentIndex(((part.rotation % 360) + 360) % 360 / 90);
    auto* mirror = iconToggle(QStringLiteral("flip-horizontal"), tr("Mirrored left to right"), part.mirror, &window.dialog);
    mirror->setObjectName(QStringLiteral("mirror"));
    static_cast<QHBoxLayout*>(rotation->layout())->insertWidget(4, mirror);
    auto* skip = new QCheckBox(tr("Do not place"), &window.dialog);
    skip->setObjectName(QStringLiteral("doNotPlace"));
    skip->setChecked(part.doNotPlace);
    general->addRow(tr("Symbol"), new QLabel(text(part.symbol.name), &window.dialog));
    // Another unit of the part can be chosen when the library still has the whole symbol.
    auto* unit = new QComboBox(&window.dialog);
    unit->setObjectName(QStringLiteral("unit"));
    const auto whole = session.symbols.find(part.symbol.name);
    const bool switchable = part.symbol.units > 1 && whole != session.symbols.end() && whole->second.units == part.symbol.units;
    if (part.symbol.units > 1) {
        for (int u = 1; u <= part.symbol.units; ++u) {
            SchSymbol named = part;
            named.unit = u;
            unit->addItem(text(referenceText(named)), u);
        }
        unit->setCurrentIndex(part.unit - 1);
        unit->setEnabled(switchable);
        if (!switchable) unit->setToolTip(tr("The library no longer has this symbol with all its units."));
        general->addRow(tr("Unit"), unit);
    } else {
        unit->hide();
    }
    general->addRow(tr("Reference"), reference);
    general->addRow(power ? tr("Net") : tr("Value"), value);
    if (!power) {
        general->addRow(tr("Footprint"), footprint);
    } else {
        footprint->hide();
    }
    general->addRow(tr("X"), x);
    general->addRow(tr("Y"), y);
    general->addRow(tr("Rotation"), rotation);
    if (!power) {
        general->addRow(skip);
    } else {
        skip->hide();
    }

    // Fields
    QFormLayout* fieldPage = window.page(tr("Fields"));
    auto* fields = fieldTable(&window.dialog, part.fields);
    fieldPage->addRow(new QLabel(tr("Manufacturer, part number, datasheet, supplier and anything else. A new field is typed into the last row."), &window.dialog));
    fieldPage->addRow(fields);

    // Pins
    QFormLayout* pinPage = window.page(tr("Pins"));
    auto* pins = new QTableWidget(static_cast<int>(part.symbol.pins.size()), 4, &window.dialog);
    pins->setObjectName(QStringLiteral("pins"));
    pins->setHorizontalHeaderLabels({tr("Number"), tr("Name"), tr("Type"), tr("Hidden")});
    pins->horizontalHeader()->setStretchLastSection(true);
    pins->verticalHeader()->hide();
    for (int row = 0; row < pins->rowCount(); ++row) {
        const SymbolPin& pin = part.symbol.pins[static_cast<std::size_t>(row)];
        pins->setItem(row, 0, fixedItem(text(pin.number)));
        pins->setItem(row, 1, new QTableWidgetItem(text(pin.name)));
        auto* type = new QComboBox(pins);
        for (PinType kind : kPinTypes) type->addItem(pinTypeText(kind), static_cast<int>(kind));
        type->setCurrentIndex(type->findData(static_cast<int>(pin.type)));
        pins->setCellWidget(row, 2, type);
        auto* hidden = new QTableWidgetItem;
        hidden->setFlags((hidden->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        hidden->setCheckState(pin.hidden ? Qt::Checked : Qt::Unchecked);
        pins->setItem(row, 3, hidden);
    }
    pinPage->addRow(pins);

    // Texts
    QFormLayout* textPage = window.page(tr("Texts"));
    auto* showReference = new QCheckBox(tr("Show the reference"), &window.dialog);
    showReference->setObjectName(QStringLiteral("showReference"));
    showReference->setChecked(!part.hideReference);
    auto* pinNames = new QCheckBox(tr("Write the names of the pins"), &window.dialog);
    pinNames->setObjectName(QStringLiteral("pinNames"));
    pinNames->setChecked(!part.symbol.hidePinNames);
    auto* pinNumbers = new QCheckBox(tr("Write the numbers of the pins"), &window.dialog);
    pinNumbers->setObjectName(QStringLiteral("pinNumbers"));
    pinNumbers->setChecked(!part.symbol.hidePinNumbers);
    auto* nameOffset = length(&window.dialog, "pinNameOffset", part.symbol.pinNameOffset, 0, 20);
    nameOffset->setSingleStep(0.1);
    auto* referenceUp = new QCheckBox(tr("Reference written upwards"), &window.dialog);
    referenceUp->setObjectName(QStringLiteral("referenceUpright"));
    referenceUp->setChecked(part.referenceUpright);
    auto* valueUp = new QCheckBox(tr("Value written upwards"), &window.dialog);
    valueUp->setObjectName(QStringLiteral("valueUpright"));
    valueUp->setChecked(part.valueUpright);
    auto* referenceX = length(&window.dialog, "referenceX", part.referenceShift.x);
    auto* referenceY = length(&window.dialog, "referenceY", part.referenceShift.y);
    auto* showValue = new QCheckBox(tr("Show the value"), &window.dialog);
    showValue->setObjectName(QStringLiteral("showValue"));
    showValue->setChecked(!part.hideValue);
    auto* valueX = length(&window.dialog, "valueX", part.valueShift.x);
    auto* valueY = length(&window.dialog, "valueY", part.valueShift.y);
    auto* referenceSize = length(&window.dialog, "referenceSize", part.referenceSize, 0, 50);
    auto* valueSize = length(&window.dialog, "valueSize", part.valueSize, 0, 50);
    for (QDoubleSpinBox* box : {referenceSize, valueSize}) {
        box->setSingleStep(0.1);
        box->setSpecialValueText(tr("as on all parts"));
    }
    auto* reset = new QPushButton(tr("Back to Their Places"), &window.dialog);
    QObject::connect(reset, &QPushButton::clicked, &window.dialog, [=] {
        for (QDoubleSpinBox* box : {referenceX, referenceY, valueX, valueY}) box->setValue(0);
    });
    if (!power) {
        textPage->addRow(showReference);
        textPage->addRow(referenceUp);
        textPage->addRow(tr("Height of the reference"), referenceSize);
        textPage->addRow(tr("Reference moved by X"), referenceX);
        textPage->addRow(tr("Reference moved by Y"), referenceY);
    } else {
        for (QWidget* widget : std::initializer_list<QWidget*>{showReference, referenceUp, referenceSize, referenceX, referenceY}) widget->hide();
    }
    textPage->addRow(showValue);
    textPage->addRow(valueUp);
    textPage->addRow(tr("Height of the value"), valueSize);
    textPage->addRow(tr("Value moved by X"), valueX);
    textPage->addRow(tr("Value moved by Y"), valueY);
    textPage->addRow(reset);
    textPage->addRow(pinNames);
    textPage->addRow(pinNumbers);
    textPage->addRow(tr("Pin names start inside the body by"), nameOffset);

    // Preview
    QFormLayout* previewPage = window.page(tr("Preview"));
    auto* preview = new PartPreview(&window.dialog);
    const auto shown = [&, preview] {
        const auto found = session.library.find(footprint->currentText().trimmed().toStdString());
        const Footprint* pattern = found == session.library.end() ? nullptr : &found->second;
        std::shared_ptr<const Mesh3> model;
        if (pattern) {
            model = pattern->model ? pattern->model : session.findModel(pattern->modelName, pattern->name);
        }
        preview->show(&part.symbol, pattern, model);
    };
    shown();
    QObject::connect(footprint, &QComboBox::currentTextChanged, &window.dialog, [shown](const QString&) { shown(); });
    QObject::connect(&FarModels::instance(), &FarModels::arrived, preview, shown);
    previewPage->addRow(preview);

    window.tabs->setCurrentIndex(tab);
    if (!window.run()) {
        return false;
    }
    const std::string name = reference->text().trimmed().toStdString();
    const int wantedUnit = switchable ? unit->currentData().toInt() : part.unit;
    // Units of the same part share a reference; anything else may not.
    bool taken = false;
    for (std::size_t i = 0; i < sheet.symbols.size(); ++i) {
        const SchSymbol& other = sheet.symbols[i];
        if (static_cast<int>(i) != index && other.reference == name && !other.symbol.power &&
            !(part.symbol.units > 1 && other.symbol.name == part.symbol.name && other.unit != wantedUnit)) {
            taken = true;
        }
    }
    if (name.empty() || (!power && taken)) {
        QMessageBox::warning(parent, window.dialog.windowTitle(), tr("The reference is empty or already used."));
        return false;
    }
    SchSymbol changed = part;
    if (wantedUnit != part.unit) {
        // The pins and the drawing of the other unit, from the library; names and types set here go with the old unit.
        changed.symbol = symbolUnit(whole->second, wantedUnit);
        changed.unit = wantedUnit;
    }
    changed.reference = name;
    changed.value = value->text().trimmed().toStdString();
    changed.position = {fromMm(x->value()), fromMm(y->value())};
    changed.rotation = rotation->currentIndex() * 90;
    changed.mirror = mirror->isChecked();
    if (!power) {
        changed.footprint = footprint->currentText().trimmed().toStdString();
        changed.doNotPlace = skip->isChecked();
        changed.hideReference = !showReference->isChecked();
        changed.referenceUpright = referenceUp->isChecked();
        changed.referenceSize = fromMm(referenceSize->value());
        changed.referenceShift = {fromMm(referenceX->value()), fromMm(referenceY->value())};
    }
    changed.hideValue = !showValue->isChecked();
    changed.symbol.hidePinNames = !pinNames->isChecked();
    changed.symbol.hidePinNumbers = !pinNumbers->isChecked();
    changed.symbol.pinNameOffset = fromMm(nameOffset->value());
    changed.valueUpright = valueUp->isChecked();
    changed.valueSize = fromMm(valueSize->value());
    changed.valueShift = {fromMm(valueX->value()), fromMm(valueY->value())};
    changed.fields = fieldsOf(fields);
    for (int row = 0; row < pins->rowCount() && wantedUnit == part.unit; ++row) {
        SymbolPin& pin = changed.symbol.pins[static_cast<std::size_t>(row)];
        pin.name = pins->item(row, 1)->text().trimmed().toStdString();
        pin.type = static_cast<PinType>(qobject_cast<QComboBox*>(pins->cellWidget(row, 2))->currentData().toInt());
        pin.hidden = pins->item(row, 3)->checkState() == Qt::Checked;
    }
    session.checkpoint();
    const std::string old = sheet.symbols[static_cast<std::size_t>(index)].reference;
    sheet.symbols[static_cast<std::size_t>(index)] = changed;
    if (!power) followReference(session.board, old, changed.reference);   // the part on the board keeps its place
    session.notify();
    return true;
}

LabelForm labelForm(QFormLayout* form, QWidget* parent, const SchLabel& label, const QStringList& names) {
    LabelForm fields;
    fields.name = new QComboBox(parent);
    fields.name->setObjectName(QStringLiteral("net"));
    fields.name->setEditable(true);
    fields.name->addItems(names);
    fields.name->setCurrentText(text(label.net));
    fields.name->setMinimumWidth(260);
    fields.kind = new QComboBox(parent);
    fields.kind->setObjectName(QStringLiteral("kind"));
    fields.kind->addItem(tr("Plain: known on this sheet, written on the wire"), 0);
    fields.kind->addItem(tr("Global: the same net on every sheet"), 1);
    fields.kind->addItem(tr("Hierarchical: to the pin of the same name on this sheet's box"), 2);
    fields.kind->setCurrentIndex(label.global ? 1 : label.hierarchical ? 2 : 0);
    fields.shape = new QComboBox(parent);
    fields.shape->setObjectName(QStringLiteral("shape"));
    fields.shape->addItem(tr("Input"), static_cast<int>(LabelShape::Input));
    fields.shape->addItem(tr("Output"), static_cast<int>(LabelShape::Output));
    fields.shape->addItem(tr("Bidirectional"), static_cast<int>(LabelShape::Bidirectional));
    fields.shape->addItem(tr("Tri-state"), static_cast<int>(LabelShape::TriState));
    fields.shape->addItem(tr("Passive"), static_cast<int>(LabelShape::Passive));
    fields.shape->setCurrentIndex(fields.shape->findData(static_cast<int>(label.shape)));
    fields.shape->setToolTip(tr("What the signal does, shown by the ends of the flag: an input points at the wire, an output away from it."));
    fields.direction = new IconChoice({{QStringLiteral("arrow-auto"), tr("Automatic: away from the part, along the wire")},
                                       {QStringLiteral("arrow-right"), tr("To the right")}, {QStringLiteral("arrow-up"), tr("Up")},
                                       {QStringLiteral("arrow-left"), tr("To the left")}, {QStringLiteral("arrow-down"), tr("Down")}},
                                      parent);
    fields.direction->setObjectName(QStringLiteral("direction"));
    fields.direction->setCurrentIndex(label.rotation < 0 ? 0 : 1 + ((label.rotation % 360) + 360) % 360 / 90);
    const auto kindChanged = [shape = fields.shape, kind = fields.kind] { shape->setEnabled(kind->currentData().toInt() != 0); };
    QObject::connect(fields.kind, &QComboBox::currentIndexChanged, fields.shape, kindChanged);
    kindChanged();
    form->addRow(tr("Name of the net"), fields.name);
    form->addRow(tr("Kind"), fields.kind);
    form->addRow(tr("Shape"), fields.shape);
    form->addRow(tr("Direction"), fields.direction);
    return fields;
}

void LabelForm::read(SchLabel& label) const {
    label.net = name->currentText().trimmed().toStdString();
    label.global = kind->currentData().toInt() == 1;
    label.hierarchical = kind->currentData().toInt() == 2;
    label.shape = static_cast<LabelShape>(shape->currentData().toInt());
    label.rotation = direction->currentIndex() <= 0 ? -1 : (direction->currentIndex() - 1) * 90;
}

bool editLabel(QWidget* parent, ctrleda::mcp::Session& session, Schematic& sheet, int index, const QStringList& names) {
    if (index < 0 || index >= static_cast<int>(sheet.labels.size())) {
        return false;
    }
    const SchLabel label = sheet.labels[static_cast<std::size_t>(index)];
    Window window(parent, tr("Net Name %1").arg(text(label.net)));
    QFormLayout* general = window.page(tr("General"));
    const LabelForm fields = labelForm(general, &window.dialog, label, names);
    auto* x = length(&window.dialog, "x", label.at.x);
    auto* y = length(&window.dialog, "y", label.at.y);
    general->addRow(tr("X"), x);
    general->addRow(tr("Y"), y);
    // What the name joins: the pins of its net.
    QFormLayout* joined = window.page(tr("Connected Pins"));
    auto* list = new QTableWidget(0, 2, &window.dialog);
    list->setHorizontalHeaderLabels({tr("Part"), tr("Pin")});
    list->horizontalHeader()->setStretchLastSection(true);
    list->verticalHeader()->hide();
    for (const SchNet& net : findSchematicNets(session.board.schematic).nets) {
        if (net.name != label.net && net.name.substr(net.name.rfind('/') + 1) != label.net) continue;
        for (const auto& [reference, pin] : net.pins) {
            const int row = list->rowCount();
            list->setRowCount(row + 1);
            list->setItem(row, 0, fixedItem(text(reference)));
            list->setItem(row, 1, fixedItem(text(pin)));
        }
    }
    joined->addRow(list);
    if (!window.run()) {
        return false;
    }
    SchLabel changed = label;
    fields.read(changed);
    if (changed.net.empty()) {
        return false;
    }
    changed.at = {fromMm(x->value()), fromMm(y->value())};
    session.checkpoint();
    sheet.labels[static_cast<std::size_t>(index)] = changed;
    session.notify();
    return true;
}

bool editText(QWidget* parent, ctrleda::mcp::Session& session, Schematic& sheet, int index) {
    if (index < 0 || index >= static_cast<int>(sheet.texts.size())) {
        return false;
    }
    const SchText note = sheet.texts[static_cast<std::size_t>(index)];
    Window window(parent, tr("Text"));
    QFormLayout* general = window.page(tr("General"));
    auto* content = new QPlainTextEdit(text(note.text), &window.dialog);
    content->setObjectName(QStringLiteral("text"));
    content->setMinimumWidth(320);
    content->setTabChangesFocus(true);
    content->setMinimumHeight(QFontMetrics(content->font()).lineSpacing() * 4 + 16);
    auto* size = length(&window.dialog, "size", note.size, 0.5, 50);
    size->setSingleStep(0.1);
    auto* upright = iconToggle(QStringLiteral("text-upright"), tr("Upright (turned by 90°)"), note.rotation == 90, &window.dialog);
    upright->setObjectName(QStringLiteral("upright"));
    auto* x = length(&window.dialog, "x", note.at.x);
    auto* y = length(&window.dialog, "y", note.at.y);
    general->addRow(tr("Text"), content);
    general->addRow(tr("Height of the letters"), size);
    general->addRow(tr("Upright"), upright);
    auto* bold = new QCheckBox(tr("Bold"), &window.dialog);
    bold->setObjectName(QStringLiteral("bold"));
    bold->setChecked(note.bold);
    auto* italic = new QCheckBox(tr("Italic"), &window.dialog);
    italic->setObjectName(QStringLiteral("italic"));
    italic->setChecked(note.italic);
    general->addRow(bold);
    general->addRow(italic);
    general->addRow(tr("X"), x);
    general->addRow(tr("Y"), y);
    if (!window.run() || content->toPlainText().trimmed().isEmpty()) {
        return false;
    }
    session.checkpoint();
    SchText& changed = sheet.texts[static_cast<std::size_t>(index)];
    changed.text = content->toPlainText().trimmed().toStdString();
    changed.size = fromMm(size->value());
    changed.bold = bold->isChecked();
    changed.italic = italic->isChecked();
    changed.rotation = upright->isChecked() ? 90 : 0;
    changed.at = {fromMm(x->value()), fromMm(y->value())};
    session.notify();
    return true;
}

bool editWire(QWidget* parent, ctrleda::mcp::Session& session, Schematic& sheet, int index, const std::vector<int>& also) {
    if (index < 0 || index >= static_cast<int>(sheet.wires.size())) {
        return false;
    }
    const SchWire wire = sheet.wires[static_cast<std::size_t>(index)];
    Window window(parent, wire.bus ? tr("Bus") : tr("Wire"));
    QFormLayout* general = window.page(tr("General"));
    auto* bus = new QCheckBox(tr("Bus (a group of wires)"), &window.dialog);
    bus->setObjectName(QStringLiteral("bus"));
    bus->setChecked(wire.bus);
    auto* ax = length(&window.dialog, "ax", wire.a.x);
    auto* ay = length(&window.dialog, "ay", wire.a.y);
    auto* bx = length(&window.dialog, "bx", wire.b.x);
    auto* by = length(&window.dialog, "by", wire.b.y);
    QString net = netAt(sheet, wire.a);
    if (net.isEmpty()) net = netAt(sheet, wire.b);
    const auto others = std::count_if(also.begin(), also.end(), [&](int w) { return w != index && w >= 0 && w < static_cast<int>(sheet.wires.size()); });
    if (!wire.bus && others == 0) {
        general->addRow(tr("Net"), new QLabel(net.isEmpty() ? tr("(named after one of its pins)") : net, &window.dialog));
    }
    if (others == 0) {
        general->addRow(tr("Start X"), ax);
        general->addRow(tr("Start Y"), ay);
        general->addRow(tr("End X"), bx);
        general->addRow(tr("End Y"), by);
        general->addRow(tr("Length"), new QLabel(QStringLiteral("%1 mm").arg(toMm(std::abs(wire.a.x - wire.b.x) + std::abs(wire.a.y - wire.b.y)), 0, 'f', 2), &window.dialog));
        general->addRow(bus);
    } else {
        // Several wires: only what they can share.
        for (QWidget* one : std::initializer_list<QWidget*>{ax, ay, bx, by, bus}) one->hide();
    }
    // How it is drawn, when not as all the others are.
    auto* width = length(&window.dialog, "width", wire.line.width, 0, 5);
    width->setSingleStep(0.05);
    width->setSpecialValueText(wire.bus ? tr("as the other buses") : tr("as the other wires"));
    auto* stroke = new QComboBox(&window.dialog);
    stroke->setObjectName(QStringLiteral("stroke"));
    stroke->addItem(tr("Solid"), static_cast<int>(SymbolGraphic::Stroke::Default));
    stroke->addItem(tr("Dashed"), static_cast<int>(SymbolGraphic::Stroke::Dashed));
    stroke->addItem(tr("Dotted"), static_cast<int>(SymbolGraphic::Stroke::Dotted));
    stroke->setCurrentIndex(wire.line.stroke == SymbolGraphic::Stroke::Dashed ? 1 : wire.line.stroke == SymbolGraphic::Stroke::Dotted ? 2 : 0);
    QLineEdit* colour = nullptr;
    QHBoxLayout* colourRow = colourField(&window.dialog, wire.line.colour, wire.bus ? tr("as the other buses") : tr("as the other wires"), colour);
    general->addRow(tr("Line"), stroke);
    general->addRow(tr("Width"), width);
    general->addRow(tr("Colour"), colourRow);
    if (others > 0) {
        auto* told = new QLabel(tr("The line, the width and the colour go to all %1 selected wires.").arg(others + 1), &window.dialog);
        told->setWordWrap(true);
        general->addRow(told);
    }
    if (!window.run()) {
        return false;
    }
    session.checkpoint();
    const SchLine line{fromMm(width->value()), colourIn(colour), static_cast<SymbolGraphic::Stroke>(stroke->currentData().toInt())};
    sheet.wires[static_cast<std::size_t>(index)] = {{fromMm(ax->value()), fromMm(ay->value())}, {fromMm(bx->value()), fromMm(by->value())}, bus->isChecked(), line};
    for (int w : also) if (w >= 0 && w < static_cast<int>(sheet.wires.size())) sheet.wires[static_cast<std::size_t>(w)].line = line;
    session.notify();
    return true;
}

bool editBusAliases(QWidget* parent, ctrleda::mcp::Session& session) {
    const std::map<std::string, std::string> before = ctrleda::core::busAliases(session.board.schematic);
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("busAliases"));
    dialog.setWindowTitle(tr("Bus Aliases"));
    dialog.resize(520, 360);
    auto* layout = new QVBoxLayout(&dialog);
    auto* help = new QLabel(tr("A name for a set of signals of a bus. With CTRL = EN PG, a bus named {CTRL} carries EN and PG, "
                               "and PWR{CTRL RST} carries PWR.EN, PWR.PG and PWR.RST. A set may hold ranges such as D[0..7] and other sets."), &dialog);
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* table = new QTableWidget(static_cast<int>(before.size()) + 1, 2, &dialog);
    table->setObjectName(QStringLiteral("sets"));
    table->setHorizontalHeaderLabels({tr("Name"), tr("Signals (separated by spaces)")});
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->hide();
    int row = 0;
    for (const auto& [name, members] : before) {
        table->setItem(row, 0, new QTableWidgetItem(text(name)));
        table->setItem(row, 1, new QTableWidgetItem(text(members)));
        ++row;
    }
    table->setItem(row, 0, new QTableWidgetItem);
    table->setItem(row, 1, new QTableWidgetItem);
    layout->addWidget(table);
    auto* remove = new QPushButton(tr("Remove the Selected Set"), &dialog);
    remove->setObjectName(QStringLiteral("removeSet"));
    layout->addWidget(remove, 0, Qt::AlignLeft);
    auto* wrong = new QLabel(&dialog);
    wrong->setObjectName(QStringLiteral("wrong"));
    wrong->setWordWrap(true);
    layout->addWidget(wrong);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    // What the table says; `problem` tells why it cannot be taken, if it cannot.
    const auto read = [table](QString* problem) {
        std::map<std::string, std::string> sets;
        for (int r = 0; r < table->rowCount(); ++r) {
            const QString name = table->item(r, 0) ? table->item(r, 0)->text().trimmed() : QString();
            QString members = table->item(r, 1) ? table->item(r, 1)->text() : QString();
            members = members.replace(QLatin1Char(','), QLatin1Char(' ')).simplified();
            if (name.isEmpty() && members.isEmpty()) continue;
            QString why;
            if (!ctrleda::core::validBusAliasName(name.toStdString())) {
                why = name.isEmpty() ? tr("The signals %1 have no name of the set.").arg(members)
                                     : tr("%1 cannot name a set: no spaces and none of { } [ ].").arg(name);
            } else if (members.isEmpty()) {
                why = tr("The set %1 has no signals.").arg(name);
            } else if (sets.count(name.toStdString())) {
                why = tr("The set %1 is there twice.").arg(name);
            }
            if (!why.isEmpty()) {
                if (problem && problem->isEmpty()) *problem = why;
                continue;
            }
            sets[name.toStdString()] = members.toStdString();
        }
        return sets;
    };
    const auto check = [=] {
        QString problem;
        read(&problem);
        wrong->setText(problem);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(problem.isEmpty());
    };
    QObject::connect(table, &QTableWidget::itemChanged, table, [table, check](QTableWidgetItem* item) {
        // Typing into the last row makes a new empty one.
        if (item->row() == table->rowCount() - 1 && !item->text().trimmed().isEmpty()) {
            const int next = table->rowCount();
            table->blockSignals(true);
            table->setRowCount(next + 1);
            table->setItem(next, 0, new QTableWidgetItem);
            table->setItem(next, 1, new QTableWidgetItem);
            table->blockSignals(false);
        }
        check();
    });
    QObject::connect(remove, &QPushButton::clicked, table, [table, check] {
        const int current = table->currentRow();
        if (current >= 0 && current < table->rowCount() - 1) {
            table->removeRow(current);
            check();
        }
    });
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    QString problem;
    const std::map<std::string, std::string> after = read(&problem);
    if (!problem.isEmpty() || after == before) {
        return false;
    }
    session.checkpoint();
    ctrleda::core::setBusAliases(session.board.schematic, after);
    session.notify();
    return true;
}

// A line, frame, circle or arc drawn on a sheet: how its line looks.
bool editSheetDrawing(QWidget* parent, ctrleda::mcp::Session& session, Schematic& sheet, int index) {
    if (index < 0 || index >= static_cast<int>(sheet.drawings.size())) {
        return false;
    }
    const SymbolGraphic drawing = sheet.drawings[static_cast<std::size_t>(index)];
    Window window(parent, tr("Drawing"));
    QFormLayout* general = window.page(tr("General"));
    auto* stroke = new QComboBox(&window.dialog);
    stroke->setObjectName(QStringLiteral("stroke"));
    stroke->addItem(tr("Dashed"), static_cast<int>(SymbolGraphic::Stroke::Default));
    stroke->addItem(tr("Solid"), static_cast<int>(SymbolGraphic::Stroke::Solid));
    stroke->addItem(tr("Dotted"), static_cast<int>(SymbolGraphic::Stroke::Dotted));
    stroke->setCurrentIndex(drawing.stroke == SymbolGraphic::Stroke::Solid ? 1 : drawing.stroke == SymbolGraphic::Stroke::Dotted ? 2 : 0);
    auto* width = length(&window.dialog, "width", drawing.width > 0 ? drawing.width : fromMm(0.2), 0.05, 5);
    width->setSingleStep(0.05);
    auto* filled = new QCheckBox(tr("Filled lightly"), &window.dialog);
    filled->setObjectName(QStringLiteral("filled"));
    filled->setChecked(drawing.filled);
    filled->setEnabled(drawing.kind == SymbolGraphic::Kind::Rect || drawing.kind == SymbolGraphic::Kind::Circle || drawing.kind == SymbolGraphic::Kind::Polygon);
    // Its own colour: written as #rrggbb or picked; empty = the colour of the notes.
    QLineEdit* colour = nullptr;
    QHBoxLayout* colourRow = colourField(&window.dialog, drawing.colour, tr("as the notes"), colour);
    general->addRow(tr("Line"), stroke);
    general->addRow(tr("Width"), width);
    general->addRow(tr("Colour"), colourRow);
    general->addRow(filled);
    if (!window.run()) {
        return false;
    }
    session.checkpoint();
    SymbolGraphic& changed = sheet.drawings[static_cast<std::size_t>(index)];
    changed.colour = colourIn(colour);
    changed.stroke = static_cast<SymbolGraphic::Stroke>(stroke->currentData().toInt());
    changed.width = fromMm(width->value()) == fromMm(0.2) ? 0 : fromMm(width->value());
    changed.filled = filled->isEnabled() && filled->isChecked();
    session.notify();
    return true;
}

SchImage readImageFile(QWidget* parent, const QString& path) {
    QFile file(path);
    SchImage image;
    if (file.open(QIODevice::ReadOnly)) image = makeImage(file.readAll().toStdString(), {});
    if (image.data.empty()) QMessageBox::warning(parent, tr("Picture"), tr("This file is no PNG or JPEG picture."));
    return image;
}

bool editImage(QWidget* parent, ctrleda::mcp::Session& session, Schematic& sheet, int index) {
    if (index < 0 || index >= static_cast<int>(sheet.images.size())) return false;
    SchImage image = sheet.images[static_cast<std::size_t>(index)];
    Window window(parent, tr("Picture"));
    QFormLayout* general = window.page(tr("General"));
    auto* x = length(&window.dialog, "x", image.at.x);
    auto* y = length(&window.dialog, "y", image.at.y);
    auto* width = length(&window.dialog, "width", image.width, 0.5, 2000);
    auto* height = new QLabel(&window.dialog);
    height->setObjectName(QStringLiteral("height"));
    const auto showHeight = [&] {
        const double h = static_cast<double>(image.height) * width->value() / std::max(1e-9, toMm(image.width));
        height->setText(QStringLiteral("%1 mm").arg(h, 0, 'f', 2));
    };
    QObject::connect(width, &QDoubleSpinBox::valueChanged, height, showHeight);
    showHeight();
    int pixelsWide = 0, pixelsHigh = 0;
    double dpi = 0;
    imagePixels(image.data, pixelsWide, pixelsHigh, dpi);
    auto* about = new QLabel(QStringLiteral("%1 × %2 px, %3").arg(pixelsWide).arg(pixelsHigh).arg(QString::fromStdString(imageFormat(image.data)).toUpper()), &window.dialog);
    about->setObjectName(QStringLiteral("pixels"));
    auto* other = new QPushButton(tr("Another File..."), &window.dialog);
    other->setObjectName(QStringLiteral("otherFile"));
    QObject::connect(other, &QPushButton::clicked, &window.dialog, [&] {
        const QString path = QFileDialog::getOpenFileName(&window.dialog, tr("Picture"), lastFolder(), tr("Pictures (*.png *.jpg *.jpeg)"));
        if (path.isEmpty()) return;
        const SchImage read = readImageFile(&window.dialog, path);
        if (read.data.empty()) return;
        image.data = read.data;
        image.height = static_cast<Coord>(std::llround(static_cast<double>(read.height) * static_cast<double>(image.width) / static_cast<double>(read.width)));
        imagePixels(image.data, pixelsWide, pixelsHigh, dpi);
        about->setText(QStringLiteral("%1 × %2 px, %3").arg(pixelsWide).arg(pixelsHigh).arg(QString::fromStdString(imageFormat(image.data)).toUpper()));
        showHeight();
    });
    general->addRow(tr("X"), x);
    general->addRow(tr("Y"), y);
    general->addRow(tr("Width"), width);
    general->addRow(tr("Height"), height);
    general->addRow(tr("File"), about);
    general->addRow(other);
    if (!window.run()) return false;
    session.checkpoint();
    SchImage& changed = sheet.images[static_cast<std::size_t>(index)];
    changed = image;
    changed.at = {fromMm(x->value()), fromMm(y->value())};
    changed.height = static_cast<Coord>(std::llround(static_cast<double>(image.height) * fromMm(width->value()) / static_cast<double>(std::max<Coord>(1, image.width))));
    changed.width = fromMm(width->value());
    session.notify();
    return true;
}

bool editTable(QWidget* parent, ctrleda::mcp::Session& session, Schematic& sheet, int index) {
    if (index < 0 || index >= static_cast<int>(sheet.tables.size())) return false;
    SchTable table = sheet.tables[static_cast<std::size_t>(index)];
    Window window(parent, tr("Table"));
    window.dialog.resize(720, 520);
    QFormLayout* general = window.page(tr("General"));
    auto* rows = new QSpinBox(&window.dialog);
    rows->setObjectName(QStringLiteral("rows"));
    rows->setRange(1, 200);
    rows->setValue(static_cast<int>(table.rows.size()));
    auto* columns = new QSpinBox(&window.dialog);
    columns->setObjectName(QStringLiteral("columns"));
    columns->setRange(1, 40);
    columns->setValue(static_cast<int>(table.columns.size()));
    auto* grid = new QTableWidget(rows->value(), columns->value(), &window.dialog);
    grid->setObjectName(QStringLiteral("cells"));
    for (int r = 0; r < grid->rowCount(); ++r) {
        for (int c = 0; c < grid->columnCount(); ++c) grid->setItem(r, c, new QTableWidgetItem(text(table.cells[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)])));
    }
    // Joined cells and how each cell lines up its text, as they are; changed with the buttons over the cells.
    const auto alignmentOf = [](char a) { return Qt::AlignVCenter | (a == 'c' ? Qt::AlignHCenter : a == 'r' ? Qt::AlignRight : Qt::AlignLeft); };
    for (int r = 0; r < grid->rowCount(); ++r) {
        for (int c = 0; c < grid->columnCount(); ++c) grid->item(r, c)->setTextAlignment(alignmentOf(table.alignOf(r, c)));
    }
    for (const SchTable::Merge& m : table.merged) grid->setSpan(m.row, m.column, m.rows, m.columns);
    auto* cellTools = new QWidget(&window.dialog);
    auto* cellRow = new QHBoxLayout(cellTools);
    cellRow->setContentsMargins(0, 0, 0, 0);
    const auto tool = [&](const QString& icon, const QString& tip, const char* name) {
        auto* button = new QToolButton(cellTools);
        button->setIcon(Icons::get(icon));
        button->setToolTip(tip);
        button->setObjectName(QLatin1String(name));
        button->setAutoRaise(true);
        cellRow->addWidget(button);
        return button;
    };
    QToolButton* join = tool(QStringLiteral("table-merge"), tr("Join the selected cells into one"), "mergeCells");
    QToolButton* part = tool(QStringLiteral("table-split"), tr("Split the joined cell again"), "splitCells");
    cellRow->addSpacing(12);
    QToolButton* toLeft = tool(QStringLiteral("text-align-left"), tr("Text to the left"), "alignLeft");
    QToolButton* toMiddle = tool(QStringLiteral("text-align-center"), tr("Text in the middle"), "alignCenter");
    QToolButton* toRight = tool(QStringLiteral("text-align-right"), tr("Text to the right"), "alignRight");
    cellRow->addStretch(1);
    QObject::connect(join, &QToolButton::clicked, grid, [grid] {
        const QList<QTableWidgetSelectionRange> ranges = grid->selectedRanges();
        if (ranges.isEmpty()) return;
        int top = ranges.front().topRow(), left = ranges.front().leftColumn(), bottom = ranges.front().bottomRow(), right = ranges.front().rightColumn();
        for (const QTableWidgetSelectionRange& range : ranges) {
            top = std::min(top, range.topRow()), left = std::min(left, range.leftColumn());
            bottom = std::max(bottom, range.bottomRow()), right = std::max(right, range.rightColumn());
        }
        if (top == bottom && left == right) return;
        grid->setSpan(top, left, bottom - top + 1, right - left + 1);
    });
    QObject::connect(part, &QToolButton::clicked, grid, [grid] {
        const int r = grid->currentRow(), c = grid->currentColumn();
        if (r < 0 || c < 0) return;
        if (grid->rowSpan(r, c) > 1 || grid->columnSpan(r, c) > 1) grid->setSpan(r, c, 1, 1);
    });
    for (const auto& [button, align] : {std::pair{toLeft, 'l'}, std::pair{toMiddle, 'c'}, std::pair{toRight, 'r'}}) {
        const char a = align;
        QObject::connect(button, &QToolButton::clicked, grid, [grid, a, alignmentOf] {
            for (QTableWidgetItem* item : grid->selectedItems()) item->setTextAlignment(alignmentOf(a));
            if (grid->selectedItems().isEmpty() && grid->currentItem()) grid->currentItem()->setTextAlignment(alignmentOf(a));
        });
    }
    QObject::connect(rows, &QSpinBox::valueChanged, grid, [grid](int n) { grid->setRowCount(n); });
    QObject::connect(columns, &QSpinBox::valueChanged, grid, [grid](int n) { grid->setColumnCount(n); });
    // The widths of the columns in millimetres, separated by spaces; the last one is used for new columns.
    QStringList widths;
    for (Coord w : table.columns) widths << QString::number(toMm(w), 'g', 6);
    auto* columnWidths = new QLineEdit(widths.join(QLatin1Char(' ')), &window.dialog);
    columnWidths->setObjectName(QStringLiteral("columnWidths"));
    auto* rowHeight = length(&window.dialog, "rowHeight", table.rows.front(), 1, 100);
    auto* size = length(&window.dialog, "size", table.textSize, 0.5, 20);
    size->setSingleStep(0.1);
    auto* header = iconToggle(QStringLiteral("bold"), tr("The first row in bold"), table.header, &window.dialog);
    header->setObjectName(QStringLiteral("header"));
    auto* x = length(&window.dialog, "x", table.at.x);
    auto* y = length(&window.dialog, "y", table.at.y);
    general->addRow(tr("Rows"), rows);
    general->addRow(tr("Columns"), columns);
    general->addRow(tr("Cells"), cellTools);
    general->addRow(grid);
    general->addRow(tr("Widths of the columns (mm)"), columnWidths);
    general->addRow(tr("Height of the rows"), rowHeight);
    general->addRow(tr("Height of the letters"), size);
    general->addRow(tr("First row"), header);
    general->addRow(tr("X"), x);
    general->addRow(tr("Y"), y);
    if (!window.run()) return false;
    SchTable changed = table;
    changed.resize(grid->rowCount(), grid->columnCount());
    for (int r = 0; r < grid->rowCount(); ++r) {
        for (int c = 0; c < grid->columnCount(); ++c) {
            const QTableWidgetItem* item = grid->item(r, c);
            changed.cells[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] = item ? item->text().toStdString() : std::string();
        }
    }
    changed.align.assign(static_cast<std::size_t>(grid->rowCount()), std::string(static_cast<std::size_t>(grid->columnCount()), 'l'));
    changed.merged.clear();
    for (int r = 0; r < grid->rowCount(); ++r) {
        for (int c = 0; c < grid->columnCount(); ++c) {
            const QTableWidgetItem* item = grid->item(r, c);
            const int a = item ? item->textAlignment() : 0;
            changed.align[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] = (a & Qt::AlignHCenter) ? 'c' : (a & Qt::AlignRight) ? 'r' : 'l';
            const int spanRows = grid->rowSpan(r, c), spanColumns = grid->columnSpan(r, c);
            if ((spanRows > 1 || spanColumns > 1) && !changed.mergeAt(r, c)) changed.merge(r, c, spanRows, spanColumns);
        }
    }
    if (std::all_of(changed.align.begin(), changed.align.end(), [](const std::string& row) { return row.find_first_of("cr") == std::string::npos; })) changed.align.clear();
    const QStringList typed = columnWidths->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int c = 0; c < static_cast<int>(changed.columns.size()); ++c) {
        if (typed.isEmpty()) break;
        bool ok = false;
        const double mm = typed[std::min(c, static_cast<int>(typed.size()) - 1)].toDouble(&ok);
        if (ok && mm > 0) changed.columns[static_cast<std::size_t>(c)] = fromMm(mm);
    }
    for (Coord& row : changed.rows) row = fromMm(rowHeight->value());
    changed.textSize = fromMm(size->value());
    changed.header = header->isChecked();
    changed.at = {fromMm(x->value()), fromMm(y->value())};
    session.checkpoint();
    sheet.tables[static_cast<std::size_t>(index)] = changed;
    session.notify();
    return true;
}

bool editFootprint(QWidget* parent, ctrleda::mcp::Session& session, int index) {
    Board& board = session.board;
    if (index < 0 || index >= static_cast<int>(board.footprints.size())) {
        return false;
    }
    const Footprint part = board.footprints[static_cast<std::size_t>(index)];
    Window window(parent, tr("Footprint %1").arg(text(part.reference)));
    window.dialog.resize(720, 560);

    QFormLayout* general = window.page(tr("General"));
    auto* reference = line(&window.dialog, "reference", part.reference);
    auto* value = line(&window.dialog, "value", part.value);
    auto* x = length(&window.dialog, "x", part.position.x);
    auto* y = length(&window.dialog, "y", part.position.y);
    x->setSingleStep(0.1);
    y->setSingleStep(0.1);
    auto* rotation = new QDoubleSpinBox(&window.dialog);
    rotation->setObjectName(QStringLiteral("rotation"));
    rotation->setRange(-360, 360);
    rotation->setDecimals(2);
    rotation->setSingleStep(90);
    rotation->setSuffix(QStringLiteral(" °"));
    rotation->setValue(part.rotation);
    auto* side = new QComboBox(&window.dialog);
    side->setObjectName(QStringLiteral("side"));
    side->addItems({tr("Front"), tr("Back")});
    side->setCurrentIndex(part.side == Side::Back ? 1 : 0);
    side->setEnabled(false);  // turning a part over is done with Flip, which moves its pads and drawings too
    auto* locked = new QCheckBox(tr("Locked"), &window.dialog);
    locked->setObjectName(QStringLiteral("locked"));
    locked->setChecked(part.locked);
    auto* skip = new QCheckBox(tr("Do not place"), &window.dialog);
    skip->setObjectName(QStringLiteral("doNotPlace"));
    skip->setChecked(part.doNotPlace);
    // The mask and paste openings of this part alone; an empty field leaves them to the rules of the board.
    const auto opening = [&](const char* name, const std::optional<Coord>& value) {
        auto* field = new QLineEdit(value ? LengthBox::tableText(toMm(*value)) + QLatin1Char(' ') + LengthBox::units() : QString(), &window.dialog);
        field->setObjectName(QString::fromLatin1(name));
        field->setPlaceholderText(tr("by the rules of the board"));
        return field;
    };
    auto* maskOpening = opening("maskExpansion", part.maskExpansion);
    auto* pasteOpening = opening("pasteShrink", part.pasteShrink);
    general->addRow(tr("Footprint"), new QLabel(text(part.name), &window.dialog));
    general->addRow(tr("Reference"), reference);
    general->addRow(tr("Value"), value);
    general->addRow(tr("X"), x);
    general->addRow(tr("Y"), y);
    general->addRow(tr("Rotation"), rotation);
    general->addRow(tr("Side"), side);
    general->addRow(locked);
    general->addRow(skip);
    general->addRow(tr("Mask opening larger than the pads by (mm)"), maskOpening);
    general->addRow(tr("Paste opening smaller than the pads by (mm)"), pasteOpening);

    QFormLayout* fieldPage = window.page(tr("Fields"));
    auto* fields = fieldTable(&window.dialog, part.fields);
    fieldPage->addRow(fields);

    QFormLayout* padPage = window.page(tr("Pads"));
    auto* pads = new QTableWidget(static_cast<int>(part.pads.size()), 5, &window.dialog);
    pads->setObjectName(QStringLiteral("pads"));
    pads->setHorizontalHeaderLabels({tr("Pad"), tr("Net"), tr("Shape"), tr("Size"), tr("Drill")});
    pads->horizontalHeader()->setStretchLastSection(true);
    pads->verticalHeader()->hide();
    for (int row = 0; row < pads->rowCount(); ++row) {
        const Pad& pad = part.pads[static_cast<std::size_t>(row)];
        pads->setItem(row, 0, fixedItem(text(pad.name)));
        pads->setItem(row, 1, fixedItem(pad.net > 0 && pad.net < static_cast<int>(board.nets.size()) ? text(board.nets[static_cast<std::size_t>(pad.net)].name) : QString()));
        pads->setItem(row, 2, fixedItem(pad.shape == PadShape::Circle ? tr("Round") : pad.shape == PadShape::Oval ? tr("Oval") : pad.shape == PadShape::RoundRect ? tr("Rounded rectangle") : pad.shape == PadShape::Polygon ? tr("Polygon") : tr("Rectangle")));
        pads->setItem(row, 3, fixedItem(QStringLiteral("%1 × %2 mm").arg(toMm(pad.width), 0, 'f', 3).arg(toMm(pad.height), 0, 'f', 3)));
        pads->setItem(row, 4, fixedItem(padSlot(pad) ? QStringLiteral("%1 x %2 mm").arg(toMm(pad.drill), 0, 'f', 3).arg(toMm(pad.drillHeight), 0, 'f', 3)
                                       : pad.drill > 0 ? QStringLiteral("%1 mm").arg(toMm(pad.drill), 0, 'f', 3) : QString()));
    }
    padPage->addRow(pads);

    QFormLayout* previewPage = window.page(tr("Preview"));
    auto* preview = new PartPreview(&window.dialog);
    const auto showPart = [&session, &part, preview] { preview->show(session.symbolFor(part), &part, part.model ? part.model : session.findModel(part.modelName, part.name)); };
    showPart();
    if (!part.model && !part.modelName.empty()) QObject::connect(&FarModels::instance(), &FarModels::arrived, preview, showPart);
    previewPage->addRow(tr("3D model"), new QLabel(part.model || !part.modelName.empty() ? (part.modelName.empty() ? tr("built in") : text(part.modelName)) : tr("none"), &window.dialog));
    previewPage->addRow(preview);

    if (!window.run()) {
        return false;
    }
    const std::string name = reference->text().trimmed().toStdString();
    const int other = board.findFootprint(name);
    if (name.empty() || (other >= 0 && other != index)) {
        QMessageBox::warning(parent, window.dialog.windowTitle(), tr("The reference is empty or already used."));
        return false;
    }
    session.checkpoint();
    renameParts(board, {{board.footprints[static_cast<std::size_t>(index)].reference, name}});
    Footprint& changed = board.footprints[static_cast<std::size_t>(index)];
    changed.reference = name;
    changed.value = value->text().trimmed().toStdString();
    changed.position = {fromMm(x->value()), fromMm(y->value())};
    changed.rotation = rotation->value();
    changed.locked = locked->isChecked();
    changed.doNotPlace = skip->isChecked();
    for (const auto& [field, slot] : {std::pair<QLineEdit*, std::optional<Coord>*>{maskOpening, &changed.maskExpansion}, {pasteOpening, &changed.pasteShrink}}) {
        bool isNumber = false;
        const double millimetres = LengthBox::tableValue(field->text(), &isNumber);  // in the chosen units, or in those written after the number
        if (isNumber && millimetres >= 0) *slot = fromMm(millimetres);
        else slot->reset();
    }
    changed.fields = fieldsOf(fields);
    session.notify();
    return true;
}

bool editTrack(QWidget* parent, ctrleda::mcp::Session& session, int index) {
    Board& board = session.board;
    if (index < 0 || index >= static_cast<int>(board.tracks.size())) {
        return false;
    }
    const Track track = board.tracks[static_cast<std::size_t>(index)];
    Window window(parent, tr("Track"));
    QFormLayout* general = window.page(tr("General"));
    auto* width = length(&window.dialog, "width", track.width, 0.05, 20);
    width->setSingleStep(0.05);
    auto* layer = new QComboBox(&window.dialog);
    layer->setObjectName(QStringLiteral("layer"));
    for (int i = 0; i < board.copperLayers; ++i) layer->addItem(text(board.layerName(i)));
    layer->setCurrentIndex(track.layer);
    auto* ax = length(&window.dialog, "ax", track.a.x);
    auto* ay = length(&window.dialog, "ay", track.a.y);
    auto* bx = length(&window.dialog, "bx", track.b.x);
    auto* by = length(&window.dialog, "by", track.b.y);
    general->addRow(tr("Net"), new QLabel(track.net > 0 && track.net < static_cast<int>(board.nets.size()) ? text(board.nets[static_cast<std::size_t>(track.net)].name) : tr("none"), &window.dialog));
    general->addRow(tr("Width"), width);
    general->addRow(tr("Layer"), layer);
    general->addRow(tr("Start X"), ax);
    general->addRow(tr("Start Y"), ay);
    general->addRow(tr("End X"), bx);
    general->addRow(tr("End Y"), by);
    general->addRow(tr("Length"), new QLabel(QStringLiteral("%1 mm").arg(std::hypot(toMm(track.a.x - track.b.x), toMm(track.a.y - track.b.y)), 0, 'f', 3), &window.dialog));
    auto* locked = new QCheckBox(tr("Locked: not deleted, stays when the board is unrouted"), &window.dialog);
    locked->setObjectName(QStringLiteral("locked"));
    locked->setChecked(track.locked);
    general->addRow(locked);
    if (!window.run()) {
        return false;
    }
    session.checkpoint();
    Track& changed = board.tracks[static_cast<std::size_t>(index)];
    changed.width = fromMm(width->value());
    changed.layer = layer->currentIndex();
    changed.a = {fromMm(ax->value()), fromMm(ay->value())};
    changed.b = {fromMm(bx->value()), fromMm(by->value())};
    changed.locked = locked->isChecked();
    session.notify();
    return true;
}

bool editVia(QWidget* parent, ctrleda::mcp::Session& session, int index) {
    Board& board = session.board;
    if (index < 0 || index >= static_cast<int>(board.vias.size())) {
        return false;
    }
    const Via via = board.vias[static_cast<std::size_t>(index)];
    Window window(parent, tr("Via"));
    QFormLayout* general = window.page(tr("General"));
    auto* diameter = length(&window.dialog, "diameter", via.diameter, 0.1, 20);
    auto* drill = length(&window.dialog, "drill", via.drill, 0.05, 20);
    diameter->setSingleStep(0.05);
    drill->setSingleStep(0.05);
    auto* x = length(&window.dialog, "x", via.position.x);
    auto* y = length(&window.dialog, "y", via.position.y);
    general->addRow(tr("Net"), new QLabel(via.net > 0 && via.net < static_cast<int>(board.nets.size()) ? text(board.nets[static_cast<std::size_t>(via.net)].name) : tr("none"), &window.dialog));
    general->addRow(tr("Diameter"), diameter);
    general->addRow(tr("Drill"), drill);
    general->addRow(tr("X"), x);
    general->addRow(tr("Y"), y);
    // The layers it joins: the whole board, or only some of it (a blind or buried via).
    auto* from = new QComboBox(&window.dialog);
    auto* to = new QComboBox(&window.dialog);
    from->setObjectName(QStringLiteral("fromLayer"));
    to->setObjectName(QStringLiteral("toLayer"));
    for (int layer = 0; layer < board.copperLayers; ++layer) {
        from->addItem(text(board.layerName(layer)));
        to->addItem(text(board.layerName(layer)));
    }
    from->setCurrentIndex(ctrleda::core::viaFirstLayer(board, via));
    to->setCurrentIndex(ctrleda::core::viaLastLayer(board, via));
    if (board.copperLayers > 2) {
        general->addRow(tr("From the layer"), from);
        general->addRow(tr("To the layer"), to);
    } else {
        from->hide();
        to->hide();
    }
    auto* locked = new QCheckBox(tr("Locked: not deleted, stays when the board is unrouted"), &window.dialog);
    locked->setObjectName(QStringLiteral("locked"));
    locked->setChecked(via.locked);
    general->addRow(locked);
    if (!window.run() || drill->value() >= diameter->value() || from->currentIndex() == to->currentIndex()) {
        return false;
    }
    session.checkpoint();
    Via& changed = board.vias[static_cast<std::size_t>(index)];
    if (board.copperLayers > 2) ctrleda::core::setViaLayers(board, changed, from->currentIndex(), to->currentIndex());
    changed.diameter = fromMm(diameter->value());
    changed.drill = fromMm(drill->value());
    changed.position = {fromMm(x->value()), fromMm(y->value())};
    changed.locked = locked->isChecked();
    session.notify();
    return true;
}

// An area with rules of its own: its name, layer, clearance and narrowest track.
bool editRuleArea(QWidget* parent, ctrleda::mcp::Session& session, int index) {
    Board& board = session.board;
    if (index < 0 || index >= static_cast<int>(board.ruleAreas.size())) {
        return false;
    }
    const RuleArea area = board.ruleAreas[static_cast<std::size_t>(index)];
    Window window(parent, tr("Area with Its Own Rules"));
    QFormLayout* general = window.page(tr("General"));
    auto* name = line(&window.dialog, "name", area.name);
    auto* layer = new QComboBox(&window.dialog);
    layer->setObjectName(QStringLiteral("layer"));
    layer->addItem(tr("Every layer"), -1);
    for (int i = 0; i < board.copperLayers; ++i) layer->addItem(text(board.layerName(i)), i);
    layer->setCurrentIndex(area.layer < 0 ? 0 : area.layer + 1);
    auto* clearance = length(&window.dialog, "clearance", area.clearance, 0, 20);
    auto* width = length(&window.dialog, "minTrackWidth", area.minTrackWidth, 0, 20);
    clearance->setSingleStep(0.05);
    width->setSingleStep(0.05);
    clearance->setSpecialValueText(tr("as on the rest of the board"));
    width->setSpecialValueText(tr("as on the rest of the board"));
    general->addRow(tr("Name"), name);
    general->addRow(tr("Layer"), layer);
    general->addRow(tr("Clearance"), clearance);
    general->addRow(tr("Narrowest track"), width);
    auto* drawn = length(&window.dialog, "trackWidth", area.trackWidth, 0, 20);
    drawn->setSingleStep(0.05);
    drawn->setSpecialValueText(tr("as on the rest of the board"));
    general->addRow(tr("Width of new tracks"), drawn);
    auto* viaDiameter = length(&window.dialog, "viaDiameter", area.viaDiameter, 0, 20);
    auto* viaDrill = length(&window.dialog, "viaDrill", area.viaDrill, 0, 20);
    for (QDoubleSpinBox* spin : {viaDiameter, viaDrill}) {
        spin->setSingleStep(0.05);
        spin->setSpecialValueText(tr("as on the rest of the board"));
    }
    general->addRow(tr("Diameter of new vias"), viaDiameter);
    general->addRow(tr("Drill of new vias"), viaDrill);
    if (!window.run()) {
        return false;
    }
    const bool ownVia = viaDrill->value() > 0 && viaDiameter->value() > viaDrill->value();
    if (!ownVia && (viaDrill->value() > 0 || viaDiameter->value() > 0)) {
        QMessageBox::warning(parent, tr("Area with Its Own Rules"), tr("A via of the area needs a diameter and a smaller drill; the area keeps the vias of the nets."));
    }
    session.checkpoint();
    RuleArea& changed = board.ruleAreas[static_cast<std::size_t>(index)];
    changed.name = name->text().trimmed().toStdString();
    changed.layer = layer->currentData().toInt();
    changed.clearance = fromMm(clearance->value());
    changed.minTrackWidth = fromMm(width->value());
    changed.trackWidth = fromMm(drawn->value());
    changed.viaDiameter = ownVia ? fromMm(viaDiameter->value()) : 0;
    changed.viaDrill = ownVia ? fromMm(viaDrill->value()) : 0;
    session.notify();
    return true;
}

// A keepout area: what it keeps out, on which layer, and its corners in a table.
bool editKeepout(QWidget* parent, ctrleda::mcp::Session& session, int index) {
    Board& board = session.board;
    if (index < 0 || index >= static_cast<int>(board.keepouts.size())) {
        return false;
    }
    const Keepout area = board.keepouts[static_cast<std::size_t>(index)];
    Window window(parent, tr("Keepout Area"));
    QFormLayout* general = window.page(tr("General"));
    auto* layer = new QComboBox(&window.dialog);
    layer->setObjectName(QStringLiteral("layer"));
    layer->addItem(tr("Every layer"), -1);
    for (int i = 0; i < board.copperLayers; ++i) layer->addItem(text(board.layerName(i)), i);
    layer->setCurrentIndex(area.layer < 0 ? 0 : area.layer + 1);
    auto* copper = new QCheckBox(tr("No copper: poured copper stays out"), &window.dialog);
    copper->setObjectName(QStringLiteral("copper"));
    copper->setChecked(area.copper);
    auto* noTracks = new QCheckBox(tr("and no tracks"), &window.dialog);
    noTracks->setObjectName(QStringLiteral("tracks"));
    noTracks->setChecked(area.tracks);
    auto* noVias = new QCheckBox(tr("and no vias"), &window.dialog);
    noVias->setObjectName(QStringLiteral("vias"));
    noVias->setChecked(area.vias);
    for (QCheckBox* box : {noTracks, noVias}) {
        box->setEnabled(area.copper);
        QObject::connect(copper, &QCheckBox::toggled, box, &QWidget::setEnabled);
    }
    auto* parts = new QCheckBox(tr("No parts (on the side of an outer layer, or on both sides)"), &window.dialog);
    parts->setObjectName(QStringLiteral("parts"));
    parts->setChecked(area.parts);
    general->addRow(tr("Layer"), layer);
    general->addRow(copper);
    auto* which = new QHBoxLayout;
    which->addSpacing(20);
    which->addWidget(noTracks);
    which->addWidget(noVias);
    which->addStretch(1);
    general->addRow(which);
    general->addRow(parts);

    QFormLayout* cornerPage = window.page(tr("Corners"));
    auto* corners = new QTableWidget(static_cast<int>(area.outline.size()), 2, &window.dialog);
    corners->setObjectName(QStringLiteral("corners"));
    corners->setHorizontalHeaderLabels({QStringLiteral("X (%1)").arg(LengthBox::units()), QStringLiteral("Y (%1)").arg(LengthBox::units())});
    corners->horizontalHeader()->setStretchLastSection(true);
    for (int row = 0; row < corners->rowCount(); ++row) {
        const Point corner = area.outline[static_cast<std::size_t>(row)];
        corners->setItem(row, 0, new QTableWidgetItem(LengthBox::tableText(toMm(corner.x))));
        corners->setItem(row, 1, new QTableWidgetItem(LengthBox::tableText(toMm(corner.y))));
    }
    cornerPage->addRow(corners);
    auto* more = new QPushButton(tr("Add a Corner"), &window.dialog);
    auto* fewer = new QPushButton(tr("Remove the Corner"), &window.dialog);
    QObject::connect(more, &QPushButton::clicked, corners, [corners] {
        const int row = corners->currentRow() < 0 ? corners->rowCount() : corners->currentRow() + 1;
        corners->insertRow(row);
        const int from = row > 0 ? row - 1 : 0;
        for (int column = 0; column < 2; ++column) {
            corners->setItem(row, column, new QTableWidgetItem(corners->rowCount() > 1 && corners->item(from, column) ? corners->item(from, column)->text() : QStringLiteral("0")));
        }
    });
    QObject::connect(fewer, &QPushButton::clicked, corners, [corners] {
        if (corners->rowCount() > 3 && corners->currentRow() >= 0) corners->removeRow(corners->currentRow());
    });
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(more);
    buttons->addWidget(fewer);
    buttons->addStretch(1);
    cornerPage->addRow(buttons);

    if (!window.run() || (!copper->isChecked() && !parts->isChecked())) {
        return false;
    }
    std::vector<Point> outline;
    for (int row = 0; row < corners->rowCount(); ++row) {
        bool xFine = false, yFine = false;
        const auto number = [&](int column, bool* fine) {
            return corners->item(row, column) ? LengthBox::tableValue(corners->item(row, column)->text(), fine) : 0.0;
        };
        const double x = number(0, &xFine), y = number(1, &yFine);
        if (xFine && yFine) outline.push_back({fromMm(x), fromMm(y)});
    }
    if (outline.size() < 3) {
        return false;
    }
    session.checkpoint();
    Keepout& changed = board.keepouts[static_cast<std::size_t>(index)];
    changed.layer = layer->currentData().toInt();
    changed.copper = copper->isChecked();
    changed.tracks = noTracks->isChecked();
    changed.vias = noVias->isChecked();
    changed.parts = parts->isChecked();
    changed.outline = outline;
    session.notify();
    return true;
}

bool editZone(QWidget* parent, ctrleda::mcp::Session& session, int index, bool fresh) {
    Board& board = session.board;
    if (index < 0 || index >= static_cast<int>(board.zones.size())) return false;
    const Zone zone = board.zones[static_cast<std::size_t>(index)];
    Window window(parent, tr("Copper Pour"));
    window.dialog.setObjectName(QStringLiteral("zone"));
    QFormLayout* general = window.page(tr("General"));
    auto* name = line(&window.dialog, "name", zone.name);
    name->setPlaceholderText(tr("by its net and layer"));
    auto* net = new QComboBox(&window.dialog);
    net->setObjectName(QStringLiteral("net"));
    net->setEditable(true);
    for (std::size_t i = 1; i < board.nets.size(); ++i) net->addItem(text(board.nets[i].name), static_cast<int>(i));
    net->setCurrentIndex(std::max(0, net->findData(zone.net)));
    auto* layer = new QComboBox(&window.dialog);
    layer->setObjectName(QStringLiteral("layer"));
    for (int i = 0; i < board.copperLayers; ++i) layer->addItem(text(board.layerName(i)), i);
    layer->setCurrentIndex(std::clamp(zone.layer, 0, std::max(0, board.copperLayers - 1)));
    auto* priority = new QSpinBox(&window.dialog);
    priority->setObjectName(QStringLiteral("priority"));
    priority->setRange(0, 100);
    priority->setValue(zone.priority);
    priority->setToolTip(tr("Where pours on one layer overlap, the higher number is poured first and keeps its copper"));
    general->addRow(tr("Name"), name);
    general->addRow(tr("Net"), net);
    general->addRow(tr("Layer"), layer);
    general->addRow(tr("Priority"), priority);

    QFormLayout* fill = window.page(tr("Fill"));
    auto* pads = new QComboBox(&window.dialog);
    pads->setObjectName(QStringLiteral("pads"));
    pads->addItems({tr("Solid over the pads"), tr("Thermal relief: four spokes"), tr("Keeps away from the pads")});
    pads->setCurrentIndex(zone.padConnection == Zone::PadConnection::Thermal ? 1 : zone.padConnection == Zone::PadConnection::None ? 2 : 0);
    auto* gap = length(&window.dialog, "thermalGap", zone.thermalGap, 0.05, 5);
    auto* spoke = length(&window.dialog, "spokeWidth", zone.spokeWidth, 0.05, 5);
    const auto thermal = [gap, spoke](int index) {
        gap->setEnabled(index == 1);
        spoke->setEnabled(index == 1);
    };
    thermal(pads->currentIndex());
    QObject::connect(pads, &QComboBox::currentIndexChanged, gap, thermal);
    auto* minWidth = length(&window.dialog, "minWidth", zone.minWidth, 0.05, 5);
    auto* clearance = length(&window.dialog, "clearance", zone.clearance, 0, 10);
    clearance->setSpecialValueText(tr("as the rules say"));
    auto* islands = new QCheckBox(tr("Keep pieces joined to nothing of the net (a logo, a shield)"), &window.dialog);
    islands->setObjectName(QStringLiteral("keepIslands"));
    islands->setChecked(zone.keepIslands);
    auto* solid = new QCheckBox(tr("Copper drawn as it is: the whole outline, keeping no clearance"), &window.dialog);
    solid->setObjectName(QStringLiteral("solid"));
    solid->setChecked(zone.solid);
    auto* hatched = new QCheckBox(tr("Hatched: a grid of strokes instead of solid copper"), &window.dialog);
    hatched->setObjectName(QStringLiteral("hatched"));
    hatched->setChecked(zone.hatched);
    auto* hatchWidth = length(&window.dialog, "hatchWidth", zone.hatchWidth, 0.1, 10);
    auto* hatchGap = length(&window.dialog, "hatchGap", zone.hatchGap, 0.1, 10);
    auto* hatchAngle = new QDoubleSpinBox(&window.dialog);
    hatchAngle->setObjectName(QStringLiteral("hatchAngle"));
    hatchAngle->setRange(-90, 90);
    hatchAngle->setDecimals(1);
    hatchAngle->setSingleStep(15);
    hatchAngle->setSuffix(QStringLiteral(" °"));
    hatchAngle->setValue(zone.hatchAngle > 90 ? zone.hatchAngle - 180 : zone.hatchAngle < -90 ? zone.hatchAngle + 180 : zone.hatchAngle);
    auto* edgeClearance = length(&window.dialog, "edgeClearance", zone.edgeClearance, 0, 10);
    edgeClearance->setSpecialValueText(tr("as the rules say"));
    for (QDoubleSpinBox* box : {gap, spoke, minWidth, clearance, hatchWidth, hatchGap, edgeClearance}) box->setSingleStep(0.05);
    const auto hatching = [hatchWidth, hatchGap, hatchAngle](bool on) {
        hatchWidth->setEnabled(on);
        hatchGap->setEnabled(on);
        hatchAngle->setEnabled(on);
    };
    hatching(zone.hatched);
    QObject::connect(hatched, &QCheckBox::toggled, hatchWidth, hatching);
    fill->addRow(tr("Pads of the net"), pads);
    fill->addRow(tr("Gap around a pad"), gap);
    fill->addRow(tr("Width of a spoke"), spoke);
    fill->addRow(tr("Narrowest copper"), minWidth);
    fill->addRow(tr("Clearance from other nets"), clearance);
    fill->addRow(tr("Clearance from the board edge"), edgeClearance);
    fill->addRow(islands);
    fill->addRow(solid);
    fill->addRow(hatched);
    fill->addRow(tr("Width of the hatch strokes"), hatchWidth);
    fill->addRow(tr("Openings between them"), hatchGap);
    fill->addRow(tr("Angle of the grid"), hatchAngle);

    QFormLayout* cornerPage = window.page(tr("Outline"));
    auto* whole = new QCheckBox(tr("The whole board"), &window.dialog);
    whole->setObjectName(QStringLiteral("wholeBoard"));
    whole->setChecked(zone.outline.size() < 3);
    auto* corners = new QTableWidget(static_cast<int>(zone.outline.size()), 2, &window.dialog);
    corners->setObjectName(QStringLiteral("corners"));
    corners->setHorizontalHeaderLabels({QStringLiteral("X (%1)").arg(LengthBox::units()), QStringLiteral("Y (%1)").arg(LengthBox::units())});
    corners->horizontalHeader()->setStretchLastSection(true);
    for (int row = 0; row < corners->rowCount(); ++row) {
        const Point corner = zone.outline[static_cast<std::size_t>(row)];
        corners->setItem(row, 0, new QTableWidgetItem(LengthBox::tableText(toMm(corner.x))));
        corners->setItem(row, 1, new QTableWidgetItem(LengthBox::tableText(toMm(corner.y))));
    }
    corners->setEnabled(!whole->isChecked());
    QObject::connect(whole, &QCheckBox::toggled, corners, [corners, &board](bool all) {
        corners->setEnabled(!all);
        if (!all && corners->rowCount() < 3) {
            // From the board's outline, to be changed.
            corners->setRowCount(0);
            for (Point p : board.outline) {
                const int row = corners->rowCount();
                corners->insertRow(row);
                corners->setItem(row, 0, new QTableWidgetItem(LengthBox::tableText(toMm(p.x))));
                corners->setItem(row, 1, new QTableWidgetItem(LengthBox::tableText(toMm(p.y))));
            }
        }
    });
    cornerPage->addRow(whole);
    cornerPage->addRow(corners);
    cornerPage->addRow(new QLabel(tr("Corners are also dragged on the board, with the pour selected by its edge."), &window.dialog));

    if (!window.run()) {
        if (fresh) session.takeBack();   // the pour just made goes again
        return false;
    }
    std::vector<Point> outline;
    if (!whole->isChecked()) {
        for (int row = 0; row < corners->rowCount(); ++row) {
            bool xFine = false, yFine = false;
            const auto number = [&](int column, bool* ok) { return corners->item(row, column) ? LengthBox::tableValue(corners->item(row, column)->text(), ok) : 0.0; };
            const double x = number(0, &xFine), y = number(1, &yFine);
            if (xFine && yFine) outline.push_back({fromMm(x), fromMm(y)});
        }
        if (outline.size() < 3) outline.clear();
    }
    // A net typed that the board does not have yet is made.
    int netIndex = net->currentData().toInt();
    if (net->currentText() != net->itemText(net->currentIndex()) || netIndex <= 0) {
        const std::string typed = net->currentText().trimmed().toStdString();
        if (!typed.empty()) netIndex = board.addNet(typed);
    }
    if (!fresh) session.checkpoint();
    Zone& changed = board.zones[static_cast<std::size_t>(index)];
    changed.name = name->text().trimmed().toStdString();
    if (netIndex > 0) changed.net = netIndex;
    changed.layer = layer->currentData().toInt();
    changed.priority = priority->value();
    changed.padConnection = pads->currentIndex() == 1 ? Zone::PadConnection::Thermal : pads->currentIndex() == 2 ? Zone::PadConnection::None : Zone::PadConnection::Solid;
    changed.thermalGap = fromMm(gap->value());
    changed.spokeWidth = fromMm(spoke->value());
    changed.minWidth = fromMm(minWidth->value());
    changed.clearance = fromMm(clearance->value());
    changed.keepIslands = islands->isChecked();
    changed.solid = solid->isChecked();
    changed.hatched = hatched->isChecked();
    changed.hatchWidth = fromMm(hatchWidth->value());
    changed.hatchGap = fromMm(hatchGap->value());
    changed.hatchAngle = hatchAngle->value();
    changed.edgeClearance = fromMm(edgeClearance->value());
    changed.outline = outline;
    fillZones(board);
    session.notify();
    // Nothing to be seen on the board: the reason is told, or it would look as if the pour had not been made.
    if (const Zone& poured = board.zones[static_cast<std::size_t>(index)]; poured.fill.empty() && poured.filled.empty()) {
        auto* box = new QMessageBox(QMessageBox::Information, tr("Copper Pour"),
                                    tr("The pour has no copper yet: %1 has no pad, via or track within it on %2.")
                                        .arg(text(board.nets[static_cast<std::size_t>(poured.net)].name), text(board.layerName(poured.layer))),
                                    QMessageBox::Ok, parent);
        box->setObjectName(QStringLiteral("emptyPour"));
        box->setInformativeText(tr("It fills by itself as soon as something of its net is there. Copper that touches nothing is left out, unless the pour keeps its islands."));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    }
    return true;
}

bool editEnclosure(QWidget* parent, ctrleda::mcp::Session& session, int index) {
    Board& board = session.board;
    if (index < 0 || index >= static_cast<int>(board.parts.size()) || board.parts[static_cast<std::size_t>(index)].wall <= 0) {
        return false;
    }
    const ctrleda::core::MechPart part = board.parts[static_cast<std::size_t>(index)];
    Window window(parent, tr("Enclosure"));
    QFormLayout* general = window.page(tr("General"));
    auto* lid = new QCheckBox(tr("With a lid"), &window.dialog);
    lid->setObjectName(QStringLiteral("lid"));
    lid->setChecked(part.lid);
    general->addRow(lid);

    // The openings: which wall, where on it, how large. All in millimetres.
    QFormLayout* openPage = window.page(tr("Openings"));
    const QStringList sides = {QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("near"), QStringLiteral("far"), QStringLiteral("lid")};
    const QStringList sideNames = {tr("Left wall"), tr("Right wall"), tr("Near wall"), tr("Far wall"), tr("Lid")};
    auto* table = new QTableWidget(0, 6, &window.dialog);
    table->setObjectName(QStringLiteral("openings"));
    const auto in = [](const QString& name) { return name + QStringLiteral(" (") + LengthBox::units() + QLatin1Char(')'); };
    table->setHorizontalHeaderLabels({tr("Where"), in(tr("Along")), in(tr("Up")), in(tr("Width")), in(tr("Height")), tr("Circle")});
    table->horizontalHeader()->setStretchLastSection(true);
    const auto addRow = [table, sides, sideNames](const ctrleda::core::MechPart::Opening& opening) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto* side = new QComboBox(table);
        side->addItems(sideNames);
        side->setCurrentIndex(std::max<int>(0, static_cast<int>(sides.indexOf(QString::fromStdString(opening.side)))));
        table->setCellWidget(row, 0, side);
        const Coord values[] = {opening.along, opening.up, opening.width, opening.height};
        for (int column = 1; column < 5; ++column) table->setItem(row, column, new QTableWidgetItem(LengthBox::tableText(toMm(values[column - 1]))));
        auto* round = new QTableWidgetItem;
        round->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        round->setCheckState(opening.round ? Qt::Checked : Qt::Unchecked);
        table->setItem(row, 5, round);
    };
    for (const ctrleda::core::MechPart::Opening& opening : part.openings) addRow(opening);
    openPage->addRow(table);
    auto* more = new QPushButton(tr("Add an Opening"), &window.dialog);
    more->setObjectName(QStringLiteral("addOpening"));
    auto* fewer = new QPushButton(tr("Remove the Opening"), &window.dialog);
    QObject::connect(more, &QPushButton::clicked, table, [addRow, part] {
        ctrleda::core::MechPart::Opening opening;
        opening.up = part.sizeZ / 2;
        opening.width = fromMm(10);
        opening.height = fromMm(5);
        addRow(opening);
    });
    QObject::connect(fewer, &QPushButton::clicked, table, [table] {
        if (table->currentRow() >= 0) table->removeRow(table->currentRow());
    });
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(more);
    buttons->addWidget(fewer);
    buttons->addStretch(1);
    openPage->addRow(buttons);
    openPage->addRow(new QLabel(tr("Along: the middle of the opening from the middle of the wall. Up: its middle above the floor.\n"
                                   "On the lid, along is X and up is Y from the middle of the lid.\n"
                                   "Circle: the opening is a circle (an ellipse) inside the width and the height."), &window.dialog));

    if (!window.run()) {
        return false;
    }
    std::vector<ctrleda::core::MechPart::Opening> openings;
    for (int row = 0; row < table->rowCount(); ++row) {
        const auto number = [&](int column) {
            return table->item(row, column) ? LengthBox::tableValue(table->item(row, column)->text()) : 0.0;
        };
        ctrleda::core::MechPart::Opening opening;
        const auto* side = qobject_cast<QComboBox*>(table->cellWidget(row, 0));
        opening.side = sides[side ? side->currentIndex() : 0].toStdString();
        opening.along = fromMm(number(1));
        opening.up = fromMm(number(2));
        opening.width = fromMm(number(3));
        opening.height = fromMm(number(4));
        opening.round = table->item(row, 5) && table->item(row, 5)->checkState() == Qt::Checked;
        if (opening.width > 0 && opening.height > 0) openings.push_back(opening);
    }
    session.checkpoint();
    ctrleda::core::MechPart& changed = board.parts[static_cast<std::size_t>(index)];
    changed.lid = lid->isChecked();
    changed.openings = openings;
    session.notify();
    return true;
}

}  // namespace properties
