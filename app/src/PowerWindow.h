#pragma once

// The currents in the copper of the supplies and the heat of the board: who draws how much, what arrives there, which
// tracks and vias are too thin, how warm the parts get. The result is laid over the board in colours.

#include <QDialog>
#include <cstdint>
#include <memory>

#include "ctrlboard/core/PowerFlow.h"
#include "ctrlboard/mcp/Session.h"

class BoardView;
class LengthBox;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QTabWidget;

class PowerWindow : public QDialog {
    Q_OBJECT
public:
    PowerWindow(ctrlboard::mcp::Session& session, BoardView& view, QWidget* parent = nullptr);

    // The board was edited: a result that is no longer true comes off the board.
    void boardChanged();
    // Works everything out and shows it. False when nothing was told yet.
    bool calculate();
    bool hasResult() const { return m_report != nullptr; }
    const ctrlboard::core::PowerReport* report() const { return m_report.get(); }

protected:
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void fillRails();
    void showRail();
    void keepRail();
    void fillHeat();
    void keepHeat();
    void fillResults();
    void showMap();
    void change(const std::function<void(ctrlboard::core::Board&)>& what);   // one step of undo
    std::uint64_t shapeOfCopper() const;

    ctrlboard::mcp::Session& m_session;
    BoardView& m_view;
    std::shared_ptr<ctrlboard::core::PowerReport> m_report;
    std::uint64_t m_worked = 0;      // the board the result is of
    bool m_filling = false;
    QTabWidget* m_tabs = nullptr;
    QListWidget* m_rails = nullptr;
    QWidget* m_railPage = nullptr;
    QComboBox* m_net = nullptr;
    QDoubleSpinBox* m_voltage = nullptr;
    QComboBox* m_return = nullptr;
    QLineEdit* m_sources = nullptr;
    QTableWidget* m_loads = nullptr;
    QDoubleSpinBox* m_ambient = nullptr;
    QDoubleSpinBox* m_air = nullptr;
    QTableWidget* m_heat = nullptr;
    QComboBox* m_heatPart = nullptr;
    QDoubleSpinBox* m_drop = nullptr;
    QDoubleSpinBox* m_rise = nullptr;
    QComboBox* m_viewKind = nullptr;
    QComboBox* m_viewNet = nullptr;
    QComboBox* m_viewLayer = nullptr;
    QTableWidget* m_findings = nullptr;
    QTableWidget* m_arrives = nullptr;
    QTableWidget* m_parts = nullptr;
    QLabel* m_state = nullptr;
    QPushButton* m_save = nullptr;
};
