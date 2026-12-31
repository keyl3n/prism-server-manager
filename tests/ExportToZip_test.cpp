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

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "archive/ArchiveReader.h"
#include "archive/ExportToZipTask.h"

class ExportToZipTest : public QObject {
    Q_OBJECT

    static void write(const QString& path, const QByteArray& data)
    {
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        QCOMPARE(file.write(data), data.size());
    }

   private slots:
    /// Backups are also made while a server runs, which has the files of its world open
    void filesInUse()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("r.0.0.mca");
        const QByteArray data(20000, 'x');
        write(path, data);
        QFile server(path);
        QVERIFY(server.open(QFile::ReadWrite));

        const auto zip = dir.filePath("backup.zip");
        MMCZip::ExportToZipTask task(zip, dir.path(), { QFileInfo(path) });
        QSignalSpy succeeded(&task, &Task::succeeded);
        QSignalSpy finished(&task, &Task::finished);
        task.start();
        QVERIFY(finished.count() > 0 || finished.wait());
        QCOMPARE(succeeded.count(), 1);

        MMCZip::ArchiveReader reader(zip);
        QByteArray content;
        QVERIFY(reader.parse([&content](MMCZip::ArchiveReader::File* file) {
            content = file->readAll();
            return true;
        }));
        QCOMPARE(content, data);
    }

    void failureLeavesNothingBehind()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("there.txt");
        write(path, "text");
        const auto zip = dir.filePath("backup.zip");
        MMCZip::ExportToZipTask task(zip, dir.path(), { QFileInfo(path), QFileInfo(dir.filePath("gone.txt")) });
        QSignalSpy failed(&task, &Task::failed);
        QSignalSpy finished(&task, &Task::finished);
        task.start();
        QVERIFY(finished.count() > 0 || finished.wait());
        QCOMPARE(failed.count(), 1);
        QVERIFY(!QFile::exists(zip));
    }
};

QTEST_GUILESS_MAIN(ExportToZipTest)

#include "ExportToZip_test.moc"
