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

#include "TrayIcon.h"

#include <QPainter>

#include "Application.h"
#include "BuildConfig.h"
#include "InstanceList.h"
#include "server/ServerInstance.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "ui/InstanceWindow.h"
#include "ui/MainWindow.h"
#include "ui/themes/ThemeManager.h"
#include "web/Panel.h"

namespace {

/// The logo with a dot in the corner: green when servers run, red when one crashed
QIcon statusIcon(const QIcon& logo, const QColor& color)
{
    QIcon icon;
    for (int size : { 16, 20, 24, 32, 48, 64 }) {
        auto pixmap = logo.pixmap(QSize(size, size), 1.0);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const double dot = size * 0.45;
        QRectF rect(size - dot - 0.5, size - dot - 0.5, dot, dot);
        painter.setBrush(color);
        painter.setPen(QPen(Qt::white, qMax(1.0, size / 24.0)));
        painter.drawEllipse(rect);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

/// Menus take a single & for a shortcut
QString menuText(QString text)
{
    return text.replace("&", "&&");
}

}  // namespace

TrayIcon::TrayIcon(QObject* parent) : QObject(parent)
{
    m_icon.setContextMenu(&m_menu);
    connect(&m_menu, &QMenu::aboutToShow, this, &TrayIcon::buildMenu);
    connect(&m_icon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            openWindow();
        }
    });
    connect(&m_icon, &QSystemTrayIcon::messageClicked, this, [this] {
        if (auto* instance = APPLICATION->instances()->getInstanceById(m_messageInstance)) {
            APPLICATION->showInstanceWindow(instance, instance->lastCrash() ? "console" : QString());
        } else {
            openWindow();
        }
    });

    // many things change at once when servers start or stop
    m_updateTimer.setSingleShot(true);
    m_updateTimer.setInterval(200);
    connect(&m_updateTimer, &QTimer::timeout, this, &TrayIcon::updateStatus);
    auto* instances = APPLICATION->instances();
    const auto update = [this] { m_updateTimer.start(); };
    connect(instances, &InstanceList::dataChanged, this, update);
    connect(instances, &InstanceList::rowsInserted, this, update);
    connect(instances, &InstanceList::rowsRemoved, this, update);
    connect(instances, &InstanceList::modelReset, this, update);

    connect(APPLICATION->settings()->getSetting("ShowTrayIcon").get(), &Setting::SettingChanged, this, &TrayIcon::applySettings);
    connect(APPLICATION->settings()->getSetting("ShowTrayIcon").get(), &Setting::settingReset, this, &TrayIcon::applySettings);
    applySettings();
}

TrayIcon::~TrayIcon()
{
    m_icon.hide();
}

bool TrayIcon::isShown() const
{
    return m_icon.isVisible() && QSystemTrayIcon::isSystemTrayAvailable();
}

void TrayIcon::applySettings()
{
    buildMenu();
    updateStatus();
    m_icon.setVisible(APPLICATION->settings()->get("ShowTrayIcon").toBool());
}

void TrayIcon::openWindow()
{
    auto* window = APPLICATION->showMainWindow();
    window->raise();
    window->activateWindow();
}

void TrayIcon::updateStatus()
{
    int running = 0;
    int players = 0;
    QStringList crashed;
    auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        auto* instance = instances->at(i);
        if (instance->isRunning()) {
            running++;
            players += static_cast<int>(instance->onlinePlayers().size());
        } else if (instance->hasCrashed()) {
            crashed << instance->name();
        }
    }
    QStringList lines{ BuildConfig.LAUNCHER_DISPLAYNAME };
    if (running > 0) {
        lines << tr("%n server(s) running", "", running) + ", " + tr("%n player(s) online", "", players);
    } else {
        lines << tr("No server is running");
    }
    if (!crashed.isEmpty()) {
        lines << tr("Crashed: %1").arg(crashed.mid(0, 3).join(", "));
    }
    // Windows cuts off longer ones
    m_icon.setToolTip(lines.join('\n').left(120));

    const auto logo = APPLICATION->logo();
    if (!crashed.isEmpty()) {
        m_icon.setIcon(statusIcon(logo, QColor(0xda, 0x44, 0x53)));
    } else if (running > 0) {
        m_icon.setIcon(statusIcon(logo, QColor(0x27, 0xae, 0x60)));
    } else {
        m_icon.setIcon(logo);
    }
}

void TrayIcon::buildMenu()
{
    // also deletes the submenus, which belong to the menu
    m_menu.clear();
    for (auto* child : m_menu.findChildren<QMenu*>(Qt::FindDirectChildrenOnly)) {
        child->deleteLater();
    }

    auto* open = m_menu.addAction(tr("Open %1").arg(BuildConfig.LAUNCHER_DISPLAYNAME), this, &TrayIcon::openWindow);
    m_menu.setDefaultAction(open);
    m_menu.addSeparator();

    int running = 0;
    auto* instances = APPLICATION->instances();
    QList<ServerInstance*> servers;
    for (int i = 0; i < instances->count(); i++) {
        servers << instances->at(i);
        running += instances->at(i)->isRunning() ? 1 : 0;
    }
    // running servers first
    std::stable_sort(servers.begin(), servers.end(), [](ServerInstance* a, ServerInstance* b) {
        if (a->isRunning() != b->isRunning()) {
            return a->isRunning();
        }
        return QString::localeAwareCompare(a->name(), b->name()) < 0;
    });
    constexpr int maxServers = 20;
    for (auto* instance : servers.mid(0, maxServers)) {
        const QPointer<ServerInstance> guard(instance);
        auto label = instance->name();
        if (instance->serverState() == ServerInstance::ServerState::Running) {
            label = tr("%1 (%n online)", "", static_cast<int>(instance->onlinePlayers().size())).arg(label);
        } else if (instance->isRunning()) {
            label = QString("%1 (%2)").arg(label, instance->serverStateString().toLower());
        } else if (instance->hasCrashed()) {
            label = tr("%1 (crashed)").arg(label);
        }
        auto* menu = new QMenu(menuText(label), &m_menu);
        if (instance->isRunning()) {
            menu->setIcon(QIcon::fromTheme("status-running"));
        } else if (instance->hasCrashed()) {
            menu->setIcon(QIcon::fromTheme("status-bad"));
        }
        const auto add = [&](const QString& icon, const QString& text, bool enabled, std::function<void(ServerInstance*)> action) {
            auto* entry = menu->addAction(QIcon::fromTheme(icon), text);
            entry->setEnabled(enabled);
            connect(entry, &QAction::triggered, this, [guard, action] {
                if (guard) {
                    action(guard);
                }
            });
        };
        const bool stopping = instance->serverState() == ServerInstance::ServerState::Stopping;
        add("launch", tr("Start"), !instance->isRunning(), [](ServerInstance* server) { APPLICATION->launch(server); });
        add("status-bad", tr("Stop"), instance->isRunning() && !stopping, [](ServerInstance* server) { APPLICATION->stop(server); });
        add("refresh", tr("Restart"), instance->isRunning() && !stopping, [](ServerInstance* server) { APPLICATION->restart(server); });
        menu->addSeparator();
        add("log", tr("Console"), true, [](ServerInstance* server) { APPLICATION->showInstanceWindow(server, "console"); });
        m_menu.addMenu(menu);
    }
    if (servers.size() > maxServers) {
        m_menu.addAction(tr("More..."), this, &TrayIcon::openWindow);
    }
    if (!servers.isEmpty()) {
        m_menu.addSeparator();
    }
    auto* stopAll = m_menu.addAction(tr("Stop All Servers"), this, [] { APPLICATION->stopAll(); });
    stopAll->setEnabled(running > 0);
    m_menu.addSeparator();
    m_menu.addAction(QIcon::fromTheme("settings"), tr("Settings"), this, [] { APPLICATION->ShowGlobalSettings(nullptr); });
    m_menu.addAction(tr("Quit"), this, [] { APPLICATION->requestQuit(); });
}

void TrayIcon::explainOnce()
{
    auto* settings = APPLICATION->settings();
    if (settings->get("TrayExplained").toBool()) {
        return;
    }
    settings->set("TrayExplained", true);
    const bool webPanel = APPLICATION->webPanel() && APPLICATION->webPanel()->isListening();
    notify(tr("%1 is still running").arg(BuildConfig.LAUNCHER_DISPLAYNAME),
           webPanel ? tr("The web panel stays available. Quit with a right click on this icon.") : tr("Quit with a right click on this icon."), {}, false);
}

void TrayIcon::notify(const QString& title, const QString& text, const QString& instanceId, bool problem)
{
    if (!m_icon.isVisible()) {
        return;
    }
    m_messageInstance = instanceId;
    // some systems don't show messages without a text
    m_icon.showMessage(title, text.isEmpty() ? QStringLiteral(" ") : text, problem ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information, 10000);
}
