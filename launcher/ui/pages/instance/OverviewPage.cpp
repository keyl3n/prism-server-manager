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

#include "OverviewPage.h"

#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QNetworkInterface>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>

#include "Application.h"
#include "MMCTime.h"
#include "net/Download.h"
#include "server/ServerInstance.h"
#include "server/ServerMonitor.h"
#include "server/ServerProperties.h"
#include "settings/SettingsObject.h"
#include "ui/GuiUtil.h"
#include "ui/widgets/StatTile.h"

namespace {
QList<Sparkline::Point> toPoints(const QList<ServerMonitor::Sample>& samples)
{
    QList<Sparkline::Point> points;
    points.reserve(samples.size());
    for (const auto& sample : samples) {
        points.append({ sample.time, sample.value });
    }
    return points;
}

QString formatBytes(double bytes)
{
    return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeTraditionalFormat);
}

bool isPrivateIPv4(const QHostAddress& address)
{
    const auto ip = address.toIPv4Address();
    return (ip >> 24) == 10                     // 10.0.0.0/8
           || (ip >> 20) == ((172 << 4) | 1)    // 172.16.0.0/12
           || (ip >> 16) == ((192 << 8) | 168)  // 192.168.0.0/16
           || (ip >> 22) == ((100 << 2) | 1);   // 100.64.0.0/10, used by VPNs like Tailscale
}
}  // namespace

OverviewPage::OverviewPage(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);

    m_status = new QLabel(this);
    QFont statusFont = m_status->font();
    statusFont.setPointSizeF(statusFont.pointSizeF() * 1.3);
    statusFont.setBold(true);
    m_status->setFont(statusFont);
    layout->addWidget(m_status);
    m_software = new QLabel(this);
    m_software->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(m_software);

    // resource usage
    auto* tiles = new QHBoxLayout();
    m_cpu = new StatTile(tr("CPU"), this);
    m_memory = new StatTile(tr("Memory"), this);
    m_tps = new StatTile(tr("Ticks per second"), this);
    m_cpu->sparkline()->setFormatter([](double value) { return QString("%1 %").arg(QLocale().toString(value, 'f', 1)); });
    m_memory->sparkline()->setFormatter([](double value) { return formatBytes(value); });
    m_tps->sparkline()->setFormatter([](double value) { return tr("%1 TPS").arg(QLocale().toString(value, 'f', 1)); });
    for (auto* tile : { m_cpu, m_memory, m_tps }) {
        tile->setMinimumHeight(150);
        tile->sparkline()->setWindowSeconds(ServerMonitor::historySeconds);
        tiles->addWidget(tile, 1);
    }
    layout->addLayout(tiles);
    auto* window = new QLabel(tr("The last %1 minutes. Hover over a graph to see its values.").arg(ServerMonitor::historySeconds / 60), this);
    window->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(window);

    // how players get on the server
    auto* connectBox = new QGroupBox(tr("Connecting"), this);
    auto* grid = new QGridLayout(connectBox);
    grid->setColumnStretch(1, 1);

    grid->addWidget(new QLabel(tr("On your network:"), connectBox), 0, 0);
    m_localAddress = new QLabel(connectBox);
    m_localAddress->setTextInteractionFlags(Qt::TextSelectableByMouse);
    grid->addWidget(m_localAddress, 0, 1);
    m_copyLocal = new QPushButton(tr("Copy"), connectBox);
    m_copyLocal->setToolTip(tr("Copy the address players in your network connect to"));
    grid->addWidget(m_copyLocal, 0, 2);

    grid->addWidget(new QLabel(tr("Over the internet:"), connectBox), 1, 0);
    m_publicAddress = new QLabel(tr("Not looked up yet"), connectBox);
    m_publicAddress->setTextInteractionFlags(Qt::TextSelectableByMouse);
    grid->addWidget(m_publicAddress, 1, 1);
    auto* publicButtons = new QHBoxLayout();
    m_lookUpPublic = new QPushButton(tr("Look Up"), connectBox);
    m_lookUpPublic->setToolTip(tr("Ask ipify.org for the public address of your internet connection"));
    m_copyPublic = new QPushButton(tr("Copy"), connectBox);
    m_copyPublic->setToolTip(tr("Copy the address players on the internet connect to"));
    m_copyPublic->setEnabled(false);
    m_test = new QPushButton(tr("Test"), connectBox);
    m_test->setToolTip(tr("Ask mcsrvstat.us to connect to the server from the internet, to see whether players can reach it"));
    m_test->setEnabled(false);
    publicButtons->addWidget(m_lookUpPublic);
    publicButtons->addWidget(m_copyPublic);
    publicButtons->addWidget(m_test);
    grid->addLayout(publicButtons, 1, 2);

    m_testResult = new QLabel(connectBox);
    m_testResult->setWordWrap(true);
    m_testResult->hide();
    grid->addWidget(m_testResult, 2, 0, 1, 3);

    m_portHint = new QLabel(connectBox);
    m_portHint->setWordWrap(true);
    m_portHint->setForegroundRole(QPalette::PlaceholderText);
    grid->addWidget(m_portHint, 3, 0, 1, 3);
    layout->addWidget(connectBox);
    layout->addStretch(1);

    connect(m_copyLocal, &QPushButton::clicked, this, [this] { GuiUtil::setClipboardText(m_localAddress->property("address").toString()); });
    connect(m_copyPublic, &QPushButton::clicked, this, [this] { GuiUtil::setClipboardText(addressWithPort(m_publicIp)); });
    connect(m_lookUpPublic, &QPushButton::clicked, this, &OverviewPage::lookUpPublicAddress);
    connect(m_test, &QPushButton::clicked, this, &OverviewPage::testReachability);

    auto* monitor = m_instance->monitor();
    connect(monitor, &ServerMonitor::usageChanged, this, &OverviewPage::updateUsage);
    connect(monitor, &ServerMonitor::tpsChanged, this, &OverviewPage::updateTps);
    connect(m_instance, &ServerInstance::serverStateChanged, this, [this] {
        updateStatus();
        updateUsage();
        updateTps();
        m_test->setEnabled(!m_publicIp.isEmpty() && m_instance->serverState() == ServerInstance::ServerState::Running);
    });
    connect(m_instance, &ServerInstance::onlinePlayersChanged, this, &OverviewPage::updateStatus);
    connect(m_instance, &BaseInstance::propertiesChanged, this, [this] {
        updateAddresses();
        updateStatus();
    });

    // the uptime and the graphs move on with time
    m_clock.setInterval(1000);
    connect(&m_clock, &QTimer::timeout, this, [this] {
        updateStatus();
        for (auto* tile : { m_cpu, m_memory, m_tps }) {
            tile->sparkline()->update();
        }
    });

    updateAddresses();
    updateStatus();
    updateUsage();
    updateTps();
}

OverviewPage::~OverviewPage()
{
    // the window may close without switching to another page first
    if (isOpened) {
        m_instance->monitor()->watchTps(false);
    }
}

void OverviewPage::openedImpl()
{
    updateAddresses();
    updateStatus();
    updateUsage();
    updateTps();
    m_clock.start();
    m_instance->monitor()->watchTps(true);
}

void OverviewPage::closedImpl()
{
    m_clock.stop();
    m_instance->monitor()->watchTps(false);
}

QStringList OverviewPage::localAddresses()
{
    // virtual adapters of virtual machines and containers are not where players come from
    static const QStringList s_virtual = { "virtualbox", "vmware", "vethernet", "hyper-v", "wsl", "docker", "virbr", "veth", "br-", "bluetooth" };
    QStringList preferred;
    QStringList others;
    for (const auto& iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack) || iface.type() == QNetworkInterface::Virtual) {
            continue;
        }
        const auto name = (iface.humanReadableName() + " " + iface.name()).toLower();
        if (std::any_of(s_virtual.begin(), s_virtual.end(), [&](const QString& word) { return name.contains(word); })) {
            continue;
        }
        for (const auto& entry : iface.addressEntries()) {
            const auto ip = entry.ip();
            if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback() || ip.isLinkLocal()) {
                continue;
            }
            (isPrivateIPv4(ip) ? preferred : others).append(ip.toString());
        }
    }
    return preferred + others;
}

QString OverviewPage::addressWithPort(const QString& ip) const
{
    const int port = m_instance->serverPort();
    const auto host = ip.contains(':') ? QString("[%1]").arg(ip) : ip;
    if (port == m_instance->typeInfo().defaultPort) {
        return host;
    }
    if (m_instance->serverType() == Server::Type::Bedrock) {
        // Bedrock clients take the port in a field of its own
        return tr("%1, port %2").arg(host).arg(port);
    }
    return QString("%1:%2").arg(host).arg(port);
}

void OverviewPage::updateStatus()
{
    QStringList parts;
    parts << m_instance->serverStateString();
    const auto state = m_instance->serverState();
    if (state == ServerInstance::ServerState::Running) {
        const int players = static_cast<int>(m_instance->onlinePlayers().size());
        const int maxPlayers = property("maxPlayers").toInt();
        if (maxPlayers > 0) {
            parts << tr("%1 of %2 players online").arg(players).arg(maxPlayers);
        } else {
            parts << tr("%n player(s) online", "", players);
        }
    }
    if (state != ServerInstance::ServerState::Stopped && m_instance->startedAt().isValid()) {
        parts << tr("up %1").arg(Time::prettifyDuration(m_instance->startedAt().secsTo(QDateTime::currentDateTime())));
    }
    m_status->setText(parts.join(QStringLiteral(" · ")));
    m_software->setText(m_instance->softwareDescription());
}

void OverviewPage::updateUsage()
{
    auto* monitor = m_instance->monitor();
    const bool running = m_instance->isRunning();
    const auto emptyText = running ? tr("Measuring...") : tr("Not running");

    const int cores = qMax(1, QThread::idealThreadCount());
    if (monitor->cpuPercent() >= 0) {
        const auto cpu = monitor->cpuPercent();
        m_cpu->setValue(QString("%1 %").arg(QLocale().toString(cpu, 'f', cpu < 10 ? 1 : 0)), tr("of all %n core(s)", "", cores));
    } else {
        m_cpu->setValue(QStringLiteral("–"), tr("of all %n core(s)", "", cores));
    }
    m_cpu->sparkline()->setEmptyText(emptyText);
    m_cpu->sparkline()->setPoints(running ? toPoints(monitor->cpuHistory()) : QList<Sparkline::Point>(), 100);

    // Java servers can use their maximum heap plus some memory outside of it
    double maximum = 0;
    QString detail;
    if (Server::isJava(m_instance->serverType())) {
        const double maxHeap = m_instance->settings()->get("MaxMemAlloc").toDouble() * 1024 * 1024;
        maximum = maxHeap * 1.25;
        detail = tr("Java may use up to %1 for the server").arg(formatBytes(maxHeap));
    }
    for (const auto& sample : monitor->memoryHistory()) {
        maximum = qMax(maximum, sample.value * 1.1);
    }
    m_memory->setValue(monitor->memoryBytes() >= 0 ? formatBytes(static_cast<double>(monitor->memoryBytes())) : QStringLiteral("–"),
                       detail);
    m_memory->sparkline()->setEmptyText(emptyText);
    m_memory->sparkline()->setPoints(running ? toPoints(monitor->memoryHistory()) : QList<Sparkline::Point>(), maximum);
}

void OverviewPage::updateTps()
{
    auto* monitor = m_instance->monitor();
    m_tps->setNote({});
    if (monitor->tpsCommand().isEmpty()) {
        m_tps->setValue(QStringLiteral("–"), tr("%1 doesn't report it.").arg(m_instance->typeInfo().name));
        m_tps->sparkline()->setEmptyText(tr("Not available"));
        m_tps->sparkline()->setPoints({}, 20);
        return;
    }
    if (monitor->tpsUnsupported()) {
        m_tps->setValue(QStringLiteral("–"), tr("The server doesn't know the command \"%1\".").arg(monitor->tpsCommand()));
        m_tps->sparkline()->setEmptyText(tr("Not available"));
        m_tps->sparkline()->setPoints({}, 20);
        return;
    }
    const bool running = m_instance->serverState() == ServerInstance::ServerState::Running;
    const double target = monitor->targetTps();
    double maximum = target;
    for (const auto& sample : monitor->tpsHistory()) {
        maximum = qMax(maximum, sample.value);
    }
    if (!running || !monitor->hasTps()) {
        m_tps->setValue(QStringLiteral("–"), tr("Asked every 20 seconds while this page is open"));
        m_tps->sparkline()->setEmptyText(running ? tr("Measuring...") : tr("Not running"));
        m_tps->sparkline()->setPoints({}, maximum);
        return;
    }
    const auto tps = monitor->tps();
    const auto detail = monitor->mspt() >= 0 ? tr("%1 ms per tick").arg(QLocale().toString(monitor->mspt(), 'f', 1))
                                             : tr("of %1 per second").arg(QLocale().toString(target, 'f', 0));
    m_tps->setValue(QLocale().toString(tps, 'f', 1), detail);
    if (tps < target * 0.9) {
        m_tps->setNote(tr("The server can't keep up and is lagging."), QIcon::fromTheme("status-yellow"));
    }
    m_tps->sparkline()->setPoints(toPoints(monitor->tpsHistory()), maximum);
}

void OverviewPage::updateAddresses()
{
    Server::ServerProperties props;
    props.load(m_instance->serverPropertiesPath());
    setProperty("maxPlayers", m_instance->typeInfo().proxy ? -1 : props.intValue("max-players", -1));

    const auto bind = m_instance->typeInfo().proxy ? QString() : props.value("server-ip").trimmed();
    QString local;
    QStringList alternatives;
    if (!bind.isEmpty()) {
        local = bind;
    } else {
        auto addresses = localAddresses();
        if (!addresses.isEmpty()) {
            local = addresses.takeFirst();
            alternatives = addresses;
        }
    }
    if (local.isEmpty()) {
        m_localAddress->setText(tr("No network connection found"));
        m_localAddress->setProperty("address", QString());
        m_copyLocal->setEnabled(false);
    } else {
        auto text = addressWithPort(local);
        m_localAddress->setProperty("address", text);
        if (!alternatives.isEmpty()) {
            QStringList others;
            for (const auto& address : alternatives) {
                others << addressWithPort(address);
            }
            text += "  " + tr("(also %1)").arg(others.join(", "));
        }
        m_localAddress->setText(text);
        m_copyLocal->setEnabled(true);
    }

    const int port = m_instance->serverPort();
    QString hint;
    if (m_instance->serverType() == Server::Type::Bedrock) {
        hint = tr("Players outside your network need UDP port %1 forwarded to this computer in your router.").arg(port);
    } else {
        hint = tr("Players outside your network need TCP port %1 forwarded to this computer in your router.").arg(port);
    }
    hint += " " + tr("The firewall of this computer also has to let them through.");
    if (!bind.isEmpty()) {
        hint += " " + tr("The server only listens on %1 (server-ip in the server properties).").arg(bind);
    }
    m_portHint->setText(hint);
}

void OverviewPage::lookUpPublicAddress()
{
    if (m_job && m_job->isRunning()) {
        return;
    }
    auto [download, response] = Net::Download::makeByteArray(QUrl("https://api.ipify.org?format=json"));
    m_job.reset(new NetJob(tr("Look up public address"), APPLICATION->network()));
    m_job->addNetAction(download);
    m_lookUpPublic->setEnabled(false);
    m_publicAddress->setText(tr("Looking up..."));
    connect(m_job.get(), &Task::finished, this, [this, response] {
        m_lookUpPublic->setEnabled(true);
        const auto ip = QJsonDocument::fromJson(*response).object().value("ip").toString();
        if (!m_job->wasSuccessful() || QHostAddress(ip).isNull()) {
            m_publicAddress->setText(tr("Couldn't look it up: %1").arg(m_job->failReason()));
            return;
        }
        m_publicIp = ip;
        m_publicAddress->setText(addressWithPort(ip));
        m_copyPublic->setEnabled(true);
        m_test->setEnabled(m_instance->serverState() == ServerInstance::ServerState::Running);
    });
    m_job->start();
}

void OverviewPage::testReachability()
{
    if (m_publicIp.isEmpty() || (m_job && m_job->isRunning())) {
        return;
    }
    const auto host = m_publicIp.contains(':') ? QString("[%1]").arg(m_publicIp) : m_publicIp;
    const auto address = QString("%1:%2").arg(host).arg(m_instance->serverPort());
    const auto base = m_instance->serverType() == Server::Type::Bedrock ? QString("https://api.mcsrvstat.us/bedrock/3/")
                                                                         : QString("https://api.mcsrvstat.us/3/");
    auto [download, response] = Net::Download::makeByteArray(QUrl(base + address));
    m_job.reset(new NetJob(tr("Test the server"), APPLICATION->network()));
    m_job->addNetAction(download);
    m_test->setEnabled(false);
    m_testResult->show();
    m_testResult->setText(tr("Testing..."));
    connect(m_job.get(), &Task::finished, this, [this, response] {
        m_test->setEnabled(m_instance->serverState() == ServerInstance::ServerState::Running);
        if (!m_job->wasSuccessful()) {
            m_testResult->setText(tr("Couldn't test the server: %1").arg(m_job->failReason()));
            return;
        }
        const bool online = QJsonDocument::fromJson(*response).object().value("online").toBool();
        if (online) {
            m_testResult->setText(tr("✔ Players can reach the server from the internet."));
        } else {
            m_testResult->setText(tr("✘ The server can't be reached from the internet. Check the port forwarding in your router "
                                     "and the firewall. (mcsrvstat.us may take a minute to notice changes.)"));
        }
    });
    m_job->start();
}
