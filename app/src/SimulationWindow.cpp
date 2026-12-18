#include "Folders.h"
#include "SimulationWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "Theme.h"

using ctrlboard::io::SimAnalysis;
using ctrlboard::io::SimResult;

namespace {

// Colours of the curves, one after the other.
const QColor kCurves[] = {QColor(0x2f, 0x80, 0xed), QColor(0xe0, 0x40, 0x3a), QColor(0x22, 0x9a, 0x4a), QColor(0xd9, 0x8b, 0x1c),
                          QColor(0x8e, 0x4f, 0xd6), QColor(0x18, 0xa5, 0xa5), QColor(0xc2, 0x3b, 0x8c), QColor(0x6b, 0x72, 0x80)};

// A number with an SI prefix: 4.7k, 100n, 2.5m.
QString engineering(double value, const QString& unit = {}) {
    if (value == 0 || !std::isfinite(value)) return QStringLiteral("0") + unit;
    static const char* prefixes[] = {"f", "p", "n", "µ", "m", "", "k", "M", "G"};
    int power = static_cast<int>(std::floor(std::log10(std::abs(value)) / 3));
    power = std::clamp(power, -5, 3);
    const double scaled = value / std::pow(1000.0, power);
    return QString::number(scaled, 'g', 4) + QString::fromUtf8(prefixes[power + 5]) + unit;
}

// Round steps for an axis: 1, 2 or 5 times a power of ten.
double niceStep(double span, int wanted) {
    const double rough = span / std::max(1, wanted);
    const double power = std::pow(10.0, std::floor(std::log10(rough)));
    for (double m : {1.0, 2.0, 5.0, 10.0}) {
        if (m * power >= rough) return m * power;
    }
    return 10 * power;
}

QString unitOf(const std::string& name) {
    if (name == "time") return QStringLiteral("s");
    if (name == "frequency") return QStringLiteral("Hz");
    if (name.rfind("i(", 0) == 0 || name.find("#branch") != std::string::npos) return QStringLiteral("A");
    return QStringLiteral("V");
}

}  // namespace

SimulationPlot::SimulationPlot(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("simulationPlot"));
    setMouseTracking(true);
    setMinimumSize(420, 260);
}

void SimulationPlot::setResult(const SimResult& result) {
    m_result = result;
    update();
}

void SimulationPlot::setPhase(bool phase) {
    m_phase = phase;
    update();
}

std::vector<std::pair<std::vector<double>, std::vector<double>>> SimulationPlot::curves() const {
    std::vector<std::pair<std::vector<double>, std::vector<double>>> all;
    if (m_result.names.size() < 2) return all;
    const std::vector<double>& x = m_result.real[0];
    for (std::size_t v = 1; v < m_result.names.size(); ++v) {
        std::vector<double> y(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) {
            if (m_result.complex) {
                const double re = m_result.real[v][i], im = m_result.imag[v][i];
                y[i] = m_phase ? std::atan2(im, re) * 57.29577951308232 : 20 * std::log10(std::max(1e-30, std::hypot(re, im)));
            } else {
                y[i] = m_result.real[v][i];
            }
        }
        all.push_back({x, y});
    }
    return all;
}

void SimulationPlot::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), Theme::panel());
    const auto all = curves();
    if (all.empty() || all.front().first.size() < 2) {
        painter.setPen(Theme::foreground());
        painter.drawText(rect(), Qt::AlignCenter, tr("Run a simulation to see its curves."));
        return;
    }
    const bool logX = m_result.complex;   // AC: frequency on a log scale
    double x0 = all.front().first.front(), x1 = all.front().first.back();
    if (logX) x0 = std::log10(std::max(1e-30, x0)), x1 = std::log10(std::max(1e-30, x1));
    double y0 = 1e300, y1 = -1e300;
    for (const auto& [xs, ys] : all) {
        for (double y : ys) {
            if (std::isfinite(y)) y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
    }
    if (y1 - y0 < 1e-12) y0 -= 1, y1 += 1;
    const double pad = (y1 - y0) * 0.05;
    y0 -= pad;
    y1 += pad;
    const QRectF area = QRectF(rect()).adjusted(64, 14, -14, -40);
    const auto sx = [&](double x) { return area.left() + (x - x0) / (x1 - x0) * area.width(); };
    const auto sy = [&](double y) { return area.bottom() - (y - y0) / (y1 - y0) * area.height(); };
    QColor grid = Theme::foreground();
    grid.setAlpha(40);
    painter.setFont(QFont(font().family(), 8));
    // The grid and the numbers on the axes.
    const QString yUnit = m_result.complex ? (m_phase ? QStringLiteral("°") : QStringLiteral("dB")) : unitOf(m_result.names.size() > 1 ? m_result.names[1] : std::string());
    const double ys = niceStep(y1 - y0, 6);
    for (double y = std::ceil(y0 / ys) * ys; y <= y1; y += ys) {
        painter.setPen(grid);
        painter.drawLine(QPointF(area.left(), sy(y)), QPointF(area.right(), sy(y)));
        painter.setPen(Theme::foreground());
        painter.drawText(QRectF(0, sy(y) - 8, area.left() - 6, 16), Qt::AlignRight | Qt::AlignVCenter, m_result.complex ? QString::number(y, 'g', 4) + yUnit : engineering(y, yUnit));
    }
    const QString xUnit = unitOf(m_result.names[0]);
    if (logX) {
        for (double decade = std::floor(x0); decade <= x1; decade += 1) {
            for (int m = 1; m < 10; ++m) {
                const double x = decade + std::log10(m);
                if (x < x0 || x > x1) continue;
                painter.setPen(m == 1 ? grid : QColor(grid.red(), grid.green(), grid.blue(), 18));
                painter.drawLine(QPointF(sx(x), area.top()), QPointF(sx(x), area.bottom()));
                if (m == 1) {
                    painter.setPen(Theme::foreground());
                    painter.drawText(QRectF(sx(x) - 40, area.bottom() + 4, 80, 16), Qt::AlignCenter, engineering(std::pow(10.0, x), xUnit));
                }
            }
        }
    } else {
        const double xs = niceStep(x1 - x0, 8);
        for (double x = std::ceil(x0 / xs) * xs; x <= x1 + xs * 1e-9; x += xs) {
            painter.setPen(grid);
            painter.drawLine(QPointF(sx(x), area.top()), QPointF(sx(x), area.bottom()));
            painter.setPen(Theme::foreground());
            painter.drawText(QRectF(sx(x) - 40, area.bottom() + 4, 80, 16), Qt::AlignCenter, engineering(x, xUnit));
        }
    }
    painter.setPen(QPen(Theme::foreground(), 1));
    painter.drawRect(area);
    // The curves.
    painter.save();
    painter.setClipRect(area.adjusted(-1, -1, 1, 1));
    for (std::size_t c = 0; c < all.size(); ++c) {
        QPainterPath path;
        bool started = false;
        for (std::size_t i = 0; i < all[c].first.size(); ++i) {
            double x = all[c].first[i];
            if (logX) x = std::log10(std::max(1e-30, x));
            const double y = all[c].second[i];
            if (!std::isfinite(y)) continue;
            const QPointF p(sx(x), sy(y));
            if (started) path.lineTo(p); else path.moveTo(p), started = true;
        }
        painter.setPen(QPen(kCurves[c % 8], 1.8));
        painter.drawPath(path);
    }
    painter.restore();
    // The names in their colours, under the curves.
    double lx = area.left();
    for (std::size_t c = 0; c < all.size(); ++c) {
        painter.setPen(QPen(kCurves[c % 8], 3));
        painter.drawLine(QPointF(lx, height() - 10), QPointF(lx + 14, height() - 10));
        painter.setPen(Theme::foreground());
        const QString name = QString::fromStdString(m_result.names[c + 1]);
        painter.drawText(QPointF(lx + 18, height() - 6), name);
        lx += 30 + painter.fontMetrics().horizontalAdvance(name);
    }
    // Under the mouse: the values at that x.
    if (m_mouseX >= area.left() && m_mouseX <= area.right()) {
        const double x = x0 + (m_mouseX - area.left()) / area.width() * (x1 - x0);
        painter.setPen(QPen(Theme::foreground(), 1, Qt::DashLine));
        painter.drawLine(QPointF(m_mouseX, area.top()), QPointF(m_mouseX, area.bottom()));
        QStringList lines{engineering(logX ? std::pow(10.0, x) : x, xUnit)};
        for (std::size_t c = 0; c < all.size(); ++c) {
            const auto& xs = all[c].first;
            const double wanted = logX ? std::pow(10.0, x) : x;
            const auto it = std::lower_bound(xs.begin(), xs.end(), wanted);
            const std::size_t i = std::min<std::size_t>(static_cast<std::size_t>(it - xs.begin()), xs.size() - 1);
            const double y = all[c].second[i];
            lines << QString::fromStdString(m_result.names[c + 1]) + QStringLiteral(" = ") +
                         (m_result.complex ? QString::number(y, 'f', 2) + yUnit : engineering(y, yUnit));
        }
        const QString text = lines.join(QLatin1Char('\n'));
        const QRectF box = painter.fontMetrics().boundingRect(QRect(0, 0, 400, 400), 0, text).adjusted(-6, -4, 6, 4);
        QRectF placed = box.translated(m_mouseX + 10, area.top() + 6);
        if (placed.right() > area.right()) placed.moveRight(m_mouseX - 10);
        painter.fillRect(placed, Theme::panel());
        painter.drawRect(placed);
        painter.drawText(placed.adjusted(6, 4, -6, -4), Qt::AlignLeft | Qt::AlignTop, text);
    }
}

void SimulationPlot::mouseMoveEvent(QMouseEvent* event) {
    m_mouseX = static_cast<int>(event->position().x());
    update();
}

void SimulationPlot::leaveEvent(QEvent*) {
    m_mouseX = -1;
    update();
}

SimulationWindow::SimulationWindow(ctrlboard::mcp::Session& session, QWidget* parent) : QDialog(parent), m_session(session) {
    setObjectName(QStringLiteral("simulation"));
    setWindowTitle(tr("Simulation"));
    resize(1000, 640);
    auto* layout = new QHBoxLayout(this);
    auto* split = new QSplitter(this);
    layout->addWidget(split);
    auto* left = new QWidget(split);
    auto* column = new QVBoxLayout(left);
    column->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    m_kind = new QComboBox(left);
    m_kind->setObjectName(QStringLiteral("analysis"));
    m_kind->addItem(tr("Operating point"), static_cast<int>(SimAnalysis::Kind::Op));
    m_kind->addItem(tr("DC sweep"), static_cast<int>(SimAnalysis::Kind::Dc));
    m_kind->addItem(tr("AC (frequency response)"), static_cast<int>(SimAnalysis::Kind::Ac));
    m_kind->addItem(tr("Transient (in time)"), static_cast<int>(SimAnalysis::Kind::Tran));
    form->addRow(tr("Analysis"), m_kind);
    column->addLayout(form);
    m_settings = new QStackedWidget(left);
    const auto field = [&](QFormLayout* where, const QString& label, const char* name, const QString& value, const QString& hint) {
        auto* edit = new QLineEdit(value, left);
        edit->setObjectName(QString::fromLatin1(name));
        edit->setToolTip(hint);
        where->addRow(label, edit);
        return edit;
    };
    const QString numberHint = tr("A number as SPICE writes it: 1u, 10k, 2.2meg, 100n");
    {
        auto* page = new QWidget(m_settings);
        auto* f = new QFormLayout(page);
        f->addRow(new QLabel(tr("The voltages of all nets and the currents of the sources at rest."), page));
        m_settings->addWidget(page);
    }
    {
        auto* page = new QWidget(m_settings);
        auto* f = new QFormLayout(page);
        m_source = new QComboBox(page);
        m_source->setObjectName(QStringLiteral("source"));
        m_source->setEditable(true);
        f->addRow(tr("Source swept"), m_source);
        m_dcStart = field(f, tr("From"), "dcStart", QStringLiteral("0"), numberHint);
        m_dcStop = field(f, tr("To"), "dcStop", QStringLiteral("5"), numberHint);
        m_dcStep = field(f, tr("Step"), "dcStep", QStringLiteral("0.1"), numberHint);
        m_settings->addWidget(page);
    }
    {
        auto* page = new QWidget(m_settings);
        auto* f = new QFormLayout(page);
        m_acStart = field(f, tr("From (Hz)"), "acStart", QStringLiteral("10"), numberHint);
        m_acStop = field(f, tr("To (Hz)"), "acStop", QStringLiteral("1meg"), numberHint);
        m_acPoints = new QSpinBox(page);
        m_acPoints->setObjectName(QStringLiteral("acPoints"));
        m_acPoints->setRange(1, 1000);
        m_acPoints->setValue(20);
        f->addRow(tr("Points per decade"), m_acPoints);
        f->addRow(new QLabel(tr("A source needs an AC size: spice_model \"DC 0 AC 1\"."), page));
        m_settings->addWidget(page);
    }
    {
        auto* page = new QWidget(m_settings);
        auto* f = new QFormLayout(page);
        m_tranStep = field(f, tr("Step (s)"), "tranStep", QStringLiteral("1u"), numberHint);
        m_tranStop = field(f, tr("Up to (s)"), "tranStop", QStringLiteral("1m"), numberHint);
        m_settings->addWidget(page);
    }
    column->addWidget(m_settings);
    connect(m_kind, &QComboBox::currentIndexChanged, m_settings, &QStackedWidget::setCurrentIndex);
    column->addWidget(new QLabel(tr("Nets to look at"), left));
    m_nets = new QListWidget(left);
    m_nets->setObjectName(QStringLiteral("nets"));
    column->addWidget(m_nets, 1);
    m_more = new QLineEdit(left);
    m_more->setObjectName(QStringLiteral("moreProbes"));
    m_more->setPlaceholderText(tr("More, separated by spaces: i(V1) v(A,B)"));
    column->addWidget(m_more);
    auto* programRow = new QHBoxLayout;
    m_program = new QLineEdit(QSettings().value(QStringLiteral("simulation/ngspice"), QString::fromStdString(ctrlboard::io::findNgspice())).toString(), left);
    m_program->setObjectName(QStringLiteral("ngspice"));
    m_program->setPlaceholderText(tr("ngspice was not found"));
    auto* browse = new QPushButton(tr("..."), left);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("ngspice"), m_program->text());
        if (!path.isEmpty()) m_program->setText(path);
    });
    programRow->addWidget(new QLabel(tr("ngspice"), left));
    programRow->addWidget(m_program, 1);
    programRow->addWidget(browse);
    column->addLayout(programRow);
    auto* runButton = new QPushButton(tr("Run"), left);
    runButton->setObjectName(QStringLiteral("run"));
    runButton->setDefault(true);
    connect(runButton, &QPushButton::clicked, this, [this] { run(); });
    column->addWidget(runButton);
    m_status = new QLabel(left);
    m_status->setObjectName(QStringLiteral("status"));
    m_status->setWordWrap(true);
    column->addWidget(m_status);

    auto* right = new QWidget(split);
    auto* resultColumn = new QVBoxLayout(right);
    resultColumn->setContentsMargins(0, 0, 0, 0);
    m_results = new QStackedWidget(right);
    m_plot = new SimulationPlot(m_results);
    m_table = new QTableWidget(0, 2, m_results);
    m_table->setObjectName(QStringLiteral("values"));
    m_table->setHorizontalHeaderLabels({tr("Name"), tr("Value")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->hide();
    m_results->addWidget(m_plot);
    m_results->addWidget(m_table);
    resultColumn->addWidget(m_results, 1);
    auto* under = new QHBoxLayout;
    m_phase = new QCheckBox(tr("Phase instead of gain"), right);
    m_phase->setObjectName(QStringLiteral("phase"));
    m_phase->setVisible(false);
    connect(m_phase, &QCheckBox::toggled, m_plot, &SimulationPlot::setPhase);
    auto* csv = new QPushButton(tr("Save as CSV..."), right);
    csv->setObjectName(QStringLiteral("csv"));
    connect(csv, &QPushButton::clicked, this, [this] {
        if (m_result.names.empty()) return;
        const QString path = QFileDialog::getSaveFileName(this, tr("Save as CSV"), inLastFolder(QStringLiteral("simulation.csv")), tr("CSV (*.csv)"));
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::WriteOnly | QIODevice::Text)) return;
        QTextStream out(&file);
        QStringList head;
        for (const std::string& name : m_result.names) {
            head << QString::fromStdString(name);
            if (m_result.complex) head << QString::fromStdString(name) + QStringLiteral(" imag");
        }
        out << head.join(QLatin1Char(',')) << '\n';
        for (std::size_t i = 0; i < m_result.points(); ++i) {
            QStringList row;
            for (std::size_t v = 0; v < m_result.names.size(); ++v) {
                row << QString::number(m_result.real[v][i], 'g', 12);
                if (m_result.complex) row << QString::number(m_result.imag[v][i], 'g', 12);
            }
            out << row.join(QLatin1Char(',')) << '\n';
        }
    });
    under->addWidget(m_phase);
    under->addStretch(1);
    under->addWidget(csv);
    resultColumn->addLayout(under);
    split->setStretchFactor(1, 1);
    split->setSizes({300, 700});
    refreshNets();
}

void SimulationWindow::refreshNets() {
    QStringList checked;
    for (int i = 0; i < m_nets->count(); ++i) {
        if (m_nets->item(i)->checkState() == Qt::Checked) checked << m_nets->item(i)->text();
    }
    m_nets->clear();
    for (const std::string& node : ctrlboard::io::spiceNodes(m_session.board.schematic)) {
        auto* item = new QListWidgetItem(QString::fromStdString(node), m_nets);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(checked.contains(item->text()) ? Qt::Checked : Qt::Unchecked);
    }
    // The sources to sweep: parts whose reference starts with V or I.
    const QString source = m_source->currentText();
    m_source->clear();
    for (const auto& symbol : ctrlboard::core::flattenSchematic(m_session.board.schematic).symbols) {
        const char first = symbol.reference.empty() ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(symbol.reference.front())));
        if ((first == 'V' || first == 'I') && m_source->findText(QString::fromStdString(symbol.reference)) < 0) m_source->addItem(QString::fromStdString(symbol.reference));
    }
    if (!source.isEmpty()) m_source->setCurrentText(source);
}

SimAnalysis SimulationWindow::analysis() const {
    SimAnalysis analysis;
    analysis.kind = static_cast<SimAnalysis::Kind>(m_kind->currentData().toInt());
    const auto read = [](const QLineEdit* edit) {
        double value = 0;
        ctrlboard::io::spiceNumber(edit->text().toStdString(), value);
        return value;
    };
    switch (analysis.kind) {
        case SimAnalysis::Kind::Dc:
            analysis.source = m_source->currentText().trimmed().toStdString();
            analysis.start = read(m_dcStart);
            analysis.stop = read(m_dcStop);
            analysis.step = read(m_dcStep);
            break;
        case SimAnalysis::Kind::Ac:
            analysis.start = read(m_acStart);
            analysis.stop = read(m_acStop);
            analysis.points = m_acPoints->value();
            break;
        case SimAnalysis::Kind::Tran:
            analysis.step = read(m_tranStep);
            analysis.stop = read(m_tranStop);
            break;
        default: break;
    }
    return analysis;
}

std::vector<std::string> SimulationWindow::probes() const {
    std::vector<std::string> probes;
    for (int i = 0; i < m_nets->count(); ++i) {
        if (m_nets->item(i)->checkState() == Qt::Checked) probes.push_back(m_nets->item(i)->text().toStdString());
    }
    for (const QString& more : m_more->text().split(QLatin1Char(' '), Qt::SkipEmptyParts)) probes.push_back(more.toStdString());
    return probes;
}

bool SimulationWindow::run() {
    const SimAnalysis wanted = analysis();
    // What is set must make sense before ngspice is asked.
    QString wrong;
    if (wanted.kind == SimAnalysis::Kind::Dc && (wanted.source.empty() || wanted.step == 0)) wrong = tr("A DC sweep needs a source and a step.");
    if (wanted.kind == SimAnalysis::Kind::Ac && (wanted.start <= 0 || wanted.stop <= wanted.start)) wrong = tr("The frequencies must go up from more than 0.");
    if (wanted.kind == SimAnalysis::Kind::Tran && (wanted.step <= 0 || wanted.stop <= wanted.step)) wrong = tr("The time must be longer than the step.");
    if (!wrong.isEmpty()) {
        m_status->setText(wrong);
        return false;
    }
    QSettings().setValue(QStringLiteral("simulation/ngspice"), m_program->text());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_result = ctrlboard::io::runSimulation(m_session.board.schematic, wanted, wanted.kind == SimAnalysis::Kind::Op ? std::vector<std::string>{} : probes(),
                                            m_program->text().trimmed().toStdString(), m_session.board.name);
    QApplication::restoreOverrideCursor();
    if (!m_result.error.empty()) {
        // The lines of ngspice that tell what went wrong.
        QStringList said;
        for (const QString& line : QString::fromStdString(m_result.log).split(QLatin1Char('\n'))) {
            if (line.contains(QStringLiteral("rror")) || line.contains(QStringLiteral("arning")) || line.contains(QStringLiteral("unknown"))) said << line.trimmed();
        }
        m_status->setText(tr("The simulation did not run: %1").arg(QString::fromStdString(m_result.error)) + (said.isEmpty() ? QString() : QStringLiteral("\n") + said.mid(0, 6).join(QLatin1Char('\n'))));
        return false;
    }
    m_status->setText(tr("%1: %2 points.").arg(QString::fromStdString(m_result.plot)).arg(m_result.points()));
    if (wanted.kind == SimAnalysis::Kind::Op) {
        m_table->setRowCount(static_cast<int>(m_result.names.size()));
        for (std::size_t v = 0; v < m_result.names.size(); ++v) {
            m_table->setItem(static_cast<int>(v), 0, new QTableWidgetItem(QString::fromStdString(m_result.names[v])));
            m_table->setItem(static_cast<int>(v), 1, new QTableWidgetItem(engineering(m_result.real[v].empty() ? 0 : m_result.real[v][0], unitOf(m_result.names[v]))));
        }
        m_results->setCurrentWidget(m_table);
        m_phase->setVisible(false);
    } else {
        m_plot->setResult(m_result);
        m_results->setCurrentWidget(m_plot);
        m_phase->setVisible(m_result.complex);
    }
    return true;
}
