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
// values under it.
class SimulationPlot : public QWidget {
    Q_OBJECT
public:
    explicit SimulationPlot(QWidget* parent = nullptr);
    void setResult(const ctrlboard::io::SimResult& result);
    void setPhase(bool phase);
    // The values drawn, by curve: x and y (dB or degrees for AC).
    std::vector<std::pair<std::vector<double>, std::vector<double>>> curves() const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    ctrlboard::io::SimResult m_result;
    bool m_phase = false;
    int m_mouseX = -1;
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
    QLineEdit* m_program = nullptr;
    QStackedWidget* m_results = nullptr;
    SimulationPlot* m_plot = nullptr;
    QCheckBox* m_phase = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_status = nullptr;
    ctrlboard::io::SimResult m_result;
};
