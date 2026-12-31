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

#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

#include "Json.h"
#include "minecraft/mod/MetadataHandler.h"
#include "modplatform/hangar/HangarAPI.h"
#include "modplatform/hangar/HangarCheckUpdate.h"

using ModPlatform::IndexedVersionType;

class HangarTest : public QObject {
    Q_OBJECT

    static QByteArray versions()
    {
        return "{\"pagination\":{\"count\":3,\"limit\":25,\"offset\":0},\"result\":["
               "{\"id\":300,\"projectId\":7,\"name\":\"2.0-SNAPSHOT\",\"createdAt\":\"2026-03-01T00:00:00Z\",\"channel\":{\"name\":\"Snapshot\","
               "\"flags\":[\"UNSTABLE\"]},\"downloads\":{\"PAPER\":{\"fileInfo\":{\"name\":\"Foo-2.0.jar\",\"sizeBytes\":3,\"sha256Hash\":\"CC\"},"
               "\"externalUrl\":null,\"downloadUrl\":\"https://hangarcdn.papermc.io/plugins/a/Foo/versions/2.0/PAPER/Foo-2.0.jar\"}},"
               "\"pluginDependencies\":{},\"platformDependencies\":{\"PAPER\":[\"26.1\"]}},"
               "{\"id\":200,\"projectId\":7,\"name\":\"1.1\",\"createdAt\":\"2026-02-01T00:00:00Z\",\"description\":\"* Fixes\","
               "\"channel\":{\"name\":\"Release\",\"flags\":[]},"
               "\"downloads\":{\"PAPER\":{\"fileInfo\":{\"name\":\"../Foo-1.1.jar\",\"sizeBytes\":2,\"sha256Hash\":\"bb\"},"
               "\"externalUrl\":null,\"downloadUrl\":\"https://hangarcdn.papermc.io/plugins/a/Foo/versions/1.1/PAPER/Foo-1.1.jar\"},"
               "\"VELOCITY\":{\"fileInfo\":{\"name\":\"Foo-Velocity-1.1.jar\",\"sizeBytes\":2,\"sha256Hash\":\"dd\"},"
               "\"externalUrl\":null,\"downloadUrl\":\"https://hangarcdn.papermc.io/plugins/a/Foo/versions/1.1/VELOCITY/Foo-1.1.jar\"}},"
               "\"pluginDependencies\":{\"PAPER\":[{\"name\":\"Vault\",\"projectId\":9,\"required\":true},"
               "{\"name\":\"Other\",\"projectId\":null,\"required\":false,\"externalUrl\":\"https://example.com\"}]},"
               "\"platformDependencies\":{\"PAPER\":[\"1.21\",\"1.21.1\"],\"VELOCITY\":[\"3.4\"]}},"
               "{\"id\":100,\"projectId\":7,\"name\":\"1.0\",\"createdAt\":\"2026-01-01T00:00:00Z\",\"channel\":{\"name\":\"Release\",\"flags\":[]},"
               "\"downloads\":{\"PAPER\":{\"fileInfo\":null,\"externalUrl\":\"https://example.com/foo\",\"downloadUrl\":null}},"
               "\"pluginDependencies\":{},\"platformDependencies\":{\"PAPER\":[\"1.21\"]}}]}";
    }

    static ModPlatform::IndexedVersion version(int index, ModPlatform::ModLoaderType loader = ModPlatform::Paper)
    {
        auto object = QJsonDocument::fromJson(versions()).object()["result"].toArray()[index].toObject();
        return HangarAPI(loader).loadIndexedPackVersion(object);
    }

   private slots:
    void loadsVersions()
    {
        const auto paper = version(1);
        QCOMPARE(paper.addonId.toString(), QString("7"));
        QCOMPARE(paper.fileId.toString(), QString("200"));
        QCOMPARE(paper.version, QString("1.1"));
        // a file name must not lead out of the plugins folder
        QCOMPARE(paper.fileName, QString("Foo-1.1.jar"));
        QCOMPARE(paper.hash_type, QString("sha256"));
        QCOMPARE(paper.hash, QString("bb"));
        QCOMPARE(paper.mcVersion, QStringList({ "1.21", "1.21.1" }));
        QVERIFY(paper.version_type == IndexedVersionType::Release);
        QVERIFY(paper.loaders.testFlag(ModPlatform::Purpur));
        // dependencies that aren't on Hangar can't be downloaded
        QCOMPARE(paper.dependencies.size(), 1);
        QCOMPARE(paper.dependencies[0].addonId.toString(), QString("9"));

        const auto velocity = version(1, ModPlatform::Velocity);
        QCOMPARE(velocity.fileName, QString("Foo-Velocity-1.1.jar"));
        QVERIFY(velocity.loaders == ModPlatform::ModLoaderTypes(ModPlatform::Velocity));

        QVERIFY(version(0).version_type == IndexedVersionType::Alpha);
        // only an external link: nothing to download
        QVERIFY(version(2).downloadUrl.isEmpty());
        QVERIFY(!version(2).fileId.isValid());
    }

    void findsNewest()
    {
        const QList all{ version(2), version(1), version(0) };
        QCOMPARE(HangarCheckUpdate::newest(all, IndexedVersionType::Release)->version, QString("1.1"));
        QCOMPARE(HangarCheckUpdate::newest(all, IndexedVersionType::Alpha)->version, QString("2.0-SNAPSHOT"));
        QCOMPARE(HangarCheckUpdate::newest({ version(0) }, IndexedVersionType::Release)->version, QString("2.0-SNAPSHOT"));
        QVERIFY(!HangarCheckUpdate::newest({}, IndexedVersionType::Release));
    }

    void findsFilesByHash()
    {
        const auto document = QJsonDocument::fromJson(versions());
        QCOMPARE(HangarAPI::findFile(document, "cc")->version, QString("2.0-SNAPSHOT"));
        QCOMPARE(HangarAPI::findFile(document, "dd")->fileName, QString("Foo-Velocity-1.1.jar"));
        QVERIFY(!HangarAPI::findFile(document, "ee"));
        QVERIFY(!HangarAPI::findFile({}, "ee"));
    }

    void searchUrls()
    {
        ResourceAPI::SearchArgs args;
        args.offset = 25;
        args.search = "a+b & c";
        args.versions = std::vector<Version>{ Version("1.21") };
        const QUrl paper(*HangarAPI(ModPlatform::Paper).getSearchURL(args));
        const QUrlQuery query(paper);
        QCOMPARE(query.queryItemValue("query", QUrl::FullyDecoded), QString("a+b & c"));
        QVERIFY(!paper.query(QUrl::FullyEncoded).contains("a+b"));
        QCOMPARE(query.queryItemValue("offset"), QString("25"));
        QCOMPARE(query.queryItemValue("platform"), QString("PAPER"));
        QCOMPARE(query.queryItemValue("version"), QString("1.21"));
        QVERIFY(!query.hasQueryItem("tag"));

        args.loaders = ModPlatform::Folia;
        QCOMPARE(QUrlQuery(QUrl(*HangarAPI(ModPlatform::Folia).getSearchURL(args))).queryItemValue("tag"), QString("SUPPORTS_FOLIA"));
        // proxies have no Minecraft version
        args.loaders = ModPlatform::Velocity;
        const QUrlQuery velocity(QUrl(*HangarAPI(ModPlatform::Velocity).getSearchURL(args)));
        QCOMPARE(velocity.queryItemValue("platform"), QString("VELOCITY"));
        QVERIFY(!velocity.hasQueryItem("version"));

        QVERIFY(HangarAPI::validateModLoaders(ModPlatform::Purpur | ModPlatform::Paper));
        QVERIFY(!HangarAPI::validateModLoaders(ModPlatform::Fabric));
        QVERIFY(!HangarAPI::validateModLoaders(ModPlatform::Bukkit | ModPlatform::Spigot));
    }

    void loadsProjects()
    {
        auto object = QJsonDocument::fromJson(
                          "{\"id\":7,\"name\":\"Foo Plugin\",\"namespace\":{\"owner\":\"a\",\"slug\":\"Foo\"},\"description\":\"Does foo\","
                          "\"avatarUrl\":\"https://hangarcdn.papermc.io/avatars/project/7.webp?v=1\",\"settings\":{\"links\":[{\"links\":["
                          "{\"name\":\"Issues\",\"url\":\"https://example.com/issues\"},{\"name\":\"Chat\",\"url\":\"https://discord.gg/x\"}]}]},"
                          "\"mainPageContent\":\"# Foo\"}")
                          .object();
        ModPlatform::IndexedPack pack;
        HangarAPI().loadIndexedPack(pack, object);
        QCOMPARE(pack.addonId.toString(), QString("7"));
        QCOMPARE(pack.slug, QString("Foo"));
        QCOMPARE(pack.websiteUrl, QString("https://hangar.papermc.io/a/Foo"));
        QCOMPARE(pack.extraData.issuesUrl, QString("https://example.com/issues"));
        QCOMPARE(pack.extraData.discordUrl, QString("https://discord.gg/x"));
        QCOMPARE(pack.extraData.body, QString("# Foo"));

        QJsonObject broken{ { "id", 7 } };
        QVERIFY_THROWS_EXCEPTION(Json::JsonException, HangarAPI().loadIndexedPack(pack, broken));
    }

    void metadataRoundTrip()
    {
        QTemporaryDir folder;
        const QDir index(folder.path());
        ModPlatform::IndexedPack pack;
        pack.name = "Foo Plugin";
        pack.slug = "Foo";
        pack.addonId = "7";
        pack.provider = ModPlatform::ResourceProvider::HANGAR;
        auto installed = version(1);
        auto written = Metadata::create(index, pack, installed);
        Metadata::update(index, written);

        const auto read = Metadata::get(index, QString("Foo"));
        QVERIFY(read.isValid());
        QVERIFY(read.provider == ModPlatform::ResourceProvider::HANGAR);
        QCOMPARE(read.project_id.toString(), QString("7"));
        QCOMPARE(read.file_id.toString(), QString("200"));
        QCOMPARE(read.hash, QString("bb"));
        // the way folders are read
        QCOMPARE(Metadata::get(index, QString("Foo.pw.toml")).slug, QString("Foo"));
        QVariant id("7");
        QCOMPARE(Metadata::get(index, id).name, QString("Foo Plugin"));
    }
};

QTEST_GUILESS_MAIN(HangarTest)

#include "Hangar_test.moc"
