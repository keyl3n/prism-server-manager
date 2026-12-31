// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Server Manager - Minecraft Server Manager
 *  Copyright (C) 2026 Prism Server Manager Contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "HttpServer.h"

#include <QFile>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QPointer>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryFile>
#include <QTimer>
#include <algorithm>
#include <chrono>

namespace Web {

using namespace std::chrono_literals;

namespace {

QByteArray reasonOf(int status)
{
    switch (status) {
        case 200:
            return "OK";
        case 204:
            return "No Content";
        case 302:
            return "Found";
        case 304:
            return "Not Modified";
        case 400:
            return "Bad Request";
        case 401:
            return "Unauthorized";
        case 403:
            return "Forbidden";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 408:
            return "Request Timeout";
        case 409:
            return "Conflict";
        case 411:
            return "Length Required";
        case 413:
            return "Content Too Large";
        case 429:
            return "Too Many Requests";
        case 431:
            return "Request Header Fields Too Large";
        case 505:
            return "HTTP Version Not Supported";
        default:
            break;
    }
    return status < 500 ? "Error" : "Internal Server Error";
}

/// Header values must not start new headers
QByteArray clean(QByteArray value)
{
    return value.replace('\r', ' ').replace('\n', ' ');
}

}  // namespace

QByteArray Request::cookie(const QByteArray& name) const
{
    for (const auto& part : header("cookie").split(';')) {
        const auto cookie = part.trimmed();
        if (cookie.startsWith(name + '=')) {
            return cookie.mid(name.size() + 1);
        }
    }
    return {};
}

Response Response::json(const QJsonObject& object)
{
    Response response;
    response.body = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return response;
}

Response Response::error(int status, const QString& message)
{
    auto response = json({ { "error", message } });
    response.status = status;
    return response;
}

Response& Response::download(const QString& fileName)
{
    // old browsers read the first name, the others the second
    auto ascii = fileName.toLatin1();
    for (auto& c : ascii) {
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7e || c == '"' || c == '\\') {
            c = '_';
        }
    }
    headers.emplaceBack("Content-Disposition", "attachment; filename=\"" + ascii + "\"; filename*=UTF-8''" + QUrl::toPercentEncoding(fileName));
    return *this;
}

/// One connection of a browser: reads a request, waits for the answer, sends it, and reads the next one
class Connection : public QObject {
   public:
    Connection(HttpServer* server, QTcpSocket* socket) : QObject(server), m_server(server), m_socket(socket)
    {
        m_socket->setParent(this);
        // the rest waits in the network until this one is done
        m_socket->setReadBufferSize(1024 * 1024);
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] { m_socket->abort(); });
        connect(m_socket, &QTcpSocket::readyRead, this, &Connection::read);
        connect(m_socket, &QTcpSocket::bytesWritten, this, &Connection::writeMore);
        connect(m_socket, &QTcpSocket::disconnected, this, &QObject::deleteLater);
        wait();
        // data may be there already
        QTimer::singleShot(0, this, &Connection::read);
    }

   private:
    enum class State { Head, Body, Handling, Writing, Closing };

    void wait() { m_timer.start(m_state == State::Head && m_buffer.isEmpty() ? 75s : 30s); }

    void read()
    {
        if (m_state == State::Closing) {
            m_socket->readAll();
            return;
        }
        if (m_state == State::Handling || m_state == State::Writing) {
            return;  // the next request stays in the socket
        }
        if (m_state == State::Head) {
            m_buffer += m_socket->read(HttpServer::maxHead + 4 - m_buffer.size());
            const auto end = m_buffer.indexOf("\r\n\r\n");
            if (end < 0) {
                if (m_buffer.size() > HttpServer::maxHead) {
                    refuse(Response::error(431, "The request is too long."));
                } else if (!m_buffer.isEmpty()) {
                    m_timer.start(30s);
                }
                return;
            }
            const auto head = m_buffer.left(end);
            m_buffer.remove(0, end + 4);
            if (!parse(head)) {
                return;
            }
            m_state = State::Body;
        }
        if (m_state == State::Body) {
            readBody();
        }
    }

    bool parse(const QByteArray& head)
    {
        const auto bad = [this](int status, const QString& message) {
            refuse(Response::error(status, message));
            return false;
        };
        m_request = {};
        m_request.peer = m_socket->peerAddress();
        m_request.secure = qobject_cast<QSslSocket*>(m_socket) != nullptr;
        m_keepAlive = false;

        const auto lines = head.split('\n');
        const auto first = lines[0].trimmed().split(' ');
        if (first.size() != 3 || !first[1].startsWith('/')) {
            return bad(400, "This is not an HTTP request.");
        }
        if (first[2] != "HTTP/1.1" && first[2] != "HTTP/1.0") {
            return bad(505, "Only HTTP/1.1 is supported.");
        }
        for (qsizetype i = 1; i < lines.size(); i++) {
            const auto colon = lines[i].indexOf(':');
            const auto name = lines[i].left(colon).toLower();
            if (colon <= 0 || name != name.trimmed()) {
                return bad(400, "There is a broken header in the request.");
            }
            if (name == "content-length" && m_request.headers.contains(name)) {
                return bad(400, "The request has two lengths.");
            }
            m_request.headers.insert(name, lines[i].mid(colon + 1).trimmed());
        }
        m_keepAlive = first[2] == "HTTP/1.1" && m_request.header("connection").toLower() != "close";
        m_request.method = first[0];
        m_isHead = m_request.method == "HEAD";
        const auto question = first[1].indexOf('?');
        m_request.path = QUrl::fromPercentEncoding(first[1].left(question < 0 ? first[1].size() : question));
        if (question >= 0) {
            // forms write spaces as plus signs
            m_request.query = QUrlQuery(QString::fromLatin1(first[1].mid(question + 1).replace('+', "%20")));
        }
        if (std::ranges::any_of(m_request.path, [](QChar c) { return c.unicode() < 0x20; })) {
            return bad(400, "The address is broken.");
        }
        if (m_request.headers.contains("transfer-encoding")) {
            return bad(411, "The request needs a length.");
        }

        bool ok = true;
        const auto length = m_request.header("content-length");
        m_left = length.isEmpty() ? 0 : length.toLongLong(&ok);
        if (!ok || m_left < 0) {
            return bad(400, "The length of the request is broken.");
        }
        auto admission = m_server->m_admit(m_request);
        if (admission.refusal) {
            refuse(*admission.refusal);
            return false;
        }
        if (m_left > admission.maxBody) {
            return bad(413, "The request is too large.");
        }
        if (admission.toFile) {
            m_request.upload = std::make_shared<QTemporaryFile>();
            if (!m_request.upload->open()) {
                return bad(500, "The upload couldn't be saved.");
            }
        }
        if (m_left > 0 && m_request.header("expect").toLower() == "100-continue") {
            m_socket->write("HTTP/1.1 100 Continue\r\n\r\n");
        }
        return true;
    }

    void readBody()
    {
        while (m_left > 0) {
            QByteArray part;
            if (!m_buffer.isEmpty()) {
                part = m_buffer.left(m_left);
                m_buffer.remove(0, part.size());
            } else {
                part = m_socket->read(std::min<qint64>(m_left, 256 * 1024));
            }
            if (part.isEmpty()) {
                wait();
                return;
            }
            m_left -= part.size();
            if (!m_request.upload) {
                m_request.body += part;
            } else if (m_request.upload->write(part) != part.size()) {
                refuse(Response::error(500, "The upload couldn't be saved. The disk may be full."));
                return;
            }
        }
        if (m_request.upload) {
            m_request.upload->flush();
            m_request.upload->seek(0);
        }
        m_state = State::Handling;
        m_timer.stop();
        const int number = ++m_number;
        const QPointer<Connection> self(this);
        // the handler may change the request object's connection while it runs, so it gets its own copy
        const auto request = std::exchange(m_request, {});
        m_server->m_handle(request, [self, number](const Response& response) {
            if (self && self->m_state == State::Handling && self->m_number == number) {
                self->send(response);
            }
        });
    }

    /// Answers without reading the rest of the request, so the connection can't be used any longer
    void refuse(const Response& response)
    {
        m_keepAlive = false;
        m_state = State::Handling;
        send(response);
    }

    void send(const Response& response)
    {
        m_state = State::Writing;
        qint64 size = response.body.size();
        m_file.reset();
        auto status = response.status;
        auto body = response.body;
        auto type = response.type;
        auto headers = response.headers;
        if (!response.file.isEmpty()) {
            m_file = std::make_unique<QFile>(response.file);
            if (m_file->open(QFile::ReadOnly)) {
                size = m_file->size();
                m_fileLeft = size;
                body.clear();
            } else {
                m_file.reset();
                const auto error = Response::error(404, "The file can't be read.");
                status = error.status;
                body = error.body;
                type = error.type;
                headers.clear();
                size = body.size();
            }
        }

        QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonOf(status) + "\r\n";
        bool hasCaching = false;
        for (const auto& [name, value] : headers) {
            head += name + ": " + clean(value) + "\r\n";
            hasCaching = hasCaching || name.compare("Cache-Control", Qt::CaseInsensitive) == 0;
        }
        if (!hasCaching) {
            head += "Cache-Control: no-store\r\n";
        }
        if (status != 304 && status != 204) {
            head += "Content-Type: " + type + "\r\nContent-Length: " + QByteArray::number(size) + "\r\n";
        }
        head +=
            "X-Content-Type-Options: nosniff\r\n"
            "X-Frame-Options: DENY\r\n"
            "Referrer-Policy: no-referrer\r\n"
            "Cross-Origin-Resource-Policy: same-origin\r\n"
            "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; "
            // the pictures of plugins, mods and data packs come from the sites that have them
            "img-src 'self' data: https://cdn.modrinth.com https://media.forgecdn.net https://hangarcdn.papermc.io https://hangar.papermc.io; "
            "form-action 'self'; base-uri 'none'; frame-ancestors 'none'\r\n";
        head += m_keepAlive ? "Connection: keep-alive\r\n\r\n" : "Connection: close\r\n\r\n";
        if (m_isHead) {
            m_file.reset();
            body.clear();
        }
        m_timer.start(60s);
        m_socket->write(head + body);
        writeMore();
    }

    void writeMore()
    {
        if (m_state != State::Writing) {
            return;
        }
        m_timer.start(60s);
        constexpr qint64 chunk = 256 * 1024;
        while (m_file && m_fileLeft > 0 && m_socket->bytesToWrite() < chunk) {
            // logs grow while they are sent, but the length is already announced
            const auto part = m_file->read(std::min(chunk, m_fileLeft));
            if (part.isEmpty()) {
                m_socket->abort();
                return;
            }
            m_fileLeft -= part.size();
            m_socket->write(part);
        }
        if ((m_file && m_fileLeft > 0) || m_socket->bytesToWrite() > 0) {
            return;
        }
        m_file.reset();
        if (!m_keepAlive) {
            // reads what the browser still sends, or it wouldn't get to see the answer
            m_state = State::Closing;
            m_timer.start(5s);
            m_socket->disconnectFromHost();
            return;
        }
        m_state = State::Head;
        wait();
        QTimer::singleShot(0, this, &Connection::read);
    }

    HttpServer* m_server;
    QTcpSocket* m_socket;
    QTimer m_timer;
    State m_state = State::Head;
    QByteArray m_buffer;
    Request m_request;
    qint64 m_left = 0;
    bool m_keepAlive = false;
    bool m_isHead = false;
    int m_number = 0;
    std::unique_ptr<QFile> m_file;
    qint64 m_fileLeft = 0;
};

HttpServer::HttpServer(Admit admit, Handle handle, QObject* parent)
    : QObject(parent), m_admit(std::move(admit)), m_handle(std::move(handle))
{}

HttpServer::~HttpServer()
{
    close();
}

bool HttpServer::listen(const QHostAddress& address, quint16 port, const std::optional<QSslConfiguration>& tls)
{
    close();
    if (tls) {
        auto server = std::make_unique<QSslServer>();
        server->setSslConfiguration(*tls);
        server->setHandshakeTimeout(10000);
        m_server = std::move(server);
    } else {
        m_server = std::make_unique<QTcpServer>();
    }
    connect(m_server.get(), &QTcpServer::pendingConnectionAvailable, this, &HttpServer::accept);
    if (!m_server->listen(address, port)) {
        m_error = m_server->errorString();
        m_server.reset();
        return false;
    }
    m_error.clear();
    return true;
}

void HttpServer::close()
{
    if (m_server) {
        m_server->close();
        m_server.reset();
    }
    const auto connections = m_connections.keys();
    m_connections.clear();
    for (auto* connection : connections) {
        connection->disconnect(this);
        delete connection;
    }
}

bool HttpServer::isListening() const
{
    return m_server && m_server->isListening();
}

quint16 HttpServer::port() const
{
    return m_server ? m_server->serverPort() : 0;
}

void HttpServer::accept()
{
    while (m_server && m_server->hasPendingConnections()) {
        auto* socket = m_server->nextPendingConnection();
        if (!socket) {
            return;
        }
        const auto peer = socket->peerAddress();
        const auto samePeer = std::ranges::count(std::as_const(m_connections), peer);
        if (m_connections.size() >= maxConnections || samePeer >= maxConnectionsPerPeer) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        auto* connection = new Connection(this, socket);
        m_connections.insert(connection, peer);
        connect(connection, &QObject::destroyed, this, [this](QObject* gone) { m_connections.remove(gone); });
    }
}

}  // namespace Web
