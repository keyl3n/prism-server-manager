#include <QTest>

#include "minecraft/mod/tasks/LocalModParseTask.h"

class PluginParseTest : public QObject {
    Q_OBJECT

   private slots:
    void test_bukkitPluginYml()
    {
        auto details = ModUtils::ReadBukkitPluginInfo("# a comment\n"
            "name: Essentials\n"
            "main: com.earth2me.essentials.Essentials\n"
            "version: \"2.21.0\"\n"
            "website: https://essentialsx.net\n"
            "description: >\n"
            "  Provides an essential, core set\n"
            "  of commands for Bukkit.\n"
            "author: zenexer\n"
            "authors: [ementalo, Aelux, 'snowleo']\n"
            "depend:\n"
            "  - Vault\n"
            "softdepend: [LuckPerms]\n"
            "commands:\n"
            "  essentials:\n"
            "    description: Reloads essentials.\n"
            "    usage: /<command>\n"
            "api-version: 1.13\n");
        QCOMPARE(details.name, QString("Essentials"));
        QCOMPARE(details.mod_id, QString("Essentials"));
        QCOMPARE(details.version, QString("2.21.0"));
        QCOMPARE(details.homeurl, QString("https://essentialsx.net"));
        QCOMPARE(details.description, QString("Provides an essential, core set of commands for Bukkit."));
        QCOMPARE(details.authors, QStringList({ "zenexer", "ementalo", "Aelux", "snowleo" }));
        QCOMPARE(details.dependencies, QStringList({ "Vault" }));
    }

    void test_bukkitPluginYmlBlockAuthors()
    {
        auto details = ModUtils::ReadBukkitPluginInfo("name: 'Tiny'\r\nversion: 1.0\r\nauthors:\r\n  - one\r\n  - \"two\"\r\n");
        QCOMPARE(details.name, QString("Tiny"));
        QCOMPARE(details.version, QString("1.0"));
        QCOMPARE(details.authors, QStringList({ "one", "two" }));
    }

    void test_velocityPluginJson()
    {
        auto details = ModUtils::ReadVelocityPluginInfo("{\n"
            "            \"id\": \"luckperms\",\n"
            "            \"name\": \"LuckPerms\",\n"
            "            \"version\": \"5.4\",\n"
            "            \"description\": \"A permissions plugin\",\n"
            "            \"url\": \"https://luckperms.net\",\n"
            "            \"authors\": [\"Luck\"],\n"
            "            \"dependencies\": [{\"id\": \"geyser\", \"optional\": true}],\n"
            "            \"main\": \"me.lucko.luckperms.velocity.LPVelocityBootstrap\"\n"
            "        }");
        QCOMPARE(details.mod_id, QString("luckperms"));
        QCOMPARE(details.name, QString("LuckPerms"));
        QCOMPARE(details.version, QString("5.4"));
        QCOMPARE(details.homeurl, QString("https://luckperms.net"));
        QCOMPARE(details.authors, QStringList({ "Luck" }));
        QCOMPARE(details.dependencies, QStringList({ "geyser" }));
    }
};

QTEST_GUILESS_MAIN(PluginParseTest)

#include "PluginParse_test.moc"
