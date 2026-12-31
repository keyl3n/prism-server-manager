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

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "server/CrashAnalyzer.h"

using namespace Server;

class CrashAnalyzerTest : public QObject {
    Q_OBJECT

    static QList<CrashFinding> explain(const QStringList& output, Type type = Type::Paper, const QString& reason = {}, const QString& report = {})
    {
        CrashContext context;
        context.type = type;
        context.output = output;
        context.reason = reason;
        context.report = report;
        context.javaMajor = 17;
        context.maxMemoryMiB = 4096;
        return explainCrash(context);
    }

   private slots:
    void firstFinding_data()
    {
        QTest::addColumn<int>("type");
        QTest::addColumn<QStringList>("output");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("page");
        QTest::addColumn<bool>("certain");

        QTest::newRow("java too old") << int(Type::Vanilla)
                                      << QStringList{ "Error: LinkageError occurred while loading main class net.minecraft.bundler.Main",
                                                      "\tjava.lang.UnsupportedClassVersionError: net/minecraft/bundler/Main has been compiled by a "
                                                      "more recent version of the Java Runtime (class file version 65.0), this version of the Java "
                                                      "Runtime only recognizes class file versions up to 61.0" }
                                      << "The server needs Java 21"
                                      << "settings" << true;
        QTest::newRow("plugin needs newer java")
            << int(Type::Paper)
            << QStringList{ "[12:00:00 ERROR]: Could not load 'plugins/Foo-1.2.jar' in folder 'plugins'",
                            "org.bukkit.plugin.InvalidPluginException: java.lang.UnsupportedClassVersionError: a/b/Foo has been compiled by a more "
                            "recent version of the Java Runtime (class file version 65.0), this version of the Java Runtime only recognizes class "
                            "file versions up to 61.0" }
            << "Foo-1.2.jar needs Java 21"
            << "settings" << false;
        QTest::newRow("port in use") << int(Type::Paper)
                                     << QStringList{ "[12:00:00 INFO]: Starting Minecraft server on *:25570",
                                                     "[12:00:00 ERROR]: **** FAILED TO BIND TO PORT!",
                                                     "[12:00:00 ERROR]: The exception was: java.net.BindException: Address already in use" }
                                     << "Port 25570 is already in use"
                                     << "server-properties" << true;
        QTest::newRow("out of memory") << int(Type::Paper)
                                       << QStringList{ "[12:00:00 ERROR]: Encountered an unexpected exception",
                                                       "java.lang.OutOfMemoryError: Java heap space" }
                                       << "The server ran out of memory"
                                       << "settings" << true;
        QTest::newRow("bad argument") << int(Type::Paper) << QStringList{ "Unrecognized VM option 'UseFooGC'" }
                                      << "Java doesn't know the argument UseFooGC"
                                      << "settings" << true;
        QTest::newRow("plugin dependency") << int(Type::Paper)
                                           << QStringList{ "[12:00:00 ERROR]: Could not load 'plugins/Shop.jar' in folder 'plugins'",
                                                           "org.bukkit.plugin.UnknownDependencyException: Unknown/missing dependency plugins: "
                                                           "[Vault]. Please download and install these plugins to run 'Shop'." }
                                           << "Shop needs the plugin Vault"
                                           << "mods" << false;
        QTest::newRow("fabric dependency")
            << int(Type::Fabric)
            << QStringList{ "[main/ERROR]: Incompatible mods found!",
                            "\t - Mod 'Lithostitched' (lithostitched) 1.4 requires any version of fabric-api, which is missing!" }
            << "Lithostitched needs the mod fabric-api"
            << "mods" << true;
        QTest::newRow("disk full") << int(Type::Vanilla) << QStringList{ "java.io.IOException: No space left on device" } << "The disk is full"
                                   << "backups" << true;
        QTest::newRow("newer world") << int(Type::Vanilla)
                                     << QStringList{ "[Server thread/ERROR]: This world was last saved with a newer version of Minecraft" }
                                     << "The world is from a newer Minecraft version"
                                     << "backups" << true;
    }

    void firstFinding()
    {
        QFETCH(int, type);
        QFETCH(QStringList, output);
        QFETCH(QString, title);
        QFETCH(QString, page);
        QFETCH(bool, certain);

        const auto findings = explain(output, static_cast<Type>(type));
        QVERIFY(!findings.isEmpty());
        QCOMPARE(findings.first().title, title);
        QCOMPARE(findings.first().page, page);
        QCOMPARE(findings.first().certain, certain);
        QVERIFY(!findings.first().explanation.isEmpty());
        QVERIFY(!findings.first().evidence.isEmpty());
    }

    void certainFindingsComeFirst()
    {
        const auto findings = explain({ "org.bukkit.plugin.UnknownDependencyException: Unknown/missing dependency plugins: [Vault]. Please download "
                                        "and install these plugins to run 'Shop'.",
                                        "java.lang.OutOfMemoryError: Java heap space" });
        QCOMPARE(findings.size(), 2);
        QCOMPARE(findings.first().title, QString("The server ran out of memory"));
        QVERIFY(findings.first().explanation.contains("4096"));
        QVERIFY(!findings.last().certain);
    }

    void portOfAnotherServer()
    {
        const auto findings = explain({}, Type::Paper, "Port 25565 is already used by the running server \"No. 1 \"old\"\". Change the port in the server properties of one of them.");
        QCOMPARE(findings.size(), 1);
        QCOMPARE(findings[0].explanation, QString("Two programs can't listen on the same port. This one is used by the running server \"No. 1 \"old\"\"."));
        const auto others = explain({}, Type::Paper, "Port 25565 is already in use by another program. Stop that program or change the server port.");
        QCOMPARE(others.size(), 1);
        QCOMPARE(others[0].explanation, QString("Two programs can't listen on the same port. This one is used by another program."));
    }

    void crashReport()
    {
        const auto findings = explain({ "[Server thread/ERROR]: This crash report has been saved to: ./crash-reports/crash.txt" }, Type::Fabric, {},
                                      "---- Minecraft Crash Report ----\n// Oops.\n\nTime: 2026-01-01 12:00:00\nDescription: Ticking entity\n\n"
                                      "java.lang.NullPointerException: Cannot invoke \"Foo.bar()\"\n\tat foo.Bar.tick(Bar.java:10)\n\n"
                                      "-- Entity being ticked --\nDetails:\n\tEntity Type: minecraft:cow (net.minecraft.Cow)\n"
                                      "\tEntity's Block location: World: (10,64,-20), Section: (at 10,0,12 in 0,4,-2)\n");
        QVERIFY(!findings.isEmpty());
        QCOMPARE(findings.first().title, QString("The entity minecraft:cow crashed the server"));
        QVERIFY(findings.first().explanation.contains("(10,64,-20)"));
        QVERIFY(findings.first().evidence.startsWith("java.lang.NullPointerException"));
    }

    void unknownProblemsStayUnknown()
    {
        QVERIFY(explain({ "[12:00:00 INFO]: Done (3.2s)! For help, type \"help\"", "[12:00:05 INFO]: Steve joined the game" }).isEmpty());
        QVERIFY(explain({}, Type::Paper, "Process exited with exit code 1.").isEmpty());

        Crash crash;
        crash.reason = "Process exited with exit code 1.";
        QCOMPARE(crash.summary(), crash.reason);
        crash.findings = { { "Maybe this", {}, {}, {}, {}, false }, { "Surely this", {}, {}, {}, {}, true } };
        QCOMPARE(crash.summary(), QString("Surely this"));
    }

    void findsNewestReport()
    {
        QTemporaryDir folder;
        const QDir root(folder.path());
        QVERIFY(root.mkpath("crash-reports"));
        const auto now = QDateTime::currentDateTime();
        const auto write = [&](const QString& name, const QDateTime& time) {
            QFile file(root.absoluteFilePath(name));
            QVERIFY(file.open(QFile::WriteOnly));
            file.write("x");
            file.flush();
            QVERIFY(file.setFileTime(time, QFile::FileModificationTime));
        };
        write("crash-reports/crash-old.txt", now.addDays(-1));
        QCOMPARE(findCrashReport(folder.path(), now.addSecs(-60)), QString());
        write("crash-reports/crash-new.txt", now.addSecs(-20));
        write("crash-reports/notes.txt", now);
        QCOMPARE(QFileInfo(findCrashReport(folder.path(), now.addSecs(-60))).fileName(), QString("crash-new.txt"));
        write("hs_err_pid123.log", now.addSecs(-5));
        QCOMPARE(QFileInfo(findCrashReport(folder.path(), now.addSecs(-60))).fileName(), QString("hs_err_pid123.log"));
    }
};

QTEST_GUILESS_MAIN(CrashAnalyzerTest)

#include "CrashAnalyzer_test.moc"
