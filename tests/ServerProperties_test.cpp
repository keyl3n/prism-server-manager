#include <QTest>

#include "server/ServerProperties.h"
#include "server/ServerVersionList.h"

using Server::ServerProperties;

class ServerPropertiesTest : public QObject {
    Q_OBJECT

   private slots:
    void test_parseBasic()
    {
        auto props = ServerProperties::parse(
            "#Minecraft server properties\n"
            "#Fri Nov 20 12:00:00 UTC 2026\n"
            "motd=A Minecraft Server\n"
            "server-port=25565\n"
            "level-type=minecraft\\:normal\n"
            "resource-pack=https\\://example.com/pack.zip\n"
            "level-seed=\n");
        QCOMPARE(props.keys(), QStringList({ "motd", "server-port", "level-type", "resource-pack", "level-seed" }));
        QCOMPARE(props.value("motd"), QString("A Minecraft Server"));
        QCOMPARE(props.intValue("server-port", 0), 25565);
        QCOMPARE(props.value("level-type"), QString("minecraft:normal"));
        QCOMPARE(props.value("resource-pack"), QString("https://example.com/pack.zip"));
        QCOMPARE(props.value("level-seed", "unset"), QString());
        QVERIFY(!props.contains("pvp"));
        QCOMPARE(props.boolValue("pvp", true), true);
    }

    void test_separatorsAndContinuations()
    {
        auto props = ServerProperties::parse("key1 : value one\n  key2   two\nkey3=multi\\\n    line\n! bang comment\n");
        QCOMPARE(props.value("key1"), QString("value one"));
        QCOMPARE(props.value("key2"), QString("two"));
        QCOMPARE(props.value("key3"), QString("multiline"));
        QCOMPARE(props.keys().size(), 3);
    }

    void test_unicodeEscapes()
    {
        auto props = ServerProperties::parse("motd=\\u00A7aGreen \\u00E9t\\u00E9\n");
        QCOMPARE(props.value("motd"), QString::fromUtf8("§aGreen été"));
        QCOMPARE(ServerProperties::escapeValue(QString::fromUtf8("§a hi: = #")), QString("\\u00A7a hi\\: \\= \\#"));
        QCOMPARE(ServerProperties::escapeValue(" leading"), QString("\\ leading"));
    }

    void test_roundTripPreservesUntouchedLines()
    {
        QByteArray input =
            "#comment\n"
            "motd=Hello\n"
            "\n"
            "server-port=25565\n"
            "weird   =  spacing\n";
        auto props = ServerProperties::parse(input);
        QCOMPARE(props.serialize(), input);

        props.setValue("server-port", "25570");
        props.setValue("motd", QString::fromUtf8("§bBlue"));
        props.setValue("new-key", "x:y");
        QCOMPARE(props.serialize(), QByteArray("#comment\n"
                                               "motd=\\u00A7bBlue\n"
                                               "\n"
                                               "server-port=25570\n"
                                               "weird   =  spacing\n"
                                               "new-key=x\\:y\n"));

        auto reparsed = ServerProperties::parse(props.serialize());
        QCOMPARE(reparsed.value("motd"), QString::fromUtf8("§bBlue"));
        QCOMPARE(reparsed.value("new-key"), QString("x:y"));

        reparsed.remove("weird");
        QVERIFY(!reparsed.contains("weird"));
    }

    void test_neoForgeVersionMapping()
    {
        using Server::Versions::neoForgeMinecraftVersion;
        QCOMPARE(neoForgeMinecraftVersion("20.4.237"), QString("1.20.4"));
        QCOMPARE(neoForgeMinecraftVersion("21.0.167"), QString("1.21"));
        QCOMPARE(neoForgeMinecraftVersion("21.1.77"), QString("1.21.1"));
        QCOMPARE(neoForgeMinecraftVersion("20.2.3-beta"), QString("1.20.2"));
        QCOMPARE(neoForgeMinecraftVersion("26.1.0.12"), QString("26.1"));
        QCOMPARE(neoForgeMinecraftVersion("26.1.2.5-beta"), QString("26.1.2"));
        QCOMPARE(neoForgeMinecraftVersion("0.25w14craftmine.3-beta"), QString());
    }
};

QTEST_GUILESS_MAIN(ServerPropertiesTest)

#include "ServerProperties_test.moc"
