#pragma once

#include <QObject>
#include <QPoint>
#include <functional>

class QLabel;
class QTabBar;
class QTreeWidget;
class QWidget;

// Tabs - and the documents in the project tree - are torn out with the mouse: press one, pull it away and let it go
// where its own window is to be, on the next monitor for example. While it is pulled its name goes with the mouse.
class TearOff : public QObject {
    Q_OBJECT
public:
    // `name`: what is under this point of the widget, empty when nothing there can be torn out. `torn`: it was let go
    // at this place of the screen; the point is where it was pressed.
    TearOff(QWidget* from, std::function<QString(QPoint)> name, std::function<void(QPoint, QPoint)> torn);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void stop();
    QWidget* m_from;
    std::function<QString(QPoint)> m_name;
    std::function<void(QPoint, QPoint)> m_torn;
    QPoint m_pressed;
    QString m_title;
    QLabel* m_carried = nullptr;
};
