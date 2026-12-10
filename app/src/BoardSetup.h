#pragma once

#include <QDialog>

#include "ctrlboard/core/Board.h"

class QComboBox;
class QDoubleSpinBox;
class QTableWidget;

// The rules of the board in one place: clearances and sizes, what the
// manufacturer can make, classes of nets with rules of their own, and how
// much each kind of finding of the rule check weighs.
class BoardSetup : public QDialog {
    Q_OBJECT

public:
    explicit BoardSetup(const ctrlboard::core::Board& board, QWidget* parent = nullptr);

    // The rules as the window says them now. `problem` gets what is wrong with them, if anything.
    ctrlboard::core::Rules rules(QString* problem = nullptr) const;

    // For the tests.
    QDoubleSpinBox* length(const QString& name) const;
    QTableWidget* classesTable() const { return m_classes; }
    void addClass();
    QComboBox* weightOf(const QString& type) const;

    // What the board is built of as the window says it now: empty for the usual build for its
    // number of layers and thickness. `problem` gets what is wrong with it, if anything.
    std::vector<ctrlboard::core::Board::StackLayer> stackup(QString* problem = nullptr) const;
    QTableWidget* stackTable() const { return m_stack; }
    void usualStack();

private:
    QTableWidget* m_classes = nullptr;
    QTableWidget* m_checks = nullptr;
    QTableWidget* m_stack = nullptr;
    ctrlboard::core::Rules m_before;
    std::vector<ctrlboard::core::Board::StackLayer> m_stackBefore;
    int m_copperLayers = 2;
    ctrlboard::core::Coord m_thickness = 0;
    void showStack(const std::vector<ctrlboard::core::Board::StackLayer>& stack);
};
