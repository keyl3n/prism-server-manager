#include <QTest>

#include "server/Yaml.h"

using namespace Server::Yaml;

namespace {
// shaped like the config.yml of TAB 6.2.1
const QString s_config =
    "# https://github.com/NEZNAMY/TAB/wiki/Feature-guide:-Header-&-Footer\n"
    "header-footer:\n"
    "  enabled: true\n"
    "  designs:\n"
    "    world-test:\n"
    "      display-condition: \"%world%=test\"\n"
    "      header:\n"
    "        - \"Test header in world 'test'\"\n"
    "    default:\n"
    "      footer:\n"
    "        - \"\"\n"
    "        - \"&7Online players: &f%online%\"\n"
    "\n"
    "playerlist-objective:\n"
    "  enabled: true\n"
    "  value: \"%ping%\"\n"
    "  title: \"TAB\" # Only visible on Bedrock Edition\n"
    "  render-type: INTEGER\n"
    "\n"
    "global-playerlist:\n"
    "  spy-servers: [spyserver1, spyserver2]\n"
    "placeholder-output-replacements:\n"
    "  \"%essentials_vanished%\":\n"
    "    \"yes\": \"&7| Vanished\"\n"
    "    \"no\": \"\"\n"
    "\n"
    "# Internal value, do not change this\n"
    "config-version: 7\n";

Document parse(const QString& text)
{
    QString error;
    auto document = Document::parse(text, &error);
    if (!document) {
        qWarning() << error;
        return {};
    }
    return *document;
}
}  // namespace

class YamlTest : public QObject {
    Q_OBJECT

   private slots:
    void test_readValues()
    {
        auto document = parse(s_config);
        auto root = document.root();
        QCOMPARE(root->keys(), QStringList({ "header-footer", "playerlist-objective", "global-playerlist",
                                             "placeholder-output-replacements", "config-version" }));
        QCOMPARE(root->at({ "header-footer", "enabled" })->toBool(), std::optional<bool>(true));
        QCOMPARE(root->at({ "header-footer", "designs" })->keys(), QStringList({ "world-test", "default" }));
        QCOMPARE(root->at({ "header-footer", "designs", "default", "footer" })->strings(),
                 QStringList({ "", "&7Online players: &f%online%" }));
        QCOMPARE(root->at({ "header-footer", "designs", "world-test", "header" })->strings(),
                 QStringList({ "Test header in world 'test'" }));
        QCOMPARE(root->at({ "playerlist-objective", "title" })->text(), QString("TAB"));
        QCOMPARE(root->at({ "global-playerlist", "spy-servers" })->strings(), QStringList({ "spyserver1", "spyserver2" }));
        QCOMPARE(root->at({ "placeholder-output-replacements", "%essentials_vanished%" })->keys(), QStringList({ "yes", "no" }));
        QCOMPARE(root->at({ "config-version" })->toInt(), std::optional<qint64>(7));
        QVERIFY(!root->at({ "header-footer", "missing" }));
        QCOMPARE(document.serialize(), s_config);
    }

    void test_changeKeepsTheRest()
    {
        auto document = parse(s_config);
        auto root = document.root();
        root->at({ "playerlist-objective", "value" })->setText("%health%");
        root->at({ "playerlist-objective", "title" })->setText("Ping");
        root->at({ "playerlist-objective", "render-type" })->setText("HEARTS", Node::Style::Plain);
        root->at({ "header-footer", "enabled" })->setBool(false);
        auto expected = s_config;
        expected.replace("  value: \"%ping%\"", "  value: \"%health%\"")
            .replace("  title: \"TAB\" # Only", "  title: \"Ping\" # Only")
            .replace("render-type: INTEGER", "render-type: HEARTS")
            .replace("  enabled: true\n  designs", "  enabled: false\n  designs");
        QCOMPARE(document.serialize(), expected);
    }

    void test_quoting()
    {
        auto document = parse("a: plain\nb: 'single'\nc: \"double\"\n");
        auto root = document.root();
        root->get("a")->setText("still plain");
        root->get("b")->setText("it's");
        root->get("c")->setText("tab\there");
        root->child("yes")->setText("yes");
        root->child("237d8b55-3f97-4749-aa60-e9fe97b45062")->setText("%player%");
        root->child("number")->setInt(42);
        root->child("color")->setText("&a[Member] ");
        QCOMPARE(document.serialize(),
                 QString("a: still plain\nb: 'it''s'\nc: \"tab\\there\"\n\"yes\": \"yes\"\n"
                         "\"237d8b55-3f97-4749-aa60-e9fe97b45062\": \"%player%\"\nnumber: 42\ncolor: \"&a[Member] \"\n"));
        // plain text that YAML would read as something else gets quotes
        root->get("a")->setText("true");
        root->get("number")->setText("0");
        QVERIFY(document.serialize().startsWith("a: \"true\"\n"));
        QVERIFY(document.serialize().contains("number: \"0\"\n"));
        QVERIFY(isPlainSafe("COLUMNS"));
        QVERIFY(!isPlainSafe("%ping%"));
        QVERIFY(!isPlainSafe("off"));
        QVERIFY(!isPlainSafe("1.5"));
        QVERIFY(!isPlainSafe("a: b"));
        QVERIFY(!isPlainSafe(" padded"));
    }

    void test_lists()
    {
        auto document = parse(s_config);
        auto root = document.root();
        auto footer = root->at({ "header-footer", "designs", "default", "footer" });
        footer->setStrings({ "", "&7Online players: &f%online%", "&7Ping: %ping%" });
        QVERIFY(document.serialize().contains("        - \"&7Online players: &f%online%\"\n        - \"&7Ping: %ping%\"\n\nplayerlist"));
        // a new list under an existing design
        root->at({ "header-footer", "designs", "default" })->child("header")->setStrings({ "Welcome" });
        QVERIFY(document.serialize().contains("        - \"&7Ping: %ping%\"\n      header:\n        - \"Welcome\"\n"));
        // flow lists stay flow lists
        root->at({ "global-playerlist", "spy-servers" })->setStrings({ "spy", "lobby, 2" });
        QVERIFY(document.serialize().contains("  spy-servers: [spy, \"lobby, 2\"]\n"));
        root->at({ "global-playerlist", "spy-servers" })->setStrings({});
        QVERIFY(document.serialize().contains("  spy-servers: []\n"));
        // a list emptied in block style is written as []
        footer->setStrings({});
        QVERIFY(document.serialize().contains("      footer: []\n"));
    }

    void test_compactLists()
    {
        // what YAML libraries write: the items at the same indentation as their key
        const QString text = "texts:\n- '&aone'\n- '&btwo'\nnext: 1\n";
        auto document = parse(text);
        QCOMPARE(document.root()->get("texts")->strings(), QStringList({ "&aone", "&btwo" }));
        QCOMPARE(document.serialize(), text);
        document.root()->get("texts")->setStrings({ "&aone", "&btwo", "it's" });
        QCOMPARE(document.serialize(), QString("texts:\n- '&aone'\n- '&btwo'\n- 'it''s'\nnext: 1\n"));
    }

    void test_addRemoveRenameMove()
    {
        auto document = parse(s_config);
        auto root = document.root();
        auto designs = root->at({ "header-footer", "designs" });
        QVERIFY(designs->rename("world-test", "nether"));
        QVERIFY(!designs->rename("nether", "default"));
        QCOMPARE(designs->keys(), QStringList({ "nether", "default" }));
        designs->move(1, 0);
        QCOMPARE(designs->keys(), QStringList({ "default", "nether" }));
        designs->insert(1, "copy", designs->get("nether")->clone());
        designs->get("copy")->child("display-condition")->setText("%world%=copy");
        QCOMPARE(designs->get("nether")->get("display-condition")->text(), QString("%world%=test"));

        // removing an entry takes the comments in front of it along
        QVERIFY(root->remove("config-version"));
        QVERIFY(!document.serialize().contains("Internal value"));

        // new sections go at the end, indented like the rest of the file
        root->ensure({ "belowname-objective", "enabled" })->setBool(true);
        QVERIFY(document.serialize().endsWith("belowname-objective:\n  enabled: true\n"));
        QVERIFY(root->removeAt({ "belowname-objective", "enabled" }));
        QVERIFY(document.serialize().endsWith("belowname-objective: {}\n"));

        const auto reread = parse(document.serialize());
        QCOMPARE(reread.root()->at({ "header-footer", "designs" })->keys(), QStringList({ "default", "copy", "nether" }));
        QCOMPARE(reread.root()->at({ "header-footer", "designs", "copy", "display-condition" })->text(), QString("%world%=copy"));
    }

    void test_scalars()
    {
        // SnakeYAML splits long double-quoted values over lines
        auto document = parse(
            "long: \"aaaa bbbb\\\n"
            "  \\ cccc\"\n"
            "folded: \"one\n"
            "  two\n"
            "\n"
            "  three\"\n"
            "plain: first\n"
            "  second\n"
            "escapes: \"\\u00a7a\\x41\\\"\\\\\"\n"
            "single: 'it''s'\n"
            "literal: |\n"
            "  line 1\n"
            "  line 2\n"
            "stripped: >-\n"
            "  folded\n"
            "  text\n"
            "empty:\n"
            "tilde: ~\n");
        auto root = document.root();
        QCOMPARE(root->get("long")->text(), QString("aaaa bbbb cccc"));
        QCOMPARE(root->get("folded")->text(), QString("one two\nthree"));
        QCOMPARE(root->get("plain")->text(), QString("first second"));
        QCOMPARE(root->get("escapes")->text(), QString::fromUtf8("\xc2\xa7"
                                                                 "aA\"\\"));
        QCOMPARE(root->get("single")->text(), QString("it's"));
        QCOMPARE(root->get("literal")->text(), QString("line 1\nline 2\n"));
        QCOMPARE(root->get("stripped")->text(), QString("folded text"));
        QVERIFY(root->get("empty")->isNull());
        QVERIFY(root->get("tilde")->isNull());
        QCOMPARE(root->get("literal")->strings(), QStringList({ "line 1\nline 2\n" }));

        // changed values that can't be written the way they were get double quotes
        root->get("literal")->setText("one\ntwo");
        QVERIFY(document.serialize().contains("literal: \"one\\ntwo\"\nstripped: >-\n  folded\n  text\n"));
        root->get("empty")->setText("filled");
        QVERIFY(document.serialize().contains("empty: \"filled\"\n"));
    }

    void test_structures()
    {
        const QString text =
            "list-of-maps:\n"
            "  - name: a\n"
            "    value: 1\n"
            "  - name: b\n"
            "nested:\n"
            "  - - x\n"
            "    - y\n"
            "flow-map: {a: 1, 'b c': [d, e]}\n"
            "spaced :   value   \n"
            "comment-only: # nothing here\n"
            "  child: 1\n";
        auto document = parse(text);
        QCOMPARE(document.serialize(), text);
        auto root = document.root();
        QCOMPARE(root->get("list-of-maps")->size(), 2);
        QCOMPARE(root->get("list-of-maps")->item(1)->get("name")->text(), QString("b"));
        QCOMPARE(root->get("nested")->item(0)->strings(), QStringList({ "x", "y" }));
        QCOMPARE(root->at({ "flow-map", "b c" })->strings(), QStringList({ "d", "e" }));
        QCOMPARE(root->get("spaced")->text(), QString("value"));
        QCOMPARE(root->at({ "comment-only", "child" })->toInt(), std::optional<qint64>(1));

        root->get("list-of-maps")->item(0)->get("value")->setInt(2);
        root->at({ "flow-map", "a" })->setInt(5);
        QVERIFY(document.serialize().contains("    value: 2\n"));
        QVERIFY(document.serialize().contains("flow-map: {a: 5, 'b c': [d, e]}\n"));
    }

    void test_emptyFiles()
    {
        // YAML libraries write an empty map as {}
        auto document = parse("{}\n");
        QCOMPARE(document.root()->size(), 0);
        QCOMPARE(document.serialize(), QString("{}\n"));
        document.root()->ensure({ "_DEFAULT_", "tabprefix" })->setText("&7");
        QCOMPARE(document.serialize(), QString("_DEFAULT_:\n  tabprefix: \"&7\"\n"));

        auto blank = parse("");
        QCOMPARE(blank.serialize(), QString());
        blank.root()->child("key")->setText("value");
        QCOMPARE(blank.serialize(), QString("key: \"value\"\n"));

        auto comments = parse("# only a comment\n");
        QCOMPARE(comments.root()->size(), 0);
        QCOMPARE(comments.serialize(), QString("# only a comment\n"));
    }

    void test_lineEndings()
    {
        // Paper writes the comments at the top with \r\n and the rest with \n
        const QString mixed = "# header\r\n\r\nkey: 1\nother:\n  - a\n";
        auto document = parse(mixed);
        QCOMPARE(document.serialize(), mixed);
        document.root()->get("key")->setInt(2);
        QCOMPARE(document.serialize(), QString("# header\r\n\r\nkey: 2\nother:\n  - a\n"));

        const QString windows = "a: 1 # one\r\nb:\r\n  - x\r\n";
        auto crlf = parse(windows);
        QCOMPARE(crlf.serialize(), windows);
        crlf.root()->child("c")->setText("new");
        QCOMPARE(crlf.serialize(), QString("a: 1 # one\r\nb:\r\n  - x\r\nc: \"new\"\r\n"));

        auto noNewline = parse("a: 1");
        QCOMPARE(noNewline.serialize(), QString("a: 1"));
    }

    void test_errors()
    {
        QString error;
        QVERIFY(!Document::parse("a:\n\tb: 1\n", &error));
        QVERIFY(error.startsWith("Line 2:"));
        QVERIFY(!Document::parse("a: \"open\nb: 1\n", &error));
        QVERIFY(error.startsWith("Line 1:"));
        QVERIFY(!Document::parse("a: 1\n  b: 2\n", &error));
        QVERIFY(!Document::parse("- a\n- b\n", &error));
        QVERIFY(!Document::parse("a: [1, 2\n", &error));
        QVERIFY(!Document::parse("just text\n", &error));
        QVERIFY(!Document::parse("a: 'x' y\n", &error));
    }
};

QTEST_GUILESS_MAIN(YamlTest)

#include "Yaml_test.moc"
