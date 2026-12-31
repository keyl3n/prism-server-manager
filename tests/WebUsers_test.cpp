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

#include <QTest>

#include "server/launch/CheckServerPorts.h"
#include "web/Mask.h"
#include "web/Router.h"
#include "web/Users.h"

using namespace Web;

class WebUsersTest : public QObject {
    Q_OBJECT

   private slots:
    void passwords()
    {
        const auto hash = hashPassword("correct horse");
        QVERIFY(!hash.contains("correct"));
        QVERIFY(verifyPassword("correct horse", hash));
        QVERIFY(!verifyPassword("correct horsE", hash));
        QVERIFY(!verifyPassword("", hash));
        QVERIFY(!verifyPassword("x", {}));
        QVERIFY(!verifyPassword("x", "pbkdf2-sha512$0$$"));
        QVERIFY(!verifyPassword("x", "plain$x"));
        // everybody gets their own salt
        QVERIFY(hash != hashPassword("correct horse"));
    }

    void users()
    {
        Users users;
        QVERIFY(!users.hasAdmin());
        QCOMPARE(users.set("Alex", Role::Admin, "long enough"), QString());
        QVERIFY(!users.set("Steve", Role::Write, "short").isEmpty());
        QVERIFY(!users.set("Steve", Role::Write, "").isEmpty());
        QVERIFY(!users.set("a b", Role::Write, "long enough").isEmpty());
        QVERIFY(!users.set("", Role::Write, "long enough").isEmpty());
        QCOMPARE(users.all().size(), 1);

        // another role, the same password
        const auto hash = users.find("alex")->hash;
        QCOMPARE(users.set("ALEX", Role::ReadOnly, ""), QString());
        QCOMPARE(users.all().size(), 1);
        QCOMPARE(users.find("Alex")->hash, hash);
        QVERIFY(users.find("Alex")->role == Role::ReadOnly);

        const auto read = Users::fromJson(users.toJson());
        QCOMPARE(read.all().size(), 1);
        QCOMPARE(read.find("Alex")->hash, hash);
        QVERIFY(read.find("Alex")->role == Role::ReadOnly);
        QVERIFY(!users.toJson().contains("long enough"));

        QVERIFY(users.remove("aLeX"));
        QVERIFY(users.isEmpty());
        QVERIFY(Users::fromJson("[{\"name\":\"x\",\"role\":\"king\",\"hash\":\"y\"},{\"name\":\"z\",\"hash\":\"y\"}]").isEmpty());
        QVERIFY(Users::fromJson("garbage").isEmpty());
    }

    void servers()
    {
        Users users;
        QCOMPARE(users.set("Alex", Role::Write, "long enough"), QString());
        QCOMPARE(users.set("Steve", Role::ReadOnly, "long enough"), QString());
        QCOMPARE(users.set("Boss", Role::Admin, "long enough"), QString());
        // everybody sees everything unless somebody decides otherwise
        QVERIFY(!users.find("Alex")->limit());
        users.setServers("alex", QStringList{ "A", "B", "A" });
        users.setServers("Steve", QStringList());
        users.setServers("Boss", QStringList{ "A" });
        QCOMPARE(*users.find("Alex")->limit(), QStringList({ "A", "B" }));
        QCOMPARE(*users.find("Steve")->limit(), QStringList());
        QVERIFY(!users.find("Boss")->limit());

        // another role or password doesn't change it, and it is stored
        QCOMPARE(users.set("Alex", Role::ReadOnly, "long enough, too"), QString());
        const auto read = Users::fromJson(users.toJson());
        QCOMPARE(*read.find("Alex")->limit(), QStringList({ "A", "B" }));
        QCOMPARE(*read.find("Steve")->limit(), QStringList());
        QVERIFY(!read.find("Boss")->limit());

        QVERIFY(users.shareServer("Alex", "C"));
        QVERIFY(!users.shareServer("Alex", "C"));
        QVERIFY(!users.shareServer("Nobody", "C"));
        QVERIFY(users.renameServer("B", "D"));
        QVERIFY(!users.renameServer("B", "E"));
        QCOMPARE(*users.find("Alex")->limit(), QStringList({ "A", "D", "C" }));
        // "C" is a server that is gone, whose folder name is used for "E" now
        QVERIFY(users.renameServer("E", "C"));
        QCOMPARE(*users.find("Alex")->limit(), QStringList({ "A", "D" }));
        QVERIFY(users.forgetServer("A"));
        QVERIFY(!users.forgetServer("A"));
        QCOMPARE(*users.find("Alex")->limit(), QStringList("D"));
        users.setServers("Alex", std::nullopt);
        QVERIFY(!users.find("Alex")->limit());
        QVERIFY(!users.shareServer("Alex", "A"));
        QVERIFY(!users.find("Alex")->limit());

        // a list that can't be read doesn't open everything
        for (const auto* broken : { "null", "7", "{}", "[1, null]", "true" }) {
            const auto json = QString(R"([{"name":"x","role":"write","hash":"y","servers":%1}])").arg(broken);
            QVERIFY2(Users::fromJson(json).find("x")->limit(), broken);
            QVERIFY2(!Users::fromJson(json).find("x")->limit()->contains("A"), broken);
        }
    }

    void addingServers()
    {
        Users users;
        QCOMPARE(users.set("Alex", Role::Write, "long enough"), QString());
        QCOMPARE(users.set("Steve", Role::ReadOnly, "long enough"), QString());
        QCOMPARE(users.set("Boss", Role::Admin, "long enough"), QString());
        const auto may = [](const Users& all, const QString& name) { return all.find(name)->mayAddServers(); };
        QVERIFY(may(users, "Alex"));
        QVERIFY(!may(users, "Steve"));
        QVERIFY(may(users, "Boss"));

        users.setAddsServers("alex", false);
        users.setAddsServers("Boss", false);
        users.setAddsServers("Nobody", false);
        // another password doesn't change it, and it is stored
        QCOMPARE(users.set("Alex", Role::Write, "long enough, too"), QString());
        for (const auto& all : { users, Users::fromJson(users.toJson()) }) {
            QVERIFY(!may(all, "Alex"));
            QVERIFY(!may(all, "Steve"));
            QVERIFY(may(all, "Boss"));
        }
        users.setAddsServers("Alex", true);
        QVERIFY(may(Users::fromJson(users.toJson()), "Alex"));

        // logins of earlier versions could do it. Something that can't be read doesn't allow it.
        QVERIFY(may(Users::fromJson(R"([{"name":"x","role":"write","hash":"y"}])"), "x"));
        for (const auto* broken : { "null", "1", "\"true\"", "{}" }) {
            QVERIFY2(!may(Users::fromJson(QString(R"([{"name":"x","role":"write","hash":"y","addsServers":%1}])").arg(broken)), "x"), broken);
        }
    }

    void deletingServers()
    {
        Users users;
        for (const auto& [name, role] : { std::pair("Alex", Role::Write), std::pair("Steve", Role::ReadOnly), std::pair("Boss", Role::Admin) }) {
            QCOMPARE(users.set(name, role, "long enough"), QString());
        }
        const auto may = [](const Users& all, const QString& name) { return all.find(name)->mayDeleteServers(); };
        QVERIFY(may(users, "Alex"));
        QVERIFY(!may(users, "Steve"));
        QVERIFY(may(users, "Boss"));

        // it has nothing to do with adding them
        users.setDeletesServers("alex", false);
        users.setDeletesServers("Boss", false);
        for (const auto& all : { users, Users::fromJson(users.toJson()) }) {
            QVERIFY(!may(all, "Alex"));
            QVERIFY(all.find("Alex")->mayAddServers());
            QVERIFY(may(all, "Boss"));
        }
        users.setAddsServers("Alex", false);
        users.setDeletesServers("Alex", true);
        const auto read = Users::fromJson(users.toJson());
        QVERIFY(may(read, "Alex"));
        QVERIFY(!read.find("Alex")->mayAddServers());

        QVERIFY(may(Users::fromJson(R"([{"name":"x","role":"write","hash":"y"}])"), "x"));
        for (const auto* broken : { "null", "1", "\"true\"", "{}" }) {
            QVERIFY2(!may(Users::fromJson(QString(R"([{"name":"x","role":"write","hash":"y","deletesServers":%1}])").arg(broken)), "x"), broken);
        }
    }

    void otherServers()
    {
        const QString line = "Port 25565 is already used by the running server \"My \"secret\" server\". Change the port in the server properties of one of them.";
        const QString hidden = "Port 25565 is already in use by another program. Stop that program or change the server port.";
        QCOMPARE(CheckServerPorts::hideOtherServer(line), hidden);
        QCOMPARE(CheckServerPorts::hideOtherServer("Failed: " + line + " Oh."), "Failed: " + hidden + " Oh.");
        QCOMPARE(CheckServerPorts::hideOtherServer("This one is used by the running server \"My \"secret\" server\"."), QString("This one is used by another program."));
        QCOMPARE(CheckServerPorts::hideOtherServer("Port 1 is free"), QString("Port 1 is free"));

        Call call({}, [](const Response&) {});
        QCOMPARE(call.shown(line), line);
        QVERIFY(call.maySee("A"));
        call.servers = QStringList{ "A" };
        QCOMPARE(call.shown(line), hidden);
        QVERIFY(call.maySee("A"));
        QVERIFY(!call.maySee("B"));
    }

    void sessions()
    {
        Sessions sessions;
        const auto first = sessions.create("Alex", "1.2.3.4");
        const auto second = sessions.create("alex", "1.2.3.4");
        QVERIFY(first != second);
        QVERIFY(first.size() >= 40);
        QCOMPARE(sessions.find(first)->user, QString("Alex"));
        QVERIFY(sessions.find(first)->csrf != sessions.find(second)->csrf);
        QVERIFY(!sessions.find("x"));
        QVERIFY(!sessions.find({}));

        sessions.removeUser("ALEX", first);
        QVERIFY(sessions.find(first));
        QVERIFY(!sessions.find(second));
        sessions.find(first)->lastSeen = QDateTime::currentDateTimeUtc().addSecs(-Sessions::idleHours * 3600 - 60);
        QVERIFY(!sessions.find(first));

        const auto old = sessions.create("Alex", {});
        sessions.find(old)->created = QDateTime::currentDateTimeUtc().addDays(-Sessions::maxDays - 1);
        QVERIFY(!sessions.find(old));
    }

    void loginGuard()
    {
        LoginGuard guard;
        const auto now = QDateTime::currentDateTimeUtc();
        for (int i = 0; i < LoginGuard::maxFailures; i++) {
            QCOMPARE(guard.waitSeconds("a", now), 0);
            guard.failed("a", now);
        }
        QVERIFY(guard.waitSeconds("a", now) > 0);
        QCOMPARE(guard.waitSeconds("b", now), 0);
        const auto later = now.addSecs(LoginGuard::banMinutes * 60 + 1);
        QCOMPARE(guard.waitSeconds("a", later), 0);
        // starts counting again
        guard.failed("a", later);
        QCOMPARE(guard.waitSeconds("a", later), 0);
        guard.failed("b", now);
        guard.succeeded("b");
        QCOMPARE(guard.waitSeconds("b", now), 0);
    }

    void masksLines_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("masked");
        const auto dots = Mask::hidden();
        QTest::newRow("nothing") << "[12:00:00 INFO]: Steve joined the game" << "[12:00:00 INFO]: Steve joined the game";
        QTest::newRow("ip") << "[12:00:00 INFO]: Steve[/203.0.113.7:51234] logged in" << QString("[12:00:00 INFO]: Steve[/%1:51234] logged in").arg(dots);
        QTest::newRow("ipv6") << "Steve[/[2001:db8::1]:51234] logged in" << QString("Steve[/%1:51234] logged in").arg(dots);
        QTest::newRow("local") << "Starting on 0.0.0.0:25565 and 127.0.0.1" << "Starting on 0.0.0.0:25565 and 127.0.0.1";
        QTest::newRow("version") << "Loading Foo v1.21.4" << "Loading Foo v1.21.4";
        QTest::newRow("time") << "took 12:00:00" << "took 12:00:00";
        QTest::newRow("login") << "Steve issued server command: /login hunter2" << QString("Steve issued server command: /login %1").arg(dots);
        QTest::newRow("key") << "password=hunter2 user=x" << QString("password=%1 user=x").arg(dots);
        QTest::newRow("jdbc") << "jdbc:mysql://db/x?user=a&password=b c" << QString("jdbc:mysql://db/x?user=a&password=%1 c").arg(dots);
        QTest::newRow("url") << "connecting to mongodb://me:pw@host/db" << QString("connecting to mongodb://%1@host/db").arg(dots);
        QTest::newRow("webhook") << "sent to https://discord.com/api/webhooks/1/abc-d done" << QString("sent to %1 done").arg(dots);
    }

    void masksLines()
    {
        QFETCH(QString, line);
        QFETCH(QString, masked);
        QCOMPARE(Mask::line(line), masked);
    }

    void masksConfigs()
    {
        const auto dots = Mask::hidden();
        QCOMPARE(Mask::text("rcon.password=hunter 2\nrcon.port=25575\nmotd=Hi"), QString("rcon.password=%1\nrcon.port=25575\nmotd=Hi").arg(dots));
        QCOMPARE(Mask::text("database:\n  host: 'db'\n  password: 'a # b'\n  max: 5\nBotToken: \"abc\" # secret\ntoken-login: false\n"),
                 QString("database:\n  host: 'db'\n  password: %1\n  max: 5\nBotToken: %1\ntoken-login: false\n").arg(dots));
        QCOMPARE(Mask::text("tokens:\n  - abc\n  - def\nname: x"), QString("tokens:\n  - %1\n  - %1\nname: x").arg(dots));
        QCOMPARE(Mask::text("tokens:\n- abc\nname: x"), QString("tokens:\n- %1\nname: x").arg(dots));
        QCOMPARE(Mask::text("secret: |\n  abc\n  def\nname: x"), QString("secret: |\n  %1\n  %1\nname: x").arg(dots));
        QCOMPARE(Mask::text("{\n  \"apiKey\": \"abc\",\n  \"x\": 1\n}"), QString("{\n  \"apiKey\": %1,\n  \"x\": 1\n}").arg(dots));
        QCOMPARE(Mask::text("# password for the database\nname: x"), QString("# password for the database\nname: x"));
        QVERIFY(Mask::isSecretName("rcon.password"));
        QVERIFY(Mask::isSecretName("management-server-secret"));
        QVERIFY(!Mask::isSecretName("max-players"));
    }
};

QTEST_GUILESS_MAIN(WebUsersTest)

#include "WebUsers_test.moc"
