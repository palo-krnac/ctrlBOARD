#pragma once

#include <functional>

#include <QDialog>

class McpHttpServer;
class QLineEdit;
class QPlainTextEdit;

// How an AI agent is let in to the open board: the address, the key it must send, and the entry for
// the settings of an MCP client. A new key shuts out every agent that has the old one.
class AgentDialog : public QDialog {
    Q_OBJECT
public:
    // Switches the server on or off, now and for the next start, and gives the one that runs (null: none).
    using Switch = std::function<McpHttpServer*(bool on)>;
    // `server` may be null (switched off) or not listening.
    explicit AgentDialog(McpHttpServer* server, Switch turn = {}, QWidget* parent = nullptr);

private:
    void showKey(const QString& key);
    void showServer();

    McpHttpServer* m_server;
    QLineEdit* m_address;
    QLineEdit* m_key;
    QPlainTextEdit* m_command;
};
