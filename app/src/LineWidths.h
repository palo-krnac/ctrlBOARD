#pragma once

#include <QDialog>
#include <map>
#include <string>

#include "ctrlboard/io/Style.h"

class QDoubleSpinBox;

// How thick the wires, the buses, the parts and their pins are drawn on every sheet, on the screen, in print and in
// PDF. Each change shows at once on the sheet behind the window.
class LineWidthsDialog : public QDialog {
    Q_OBJECT
public:
    // `style` is the look now, `base` the one of the chosen colours without any changes.
    LineWidthsDialog(const ctrlboard::io::DrawingStyle& style, const ctrlboard::io::DrawingStyle& base, QWidget* parent);
    // What differs from the base, as the settings keep it.
    QString changes() const;

signals:
    void changed(const QString& changes);

private:
    void fill(const ctrlboard::io::DrawingStyle& style);

    ctrlboard::io::DrawingStyle m_style, m_base;
    std::map<std::string, QDoubleSpinBox*> m_boxes;
    bool m_filling = false;
};
