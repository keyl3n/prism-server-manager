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

#include "web/Routes.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QLocale>

#include "FileSystem.h"
#include "GZip.h"
#include "logs/LogParser.h"

namespace Web {

namespace {

constexpr qint64 s_maxFile = 12 * 1024 * 1024;
/// packed files can be much larger inside
constexpr qint64 s_maxText = 64 * 1024 * 1024;
constexpr qsizetype s_maxLines = 20000;

/// The same files that the logs page of the app offers
QFileInfoList logFiles(ServerInstance* server)
{
    QFileInfoList files;
    for (const auto& folder : server->getLogFileSearchPaths()) {
        QStringList filters{ "*.log", "*.log.gz" };
        // the folder of the server has other text files, like the EULA
        if (folder != server->gameRoot()) {
            filters << "*.txt";
        }
        files += QDir(folder).entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Time);
    }
    return files;
}

QString pathOf(const ServerInstance* server, const QFileInfo& file)
{
    return QDir(server->gameRoot()).relativeFilePath(file.absoluteFilePath());
}

/// Paths are looked up in the list, so nothing else can be asked for
std::optional<QFileInfo> findLog(ServerInstance* server, const QString& path)
{
    for (const auto& file : logFiles(server)) {
        if (pathOf(server, file) == path) {
            return file;
        }
    }
    return std::nullopt;
}

/// The text of a log, or what went wrong
QString readLog(const QFileInfo& info, QByteArray& text)
{
    QFile file(info.filePath());
    if (info.size() > s_maxFile) {
        return tr("The file is too big to be shown here.");
    }
    if (!file.open(QFile::ReadOnly)) {
        return tr("The file can't be read: %1").arg(file.errorString());
    }
    if (!info.fileName().endsWith(".gz")) {
        text = file.readAll();
        return {};
    }
    return GZip::readGzFileByBlocks(&file, [&text](const QByteArray& block) {
        text += block;
        return text.size() < s_maxText;
    });
}

}  // namespace

void addLogRoutes(Router& router, Services&)
{
    router.get("/api/servers/:server/logs", [](const CallPtr& call) {
        QJsonArray files;
        for (const auto& file : logFiles(call->server)) {
            files.append(QJsonObject{ { "path", pathOf(call->server, file) },
                                      { "size", static_cast<double>(file.size()) },
                                      { "changed", file.lastModified().toString(Qt::ISODate) } });
        }
        call->ok({ { "files", files } });
    });

    router.get("/api/servers/:server/logs/file", [](const CallPtr& call) {
        const auto file = findLog(call->server, call->parameter("path"));
        if (!file) {
            call->fail(404, tr("The log isn't there any more."));
            return;
        }
        QByteArray text;
        if (const auto problem = readLog(*file, text); !problem.isEmpty()) {
            call->fail(500, problem);
            return;
        }
        auto lines = QString::fromUtf8(text).split('\n');
        if (!lines.isEmpty() && lines.last().isEmpty()) {
            lines.removeLast();
        }
        const auto skipped = qMax(qsizetype(0), lines.size() - s_maxLines);
        auto level = MessageLevel(MessageLevel::Unknown);
        QJsonArray array;
        for (qsizetype i = 0; i < lines.size(); i++) {
            auto line = lines[i];
            if (line.endsWith('\r')) {
                line.chop(1);
            }
            level = LogParser::guessLevel(line, level);
            if (i >= skipped) {
                array.append(lineToJson(level, line, call->hidesSecrets()));
            }
        }
        call->ok({ { "lines", array }, { "skipped", skipped } });
    });

    router.post("/api/servers/:server/logs/delete", [](const CallPtr& call) {
        QStringList failed;
        for (const auto& path : call->body["paths"].toArray()) {
            const auto file = findLog(call->server, path.toString());
            if (file && !FS::trash(file->filePath()) && !QFile::remove(file->filePath())) {
                failed << path.toString();
            }
        }
        if (failed.isEmpty()) {
            call->ok();
        } else {
            call->fail(409, tr("Couldn't delete %1. The running server uses its newest log.").arg(failed.join(", ")));
        }
    });
}

}  // namespace Web
