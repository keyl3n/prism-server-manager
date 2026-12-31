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

#include "web/Routes.h"

#include <QDir>
#include <QJsonArray>
#include <QThread>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceCopyTask.h"
#include "InstanceList.h"
#include "icons/IconList.h"
#include "net/Download.h"
#include "server/CrashAnalyzer.h"
#include "server/NetworkAddresses.h"
#include "server/ServerMonitor.h"
#include "server/ServerBackups.h"
#include "server/ServerProperties.h"
#include "settings/SettingsObject.h"

namespace Web {

namespace {

/// Pairs of the seconds since a sample was taken and its value
QJsonArray history(const QList<ServerMonitor::Sample>& samples)
{
    const auto now = QDateTime::currentDateTime();
    QJsonArray array;
    for (const auto& sample : samples) {
        array.append(QJsonArray{ static_cast<double>(sample.time.msecsTo(now)) / 1000.0, sample.value });
    }
    return array;
}

QJsonObject describeCrash(const Server::Crash& crash, const Call& call)
{
    QJsonArray findings;
    for (const auto& finding : crash.findings) {
        findings.append(QJsonObject{ { "title", call.shown(finding.title) },
                                     { "explanation", call.shown(finding.explanation) },
                                     { "advice", call.shown(finding.advice) },
                                     { "evidence", call.shown(finding.evidence) },
                                     { "page", finding.page },
                                     { "certain", finding.certain } });
    }
    return { { "time", crash.time.toString(Qt::ISODate) },
             { "duringStart", crash.duringStart },
             { "reason", call.shown(crash.reason) },
             { "summary", call.shown(crash.summary()) },
             { "report", !crash.reportPath.isEmpty() },
             { "findings", findings } };
}

QJsonObject describeOverview(ServerInstance* server, const Call& call)
{
    auto* monitor = server->monitor();
    const auto& info = server->typeInfo();
    Server::ServerProperties properties;
    if (!info.proxy) {
        properties.load(server->serverPropertiesPath());
    }
    const auto bind = info.proxy ? QString() : properties.value("server-ip").trimmed();
    QJsonArray addresses;
    for (const auto& ip : bind.isEmpty() ? Server::localAddresses() : QStringList{ bind }) {
        addresses.append(Server::playerAddress(*server, ip));
    }
    const bool running = server->serverState() == ServerInstance::ServerState::Running;
    QJsonObject object{
        { "stateText", server->serverStateString() },
        { "software", server->softwareDescription() },
        { "players", server->onlinePlayers().size() },
        { "maxPlayers", info.proxy ? -1 : properties.intValue("max-players", -1) },
        { "uptime", server->isRunning() && server->startedAt().isValid() ? server->startedAt().secsTo(QDateTime::currentDateTime()) : -1 },
        { "window", ServerMonitor::historySeconds },
        { "cores", qMax(1, QThread::idealThreadCount()) },
        { "cpu", history(monitor->cpuHistory()) },
        { "memory", history(monitor->memoryHistory()) },
        { "maxHeap", Server::isJava(server->serverType()) ? server->settings()->get("MaxMemAlloc").toDouble() * 1024 * 1024 : 0 },
        { "tpsCommand", monitor->tpsCommand() },
        { "tpsUnsupported", monitor->tpsUnsupported() },
        { "tps", running ? history(monitor->tpsHistory()) : QJsonArray() },
        { "mspt", monitor->mspt() },
        { "targetTps", monitor->targetTps() },
        { "addresses", addresses },
        { "bind", bind },
        { "port", server->serverPort() },
        { "udp", server->serverType() == Server::Type::Bedrock },
    };
    if (const auto* crash = server->lastCrash()) {
        object["crash"] = describeCrash(*crash, call);
    }
    return object;
}

/// Asks one of the services the overview page of the app uses, too
void ask(const CallPtr& call, const QUrl& url, const QString& name, std::function<void(const QJsonObject&)> answer)
{
    auto [download, response] = Net::Download::makeByteArray(url);
    NetJob::Ptr job(new NetJob(name, APPLICATION->network()));
    job->setAskRetry(false);
    job->addNetAction(download);
    // the connection keeps the job alive until it is done
    QObject::connect(job.get(), &Task::finished, job.get(), [job, call, response, answer = std::move(answer)] {
        if (!job->wasSuccessful()) {
            call->fail(502, job->failReason());
        } else {
            answer(QJsonDocument::fromJson(*response).object());
        }
        job->disconnect();
        QMetaObject::invokeMethod(APPLICATION, [job] {}, Qt::QueuedConnection);
    });
    job->start();
}

}  // namespace

void addServerRoutes(Router& router, Services& services)
{
    router.get("/api/servers/:server/overview", [&services](const CallPtr& call) {
        services.watches.watchTps(call->server);
        call->ok(describeOverview(call->server, *call));
    });

    router.get("/api/servers/:server/crash-report", [](const CallPtr& call) {
        const auto* crash = call->server->lastCrash();
        QFile file(crash ? crash->reportPath : QString());
        if (!crash || crash->reportPath.isEmpty() || !file.open(QFile::ReadOnly)) {
            call->fail(404, tr("There is no crash report."));
            return;
        }
        constexpr qint64 maxReport = 4 * 1024 * 1024;
        call->ok({ { "name", QFileInfo(file).fileName() }, { "text", call->shownText(QString::fromUtf8(file.read(maxReport))) } });
    });

    // --- running it ---

    router.post("/api/servers/:server/start", [&services](const CallPtr& call) {
        auto* server = call->server.data();
        // the app shows a dialog in front of everything while it works, the browser can't
        if (services.jobs.isBusy(server->id()) || server->backups()->isBusy()) {
            call->fail(409, tr("Something else is being done with this server. Wait until it is finished."));
            return;
        }
        if (call->body["acceptEula"].toBool() && server->needsEula() && !server->eulaAccepted() && !server->acceptEula()) {
            call->fail(500, tr("The file eula.txt couldn't be written."));
            return;
        }
        if (const auto problem = APPLICATION->launchUnattended(server); !problem.isEmpty()) {
            call->fail(409, problem);
            return;
        }
        call->ok();
    });
    router.post("/api/servers/:server/stop", [](const CallPtr& call) {
        if (APPLICATION->stop(call->server)) {
            call->ok();
        } else {
            call->fail(409, tr("The server isn't running."));
        }
    });
    router.post("/api/servers/:server/restart", [](const CallPtr& call) {
        if (call->server->isRunning() && APPLICATION->restart(call->server, true)) {
            call->ok();
        } else {
            call->fail(409, tr("The server isn't running."));
        }
    });
    router.post("/api/servers/:server/kill", [](const CallPtr& call) {
        if (APPLICATION->killUnattended(call->server)) {
            call->ok();
        } else {
            call->fail(409, tr("The server can't be killed right now."));
        }
    });

    // --- the toolbar of the main window ---

    router.post("/api/servers/:server/edit", [](const CallPtr& call) {
        auto* server = call->server.data();
        const auto& body = call->body;
        if (body.contains("name")) {
            const auto name = body["name"].toString().simplified().left(128);
            if (name.isEmpty()) {
                call->fail(400, tr("The server needs a name."));
                return;
            }
            server->setName(name);
        }
        if (body.contains("icon")) {
            if (!APPLICATION->icons()->icon(body["icon"].toString())) {
                call->fail(400, tr("There is no such icon."));
                return;
            }
            server->setIconKey(body["icon"].toString());
        }
        if (body.contains("group")) {
            APPLICATION->instances()->setInstanceGroup(server->id(), body["group"].toString().simplified().left(128));
        }
        call->ok();
    });

    router.post("/api/servers/:server/copy", [&services](const CallPtr& call) {
        const auto name = call->body["name"].toString().simplified().left(128);
        if (name.isEmpty()) {
            call->fail(400, tr("The copy needs a name."));
            return;
        }
        if (call->server->isRunning()) {
            call->fail(409, tr("Stop the server before you copy it."));
            return;
        }
        InstanceCopyPrefs preferences;
        preferences.enableCopySaves(call->body["worlds"].toBool(true));
        preferences.enableKeepPlaytime(false);
        auto* copy = new InstanceCopyTask(call->server, preferences);
        copy->setName(name);
        copy->setGroup(APPLICATION->instances()->getInstanceGroup(call->server->id()));
        copy->setIcon(call->server->iconKey());
        auto steps = std::make_unique<Steps>();
        steps->add([task = addServer(*call, services.panel, copy)](QString&) { return task; });
        services.jobs.run(call, tr("Copying %1").arg(call->server->name()), std::move(steps));
    });
    router.addsServer();

    router.post("/api/servers/:server/delete", [&services](const CallPtr& call) {
        const auto id = call->server->id();
        if (call->server->isRunning() || services.jobs.isBusy(id) || call->server->backups()->isBusy()) {
            call->fail(409, tr("The selected server is currently running and cannot be deleted. Please stop the server before attempting to "
                               "delete it."));
            return;
        }
        // names are easy to mix up, so the browser has to say which one it means
        if (call->body["name"].toString() != call->server->name()) {
            call->fail(409, tr("The server has another name by now. Reload the page and try again."));
            return;
        }
        if (!APPLICATION->instances()->trashInstance(id) && !APPLICATION->instances()->deleteInstance(id)) {
            call->fail(500, tr("Some of the server's files could not be deleted, probably because another program is using them."));
            return;
        }
        call->ok();
    });
    router.deletesServer();

    // --- reaching it from the internet ---

    router.post("/api/servers/:server/public-address", [](const CallPtr& call) {
        ask(call, QUrl("https://api.ipify.org?format=json"), "Look up public address", [call](const QJsonObject& answer) {
            const auto ip = answer["ip"].toString();
            if (QHostAddress(ip).isNull() || !call->server) {
                call->fail(502, tr("The address couldn't be looked up."));
                return;
            }
            call->ok({ { "ip", ip }, { "address", Server::playerAddress(*call->server, ip) } });
        });
    });
    router.post("/api/servers/:server/test", [](const CallPtr& call) {
        const QHostAddress ip(call->body["ip"].toString());
        if (ip.isNull()) {
            call->fail(400, tr("Look up the address first."));
            return;
        }
        const auto host = ip.protocol() == QAbstractSocket::IPv6Protocol ? QString("[%1]").arg(ip.toString()) : ip.toString();
        const auto base = call->server->serverType() == Server::Type::Bedrock ? QString("https://api.mcsrvstat.us/bedrock/3/")
                                                                              : QString("https://api.mcsrvstat.us/3/");
        ask(call, QUrl(base + QString("%1:%2").arg(host).arg(call->server->serverPort())), "Test the server",
            [call](const QJsonObject& answer) { call->ok({ { "online", answer["online"].toBool() } }); });
    });
}

}  // namespace Web
