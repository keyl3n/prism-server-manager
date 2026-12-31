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

#include "ConsoleFeed.h"

#include <QJsonArray>
#include <QRandomGenerator>

#include "Application.h"
#include "Mask.h"
#include "Router.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "logs/TerminalFormatting.h"
#include "server/ServerInstance.h"
#include "ui/themes/ThemeManager.h"

namespace Web {

QJsonArray lineToJson(MessageLevel level, const QString& text, const Call& call)
{
    const auto number = static_cast<int>(level);
    const auto line = call.withoutServers(text);
    if (call.hidesSecrets()) {
        // the colors may split a secret into pieces that don't look like one, so lines with secrets lose their colors
        const auto plain = TerminalFormatting::strip(line);
        const auto masked = Mask::line(plain);
        if (masked != plain) {
            return { number, masked };
        }
    }
    if (!TerminalFormatting::hasCodes(line)) {
        return { number, line };
    }
    const auto palette = QApplication::palette();
    const auto& colors = APPLICATION->themeManager()->getLogColors();
    const auto paper = palette.color(QPalette::Base);
    const auto surface = colors.background.value(level, paper);
    const auto ink = colors.foreground.value(level, palette.color(QPalette::Text));
    QJsonArray spans;
    for (const auto& span : TerminalFormatting::parse(line)) {
        if (span.style == TerminalFormatting::Style()) {
            spans.append(span.text);
            continue;
        }
        const auto look = TerminalFormatting::look(span.style, ink, surface, paper);
        QJsonObject style{ { "color", look.foreground.name() } };
        if (look.background) {
            style["background"] = look.background->name();
        }
        for (const auto& [name, on] : { std::pair{ "bold", look.bold }, std::pair{ "italic", span.style.italic },
                                        std::pair{ "underline", span.style.underline }, std::pair{ "strike", span.style.strikeOut } }) {
            if (on) {
                style[name] = true;
            }
        }
        spans.append(QJsonArray{ span.text, style });
    }
    return { number, spans };
}

ConsoleFeed::ConsoleFeed(ServerInstance* server) : QObject(server), m_server(server)
{
    // browsers remember the epoch while the manager restarts
    m_epoch = static_cast<int>(QRandomGenerator::global()->bounded(1, 1 << 28));
    connect(server, &BaseInstance::launchTaskChanged, this, &ConsoleFeed::attach);
    attach();
}

void ConsoleFeed::attach()
{
    if (m_log) {
        m_log->disconnect(this);
    }
    auto* task = m_server ? m_server->getLaunchTask() : nullptr;
    auto* log = task ? task->getLogModel().get() : nullptr;
    m_log = log;
    m_epoch++;
    m_first = 0;
    if (!log) {
        return;
    }
    connect(log, &QAbstractItemModel::modelReset, this, [this] {
        m_epoch++;
        m_first = 0;
    });
    // only the oldest lines are ever removed
    connect(log, &QAbstractItemModel::rowsRemoved, this, [this](const QModelIndex&, int first, int last) { m_first += last - first + 1; });
}

QJsonObject ConsoleFeed::read(int epoch, qint64 since, int limit, const Call& call) const
{
    const qint64 count = m_log ? m_log->rowCount() : 0;
    const bool restart = epoch != m_epoch || since < 0 || since > m_first + count;
    qint64 row = restart ? 0 : qMax<qint64>(0, since - m_first);
    const bool skipped = count - row > limit || (!restart && since < m_first);
    row = qMax(row, count - limit);

    QJsonArray lines;
    for (; row < count; row++) {
        const auto index = m_log->index(static_cast<int>(row));
        const MessageLevel level(static_cast<MessageLevel::Enum>(index.data(LogModel::LevelRole).toInt()));
        lines.append(lineToJson(level, index.data(Qt::DisplayRole).toString(), call));
    }
    return { { "epoch", m_epoch }, { "next", m_first + count }, { "clear", restart }, { "skipped", skipped }, { "lines", lines } };
}

}  // namespace Web
