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

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>

#include "FileSystem.h"
#include "server/ServerProperties.h"
#include "server/launch/CheckServerPorts.h"
#include "web/Mask.h"

namespace Web {

namespace {

QString pathOf(const ServerInstance* server)
{
    return server->serverType() == Server::Type::Velocity ? FS::PathCombine(server->gameRoot(), "velocity.toml") : server->serverPropertiesPath();
}

QByteArray contentOf(const ServerInstance* server)
{
    QFile file(pathOf(server));
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

QString revisionOf(const QByteArray& content)
{
    return QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha1).toHex());
}

QString kindId(Server::PropertySpec::Kind kind)
{
    switch (kind) {
        case Server::PropertySpec::Kind::Bool:
            return "bool";
        case Server::PropertySpec::Kind::Int:
            return "int";
        case Server::PropertySpec::Kind::Enum:
            return "enum";
        case Server::PropertySpec::Kind::Password:
            return "password";
        case Server::PropertySpec::Kind::String:
            break;
    }
    return "text";
}

QString worldName(const QByteArray& properties)
{
    return Server::ServerProperties::parse(properties).value("level-name").trimmed();
}

}  // namespace

bool mayChangeWorld(const Call& call, const QByteArray& properties)
{
    const auto world = worldName(properties);
    if (call.isAdmin() || world == worldName(contentOf(call.server))) {
        return true;
    }
    const auto path = QDir::cleanPath(QDir::fromNativeSeparators(world));
    return !QDir::isAbsolutePath(path) && path != ".." && !path.startsWith("../");
}

void addPropertiesRoutes(Router& router, Services&)
{
    router.get("/api/servers/:server/properties", [](const CallPtr& call) {
        auto* server = call->server.data();
        const auto content = contentOf(server);
        const auto properties = Server::ServerProperties::parse(content);
        const auto shown = [&call](const QString& key, const QString& value) {
            const bool secret = call->hidesSecrets() && !value.isEmpty() && Mask::isSecretName(key);
            return secret ? Mask::hidden() : call->shown(value);
        };
        QJsonObject answer{ { "file", QFileInfo(pathOf(server)).fileName() },
                            { "revision", revisionOf(content) },
                            { "text", call->shownText(QString::fromUtf8(content)) } };
        // Velocity has a TOML file, for which there is only the text
        if (server->serverType() != Server::Type::Velocity) {
            QStringList known;
            QJsonArray form;
            for (const auto& spec : server->serverType() == Server::Type::Bedrock ? Server::bedrockPropertySpecs() : Server::javaPropertySpecs()) {
                known << spec.key;
                form.append(QJsonObject{ { "key", spec.key },
                                         { "name", Server::propertyName(spec.key) },
                                         { "kind", kindId(spec.kind) },
                                         { "category", spec.category },
                                         { "description", spec.description },
                                         { "options", QJsonArray::fromStringList(spec.options) },
                                         { "min", spec.min },
                                         { "max", spec.max },
                                         { "editable", spec.editableEnum },
                                         { "value", shown(spec.key, properties.value(spec.key, spec.defaultValue)) } });
            }
            QJsonArray others;
            for (const auto& key : properties.keys()) {
                if (!known.contains(key)) {
                    others.append(QJsonObject{ { "key", key }, { "value", shown(key, properties.value(key)) } });
                }
            }
            answer["form"] = form;
            answer["others"] = others;
        }
        call->ok(answer);
    });

    // either the whole text, or the values that changed (null removes one)
    router.post("/api/servers/:server/properties", [](const CallPtr& call) {
        auto* server = call->server.data();
        auto content = contentOf(server);
        if (call->body["revision"].toString() != revisionOf(content)) {
            call->fail(409, tr("The file was changed by somebody else in the meantime. Reload it and make your changes again."));
            return;
        }
        if (call->body.contains("text")) {
            content = call->body["text"].toString().toUtf8();
        } else {
            auto properties = Server::ServerProperties::parse(content);
            const auto changes = call->body["changes"].toObject();
            for (auto it = changes.begin(); it != changes.end(); ++it) {
                if (it.key().trimmed().isEmpty()) {
                    continue;
                }
                if (it->isNull()) {
                    properties.remove(it.key());
                } else {
                    properties.setValue(it.key().trimmed(), it->toString());
                }
            }
            content = properties.serialize();
        }
        if (!mayChangeWorld(*call, content)) {
            call->fail(403, tr("Only admins can use a world outside of the server's folder."));
            return;
        }
        FS::ensureFolderPathExists(server->gameRoot());
        QSaveFile file(pathOf(server));
        if (!file.open(QFile::WriteOnly) || file.write(content) != content.size() || !file.commit()) {
            call->fail(500, tr("Could not save %1.").arg(QFileInfo(pathOf(server)).fileName()));
            return;
        }
        emit server->settingsReplaced();
        QJsonObject answer;
        const auto known = [&call](const ServerInstance& other) { return call->maySee(other.id()); };
        if (const auto* other = CheckServerPorts::findConflictingInstance(server, server->boundPorts(), false, known)) {
            answer["warning"] =
                tr("The server \"%1\" is configured to use the same port. Only one of them can run at a time.").arg(other->name());
        }
        call->ok(answer);
    });
}

}  // namespace Web
