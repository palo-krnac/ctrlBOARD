#pragma once

#include <deque>
#include <functional>

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

#include "ctrlboard/mcp/Server.h"
#include "ctrlboard/mcp/Session.h"

class QTcpServer;
class QTcpSocket;
class QTimer;

// Serves the open board to AI agents over the MCP "streamable HTTP"
// transport, on this computer only (127.0.0.1). The agent posts JSON-RPC
// messages to /mcp and gets the answer in the response. It works on the
// same session as the window, so its edits show at once and can be undone
// with Ctrl+Z.
//
// Other programs of this computer, and web pages in its browser, can reach the port too. Every request
// must therefore carry the key ("Authorization: Bearer ..."), and nothing of its body is taken in before
// the key, the Host, the Origin and the length are found right.
class McpHttpServer : public QObject {
    Q_OBJECT

public:
    // What one client may cost: how much is read, for how long is waited, how many are there at once.
    struct Limits {
        qsizetype headers = 16 * 1024;
        qsizetype body = 64 * 1024 * 1024;
        int clients = 16;
        int headerMs = 10'000;     // until the headers are there
        int requestMs = 60'000;    // until the whole request is there
        int busyMs = 20'000;       // for the person at the window to end what they are in the middle of
    };

    // Without a key (empty) nothing is served.
    McpHttpServer(ctrlboard::mcp::Session& session, const QString& key, QObject* parent = nullptr);
    ~McpHttpServer() override;

    // Listens on the first free port from `port` upwards. False when none of
    // the next ten is free.
    bool start(quint16 port);
    // "http://127.0.0.1:8765/mcp", or empty when not listening.
    QString address() const;

    // Requests with the key before are refused from now on.
    void setKey(const QString& key) { m_key = key.toLatin1(); }
    void setLimits(const Limits& limits);
    // Says whether somebody is in the middle of an edit by hand (a drag, a track being drawn). Requests wait for
    // the end of it, and are sent away when it takes too long.
    void setBusy(std::function<bool()> busy) { m_busy = std::move(busy); }

    // A key nobody can guess: 256 bits from the system's source of random numbers, as text.
    static QString newKey();

private:
    struct Client {
        QByteArray buffer;
        qsizetype body = -1;       // the length of the body; -1: the headers are not read yet
        bool answered = false;     // what still comes is thrown away
        QTimer* patience = nullptr;
    };
    struct Request {
        QPointer<QTcpSocket> socket;
        QByteArray body;
        QElapsedTimer since;
    };

    void accept(QTcpSocket* socket);
    void readFrom(QTcpSocket* socket);
    // The headers of a request; false when it was answered (refused, or done) because of them.
    bool readHeaders(QTcpSocket* socket, Client& client, const QByteArray& head);
    void work();
    void respond(QTcpSocket* socket, int status, const QByteArray& reason, const QByteArray& body = {},
                 const QByteArray& extraHeaders = {});
    void refuse(QTcpSocket* socket, int status, const QByteArray& reason, const char* why, const QByteArray& extraHeaders = {});

    ctrlboard::mcp::Server m_server;
    QTcpServer* m_listener;
    QByteArray m_key;
    Limits m_limits;
    QHash<QTcpSocket*, Client> m_clients;
    std::deque<Request> m_waiting;   // whole requests, done one after another
    bool m_working = false;
    std::function<bool()> m_busy;
    QTimer* m_later;             // looks again whether the window is free
};
