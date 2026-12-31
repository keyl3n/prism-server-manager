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

#include "CrashBanner.h"

#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

#include "DesktopServices.h"
#include "server/ServerInstance.h"

namespace {

/// The names of the pages that problems are fixed on
QString pageName(const QString& page, const ServerInstance* instance)
{
    if (page == "settings") {
        return CrashBanner::tr("Settings");
    }
    if (page == "server-properties") {
        return CrashBanner::tr("Properties");
    }
    if (page == "software") {
        return CrashBanner::tr("Software");
    }
    if (page == "mods") {
        return instance->typeInfo().content == Server::Content::Plugins ? CrashBanner::tr("Plugins") : CrashBanner::tr("Mods");
    }
    if (page == "worlds") {
        return CrashBanner::tr("Worlds");
    }
    if (page == "backups") {
        return CrashBanner::tr("Backups");
    }
    if (page == "configs") {
        return CrashBanner::tr("Configs");
    }
    return {};
}

}  // namespace

CrashBanner::CrashBanner(ServerInstance* instance, std::function<void(const QString&)> selectPage, QWidget* parent)
    : QFrame(parent), m_instance(instance), m_selectPage(std::move(selectPage))
{
    setFrameShape(QFrame::StyledPanel);
    auto* row = new QHBoxLayout(this);

    auto* icon = new QLabel(this);
    const int size = style()->pixelMetric(QStyle::PM_LargeIconSize);
    icon->setPixmap(QIcon::fromTheme("status-bad").pixmap(size, size));
    row->addWidget(icon, 0, Qt::AlignTop);

    auto* texts = new QVBoxLayout();
    m_title = new QLabel(this);
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    auto font = m_title->font();
    font.setBold(true);
    m_title->setFont(font);
    texts->addWidget(m_title);
    m_text = new QLabel(this);
    m_text->setTextFormat(Qt::RichText);
    m_text->setWordWrap(true);
    m_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    texts->addWidget(m_text);
    row->addLayout(texts, 1);

    auto* buttons = new QVBoxLayout();
    m_goToPage = new QPushButton(this);
    connect(m_goToPage, &QPushButton::clicked, this, [this] { m_selectPage(m_page); });
    buttons->addWidget(m_goToPage);
    m_openReport = new QPushButton(tr("Open Crash Report"), this);
    connect(m_openReport, &QPushButton::clicked, this, [this] {
        if (const auto* crash = m_instance->lastCrash()) {
            DesktopServices::openPath(crash->reportPath);
        }
    });
    buttons->addWidget(m_openReport);
    auto* dismiss = new QPushButton(tr("Dismiss"), this);
    connect(dismiss, &QPushButton::clicked, this, [this] {
        if (const auto* crash = m_instance->lastCrash()) {
            m_dismissed = crash->time;
        }
        hide();
    });
    buttons->addWidget(dismiss);
    buttons->addStretch(1);
    row->addLayout(buttons);

    connect(m_instance, &ServerInstance::lastCrashChanged, this, &CrashBanner::update);
    update();
}

void CrashBanner::update()
{
    const auto* crash = m_instance->lastCrash();
    if (!crash || crash->time == m_dismissed) {
        hide();
        return;
    }
    const auto summary = crash->summary();
    m_title->setText(crash->duringStart ? tr("The server didn't start: %1").arg(summary) : tr("The server crashed: %1").arg(summary));

    QString text;
    m_page.clear();
    bool isFirst = true;
    for (const auto& finding : crash->findings) {
        if (!isFirst || finding.title != summary) {
            text += "<p style=\"margin-top:6px\"><b>" +
                    (finding.certain ? finding.title : tr("Maybe also: %1").arg(finding.title)).toHtmlEscaped() + "</b></p>";
        }
        text += "<p style=\"margin:0\">" + finding.explanation.toHtmlEscaped() + ' ' + finding.advice.toHtmlEscaped() + "</p>";
        if (m_page.isEmpty()) {
            m_page = finding.page;
        }
        isFirst = false;
    }
    if (text.isEmpty()) {
        text = tr("The last lines of the console may tell more.");
    }
    m_text->setText(text);

    const auto name = pageName(m_page, m_instance);
    m_goToPage->setVisible(!name.isEmpty());
    m_goToPage->setText(tr("Go to %1").arg(name));
    m_openReport->setVisible(!crash->reportPath.isEmpty());
    show();
}
