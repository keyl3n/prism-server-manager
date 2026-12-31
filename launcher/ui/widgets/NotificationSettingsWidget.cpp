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

#include "NotificationSettingsWidget.h"

#include <QAction>
#include <QCheckBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "Application.h"
#include "server/Notifier.h"
#include "server/ServerInstance.h"
#include "settings/SettingsObject.h"

using Server::Notifier;

NotificationSettingsWidget::NotificationSettingsWidget(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* outer = new QVBoxLayout(this);
    m_group = new QGroupBox(m_instance ? tr("Override &notifications") : tr("Notifications"), this);
    m_group->setCheckable(m_instance != nullptr);
    outer->addWidget(m_group);
    auto* layout = new QVBoxLayout(m_group);

    auto* grid = new QGridLayout();
    grid->setColumnStretch(0, 1);
    grid->setHorizontalSpacing(24);
    const auto header = [this, grid](const QString& text, int column) {
        auto* label = new QLabel(QString("<b>%1</b>").arg(text), m_group);
        grid->addWidget(label, 0, column, column == 0 ? Qt::AlignLeft : Qt::AlignHCenter);
    };
    header(tr("Tell me when"), 0);
    header(tr("Desktop"), 1);
    header(tr("Discord"), 2);
    int row = 1;
    for (const auto& event : Notifier::events()) {
        if (event.event == Notifier::Event::LowTps) {
            auto* line = new QWidget(m_group);
            auto* lineLayout = new QHBoxLayout(line);
            lineLayout->setContentsMargins(0, 0, 0, 0);
            lineLayout->addWidget(new QLabel(tr("A server stays below"), line));
            m_tpsBelow = new QSpinBox(line);
            m_tpsBelow->setRange(1, 19);
            m_tpsBelow->setSuffix(tr(" TPS"));
            m_tpsBelow->setToolTip(tr("Servers aim for 20 ticks per second. To watch this, the server is asked every 20 seconds, "
                                      "which doesn't show up in the console."));
            lineLayout->addWidget(m_tpsBelow);
            lineLayout->addWidget(new QLabel(tr("for a minute"), line));
            lineLayout->addStretch(1);
            grid->addWidget(line, row, 0);
        } else {
            grid->addWidget(new QLabel(event.label, m_group), row, 0);
        }
        auto* desktop = new QCheckBox(m_group);
        desktop->setAccessibleName(tr("%1: desktop").arg(event.label));
        auto* discord = new QCheckBox(m_group);
        discord->setAccessibleName(tr("%1: Discord").arg(event.label));
        grid->addWidget(desktop, row, 1, Qt::AlignHCenter);
        grid->addWidget(discord, row, 2, Qt::AlignHCenter);
        m_desktop[event.id] = desktop;
        m_discord[event.id] = discord;
        row++;
    }
    layout->addLayout(grid);

    auto* desktopHint = new QLabel(tr("Desktop notifications come from the icon in the system tray, which can be turned off under Settings > General."), m_group);
    desktopHint->setWordWrap(true);
    desktopHint->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(desktopHint);

    layout->addSpacing(8);
    layout->addWidget(new QLabel(tr("Discord webhook:"), m_group));
    auto* webhookRow = new QHBoxLayout();
    m_webhook = new QLineEdit(m_group);
    m_webhook->setPlaceholderText("https://discord.com/api/webhooks/...");
    m_webhook->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    webhookRow->addWidget(m_webhook, 1);
    m_test = new QPushButton(tr("Send Test Message"), m_group);
    webhookRow->addWidget(m_test);
    layout->addLayout(webhookRow);
    m_webhookStatus = new QLabel(m_group);
    m_webhookStatus->setWordWrap(true);
    m_webhookStatus->setTextInteractionFlags(Qt::TextBrowserInteraction);
    layout->addWidget(m_webhookStatus);

    if (!m_instance) {
        auto* updates = new QGroupBox(tr("Plugin and Mod Updates"), this);
        auto* updatesLayout = new QVBoxLayout(updates);
        m_checkUpdates = new QCheckBox(tr("Look for newer versions of plugins and mods automatically"), updates);
        updatesLayout->addWidget(m_checkUpdates);
        auto* intervalRow = new QHBoxLayout();
        intervalRow->addWidget(new QLabel(tr("Every"), updates));
        m_updateInterval = new QSpinBox(updates);
        m_updateInterval->setRange(1, 24 * 14);
        m_updateInterval->setSuffix(tr(" hours"));
        intervalRow->addWidget(m_updateInterval);
        intervalRow->addStretch(1);
        updatesLayout->addLayout(intervalRow);
        auto* hint = new QLabel(tr("Servers with updates get a badge on their icon. Nothing is installed on its own."), updates);
        hint->setWordWrap(true);
        hint->setForegroundRole(QPalette::PlaceholderText);
        updatesLayout->addWidget(hint);
        connect(m_checkUpdates, &QCheckBox::toggled, m_updateInterval, &QWidget::setEnabled);
        outer->addWidget(updates);
    }
    outer->addStretch(1);

    connect(m_webhook, &QLineEdit::textChanged, this, &NotificationSettingsWidget::updateState);
    connect(m_test, &QPushButton::clicked, this, &NotificationSettingsWidget::test);

    loadSettings();
}

SettingsObject* NotificationSettingsWidget::settings() const
{
    return m_instance ? m_instance->settings() : APPLICATION->settings();
}

void NotificationSettingsWidget::loadSettings()
{
    auto* s = settings();
    if (m_instance) {
        m_group->setChecked(s->get("OverrideNotifications").toBool());
    }
    const auto desktop = Notifier::eventIds(s->get("NotifyDesktop").toString());
    const auto discord = Notifier::eventIds(s->get("NotifyDiscord").toString());
    for (const auto& event : Notifier::events()) {
        m_desktop[event.id]->setChecked(desktop.contains(event.id));
        m_discord[event.id]->setChecked(discord.contains(event.id));
    }
    m_tpsBelow->setValue(s->get("NotifyTpsBelow").toInt());
    m_webhook->setText(s->get("DiscordWebhook").toString());
    if (m_checkUpdates) {
        m_checkUpdates->setChecked(s->get("CheckContentUpdates").toBool());
        m_updateInterval->setValue(s->get("ContentUpdateInterval").toInt());
        m_updateInterval->setEnabled(m_checkUpdates->isChecked());
    }
    updateState();
}

void NotificationSettingsWidget::saveSettings()
{
    auto* s = settings();
    const bool save = !m_instance || m_group->isChecked();
    if (m_instance) {
        s->set("OverrideNotifications", save);
    }
    if (save) {
        QSet<QString> desktop;
        QSet<QString> discord;
        for (const auto& event : Notifier::events()) {
            if (m_desktop[event.id]->isChecked()) {
                desktop.insert(event.id);
            }
            if (m_discord[event.id]->isChecked()) {
                discord.insert(event.id);
            }
        }
        s->set("NotifyDesktop", Notifier::toSetting(desktop));
        s->set("NotifyDiscord", Notifier::toSetting(discord));
        s->set("NotifyTpsBelow", m_tpsBelow->value());
        s->set("DiscordWebhook", m_webhook->text().trimmed());
    } else {
        for (const auto* id : { "NotifyDesktop", "NotifyDiscord", "NotifyTpsBelow", "DiscordWebhook" }) {
            s->reset(id);
        }
    }
    if (m_checkUpdates) {
        s->set("CheckContentUpdates", m_checkUpdates->isChecked());
        s->set("ContentUpdateInterval", m_updateInterval->value());
    }
}

void NotificationSettingsWidget::updateState()
{
    const auto webhook = m_webhook->text().trimmed();
    const bool valid = Notifier::isWebhookUrl(webhook);
    m_test->setEnabled(valid);
    for (auto* box : std::as_const(m_discord)) {
        box->setEnabled(valid);
    }
    if (webhook.isEmpty()) {
        m_webhookStatus->setText(tr("On Discord, open the settings of a channel, then Integrations > Webhooks > New Webhook, and copy its URL. "
                                    "Everybody who knows it can write to the channel, so keep it to yourself."));
    } else if (!valid) {
        m_webhookStatus->setText(tr("This isn't the address of a Discord webhook. It starts with https://discord.com/api/webhooks/."));
    } else {
        m_webhookStatus->clear();
    }
}

void NotificationSettingsWidget::test()
{
    m_test->setEnabled(false);
    m_webhookStatus->setText(tr("Sending..."));
    APPLICATION->notifier()->sendTest(m_webhook->text(), this, [this](const QString& error) {
        m_test->setEnabled(true);
        m_webhookStatus->setText(error.isEmpty() ? tr("The message was sent. Look into the channel.") : error);
    });
}
