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

#include <QElapsedTimer>
#include <QTcpSocket>
#include <QTemporaryFile>
#include <QTest>
#include <QTimer>

#include "web/HttpServer.h"

using namespace Web;

class WebServerTest : public QObject {
    Q_OBJECT

    std::unique_ptr<HttpServer> m_server;
    QList<Request> m_requests;
    Reply m_late;

    static QByteArray statusOf(const QByteArray& answer) { return answer.left(answer.indexOf("\r\n")); }

    /// Sends bytes and returns what comes back until the connection is closed or the answer has the text
    QByteArray talk(const QByteArray& data, const QByteArray& until = {})
    {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, m_server->port());
        if (!socket.waitForConnected(2000)) {
            return "no connection";
        }
        socket.write(data);
        QByteArray answer;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 3000) {
            QTest::qWait(5);
            answer += socket.readAll();
            if (socket.state() != QTcpSocket::ConnectedState || (!until.isEmpty() && answer.contains(until))) {
                break;
            }
        }
        return answer + socket.readAll();
    }

   private slots:
    void init()
    {
        m_requests.clear();
        m_late = {};
        m_server = std::make_unique<HttpServer>(
            [](const Request& request) {
                Admission admission;
                if (request.path == "/refused") {
                    admission.refusal = Response::error(403, "no");
                }
                admission.maxBody = 100;
                if (request.path == "/upload") {
                    admission.toFile = true;
                    admission.maxBody = 10 * 1024 * 1024;
                }
                return admission;
            },
            [this](const Request& request, const Reply& reply) {
                m_requests.append(request);
                if (request.path == "/late") {
                    m_late = reply;
                    return;
                }
                if (request.path == "/file") {
                    Response response;
                    response.file = QString::fromUtf8(request.header("x-file"));
                    reply(response.download("lög \"1\".txt"));
                    return;
                }
                reply(Response::json({ { "path", request.path }, { "body", QString::fromUtf8(request.body) } }));
                reply(Response::error(500, "twice"));
            });
        QVERIFY(m_server->listen(QHostAddress::LocalHost, 0));
        QVERIFY(m_server->port() > 0);
    }

    void cleanup() { m_server.reset(); }

    void simpleRequest()
    {
        const auto answer = talk("GET /a%20b?x=1&y=a%2Bb+c HTTP/1.1\r\nHost: x\r\nCookie: a=b; session=abc=\r\nConnection: close\r\n\r\n");
        QCOMPARE(statusOf(answer), QByteArray("HTTP/1.1 200 OK"));
        QVERIFY(answer.contains("Content-Security-Policy: default-src 'none'"));
        QVERIFY(answer.contains("X-Frame-Options: DENY"));
        QVERIFY(answer.contains("Cache-Control: no-store"));
        QVERIFY(answer.endsWith("{\"body\":\"\",\"path\":\"/a b\"}"));
        QCOMPARE(answer.count("HTTP/1.1"), 1);
        QCOMPARE(m_requests.size(), 1);
        QCOMPARE(m_requests[0].parameter("x"), QString("1"));
        QCOMPARE(m_requests[0].parameter("y"), QString("a+b c"));
        QCOMPARE(m_requests[0].cookie("session"), QByteArray("abc="));
        QCOMPARE(m_requests[0].cookie("none"), QByteArray());
        QVERIFY(m_requests[0].peer.isLoopback());
    }

    void manyRequestsOnOneConnection()
    {
        const auto answer = talk(
            "POST /1 HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\n\r\nabc"
            "GET /2 HTTP/1.1\r\nHost: x\r\n\r\n"
            "HEAD /3 HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
        QCOMPARE(answer.count("HTTP/1.1 200 OK"), 3);
        QCOMPARE(m_requests.size(), 3);
        QCOMPARE(m_requests[0].body, QByteArray("abc"));
        QVERIFY(m_requests[0].changesSomething());
        QVERIFY(!m_requests[2].changesSomething());
        QVERIFY(answer.indexOf("\"/1\"") < answer.indexOf("\"/2\""));
        // the answer to HEAD has no body
        QVERIFY(!answer.contains("\"/3\""));
    }

    void badRequests_data()
    {
        QTest::addColumn<QByteArray>("request");
        QTest::addColumn<QByteArray>("status");
        QTest::newRow("garbage") << QByteArray("hello\r\n\r\n") << QByteArray("400");
        QTest::newRow("proxy") << QByteArray("GET http://example.com/ HTTP/1.1\r\n\r\n") << QByteArray("400");
        QTest::newRow("version") << QByteArray("GET / HTTP/2.0\r\n\r\n") << QByteArray("505");
        QTest::newRow("header") << QByteArray("GET / HTTP/1.1\r\nHost : x\r\n\r\n") << QByteArray("400");
        QTest::newRow("folded header") << QByteArray("GET / HTTP/1.1\r\nA: b\r\n c: d\r\n\r\n") << QByteArray("400");
        QTest::newRow("two lengths") << QByteArray("POST / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab") << QByteArray("400");
        QTest::newRow("negative") << QByteArray("POST / HTTP/1.1\r\nContent-Length: -1\r\n\r\n") << QByteArray("400");
        QTest::newRow("chunked") << QByteArray("POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n") << QByteArray("411");
        QTest::newRow("too large") << QByteArray("POST / HTTP/1.1\r\nContent-Length: 101\r\n\r\n") << QByteArray("413");
        QTest::newRow("refused") << QByteArray("POST /refused HTTP/1.1\r\nContent-Length: 10\r\n\r\n") << QByteArray("403");
        QTest::newRow("line break") << QByteArray("GET /a%0d%0ab HTTP/1.1\r\n\r\n") << QByteArray("400");
        QTest::newRow("endless head") << QByteArray("GET / HTTP/1.1\r\nA: " + QByteArray(20000, 'x')) << QByteArray("431");
    }

    void badRequests()
    {
        QFETCH(QByteArray, request);
        QFETCH(QByteArray, status);
        const auto answer = talk(request);
        QCOMPARE(answer.mid(9, 3), status);
        QVERIFY(answer.contains("Connection: close"));
        QVERIFY(m_requests.isEmpty());
        QVERIFY(m_server->isListening());
    }

    void lateAnswers()
    {
        QTimer::singleShot(50, this, [this] { m_late(Response::json({ { "late", true } })); });
        QVERIFY(talk("GET /late HTTP/1.1\r\nConnection: close\r\n\r\n").contains("\"late\":true"));

        // the browser doesn't wait for this one
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, m_server->port());
        QVERIFY(socket.waitForConnected(2000));
        m_late = {};
        socket.write("GET /late HTTP/1.1\r\n\r\n");
        QTRY_VERIFY(m_late);
        socket.abort();
        QTest::qWait(50);
        m_late(Response::json(QJsonObject()));
    }

    void uploadsAndDownloads()
    {
        const QByteArray content(3 * 1024 * 1024 + 7, 'z');
        const auto answer = talk("POST /upload HTTP/1.1\r\nConnection: close\r\nContent-Length: " + QByteArray::number(content.size()) + "\r\n\r\n" +
                                 content);
        QCOMPARE(statusOf(answer), QByteArray("HTTP/1.1 200 OK"));
        QVERIFY(m_requests[0].upload);
        QVERIFY(m_requests[0].body.isEmpty());
        QCOMPARE(m_requests[0].upload->readAll(), content);

        const auto download = talk("GET /file HTTP/1.1\r\nConnection: close\r\nX-File: " + m_requests[0].upload->fileName().toUtf8() + "\r\n\r\n");
        QVERIFY(download.contains("Content-Length: " + QByteArray::number(content.size())));
        QVERIFY(download.contains("filename=\"l_g _1_.txt\""));
        QCOMPARE(download.mid(download.indexOf("\r\n\r\n") + 4), content);

        QVERIFY(talk("GET /file HTTP/1.1\r\nConnection: close\r\nX-File: /does/not/exist\r\n\r\n").startsWith("HTTP/1.1 404"));
    }

    void closesConnections()
    {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, m_server->port());
        QVERIFY(socket.waitForConnected(2000));
        socket.write("GET /late HTTP/1.1\r\n\r\n");
        QTRY_VERIFY(m_late);
        m_server->close();
        QTRY_COMPARE(socket.state(), QTcpSocket::UnconnectedState);
        m_late(Response::json(QJsonObject()));
        QVERIFY(!m_server->isListening());
    }
};

QTEST_GUILESS_MAIN(WebServerTest)

#include "WebServer_test.moc"
