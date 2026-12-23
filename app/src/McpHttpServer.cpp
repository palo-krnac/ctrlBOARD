#include "McpHttpServer.h"

#include <algorithm>
#include <array>

#include <QHostAddress>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

namespace {

// How long a client that was refused in the middle of its request may still send before the connection is closed:
// closed at once, the answer would be lost to it.
constexpr int kLingerMs = 1000;

bool thisComputer(const QString& host) {
    return host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost") || host == QLatin1String("::1");
}

// A web page in a browser must not reach the board: only requests without
// an Origin header (programs) or from this computer are served.
bool originAllowed(const QByteArray& origin) {
    if (origin.isEmpty()) {
        return true;
    }
    // The whole name of the computer is compared: http://localhost.example.com is somebody else's.
    const QUrl from(QString::fromLatin1(origin), QUrl::StrictMode);
    return from.isValid() && (from.scheme() == QLatin1String("http") || from.scheme() == QLatin1String("https")) && thisComputer(from.host());
}

// The name the client thinks it talks to. A web page whose name was made to lead to this computer (DNS rebinding)
// sends its own name here.
bool hostAllowed(const QByteArray& host) {
    const QUrl to(QStringLiteral("http://") + QString::fromLatin1(host), QUrl::StrictMode);
    return to.isValid() && to.userInfo().isEmpty() && to.path().isEmpty() && thisComputer(to.host());
}

// Compared to the end whatever the first difference, so that the time taken says nothing about the key.
bool sameKey(const QByteArray& given, const QByteArray& key) {
    if (key.isEmpty() || given.size() != key.size()) return false;
    unsigned char difference = 0;
    for (qsizetype i = 0; i < key.size(); ++i) difference |= static_cast<unsigned char>(given[i] ^ key[i]);
    return difference == 0;
}

}  // namespace

McpHttpServer::McpHttpServer(ctrlboard::mcp::Session& session, const QString& key, QObject* parent)
    : QObject(parent), m_server(session), m_listener(new QTcpServer(this)), m_key(key.toLatin1()), m_later(new QTimer(this)) {
    m_later->setSingleShot(true);
    connect(m_later, &QTimer::timeout, this, &McpHttpServer::work);
    connect(m_listener, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket* socket = m_listener->nextPendingConnection()) accept(socket);
    });
}

McpHttpServer::~McpHttpServer() {
    // The sockets are closed by their parent; what they say of it must not reach what is gone by then.
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) it.key()->disconnect(this);
}

QString McpHttpServer::newKey() {
    std::array<quint32, 8> random{};
    QRandomGenerator::system()->generate(random.begin(), random.end());
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(random.data()), sizeof random).toHex());
}

void McpHttpServer::setLimits(const Limits& limits) { m_limits = limits; }

bool McpHttpServer::start(quint16 port) {
    for (int tried = port; tried < port + 10 && tried <= 65535; ++tried) {
        if (m_listener->listen(QHostAddress::LocalHost, static_cast<quint16>(tried))) {
            return true;
        }
    }
    return false;
}

QString McpHttpServer::address() const {
    return m_listener->isListening() ? QStringLiteral("http://127.0.0.1:%1/mcp").arg(m_listener->serverPort()) : QString();
}

void McpHttpServer::accept(QTcpSocket* socket) {
    const bool room = m_clients.size() < m_limits.clients;
    // No more than this waits in the socket: a client that sends without end is held up, not taken into memory.
    socket->setReadBufferSize(256 * 1024);
    Client client;
    client.patience = new QTimer(socket);
    client.patience->setSingleShot(true);
    m_clients.insert(socket, client);
    connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
        m_clients.remove(socket);
        socket->deleteLater();
    });
    connect(client.patience, &QTimer::timeout, this, [this, socket] {
        // While a long command held the program up, the rest may have come and not been looked at yet.
        if (m_clients.contains(socket) && !m_clients[socket].answered) readFrom(socket);
        if (m_clients.contains(socket) && !m_clients[socket].answered) refuse(socket, 408, "Request Timeout", "The request did not arrive in time");
    });
    connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readFrom(socket); });
    if (!room) {
        refuse(socket, 503, "Service Unavailable", "Too many connections at once", "Retry-After: 1\r\n");
        return;
    }
    client.patience->start(m_limits.headerMs);
    if (socket->bytesAvailable() > 0) readFrom(socket);
}

void McpHttpServer::respond(QTcpSocket* socket, int status, const QByteArray& reason, const QByteArray& body,
                            const QByteArray& extraHeaders) {
    const auto client = m_clients.find(socket);
    if (client == m_clients.end()) return;
    client->answered = true;
    client->buffer = {};
    client->patience->stop();
    QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n";
    if (!body.isEmpty()) {
        response += "Content-Type: application/json\r\n";
    }
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n" + extraHeaders + "Connection: close\r\n\r\n" + body;
    socket->write(response);
    if (status < 400) {
        socket->disconnectFromHost();
    } else {
        socket->flush();
        QTimer::singleShot(kLingerMs, socket, [socket] { socket->disconnectFromHost(); });
    }
}

void McpHttpServer::refuse(QTcpSocket* socket, int status, const QByteArray& reason, const char* why, const QByteArray& extraHeaders) {
    respond(socket, status, reason, "{\"error\":\"" + QByteArray(why) + "\"}", extraHeaders);
}

bool McpHttpServer::readHeaders(QTcpSocket* socket, Client& client, const QByteArray& head) {
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
    const QByteArray method = request.value(0);
    const QByteArray path = request.value(1).split('?').value(0);
    const auto bad = [&](const char* why) {
        refuse(socket, 400, "Bad Request", why);
        return false;
    };
    if (request.size() != 3 || !request[2].startsWith("HTTP/1.")) return bad("Not an HTTP/1.1 request");

    // Each of these at most once: of two, another program on the way could go by the other.
    QHash<QByteArray, QByteArray> headers;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const qsizetype colon = lines[i].indexOf(':');
        if (colon <= 0) return bad("A header without a name");
        const QByteArray name = lines[i].left(colon).toLower();
        const QByteArray value = lines[i].mid(colon + 1).trimmed();
        if (name.contains(' ') || name.contains('\t')) return bad("A header with a space in its name");
        static const QList<QByteArray> single = {"host", "origin", "authorization", "content-length", "transfer-encoding"};
        if (single.contains(name) && headers.contains(name) && headers[name] != value) return bad("A header is there twice and differs");
        headers.insert(name, value);
    }

    if (!hostAllowed(headers.value("host")) || !originAllowed(headers.value("origin"))) {
        refuse(socket, 403, "Forbidden", "Only programs of this computer are served");
        return false;
    }
    const QByteArray authorization = headers.value("authorization");
    if (authorization.left(7).toLower() != "bearer " || !sameKey(authorization.mid(7).trimmed(), m_key)) {
        refuse(socket, 401, "Unauthorized", "The key of ctrlBOARD is needed: Authorization: Bearer <key>, see Tools, AI Agent (MCP) in the program",
               "WWW-Authenticate: Bearer realm=\"ctrlBOARD\"\r\n");
        return false;
    }
    if (path != "/mcp") {
        refuse(socket, 404, "Not Found", "The address ends in /mcp");
        return false;
    }
    if (method == "DELETE") {
        respond(socket, 200, "OK");  // the end of a session: there is nothing to free
        return false;
    }
    if (method != "POST") {
        // No stream of server messages is offered: every answer comes with its request.
        refuse(socket, 405, "Method Not Allowed", "Only POST and DELETE", "Allow: POST, DELETE\r\n");
        return false;
    }
    if (headers.contains("transfer-encoding") || !headers.contains("content-length")) {
        refuse(socket, 411, "Length Required", "The body needs a Content-Length");
        return false;
    }
    const QByteArray digits = headers.value("content-length");
    if (digits.isEmpty() || !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        return bad("Content-Length is not a number");
    }
    bool fits = false;
    const qlonglong length = digits.toLongLong(&fits);
    if (!fits || length > m_limits.body) {
        refuse(socket, 413, "Payload Too Large", "The body is too large");
        return false;
    }
    if (headers.value("expect").toLower() == "100-continue") socket->write("HTTP/1.1 100 Continue\r\n\r\n");
    client.body = static_cast<qsizetype>(length);
    client.patience->start(m_limits.requestMs);
    return true;
}

void McpHttpServer::readFrom(QTcpSocket* socket) {
    const auto found = m_clients.find(socket);
    if (found == m_clients.end()) return;
    Client& client = *found;
    if (client.answered) {
        socket->readAll();
        return;
    }
    // The socket holds back what is over its buffer until this is taken, so it is asked until nothing is left.
    while (socket->bytesAvailable() > 0) {
        client.buffer += socket->readAll();
        if (client.body < 0) {
            const qsizetype end = client.buffer.indexOf("\r\n\r\n");
            if (end > m_limits.headers || (end < 0 && client.buffer.size() > m_limits.headers)) {
                refuse(socket, 431, "Request Header Fields Too Large", "The headers are too large");
                return;
            }
            if (end < 0) continue;  // the headers are not complete yet
            const QByteArray head = client.buffer.left(end);
            client.buffer.remove(0, end + 4);
            if (!readHeaders(socket, client, head)) return;
        }
        if (client.buffer.size() >= client.body) break;
    }
    if (client.body < 0 || client.buffer.size() < client.body) return;
    client.buffer.truncate(client.body);
    client.patience->stop();
    client.answered = true;   // one request for each connection
    Request request{socket, std::move(client.buffer), {}};
    request.since.start();
    m_waiting.push_back(std::move(request));
    client.buffer = {};
    work();
}

// One request after another: a command that lets the window work meanwhile (the autorouter) must not be
// overtaken by the next one, which would change the board under its hands.
void McpHttpServer::work() {
    if (m_working) return;
    m_working = true;
    const QPointer<McpHttpServer> self(this);
    while (self && !m_waiting.empty()) {
        if (m_busy && m_busy()) {
            // Whoever has waited too long is told so; the others are looked at again soon.
            while (!m_waiting.empty() && m_waiting.front().since.elapsed() > m_limits.busyMs) {
                if (QTcpSocket* socket = m_waiting.front().socket) {
                    refuse(socket, 503, "Service Unavailable", "The person at the window is in the middle of an edit or has a dialog open. Nothing was done; try again in a moment",
                           "Retry-After: 5\r\n");
                }
                m_waiting.pop_front();
            }
            if (!m_waiting.empty()) m_later->start(50);
            break;
        }
        const Request request = std::move(m_waiting.front());
        m_waiting.pop_front();
        if (!request.socket) continue;   // gone before its turn came: nobody waits for the answer
        bool unreadable = false;
        const std::string answer = m_server.handleMessage(request.body.toStdString(), &unreadable);
        if (!self) return;
        if (!request.socket) continue;
        if (answer.empty()) {
            respond(request.socket, 202, "Accepted");  // notifications have no answer
        } else {
            respond(request.socket, unreadable ? 400 : 200, unreadable ? "Bad Request" : "OK", QByteArray::fromStdString(answer));
        }
    }
    if (self) m_working = false;
}
