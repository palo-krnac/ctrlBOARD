#include "TearOff.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QWidget>

TearOff::TearOff(QWidget* from, std::function<QString(QPoint)> name, std::function<void(QPoint, QPoint)> torn)
    : QObject(from), m_from(from), m_name(std::move(name)), m_torn(std::move(torn)) {
    from->installEventFilter(this);
}

void TearOff::stop() {
    m_title.clear();
    if (!m_carried) return;
    m_carried->deleteLater();
    m_carried = nullptr;
    QGuiApplication::restoreOverrideCursor();
}

bool TearOff::eventFilter(QObject* watched, QEvent* event) {
    if (watched != m_from) return false;
    switch (event->type()) {
        case QEvent::MouseButtonPress: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            stop();
            if (mouse->button() == Qt::LeftButton) {
                m_pressed = mouse->position().toPoint();
                m_title = m_name(m_pressed);
            }
            return false;
        }
        case QEvent::MouseMove: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (m_title.isEmpty() || !mouse->buttons().testFlag(Qt::LeftButton)) return false;
            // Out of the bar, not along it.
            const QPoint at = mouse->position().toPoint();
            if (!m_carried && !m_from->rect().adjusted(-24, -24, 24, 24).contains(at)) {
                m_carried = new QLabel(m_title, nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput);
                m_carried->setObjectName(QStringLiteral("tornTab"));
                m_carried->setAttribute(Qt::WA_ShowWithoutActivating);
                m_carried->setMargin(8);
                m_carried->setFrameShape(QFrame::Box);
                m_carried->adjustSize();
                m_carried->show();
                QGuiApplication::setOverrideCursor(Qt::ClosedHandCursor);
            }
            if (!m_carried) return false;
            m_carried->move(mouse->globalPosition().toPoint() + QPoint(14, 14));
            return true;
        }
        case QEvent::MouseButtonRelease: {
            if (!m_carried) {
                m_title.clear();
                return false;
            }
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const QPoint global = mouse->globalPosition().toPoint(), pressed = m_pressed;
            // Put back on the bar it came from: it stays.
            const bool back = m_from->rect().contains(mouse->position().toPoint());
            stop();
            if (!back) m_torn(pressed, global);
            return true;
        }
        case QEvent::ContextMenu:
        case QEvent::Hide:
            stop();
            return false;
        default: return false;
    }
}
