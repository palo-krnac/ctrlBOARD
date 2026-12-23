#pragma once

#include <QApplication>
#include <QString>

#include <functional>

// The application. An error nobody caught - in a command, a dialog, a drag - ends up here and is shown; without this the
// program would end with it, and with the work that was not saved. On macOS an error cannot pass through Qt: there only
// what runs in guarded() is caught, and for the rest main() keeps a copy of the board before the program ends.
class Application : public QApplication {
public:
    using QApplication::QApplication;
    bool notify(QObject* receiver, QEvent* event) override;
    // Does the work and shows the error it ends with, if any.
    static void guarded(const std::function<void()>& work);

protected:
    virtual void report(const QString& what);

private:
    void failed(const QString& what);
    QString m_last;         // the same error is not shown again and again, when it comes from drawing
    bool m_showing = false;
};
