// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 Jamie Mansfield <jmansfield@cadixdev.org>
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2024 TheKodeToad <TheKodeToad@proton.me>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include <QComboBox>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPushButton>
#include "server/ServerInstance.h"
#include "LogPage.h"
#include "ui_LogPage.h"

#include "Application.h"

#include <QIdentityProxyModel>
#include <QScrollBar>
#include <QShortcut>

#include "launch/LaunchTask.h"
#include "settings/Setting.h"

#include "ui/GuiUtil.h"
#include "ui/themes/ThemeManager.h"
#include "ui/widgets/CrashBanner.h"

#include <BuildConfig.h>

namespace {
// commands of the Java server, plus the most used ones of popular server software
const QStringList s_javaCommands = {
    "advancement", "attribute", "ban",        "ban-ip",   "banlist",     "bossbar",        "clear",       "clone",
    "damage",      "data",      "datapack",   "debug",    "defaultgamemode", "deop",       "difficulty",  "effect",
    "enchant",     "execute",   "experience", "fill",     "fillbiome",   "forceload",      "function",    "gamemode",
    "gamerule",    "give",      "help",       "item",     "jfr",         "kick",           "kill",        "list",
    "locate",      "loot",      "me",         "msg",      "op",          "pardon",         "pardon-ip",   "particle",
    "perf",        "place",     "playsound",  "random",   "recipe",      "reload",         "ride",        "save-all",
    "save-off",    "save-on",   "say",        "schedule", "scoreboard",  "seed",           "setblock",    "setidletimeout",
    "setworldspawn", "spawnpoint", "spectate", "spreadplayers", "stop",  "stopsound",      "summon",      "tag",
    "team",        "teammsg",   "teleport",   "tell",     "tellraw",     "tick",           "time",        "title",
    "tm",          "tp",        "transfer",   "trigger",  "w",           "weather",        "whitelist",   "worldborder",
    "xp",
};
const QStringList s_pluginServerCommands = { "plugins", "pl", "version", "ver", "tps", "mspt", "timings", "restart" };
const QStringList s_velocityCommands = { "velocity", "server", "glist", "send", "shutdown", "end", "callback" };
const QStringList s_bedrockCommands = {
    "allowlist", "changesetting", "clear",    "clearspawnpoint", "clone",    "damage",  "deop",     "difficulty",
    "effect",    "enchant",       "execute",  "fill",            "gamemode", "gamerule", "give",    "kick",
    "kill",      "list",          "locate",   "me",              "msg",      "op",      "permission", "playsound",
    "reload",    "save",          "say",      "scoreboard",      "setblock", "setmaxplayers", "setworldspawn",
    "spawnpoint", "stop",         "summon",   "tag",             "teleport", "tell",    "tellraw",  "time",
    "title",     "tp",            "transfer", "weather",         "xp",
};
}  // namespace

void LogLevelFilterModel::setFilter(Filter filter)
{
    if (m_filter == filter) {
        return;
    }
    m_filter = filter;
    invalidateRowsFilter();
}

bool LogLevelFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    if (m_filter == Filter::All) {
        return true;
    }
    auto value = sourceModel()->index(sourceRow, 0, sourceParent).data(LogModel::LevelRole).toInt();
    MessageLevel level(static_cast<MessageLevel::Enum>(value));
    switch (m_filter) {
        case Filter::All:
            return true;
        case Filter::HideDebug:
            return level != MessageLevel::Trace && level != MessageLevel::Debug;
        case Filter::WarningsAndErrors:
            return level >= MessageLevel::Warning || level == MessageLevel::StdErr;
        case Filter::ErrorsOnly:
            return level >= MessageLevel::Error || level == MessageLevel::StdErr;
    }
    return true;
}

QVariant LogFormatProxyModel::data(const QModelIndex& index, int role) const
{
    const LogColors& colors = APPLICATION->themeManager()->getLogColors();

    switch (role) {
        case Qt::FontRole:
            return m_font;
        case Qt::ForegroundRole: {
            MessageLevel level = static_cast<MessageLevel::Enum>(QIdentityProxyModel::data(index, LogModel::LevelRole).toInt());
            QColor result = colors.foreground.value(level);

            if (result.isValid())
                return result;

            break;
        }
        case Qt::BackgroundRole: {
            MessageLevel level = static_cast<MessageLevel::Enum>(QIdentityProxyModel::data(index, LogModel::LevelRole).toInt());
            QColor result = colors.background.value(level);

            if (result.isValid())
                return result;

            break;
        }
    }

    return QIdentityProxyModel::data(index, role);
}

QModelIndex LogFormatProxyModel::find(const QModelIndex& start, const QString& value, bool reverse) const
{
    QModelIndex parentIndex = parent(start);
    auto compare = [this, start, parentIndex, value](int r) -> QModelIndex {
        QModelIndex idx = index(r, start.column(), parentIndex);
        if (!idx.isValid() || idx == start) {
            return QModelIndex();
        }
        QVariant v = data(idx, Qt::DisplayRole);
        QString t = v.toString();
        if (t.contains(value, Qt::CaseInsensitive))
            return idx;
        return QModelIndex();
    };
    if (reverse) {
        int from = start.row();
        int to = 0;

        for (int i = 0; i < 2; ++i) {
            for (int r = from; (r >= to); --r) {
                auto idx = compare(r);
                if (idx.isValid())
                    return idx;
            }
            // prepare for the next iteration
            from = rowCount() - 1;
            to = start.row();
        }
    } else {
        int from = start.row();
        int to = rowCount(parentIndex);

        for (int i = 0; i < 2; ++i) {
            for (int r = from; (r < to); ++r) {
                auto idx = compare(r);
                if (idx.isValid())
                    return idx;
            }
            // prepare for the next iteration
            from = 0;
            to = start.row();
        }
    }
    return QModelIndex();
}

LogPage::LogPage(BaseInstance* instance, QWidget* parent) : QWidget(parent), ui(new Ui::LogPage), m_instance(instance)
{
    ui->setupUi(this);

    m_levelFilter = new LogLevelFilterModel(this);
    m_proxy = new LogFormatProxyModel(this);
    m_proxy->setSourceModel(m_levelFilter);

    // which lines to show
    m_levelFilterBox = new QComboBox(this);
    m_levelFilterBox->addItem(tr("All messages"));
    m_levelFilterBox->addItem(tr("Hide debug messages"));
    m_levelFilterBox->addItem(tr("Warnings and errors"));
    m_levelFilterBox->addItem(tr("Errors only"));
    m_levelFilterBox->setToolTip(tr("Show only messages of these levels"));
    ui->horizontalLayout->insertWidget(3, m_levelFilterBox);
    ui->colorCheckbox->setText(tr("Colors"));
    ui->colorCheckbox->setToolTip(tr("Show the colors the server prints, and color the lines by their level"));
    connect(m_levelFilterBox, &QComboBox::currentIndexChanged, this, &LogPage::levelFilterChanged);

    // set up fonts in the log proxy
    {
        QString fontFamily = APPLICATION->settings()->get("ConsoleFont").toString();
        bool conversionOk = false;
        int fontSize = APPLICATION->settings()->get("ConsoleFontSize").toInt(&conversionOk);
        if (!conversionOk) {
            fontSize = 11;
        }
        m_proxy->setFont(QFont(fontFamily, fontSize));
    }

    ui->text->setModel(m_proxy);

    // set up instance and launch process recognition
    {
        auto launchTask = m_instance->getLaunchTask();
        if (launchTask) {
            setInstanceLaunchTaskChanged(launchTask, true);
        }
        connect(m_instance, &BaseInstance::launchTaskChanged, this, &LogPage::onInstanceLaunchTaskChanged);
    }

    // console input for servers
    if (qobject_cast<ServerInstance*>(m_instance) != nullptr) {
        auto* grid = qobject_cast<QGridLayout*>(layout());
        m_commandInput = new QLineEdit(this);
        m_commandInput->setPlaceholderText(tr("Type a server command and press Enter (e.g. \"say Hello\" or \"op Steve\")"));
        m_commandInput->setClearButtonEnabled(true);
        m_commandInput->setToolTip(tr("Up and Down go through earlier commands, Tab completes commands and player names."));
        m_commandInput->installEventFilter(this);
        // typing ends a tab completion cycle
        connect(m_commandInput, &QLineEdit::textEdited, this, [this] { m_completions.clear(); });

        // earlier commands of this server
        auto history = QJsonDocument::fromJson(m_instance->settings()->get("ConsoleHistory").toString().toUtf8()).array();
        for (const auto& entry : history) {
            if (entry.isString()) {
                m_commandHistory.append(entry.toString());
            }
        }
        m_historyIndex = m_commandHistory.size();
        m_sendButton = new QPushButton(tr("Send"), this);
        if (grid) {
            grid->addWidget(m_commandInput, 3, 0, 1, 4);
            grid->addWidget(m_sendButton, 3, 4);
        }
        if (grid) {
            // why the server crashed, above its output
            int row = 0;
            int column = 0;
            int rowSpan = 1;
            int columnSpan = 1;
            grid->getItemPosition(grid->indexOf(ui->text), &row, &column, &rowSpan, &columnSpan);
            grid->removeWidget(ui->text);
            auto* box = new QVBoxLayout();
            box->addWidget(new CrashBanner(static_cast<ServerInstance*>(m_instance), [this](const QString& page) {
                if (m_container) {
                    m_container->selectPage(page);
                }
            }, this));
            box->addWidget(ui->text, 1);
            grid->addLayout(box, row, column, rowSpan, columnSpan);
        }
        connect(m_commandInput, &QLineEdit::returnPressed, this, &LogPage::sendCommand);
        connect(m_sendButton, &QPushButton::clicked, this, &LogPage::sendCommand);
        connect(m_instance, &BaseInstance::runningStatusChanged, this, &LogPage::updateCommandInput);
        connect(static_cast<ServerInstance*>(m_instance), &ServerInstance::serverStateChanged, this, &LogPage::updateCommandInput);
        updateCommandInput();
    }

    auto findShortcut = new QShortcut(QKeySequence(QKeySequence::Find), this);
    connect(findShortcut, &QShortcut::activated, this, &LogPage::findActivated);
    auto findNextShortcut = new QShortcut(QKeySequence(QKeySequence::FindNext), this);
    connect(findNextShortcut, &QShortcut::activated, this, &LogPage::findNextActivated);
    connect(ui->searchBar, &QLineEdit::returnPressed, this, &LogPage::on_findButton_clicked);
    auto findPreviousShortcut = new QShortcut(QKeySequence(QKeySequence::FindPrevious), this);
    connect(findPreviousShortcut, &QShortcut::activated, this, &LogPage::findPreviousActivated);
}

LogPage::~LogPage()
{
    delete ui;
}

void LogPage::updateCommandInput()
{
    if (!m_commandInput) {
        return;
    }
    auto* server = static_cast<ServerInstance*>(m_instance);
    const bool running = m_instance->isRunning() && server->serverState() != ServerInstance::ServerState::Stopped;
    m_commandInput->setEnabled(running);
    m_sendButton->setEnabled(running);
    if (!running) {
        m_commandInput->setPlaceholderText(tr("Start the server to send commands"));
    } else {
        m_commandInput->setPlaceholderText(tr("Type a server command and press Enter (e.g. \"say Hello\" or \"op Steve\")"));
    }
}

void LogPage::sendCommand()
{
    if (!m_commandInput) {
        return;
    }
    auto command = m_commandInput->text().trimmed();
    if (command.isEmpty()) {
        return;
    }
    // commands typed into the server console don't take a leading slash
    if (command.startsWith('/')) {
        command = command.mid(1);
    }
    auto* server = static_cast<ServerInstance*>(m_instance);
    if (!server->sendCommand(command)) {
        return;
    }
    if (m_model) {
        m_model->append(MessageLevel::Launcher, "> " + command);
    }
    m_commandHistory.removeAll(command);
    m_commandHistory.append(command);
    while (m_commandHistory.size() > 100) {
        m_commandHistory.removeFirst();
    }
    m_historyIndex = m_commandHistory.size();
    m_commandInput->clear();
    m_completions.clear();
    saveCommandHistory();
}

void LogPage::saveCommandHistory()
{
    m_instance->settings()->set("ConsoleHistory",
                                QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(m_commandHistory)).toJson(QJsonDocument::Compact)));
}

QStringList LogPage::completionCandidates(bool firstWord) const
{
    auto* server = static_cast<ServerInstance*>(m_instance);
    const auto type = server->serverType();
    if (firstWord) {
        if (type == Server::Type::Bedrock) {
            return s_bedrockCommands;
        }
        if (type == Server::Type::Velocity) {
            return s_velocityCommands;
        }
        QStringList commands = s_javaCommands;
        switch (server->typeInfo().content) {
            case Server::Content::Plugins:
                commands << s_pluginServerCommands;
                break;
            case Server::Content::Mods:
                if (type == Server::Type::Forge) {
                    commands << "forge";
                } else if (type == Server::Type::NeoForge) {
                    commands << "neoforge";
                }
                break;
            case Server::Content::None:
                break;
        }
        return commands;
    }
    QStringList arguments = server->onlinePlayers();
    if (Server::isJava(type) && !server->typeInfo().proxy) {
        arguments << "@a" << "@e" << "@p" << "@r" << "@s";
    }
    return arguments;
}

void LogPage::completeCommand()
{
    if (m_completions.isEmpty()) {
        // start a new completion for the word in front of the cursor
        const auto text = m_commandInput->text();
        const int cursor = m_commandInput->cursorPosition();
        const int start = text.lastIndexOf(' ', cursor - 1) + 1;
        const auto prefix = text.mid(start, cursor - start);
        // commands typed with a leading slash still complete
        const bool firstWord = text.left(start).trimmed().isEmpty();
        const auto word = firstWord && prefix.startsWith('/') ? prefix.mid(1) : prefix;

        QStringList matches;
        for (const auto& candidate : completionCandidates(firstWord)) {
            if (candidate.startsWith(word, Qt::CaseInsensitive) && !matches.contains(candidate)) {
                matches.append(candidate);
            }
        }
        if (matches.isEmpty()) {
            return;
        }
        std::sort(matches.begin(), matches.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
        m_completions = matches;
        m_completionIndex = -1;
        m_completionStart = firstWord && prefix.startsWith('/') ? start + 1 : start;
        m_completionEnd = cursor;
        m_completionBase = text;
    }

    m_completionIndex = (m_completionIndex + 1) % m_completions.size();
    auto completion = m_completions.at(m_completionIndex);
    // a single match is final: add a space to go on with the next argument
    if (m_completions.size() == 1 && !m_completionBase.mid(m_completionEnd).startsWith(' ')) {
        completion += ' ';
    }
    m_commandInput->setText(m_completionBase.left(m_completionStart) + completion + m_completionBase.mid(m_completionEnd));
    m_commandInput->setCursorPosition(m_completionStart + completion.size());
    if (m_completions.size() == 1) {
        m_completions.clear();
    }
}

void LogPage::levelFilterChanged(int index)
{
    // the log view only understands appended lines, so it is filled again from scratch
    ui->text->setModel(nullptr);
    m_levelFilter->setFilter(static_cast<LogLevelFilterModel::Filter>(index));
    ui->text->setModel(m_proxy);
}

bool LogPage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_commandInput && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier) {
            completeCommand();
            return true;
        }
        if (key->key() != Qt::Key_Shift) {
            m_completions.clear();
        }
        if (key->key() == Qt::Key_Up && !m_commandHistory.isEmpty()) {
            m_historyIndex = qMax(0, m_historyIndex - 1);
            m_commandInput->setText(m_commandHistory.at(m_historyIndex));
            return true;
        }
        if (key->key() == Qt::Key_Down && !m_commandHistory.isEmpty()) {
            m_historyIndex = qMin<int>(m_commandHistory.size(), m_historyIndex + 1);
            m_commandInput->setText(m_historyIndex < m_commandHistory.size() ? m_commandHistory.at(m_historyIndex) : QString());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void LogPage::modelStateToUI()
{
    if (m_model->wrapLines()) {
        ui->text->setWordWrap(true);
        ui->wrapCheckbox->setCheckState(Qt::Checked);
    } else {
        ui->text->setWordWrap(false);
        ui->wrapCheckbox->setCheckState(Qt::Unchecked);
    }
    if (m_model->colorLines()) {
        ui->text->setColorLines(true);
        ui->colorCheckbox->setCheckState(Qt::Checked);
    } else {
        ui->text->setColorLines(false);
        ui->colorCheckbox->setCheckState(Qt::Unchecked);
    }
    if (m_model->suspended()) {
        ui->trackLogCheckbox->setCheckState(Qt::Unchecked);
    } else {
        ui->trackLogCheckbox->setCheckState(Qt::Checked);
    }
}

void LogPage::UIToModelState()
{
    if (!m_model) {
        return;
    }
    m_model->setLineWrap(ui->wrapCheckbox->checkState() == Qt::Checked);
    m_model->setColorLines(ui->colorCheckbox->checkState() == Qt::Checked);
    m_model->suspend(ui->trackLogCheckbox->checkState() != Qt::Checked);
}

void LogPage::setInstanceLaunchTaskChanged(LaunchTask* proc, bool initial)
{
    m_process = proc;
    if (m_process) {
        m_model = proc->getLogModel();
        m_levelFilter->setSourceModel(m_model.get());
        if (initial) {
            modelStateToUI();
        } else {
            UIToModelState();
        }
    } else {
        m_levelFilter->setSourceModel(nullptr);
        m_model.reset();
    }
}

void LogPage::onInstanceLaunchTaskChanged(LaunchTask* proc)
{
    setInstanceLaunchTaskChanged(proc, false);
}

bool LogPage::apply()
{
    return true;
}

bool LogPage::shouldDisplay() const
{
    return true;
}

void LogPage::on_btnPaste_clicked()
{
    if (!m_model)
        return;

    // FIXME: turn this into a proper task and move the upload logic out of GuiUtil!
    m_model->append(MessageLevel::Launcher,
                    QString("Log upload triggered at: %1").arg(QDateTime::currentDateTime().toString(Qt::RFC2822Date)));
    auto url = GuiUtil::uploadPaste(tr("Minecraft Log"), m_model->toPlainText(), this);
    if (!url.has_value()) {
        m_model->append(MessageLevel::Error, QString("Log upload canceled"));
    } else if (url->isNull()) {
        m_model->append(MessageLevel::Error, QString("Log upload failed!"));
    } else {
        m_model->append(MessageLevel::Launcher, QString("Log uploaded to: %1").arg(url.value()));
    }
}

void LogPage::on_btnCopy_clicked()
{
    if (!m_model)
        return;
    m_model->append(MessageLevel::Launcher, QString("Clipboard copy at: %1").arg(QDateTime::currentDateTime().toString(Qt::RFC2822Date)));
    GuiUtil::setClipboardText(m_model->toPlainText());
}

void LogPage::on_btnClear_clicked()
{
    if (!m_model)
        return;
    m_model->clear();
    m_container->refreshContainer();
}

void LogPage::on_btnBottom_clicked()
{
    ui->text->scrollToBottom();
}

void LogPage::on_trackLogCheckbox_clicked(bool checked)
{
    if (!m_model)
        return;
    m_model->suspend(!checked);
}

void LogPage::on_wrapCheckbox_clicked(bool checked)
{
    ui->text->setWordWrap(checked);
    if (!m_model)
        return;
    m_model->setLineWrap(checked);
}

void LogPage::on_colorCheckbox_clicked(bool checked)
{
    ui->text->setColorLines(checked);
    if (!m_model)
        return;
    m_model->setColorLines(checked);
}

void LogPage::on_findButton_clicked()
{
    auto modifiers = QApplication::keyboardModifiers();
    bool reverse = modifiers & Qt::ShiftModifier;
    ui->text->findNext(ui->searchBar->text(), reverse);
}

void LogPage::findNextActivated()
{
    ui->text->findNext(ui->searchBar->text(), false);
}

void LogPage::findPreviousActivated()
{
    ui->text->findNext(ui->searchBar->text(), true);
}

void LogPage::findActivated()
{
    // focus the search bar if it doesn't have focus
    if (!ui->searchBar->hasFocus()) {
        ui->searchBar->setFocus();
        ui->searchBar->selectAll();
    }
}

void LogPage::retranslate()
{
    ui->retranslateUi(this);
    ui->colorCheckbox->setText(tr("Colors"));
    ui->colorCheckbox->setToolTip(tr("Show the colors the server prints, and color the lines by their level"));
}
