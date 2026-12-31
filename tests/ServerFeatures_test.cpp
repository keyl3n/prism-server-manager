#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

#include "GZip.h"
#include "archive/ArchiveWriter.h"
#include "server/LuckPerms.h"
#include "server/LuckPermsUpdate.h"
#include "server/PlayerData.h"
#include "server/PlayerHeads.h"
#include "server/PlayerHistory.h"
#include "server/ProcessStats.h"
#include "server/ServerBackups.h"
#include "server/ServerScheduler.h"

using namespace Server;

namespace {
using JarEntries = QList<QPair<QString, QByteArray>>;

bool writeJar(const QString& path, const JarEntries& entries)
{
    MMCZip::ArchiveWriter writer(path);
    if (!writer.open()) {
        return false;
    }
    for (const auto& [name, data] : entries) {
        if (!writer.addFile(name, data)) {
            return false;
        }
    }
    return writer.close();
}

QByteArray pluginYml(const QString& name, const QString& version)
{
    return QString("name: %1\nversion: %2\nmain: me.lucko.luckperms.bukkit.loader.BukkitLoaderPlugin\n").arg(name, version).toUtf8();
}

bool writeLuckPerms(const QString& path, const QString& version)
{
    return writeJar(path, { { "plugin.yml", pluginYml("LuckPerms", version) } });
}

// The format of https://metadata.luckperms.net/data/all. The 5.5.91 and 5.5.90 entries are real; the others test escaping and
// links, and two downloads are from where the app mustn't download.
// (Plain string literals: moc, which reads this file too, gets lost in raw strings that contain URLs.)
const QByteArray s_luckPermsMetadata =
    "{\n"
    " \"discordUserCount\": 20359,\n"
    " \"version\": \"5.5.91\",\n"
    " \"versionTimestamp\": 1793824994125,\n"
    " \"downloads\": {\n"
    "  \"bukkit\": \"https://download.luckperms.net/1678/bukkit/loader/LuckPerms-Bukkit-5.5.91.jar\",\n"
    "  \"bukkit-legacy\": \"https://download.luckperms.net/1678/bukkit-legacy/loader/LuckPerms-Bukkit-Legacy-5.5.91.jar\",\n"
    "  \"velocity\": \"https://download.luckperms.net/1678/velocity/LuckPerms-Velocity-5.5.91.jar\",\n"
    "  \"fabric\": \"https://download.luckperms.net/1678/fabric/LuckPerms-Fabric-5.5.91.jar\",\n"
    "  \"forge\": \"http://download.luckperms.net/1678/forge/loader/LuckPerms-Forge-5.5.91.jar\",\n"
    "  \"neoforge\": \"https://luckperms.example.com/LuckPerms-NeoForge-5.5.91.jar\"\n"
    " },\n"
    " \"changeLog\": [\n"
    "  {\"version\": \"5.5.91\", \"timestamp\": 1793824994125, \"title\": \"Fix action log comparator to include target names (#4340)\","
    " \"commit\": \"b878ae92ff7558621f30c245ff8494fd6cf63f24\"},\n"
    "  {\"version\": \"5.5.90\", \"timestamp\": 1793544183176, \"title\": \"Fix Fabric placeholders throwing when resolved without a player"
    " (#4321)\", \"commit\": \"866086fa877dc933521cfa9fab8bb026c28217aa\"},\n"
    "  {\"version\": \"5.5.89\", \"timestamp\": 1793500000000, \"title\": \"Escape <b>tags</b> & such\", \"commit\": \"javascript:alert(1)\"},\n"
    "  {\"version\": \"5.5.88\", \"timestamp\": 1793400000000, \"title\": \"Already installed\","
    " \"commit\": \"0123456789abcdef0123456789abcdef01234567\"}\n"
    " ],\n"
    " \"extensions\": {\"extension-legacy-api\": \"https://ci.lucko.me/job/extension-legacy-api/10/artifact/build/libs/extension-legacy-api-1.0.0.jar\"}\n"
    "}\n";
}  // namespace

class ServerFeaturesTest : public QObject {
    Q_OBJECT

   private slots:
    void test_backupNames()
    {
        const QDateTime created(QDate(2026, 11, 21), QTime(16, 47, 15));
        auto name = Backup::fileName(created, Backup::Contents::Worlds, Backup::Reason::Scheduled, "12345678");
        QCOMPARE(name, QString("2026-11-21_16-47-15_worlds_scheduled_12345678.zip"));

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
        QCOMPARE(backup.maker, QString("12345678"));

        // a second backup in the same second, one of an earlier version, and a zip someone put there
        auto second = Backup::fromFile(QFileInfo(dir.filePath("2026-11-21_16-47-15_server_manual_1a2b3c4d_2.zip")));
        QCOMPARE(second.contents, Backup::Contents::Server);
        QCOMPARE(second.reason, Backup::Reason::Manual);
        QCOMPARE(second.maker, QString("1a2b3c4d"));
        QVERIFY(!second.isAutomatic());
        for (const auto* earlier : { "2026-11-21_16-47-15_server_update.zip", "2026-11-21_16-47-15_server_update_2.zip" }) {
            const auto old = Backup::fromFile(QFileInfo(dir.filePath(earlier)));
            QCOMPARE(old.reason, Backup::Reason::Update);
            QCOMPARE(old.maker, QString());
        }
        auto other = Backup::fromFile(QFileInfo(dir.filePath("my world.zip")));
        QCOMPARE(other.reason, Backup::Reason::Manual);
        QCOMPARE(other.maker, QString());
    }

    /// Which backups a server cleans up and waits for, when other servers use the same folder
    void test_backupMakers()
    {
        const QString self = "aaaaaaaa";
        const QString other = "bbbbbbbb";
        const QString gone = "cccccccc";
        const auto isOwn = [&](const QString& maker, const QStringList& sharing, bool defaultFolder) {
            Backup backup;
            backup.maker = maker;
            return backup.isOf(self, sharing, defaultFolder);
        };
        for (const bool defaultFolder : { false, true }) {
            QVERIFY(isOwn(self, {}, defaultFolder));
            QVERIFY(isOwn(self, { other }, defaultFolder));
            QVERIFY(!isOwn(other, { other }, defaultFolder));
            // those of earlier versions don't tell, so nobody touches them if there is any doubt
            QVERIFY(isOwn({}, {}, defaultFolder));
            QVERIFY(!isOwn({}, { other }, defaultFolder));
        }
        // backups of a server that was deleted, or that has another folder by now
        QVERIFY(!isOwn(gone, {}, false));
        QVERIFY(!isOwn(gone, { other }, false));
        // a copied server has them in its own folder, although it didn't make them
        QVERIFY(isOwn(gone, {}, true));
        QVERIFY(isOwn(gone, { other }, true));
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

    void test_luckPermsRelease()
    {
        QString error;
        const auto release = LuckPerms::Release::parse(s_luckPermsMetadata, &error);
        QVERIFY2(release.has_value(), qPrintable(error));
        QCOMPARE(release->version, QString("5.5.91"));
        QCOMPARE(release->published, QDateTime::fromMSecsSinceEpoch(1793824994125));
        // not over plain http, and only from luckperms.net
        QCOMPARE(release->downloads.keys(), QStringList({ "bukkit", "bukkit-legacy", "fabric", "velocity" }));
        QCOMPARE(release->downloads.value("bukkit").toString(),
                 QString("https://download.luckperms.net/1678/bukkit/loader/LuckPerms-Bukkit-5.5.91.jar"));
        QCOMPARE(release->changes.size(), 4);
        QCOMPARE(release->changes[0].version, QString("5.5.91"));
        QCOMPARE(release->changes[0].commit, QString("b878ae92ff7558621f30c245ff8494fd6cf63f24"));

        QVERIFY(!LuckPerms::Release::parse("<html>Bad Gateway</html>", &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!LuckPerms::Release::parse("{\"version\": \"\", \"downloads\": {\"bukkit\": \"https://download.luckperms.net/LuckPerms.jar\"}}"));
        QVERIFY(!LuckPerms::Release::parse("{\"version\": \"5.5.91\", \"downloads\": {}}"));
    }

    void test_luckPermsVersions()
    {
        QVERIFY(LuckPerms::isNewer("5.5.91", "5.5.88"));
        QVERIFY(LuckPerms::isNewer("5.5.100", "5.5.91"));
        QVERIFY(LuckPerms::isNewer("5.6.0", "5.5.91"));
        QVERIFY(!LuckPerms::isNewer("5.5.91", "5.5.91"));
        QVERIFY(!LuckPerms::isNewer("5.5.88", "5.5.91"));
        // a version that couldn't be read gets the update
        QVERIFY(LuckPerms::isNewer("5.5.91", ""));
        QVERIFY(LuckPerms::isNewer("5.5.91", "${version}"));

        QCOMPARE(LuckPerms::platformFor(Type::Paper, "LuckPerms-Bukkit-5.5.88.jar"), QString("bukkit"));
        QCOMPARE(LuckPerms::platformFor(Type::Purpur, "LuckPerms-Bukkit-Legacy-5.5.88.jar"), QString("bukkit-legacy"));
        QCOMPARE(LuckPerms::platformFor(Type::Velocity, "LuckPerms.jar"), QString("velocity"));
        QCOMPARE(LuckPerms::platformFor(Type::Quilt, "permissions.jar"), QString("fabric"));
        QCOMPARE(LuckPerms::platformFor(Type::Forge, "permissions.jar"), QString("forge"));
        QCOMPARE(LuckPerms::platformFor(Type::NeoForge, "permissions.jar"), QString("neoforge"));
        // own server jars go by the name of the file
        QCOMPARE(LuckPerms::platformFor(Type::Custom, "LuckPerms-Bungee-5.5.91.jar"), QString("bungee"));
        QCOMPARE(LuckPerms::platformFor(Type::Custom, "LuckPerms-Bukkit-Legacy-5.5.91.jar.disabled"), QString("bukkit-legacy"));
        QCOMPARE(LuckPerms::platformFor(Type::Custom, "permissions.jar"), QString());
    }

    void test_luckPermsChangelog()
    {
        const auto release = LuckPerms::Release::parse(s_luckPermsMetadata);
        QVERIFY(release.has_value());
        const auto html = LuckPerms::changelog(*release, "5.5.88");
        QVERIFY(html.contains("<b>5.5.91</b>: Fix action log comparator to include target names (#4340)"));
        QVERIFY(html.contains("<a href=\"https://github.com/LuckPerms/LuckPerms/commit/b878ae92ff7558621f30c245ff8494fd6cf63f24\">b878ae9</a>"));
        QVERIFY(html.contains("Escape &lt;b&gt;tags&lt;/b&gt; &amp; such"));
        QVERIFY(!html.contains("javascript"));
        QVERIFY(!html.contains("Already installed"));
        // the list goes back to the installed build, so nothing is missing from it
        QVERIFY(!html.contains("All changes"));
        QVERIFY(LuckPerms::changelog(*release, "5.5.80").contains("All changes"));
    }

    void test_luckPermsJars()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // the metadata of the builds on luckperms.net
        const QList<QPair<QString, JarEntries>> builds = {
            { "LuckPerms-Bukkit-5.5.91.jar", { { "plugin.yml", pluginYml("LuckPerms", "5.5.91") } } },
            { "LuckPerms-Velocity-5.5.91.jar",
              { { "velocity-plugin.json",
                  "{\"id\":\"luckperms\",\"name\":\"LuckPerms\",\"version\":\"5.5.91\",\"description\":\"A permissions plugin\","
                  "\"url\":\"https://luckperms.net\",\"authors\":[\"Luck\"],\"dependencies\":[],"
                  "\"main\":\"me.lucko.luckperms.velocity.LPVelocityBootstrap\"}" } } },
            { "LuckPerms-Fabric-5.5.91.jar",
              { { "fabric.mod.json", "{\"schemaVersion\": 1, \"id\": \"luckperms\", \"version\": \"5.5.91\", \"name\": \"LuckPerms\"}" } } },
            { "LuckPerms-Forge-5.5.91.jar",
              { { "META-INF/MANIFEST.MF", "Manifest-Version: 1.0\nImplementation-Version: 5.5.91\n" },
                { "META-INF/mods.toml",
                  "modLoader=\"javafml\"\nloaderVersion=\"[41,)\"\nlicense=\"MIT\"\n\n[[mods]]\n"
                  "    modId=\"luckperms\"\n    version=\"5.5.91\"\n    displayName=\"LuckPerms\"\n" } } },
            { "LuckPerms-NeoForge-5.5.91.jar",
              { { "META-INF/MANIFEST.MF", "Manifest-Version: 1.0\nImplementation-Version: 5.5.91\n" },
                { "META-INF/neoforge.mods.toml",
                  "modLoader=\"javafml\"\nloaderVersion=\"[1,)\"\nlicense=\"MIT\"\n\n[[mods]]\n"
                  "    modId=\"luckperms\"\n    version=\"5.5.91\"\n    displayName=\"LuckPerms\"\n" } } },
        };
        for (const auto& [name, entries] : builds) {
            const auto path = dir.filePath(name);
            QVERIFY(writeJar(path, entries));
            QVERIFY2(LuckPerms::isLuckPermsJar(path, "5.5.91"), qPrintable(name));
            QVERIFY2(!LuckPerms::isLuckPermsJar(path, "5.5.90"), qPrintable(name));
        }

        // a build whose version can't be read is taken for the one that was asked for
        QVERIFY(writeJar(dir.filePath("placeholder.jar"), { { "plugin.yml", pluginYml("LuckPerms", "${version}") } }));
        QVERIFY(LuckPerms::isLuckPermsJar(dir.filePath("placeholder.jar"), "5.5.91"));

        // another plugin, an error page saved as the jar, and nothing at all
        QVERIFY(writeJar(dir.filePath("Vault.jar"), { { "plugin.yml", pluginYml("Vault", "5.5.91") } }));
        QVERIFY(!LuckPerms::isLuckPermsJar(dir.filePath("Vault.jar"), "5.5.91"));
        QFile page(dir.filePath("error.jar"));
        QVERIFY(page.open(QIODevice::WriteOnly));
        page.write("<html><body>502 Bad Gateway</body></html>");
        page.close();
        QVERIFY(!LuckPerms::isLuckPermsJar(page.fileName(), "5.5.91"));
        QVERIFY(!LuckPerms::isLuckPermsJar(dir.filePath("missing.jar"), "5.5.91"));
    }

    void test_luckPermsInstall()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto installed = dir.filePath("LuckPerms-Bukkit-5.5.88.jar");
        const auto target = dir.filePath("LuckPerms-Bukkit-5.5.91.jar");
        const auto downloaded = target + ".download";

        // the new build takes the place of the installed one
        QVERIFY(writeLuckPerms(installed, "5.5.88"));
        QVERIFY(writeLuckPerms(downloaded, "5.5.91"));
        QCOMPARE(LuckPerms::install(downloaded, "5.5.91", installed, target), QString());
        QVERIFY(LuckPerms::isLuckPermsJar(target, "5.5.91"));
        QVERIFY(!QFile::exists(installed));
        QVERIFY(!QFile::exists(downloaded));

        // a wrong download is thrown away, and the installed jar stays
        QVERIFY(QFile::remove(target));
        QVERIFY(writeLuckPerms(installed, "5.5.88"));
        QVERIFY(writeJar(downloaded, { { "plugin.yml", pluginYml("Vault", "1.7.3") } }));
        QVERIFY(!LuckPerms::install(downloaded, "5.5.91", installed, target).isEmpty());
        QVERIFY(LuckPerms::isLuckPermsJar(installed, "5.5.88"));
        QVERIFY(!QFile::exists(downloaded));
        QVERIFY(!QFile::exists(target));

        // the new build has the name of the installed jar
        QVERIFY(writeLuckPerms(downloaded, "5.5.91"));
        QCOMPARE(LuckPerms::install(downloaded, "5.5.91", installed, installed), QString());
        QVERIFY(LuckPerms::isLuckPermsJar(installed, "5.5.91"));
        QVERIFY(!QFile::exists(downloaded));

#ifdef Q_OS_WIN
        // a running server has its jars open: then nothing changes
        QVERIFY(writeLuckPerms(downloaded, "5.5.91"));
        QFile inUse(installed);
        QVERIFY(inUse.open(QIODevice::ReadOnly));
        const auto problem = LuckPerms::install(downloaded, "5.5.91", installed, target);
        inUse.close();
        QVERIFY2(problem.contains("in use"), qPrintable(problem));
        QVERIFY(QFile::exists(installed));
        QVERIFY(!QFile::exists(downloaded));
        QVERIFY(!QFile::exists(target));
#endif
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
