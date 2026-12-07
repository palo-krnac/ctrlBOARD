#include "LibraryEditor.h"

#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "Appearance.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/step/Step.h"

using namespace ctrlboard::core;

namespace {

constexpr int kListLimit = 500;
const QColor kAccent(0xff, 0x9d, 0x3c);

// A cell that is chosen from a few words.
class ChoiceDelegate : public QStyledItemDelegate {
public:
    ChoiceDelegate(QStringList choices, QObject* parent) : QStyledItemDelegate(parent), m_choices(std::move(choices)) {}
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const override {
        auto* box = new QComboBox(parent);
        box->addItems(m_choices);
        return box;
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        static_cast<QComboBox*>(editor)->setCurrentText(index.data().toString());
    }
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override {
        model->setData(index, static_cast<QComboBox*>(editor)->currentText());
    }

private:
    QStringList m_choices;
};

QStringList padTypes() { return {LibraryEditor::tr("SMD"), LibraryEditor::tr("Through hole"), LibraryEditor::tr("Hole without copper")}; }
QStringList padShapes() { return {LibraryEditor::tr("Rectangle"), LibraryEditor::tr("Circle"), LibraryEditor::tr("Oval")}; }
QStringList directions() { return {LibraryEditor::tr("Body to the right"), LibraryEditor::tr("Body above"), LibraryEditor::tr("Body to the left"), LibraryEditor::tr("Body below")}; }
QStringList graphicKinds() { return {LibraryEditor::tr("Line"), LibraryEditor::tr("Rectangle"), LibraryEditor::tr("Circle")}; }
QStringList yesNo() { return {LibraryEditor::tr("No"), LibraryEditor::tr("Yes")}; }

QString mmText(Coord value) {
    QString text = QString::number(toMm(value), 'f', 3);
    while (text.contains('.') && (text.endsWith('0') || text.endsWith('.'))) {
        const bool dot = text.endsWith('.');
        text.chop(1);
        if (dot) {
            break;
        }
    }
    return text;
}

Coord mmValue(const QTableWidget* table, int row, int column) {
    const QTableWidgetItem* item = table->item(row, column);
    return item ? fromMm(item->text().replace(',', '.').toDouble()) : 0;
}

QString cell(const QTableWidget* table, int row, int column) {
    const QTableWidgetItem* item = table->item(row, column);
    return item ? item->text().trimmed() : QString();
}

int choice(const QTableWidget* table, int row, int column, const QStringList& choices) {
    return std::max(0, static_cast<int>(choices.indexOf(cell(table, row, column))));
}

Point pinInner(const SymbolPin& pin) {
    switch (((pin.angle % 360) + 360) % 360) {
        case 90: return {pin.at.x, pin.at.y + pin.length};
        case 180: return {pin.at.x - pin.length, pin.at.y};
        case 270: return {pin.at.x, pin.at.y - pin.length};
        default: return {pin.at.x + pin.length, pin.at.y};
    }
}

}  // namespace

// ---- the editor -------------------------------------------------------------------

QString LibraryEditor::ownLibraryPath() {
    if (qEnvironmentVariableIsSet("CTRLBOARD_USER_LIBRARY")) {
        return qEnvironmentVariable("CTRLBOARD_USER_LIBRARY");
    }
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/libraries/own.ctrllib");
}

LibraryEditor::LibraryEditor(ctrlboard::mcp::Session& session, QWidget* parent) : QWidget(parent), m_session(session) {
    auto* split = new QSplitter(this);
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(split);

    // Left: what is in the libraries.
    auto* left = new QWidget(split);
    auto* leftLayout = new QVBoxLayout(left);
    m_kindBox = new QComboBox(left);
    m_kindBox->addItems({tr("Footprints"), tr("Symbols")});
    m_filter = new QLineEdit(left);
    m_filter->setPlaceholderText(tr("Search"));
    m_list = new QListWidget(left);
    m_count = new QLabel(left);
    auto* fresh = new QPushButton(tr("New..."), left);
    auto* remove = new QPushButton(tr("Delete"), left);
    auto* listButtons = new QHBoxLayout;
    listButtons->addWidget(fresh);
    listButtons->addWidget(remove);
    leftLayout->addWidget(m_kindBox);
    leftLayout->addWidget(m_filter);
    leftLayout->addWidget(m_list, 1);
    leftLayout->addWidget(m_count);
    leftLayout->addLayout(listButtons);

    m_canvas = new PartCanvas(m_footprint, m_symbol, split);

    // Right: the part itself.
    auto* right = new QWidget(split);
    auto* form = new QFormLayout(right);
    m_name = new QLineEdit(right);
    m_model = new QLabel(right);
    m_model->setWordWrap(true);
    m_modelButtons = new QWidget(right);
    auto* modelLayout = new QHBoxLayout(m_modelButtons);
    modelLayout->setContentsMargins(0, 0, 0, 0);
    auto* pickModel = new QPushButton(tr("3D Model (STEP)..."), m_modelButtons);
    auto* dropModel = new QPushButton(tr("Remove Model"), m_modelButtons);
    modelLayout->addWidget(pickModel);
    modelLayout->addWidget(dropModel);
    connect(pickModel, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("3D Model"), QString(), tr("STEP models (*.step *.stp)"));
        if (path.isEmpty()) {
            return;
        }
        try {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const std::shared_ptr<const Mesh3> model = ctrlboard::step::readStep(path.toStdString());
            QApplication::restoreOverrideCursor();
            setModel(model);
        } catch (const std::exception& error) {
            QApplication::restoreOverrideCursor();
            QMessageBox::warning(this, tr("3D Model"), QString::fromUtf8(error.what()));
        }
    });
    connect(dropModel, &QPushButton::clicked, this, [this] { setModel(nullptr); });
    m_prefix = new QLineEdit(right);
    m_symbolFootprint = new QLineEdit(right);
    m_value = new QLineEdit(right);
    m_heightLabel = new QLabel(tr("3D model"), right);
    m_prefixLabel = new QLabel(tr("Reference starts with"), right);
    m_footprintLabel = new QLabel(tr("Footprint"), right);
    m_valueLabel = new QLabel(tr("Value"), right);
    m_rows = new QTableWidget(right);
    m_rows->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rows->setSelectionMode(QAbstractItemView::SingleSelection);
    m_rows->verticalHeader()->hide();
    m_rows->setMinimumHeight(180);
    auto* add = new QPushButton(tr("Add"), right);
    auto* drop = new QPushButton(tr("Remove"), right);
    m_pattern = new QPushButton(right);
    auto* rowButtons = new QHBoxLayout;
    rowButtons->addWidget(add);
    rowButtons->addWidget(drop);
    rowButtons->addWidget(m_pattern);
    m_graphicsLabel = new QLabel(tr("Drawing"), right);
    m_graphics = new QTableWidget(right);
    m_graphics->verticalHeader()->hide();
    m_graphics->setMinimumHeight(110);
    m_graphicsButtons = new QWidget(right);
    auto* graphicButtons = new QHBoxLayout(m_graphicsButtons);
    graphicButtons->setContentsMargins(0, 0, 0, 0);
    const QStringList kinds = graphicKinds();
    for (int i = 0; i < 3; ++i) {
        auto* button = new QPushButton(QStringLiteral("+ ") + kinds[i], m_graphicsButtons);
        graphicButtons->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, i] { addGraphic(static_cast<SymbolGraphic::Kind>(i)); });
    }
    auto* dropGraphic = new QPushButton(tr("Remove"), m_graphicsButtons);
    graphicButtons->addWidget(dropGraphic);
    m_fields = new QTableWidget(0, 2, right);
    m_fields->setHorizontalHeaderLabels({tr("Field"), tr("Content")});
    m_fields->horizontalHeader()->setStretchLastSection(true);
    m_fields->verticalHeader()->hide();
    m_fields->setMinimumHeight(110);
    auto* store = new QPushButton(tr("Save to My Library"), right);
    m_state = new QLabel(right);
    m_state->setWordWrap(true);
    form->addRow(tr("Name"), m_name);
    form->addRow(m_heightLabel, m_model);
    form->addRow(m_modelButtons);
    form->addRow(m_prefixLabel, m_prefix);
    form->addRow(m_footprintLabel, m_symbolFootprint);
    form->addRow(m_valueLabel, m_value);
    form->addRow(m_rows);
    form->addRow(rowButtons);
    form->addRow(m_graphicsLabel);
    form->addRow(m_graphics);
    form->addRow(m_graphicsButtons);
    form->addRow(m_fields);
    form->addRow(store);
    form->addRow(m_state);

    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 0);
    split->setSizes({240, 600, 460});

    connect(m_kindBox, &QComboBox::activated, this, [this](int index) { setKind(index == 0 ? Kind::Footprint : Kind::Symbol); });
    connect(m_filter, &QLineEdit::textChanged, this, [this] {
        m_listedFootprints = m_listedSymbols = 0;
        refreshList();
    });
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) { open(item->data(Qt::UserRole).toString()); });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { open(item->data(Qt::UserRole).toString()); });
    connect(fresh, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("New Part"), tr("Name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (ok && !name.isEmpty()) {
            startNew(name);
        }
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (!m_list->currentItem()) {
            return;
        }
        const QString name = m_list->currentItem()->data(Qt::UserRole).toString();
        if (!removeOwn(name)) {
            QMessageBox::information(this, tr("Delete"), tr("%1 comes with the program and cannot be deleted. Only your own parts can.").arg(name));
        }
    });
    connect(add, &QPushButton::clicked, this, &LibraryEditor::addRow);
    connect(drop, &QPushButton::clicked, this, &LibraryEditor::removeSelectedRow);
    connect(m_pattern, &QPushButton::clicked, this, [this] { m_kind == Kind::Footprint ? askPattern() : askBox(); });
    connect(dropGraphic, &QPushButton::clicked, this, [this] {
        const int row = m_graphics->currentRow();
        if (row >= 0 && row < static_cast<int>(m_symbol.graphics.size())) {
            m_symbol.graphics.erase(m_symbol.graphics.begin() + row);
            fillGraphics();
            markChanged();
        }
    });
    connect(store, &QPushButton::clicked, this, [this] {
        QString error;
        if (!save(&error)) {
            QMessageBox::warning(this, tr("Save to My Library"), error);
        }
    });
    const auto edited = [this] {
        if (!m_loading) {
            readTables();
            markChanged();
        }
    };
    for (QLineEdit* field : {m_name, m_prefix, m_symbolFootprint, m_value}) {
        connect(field, &QLineEdit::textEdited, this, edited);
    }
    connect(m_rows, &QTableWidget::itemChanged, this, edited);
    connect(m_graphics, &QTableWidget::itemChanged, this, edited);
    connect(m_fields, &QTableWidget::itemChanged, this, [this, edited] {
        if (m_loading) {
            return;
        }
        edited();
        // The empty last row is where a new field is typed.
        const int last = m_fields->rowCount() - 1;
        if (last < 0 || !cell(m_fields, last, 0).isEmpty()) {
            m_loading = true;
            m_fields->insertRow(m_fields->rowCount());
            m_loading = false;
        }
    });
    connect(m_rows, &QTableWidget::currentCellChanged, this, [this](int row) {
        if (!m_loading) {
            m_canvas->setSelected(row);
        }
    });
    connect(m_canvas, &PartCanvas::picked, this, [this](int index) {
        m_loading = true;
        m_rows->setCurrentCell(index, 0);
        m_loading = false;
    });
    connect(m_canvas, &PartCanvas::moved, this, [this] {
        const int row = m_canvas->selected();
        fillRows();
        m_loading = true;
        m_rows->setCurrentCell(row, 0);
        m_loading = false;
        markChanged();
    });

    setKind(Kind::Footprint);
}

void LibraryEditor::setKind(Kind kind) {
    m_kind = kind;
    const bool symbol = kind == Kind::Symbol;
    m_loading = true;
    m_kindBox->setCurrentIndex(symbol ? 1 : 0);
    m_loading = false;
    m_canvas->setSymbolMode(symbol);
    for (QWidget* widget : std::initializer_list<QWidget*>{m_heightLabel, m_model, m_modelButtons}) {
        widget->setVisible(!symbol);
    }
    for (QWidget* widget : std::initializer_list<QWidget*>{m_prefixLabel, m_prefix, m_footprintLabel, m_symbolFootprint, m_valueLabel,
                                                           m_value, m_graphicsLabel, m_graphics, m_graphicsButtons}) {
        widget->setVisible(symbol);
    }
    m_pattern->setText(symbol ? tr("Box from a pin list...") : tr("Pads in a pattern..."));

    m_loading = true;
    if (symbol) {
        m_rows->setColumnCount(7);
        m_rows->setHorizontalHeaderLabels({tr("Number"), tr("Name"), QStringLiteral("X"), QStringLiteral("Y"), tr("Direction"), tr("Length"), tr("Hidden")});
        m_rows->setItemDelegateForColumn(1, new QStyledItemDelegate(m_rows));
        m_rows->setItemDelegateForColumn(2, new QStyledItemDelegate(m_rows));
        m_rows->setItemDelegateForColumn(4, new ChoiceDelegate(directions(), m_rows));
        m_rows->setItemDelegateForColumn(6, new ChoiceDelegate(yesNo(), m_rows));
        m_graphics->setColumnCount(7);
        m_graphics->setHorizontalHeaderLabels({tr("Kind"), QStringLiteral("X1"), QStringLiteral("Y1"), QStringLiteral("X2"), QStringLiteral("Y2"),
                                               tr("Radius"), tr("Filled")});
        m_graphics->setItemDelegateForColumn(0, new ChoiceDelegate(graphicKinds(), m_graphics));
        m_graphics->setItemDelegateForColumn(6, new ChoiceDelegate(yesNo(), m_graphics));
        m_graphics->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    } else {
        m_rows->setColumnCount(9);
        m_rows->setHorizontalHeaderLabels({tr("Pad"), tr("Type"), tr("Shape"), QStringLiteral("X"), QStringLiteral("Y"), tr("Width"), tr("Height"),
                                           tr("Rotation"), tr("Drill")});
        m_rows->setItemDelegateForColumn(1, new ChoiceDelegate(padTypes(), m_rows));
        m_rows->setItemDelegateForColumn(2, new ChoiceDelegate(padShapes(), m_rows));
        m_rows->setItemDelegateForColumn(4, new QStyledItemDelegate(m_rows));
        m_rows->setItemDelegateForColumn(6, new QStyledItemDelegate(m_rows));
    }
    m_rows->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_loading = false;

    m_footprint = {};
    m_symbol = {};
    m_changed = false;
    loadPart();
    m_listedFootprints = m_listedSymbols = 0;
    refreshList();
}

void LibraryEditor::refreshList() {
    // Nothing to do while the libraries are what the list shows.
    if (m_listedFootprints == m_session.library.size() && m_listedSymbols == m_session.symbols.size()) {
        return;
    }
    m_listedFootprints = m_session.library.size();
    m_listedSymbols = m_session.symbols.size();
    const QStringList words = m_filter->text().toLower().split(' ', Qt::SkipEmptyParts);
    const auto matches = [&](const std::string& name) {
        const QString lower = QString::fromStdString(name).toLower();
        return std::all_of(words.begin(), words.end(), [&](const QString& word) { return lower.contains(word); });
    };
    m_list->clear();
    int total = 0;
    QFont bold = m_list->font();
    bold.setBold(true);
    const auto list = [&](const std::string& name, bool own) {
        if (!matches(name)) {
            return;
        }
        if (++total <= kListLimit) {
            auto* item = new QListWidgetItem(QString::fromStdString(name), m_list);
            item->setData(Qt::UserRole, QString::fromStdString(name));
            if (own) {
                item->setFont(bold);  // the user's own parts stand out and come first
            }
        }
    };
    if (m_kind == Kind::Footprint) {
        for (const std::string& name : m_session.ownFootprints) {
            if (m_session.library.count(name)) list(name, true);
        }
        for (const auto& [name, part] : m_session.library) {
            if (!m_session.ownFootprints.count(name)) list(name, false);
        }
    } else {
        for (const std::string& name : m_session.ownSymbols) {
            if (m_session.symbols.count(name)) list(name, true);
        }
        for (const auto& [name, part] : m_session.symbols) {
            if (!m_session.ownSymbols.count(name)) list(name, false);
        }
    }
    m_count->setText(total > kListLimit ? tr("%1 parts, the first %2 shown").arg(total).arg(kListLimit) : tr("%1 parts").arg(total));
}

void LibraryEditor::fit() { m_canvas->fit(); }

bool LibraryEditor::open(const QString& name) {
    if (m_kind == Kind::Footprint) {
        const auto found = m_session.library.find(name.toStdString());
        if (found == m_session.library.end()) {
            return false;
        }
        m_footprint = found->second;
        if (!m_footprint.model && !m_footprint.modelName.empty()) {
            m_footprint.model = m_session.findModel(m_footprint.modelName);
        }
    } else {
        const auto found = m_session.symbols.find(name.toStdString());
        if (found == m_session.symbols.end()) {
            return false;
        }
        m_symbol = found->second;
    }
    m_changed = false;
    loadPart();
    return true;
}

void LibraryEditor::startNew(const QString& name) {
    m_footprint = {};
    m_symbol = {};
    m_footprint.name = m_symbol.name = name.toStdString();
    m_changed = true;
    loadPart();
}

void LibraryEditor::markChanged() {
    m_changed = true;
    const std::string& name = m_kind == Kind::Footprint ? m_footprint.name : m_symbol.name;
    const bool own = m_kind == Kind::Footprint ? m_session.ownFootprints.count(name) > 0 : m_session.ownSymbols.count(name) > 0;
    const bool known = m_kind == Kind::Footprint ? m_session.library.count(name) > 0 : m_session.symbols.count(name) > 0;
    m_state->setText(known && !own ? tr("Changed. This part comes with the program: saving puts your version into your own library.")
                                   : tr("Changed, not saved yet."));
    m_canvas->update();
}

void LibraryEditor::loadPart() {
    m_loading = true;
    if (m_kind == Kind::Footprint) {
        m_name->setText(QString::fromStdString(m_footprint.name));
        m_model->setText(m_footprint.model ? tr("%1, %2 mm tall").arg(QString::fromStdString(m_footprint.model->source)).arg(m_footprint.model->max[2], 0, 'f', 2)
                                           : tr("None: the part is not drawn in 3D"));
    } else {
        m_name->setText(QString::fromStdString(m_symbol.name));
        m_prefix->setText(QString::fromStdString(m_symbol.prefix));
        m_symbolFootprint->setText(QString::fromStdString(m_symbol.footprint));
        m_value->setText(QString::fromStdString(m_symbol.value));
    }
    m_loading = false;
    fillRows();
    fillGraphics();
    fillFields();
    m_state->setText(m_changed ? tr("Changed, not saved yet.") : QString());
    m_canvas->setSelected(-1);
    m_canvas->fit();
}

void LibraryEditor::fillRows() {
    m_loading = true;
    const auto put = [&](int row, int column, const QString& text) { m_rows->setItem(row, column, new QTableWidgetItem(text)); };
    if (m_kind == Kind::Footprint) {
        m_rows->setRowCount(static_cast<int>(m_footprint.pads.size()));
        for (int row = 0; row < m_rows->rowCount(); ++row) {
            const Pad& pad = m_footprint.pads[row];
            put(row, 0, QString::fromStdString(pad.name));
            put(row, 1, padTypes()[static_cast<int>(pad.type)]);
            put(row, 2, padShapes()[pad.shape == PadShape::Rect ? 0 : pad.shape == PadShape::Circle ? 1 : 2]);
            put(row, 3, mmText(pad.offset.x));
            put(row, 4, mmText(pad.offset.y));
            put(row, 5, mmText(pad.width));
            put(row, 6, mmText(pad.height));
            put(row, 7, QString::number(pad.rotation));
            put(row, 8, mmText(pad.drill));
        }
    } else {
        m_rows->setRowCount(static_cast<int>(m_symbol.pins.size()));
        for (int row = 0; row < m_rows->rowCount(); ++row) {
            const SymbolPin& pin = m_symbol.pins[row];
            put(row, 0, QString::fromStdString(pin.number));
            put(row, 1, QString::fromStdString(pin.name));
            put(row, 2, mmText(pin.at.x));
            put(row, 3, mmText(pin.at.y));
            put(row, 4, directions()[(((pin.angle % 360) + 360) % 360) / 90]);
            put(row, 5, mmText(pin.length));
            put(row, 6, yesNo()[pin.hidden ? 1 : 0]);
        }
    }
    m_loading = false;
}

void LibraryEditor::fillGraphics() {
    m_loading = true;
    m_graphics->setRowCount(m_kind == Kind::Symbol ? static_cast<int>(m_symbol.graphics.size()) : 0);
    for (int row = 0; row < m_graphics->rowCount(); ++row) {
        const SymbolGraphic& graphic = m_symbol.graphics[row];
        const QString values[7] = {graphicKinds()[static_cast<int>(graphic.kind)], mmText(graphic.a.x), mmText(graphic.a.y), mmText(graphic.b.x),
                                   mmText(graphic.b.y), mmText(graphic.radius), yesNo()[graphic.filled ? 1 : 0]};
        for (int column = 0; column < 7; ++column) {
            m_graphics->setItem(row, column, new QTableWidgetItem(values[column]));
        }
    }
    m_loading = false;
}

void LibraryEditor::fillFields() {
    m_loading = true;
    const std::map<std::string, std::string>& fields = m_kind == Kind::Footprint ? m_footprint.fields : m_symbol.fields;
    m_fields->setRowCount(static_cast<int>(fields.size()) + 1);
    int row = 0;
    for (const auto& [key, content] : fields) {
        m_fields->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(key)));
        m_fields->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(content)));
        ++row;
    }
    m_fields->setItem(row, 0, new QTableWidgetItem);
    m_fields->setItem(row, 1, new QTableWidgetItem);
    m_loading = false;
}

void LibraryEditor::readTables() {
    std::map<std::string, std::string> fields;
    for (int row = 0; row < m_fields->rowCount(); ++row) {
        const QString key = cell(m_fields, row, 0), content = cell(m_fields, row, 1);
        if (!key.isEmpty() && !content.isEmpty()) {
            fields[key.toStdString()] = content.toStdString();
        }
    }
    if (m_kind == Kind::Footprint) {
        m_footprint.name = m_name->text().trimmed().toStdString();
        m_footprint.fields = fields;
        m_footprint.pads.resize(static_cast<std::size_t>(m_rows->rowCount()));
        for (int row = 0; row < m_rows->rowCount(); ++row) {
            Pad& pad = m_footprint.pads[row];
            pad.name = cell(m_rows, row, 0).toStdString();
            pad.type = static_cast<PadType>(choice(m_rows, row, 1, padTypes()));
            const int shape = choice(m_rows, row, 2, padShapes());
            pad.shape = shape == 0 ? PadShape::Rect : shape == 1 ? PadShape::Circle : PadShape::Oval;
            pad.offset = {mmValue(m_rows, row, 3), mmValue(m_rows, row, 4)};
            pad.width = std::max<Coord>(0, mmValue(m_rows, row, 5));
            pad.height = std::max<Coord>(0, mmValue(m_rows, row, 6));
            pad.rotation = cell(m_rows, row, 7).replace(',', '.').toDouble();
            pad.drill = std::max<Coord>(0, mmValue(m_rows, row, 8));
        }
    } else {
        m_symbol.name = m_name->text().trimmed().toStdString();
        m_symbol.prefix = m_prefix->text().trimmed().toStdString();
        m_symbol.footprint = m_symbolFootprint->text().trimmed().toStdString();
        m_symbol.value = m_value->text().trimmed().toStdString();
        m_symbol.fields = fields;
        m_symbol.pins.resize(static_cast<std::size_t>(m_rows->rowCount()));
        for (int row = 0; row < m_rows->rowCount(); ++row) {
            SymbolPin& pin = m_symbol.pins[row];
            pin.number = cell(m_rows, row, 0).toStdString();
            pin.name = cell(m_rows, row, 1).toStdString();
            pin.at = {mmValue(m_rows, row, 2), mmValue(m_rows, row, 3)};
            pin.angle = choice(m_rows, row, 4, directions()) * 90;
            pin.length = std::max<Coord>(0, mmValue(m_rows, row, 5));
            pin.hidden = choice(m_rows, row, 6, yesNo()) == 1;
        }
        m_symbol.graphics.resize(static_cast<std::size_t>(m_graphics->rowCount()));
        for (int row = 0; row < m_graphics->rowCount(); ++row) {
            SymbolGraphic& graphic = m_symbol.graphics[row];
            graphic.kind = static_cast<SymbolGraphic::Kind>(choice(m_graphics, row, 0, graphicKinds()));
            graphic.a = {mmValue(m_graphics, row, 1), mmValue(m_graphics, row, 2)};
            graphic.b = {mmValue(m_graphics, row, 3), mmValue(m_graphics, row, 4)};
            graphic.radius = std::max<Coord>(0, mmValue(m_graphics, row, 5));
            graphic.filled = choice(m_graphics, row, 6, yesNo()) == 1;
        }
    }
}

// ---- changing the part ------------------------------------------------------------

void LibraryEditor::addRow() {
    if (m_kind == Kind::Footprint) {
        // Like the pad before it, one step to the right.
        Pad pad;
        pad.width = fromMm(1.0);
        pad.height = fromMm(1.0);
        if (!m_footprint.pads.empty()) {
            pad = m_footprint.pads.back();
            pad.offset.x += std::max(pad.width * 2, fromMm(1.27));
        }
        bool number = false;
        const int last = m_footprint.pads.empty() ? 0 : QString::fromStdString(m_footprint.pads.back().name).toInt(&number);
        pad.name = m_footprint.pads.empty() ? "1" : number ? std::to_string(last + 1) : std::string();
        m_footprint.pads.push_back(pad);
    } else {
        SymbolPin pin;
        if (!m_symbol.pins.empty()) {
            pin = m_symbol.pins.back();
            (pin.angle % 180 == 0 ? pin.at.y : pin.at.x) -= kSchematicGrid;
        }
        pin.number = std::to_string(m_symbol.pins.size() + 1);
        pin.name.clear();
        m_symbol.pins.push_back(pin);
    }
    fillRows();
    m_rows->setCurrentCell(m_rows->rowCount() - 1, 0);
    markChanged();
    m_canvas->fit();
}

void LibraryEditor::removeSelectedRow() {
    const int row = m_rows->currentRow();
    if (row < 0) {
        return;
    }
    if (m_kind == Kind::Footprint && row < static_cast<int>(m_footprint.pads.size())) {
        m_footprint.pads.erase(m_footprint.pads.begin() + row);
    } else if (m_kind == Kind::Symbol && row < static_cast<int>(m_symbol.pins.size())) {
        m_symbol.pins.erase(m_symbol.pins.begin() + row);
    }
    fillRows();
    m_canvas->setSelected(-1);
    markChanged();
}

void LibraryEditor::addGraphic(SymbolGraphic::Kind kind) {
    SymbolGraphic graphic;
    graphic.kind = kind;
    if (kind == SymbolGraphic::Kind::Circle) {
        graphic.radius = kSchematicGrid;
    } else {
        graphic.a = {-kSchematicGrid, -kSchematicGrid};
        graphic.b = {kSchematicGrid, kSchematicGrid};
    }
    m_symbol.graphics.push_back(graphic);
    fillGraphics();
    markChanged();
    m_canvas->fit();
}

void LibraryEditor::setModel(std::shared_ptr<const Mesh3> model) {
    m_footprint.model = std::move(model);
    m_footprint.modelName.clear();
    m_model->setText(m_footprint.model ? tr("%1, %2 mm tall").arg(QString::fromStdString(m_footprint.model->source)).arg(m_footprint.model->max[2], 0, 'f', 2)
                                       : tr("None: the part is not drawn in 3D"));
    markChanged();
}

void LibraryEditor::addPads(const PadPattern& pattern) {
    for (const Pad& pad : makePads(pattern)) {
        m_footprint.pads.push_back(pad);
    }
    fillRows();
    markChanged();
    m_canvas->fit();
}

void LibraryEditor::makeBox(const std::vector<BoxPin>& pins) {
    const SymbolDef box = makeBoxSymbol(m_symbol.name, m_symbol.prefix.empty() ? "U" : m_symbol.prefix, pins);
    m_symbol.pins = box.pins;
    m_symbol.graphics = box.graphics;
    fillRows();
    fillGraphics();
    markChanged();
    m_canvas->fit();
}

void LibraryEditor::askPattern() {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Pads in a Pattern"));
    auto* form = new QFormLayout(&dialog);
    auto* kind = new QComboBox(&dialog);
    kind->addItems({tr("One row"), tr("Two rows (SOIC, DIP)"), tr("Four sides (QFP, QFN)")});
    auto* pins = new QSpinBox(&dialog);
    pins->setRange(1, 1000);
    pins->setValue(8);
    const auto length = [&](double value) {
        auto* box = new QDoubleSpinBox(&dialog);
        box->setRange(0.05, 500);
        box->setDecimals(3);
        box->setSingleStep(0.05);
        box->setSuffix(QStringLiteral(" mm"));
        box->setValue(value);
        return box;
    };
    auto* pitch = length(1.27);
    auto* span = length(5.4);
    auto* padLength = length(1.55);
    auto* padWidth = length(0.6);
    auto* type = new QComboBox(&dialog);
    type->addItems({padTypes()[0], padTypes()[1]});
    auto* drill = length(1.0);
    form->addRow(tr("Pattern"), kind);
    form->addRow(tr("Pads"), pins);
    form->addRow(tr("Pitch"), pitch);
    form->addRow(tr("Between opposite rows"), span);
    form->addRow(tr("Pad length"), padLength);
    form->addRow(tr("Pad width"), padWidth);
    form->addRow(tr("Type"), type);
    form->addRow(tr("Drill"), drill);
    form->addRow(new QLabel(tr("The pads are numbered the usual way: counter-clockwise from the top left.\n"
                               "Through-hole pads are round with the pad width as diameter, the first one square."), &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    PadPattern pattern;
    pattern.kind = static_cast<PadPattern::Kind>(kind->currentIndex());
    pattern.pins = pins->value();
    pattern.pitch = fromMm(pitch->value());
    pattern.span = fromMm(span->value());
    pattern.padLength = fromMm(padLength->value());
    pattern.padWidth = fromMm(padWidth->value());
    pattern.type = type->currentIndex() == 0 ? PadType::Smd : PadType::ThroughHole;
    pattern.drill = fromMm(drill->value());
    pattern.firstNumber = static_cast<int>(m_footprint.pads.size()) + 1;
    addPads(pattern);
}

void LibraryEditor::askBox() {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Box from a Pin List"));
    dialog.resize(420, 420);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("One pin per line: number, name, side (left, right, top, bottom).\nFor example:  3 VCC top"), &dialog));
    auto* text = new QPlainTextEdit(&dialog);
    layout->addWidget(text);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    std::vector<BoxPin> pins;
    for (const QString& line : text->toPlainText().split('\n', Qt::SkipEmptyParts)) {
        const QStringList words = line.simplified().split(' ', Qt::SkipEmptyParts);
        if (words.isEmpty()) {
            continue;
        }
        BoxPin pin;
        pin.number = words[0].toStdString();
        pin.name = words.size() > 1 ? words[1].toStdString() : std::string();
        const QString side = words.size() > 2 ? words[2].toLower() : QStringLiteral("left");
        pin.side = side == "right" || side == "top" || side == "bottom" ? side.toStdString() : "left";
        pins.push_back(pin);
    }
    if (!pins.empty()) {
        makeBox(pins);
    }
}

bool LibraryEditor::save(QString* error) {
    readTables();
    const auto fail = [&](const QString& message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    std::string name;
    if (m_kind == Kind::Footprint) {
        name = m_footprint.name;
        if (name.empty() || m_footprint.pads.empty()) {
            return fail(tr("A footprint needs a name and at least one pad."));
        }
        for (const Pad& pad : m_footprint.pads) {
            if (pad.width <= 0 || pad.height <= 0 || (pad.type != PadType::Smd && pad.drill <= 0)) {
                return fail(tr("Pad %1 has no size, or it is a hole without a drill.").arg(QString::fromStdString(pad.name)));
            }
        }
        m_session.library[name] = m_footprint;
        m_session.ownFootprints.insert(name);
    } else {
        name = m_symbol.name;
        if (name.empty() || m_symbol.pins.empty()) {
            return fail(tr("A symbol needs a name and at least one pin."));
        }
        if (m_symbol.prefix.empty()) {
            m_symbol.prefix = "U";
        }
        m_session.symbols[name] = m_symbol;
        m_session.ownSymbols.insert(name);
    }
    const QString path = ownLibraryPath();
    try {
        QDir().mkpath(QFileInfo(path).absolutePath());
        m_session.saveOwnLibrary(path.toStdString());
    } catch (const std::exception& problem) {
        return fail(QString::fromUtf8(problem.what()));
    }
    m_changed = false;
    m_state->setText(tr("Saved to %1").arg(QDir::toNativeSeparators(path)));
    m_listedFootprints = m_listedSymbols = 0;
    refreshList();
    emit saved(QString::fromStdString(name));
    m_session.notify();
    return true;
}

bool LibraryEditor::removeOwn(const QString& name) {
    const std::string key = name.toStdString();
    if (m_kind == Kind::Footprint) {
        if (!m_session.ownFootprints.erase(key)) {
            return false;
        }
        m_session.library.erase(key);
    } else {
        if (!m_session.ownSymbols.erase(key)) {
            return false;
        }
        m_session.symbols.erase(key);
    }
    try {
        m_session.saveOwnLibrary(ownLibraryPath().toStdString());
    } catch (const std::exception&) {
    }
    m_listedFootprints = m_listedSymbols = 0;
    refreshList();
    m_session.notify();
    return true;
}

// ---- the drawing ------------------------------------------------------------------

PartCanvas::PartCanvas(Footprint& footprint, SymbolDef& symbol, QWidget* parent)
    : QWidget(parent), m_footprint(footprint), m_symbol(symbol) {
    setMinimumSize(320, 240);
    setFocusPolicy(Qt::ClickFocus);
}

void PartCanvas::setSymbolMode(bool symbol) {
    m_symbolMode = symbol;
    m_selected = -1;
    m_autoFit = true;
    fit();
}

void PartCanvas::setSelected(int index) {
    m_selected = index;
    update();
}

QPointF PartCanvas::toScreen(Point point) const {
    return {width() / 2.0 + (toMm(point.x) - m_centreX) * m_scale, height() / 2.0 - (toMm(point.y) - m_centreY) * m_scale};
}

Point PartCanvas::toPart(QPointF screen) const {
    return {fromMm(m_centreX + (screen.x() - width() / 2.0) / m_scale), fromMm(m_centreY - (screen.y() - height() / 2.0) / m_scale)};
}

void PartCanvas::fit() {
    double minX = -1e6, minY = -1e6, maxX = 1e6, maxY = 1e6;  // at least the origin and a little around it
    const auto include = [&](double x, double y) {
        minX = std::min(minX, x), maxX = std::max(maxX, x);
        minY = std::min(minY, y), maxY = std::max(maxY, y);
    };
    if (m_symbolMode) {
        for (const SymbolPin& pin : m_symbol.pins) {
            include(static_cast<double>(pin.at.x), static_cast<double>(pin.at.y));
            const Point inner = pinInner(pin);
            include(static_cast<double>(inner.x), static_cast<double>(inner.y));
        }
        for (const SymbolGraphic& graphic : m_symbol.graphics) {
            const double r = static_cast<double>(graphic.kind == SymbolGraphic::Kind::Circle ? graphic.radius : 0);
            include(static_cast<double>(graphic.a.x) - r, static_cast<double>(graphic.a.y) - r);
            include(static_cast<double>(graphic.a.x) + r, static_cast<double>(graphic.a.y) + r);
            if (graphic.kind != SymbolGraphic::Kind::Circle) {
                include(static_cast<double>(graphic.b.x), static_cast<double>(graphic.b.y));
            }
        }
    } else {
        for (const Pad& pad : m_footprint.pads) {
            const Shape shape = padShape(m_footprint, pad);
            include(shape.min().x, shape.min().y);
            include(shape.max().x, shape.max().y);
        }
    }
    m_centreX = (minX + maxX) / 2e6;
    m_centreY = (minY + maxY) / 2e6;
    m_scale = std::min(120.0, 0.8 * std::min(width() / ((maxX - minX) / 1e6), height() / ((maxY - minY) / 1e6)));
    m_autoFit = true;
    update();
}

void PartCanvas::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_autoFit) {
        fit();
    }
}

int PartCanvas::hit(Point point) const {
    const double reach = 5 / m_scale * 1e6;
    if (m_symbolMode) {
        for (std::size_t i = 0; i < m_symbol.pins.size(); ++i) {
            if (pointSegmentDistance(toVec(point), toVec(m_symbol.pins[i].at), toVec(pinInner(m_symbol.pins[i]))) <= reach) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
    for (std::size_t i = 0; i < m_footprint.pads.size(); ++i) {
        if (distance(toVec(point), padShape(m_footprint, m_footprint.pads[i])) <= reach) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void PartCanvas::wheelEvent(QWheelEvent* event) {
    m_autoFit = false;
    const Point before = toPart(event->position());
    m_scale = std::clamp(m_scale * std::pow(1.0015, event->angleDelta().y()), 1.0, 2000.0);
    const Point after = toPart(event->position());
    m_centreX += toMm(before.x - after.x);
    m_centreY += toMm(before.y - after.y);
    update();
}

void PartCanvas::mousePressEvent(QMouseEvent* event) {
    m_from = event->pos();
    if (event->button() != Qt::LeftButton) {
        m_panning = true;
        return;
    }
    const int found = hit(toPart(event->position()));
    if (found < 0) {
        m_panning = true;
        return;
    }
    m_selected = found;
    emit picked(found);
    m_dragging = true;
    m_dragMoved = false;
    m_origin = m_symbolMode ? m_symbol.pins[found].at : m_footprint.pads[found].offset;
    update();
}

void PartCanvas::mouseMoveEvent(QMouseEvent* event) {
    const QPoint delta = event->pos() - m_from;
    if (m_panning) {
        m_from = event->pos();
        m_autoFit = false;
        m_centreX -= delta.x() / m_scale;
        m_centreY += delta.y() / m_scale;
        update();
        return;
    }
    if (!m_dragging || (!m_dragMoved && delta.manhattanLength() < 4)) {
        return;
    }
    m_dragMoved = true;
    m_autoFit = false;
    // Pads land on a 0.05 mm grid, pins on the 1.27 mm grid of the schematic.
    const Coord grid = m_symbolMode ? kSchematicGrid / 2 : 50'000;
    const auto snap = [&](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / static_cast<double>(grid))) * grid; };
    const Point target = {snap(m_origin.x + fromMm(delta.x() / m_scale)), snap(m_origin.y - fromMm(delta.y() / m_scale))};
    (m_symbolMode ? m_symbol.pins[m_selected].at : m_footprint.pads[m_selected].offset) = target;
    update();
}

void PartCanvas::mouseReleaseEvent(QMouseEvent*) {
    m_panning = false;
    if (m_dragging) {
        m_dragging = false;
        if (m_dragMoved) {
            emit moved();
        }
    }
}

void PartCanvas::paintEvent(QPaintEvent*) {
    const ctrlboard::io::DrawingStyle& style = Appearance::style();
    QPainter painter(this);
    painter.fillRect(rect(), Appearance::colour(m_symbolMode ? style.paper : style.canvas));
    painter.setRenderHint(QPainter::Antialiasing);

    // The grid and the origin.
    const double step = m_symbolMode ? toMm(kSchematicGrid) : (m_scale > 40 ? 0.5 : 1.0);
    if (step * m_scale >= 8) {
        QColor dots = Appearance::colour(m_symbolMode ? style.pinNumber : style.outline);
        dots.setAlpha(80);
        painter.setPen(QPen(dots, 1.5));
        const Point low = toPart(QPointF(0, height())), high = toPart(QPointF(width(), 0));
        for (double x = std::floor(toMm(low.x) / step) * step; x <= toMm(high.x); x += step) {
            for (double y = std::floor(toMm(low.y) / step) * step; y <= toMm(high.y); y += step) {
                painter.drawPoint(toScreen({fromMm(x), fromMm(y)}));
            }
        }
    }
    const QPointF origin = toScreen({0, 0});
    painter.setPen(QPen(kAccent, 1));
    painter.drawLine(origin + QPointF(-10, 0), origin + QPointF(10, 0));
    painter.drawLine(origin + QPointF(0, -10), origin + QPointF(0, 10));

    if (m_symbolMode) {
        painter.setPen(QPen(Appearance::colour(style.symbol), 2));
        for (const SymbolGraphic& graphic : m_symbol.graphics) {
            const QPointF a = toScreen(graphic.a), b = toScreen(graphic.b);
            painter.setBrush(graphic.filled ? QBrush(Appearance::colour(style.symbol))
                             : graphic.kind == SymbolGraphic::Kind::Rect ? QBrush(Appearance::colour(style.symbolFill)) : QBrush(Qt::NoBrush));
            if (graphic.kind == SymbolGraphic::Kind::Line) {
                painter.drawLine(a, b);
            } else if (graphic.kind == SymbolGraphic::Kind::Rect) {
                painter.drawRect(QRectF(a, b).normalized());
            } else {
                painter.drawEllipse(a, toMm(graphic.radius) * m_scale, toMm(graphic.radius) * m_scale);
            }
        }
        painter.setFont(Appearance::font(static_cast<int>(std::clamp(m_scale * 1.2, 9.0, 15.0))));
        for (std::size_t i = 0; i < m_symbol.pins.size(); ++i) {
            const SymbolPin& pin = m_symbol.pins[i];
            const QPointF from = toScreen(pin.at), to = toScreen(pinInner(pin));
            const bool selected = static_cast<int>(i) == m_selected;
            QColor colour = selected ? kAccent : Appearance::colour(style.pin);
            if (pin.hidden) {
                colour.setAlpha(110);
            }
            painter.setPen(QPen(colour, selected ? 3 : 2));
            painter.drawLine(from, to);
            painter.setBrush(colour);
            painter.drawEllipse(from, 3, 3);
            painter.setPen(Appearance::colour(style.text));
            const QString label = QString::fromStdString(pin.number) + (pin.name.empty() ? QString() : QStringLiteral("  ") + QString::fromStdString(pin.name));
            const QPointF middle = (from + to) / 2;
            painter.drawText(QRectF(middle.x() - 100, middle.y() - 18, 200, 16), Qt::AlignCenter, label);
        }
        return;
    }

    // Pads in millimetres, Y up.
    painter.save();
    painter.translate(width() / 2.0, height() / 2.0);
    painter.scale(m_scale, -m_scale);
    painter.translate(-m_centreX, -m_centreY);
    for (std::size_t i = 0; i < m_footprint.pads.size(); ++i) {
        const Pad& pad = m_footprint.pads[i];
        const Shape shape = padShape(m_footprint, pad);
        const QColor colour = Appearance::colour(pad.type == PadType::Smd ? style.front : style.throughPad);
        if (pad.type != PadType::Mechanical) {
            if (shape.kind == Shape::Kind::Rect) {
                painter.fillRect(QRectF(QPointF(shape.a.x / 1e6, shape.a.y / 1e6), QPointF(shape.b.x / 1e6, shape.b.y / 1e6)), colour);
            } else {
                painter.setPen(QPen(colour, 2 * shape.r / 1e6, Qt::SolidLine, Qt::RoundCap));
                if (shape.a.x == shape.b.x && shape.a.y == shape.b.y) {
                    painter.drawPoint(QPointF(shape.a.x / 1e6, shape.a.y / 1e6));
                } else {
                    painter.drawLine(QPointF(shape.a.x / 1e6, shape.a.y / 1e6), QPointF(shape.b.x / 1e6, shape.b.y / 1e6));
                }
            }
        }
        if (pad.drill > 0) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(Appearance::colour(style.canvas));
            painter.drawEllipse(QPointF(toMm(pad.offset.x), toMm(pad.offset.y)), toMm(pad.drill) / 2, toMm(pad.drill) / 2);
            if (pad.type == PadType::Mechanical) {
                painter.setPen(QPen(Appearance::colour(style.outline), 0));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(QPointF(toMm(pad.offset.x), toMm(pad.offset.y)), toMm(pad.drill) / 2, toMm(pad.drill) / 2);
            }
        }
        if (static_cast<int>(i) == m_selected) {
            painter.setPen(QPen(Qt::white, 0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(QRectF(QPointF(shape.min().x / 1e6, shape.min().y / 1e6), QPointF(shape.max().x / 1e6, shape.max().y / 1e6)).adjusted(-0.08, -0.08, 0.08, 0.08));
        }
    }
    painter.restore();
    painter.setFont(Appearance::font(static_cast<int>(std::clamp(m_scale * 0.5, 8.0, 15.0))));
    painter.setPen(Appearance::colour(style.boardText));
    for (const Pad& pad : m_footprint.pads) {
        const QPointF at = toScreen(pad.offset);
        painter.drawText(QRectF(at.x() - 40, at.y() - 10, 80, 20), Qt::AlignCenter, QString::fromStdString(pad.name));
    }
}
