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

#pragma once

#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QSslConfiguration>
#include <QUrlQuery>
#include <functional>
#include <memory>
#include <optional>

class QTcpServer;
class QTcpSocket;
class QTemporaryFile;

/// The web panel: remote control of the manager in a browser
namespace Web {

struct Request {
    QByteArray method;
    /// decoded, without the query
    QString path;
    QUrlQuery query;
    /// with lower case names
    QHash<QByteArray, QByteArray> headers;
    QByteArray body;
    /// uploads are written to a file instead of the body
    std::shared_ptr<QTemporaryFile> upload;
    QHostAddress peer;
    bool secure = false;

    QByteArray header(const QByteArray& name) const { return headers.value(name); }
    QByteArray cookie(const QByteArray& name) const;
    QString parameter(const QString& name) const { return query.queryItemValue(name, QUrl::FullyDecoded); }
    bool changesSomething() const { return method != "GET" && method != "HEAD"; }
};

struct Response {
    int status = 200;
    QByteArray type = "application/json; charset=utf-8";
    QList<QPair<QByteArray, QByteArray>> headers;
    QByteArray body;
    /// the path of a file that is sent instead of the body
    QString file;

    static Response json(const QJsonObject& object);
    /// {"error": message}
    static Response error(int status, const QString& message);
    /// Makes the browser save it as a file
    Response& download(const QString& fileName);
};

/// Answers a request. It can be called later, but only once; nothing happens if the browser is gone by then.
using Reply = std::function<void(const Response&)>;

/// Decides about a request before its body is read
struct Admission {
    /// refuses the request with this answer
    std::optional<Response> refusal;
    qint64 maxBody = 0;
    bool toFile = false;
};

/**
 * A small HTTP/1.1 server. Qt has one too, but only as an add-on that most installations don't have.
 *
 * Everything runs in the thread of the server. Connections stay open for more requests, and slow or silent ones are closed.
 */
class HttpServer : public QObject {
    Q_OBJECT
   public:
    using Admit = std::function<Admission(const Request&)>;
    using Handle = std::function<void(const Request&, const Reply&)>;

    HttpServer(Admit admit, Handle handle, QObject* parent = nullptr);
    ~HttpServer() override;

    /// Encrypts the connections if there is a configuration with a certificate and key
    bool listen(const QHostAddress& address, quint16 port, const std::optional<QSslConfiguration>& tls = std::nullopt);
    void close();
    bool isListening() const;
    quint16 port() const;
    QString errorString() const { return m_error; }

    static constexpr int maxConnections = 256;
    static constexpr int maxConnectionsPerPeer = 48;
    static constexpr int maxHead = 16 * 1024;

   private:
    friend class Connection;
    void accept();

    Admit m_admit;
    Handle m_handle;
    std::unique_ptr<QTcpServer> m_server;
    QHash<QObject*, QHostAddress> m_connections;
    QString m_error;
};

}  // namespace Web
