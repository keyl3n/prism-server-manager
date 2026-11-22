#include <QTest>

#include "logs/LogParser.h"
#include "server/ServerOutput.h"

using namespace Server::Output;

class ServerOutputTest : public QObject {
    Q_OBJECT

   private slots:
    void test_playerEvents_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<bool>("isEvent");
        QTest::addColumn<bool>("joined");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("ip");

        QTest::newRow("vanilla join") << "[12:00:00] [Server thread/INFO]: Steve joined the game" << true << true << "Steve" << "";
        QTest::newRow("system chat join") << "[16:47:15] [Server thread/INFO]: System chat: keylen joined the game" << true << true
                                          << "keylen" << "";
        QTest::newRow("system chat leave") << "[16:48:19] [Server thread/INFO]: System chat: keylen left the game" << true << false
                                           << "keylen" << "";
        QTest::newRow("logged in") << "[16:47:15] [Server thread/INFO]: keylen[/127.0.0.1:51093] logged in with entity id 1 at "
                                      "([minecraft:overworld]-28.5, 116.0, 7.5)"
                                   << true << true << "keylen" << "127.0.0.1";
        QTest::newRow("logged in, IPv6") << "[16:47:15] [Server thread/INFO]: Alex[/[0:0:0:0:0:0:0:1]:51093] logged in with entity id 7 at "
                                            "(0.5, 64.0, 0.5)"
                                         << true << true << "Alex" << "0:0:0:0:0:0:0:1";
        QTest::newRow("lost connection") << "[16:48:19] [Server thread/INFO]: keylen lost connection: Disconnected" << true << false
                                         << "keylen" << "";
        QTest::newRow("paper join") << "[12:00:00 INFO]: Steve joined the game" << true << true << "Steve" << "";
        QTest::newRow("bedrock join") << "[2026-01-01 12:00:00:000 INFO] Player connected: Steve Bedrock, xuid: 2535411234567890" << true
                                      << true << "Steve Bedrock" << "";
        QTest::newRow("bedrock leave") << "[2026-01-01 12:05:00:000 INFO] Player disconnected: Steve Bedrock, xuid: 2535411234567890, pfid: x"
                                       << true << false << "Steve Bedrock" << "";
        QTest::newRow("faked in chat") << "[12:00:00] [Server thread/INFO]: <Griefer> Notch joined the game" << false << false << "" << "";
        QTest::newRow("unauthenticated") << "[12:00:00] [Server thread/INFO]: /127.0.0.1:5000 lost connection: Timed out" << false << false
                                         << "" << "";
        QTest::newRow("unrelated") << "[12:00:00] [Server thread/INFO]: Done (3.1s)! For help, type \"help\"" << false << false << "" << "";
    }
    void test_playerEvents()
    {
        QFETCH(QString, line);
        QFETCH(bool, isEvent);
        QFETCH(bool, joined);
        QFETCH(QString, name);
        QFETCH(QString, ip);

        auto event = parsePlayerEvent(line);
        QCOMPARE(event.has_value(), isEvent);
        if (event) {
            QCOMPARE(event->kind == PlayerEvent::Kind::Joined, joined);
            QCOMPARE(event->name, name);
            QCOMPARE(event->ip, ip);
        }
    }

    void test_tpsLines()
    {
        auto paper = parseTpsLine("[12:00:00 INFO]: TPS from last 1m, 5m, 15m: 19.8, 20.0, 20.0");
        QVERIFY(paper);
        QCOMPARE(paper->tps, 19.8);

        auto spigot = parseTpsLine("[12:00:00 INFO]: TPS from last 1m, 5m, 15m: *20.0, *20.0, *20.0");
        QVERIFY(spigot);
        QCOMPARE(spigot->tps, 20.0);

        auto purpur = parseTpsLine("[12:00:00 INFO]: TPS from last 5s, 1m, 5m, 15m: 17,5, 19,9, 20,0, 20,0");
        QVERIFY(purpur);
        QCOMPARE(purpur->tps, 17.5);

        auto forgeDimension = parseTpsLine("[12:00:00] [Server thread/INFO] [minecraft/MinecraftServer]: Dim minecraft:overworld "
                                           "(minecraft:overworld): Mean tick time: 0.512 ms. Mean TPS: 20.000");
        QVERIFY(forgeDimension);
        QCOMPARE(forgeDimension->tps, -1.0);

        auto forgeOverall = parseTpsLine("[12:00:00] [Server thread/INFO] [minecraft/MinecraftServer]: Overall: Mean tick time: 1.250 ms. "
                                         "Mean TPS: 20.000");
        QVERIFY(forgeOverall);
        QCOMPARE(forgeOverall->tps, 20.0);
        QCOMPARE(forgeOverall->mspt, 1.25);

        auto neoForge = parseTpsLine("[12:00:00] [Server thread/INFO] [minecraft/MinecraftServer]: Overall: 18.500 TPS (54.054 ms/tick)");
        QVERIFY(neoForge);
        QCOMPARE(neoForge->tps, 18.5);
        QCOMPARE(neoForge->mspt, 54.054);

        auto target = parseTpsLine("[12:00:00] [Server thread/INFO]: Target tick rate: 20.0 per second.");
        QVERIFY(target);
        QCOMPARE(target->targetTps, 20.0);
        auto average = parseTpsLine("Average time per tick: 0.8ms (Target: 50.0ms)");
        QVERIFY(average);
        QCOMPARE(average->mspt, 0.8);
        QVERIFY(parseTpsLine("[12:00:00] [Server thread/INFO]: The game is running normally"));
        QVERIFY(parseTpsLine("[12:00:00] [Server thread/INFO]: Percentiles: P50: 0.7ms P95: 1.2ms P99: 2.0ms, sample: 100"));

        QVERIFY(!parseTpsLine("[12:00:00] [Server thread/INFO]: Steve joined the game"));
    }

    void test_unknownCommand()
    {
        QVERIFY(isUnknownCommandLine("[12:00:00] [Server thread/INFO]: Unknown or incomplete command, see below for error"));
        QVERIFY(isUnknownCommandLine("[12:00:00] [Server thread/INFO]: tick query<--[HERE]"));
        QVERIFY(isUnknownCommandLine("[12:00:00 INFO]: Unknown command. Type \"/help\" for help."));
        QVERIFY(!isUnknownCommandLine("[12:00:00] [Server thread/INFO]: Saved the game"));
    }

    void test_logLevels()
    {
        QCOMPARE(LogParser::guessLevel("[12:00:00] [Server thread/WARN]: Can't keep up!", MessageLevel::Unknown), MessageLevel::Warning);
        QCOMPARE(LogParser::guessLevel("[12:00:00 ERROR]: Could not load plugin", MessageLevel::Unknown), MessageLevel::Error);
        QCOMPARE(LogParser::guessLevel("[12:00:00 INFO]: Done (1.23s)!", MessageLevel::Unknown), MessageLevel::Info);
        QCOMPARE(LogParser::guessLevel("[2026-01-01 12:00:00:000 WARN] Something", MessageLevel::Unknown), MessageLevel::Warning);
        QCOMPARE(LogParser::guessLevel("[21Nov2026 12:00:00.123] [main/ERROR] [net.minecraft/]: Broken", MessageLevel::Unknown),
                 MessageLevel::Error);
    }
};

QTEST_GUILESS_MAIN(ServerOutputTest)

#include "ServerOutput_test.moc"
