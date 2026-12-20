#include "Git.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace git {

QString Result::problem() const {
    QStringList lines = (err.trimmed().isEmpty() ? out : err).trimmed().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    while (lines.size() > 6) lines.removeFirst();
    return lines.join(QLatin1Char('\n'));
}

QString executable() {
    QString found = QStandardPaths::findExecutable(QStringLiteral("git"));
#ifdef Q_OS_WIN
    // Git for Windows, when it was not put on the PATH.
    if (found.isEmpty()) {
        for (const QString& folder : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("ProgramW6432"), qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Programs")}) {
            const QString candidate = folder + QStringLiteral("/Git/cmd/git.exe");
            if (!folder.isEmpty() && QFileInfo::exists(candidate)) return candidate;
        }
    }
#endif
    return found;
}

Result run(const QStringList& args, const QString& folder, QWidget* busy, const QString& label, int timeoutMs) {
    Result result;
    const QString program = executable();
    if (program.isEmpty()) {
        result.err = QCoreApplication::translate("Git", "Git is not installed on this computer.");
        return result;
    }
    QProcess process;
    process.setProgram(program);
    process.setArguments(args);
    if (!folder.isEmpty()) process.setWorkingDirectory(folder);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));   // no question in a terminal nobody sees
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process.setProcessEnvironment(environment);
    QEventLoop loop;
    QObject::connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
    QObject::connect(&process, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
    QProgressDialog* window = nullptr;
    if (busy) {
        window = new QProgressDialog(label, QCoreApplication::translate("Git", "Cancel"), 0, 0, busy);
        window->setWindowTitle(QStringLiteral("Git"));
        window->setWindowModality(Qt::WindowModal);
        window->setMinimumDuration(300);
        QObject::connect(window, &QProgressDialog::canceled, &process, [&process] { process.kill(); });
    }
    QTimer limit;
    limit.setSingleShot(true);
    QObject::connect(&limit, &QTimer::timeout, &process, [&process] { process.kill(); });
    limit.start(timeoutMs);
    process.start();
    if (process.waitForStarted(10000)) {
        if (process.state() != QProcess::NotRunning) loop.exec();
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(3000);
    }
    delete window;
    result.out = QString::fromUtf8(process.readAllStandardOutput());
    result.err = QString::fromUtf8(process.readAllStandardError());
    result.code = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    if (result.code == -1 && result.err.isEmpty()) result.err = QCoreApplication::translate("Git", "Git was stopped.");
    return result;
}

QString topLevel(const QString& path) {
    if (executable().isEmpty() || path.isEmpty()) return {};
    const QFileInfo info(path);
    const QString folder = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    if (!QDir(folder).exists()) return {};
    const Result result = run({QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")}, folder, nullptr, {}, 10000);
    return result.ok() ? QDir::cleanPath(result.out.trimmed()) : QString();
}

QStringList files(const QString& root) {
    const Result result = run({QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--cached"), QStringLiteral("--others"), QStringLiteral("--exclude-standard")}, root, nullptr, {}, 30000);
    if (!result.ok()) return {};
    QStringList all = result.out.split(QChar(0), Qt::SkipEmptyParts);
    all.removeDuplicates();
    all.sort(Qt::CaseInsensitive);
    return all;
}

QHash<QString, QString> status(const QString& root) {
    QHash<QString, QString> changed;
    const Result result = run({QStringLiteral("status"), QStringLiteral("--porcelain=v1"), QStringLiteral("-z"), QStringLiteral("--untracked-files=all")}, root, nullptr, {}, 30000);
    if (!result.ok()) return changed;
    const QStringList entries = result.out.split(QChar(0), Qt::SkipEmptyParts);
    for (int i = 0; i < entries.size(); ++i) {
        const QString& entry = entries[i];
        if (entry.size() < 4) continue;
        const QString code = entry.left(2), file = entry.mid(3);
        QString kind;
        if (code == QStringLiteral("??")) kind = QStringLiteral("?");
        else if (code.contains(QLatin1Char('U')) || code == QStringLiteral("AA") || code == QStringLiteral("DD")) kind = QStringLiteral("U");
        else if (code.contains(QLatin1Char('D'))) kind = QStringLiteral("D");
        else if (code.contains(QLatin1Char('A'))) kind = QStringLiteral("A");
        else kind = QStringLiteral("M");
        changed.insert(file, kind);
        if (code.contains(QLatin1Char('R')) || code.contains(QLatin1Char('C'))) ++i;   // the old name follows
    }
    return changed;
}

QString branch(const QString& root) {
    const Result result = run({QStringLiteral("branch"), QStringLiteral("--show-current")}, root, nullptr, {}, 10000);
    return result.ok() ? result.out.trimmed() : QString();
}

void aheadBehind(const QString& root, int& ahead, int& behind) {
    ahead = behind = 0;
    const Result result = run({QStringLiteral("rev-list"), QStringLiteral("--left-right"), QStringLiteral("--count"), QStringLiteral("HEAD...@{upstream}")}, root, nullptr, {}, 10000);
    if (!result.ok()) return;
    const QStringList parts = result.out.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (parts.size() == 2) {
        ahead = parts[0].toInt();
        behind = parts[1].toInt();
    }
}

QString nameFromUrl(const QString& url) {
    QString name = url.trimmed();
    while (name.endsWith(QLatin1Char('/'))) name.chop(1);
    name = name.section(QRegularExpression(QStringLiteral("[/:]")), -1);
    if (name.endsWith(QStringLiteral(".git"), Qt::CaseInsensitive)) name.chop(4);
    return name.isEmpty() ? QStringLiteral("project") : name;
}

}  // namespace git
