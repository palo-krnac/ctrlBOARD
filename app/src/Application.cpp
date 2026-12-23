#include "Application.h"

#include <QMessageBox>
#include <QTimer>
#include <exception>

bool Application::notify(QObject* receiver, QEvent* event) {
    try {
        return QApplication::notify(receiver, event);
    } catch (const std::exception& error) {
        const QString what = QString::fromUtf8(error.what());
        if (!m_showing && what != m_last) {
            m_last = what;
            m_showing = true;
            // Once the event is done: a window must not open in the middle of drawing.
            QTimer::singleShot(0, this, [this, what] {
                report(what);
                m_showing = false;
                QTimer::singleShot(5000, this, [this] { m_last.clear(); });
            });
        }
        return false;
    }
}

void Application::report(const QString& what) {
    QMessageBox::warning(activeWindow(), applicationName(),
                         QCoreApplication::translate("Application", "This did not work: %1\n\nThe program goes on. Save the board under another name to be on the safe side.").arg(what));
}
