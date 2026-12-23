#pragma once

#include <QApplication>
#include <QString>

// The application. An error nobody caught - in a command, a dialog, a call of an AI agent - ends up here and is shown;
// without this the program would end with it, and with the work that was not saved.
class Application : public QApplication {
public:
    using QApplication::QApplication;
    bool notify(QObject* receiver, QEvent* event) override;

protected:
    virtual void report(const QString& what);

private:
    QString m_last;         // the same error is not shown again and again, when it comes from drawing
    bool m_showing = false;
};
