#pragma once

#include <QByteArray>
#include <QDialog>
#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

class QLabel;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QTreeWidget;

namespace ctrlboard::mcp {
class Server;
struct Session;
}  // namespace ctrlboard::mcp

// Plugins are programs of the user's that work on the open board: a folder with a plugin.json that says
// how to start the program. The program talks to the board over MCP on its standard input and output (one
// JSON-RPC message per line, the same tools as ctrlboard-cli mcp), so its edits show at once and can be
// undone. A plugin runs with the rights of the user: it is asked before a plugin runs for the first time.
namespace plugins {

struct Plugin {
    QString id;           // the name of its folder
    QString name;
    QString description;
    QString version;
    QString author;
    QStringList command;  // the program and its arguments; a first word naming a file of the plugin runs that file
    QString folder;       // where it is installed
};

// The folder plugins are installed in; the environment variable CTRLBOARD_PLUGINS names another one.
QString folder();
// A plugin from its plugin.json. Empty id and a reason in problem when the file is not a plugin.
Plugin parseManifest(const QByteArray& json, QString* problem = nullptr);
// The plugins installed in a folder, by name. Folders without a sound plugin.json are left out.
std::vector<Plugin> installed(const QString& pluginsFolder);
// Copies the plugin in `source` (a folder with plugin.json) into the plugins folder, replacing an older
// copy of the same plugin. Returns the plugin installed; empty id and a reason in problem otherwise.
Plugin install(const QString& source, const QString& pluginsFolder, QString* problem = nullptr);
// Takes an installed plugin away. Only a folder with a plugin.json of that id is removed.
bool remove(const QString& pluginsFolder, const QString& id);
// The program and the arguments to start, with a first word naming a file of the plugin made absolute.
QStringList commandLine(const Plugin& plugin);
// What the plugin is trusted as: its id, version and a checksum of its plugin.json. A plugin whose
// manifest changed is asked about again.
QString fingerprint(const Plugin& plugin);

// Runs one plugin and serves the board to it until it ends.
class Runner : public QObject {
    Q_OBJECT
public:
    Runner(ctrlboard::mcp::Session& session, QObject* parent = nullptr);
    ~Runner() override;
    // Starts the plugin. False, with the reason in log(), when it cannot be started.
    bool start(const Plugin& plugin);
    bool running() const;
    void stop();
    // Everything the plugin wrote on its error output, and what went wrong.
    QString log() const { return m_log; }
    int requests() const { return m_requests; }

signals:
    void finished(int exitCode, bool crashed);
    void logged(const QString& text);

private:
    void readOutput();
    void note(const QString& text);

    std::unique_ptr<ctrlboard::mcp::Server> m_server;
    QProcess* m_process = nullptr;
    QByteArray m_pending;
    QString m_log;
    int m_requests = 0;
};

}  // namespace plugins

class PluginsDialog : public QDialog {
    Q_OBJECT
public:
    PluginsDialog(ctrlboard::mcp::Session& session, const QString& pluginsFolder, QWidget* parent = nullptr);
    int pluginCount() const { return static_cast<int>(m_plugins.size()); }
    // Installs the plugin in a folder; false with the reason shown when it is not one.
    bool installFrom(const QString& source);
    void removePlugin(int index);
    // Runs a plugin; with `trusted` false the user is asked first unless this version was allowed before.
    void run(int index, bool trusted = false);
    bool busy() const;
    QString log() const;
    // True when a plugin was installed or removed: the menu of plugins wants building again.
    bool changed() const { return m_changed; }

private:
    void fill();
    int chosen() const;

    QString m_folder;
    std::vector<plugins::Plugin> m_plugins;
    QTreeWidget* m_list;
    QLabel* m_about;
    QPlainTextEdit* m_output;
    QPushButton* m_run;
    QPushButton* m_stop;
    QPushButton* m_remove;
    plugins::Runner* m_runner;
    bool m_changed = false;
};
