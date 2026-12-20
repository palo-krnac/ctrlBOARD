#pragma once

#include <QFrame>
#include <QString>
#include <QColor>
#include <functional>
#include <vector>

class QHBoxLayout;
class QToolButton;

// The row of copper layers along the bottom of the board, as OrCAD X has it: "All", then one button for
// each layer with its colour. A click makes that layer the one tracks go on; a click with the right button
// shows or hides it; "All" shows every one. It sits over the board, in the middle of its lower edge, and
// keeps there when the view changes size.
class LayerBar : public QFrame {
    Q_OBJECT
public:
    struct Layer {
        QString name;
        QColor colour;
        bool visible = true;
    };
    explicit LayerBar(QWidget* over);
    void setLayers(const std::vector<Layer>& layers, int active);

signals:
    void activeChosen(int layer);
    void visibilityToggled(int layer);
    void allShown();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void place();
    QHBoxLayout* m_row = nullptr;
    std::vector<QToolButton*> m_buttons;
};
