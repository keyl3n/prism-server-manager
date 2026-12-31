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

#include "Notifier.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

#include "Application.h"
#include "BuildConfig.h"
#include "InstanceList.h"
#include "server/ServerBackups.h"
#include "server/ServerInstance.h"
#include "server/ServerMonitor.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Server {

namespace {

constexpr int maxQueue = 60;
/// Discord allows 5 messages in 2 seconds per webhook
constexpr int messageIntervalMs = 1000;
constexpr int maxEmbeds = 10;
constexpr int maxAttempts = 4;

QNetworkRequest webhookRequest(const QString& webhook)
{
    QUrl url(webhook);
    // answers with an error message instead of nothing if something is wrong
    url.setQuery("wait=true");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(20000);
    return request;
}

QByteArray webhookBody(const QJsonArray& embeds)
{
    return QJsonDocument(QJsonObject{ { "username", BuildConfig.LAUNCHER_DISPLAYNAME },
                                      { "embeds", embeds },
                                      // player names or messages never ping anybody
                                      { "allowed_mentions", QJsonObject{ { "parse", QJsonArray() } } } })
        .toJson(QJsonDocument::Compact);
}

QString errorOf(QNetworkReply* reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 404 || status == 401) {
        return Notifier::tr("Discord doesn't know this webhook. It may have been deleted.");
    }
    const auto message = QJsonDocument::fromJson(reply->readAll()).object().value("message").toString();
    if (!message.isEmpty()) {
        return message;
    }
    if (status >= 300) {
        return Notifier::tr("Discord answered with error %1.").arg(status);
    }
    // the error string of Qt contains the URL, which is a secret
    return Notifier::tr("Discord couldn't be reached.");
}

}  // namespace

const QList<Notifier::EventInfo>& Notifier::events()
{
    static const QList<EventInfo> s_events = {
        { Event::Crashed, "crashed", tr("A server crashed or couldn't start"), true, 0xda4453 },
        { Event::GaveUp, "gaveup", tr("A server crashes over and over and isn't restarted anymore"), true, 0xda4453 },
        { Event::BackupFailed, "backupfailed", tr("A backup failed"), true, 0xda4453 },
        { Event::LowTps, "lowtps", tr("A server can't keep up (low TPS)"), false, 0xf67400 },
        { Event::UpdatesFound, "updates", tr("There are newer versions of plugins or mods"), false, 0x3daee9 },
        { Event::Started, "started", tr("A server finished starting"), false, 0x27ae60 },
        { Event::Stopped, "stopped", tr("A server stopped"), false, 0x7f8c8d },
        { Event::PlayerJoined, "joined", tr("A player joined"), false, 0x27ae60 },
        { Event::PlayerLeft, "left", tr("A player left"), false, 0x7f8c8d },
    };
    return s_events;
}

const Notifier::EventInfo& Notifier::info(Event event)
{
    const auto& all = events();
    return *std::find_if(all.begin(), all.end(), [event](const auto& info) { return info.event == event; });
}

void Notifier::registerSettings(SettingsObject* settings)
{
    QSet<QString> byDefault;
    for (const auto& event : events()) {
        if (event.byDefault) {
            byDefault.insert(event.id);
        }
    }
    settings->registerSetting("NotifyDesktop", toSetting(byDefault));
    settings->registerSetting("NotifyDiscord", toSetting(byDefault));
    settings->registerSetting("DiscordWebhook", "");
    settings->registerSetting("NotifyTpsBelow", 15);
}

QSet<QString> Notifier::eventIds(const QString& setting)
{
    const auto list = setting.split(',', Qt::SkipEmptyParts);
    return { list.begin(), list.end() };
}

QString Notifier::toSetting(const QSet<QString>& ids)
{
    // in the order of the list, so the setting doesn't change without a reason
    QStringList list;
    for (const auto& event : events()) {
        if (ids.contains(event.id)) {
            list.append(event.id);
        }
    }
    // an empty value would be taken for a missing one
    return list.isEmpty() ? QStringLiteral(",") : list.join(',');
}

bool Notifier::isWebhookUrl(const QString& url)
{
    static const QRegularExpression s_webhook(R"(^https://(?:(?:canary|ptb)\.)?discord(?:app)?\.com/api/(?:v\d+/)?webhooks/\d+/[\w\-]+/?$)");
    return s_webhook.match(url.trimmed()).hasMatch();
}

QString Notifier::escapeMarkdown(const QString& text)
{
    static const QRegularExpression s_special(R"(([\\*_~`|>#\[\]()<@:\-]))");
    auto escaped = text;
    return escaped.replace(s_special, "\\\\1");
}

Notifier::Notifier(SettingsObject* settings, InstanceList* instances, QObject* parent)
    : QObject(parent), m_settings(settings), m_instances(instances)
{
    m_queueTimer.setSingleShot(true);
    connect(&m_queueTimer, &QTimer::timeout, this, &Notifier::sendNext);

    connect(m_instances, &InstanceList::rowsInserted, this, &Notifier::watchAll);
    connect(m_instances, &InstanceList::modelReset, this, &Notifier::watchAll);
    connect(m_instances, &InstanceList::instancesChanged, this, &Notifier::watchAll);
    connect(m_settings, &SettingsObject::SettingChanged, this, [this](const Setting& setting, const QVariant&) {
        if (setting.id().startsWith("Notify") || setting.id() == "DiscordWebhook") {
            for (const auto& id : m_watched.keys()) {
                updateTpsWatch(id);
            }
        }
    });
    watchAll();
}

void Notifier::watchAll()
{
    for (int i = 0; i < m_instances->count(); i++) {
        auto* instance = m_instances->at(i);
        if (auto& watched = m_watched[instance->id()]; watched.instance != instance) {
            watched = Watched();
            watched.instance = instance;
            watch(instance);
        }
    }
}

void Notifier::watch(ServerInstance* instance)
{
    const auto id = instance->id();
    connect(instance, &ServerInstance::crashed, this, [this, instance] {
        const auto* crash = instance->lastCrash();
        const auto title = crash->duringStart ? tr("%1 couldn't start").arg(instance->name()) : tr("%1 crashed").arg(instance->name());
        QStringList text{ crash->reason };
        for (const auto& finding : crash->findings) {
            if (finding.certain) {
                text = QStringList{ finding.title, finding.explanation, finding.advice };
                break;
            }
        }
        text.removeAll(QString());
        notify(instance, Event::Crashed, title, text.join('\n'));
    });
    connect(instance, &ServerInstance::autoRestartGaveUp, this, [this, instance] {
        notify(instance, Event::GaveUp, tr("%1 stays down").arg(instance->name()),
               tr("The server crashed too often in a short time, so it isn't restarted automatically anymore."));
    });
    connect(instance->backups(), &ServerBackups::finished, this, [this, instance](bool success, const QString& message) {
        if (!success) {
            notify(instance, Event::BackupFailed, tr("Backup of %1 failed").arg(instance->name()), message);
        }
    });
    connect(instance, &ServerInstance::serverStateChanged, this, [this, instance, id](ServerInstance::ServerState state) {
        auto& watched = m_watched[id];
        watched.slowSamples = 0;
        if (state == ServerInstance::ServerState::Running) {
            watched.runningSince = QDateTime::currentDateTime();
            const auto seconds = instance->startedAt().secsTo(QDateTime::currentDateTime());
            notify(instance, Event::Started, tr("%1 is running").arg(instance->name()), tr("It started within %n second(s).", "", static_cast<int>(seconds)));
        } else if (state == ServerInstance::ServerState::Stopped) {
            // whether it crashed is only known a moment later
            QMetaObject::invokeMethod(
                instance,
                [this, instance] {
                    if (!instance->lastCrash()) {
                        notify(instance, Event::Stopped, tr("%1 stopped").arg(instance->name()), {});
                    }
                },
                Qt::QueuedConnection);
        }
    });
    connect(instance, &ServerInstance::playerJoined, this, [this, instance](const QString& player) {
        notify(instance, Event::PlayerJoined, tr("%1 joined %2").arg(player, instance->name()),
               tr("%n player(s) online", "", static_cast<int>(instance->onlinePlayers().size())));
    });
    connect(instance, &ServerInstance::playerLeft, this, [this, instance](const QString& player) {
        notify(instance, Event::PlayerLeft, tr("%1 left %2").arg(player, instance->name()),
               tr("%n player(s) online", "", static_cast<int>(instance->onlinePlayers().size())));
    });
    connect(instance->monitor(), &ServerMonitor::tpsChanged, this, [this, id] { tpsChanged(id); });
    connect(instance->settings(), &SettingsObject::SettingChanged, this, [this, id](const Setting& setting, const QVariant&) {
        if (setting.id().contains("Notif") || setting.id() == "DiscordWebhook") {
            updateTpsWatch(id);
        }
    });
    connect(instance, &QObject::destroyed, this, [this, id] {
        // a new instance with the same id may have taken the place already
        if (m_watched.value(id).instance.isNull()) {
            m_watched.remove(id);
        }
    });
    updateTpsWatch(id);
}

bool Notifier::wants(ServerInstance* instance, Event event, const char* setting) const
{
    return eventIds(instance->settings()->get(setting).toString()).contains(info(event).id);
}

void Notifier::updateTpsWatch(const QString& id)
{
    auto& watched = m_watched[id];
    if (!watched.instance) {
        return;
    }
    const bool wanted = wants(watched.instance, Event::LowTps, "NotifyDesktop") ||
                        (wants(watched.instance, Event::LowTps, "NotifyDiscord") &&
                         isWebhookUrl(watched.instance->settings()->get("DiscordWebhook").toString()));
    if (wanted != watched.watchesTps) {
        watched.watchesTps = wanted;
        watched.instance->monitor()->watchTps(wanted);
    }
}

void Notifier::tpsChanged(const QString& id)
{
    auto& watched = m_watched[id];
    auto* instance = watched.instance.data();
    if (!instance || !watched.watchesTps || !instance->monitor()->hasTps()) {
        return;
    }
    const auto& history = instance->monitor()->tpsHistory();
    if (history.isEmpty() || history.last().time == watched.lastTpsSample) {
        return;  // the same sample again
    }
    watched.lastTpsSample = history.last().time;
    const auto now = QDateTime::currentDateTime();
    constexpr int warmUpSeconds = 120;  // servers are always slow right after starting
    if (!watched.runningSince.isValid() || watched.runningSince.secsTo(now) < warmUpSeconds) {
        return;
    }
    const auto tps = history.last().value;
    const auto limit = instance->settings()->get("NotifyTpsBelow").toDouble();
    watched.slowSamples = tps < limit ? watched.slowSamples + 1 : 0;
    constexpr int samples = 3;  // a minute
    constexpr int pauseSeconds = 15 * 60;
    if (watched.slowSamples < samples || (watched.lastTpsNotice.isValid() && watched.lastTpsNotice.secsTo(now) < pauseSeconds)) {
        return;
    }
    watched.lastTpsNotice = now;
    notify(instance, Event::LowTps, tr("%1 is lagging").arg(instance->name()),
           tr("The server runs at %1 instead of %2 ticks per second, with %n player(s) online.", "", static_cast<int>(instance->onlinePlayers().size()))
               .arg(QLocale().toString(tps, 'f', 1), QLocale().toString(instance->monitor()->targetTps(), 'f', 0)));
}

void Notifier::updatesFound(ServerInstance* instance)
{
    const auto& updates = instance->contentUpdates();
    if (updates.isEmpty()) {
        return;
    }
    QStringList lines;
    for (const auto& update : updates) {
        lines << QString("%1: %2 → %3").arg(update.name, update.oldVersion, update.newVersion);
    }
    constexpr int maxLines = 8;
    if (lines.size() > maxLines) {
        const auto more = lines.size() - maxLines + 1;
        lines = lines.mid(0, maxLines - 1);
        lines << tr("and %n more", "", static_cast<int>(more));
    }
    const int count = static_cast<int>(updates.size());
    notify(instance, Event::UpdatesFound,
           instance->typeInfo().content == Content::Plugins ? tr("%n plugin update(s) for %1", "", count).arg(instance->name())
                                                            : tr("%n mod update(s) for %1", "", count).arg(instance->name()),
           lines.join('\n'));
}

void Notifier::notify(ServerInstance* instance, Event event, const QString& title, const QString& text)
{
    const auto& eventInfo = info(event);
    if (wants(instance, event, "NotifyDesktop")) {
        const bool problem = event == Event::Crashed || event == Event::GaveUp || event == Event::BackupFailed || event == Event::LowTps;
        emit desktopNotification(title, text, instance->id(), problem);
    }
    const auto webhook = instance->settings()->get("DiscordWebhook").toString().trimmed();
    if (!isWebhookUrl(webhook) || !wants(instance, event, "NotifyDiscord")) {
        return;
    }
    QJsonObject embed{ { "title", escapeMarkdown(title).left(250) },
                       { "color", eventInfo.color },
                       { "timestamp", QDateTime::currentDateTimeUtc().toString(Qt::ISODate) } };
    if (!text.isEmpty()) {
        embed["description"] = escapeMarkdown(text).left(2000);
    }
    m_queue.append({ webhook, embed });
    while (m_queue.size() > maxQueue) {
        m_queue.removeFirst();
    }
    if (!m_sending && !m_queueTimer.isActive()) {
        // events that belong together arrive in one message
        m_queueTimer.start(500);
    }
}

void Notifier::sendNext()
{
    if (m_sending || m_queue.isEmpty()) {
        return;
    }
    const auto webhook = m_queue.first().webhook;
    QList<Message> batch;
    QJsonArray embeds;
    for (qsizetype i = 0; i < m_queue.size() && batch.size() < maxEmbeds;) {
        if (m_queue[i].webhook == webhook) {
            batch.append(m_queue.takeAt(i));
            embeds.append(batch.last().embed);
        } else {
            i++;
        }
    }
    m_sending = true;
    auto* reply = APPLICATION->network()->post(webhookRequest(webhook), webhookBody(embeds));
    connect(reply, &QNetworkReply::finished, this, [this, reply, batch] {
        reply->deleteLater();
        m_sending = false;
        int wait = messageIntervalMs;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool tryAgain = status == 429 || status >= 500 || status == 0;
        if (reply->error() != QNetworkReply::NoError) {
            qWarning() << "Discord didn't take a notification, status" << status;
        }
        if (reply->error() != QNetworkReply::NoError && tryAgain && batch.first().attempts + 1 < maxAttempts) {
            auto again = batch;
            for (auto& message : again) {
                message.attempts++;
            }
            m_queue = again + m_queue;
            const auto retryAfter = reply->rawHeader("Retry-After").toDouble();
            wait = status == 429 ? qBound(1000, static_cast<int>(retryAfter * 1000) + 250, 5 * 60 * 1000) : 15000 * again.first().attempts;
        }
        if (!m_queue.isEmpty()) {
            m_queueTimer.start(wait);
        }
    });
}

void Notifier::sendTest(const QString& webhook, QObject* context, std::function<void(QString)> callback)
{
    if (!isWebhookUrl(webhook)) {
        callback(tr("This isn't the address of a Discord webhook. It starts with https://discord.com/api/webhooks/."));
        return;
    }
    QJsonObject embed{ { "title", tr("Notifications work") },
                       { "description", tr("%1 will report here what happens on your servers.").arg(BuildConfig.LAUNCHER_DISPLAYNAME) },
                       { "color", 0x27ae60 } };
    auto* reply = APPLICATION->network()->post(webhookRequest(webhook.trimmed()), webhookBody({ embed }));
    connect(reply, &QNetworkReply::finished, context, [reply, callback] {
        callback(reply->error() == QNetworkReply::NoError ? QString() : errorOf(reply));
    });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

}  // namespace Server
