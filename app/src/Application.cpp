#include "Application.h"
#include "Findings.h"

#include <QMessageBox>
#include <QTimer>
#include <exception>

bool Application::notify(QObject* receiver, QEvent* event) {
    try {
        return QApplication::notify(receiver, event);
    } catch (const std::exception& error) {
        failed(findings::inLanguage(error.what()));
        return false;
    }
}

void Application::guarded(const std::function<void()>& work) {
    auto* app = dynamic_cast<Application*>(QCoreApplication::instance());
    if (!app) return work();
    try {
        work();
    } catch (const std::exception& error) {
        app->failed(findings::inLanguage(error.what()));
    }
}

void Application::failed(const QString& what) {
    if (m_showing || what == m_last) return;
    m_last = what;
    m_showing = true;
    // Once the event is done: a window must not open in the middle of drawing.
    QTimer::singleShot(0, this, [this, what] {
        report(what);
        m_showing = false;
        QTimer::singleShot(5000, this, [this] { m_last.clear(); });
    });
}

void Application::report(const QString& what) {
    QMessageBox::warning(activeWindow(), applicationName(),
                         QCoreApplication::translate("Application", "This did not work: %1\n\nThe program goes on. Save the board under another name to be on the safe side.").arg(what));
}
