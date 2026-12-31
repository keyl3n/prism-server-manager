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

#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

#include "FileSystem.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ResourceFolderModel.h"
#include "server/ContentHistory.h"

using Server::ContentHistory;

class ContentHistoryTest : public QObject {
    Q_OBJECT

    static void write(const QString& path, const QByteArray& content)
    {
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(content);
    }
    static QByteArray read(const QString& path)
    {
        QFile file(path);
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    }
    /// a jar as if its plugin.yml had been read
    static std::unique_ptr<Mod> plugin(const QString& path, const QString& version)
    {
        auto mod = std::make_unique<Mod>(QFileInfo(path));
        ModDetails details;
        details.mod_id = "Foo";
        details.name = "Foo";
        details.version = version;
        mod->setDetails(details);
        return mod;
    }

   private slots:
    void keepsAndRestores()
    {
        QTemporaryDir folder;
        const QDir plugins(FS::PathCombine(folder.path(), "plugins"));
        QVERIFY(plugins.mkpath(".index"));
        ContentHistory history(FS::PathCombine(folder.path(), "plugin-history"));

        // 1.0 is replaced by 1.1, as an update does it
        const auto oldPath = plugins.absoluteFilePath("Foo-1.0.jar");
        write(oldPath, "one");
        auto installed = plugin(oldPath, "1.0");
        Metadata::ModStruct metadata;
        metadata.slug = "foo";
        metadata.name = "Foo";
        metadata.filename = "Foo-1.0.jar";
        metadata.provider = ModPlatform::ResourceProvider::MODRINTH;
        metadata.mod_id() = "abc";
        metadata.version() = "v1";
        installed->setMetadata(metadata);
        QCOMPARE(history.keep(*installed), QString());
        // the installed version can't be put back
        QVERIFY(history.versions(*installed).isEmpty());
        QVERIFY(QFile::remove(oldPath));
        const auto newPath = plugins.absoluteFilePath("Foo-1.1.jar.disabled");
        write(newPath, "two");
        installed = plugin(newPath, "1.1");

        auto versions = history.versions(*installed);
        QCOMPARE(versions.size(), 1);
        QCOMPARE(versions[0].version, QString("1.0"));
        QCOMPARE(versions[0].fileName, QString("Foo-1.0.jar"));
        QCOMPARE(versions[0].size, 3);

        {
            ResourceFolderModel model(plugins, nullptr, true, true);
            QCOMPARE(history.restore(versions[0], *installed, &model), QString());
            QTRY_VERIFY(!model.isUpdating());
        }
        // a disabled plugin stays disabled
        QCOMPARE(read(plugins.absoluteFilePath("Foo-1.0.jar.disabled")), QByteArray("one"));
        QVERIFY(!QFileInfo::exists(newPath));
        QCOMPARE(Metadata::get(QDir(plugins.absoluteFilePath(".index")), QString("foo")).version().toString(), QString("v1"));

        // and back to 1.1
        installed = plugin(plugins.absoluteFilePath("Foo-1.0.jar.disabled"), "1.0");
        versions = history.versions(*installed);
        QCOMPARE(versions.size(), 1);
        QCOMPARE(versions[0].version, QString("1.1"));
    }

    void keepsOnlySome()
    {
        QTemporaryDir folder;
        ContentHistory history(FS::PathCombine(folder.path(), "plugin-history"));
        const auto path = FS::PathCombine(folder.path(), "Foo.jar");
        for (int i = 0; i < ContentHistory::maxVersions + 2; i++) {
            write(path, "content " + QByteArray::number(i));
            QCOMPARE(history.keep(*plugin(path, QString::number(i))), QString());
            // the same file isn't kept twice
            QCOMPARE(history.keep(*plugin(path, QString::number(i))), QString());
            QTest::qWait(5);
        }
        write(path, "newest");
        const auto versions = history.versions(*plugin(path, "newest"));
        QCOMPARE(versions.size(), ContentHistory::maxVersions);
        QCOMPARE(versions.first().version, QString::number(ContentHistory::maxVersions + 1));
    }

    void doesNotOverwrite()
    {
        QTemporaryDir folder;
        const QDir plugins(FS::PathCombine(folder.path(), "plugins"));
        QVERIFY(plugins.mkpath("."));
        ContentHistory history(FS::PathCombine(folder.path(), "plugin-history"));
        const auto first = plugins.absoluteFilePath("Foo-1.0.jar");
        write(first, "one");
        QCOMPARE(history.keep(*plugin(first, "1.0")), QString());
        const auto second = plugins.absoluteFilePath("Foo-1.1.jar");
        write(second, "two");
        const auto installed = plugin(second, "1.1");
        const auto versions = history.versions(*installed);
        QCOMPARE(versions.size(), 1);

        // somebody put 1.0 back by hand
        write(first, "mine");
        ResourceFolderModel model(plugins, nullptr, true, true);
        QVERIFY(!history.restore(versions[0], *installed, &model).isEmpty());
        QCOMPARE(read(first), QByteArray("mine"));
        QCOMPARE(read(second), QByteArray("two"));
        QVERIFY(plugins.entryList({ "*.restoring" }).isEmpty());
    }

    void keysAreFolderNames()
    {
        Mod mod(QFileInfo("Foo.jar"));
        ModDetails details;
        details.mod_id = "../../Evil";
        mod.setDetails(details);
        const auto key = ContentHistory::keyOf(mod);
        QVERIFY(!key.contains('/'));
        QVERIFY(!key.startsWith('.'));
        QVERIFY(!key.isEmpty());
    }
};

QTEST_GUILESS_MAIN(ContentHistoryTest)

#include "ContentHistory_test.moc"
