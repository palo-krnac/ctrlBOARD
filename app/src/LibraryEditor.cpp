#include "Folders.h"
#include "Findings.h"
#include "LibraryEditor.h"
#include "FarModels.h"

#include <optional>
#include "LengthBox.h"
#include "PartPreview.h"

#include "ctrleda/core/Ipc7351.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include <QActionGroup>
#include <QKeyEvent>
#include <QMenu>
#include <QToolBar>
#include "Icons.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QDateTime>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QRegularExpression>
#include <QDialogButtonBox>
#include <QDir>
#include <QDropEvent>
#include <QDragMoveEvent>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QTreeWidget>
#include <QCheckBox>
#include <QSignalBlocker>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QGridLayout>
#include <QScrollArea>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "Appearance.h"
#include "ctrleda/core/Copper.h"
#include "ctrleda/core/StrokeFont.h"
#include "ctrleda/step/Step.h"

using namespace ctrleda::core;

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
QStringList padShapes() {
    return {LibraryEditor::tr("Rectangle"), LibraryEditor::tr("Circle"), LibraryEditor::tr("Oval"), LibraryEditor::tr("Rounded rectangle"), LibraryEditor::tr("Polygon")};
}
QStringList directions() { return {LibraryEditor::tr("Body to the right"), LibraryEditor::tr("Body above"), LibraryEditor::tr("Body to the left"), LibraryEditor::tr("Body below")}; }
QStringList graphicKinds() { return {LibraryEditor::tr("Line"), LibraryEditor::tr("Rectangle"), LibraryEditor::tr("Circle"), LibraryEditor::tr("Arc"), LibraryEditor::tr("Polygon"), LibraryEditor::tr("Text")}; }
// The drawing layers of a footprint, front and back: "F.SilkS", "B.SilkS", "F.Fab"...
QStringList drawLayerChoices() {
    QStringList names;
    for (int layer = 0; layer <= static_cast<int>(DrawLayer::Margin); ++layer) {
        for (bool back : {false, true}) {
            names << QString::fromStdString(drawLayerName(static_cast<DrawLayer>(layer), back));
        }
    }
    return names;
}
// The handle on the top of an arc, among the ends a drag can take (see PartCanvas::m_dragEnds).
constexpr int kBowHandle = -2;

QStringList drawingKinds() {
    // In the order of FootprintGraphic::Kind.
    return {LibraryEditor::tr("Line"), LibraryEditor::tr("Circle"), LibraryEditor::tr("Polygon"), LibraryEditor::tr("Text"), LibraryEditor::tr("Arc")};
}

QStringList yesNo() { return {LibraryEditor::tr("No"), LibraryEditor::tr("Yes")}; }
// In the order of ctrleda::core::PinType.
QStringList pinTypes() {
    return {LibraryEditor::tr("Unspecified"), LibraryEditor::tr("Input"), LibraryEditor::tr("Output"), LibraryEditor::tr("Bidirectional"),
            LibraryEditor::tr("Tri-state"), LibraryEditor::tr("Passive"), LibraryEditor::tr("Power input"), LibraryEditor::tr("Power output"),
            LibraryEditor::tr("Open collector"), LibraryEditor::tr("Not connected")};
}

// A length in a cell of a table: in the units of View -> Units.
QString mmText(Coord value) { return LengthBox::tableText(toMm(value)); }

Coord mmValue(const QTableWidget* table, int row, int column) {
    const QTableWidgetItem* item = table->item(row, column);
    return item ? fromMm(LengthBox::tableValue(item->text())) : 0;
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
    if (qEnvironmentVariableIsSet("CTRLEDA_USER_LIBRARY")) {
        return qEnvironmentVariable("CTRLEDA_USER_LIBRARY");
    }
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/libraries/own.ctrllib");
}

LibraryEditor::LibraryEditor(ctrleda::mcp::Session& session, QWidget* parent) : QWidget(parent), m_session(session) {
    // The model of the part being edited may come from the net a while after the part was opened.
    connect(&FarModels::instance(), &FarModels::arrived, this, [this] {
        if (m_kind == Kind::Footprint && !m_footprint.model && !m_footprint.modelName.empty()) {
            m_footprint.model = m_session.findModel(m_footprint.modelName, m_footprint.name);
            if (m_footprint.model) m_modelSource = ctrleda::core::unplacedMesh(*m_footprint.model, m_footprint.modelPlacement);
        }
        refreshPreview();
    });
    auto* split = new QSplitter(this);
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(split);

    // Left: what is in the libraries.
    auto* left = new QWidget(split);
    auto* leftLayout = new QVBoxLayout(left);
    m_kindBox = new QComboBox(left);
    m_kindBox->addItems({tr("Footprints"), tr("Symbols"), tr("3D Models")});
    m_groupBox = new QComboBox(left);
    m_groupBox->addItems({tr("By category"), tr("By library"), tr("One list")});
    m_filter = new QLineEdit(left);
    m_filter->setPlaceholderText(tr("Search"));
    m_tree = new QTreeWidget(left);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    // A part is dragged onto a category to move it there.
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::DragDrop);
    m_tree->viewport()->installEventFilter(this);
    m_count = new QLabel(left);
    auto* fresh = new QPushButton(tr("New..."), left);
    auto* remove = new QPushButton(tr("Delete"), left);
    auto* listButtons = new QHBoxLayout;
    listButtons->addWidget(fresh);
    listButtons->addWidget(remove);
    leftLayout->addWidget(m_kindBox);
    leftLayout->addWidget(m_groupBox);
    leftLayout->addWidget(m_filter);
    leftLayout->addWidget(m_tree, 1);
    leftLayout->addWidget(m_count);
    leftLayout->addLayout(listButtons);

    // In the middle the part, with its tools down the left side and what they do above, as on the other pages.
    auto* middle = new QWidget(split);
    auto* middleRow = new QHBoxLayout(middle);
    middleRow->setContentsMargins(0, 0, 0, 0);
    middleRow->setSpacing(0);
    auto* tools = new QToolBar(middle);
    tools->setObjectName(QStringLiteral("libraryTools"));
    tools->setOrientation(Qt::Vertical);
    tools->setIconSize(QSize(22, 22));
    tools->setMovable(false);
    middleRow->addWidget(tools);
    auto* middleColumn = new QVBoxLayout;
    middleColumn->setContentsMargins(0, 0, 0, 0);
    middleColumn->setSpacing(0);
    auto* strip = new QHBoxLayout;
    strip->setContentsMargins(8, 3, 8, 3);
    m_hint = new QLabel(middle);
    m_hint->setObjectName(QStringLiteral("libraryHint"));
    m_hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_hint->setMinimumHeight(24);
    m_drawLayerLabel = new QLabel(tr("Draws on"), middle);
    m_drawLayerBox = new QComboBox(middle);
    m_drawLayerBox->setObjectName(QStringLiteral("libraryDrawLayer"));
    m_drawLayerBox->addItems(drawLayerChoices());
    strip->addWidget(m_hint, 1);
    strip->addWidget(m_drawLayerLabel);
    strip->addWidget(m_drawLayerBox);
    middleColumn->addLayout(strip);
    m_canvas = new PartCanvas(m_footprint, m_symbol, middle);
    middleColumn->addWidget(m_canvas, 1);
    middleRow->addLayout(middleColumn, 1);

    // Right: the part itself.
    auto* right = new QWidget(split);
    auto* form = new QFormLayout(right);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_name = new QLineEdit(right);
    m_name->setObjectName(QStringLiteral("partName"));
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
        const QString path = QFileDialog::getOpenFileName(this, tr("3D Model"), lastFolder(), tr("STEP models (*.step *.stp)"));
        if (path.isEmpty()) {
            return;
        }
        try {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const std::shared_ptr<const Mesh3> model = ctrleda::step::readStep(path.toStdString());
            QApplication::restoreOverrideCursor();
            setModel(model);
        } catch (const std::exception& error) {
            QApplication::restoreOverrideCursor();
            QMessageBox::warning(this, tr("3D Model"), findings::inLanguage(error.what()));
        }
    });
    connect(dropModel, &QPushButton::clicked, this, [this] { setModel(nullptr); });
    m_prefix = new QLineEdit(right);
    m_symbolFootprint = new QLineEdit(right);
    m_value = new QLineEdit(right);
    // Where the model sits on the footprint, as in KiCad: moved, turned and scaled along X, Y and Z.
    m_placementLabel = new QLabel(tr("Model placement"), right);
    m_placementBox = new QWidget(right);
    auto* placementGrid = new QGridLayout(m_placementBox);
    placementGrid->setContentsMargins(0, 0, 0, 0);
    placementGrid->setSpacing(4);
    const char* axes[3] = {"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        auto* head = new QLabel(QString::fromLatin1(axes[axis]), m_placementBox);
        head->setAlignment(Qt::AlignCenter);
        placementGrid->addWidget(head, 0, axis + 1);
    }
    const QString rowNames[3] = {tr("Offset (mm)"), tr("Rotation (°)"), tr("Scale")};
    const char* keys[3] = {"offset", "rotate", "scale"};
    for (int row = 0; row < 3; ++row) {
        placementGrid->addWidget(new QLabel(rowNames[row], m_placementBox), row + 1, 0);
        for (int axis = 0; axis < 3; ++axis) {
            auto* box = new QDoubleSpinBox(m_placementBox);
            box->setObjectName(QStringLiteral("model_%1_%2").arg(QLatin1String(keys[row]), QString::fromLatin1(axes[axis]).toLower()));
            box->setDecimals(row == 2 ? 4 : 3);
            box->setRange(row == 0 ? -500 : row == 1 ? -360 : 0.001, row == 0 ? 500 : row == 1 ? 360 : 1000);
            box->setSingleStep(row == 0 ? 0.1 : row == 1 ? 90 : 0.1);
            box->setValue(row == 2 ? 1 : 0);
            box->setMinimumWidth(76);
            box->setKeyboardTracking(false);   // the model is moved when a number is finished, not at every key
            placementGrid->addWidget(box, row + 1, axis + 1);
            m_placement[row * 3 + axis] = box;
            connect(box, &QDoubleSpinBox::valueChanged, this, [this] {
                if (!m_loading) applyPlacement();
            });
        }
    }
    m_heightLabel = new QLabel(tr("3D model"), right);
    m_prefixLabel = new QLabel(tr("Reference starts with"), right);
    m_footprintLabel = new QLabel(tr("Footprint"), right);
    m_valueLabel = new QLabel(tr("Value"), right);
    m_rows = new QTableWidget(right);
    m_rows->installEventFilter(this);
    m_rows->setObjectName(QStringLiteral("rows"));
    m_rows->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rows->setSelectionMode(QAbstractItemView::SingleSelection);
    m_rows->verticalHeader()->hide();
    m_rows->setMinimumHeight(180);
    auto* add = new QPushButton(tr("Add"), right);
    auto* drop = new QPushButton(tr("Remove"), right);
    m_pattern = new QPushButton(right);
    auto* rowButtons = new QGridLayout;   // two rows: four beside each other are wider than the column
    rowButtons->setSpacing(4);
    rowButtons->addWidget(add, 0, 0);
    rowButtons->addWidget(drop, 0, 1);
    rowButtons->addWidget(m_pattern, 1, 0);
    m_ipc = new QPushButton(tr("By IPC-7351..."), right);
    m_ipc->setObjectName(QStringLiteral("ipcButton"));
    m_ipc->setToolTip(tr("The whole footprint from the dimensions in the drawing of the package: the pads are worked out by IPC-7351B"));
    rowButtons->addWidget(m_ipc, 1, 1);
    m_graphicsLabel = new QLabel(tr("Drawing"), right);
    m_graphics = new QTableWidget(right);
    m_graphics->setObjectName(QStringLiteral("graphicsTable"));
    m_graphics->installEventFilter(this);
    m_graphics->verticalHeader()->hide();
    m_graphics->setMinimumHeight(110);
    m_graphicsButtons = new QWidget(right);
    // The buttons stand three to a row, so the column of the part can be narrow.
    struct ButtonGrid : QGridLayout {
        using QGridLayout::QGridLayout;
        void addWidget(QWidget* widget) { QGridLayout::addWidget(widget, count() / 3, count() % 3); }
    };
    auto* graphicButtons = new ButtonGrid(m_graphicsButtons);
    graphicButtons->setContentsMargins(0, 0, 0, 0);
    graphicButtons->setSpacing(4);
    const QStringList kinds = graphicKinds();
    for (int i = 0; i < 3; ++i) {
        auto* button = new QPushButton(QStringLiteral("+ ") + kinds[i], m_graphicsButtons);
        graphicButtons->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, i] {
            if (m_byMouse->isChecked()) {
                // Drawn with the mouse, on the layer of the row that is marked (the front silkscreen when none is).
                DrawLayer layer = DrawLayer::Silkscreen;
                bool back = false;
                const int row = m_graphics->currentRow();
                if (m_kind == Kind::Footprint && row >= 0 && row < static_cast<int>(m_footprint.graphics.size())) {
                    layer = m_footprint.graphics[static_cast<std::size_t>(row)].layer;
                    back = m_footprint.graphics[static_cast<std::size_t>(row)].back;
                }
                const Coord width = fromMm(layer == DrawLayer::Courtyard ? 0.05 : layer == DrawLayer::Fabrication ? 0.1 : 0.12);
                m_canvas->setDraw(static_cast<PartCanvas::Draw>(i + 1), layer, back, width);
                return;
            }
            if (m_kind == Kind::Symbol) {
                addGraphic(static_cast<SymbolGraphic::Kind>(i));
            } else {
                addDrawing(static_cast<Drawing>(i));  // the same order: line, rectangle, circle
            }
        });
    }
    // The fourth shape differs: a symbol has arcs, a footprint polygons.
    m_addShape = new QPushButton(m_graphicsButtons);
    m_addShape->setObjectName(QStringLiteral("addShape"));
    graphicButtons->addWidget(m_addShape);
    connect(m_addShape, &QPushButton::clicked, this, [this] {
        if (m_kind == Kind::Symbol) {
            if (m_byMouse->isChecked()) {
                m_canvas->setDraw(PartCanvas::Draw::Arc);
            } else {
                addGraphic(SymbolGraphic::Kind::Arc);
            }
            return;
        }
        DrawLayer layer = DrawLayer::Silkscreen;
        bool back = false;
        const int row = m_graphics->currentRow();
        if (row >= 0 && row < static_cast<int>(m_footprint.graphics.size())) {
            layer = m_footprint.graphics[static_cast<std::size_t>(row)].layer;
            back = m_footprint.graphics[static_cast<std::size_t>(row)].back;
        }
        const Coord width = fromMm(layer == DrawLayer::Courtyard ? 0.05 : layer == DrawLayer::Fabrication ? 0.1 : 0.12);
        if (m_byMouse->isChecked()) {
            m_canvas->setDraw(PartCanvas::Draw::Polygon, layer, back, width);
            return;
        }
        // Without the mouse: a triangle to be given its corners in the table.
        FootprintGraphic graphic;
        graphic.kind = FootprintGraphic::Kind::Polygon;
        graphic.layer = layer;
        graphic.back = back;
        graphic.width = width;
        graphic.points = {{fromMm(-1), fromMm(-1)}, {fromMm(1), fromMm(-1)}, {0, fromMm(1)}};
        m_footprint.graphics.push_back(graphic);
        fillGraphics();
        markChanged();
        m_canvas->fit();
    });
    // A footprint has arcs as well: the round end of a connector, a notch.
    m_addFootprintArc = new QPushButton(QStringLiteral("+ ") + tr("Arc"), m_graphicsButtons);
    m_addFootprintArc->setObjectName(QStringLiteral("addFootprintArc"));
    graphicButtons->addWidget(m_addFootprintArc);
    connect(m_addFootprintArc, &QPushButton::clicked, this, [this] {
        DrawLayer layer = DrawLayer::Silkscreen;
        bool back = false;
        const int row = m_graphics->currentRow();
        if (row >= 0 && row < static_cast<int>(m_footprint.graphics.size())) {
            layer = m_footprint.graphics[static_cast<std::size_t>(row)].layer;
            back = m_footprint.graphics[static_cast<std::size_t>(row)].back;
        }
        const Coord width = fromMm(layer == DrawLayer::Courtyard ? 0.05 : layer == DrawLayer::Fabrication ? 0.1 : 0.12);
        if (m_byMouse->isChecked()) {
            m_canvas->setDraw(PartCanvas::Draw::Arc, layer, back, width);  // its start, its end, then a point it passes
            return;
        }
        // Without the mouse: half a circle to be given its ends and its bow in the table.
        FootprintGraphic graphic;
        graphic.kind = FootprintGraphic::Kind::Arc;
        graphic.layer = layer;
        graphic.back = back;
        graphic.width = width;
        graphic.a = {fromMm(-1), 0};
        graphic.b = {fromMm(1), 0};
        graphic.radius = fromMm(1);
        m_footprint.graphics.push_back(graphic);
        fillGraphics();
        markChanged();
        m_canvas->fit();
    });
    // A symbol has polygons as well: an arrow head, the body of a diode.
    m_addSymbolPolygon = new QPushButton(QStringLiteral("+ ") + tr("Polygon"), m_graphicsButtons);
    m_addSymbolPolygon->setObjectName(QStringLiteral("addSymbolPolygon"));
    m_addSymbolPolygon->setToolTip(tr("In the picture a corner of a polygon is dragged to move it; Alt and a click on a side adds a corner, Alt and a click on a corner takes it away"));
    graphicButtons->addWidget(m_addSymbolPolygon);
    connect(m_addSymbolPolygon, &QPushButton::clicked, this, [this] {
        if (m_byMouse->isChecked()) {
            m_canvas->setDraw(PartCanvas::Draw::Polygon);
        } else {
            addGraphic(SymbolGraphic::Kind::Polygon);
        }
    });
    m_byMouse = new QCheckBox(tr("With the mouse"), m_graphicsButtons);
    m_byMouse->setObjectName(QStringLiteral("byMouse"));
    m_byMouse->setToolTip(tr("The + buttons then start drawing in the picture: two clicks make a line, a rectangle or a circle, three an arc, a click for each corner a polygon; Esc or a right click ends it"));
    graphicButtons->addWidget(m_byMouse);
    m_addText = new QPushButton(QStringLiteral("+ ") + tr("Text"), m_graphicsButtons);
    m_addCourtyard = new QPushButton(tr("Courtyard"), m_graphicsButtons);
    m_addCourtyard->setToolTip(tr("Draws the courtyard around the pads and the body, with 0.25 mm to spare"));
    graphicButtons->addWidget(m_addText);
    graphicButtons->addWidget(m_addCourtyard);
    connect(m_addText, &QPushButton::clicked, this, [this] { addDrawing(Drawing::Text); });
    connect(m_addCourtyard, &QPushButton::clicked, this, &LibraryEditor::makeCourtyard);
    auto* dropGraphic = new QPushButton(tr("Remove"), m_graphicsButtons);
    graphicButtons->addWidget(dropGraphic);
    m_fields = new QTableWidget(0, 2, right);
    m_fields->installEventFilter(this);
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
    form->addRow(m_placementLabel);
    form->addRow(m_placementBox);
    form->addRow(m_prefixLabel, m_prefix);
    m_pinNames = new QCheckBox(tr("Write the names of the pins"), right);
    m_pinNames->setObjectName(QStringLiteral("pinNames"));
    m_pinNumbers = new QCheckBox(tr("Write the numbers of the pins"), right);
    m_pinNumbers->setObjectName(QStringLiteral("pinNumbers"));
    m_pinNameOffset = new LengthBox(right);
    m_pinNameOffset->setObjectName(QStringLiteral("pinNameOffset"));
    m_pinNameOffset->setRange(0, 20);
    m_pinNameOffset->setSingleStep(0.1);
    m_pinNameOffsetLabel = new QLabel(tr("Pin names start inside the body by (0 = outside, above the pins)"), right);
    m_pinNameOffsetLabel->setWordWrap(true);
    form->addRow(m_pinNames);
    form->addRow(m_pinNumbers);
    form->addRow(m_pinNameOffsetLabel, m_pinNameOffset);
    m_chooseFootprint = new QPushButton(tr("Choose..."), right);
    auto* footprintRow = new QHBoxLayout;
    footprintRow->addWidget(m_symbolFootprint, 1);
    footprintRow->addWidget(m_chooseFootprint);
    form->addRow(m_footprintLabel, footprintRow);
    m_partState = new QLabel(right);
    m_partState->setWordWrap(true);
    m_partState->setMinimumHeight(m_partState->fontMetrics().lineSpacing() * 3);
    m_partState->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    form->addRow(m_partState);
    connect(m_chooseFootprint, &QPushButton::clicked, this, [this] {
        const QString chosen = chooseFootprint(m_symbolFootprint->text().trimmed());
        if (!chosen.isEmpty() && chosen != m_symbolFootprint->text()) {
            m_symbolFootprint->setText(chosen);
            readTables();
            markChanged();
            showPartState();
        }
    });
    connect(m_symbolFootprint, &QLineEdit::textEdited, this, [this] { showPartState(); });
    form->addRow(m_valueLabel, m_value);
    m_unitShownLabel = new QLabel(tr("Drawn"), right);
    m_unitShown = new QComboBox(right);
    m_unitShown->setObjectName(QStringLiteral("unitShown"));
    m_unitShown->setMinimumWidth(150);
    m_unitShown->setToolTip(tr("A symbol of several units (gates, halves of a dual op-amp): the column Unit of the pins and of the drawing says where each belongs."));
    form->addRow(m_unitShownLabel, m_unitShown);
    connect(m_unitShown, &QComboBox::currentIndexChanged, this, [this] { m_canvas->setShownUnit(m_unitShown->currentData().toInt()); });
    form->addRow(m_rows);
    form->addRow(rowButtons);
    form->addRow(m_graphicsLabel);
    form->addRow(m_graphics);
    form->addRow(m_graphicsButtons);
    form->addRow(m_fields);
    // The part as it will be placed: its symbol, its footprint and its 3D model, as in the window for choosing a part.
    m_preview = new PartPreview(right);
    m_preview->setObjectName(QStringLiteral("partPreview"));
    m_preview->setMinimumHeight(150);
    m_preview->setMaximumHeight(240);
    // The pictures stand on top and the button that stores the part at the bottom, always in sight; what is
    // between them scrolls, so the editor fits a small screen and does not force the window to be large.
    auto* fieldsScroll = new QScrollArea(split);
    fieldsScroll->setObjectName(QStringLiteral("partFields"));
    fieldsScroll->setWidget(right);
    fieldsScroll->setWidgetResizable(true);
    fieldsScroll->setFrameShape(QFrame::NoFrame);
    fieldsScroll->setMinimumSize(200, 80);
    auto* column = new QWidget(split);
    auto* columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(6, 6, 6, 6);
    columnLayout->addWidget(m_preview);
    columnLayout->addWidget(fieldsScroll, 1);
    columnLayout->addWidget(store);
    columnLayout->addWidget(m_state);
    split->addWidget(left);
    split->addWidget(middle);
    m_fieldsScroll = fieldsScroll;
    split->addWidget(column);
    split->setChildrenCollapsible(false);
    left->setMinimumWidth(160);

    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 0);
    split->setSizes({240, 600, 460});

    connect(m_kindBox, &QComboBox::activated, this, [this](int index) {
        if (!letGo()) {
            m_kindBox->setCurrentIndex(m_kind == Kind::Symbol ? 1 : m_modelsOnly ? 2 : 0);
            return;
        }
        m_modelsOnly = index == 2;
        setKind(index == 1 ? Kind::Symbol : Kind::Footprint);
    });
    connect(m_groupBox, &QComboBox::activated, this, [this](int index) { setGrouping(static_cast<Grouping>(index)); });
    connect(m_filter, &QLineEdit::textChanged, this, [this] {
        m_listedFootprints = m_listedSymbols = 0;
        refreshList();
    });
    // A click on a part opens it; a click on a group only folds it. The keys of the tools work at once.
    const auto openItem = [this](QTreeWidgetItem* item) {
        const QString name = item->data(0, Qt::UserRole).toString();
        if (name.isEmpty() || name.toStdString() == (m_kind == Kind::Footprint ? m_footprint.name : m_symbol.name)) {
            // A click goes with a double one or Enter: what is open already stays as it is, with its changes.
            if (name.isEmpty() || m_changed) return;
        }
        if (letGo() && open(name)) m_canvas->setFocus();
    };
    connect(m_tree, &QTreeWidget::itemActivated, this, openItem);
    connect(m_tree, &QTreeWidget::itemClicked, this, openItem);
    connect(fresh, &QPushButton::clicked, this, [this] {
        if (!letGo()) return;
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("New Part"), tr("Name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (ok && !name.isEmpty()) {
            startNew(name);
        }
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const QString name = m_tree->currentItem() ? m_tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
        if (name.isEmpty()) {
            return;
        }
        if (!removeOwn(name)) {
            QMessageBox::information(this, tr("Delete"), tr("%1 comes with the program and cannot be deleted. Only your own parts can.").arg(name));
        }
    });
    connect(add, &QPushButton::clicked, this, &LibraryEditor::addRow);
    connect(drop, &QPushButton::clicked, this, &LibraryEditor::removeSelectedRow);
    connect(m_pattern, &QPushButton::clicked, this, [this] { m_kind == Kind::Footprint ? askPattern() : askBox(); });
    connect(m_ipc, &QPushButton::clicked, this, &LibraryEditor::askIpc);
    connect(dropGraphic, &QPushButton::clicked, this, [this] {
        const int row = m_graphics->currentRow();
        if (m_kind == Kind::Symbol && row >= 0 && row < static_cast<int>(m_symbol.graphics.size())) {
            m_symbol.graphics.erase(m_symbol.graphics.begin() + row);
            fillGraphics();
            markChanged();
        } else if (m_kind == Kind::Footprint && row >= 0 && row < static_cast<int>(m_footprint.graphics.size())) {
            m_footprint.graphics.erase(m_footprint.graphics.begin() + row);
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
    connect(m_pinNames, &QCheckBox::clicked, this, edited);
    connect(m_pinNumbers, &QCheckBox::clicked, this, edited);
    connect(m_pinNameOffset, &QDoubleSpinBox::valueChanged, this, edited);
    connect(m_graphics, &QTableWidget::itemChanged, this, [this, edited] {
        if (m_loading) return;
        m_reshaped = false;
        edited();
        if (m_reshaped) {
            m_reshaped = false;
            fillGraphics();   // the corners of the new polygon, to be written over
        }
    });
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
    connect(m_graphics, &QTableWidget::currentCellChanged, this, [this](int row) {
        if (!m_loading) m_canvas->setSelectedGraphic(row);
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
    connect(m_canvas, &PartCanvas::drawn, this, [this] {
        fillGraphics();
        m_loading = true;
        m_graphics->setCurrentCell(m_graphics->rowCount() - 1, 0);
        m_loading = false;
        m_canvas->setSelectedGraphic(m_graphics->rowCount() - 1);
        markChanged();
    });
    connect(m_canvas, &PartCanvas::pickedGraphic, this, [this](int index) {
        m_loading = true;   // the picture knows already what is selected in it
        if (index < m_graphics->rowCount()) m_graphics->setCurrentCell(index, 0);
        m_loading = false;
    });
    connect(m_canvas, &PartCanvas::movedSeveral, this, [this] {
        fillRows();
        fillGraphics();
        markChanged();
    });
    connect(m_canvas, &PartCanvas::placed, this, [this](Point at) {
        if (m_kind == Kind::Footprint) {
            Pad pad = m_canvas->ghostPad();
            pad.offset = at;
            m_footprint.pads.push_back(pad);
        } else {
            SymbolPin pin = m_canvas->ghostPin();
            pin.at = at;
            pin.unit = m_canvas->shownUnit();
            m_symbol.pins.push_back(pin);
        }
        fillRows();
        m_loading = true;
        m_rows->setCurrentCell(m_rows->rowCount() - 1, 0);
        m_loading = false;
        markChanged();
        nextGhost();
        showHint();
    });
    connect(m_canvas, &PartCanvas::textWanted, this, [this](Point at) {
        bool ok = false;
        const QString text = QInputDialog::getText(this, tr("Text"), tr("Text:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || text.isEmpty()) return;
        if (m_kind == Kind::Symbol) {
            SymbolGraphic graphic;
            graphic.kind = SymbolGraphic::Kind::Text;
            graphic.unit = m_canvas->shownUnit();
            graphic.a = at;
            graphic.radius = fromMm(1.27);
            graphic.text = text.toStdString();
            m_symbol.graphics.push_back(graphic);
        } else {
            FootprintGraphic graphic;
            graphic.kind = FootprintGraphic::Kind::Text;
            parseDrawLayer(m_drawLayerBox->currentText().toStdString(), graphic.layer, graphic.back);
            graphic.a = at;
            graphic.size = fromMm(1.0);
            graphic.width = fromMm(0.15);
            graphic.text = text.toStdString();
            m_footprint.graphics.push_back(graphic);
        }
        fillGraphics();
        markChanged();
    });
    connect(m_canvas, &PartCanvas::selectionChanged, this, &LibraryEditor::showHint);
    connect(m_canvas, &PartCanvas::drawEnded, this, [this] {
        m_tools[0]->setChecked(true);
        showHint();
    });
    connect(m_canvas, &PartCanvas::toolWanted, this, &LibraryEditor::startTool);
    connect(m_canvas, &PartCanvas::turnWanted, this, [this](int turn) { turnSelected(static_cast<Turn>(turn)); });
    connect(m_canvas, &PartCanvas::duplicateWanted, this, &LibraryEditor::duplicateSelected);
    connect(m_canvas, &PartCanvas::deleteWanted, this, &LibraryEditor::deleteSelected);
    connect(m_canvas, &PartCanvas::nudgeWanted, this, &LibraryEditor::moveSelectedBy);
    connect(m_canvas, &PartCanvas::editWanted, this, &LibraryEditor::editSelected);
    connect(m_canvas, &PartCanvas::activated, this, &LibraryEditor::editSelected);
    // After the click is done with: a menu holds on to the mouse.
    connect(m_canvas, &PartCanvas::menuWanted, this, &LibraryEditor::selectionMenu, Qt::QueuedConnection);
    buildTools(tools);
    connect(m_canvas, &PartCanvas::movedGraphic, this, [this] {
        const int row = m_graphics->currentRow();
        fillGraphics();
        m_loading = true;
        if (row >= 0 && row < m_graphics->rowCount()) m_graphics->setCurrentCell(row, 0);
        m_loading = false;
        markChanged();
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

// The heads of the columns of the two tables. A column of lengths says which units its numbers are in.
void LibraryEditor::labelColumns() {
    const auto in = [](const QString& name) { return name + QStringLiteral(" (") + LengthBox::units() + QLatin1Char(')'); };
    if (m_kind == Kind::Symbol) {
        m_rows->setHorizontalHeaderLabels({tr("Number"), tr("Name"), in(QStringLiteral("X")), in(QStringLiteral("Y")), tr("Direction"), in(tr("Length")), tr("Hidden"), tr("Type"), tr("Unit"),
                                           in(tr("Name moved")), in(tr("Number moved"))});
        m_rows->horizontalHeaderItem(9)->setToolTip(tr("This pin's name moved from where the names of all pins are, as x y; empty = not moved"));
        m_rows->horizontalHeaderItem(10)->setToolTip(tr("This pin's number moved from where the numbers of all pins are, as x y; empty = not moved"));
        m_graphics->setHorizontalHeaderLabels({tr("Kind"), in(QStringLiteral("X1")), in(QStringLiteral("Y1")), in(QStringLiteral("X2")), in(QStringLiteral("Y2")),
                                               in(tr("Radius / Bow")), tr("Filled"), tr("Unit"), in(tr("Width")), tr("Text")});
        m_graphics->horizontalHeaderItem(8)->setToolTip(tr("Width of its line; empty = as the outlines of all parts (Schematic > Line Widths)"));
        m_graphics->horizontalHeaderItem(5)->setToolTip(tr("Of a polygon: its corners, as x y; x y; x y"));
    } else {
        m_rows->setHorizontalHeaderLabels({tr("Pad"), tr("Type"), tr("Shape"), in(QStringLiteral("X")), in(QStringLiteral("Y")), in(tr("Width")), in(tr("Height")),
                                           tr("Rotation"), in(tr("Drill")), tr("Corners %"), in(tr("Mask +")), in(tr("Paste -")), tr("No paste"), in(tr("Outline of a polygon"))});
        m_rows->horizontalHeaderItem(10)->setToolTip(tr("Mask opening larger than this pad by this much; empty = as the footprint or the board says"));
        m_rows->horizontalHeaderItem(11)->setToolTip(tr("Paste opening smaller than this pad by this much; empty = as the footprint or the board says"));
        m_rows->horizontalHeaderItem(12)->setToolTip(tr("Anything written here: the pad gets no opening in the paste stencil"));
        m_rows->horizontalHeaderItem(13)->setToolTip(tr("Polygon pads: the corners around the middle of the pad, as x y; x y; x y. In the picture a corner is dragged to move it; Alt and a click on a side adds a corner, Alt and a click on a corner takes it away"));
        m_graphics->setHorizontalHeaderLabels({tr("Layer"), tr("Kind"), in(QStringLiteral("X1")), in(QStringLiteral("Y1")), in(QStringLiteral("X2")), in(QStringLiteral("Y2")),
                                               in(tr("Radius")), in(tr("Width")), tr("Text"), in(tr("Size"))});
        m_graphics->horizontalHeaderItem(8)->setToolTip(tr("Of a polygon: its corners, as x y; x y; x y"));
    }
}

// The units of View -> Units have changed: the tables show the same part in the new ones.
void LibraryEditor::unitsChanged() {
    const bool loading = m_loading;
    m_loading = true;
    labelColumns();
    m_loading = loading;
    fillRows();
    fillGraphics();
}

void LibraryEditor::setKind(Kind kind) {
    m_kind = kind;
    const bool symbol = kind == Kind::Symbol;
    m_loading = true;
    m_modelsOnly = m_modelsOnly && !symbol;
    m_kindBox->setCurrentIndex(symbol ? 1 : m_modelsOnly ? 2 : 0);
    m_loading = false;
    m_canvas->setSymbolMode(symbol);
    for (QWidget* widget : std::initializer_list<QWidget*>{m_heightLabel, m_model, m_modelButtons, m_placementLabel, m_placementBox}) {
        widget->setVisible(!symbol);
    }
    for (QWidget* widget : std::initializer_list<QWidget*>{m_prefixLabel, m_prefix, m_pinNames, m_pinNumbers, m_pinNameOffsetLabel, m_pinNameOffset, m_footprintLabel, m_symbolFootprint, m_chooseFootprint,
                                                           m_partState, m_valueLabel, m_value, m_unitShownLabel, m_unitShown}) {
        widget->setVisible(symbol);
    }
    m_addText->setVisible(!symbol);
    m_addSymbolPolygon->setVisible(symbol);
    m_addFootprintArc->setVisible(!symbol);
    m_addShape->setText(QStringLiteral("+ ") + (symbol ? tr("Arc") : tr("Polygon")));
    m_addShape->setToolTip(symbol ? QString() : m_addSymbolPolygon->toolTip());
    m_addCourtyard->setVisible(!symbol);
    m_graphicsLabel->setText(symbol ? tr("Drawing") : tr("Drawing on the layers: silkscreen, fabrication, courtyard..."));
    m_pattern->setText(symbol ? tr("Box from a pin list...") : tr("Pads in a pattern..."));
    m_ipc->setVisible(!symbol);
    for (QAction* action : m_footprintTools) action->setVisible(!symbol);
    m_drawLayerLabel->setVisible(!symbol);
    m_drawLayerBox->setVisible(!symbol);
    m_tools[static_cast<int>(PartCanvas::Draw::Pin)]->setText((symbol ? tr("Add Pins") : tr("Add Pads")) + QStringLiteral("  (P)"));
    m_tools[static_cast<int>(PartCanvas::Draw::Pin)]->setIcon(Icons::get(symbol ? QStringLiteral("sch-hier") : QStringLiteral("brd-hole")));
    m_patternTool->setText(symbol ? tr("Box from a pin list...") : tr("Pads in a pattern..."));
    m_canvas->setDraw(PartCanvas::Draw::None);
    m_tools[0]->setChecked(true);
    showHint();

    m_loading = true;
    if (symbol) {
        // The last column: the unit a pin belongs to in a symbol of several units (1, 2 ...); empty = every unit.
        m_rows->setColumnCount(11);
        m_rows->setItemDelegateForColumn(7, new ChoiceDelegate(pinTypes(), m_rows));
        m_rows->setItemDelegateForColumn(1, new QStyledItemDelegate(m_rows));
        m_rows->setItemDelegateForColumn(2, new QStyledItemDelegate(m_rows));
        m_rows->setItemDelegateForColumn(4, new ChoiceDelegate(directions(), m_rows));
        m_rows->setItemDelegateForColumn(6, new ChoiceDelegate(yesNo(), m_rows));
        m_graphics->setColumnCount(10);   // the last one: what a text says
        m_graphics->setItemDelegateForColumn(0, new ChoiceDelegate(graphicKinds(), m_graphics));
        m_graphics->setItemDelegateForColumn(6, new ChoiceDelegate(yesNo(), m_graphics));
        m_graphics->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    } else {
        m_rows->setColumnCount(14);
        m_rows->setItemDelegateForColumn(1, new ChoiceDelegate(padTypes(), m_rows));
        m_rows->setItemDelegateForColumn(2, new ChoiceDelegate(padShapes(), m_rows));
        m_rows->setItemDelegateForColumn(4, new QStyledItemDelegate(m_rows));
        m_rows->setItemDelegateForColumn(6, new QStyledItemDelegate(m_rows));
        m_graphics->setColumnCount(10);
        m_graphics->setItemDelegateForColumn(0, new ChoiceDelegate(drawLayerChoices(), m_graphics));
        m_graphics->setItemDelegateForColumn(1, new ChoiceDelegate(drawingKinds(), m_graphics));
        m_graphics->setItemDelegateForColumn(6, new QStyledItemDelegate(m_graphics));
        m_graphics->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    }
    labelColumns();
    m_rows->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_loading = false;

    m_footprint = {};
    m_symbol = {};
    m_changed = false;
    loadPart();
    m_listedFootprints = m_listedSymbols = 0;
    refreshList();
}

void LibraryEditor::setGrouping(Grouping grouping) {
    m_grouping = grouping;
    m_groupBox->setCurrentIndex(static_cast<int>(grouping));
    m_listedFootprints = m_listedSymbols = 0;
    refreshList();
}

void LibraryEditor::setModelsOnly(bool only) {
    m_modelsOnly = only;
    setKind(Kind::Footprint);
}

void LibraryEditor::refreshList() {
    // Nothing to do while the libraries are what the list shows.
    if (m_listedFootprints == m_session.library.size() && m_listedSymbols == m_session.symbols.size()) {
        return;
    }
    m_listedFootprints = m_session.library.size();
    m_listedSymbols = m_session.symbols.size();
    const QStringList words = m_filter->text().toLower().split(' ', Qt::SkipEmptyParts);
    const auto matches = [&](const std::string& name, const std::string& group) {
        const QString lower = QString::fromStdString(name + " " + group).toLower();
        return std::all_of(words.begin(), words.end(), [&](const QString& word) { return lower.contains(word); });
    };
    // The parts that match, group by group; the user's own parts come first in each.
    struct Entry {
        std::string name;
        bool own = false;
    };
    std::map<std::string, std::vector<Entry>> groups;
    int total = 0;
    const auto list = [&](const std::string& name, const std::string& category, const std::string& library, bool own) {
        const std::string group = m_grouping == Grouping::Category ? category : m_grouping == Grouping::Library ? library : std::string();
        if (!matches(name, group)) {
            return;
        }
        ++total;
        std::vector<Entry>& entries = groups[group];
        entries.insert(own ? std::find_if(entries.begin(), entries.end(), [](const Entry& entry) { return !entry.own; }) : entries.end(), {name, own});
    };
    if (m_kind == Kind::Footprint) {
        for (const auto& [name, part] : m_session.library) {
            if (!m_modelsOnly || ctrleda::core::hasModel(part)) {
                list(name, ctrleda::core::footprintCategory(part), m_session.libraryOfFootprint(name), m_session.ownFootprints.count(name) > 0);
            }
        }
    } else {
        for (const auto& [name, part] : m_session.symbols) {
            list(name, ctrleda::core::symbolCategory(part), m_session.libraryOfSymbol(name), m_session.ownSymbols.count(name) > 0);
        }
    }

    m_tree->clear();
    QFont bold = m_tree->font();
    bold.setBold(true);
    int shown = 0;
    for (const auto& [group, entries] : groups) {
        QTreeWidgetItem* parent = nullptr;
        if (m_grouping != Grouping::None) {
            // The categories the program knows are named in the language of the window.
            const QString name = m_grouping == Grouping::Category ? tr(group.c_str()) : QString::fromStdString(group);
            parent = new QTreeWidgetItem(m_tree, {QStringLiteral("%1  (%2)").arg(name).arg(entries.size())});
            parent->setFlags(Qt::ItemIsEnabled | Qt::ItemIsDropEnabled);
            parent->setData(0, Qt::UserRole + 1, QString::fromStdString(group));
        }
        for (const Entry& entry : entries) {
            // Folded groups hold all their parts; one long list is cut short.
            if (++shown > kListLimit && !parent) {
                break;
            }
            auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
            item->setText(0, QString::fromStdString(entry.name));
            item->setData(0, Qt::UserRole, QString::fromStdString(entry.name));
            // Only where the list is by category does dragging a part mean anything.
            item->setFlags(m_grouping == Grouping::Category ? (Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled) : (Qt::ItemIsEnabled | Qt::ItemIsSelectable));
            if (entry.own) {
                item->setFont(0, bold);  // the user's own parts stand out
            }
        }
    }
    // A search opens the groups it found something in; a few groups are open anyway.
    if (!words.isEmpty() || total <= 60) {
        m_tree->expandAll();
    }
    const QString what = m_modelsOnly ? tr("%1 footprints with a 3D model") : tr("%1 parts");
    m_count->setText(total > kListLimit && m_grouping == Grouping::None ? tr("%1 parts, the first %2 shown").arg(total).arg(kListLimit)
                     : m_grouping == Grouping::None ? what.arg(total) : what.arg(total) + QStringLiteral(" · ") + tr("%1 groups").arg(groups.size()));
}

// The symbol as a whole part: is its footprint there, do pins and pads fit, is there a 3D model.
QString LibraryEditor::partState() const { return m_partState->text(); }

void LibraryEditor::showPartState() {
    if (m_kind != Kind::Symbol) {
        m_partState->clear();
        return;
    }
    const std::string name = m_symbolFootprint->text().trimmed().toStdString();
    const auto found = m_session.library.find(name);
    const QString category = tr(ctrleda::core::symbolCategory(m_symbol).c_str());
    if (name.empty()) {
        m_partState->setText(tr("Category: %1. The part has no footprint yet: choose one, so it can go on a board.").arg(category));
        return;
    }
    if (found == m_session.library.end()) {
        m_partState->setText(tr("Category: %1. The footprint %2 is not in the libraries.").arg(category, QString::fromStdString(name)));
        return;
    }
    const ctrleda::core::PartFit fit = ctrleda::core::partFit(m_symbol, found->second);
    QStringList lines = {tr("Category: %1. Footprint: %2 pads, %3.")
                             .arg(category)
                             .arg(found->second.pads.size())
                             .arg(tr(ctrleda::core::footprintCategory(found->second).c_str()))};
    if (!fit.fits()) {
        QStringList pins;
        for (const std::string& pin : fit.pinsWithoutPad) {
            pins << QString::fromStdString(pin);
        }
        lines << tr("Pins without a pad: %1.").arg(pins.join(QStringLiteral(", ")));
    } else {
        lines << tr("Every pin has its pad.");
    }
    lines << (ctrleda::core::hasModel(found->second) ? tr("3D model: yes.") : tr("3D model: none, the part will not be drawn in 3D."));
    m_partState->setText(lines.join(QStringLiteral(" ")));
}

QString LibraryEditor::chooseFootprint(const QString& current) {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Choose a Footprint"));
    dialog.resize(460, 600);
    auto* layout = new QVBoxLayout(&dialog);
    auto* filter = new QLineEdit(&dialog);
    filter->setPlaceholderText(tr("Search"));
    auto* tree = new QTreeWidget(&dialog);
    tree->setHeaderLabels({tr("Footprint"), tr("Pads"), tr("3D")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(filter);
    layout->addWidget(tree, 1);
    layout->addWidget(buttons);
    const auto fill = [&] {
        const QStringList words = filter->text().toLower().split(' ', Qt::SkipEmptyParts);
        tree->clear();
        std::map<std::string, QTreeWidgetItem*> groups;
        int shown = 0;
        for (const auto& [name, part] : m_session.library) {
            const std::string category = ctrleda::core::footprintCategory(part);
            const QString lower = QString::fromStdString(name + " " + category).toLower();
            if (!std::all_of(words.begin(), words.end(), [&](const QString& word) { return lower.contains(word); }) || ++shown > kListLimit) {
                continue;
            }
            QTreeWidgetItem*& group = groups[category];
            if (!group) {
                group = new QTreeWidgetItem(tree, {tr(category.c_str())});
                group->setFlags(Qt::ItemIsEnabled);
            }
            auto* item = new QTreeWidgetItem(group, {QString::fromStdString(name), QString::number(part.pads.size()),
                                                     ctrleda::core::hasModel(part) ? tr("yes") : QString()});
            item->setData(0, Qt::UserRole, QString::fromStdString(name));
            if (QString::fromStdString(name) == current) {
                tree->setCurrentItem(item);
            }
        }
        if (!words.isEmpty() || shown <= 60) {
            tree->expandAll();
        } else if (tree->currentItem()) {
            tree->currentItem()->parent()->setExpanded(true);
        }
    };
    fill();
    connect(filter, &QLineEdit::textChanged, &dialog, fill);
    connect(tree, &QTreeWidget::itemDoubleClicked, &dialog, [&](QTreeWidgetItem* item) {
        if (!item->data(0, Qt::UserRole).toString().isEmpty()) {
            dialog.accept();
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || !tree->currentItem()) {
        return {};
    }
    return tree->currentItem()->data(0, Qt::UserRole).toString();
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
            m_footprint.model = m_session.findModel(m_footprint.modelName, m_footprint.name);
        }
        // The model as it was before it was put on the footprint, so the numbers can be changed.
        m_modelSource = m_footprint.model ? ctrleda::core::unplacedMesh(*m_footprint.model, m_footprint.modelPlacement) : nullptr;
    } else {
        const auto found = m_session.symbols.find(name.toStdString());
        if (found == m_session.symbols.end()) {
            return false;
        }
        m_symbol = found->second;
        // Another symbol: one of several units is shown unit by unit, the first to begin with (all of them
        // lie over each other); "All units" stays to be chosen.
        if (m_symbol.units > 1 || m_canvas->shownUnit() > 0) m_canvas->setShownUnit(m_symbol.units > 1 ? 1 : 0);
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
    m_canvas->setFocus();
}

void LibraryEditor::markChanged() {
    m_changed = true;
    if (m_restoring) return;  // the tables are filled again from an undone step: no new step
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_undo.empty() || now - m_lastStep > 700) {
        m_undo.push_back(m_shown);
        if (m_undo.size() > 100) m_undo.erase(m_undo.begin());
    }
    m_lastStep = now;
    m_redo.clear();
    m_shown = {m_footprint, m_symbol};
    const std::string& name = m_kind == Kind::Footprint ? m_footprint.name : m_symbol.name;
    const bool own = m_kind == Kind::Footprint ? m_session.ownFootprints.count(name) > 0 : m_session.ownSymbols.count(name) > 0;
    const bool known = m_kind == Kind::Footprint ? m_session.library.count(name) > 0 : m_session.symbols.count(name) > 0;
    m_state->setText(known && !own ? tr("Changed. This part comes with the program: saving puts your version into your own library.")
                                   : tr("Changed, not saved yet."));
    m_canvas->update();
    refreshPreview();
}

void LibraryEditor::restore(Shown shown) {
    m_footprint = std::move(shown.footprint);
    m_symbol = std::move(shown.symbol);
    m_shown = {m_footprint, m_symbol};
    m_changed = true;
    m_restoring = true;
    loadPart();
    m_restoring = false;
    m_lastStep = 0;
}

bool LibraryEditor::undo() {
    if (m_undo.empty()) return false;
    m_redo.push_back({m_footprint, m_symbol});
    Shown back = std::move(m_undo.back());
    m_undo.pop_back();
    restore(std::move(back));
    return true;
}

bool LibraryEditor::redo() {
    if (m_redo.empty()) return false;
    m_undo.push_back({m_footprint, m_symbol});
    Shown again = std::move(m_redo.back());
    m_redo.pop_back();
    restore(std::move(again));
    return true;
}

void LibraryEditor::loadPart() {
    m_loading = true;
    if (m_kind == Kind::Footprint) {
        m_name->setText(QString::fromStdString(m_footprint.name));
        if (!m_footprint.model) m_modelSource.reset();   // a new part, or one without a model
        showPlacement();
        m_model->setText(m_footprint.model ? tr("%1, %2 mm tall").arg(QString::fromStdString(m_footprint.model->source)).arg(m_footprint.model->max[2], 0, 'f', 2)
                                           : tr("None: the part is not drawn in 3D"));
    } else {
        m_name->setText(QString::fromStdString(m_symbol.name));
        m_prefix->setText(QString::fromStdString(m_symbol.prefix));
        m_pinNames->setChecked(!m_symbol.hidePinNames);
        m_pinNumbers->setChecked(!m_symbol.hidePinNumbers);
        {
            const QSignalBlocker quiet(m_pinNameOffset);  // filling the field is no change of the part
            m_pinNameOffset->setValue(toMm(m_symbol.pinNameOffset));
        }
        m_symbolFootprint->setText(QString::fromStdString(m_symbol.footprint));
        m_value->setText(QString::fromStdString(m_symbol.value));
    }
    m_loading = false;
    if (!m_restoring) {
        // Another part: its own history starts.
        m_shown = {m_footprint, m_symbol};
        m_undo.clear();
        m_redo.clear();
    }
    showPartState();
    fillRows();
    fillGraphics();
    fillFields();
    m_state->setText(m_changed ? tr("Changed, not saved yet.") : QString());
    m_canvas->setSelected(-1);
    m_canvas->fit();
    refreshPreview();
}

// The three pictures under the tables follow the part being edited.
void LibraryEditor::refreshPreview() {
    if (!m_preview) return;
    const auto modelOf = [&](const Footprint& footprint) {
        return footprint.model ? footprint.model : footprint.modelName.empty() ? nullptr : m_session.findModel(footprint.modelName, footprint.name);
    };
    if (m_kind == Kind::Footprint) {
        // A footprint has no symbol of its own; the one it is used with is shown beside it, as it is placed.
        m_preview->show(m_footprint.pads.empty() ? nullptr : m_session.symbolFor(m_footprint), m_footprint.pads.empty() ? nullptr : &m_footprint,
                        modelOf(m_footprint));
        return;
    }
    const auto found = m_session.library.find(m_symbol.footprint);
    const Footprint* footprint = found == m_session.library.end() ? nullptr : &found->second;
    m_preview->show(m_symbol.pins.empty() && m_symbol.graphics.empty() ? nullptr : &m_symbol, footprint, footprint ? modelOf(*footprint) : nullptr);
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
            put(row, 2, padShapes()[pad.shape == PadShape::Rect ? 0 : pad.shape == PadShape::Circle ? 1 : pad.shape == PadShape::Oval ? 2 : pad.shape == PadShape::RoundRect ? 3 : 4]);
            put(row, 3, mmText(pad.offset.x));
            put(row, 4, mmText(pad.offset.y));
            put(row, 5, mmText(pad.width));
            put(row, 6, mmText(pad.height));
            put(row, 7, QString::number(pad.rotation));
            // A slot reads "2.85 x 1.35": its size along the pad's x and y.
            put(row, 8, padSlot(pad) ? mmText(pad.drill) + QStringLiteral(" x ") + mmText(pad.drillHeight) : mmText(pad.drill));
            put(row, 9, pad.shape == PadShape::RoundRect ? QString::number(pad.cornerRatio * 100, 'g', 4) : QString());
            put(row, 10, pad.maskExpansion ? mmText(*pad.maskExpansion) : QString());
            put(row, 11, pad.pasteShrink ? mmText(*pad.pasteShrink) : QString());
            put(row, 12, pad.noPaste ? tr("yes") : QString());
            QStringList corners;
            if (pad.shape == PadShape::Polygon) {
                for (Point p : pad.outline) corners << mmText(p.x) + QLatin1Char(' ') + mmText(p.y);
            }
            put(row, 13, corners.join(QStringLiteral("; ")));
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
            put(row, 7, pinTypes()[static_cast<int>(pin.type)]);
            put(row, 8, pin.unit > 0 ? QString::number(pin.unit) : QString());
            const auto shift = [](Point p) { return p == Point{} ? QString() : mmText(p.x) + QLatin1Char(' ') + mmText(p.y); };
            put(row, 9, shift(pin.nameShift));
            put(row, 10, shift(pin.numberShift));
        }
        // Which unit the drawing shows: all over each other, or one.
        m_unitShown->blockSignals(true);
        m_unitShown->clear();
        m_unitShown->addItem(tr("All units"), 0);
        for (int unit = 1; unit <= m_symbol.units && m_symbol.units > 1; ++unit) {
            m_unitShown->addItem(tr("Unit %1").arg(unit), unit);
        }
        m_unitShown->setCurrentIndex(std::clamp(m_canvas->shownUnit(), 0, m_symbol.units > 1 ? m_symbol.units : 0));
        m_unitShown->blockSignals(false);
        m_canvas->setShownUnit(m_unitShown->currentData().toInt());
    }
    m_loading = false;
}

namespace {

// The corners of a polygon as the tables write them: "x y; x y; x y", in the unit shown.
QString cornersText(const std::vector<Point>& points) {
    QStringList corners;
    for (Point p : points) corners << mmText(p.x) + QLatin1Char(' ') + mmText(p.y);
    return corners.join(QStringLiteral("; "));
}

// The corners written in a cell, when they are three or more good pairs.
std::optional<std::vector<Point>> cornersFrom(const QString& text) {
    std::vector<Point> corners;
    for (const QString& pair : text.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList numbers = pair.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        bool xFine = false, yFine = false;
        const double x = LengthBox::tableValue(numbers.value(0), &xFine), y = LengthBox::tableValue(numbers.value(1), &yFine);
        if (numbers.size() != 2 || !xFine || !yFine) return std::nullopt;
        corners.push_back({fromMm(x), fromMm(y)});
    }
    if (corners.size() < 3) return std::nullopt;
    return corners;
}

// A drawing made a polygon by changing its kind in the table: the corners of what it was. A line becomes the
// side of a rectangle a quarter as deep as it is long; a rectangle, a circle (sixteen corners) and an arc
// (closed along its chord) keep their outline.
std::vector<Point> cornersOfShape(int kind, Point a, Point b, Coord radius) {
    enum { Line, Rect, Circle, Arc };
    std::vector<Point> corners;
    if (kind == Rect) {
        corners = {a, {b.x, a.y}, b, {a.x, b.y}};
    } else if (kind == Circle && radius > 0) {
        for (int k = 0; k < 16; ++k) {
            const double angle = 2 * 3.14159265358979323846 * k / 16;
            corners.push_back({a.x + static_cast<Coord>(std::llround(static_cast<double>(radius) * std::cos(angle))),
                               a.y + static_cast<Coord>(std::llround(static_cast<double>(radius) * std::sin(angle)))});
        }
    } else if (kind == Arc && radius != 0 && !(a == b)) {
        corners = arcPoints(a, b, radius);
    } else if (kind == Line && !(a == b)) {
        const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y);
        const Point side{static_cast<Coord>(std::llround(-dy / 4)), static_cast<Coord>(std::llround(dx / 4))};
        corners = {a, b, {b.x + side.x, b.y + side.y}, {a.x + side.x, a.y + side.y}};
    }
    if (corners.size() < 3) corners.clear();
    return corners;
}

// The other way round: the line (0), frame (1), circle (2) or arc (3) a polygon stands for. What cornersOfShape()
// made of a shape gives that shape back; of any other polygon the nearest one is taken: its longest side, its box,
// the circle around its middle, the arc from its first corner to its last by way of the middle one.
bool shapeOfCorners(const std::vector<Point>& corners, int kind, Point& a, Point& b, Coord& radius) {
    if (corners.size() < 3) return false;
    Coord left = corners[0].x, right = left, bottom = corners[0].y, top = bottom;
    for (Point p : corners) left = std::min(left, p.x), right = std::max(right, p.x), bottom = std::min(bottom, p.y), top = std::max(top, p.y);
    const auto apart = [](Point p, Point q) { return std::hypot(static_cast<double>(p.x - q.x), static_cast<double>(p.y - q.y)); };
    if (kind == 0) {
        std::size_t longest = 0;
        for (std::size_t i = 1; i < corners.size(); ++i) {
            if (apart(corners[i], corners[(i + 1) % corners.size()]) > apart(corners[longest], corners[(longest + 1) % corners.size()]) + 1000) longest = i;
        }
        a = corners[longest];
        b = corners[(longest + 1) % corners.size()];
        radius = 0;
        return !(a == b);
    }
    if (kind == 1) {
        a = {left, bottom};
        b = {right, top};
        radius = 0;
        return left < right && bottom < top;
    }
    if (kind == 2) {
        const Point middle{(left + right) / 2, (bottom + top) / 2};
        double sum = 0;
        for (Point p : corners) sum += apart(p, middle);
        a = middle;
        b = {};
        radius = static_cast<Coord>(std::llround(sum / static_cast<double>(corners.size())));
        return radius > 0;
    }
    if (kind == 3) {
        const Point first = corners.front(), last = corners.back();
        if (first == last) return false;
        radius = arcBow(first, last, corners[corners.size() / 2]);
        a = first;
        b = last;
        return radius != 0;
    }
    return false;
}

}  // namespace

void LibraryEditor::fillGraphics() {
    m_loading = true;
    if (m_kind == Kind::Symbol) {
        m_graphics->setRowCount(static_cast<int>(m_symbol.graphics.size()));
        for (int row = 0; row < m_graphics->rowCount(); ++row) {
            const SymbolGraphic& graphic = m_symbol.graphics[row];
            // A polygon has its corners, not two ends: they are written where a circle has its radius, as x y; x y; x y.
            const bool polygon = graphic.kind == SymbolGraphic::Kind::Polygon;
            const QString values[7] = {graphicKinds()[static_cast<int>(graphic.kind)],
                                       polygon ? QString() : mmText(graphic.a.x), polygon ? QString() : mmText(graphic.a.y),
                                       polygon ? QString() : mmText(graphic.b.x), polygon ? QString() : mmText(graphic.b.y),
                                       polygon ? cornersText(graphic.points) : mmText(graphic.radius), yesNo()[graphic.filled ? 1 : 0]};
            for (int column = 0; column < 7; ++column) {
                m_graphics->setItem(row, column, new QTableWidgetItem(values[column]));
            }
            m_graphics->setItem(row, 7, new QTableWidgetItem(graphic.unit > 0 ? QString::number(graphic.unit) : QString()));
            m_graphics->setItem(row, 8, new QTableWidgetItem(graphic.width > 0 ? mmText(graphic.width) : QString()));
            m_graphics->setItem(row, 9, new QTableWidgetItem(QString::fromStdString(graphic.text)));
        }
    } else {
        // What is drawn on the layers of the footprint. The corners of a polygon are kept as they are.
        m_graphics->setRowCount(static_cast<int>(m_footprint.graphics.size()));
        for (int row = 0; row < m_graphics->rowCount(); ++row) {
            const FootprintGraphic& graphic = m_footprint.graphics[row];
            const bool arc = graphic.kind == FootprintGraphic::Kind::Arc;
            const bool line = graphic.kind == FootprintGraphic::Kind::Line || arc;  // both have two ends
            const bool polygon = graphic.kind == FootprintGraphic::Kind::Polygon;
            const bool text = graphic.kind == FootprintGraphic::Kind::Text;
            const QString values[10] = {QString::fromStdString(drawLayerName(graphic.layer, graphic.back)),
                                        drawingKinds()[static_cast<int>(graphic.kind)],
                                        polygon ? QString() : mmText(graphic.a.x),
                                        polygon ? QString() : mmText(graphic.a.y),
                                        line ? mmText(graphic.b.x) : QString(),
                                        line ? mmText(graphic.b.y) : QString(),
                                        graphic.kind == FootprintGraphic::Kind::Circle || arc ? mmText(graphic.radius) : QString(),  // of an arc: its bow
                                        mmText(graphic.width),
                                        text ? QString::fromStdString(graphic.text) : polygon ? cornersText(graphic.points) : QString(),
                                        text ? mmText(graphic.size) : QString()};
            for (int column = 0; column < 10; ++column) {
                m_graphics->setItem(row, column, new QTableWidgetItem(values[column]));
            }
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
            pad.shape = shape == 0 ? PadShape::Rect : shape == 1 ? PadShape::Circle : shape == 2 ? PadShape::Oval : shape == 3 ? PadShape::RoundRect : PadShape::Polygon;
            // A polygon keeps the corners it has; one chosen anew starts as the rectangle with its corners cut.
            if (pad.shape == PadShape::Polygon && pad.outline.size() < 3) {
                const Coord w = std::max<Coord>(mmValue(m_rows, row, 5), 1000) / 2, h = std::max<Coord>(mmValue(m_rows, row, 6), 1000) / 2, cut = std::min(w, h) / 2;
                pad.outline = {{-w + cut, -h}, {w - cut, -h}, {w, -h + cut}, {w, h - cut}, {w - cut, h}, {-w + cut, h}, {-w, h - cut}, {-w, -h + cut}};
            }
            // The corners of a rounded rectangle: a quarter of the short side unless the table says otherwise.
            const QString corners = cell(m_rows, row, 9).replace(',', '.').trimmed();
            pad.cornerRatio = corners.isEmpty() ? 0.25 : std::clamp(corners.toDouble() / 100.0, 0.0, 0.5);
            pad.offset = {mmValue(m_rows, row, 3), mmValue(m_rows, row, 4)};
            pad.width = std::max<Coord>(0, mmValue(m_rows, row, 5));
            pad.height = std::max<Coord>(0, mmValue(m_rows, row, 6));
            pad.rotation = cell(m_rows, row, 7).replace(',', '.').toDouble();
            {
                // One size for a round hole, two ("2.85 x 1.35") for a slot.
                const QStringList sizes = cell(m_rows, row, 8).replace(QChar(0x00D7), 'x').replace('X', 'x').split('x', Qt::SkipEmptyParts);
                const auto size = [&](const QString& text) {
                    bool fine = false;
                    const double millimetres = LengthBox::tableValue(text.trimmed(), &fine);
                    return fine && millimetres > 0 ? fromMm(millimetres) : Coord{0};
                };
                pad.drill = sizes.isEmpty() ? 0 : size(sizes[0]);
                pad.drillHeight = sizes.size() > 1 ? size(sizes[1]) : 0;
                if (pad.drillHeight == pad.drill) pad.drillHeight = 0;
            }
            // The openings of this pad alone: an empty cell leaves them to the footprint and the board.
            const auto own = [&](int column) -> std::optional<Coord> {
                bool fine = false;
                const double millimetres = LengthBox::tableValue(cell(m_rows, row, column), &fine);
                return fine && millimetres >= 0 ? std::optional<Coord>(fromMm(millimetres)) : std::nullopt;
            };
            pad.maskExpansion = own(10);
            pad.pasteShrink = own(11);
            pad.noPaste = !cell(m_rows, row, 12).trimmed().isEmpty();
            // The corners of a polygon as the table has them, when they are three or more good pairs.
            if (pad.shape == PadShape::Polygon) {
                std::vector<Point> outline;
                bool good = true;
                for (const QString& pair : cell(m_rows, row, 13).split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                    const QStringList numbers = pair.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                    bool xFine = false, yFine = false;
                    const double x = LengthBox::tableValue(numbers.value(0), &xFine), y = LengthBox::tableValue(numbers.value(1), &yFine);
                    good = good && numbers.size() == 2 && xFine && yFine;
                    if (good) outline.push_back({fromMm(x), fromMm(y)});
                }
                if (good && outline.size() >= 3 && outline != pad.outline) {
                    pad.outline = outline;
                    // Width and height are the box around the corners.
                    Coord left = outline[0].x, right = left, bottom = outline[0].y, top = bottom;
                    for (Point p : outline) left = std::min(left, p.x), right = std::max(right, p.x), bottom = std::min(bottom, p.y), top = std::max(top, p.y);
                    pad.width = 2 * std::max(std::abs(left), std::abs(right));
                    pad.height = 2 * std::max(std::abs(bottom), std::abs(top));
                }
            }
        }
        // The drawings: what the table does not show of one (the corners of a polygon, a filled circle) stays.
        m_footprint.graphics.resize(static_cast<std::size_t>(m_graphics->rowCount()));
        for (int row = 0; row < m_graphics->rowCount(); ++row) {
            FootprintGraphic& graphic = m_footprint.graphics[row];
            parseDrawLayer(cell(m_graphics, row, 0).toStdString(), graphic.layer, graphic.back);
            const auto kind = static_cast<FootprintGraphic::Kind>(choice(m_graphics, row, 1, drawingKinds()));
            if (kind == FootprintGraphic::Kind::Polygon && graphic.kind != FootprintGraphic::Kind::Polygon) {
                // Made a polygon here: corners written in the table, else the outline of what it was.
                std::vector<Point> corners;
                if (const std::optional<std::vector<Point>> written = cornersFrom(cell(m_graphics, row, 8))) corners = *written;
                else corners = cornersOfShape(graphic.kind == FootprintGraphic::Kind::Line ? 0 : graphic.kind == FootprintGraphic::Kind::Circle ? 2 : graphic.kind == FootprintGraphic::Kind::Arc ? 3 : -1,
                                              graphic.a, graphic.b, graphic.radius);
                if (corners.size() < 3) continue;   // a text has no outline to take
                graphic.points = corners;
                m_reshaped = true;
            }
            if (graphic.kind == FootprintGraphic::Kind::Polygon && kind != FootprintGraphic::Kind::Polygon) {
                // A polygon made something else: the line, circle or arc its corners describe.
                m_reshaped = true;   // the table shows what it became, or the polygon again
                const int shape = kind == FootprintGraphic::Kind::Line ? 0 : kind == FootprintGraphic::Kind::Circle ? 2 : kind == FootprintGraphic::Kind::Arc ? 3 : -1;
                if (shapeOfCorners(graphic.points, shape, graphic.a, graphic.b, graphic.radius)) {
                    graphic.kind = kind;
                    graphic.points.clear();
                }
                continue;   // it does not become a text
            }
            graphic.kind = kind;
            graphic.width = std::max<Coord>(0, mmValue(m_graphics, row, 7));
            if (kind != FootprintGraphic::Kind::Polygon) {
                graphic.a = {mmValue(m_graphics, row, 2), mmValue(m_graphics, row, 3)};
            }
            if (kind == FootprintGraphic::Kind::Line) {
                graphic.b = {mmValue(m_graphics, row, 4), mmValue(m_graphics, row, 5)};
            } else if (kind == FootprintGraphic::Kind::Arc) {
                // The two ends and the height of the bow; its sign says to which side it bows.
                graphic.b = {mmValue(m_graphics, row, 4), mmValue(m_graphics, row, 5)};
                graphic.radius = mmValue(m_graphics, row, 6);
            } else if (kind == FootprintGraphic::Kind::Circle) {
                graphic.radius = std::max<Coord>(0, mmValue(m_graphics, row, 6));
            } else if (kind == FootprintGraphic::Kind::Text) {
                graphic.text = cell(m_graphics, row, 8).toStdString();
                graphic.size = std::max<Coord>(fromMm(0.3), mmValue(m_graphics, row, 9));
            } else if (kind == FootprintGraphic::Kind::Polygon) {
                // The corners as written; when they are not three good pairs, they stay as they were.
                if (const std::optional<std::vector<Point>> corners = cornersFrom(cell(m_graphics, row, 8))) graphic.points = *corners;
            }
        }
    } else {
        m_symbol.name = m_name->text().trimmed().toStdString();
        m_symbol.prefix = m_prefix->text().trimmed().toStdString();
        m_symbol.hidePinNames = !m_pinNames->isChecked();
        m_symbol.hidePinNumbers = !m_pinNumbers->isChecked();
        m_symbol.pinNameOffset = fromMm(m_pinNameOffset->value());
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
            pin.type = static_cast<PinType>(std::max(0, choice(m_rows, row, 7, pinTypes())));
            pin.unit = std::max(0, cell(m_rows, row, 8).trimmed().toInt());
            const auto shift = [&](int column) {
                const QStringList parts = cell(m_rows, row, column).split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (parts.size() != 2) return Point{};
                return Point{fromMm(LengthBox::tableValue(parts[0])), fromMm(LengthBox::tableValue(parts[1]))};
            };
            pin.nameShift = shift(9);
            pin.numberShift = shift(10);
        }
        m_symbol.graphics.resize(static_cast<std::size_t>(m_graphics->rowCount()));
        for (int row = 0; row < m_graphics->rowCount(); ++row) {
            SymbolGraphic& graphic = m_symbol.graphics[row];
            graphic.width = cell(m_graphics, row, 8).trimmed().isEmpty() ? 0 : std::clamp<Coord>(mmValue(m_graphics, row, 8), 0, fromMm(10));
            // A polygon stays a polygon; its corners are written where the radius of others is. Nothing else
            // becomes a polygon by its name alone either.
            bool polygon = graphic.kind == SymbolGraphic::Kind::Polygon && graphic.points.size() >= 3;
            const auto chosen = static_cast<SymbolGraphic::Kind>(choice(m_graphics, row, 0, graphicKinds()));
            if (!polygon && chosen == SymbolGraphic::Kind::Polygon && graphic.kind != SymbolGraphic::Kind::Text) {
                // Made a polygon here: from the outline of what it was.
                const int was = graphic.kind == SymbolGraphic::Kind::Line ? 0 : graphic.kind == SymbolGraphic::Kind::Rect ? 1
                              : graphic.kind == SymbolGraphic::Kind::Circle ? 2 : graphic.kind == SymbolGraphic::Kind::Arc ? 3 : -1;
                const std::vector<Point> corners = cornersOfShape(was, graphic.a, graphic.b, graphic.radius);
                if (corners.size() >= 3) {
                    graphic.kind = SymbolGraphic::Kind::Polygon;
                    graphic.points = corners;
                    graphic.a = corners.front();
                    polygon = true;
                    m_reshaped = true;
                }
            }
            if (polygon && chosen != SymbolGraphic::Kind::Polygon) {
                // A polygon made something else: the line, frame, circle or arc its corners describe.
                m_reshaped = true;
                const int shape = chosen == SymbolGraphic::Kind::Line ? 0 : chosen == SymbolGraphic::Kind::Rect ? 1
                                : chosen == SymbolGraphic::Kind::Circle ? 2 : chosen == SymbolGraphic::Kind::Arc ? 3 : -1;
                if (shapeOfCorners(graphic.points, shape, graphic.a, graphic.b, graphic.radius)) {
                    graphic.kind = chosen;
                    graphic.points.clear();
                }
                continue;   // it does not become a text
            }
            if (!polygon) {
                graphic.kind = chosen == SymbolGraphic::Kind::Polygon ? SymbolGraphic::Kind::Line : chosen;
                graphic.points.clear();
                graphic.a = {mmValue(m_graphics, row, 1), mmValue(m_graphics, row, 2)};
                graphic.b = {mmValue(m_graphics, row, 3), mmValue(m_graphics, row, 4)};
                // Of an arc the height of its bow, whose sign says to which side it bows.
                const Coord size = mmValue(m_graphics, row, 5);
                graphic.radius = graphic.kind == SymbolGraphic::Kind::Arc ? size : std::max<Coord>(0, size);
                if (graphic.kind == SymbolGraphic::Kind::Text) graphic.text = cell(m_graphics, row, 9).toStdString();
            } else if (const std::optional<std::vector<Point>> corners = cornersFrom(cell(m_graphics, row, 5))) {
                // The corners as written; when they are not three good pairs, they stay as they were.
                graphic.points = *corners;
                graphic.a = graphic.points.front();
            }
            graphic.filled = choice(m_graphics, row, 6, yesNo()) == 1;
            graphic.unit = std::max(0, cell(m_graphics, row, 7).trimmed().toInt());
        }
        // The symbol has as many units as its pins and its drawing name.
        m_symbol.units = 1;
        for (const SymbolPin& pin : m_symbol.pins) m_symbol.units = std::max(m_symbol.units, pin.unit);
        for (const SymbolGraphic& graphic : m_symbol.graphics) m_symbol.units = std::max(m_symbol.units, graphic.unit);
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

// ---- the tools beside the picture ---------------------------------------------------

void LibraryEditor::buildTools(QToolBar* bar) {
    auto* group = new QActionGroup(bar);
    using Draw = PartCanvas::Draw;
    const auto tool = [&](Draw draw, const char* icon, const QString& text) {
        QAction* action = bar->addAction(Icons::get(QString::fromLatin1(icon)), text);
        action->setCheckable(true);
        action->setObjectName(QStringLiteral("libraryTool:%1").arg(static_cast<int>(draw)));
        group->addAction(action);
        m_tools[static_cast<int>(draw)] = action;
        connect(action, &QAction::triggered, this, [this, draw] { startTool(static_cast<int>(draw)); });
        return action;
    };
    tool(Draw::None, "pointer", tr("Select") + QStringLiteral("  (Esc)"))->setChecked(true);
    tool(Draw::Pin, "sch-hier", tr("Add Pins") + QStringLiteral("  (P)"));
    bar->addSeparator();
    tool(Draw::Line, "sch-line", tr("Line") + QStringLiteral("  (L)"));
    tool(Draw::Rectangle, "sch-rect", tr("Rectangle"));
    tool(Draw::Circle, "sch-circle", tr("Circle"));
    tool(Draw::Arc, "sch-arc", tr("Arc"));
    tool(Draw::Polygon, "sch-polygon", tr("Polygon"));
    tool(Draw::Text, "sch-text", tr("Text") + QStringLiteral("  (T)"));
    bar->addSeparator();
    const auto act = [&](const char* icon, const QString& text, const char* name, auto run) {
        QAction* action = bar->addAction(Icons::get(QString::fromLatin1(icon)), text, this, run);
        action->setObjectName(QStringLiteral("libraryAct:") + QLatin1String(name));
        return action;
    };
    act("rotate-360", tr("Rotate") + QStringLiteral("  (R)"), "rotate", [this] { turnSelected(Turn::Left); });
    act("flip-horizontal", tr("Mirror from Left to Right") + QStringLiteral("  (X)"), "mirrorX", [this] { turnSelected(Turn::MirrorHorizontal); });
    act("mirror-y", tr("Mirror from Top to Bottom") + QStringLiteral("  (Y)"), "mirrorY", [this] { turnSelected(Turn::MirrorVertical); });
    act("copy", tr("Duplicate") + QStringLiteral("  (Ctrl+D)"), "duplicate", [this] { duplicateSelected(); });
    act("trash", tr("Delete") + QStringLiteral("  (Del)"), "delete", [this] { deleteSelected(); });
    bar->addSeparator();
    m_patternTool = act("brd-array", tr("Pads in a pattern..."), "pattern", [this] { m_kind == Kind::Footprint ? askPattern() : askBox(); });
    m_footprintTools.push_back(act("ruler-measure", tr("By IPC-7351..."), "ipc", [this] { askIpc(); }));
    m_footprintTools.push_back(act("square-rounded", tr("Courtyard"), "courtyard", [this] { makeCourtyard(); }));
    act("focus-centered", tr("Fit"), "fit", [this] { fit(); });
}

void LibraryEditor::startTool(int draw) {
    if (const auto found = m_tools.find(draw); found != m_tools.end()) found->second->setChecked(true);
    DrawLayer layer = DrawLayer::Silkscreen;
    bool back = false;
    parseDrawLayer(m_drawLayerBox->currentText().toStdString(), layer, back);
    const Coord width = fromMm(layer == DrawLayer::Courtyard ? 0.05 : layer == DrawLayer::Fabrication ? 0.1 : 0.12);
    if (draw == static_cast<int>(PartCanvas::Draw::Pin)) nextGhost();
    m_canvas->setDraw(static_cast<PartCanvas::Draw>(draw), layer, back, width);
    m_canvas->setFocus();
    showHint();
}

// The next pin or pad: like the one before it, with the first number that is free.
void LibraryEditor::nextGhost() {
    std::set<std::string> taken;
    for (const Pad& pad : m_footprint.pads) taken.insert(pad.name);
    for (const SymbolPin& pin : m_symbol.pins) taken.insert(pin.number);
    int number = 1;
    while (taken.count(std::to_string(number))) ++number;
    Pad pad;
    pad.width = pad.height = fromMm(1.0);
    if (!m_footprint.pads.empty()) pad = m_footprint.pads.back();
    pad.name = std::to_string(number);
    SymbolPin pin;
    pin.length = kSchematicGrid;
    if (!m_symbol.pins.empty()) {
        const SymbolPin& last = m_symbol.pins.back();
        pin.angle = last.angle, pin.length = last.length, pin.type = last.type;
    }
    if (m_canvas->draw() == PartCanvas::Draw::Pin) pin.angle = m_canvas->ghostPin().angle;   // as it was turned
    pin.number = std::to_string(number);
    m_canvas->setGhost(pin, pad);
}

void LibraryEditor::showHint() {
    if (!m_hint) return;
    using Draw = PartCanvas::Draw;
    const bool symbol = m_kind == Kind::Symbol;
    QString text;
    switch (m_canvas->draw()) {
        case Draw::Pin:
            text = symbol ? tr("Pin %1: a click puts it down, R turns it, Esc ends").arg(QString::fromStdString(m_canvas->ghostPin().number))
                          : tr("Pad %1: a click puts it down, R turns it, Esc ends").arg(QString::fromStdString(m_canvas->ghostPad().name));
            break;
        case Draw::Line: text = tr("Line: a click for each end, Esc ends"); break;
        case Draw::Rectangle: text = tr("Rectangle: two opposite corners, Esc ends"); break;
        case Draw::Circle: text = tr("Circle: its middle and a point on it, Esc ends"); break;
        case Draw::Arc: text = tr("Arc: its start, its end and a point it passes, Esc ends"); break;
        case Draw::Polygon: text = tr("Polygon: a click for each corner, Enter closes it, Esc ends"); break;
        case Draw::Text: text = tr("Text: click where it goes, Esc ends"); break;
        case Draw::None: {
            const std::size_t count = m_canvas->items().size() + m_canvas->shapes().size();
            text = count > 1 ? tr("Selected: %1. Drag, R turns, X and Y mirror, Del deletes").arg(count)
                 : count == 1 ? tr("Drag, R turns, X and Y mirror, E or a double-click edits")
                              : tr("Click or draw a frame to select, Shift adds; the right button slides the view");
            break;
        }
    }
    m_hint->setText(text);
    m_hint->setToolTip(text);
}

void LibraryEditor::editSelected() {
    // To the row of what is selected, with the name ready to be typed.
    const bool pin = !m_canvas->items().empty();
    if (!pin && m_canvas->shapes().empty()) return;
    QTableWidget* table = pin ? m_rows : m_graphics;
    const int row = pin ? *m_canvas->items().begin() : *m_canvas->shapes().begin();
    if (row >= table->rowCount()) return;
    const bool text = !pin && (m_kind == Kind::Symbol ? m_symbol.graphics[static_cast<std::size_t>(row)].kind == SymbolGraphic::Kind::Text
                                                      : m_footprint.graphics[static_cast<std::size_t>(row)].kind == FootprintGraphic::Kind::Text);
    const int column = pin ? (m_kind == Kind::Symbol ? 1 : 0) : text ? (m_kind == Kind::Symbol ? 9 : 8) : (m_kind == Kind::Symbol ? 1 : 2);
    m_fieldsScroll->ensureWidgetVisible(table, 0, 0);
    m_loading = true;
    table->setCurrentCell(row, column);
    m_loading = false;
    table->scrollToItem(table->item(row, column));
    table->setFocus();
    table->editItem(table->item(row, column));
}

void LibraryEditor::selectionMenu(const QPoint& global) {
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("libraryMenu"));
    if (m_canvas->items().empty() && m_canvas->shapes().empty()) {
        for (const auto& [draw, action] : m_tools) {
            if (draw != 0) menu.addAction(action);
        }
        menu.addSeparator();
        menu.addAction(m_patternTool);
        menu.addAction(tr("Select All"), m_canvas, &PartCanvas::selectAll);
        menu.addAction(findChild<QAction*>(QStringLiteral("libraryAct:fit")));
    } else {
        menu.addAction(Icons::get(QStringLiteral("brd-properties")), tr("Edit in the Table") + QStringLiteral("  (E)"), this, &LibraryEditor::editSelected);
        menu.addSeparator();
        for (const char* name : {"rotate", "mirrorX", "mirrorY", "duplicate", "delete"}) {
            menu.addAction(findChild<QAction*>(QStringLiteral("libraryAct:") + QLatin1String(name)));
        }
    }
    menu.exec(global);
}

namespace {

// A point turned a quarter to the left round another, or mirrored over a line through it.
Point turnedPoint(Point p, Point middle, LibraryEditor::Turn turn) {
    const Coord x = p.x - middle.x, y = p.y - middle.y;
    if (turn == LibraryEditor::Turn::Left) return {middle.x - y, middle.y + x};
    return turn == LibraryEditor::Turn::MirrorHorizontal ? Point{middle.x - x, p.y} : Point{p.x, middle.y - y};
}

}  // namespace

bool LibraryEditor::turnSelected(Turn turn) {
    const std::set<int> items = m_canvas->items(), shapes = m_canvas->shapes();
    if (items.empty() && shapes.empty()) return false;
    // Round the middle of what is selected, on the grid; one pin or pad alone round its own place.
    std::vector<Point> corners;
    const bool symbol = m_kind == Kind::Symbol;
    for (int i : items) {
        if (symbol) {
            corners.push_back(m_symbol.pins[static_cast<std::size_t>(i)].at);
            if (items.size() + shapes.size() > 1) corners.push_back(pinInner(m_symbol.pins[static_cast<std::size_t>(i)]));
        } else {
            corners.push_back(m_footprint.pads[static_cast<std::size_t>(i)].offset);
        }
    }
    for (int i : shapes) {
        if (symbol) {
            const std::vector<Point> own = ctrleda::core::graphicCorners(m_symbol.graphics[static_cast<std::size_t>(i)]);
            corners.insert(corners.end(), own.begin(), own.end());
        } else {
            const FootprintGraphic& g = m_footprint.graphics[static_cast<std::size_t>(i)];
            if (g.kind == FootprintGraphic::Kind::Polygon) corners.insert(corners.end(), g.points.begin(), g.points.end());
            else corners.push_back(g.a);
            if (g.kind == FootprintGraphic::Kind::Line || g.kind == FootprintGraphic::Kind::Arc) corners.push_back(g.b);
        }
    }
    if (corners.empty()) return false;
    Point low = corners.front(), high = low;
    for (Point p : corners) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    const Coord grid = m_canvas->grid();
    const auto snap = [&](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / static_cast<double>(grid))) * grid; };
    Point middle = items.size() == 1 && shapes.empty() ? corners.front() : Point{snap((low.x + high.x) / 2), snap((low.y + high.y) / 2)};
    // Turned again and again it goes round one place: a middle rounded anew each time would let it wander.
    if (m_turned.items == items && m_turned.shapes == shapes && m_turned.low == low && m_turned.high == high) middle = m_turned.middle;
    const auto go = [&](Point p) { return turnedPoint(p, middle, turn); };
    const auto along = [&](Point p) { return turnedPoint(p, {}, turn); };   // a way, not a place
    const bool mirrored = turn != Turn::Left;
    {
        const Point a = go(low), b = go(high);
        m_turned = {items, shapes, {std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)}, middle};
    }
    for (int i : items) {
        if (symbol) {
            SymbolPin& pin = m_symbol.pins[static_cast<std::size_t>(i)];
            pin.at = go(pin.at);
            const int angle = ((pin.angle % 360) + 360) % 360;
            pin.angle = turn == Turn::Left ? (angle + 90) % 360 : turn == Turn::MirrorHorizontal ? (540 - angle) % 360 : (360 - angle) % 360;
            pin.nameShift = along(pin.nameShift);
            pin.numberShift = along(pin.numberShift);
        } else {
            Pad& pad = m_footprint.pads[static_cast<std::size_t>(i)];
            pad.offset = go(pad.offset);
            pad.rotation = mirrored ? -pad.rotation : pad.rotation + 90;
            pad.rotation = std::fmod(std::fmod(pad.rotation, 360) + 360, 360);
            if (mirrored) {
                for (Point& p : pad.outline) p = along(p);
                std::reverse(pad.outline.begin(), pad.outline.end());
            }
        }
    }
    for (int i : shapes) {
        if (symbol) {
            SymbolGraphic& g = m_symbol.graphics[static_cast<std::size_t>(i)];
            g.a = go(g.a);
            if (g.kind != SymbolGraphic::Kind::Circle && g.kind != SymbolGraphic::Kind::Text) g.b = go(g.b);
            for (Point& p : g.points) p = go(p);
            if (mirrored && g.kind == SymbolGraphic::Kind::Arc) g.radius = -g.radius;
        } else {
            FootprintGraphic& g = m_footprint.graphics[static_cast<std::size_t>(i)];
            g.a = go(g.a);
            if (g.kind == FootprintGraphic::Kind::Line || g.kind == FootprintGraphic::Kind::Arc) g.b = go(g.b);
            for (Point& p : g.points) p = go(p);
            if (mirrored && g.kind == FootprintGraphic::Kind::Arc) g.radius = -g.radius;
            if (!mirrored && g.kind == FootprintGraphic::Kind::Text) g.rotation = std::fmod(g.rotation + 90, 360);
        }
    }
    fillRows();
    fillGraphics();
    m_canvas->setSelection(items, shapes);
    m_lastStep = 0;   // a step of its own, however quickly one follows another
    markChanged();
    return true;
}

bool LibraryEditor::moveSelectedBy(Point by) {
    const std::set<int> items = m_canvas->items(), shapes = m_canvas->shapes();
    if (items.empty() && shapes.empty()) return false;
    const auto go = [&](Point& p) { p = {p.x + by.x, p.y + by.y}; };
    for (int i : items) go(m_kind == Kind::Symbol ? m_symbol.pins[static_cast<std::size_t>(i)].at : m_footprint.pads[static_cast<std::size_t>(i)].offset);
    for (int i : shapes) {
        if (m_kind == Kind::Symbol) {
            ctrleda::core::moveGraphic(m_symbol.graphics[static_cast<std::size_t>(i)], by);
        } else {
            FootprintGraphic& g = m_footprint.graphics[static_cast<std::size_t>(i)];
            go(g.a), go(g.b);
            for (Point& p : g.points) go(p);
        }
    }
    fillRows();
    fillGraphics();
    m_canvas->setSelection(items, shapes);
    markChanged();
    return true;
}

bool LibraryEditor::duplicateSelected() {
    const std::set<int> items = m_canvas->items(), shapes = m_canvas->shapes();
    if (items.empty() && shapes.empty()) return false;
    std::set<std::string> taken;
    for (const Pad& pad : m_footprint.pads) taken.insert(pad.name);
    for (const SymbolPin& pin : m_symbol.pins) taken.insert(pin.number);
    int number = 1;
    const auto next = [&] {
        while (!taken.insert(std::to_string(number)).second) ++number;
        return std::to_string(number);
    };
    std::set<int> newItems, newShapes;
    for (int i : items) {
        if (m_kind == Kind::Symbol) {
            SymbolPin pin = m_symbol.pins[static_cast<std::size_t>(i)];
            pin.number = next();
            m_symbol.pins.push_back(pin);
            newItems.insert(static_cast<int>(m_symbol.pins.size()) - 1);
        } else {
            Pad pad = m_footprint.pads[static_cast<std::size_t>(i)];
            if (!pad.name.empty()) pad.name = next();   // a hole without a name stays without one
            m_footprint.pads.push_back(pad);
            newItems.insert(static_cast<int>(m_footprint.pads.size()) - 1);
        }
    }
    for (int i : shapes) {
        if (m_kind == Kind::Symbol) {
            m_symbol.graphics.push_back(SymbolGraphic(m_symbol.graphics[static_cast<std::size_t>(i)]));
            newShapes.insert(static_cast<int>(m_symbol.graphics.size()) - 1);
        } else {
            m_footprint.graphics.push_back(FootprintGraphic(m_footprint.graphics[static_cast<std::size_t>(i)]));
            newShapes.insert(static_cast<int>(m_footprint.graphics.size()) - 1);
        }
    }
    m_canvas->setSelection(newItems, newShapes);
    m_lastStep = 0;
    // Beside what it was made of, to be dragged from there.
    const Coord step = m_kind == Kind::Symbol ? kSchematicGrid : fromMm(1.0);
    return moveSelectedBy({step, -step});
}

void LibraryEditor::deleteSelected() {
    const std::set<int> items = m_canvas->items(), shapes = m_canvas->shapes();
    if (items.empty() && shapes.empty()) return;
    const auto drop = [](auto& list, const std::set<int>& rows) {
        for (auto row = rows.rbegin(); row != rows.rend(); ++row) {
            if (*row >= 0 && *row < static_cast<int>(list.size())) list.erase(list.begin() + *row);
        }
    };
    if (m_kind == Kind::Symbol) {
        drop(m_symbol.pins, items);
        drop(m_symbol.graphics, shapes);
    } else {
        drop(m_footprint.pads, items);
        drop(m_footprint.graphics, shapes);
    }
    m_canvas->setSelection({}, {});
    fillRows();
    fillGraphics();
    m_loading = true;
    m_rows->setCurrentCell(-1, -1);
    m_graphics->setCurrentCell(-1, -1);
    m_loading = false;
    m_lastStep = 0;
    markChanged();
}

bool LibraryEditor::letGo() {
    const bool empty = m_kind == Kind::Footprint ? m_footprint.pads.empty() && m_footprint.graphics.empty() : m_symbol.pins.empty() && m_symbol.graphics.empty();
    if (!m_changed || empty) return true;
    const QString name = QString::fromStdString(m_kind == Kind::Footprint ? m_footprint.name : m_symbol.name);
    const auto answer = QMessageBox::question(this, tr("Unsaved Changes"), tr("%1 has changes that are not in your library yet. Save them?").arg(name),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Discard) {
        m_changed = false;
        return true;
    }
    if (answer != QMessageBox::Save) return false;
    QString error;
    if (save(&error)) return true;
    QMessageBox::warning(this, tr("Save to My Library"), error);
    return false;
}

void LibraryEditor::addGraphic(SymbolGraphic::Kind kind) {
    SymbolGraphic graphic;
    graphic.kind = kind;
    if (kind == SymbolGraphic::Kind::Circle) {
        graphic.radius = kSchematicGrid;
    } else if (kind == SymbolGraphic::Kind::Polygon) {
        // A triangle to be given its shape in the picture.
        graphic.points = {{-kSchematicGrid, -kSchematicGrid}, {kSchematicGrid, -kSchematicGrid}, {0, kSchematicGrid}};
        graphic.a = graphic.points.front();
    } else if (kind == SymbolGraphic::Kind::Arc) {
        graphic.a = {-kSchematicGrid, 0};
        graphic.b = {kSchematicGrid, 0};
        graphic.radius = kSchematicGrid;  // half a circle over the line
    } else {
        graphic.a = {-kSchematicGrid, -kSchematicGrid};
        graphic.b = {kSchematicGrid, kSchematicGrid};
    }
    m_symbol.graphics.push_back(graphic);
    fillGraphics();
    markChanged();
    m_canvas->fit();
}

void LibraryEditor::addDrawing(Drawing drawing) {
    // On the layer of the row that is marked; the silkscreen of the front when none is.
    FootprintGraphic graphic;
    const int row = m_graphics->currentRow();
    if (row >= 0 && row < static_cast<int>(m_footprint.graphics.size())) {
        graphic.layer = m_footprint.graphics[row].layer;
        graphic.back = m_footprint.graphics[row].back;
    }
    graphic.width = fromMm(graphic.layer == DrawLayer::Courtyard ? 0.05 : graphic.layer == DrawLayer::Fabrication ? 0.1 : 0.12);
    // As large as the pads, so it is seen at once.
    double reach = 1e6;
    for (const Pad& pad : m_footprint.pads) {
        const Shape shape = padShape(m_footprint, pad);
        reach = std::max({reach, std::abs(shape.min().x), std::abs(shape.max().x), std::abs(shape.min().y), std::abs(shape.max().y)});
    }
    const Coord r = static_cast<Coord>(std::llround(reach / 50'000)) * 50'000 + fromMm(0.3);
    switch (drawing) {
        case Drawing::Line:
            graphic.a = {-r, r};
            graphic.b = {r, r};
            m_footprint.graphics.push_back(graphic);
            break;
        case Drawing::Rectangle: {
            const Point corners[5] = {{-r, -r}, {r, -r}, {r, r}, {-r, r}, {-r, -r}};
            for (int i = 0; i < 4; ++i) {
                graphic.a = corners[i];
                graphic.b = corners[i + 1];
                m_footprint.graphics.push_back(graphic);
            }
            break;
        }
        case Drawing::Circle:
            graphic.kind = FootprintGraphic::Kind::Circle;
            graphic.radius = r;
            m_footprint.graphics.push_back(graphic);
            break;
        case Drawing::Text:
            graphic.kind = FootprintGraphic::Kind::Text;
            graphic.text = "${REFERENCE}";
            graphic.size = fromMm(1.0);
            graphic.width = fromMm(0.15);
            graphic.a = {0, r + fromMm(1.0)};
            m_footprint.graphics.push_back(graphic);
            break;
    }
    fillGraphics();
    m_graphics->setCurrentCell(m_graphics->rowCount() - 1, 0);
    markChanged();
    m_canvas->fit();
}

void LibraryEditor::makeCourtyard() {
    // Around the pads and the body drawn on the fabrication layer, rounded up to 0.05 mm.
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    const auto include = [&](double x, double y) {
        minX = std::min(minX, x), maxX = std::max(maxX, x);
        minY = std::min(minY, y), maxY = std::max(maxY, y);
    };
    for (const Pad& pad : m_footprint.pads) {
        const Shape shape = padShape(m_footprint, pad);
        include(shape.min().x, shape.min().y);
        include(shape.max().x, shape.max().y);
    }
    for (const FootprintGraphic& graphic : m_footprint.graphics) {
        if (graphic.layer != DrawLayer::Fabrication || graphic.back || graphic.kind == FootprintGraphic::Kind::Text) {
            continue;
        }
        const double r = static_cast<double>(graphic.kind == FootprintGraphic::Kind::Circle ? graphic.radius : 0);
        if (graphic.kind == FootprintGraphic::Kind::Polygon) {
            for (Point p : graphic.points) include(static_cast<double>(p.x), static_cast<double>(p.y));
        } else {
            include(static_cast<double>(graphic.a.x) - r, static_cast<double>(graphic.a.y) - r);
            include(static_cast<double>(graphic.a.x) + r, static_cast<double>(graphic.a.y) + r);
            if (graphic.kind == FootprintGraphic::Kind::Line) include(static_cast<double>(graphic.b.x), static_cast<double>(graphic.b.y));
            if (graphic.kind == FootprintGraphic::Kind::Arc) {
                for (Point p : ctrleda::core::graphicPath(graphic)) include(static_cast<double>(p.x), static_cast<double>(p.y));
            }
        }
    }
    if (minX > maxX) {
        return;
    }
    const double room = 250'000, step = 50'000;
    const Coord left = static_cast<Coord>(std::floor((minX - room) / step) * step), right = static_cast<Coord>(std::ceil((maxX + room) / step) * step);
    const Coord bottom = static_cast<Coord>(std::floor((minY - room) / step) * step), top = static_cast<Coord>(std::ceil((maxY + room) / step) * step);
    // The courtyard there was is replaced.
    m_footprint.graphics.erase(std::remove_if(m_footprint.graphics.begin(), m_footprint.graphics.end(),
                                              [](const FootprintGraphic& graphic) { return graphic.layer == DrawLayer::Courtyard && !graphic.back; }),
                               m_footprint.graphics.end());
    const Point corners[5] = {{left, bottom}, {right, bottom}, {right, top}, {left, top}, {left, bottom}};
    for (int i = 0; i < 4; ++i) {
        FootprintGraphic line;
        line.layer = DrawLayer::Courtyard;
        line.a = corners[i];
        line.b = corners[i + 1];
        line.width = fromMm(0.05);
        m_footprint.graphics.push_back(line);
    }
    fillGraphics();
    markChanged();
    m_canvas->fit();
}

// The numbers of the placement into their fields.
void LibraryEditor::showPlacement() {
    const bool was = m_loading;
    m_loading = true;
    const ctrleda::core::ModelPlacement& p = m_footprint.modelPlacement;
    for (int axis = 0; axis < 3; ++axis) {
        m_placement[axis]->setValue(p.offset[axis]);
        m_placement[3 + axis]->setValue(p.rotate[axis]);
        m_placement[6 + axis]->setValue(p.scale[axis]);
    }
    m_placementBox->setEnabled(m_modelSource != nullptr);
    m_loading = was;
}

// The fields into the footprint: the model is placed anew from what it was before any placement.
void LibraryEditor::applyPlacement() {
    if (!m_modelSource) return;
    ctrleda::core::ModelPlacement& p = m_footprint.modelPlacement;
    for (int axis = 0; axis < 3; ++axis) {
        p.offset[axis] = m_placement[axis]->value();
        p.rotate[axis] = m_placement[3 + axis]->value();
        p.scale[axis] = m_placement[6 + axis]->value();
    }
    m_footprint.model = ctrleda::core::placedMesh(*m_modelSource, p);
    m_footprint.modelName.clear();   // it is this footprint's own model now, not the one shared under a name
    m_model->setText(tr("%1, %2 mm tall").arg(QString::fromStdString(m_footprint.model->source)).arg(m_footprint.model->max[2], 0, 'f', 2));
    markChanged();
}

void LibraryEditor::setModel(std::shared_ptr<const Mesh3> model) {
    m_modelSource = model;
    m_footprint.modelPlacement = {};
    showPlacement();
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
    kind->addItems({tr("One row"), tr("Two rows (SOIC, DIP)"), tr("Four sides (QFP, QFN)"), tr("Grid (BGA): round pads A1, A2... of the pad width")});
    auto* pins = new QSpinBox(&dialog);
    pins->setRange(1, 1000);
    pins->setValue(8);
    const auto length = [&](double value) {
        auto* box = new LengthBox(&dialog);
        box->setRange(0.05, 500);
        box->setSingleStep(0.05);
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
    // Packages with unlike sides: places without a pad, fewer and wider pads in the right row.
    auto* skip = new QLineEdit(&dialog);
    skip->setObjectName(QStringLiteral("skip"));
    skip->setPlaceholderText(tr("for example 5 for SOT-23-5 (two rows, 6 pads)"));
    auto* secondRow = new QSpinBox(&dialog);
    secondRow->setObjectName(QStringLiteral("secondRow"));
    secondRow->setRange(-1, 1000);
    secondRow->setValue(-1);
    secondRow->setSpecialValueText(tr("half"));
    auto* secondWidth = length(0.05);
    secondWidth->setObjectName(QStringLiteral("secondWidth"));
    secondWidth->setMinimum(0);
    secondWidth->setValue(0);
    secondWidth->setSpecialValueText(tr("as the others"));
    auto* columns = new QSpinBox(&dialog);
    columns->setObjectName(QStringLiteral("columns"));
    columns->setRange(0, 100);
    columns->setSpecialValueText(tr("square"));
    form->addRow(tr("Grid: pads in a row"), columns);
    form->addRow(tr("Places without a pad"), skip);
    form->addRow(tr("Two rows: pads in the right row"), secondRow);
    form->addRow(tr("Two rows: pad width in the right row"), secondWidth);
    // The rest of a package from its dimensions: the body, the silkscreen, the courtyard, the texts.
    dialog.setObjectName(QStringLiteral("padPattern"));
    kind->setObjectName(QStringLiteral("kind"));
    pins->setObjectName(QStringLiteral("pins"));
    auto* dress = new QCheckBox(tr("Draw the body, silkscreen, courtyard and texts around the pads"), &dialog);
    dress->setObjectName(QStringLiteral("dress"));
    dress->setChecked(m_footprint.pads.empty() && m_footprint.graphics.empty());
    auto* bodyWidth = length(3.9);
    bodyWidth->setObjectName(QStringLiteral("bodyWidth"));
    auto* bodyHeight = length(4.9);
    bodyHeight->setObjectName(QStringLiteral("bodyHeight"));
    auto* underWidth = length(0.05);
    auto* underHeight = length(0.05);
    for (QDoubleSpinBox* box : {underWidth, underHeight}) {
        box->setMinimum(0);
        box->setValue(0);
        box->setSpecialValueText(tr("none"));
    }
    underWidth->setObjectName(QStringLiteral("underWidth"));
    underHeight->setObjectName(QStringLiteral("underHeight"));
    form->addRow(dress);
    form->addRow(tr("Body width (X)"), bodyWidth);
    form->addRow(tr("Body height (Y)"), bodyHeight);
    form->addRow(tr("Pad under the body, width"), underWidth);
    form->addRow(tr("Pad under the body, height"), underHeight);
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
    pattern.columns = columns->value();
    for (const QString& place : skip->text().split(QRegularExpression(QStringLiteral("[^0-9]+")), Qt::SkipEmptyParts)) pattern.skip.push_back(place.toInt());
    if (pattern.kind == PadPattern::Kind::TwoRows && secondRow->value() >= 0) {
        pattern.secondRow = std::min(secondRow->value(), pattern.pins);
        pattern.secondPadWidth = fromMm(secondWidth->value());
    }
    addPads(pattern);
    if (dress->isChecked()) {
        if (underWidth->value() > 0 && underHeight->value() > 0) {
            Pad under;
            under.name = std::to_string(m_footprint.pads.size() + 1);
            under.width = fromMm(underWidth->value());
            under.height = fromMm(underHeight->value());
            m_footprint.pads.push_back(under);
        }
        dressFootprint(m_footprint, fromMm(bodyWidth->value()), fromMm(bodyHeight->value()));
        fillRows();
        fillGraphics();
        markChanged();
        m_canvas->fit();
    }
}

// A whole footprint by IPC-7351B: the dimensions of the drawing of the package with their least and
// most values go in, the pads, the body, the silkscreen, the courtyard and the IPC name come out.
// What is worked out shows below the fields while they are filled in.
void LibraryEditor::askIpc() {
    namespace ipc = ctrleda::core::ipc;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("ipcPattern"));
    dialog.setWindowTitle(tr("Footprint by IPC-7351"));
    auto* form = new QFormLayout(&dialog);
    auto* family = new QComboBox(&dialog);
    family->setObjectName(QStringLiteral("family"));
    family->addItems({tr("Chip resistor"), tr("Chip capacitor"), tr("Chip inductor"), tr("Chip diode"), tr("Tantalum capacitor (molded)"),
                      tr("MELF resistor (cylindrical end caps)"), tr("MELF diode (cylindrical end caps)"),
                      tr("SOIC (gull-wing, 1.27 mm)"), tr("SOP, SSOP, TSSOP, MSOP (gull-wing)"), tr("QFP (gull-wing, four sides)"),
                      tr("SOJ (J-lead)"), tr("PLCC (J-lead, four sides)"), tr("SON, DFN (no leads)"), tr("QFN (no leads, four sides)"),
                      tr("SOT-23, SOT-223 (gull-wing, unlike sides)"), tr("BGA (ball grid)"),
                      tr("SOD-123, SOD-323, SOD-523 (two gull-wing leads)"), tr("DPAK, D2PAK (TO-252, TO-263: leads and a heat tab)")});
    static const ipc::Family families[] = {ipc::Family::Resistor, ipc::Family::Capacitor, ipc::Family::Inductor, ipc::Family::Diode,
                                           ipc::Family::TantalumCapacitor, ipc::Family::MelfResistor, ipc::Family::MelfDiode,
                                           ipc::Family::Soic, ipc::Family::Sop, ipc::Family::Qfp,
                                           ipc::Family::Soj, ipc::Family::Plcc, ipc::Family::Son, ipc::Family::Qfn,
                                           ipc::Family::Sot, ipc::Family::Bga, ipc::Family::Sod, ipc::Family::Dpak};
    // The standard outlines: one picked fills the fields with the values of its drawing.
    auto* standard = new QComboBox(&dialog);
    standard->setObjectName(QStringLiteral("standard"));
    standard->addItem(tr("(own dimensions)"));
    for (const ipc::StandardPackage& known : ipc::standardPackages()) standard->addItem(QString::fromStdString(known.name));
    family->setCurrentIndex(7);   // SOIC
    auto* density = new QComboBox(&dialog);
    density->setObjectName(QStringLiteral("density"));
    density->addItems({tr("A: most material (hand or wave soldering)"), tr("B: nominal"), tr("C: least material (dense boards)")});
    density->setCurrentIndex(1);
    auto* pins = new QSpinBox(&dialog);
    pins->setObjectName(QStringLiteral("pins"));
    pins->setRange(2, 2000);
    pins->setValue(8);
    auto* across = new QSpinBox(&dialog);
    across->setObjectName(QStringLiteral("pinsAcross"));
    across->setRange(0, 1000);
    across->setSpecialValueText(tr("a quarter"));
    const auto length = [&](const char* name, double value) {
        auto* box = new LengthBox(&dialog);
        box->setObjectName(QString::fromLatin1(name));
        box->setRange(0, 200);
        box->setDecimals(3);
        box->setSingleStep(0.05);
        box->setValue(value);
        return box;
    };
    // A dimension of the drawing: least and most; a field left at 0 is not given.
    const auto pair = [&](const char* name, double least, double most) {
        auto* row = new QWidget(&dialog);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        LengthBox* low = length((std::string(name) + "Min").c_str(), least);
        LengthBox* high = length((std::string(name) + "Max").c_str(), most);
        layout->addWidget(new QLabel(tr("least"), row));
        layout->addWidget(low);
        layout->addWidget(new QLabel(tr("most"), row));
        layout->addWidget(high);
        return std::make_tuple(row, low, high);
    };
    auto* pitch = length("pitch", 1.27);
    auto [spanRow, spanMin, spanMax] = pair("span", 5.8, 6.2);
    auto [spanYRow, spanYMin, spanYMax] = pair("spanY", 0, 0);
    auto [lengthRow, lengthMin, lengthMax] = pair("leadLength", 0.4, 1.27);
    auto [widthRow, widthMin, widthMax] = pair("leadWidth", 0.31, 0.51);
    auto [pullRow, pullMin, pullMax] = pair("pullBack", 0, 0);
    auto [tabRow, tabMin, tabMax] = pair("tabWidth", 0, 0);
    auto [tabLengthRow, tabLengthMin, tabLengthMax] = pair("tabLength", 0, 0);
    for (LengthBox* box : {spanYMin, spanYMax, pullMin, pullMax, tabMin, tabMax, tabLengthMin, tabLengthMax}) box->setSpecialValueText(tr("none"));
    // SOT and BGA: places without a pad, the places of the right row, balls.
    auto* skip = new QLineEdit(&dialog);
    skip->setObjectName(QStringLiteral("skip"));
    skip->setPlaceholderText(tr("SOT-23: 2 (4 places, 1 on the right); SOT-23-5: 5 (6 places)"));
    auto* secondRow = new QSpinBox(&dialog);
    secondRow->setObjectName(QStringLiteral("secondRow"));
    secondRow->setRange(-1, 1000);
    secondRow->setValue(-1);
    secondRow->setSpecialValueText(tr("half"));
    auto* columns = new QSpinBox(&dialog);
    columns->setObjectName(QStringLiteral("columns"));
    columns->setRange(0, 100);
    columns->setSpecialValueText(tr("square"));
    auto* ball = length("ball", 0);
    ball->setSpecialValueText(tr("none"));
    auto* collapsing = new QCheckBox(tr("Collapsing balls (the usual ones); off: lands larger than the ball, for vias in the lands"), &dialog);
    collapsing->setObjectName(QStringLiteral("collapsing"));
    collapsing->setChecked(true);
    auto* bodyX = length("bodyX", 3.9);
    auto* bodyY = length("bodyY", 4.9);
    auto* height = length("height", 1.75);
    auto* thermalX = length("thermalX", 0);
    auto* thermalY = length("thermalY", 0);
    for (QDoubleSpinBox* box : {bodyX, bodyY, height, thermalX, thermalY}) box->setSpecialValueText(tr("none"));
    auto* rounded = new QCheckBox(tr("Rounded corners (IPC-7351C: a quarter of the shorter side, 0.25 mm at most)"), &dialog);
    rounded->setObjectName(QStringLiteral("rounded"));
    auto* useName = new QCheckBox(tr("Name the footprint as IPC-7351 does"), &dialog);
    useName->setObjectName(QStringLiteral("useName"));
    useName->setChecked(m_footprint.pads.empty());
    auto* result = new QLabel(&dialog);
    result->setObjectName(QStringLiteral("result"));
    result->setWordWrap(true);
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(tr("Standard outline"), standard);
    form->addRow(tr("Package"), family);
    form->addRow(tr("Density level"), density);
    form->addRow(tr("Pads"), pins);
    form->addRow(tr("Four sides: pads on the bottom and the top"), across);
    form->addRow(tr("Pitch (e)"), pitch);
    form->addRow(tr("Lead span along X (E; chips, SON, QFN: body length D)"), spanRow);
    form->addRow(tr("Four sides: lead span along Y"), spanYRow);
    form->addRow(tr("Lead length (L)"), lengthRow);
    form->addRow(tr("Lead width (b; chips: body width)"), widthRow);
    form->addRow(tr("SON, QFN: pull back from the body edge"), pullRow);
    form->addRow(tr("Places without a pad"), skip);
    form->addRow(tr("SOT: places in the right row"), secondRow);
    form->addRow(tr("SOT, DPAK: width of the tab"), tabRow);
    form->addRow(tr("DPAK: length of the tab on the pad"), tabLengthRow);
    form->addRow(tr("BGA: balls in a row"), columns);
    form->addRow(tr("BGA: ball diameter (nominal)"), ball);
    form->addRow(collapsing);
    form->addRow(tr("Body along X"), bodyX);
    form->addRow(tr("Body along Y"), bodyY);
    form->addRow(tr("Height (most)"), height);
    form->addRow(tr("Pad under the body, X"), thermalX);
    form->addRow(tr("Pad under the body, Y"), thermalY);
    form->addRow(rounded);
    form->addRow(useName);
    form->addRow(result);
    form->addRow(new QLabel(tr("Take the least and the most value of each dimension from the drawing in the datasheet.\n"
                               "The pads and drawings the footprint has now are replaced."), &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    const auto dim = [](QDoubleSpinBox* low, QDoubleSpinBox* high) {
        ipc::Dim d;
        if (high->value() <= 0) return d;
        d.min = low->value() > 0 ? low->value() : high->value();
        d.max = high->value();
        return d;
    };
    ipc::Package package;
    PackageSpec spec;
    std::vector<ipc::Land> lands;
    QString error;
    const auto work = [&] {
        package = {};
        package.family = families[family->currentIndex()];
        package.density = static_cast<ipc::Density>(density->currentIndex());
        const bool chip = ipc::leadOf(package.family) == ipc::Lead::Chip || package.family == ipc::Family::TantalumCapacitor || ipc::leadOf(package.family) == ipc::Lead::Melf;
        package.pins = chip ? 2 : pins->value();
        package.rounded = rounded->isChecked();
        package.pinsAcross = across->value();
        package.pitch = pitch->value();
        package.span = dim(spanMin, spanMax);
        package.spanY = dim(spanYMin, spanYMax);
        package.length = dim(lengthMin, lengthMax);
        package.width = dim(widthMin, widthMax);
        package.pullBack = dim(pullMin, pullMax);
        package.bodyX = bodyX->value();
        package.bodyY = bodyY->value();
        package.height = height->value();
        package.thermalX = thermalX->value();
        package.thermalY = thermalY->value();
        for (const QString& place : skip->text().split(QRegularExpression(QStringLiteral("[^0-9]+")), Qt::SkipEmptyParts)) package.skip.push_back(place.toInt());
        const bool sot = package.family == ipc::Family::Sot, bga = package.family == ipc::Family::Bga, dpak = package.family == ipc::Family::Dpak;
        if (sot) {
            package.secondRow = secondRow->value();
            package.secondWidth = dim(tabMin, tabMax);
        }
        if (dpak) {
            package.secondWidth = dim(tabMin, tabMax);
            package.tabLength = dim(tabLengthMin, tabLengthMax);
        }
        if (package.family == ipc::Family::Sod) package.pins = 2;
        if (bga) {
            package.columns = columns->value();
            package.ball = ball->value();
            package.collapsing = collapsing->isChecked();
        }
        skip->setEnabled(sot || bga || dpak);
        secondRow->setEnabled(sot);
        tabRow->setEnabled(sot || dpak);
        tabLengthRow->setEnabled(dpak);
        columns->setEnabled(bga);
        ball->setEnabled(bga);
        collapsing->setEnabled(bga);
        for (QWidget* w : {spanRow, lengthRow, widthRow}) w->setEnabled(!bga);
        pins->setEnabled(!chip && package.family != ipc::Family::Sod);
        pitch->setEnabled(!chip && package.family != ipc::Family::Sod);
        const bool four = package.family == ipc::Family::Qfp || package.family == ipc::Family::Qfn || package.family == ipc::Family::Plcc;
        across->setEnabled(four);
        spanYRow->setEnabled(four);
        pullRow->setEnabled(package.family == ipc::Family::Son || package.family == ipc::Family::Qfn);
        try {
            spec = ipc::ipcPackage(package, &lands);
            error.clear();
            QStringList lines;
            if (bga) {
                lines << tr("%1: lands %2 mm across").arg(QString::fromStdString(spec.name)).arg(lands[0].x);
            } else {
                lines << tr("%1: Z %2, G %3, X %4 mm - pads %5 x %6 mm, %7 mm apart")
                             .arg(QString::fromStdString(spec.name)).arg(lands[0].z).arg(lands[0].g).arg(lands[0].x)
                             .arg(lands[0].padLength()).arg(lands[0].x).arg(lands[0].span());
            }
            if (lands.size() > 1 && (sot || dpak)) {
                lines << tr("tab: X %1 mm").arg(lands[1].x);
            } else if (lands.size() > 1 && (lands[1].z != lands[0].z || lands[1].g != lands[0].g || lands[1].x != lands[0].x)) {
                lines << tr("along Y: Z %1, G %2, X %3 mm").arg(lands[1].z).arg(lands[1].g).arg(lands[1].x);
            }
            for (const ipc::Land& l : lands) {
                for (const std::string& note : l.notes) lines << tr("Check: %1").arg(QString::fromStdString(note));
            }
            result->setStyleSheet(QString());
            result->setText(lines.join('\n'));
        } catch (const std::invalid_argument& e) {
            error = findings::inLanguage(e.what());
            result->setStyleSheet(QStringLiteral("color: #c0392b"));
            result->setText(tr("Cannot be worked out: %1").arg(error));
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(error.isEmpty());
    };
    for (QComboBox* box : {family, density}) connect(box, &QComboBox::currentIndexChanged, &dialog, work);
    for (QSpinBox* box : {pins, across, secondRow, columns}) connect(box, &QSpinBox::valueChanged, &dialog, work);
    connect(skip, &QLineEdit::textChanged, &dialog, work);
    connect(collapsing, &QCheckBox::toggled, &dialog, work);
    connect(rounded, &QCheckBox::toggled, &dialog, work);
    for (LengthBox* box : {pitch, spanMin, spanMax, spanYMin, spanYMax, lengthMin, lengthMax, widthMin, widthMax, pullMin, pullMax,
                           bodyX, bodyY, height, thermalX, thermalY, tabMin, tabMax, tabLengthMin, tabLengthMax, ball}) {
        connect(box, &QDoubleSpinBox::valueChanged, &dialog, work);
    }
    connect(standard, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        if (index < 1 || index > static_cast<int>(ipc::standardPackages().size())) return;
        const ipc::Package& known = ipc::standardPackages()[static_cast<std::size_t>(index - 1)].package;
        const auto put = [](QDoubleSpinBox* low, QDoubleSpinBox* high, const ipc::Dim& d) {
            low->setValue(d.min);
            high->setValue(d.max);
        };
        const auto at = std::find(std::begin(families), std::end(families), known.family);
        if (at != std::end(families)) family->setCurrentIndex(static_cast<int>(at - std::begin(families)));
        pins->setValue(known.pins);
        pitch->setValue(known.pitch);
        put(spanMin, spanMax, known.span);
        put(lengthMin, lengthMax, known.length);
        put(widthMin, widthMax, known.width);
        put(tabMin, tabMax, known.secondWidth);
        put(tabLengthMin, tabLengthMax, known.tabLength);
        put(pullMin, pullMax, known.pullBack);
        bodyX->setValue(known.bodyX);
        bodyY->setValue(known.bodyY);
        height->setValue(known.height);
        thermalX->setValue(known.thermalX);
        thermalY->setValue(known.thermalY);
        secondRow->setValue(known.secondRow);
        QStringList places;
        for (int place : known.skip) places << QString::number(place);
        skip->setText(places.join(QStringLiteral(", ")));
        work();
    });
    work();
    if (dialog.exec() != QDialog::Accepted) return;
    work();
    if (!error.isEmpty()) return;
    const Footprint made = makePackage(spec);
    m_footprint.pads = made.pads;
    m_footprint.graphics = made.graphics;
    if (useName->isChecked()) m_name->setText(QString::fromStdString(spec.name));
    fillRows();
    fillGraphics();
    markChanged();
    m_canvas->fit();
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
        return fail(findings::inLanguage(problem.what()));
    }
    m_changed = false;
    m_state->setText(tr("Saved to %1").arg(QDir::toNativeSeparators(path)));
    m_listedFootprints = m_listedSymbols = 0;
    refreshList();
    emit saved(QString::fromStdString(name));
    m_session.notify();
    return true;
}

bool LibraryEditor::moveToCategory(const QString& name, const QString& category, QString* error) {
    const std::string key = name.toStdString(), where = category.trimmed().toStdString();
    const auto fail = [&](const QString& message) {
        if (error) *error = message;
        return false;
    };
    if (where.empty()) return fail(tr("A category needs a name."));
    if (m_kind == Kind::Footprint) {
        const auto found = m_session.library.find(key);
        if (found == m_session.library.end()) return fail(tr("Not found: %1").arg(name));
        if (ctrleda::core::footprintCategory(found->second) == where) return true;
        found->second.fields["category"] = where;
        m_session.ownFootprints.insert(key);
        if (m_footprint.name == key) m_footprint.fields["category"] = where;
    } else {
        const auto found = m_session.symbols.find(key);
        if (found == m_session.symbols.end()) return fail(tr("Not found: %1").arg(name));
        if (ctrleda::core::symbolCategory(found->second) == where) return true;
        found->second.fields["category"] = where;
        m_session.ownSymbols.insert(key);
        if (m_symbol.name == key) m_symbol.fields["category"] = where;
    }
    const QString path = ownLibraryPath();
    try {
        QDir().mkpath(QFileInfo(path).absolutePath());
        m_session.saveOwnLibrary(path.toStdString());
    } catch (const std::exception& problem) {
        return fail(findings::inLanguage(problem.what()));
    }
    // The part that is open shows its new category among its fields; what else was changed in it stays.
    if ((m_kind == Kind::Footprint ? m_footprint.name : m_symbol.name) == key) {
        const bool changed = m_changed;
        readTables();  // what is typed into the tables and not yet saved must not be lost
        (m_kind == Kind::Footprint ? m_footprint.fields : m_symbol.fields)["category"] = where;
        loadPart();
        m_changed = changed;
    }
    m_state->setText(tr("%1 is now in the category %2.").arg(name, tr(where.c_str())));
    m_listedFootprints = m_listedSymbols = 0;
    refreshList();
    m_session.notify();
    return true;
}

bool LibraryEditor::dropOn(QTreeWidgetItem* dragged, QTreeWidgetItem* over) {
    if (m_grouping != Grouping::Category || !dragged || !over || !dragged->parent()) return false;
    QTreeWidgetItem* group = over->parent() ? over->parent() : over;
    const QString name = dragged->data(0, Qt::UserRole).toString(), category = group->data(0, Qt::UserRole + 1).toString();
    if (name.isEmpty() || category.isEmpty() || group == dragged->parent()) return false;
    QString problem;
    if (!moveToCategory(name, category, &problem)) {
        m_state->setText(problem);
        return false;
    }
    return true;
}

// A part dropped on a category of the list, or on a part of it, goes into that category.
// The pin, pad, drawing and field tables copy and paste cells as a spreadsheet does (tab between columns, a
// line per row), as KiCad's pin table: rows pasted past the end become new pins or pads.
bool LibraryEditor::tableKey(QTableWidget* table, QKeyEvent* key) {
    if (key->matches(QKeySequence::Copy)) {
        const QList<QTableWidgetSelectionRange> ranges = table->selectedRanges();
        if (ranges.isEmpty()) return false;
        const QTableWidgetSelectionRange range = ranges.front();
        QStringList lines;
        for (int row = range.topRow(); row <= range.bottomRow(); ++row) {
            QStringList cells;
            for (int column = range.leftColumn(); column <= range.rightColumn(); ++column) {
                const QTableWidgetItem* item = table->item(row, column);
                cells << (item ? item->text() : QString());
            }
            lines << cells.join(QLatin1Char('\t'));
        }
        QGuiApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
        return true;
    }
    if (key->key() == Qt::Key_Delete) {
        // Cells picked out of rows are emptied, as KiCad's table does; whole rows picked go away.
        const QList<QTableWidgetSelectionRange> ranges = table->selectedRanges();
        if (ranges.isEmpty()) return false;
        bool wholeRows = true;
        for (const QTableWidgetSelectionRange& range : ranges) {
            wholeRows = wholeRows && range.leftColumn() == 0 && range.rightColumn() == table->columnCount() - 1;
        }
        if (wholeRows && table == m_rows) {
            removeSelectedRow();
            return true;
        }
        m_loading = true;
        for (const QTableWidgetSelectionRange& range : ranges) {
            for (int row = range.topRow(); row <= range.bottomRow(); ++row) {
                for (int column = range.leftColumn(); column <= range.rightColumn(); ++column) {
                    QTableWidgetItem* item = table->item(row, column);
                    if (item && (item->flags() & Qt::ItemIsEditable)) item->setText(QString());
                }
            }
        }
        m_loading = false;
        readTables();
        markChanged();
        fillRows();
        fillGraphics();
        fillFields();
        return true;
    }
    if (!key->matches(QKeySequence::Paste)) return false;
    QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty()) return true;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    if (text.endsWith(QLatin1Char('\n'))) text.chop(1);
    const QStringList lines = text.split(QLatin1Char('\n'));
    const int top = std::max(0, table->currentRow()), left = std::max(0, table->currentColumn());
    // More rows than the table has: new pins or pads first (the fields table grows by itself).
    if (table == m_rows) {
        while (table->rowCount() < top + static_cast<int>(lines.size())) addRow();
    }
    m_loading = true;
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        const int row = top + i;
        if (row >= table->rowCount()) {
            if (table != m_fields) break;
            table->insertRow(row);
        }
        const QStringList cells = lines[i].split(QLatin1Char('\t'));
        for (int j = 0; j < static_cast<int>(cells.size()) && left + j < table->columnCount(); ++j) {
            QTableWidgetItem* item = table->item(row, left + j);
            if (!item) table->setItem(row, left + j, item = new QTableWidgetItem);
            if (!(item->flags() & Qt::ItemIsEditable) || table->isColumnHidden(left + j)) continue;
            item->setText(cells[j]);
        }
    }
    m_loading = false;
    readTables();
    markChanged();
    fillRows();
    fillGraphics();
    fillFields();
    return true;
}

bool LibraryEditor::eventFilter(QObject* watched, QEvent* event) {
    if ((watched == m_rows || watched == m_graphics || watched == m_fields) && event->type() == QEvent::KeyPress) {
        if (tableKey(static_cast<QTableWidget*>(watched), static_cast<QKeyEvent*>(event))) return true;
    }
    if ((watched == m_rows || watched == m_graphics || watched == m_fields) && event->type() == QEvent::ShortcutOverride) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->matches(QKeySequence::Copy) || key->matches(QKeySequence::Paste) || key->key() == Qt::Key_Delete) {
            event->accept();  // the table's own, not the window's Copy and Paste
            return true;
        }
    }
    if (watched != m_tree->viewport() || m_grouping != Grouping::Category) return QWidget::eventFilter(watched, event);
    if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
        auto* move = static_cast<QDragMoveEvent*>(event);
        QTreeWidgetItem* over = m_tree->itemAt(move->position().toPoint());
        const bool fits = move->source() == m_tree && over && m_tree->currentItem() && m_tree->currentItem()->parent() &&
                          (over->parent() ? over->parent() : over) != m_tree->currentItem()->parent();
        fits ? move->acceptProposedAction() : move->ignore();
        return true;
    }
    if (event->type() == QEvent::Drop) {
        auto* drop = static_cast<QDropEvent*>(event);
        QTreeWidgetItem* over = m_tree->itemAt(drop->position().toPoint());
        QTreeWidgetItem* dragged = m_tree->currentItem();
        if (drop->source() == m_tree) dropOn(dragged, over);
        drop->setDropAction(Qt::IgnoreAction);  // the list is filled anew; the view must not move rows itself
        drop->accept();
        return true;
    }
    return QWidget::eventFilter(watched, event);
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
    setMouseTracking(true);
}

void PartCanvas::setGhost(const SymbolPin& pin, const Pad& pad) {
    m_ghostPin = pin;
    m_ghostPad = pad;
    update();
}

void PartCanvas::setSelection(std::set<int> items, std::set<int> shapes) {
    m_items = std::move(items);
    m_shapes = std::move(shapes);
    m_selected = m_items.empty() ? -1 : *m_items.begin();
    m_selectedGraphic = m_shapes.empty() ? -1 : *m_shapes.begin();
    update();
    emit selectionChanged();
}

void PartCanvas::selectAll() {
    std::set<int> items, shapes;
    const std::size_t count = m_symbolMode ? m_symbol.pins.size() : m_footprint.pads.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (!m_symbolMode || shown(m_symbol.pins[i].unit)) items.insert(static_cast<int>(i));
    }
    const std::size_t drawings = m_symbolMode ? m_symbol.graphics.size() : m_footprint.graphics.size();
    for (std::size_t i = 0; i < drawings; ++i) {
        if (!m_symbolMode || shown(m_symbol.graphics[i].unit)) shapes.insert(static_cast<int>(i));
    }
    setSelection(std::move(items), std::move(shapes));
}

// The keys of this picture are its own while it has the focus, not commands of the window.
bool PartCanvas::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool plain = (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
        static const std::set<int> own = {Qt::Key_P, Qt::Key_L, Qt::Key_T, Qt::Key_R, Qt::Key_X, Qt::Key_Y, Qt::Key_E, Qt::Key_Delete, Qt::Key_Backspace,
                                          Qt::Key_Escape, Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Return, Qt::Key_Enter};
        if ((plain && own.count(key->key())) || (key->modifiers() == Qt::ControlModifier && (key->key() == Qt::Key_D || key->key() == Qt::Key_A))) {
            event->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

void PartCanvas::leaveEvent(QEvent* event) {
    m_pointerIn = false;
    if (m_draw == Draw::Pin) update();
    QWidget::leaveEvent(event);
}

void PartCanvas::setSymbolMode(bool symbol) {
    m_symbolMode = symbol;
    m_items.clear();
    m_shapes.clear();
    m_selectedGraphic = -1;
    m_selected = -1;
    m_autoFit = true;
    fit();
}

void PartCanvas::setSelectedGraphic(int index) {
    m_selectedGraphic = index;
    m_shapes.clear();
    if (index >= 0) {
        m_shapes.insert(index);
        m_items.clear();
        m_selected = -1;
    }
    update();
    emit selectionChanged();
}

void PartCanvas::setSelected(int index) {
    m_selected = index;
    m_items.clear();
    m_shapes.clear();
    m_selectedGraphic = -1;
    if (index >= 0) m_items.insert(index);
    update();
    emit selectionChanged();
}

QPointF PartCanvas::toScreen(Point point) const {
    return {width() / 2.0 + (toMm(point.x) - m_centreX) * m_scale, height() / 2.0 - (toMm(point.y) - m_centreY) * m_scale};
}

Point PartCanvas::toPart(QPointF screen) const {
    return {fromMm(m_centreX + (screen.x() - width() / 2.0) / m_scale), fromMm(m_centreY - (screen.y() - height() / 2.0) / m_scale)};
}

void PartCanvas::fit() {
    double minX = -1e6, minY = -1e6, maxX = 1e6, maxY = 1e6;  // at least the origin and a little around it
    if (m_symbolMode ? m_symbol.pins.empty() && m_symbol.graphics.empty() : m_footprint.pads.empty() && m_footprint.graphics.empty()) {
        const double room = m_symbolMode ? 14e6 : 4e6;   // nothing yet: room for a usual part, with the grid in sight
        minX = minY = -room, maxX = maxY = room;
    }
    const auto include = [&](double x, double y) {
        minX = std::min(minX, x), maxX = std::max(maxX, x);
        minY = std::min(minY, y), maxY = std::max(maxY, y);
    };
    if (m_symbolMode) {
        for (const SymbolPin& pin : m_symbol.pins) {
            if (!shown(pin.unit)) continue;
            include(static_cast<double>(pin.at.x), static_cast<double>(pin.at.y));
            const Point inner = pinInner(pin);
            include(static_cast<double>(inner.x), static_cast<double>(inner.y));
        }
        for (const SymbolGraphic& graphic : m_symbol.graphics) {
            if (!shown(graphic.unit)) continue;
            if (graphic.kind == SymbolGraphic::Kind::Polygon) {
                for (Point corner : graphic.points) include(static_cast<double>(corner.x), static_cast<double>(corner.y));
                continue;
            }
            const double r = static_cast<double>(graphic.kind == SymbolGraphic::Kind::Circle ? graphic.radius : 0);
            include(static_cast<double>(graphic.a.x) - r, static_cast<double>(graphic.a.y) - r);
            include(static_cast<double>(graphic.a.x) + r, static_cast<double>(graphic.a.y) + r);
            if (graphic.kind != SymbolGraphic::Kind::Circle) {
                include(static_cast<double>(graphic.b.x), static_cast<double>(graphic.b.y));
            }
            if (graphic.kind == SymbolGraphic::Kind::Arc) {
                const Point middle = arcMiddle(graphic.a, graphic.b, graphic.radius);
                include(static_cast<double>(middle.x), static_cast<double>(middle.y));
            }
        }
    } else {
        for (const Pad& pad : m_footprint.pads) {
            const Shape shape = padShape(m_footprint, pad);
            include(shape.min().x, shape.min().y);
            include(shape.max().x, shape.max().y);
        }
        for (const FootprintGraphic& graphic : m_footprint.graphics) {
            if (graphic.kind == FootprintGraphic::Kind::Polygon) {
                for (Point p : graphic.points) include(static_cast<double>(p.x), static_cast<double>(p.y));
                continue;
            }
            const double r = static_cast<double>(graphic.kind == FootprintGraphic::Kind::Circle ? graphic.radius
                                                 : graphic.kind == FootprintGraphic::Kind::Text ? graphic.size : 0);
            include(static_cast<double>(graphic.a.x) - r, static_cast<double>(graphic.a.y) - r);
            include(static_cast<double>(graphic.a.x) + r, static_cast<double>(graphic.a.y) + r);
            if (graphic.kind == FootprintGraphic::Kind::Line) include(static_cast<double>(graphic.b.x), static_cast<double>(graphic.b.y));
            if (graphic.kind == FootprintGraphic::Kind::Arc) {
                for (Point p : ctrleda::core::graphicPath(graphic)) include(static_cast<double>(p.x), static_cast<double>(p.y));
            }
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
            if (shown(m_symbol.pins[i].unit) && pointSegmentDistance(toVec(point), toVec(m_symbol.pins[i].at), toVec(pinInner(m_symbol.pins[i]))) <= reach) {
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

// The drawing of the part whose line passes the point; -1 for none.
int PartCanvas::hitGraphic(Point point) const {
    const double reach = 5 / m_scale * 1e6;
    const Vec2 at = toVec(point);
    const auto onRing = [&](Point centre, Coord radius) {
        return std::abs(std::hypot(at.x - static_cast<double>(centre.x), at.y - static_cast<double>(centre.y)) - static_cast<double>(radius)) <= reach;
    };
    const auto onPath = [&](const std::vector<Point>& path, bool closed) {
        for (std::size_t i = 0; i + 1 < path.size() + (closed ? 1 : 0); ++i) {
            if (pointSegmentDistance(at, toVec(path[i]), toVec(path[(i + 1) % path.size()])) <= reach) return true;
        }
        return false;
    };
    if (m_symbolMode) {
        for (std::size_t i = m_symbol.graphics.size(); i-- > 0;) {
            const SymbolGraphic& g = m_symbol.graphics[i];
            if (!shown(g.unit)) continue;
            bool on = false;
            switch (g.kind) {
                case SymbolGraphic::Kind::Line: on = onPath({g.a, g.b}, false); break;
                case SymbolGraphic::Kind::Rect: on = onPath({g.a, {g.b.x, g.a.y}, g.b, {g.a.x, g.b.y}}, true); break;
                case SymbolGraphic::Kind::Circle: on = onRing(g.a, g.radius); break;
                case SymbolGraphic::Kind::Arc: on = onPath(ctrleda::core::arcPoints(g.a, g.b, g.radius), false); break;
                case SymbolGraphic::Kind::Polygon: on = g.points.size() >= 2 && onPath(g.points, true); break;
                case SymbolGraphic::Kind::Text: {
                    const double tall = static_cast<double>(g.radius);
                    on = std::abs(at.x - static_cast<double>(g.a.x)) <= std::max(tall, tall * 0.32 * static_cast<double>(g.text.size())) && std::abs(at.y - static_cast<double>(g.a.y)) <= tall * 0.7;
                    break;
                }
            }
            if (on) return static_cast<int>(i);
        }
        return -1;
    }
    for (std::size_t i = m_footprint.graphics.size(); i-- > 0;) {
        const FootprintGraphic& g = m_footprint.graphics[i];
        bool on = false;
        switch (g.kind) {
            case FootprintGraphic::Kind::Line: on = onPath({g.a, g.b}, false); break;
            case FootprintGraphic::Kind::Arc: on = onPath(ctrleda::core::graphicPath(g), false); break;
            case FootprintGraphic::Kind::Circle: on = onRing(g.a, g.radius); break;
            case FootprintGraphic::Kind::Polygon: on = g.points.size() >= 2 && onPath(g.points, true); break;
            case FootprintGraphic::Kind::Text: {
                const double half = static_cast<double>(g.size > 0 ? g.size : fromMm(1));
                on = std::abs(at.x - static_cast<double>(g.a.x)) <= half * 1.5 && std::abs(at.y - static_cast<double>(g.a.y)) <= half * 0.7;
                break;
            }
        }
        if (on) return static_cast<int>(i);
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

void PartCanvas::setDraw(Draw draw, DrawLayer layer, bool back, Coord width) {
    m_draw = draw;
    m_drawLayer = layer;
    m_drawBack = back;
    m_drawWidth = width;
    m_drawStarted = false;
    m_arcHasEnd = false;
    m_corners.clear();
    setCursor(draw == Draw::None ? Qt::ArrowCursor : Qt::CrossCursor);
    if (draw != Draw::None) setFocus();
    update();
}

// Pads and drawings of a footprint land on a 0.05 mm grid, those of a symbol on half the grid of the schematic.
Point PartCanvas::snappedPoint(QPointF screen) const {
    const Coord grid = this->grid();
    const Point at = toPart(screen);
    const auto snap = [&](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / static_cast<double>(grid))) * grid; };
    return {snap(at.x), snap(at.y)};
}

void PartCanvas::keyPressEvent(QKeyEvent* event) {
    if (m_draw == Draw::Polygon && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        closePolygon();
        return;
    }
    if (m_draw == Draw::Polygon && event->key() == Qt::Key_Backspace && !m_corners.empty()) {
        m_corners.pop_back();
        m_drawStarted = !m_corners.empty();
        if (m_drawStarted) m_drawFrom = m_corners.back();
        update();
        return;
    }
    if (event->key() == Qt::Key_Escape && m_draw != Draw::None) {
        setDraw(Draw::None);
        emit drawEnded();
        return;
    }
    const bool plain = (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    if (event->modifiers() == Qt::ControlModifier) {
        if (event->key() == Qt::Key_D) emit duplicateWanted();
        else if (event->key() == Qt::Key_A) selectAll();
        else QWidget::keyPressEvent(event);
        return;
    }
    if (!plain) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (event->key() == Qt::Key_R && m_draw == Draw::Pin) {
        m_ghostPin.angle = (m_ghostPin.angle + 90) % 360;
        m_ghostPad.rotation = std::fmod(m_ghostPad.rotation + 90, 360);
        update();
        return;
    }
    switch (event->key()) {
        case Qt::Key_P: emit toolWanted(static_cast<int>(Draw::Pin)); return;
        case Qt::Key_L: emit toolWanted(static_cast<int>(Draw::Line)); return;
        case Qt::Key_T: emit toolWanted(static_cast<int>(Draw::Text)); return;
        case Qt::Key_R: emit turnWanted(0); return;
        case Qt::Key_X: emit turnWanted(1); return;
        case Qt::Key_Y: emit turnWanted(2); return;
        case Qt::Key_E:
        case Qt::Key_Return:
        case Qt::Key_Enter: emit editWanted(); return;
        case Qt::Key_Delete:
        case Qt::Key_Backspace: emit deleteWanted(); return;
        case Qt::Key_Left: emit nudgeWanted({-grid(), 0}); return;
        case Qt::Key_Right: emit nudgeWanted({grid(), 0}); return;
        case Qt::Key_Up: emit nudgeWanted({0, grid()}); return;
        case Qt::Key_Down: emit nudgeWanted({0, -grid()}); return;
        case Qt::Key_Escape: setSelection({}, {}); return;
        default: break;
    }
    QWidget::keyPressEvent(event);
}

void PartCanvas::mousePressEvent(QMouseEvent* event) {
    m_from = event->pos();
    if (m_draw != Draw::None) {
        if (event->button() == Qt::RightButton) {
            setDraw(Draw::None);
            emit drawEnded();
            return;
        }
        if (event->button() != Qt::LeftButton) {
            m_panning = true;
            return;
        }
        const Point at = snappedPoint(event->position());
        if (m_draw == Draw::Pin || m_draw == Draw::Text) {
            m_drawTo = at;
            if (m_draw == Draw::Pin) emit placed(at);
            else emit textWanted(at);
            return;
        }
        if (m_draw == Draw::Polygon) {
            // A corner with each click; a click on the first corner closes the shape.
            if (m_corners.size() >= 3 && at == m_corners.front()) {
                closePolygon();
                return;
            }
            if (m_corners.empty() || !(at == m_corners.back())) m_corners.push_back(at);
            m_drawStarted = true;
            m_drawFrom = m_drawTo = at;
            update();
            return;
        }
        if (m_draw == Draw::Arc) {
            if (!m_drawStarted) {
                m_drawStarted = true;
                m_arcHasEnd = false;
                m_drawFrom = m_drawTo = at;
            } else if (!m_arcHasEnd) {
                if (!(at == m_drawFrom)) {
                    m_arcHasEnd = true;
                    m_arcEnd = at;
                }
            } else {
                const Coord bow = ctrleda::core::arcBow(m_drawFrom, m_arcEnd, at);
                if (bow != 0 && m_symbolMode) {
                    SymbolGraphic arc;
                    arc.kind = SymbolGraphic::Kind::Arc;
                    arc.unit = m_shownUnit;
                    arc.a = m_drawFrom;
                    arc.b = m_arcEnd;
                    arc.radius = bow;
                    m_symbol.graphics.push_back(arc);
                    emit drawn();
                } else if (bow != 0) {
                    FootprintGraphic arc;
                    arc.kind = FootprintGraphic::Kind::Arc;
                    arc.layer = m_drawLayer;
                    arc.back = m_drawBack;
                    arc.width = m_drawWidth;
                    arc.a = m_drawFrom;
                    arc.b = m_arcEnd;
                    arc.radius = bow;
                    m_footprint.graphics.push_back(arc);
                    emit drawn();
                }
                m_drawStarted = m_arcHasEnd = false;
            }
            update();
            return;
        }
        if (!m_drawStarted) {
            m_drawStarted = true;
            m_drawFrom = m_drawTo = at;
            update();
            return;
        }
        if (at == m_drawFrom) {
            return;
        }
        const Coord radius = static_cast<Coord>(std::llround(std::hypot(static_cast<double>(at.x - m_drawFrom.x), static_cast<double>(at.y - m_drawFrom.y))));
        if (m_symbolMode) {
            SymbolGraphic graphic;
            graphic.unit = m_shownUnit;
            graphic.a = m_drawFrom;
            graphic.b = at;
            graphic.kind = m_draw == Draw::Line ? SymbolGraphic::Kind::Line : m_draw == Draw::Rectangle ? SymbolGraphic::Kind::Rect : SymbolGraphic::Kind::Circle;
            if (m_draw == Draw::Circle) graphic.radius = radius;
            m_symbol.graphics.push_back(graphic);
        } else {
            FootprintGraphic graphic;
            graphic.layer = m_drawLayer;
            graphic.back = m_drawBack;
            graphic.width = m_drawWidth;
            if (m_draw == Draw::Line) {
                graphic.a = m_drawFrom;
                graphic.b = at;
                m_footprint.graphics.push_back(graphic);
            } else if (m_draw == Draw::Circle) {
                graphic.kind = FootprintGraphic::Kind::Circle;
                graphic.a = m_drawFrom;
                graphic.radius = radius;
                m_footprint.graphics.push_back(graphic);
            } else if (at.x != m_drawFrom.x && at.y != m_drawFrom.y) {
                // A rectangle is four lines, as everywhere in the footprints.
                const Point corners[5] = {m_drawFrom, {at.x, m_drawFrom.y}, at, {m_drawFrom.x, at.y}, m_drawFrom};
                for (int i = 0; i < 4; ++i) {
                    graphic.a = corners[i];
                    graphic.b = corners[i + 1];
                    m_footprint.graphics.push_back(graphic);
                }
            }
        }
        // A line goes on from its end; a rectangle and a circle start anew.
        m_drawStarted = m_draw == Draw::Line;
        m_drawFrom = at;
        emit drawn();
        update();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        m_menuFrom = event->button() == Qt::RightButton ? event->pos() : QPoint(-1, -1);
        m_panning = true;
        return;
    }
    const int found = hit(toPart(event->position()));
    const int shape = found < 0 ? hitGraphic(toPart(event->position())) : -1;
    m_group = false;
    if (found < 0 && shape < 0) {
        // Nothing there: a frame around what is to be selected.
        m_band = true;
        m_bandAdds = event->modifiers() & Qt::ShiftModifier;
        m_bandTo = event->pos();
        if (!m_bandAdds) setSelection({}, {});
        return;
    }
    if (event->modifiers() & Qt::ShiftModifier) {
        std::set<int> items = m_items, shapes = m_shapes;
        std::set<int>& set = found >= 0 ? items : shapes;
        const int index = found >= 0 ? found : shape;
        if (!set.erase(index)) set.insert(index);
        setSelection(std::move(items), std::move(shapes));
        return;
    }
    if (m_items.size() + m_shapes.size() > 1 && (found >= 0 ? m_items.count(found) : m_shapes.count(shape))) {
        // One of several that are selected: they go together.
        m_group = true;
        m_groupFootprint = m_footprint;
        m_groupSymbol = m_symbol;
        m_dragging = true;
        m_dragMoved = false;
        return;
    }
    if (found < 0) {
        // No pad or pin there: a drawing is taken by its line and dragged.
        const int drawing = shape;
        setSelection({}, {drawing});
        m_dragGraphic = drawing;
        m_dragging = true;
        m_dragMoved = false;
        if (m_symbolMode) {
            m_symbolGraphicWas = m_symbol.graphics[static_cast<std::size_t>(drawing)];
        } else {
            m_graphicWas = m_footprint.graphics[static_cast<std::size_t>(drawing)];
        }
        // With Alt on a polygon: a click on a corner takes it away (three stay at least), a click on a side
        // puts a new corner there.
        {
            std::vector<Point>* corners = nullptr;
            if (m_symbolMode && m_symbol.graphics[static_cast<std::size_t>(drawing)].kind == SymbolGraphic::Kind::Polygon) {
                corners = &m_symbol.graphics[static_cast<std::size_t>(drawing)].points;
            } else if (!m_symbolMode && m_footprint.graphics[static_cast<std::size_t>(drawing)].kind == FootprintGraphic::Kind::Polygon) {
                corners = &m_footprint.graphics[static_cast<std::size_t>(drawing)].points;
            }
            if (corners && (event->modifiers() & Qt::AltModifier)) {
                m_dragging = false;
                bool changed = false;
                std::size_t onCorner = corners->size();
                for (std::size_t i = 0; i < corners->size(); ++i) {
                    if (QLineF(toScreen((*corners)[i]), event->position()).length() <= 7) onCorner = i;
                }
                if (onCorner < corners->size()) {
                    if (corners->size() > 3) {
                        corners->erase(corners->begin() + static_cast<std::ptrdiff_t>(onCorner));
                        changed = true;
                    }
                } else {
                    // The side the click is nearest to takes the new corner, on the grid.
                    const QPointF at = event->position();
                    std::size_t side = 0;
                    double nearest = 1e300;
                    for (std::size_t i = 0; i < corners->size(); ++i) {
                        const QPointF a = toScreen((*corners)[i]), b = toScreen((*corners)[(i + 1) % corners->size()]);
                        const QPointF ab = b - a;
                        const double length2 = ab.x() * ab.x() + ab.y() * ab.y();
                        const double t = length2 > 0 ? std::clamp(((at.x() - a.x()) * ab.x() + (at.y() - a.y()) * ab.y()) / length2, 0.0, 1.0) : 0.0;
                        const double away = QLineF(at, a + t * ab).length();
                        if (away < nearest) {
                            nearest = away;
                            side = i;
                        }
                    }
                    const Point fresh = snappedPoint(event->position());
                    if (!(fresh == (*corners)[side]) && !(fresh == (*corners)[(side + 1) % corners->size()])) {
                        corners->insert(corners->begin() + static_cast<std::ptrdiff_t>(side + 1), fresh);
                        changed = true;
                    }
                }
                if (m_symbolMode && !corners->empty()) m_symbol.graphics[static_cast<std::size_t>(drawing)].a = corners->front();
                m_dragGraphic = -1;
                if (changed) emit movedGraphic();
                update();
                return;
            }
        }
        // Taken near an end of a line or an arc, or a corner of a rectangle, only that end is pulled.
        m_dragEnds = 15;
        {
            std::vector<std::pair<Point, int>> handles;
            if (m_symbolMode) {
                const SymbolGraphic& g = m_symbolGraphicWas;
                if (g.kind == SymbolGraphic::Kind::Line || g.kind == SymbolGraphic::Kind::Arc) {
                    handles = {{g.a, 3}, {g.b, 12}};
                    // The top of an arc: pulled, the arc bows more or less, or to the other side.
                    if (g.kind == SymbolGraphic::Kind::Arc) handles.push_back({ctrleda::core::arcMiddle(g.a, g.b, g.radius), kBowHandle});
                } else if (g.kind == SymbolGraphic::Kind::Rect) {
                    handles = {{g.a, 3}, {g.b, 12}, {{g.a.x, g.b.y}, 9}, {{g.b.x, g.a.y}, 6}};
                } else if (g.kind == SymbolGraphic::Kind::Polygon) {
                    // A corner of a polygon: 16 and its number.
                    for (std::size_t i = 0; i < g.points.size(); ++i) handles.push_back({g.points[i], 16 + static_cast<int>(i)});
                }
            } else if (m_graphicWas.kind == FootprintGraphic::Kind::Line || m_graphicWas.kind == FootprintGraphic::Kind::Arc) {
                handles = {{m_graphicWas.a, 3}, {m_graphicWas.b, 12}};
                if (m_graphicWas.kind == FootprintGraphic::Kind::Arc) {
                    handles.push_back({ctrleda::core::arcMiddle(m_graphicWas.a, m_graphicWas.b, m_graphicWas.radius), kBowHandle});
                }
            } else if (m_graphicWas.kind == FootprintGraphic::Kind::Polygon) {
                for (std::size_t i = 0; i < m_graphicWas.points.size(); ++i) handles.push_back({m_graphicWas.points[i], 16 + static_cast<int>(i)});
            }
            for (const auto& [at, ends] : handles) {
                if (QLineF(toScreen(at), event->position()).length() <= 7) {
                    m_dragEnds = ends;
                    break;
                }
            }
        }
        emit pickedGraphic(drawing);
        update();
        return;
    }
    m_dragGraphic = -1;
    setSelection({found}, {});
    emit picked(found);
    m_dragging = true;
    m_dragMoved = false;
    m_origin = m_symbolMode ? m_symbol.pins[found].at : m_footprint.pads[found].offset;
    // Taken by a corner, a polygon pad has that corner pulled; taken anywhere else, it is moved.
    m_dragCorner = -1;
    // With Alt on a polygon pad, as on a drawn polygon: a click on a corner takes it away (three stay at least),
    // a click near a side puts a new corner there.
    if (!m_symbolMode && (event->modifiers() & Qt::AltModifier) && m_footprint.pads[found].shape == PadShape::Polygon &&
        m_footprint.pads[found].outline.size() >= 3) {
        m_dragging = false;
        Pad& pad = m_footprint.pads[found];
        const std::vector<Point> corners = ctrleda::core::padCorners(m_footprint, pad, 0);
        bool changed = false;
        std::size_t onCorner = corners.size();
        for (std::size_t i = 0; i < corners.size(); ++i) {
            if (QLineF(toScreen(corners[i]), event->position()).length() <= 7) onCorner = i;
        }
        if (onCorner < corners.size() && corners.size() == pad.outline.size()) {
            if (pad.outline.size() > 3) {
                pad.outline.erase(pad.outline.begin() + static_cast<std::ptrdiff_t>(onCorner));
                changed = true;
            }
        } else if (corners.size() == pad.outline.size()) {
            const QPointF at = event->position();
            std::size_t side = 0;
            double nearest = 1e300;
            for (std::size_t i = 0; i < corners.size(); ++i) {
                const QPointF a = toScreen(corners[i]), b = toScreen(corners[(i + 1) % corners.size()]);
                const QPointF ab = b - a;
                const double length2 = ab.x() * ab.x() + ab.y() * ab.y();
                const double t = length2 > 0 ? std::clamp(((at.x() - a.x()) * ab.x() + (at.y() - a.y()) * ab.y()) / length2, 0.0, 1.0) : 0.0;
                const double away = QLineF(at, a + t * ab).length();
                if (away < nearest) {
                    nearest = away;
                    side = i;
                }
            }
            // The new corner on the grid, kept around the middle of the pad and unturned, as the outline is.
            const Point to = snappedPoint(event->position());
            const Point centre = ctrleda::core::padPosition(m_footprint, pad);
            const double angle = -ctrleda::core::padRotation(m_footprint, pad) * 3.14159265358979323846 / 180.0;
            const double x = static_cast<double>(to.x - centre.x), y = static_cast<double>(to.y - centre.y);
            const Point fresh{static_cast<Coord>(std::llround(x * std::cos(angle) - y * std::sin(angle))),
                              static_cast<Coord>(std::llround(x * std::sin(angle) + y * std::cos(angle)))};
            if (!(fresh == pad.outline[side]) && !(fresh == pad.outline[(side + 1) % pad.outline.size()])) {
                pad.outline.insert(pad.outline.begin() + static_cast<std::ptrdiff_t>(side + 1), fresh);
                changed = true;
            }
        }
        if (changed) {
            Coord left = pad.outline[0].x, right = left, bottom = pad.outline[0].y, top = bottom;
            for (Point p : pad.outline) {
                left = std::min(left, p.x), right = std::max(right, p.x);
                bottom = std::min(bottom, p.y), top = std::max(top, p.y);
            }
            pad.width = 2 * std::max(std::abs(left), std::abs(right));
            pad.height = 2 * std::max(std::abs(bottom), std::abs(top));
            emit moved();
        }
        update();
        return;
    }
    if (!m_symbolMode && m_footprint.pads[found].shape == PadShape::Polygon && m_footprint.pads[found].outline.size() >= 3) {
        const std::vector<Point> corners = ctrleda::core::padCorners(m_footprint, m_footprint.pads[found], 0);
        for (std::size_t i = 0; i < corners.size(); ++i) {
            if (QLineF(toScreen(corners[i]), event->position()).length() <= 7) {
                m_dragCorner = static_cast<int>(i);
                break;
            }
        }
    }
    update();
}

// The corners clicked so far become a polygon of the footprint on the layer that is drawn on.
void PartCanvas::closePolygon() {
    if (m_draw == Draw::Polygon && m_symbolMode && m_corners.size() >= 3) {
        SymbolGraphic shape;
        shape.kind = SymbolGraphic::Kind::Polygon;
        shape.unit = m_shownUnit;
        shape.a = m_corners.front();
        shape.points = m_corners;
        m_symbol.graphics.push_back(shape);
        emit drawn();
    } else if (m_draw == Draw::Polygon && !m_symbolMode && m_corners.size() >= 3) {
        FootprintGraphic graphic;
        graphic.kind = FootprintGraphic::Kind::Polygon;
        graphic.layer = m_drawLayer;
        graphic.back = m_drawBack;
        graphic.width = m_drawWidth;
        graphic.points = m_corners;
        m_footprint.graphics.push_back(graphic);
        emit drawn();
    }
    m_corners.clear();
    m_drawStarted = false;
    update();
}

void PartCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (m_draw == Draw::Polygon && event->button() == Qt::LeftButton) {
        closePolygon();  // the first click of the pair set the last corner
        return;
    }
    if (m_draw == Draw::Pin && event->button() == Qt::LeftButton) {
        mousePressEvent(event);   // clicks that follow quickly put down a pin each
        return;
    }
    if (m_draw == Draw::None && event->button() == Qt::LeftButton && !(m_items.empty() && m_shapes.empty())) {
        m_dragging = false;
        emit activated();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void PartCanvas::mouseMoveEvent(QMouseEvent* event) {
    m_pointerIn = true;
    emit pointed(snappedPoint(event->position()));
    if (m_band) {
        m_bandTo = event->pos();
        update();
        return;
    }
    if (m_draw == Draw::Pin && !m_panning) {
        m_drawTo = snappedPoint(event->position());
        update();
        return;
    }
    if (m_draw != Draw::None && m_drawStarted && !m_panning) {
        m_drawTo = snappedPoint(event->position());
        update();
        return;
    }
    const QPoint delta = event->pos() - m_from;
    if (m_panning) {
        if (m_menuFrom.x() >= 0 && (event->pos() - m_menuFrom).manhattanLength() < 4) return;   // still a click
        m_menuFrom = {-1, -1};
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
    const Coord grid = this->grid();
    const auto snap = [&](Coord v) { return static_cast<Coord>(std::llround(static_cast<double>(v) / static_cast<double>(grid))) * grid; };
    if (m_group) {
        const Point by{snap(fromMm(delta.x() / m_scale)), snap(-fromMm(delta.y() / m_scale))};
        const auto go = [&](Point p) { return Point{p.x + by.x, p.y + by.y}; };
        for (int i : m_items) {
            const std::size_t at = static_cast<std::size_t>(i);
            if (m_symbolMode) m_symbol.pins[at].at = go(m_groupSymbol.pins[at].at);
            else m_footprint.pads[at].offset = go(m_groupFootprint.pads[at].offset);
        }
        for (int i : m_shapes) {
            const std::size_t at = static_cast<std::size_t>(i);
            if (m_symbolMode) {
                m_symbol.graphics[at] = m_groupSymbol.graphics[at];
                ctrleda::core::moveGraphic(m_symbol.graphics[at], by);
            } else {
                FootprintGraphic g = m_groupFootprint.graphics[at];
                g.a = go(g.a), g.b = go(g.b);
                for (Point& p : g.points) p = go(p);
                m_footprint.graphics[at] = g;
            }
        }
        update();
        return;
    }
    if (m_dragGraphic >= 0) {
        // The whole drawing by a step of the grid.
        const Point by{snap(fromMm(delta.x() / m_scale)), snap(-fromMm(delta.y() / m_scale))};
        const auto moved = [&](Point p) { return Point{p.x + by.x, p.y + by.y}; };
        // Of an end that is pulled alone only its own coordinates follow.
        const auto movedA = [&](Point p) { return Point{p.x + ((m_dragEnds & 1) ? by.x : 0), p.y + ((m_dragEnds & 2) ? by.y : 0)}; };
        const auto movedB = [&](Point p) { return Point{p.x + ((m_dragEnds & 4) ? by.x : 0), p.y + ((m_dragEnds & 8) ? by.y : 0)}; };
        if (m_symbolMode && m_dragGraphic < static_cast<int>(m_symbol.graphics.size())) {
            SymbolGraphic g = m_symbolGraphicWas;
            if (g.kind == SymbolGraphic::Kind::Polygon) {
                for (std::size_t i = 0; i < g.points.size(); ++i) {
                    if (m_dragEnds < 16 || static_cast<std::size_t>(m_dragEnds - 16) == i) g.points[i] = moved(g.points[i]);
                }
                if (!g.points.empty()) g.a = g.points.front();
            } else if (m_dragEnds == kBowHandle) {
                // Its ends stay; the arc goes through where the mouse is.
                const Coord bow = ctrleda::core::arcBow(g.a, g.b, snappedPoint(event->position()));
                if (bow != 0) g.radius = bow;
            } else {
                g.a = movedA(g.a);
                g.b = movedB(g.b);
            }
            m_symbol.graphics[static_cast<std::size_t>(m_dragGraphic)] = g;
        } else if (!m_symbolMode && m_dragGraphic < static_cast<int>(m_footprint.graphics.size())) {
            FootprintGraphic g = m_graphicWas;
            if (g.kind == FootprintGraphic::Kind::Polygon) {
                for (std::size_t i = 0; i < g.points.size(); ++i) {
                    if (m_dragEnds < 16 || static_cast<std::size_t>(m_dragEnds - 16) == i) g.points[i] = moved(g.points[i]);
                }
            } else if (m_dragEnds == kBowHandle) {
                const Coord bow = ctrleda::core::arcBow(g.a, g.b, snappedPoint(event->position()));
                if (bow != 0) g.radius = bow;
            } else {
                g.a = movedA(g.a);
                g.b = movedB(g.b);
                for (Point& p : g.points) p = moved(p);
            }
            m_footprint.graphics[static_cast<std::size_t>(m_dragGraphic)] = g;
        }
        update();
        return;
    }
    if (m_dragCorner >= 0 && !m_symbolMode && m_selected >= 0 && m_selected < static_cast<int>(m_footprint.pads.size()) &&
        m_dragCorner < static_cast<int>(m_footprint.pads[m_selected].outline.size())) {
        // The corner goes to the grid point under the mouse; the outline is kept around the middle of the
        // pad and unturned, so the place is turned back by the rotation of the pad.
        Pad& pad = m_footprint.pads[m_selected];
        const Point to = snappedPoint(event->position());
        const Point centre = ctrleda::core::padPosition(m_footprint, pad);
        const double angle = -ctrleda::core::padRotation(m_footprint, pad) * 3.14159265358979323846 / 180.0;
        const double x = static_cast<double>(to.x - centre.x), y = static_cast<double>(to.y - centre.y);
        pad.outline[static_cast<std::size_t>(m_dragCorner)] = {static_cast<Coord>(std::llround(x * std::cos(angle) - y * std::sin(angle))),
                                                             static_cast<Coord>(std::llround(x * std::sin(angle) + y * std::cos(angle)))};
        // Width and height are the box around the corners, as when they are written in the table.
        Coord left = pad.outline[0].x, right = left, bottom = pad.outline[0].y, top = bottom;
        for (Point p : pad.outline) {
            left = std::min(left, p.x), right = std::max(right, p.x);
            bottom = std::min(bottom, p.y), top = std::max(top, p.y);
        }
        pad.width = 2 * std::max(std::abs(left), std::abs(right));
        pad.height = 2 * std::max(std::abs(bottom), std::abs(top));
        update();
        return;
    }
    const Point target = {snap(m_origin.x + fromMm(delta.x() / m_scale)), snap(m_origin.y - fromMm(delta.y() / m_scale))};
    (m_symbolMode ? m_symbol.pins[m_selected].at : m_footprint.pads[m_selected].offset) = target;
    update();
}

void PartCanvas::mouseReleaseEvent(QMouseEvent* event) {
    m_panning = false;
    if (event->button() == Qt::RightButton && m_menuFrom.x() >= 0) {
        m_menuFrom = {-1, -1};
        const Point at = toPart(event->position());
        const int found = hit(at), shape = found < 0 ? hitGraphic(at) : -1;
        // What is selected already stays so, with all that is selected along with it.
        if (found >= 0 ? !m_items.count(found) : shape >= 0 ? !m_shapes.count(shape) : true) {
            setSelection(found >= 0 ? std::set<int>{found} : std::set<int>{}, shape >= 0 ? std::set<int>{shape} : std::set<int>{});
            if (found >= 0) emit picked(found);
            if (shape >= 0) emit pickedGraphic(shape);
        }
        emit menuWanted(event->globalPosition().toPoint());
        return;
    }
    if (m_band) {
        m_band = false;
        const QRectF frame = QRectF(QPointF(m_from), QPointF(event->pos())).normalized();
        if (frame.width() + frame.height() < 6) {
            update();
            return;
        }
        // Drawn to the right it takes what is inside as a whole, to the left all that it touches, as elsewhere.
        const bool whole = event->pos().x() >= m_from.x();
        const auto takes = [&](const std::vector<QPointF>& corners) {
            if (corners.empty()) return false;
            QRectF box(corners.front(), QSizeF(0, 0));
            for (QPointF p : corners) {
                box.setLeft(std::min(box.left(), p.x())), box.setRight(std::max(box.right(), p.x()));
                box.setTop(std::min(box.top(), p.y())), box.setBottom(std::max(box.bottom(), p.y()));
            }
            if (whole) return frame.contains(box.topLeft()) && frame.contains(box.bottomRight());
            return box.left() <= frame.right() && box.right() >= frame.left() && box.top() <= frame.bottom() && box.bottom() >= frame.top();
        };
        std::set<int> items = m_bandAdds ? m_items : std::set<int>{}, shapes = m_bandAdds ? m_shapes : std::set<int>{};
        if (m_symbolMode) {
            for (std::size_t i = 0; i < m_symbol.pins.size(); ++i) {
                if (shown(m_symbol.pins[i].unit) && takes({toScreen(m_symbol.pins[i].at), toScreen(pinInner(m_symbol.pins[i]))})) items.insert(static_cast<int>(i));
            }
            for (std::size_t i = 0; i < m_symbol.graphics.size(); ++i) {
                const SymbolGraphic& g = m_symbol.graphics[i];
                std::vector<QPointF> corners;
                for (Point p : ctrleda::core::graphicCorners(g)) corners.push_back(toScreen(p));
                if (g.kind == SymbolGraphic::Kind::Circle) {
                    const double r = toMm(g.radius) * m_scale;
                    corners = {toScreen(g.a) - QPointF(r, r), toScreen(g.a) + QPointF(r, r)};
                }
                if (shown(g.unit) && takes(corners)) shapes.insert(static_cast<int>(i));
            }
        } else {
            for (std::size_t i = 0; i < m_footprint.pads.size(); ++i) {
                const Shape shape = padShape(m_footprint, m_footprint.pads[i]);
                const auto at = [&](Vec2 p) { return toScreen({static_cast<Coord>(p.x), static_cast<Coord>(p.y)}); };
                if (takes({at(shape.min()), at(shape.max())})) items.insert(static_cast<int>(i));
            }
            for (std::size_t i = 0; i < m_footprint.graphics.size(); ++i) {
                const FootprintGraphic& g = m_footprint.graphics[i];
                std::vector<QPointF> corners{toScreen(g.a)};
                if (g.kind == FootprintGraphic::Kind::Line || g.kind == FootprintGraphic::Kind::Arc) corners.push_back(toScreen(g.b));
                if (g.kind == FootprintGraphic::Kind::Polygon) {
                    corners.clear();
                    for (Point p : g.points) corners.push_back(toScreen(p));
                }
                if (g.kind == FootprintGraphic::Kind::Circle) {
                    const double r = toMm(g.radius) * m_scale;
                    corners = {toScreen(g.a) - QPointF(r, r), toScreen(g.a) + QPointF(r, r)};
                }
                if (takes(corners)) shapes.insert(static_cast<int>(i));
            }
        }
        setSelection(std::move(items), std::move(shapes));
        return;
    }
    if (m_dragging) {
        m_dragging = false;
        if (m_dragMoved) {
            if (m_group) {
                emit movedSeveral();
            } else if (m_dragGraphic >= 0) {
                emit movedGraphic();
            } else {
                emit moved();
            }
        }
        m_dragGraphic = -1;
        m_dragEnds = 15;
        m_dragCorner = -1;
    }
}

void PartCanvas::paintEvent(QPaintEvent*) {
    const ctrleda::io::DrawingStyle& style = Appearance::style();
    QPainter painter(this);
    painter.fillRect(rect(), Appearance::colour(m_symbolMode ? style.paper : style.canvas));
    painter.setRenderHint(QPainter::Antialiasing);

    // The grid and the origin.
    const double step = m_symbolMode ? toMm(kSchematicGrid) : (m_scale > 40 ? 0.5 : 1.0);
    if (step * m_scale >= 8) {
        QColor dots = Appearance::colour(m_symbolMode ? style.pinNumber : style.outline);
        dots.setAlpha(140);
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
        // Lines as thick as the schematic draws them, at this zoom; never thinner than a pixel.
        const double outline = std::max(1.0, style.symbolWidth * m_scale);
        for (std::size_t g = 0; g < m_symbol.graphics.size(); ++g) {
            const SymbolGraphic& graphic = m_symbol.graphics[g];
            if (!shown(graphic.unit)) continue;
            const bool marked = m_shapes.count(static_cast<int>(g)) > 0;
            QPen pen(marked ? kAccent : Appearance::colour(graphic.colour.empty() ? style.symbol : graphic.colour), graphic.width > 0 ? std::max(1.0, toMm(graphic.width) * m_scale) : outline,
                     graphic.stroke == SymbolGraphic::Stroke::Dashed ? Qt::DashLine : graphic.stroke == SymbolGraphic::Stroke::Dotted ? Qt::DotLine : Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
            painter.setPen(pen);
            const QPointF a = toScreen(graphic.a), b = toScreen(graphic.b);
            painter.setBrush(graphic.filled ? QBrush(Appearance::colour(style.symbol))
                             : graphic.kind == SymbolGraphic::Kind::Rect ? QBrush(Appearance::colour(style.symbolFill)) : QBrush(Qt::NoBrush));
            if (graphic.kind == SymbolGraphic::Kind::Line) {
                painter.drawLine(a, b);
            } else if (graphic.kind == SymbolGraphic::Kind::Rect) {
                painter.drawRect(QRectF(a, b).normalized());
            } else if (graphic.kind == SymbolGraphic::Kind::Arc) {
                QPolygonF curve;
                for (Point p : arcPoints(graphic.a, graphic.b, graphic.radius)) curve << toScreen(p);
                painter.setBrush(Qt::NoBrush);
                painter.drawPolyline(curve);
                // The selected arc shows the handle on its top: pulled, it bows more or less.
                if (m_selectedGraphic >= 0 && &graphic == &m_symbol.graphics[static_cast<std::size_t>(std::min<int>(m_selectedGraphic, static_cast<int>(m_symbol.graphics.size()) - 1))]) {
                    const QPointF top = toScreen(ctrleda::core::arcMiddle(graphic.a, graphic.b, graphic.radius));
                    painter.save();
                    painter.setPen(QPen(Qt::white, 1));
                    painter.setBrush(QColor(0x4c, 0xc2, 0xff));
                    painter.drawRect(QRectF(top - QPointF(4, 4), QSizeF(8, 8)));
                    painter.restore();
                }
            } else if (graphic.kind == SymbolGraphic::Kind::Polygon) {
                QPolygonF shape;
                for (Point corner : graphic.points) shape << toScreen(corner);
                painter.drawPolygon(shape);
            } else if (graphic.kind == SymbolGraphic::Kind::Text) {
                // Centred on its point, as large as the schematic writes it.
                QFont font = painter.font();
                font.setPixelSize(std::max(1, static_cast<int>(std::lround(toMm(graphic.radius) * m_scale))));
                painter.save();
                painter.setFont(font);
                painter.setPen(marked ? kAccent : Appearance::colour(style.symbol));
                painter.drawText(QRectF(a - QPointF(500, 200), QSizeF(1000, 400)), Qt::AlignCenter, QString::fromStdString(graphic.text));
                painter.restore();
            } else {
                painter.drawEllipse(a, toMm(graphic.radius) * m_scale, toMm(graphic.radius) * m_scale);
            }
        }
        for (std::size_t i = 0; i < m_symbol.pins.size(); ++i) {
            if (shown(m_symbol.pins[i].unit)) paintPin(painter, m_symbol.pins[i], m_items.count(static_cast<int>(i)) > 0);
        }
        paintTool(painter);
        return;
    }

    // Pads in millimetres, Y up.
    painter.save();
    painter.translate(width() / 2.0, height() / 2.0);
    painter.scale(m_scale, -m_scale);
    painter.translate(-m_centreX, -m_centreY);
    // What is drawn on the layers, under the pads; the drawing marked in the table stands out.
    for (std::size_t i = 0; i < m_footprint.graphics.size(); ++i) {
        const FootprintGraphic& graphic = m_footprint.graphics[i];
        QColor colour = Appearance::colour(graphic.layer == DrawLayer::Silkscreen ? (graphic.back ? style.silkBack : style.silk)
                                           : graphic.layer == DrawLayer::Fabrication ? style.fab
                                           : graphic.layer == DrawLayer::Courtyard ? style.courtyard : style.drawing);
        if (graphic.back) {
            colour.setAlpha(150);
        }
        if (m_shapes.count(static_cast<int>(i))) {
            colour = kAccent;
        }
        const QPen pen(colour, std::max(toMm(graphic.width), 0.04), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        const auto at = [](Point p) { return QPointF(toMm(p.x), toMm(p.y)); };
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        switch (graphic.kind) {
            case FootprintGraphic::Kind::Line: painter.drawLine(at(graphic.a), at(graphic.b)); break;
            case FootprintGraphic::Kind::Arc: {
                QPolygonF way;
                for (Point p : ctrleda::core::graphicPath(graphic)) way << at(p);
                painter.drawPolyline(way);
                // The selected arc shows the handle on its top: pulled, it bows more or less.
                if (static_cast<int>(i) == m_selectedGraphic) {
                    const double half = 4.0 / m_scale;
                    const QPointF top = at(ctrleda::core::arcMiddle(graphic.a, graphic.b, graphic.radius));
                    painter.save();
                    painter.setPen(QPen(Qt::white, 0));
                    painter.setBrush(QColor(0x4c, 0xc2, 0xff));
                    painter.drawRect(QRectF(top - QPointF(half, half), QSizeF(2 * half, 2 * half)));
                    painter.restore();
                }
                break;
            }
            case FootprintGraphic::Kind::Circle:
                painter.setBrush(graphic.filled ? QBrush(colour) : QBrush(Qt::NoBrush));
                painter.drawEllipse(at(graphic.a), toMm(graphic.radius), toMm(graphic.radius));
                break;
            case FootprintGraphic::Kind::Polygon: {
                QPolygonF polygon;
                for (Point p : graphic.points) polygon << at(p);
                painter.setBrush(graphic.filled ? QBrush(colour) : QBrush(Qt::NoBrush));
                painter.drawPolygon(polygon);
                break;
            }
            case FootprintGraphic::Kind::Text: {
                // As it will be printed: with strokes. The reference and the value stand for themselves.
                const std::string text = graphic.text == "${REFERENCE}" ? "REF" : graphic.text == "${VALUE}" ? "VALUE" : graphic.text;
                const Coord size = graphic.size > 0 ? graphic.size : fromMm(1.0);
                painter.setPen(QPen(colour, toMm(textPenWidth(graphic)), Qt::SolidLine, Qt::RoundCap));
                for (const auto& [from, to] : textStrokes(text, graphic.a, size, graphic.rotation)) {
                    from == to ? painter.drawPoint(at(from)) : painter.drawLine(at(from), at(to));
                }
                break;
            }
        }
    }
    for (std::size_t i = 0; i < m_footprint.pads.size(); ++i) {
        const Pad& pad = m_footprint.pads[i];
        const Shape shape = padShape(m_footprint, pad);
        const QColor colour = Appearance::colour(pad.type == PadType::Smd ? style.front : style.throughPad);
        if (pad.type != PadType::Mechanical) {
            if (shape.kind == Shape::Kind::Polygon) {
                QPolygonF outline;
                for (Vec2 p : shape.points) outline << QPointF(p.x / 1e6, p.y / 1e6);
                painter.setPen(Qt::NoPen);
                painter.setBrush(colour);
                painter.drawPolygon(outline);
                painter.setBrush(Qt::NoBrush);
            } else if (shape.kind == Shape::Kind::Rect && shape.r > 0) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(colour);
                painter.drawRoundedRect(QRectF(QPointF(shape.a.x / 1e6, shape.a.y / 1e6), QPointF(shape.b.x / 1e6, shape.b.y / 1e6)).normalized(), shape.r / 1e6, shape.r / 1e6);
                painter.setBrush(Qt::NoBrush);
            } else if (shape.kind == Shape::Kind::Rect) {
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
        if (padSlot(pad)) {
            // A slot: a round-ended stroke as wide as the slot between the middles of its ends.
            Footprint alone;
            const PadHole hole = padHole(alone, pad);
            const QPointF a(toMm(hole.a.x), toMm(hole.a.y)), b(toMm(hole.b.x), toMm(hole.b.y));
            painter.setPen(QPen(Appearance::colour(style.canvas), toMm(hole.width), Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(a, b);
            if (pad.type == PadType::Mechanical) {
                QPainterPathStroker stroker;
                stroker.setWidth(toMm(hole.width));
                stroker.setCapStyle(Qt::RoundCap);
                QPainterPath path(a);
                path.lineTo(b);
                painter.setPen(QPen(Appearance::colour(style.outline), 0));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(stroker.createStroke(path));
            }
        } else if (pad.drill > 0) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(Appearance::colour(style.canvas));
            painter.drawEllipse(QPointF(toMm(pad.offset.x), toMm(pad.offset.y)), toMm(pad.drill) / 2, toMm(pad.drill) / 2);
            if (pad.type == PadType::Mechanical) {
                painter.setPen(QPen(Appearance::colour(style.outline), 0));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(QPointF(toMm(pad.offset.x), toMm(pad.offset.y)), toMm(pad.drill) / 2, toMm(pad.drill) / 2);
            }
        }
        if (m_items.count(static_cast<int>(i))) {
            painter.setPen(QPen(Qt::white, 0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(QRectF(QPointF(shape.min().x / 1e6, shape.min().y / 1e6), QPointF(shape.max().x / 1e6, shape.max().y / 1e6)).adjusted(-0.08, -0.08, 0.08, 0.08));
            // The corners of a polygon pad as handles to pull.
            if (pad.shape == PadShape::Polygon && pad.outline.size() >= 3) {
                const double half = 4.0 / m_scale;
                painter.setBrush(QColor(0x4c, 0xc2, 0xff));
                for (Point corner : ctrleda::core::padCorners(m_footprint, pad, 0)) {
                    painter.drawRect(QRectF(QPointF(toMm(corner.x) - half, toMm(corner.y) - half), QSizeF(2 * half, 2 * half)));
                }
                painter.setBrush(Qt::NoBrush);
            }
        }
    }
    painter.restore();
    painter.setFont(Appearance::font(static_cast<int>(std::clamp(m_scale * 0.5, 8.0, 15.0))));
    painter.setPen(Appearance::colour(style.boardText));
    for (const Pad& pad : m_footprint.pads) {
        const QPointF at = toScreen(pad.offset);
        painter.drawText(QRectF(at.x() - 40, at.y() - 10, 80, 20), Qt::AlignCenter, QString::fromStdString(pad.name));
    }
    paintTool(painter);
}

// One pin with its number and its name, as the schematic draws it. The names are as large as there, so that what fits
// the body here fits it on the sheet.
void PartCanvas::paintPin(QPainter& painter, const SymbolPin& pin, bool selected) const {
    const ctrleda::io::DrawingStyle& style = Appearance::style();
    const double pinLine = std::max(1.0, (style.pinWidth > 0 ? style.pinWidth : style.symbolWidth) * m_scale);
    QFont nameFont = Appearance::font(9);
    nameFont.setPixelSize(static_cast<int>(std::lround(std::max(6.0, style.pinNameSize * m_scale))));
    painter.setFont(nameFont);
    const double nameIn = std::max(2.0, static_cast<double>(m_symbol.pinNameOffset) / 1e6 * m_scale);   // into the body
    const QPointF from = toScreen(pin.at), to = toScreen(pinInner(pin));
    QColor colour = selected ? kAccent : Appearance::colour(style.pin);
    if (pin.hidden) {
        colour.setAlpha(110);
    }
    painter.setPen(QPen(colour, selected ? pinLine + 1.5 : pinLine, Qt::SolidLine, Qt::FlatCap));
    painter.drawLine(from, to);
    // An unseen pin is a faint line only (its number and name come with it when it is picked): those
    // stacked on a drawn pin (extra grounds, a thermal pad) would write their numbers over its own.
    if (pin.hidden && !selected) return;
    const QColor numberColour = Appearance::colour(style.pinNumber);
    const QColor nameColour = Appearance::colour(ctrleda::io::DrawingStyle::orElse(style.pinName, style.text));
    // The number sits on the pin line, the name inside the body; on a pin that stands both are written upwards.
    const QString number = QString::fromStdString(pin.number), name = QString::fromStdString(pin.name);
    // Each moved from its usual place by its own shift, as the schematic draws it.
    const QPointF nameBy = QPointF(static_cast<double>(pin.nameShift.x), -static_cast<double>(pin.nameShift.y)) / 1e6 * m_scale;
    const QPointF numberBy = QPointF(static_cast<double>(pin.numberShift.x), -static_cast<double>(pin.numberShift.y)) / 1e6 * m_scale;
    const QPointF middle = (from + to) / 2 + numberBy;
    const bool stands = std::abs(from.x() - to.x()) < 0.5;
    // The number is as large as the schematic writes it and sits just above its own pin line, so
    // that on close pins it is not taken for the number of the pin above.
    const double numberPixels = std::max(6.0, style.pinNumberSize * m_scale);
    const double gap = 0.25 * m_scale;
    QFont numberFont = painter.font();
    numberFont.setPixelSize(static_cast<int>(std::lround(numberPixels)));
    if (stands) {
        const bool down = to.y() > from.y();      // the body is below the joint
        painter.save();
        painter.translate(middle.x() - gap, middle.y());
        painter.rotate(-90);
        painter.setPen(numberColour);
        painter.setFont(numberFont);
        painter.drawText(QRectF(-100, -numberPixels * 1.3, 200, numberPixels * 1.3), Qt::AlignHCenter | Qt::AlignBottom, number);
        painter.restore();
        painter.save();
        painter.translate(to.x() + nameBy.x(), to.y() + (down ? nameIn : -nameIn) + nameBy.y());
        painter.rotate(-90);
        painter.setPen(nameColour);
        const double tall = nameFont.pixelSize() * 1.4;
        painter.drawText(QRectF(down ? -100000 : 0, -tall / 2, 100000, tall), (down ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter, name);
        painter.restore();
    } else {
        const bool right = to.x() > from.x();     // the body is to the right of the joint
        painter.setPen(numberColour);
        const QFont before = painter.font();
        painter.setFont(numberFont);
        painter.drawText(QRectF(middle.x() - 100, middle.y() - gap - numberPixels * 1.3, 200, numberPixels * 1.3), Qt::AlignHCenter | Qt::AlignBottom, number);
        painter.setFont(before);
        painter.setPen(nameColour);
        const double tall = nameFont.pixelSize() * 1.4;
        painter.drawText(QRectF(right ? to.x() + nameIn + nameBy.x() : to.x() - nameIn - 100000 + nameBy.x(), to.y() - tall / 2 + nameBy.y(), 100000, tall),
                         (right ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter, name);
    }
}

// What the tool in hand is about to put down, up to the cursor, and the frame that selects.
void PartCanvas::paintTool(QPainter& painter) const {
    if (m_band) {
        painter.setPen(QPen(kAccent, 1, m_bandTo.x() >= m_from.x() ? Qt::SolidLine : Qt::DashLine));
        QColor inside = kAccent;
        inside.setAlpha(30);
        painter.setBrush(inside);
        painter.drawRect(QRectF(QPointF(m_from), QPointF(m_bandTo)).normalized());
    }
    if (m_draw == Draw::Pin && m_pointerIn) {
        if (m_symbolMode) {
            SymbolPin pin = m_ghostPin;
            pin.at = m_drawTo;
            paintPin(painter, pin, true);
        } else {
            Pad pad = m_ghostPad;
            pad.offset = m_drawTo;
            QPolygonF outline;
            for (Point p : ctrleda::core::padCorners(m_footprint, pad, 0)) outline << toScreen(p);
            QColor colour = kAccent;
            colour.setAlpha(150);
            painter.setPen(QPen(kAccent, 1));
            painter.setBrush(colour);
            painter.drawPolygon(outline);
            painter.setPen(Qt::white);
            painter.drawText(QRectF(toScreen(pad.offset) - QPointF(40, 10), QSizeF(80, 20)), Qt::AlignCenter, QString::fromStdString(pad.name));
        }
    }
    if (m_draw == Draw::None || m_draw == Draw::Pin || !m_drawStarted) return;
    painter.setPen(QPen(QColor(255, 157, 60), 1.5, Qt::DashLine));
    painter.setBrush(Qt::NoBrush);
    const QPointF from = toScreen(m_drawFrom), to = toScreen(m_drawTo);
    if (m_draw == Draw::Line) painter.drawLine(from, to);
    else if (m_draw == Draw::Rectangle) painter.drawRect(QRectF(from, to).normalized());
    else if (m_draw == Draw::Polygon) {
        QPolygonF shape;
        for (Point corner : m_corners) shape << toScreen(corner);
        shape << to;
        painter.drawPolyline(shape);
    } else if (m_draw == Draw::Arc) {
        if (!m_arcHasEnd) {
            painter.drawLine(from, to);
        } else {
            const Coord bow = ctrleda::core::arcBow(m_drawFrom, m_arcEnd, m_drawTo);
            QPolygonF curve;
            for (Point p : ctrleda::core::arcPoints(m_drawFrom, m_arcEnd, bow)) curve << toScreen(p);
            bow != 0 ? painter.drawPolyline(curve) : painter.drawLine(from, toScreen(m_arcEnd));
        }
    } else {
        const double radius = std::hypot(to.x() - from.x(), to.y() - from.y());
        painter.drawEllipse(from, radius, radius);
    }
}
