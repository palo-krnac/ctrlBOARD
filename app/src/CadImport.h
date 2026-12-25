#pragma once

// The window that takes the shape of the board, or lines for a drawing layer, from a drawing of a mechanical CAD
// program (DXF, DWG): its layers, its unit, where it goes, and a picture of what comes of it.

#include <QDialog>

#include <memory>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/io/CadDrawing.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;

class CadImportDialog : public QDialog {
    Q_OBJECT
public:
    CadImportDialog(const ctrlboard::core::Board& board, ctrlboard::io::CadDrawing drawing, const QString& name, QWidget* parent = nullptr);
    // The board with what was chosen on it. Valid while the button OK is enabled.
    ctrlboard::core::Board result(QString* note = nullptr) const;
    const ctrlboard::io::CadOutline& shapes() const { return m_shapes; }

private:
    void again();
    ctrlboard::io::CadOptions options() const;
    bool asOutline() const;
    const ctrlboard::core::Board& m_board;
    ctrlboard::io::CadDrawing m_drawing;
    ctrlboard::io::CadOutline m_shapes;   // where they will be on the board
    QListWidget* m_layers = nullptr;
    QComboBox* m_target = nullptr;
    QComboBox* m_unit = nullptr;
    QDoubleSpinBox* m_join = nullptr;
    QComboBox* m_place = nullptr;
    QLabel* m_said = nullptr;
    QPushButton* m_ok = nullptr;
    class CadPicture* m_picture = nullptr;
};
