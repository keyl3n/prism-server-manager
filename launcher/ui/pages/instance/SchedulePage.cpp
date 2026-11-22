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

#include "SchedulePage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTimeEdit>
#include <QTreeWidget>
#include <QUuid>
#include <QVBoxLayout>

#include "BuildConfig.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"

using Server::ScheduledTask;

ScheduledTaskDialog::ScheduledTaskDialog(const ScheduledTask& task, bool proxy, QWidget* parent) : QDialog(parent), m_task(task)
{
    setWindowTitle(tr("Scheduled Task"));
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    layout->addLayout(form);

    m_action = new QComboBox(this);
    m_action->addItem(tr("Restart the server"), static_cast<int>(ScheduledTask::Action::Restart));
    m_action->addItem(tr("Stop the server"), static_cast<int>(ScheduledTask::Action::Stop));
    m_action->addItem(tr("Start the server"), static_cast<int>(ScheduledTask::Action::Start));
    m_action->addItem(tr("Back up the server"), static_cast<int>(ScheduledTask::Action::Backup));
    m_action->addItem(tr("Run console commands"), static_cast<int>(ScheduledTask::Action::Command));
    m_action->setCurrentIndex(m_action->findData(static_cast<int>(task.action)));
    form->addRow(tr("&Do:"), m_action);

    m_commandsLabel = new QLabel(tr("&Commands:"), this);
    m_commands = new QPlainTextEdit(task.commands, this);
    m_commands->setPlaceholderText(tr("One command per line, e.g.\nsay Remember to vote!\nweather clear"));
    m_commands->setTabChangesFocus(true);
    m_commandsLabel->setBuddy(m_commands);
    form->addRow(m_commandsLabel, m_commands);

    // when
    auto* whenBox = new QWidget(this);
    auto* when = new QGridLayout(whenBox);
    when->setContentsMargins(0, 0, 0, 0);
    m_daily = new QRadioButton(tr("At"), whenBox);
    m_time = new QTimeEdit(task.time, whenBox);
    m_time->setDisplayFormat(QLocale().timeFormat(QLocale::ShortFormat));
    auto* dailyRow = new QHBoxLayout();
    dailyRow->addWidget(m_daily);
    dailyRow->addWidget(m_time);
    dailyRow->addWidget(new QLabel(tr("on"), whenBox));
    for (int day = 1; day <= 7; day++) {
        auto* box = new QCheckBox(QLocale().dayName(day, QLocale::ShortFormat), whenBox);
        box->setChecked(task.days.contains(day));
        m_days.append(box);
        dailyRow->addWidget(box);
    }
    dailyRow->addStretch(1);
    when->addLayout(dailyRow, 0, 0);

    m_interval = new QRadioButton(tr("Every"), whenBox);
    m_intervalValue = new QSpinBox(whenBox);
    m_intervalValue->setRange(1, 1000);
    m_intervalUnit = new QComboBox(whenBox);
    m_intervalUnit->addItem(tr("minutes"), 1);
    m_intervalUnit->addItem(tr("hours"), 60);
    if (task.intervalMinutes % 60 == 0) {
        m_intervalUnit->setCurrentIndex(1);
        m_intervalValue->setValue(task.intervalMinutes / 60);
    } else {
        m_intervalValue->setValue(task.intervalMinutes);
    }
    auto* intervalRow = new QHBoxLayout();
    intervalRow->addWidget(m_interval);
    intervalRow->addWidget(m_intervalValue);
    intervalRow->addWidget(m_intervalUnit);
    intervalRow->addWidget(new QLabel(tr("while the server runs"), whenBox));
    intervalRow->addStretch(1);
    when->addLayout(intervalRow, 1, 0);
    (task.repeat == ScheduledTask::Repeat::Daily ? m_daily : m_interval)->setChecked(true);
    form->addRow(tr("When:"), whenBox);

    m_warnLabel = new QLabel(tr("&Announce it:"), this);
    m_warn = new QSpinBox(this);
    m_warn->setRange(0, 60);
    m_warn->setSuffix(tr(" minutes before, in the chat"));
    m_warn->setSpecialValueText(tr("Not at all"));
    m_warn->setValue(task.warnMinutes);
    m_warn->setToolTip(tr("Players are told how long they have left, counting down until the server goes down."));
    m_warnLabel->setBuddy(m_warn);
    form->addRow(m_warnLabel, m_warn);
    if (proxy) {
        // proxies have no chat of their own to announce it in
        m_warnLabel->hide();
        m_warn->hide();
    }

    m_enabled = new QCheckBox(tr("&Enabled"), this);
    m_enabled->setChecked(task.enabled);
    form->addRow(m_enabled);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_action, &QComboBox::currentIndexChanged, this, &ScheduledTaskDialog::updateControls);
    connect(m_daily, &QRadioButton::toggled, this, &ScheduledTaskDialog::updateControls);
    updateControls();
}

void ScheduledTaskDialog::updateControls()
{
    const auto action = static_cast<ScheduledTask::Action>(m_action->currentData().toInt());
    const bool commands = action == ScheduledTask::Action::Command;
    m_commandsLabel->setVisible(commands);
    m_commands->setVisible(commands);
    const bool announced = action == ScheduledTask::Action::Restart || action == ScheduledTask::Action::Stop;
    m_warn->setEnabled(announced);
    m_warnLabel->setEnabled(announced);

    // a stopped server has no interval to count; starting it needs a time
    const bool start = action == ScheduledTask::Action::Start;
    if (start) {
        m_daily->setChecked(true);
    }
    m_interval->setEnabled(!start);

    const bool daily = m_daily->isChecked();
    m_time->setEnabled(daily);
    for (auto* box : m_days) {
        box->setEnabled(daily);
    }
    m_intervalValue->setEnabled(!daily);
    m_intervalUnit->setEnabled(!daily);
    adjustSize();
}

ScheduledTask ScheduledTaskDialog::task() const
{
    auto task = m_task;
    task.action = static_cast<ScheduledTask::Action>(m_action->currentData().toInt());
    task.commands = m_commands->toPlainText().trimmed();
    task.repeat = m_daily->isChecked() ? ScheduledTask::Repeat::Daily : ScheduledTask::Repeat::Interval;
    task.time = m_time->time();
    task.days.clear();
    for (int i = 0; i < m_days.size(); i++) {
        if (m_days[i]->isChecked()) {
            task.days.append(i + 1);
        }
    }
    task.intervalMinutes = m_intervalValue->value() * m_intervalUnit->currentData().toInt();
    task.warnMinutes = m_warn->value();
    task.enabled = m_enabled->isChecked();
    return task;
}

SchedulePage::SchedulePage(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);
    auto* hint = new QLabel(tr("Tasks run while %1 is open. Restarts and stops can be announced to the players in the chat first.")
                                .arg(BuildConfig.LAUNCHER_DISPLAYNAME),
                            this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* row = new QHBoxLayout();
    m_list = new QTreeWidget(this);
    m_list->setRootIsDecorated(false);
    m_list->setHeaderLabels({ tr("Task"), tr("When"), tr("Next time") });
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    row->addWidget(m_list, 1);

    auto* buttons = new QVBoxLayout();
    auto* add = new QPushButton(tr("&Add..."), this);
    m_edit = new QPushButton(tr("&Edit..."), this);
    m_remove = new QPushButton(tr("&Remove"), this);
    m_run = new QPushButton(tr("Run &Now"), this);
    m_run->setToolTip(tr("Do it right away, without announcing it"));
    buttons->addWidget(add);
    buttons->addWidget(m_edit);
    buttons->addWidget(m_remove);
    buttons->addSpacing(12);
    buttons->addWidget(m_run);
    buttons->addStretch(1);
    row->addLayout(buttons);
    layout->addLayout(row, 1);

    connect(add, &QPushButton::clicked, this, &SchedulePage::addTask);
    connect(m_edit, &QPushButton::clicked, this, &SchedulePage::editTask);
    connect(m_remove, &QPushButton::clicked, this, &SchedulePage::removeTask);
    connect(m_run, &QPushButton::clicked, this, &SchedulePage::runTask);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &SchedulePage::updateControls);
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this] { editTask(); });
    connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (m_refreshing || column != 0) {
            return;
        }
        auto tasks = m_instance->scheduler()->tasks();
        const int index = m_list->indexOfTopLevelItem(item);
        if (index < 0 || index >= tasks.size()) {
            return;
        }
        tasks[index].enabled = item->checkState(0) == Qt::Checked;
        m_instance->scheduler()->setTasks(tasks);
    });
    connect(m_instance->scheduler(), &Server::ServerScheduler::tasksChanged, this, &SchedulePage::refresh);
    refresh();
}

void SchedulePage::refresh()
{
    m_refreshing = true;
    const int selected = selectedIndex();
    m_list->clear();
    auto* scheduler = m_instance->scheduler();
    for (const auto& task : scheduler->tasks()) {
        auto* item = new QTreeWidgetItem(m_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, task.enabled ? Qt::Checked : Qt::Unchecked);
        item->setText(0, task.describeAction());
        item->setText(1, task.describeSchedule());
        const auto next = scheduler->nextRun(task.id);
        if (!task.enabled) {
            item->setText(2, tr("Turned off"));
        } else if (next.isValid()) {
            item->setText(2, QLocale().toString(next, QLocale::ShortFormat));
        } else {
            item->setText(2, tr("When the server runs"));
        }
    }
    if (selected >= 0 && selected < m_list->topLevelItemCount()) {
        m_list->topLevelItem(selected)->setSelected(true);
    }
    m_list->resizeColumnToContents(1);
    m_list->resizeColumnToContents(2);
    m_refreshing = false;
    updateControls();
}

void SchedulePage::updateControls()
{
    const bool selected = selectedIndex() >= 0;
    m_edit->setEnabled(selected);
    m_remove->setEnabled(selected);
    m_run->setEnabled(selected);
}

int SchedulePage::selectedIndex() const
{
    auto items = m_list->selectedItems();
    return items.isEmpty() ? -1 : m_list->indexOfTopLevelItem(items.first());
}

void SchedulePage::addTask()
{
    ScheduledTask task;
    task.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ScheduledTaskDialog dialog(task, m_instance->typeInfo().proxy, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    auto tasks = m_instance->scheduler()->tasks();
    tasks.append(dialog.task());
    m_instance->scheduler()->setTasks(tasks);
    m_list->clearSelection();
    m_list->topLevelItem(m_list->topLevelItemCount() - 1)->setSelected(true);
}

void SchedulePage::editTask()
{
    const int index = selectedIndex();
    auto tasks = m_instance->scheduler()->tasks();
    if (index < 0 || index >= tasks.size()) {
        return;
    }
    ScheduledTaskDialog dialog(tasks[index], m_instance->typeInfo().proxy, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    tasks[index] = dialog.task();
    m_instance->scheduler()->setTasks(tasks);
}

void SchedulePage::removeTask()
{
    const int index = selectedIndex();
    auto tasks = m_instance->scheduler()->tasks();
    if (index < 0 || index >= tasks.size()) {
        return;
    }
    tasks.removeAt(index);
    m_instance->scheduler()->setTasks(tasks);
}

void SchedulePage::runTask()
{
    const int index = selectedIndex();
    auto tasks = m_instance->scheduler()->tasks();
    if (index < 0 || index >= tasks.size()) {
        return;
    }
    const auto& task = tasks[index];
    if (task.needsRunningServer() && !m_instance->isRunning()) {
        CustomMessageBox::selectable(this, tr("Run Task"), tr("The server isn't running."), QMessageBox::Information)->exec();
        return;
    }
    m_instance->scheduler()->runNow(task);
}
