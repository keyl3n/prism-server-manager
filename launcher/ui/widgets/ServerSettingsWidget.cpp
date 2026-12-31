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

#include "ServerSettingsWidget.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "BuildConfig.h"
#include "Json.h"
#include "server/ServerInstance.h"
#include "settings/SettingsObject.h"
#include "ui/widgets/CustomCommands.h"
#include "ui/widgets/EnvironmentVariables.h"
#include "ui/widgets/JavaSettingsWidget.h"
#include "ui/widgets/NotificationSettingsWidget.h"

namespace {
QWidget* scrollable(QWidget* content, QWidget* parent)
{
    auto* area = new QScrollArea(parent);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(content);
    return area;
}
}  // namespace

ServerSettingsWidget::ServerSettingsWidget(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs);

    // --- General ---
    auto* general = new QWidget();
    auto* generalLayout = new QVBoxLayout(general);

    if (m_instance) {
        auto* serverGroup = new QGroupBox(tr("Server"), general);
        auto* form = new QFormLayout(serverGroup);
        m_serverArgs = new QLineEdit(serverGroup);
        m_serverArgs->setToolTip(tr("Arguments passed to the server after the JAR, e.g. \"nogui\"."));
        form->addRow(tr("Server &arguments:"), m_serverArgs);
        m_stopCommand = new QLineEdit(serverGroup);
        m_stopCommand->setPlaceholderText(m_instance->serverType() == Server::Type::Velocity ? "end" : "stop");
        m_stopCommand->setToolTip(tr("Console command used to shut the server down gracefully."));
        form->addRow(tr("S&top command:"), m_stopCommand);
        m_startWithManager = new QCheckBox(tr("Start this server when %1 starts").arg(BuildConfig.LAUNCHER_DISPLAYNAME), serverGroup);
        form->addRow(m_startWithManager);
        generalLayout->addWidget(serverGroup);
    }

    m_behaviourGroup = new QGroupBox(m_instance ? tr("Override &behaviour") : tr("Behaviour"), general);
    m_behaviourGroup->setCheckable(m_instance != nullptr);
    {
        auto* form = new QFormLayout(m_behaviourGroup);
        m_autoRestart = new QCheckBox(tr("&Restart the server automatically when it crashes"), m_behaviourGroup);
        form->addRow(m_autoRestart);
        m_autoRestartDelay = new QSpinBox(m_behaviourGroup);
        m_autoRestartDelay->setRange(0, 3600);
        m_autoRestartDelay->setSuffix(tr(" s"));
        form->addRow(tr("Restart &delay:"), m_autoRestartDelay);
        m_stopTimeout = new QSpinBox(m_behaviourGroup);
        m_stopTimeout->setRange(0, 3600);
        m_stopTimeout->setSuffix(tr(" s"));
        m_stopTimeout->setSpecialValueText(tr("Wait forever"));
        m_stopTimeout->setToolTip(tr("How long to wait for the server to save and shut down before it is killed."));
        form->addRow(tr("Stop &timeout:"), m_stopTimeout);
        connect(m_autoRestart, &QCheckBox::toggled, m_autoRestartDelay, &QWidget::setEnabled);
    }
    generalLayout->addWidget(m_behaviourGroup);

    m_consoleGroup = new QGroupBox(m_instance ? tr("Override &console settings") : tr("Console"), general);
    m_consoleGroup->setCheckable(m_instance != nullptr);
    {
        auto* box = new QVBoxLayout(m_consoleGroup);
        m_showConsole = new QCheckBox(tr("Show the console window when the server starts"), m_consoleGroup);
        m_autoCloseConsole = new QCheckBox(tr("Close the console window when the server stops"), m_consoleGroup);
        m_showConsoleOnError = new QCheckBox(tr("Show the console window when the server crashes"), m_consoleGroup);
        box->addWidget(m_showConsole);
        box->addWidget(m_autoCloseConsole);
        box->addWidget(m_showConsoleOnError);
    }
    generalLayout->addWidget(m_consoleGroup);
    generalLayout->addStretch(1);
    m_tabs->addTab(scrollable(general, m_tabs), tr("General"));

    // --- Java ---
    if (!m_instance || Server::isJava(m_instance->serverType())) {
        m_java = new JavaSettingsWidget(m_instance, nullptr);
        m_tabs->addTab(scrollable(m_java, m_tabs), tr("Java"));
    }

    // --- Commands / Environment ---
    m_customCommands = new CustomCommands(m_tabs);
    m_tabs->addTab(m_customCommands, tr("Custom Commands"));
    m_environment = new EnvironmentVariables(m_tabs);
    m_tabs->addTab(m_environment, tr("Environment Variables"));

    if (m_instance) {
        connect(m_instance, &ServerInstance::settingsReplaced, this, &ServerSettingsWidget::loadSettings);
        m_notifications = new NotificationSettingsWidget(m_instance, nullptr);
        m_tabs->addTab(scrollable(m_notifications, m_tabs), tr("Notifications"));
    }

    loadSettings();
}

SettingsObject* ServerSettingsWidget::settings() const
{
    return m_instance ? m_instance->settings() : APPLICATION->settings();
}

void ServerSettingsWidget::loadSettings()
{
    auto* s = settings();

    if (m_instance) {
        m_serverArgs->setText(s->get("ServerArgs").toString());
        m_stopCommand->setText(s->get("StopCommand").toString());
        m_startWithManager->setChecked(s->get("StartWithManager").toBool());
        m_behaviourGroup->setChecked(s->get("OverrideServerBehaviour").toBool());
        m_consoleGroup->setChecked(s->get("OverrideConsole").toBool());
    }
    m_autoRestart->setChecked(s->get("AutoRestart").toBool());
    m_autoRestartDelay->setValue(s->get("AutoRestartDelay").toInt());
    m_autoRestartDelay->setEnabled(m_autoRestart->isChecked());
    m_stopTimeout->setValue(s->get("StopTimeout").toInt());

    m_showConsole->setChecked(s->get("ShowConsole").toBool());
    m_autoCloseConsole->setChecked(s->get("AutoCloseConsole").toBool());
    m_showConsoleOnError->setChecked(s->get("ShowConsoleOnError").toBool());

    if (m_java) {
        m_java->loadSettings();
    }

    m_customCommands->initialize(m_instance != nullptr, m_instance == nullptr || s->get("OverrideCommands").toBool(),
                                 s->get("PreLaunchCommand").toString(),
                                 s->get("WrapperCommand").toString(), s->get("PostExitCommand").toString());

    if (m_notifications) {
        m_notifications->loadSettings();
    }

    m_environment->initialize(m_instance != nullptr, m_instance == nullptr || s->get("OverrideEnv").toBool(),
                              Json::toMap(s->get("Env").toString()));
}

void ServerSettingsWidget::saveSettings()
{
    auto* s = settings();
    SettingsObject::Lock lock(s);

    if (m_instance) {
        s->set("ServerArgs", m_serverArgs->text().trimmed());
        s->set("StopCommand", m_stopCommand->text().trimmed());
        s->set("StartWithManager", m_startWithManager->isChecked());
    }

    bool behaviour = m_instance == nullptr || m_behaviourGroup->isChecked();
    if (m_instance) {
        s->set("OverrideServerBehaviour", behaviour);
    }
    if (behaviour) {
        s->set("AutoRestart", m_autoRestart->isChecked());
        s->set("AutoRestartDelay", m_autoRestartDelay->value());
        s->set("StopTimeout", m_stopTimeout->value());
    } else {
        s->reset("AutoRestart");
        s->reset("AutoRestartDelay");
        s->reset("StopTimeout");
    }

    bool console = m_instance == nullptr || m_consoleGroup->isChecked();
    if (m_instance) {
        s->set("OverrideConsole", console);
    }
    if (console) {
        s->set("ShowConsole", m_showConsole->isChecked());
        s->set("AutoCloseConsole", m_autoCloseConsole->isChecked());
        s->set("ShowConsoleOnError", m_showConsoleOnError->isChecked());
    } else {
        s->reset("ShowConsole");
        s->reset("AutoCloseConsole");
        s->reset("ShowConsoleOnError");
    }

    if (m_java) {
        m_java->saveSettings();
    }

    bool commands = m_instance == nullptr || m_customCommands->checked();
    if (m_instance) {
        s->set("OverrideCommands", commands);
    }
    if (commands) {
        s->set("PreLaunchCommand", m_customCommands->prelaunchCommand());
        s->set("WrapperCommand", m_customCommands->wrapperCommand());
        s->set("PostExitCommand", m_customCommands->postexitCommand());
    } else {
        s->reset("PreLaunchCommand");
        s->reset("WrapperCommand");
        s->reset("PostExitCommand");
    }

    if (m_notifications) {
        m_notifications->saveSettings();
    }

    bool env = m_instance == nullptr || m_environment->override();
    if (m_instance) {
        s->set("OverrideEnv", env);
    }
    if (env) {
        s->set("Env", Json::fromMap(m_environment->value()));
    } else {
        s->reset("Env");
    }
}
