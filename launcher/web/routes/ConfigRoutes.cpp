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

#include <QJsonArray>

#include "server/ConfigFiles.h"
#include "server/ServerProperties.h"
#include "web/Mask.h"

namespace Web {

namespace {

using Server::ConfigFiles;

ConfigFiles filesOf(const ServerInstance* server)
{
    Server::ServerProperties properties;
    properties.load(server->serverPropertiesPath());
    return ConfigFiles(server->gameRoot(), properties.value("level-name", "world"));
}

QString kindId(ConfigFiles::Kind kind)
{
    switch (kind) {
        case ConfigFiles::Kind::Yaml:
            return "yaml";
        case ConfigFiles::Kind::Json:
            return "json";
        case ConfigFiles::Kind::Text:
            break;
    }
    return "text";
}

/// Whether the file can name a program that the server runs. Only admins may change that part of it.
bool namesProgram(const QString& path)
{
    return path.compare("spigot.yml", Qt::CaseInsensitive) == 0;
}

/// "settings" of spigot.yml holds the program for restarts
bool touchesProgram(const Server::YamlChange& change)
{
    return !change.path.isEmpty() && change.path.first() == "settings" && (change.path.size() == 1 || change.path[1] == "restart-script");
}

int statusOf(ConfigFiles::Problem problem)
{
    switch (problem) {
        case ConfigFiles::Problem::NotFound:
            return 404;
        case ConfigFiles::Problem::NotAllowed:
            return 403;
        case ConfigFiles::Problem::Changed:
            return 409;
        case ConfigFiles::Problem::TooLarge:
            return 413;
        default:
            return 500;
    }
}

}  // namespace

void addConfigRoutes(Router& router, Services&)
{
    router.get("/api/servers/:server/configs", [](const CallPtr& call) {
        QJsonArray files;
        for (const auto& file : filesOf(call->server).list()) {
            files.append(QJsonObject{ { "path", file.path },
                                      { "kind", kindId(file.kind) },
                                      { "size", file.size },
                                      { "changed", file.changed.toString(Qt::ISODate) } });
        }
        call->ok({ { "files", files } });
    });

    router.get("/api/servers/:server/configs/file", [](const CallPtr& call) {
        const auto path = call->parameter("path");
        ConfigFiles::Problem problem{};
        const auto content = filesOf(call->server).read(path, &problem);
        if (!content) {
            call->fail(statusOf(problem), ConfigFiles::describe(problem, path));
            return;
        }
        const auto kind = ConfigFiles::kindOf(path);
        // files like "token.txt" are nothing but a secret
        const auto text = call->hidesSecrets() && Mask::isSecretName(path.section('/', -1)) ? Mask::hidden() : call->shownText(content->text);
        QJsonObject answer{ { "path", path },
                            { "kind", kindId(kind) },
                            { "text", text },
                            { "revision", content->revision },
                            { "mistake", ConfigFiles::findMistake(kind, content->text) },
                            { "treeOnly", namesProgram(path) && !call->isAdmin() } };
        if (kind == ConfigFiles::Kind::Yaml) {
            // made from what the login may see
            if (const auto document = Server::Yaml::Document::parse(text)) {
                answer["tree"] = Server::yamlToJson(document->root());
            }
        }
        call->ok(answer);
    });

    router.post("/api/servers/:server/configs/file", [](const CallPtr& call) {
        const auto path = call->body["path"].toString();
        const auto revision = call->body["revision"].toString();
        const auto files = filesOf(call->server);
        const auto kind = ConfigFiles::kindOf(path);
        ConfigFiles::Problem problem{};
        QString text;
        if (call->body.contains("changes")) {
            const auto content = files.read(path, &problem);
            if (!content) {
                call->fail(statusOf(problem), ConfigFiles::describe(problem, path));
                return;
            }
            QString error;
            auto document = kind == ConfigFiles::Kind::Yaml ? Server::Yaml::Document::parse(content->text, &error) : std::nullopt;
            if (!document) {
                call->fail(409, tr("The file can't be shown as a tree: %1").arg(error));
                return;
            }
            // changes from the tree fit, even if something else in the file was changed
            for (const auto& value : call->body["changes"].toArray()) {
                const auto change = Server::YamlChange::fromJson(value.toObject());
                if (!change) {
                    call->fail(400, tr("The request is broken."));
                    return;
                }
                if (namesProgram(path) && !call->isAdmin() && touchesProgram(*change)) {
                    call->fail(403, tr("Only admins can change the program that restarts the server."));
                    return;
                }
                if (!change->apply(*document)) {
                    call->fail(409, ConfigFiles::describe(ConfigFiles::Problem::Changed, path));
                    return;
                }
            }
            text = document->serialize();
            const auto written = files.write(path, text, content->revision, &problem);
            if (!written) {
                call->fail(statusOf(problem), ConfigFiles::describe(problem, path));
                return;
            }
            call->ok({ { "revision", *written } });
            return;
        }
        // there are too many ways to write the same YAML to be sure what somebody changed in the text
        if (namesProgram(path) && !call->isAdmin()) {
            call->fail(403, tr("Only admins can edit the text of this file, because it names a program that the server runs. Use the tree."));
            return;
        }
        text = call->body["text"].toString();
        if (files.resolve(path) == QFileInfo(call->server->serverPropertiesPath()).canonicalFilePath() && !mayChangeWorld(*call, text.toUtf8())) {
            call->fail(403, tr("Only admins can use a world outside of the server's folder."));
            return;
        }
        if (const auto mistake = ConfigFiles::findMistake(kind, text); !mistake.isEmpty() && !call->body["force"].toBool()) {
            auto response = Response::error(422, tr("There is a mistake in the file, so the plugin may not be able to read it: %1").arg(mistake));
            call->send(response);
            return;
        }
        const auto written = files.write(path, text, call->body["force"].toBool() && revision.isEmpty() ? QString() : revision, &problem);
        if (!written) {
            call->fail(statusOf(problem), ConfigFiles::describe(problem, path));
            return;
        }
        call->ok({ { "revision", *written } });
    });
}

}  // namespace Web
