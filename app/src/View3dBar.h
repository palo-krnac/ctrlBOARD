#pragma once

#include <QFrame>
#include <vector>

class BoardView;
class QButtonGroup;
class QDoubleSpinBox;
class QLabel;
class QSlider;
class QToolButton;

// What the 3D view is looked at with, in its upper left corner: the sides to look from, the cut through the
// board and its enclosure with the place of the plane, and how much of the enclosure, of the components and of
// the board is seen through. There only while the view shows 3D.
class View3dBar : public QFrame {
    Q_OBJECT
public:
    explicit View3dBar(BoardView* view);

    struct Side {
        const char* name;   // for tr()
        double yaw, pitch;
    };
    static const std::vector<Side>& sides();
    // Turns the cut on in the middle of what is seen, or off.
    static void toggleSection(BoardView* view, bool on);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refresh();
    void place();

    BoardView* m_view;
    QToolButton* m_cut;
    QToolButton* m_glass;
    QWidget* m_cutRow;
    QWidget* m_glassRows;
    QButtonGroup* m_axis;
    QToolButton* m_flip;
    QSlider* m_place;
    QDoubleSpinBox* m_at;
    QSlider* m_through[3];
    QLabel* m_percent[3];
    bool m_busy = false;
};
