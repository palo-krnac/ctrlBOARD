#pragma once

// The window that takes the shape of the board, or lines for a drawing layer, from a drawing of a mechanical CAD
// program (DXF, DWG): its layers, its unit, where it goes, and a picture of what comes of it.

#include <QDialog>

#include <memory>

#include "ctrleda/core/Board.h"
#include "ctrleda/io/CadDrawing.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;

class CadImportDialog : public QDialog {
    Q_OBJECT
public:
    CadImportDialog(const ctrleda::core::Board& board, ctrleda::io::CadDrawing drawing, const QString& name, QWidget* parent = nullptr);
    // The board with what was chosen on it. Valid while the button OK is enabled.
    ctrleda::core::Board result(QString* note = nullptr) const;
    const ctrleda::io::CadOutline& shapes() const { return m_shapes; }

private:
    void again();
    ctrleda::io::CadOptions options() const;
    bool asOutline() const;
    const ctrleda::core::Board& m_board;
    ctrleda::io::CadDrawing m_drawing;
    ctrleda::io::CadOutline m_shapes;   // where they will be on the board
    QListWidget* m_layers = nullptr;
    QComboBox* m_target = nullptr;
    QComboBox* m_unit = nullptr;
    QDoubleSpinBox* m_join = nullptr;
    QComboBox* m_place = nullptr;
    QLabel* m_said = nullptr;
    QPushButton* m_ok = nullptr;
    class CadPicture* m_picture = nullptr;
};
