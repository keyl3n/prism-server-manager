#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

#include "GZip.h"
#include "server/LuckPerms.h"
#include "server/PlayerData.h"
#include "server/PlayerHeads.h"
#include "server/PlayerHistory.h"
#include "server/ProcessStats.h"
#include "server/ServerBackups.h"
#include "server/ServerScheduler.h"

using namespace Server;

class ServerFeaturesTest : public QObject {
    Q_OBJECT

   private slots:
    void test_backupNames()
    {
        const QDateTime created(QDate(2026, 11, 21), QTime(16, 47, 15));
        auto name = Backup::fileName(created, Backup::Contents::Worlds, Backup::Reason::Scheduled);
        QCOMPARE(name, QString("2026-11-21_16-47-15_worlds_scheduled.zip"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile file(dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("zip");
        file.close();
        auto backup = Backup::fromFile(QFileInfo(file.fileName()));
        QCOMPARE(backup.created, created);
        QCOMPARE(backup.contents, Backup::Contents::Worlds);
        QCOMPARE(backup.reason, Backup::Reason::Scheduled);
        QVERIFY(backup.isAutomatic());
        QCOMPARE(backup.size, 3);

        // a second backup in the same second, and a zip someone put there
        auto second = Backup::fromFile(QFileInfo(dir.filePath("2026-11-21_16-47-15_server_manual_2.zip")));
        QCOMPARE(second.contents, Backup::Contents::Server);
        QCOMPARE(second.reason, Backup::Reason::Manual);
        QVERIFY(!second.isAutomatic());
        auto other = Backup::fromFile(QFileInfo(dir.filePath("my world.zip")));
        QCOMPARE(other.reason, Backup::Reason::Manual);
    }

    void test_nextDailyRun()
    {
        ScheduledTask task;
        task.time = QTime(4, 0);
        const QDateTime saturdayNight(QDate(2026, 11, 21), QTime(3, 0));
        QCOMPARE(ServerScheduler::nextDailyRun(task, saturdayNight), QDateTime(QDate(2026, 11, 21), QTime(4, 0)));
        const QDateTime saturdayMorning(QDate(2026, 11, 21), QTime(4, 0));
        QCOMPARE(ServerScheduler::nextDailyRun(task, saturdayMorning), QDateTime(QDate(2026, 11, 22), QTime(4, 0)));

        // weekdays only: from Saturday to Monday
        task.days = { 1, 2, 3, 4, 5 };
        QCOMPARE(ServerScheduler::nextDailyRun(task, saturdayNight), QDateTime(QDate(2026, 11, 23), QTime(4, 0)));

        task.days.clear();
        QVERIFY(!ServerScheduler::nextDailyRun(task, saturdayNight).isValid());
    }

    void test_scheduledTaskJson()
    {
        ScheduledTask task;
        task.id = "abc";
        task.action = ScheduledTask::Action::Command;
        task.commands = "say hi\nweather clear";
        task.repeat = ScheduledTask::Repeat::Interval;
        task.intervalMinutes = 90;
        task.warnMinutes = 0;
        task.days = { 6, 7 };
        auto again = ScheduledTask::fromJson(task.toJson());
        QCOMPARE(again.id, task.id);
        QCOMPARE(again.action, task.action);
        QCOMPARE(again.commands, task.commands);
        QCOMPARE(again.repeat, task.repeat);
        QCOMPARE(again.intervalMinutes, 90);
        QCOMPARE(again.warnMinutes, 0);
        QCOMPARE(again.days, QList<int>({ 6, 7 }));
        QVERIFY(again.needsRunningServer());
    }

    void test_playerDataRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("player.dat");

        PlayerData data;
        data.setInt("DataVersion", 4325);
        data.setFloat("Health", 13.5f);
        data.setInt("foodLevel", 17);
        data.setInt("XpLevel", 30);
        data.setGameMode(1);
        data.setPosition(1.5, 64, -20.25);
        data.setDimension("minecraft:the_nether");
        data.setCanFly(true);

        ItemStack sword;
        sword.slot = 0;
        sword.id = "minecraft:diamond_sword";
        ItemStack stone;
        stone.slot = 9;
        stone.id = "minecraft:stone";
        stone.count = 64;
        data.setItems("Inventory", { sword, stone });
        ItemStack helmet;
        helmet.equipmentSlot = "head";
        helmet.id = "minecraft:iron_helmet";
        data.setEquipment({ helmet });
        QString error;
        QVERIFY2(data.save(path, &error), qPrintable(error));

        auto loaded = PlayerData::load(path, &error);
        QVERIFY2(loaded.has_value(), qPrintable(error));
        QCOMPARE(loaded->dataVersion(), 4325);
        QVERIFY(loaded->usesItemComponents());
        QVERIFY(loaded->usesEquipmentTag());
        QCOMPARE(loaded->health(), 13.5);
        QCOMPARE(loaded->foodLevel(), 17);
        QCOMPARE(loaded->xpLevel(), 30);
        QCOMPARE(loaded->gameMode(), 1);
        QCOMPARE(loaded->position(), QList<double>({ 1.5, 64, -20.25 }));
        QCOMPARE(loaded->dimension(), QString("minecraft:the_nether"));
        QVERIFY(loaded->canFly());

        auto items = loaded->items("Inventory");
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[1].id, QString("minecraft:stone"));
        QCOMPARE(items[1].count, 64);
        QCOMPARE(items[1].slot, 9);
        QCOMPARE(slotName(items[0]), QString("Hotbar 1"));
        auto equipment = loaded->equipment();
        QCOMPARE(equipment.size(), 1);
        QCOMPARE(equipment[0].equipmentSlot, QString("head"));
        QCOMPARE(slotName(equipment[0]), QString("Helmet"));

        // the raw item keeps whatever else it had through another save
        items[1].count = 32;
        loaded->setItems("Inventory", items);
        QVERIFY(loaded->save(path, &error));
        auto again = PlayerData::load(path, &error);
        QVERIFY(again.has_value());
        QCOMPARE(again->items("Inventory")[1].count, 32);
    }

    /// reads a data file of a real server, if PSM_TEST_PLAYERDATA points at one
    void test_realPlayerData()
    {
        const auto path = qEnvironmentVariable("PSM_TEST_PLAYERDATA");
        if (path.isEmpty()) {
            QSKIP("PSM_TEST_PLAYERDATA is not set");
        }
        QString error;
        auto data = PlayerData::load(path, &error);
        QVERIFY2(data.has_value(), qPrintable(error));
        qInfo() << "DataVersion" << data->dataVersion() << "health" << data->health() << "food" << data->foodLevel() << "level"
                << data->xpLevel() << "game mode" << data->gameMode() << "position" << data->position() << data->dimension();
        qInfo() << "spawn" << data->spawnPoint() << "can fly" << data->canFly() << "effects" << data->effects().size();
        for (const auto& item : data->items("Inventory") + data->equipment()) {
            qInfo() << slotName(item) << item.id << item.count << item.extra.left(80);
        }
        qInfo() << "ender chest" << data->items("EnderItems").size() << "items";
        QVERIFY(data->dataVersion() > 0);
        QCOMPARE(data->position().size(), 3);
    }

    void test_playerFiles()
    {
        QTemporaryDir modern;
        QVERIFY(QDir(modern.path()).mkpath("players/data"));
        auto files = PlayerFiles::of(modern.path());
        QCOMPARE(files.data("abc"), QDir(modern.path()).filePath("players/data/abc.dat"));
        QCOMPARE(files.stats("abc"), QDir(modern.path()).filePath("players/stats/abc.json"));

        QTemporaryDir legacy;
        QVERIFY(QDir(legacy.path()).mkpath("playerdata"));
        files = PlayerFiles::of(legacy.path());
        QCOMPARE(files.data("abc"), QDir(legacy.path()).filePath("playerdata/abc.dat"));
        QCOMPARE(files.advancements("abc"), QDir(legacy.path()).filePath("advancements/abc.json"));

        // a world nobody joined yet: the dimensions folder tells the newer layout apart
        QTemporaryDir fresh;
        QCOMPARE(PlayerFiles::of(fresh.path()).dataFolder, QDir(fresh.path()).filePath("playerdata"));
        QVERIFY(QDir(fresh.path()).mkpath("dimensions"));
        QCOMPARE(PlayerFiles::of(fresh.path()).dataFolder, QDir(fresh.path()).filePath("players/data"));
    }

    void test_playerStats()
    {
        PlayerStats stats;
        stats.setValue("minecraft:custom", "minecraft:play_time", 72000);
        QCOMPARE(stats.playTimeSeconds(), 3600);
        QCOMPARE(stats.value("minecraft:custom", "minecraft:deaths"), -1);
        QCOMPARE(statName("minecraft:walk_one_cm"), QString("Walk one cm"));
    }

    void test_importLogs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray older = "[10:00:00] [Server thread/INFO]: Steve[/192.168.1.20:50000] logged in with entity id 1 at (0.5, 64.0, 0.5)\n"
                                 "[10:00:00] [Server thread/INFO]: Steve joined the game\n"
                                 "[10:30:00] [Server thread/INFO]: Steve lost connection: Disconnected\n"
                                 "[10:30:00] [Server thread/INFO]: Steve left the game\n";
        QByteArray compressed;
        QVERIFY(GZip::zip(older, compressed));
        QFile gz(dir.filePath("2026-11-20-1.log.gz"));
        QVERIFY(gz.open(QIODevice::WriteOnly));
        gz.write(compressed);
        gz.close();

        auto records = PlayerHistory::importLogs(dir.path());
        QCOMPARE(records.size(), 1);
        auto steve = records.value("steve");
        QCOMPARE(steve.name, QString("Steve"));
        QCOMPARE(steve.firstSeen, QDateTime(QDate(2026, 11, 20), QTime(10, 0)));
        QCOMPARE(steve.lastSeen, QDateTime(QDate(2026, 11, 20), QTime(10, 30)));
        QCOMPARE(steve.lastIp, QString("192.168.1.20"));
        QCOMPARE(steve.sessions, 1);
        QCOMPARE(steve.onlineSeconds, 30 * 60);
    }

    void test_luckPermsExport()
    {
        // written by "lp export" of LuckPerms 5.5.71 on Paper 26.3
        const QByteArray json = R"({
 "metadata": {"generatedBy": "Console", "generatedAt": "2026-11-22 00:39:59 EST"},
 "groups": {
  "testers": {"nodes": [
    {"type": "permission", "key": "psm.lobby", "value": true, "context": {"server": "lobby", "world": "world_nether"}},
    {"type": "permission", "key": "psm.temp", "value": true, "expiry": 1795329572},
    {"type": "display_name", "key": "displayname.Testers", "value": true},
    {"type": "inheritance", "key": "group.default", "value": true},
    {"type": "meta", "key": "meta.color.green", "value": true},
    {"type": "prefix", "key": "prefix.10.&a[Tester] ", "value": true},
    {"type": "permission", "key": "psm.denied", "value": false},
    {"type": "permission", "key": "psm.test", "value": true},
    {"type": "suffix", "key": "suffix.5. &7*", "value": true},
    {"type": "weight", "key": "weight.20", "value": true}
  ]},
  "default": {"nodes": []}
 },
 "tracks": {"staff": {"groups": ["default", "testers"]}},
 "users": {
  "5627dd98-e6be-3c21-b8a8-e92344183641": {"username": "Steve", "primaryGroup": "testers", "nodes": [
    {"type": "inheritance", "key": "group.default", "value": true},
    {"type": "inheritance", "key": "group.testers", "value": true},
    {"type": "permission", "key": "psm.user.node", "value": true}
  ]}
 }
})";
        QString error;
        auto data = LuckPerms::Data::parse(json, &error);
        QVERIFY2(data.has_value(), qPrintable(error));

        // the heaviest group comes first
        QCOMPARE(data->groups.size(), 2);
        const auto& testers = data->groups[0];
        QCOMPARE(testers.name, QString("testers"));
        QCOMPARE(testers.weight(), 20);
        QCOMPARE(testers.displayName(), QString("Testers"));
        QCOMPARE(testers.parents().size(), 1);
        QCOMPARE(testers.parents()[0].group(), QString("default"));

        const auto permissions = testers.permissions();
        QCOMPARE(permissions.size(), 4);
        QCOMPARE(permissions[0].key, QString("psm.denied"));
        QVERIFY(!permissions[0].value);
        const auto lobby = permissions[1];
        QCOMPARE(lobby.key, QString("psm.lobby"));
        QCOMPARE(lobby.contextArguments(), QStringList({ "server=lobby", "world=world_nether" }));
        QCOMPARE(lobby.contextText(), QString("server=lobby, world=world_nether"));
        QVERIFY(permissions[2].isTemporary());
        QCOMPARE(permissions[2].expiry, 1795329572);

        const auto meta = testers.chatMeta();
        QCOMPARE(meta.size(), 3);
        for (const auto& node : meta) {
            if (node.type == "prefix") {
                QCOMPARE(node.priority(), 10);
                QCOMPARE(node.text(), QString("&a[Tester] "));
            } else if (node.type == "suffix") {
                QCOMPARE(node.priority(), 5);
                QCOMPARE(node.text(), QString(" &7*"));
            } else {
                QCOMPARE(node.metaKey(), QString("color"));
                QCOMPARE(node.metaValue(), QString("green"));
            }
        }

        QCOMPARE(data->tracks.size(), 1);
        QCOMPARE(data->track("staff")->groups, QStringList({ "default", "testers" }));
        const auto* steve = data->user("5627dd98-e6be-3c21-b8a8-e92344183641");
        QVERIFY(steve);
        QCOMPARE(steve->identifier(), QString("Steve"));
        QCOMPARE(steve->primaryGroup, QString("testers"));
        QCOMPARE(steve->parents().size(), 2);

        // arguments with spaces are quoted for the commands
        QCOMPARE(LuckPerms::argument("&a[Tester] "), QString("\"&a[Tester] \""));
        QCOMPARE(LuckPerms::argument("psm.test"), QString("psm.test"));
    }

    void test_luckPermsEscapedKeys()
    {
        // dots inside the parts of a key are escaped by LuckPerms
        const QByteArray json = R"({"groups": {"g": {"nodes": [
            {"type": "meta", "key": "meta.home\\.limit.5", "value": true},
            {"type": "prefix", "key": "prefix.1.Dr. Who", "value": true}
        ]}}})";
        auto data = LuckPerms::Data::parse(json);
        QVERIFY(data.has_value());
        const auto meta = data->groups[0].chatMeta();
        QCOMPARE(meta[0].metaKey(), QString("home.limit"));
        QCOMPARE(meta[0].metaValue(), QString("5"));
        QCOMPARE(meta[1].text(), QString("Dr. Who"));
    }

    void test_processStats()
    {
        const auto pid = QCoreApplication::applicationPid();
        auto before = ProcessStats::read(pid);
        QVERIFY(before.valid);
        QVERIFY(before.memoryBytes > 1024 * 1024);
        QVERIFY(before.cpuTimeMs >= 0);
        // burn a little CPU time
        volatile double sum = 0;
        for (int i = 0; i < 20000000; i++) {
            sum = sum + i * 0.5;
        }
        auto after = ProcessStats::read(pid);
        QVERIFY(after.valid);
        QVERIFY(after.cpuTimeMs >= before.cpuTimeMs);
        // a process that doesn't exist
        QVERIFY(!ProcessStats::read(0x7ffffff0).valid);
    }

    void test_faceFromSkin()
    {
        QImage skin(64, 64, QImage::Format_ARGB32);
        skin.fill(Qt::transparent);
        // the face is red, the hat layer has one blue pixel in its top left corner
        for (int y = 8; y < 16; y++) {
            for (int x = 8; x < 16; x++) {
                skin.setPixelColor(x, y, Qt::red);
            }
        }
        skin.setPixelColor(40, 8, Qt::blue);
        auto face = PlayerHeads::faceFromSkin(skin, 16);
        QCOMPARE(face.size(), QSize(16, 16));
        QCOMPARE(face.pixelColor(0, 0), QColor(Qt::blue));
        QCOMPARE(face.pixelColor(15, 15), QColor(Qt::red));

        // too small to be a skin
        QVERIFY(PlayerHeads::faceFromSkin(QImage(16, 16, QImage::Format_ARGB32), 16).isNull());
    }
};

QTEST_GUILESS_MAIN(ServerFeaturesTest)

#include "ServerFeatures_test.moc"
