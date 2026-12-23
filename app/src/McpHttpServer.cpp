#include "McpHttpServer.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

namespace {

constexpr qsizetype kLargestRequest = 64 * 1024 * 1024;

// A web page in a browser must not reach the board: only requests without
// an Origin header (programs) or from this computer are served.
bool originAllowed(const QByteArray& origin) {
    if (origin.isEmpty()) {
        return true;
    }
    // The whole name of the computer is compared: http://localhost.example.com is somebody else's.
    const QUrl from(QString::fromLatin1(origin), QUrl::StrictMode);
    const QString host = from.host();
    return from.isValid() && (from.scheme() == QLatin1String("http") || from.scheme() == QLatin1String("https")) &&
           (host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost") || host == QLatin1String("::1"));
}

}  // namespace

McpHttpServer::McpHttpServer(ctrlboard::mcp::Session& session, QObject* parent)
    : QObject(parent), m_server(session), m_listener(new QTcpServer(this)) {
    connect(m_listener, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket* socket = m_listener->nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readFrom(socket); });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                m_buffers.remove(socket);
                socket->deleteLater();
            });
        }
    });
}

bool McpHttpServer::start(quint16 port) {
    for (quint16 tried = port; tried < port + 10; ++tried) {
        if (m_listener->listen(QHostAddress::LocalHost, tried)) {
            return true;
        }
    }
    return false;
}

QString McpHttpServer::address() const {
    return m_listener->isListening() ? QStringLiteral("http://127.0.0.1:%1/mcp").arg(m_listener->serverPort()) : QString();
}

void McpHttpServer::respond(QTcpSocket* socket, int status, const QByteArray& reason, const QByteArray& body,
                            const QByteArray& extraHeaders) {
    QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n";
    if (!body.isEmpty()) {
        response += "Content-Type: application/json\r\n";
    }
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n" + extraHeaders + "Connection: close\r\n\r\n" + body;
    socket->write(response);
    socket->disconnectFromHost();
}

void McpHttpServer::readFrom(QTcpSocket* socket) {
    QByteArray& buffer = m_buffers[socket];
    buffer += socket->readAll();
    if (buffer.size() > kLargestRequest) {
        buffer.clear();
        respond(socket, 413, "Payload Too Large", {});
        return;
    }
    const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        return;  // the headers are not complete yet
    }
    const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
    const QByteArray method = request.value(0);
    const QByteArray path = request.value(1).split('?').value(0);
    qsizetype length = 0;
    QByteArray origin;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const qsizetype colon = lines[i].indexOf(':');
        if (colon < 0) {
            continue;
        }
        const QByteArray name = lines[i].left(colon).trimmed().toLower();
        const QByteArray value = lines[i].mid(colon + 1).trimmed();
        if (name == "content-length") {
            bool number = false;
            length = value.toLongLong(&number);
            if (!number || length < 0) {
                buffer.clear();
                respond(socket, 400, "Bad Request", {});
                return;
            }
            if (length > kLargestRequest) {
                buffer.clear();
                respond(socket, 413, "Payload Too Large", {});
                return;
            }
        } else if (name == "origin") {
            origin = value;
        }
    }
    if (buffer.size() < headerEnd + 4 + length) {
        return;  // the body is not complete yet
    }
    const QByteArray body = buffer.mid(headerEnd + 4, length);
    buffer.clear();

    if (!originAllowed(origin)) {
        respond(socket, 403, "Forbidden", {});
        return;
    }
    if (path != "/mcp") {
        respond(socket, 404, "Not Found", {});
        return;
    }
    if (method == "DELETE") {
        respond(socket, 200, "OK", {});  // the end of a session: there is nothing to free
        return;
    }
    if (method != "POST") {
        // No stream of server messages is offered: every answer comes with its request.
        respond(socket, 405, "Method Not Allowed", {}, "Allow: POST, DELETE\r\n");
        return;
    }

    // One message, or several in an array.
    const QJsonDocument document = QJsonDocument::fromJson(body);
    QByteArray answer;
    if (document.isArray()) {
        QJsonArray answers;
        for (const QJsonValue& message : document.array()) {
            const std::string one = m_server.handleMessage(
                QJsonDocument(message.toObject()).toJson(QJsonDocument::Compact).toStdString());
            if (!one.empty()) {
                answers.append(QJsonDocument::fromJson(QByteArray::fromStdString(one)).object());
            }
        }
        if (!answers.isEmpty()) {
            answer = QJsonDocument(answers).toJson(QJsonDocument::Compact);
        }
    } else {
        answer = QByteArray::fromStdString(m_server.handleMessage(body.toStdString()));
    }
    if (answer.isEmpty()) {
        respond(socket, 202, "Accepted", {});  // notifications have no answer
    } else {
        respond(socket, 200, "OK", answer);
    }
}
