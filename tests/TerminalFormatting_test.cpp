#include <QTest>

#include "logs/LogParser.h"
#include "logs/TerminalFormatting.h"

using namespace TerminalFormatting;

class TerminalFormattingTest : public QObject {
    Q_OBJECT

   private slots:
    // lines Paper 26.3 prints with -Dterminal.ansi=true and COLORTERM=truecolor
    void test_paperTrueColor()
    {
        const QString line = "[00:39:20 INFO]:  \x1b[38;2;85;85;85m- \x1b[0m\x1b[38;2;85;255;85mLuckPerms\x1b[0m";
        QVERIFY(hasCodes(line));
        QCOMPARE(strip(line), QString("[00:39:20 INFO]:  - LuckPerms"));
        auto spans = parse(line);
        QCOMPARE(spans.size(), 3);
        QCOMPARE(spans[0].text, QString("[00:39:20 INFO]:  "));
        QVERIFY(!spans[0].style.foreground);
        QCOMPARE(spans[1].text, QString("- "));
        QCOMPARE(spans[1].style.foreground->rgb, QColor(85, 85, 85));
        QCOMPARE(spans[2].text, QString("LuckPerms"));
        QCOMPARE(spans[2].style.foreground->rgb, QColor(85, 255, 85));
    }

    void test_wholeLineWarning()
    {
        // Paper colors warnings as a whole and resets at the start of the next line
        const QString line = "\x1b[m\x1b[33;1m[00:39:10 WARN]: The server will make no attempt to authenticate usernames. Beware.";
        auto spans = parse(line);
        QCOMPARE(spans.size(), 1);
        QVERIFY(spans[0].style.foreground->isPalette());
        QCOMPARE(spans[0].style.foreground->index, 3);
        QVERIFY(spans[0].style.bold);
        QCOMPARE(LogParser::guessLevel(line, MessageLevel::Unknown), MessageLevel::Warning);
    }

    void test_styles()
    {
        auto spans = parse("\x1b[1;3;4;9mall\x1b[22;23;24;29mnone\x1b[7minverse\x1b[27;2mfaint\x1b[0m");
        QCOMPARE(spans.size(), 4);
        QVERIFY(spans[0].style.bold && spans[0].style.italic && spans[0].style.underline && spans[0].style.strikeOut);
        QVERIFY(!spans[1].style.bold && !spans[1].style.italic && !spans[1].style.underline && !spans[1].style.strikeOut);
        QVERIFY(spans[2].style.inverse);
        QVERIFY(!spans[3].style.inverse && spans[3].style.faint);
    }

    void test_colors()
    {
        auto spans = parse("\x1b[31mred\x1b[94mbright blue\x1b[38;5;208morange\x1b[38;5;244mgray\x1b[48;2;1;2;3mback\x1b[39;49mplain");
        QCOMPARE(spans.size(), 6);
        QCOMPARE(spans[0].style.foreground->index, 1);
        QCOMPARE(spans[1].style.foreground->index, 12);
        QCOMPARE(spans[2].style.foreground->rgb, QColor(255, 135, 0));
        QCOMPARE(spans[3].style.foreground->rgb, QColor(128, 128, 128));
        QCOMPARE(spans[4].style.background->rgb, QColor(1, 2, 3));
        QVERIFY(!spans[5].style.foreground && !spans[5].style.background);

        // colon separated sub-parameters, with and without a color space
        auto colon = parse("\x1b[38:2::10:20:30ma\x1b[38:2:40:50:60mb\x1b[38:5:9mc");
        QCOMPARE(colon[0].style.foreground->rgb, QColor(10, 20, 30));
        QCOMPARE(colon[1].style.foreground->rgb, QColor(40, 50, 60));
        QCOMPARE(colon[2].style.foreground->index, 9);
    }

    void test_otherSequences()
    {
        // cursor movement, erasing, window titles and character sets have no place in a log
        QCOMPARE(strip("\x1b[2K\x1b[1Gtext\x1b]0;title\x07 more\x1b(B"), QString("text more"));
        QCOMPARE(strip("cut off \x1b[38;2;1"), QString("cut off "));
        QCOMPARE(strip("plain"), QString("plain"));
    }

    void test_minecraftCodes()
    {
        const QString section(QChar(0x00a7));
        auto spans = parse(section + "aGreen " + section + "lbold" + section + "r normal " + section + "x" + section + "f" + section + "f" + section + "8" +
                           section + "8" + section + "0" + section + "0hex " + section + "zsection");
        QCOMPARE(spans.size(), 4);
        QCOMPARE(spans[0].text, QString("Green "));
        QCOMPARE(spans[0].style.foreground->rgb, QColor(0x55, 0xFF, 0x55));
        QCOMPARE(spans[1].text, QString("bold"));
        QVERIFY(spans[1].style.bold);
        QCOMPARE(spans[2].text, QString(" normal "));
        QVERIFY(!spans[2].style.foreground && !spans[2].style.bold);
        // unknown codes stay in the text
        QCOMPARE(spans[3].text, QString("hex ") + section + "zsection");
        QCOMPARE(spans[3].style.foreground->rgb, QColor(0xFF, 0x88, 0x00));

        // a color code ends bold
        auto reset = parse(section + "lbold" + section + "cred");
        QCOMPARE(reset.size(), 2);
        QVERIFY(!reset[1].style.bold);
    }

    void test_extendedPalette()
    {
        QCOMPARE(extendedColor(16), QColor(0, 0, 0));
        QCOMPARE(extendedColor(231), QColor(255, 255, 255));
        QCOMPARE(extendedColor(196), QColor(255, 0, 0));
        QCOMPARE(extendedColor(232), QColor(8, 8, 8));
        QCOMPARE(extendedColor(255), QColor(238, 238, 238));
    }
};

QTEST_GUILESS_MAIN(TerminalFormattingTest)

#include "TerminalFormatting_test.moc"
