#pragma once

#include <QDialog>
#include <QWidget>

#include "ctrlboard/io/Simulation.h"
#include "ctrlboard/mcp/Session.h"

class QComboBox;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QLabel;
class QCheckBox;

// The curves of a simulation: time, frequency or the swept voltage across, each probe in its own colour.
// An AC result shows the gain in dB (or the phase); the frequency is on a log scale. The mouse shows the
// values under it. Voltages and currents go into graphs of their own, one over the other, sharing the
// x axis; or each curve in a graph of its own. Two cursors measure: a click puts A, Shift+click (or the
// right button) B; the box lists every curve at A and at B and the difference, Esc takes them away.
class SimulationPlot : public QWidget {
    Q_OBJECT
public:
    explicit SimulationPlot(QWidget* parent = nullptr);
    void setResult(const ctrlboard::io::SimResult& result);
    void setPhase(bool phase);
    // The values drawn, by curve: x and y (dB or degrees for AC).
    std::vector<std::pair<std::vector<double>, std::vector<double>>> curves() const;
    // Each curve in a graph of its own; else one graph for each unit (volts, amperes).
    void setSeparate(bool separate);
    bool separate() const { return m_separate; }
    // Which curves share a graph, top to bottom.
    std::vector<std::vector<int>> panes() const;
    // The cursors, at x values of the result (frequency in Hz, not its logarithm); NaN = not set.
    void setCursors(double a, double b);
    double cursorA() const { return m_cursorA; }
    double cursorB() const { return m_cursorB; }
    // The value of curve `c` at `x`, between the two nearest points.
    double valueAt(int c, double x) const;
    // What the box of the cursors says, line by line.
    QStringList cursorLines() const;
    // Runs of Monte Carlo ("v(out) [nominal]", "v(out) [#1]" ...): one colour for each probe, the runs pale and the
    // nominal one over them; names and values once for each probe, with the least and the most of all runs.
    bool spread() const;
    bool nominal(int c) const;
    QString probeOf(int c) const;                       // the name without its run
    std::pair<double, double> spreadAt(int c, double x) const;   // of all runs of this curve's probe

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    // The x range drawn (log10 of it for AC) and the room the graphs take.
    bool xRange(double& x0, double& x1) const;
    QRectF plotArea() const;
    double xOfPixel(double px) const;   // the x value under a pixel (frequency itself for AC)
    ctrlboard::io::SimResult m_result;
    bool m_phase = false;
    bool m_separate = false;
    int m_mouseX = -1;
    double m_cursorA, m_cursorB;
};

// Schematic -> Simulate: what to work out (operating point, DC sweep, AC, transient), which nets to look at,
// and the result as curves or as a table. Runs ngspice; the parts need SPICE values (spice_model).
class SimulationWindow : public QDialog {
    Q_OBJECT
public:
    SimulationWindow(ctrlboard::mcp::Session& session, QWidget* parent = nullptr);
    // Takes the nets of the schematic anew (after it changed).
    void refreshNets();
    // Runs what is set; false when ngspice could not run or gave nothing (the window says why).
    bool run();
    const ctrlboard::io::SimResult& result() const { return m_result; }
    ctrlboard::io::SimAnalysis analysis() const;
    std::vector<std::string> probes() const;
    // The runs set (a part swept, or Monte Carlo); none for one run. Throws std::invalid_argument when they make no sense.
    std::vector<ctrlboard::io::SimRun> runs() const;
    // A model of the library given to a part of the schematic (one step to undo); false when there is no such part.
    bool giveModel(const std::string& reference, const std::string& model);
    // The window to choose a part and a model of the library for it; `reference` is chosen first.
    void chooseModel(const QString& reference = {});
    // Probes picked on the schematic while "Pick on the schematic" is on: a net is ticked in the list, anything
    // else (a current) goes into the field of more probes. Returns how many were new.
    int addProbes(const std::vector<std::string>& probes);
    bool picking() const;

private:
    ctrlboard::mcp::Session& m_session;
    QComboBox* m_kind = nullptr;
    QStackedWidget* m_settings = nullptr;
    QComboBox* m_source = nullptr;
    QLineEdit *m_dcStart = nullptr, *m_dcStop = nullptr, *m_dcStep = nullptr;
    QLineEdit *m_acStart = nullptr, *m_acStop = nullptr;
    QSpinBox* m_acPoints = nullptr;
    QLineEdit *m_tranStep = nullptr, *m_tranStop = nullptr;
    QListWidget* m_nets = nullptr;
    QLineEdit* m_more = nullptr;
    class QPushButton* m_pick = nullptr;
    QLineEdit* m_program = nullptr;
    QComboBox* m_runs = nullptr;
    QStackedWidget* m_runSettings = nullptr;
    QComboBox* m_sweepPart = nullptr;
    QLineEdit *m_sweepStart = nullptr, *m_sweepStop = nullptr, *m_sweepStep = nullptr;
    QSpinBox* m_sweepDecade = nullptr;
    QSpinBox *m_mcRuns = nullptr, *m_mcSeed = nullptr;
    class QDoubleSpinBox* m_mcTolerance = nullptr;
    QCheckBox* m_mcGaussian = nullptr;
    QStackedWidget* m_results = nullptr;
    SimulationPlot* m_plot = nullptr;
    QCheckBox* m_phase = nullptr;
    QCheckBox* m_separate = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_status = nullptr;
    ctrlboard::io::SimResult m_result;
};
