#include "Plugins.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

#include "ctrlboard/mcp/Server.h"
#include "ctrlboard/mcp/Session.h"

namespace plugins {

namespace {

// A name that stays inside its folder.
bool plainId(const QString& id) {
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    return allowed.match(id).hasMatch() && !id.contains(QStringLiteral(".."));
}

QByteArray readAll(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool copyFolder(const QString& from, const QString& to) {
    if (!QDir().mkpath(to)) return false;
    QDirIterator it(from, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QFileInfo info = it.fileInfo();
        if (info.isSymLink()) continue;  // nothing from outside the plugin's own folder
        const QString target = to + QLatin1Char('/') + QDir(from).relativeFilePath(path);
        if (info.isDir()) {
            if (!QDir().mkpath(target)) return false;
        } else if (!QFile::copy(path, target)) {
            return false;
        } else {
            QFile::setPermissions(target, info.permissions());
        }
    }
    return true;
}

}  // namespace

QString folder() {
    if (qEnvironmentVariableIsSet("CTRLBOARD_PLUGINS")) return qEnvironmentVariable("CTRLBOARD_PLUGINS");
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/plugins");
}

Plugin parseManifest(const QByteArray& json, QString* problem) {
    Plugin plugin;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    const auto fail = [&](const QString& why) {
        if (problem) *problem = why;
        return Plugin{};
    };
    if (!document.isObject()) return fail(QObject::tr("plugin.json is not JSON: %1").arg(error.errorString()));
    const QJsonObject object = document.object();
    plugin.id = object.value(QStringLiteral("id")).toString();
    if (!plainId(plugin.id)) return fail(QObject::tr("The plugin needs an id of letters, digits, dots, dashes and underscores."));
    plugin.name = object.value(QStringLiteral("name")).toString(plugin.id);
    plugin.description = object.value(QStringLiteral("description")).toString();
    plugin.version = object.value(QStringLiteral("version")).toString();
    plugin.author = object.value(QStringLiteral("author")).toString();
    const QJsonValue command = object.value(QStringLiteral("command"));
    if (command.isString()) {
        plugin.command = QProcess::splitCommand(command.toString());
    } else {
        for (const QJsonValue& word : command.toArray()) {
            if (!word.isString()) return fail(QObject::tr("Every word of the command must be text."));
            plugin.command.push_back(word.toString());
        }
    }
    // The command for this system, when the plugin gives one: "command_windows", "command_macos", "command_linux".
#if defined(Q_OS_WIN)
    const QJsonValue own = object.value(QStringLiteral("command_windows"));
#elif defined(Q_OS_MACOS)
    const QJsonValue own = object.value(QStringLiteral("command_macos"));
#else
    const QJsonValue own = object.value(QStringLiteral("command_linux"));
#endif
    if (own.isString()) {
        plugin.command = QProcess::splitCommand(own.toString());
    } else if (own.isArray()) {
        plugin.command.clear();
        for (const QJsonValue& word : own.toArray()) plugin.command.push_back(word.toString());
    }
    if (plugin.command.isEmpty() || plugin.command.front().isEmpty()) return fail(QObject::tr("The plugin does not say what to start (command)."));
    if (problem) problem->clear();
    return plugin;
}

std::vector<Plugin> installed(const QString& pluginsFolder) {
    std::vector<Plugin> found;
    const QDir dir(pluginsFolder);
    for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        Plugin plugin = parseManifest(readAll(dir.filePath(name + QStringLiteral("/plugin.json"))));
        if (plugin.id.isEmpty() || plugin.id != name) continue;  // a folder that is not the plugin it says it is
        plugin.folder = dir.filePath(name);
        found.push_back(plugin);
    }
    std::sort(found.begin(), found.end(), [](const Plugin& a, const Plugin& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    return found;
}

Plugin install(const QString& source, const QString& pluginsFolder, QString* problem) {
    QString why;
    const Plugin plugin = parseManifest(readAll(source + QStringLiteral("/plugin.json")), &why);
    if (plugin.id.isEmpty()) {
        if (problem) *problem = why.isEmpty() ? QObject::tr("The folder has no plugin.json.") : why;
        return {};
    }
    const QString target = QDir(pluginsFolder).filePath(plugin.id);
    if (QFileInfo(source).canonicalFilePath() == QFileInfo(target).canonicalFilePath()) {
        if (problem) *problem = QObject::tr("The plugin is already installed from this folder.");
        return {};
    }
    // Copied beside first; the old copy goes only when the new one is whole.
    const QString fresh = target + QStringLiteral(".new");
    QDir(fresh).removeRecursively();
    if (!copyFolder(source, fresh)) {
        QDir(fresh).removeRecursively();
        if (problem) *problem = QObject::tr("The plugin could not be copied into %1.").arg(QDir::toNativeSeparators(pluginsFolder));
        return {};
    }
    QDir(target).removeRecursively();
    if (!QDir().rename(fresh, target)) {
        if (problem) *problem = QObject::tr("The plugin could not be copied into %1.").arg(QDir::toNativeSeparators(pluginsFolder));
        return {};
    }
    Plugin done = plugin;
    done.folder = target;
    return done;
}

bool remove(const QString& pluginsFolder, const QString& id) {
    if (!plainId(id)) return false;
    const QString path = QDir(pluginsFolder).filePath(id);
    if (parseManifest(readAll(path + QStringLiteral("/plugin.json"))).id != id) return false;
    return QDir(path).removeRecursively();
}

QStringList commandLine(const Plugin& plugin) {
    QStringList words = plugin.command;
    if (words.isEmpty()) return words;
    // Words that name a file of the plugin ("main.py", "bin/tool") are made absolute; others are left
    // for the system to find ("python3", "node").
    for (QString& word : words) {
        if (word.startsWith(QLatin1Char('-')) || QDir::isAbsolutePath(word)) continue;
        const QString inside = QDir(plugin.folder).filePath(word);
        if (QFileInfo(inside).isFile()) word = QDir::cleanPath(inside);
    }
    return words;
}

QString fingerprint(const Plugin& plugin) {
    const QByteArray manifest = readAll(plugin.folder + QStringLiteral("/plugin.json"));
    return plugin.id + QLatin1Char('@') + plugin.version + QLatin1Char('#') +
           QString::fromLatin1(QCryptographicHash::hash(manifest, QCryptographicHash::Sha256).toHex().left(16));
}

Runner::Runner(ctrlboard::mcp::Session& session, QObject* parent)
    : QObject(parent), m_server(std::make_unique<ctrlboard::mcp::Server>(session)) {}

Runner::~Runner() { stop(); }

bool Runner::running() const { return m_process && m_process->state() != QProcess::NotRunning; }

void Runner::note(const QString& text) {
    m_log += text;
    if (!text.endsWith(QLatin1Char('\n'))) m_log += QLatin1Char('\n');
    emit logged(text);
}

bool Runner::start(const Plugin& plugin) {
    if (running()) return false;
    m_log.clear();
    m_pending.clear();
    m_requests = 0;
    const QStringList words = commandLine(plugin);
    if (words.isEmpty()) {
        note(tr("The plugin does not say what to start."));
        return false;
    }
    delete m_process;
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(plugin.folder);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("CTRLBOARD_PLUGIN"), plugin.id);
    environment.insert(QStringLiteral("CTRLBOARD_PLUGIN_FOLDER"), QDir::toNativeSeparators(plugin.folder));
    m_process->setProcessEnvironment(environment);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &Runner::readOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        note(QString::fromUtf8(m_process->readAllStandardError()));
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        readOutput();
        const QByteArray rest = m_process->readAllStandardError();
        if (!rest.isEmpty()) note(QString::fromUtf8(rest));
        emit finished(code, status == QProcess::CrashExit);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this, words](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            note(tr("%1 could not be started. Is it installed and on the PATH?").arg(words.front()));
            emit finished(-1, true);
        }
    });
    m_process->start(words.front(), words.mid(1));
    return true;
}

void Runner::readOutput() {
    if (!m_process) return;
    m_pending += m_process->readAllStandardOutput();
    int end;
    while ((end = static_cast<int>(m_pending.indexOf('\n'))) >= 0) {
        const QByteArray line = m_pending.left(end).trimmed();
        m_pending.remove(0, end + 1);
        if (line.isEmpty()) continue;
        ++m_requests;
        const std::string answer = m_server->handleMessage(line.toStdString());
        if (!answer.empty() && m_process->state() == QProcess::Running) {
            m_process->write(QByteArray::fromStdString(answer) + '\n');
        }
    }
}

void Runner::stop() {
    if (!running()) return;
    m_process->closeWriteChannel();
    m_process->terminate();
    if (!m_process->waitForFinished(2000)) {
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

}  // namespace plugins

PluginsDialog::PluginsDialog(ctrlboard::mcp::Session& session, const QString& pluginsFolder, QWidget* parent)
    : QDialog(parent), m_folder(pluginsFolder), m_runner(new plugins::Runner(session, this)) {
    setWindowTitle(tr("Plugins"));
    resize(760, 520);
    auto* layout = new QVBoxLayout(this);
    auto* about = new QLabel(tr("A plugin is a program of yours that works on the open board through the same tools as AI agents "
                                "(MCP). What it changes shows at once and can be undone. A plugin is a folder with a "
                                "plugin.json; see docs/PLUGINS.md."),
                             this);
    about->setWordWrap(true);
    layout->addWidget(about);
    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("plugins"));
    m_list->setHeaderLabels({tr("Plugin"), tr("Version"), tr("Author")});
    m_list->setRootIsDecorated(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_list, 2);
    m_about = new QLabel(this);
    m_about->setWordWrap(true);
    layout->addWidget(m_about);
    m_output = new QPlainTextEdit(this);
    m_output->setObjectName(QStringLiteral("pluginOutput"));
    m_output->setReadOnly(true);
    m_output->setPlaceholderText(tr("What the plugin writes on its error output shows here."));
    layout->addWidget(m_output, 1);

    auto* buttons = new QHBoxLayout;
    m_run = new QPushButton(tr("Run"), this);
    m_stop = new QPushButton(tr("Stop"), this);
    auto* add = new QPushButton(tr("Install from a Folder..."), this);
    m_remove = new QPushButton(tr("Remove"), this);
    auto* open = new QPushButton(tr("Open the Plugins Folder"), this);
    auto* close = new QPushButton(tr("Close"), this);
    for (QPushButton* button : {m_run, m_stop, add, m_remove, open}) buttons->addWidget(button);
    buttons->addStretch();
    buttons->addWidget(close);
    layout->addLayout(buttons);

    connect(m_list, &QTreeWidget::currentItemChanged, this, [this] {
        const int index = chosen();
        m_about->setText(index >= 0 ? m_plugins[static_cast<std::size_t>(index)].description : QString());
        m_run->setEnabled(index >= 0 && !busy());
        m_remove->setEnabled(index >= 0 && !busy());
    });
    connect(m_run, &QPushButton::clicked, this, [this] { run(chosen()); });
    connect(m_stop, &QPushButton::clicked, this, [this] { m_runner->stop(); });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        const int index = chosen();
        if (index < 0) return;
        if (QMessageBox::question(this, tr("Remove Plugin"), tr("Remove %1 and its folder?").arg(m_plugins[static_cast<std::size_t>(index)].name)) ==
            QMessageBox::Yes) {
            removePlugin(index);
        }
    });
    connect(add, &QPushButton::clicked, this, [this] {
        const QString source = QFileDialog::getExistingDirectory(this, tr("Folder of the Plugin"));
        if (!source.isEmpty()) installFrom(source);
    });
    connect(open, &QPushButton::clicked, this, [this] {
        QDir().mkpath(m_folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_folder));
    });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_runner, &plugins::Runner::logged, this, [this](const QString& text) {
        m_output->moveCursor(QTextCursor::End);
        m_output->insertPlainText(text.endsWith(QLatin1Char('\n')) ? text : text + QLatin1Char('\n'));
    });
    connect(m_runner, &plugins::Runner::finished, this, [this](int code, bool crashed) {
        m_output->appendPlainText(crashed ? tr("The plugin stopped unexpectedly.")
                                          : tr("The plugin finished (exit code %1, %2 requests).").arg(code).arg(m_runner->requests()));
        m_stop->setEnabled(false);
        m_run->setEnabled(chosen() >= 0);
        m_remove->setEnabled(chosen() >= 0);
    });
    m_stop->setEnabled(false);
    fill();
}

void PluginsDialog::fill() {
    m_plugins = plugins::installed(m_folder);
    m_list->clear();
    for (const plugins::Plugin& plugin : m_plugins) {
        auto* item = new QTreeWidgetItem({plugin.name, plugin.version, plugin.author});
        item->setToolTip(0, QDir::toNativeSeparators(plugin.folder));
        m_list->addTopLevelItem(item);
    }
    if (!m_plugins.empty()) m_list->setCurrentItem(m_list->topLevelItem(0));
    const bool any = chosen() >= 0;
    m_run->setEnabled(any && !busy());
    m_remove->setEnabled(any && !busy());
    if (m_plugins.empty()) m_about->setText(tr("No plugins are installed in %1.").arg(QDir::toNativeSeparators(m_folder)));
}

int PluginsDialog::chosen() const {
    QTreeWidgetItem* item = m_list->currentItem();
    return item ? m_list->indexOfTopLevelItem(item) : -1;
}

bool PluginsDialog::busy() const { return m_runner->running(); }

QString PluginsDialog::log() const { return m_output->toPlainText(); }

bool PluginsDialog::installFrom(const QString& source) {
    QString problem;
    QDir().mkpath(m_folder);
    const plugins::Plugin done = plugins::install(source, m_folder, &problem);
    if (done.id.isEmpty()) {
        m_output->appendPlainText(problem);
        if (isVisible()) QMessageBox::warning(this, tr("Install Plugin"), problem);
        return false;
    }
    m_changed = true;
    fill();
    for (int i = 0; i < pluginCount(); ++i) {
        if (m_plugins[static_cast<std::size_t>(i)].id == done.id) m_list->setCurrentItem(m_list->topLevelItem(i));
    }
    m_output->appendPlainText(tr("%1 %2 is installed.").arg(done.name, done.version));
    return true;
}

void PluginsDialog::removePlugin(int index) {
    if (index < 0 || index >= pluginCount() || busy()) return;
    if (plugins::remove(m_folder, m_plugins[static_cast<std::size_t>(index)].id)) {
        m_changed = true;
        fill();
    }
}

void PluginsDialog::run(int index, bool trusted) {
    if (index < 0 || index >= pluginCount() || busy()) return;
    const plugins::Plugin& plugin = m_plugins[static_cast<std::size_t>(index)];
    QSettings settings;
    const QString key = QStringLiteral("plugins/trusted/") + plugin.id;
    const QString print = plugins::fingerprint(plugin);
    if (!trusted && settings.value(key).toString() != print) {
        QMessageBox ask(QMessageBox::Warning, tr("Run Plugin"),
                        tr("%1 is a program that runs on this computer with your rights and can change the open board. "
                           "Run it only when you know where it comes from.\n\nIt starts: %2")
                            .arg(plugin.name, plugins::commandLine(plugin).join(QLatin1Char(' '))),
                        QMessageBox::NoButton, this);
        QPushButton* once = ask.addButton(tr("Run"), QMessageBox::AcceptRole);
        QPushButton* always = ask.addButton(tr("Run, and Do Not Ask Again for This Version"), QMessageBox::AcceptRole);
        ask.addButton(QMessageBox::Cancel);
        ask.exec();
        if (ask.clickedButton() == always) settings.setValue(key, print);
        else if (ask.clickedButton() != once) return;
    }
    m_output->clear();
    m_output->appendPlainText(tr("Running %1...").arg(plugin.name));
    if (m_runner->start(plugin)) {
        m_stop->setEnabled(true);
        m_run->setEnabled(false);
        m_remove->setEnabled(false);
    }
}
