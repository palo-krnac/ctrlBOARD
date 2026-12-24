#include "BoardSetup.h"
#include "LengthBox.h"

#include <algorithm>
#include <tuple>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "ctrlboard/drc/Drc.h"

using namespace ctrlboard::core;

namespace {

// A length of a net class in a cell: empty or 0 means "as the board rules".
QString cellLength(Coord value) { return value > 0 ? QString::number(toMm(value), 'g', 6) : QString(); }

Coord lengthIn(const QTableWidget* table, int row, int column) {
    const QTableWidgetItem* item = table->item(row, column);
    bool ok = false;
    const double mm = item ? item->text().trimmed().replace(',', '.').toDouble(&ok) : 0;
    return ok && mm > 0 ? fromMm(mm) : 0;
}

}  // namespace

BoardSetup::BoardSetup(const Board& board, QWidget* parent)
    : QDialog(parent), m_before(board.rules), m_stackBefore(board.stackup), m_copperLayers(board.copperLayers), m_thickness(board.thickness) {
    setWindowTitle(tr("Board Setup"));
    resize(1020, 700);   // MainWindow keeps it on a smaller screen
    const Rules& rules = board.rules;
    auto* outer = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    outer->addWidget(tabs, 1);
    // Every page scrolls, so the window fits a small screen however much a page holds.
    const auto scrolled = [tabs](QWidget* page) {
        auto* scroll = new QScrollArea(tabs);
        scroll->setWidget(page);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        return scroll;
    };

    // ---- rules ------------------------------------------------------------------
    auto* rulesPage = new QWidget(tabs);
    // Two columns: what is drawn and its clearances, and what the manufacturer makes.
    auto* rulesRow = new QHBoxLayout(rulesPage);
    auto* rulesLeft = new QVBoxLayout;
    auto* rulesRight = new QVBoxLayout;
    rulesRow->addLayout(rulesLeft, 1);
    rulesRow->addLayout(rulesRight, 1);
    const auto group = [&](const QString& title) {
        auto* box = new QGroupBox(title, rulesPage);
        (rulesLeft->count() < 2 ? rulesLeft : rulesRight)->addWidget(box);
        return new QFormLayout(box);
    };
    const auto row = [&](QFormLayout* form, const QString& label, const char* name, Coord value, double low) {
        auto* box = new LengthBox(rulesPage);  // shown in the units of View -> Units, read in millimetres
        box->setObjectName(QString::fromLatin1(name));
        box->setRange(low, 20);
        box->setSingleStep(0.05);
        box->setValue(toMm(value));
        form->addRow(label, box);
    };
    QFormLayout* drawing = group(tr("New copper"));
    row(drawing, tr("Track width"), "track_width", rules.trackWidth, 0.05);
    row(drawing, tr("Via diameter"), "via_diameter", rules.viaDiameter, 0.2);
    row(drawing, tr("Via drill"), "via_drill", rules.viaDrill, 0.1);
    row(drawing, tr("Micro via diameter (between neighbouring layers; 0 = none)"), "micro_via_diameter", rules.microViaDiameter, 0);
    row(drawing, tr("Micro via drill"), "micro_via_drill", rules.microViaDrill, 0);
    row(drawing, tr("Narrowed track at tight pads: width (0 = narrowest track)"), "neck_width", rules.neckWidth, 0);
    row(drawing, tr("Narrowed track at tight pads: length at most (0 = 3 mm)"), "neck_length", rules.neckLength, 0);
    QFormLayout* gaps = group(tr("Clearances"));
    row(gaps, tr("Copper to copper"), "clearance", rules.clearance, 0.05);
    row(gaps, tr("Copper to board edge"), "edge_clearance", rules.edgeClearance, 0);
    row(gaps, tr("Copper to hole without copper"), "hole_clearance", rules.holeClearance, 0);
    row(gaps, tr("Silkscreen to pad"), "silk_clearance", rules.silkClearance, 0);
    row(gaps, tr("Between parts (courtyards)"), "courtyard_clearance", rules.courtyardClearance, 0);
    row(gaps, tr("Differential pair: difference in length"), "diff_pair_skew", rules.diffPairSkew, 0);
    row(gaps, tr("Differential pair: gap between its tracks (0 = not checked)"), "diff_pair_gap", rules.diffPairGap, 0);
    row(gaps, tr("Differential pair: length run apart (0 = not checked)"), "diff_pair_uncoupled", rules.diffPairUncoupled, 0);
    QFormLayout* maker = group(tr("What the manufacturer makes"));
    row(maker, tr("Narrowest track"), "min_track_width", rules.minTrackWidth, 0.05);
    row(maker, tr("Smallest via"), "min_via_diameter", rules.minViaDiameter, 0.1);
    row(maker, tr("Smallest via drill"), "min_via_drill", rules.minViaDrill, 0.05);
    row(maker, tr("Smallest pad hole"), "min_hole", rules.minHole, 0.05);
    row(maker, tr("Copper ring around a hole"), "min_annular_ring", rules.minAnnularRing, 0);
    row(maker, tr("Wall between holes"), "hole_to_hole", rules.holeToHole, 0);
    row(maker, tr("Mask opening larger than the pad by"), "mask_expansion", rules.maskExpansion, 0);
    row(maker, tr("Paste opening smaller than the pad by"), "paste_shrink", rules.pasteShrink, 0);
    row(maker, tr("Narrowest strip of solder mask"), "mask_bridge", rules.maskBridge, 0);
    row(maker, tr("Thickness of the paste stencil"), "stencil_thickness", rules.stencilThickness, 0);
    for (const auto& [label, name, value] : {std::tuple<QString, const char*, double>{tr("Paste opening: least area ratio"), "paste_area_ratio", rules.pasteAreaRatio},
                                             std::tuple<QString, const char*, double>{tr("Paste opening: least width over stencil thickness"), "paste_aspect_ratio", rules.pasteAspectRatio}}) {
        auto* box = new QDoubleSpinBox(rulesPage);
        box->setObjectName(QString::fromLatin1(name));
        box->setRange(0.1, 10);
        box->setDecimals(2);
        box->setSingleStep(0.05);
        box->setValue(value);
        maker->addRow(label, box);
    }
    // The limits of a board maker put into the fields above; nothing is kept until OK.
    auto* profile = new QComboBox(rulesPage);
    profile->setObjectName(QStringLiteral("profile"));
    profile->addItem(tr("Limits of a board maker..."));
    for (const RuleProfile& known : ruleProfiles()) {
        profile->addItem(QString::fromStdString(known.name), QString::fromStdString(known.id));
        profile->setItemData(profile->count() - 1, QString::fromStdString(known.note), Qt::ToolTipRole);
    }
    maker->addRow(profile);
    connect(profile, &QComboBox::activated, this, [this, profile](int index) {
        Rules filled;
        const auto read = [&](const char* name, Coord& value) {
            if (const auto* box = findChild<QDoubleSpinBox*>(QString::fromLatin1(name))) value = fromMm(box->value());
        };
        read("track_width", filled.trackWidth);
        read("via_diameter", filled.viaDiameter);
        read("via_drill", filled.viaDrill);
        if (index <= 0 || !applyRuleProfile(filled, profile->itemData(index).toString().toStdString())) return;
        const std::pair<const char*, Coord> values[] = {
            {"track_width", filled.trackWidth}, {"via_diameter", filled.viaDiameter}, {"via_drill", filled.viaDrill},
            {"clearance", filled.clearance}, {"edge_clearance", filled.edgeClearance}, {"hole_clearance", filled.holeClearance},
            {"silk_clearance", filled.silkClearance}, {"min_track_width", filled.minTrackWidth}, {"min_via_diameter", filled.minViaDiameter},
            {"min_via_drill", filled.minViaDrill}, {"min_hole", filled.minHole}, {"min_annular_ring", filled.minAnnularRing},
            {"hole_to_hole", filled.holeToHole}, {"mask_expansion", filled.maskExpansion}};
        for (const auto& [name, value] : values) {
            if (auto* box = findChild<QDoubleSpinBox*>(QString::fromLatin1(name))) box->setValue(toMm(value));
        }
    });
    auto* viasCovered = new QCheckBox(tr("Vias covered by the solder mask"), rulesPage);
    viasCovered->setObjectName(QStringLiteral("vias_covered"));
    viasCovered->setChecked(rules.viasCovered);
    maker->addRow(viasCovered);
    // Blind and buried vias by their copper layers counted from the front: "1-2, 2-3".
    QStringList spans;
    for (const auto& [first, last] : rules.viaSpans) spans << QStringLiteral("%1-%2").arg(first + 1).arg(last + 1);
    auto* viaSpans = new QLineEdit(spans.join(QStringLiteral(", ")), rulesPage);
    viaSpans->setObjectName(QStringLiteral("via_spans"));
    viaSpans->setPlaceholderText(tr("any"));
    viaSpans->setToolTip(tr("The blind and buried vias the maker drills, by copper layers counted from the front: 1-2, 2-3. "
                            "The autorouter uses them besides through vias; the rule check reports a via between other layers. Empty: any."));
    maker->addRow(tr("Blind and buried vias (layers)"), viaSpans);
    tabs->addTab(scrolled(rulesPage), tr("Rules"));

    rulesLeft->addStretch(1);
    rulesRight->addStretch(1);

    // ---- net classes ------------------------------------------------------------
    auto* classesPage = new QWidget(tabs);
    auto* classesLayout = new QVBoxLayout(classesPage);
    auto* note = new QLabel(tr("A net belongs to the first class one of whose names fits it; * stands for any run of letters "
                               "(GND*, +24V, ETH_*). An empty cell means: as the board rules."), classesPage);
    note->setWordWrap(true);
    classesLayout->addWidget(note);
    m_classes = new QTableWidget(0, 9, classesPage);
    m_classes->setHorizontalHeaderLabels({tr("Class"), tr("Nets"), tr("Clearance"), tr("Track width"), tr("Via diameter"), tr("Via drill"), tr("Impedance (Ω)"), tr("Pair impedance (Ω)"), tr("Coplanar gap")});
    m_classes->horizontalHeaderItem(8)->setToolTip(tr("The tracks of the class on the outer layers run between ground poured this far from their edges (a coplanar waveguide). The pours keep exactly this gap to them and the impedance is counted with it."));
    m_classes->horizontalHeaderItem(7)->setToolTip(tr("The differential impedance the pairs of the class should have. The pair tool lays the two tracks with the gap that gives it, and the rule check compares the gap."));
    m_classes->horizontalHeaderItem(6)->setToolTip(tr("The impedance the tracks of the class should have. The rule check compares each track with the build of the board on the page Layers."));
    m_classes->verticalHeader()->setVisible(false);
    m_classes->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_classes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_classes->setSelectionBehavior(QAbstractItemView::SelectRows);
    classesLayout->addWidget(m_classes, 1);
    for (const NetClass& netClass : rules.classes) {
        const int at = m_classes->rowCount();
        m_classes->insertRow(at);
        QStringList nets;
        for (const std::string& pattern : netClass.patterns) {
            nets << QString::fromStdString(pattern);
        }
        m_classes->setItem(at, 0, new QTableWidgetItem(QString::fromStdString(netClass.name)));
        m_classes->setItem(at, 1, new QTableWidgetItem(nets.join(QStringLiteral(", "))));
        m_classes->setItem(at, 2, new QTableWidgetItem(cellLength(netClass.clearance)));
        m_classes->setItem(at, 3, new QTableWidgetItem(cellLength(netClass.trackWidth)));
        m_classes->setItem(at, 4, new QTableWidgetItem(cellLength(netClass.viaDiameter)));
        m_classes->setItem(at, 5, new QTableWidgetItem(cellLength(netClass.viaDrill)));
        m_classes->setItem(at, 6, new QTableWidgetItem(netClass.impedance > 0 ? QString::number(netClass.impedance, 'g', 6) : QString()));
        m_classes->setItem(at, 7, new QTableWidgetItem(netClass.diffImpedance > 0 ? QString::number(netClass.diffImpedance, 'g', 6) : QString()));
        m_classes->setItem(at, 8, new QTableWidgetItem(cellLength(netClass.coplanarGap)));
    }
    auto* classButtons = new QHBoxLayout;
    auto* addButton = new QPushButton(tr("Add Class"), classesPage);
    auto* removeButton = new QPushButton(tr("Remove Class"), classesPage);
    classButtons->addWidget(addButton);
    classButtons->addWidget(removeButton);
    classButtons->addStretch(1);
    // The nets of the board, to see what there is to put into classes.
    QStringList names;
    for (std::size_t net = 1; net < board.nets.size(); ++net) {
        names << QString::fromStdString(board.nets[net].name);
    }
    auto* nets = new QLabel(names.isEmpty() ? QString() : tr("Nets of the board: %1").arg(names.join(QStringLiteral(", "))), classesPage);
    nets->setWordWrap(true);
    nets->setTextInteractionFlags(Qt::TextSelectableByMouse);
    classesLayout->addLayout(classButtons);
    classesLayout->addWidget(nets);
    // Clearances between two sides, as text.
    auto* pairNote = new QLabel(tr("Clearances between nets, one on a line: HV_* : GND = 2.5 (mm). A side is the name of a net, a pattern with * and ?, or a class as @NAME. "
                                   "Such a clearance stands in place of those of the classes, wider or tighter; the first line that fits counts."), classesPage);
    pairNote->setWordWrap(true);
    auto* pairText = new QPlainTextEdit(QString::fromStdString(ctrlboard::core::pairClearanceText(rules.pairClearances)), classesPage);
    pairText->setObjectName(QStringLiteral("pair_clearances"));
    pairText->setMaximumHeight(90);
    classesLayout->addWidget(pairNote);
    classesLayout->addWidget(pairText);
    connect(addButton, &QPushButton::clicked, this, &BoardSetup::addClass);
    connect(removeButton, &QPushButton::clicked, this, [this] {
        if (m_classes->currentRow() >= 0) {
            m_classes->removeRow(m_classes->currentRow());
        }
    });
    tabs->addTab(scrolled(classesPage), tr("Net Classes"));

    // ---- what the check reports ---------------------------------------------------
    auto* checksPage = new QWidget(tabs);
    auto* checksLayout = new QVBoxLayout(checksPage);
    m_checks = new QTableWidget(0, 2, checksPage);
    m_checks->setHorizontalHeaderLabels({tr("Finding"), tr("Counts as")});
    m_checks->verticalHeader()->setVisible(false);
    m_checks->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_checks->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_checks->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_checks->setSelectionMode(QAbstractItemView::NoSelection);
    for (const ctrlboard::drc::CheckType& known : ctrlboard::drc::checkTypes()) {
        const int at = m_checks->rowCount();
        m_checks->insertRow(at);
        auto* meaning = new QTableWidgetItem(tr(known.meaning));
        meaning->setData(Qt::UserRole, QString::fromLatin1(known.type));
        m_checks->setItem(at, 0, meaning);
        auto* weight = new QComboBox(m_checks);
        weight->setObjectName(QStringLiteral("weight_") + QString::fromLatin1(known.type));
        weight->addItems({tr("Error"), tr("Warning"), tr("Ignore")});
        weight->setCurrentIndex(static_cast<int>(ctrlboard::drc::severityOf(board, known.type)));
        m_checks->setCellWidget(at, 1, weight);
    }
    checksLayout->addWidget(m_checks);
    tabs->addTab(scrolled(checksPage), tr("Rule Check"));

    // What each copper layer is for when tracks are routed by themselves.
    auto* layersPage = new QWidget(this);
    auto* layersForm = new QFormLayout(layersPage);
    for (int layer = 0; layer < board.copperLayers; ++layer) {
        auto* use = new QComboBox(layersPage);
        use->setObjectName(QStringLiteral("layer_use_%1").arg(layer));
        use->addItems({tr("Any tracks"), tr("Horizontal tracks"), tr("Vertical tracks"), tr("Power (signals only when there is no other way)")});
        use->setCurrentIndex(layer < static_cast<int>(board.rules.layerUse.size()) ? static_cast<int>(board.rules.layerUse[static_cast<std::size_t>(layer)]) : 0);
        layersForm->addRow(QString::fromStdString(board.layerName(layer)), use);
    }
    layersForm->addRow(new QLabel(tr("The autorouter keeps to this: a track against the direction of its layer costs double,\n"
                                     "so the layers cross each other and block each other less."), layersPage));

    // What the board is built of, from the front to the back.
    m_stack = new QTableWidget(0, 4, layersPage);
    m_stack->setObjectName(QStringLiteral("stackup"));
    m_stack->setHorizontalHeaderLabels({tr("Layer"), tr("Kind"), tr("Thickness (mm)"), tr("Permittivity")});
    m_stack->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_stack->verticalHeader()->hide();
    auto* total = new QLabel(layersPage);
    total->setObjectName(QStringLiteral("stackTotal"));
    auto* usual = new QPushButton(tr("Usual Build"), layersPage);
    usual->setObjectName(QStringLiteral("usualStack"));
    usual->setToolTip(tr("The usual build for this number of layers and this thickness of the board"));
    connect(usual, &QPushButton::clicked, this, &BoardSetup::usualStack);
    const auto sum = [this, total] {
        Coord whole = 0;
        for (int at = 0; at < m_stack->rowCount(); ++at) whole += lengthIn(m_stack, at, 2);
        total->setText(tr("Thickness of the board: %1 mm").arg(QString::number(toMm(whole), 'g', 9)));
    };
    connect(m_stack, &QTableWidget::itemChanged, this, sum);
    showStack(stackupOf(board));
    sum();
    layersForm->addRow(new QLabel(tr("What the board is built of, from the front to the back. The impedance calculator takes it from here."), layersPage));
    layersForm->addRow(m_stack);
    auto* stackRow = new QHBoxLayout;
    stackRow->addWidget(total, 1);
    stackRow->addWidget(usual);
    layersForm->addRow(stackRow);
    tabs->addTab(scrolled(layersPage), tr("Layers"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    outer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        QString problem;
        this->rules(&problem);
        if (problem.isEmpty()) this->stackup(&problem);
        if (problem.isEmpty()) {
            accept();
        } else {
            QMessageBox::warning(this, tr("Board Setup"), problem);
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void BoardSetup::showStack(const std::vector<Board::StackLayer>& stack) {
    const QSignalBlocker quiet(m_stack);
    m_stack->setRowCount(static_cast<int>(stack.size()));
    for (int at = 0; at < m_stack->rowCount(); ++at) {
        const Board::StackLayer& layer = stack[static_cast<std::size_t>(at)];
        auto* name = new QTableWidgetItem(QString::fromStdString(layer.name));
        auto* kind = new QTableWidgetItem(layer.copper ? tr("Copper") : tr("Dielectric"));
        kind->setData(Qt::UserRole, layer.copper);
        kind->setFlags(kind->flags() & ~Qt::ItemIsEditable);
        auto* epsilon = new QTableWidgetItem(layer.copper ? QString() : QString::number(layer.epsilon, 'g', 6));
        if (layer.copper) {
            // The copper layers are those of the board; only what lies between them has a name to give.
            name->setFlags(name->flags() & ~Qt::ItemIsEditable);
            epsilon->setFlags(epsilon->flags() & ~Qt::ItemIsEditable);
        }
        m_stack->setItem(at, 0, name);
        m_stack->setItem(at, 1, kind);
        m_stack->setItem(at, 2, new QTableWidgetItem(QString::number(toMm(layer.thickness), 'g', 9)));
        m_stack->setItem(at, 3, epsilon);
    }
}

void BoardSetup::usualStack() {
    showStack(defaultStackup(m_copperLayers, m_thickness));
    emit m_stack->itemChanged(m_stack->item(0, 0));
}

std::vector<Board::StackLayer> BoardSetup::stackup(QString* problem) const {
    std::vector<Board::StackLayer> stack;
    for (int at = 0; at < m_stack->rowCount(); ++at) {
        Board::StackLayer layer;
        layer.copper = m_stack->item(at, 1)->data(Qt::UserRole).toBool();
        layer.name = m_stack->item(at, 0)->text().trimmed().toStdString();
        layer.thickness = lengthIn(m_stack, at, 2);
        const QString shown = QString::fromStdString(layer.name.empty() ? std::to_string(at + 1) : layer.name);
        if (!layer.copper) {
            bool fine = false;
            const double epsilon = m_stack->item(at, 3)->text().trimmed().replace(',', '.').toDouble(&fine);
            layer.epsilon = fine ? epsilon : 0;
            if (problem && layer.epsilon < 1) *problem = tr("Build of the board: the dielectric %1 needs a permittivity of 1 at least.").arg(shown);
        }
        if (problem && layer.thickness <= 0) *problem = tr("Build of the board: the layer %1 needs a thickness.").arg(shown);
        stack.push_back(layer);
    }
    if (stack == m_stackBefore) return m_stackBefore;
    if (stack == defaultStackup(m_copperLayers, m_thickness)) return {};
    return stack;
}

QDoubleSpinBox* BoardSetup::length(const QString& name) const { return findChild<QDoubleSpinBox*>(name); }

QComboBox* BoardSetup::weightOf(const QString& type) const { return findChild<QComboBox*>(QStringLiteral("weight_") + type); }

void BoardSetup::addClass() {
    const int at = m_classes->rowCount();
    m_classes->insertRow(at);
    m_classes->setItem(at, 0, new QTableWidgetItem(tr("Class %1").arg(at + 1)));
    for (int column = 1; column < m_classes->columnCount(); ++column) {
        m_classes->setItem(at, column, new QTableWidgetItem);
    }
    m_classes->setCurrentCell(at, 0);
}

Rules BoardSetup::rules(QString* problem) const {
    Rules rules = m_before;
    const auto value = [&](const char* name) { return fromMm(length(QString::fromLatin1(name))->value()); };
    rules.trackWidth = value("track_width");
    rules.viaDiameter = value("via_diameter");
    rules.viaDrill = value("via_drill");
    rules.clearance = value("clearance");
    rules.edgeClearance = value("edge_clearance");
    rules.holeClearance = value("hole_clearance");
    rules.silkClearance = value("silk_clearance");
    rules.courtyardClearance = value("courtyard_clearance");
    rules.diffPairSkew = value("diff_pair_skew");
    rules.diffPairGap = value("diff_pair_gap");
    rules.diffPairUncoupled = value("diff_pair_uncoupled");
    rules.neckWidth = value("neck_width");
    rules.neckLength = value("neck_length");
    rules.microViaDiameter = value("micro_via_diameter");
    rules.microViaDrill = value("micro_via_drill");
    if (problem && ((rules.microViaDiameter > 0) != (rules.microViaDrill > 0) || (rules.microViaDrill > 0 && rules.microViaDrill >= rules.microViaDiameter))) {
        *problem = tr("A micro via needs a diameter and a smaller drill, or neither.");
    }
    if (const auto* covered = findChild<QCheckBox*>(QStringLiteral("vias_covered"))) rules.viasCovered = covered->isChecked();
    if (const auto* spans = findChild<QLineEdit*>(QStringLiteral("via_spans"))) {
        rules.viaSpans.clear();
        for (const QString& part : spans->text().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) {
            const QRegularExpressionMatch pair = QRegularExpression(QStringLiteral("^(\\d+)-(\\d+)$")).match(part);
            int first = pair.hasMatch() ? pair.captured(1).toInt() - 1 : -1, last = pair.hasMatch() ? pair.captured(2).toInt() - 1 : -1;
            if (first > last) std::swap(first, last);
            if (first < 0 || last >= m_copperLayers || first == last || (first == 0 && last == m_copperLayers - 1)) {
                if (problem) *problem = tr("Blind and buried vias are pairs of two different copper layers of the board, not both outer ones, like 1-2, 2-3: %1").arg(part);
                continue;
            }
            if (std::find(rules.viaSpans.begin(), rules.viaSpans.end(), std::pair{first, last}) == rules.viaSpans.end()) rules.viaSpans.push_back({first, last});
        }
    }
    rules.minTrackWidth = value("min_track_width");
    rules.minViaDiameter = value("min_via_diameter");
    rules.minViaDrill = value("min_via_drill");
    rules.minHole = value("min_hole");
    rules.minAnnularRing = value("min_annular_ring");
    rules.holeToHole = value("hole_to_hole");
    rules.maskExpansion = value("mask_expansion");
    rules.pasteShrink = value("paste_shrink");
    rules.maskBridge = value("mask_bridge");
    rules.stencilThickness = value("stencil_thickness");
    rules.pasteAreaRatio = length(QStringLiteral("paste_area_ratio"))->value();
    rules.pasteAspectRatio = length(QStringLiteral("paste_aspect_ratio"))->value();
    rules.layerUse.clear();
    for (int layer = 0;; ++layer) {
        const auto* use = findChild<QComboBox*>(QStringLiteral("layer_use_%1").arg(layer));
        if (!use) break;
        rules.layerUse.push_back(static_cast<ctrlboard::core::LayerUse>(use->currentIndex()));
    }
    if (std::all_of(rules.layerUse.begin(), rules.layerUse.end(), [](ctrlboard::core::LayerUse use) { return use == ctrlboard::core::LayerUse::Any; })) rules.layerUse.clear();
    if (problem && rules.viaDrill >= rules.viaDiameter) {
        *problem = tr("The via drill must be smaller than the via diameter.");
    }

    if (const auto* pairText = findChild<QPlainTextEdit*>(QStringLiteral("pair_clearances"))) {
        int badLine = 0;
        if (!ctrlboard::core::parsePairClearances(pairText->toPlainText().toStdString(), rules.pairClearances, nullptr, &badLine) && problem) {
            *problem = tr("Clearances between nets: line %1 cannot be read. Write it like HV_* : GND = 2.5").arg(badLine);
        }
    }
    rules.classes.clear();
    for (int at = 0; at < m_classes->rowCount(); ++at) {
        NetClass netClass;
        netClass.name = m_classes->item(at, 0) ? m_classes->item(at, 0)->text().trimmed().toStdString() : std::string();
        const QString nets = m_classes->item(at, 1) ? m_classes->item(at, 1)->text() : QString();
        for (const QString& pattern : nets.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) {
            netClass.patterns.push_back(pattern.toStdString());
        }
        netClass.clearance = lengthIn(m_classes, at, 2);
        netClass.trackWidth = lengthIn(m_classes, at, 3);
        netClass.viaDiameter = lengthIn(m_classes, at, 4);
        netClass.viaDrill = lengthIn(m_classes, at, 5);
        {
            bool fine = false;
            const double ohms = m_classes->item(at, 6) ? m_classes->item(at, 6)->text().trimmed().replace(',', '.').toDouble(&fine) : 0;
            netClass.impedance = fine && ohms > 0 ? ohms : 0;
            const double pair = m_classes->item(at, 7) ? m_classes->item(at, 7)->text().trimmed().replace(',', '.').toDouble(&fine) : 0;
            netClass.diffImpedance = fine && pair > 0 ? pair : 0;
        }
        netClass.coplanarGap = lengthIn(m_classes, at, 8);
        if (netClass.name.empty()) {
            if (problem) *problem = tr("A class of nets needs a name.");
            continue;
        }
        const Coord diameter = netClass.viaDiameter > 0 ? netClass.viaDiameter : rules.viaDiameter;
        const Coord drill = netClass.viaDrill > 0 ? netClass.viaDrill : rules.viaDrill;
        if (problem && drill >= diameter) {
            *problem = tr("Class %1: the via drill must be smaller than the via diameter.").arg(QString::fromStdString(netClass.name));
        }
        rules.classes.push_back(netClass);
    }

    rules.severity.clear();
    for (const ctrlboard::drc::CheckType& known : ctrlboard::drc::checkTypes()) {
        const QComboBox* weight = weightOf(QString::fromLatin1(known.type));
        const Severity chosen = static_cast<Severity>(weight ? weight->currentIndex() : static_cast<int>(known.severity));
        if (chosen != known.severity) {
            rules.severity[known.type] = chosen;
        }
    }
    return rules;
}
