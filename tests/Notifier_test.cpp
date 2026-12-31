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

#include <QTest>

#include "server/ContentUpdates.h"
#include "server/Notifier.h"

using Server::Notifier;

class NotifierTest : public QObject {
    Q_OBJECT

   private slots:
    void eventsHaveUniqueIds()
    {
        QSet<QString> ids;
        for (const auto& event : Notifier::events()) {
            QVERIFY(!event.id.contains(','));
            QVERIFY(!event.label.isEmpty());
            ids.insert(event.id);
            QCOMPARE(Notifier::info(event.event).id, event.id);
        }
        QCOMPARE(ids.size(), Notifier::events().size());
    }

    void settings()
    {
        const QSet<QString> ids{ "crashed", "joined" };
        QCOMPARE(Notifier::eventIds(Notifier::toSetting(ids)), ids);
        // an empty value would be replaced by the default when it's read again
        QVERIFY(!Notifier::toSetting({}).isEmpty());
        QVERIFY(Notifier::eventIds(Notifier::toSetting({})).isEmpty());
    }

    void webhookUrls_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("valid");
        QTest::newRow("discord.com") << "https://discord.com/api/webhooks/123456789012345678/abc-DEF_123" << true;
        QTest::newRow("discordapp.com") << "https://discordapp.com/api/webhooks/123456789012345678/abc-DEF_123" << true;
        QTest::newRow("no TLS") << "http://discord.com/api/webhooks/123456789012345678/abc" << false;
        QTest::newRow("other site") << "https://example.com/api/webhooks/123456789012345678/abc" << false;
        QTest::newRow("fake subdomain") << "https://discord.com.example.com/api/webhooks/123456789012345678/abc" << false;
        QTest::newRow("user info") << "https://discord.com@example.com/api/webhooks/123456789012345678/abc" << false;
        QTest::newRow("no token") << "https://discord.com/api/webhooks/123456789012345678" << false;
        QTest::newRow("empty") << "" << false;
    }

    void webhookUrls()
    {
        QFETCH(QString, url);
        QFETCH(bool, valid);
        QCOMPARE(Notifier::isWebhookUrl(url), valid);
    }

    void escapesMarkdown()
    {
        QCOMPARE(Notifier::escapeMarkdown("_Steve_"), QString("\\_Steve\\_"));
        QVERIFY(!Notifier::escapeMarkdown("[a](https://example.com)").startsWith('['));
        QCOMPARE(Notifier::escapeMarkdown("Alex"), QString("Alex"));
    }

    void contentUpdatesRoundTrip()
    {
        const QList<Server::ContentUpdate> updates{ { "Foo.jar", "Foo", "1.0", "1.1", "Hangar" }, { "Bär.jar", "Bär", "", "2", "Modrinth" } };
        const auto read = Server::ContentUpdate::listFromJson(Server::ContentUpdate::listToJson(updates));
        QCOMPARE(read.size(), 2);
        QCOMPARE(read[0].newVersion, QString("1.1"));
        QCOMPARE(read[1].file, QString("Bär.jar"));
        QCOMPARE(read[1].provider, QString("Modrinth"));
        QVERIFY(Server::ContentUpdate::listFromJson("garbage").isEmpty());
    }
};

QTEST_GUILESS_MAIN(NotifierTest)

#include "Notifier_test.moc"
