#include "Folders.h"
#include "Findings.h"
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
#include <QKeyEvent>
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
#include <functional>
#include <stdexcept>
#include <limits>
#include <map>

#include "Theme.h"

using ctrlboard::io::SimAnalysis;
using ctrlboard::io::SimResult;

namespace {

// Colours of the curves, one after the other.
constexpr int kMostLines = 16;   // of values in a box over the curves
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

SimulationPlot::SimulationPlot(QWidget* parent)
    : QWidget(parent), m_cursorA(std::numeric_limits<double>::quiet_NaN()), m_cursorB(std::numeric_limits<double>::quiet_NaN()) {
    setObjectName(QStringLiteral("simulationPlot"));
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    setMinimumSize(420, 260);
}

void SimulationPlot::setResult(const SimResult& result) {
    m_result = result;
    // Cursors outside the new result go.
    double x0 = 0, x1 = 0;
    if (!xRange(x0, x1)) {
        m_cursorA = m_cursorB = std::numeric_limits<double>::quiet_NaN();
    } else {
        const bool logX = m_result.complex;
        for (double* cursor : {&m_cursorA, &m_cursorB}) {
            const double at = logX ? std::log10(std::max(1e-30, *cursor)) : *cursor;
            if (!std::isfinite(*cursor) || at < std::min(x0, x1) || at > std::max(x0, x1)) *cursor = std::numeric_limits<double>::quiet_NaN();
        }
    }
    update();
}

void SimulationPlot::setSeparate(bool separate) {
    m_separate = separate;
    update();
}

void SimulationPlot::setCursors(double a, double b) {
    m_cursorA = a;
    m_cursorB = b;
    update();
}

std::vector<std::vector<int>> SimulationPlot::panes() const {
    std::vector<std::vector<int>> result;
    const int count = static_cast<int>(m_result.names.size()) - 1;
    if (count <= 0) return result;
    if (m_separate) {
        for (int c = 0; c < count; ++c) result.push_back({c});
        return result;
    }
    // One graph for each unit, in the order the units first come; AC has one unit (dB or degrees).
    std::vector<QString> units;
    for (int c = 0; c < count; ++c) {
        const QString unit = m_result.complex ? QString() : unitOf(m_result.names[static_cast<std::size_t>(c + 1)]);
        const auto at = std::find(units.begin(), units.end(), unit);
        if (at == units.end()) {
            units.push_back(unit);
            result.push_back({c});
        } else {
            result[static_cast<std::size_t>(at - units.begin())].push_back(c);
        }
    }
    return result;
}

bool SimulationPlot::xRange(double& x0, double& x1) const {
    if (m_result.names.size() < 2 || m_result.real.empty() || m_result.real[0].size() < 2) return false;
    x0 = m_result.real[0].front();
    x1 = m_result.real[0].back();
    if (m_result.complex) x0 = std::log10(std::max(1e-30, x0)), x1 = std::log10(std::max(1e-30, x1));
    return x1 != x0;
}

QRectF SimulationPlot::plotArea() const { return QRectF(rect()).adjusted(64, 14, -14, -40); }

double SimulationPlot::xOfPixel(double px) const {
    double x0 = 0, x1 = 0;
    if (!xRange(x0, x1)) return std::numeric_limits<double>::quiet_NaN();
    const QRectF area = plotArea();
    const double x = x0 + (std::clamp(px, area.left(), area.right()) - area.left()) / area.width() * (x1 - x0);
    return m_result.complex ? std::pow(10.0, x) : x;
}

double SimulationPlot::valueAt(int c, double x) const {
    const auto all = curves();
    if (c < 0 || c >= static_cast<int>(all.size())) return std::numeric_limits<double>::quiet_NaN();
    const std::vector<double>& xs = all[static_cast<std::size_t>(c)].first;
    const std::vector<double>& ys = all[static_cast<std::size_t>(c)].second;
    if (xs.empty() || !std::isfinite(x)) return std::numeric_limits<double>::quiet_NaN();
    const bool rising = xs.back() >= xs.front();
    const auto it = rising ? std::lower_bound(xs.begin(), xs.end(), x) : std::lower_bound(xs.begin(), xs.end(), x, std::greater<double>());
    std::size_t i = static_cast<std::size_t>(it - xs.begin());
    if (i == 0) return ys.front();
    if (i >= xs.size()) return ys.back();
    const double xa = xs[i - 1], xb = xs[i];
    const double t = xb != xa ? (x - xa) / (xb - xa) : 0;
    return ys[i - 1] + (ys[i] - ys[i - 1]) * t;
}

QStringList SimulationPlot::cursorLines() const {
    QStringList lines;
    if (!std::isfinite(m_cursorA) && !std::isfinite(m_cursorB)) return lines;
    const QString xUnit = m_result.names.empty() ? QString() : unitOf(m_result.names[0]);
    const auto yUnitOf = [&](int c) {
        return m_result.complex ? (m_phase ? QStringLiteral("°") : QStringLiteral("dB")) : unitOf(m_result.names[static_cast<std::size_t>(c + 1)]);
    };
    const auto value = [&](double y, const QString& unit) { return m_result.complex ? QString::number(y, 'f', 2) + unit : engineering(y, unit); };
    const bool both = std::isfinite(m_cursorA) && std::isfinite(m_cursorB);
    QString head = QStringLiteral("A %1").arg(std::isfinite(m_cursorA) ? engineering(m_cursorA, xUnit) : QStringLiteral("–"));
    head += QStringLiteral("   B %1").arg(std::isfinite(m_cursorB) ? engineering(m_cursorB, xUnit) : QStringLiteral("–"));
    if (both) {
        const double dx = m_cursorB - m_cursorA;
        head += QStringLiteral("   Δ %1").arg(engineering(dx, xUnit));
        if (!m_result.names.empty() && m_result.names[0] == "time" && dx != 0) head += QStringLiteral("   1/Δ %1").arg(engineering(1 / std::abs(dx), QStringLiteral("Hz")));
    }
    lines << head;
    const bool several = spread();
    for (int c = 0; c + 1 < static_cast<int>(m_result.names.size()); ++c) {
        if (several && !nominal(c)) continue;   // of Monte Carlo the nominal run
        if (lines.size() > kMostLines) {
            lines << QStringLiteral("…");
            break;
        }
        const QString unit = yUnitOf(c);
        QString line = QString::fromStdString(m_result.names[static_cast<std::size_t>(c + 1)]) + QStringLiteral(":");
        const double a = valueAt(c, m_cursorA), b = valueAt(c, m_cursorB);
        if (std::isfinite(m_cursorA)) line += QStringLiteral("  A ") + value(a, unit);
        if (std::isfinite(m_cursorB)) line += QStringLiteral("  B ") + value(b, unit);
        if (both) line += QStringLiteral("  Δ ") + value(b - a, unit);
        lines << line;
    }
    return lines;
}

void SimulationPlot::mousePressEvent(QMouseEvent* event) {
    const double x = xOfPixel(event->position().x());
    if (!std::isfinite(x) || !plotArea().contains(event->position())) return;
    if (event->button() == Qt::RightButton || (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ShiftModifier))) {
        m_cursorB = x;
    } else if (event->button() == Qt::LeftButton) {
        m_cursorA = x;
    }
    update();
}

void SimulationPlot::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && (std::isfinite(m_cursorA) || std::isfinite(m_cursorB))) {
        m_cursorA = m_cursorB = std::numeric_limits<double>::quiet_NaN();
        update();
        return;
    }
    QWidget::keyPressEvent(event);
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

bool SimulationPlot::nominal(int c) const {
    const std::size_t at = static_cast<std::size_t>(c + 1);
    return at < m_result.names.size() && QString::fromStdString(m_result.names[at]).endsWith(QStringLiteral(" [nominal]"));
}

bool SimulationPlot::spread() const {
    for (int c = 0; c + 1 < static_cast<int>(m_result.names.size()); ++c) {
        if (nominal(c)) return true;
    }
    return false;
}

QString SimulationPlot::probeOf(int c) const {
    const QString name = QString::fromStdString(m_result.names[static_cast<std::size_t>(c + 1)]);
    const auto run = name.lastIndexOf(QStringLiteral(" ["));
    return run < 0 ? name : name.left(run);
}

std::pair<double, double> SimulationPlot::spreadAt(int c, double x) const {
    double low = 1e300, high = -1e300;
    const QString probe = probeOf(c);
    for (int k = 0; k + 1 < static_cast<int>(m_result.names.size()); ++k) {
        const double y = probeOf(k) == probe ? valueAt(k, x) : std::numeric_limits<double>::quiet_NaN();
        if (std::isfinite(y)) low = std::min(low, y), high = std::max(high, y);
    }
    return {low, high};
}

void SimulationPlot::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), Theme::panel());
    const auto all = curves();
    double x0 = 0, x1 = 0;
    if (all.empty() || all.front().first.size() < 2 || !xRange(x0, x1)) {
        painter.setPen(Theme::foreground());
        painter.drawText(rect(), Qt::AlignCenter, tr("Run a simulation to see its curves."));
        return;
    }
    const bool logX = m_result.complex;   // AC: frequency on a log scale
    const QRectF area = plotArea();
    const auto sx = [&](double x) { return area.left() + (x - x0) / (x1 - x0) * area.width(); };
    const auto toX = [&](double value) { return logX ? std::log10(std::max(1e-30, value)) : value; };
    QColor grid = Theme::foreground();
    grid.setAlpha(40);
    painter.setFont(QFont(font().family(), 8));
    const QString xUnit = unitOf(m_result.names[0]);
    // Monte Carlo: a colour for each probe, not for each run.
    const bool several = spread();
    QStringList probes;
    for (int c = 0; several && c < static_cast<int>(all.size()); ++c) {
        if (!probes.contains(probeOf(c))) probes << probeOf(c);
    }
    const auto colourOf = [&](int c) { return QColor(kCurves[(several ? static_cast<int>(probes.indexOf(probeOf(c))) : c) % 8]); };
    const std::vector<std::vector<int>> groups = panes();
    const double gap = groups.size() > 1 ? 10 : 0;
    const double paneHeight = (area.height() - gap * static_cast<double>(groups.size() - 1)) / static_cast<double>(groups.size());
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const QRectF pane(area.left(), area.top() + static_cast<double>(g) * (paneHeight + gap), area.width(), paneHeight);
        // Its own y range, from its own curves.
        double y0 = 1e300, y1 = -1e300;
        for (int c : groups[g]) {
            for (double y : all[static_cast<std::size_t>(c)].second) {
                if (std::isfinite(y)) y0 = std::min(y0, y), y1 = std::max(y1, y);
            }
        }
        if (y0 > y1) y0 = -1, y1 = 1;
        if (y1 - y0 < 1e-12) y0 -= 1, y1 += 1;
        const double pad = (y1 - y0) * 0.05;
        y0 -= pad;
        y1 += pad;
        const auto sy = [&](double y) { return pane.bottom() - (y - y0) / (y1 - y0) * pane.height(); };
        const QString yUnit = m_result.complex ? (m_phase ? QStringLiteral("°") : QStringLiteral("dB")) : unitOf(m_result.names[static_cast<std::size_t>(groups[g].front() + 1)]);
        const double ys = niceStep(y1 - y0, std::max(2, static_cast<int>(6 * pane.height() / std::max(1.0, area.height()) + 0.5)));
        for (double y = std::ceil(y0 / ys) * ys; y <= y1; y += ys) {
            painter.setPen(grid);
            painter.drawLine(QPointF(pane.left(), sy(y)), QPointF(pane.right(), sy(y)));
            painter.setPen(Theme::foreground());
            painter.drawText(QRectF(0, sy(y) - 8, pane.left() - 6, 16), Qt::AlignRight | Qt::AlignVCenter, m_result.complex ? QString::number(y, 'g', 4) + yUnit : engineering(y, yUnit));
        }
        // The x grid in every graph, its numbers under the lowest one.
        const bool lowest = g + 1 == groups.size();
        if (logX) {
            for (double decade = std::floor(std::min(x0, x1)); decade <= std::max(x0, x1); decade += 1) {
                for (int m = 1; m < 10; ++m) {
                    const double x = decade + std::log10(m);
                    if (x < std::min(x0, x1) || x > std::max(x0, x1)) continue;
                    painter.setPen(m == 1 ? grid : QColor(grid.red(), grid.green(), grid.blue(), 18));
                    painter.drawLine(QPointF(sx(x), pane.top()), QPointF(sx(x), pane.bottom()));
                    if (m == 1 && lowest) {
                        painter.setPen(Theme::foreground());
                        painter.drawText(QRectF(sx(x) - 40, pane.bottom() + 4, 80, 16), Qt::AlignCenter, engineering(std::pow(10.0, x), xUnit));
                    }
                }
            }
        } else {
            const double xs = niceStep(std::abs(x1 - x0), 8);
            for (double x = std::ceil(std::min(x0, x1) / xs) * xs; x <= std::max(x0, x1) + xs * 1e-9; x += xs) {
                painter.setPen(grid);
                painter.drawLine(QPointF(sx(x), pane.top()), QPointF(sx(x), pane.bottom()));
                if (lowest) {
                    painter.setPen(Theme::foreground());
                    const QString text = engineering(x, xUnit);
                    const double wide = painter.fontMetrics().horizontalAdvance(text) + 2.0;   // the last one stays inside the window
                    painter.drawText(QRectF(std::min(sx(x) - wide / 2, width() - wide), pane.bottom() + 4, wide, 16), Qt::AlignCenter, text);
                }
            }
        }
        painter.setPen(QPen(Theme::foreground(), 1));
        painter.drawRect(pane);
        // Its curves.
        painter.save();
        painter.setClipRect(pane.adjusted(-1, -1, 1, 1));
        std::vector<int> order = groups[g];
        std::stable_partition(order.begin(), order.end(), [&](int c) { return !nominal(c); });   // the nominal run over the others
        for (int c : order) {
            const auto& [xs, values] = all[static_cast<std::size_t>(c)];
            QPainterPath path;
            bool started = false;
            for (std::size_t i = 0; i < xs.size(); ++i) {
                const double y = values[i];
                if (!std::isfinite(y)) continue;
                const QPointF p(sx(toX(xs[i])), sy(y));
                if (started) path.lineTo(p); else path.moveTo(p), started = true;
            }
            QColor colour = colourOf(c);
            const bool pale = several && !nominal(c);
            if (pale) colour.setAlpha(70);
            painter.setPen(QPen(colour, pale ? 1.0 : several ? 2.4 : 1.8));
            painter.drawPath(path);
        }
        painter.restore();
    }
    // The names in their colours, under the graphs.
    double lx = area.left();
    for (std::size_t c = 0; c < all.size(); ++c) {
        if (several && !nominal(static_cast<int>(c))) continue;
        QString name = QString::fromStdString(m_result.names[c + 1]);
        if (several) {
            int runs = 0;
            for (int k = 0; k < static_cast<int>(all.size()); ++k) runs += probeOf(k) == probeOf(static_cast<int>(c)) ? 1 : 0;
            name = tr("%1: nominal over %2 runs").arg(probeOf(static_cast<int>(c))).arg(runs);
        }
        painter.setPen(Theme::foreground());
        // Names that find no room are counted instead of being cut off.
        const bool last = c + 1 == all.size();
        if (lx + 30 + painter.fontMetrics().horizontalAdvance(name) > width() - (last ? 0 : 40)) {
            if (!several) painter.drawText(QPointF(lx, height() - 6), QStringLiteral("+%1").arg(all.size() - c));
            break;
        }
        painter.setPen(QPen(colourOf(static_cast<int>(c)), 3));
        painter.drawLine(QPointF(lx, height() - 10), QPointF(lx + 14, height() - 10));
        painter.setPen(Theme::foreground());
        painter.drawText(QPointF(lx + 18, height() - 6), name);
        lx += 30 + painter.fontMetrics().horizontalAdvance(name);
    }
    const auto box = [&](const QString& text, double nearX, double top) {
        const QRectF size = painter.fontMetrics().boundingRect(QRect(0, 0, 600, 600), 0, text).adjusted(-6, -4, 6, 4);
        QRectF placed = size.translated(nearX + 10, top);
        if (placed.right() > area.right()) placed.moveRight(nearX - 10);
        if (placed.left() < area.left()) placed.moveLeft(area.left() + 4);
        painter.fillRect(placed, Theme::panel());
        painter.setPen(Theme::foreground());
        painter.drawRect(placed);
        painter.drawText(placed.adjusted(6, 4, -6, -4), Qt::AlignLeft | Qt::AlignTop, text);
        return placed;
    };
    // The cursors: A and B over all graphs, their values in a box at the top.
    for (const auto& [cursor, name] : {std::pair{m_cursorA, QStringLiteral("A")}, std::pair{m_cursorB, QStringLiteral("B")}}) {
        if (!std::isfinite(cursor)) continue;
        const double px = sx(toX(cursor));
        if (px < area.left() || px > area.right()) continue;
        QColor colour = Theme::foreground();
        painter.setPen(QPen(colour, 1.4));
        painter.drawLine(QPointF(px, area.top()), QPointF(px, area.bottom()));
        painter.drawText(QPointF(px + 3, area.top() + 10), name);
    }
    double nextTop = area.top() + 6;
    const QStringList measured = cursorLines();
    if (!measured.isEmpty()) {
        const double at = std::isfinite(m_cursorB) ? sx(toX(m_cursorB)) : sx(toX(m_cursorA));
        nextTop = box(measured.join(QLatin1Char('\n')), at, area.top() + 14).bottom() + 6;
    }
    // Under the mouse: the values at that x.
    if (m_mouseX >= area.left() && m_mouseX <= area.right()) {
        const double x = xOfPixel(m_mouseX);
        painter.setPen(QPen(Theme::foreground(), 1, Qt::DashLine));
        painter.drawLine(QPointF(m_mouseX, area.top()), QPointF(m_mouseX, area.bottom()));
        QStringList lines{engineering(x, xUnit)};
        for (std::size_t c = 0; c < all.size(); ++c) {
            if (several && !nominal(static_cast<int>(c))) continue;
            if (lines.size() > kMostLines) {
                lines << QStringLiteral("…");
                break;
            }
            const QString yUnit = m_result.complex ? (m_phase ? QStringLiteral("°") : QStringLiteral("dB")) : unitOf(m_result.names[c + 1]);
            const double y = valueAt(static_cast<int>(c), x);
            const auto written = [&](double v) { return m_result.complex ? QString::number(v, 'f', 2) + yUnit : engineering(v, yUnit); };
            QString line = (several ? probeOf(static_cast<int>(c)) : QString::fromStdString(m_result.names[c + 1])) + QStringLiteral(" = ") + written(y);
            if (several) {
                const auto [low, high] = spreadAt(static_cast<int>(c), x);
                line += QStringLiteral("  (%1 … %2)").arg(written(low), written(high));
            }
            lines << line;
        }
        if (measured.isEmpty()) box(lines.join(QLatin1Char('\n')), m_mouseX, nextTop);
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
    m_pick = new QPushButton(tr("Pick on the Schematic"), left);
    m_pick->setObjectName(QStringLiteral("pickProbes"));
    m_pick->setCheckable(true);
    m_pick->setToolTip(tr("While it is on, a net name or a part clicked on the schematic becomes a probe: the net, the nets of the part's pins, "
                          "and the current of a source"));
    column->addWidget(m_pick);
    // Several runs: one part through values, or every R, C and L within its tolerance (Monte Carlo).
    {
        auto* runForm = new QFormLayout;
        m_runs = new QComboBox(left);
        m_runs->setObjectName(QStringLiteral("runs"));
        m_runs->addItem(tr("One run"));
        m_runs->addItem(tr("A part through values"));
        m_runs->addItem(tr("Monte Carlo"));
        runForm->addRow(tr("Runs"), m_runs);
        column->addLayout(runForm);
        m_runSettings = new QStackedWidget(left);
        m_runSettings->addWidget(new QWidget(m_runSettings));
        {
            auto* page = new QWidget(m_runSettings);
            auto* f = new QFormLayout(page);
            f->setContentsMargins(0, 0, 0, 0);
            m_sweepPart = new QComboBox(page);
            m_sweepPart->setObjectName(QStringLiteral("sweepPart"));
            m_sweepPart->setEditable(true);
            f->addRow(tr("Part"), m_sweepPart);
            m_sweepStart = field(f, tr("From"), "sweepStart", QStringLiteral("1k"), numberHint);
            m_sweepStop = field(f, tr("To"), "sweepStop", QStringLiteral("10k"), numberHint);
            m_sweepStep = field(f, tr("Step"), "sweepStep", QStringLiteral("1k"), numberHint);
            m_sweepDecade = new QSpinBox(page);
            m_sweepDecade->setObjectName(QStringLiteral("sweepDecade"));
            m_sweepDecade->setRange(0, 50);
            m_sweepDecade->setSpecialValueText(tr("by the step"));
            m_sweepDecade->setToolTip(tr("Values in each decade instead of by the step, for a value swept over several decades"));
            f->addRow(tr("Per decade"), m_sweepDecade);
            m_runSettings->addWidget(page);
        }
        {
            auto* page = new QWidget(m_runSettings);
            auto* f = new QFormLayout(page);
            f->setContentsMargins(0, 0, 0, 0);
            m_mcRuns = new QSpinBox(page);
            m_mcRuns->setObjectName(QStringLiteral("mcRuns"));
            m_mcRuns->setRange(2, 200);
            m_mcRuns->setValue(20);
            f->addRow(tr("Runs"), m_mcRuns);
            m_mcTolerance = new QDoubleSpinBox(page);
            m_mcTolerance->setObjectName(QStringLiteral("mcTolerance"));
            m_mcTolerance->setRange(0, 50);
            m_mcTolerance->setDecimals(2);
            m_mcTolerance->setValue(5);
            m_mcTolerance->setSuffix(QStringLiteral(" %"));
            m_mcTolerance->setToolTip(tr("For parts without a field \"tolerance\" (1%, 0.1%)"));
            f->addRow(tr("Tolerance"), m_mcTolerance);
            m_mcGaussian = new QCheckBox(tr("Normal spread (3 sigma at the tolerance)"), page);
            m_mcGaussian->setObjectName(QStringLiteral("mcGaussian"));
            f->addRow(m_mcGaussian);
            m_mcSeed = new QSpinBox(page);
            m_mcSeed->setObjectName(QStringLiteral("mcSeed"));
            m_mcSeed->setRange(0, 1000000);
            m_mcSeed->setValue(1);
            m_mcSeed->setToolTip(tr("The same number gives the same values again"));
            f->addRow(tr("Seed"), m_mcSeed);
            m_runSettings->addWidget(page);
        }
        column->addWidget(m_runSettings);
        connect(m_runs, &QComboBox::currentIndexChanged, m_runSettings, &QStackedWidget::setCurrentIndex);
        auto* models = new QPushButton(tr("SPICE Model from the Library..."), left);
        models->setObjectName(QStringLiteral("models"));
        models->setToolTip(tr("Gives a diode, LED, transistor, MOSFET or op-amp of the schematic a model the program knows"));
        connect(models, &QPushButton::clicked, this, [this] { chooseModel(); });
        column->addWidget(models);
    }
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
    m_separate = new QCheckBox(tr("Each curve in its own graph"), right);
    m_separate->setObjectName(QStringLiteral("separate"));
    m_separate->setToolTip(tr("Otherwise voltages and currents each have a graph. A click puts cursor A, Shift+click or the right button B; Esc takes them away."));
    connect(m_separate, &QCheckBox::toggled, m_plot, &SimulationPlot::setSeparate);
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
    under->addWidget(m_separate);
    under->addStretch(1);
    under->addWidget(csv);
    resultColumn->addLayout(under);
    split->setStretchFactor(1, 1);
    split->setSizes({300, 700});
    refreshNets();
}

bool SimulationWindow::picking() const { return m_pick && m_pick->isChecked() && isVisible(); }

int SimulationWindow::addProbes(const std::vector<std::string>& wanted) {
    int added = 0;
    for (const std::string& probe : wanted) {
        bool found = false;
        for (int i = 0; i < m_nets->count(); ++i) {
            QListWidgetItem* item = m_nets->item(i);
            if (item->text().toStdString() != probe) continue;
            found = true;
            if (item->checkState() != Qt::Checked) {
                item->setCheckState(Qt::Checked);
                ++added;
            }
        }
        if (found || probe.find('(') == std::string::npos) continue;
        QStringList more = m_more->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!more.contains(QString::fromStdString(probe))) {
            more << QString::fromStdString(probe);
            m_more->setText(more.join(QLatin1Char(' ')));
            ++added;
        }
    }
    if (added > 0) m_status->setText(tr("%1 probes added from the schematic.").arg(added));
    return added;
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
    // Every part can be swept.
    const QString part = m_sweepPart->currentText();
    m_sweepPart->clear();
    for (const auto& symbol : ctrlboard::core::flattenSchematic(m_session.board.schematic).symbols) {
        if (symbol.reference.empty() || symbol.reference.front() == '#' || symbol.symbol.power) continue;
        if (m_sweepPart->findText(QString::fromStdString(symbol.reference)) < 0) m_sweepPart->addItem(QString::fromStdString(symbol.reference));
    }
    if (!part.isEmpty()) m_sweepPart->setCurrentText(part);
}

std::vector<ctrlboard::io::SimRun> SimulationWindow::runs() const {
    if (m_runs->currentIndex() == 1) {
        const auto read = [](const QLineEdit* edit) {
            double value = 0;
            if (!ctrlboard::io::spiceNumber(edit->text().toStdString(), value)) throw std::invalid_argument(tr("%1 is no number").arg(edit->text()).toStdString());
            return value;
        };
        return ctrlboard::io::parameterSweep(m_sweepPart->currentText().trimmed().toStdString(), read(m_sweepStart), read(m_sweepStop),
                                             m_sweepDecade->value() > 0 ? 0 : read(m_sweepStep), m_sweepDecade->value());
    }
    if (m_runs->currentIndex() == 2) {
        return ctrlboard::io::monteCarlo(m_session.board.schematic, m_mcRuns->value(), m_mcTolerance->value() / 100.0, static_cast<unsigned>(m_mcSeed->value()),
                                         m_mcGaussian->isChecked());
    }
    return {};
}

bool SimulationWindow::giveModel(const std::string& reference, const std::string& name) {
    const ctrlboard::io::SpiceLibraryModel* model = ctrlboard::io::findSpiceModel(name);
    if (!model) return false;
    bool found = false;
    const std::function<void(const ctrlboard::core::Schematic&)> look = [&](const ctrlboard::core::Schematic& sheet) {
        for (const auto& symbol : sheet.symbols) found = found || symbol.reference == reference;
        for (const auto& child : sheet.children) look(child);
    };
    look(m_session.board.schematic);
    if (!found) return false;
    m_session.checkpoint();
    const std::function<void(ctrlboard::core::Schematic&)> give = [&](ctrlboard::core::Schematic& sheet) {
        for (auto& symbol : sheet.symbols) {
            if (symbol.reference == reference) ctrlboard::io::useSpiceModel(symbol, *model);
        }
        for (auto& child : sheet.children) give(child);
    };
    give(m_session.board.schematic);
    m_session.notify();
    m_status->setText(tr("%1 has the model %2 now.").arg(QString::fromStdString(reference), QString::fromStdString(name)));
    return true;
}

void SimulationWindow::chooseModel(const QString& reference) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("modelDialog"));
    dialog.setWindowTitle(tr("SPICE Model from the Library"));
    auto* form = new QFormLayout(&dialog);
    auto* part = new QComboBox(&dialog);
    part->setObjectName(QStringLiteral("modelPart"));
    part->setEditable(true);
    for (const auto& symbol : ctrlboard::core::flattenSchematic(m_session.board.schematic).symbols) {
        if (symbol.reference.empty() || symbol.reference.front() == '#' || symbol.symbol.power) continue;
        if (part->findText(QString::fromStdString(symbol.reference)) < 0) part->addItem(QString::fromStdString(symbol.reference));
    }
    if (!reference.isEmpty()) part->setCurrentText(reference);
    form->addRow(tr("Part"), part);
    auto* list = new QListWidget(&dialog);
    list->setObjectName(QStringLiteral("modelList"));
    // What each is, in the language of the program.
    const std::map<std::string, QString> kinds = {{"diode", tr("diode")}, {"Schottky diode", tr("Schottky diode")}, {"LED", tr("LED")},
                                                  {"Zener diode", tr("Zener diode")}, {"NPN transistor", tr("NPN transistor")},
                                                  {"PNP transistor", tr("PNP transistor")}, {"N-channel MOSFET", tr("N-channel MOSFET")},
                                                  {"P-channel MOSFET", tr("P-channel MOSFET")}, {"op-amp", tr("op-amp")}};
    for (const auto& model : ctrlboard::io::spiceLibrary()) {
        const auto kind = kinds.find(model.kind);
        auto* item = new QListWidgetItem(QStringLiteral("%1  —  %2, %3").arg(QString::fromStdString(model.name), kind == kinds.end() ? QString::fromStdString(model.kind) : kind->second,
                                                                              QString::fromStdString(model.rating)), list);
        item->setData(Qt::UserRole, QString::fromStdString(model.name));
    }
    list->setCurrentRow(0);
    list->setMinimumWidth(520);
    form->addRow(tr("Model"), list);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted || !list->currentItem()) return;
    if (!giveModel(part->currentText().trimmed().toStdString(), list->currentItem()->data(Qt::UserRole).toString().toStdString())) {
        m_status->setText(tr("There is no part %1 on the schematic.").arg(part->currentText()));
    }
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
    std::vector<ctrlboard::io::SimRun> several;
    try {
        several = runs();
    } catch (const std::invalid_argument& wrong) {
        QApplication::restoreOverrideCursor();
        m_status->setText(findings::inLanguage(wrong.what()));
        return false;
    }
    const std::vector<std::string> looked = wanted.kind == SimAnalysis::Kind::Op ? std::vector<std::string>{} : probes();
    m_result = several.empty() ? ctrlboard::io::runSimulation(m_session.board.schematic, wanted, looked, m_program->text().trimmed().toStdString(), m_session.board.name)
                               : ctrlboard::io::runSimulations(m_session.board.schematic, wanted, looked, several, m_program->text().trimmed().toStdString(), m_session.board.name);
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
