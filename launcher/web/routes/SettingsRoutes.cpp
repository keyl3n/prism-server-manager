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

#include "Application.h"
#include "HardwareInfo.h"
#include "Json.h"
#include "server/Notifier.h"
#include "settings/SettingsObject.h"
#include "web/Mask.h"

namespace Web {

namespace {

enum class Kind { Bool, Number, Line, Text, Variables };

/// A setting of a server. The ones with an override follow the settings of the manager as long as that is off.
struct Field {
    const char* id;
    const char* override;
    Kind kind;
    /// who may change it. The ones for admins can run programs, and nobody else gets to see them.
    Role role = Role::Write;
    int min = 0;
    int max = 0;
    bool secret = false;
    bool java = false;
};

constexpr int s_maxMemory = 1024 * 1024;

const QList<Field>& fields()
{
    static const QList<Field> s_fields = {
        { .id = "ServerArgs", .override = "", .kind = Kind::Line, .role = Role::Admin },
        { .id = "StopCommand", .override = "", .kind = Kind::Line },
        { .id = "StartWithManager", .override = "", .kind = Kind::Bool },

        { .id = "AutoRestart", .override = "OverrideServerBehaviour", .kind = Kind::Bool },
        { .id = "AutoRestartDelay", .override = "OverrideServerBehaviour", .kind = Kind::Number, .max = 3600 },
        { .id = "StopTimeout", .override = "OverrideServerBehaviour", .kind = Kind::Number, .max = 3600 },

        { .id = "ShowConsole", .override = "OverrideConsole", .kind = Kind::Bool },
        { .id = "AutoCloseConsole", .override = "OverrideConsole", .kind = Kind::Bool },
        { .id = "ShowConsoleOnError", .override = "OverrideConsole", .kind = Kind::Bool },

        { .id = "JavaPath", .override = "OverrideJavaLocation", .kind = Kind::Line, .role = Role::Admin, .java = true },
        { .id = "IgnoreJavaCompatibility", .override = "OverrideJavaLocation", .kind = Kind::Bool, .role = Role::Admin, .java = true },
        { .id = "MinMemAlloc", .override = "OverrideMemory", .kind = Kind::Number, .min = 8, .max = s_maxMemory, .java = true },
        { .id = "MaxMemAlloc", .override = "OverrideMemory", .kind = Kind::Number, .min = 8, .max = s_maxMemory, .java = true },
        { .id = "PermGen", .override = "OverrideMemory", .kind = Kind::Number, .min = 4, .max = 4096, .java = true },
        { .id = "LowMemWarning", .override = "OverrideMemory", .kind = Kind::Bool, .java = true },
        { .id = "JvmArgs", .override = "OverrideJavaArgs", .kind = Kind::Text, .role = Role::Admin, .java = true },

        { .id = "PreLaunchCommand", .override = "OverrideCommands", .kind = Kind::Line, .role = Role::Admin },
        { .id = "WrapperCommand", .override = "OverrideCommands", .kind = Kind::Line, .role = Role::Admin },
        { .id = "PostExitCommand", .override = "OverrideCommands", .kind = Kind::Line, .role = Role::Admin },
        { .id = "Env", .override = "OverrideEnv", .kind = Kind::Variables, .role = Role::Admin },

        { .id = "NotifyDesktop", .override = "OverrideNotifications", .kind = Kind::Line },
        { .id = "NotifyDiscord", .override = "OverrideNotifications", .kind = Kind::Line },
        { .id = "NotifyTpsBelow", .override = "OverrideNotifications", .kind = Kind::Number, .min = 1, .max = 19 },
        { .id = "DiscordWebhook", .override = "OverrideNotifications", .kind = Kind::Line, .secret = true },
    };
    return s_fields;
}

bool applies(const Field& field, const ServerInstance* server)
{
    return !field.java || Server::isJava(server->serverType());
}

QJsonValue read(const Field& field, SettingsObject* settings, const Call& call)
{
    const auto value = settings->get(field.id);
    switch (field.kind) {
        case Kind::Bool:
            return value.toBool();
        case Kind::Number:
            return value.toInt();
        case Kind::Variables:
            return QJsonObject::fromVariantMap(Json::toMap(value.toString()));
        case Kind::Line:
        case Kind::Text:
            break;
    }
    const auto text = value.toString();
    return field.secret && call.hidesSecrets() && !text.isEmpty() ? Mask::hidden() : text;
}

/// The value for the setting, or nothing if it can't be one
std::optional<QVariant> convert(const Field& field, const QJsonValue& value)
{
    switch (field.kind) {
        case Kind::Bool:
            return value.isBool() ? std::optional<QVariant>(value.toBool()) : std::nullopt;
        case Kind::Number:
            return value.isDouble() ? std::optional<QVariant>(qBound(field.min, value.toInt(), field.max)) : std::nullopt;
        case Kind::Variables:
            return value.isObject() ? std::optional<QVariant>(Json::fromMap(value.toObject().toVariantMap())) : std::nullopt;
        case Kind::Line:
        case Kind::Text:
            break;
    }
    if (!value.isString()) {
        return std::nullopt;
    }
    return value.toString().replace('\r', "").replace('\n', ' ').trimmed();
}

}  // namespace

void addSettingsRoutes(Router& router, Services&)
{
    router.get("/api/servers/:server/settings", [](const CallPtr& call) {
        auto* settings = call->server->settings();
        QJsonObject values;
        QJsonObject overrides;
        for (const auto& field : fields()) {
            if (!applies(field, call->server) || (field.role == Role::Admin && !call->isAdmin())) {
                continue;
            }
            values[field.id] = read(field, settings, *call);
            if (*field.override != '\0') {
                overrides[field.override] = settings->get(field.override).toBool();
            }
        }
        QJsonArray events;
        for (const auto& event : Server::Notifier::events()) {
            events.append(QJsonObject{ { "id", event.id }, { "label", event.label } });
        }
        call->ok({ { "values", values },
                   { "overrides", overrides },
                   { "events", events },
                   { "java", Server::isJava(call->server->serverType()) },
                   { "defaultStop", call->server->serverType() == Server::Type::Velocity ? "end" : "stop" },
                   { "memory", static_cast<double>(HardwareInfo::totalRamMiB()) } });
    });

    router.post("/api/servers/:server/settings", [](const CallPtr& call) {
        const auto values = call->body["values"].toObject();
        const auto overrides = call->body["overrides"].toObject();
        QHash<QString, QVariant> changes;
        for (const auto& id : values.keys()) {
            const auto field = std::ranges::find_if(fields(), [&](const Field& known) { return id == known.id; });
            if (field == fields().end() || !applies(*field, call->server)) {
                call->fail(400, tr("There is no setting \"%1\".").arg(id));
                return;
            }
            if (call->role < field->role) {
                call->fail(403, tr("Only admins can change \"%1\", because it can run programs on the computer.").arg(id));
                return;
            }
            const auto value = convert(*field, values[id]);
            if (!value) {
                call->fail(400, tr("That's not a value for \"%1\".").arg(id));
                return;
            }
            changes[id] = *value;
        }
        if (const auto webhook = changes.value("DiscordWebhook").toString(); !webhook.isEmpty() && !Server::Notifier::isWebhookUrl(webhook)) {
            call->fail(400, tr("This isn't the address of a Discord webhook. It starts with https://discord.com/api/webhooks/."));
            return;
        }
        for (const auto& id : overrides.keys()) {
            const auto field = std::ranges::find_if(fields(), [&](const Field& known) { return id == known.override; });
            if (field == fields().end() || id.isEmpty()) {
                call->fail(400, tr("There is no setting \"%1\".").arg(id));
                return;
            }
            // turning it off changes the settings behind it, too
            if (call->role < field->role) {
                call->fail(403, tr("Only admins can change \"%1\", because it can run programs on the computer.").arg(id));
                return;
            }
        }
        if (changes.contains("MinMemAlloc") && changes.contains("MaxMemAlloc") && changes["MinMemAlloc"].toInt() > changes["MaxMemAlloc"].toInt()) {
            std::swap(changes["MinMemAlloc"], changes["MaxMemAlloc"]);
        }

        auto* settings = call->server->settings();
        {
            const SettingsObject::Lock lock(settings);
            for (const auto& field : fields()) {
                const QString override = field.override;
                const bool wanted = override.isEmpty() || overrides[override].toBool(settings->get(override).toBool());
                if (!override.isEmpty() && overrides.contains(override)) {
                    settings->set(override, wanted);
                }
                if (!wanted && overrides.contains(override)) {
                    settings->reset(field.id);
                } else if (wanted && changes.contains(field.id)) {
                    if (QString(field.id) == "JavaPath" && settings->get("JavaPath") != changes["JavaPath"]) {
                        settings->set("AutomaticJava", false);
                    }
                    settings->set(field.id, changes[field.id]);
                }
            }
        }
        emit call->server->settingsReplaced();
        call->ok();
    });

    router.post("/api/servers/:server/settings/test-webhook", [](const CallPtr& call) {
        APPLICATION->notifier()->sendTest(call->body["webhook"].toString().trimmed(), APPLICATION, [call](const QString& error) {
            if (error.isEmpty()) {
                call->ok();
            } else {
                call->fail(502, error);
            }
        });
    });

    router.get("/api/servers/:server/notes",
               [](const CallPtr& call) { call->ok({ { "notes", call->shownText(call->server->notes()) } }); });
    router.post("/api/servers/:server/notes", [](const CallPtr& call) {
        call->server->setNotes(call->body["notes"].toString());
        emit call->server->settingsReplaced();
        call->ok();
    });
}

}  // namespace Web
