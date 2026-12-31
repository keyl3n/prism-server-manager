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

#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "settings/INISettingsObject.h"
#include "web/Panel.h"

using namespace Web;

/// Talks to a whole panel, but only as far as no servers are needed
class WebPanelTest : public QObject {
    Q_OBJECT

    struct Answer {
        int status = 0;
        QByteArray headers;
        QByteArray body;
        QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
    };
    struct Login {
        QByteArray cookie;
        QByteArray csrf;
    };

    QTemporaryDir m_folder;
    std::unique_ptr<INISettingsObject> m_settings;
    std::unique_ptr<Panel> m_panel;
    /// the servers that somebody asked for. None of them exists.
    QStringList m_wanted;

    static int freePort()
    {
        QTcpServer probe;
        probe.listen(QHostAddress::LocalHost);
        return probe.serverPort();
    }

    Answer send(const QByteArray& method, const QByteArray& path, const QByteArray& headers = {}, const QByteArray& body = {})
    {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, m_panel->port());
        if (!socket.waitForConnected(2000)) {
            return {};
        }
        socket.write(method + " " + path + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n" + headers +
                     (method == "POST" ? "Content-Length: " + QByteArray::number(body.size()) + "\r\n" : QByteArray()) + "\r\n" + body);
        QByteArray data;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 10000 && socket.state() == QTcpSocket::ConnectedState) {
            QTest::qWait(2);
            data += socket.readAll();
        }
        data += socket.readAll();
        const auto end = data.indexOf("\r\n\r\n");
        return { data.mid(9, 3).toInt(), data.left(end), data.mid(end + 4) };
    }

    Answer tryLogin(const QByteArray& name, const QByteArray& password)
    {
        return send("POST", "/api/login", {}, "{\"username\":\"" + name + "\",\"password\":\"" + password + "\"}");
    }

    Login logIn(const QByteArray& name, const QByteArray& password)
    {
        const auto answer = tryLogin(name, password);
        static const QRegularExpression s_cookie("Set-Cookie: ([^;]+);");
        return { s_cookie.match(answer.headers).captured(1).toLatin1(), answer.json()["csrf"].toString().toLatin1() };
    }

    static QByteArray headersOf(const Login& login) { return "Cookie: " + login.cookie + "\r\nX-CSRF-Token: " + login.csrf + "\r\n"; }

    /// An address the route answers to
    static QByteArray pathOf(const Router::Route& route)
    {
        QStringList parts;
        for (const auto& part : route.parts) {
            parts << (part.startsWith(':') ? "x" : part);
        }
        return "/" + parts.join('/').toUtf8();
    }

   private slots:
    void initTestCase() { Q_INIT_RESOURCE(web); }

    void init()
    {
        QFile::remove(m_folder.filePath("test.cfg"));
        m_settings = std::make_unique<INISettingsObject>(m_folder.filePath("test.cfg"));
        Panel::registerSettings(m_settings.get());
        m_settings->set("WebPanelEnabled", true);
        m_settings->set("WebPanelAddress", "local");
        m_settings->set("WebPanelPort", freePort());
        m_wanted.clear();
        m_panel = std::make_unique<Panel>(m_settings.get(), [this](const QString& id) {
            m_wanted << id;
            return nullptr;
        });
        Users users;
        users.set("reader", Role::ReadOnly, "password one");
        users.set("writer", Role::Write, "password two");
        users.set("boss", Role::Admin, "password three");
        m_panel->setUsers(users);
        m_panel->applySettings();
        QVERIFY2(m_panel->isListening(), qPrintable(m_panel->problem()));
    }

    void cleanup()
    {
        m_panel.reset();
        m_settings.reset();
    }

    void needsLogins()
    {
        m_panel->setUsers({});
        m_panel->applySettings();
        QVERIFY(!m_panel->isListening());
        QVERIFY(!m_panel->problem().isEmpty());
    }

    void turnedOff()
    {
        m_settings->set("WebPanelEnabled", false);
        m_panel->applySettings();
        QVERIFY(!m_panel->isListening());
        QVERIFY(m_panel->problem().isEmpty());
    }

    void nothingWithoutLogin()
    {
        for (const auto& route : m_panel->router().routes()) {
            QCOMPARE(send(route.method, pathOf(route)).status, 401);
        }
        QCOMPARE(send("GET", "/api/nothing").status, 401);
        QCOMPARE(send("GET", "/api/state", "Cookie: psm_session=x\r\n").status, 401);
    }

    void loggingIn()
    {
        QCOMPARE(tryLogin("boss", "password one").status, 401);
        QCOMPARE(tryLogin("nobody", "password one").status, 401);
        QCOMPARE(send("GET", "/api/login").status, 405);

        const auto answer = tryLogin("Boss", "password three");
        QCOMPARE(answer.status, 200);
        QCOMPARE(answer.json()["user"].toString(), QString("boss"));
        QCOMPARE(answer.json()["role"].toString(), QString("admin"));
        QVERIFY(answer.headers.contains("HttpOnly"));
        QVERIFY(answer.headers.contains("SameSite=Strict"));
        // the password doesn't come back
        QVERIFY(!answer.body.contains("password"));
        QVERIFY(!m_settings->get("WebPanelUsers").toString().contains("password three"));

        const auto login = logIn("boss", "password three");
        QVERIFY(!login.cookie.isEmpty());
        QCOMPARE(send("GET", "/api/session", headersOf(login)).json()["user"].toString(), QString("boss"));
        QCOMPARE(send("GET", "/api/logout?token=wrong", headersOf(login)).status, 403);
        QCOMPARE(send("GET", "/api/logout?token=" + login.csrf, headersOf(login)).status, 200);
        QCOMPARE(send("GET", "/api/session", headersOf(login)).status, 401);
    }

    void tooManyWrongPasswords()
    {
        for (int i = 0; i < LoginGuard::maxFailures; i++) {
            QCOMPARE(tryLogin("boss", "wrong").status, 401);
        }
        QCOMPARE(tryLogin("boss", "password three").status, 429);
    }

    void roles()
    {
        const auto reader = headersOf(logIn("reader", "password one"));
        const auto writer = headersOf(logIn("writer", "password two"));
        QStringList forAdmins;
        QStringList readingForWriters;
        for (const auto& route : m_panel->router().routes()) {
            const auto path = pathOf(route);
            if (route.method == "POST") {
                QVERIFY2(route.role != Role::ReadOnly, path.constData());
            }
            if (route.role != Role::ReadOnly) {
                QCOMPARE(send(route.method, path, reader).status, 403);
            }
            if (route.role == Role::Admin) {
                QCOMPARE(send(route.method, path, writer).status, 403);
                forAdmins << "/" + route.parts.join('/');
            } else if (route.role == Role::Write && route.method == "GET") {
                readingForWriters << "/" + route.parts.join('/');
            }
        }
        // the panel itself, and everything that brings programs to the computer. JARs of plugins are refused by their route.
        forAdmins.sort();
        QCOMPARE(forAdmins, QStringList({ "/api/panel", "/api/panel/settings", "/api/panel/users/log-out", "/api/panel/users/remove",
                                          "/api/panel/users/set", "/api/servers/:server/software/jar", "/api/servers/create-custom" }));
        // backups hold all passwords
        QVERIFY(readingForWriters.contains("/api/servers/:server/backups/download"));
    }

    void otherWebsites()
    {
        const auto login = logIn("boss", "password three");
        const QByteArray path = "/api/panel/users/log-out";
        const QByteArray body = "{\"name\":\"reader\"}";
        const auto cookie = "Cookie: " + login.cookie + "\r\n";
        const auto token = "X-CSRF-Token: " + login.csrf + "\r\n";
        QCOMPARE(send("POST", path, cookie, body).status, 403);
        QCOMPARE(send("POST", path, cookie + "X-CSRF-Token: x\r\n", body).status, 403);
        QCOMPARE(send("POST", path, cookie + token + "Origin: http://example.com\r\n", body).status, 403);
        QCOMPARE(send("POST", path, cookie + token + "Origin: null\r\n", body).status, 403);
        QCOMPARE(send("POST", path, cookie + token + "Sec-Fetch-Site: cross-site\r\n", body).status, 403);
        QCOMPARE(send("POST", path, cookie + token + "Origin: http://localhost\r\n", body).status, 200);
        QCOMPARE(send("POST", path, cookie + token, "no json").status, 400);
    }

    void changedLogins()
    {
        const auto boss = headersOf(logIn("boss", "password three"));
        const auto reader = headersOf(logIn("reader", "password one"));
        const auto set = [&](const QByteArray& body) { return send("POST", "/api/panel/users/set", boss, body).status; };

        // the role counts right away, and a new password ends the sessions
        QCOMPARE(set(R"({"name":"reader","role":"admin","password":""})"), 200);
        QCOMPARE(send("GET", "/api/session", reader).json()["role"].toString(), QString("admin"));
        QCOMPARE(set(R"({"name":"reader","role":"read-only","password":"password four"})"), 200);
        QCOMPARE(send("GET", "/api/session", reader).status, 401);
        QCOMPARE(tryLogin("reader", "password four").status, 200);

        QCOMPARE(set(R"({"name":"reader","role":"write","password":"password","new":true})"), 409);
        QCOMPARE(set(R"({"name":"other","role":"write","password":"password five"})"), 409);
        QCOMPARE(set(R"({"name":"other","role":"write","password":"short","new":true})"), 400);
        QCOMPARE(set(R"({"name":"other","role":"king","password":"password five","new":true})"), 400);
        // nobody locks themselves out
        QCOMPARE(set(R"({"name":"boss","role":"write","password":""})"), 409);
        QCOMPARE(send("POST", "/api/panel/users/remove", boss, R"({"name":"boss"})").status, 409);
        QCOMPARE(send("POST", "/api/panel/users/remove", boss, R"({"name":"reader"})").status, 200);
        QCOMPARE(m_panel->users().all().size(), 2);
        // they are stored
        QCOMPARE(Users::fromJson(m_settings->get("WebPanelUsers").toString()).all().size(), 2);
    }

    void hiddenServers()
    {
        auto users = m_panel->users();
        users.setServers("reader", QStringList{ "mine" });
        users.setServers("writer", QStringList{ "mine", "x" });
        users.setServers("boss", QStringList());
        m_panel->setUsers(users);
        const auto reader = headersOf(logIn("reader", "password one"));
        const auto writer = headersOf(logIn("writer", "password two"));
        const auto boss = headersOf(logIn("boss", "password three"));

        // a server that is hidden isn't even looked for, and the answer is the one for servers that don't exist
        const auto missing = send("GET", "/api/servers/mine/overview", reader);
        QCOMPARE(missing.status, 404);
        QCOMPARE(m_wanted, QStringList("mine"));
        m_wanted.clear();
        int count = 0;
        for (const auto& route : m_panel->router().routes()) {
            if (!route.parts.contains(":server")) {
                continue;
            }
            const auto path = pathOf(route);
            const auto hidden = send(route.method, path, reader);
            if (route.role == Role::ReadOnly) {
                QCOMPARE(hidden.status, 404);
                QCOMPARE(hidden.body, missing.body);
                count++;
            } else {
                QCOMPARE(hidden.status, 403);
            }
        }
        QVERIFY(count > 10);
        QVERIFY2(m_wanted.isEmpty(), qPrintable(m_wanted.join(", ")));
        QCOMPARE(send("GET", "/api/servers/x/overview", writer).status, 404);
        QCOMPARE(send("GET", "/api/servers/MINE/overview", writer).status, 404);
        QCOMPARE(m_wanted, QStringList("x"));
        // admins see everything, whatever their list says
        QCOMPARE(send("GET", "/api/servers/anything/overview", boss).status, 404);
        QCOMPARE(m_wanted, QStringList({ "x", "anything" }));

        // it counts right away
        QCOMPARE(send("POST", "/api/panel/users/set", boss, R"({"name":"reader","role":"read-only","password":"","servers":null})").status, 200);
        QVERIFY(!m_panel->users().find("reader")->limit());
        m_wanted.clear();
        QCOMPARE(send("GET", "/api/servers/x/overview", reader).status, 404);
        QCOMPARE(m_wanted, QStringList("x"));
    }

    void addingServers()
    {
        const auto writer = headersOf(logIn("writer", "password two"));
        const auto boss = headersOf(logIn("boss", "password three"));
        const auto set = [&](const QByteArray& body) { return send("POST", "/api/panel/users/set", boss, body).status; };
        const auto stored = [this] { return Users::fromJson(m_settings->get("WebPanelUsers").toString()).find("writer")->mayAddServers(); };
        QStringList adding;
        for (const auto& route : m_panel->router().routes()) {
            if (route.addsServer) {
                adding << "/" + route.parts.join('/');
            }
        }
        adding.sort();
        QCOMPARE(adding, QStringList({ "/api/servers/:server/copy", "/api/servers/create", "/api/servers/create-custom" }));

        // it's possible at first, only not with these requests
        QCOMPARE(send("POST", "/api/servers/create", writer, "{}").status, 400);
        QCOMPARE(send("POST", "/api/servers/x/copy", writer, "{}").status, 404);
        QVERIFY(stored());

        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","addsServers":false})"), 200);
        QVERIFY(!stored());
        m_wanted.clear();
        QCOMPARE(send("POST", "/api/servers/create", writer, "{}").status, 403);
        QCOMPARE(send("POST", "/api/servers/x/copy", writer, "{}").status, 403);
        QVERIFY(m_wanted.isEmpty());
        // everything else still works
        QCOMPARE(send("POST", "/api/servers/x/start", writer, "{}").status, 404);
        QCOMPARE(send("POST", "/api/servers/create", boss, "{}").status, 400);

        // whoever doesn't know about it doesn't change it
        QCOMPARE(set(R"({"name":"writer","role":"write","password":""})"), 200);
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","addsServers":null})"), 400);
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","addsServers":"yes"})"), 400);
        QCOMPARE(send("POST", "/api/servers/create", writer, "{}").status, 403);
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","addsServers":true})"), 200);
        QCOMPARE(send("POST", "/api/servers/create", writer, "{}").status, 400);
    }

    void deletingServers()
    {
        const auto writer = headersOf(logIn("writer", "password two"));
        const auto boss = headersOf(logIn("boss", "password three"));
        const auto set = [&](const QByteArray& body) { return send("POST", "/api/panel/users/set", boss, body).status; };
        const auto stored = [this] { return Users::fromJson(m_settings->get("WebPanelUsers").toString()).find("writer")->mayDeleteServers(); };
        QStringList deleting;
        for (const auto& route : m_panel->router().routes()) {
            if (route.deletesServer) {
                deleting << "/" + route.parts.join('/');
            }
        }
        QCOMPARE(deleting, QStringList("/api/servers/:server/delete"));

        const QByteArray path = "/api/servers/x/delete";
        QCOMPARE(send("POST", path, writer, "{}").status, 404);
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","deletesServers":false})"), 200);
        QVERIFY(!stored());
        m_wanted.clear();
        QCOMPARE(send("POST", path, writer, "{}").status, 403);
        QVERIFY(m_wanted.isEmpty());
        // everything else still works
        QCOMPARE(send("POST", "/api/servers/x/copy", writer, "{}").status, 404);
        QCOMPARE(send("POST", "/api/servers/x/worlds/delete", writer, "{}").status, 404);
        QCOMPARE(send("POST", path, boss, "{}").status, 404);

        // whoever doesn't know about it doesn't change it
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","addsServers":true})"), 200);
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","deletesServers":null})"), 400);
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","deletesServers":"yes"})"), 400);
        QCOMPARE(send("POST", path, writer, "{}").status, 403);
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","deletesServers":true})"), 200);
        QVERIFY(stored());
        QCOMPARE(send("POST", path, writer, "{}").status, 404);
    }

    void choosingServers()
    {
        const auto boss = headersOf(logIn("boss", "password three"));
        const auto set = [&](const QByteArray& body) { return send("POST", "/api/panel/users/set", boss, body).status; };
        const auto limit = [this](const QString& name) { return m_panel->users().find(name)->limit(); };

        // there are none, so none of them can be chosen
        QCOMPARE(set(R"({"name":"reader","role":"read-only","password":"","servers":["x","y"]})"), 200);
        QCOMPARE(*limit("reader"), QStringList());
        QCOMPARE(set(R"({"name":"writer","role":"write","password":"","servers":"x"})"), 400);
        QVERIFY(!limit("writer"));

        // whoever adds a server sees it, nobody else does
        m_panel->serverAdded("new");
        m_panel->shareNewServer("reader");
        QCOMPARE(*limit("reader"), QStringList("new"));
        // whoever doesn't know about the choice doesn't change it
        QCOMPARE(set(R"({"name":"reader","role":"write","password":""})"), 200);
        QCOMPARE(*limit("reader"), QStringList("new"));
        m_panel->serverRenamed("new", "old");
        QCOMPARE(*limit("reader"), QStringList("old"));
        QCOMPARE(*Users::fromJson(m_settings->get("WebPanelUsers").toString()).find("reader")->limit(), QStringList("old"));
        // another server with the name of one that was deleted
        m_panel->serverAdded("old");
        QCOMPARE(*limit("reader"), QStringList());
        m_panel->shareNewServer("writer");
        QVERIFY(!limit("writer"));
    }

    void pages()
    {
        const auto index = send("GET", "/");
        QCOMPARE(index.status, 200);
        QVERIFY(index.body.contains("/js/app.js"));
        static const QRegularExpression s_tag("ETag: (\\S+)");
        const auto tag = s_tag.match(index.headers).captured(1).toLatin1();
        QCOMPARE(send("GET", "/", "If-None-Match: " + tag + "\r\n").status, 304);
        QVERIFY(send("GET", "/js/app.js").headers.contains("Content-Type: text/javascript"));
        QCOMPARE(send("GET", "/js/nothing.js").status, 404);
        QCOMPARE(send("GET", "/js/../app.css").status, 404);
        QCOMPARE(send("GET", "/%2e%2e/web/app.css").status, 404);
        QCOMPARE(send("GET", "/js").status, 404);
    }

    /// Ad blockers have lists of file names. If they block one file, none of the scripts run.
    void namesThatAdBlockersKnow()
    {
        static const QRegularExpression s_blocked("logview|analytics|track|beacon|metrics|telemetry|visit|stats|advert|popup",
                                                  QRegularExpression::CaseInsensitiveOption);
        QDirIterator files(":/web", QDir::Files, QDirIterator::Subdirectories);
        QVERIFY(files.hasNext());
        while (files.hasNext()) {
            const auto name = files.next();
            QVERIFY2(!s_blocked.match(name).hasMatch(), qPrintable(name));
        }
        QVERIFY(send("GET", "/").body.contains("ad blocker"));
    }

    /// Everything the scripts import is there, and exported
    void scripts()
    {
        static const QRegularExpression s_import("import \\{([^}]*)\\} from \"(/js/[^\"]+)\";");
        int count = 0;
        QDirIterator files(":/web/js", { "*.js" }, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            QFile file(files.next());
            QVERIFY(file.open(QFile::ReadOnly));
            const auto text = QString::fromUtf8(file.readAll());
            count++;
            auto imports = s_import.globalMatch(text);
            while (imports.hasNext()) {
                const auto import = imports.next();
                QFile source(":/web" + import.captured(2));
                QVERIFY2(source.open(QFile::ReadOnly), qPrintable(file.fileName() + " needs " + import.captured(2)));
                const auto exported = QString::fromUtf8(source.readAll());
                const auto after = text.mid(import.capturedEnd());
                for (const auto& part : import.captured(1).split(',')) {
                    const auto name = part.trimmed();
                    const QRegularExpression declaration("export (?:async )?(?:function|const|let|class) " + name + "\\b");
                    QVERIFY2(exported.contains(declaration), qPrintable(import.captured(2) + " has no " + name));
                    QVERIFY2(after.contains(QRegularExpression("\\b" + name + "\\b")), qPrintable(file.fileName() + " doesn't use " + name));
                }
            }
        }
        QVERIFY(count > 20);
    }
};

QTEST_MAIN(WebPanelTest)

#include "WebPanel_test.moc"
