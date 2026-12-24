#include "PowerWindow.h"
#include "Findings.h"

#include <algorithm>
#include <cmath>
#include <set>

#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "BoardView.h"
#include "Folders.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/PowerMap.h"
#include "ctrlboard/io/View3d.h"

using namespace ctrlboard;
using namespace ctrlboard::core;

namespace {

QString text(const std::string& value) { return QString::fromStdString(value); }
QString figure(double value, int decimals) { return QLocale().toString(value, 'f', decimals); }

// A number as it is typed: with a comma or a point.
double typed(const QTableWidgetItem* item, bool* fine = nullptr) {
    QString said = item ? item->text().trimmed() : QString();
    said.replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = false;
    const double value = said.toDouble(&ok);
    if (fine) *fine = ok;
    return ok ? value : 0;
}

QDoubleSpinBox* box(QWidget* parent, const char* name, double value, double low, double high, int decimals, const QString& unit) {
    auto* spin = new QDoubleSpinBox(parent);
    spin->setObjectName(QString::fromLatin1(name));
    spin->setRange(low, high);
    spin->setDecimals(decimals);
    spin->setSuffix(QLatin1Char(' ') + unit);
    spin->setValue(value);
    return spin;
}

QTableWidget* table(QWidget* parent, const char* name, const QStringList& heads) {
    auto* widget = new QTableWidget(0, static_cast<int>(heads.size()), parent);
    widget->setObjectName(QString::fromLatin1(name));
    widget->setHorizontalHeaderLabels(heads);
    widget->verticalHeader()->hide();
    widget->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    widget->horizontalHeader()->setStretchLastSection(true);
    widget->setSelectionBehavior(QAbstractItemView::SelectRows);
    return widget;
}

QTableWidgetItem* cell(const QString& words, bool editable = false) {
    auto* item = new QTableWidgetItem(words);
    if (!editable) item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    return item;
}

}  // namespace

PowerWindow::PowerWindow(mcp::Session& session, BoardView& view, QWidget* parent) : QDialog(parent), m_session(session), m_view(view) {
    setObjectName(QStringLiteral("powerWindow"));
    setWindowTitle(tr("Currents and Heat"));
    resize(780, 600);
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("powerTabs"));

    // ---- the supplies ----
    auto* supplies = new QWidget(this);
    auto* row = new QHBoxLayout(supplies);
    auto* left = new QVBoxLayout;
    m_rails = new QListWidget(supplies);
    m_rails->setObjectName(QStringLiteral("rails"));
    m_rails->setMaximumWidth(220);
    left->addWidget(m_rails, 1);
    auto* find = new QPushButton(tr("Find the Supplies"), supplies);
    find->setObjectName(QStringLiteral("findRails"));
    find->setToolTip(tr("By the names of the nets: +5V, 3V3, VBUS, 12V. The currents are for you to fill in."));
    auto* addRail = new QPushButton(tr("Add a Supply"), supplies);
    addRail->setObjectName(QStringLiteral("addRail"));
    auto* removeRail = new QPushButton(tr("Remove the Supply"), supplies);
    removeRail->setObjectName(QStringLiteral("removeRail"));
    for (QPushButton* button : {find, addRail, removeRail}) left->addWidget(button);
    row->addLayout(left);
    m_railPage = new QWidget(supplies);
    auto* page = new QVBoxLayout(m_railPage);
    page->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    m_net = new QComboBox(m_railPage);
    m_net->setObjectName(QStringLiteral("railNet"));
    m_voltage = box(m_railPage, "railVoltage", 3.3, 0, 100000, 3, QStringLiteral("V"));
    m_return = new QComboBox(m_railPage);
    m_return->setObjectName(QStringLiteral("railReturn"));
    m_sources = new QLineEdit(m_railPage);
    m_sources->setObjectName(QStringLiteral("railSources"));
    m_sources->setPlaceholderText(tr("for example J1, or U2.5 for one pad"));
    form->addRow(tr("Net"), m_net);
    form->addRow(tr("Voltage"), m_voltage);
    form->addRow(tr("The current comes from"), m_sources);
    form->addRow(tr("It goes back by"), m_return);
    page->addLayout(form);
    m_loads = table(m_railPage, "railLoads", {tr("Part or pad"), tr("Current (A)"), tr("What it is")});
    page->addWidget(m_loads, 1);
    auto* loadButtons = new QHBoxLayout;
    auto* allParts = new QPushButton(tr("Add the Parts of the Net"), m_railPage);
    allParts->setObjectName(QStringLiteral("allLoads"));
    auto* oneLoad = new QPushButton(tr("Add a Row"), m_railPage);
    oneLoad->setObjectName(QStringLiteral("addLoad"));
    auto* dropLoad = new QPushButton(tr("Remove the Row"), m_railPage);
    dropLoad->setObjectName(QStringLiteral("removeLoad"));
    for (QPushButton* button : {allParts, oneLoad, dropLoad}) loadButtons->addWidget(button);
    page->addLayout(loadButtons);
    row->addWidget(m_railPage, 1);
    m_tabs->addTab(supplies, tr("Supplies"));

    // ---- the heat of the parts ----
    auto* warm = new QWidget(this);
    auto* warmColumn = new QVBoxLayout(warm);
    auto* air = new QFormLayout;
    m_ambient = box(warm, "ambient", 25, -60, 200, 1, QStringLiteral("°C"));
    m_air = box(warm, "airSpeed", 0, 0, 50, 1, QStringLiteral("m/s"));
    m_air->setSpecialValueText(tr("still air"));
    air->addRow(tr("Air around the board (in a closed box, inside it)"), m_ambient);
    air->addRow(tr("Air moved by a fan"), m_air);
    warmColumn->addLayout(air);
    m_heat = table(warm, "partHeat", {tr("Part"), tr("Heat (W)"), tr("Junction to board (K/W)"), tr("Highest allowed (°C)"), tr("What it is")});
    warmColumn->addWidget(m_heat, 1);
    auto* warmButtons = new QHBoxLayout;
    m_heatPart = new QComboBox(warm);
    m_heatPart->setObjectName(QStringLiteral("heatPart"));
    m_heatPart->setEditable(true);
    m_heatPart->setInsertPolicy(QComboBox::NoInsert);
    auto* addHeat = new QPushButton(tr("Add the Part"), warm);
    addHeat->setObjectName(QStringLiteral("addHeat"));
    auto* dropHeat = new QPushButton(tr("Forget What Was Typed"), warm);
    dropHeat->setObjectName(QStringLiteral("removeHeat"));
    warmButtons->addWidget(m_heatPart, 1);
    warmButtons->addWidget(addHeat);
    warmButtons->addWidget(dropHeat);
    warmColumn->addLayout(warmButtons);
    auto* note = new QLabel(tr("In grey what follows from the supplies: a part turns all it draws into heat, a regulator what it does not pass on. Type over it for a part "
                               "that gives its power elsewhere, such as a motor driver."), warm);
    note->setWordWrap(true);
    warmColumn->addWidget(note);
    m_tabs->addTab(warm, tr("Heat"));

    // ---- what came out ----
    auto* results = new QWidget(this);
    auto* resultColumn = new QVBoxLayout(results);
    auto* shown = new QHBoxLayout;
    m_viewKind = new QComboBox(results);
    m_viewKind->setObjectName(QStringLiteral("mapKind"));
    m_viewKind->addItems({tr("Voltage lost"), tr("Current density"), tr("Temperature"), tr("Nothing over the board")});
    m_viewNet = new QComboBox(results);
    m_viewNet->setObjectName(QStringLiteral("mapNet"));
    m_viewLayer = new QComboBox(results);
    m_viewLayer->setObjectName(QStringLiteral("mapLayer"));
    shown->addWidget(new QLabel(tr("Over the board"), results));
    shown->addWidget(m_viewKind);
    shown->addWidget(m_viewNet, 1);
    shown->addWidget(m_viewLayer, 1);
    resultColumn->addLayout(shown);
    auto* resultTabs = new QTabWidget(results);
    m_findings = table(results, "powerFindings", {tr("What to look at"), tr("Net")});
    m_findings->horizontalHeader()->setStretchLastSection(false);
    m_findings->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_findings->setWordWrap(true);
    m_arrives = table(results, "powerLoads", {tr("Load"), tr("Supply"), tr("Current (A)"), tr("Voltage at it (V)"), tr("Lost there (mV)"), tr("Lost back (mV)")});
    m_parts = table(results, "powerParts", {tr("Part"), tr("Heat (W)"), tr("Board under it (°C)"), tr("Junction (°C)")});
    resultTabs->addTab(m_findings, tr("Findings"));
    resultTabs->addTab(m_arrives, tr("Loads"));
    resultTabs->addTab(m_parts, tr("Parts"));
    resultColumn->addWidget(resultTabs, 1);
    auto* limits = new QHBoxLayout;
    m_drop = box(results, "maxDrop", 3, 0.01, 100, 2, QStringLiteral("%"));
    m_rise = box(results, "maxRise", 20, 1, 200, 0, QStringLiteral("K"));
    limits->addWidget(new QLabel(tr("Report voltage lost over"), results));
    limits->addWidget(m_drop);
    limits->addWidget(new QLabel(tr("and tracks and vias warmer by"), results));
    limits->addWidget(m_rise);
    limits->addStretch(1);
    resultColumn->addLayout(limits);
    m_tabs->addTab(results, tr("Results"));

    auto* column = new QVBoxLayout(this);
    column->addWidget(m_tabs, 1);
    m_state = new QLabel(this);
    m_state->setObjectName(QStringLiteral("powerState"));
    m_state->setWordWrap(true);
    column->addWidget(m_state);
    auto* buttons = new QHBoxLayout;
    auto* work = new QPushButton(tr("Calculate"), this);
    work->setObjectName(QStringLiteral("calculate"));
    work->setDefault(true);
    m_save = new QPushButton(tr("Save the Result..."), this);
    m_save->setObjectName(QStringLiteral("savePower"));
    m_save->setEnabled(false);
    auto* close = new QPushButton(tr("Close"), this);
    buttons->addWidget(work);
    buttons->addWidget(m_save);
    buttons->addStretch(1);
    buttons->addWidget(close);
    column->addLayout(buttons);

    connect(m_rails, &QListWidget::currentRowChanged, this, [this] { if (!m_filling) showRail(); });
    connect(find, &QPushButton::clicked, this, [this] {
        const std::vector<PowerRail> found = guessRails(m_session.board);
        if (found.empty()) {
            m_state->setText(tr("No net has the name of a supply, or all of them are in the list."));
            return;
        }
        change([&](Board& board) { board.rails.insert(board.rails.end(), found.begin(), found.end()); });
        fillRails();
        m_state->setText(tr("Supplies found: %1. Fill in how much each part draws.").arg(found.size()));
    });
    connect(addRail, &QPushButton::clicked, this, [this] {
        PowerRail rail;
        // The first net without a rail that has the most pads.
        std::map<int, int> pads;
        for (const Footprint& footprint : m_session.board.footprints) for (const Pad& pad : footprint.pads) if (pad.net > 0) ++pads[pad.net];
        int best = 0;
        for (const auto& [net, count] : pads) {
            const std::string& name = m_session.board.nets[static_cast<std::size_t>(net)].name;
            const bool had = std::any_of(m_session.board.rails.begin(), m_session.board.rails.end(), [&](const PowerRail& r) { return r.net == name || r.returnNet == name; });
            if (!had && name.find("GND") == std::string::npos && (best == 0 || count > pads[best])) best = net;
        }
        if (best == 0) return;
        rail.net = m_session.board.nets[static_cast<std::size_t>(best)].name;
        if (const double volts = voltageOfName(rail.net); volts > 0) rail.voltage = volts;
        if (m_session.board.findNet("GND") <= 0) rail.returnNet.clear();
        change([&](Board& board) { board.rails.push_back(rail); });
        fillRails();
        m_rails->setCurrentRow(m_rails->count() - 1);
    });
    connect(removeRail, &QPushButton::clicked, this, [this] {
        const int at = m_rails->currentRow();
        if (at < 0 || at >= static_cast<int>(m_session.board.rails.size())) return;
        change([at](Board& board) { board.rails.erase(board.rails.begin() + at); });
        fillRails();
    });
    for (QComboBox* combo : {m_net, m_return}) connect(combo, &QComboBox::activated, this, [this] { keepRail(); });
    connect(m_voltage, &QDoubleSpinBox::editingFinished, this, [this] { keepRail(); });
    connect(m_sources, &QLineEdit::editingFinished, this, [this] { keepRail(); });
    connect(m_loads, &QTableWidget::itemChanged, this, [this] { if (!m_filling) keepRail(); });
    connect(allParts, &QPushButton::clicked, this, [this] {
        const int at = m_rails->currentRow();
        if (at < 0 || at >= static_cast<int>(m_session.board.rails.size())) return;
        const PowerRail& rail = m_session.board.rails[static_cast<std::size_t>(at)];
        const int net = m_session.board.findNet(rail.net);
        std::vector<PowerRail::Load> more;
        for (const Footprint& footprint : m_session.board.footprints) {
            const bool on = std::any_of(footprint.pads.begin(), footprint.pads.end(), [&](const Pad& pad) { return pad.net == net; });
            const auto same = [&](const std::string& there) { return there == footprint.reference || there.rfind(footprint.reference + ".", 0) == 0; };
            // A capacitor takes no steady current.
            if (!on || footprint.reference.rfind("C", 0) == 0 || std::any_of(rail.sources.begin(), rail.sources.end(), same) ||
                std::any_of(rail.loads.begin(), rail.loads.end(), [&](const PowerRail::Load& load) { return same(load.at); })) continue;
            more.push_back({footprint.reference, 0});
        }
        if (more.empty()) return;
        change([&](Board& board) { std::vector<PowerRail::Load>& loads = board.rails[static_cast<std::size_t>(at)].loads; loads.insert(loads.end(), more.begin(), more.end()); });
        showRail();
    });
    connect(oneLoad, &QPushButton::clicked, this, [this] {
        m_filling = true;
        const int at = m_loads->rowCount();
        m_loads->insertRow(at);
        m_loads->setItem(at, 0, cell(QString(), true));
        m_loads->setItem(at, 1, cell(QStringLiteral("0"), true));
        m_loads->setItem(at, 2, cell(QString()));
        m_filling = false;
        m_loads->setCurrentCell(at, 0);
        m_loads->editItem(m_loads->item(at, 0));
    });
    connect(dropLoad, &QPushButton::clicked, this, [this] {
        if (m_loads->currentRow() < 0) return;
        m_loads->removeRow(m_loads->currentRow());
        keepRail();
    });

    for (QDoubleSpinBox* spin : {m_ambient, m_air}) connect(spin, &QDoubleSpinBox::editingFinished, this, [this] { keepHeat(); });
    connect(m_heat, &QTableWidget::itemChanged, this, [this] { if (!m_filling) keepHeat(); });
    connect(addHeat, &QPushButton::clicked, this, [this] {
        const std::string reference = m_heatPart->currentText().trimmed().toStdString();
        if (m_session.board.findFootprint(reference) < 0 || m_session.board.partHeat.count(reference)) return;
        const std::map<std::string, double> drawn = wattsByRails(m_session.board);
        const auto known = drawn.find(reference);
        change([&](Board& board) { board.partHeat[reference] = {known != drawn.end() ? known->second : 0, 0, 0}; });
        fillHeat();
        for (int r = 0; r < m_heat->rowCount(); ++r) if (m_heat->item(r, 0)->text().toStdString() == reference) m_heat->setCurrentCell(r, 1);
    });
    connect(dropHeat, &QPushButton::clicked, this, [this] {
        if (m_heat->currentRow() < 0) return;
        const std::string reference = m_heat->item(m_heat->currentRow(), 0)->text().toStdString();
        if (!m_session.board.partHeat.count(reference)) return;
        change([&](Board& board) { board.partHeat.erase(reference); });
        fillHeat();
    });

    connect(work, &QPushButton::clicked, this, [this] { calculate(); });
    for (QDoubleSpinBox* spin : {m_drop, m_rise}) connect(spin, &QDoubleSpinBox::editingFinished, this, [this] { if (m_report) calculate(); });
    for (QComboBox* combo : {m_viewKind, m_viewNet, m_viewLayer}) connect(combo, &QComboBox::currentIndexChanged, this, [this] { if (!m_filling) showMap(); });
    connect(m_findings, &QTableWidget::cellClicked, this, [this](int at, int) {
        const QTableWidgetItem* item = m_findings->item(at, 0);
        const std::size_t which = static_cast<std::size_t>(item ? item->data(Qt::UserRole).toInt() : 0);
        if (!m_report || which >= m_report->findings.size()) return;
        const PowerFinding& finding = m_report->findings[which];
        if (finding.kind == PowerFinding::Kind::Hot) m_viewKind->setCurrentIndex(2);
        else if (finding.kind == PowerFinding::Kind::Drop) m_viewKind->setCurrentIndex(0);
        else if (finding.kind == PowerFinding::Kind::Track || finding.kind == PowerFinding::Kind::Via) m_viewKind->setCurrentIndex(1);
        else return;
        m_view.zoomTo(finding.at);
    });
    connect(m_save, &QPushButton::clicked, this, [this] {
        if (!m_report) return;
        QString kind;
        const QString csv = tr("Table (*.csv)"), png = tr("Picture (*.png)");
        QString path = QFileDialog::getSaveFileName(this, tr("Save the Result"), inLastFolder(text(m_session.board.name) + QStringLiteral("-power")), csv + QStringLiteral(";;") + png, &kind);
        if (path.isEmpty()) return;
        const bool picture = kind == png || path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive);
        if (QFileInfo(path).suffix().isEmpty()) path += picture ? QStringLiteral(".png") : QStringLiteral(".csv");
        try {
            if (picture) {
                const io::PowerView what = static_cast<io::PowerView>(std::min(2, m_viewKind->currentIndex()));
                io::writeTextFile(path.toStdString(), io::encodePng(io::powerPicture(m_session.board, io::powerMap(m_session.board, *m_report, what, m_viewNet->currentData().toString().toStdString(), m_viewLayer->currentData().toInt()), 1600)));
            } else {
                io::writeTextFile(path.toStdString(), io::powerCsv(m_session.board, *m_report));
            }
            QSettings().setValue(QStringLiteral("folders/last"), QFileInfo(path).absolutePath());
            m_state->setText(tr("Saved to %1").arg(QDir::toNativeSeparators(path)));
        } catch (const std::exception& error) {
            QMessageBox::warning(this, windowTitle(), findings::inLanguage(error.what()));
        }
    });
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    fillRails();
    fillHeat();
}

// The copper and where the parts are: what a result depends on besides what is typed here.
std::uint64_t PowerWindow::shapeOfCopper() const {
    std::uint64_t sum = 1469598103934665603ull;
    const auto take = [&](std::int64_t value) { sum = (sum ^ static_cast<std::uint64_t>(value)) * 1099511628211ull; };
    const auto word = [&](const std::string& value) { for (char c : value) take(c); take(-1); };
    const auto number = [&](double value) { take(static_cast<std::int64_t>(std::llround(value * 1e6))); };
    const Board& board = m_session.board;
    take(board.copperLayers), take(board.thickness);
    for (const Board::StackLayer& layer : board.stackup) take(layer.thickness);
    for (Point p : board.outline) take(p.x), take(p.y);
    for (const auto& cutout : board.cutouts) for (Point p : cutout) take(p.x), take(p.y);
    for (const Track& t : board.tracks) take(t.net), take(t.layer), take(t.a.x), take(t.a.y), take(t.b.x), take(t.b.y), take(t.width), take(t.bow);
    for (const Via& v : board.vias) take(v.net), take(v.position.x), take(v.position.y), take(v.diameter), take(v.drill), take(v.from), take(v.to);
    for (const Footprint& f : board.footprints) {
        word(f.reference), take(f.position.x), take(f.position.y), number(f.rotation), take(f.side == Side::Front);
        for (const Pad& p : f.pads) take(p.net), take(p.offset.x), take(p.offset.y), take(p.width), take(p.height);
    }
    for (const Zone& z : board.zones) {
        take(z.net), take(z.layer);
        for (const auto& ring : z.filled) for (Point p : ring) take(p.x), take(p.y);
        for (const auto& [a, b] : z.fill) take(a.x), take(a.y), take(b.x), take(b.y);
    }
    for (const PowerRail& rail : board.rails) {
        word(rail.net), word(rail.returnNet), number(rail.voltage);
        for (const std::string& source : rail.sources) word(source);
        for (const PowerRail::Load& load : rail.loads) word(load.at), number(load.amperes);
    }
    for (const auto& [reference, heat] : board.partHeat) word(reference), number(heat.watts), number(heat.thetaJB), number(heat.limit);
    number(board.cooling.ambient), number(board.cooling.airSpeed);
    return sum;
}

void PowerWindow::change(const std::function<void(Board&)>& what) {
    m_session.checkpoint();
    what(m_session.board);
    const bool was = m_filling;
    m_filling = true;   // the tables are what was just typed
    m_session.notify();
    m_filling = was;
}

void PowerWindow::boardChanged() {
    if (m_report && shapeOfCopper() != m_worked) {
        m_report.reset();
        m_save->setEnabled(false);
        m_view.setPowerMap(nullptr);
        fillResults();
        m_state->setText(tr("The board has changed since. Calculate again."));
    }
    if (m_filling || !isVisible()) return;
    fillRails();
    fillHeat();
}

void PowerWindow::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    fillRails();
    fillHeat();
    showMap();
}

void PowerWindow::hideEvent(QHideEvent* event) {
    m_view.setPowerMap(nullptr);
    QDialog::hideEvent(event);
}

void PowerWindow::fillRails() {
    m_filling = true;
    const int at = m_rails->currentRow();
    m_rails->clear();
    for (const PowerRail& rail : m_session.board.rails) m_rails->addItem(QStringLiteral("%1   %2 V").arg(text(rail.net), QLocale().toString(rail.voltage, 'g', 5)));
    if (m_rails->count() > 0) m_rails->setCurrentRow(std::clamp(at, 0, m_rails->count() - 1));
    m_filling = false;
    showRail();
}

void PowerWindow::showRail() {
    const Board& board = m_session.board;
    const int at = m_rails->currentRow();
    const bool on = at >= 0 && at < static_cast<int>(board.rails.size());
    m_railPage->setEnabled(on);
    m_filling = true;
    QStringList nets;
    for (std::size_t n = 1; n < board.nets.size(); ++n) if (!board.nets[n].name.empty()) nets << text(board.nets[n].name);
    std::sort(nets.begin(), nets.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    m_net->clear();
    m_net->addItems(nets);
    m_return->clear();
    m_return->addItem(tr("not worked out"));
    m_return->addItems(nets);
    m_loads->setRowCount(0);
    if (!on) {
        m_sources->clear();
        m_filling = false;
        return;
    }
    const PowerRail& rail = board.rails[static_cast<std::size_t>(at)];
    if (m_net->findText(text(rail.net)) < 0) m_net->addItem(text(rail.net));
    m_net->setCurrentIndex(m_net->findText(text(rail.net)));
    m_return->setCurrentIndex(rail.returnNet.empty() ? 0 : std::max(0, m_return->findText(text(rail.returnNet))));
    m_voltage->setValue(rail.voltage);
    QStringList sources;
    for (const std::string& source : rail.sources) sources << text(source);
    m_sources->setText(sources.join(QStringLiteral(", ")));
    m_loads->setRowCount(static_cast<int>(rail.loads.size()));
    for (std::size_t k = 0; k < rail.loads.size(); ++k) {
        const int r = static_cast<int>(k);
        const std::string& where = rail.loads[k].at;
        int part = board.findFootprint(where);
        if (part < 0) part = board.findFootprint(where.substr(0, where.find('.')));
        m_loads->setItem(r, 0, cell(text(where), true));
        m_loads->setItem(r, 1, cell(QLocale::c().toString(rail.loads[k].amperes, 'g', 6), true));
        m_loads->setItem(r, 2, cell(part >= 0 ? text(board.footprints[static_cast<std::size_t>(part)].value) : tr("no such part")));
    }
    m_filling = false;
}

void PowerWindow::keepRail() {
    const int at = m_rails->currentRow();
    if (m_filling || at < 0 || at >= static_cast<int>(m_session.board.rails.size())) return;
    PowerRail rail = m_session.board.rails[static_cast<std::size_t>(at)];
    const std::string net = m_net->currentText().toStdString();
    if (net != rail.net) {
        // Another net: its name says the voltage, and the places of the old one mean nothing.
        rail = {net, voltageOfName(net) > 0 ? voltageOfName(net) : m_voltage->value(), rail.returnNet, {}, {}};
    } else {
        rail.voltage = m_voltage->value();
        rail.returnNet = m_return->currentIndex() > 0 ? m_return->currentText().toStdString() : std::string();
        rail.sources.clear();
        for (const QString& source : m_sources->text().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts)) rail.sources.push_back(source.toStdString());
        rail.loads.clear();
        for (int r = 0; r < m_loads->rowCount(); ++r) {
            const QString where = m_loads->item(r, 0) ? m_loads->item(r, 0)->text().trimmed() : QString();
            if (!where.isEmpty()) rail.loads.push_back({where.toStdString(), std::max(0.0, typed(m_loads->item(r, 1)))});
        }
    }
    if (rail == m_session.board.rails[static_cast<std::size_t>(at)]) return;
    const bool other = net != m_session.board.rails[static_cast<std::size_t>(at)].net;
    change([&](Board& board) { board.rails[static_cast<std::size_t>(at)] = rail; });
    if (other) {
        fillRails();
    } else {
        m_filling = true;
        m_rails->item(at)->setText(QStringLiteral("%1   %2 V").arg(text(rail.net), QLocale().toString(rail.voltage, 'g', 5)));
        m_filling = false;
    }
    fillHeat();
}

void PowerWindow::fillHeat() {
    const Board& board = m_session.board;
    m_filling = true;
    const int at = m_heat->currentRow(), column = m_heat->currentColumn();
    m_ambient->setValue(board.cooling.ambient);
    m_air->setValue(board.cooling.airSpeed);
    std::map<std::string, double> watts = wattsByRails(board);
    for (const auto& [reference, heat] : board.partHeat) watts[reference] = heat.watts;
    m_heat->setRowCount(static_cast<int>(watts.size()));
    int r = 0;
    for (const auto& [reference, power] : watts) {
        const auto known = board.partHeat.find(reference);
        const bool given = known != board.partHeat.end();
        const int part = board.findFootprint(reference);
        m_heat->setItem(r, 0, cell(text(reference)));
        m_heat->setItem(r, 1, cell(QLocale::c().toString(power, 'g', 5), true));
        m_heat->setItem(r, 2, cell(given && known->second.thetaJB > 0 ? QLocale::c().toString(known->second.thetaJB, 'g', 5) : QString(), true));
        m_heat->setItem(r, 3, cell(given && known->second.limit > 0 ? QLocale::c().toString(known->second.limit, 'g', 5) : QString(), true));
        m_heat->setItem(r, 4, cell(part >= 0 ? text(board.footprints[static_cast<std::size_t>(part)].value) : tr("no such part")));
        if (!given) m_heat->item(r, 1)->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
        ++r;
    }
    if (at >= 0 && at < m_heat->rowCount()) m_heat->setCurrentCell(at, std::max(0, column));
    const QString was = m_heatPart->currentText();
    m_heatPart->clear();
    QStringList parts;
    for (const Footprint& footprint : board.footprints) if (!board.partHeat.count(footprint.reference)) parts << text(footprint.reference);
    parts.sort(Qt::CaseInsensitive);
    m_heatPart->addItems(parts);
    if (const int again = m_heatPart->findText(was); again >= 0) m_heatPart->setCurrentIndex(again);
    m_filling = false;
}

void PowerWindow::keepHeat() {
    if (m_filling) return;
    const std::map<std::string, double> drawn = wattsByRails(m_session.board);
    std::map<std::string, PartHeat> kept = m_session.board.partHeat;
    for (int r = 0; r < m_heat->rowCount(); ++r) {
        const std::string reference = m_heat->item(r, 0)->text().toStdString();
        PartHeat heat{std::max(0.0, typed(m_heat->item(r, 1))), std::max(0.0, typed(m_heat->item(r, 2))), typed(m_heat->item(r, 3))};
        const auto by = drawn.find(reference);
        // A row nothing was typed in stays what the supplies say.
        const bool same = by != drawn.end() && m_heat->item(r, 1)->text() == QLocale::c().toString(by->second, 'g', 5);
        if (same) heat.watts = by->second;
        if (!kept.count(reference) && same && heat.thetaJB == 0 && heat.limit == 0) continue;
        kept[reference] = heat;
    }
    const BoardCooling cooling{m_ambient->value(), m_air->value()};
    if (kept == m_session.board.partHeat && cooling == m_session.board.cooling) return;
    change([&](Board& board) { board.partHeat = kept, board.cooling = cooling; });
    fillHeat();
}

bool PowerWindow::calculate() {
    keepRail();
    keepHeat();
    const Board& board = m_session.board;
    if (board.rails.empty() && board.partHeat.empty()) {
        m_state->setText(tr("Say first which supplies there are and what their parts draw, or how much heat a part gives off."));
        return false;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    PowerLimits limits;
    limits.dropPercent = m_drop->value();
    limits.trackRise = limits.viaRise = m_rise->value();
    m_report = std::make_shared<PowerReport>(analysePower(board, limits));
    QApplication::restoreOverrideCursor();
    m_worked = shapeOfCopper();
    m_save->setEnabled(true);
    fillResults();
    m_tabs->setCurrentIndex(2);
    showMap();
    QStringList said;
    said << (m_report->findings.empty() ? tr("Nothing to look at.") : tr("To look at: %1.").arg(m_report->findings.size()));
    if (!board.rails.empty()) said << tr("The copper loses %1 W.").arg(figure(m_report->copperWatts, 3));
    if (!m_report->heat.celsius.empty()) said << tr("The warmest place of the board has %1 °C.").arg(figure(m_report->heat.hottest, 1));
    said << tr("Direct current and a steady state; an estimate, not a measurement.");
    m_state->setText(said.join(QLatin1Char(' ')));
    return true;
}

void PowerWindow::fillResults() {
    m_filling = true;
    const QString net = m_viewNet->currentData().toString();
    const int layer = std::max(0, m_viewLayer->currentIndex());
    m_viewNet->clear();
    m_viewNet->addItem(tr("All nets"), QString());
    m_viewLayer->clear();
    for (int l = 0; l < m_session.board.copperLayers; ++l) m_viewLayer->addItem(text(m_session.board.layerName(l)), l);
    m_viewLayer->setCurrentIndex(std::min(layer, m_viewLayer->count() - 1));
    for (QTableWidget* widget : {m_findings, m_arrives, m_parts}) widget->setRowCount(0);
    if (m_report) {
        std::set<std::string> nets;
        for (const NetFlow& flow : m_report->flows) if (nets.insert(flow.net).second) m_viewNet->addItem(text(flow.net), text(flow.net));
        if (const int again = m_viewNet->findData(net); again >= 0) m_viewNet->setCurrentIndex(again);
        for (std::size_t k = 0; k < m_report->findings.size() && k < 500; ++k) {
            const PowerFinding& f = m_report->findings[k];
            const QString where = text(f.where), on = text(f.net);
            QString said;
            switch (f.kind) {
                case PowerFinding::Kind::Drop: said = tr("%1 gets %2 V: %3 % is lost in the copper").arg(where, figure(f.volts, 3), figure(f.value, 1)); break;
                case PowerFinding::Kind::Track: said = tr("A track %1 mm wide carries %2 A and warms up by %3 K; %4 mm would do").arg(figure(f.width, 2), figure(f.amperes, 2), figure(std::min(f.value, 9999.0), 0), figure(f.wantedWidth, 2)); break;
                case PowerFinding::Kind::Via: said = tr("A via carries %1 A and warms up by %2 K; %3 of them would do").arg(figure(f.amperes, 2), figure(std::min(f.value, 9999.0), 0), figure(f.wantedWidth, 0)); break;
                case PowerFinding::Kind::Hot: said = tr("%1 gets %2 °C warm, the limit is %3 °C").arg(where, figure(f.value, 0), figure(f.limit, 0)); break;
                case PowerFinding::Kind::Unreached: said = tr("%1 is not joined to a source").arg(where); break;
                case PowerFinding::Kind::Unknown: said = tr("%1 has no pad on this net").arg(where); break;
                case PowerFinding::Kind::NoSource: said = tr("The supply has no source"); break;
                case PowerFinding::Kind::NoReturn: said = tr("The current of %1 has no way back: its source is not on this net").arg(where); break;
            }
            const int r = m_findings->rowCount();
            m_findings->insertRow(r);
            m_findings->setItem(r, 0, cell(said));
            m_findings->item(r, 0)->setData(Qt::UserRole, static_cast<int>(k));
            m_findings->setItem(r, 1, cell(on));
        }
        m_arrives->setRowCount(static_cast<int>(m_report->loads.size()));
        for (std::size_t k = 0; k < m_report->loads.size(); ++k) {
            const PowerReport::Load& load = m_report->loads[k];
            const QStringList words = {text(load.at), text(load.net), figure(load.amperes, 3), figure(load.volts, 3), figure(load.dropSupply * 1000, 1), figure(load.dropReturn * 1000, 1)};
            for (int c = 0; c < words.size(); ++c) m_arrives->setItem(static_cast<int>(k), c, cell(words[c]));
        }
        m_parts->setRowCount(static_cast<int>(m_report->parts.size()));
        for (std::size_t k = 0; k < m_report->parts.size(); ++k) {
            const PowerReport::Part& part = m_report->parts[k];
            const QStringList words = {text(part.reference), figure(part.watts, 3), figure(part.board, 1), part.junction > part.board ? figure(part.junction, 1) : tr("not known")};
            for (int c = 0; c < words.size(); ++c) m_parts->setItem(static_cast<int>(k), c, cell(words[c]));
        }
    }
    m_filling = false;
}

void PowerWindow::showMap() {
    const int kind = m_viewKind->currentIndex();
    m_viewNet->setEnabled(kind < 2);
    m_viewLayer->setEnabled(kind == 2);
    if (!m_report || kind > 2 || !isVisible()) {
        m_view.setPowerMap(nullptr);
        return;
    }
    m_view.setPowerMap(std::make_shared<io::PowerMap>(io::powerMap(m_session.board, *m_report, static_cast<io::PowerView>(kind), m_viewNet->currentData().toString().toStdString(), m_viewLayer->currentData().toInt())));
}
