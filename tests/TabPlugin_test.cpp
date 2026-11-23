#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "server/TabPlugin.h"

using namespace Server;
using namespace Server::TabPlugin;

namespace {
// the groups.yml of TAB 6.2.1
const QString s_groups =
    "#Owner:\n"
    "#  tabprefix: \"&0&l[&a&lOwner&0&l] &a\"\n"
    "#  tagprefix: \"&2&lOwner &a\"\n"
    "Player:\n"
    "  tabprefix: \"&0&l[&7&lPlayer&0&l] &3\"\n"
    "  tagprefix: \"&2&lPlayer &3\"\n"
    "\n"
    " # default settings for all groups, all groups will take properties from this section unless player's primary group overrides a "
    "specific setting\n"
    "_DEFAULT_:\n"
    "  tabprefix: \"%luckperms-prefix%\"\n"
    "  customtabname: \"%player%\"\n"
    "\n"
    "per-world:\n"
    "  world1:\n"
    "    Owner:\n"
    "      tabprefix: \"&0&l[&a&lOwner&0&l] &a\"\n";

bool write(const QString& path, const QByteArray& data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray read(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}  // namespace

class TabPluginTest : public QObject {
    Q_OBJECT

   private slots:
    void test_holders()
    {
        auto document = Yaml::Document::parse(s_groups);
        QVERIFY(document);
        auto root = document->root();
        QCOMPARE(holders(root), QStringList({ "Player", "_DEFAULT_", "Owner" }));
        QCOMPARE(scopes(root, "Owner"), QList<Scope>({ Scope(), Scope{ Scope::Kind::World, "world1" } }));
        QCOMPARE(scopes(root, "Player"), QList<Scope>({ Scope() }));
        QCOMPARE(scopeNames(root, Scope::Kind::World), QStringList({ "world1" }));
        QCOMPARE(TabPlugin::property(root, "Player", Scope(), "tabprefix"), std::optional<QString>("&0&l[&7&lPlayer&0&l] &3"));
        QVERIFY(!TabPlugin::property(root, "Player", Scope(), "customtabname"));
        QCOMPARE(TabPlugin::property(root, "Owner", Scope{ Scope::Kind::World, "world1" }, "tabprefix"),
                 std::optional<QString>("&0&l[&a&lOwner&0&l] &a"));

        // values go next to the ones there are; the comments stay
        TabPlugin::setProperty(root, "Player", Scope(), "tabsuffix", QString(" &7*"));
        TabPlugin::setProperty(root, "_DEFAULT_", Scope(), "customtabname", QString(""));
        QVERIFY(document->serialize().startsWith(
            "#Owner:\n#  tabprefix: \"&0&l[&a&lOwner&0&l] &a\"\n#  tagprefix: \"&2&lOwner &a\"\nPlayer:\n"
            "  tabprefix: \"&0&l[&7&lPlayer&0&l] &3\"\n  tagprefix: \"&2&lPlayer &3\"\n  tabsuffix: \" &7*\"\n"));
        QVERIFY(document->serialize().contains("  customtabname: \"\"\n"));
        QCOMPARE(TabPlugin::property(root, "_DEFAULT_", Scope(), "customtabname"), std::optional<QString>(""));

        // a scope of a world or server
        const Scope lobby{ Scope::Kind::Server, "lobby" };
        TabPlugin::setProperty(root, "Player", lobby, "tagsuffix", QString(" &a[Lobby]"));
        QCOMPARE(scopes(root, "Player"), QList<Scope>({ Scope(), lobby }));
        QVERIFY(document->serialize().endsWith("per-server:\n  lobby:\n    Player:\n      tagsuffix: \" &a[Lobby]\"\n"));

        QVERIFY(renameHolder(root, "Player", "Member"));
        QVERIFY(!renameHolder(root, "Member", "_DEFAULT_"));
        QCOMPARE(holders(root), QStringList({ "Member", "_DEFAULT_", "Owner" }));
        QCOMPARE(TabPlugin::property(root, "Member", lobby, "tagsuffix"), std::optional<QString>(" &a[Lobby]"));

        // removing the last value of a world or server removes it
        removeScope(root, "Owner", Scope{ Scope::Kind::World, "world1" });
        QVERIFY(!root->contains("per-world"));
        QCOMPARE(holders(root), QStringList({ "Member", "_DEFAULT_" }));
        removeHolder(root, "Member");
        QVERIFY(!root->contains("per-server"));
        QCOMPARE(holders(root), QStringList({ "_DEFAULT_" }));

        addHolder(root, "admin");
        QCOMPARE(holders(root), QStringList({ "_DEFAULT_", "admin" }));
        QVERIFY(document->serialize().endsWith("admin: {}\n"));
        TabPlugin::setProperty(root, "admin", Scope(), "tabprefix", QString("&c"));
        QVERIFY(document->serialize().endsWith("admin:\n  tabprefix: \"&c\"\n"));
    }

    void test_format()
    {
        QCOMPARE(plainText("&aHello &l&bWorld"), QString("Hello World"));
        QCOMPARE(plainText("Tom & Jerry, %player% & co"), QString("Tom & Jerry, %player% & co"));
        QCOMPARE(plainText("\u00a7cRed <bold>bold</bold> #123456hex &#abcdefx {#000000}y #<ffffff>z"), QString("Red bold hex x y z"));

        auto runs = format("&aHi &lthere");
        QCOMPARE(runs.size(), 2);
        QCOMPARE(runs[0].color, std::optional<QColor>(QColor("#55ff55")));
        QVERIFY(!runs[0].bold);
        QVERIFY(runs[1].bold);
        QCOMPARE(runs[1].color, std::optional<QColor>(QColor("#55ff55")));

        // a color code ends bold in the old style, a MiniMessage color doesn't
        QVERIFY(!format("&l&cA").first().bold);
        runs = format("&c&lA<blue>B</blue>C");
        QCOMPARE(runs.size(), 3);
        QVERIFY(runs[0].bold && runs[1].bold && runs[2].bold);
        QCOMPARE(runs[1].color, std::optional<QColor>(QColor("#5555ff")));
        QCOMPARE(runs[2].color, std::optional<QColor>(QColor("#ff5555")));

        runs = format("&x&1&2&3&4&5&6z");
        QCOMPARE(runs.size(), 1);
        QCOMPARE(runs[0].color, std::optional<QColor>(QColor("#123456")));

        // TAB's gradients: each character has its own color, from the first to the last
        for (const auto& gradient :
             { QString("<#FF0000>abc</#0000FF>"), QString("{#FF0000>}abc{#0000FF<}"), QString("<$#FF0000>abc<$#0000FF>"),
               QString("<gradient:#FF0000>abc</gradient:#0000FF>"), QString("<gradient:red:blue>abc</gradient>") }) {
            runs = format(gradient);
            QCOMPARE(runs.size(), 3);
            QCOMPARE(runs[0].text, QString("a"));
            QCOMPARE(runs[0].color->red(), 0xff);
            QCOMPARE(runs[2].color->blue(), 0xff);
            QVERIFY(runs[1].color->red() < 0xff && runs[1].color->blue() > 0);
        }
        // formatting inside a gradient stays
        runs = format("<#FF0000>&lab</#00FF00>");
        QCOMPARE(runs.size(), 2);
        QVERIFY(runs[0].bold && runs[1].bold);

        const auto html = toHtml("&4&lBold <u>under</u>");
        QVERIFY(html.contains("font-weight:bold"));
        QVERIFY(html.contains("color:#aa0000"));
        QVERIFY(html.contains("text-decoration:underline"));
        QVERIFY(toHtml("<b>&").contains("&amp;"));
    }

    void test_toCode()
    {
        // what the visual editor writes is read back the same
        for (const auto* text : { "&aGreen &lbold&r plain", "&c&lA&9B", "&#123456hex &oitalic", "<#FF0000>&lgrad</#0000FF> after",
                                  "&kmagic&r &m&nboth", "plain %player% & more", "<red>mini <b>bold</b></red>" }) {
            const auto runs = format(text);
            QCOMPARE(lookKey(format(toCode(runs))), lookKey(runs));
        }
        QCOMPARE(toCode(format("&a&lHi")), QString("&a&lHi"));
        // a color code ends bold, so bold comes after the color
        QCOMPARE(toCode(format("&lA&cB")), QString("&lA&cB"));
        QCOMPARE(toCode(format("&cRed&r plain")), QString("&cRed&r plain"));
        QCOMPARE(toCode(format("<red>Red</red> plain")), QString("&cRed&r plain"));
        QCOMPARE(toCode(format("&#ABCDEFx")), QString("&#abcdefx"));

        // gradients stay gradients; the text after one keeps its last color, as in the game
        const auto runs = format("<gradient:#FF0000>abc</gradient:#0000FF>d");
        QCOMPARE(runs.size(), 4);
        QVERIFY(runs[0].gradient > 0);
        QCOMPARE(runs[2].gradient, runs[0].gradient);
        QCOMPARE(runs[3].gradient, 0);
        QCOMPARE(runs[0].gradientFrom, std::optional<QColor>(QColor("#ff0000")));
        QCOMPARE(runs[0].gradientTo, std::optional<QColor>(QColor("#0000ff")));
        QCOMPARE(toCode(runs), QString("<#ff0000>abc</#0000ff>&#0000ffd"));
        QCOMPARE(toCode(format("<#FF0000>a&lb</#00FF00>")), QString("<#ff0000>a&lb</#00ff00>"));

        // the look counts, not how it was written
        QCOMPARE(lookKey(format("&aHi")), lookKey(format("<green>Hi")));
        QCOMPARE(lookKey(format("&aH&ai")), lookKey(format("&aHi")));
        QVERIFY(lookKey(format("&aHi")) != lookKey(format("&bHi")));
        QVERIFY(lookKey(format("&aHi")) != lookKey(format("&a&lHi")));
        QCOMPARE(lookKey(format("<#FF0000>abc</#0000FF>")), lookKey(format("{#FF0000>}abc{#0000FF<}")));

        QCOMPARE(legacyColors().size(), 16);
        QCOMPARE(legacyColors()[12].code, QChar('c'));
        QCOMPARE(gradientColor({ QColor("#000000"), QColor("#ffffff") }, 1, 3), QColor(128, 128, 128));
    }

    void test_animations()
    {
        auto frame = [](const QString& name) -> QString {
            if (name == "Welcome") {
                return "&aHi %animation:Name%";
            }
            if (name == "Name") {
                return "&bthere";
            }
            return {};
        };
        QCOMPARE(withAnimations("[%animation:Welcome%] %animation:Missing%", frame), QString("[&aHi &bthere] %animation:Missing%"));
        // animations that use each other don't hang
        auto loop = [](const QString&) { return QString("%animation:Loop%"); };
        QCOMPARE(withAnimations("%animation:Loop%", loop), QString("%animation:Loop%"));
    }

    void test_files()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray config = "# comment\r\nheader-footer:\r\n  enabled: true\r\n";
        QVERIFY(write(dir.filePath("config.yml"), config));
        QVERIFY(write(dir.filePath("groups.yml"), "a:\n\tb: 1\n"));

        Files files;
        files.setFolder(dir.path());
        files.load();
        QVERIFY(files.exists(File::Config));
        QVERIFY(!files.exists(File::Users));
        QVERIFY(files.document(File::Config));
        QVERIFY(!files.document(File::Groups));
        QVERIFY(files.error(File::Groups).startsWith("Line 2:"));
        QVERIFY(files.document(File::Users));
        QVERIFY(!files.isModified());

        files.root(File::Config)->at({ "header-footer", "enabled" })->setBool(false);
        QVERIFY(files.isModified(File::Config));
        QVERIFY(!files.isModified(File::Users));
        // a text editor's \n become the \r\n of the file
        QVERIFY(files.setText(File::Groups, "Player:\n  tabprefix: \"&7\"\n"));
        QCOMPARE(files.root(File::Groups)->at({ "Player", "tabprefix" })->text(), QString("&7"));
        QVERIFY(!files.setText(File::Users, "x: 'open\n"));
        QVERIFY(!files.error(File::Users).isEmpty());
        QVERIFY(files.setText(File::Users, ""));
        QVERIFY(!files.isModified(File::Users));

        QString error;
        QVERIFY(files.save(&error));
        QVERIFY(!files.isModified());
        QCOMPARE(read(dir.filePath("config.yml")), QByteArray("# comment\r\nheader-footer:\r\n  enabled: false\r\n"));
        QCOMPARE(read(dir.filePath("groups.yml")), QByteArray("Player:\n  tabprefix: \"&7\"\n"));
        // nothing was changed in users.yml, so it isn't made
        QVERIFY(!QFile::exists(dir.filePath("users.yml")));
        QVERIFY(!files.changedOnDisk(File::Config));

        // TAB writes a file itself
        QVERIFY(write(dir.filePath("groups.yml"), "Player:\n  tabprefix: \"&8\"\n  tabsuffix: \"!\"\n"));
        QVERIFY(files.changedOnDisk(File::Groups));
        files.load(File::Groups);
        QCOMPARE(files.root(File::Groups)->at({ "Player", "tabsuffix" })->text(), QString("!"));
        QVERIFY(!files.changedOnDisk(File::Groups));
    }

    void test_replies()
    {
        QCOMPARE(Manager::replyIn("[12:00:00 INFO]: [TAB] [TAB] Successfully reloaded"), std::optional<QString>("Successfully reloaded"));
        QCOMPARE(Manager::replyIn("[12:00:00 INFO]: [TAB] Scoreboard enabled"), std::optional<QString>("Scoreboard enabled"));
        QCOMPARE(Manager::replyIn("[12:00:00] [Server thread/INFO]: [TAB] Colored output: \"&aHi\""),
                 std::optional<QString>("Colored output: \"&aHi\""));
        QCOMPARE(Manager::replyIn("[12:00:00 INFO] [tab]: Usage: /btab scoreboard show <scoreboard> [player]"),
                 std::optional<QString>("Usage: /btab scoreboard show <scoreboard> [player]"));
        QVERIFY(!Manager::replyIn("[12:00:00 INFO]: Done (3.1s)! For help, type \"help\""));
    }

    void test_knownPlayers()
    {
        QTemporaryDir dir;
        QVERIFY(
            write(dir.filePath("usercache.json"),
                  "[{\"name\":\"zed\",\"uuid\":\"11111111-1111-1111-1111-111111111111\",\"expiresOn\":\"2026-12-22 01:00:00 -0500\"},"
                  "{\"name\":\"Alex\",\"uuid\":\"22222222-2222-2222-2222-222222222222\",\"expiresOn\":\"2026-12-22 01:00:00 -0500\"}]"));
        const auto players = knownPlayers(dir.path());
        QCOMPARE(players.size(), 2);
        QCOMPARE(players[0].name, QString("Alex"));
        QCOMPARE(players[1].uuid, QString("11111111-1111-1111-1111-111111111111"));
        QVERIFY(knownPlayers(dir.filePath("missing")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TabPluginTest)

#include "TabPlugin_test.moc"
