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

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTest>

#include "server/ConfigFiles.h"

using namespace Server;
using Problem = ConfigFiles::Problem;

class ConfigFilesTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_folder;

    void write(const QString& path, const QByteArray& content)
    {
        const auto full = m_folder.filePath("server/" + path);
        QVERIFY(QDir().mkpath(QFileInfo(full).absolutePath()));
        QFile file(full);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(content);
    }
    QByteArray readRaw(const QString& path)
    {
        QFile file(m_folder.filePath("server/" + path));
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    }
    ConfigFiles files() { return ConfigFiles(m_folder.filePath("server")); }

   private slots:
    void initTestCase()
    {
        write("spigot.yml", "a: 1\n");
        write("server.properties", "motd=Hi\n");
        write("user_jvm_args.txt", "-Xmx4G\n");
        write("start.bat", "echo\n");
        write("paper.jar", "x");
        write("plugins/Foo/config.yml", "b: 2\n");
        write("plugins/Foo/data/users.db", "x");
        write("plugins/Foo/lang/en.yml", "hello: Hi\n");
        write("plugins/.paper-remapped/index.json", "{}");
        write("config/paper-global.yml", "c: 3\n");
        write("world/level.json", "{}");
        write("world/serverconfig/forge-server.toml", "d = 4\n");
        QFile secret(m_folder.filePath("secret.yml"));
        QVERIFY(secret.open(QFile::WriteOnly));
        secret.write("password: x\n");
    }

    void lists()
    {
        QStringList paths;
        for (const auto& file : files().list()) {
            paths << file.path;
        }
        paths.sort();
        QCOMPARE(paths, QStringList({ "config/paper-global.yml", "plugins/Foo/config.yml", "plugins/Foo/lang/en.yml", "server.properties",
                                      "spigot.yml", "world/serverconfig/forge-server.toml" }));
    }

    void refuses_data()
    {
        QTest::addColumn<QString>("path");
        QTest::newRow("above") << "../secret.yml";
        QTest::newRow("above, inside") << "plugins/../../secret.yml";
        QTest::newRow("backslashes") << "plugins\\..\\..\\secret.yml";
        QTest::newRow("absolute") << m_folder.filePath("secret.yml");
        QTest::newRow("unix absolute") << "/etc/passwd.txt";
        QTest::newRow("script") << "start.bat";
        QTest::newRow("stream") << "start.bat:x.yml";
        QTest::newRow("jvm arguments") << "user_jvm_args.txt";
        QTest::newRow("jvm arguments, upper case") << "USER_JVM_ARGS.TXT";
        QTest::newRow("jvm arguments, dot") << "user_jvm_args.txt.";
        QTest::newRow("jar") << "paper.jar";
        QTest::newRow("world") << "world/level.json";
        QTest::newRow("hidden") << "plugins/.paper-remapped/index.json";
        QTest::newRow("folder") << "plugins/Foo";
        QTest::newRow("empty") << "";
        QTest::newRow("double slash") << "plugins//Foo/config.yml";
    }

    void refuses()
    {
        QFETCH(QString, path);
        Problem problem = Problem::None;
        QVERIFY(!files().read(path, &problem));
        QVERIFY(problem != Problem::None);
        QVERIFY(!files().write(path, "x", {}, &problem));
        QVERIFY(problem != Problem::None);
    }

    void refusesLinks()
    {
        const auto link = m_folder.filePath("server/plugins/link.yml");
        if (!QFile::link(m_folder.filePath("secret.yml"), link) || QFileInfo(link).suffix() != "yml" || !QFileInfo(link).isSymLink()) {
            QFile::remove(link);
            QSKIP("no links here");
        }
        QVERIFY(!files().read("plugins/link.yml"));
        QFile::remove(link);
    }

    void readsAndWrites()
    {
        write("plugins/Foo/dos.yml", "a: 1\r\nb: \xC3\xBC\r\n");
        const auto config = files();
        auto content = config.read("plugins/Foo/dos.yml");
        QVERIFY(content);
        QCOMPARE(content->text, QString::fromUtf8("a: 1\nb: ü\n"));

        const auto revision = config.write("plugins/Foo/dos.yml", QString::fromUtf8("a: 2\nb: ü\n"), content->revision);
        QVERIFY(revision);
        QCOMPARE(readRaw("plugins/Foo/dos.yml"), QByteArray("a: 2\r\nb: \xC3\xBC\r\n"));
        QCOMPARE(config.read("plugins/Foo/dos.yml")->revision, *revision);

        // somebody else saved it in the meantime
        Problem problem = Problem::None;
        QVERIFY(!config.write("plugins/Foo/dos.yml", "a: 3\n", content->revision, &problem));
        QVERIFY(problem == Problem::Changed);
        QVERIFY(config.write("plugins/Foo/dos.yml", "a: 3\n", {}));
    }

    void keepsEncodings()
    {
        write("plugins/Foo/latin.properties", "name=\xFC\n");
        const auto config = files();
        const auto content = config.read("plugins/Foo/latin.properties");
        QVERIFY(content);
        QCOMPARE(content->text, QString::fromUtf8("name=ü\n"));
        QVERIFY(config.write("plugins/Foo/latin.properties", QString::fromUtf8("name=ö\n"), content->revision));
        QCOMPARE(readRaw("plugins/Foo/latin.properties"), QByteArray("name=\xF6\n"));

        write("plugins/Foo/bom.yml", "\xEF\xBB\xBF"
                                     "a: 1\n");
        QCOMPARE(config.read("plugins/Foo/bom.yml")->text, QString("a: 1\n"));
        QVERIFY(config.write("plugins/Foo/bom.yml", "a: 2\n", {}));
        QCOMPARE(readRaw("plugins/Foo/bom.yml"), QByteArray("\xEF\xBB\xBF"
                                                            "a: 2\n"));

        write("plugins/Foo/binary.txt", QByteArray("a\0b", 3));
        Problem problem = Problem::None;
        QVERIFY(!config.read("plugins/Foo/binary.txt", &problem));
        QVERIFY(problem == Problem::NotText);
    }

    void findsMistakes()
    {
        QVERIFY(ConfigFiles::findMistake(ConfigFiles::Kind::Yaml, "a: 1\nb:\n  - x\n").isEmpty());
        QVERIFY(!ConfigFiles::findMistake(ConfigFiles::Kind::Yaml, "a: 1\n\tb: 2\n").isEmpty());
        QVERIFY(ConfigFiles::findMistake(ConfigFiles::Kind::Json, "{\"a\": 1}").isEmpty());
        QVERIFY(ConfigFiles::findMistake(ConfigFiles::Kind::Json, "{\"a\": 1,\n\"b\" 2}").startsWith("Line 2"));
        QVERIFY(ConfigFiles::findMistake(ConfigFiles::Kind::Text, "{{{").isEmpty());
    }

    void yamlTree()
    {
        const QString text =
            "# The whole file\n\n# -----\n# How many\n# players\ncount: 5 # at most 10\nname: 'Foo'\nversion: \"1.10\"\non: true\nempty:\n"
            "list:\n- a\n- 'b'\nmap:\n  # Inside\n  numbers:\n  - 1\n  - 2.50\n";
        auto document = Yaml::Document::parse(text);
        QVERIFY(document);
        const auto tree = yamlToJson(document->root());
        const auto entries = tree["entries"].toArray();
        QCOMPARE(entries[0].toObject()["key"].toString(), QString("count"));
        QCOMPARE(entries[0].toObject()["comment"].toString(), QString("How many\nplayers\nat most 10"));
        QCOMPARE(entries[0].toObject()["value"].toObject()["type"].toString(), QString("number"));
        QCOMPARE(entries[1].toObject()["value"].toObject()["type"].toString(), QString("text"));
        // quoted, so it isn't a number
        QCOMPARE(entries[2].toObject()["value"].toObject()["type"].toString(), QString("text"));
        QCOMPARE(entries[3].toObject()["value"].toObject()["type"].toString(), QString("bool"));
        QCOMPARE(entries[4].toObject()["value"].toObject()["type"].toString(), QString("null"));

        using Action = YamlChange::Action;
        const auto change = [&document](Action action, const QStringList& path, const QString& value = {}) {
            return YamlChange{ action, path, value }.apply(*document);
        };
        QVERIFY(change(Action::Set, { "count" }, "7.10"));
        QVERIFY(change(Action::Set, { "name" }, "Bar"));
        QVERIFY(change(Action::Set, { "version" }, "1.20"));
        QVERIFY(change(Action::Set, { "on" }, "false"));
        QVERIFY(change(Action::Set, { "list", "1" }, "true"));
        QVERIFY(change(Action::Add, { "list" }, "c: d"));
        QVERIFY(change(Action::Add, { "map", "numbers" }, "3"));
        QVERIFY(change(Action::Remove, { "list", "0" }));
        QVERIFY(change(Action::Remove, { "empty" }));
        QVERIFY(!change(Action::Remove, { "missing" }));
        QVERIFY(!change(Action::Set, { "map" }, "x"));
        QVERIFY(!change(Action::Set, { "list", "9" }, "x"));
        QVERIFY(!change(Action::Remove, {}));
        QCOMPARE(document->serialize(),
                 QString("# The whole file\n\n# -----\n# How many\n# players\ncount: 7.10 # at most 10\nname: 'Bar'\nversion: \"1.20\"\n"
                         "on: false\nlist:\n- 'true'\n- 'c: d'\nmap:\n  # Inside\n  numbers:\n  - 1\n  - 2.50\n  - 3\n"));
    }

    void yamlChangesFromJson()
    {
        const auto change = YamlChange::fromJson({ { "action", "set" }, { "path", QJsonArray{ "a", "0" } }, { "text", "x" } });
        QVERIFY(change);
        QCOMPARE(change->path, QStringList({ "a", "0" }));
        QVERIFY(!YamlChange::fromJson({ { "action", "explode" } }));
        QVERIFY(!YamlChange::fromJson({ { "action", "set" }, { "path", QJsonArray{ 5 } } }));
    }
};

QTEST_GUILESS_MAIN(ConfigFilesTest)

#include "ConfigFiles_test.moc"
