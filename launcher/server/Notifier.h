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

#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <functional>

class InstanceList;
class ServerInstance;
class SettingsObject;

namespace Server {

/**
 * Tells the user what happens on the servers: on the desktop, and in a Discord channel through a webhook.
 *
 * Which events are reported where is a global setting that servers can override.
 */
class Notifier : public QObject {
    Q_OBJECT
   public:
    enum class Event {
        Crashed,
        GaveUp,        //!< crashed too often to be restarted automatically
        BackupFailed,
        LowTps,
        UpdatesFound,
        Started,
        Stopped,
        PlayerJoined,
        PlayerLeft,
    };
    struct EventInfo {
        Event event;
        QString id;
        QString label;
        bool byDefault;
        int color;  //!< of the message on Discord
    };
    static const QList<EventInfo>& events();
    static const EventInfo& info(Event event);

    static void registerSettings(SettingsObject* settings);

    /// Settings hold the ids of the events, separated by commas
    static QSet<QString> eventIds(const QString& setting);
    static QString toSetting(const QSet<QString>& ids);

    /// Only the webhooks of Discord are accepted, so a mistyped address doesn't send messages to somebody else
    static bool isWebhookUrl(const QString& url);
    /// Shows the text as it is, whatever formatting characters names or messages contain
    static QString escapeMarkdown(const QString& text);

    explicit Notifier(SettingsObject* settings, InstanceList* instances, QObject* parent = nullptr);

    /// Sends a message to try out a webhook. The callback gets an error, or an empty string if it arrived.
    void sendTest(const QString& webhook, QObject* context, std::function<void(QString)> callback);

   public slots:
    void updatesFound(ServerInstance* instance);

   signals:
    /// something to show on this computer; the instance may be empty
    void desktopNotification(const QString& title, const QString& text, const QString& instanceId, bool problem);

   private:
    struct Watched {
        QPointer<ServerInstance> instance;
        bool watchesTps = false;
        int slowSamples = 0;
        QDateTime lastTpsSample;
        QDateTime lastTpsNotice;
        QDateTime runningSince;
    };
    struct Message {
        QString webhook;
        QJsonObject embed;
        int attempts = 0;
    };

    void watchAll();
    void watch(ServerInstance* instance);
    void updateTpsWatch(const QString& id);
    void tpsChanged(const QString& id);
    bool wants(ServerInstance* instance, Event event, const char* setting) const;
    void notify(ServerInstance* instance, Event event, const QString& title, const QString& text);
    void sendNext();

    SettingsObject* m_settings;
    InstanceList* m_instances;
    QHash<QString, Watched> m_watched;
    QList<Message> m_queue;
    QTimer m_queueTimer;
    bool m_sending = false;
};

}  // namespace Server
