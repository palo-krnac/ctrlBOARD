#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>

#include "ctrlboard/mcp/Server.h"
#include "ctrlboard/mcp/Session.h"

class QTcpServer;
class QTcpSocket;

// Serves the open board to AI agents over the MCP "streamable HTTP"
// transport, on this computer only (127.0.0.1). The agent posts JSON-RPC
// messages to /mcp and gets the answer in the response. It works on the
// same session as the window, so its edits show at once and can be undone
// with Ctrl+Z.
class McpHttpServer : public QObject {
    Q_OBJECT

public:
    explicit McpHttpServer(ctrlboard::mcp::Session& session, QObject* parent = nullptr);

    // Listens on the first free port from `port` upwards. False when none of
    // the next ten is free.
    bool start(quint16 port);
    // "http://127.0.0.1:8765/mcp", or empty when not listening.
    QString address() const;

private:
    void readFrom(QTcpSocket* socket);
    void respond(QTcpSocket* socket, int status, const QByteArray& reason, const QByteArray& body,
                 const QByteArray& extraHeaders = {});

    ctrlboard::mcp::Server m_server;
    QTcpServer* m_listener;
    QHash<QTcpSocket*, QByteArray> m_buffers;
};
