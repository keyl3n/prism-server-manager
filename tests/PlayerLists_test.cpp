#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QTimeZone>

#include "server/PlayerLists.h"

using namespace Server;

class PlayerListsTest : public QObject {
    Q_OBJECT

   private slots:
    void test_parseOps()
    {
        auto data = QByteArray(
            "[{\"uuid\": \"069a79f4-44e9-4726-a5be-fca90e38aaf5\", \"name\": \"Notch\", \"level\": 2, \"bypassesPlayerLimit\": true, "
            "\"custom\": 7}]");
        bool ok = false;
        auto entries = parsePlayerList(data, PlayerList::Operators, &ok);
        QVERIFY(ok);
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries[0].name, QString("Notch"));
        QCOMPARE(entries[0].level, 2);
        QVERIFY(entries[0].bypassesPlayerLimit);
        QCOMPARE(entries[0].extra.value("custom").toInt(), 7);

        // unknown fields survive a round trip
        auto again = parsePlayerList(serializePlayerList(PlayerList::Operators, entries), PlayerList::Operators);
        QCOMPARE(again.size(), 1);
        QCOMPARE(again[0].uuid, QString("069a79f4-44e9-4726-a5be-fca90e38aaf5"));
        QCOMPARE(again[0].extra.value("custom").toInt(), 7);
    }

    void test_parseEmptyAndBroken()
    {
        bool ok = false;
        QVERIFY(parsePlayerList("", PlayerList::Whitelist, &ok).isEmpty());
        QVERIFY(ok);
        QVERIFY(parsePlayerList("{not json", PlayerList::Whitelist, &ok).isEmpty());
        QVERIFY(!ok);
    }

    void test_serializeBannedIps()
    {
        auto entry = makePlayerEntry(PlayerList::BannedIps, "10.0.0.1", {}, "spam");
        auto doc = QJsonDocument::fromJson(serializePlayerList(PlayerList::BannedIps, { entry }));
        auto object = doc.array().at(0).toObject();
        QCOMPARE(object.value("ip").toString(), QString("10.0.0.1"));
        QCOMPARE(object.value("reason").toString(), QString("spam"));
        QCOMPARE(object.value("expires").toString(), QString("forever"));
        QVERIFY(!object.contains("name"));
        QVERIFY(!object.contains("uuid"));
    }

    void test_banTimestamp()
    {
        QDateTime time(QDate(2024, 5, 1), QTime(10, 0, 0), QTimeZone(-5 * 3600));
        QCOMPARE(banTimestamp(time), QString("2024-05-01 10:00:00 -0500"));
        QDateTime utc(QDate(2024, 5, 1), QTime(10, 0, 0), QTimeZone::UTC);
        QCOMPARE(banTimestamp(utc), QString("2024-05-01 10:00:00 +0000"));
    }

    void test_uuids()
    {
        QCOMPARE(offlinePlayerUuid("Notch"), QString("b50ad385-829d-3141-a216-7e7d7539ba7f"));
        QCOMPARE(formatUuid("069A79F444E94726A5BEFCA90E38AAF5"), QString("069a79f4-44e9-4726-a5be-fca90e38aaf5"));
    }

    void test_validation()
    {
        QVERIFY(isValidPlayerName("Notch"));
        QVERIFY(isValidPlayerName("a_b_9"));
        QVERIFY(isValidPlayerName(".BedrockGuy"));
        QVERIFY(!isValidPlayerName(""));
        QVERIFY(!isValidPlayerName("name with space"));
        QVERIFY(!isValidPlayerName("seventeen_chars_x"));
        QVERIFY(isValidIp("127.0.0.1"));
        QVERIFY(isValidIp("::1"));
        QVERIFY(!isValidIp("300.1.1.1"));
    }

    void test_commands()
    {
        QCOMPARE(addCommand(PlayerList::Operators, "Notch"), QString("op Notch"));
        QCOMPARE(removeCommand(PlayerList::Whitelist, "Notch"), QString("whitelist remove Notch"));
        QCOMPARE(addCommand(PlayerList::BannedPlayers, "Notch", "griefing"), QString("ban Notch griefing"));
        QCOMPARE(removeCommand(PlayerList::BannedIps, "10.0.0.1"), QString("pardon-ip 10.0.0.1"));
    }
};

QTEST_GUILESS_MAIN(PlayerListsTest)

#include "PlayerLists_test.moc"
