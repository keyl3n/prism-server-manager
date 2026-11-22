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

#include "LuckPerms.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "FileSystem.h"
#include "GZip.h"
#include "server/ServerInstance.h"

namespace Server::LuckPerms {

namespace {
const QString s_exportName = "prism-server-manager-export";
constexpr int s_refreshMs = 30 * 1000;

/// Splits a node key at its dots, the way LuckPerms escapes them ("\." is a dot inside a part)
QStringList splitKey(const QString& key, int parts)
{
    QStringList result;
    QString current;
    for (qsizetype i = 0; i < key.size(); i++) {
        const QChar c = key[i];
        if (c == '\\' && i + 1 < key.size()) {
            current += key[++i];
            continue;
        }
        if (c == '.' && result.size() < parts - 1) {
            result << current;
            current.clear();
            continue;
        }
        current += c;
    }
    result << current;
    return result;
}

Node parseNode(const QJsonObject& object)
{
    Node node;
    node.type = object.value("type").toString();
    node.key = object.value("key").toString();
    node.value = object.value("value").toBool(true);
    node.expiry = object.value("expiry").toInteger();
    const auto context = object.value("context").toObject();
    for (auto it = context.begin(); it != context.end(); ++it) {
        if (it.value().isArray()) {
            for (const auto& value : it.value().toArray()) {
                node.context.append({ it.key(), value.toString() });
            }
        } else {
            node.context.append({ it.key(), it.value().toString() });
        }
    }
    // older exports have no type
    if (node.type.isEmpty()) {
        if (node.key.startsWith("group.")) {
            node.type = "inheritance";
        } else if (node.key.startsWith("prefix.")) {
            node.type = "prefix";
        } else if (node.key.startsWith("suffix.")) {
            node.type = "suffix";
        } else if (node.key.startsWith("meta.")) {
            node.type = "meta";
        } else if (node.key.startsWith("weight.")) {
            node.type = "weight";
        } else if (node.key.startsWith("displayname.")) {
            node.type = "display_name";
        } else {
            node.type = "permission";
        }
    }
    return node;
}

QList<Node> parseNodes(const QJsonValue& value)
{
    QList<Node> nodes;
    for (const auto& entry : value.toArray()) {
        nodes.append(parseNode(entry.toObject()));
    }
    return nodes;
}
}  // namespace

QStringList Node::contextArguments() const
{
    QStringList arguments;
    for (const auto& [key, value] : context) {
        arguments << argument(key + "=" + value);
    }
    return arguments;
}

QString Node::contextText() const
{
    QStringList parts;
    for (const auto& [key, value] : context) {
        parts << key + "=" + value;
    }
    return parts.join(", ");
}

QString Node::group() const
{
    return type == "inheritance" ? splitKey(key, 2).value(1) : QString();
}

int Node::priority() const
{
    return splitKey(key, 3).value(1).toInt();
}

QString Node::text() const
{
    return splitKey(key, 3).value(2);
}

QString Node::metaKey() const
{
    return splitKey(key, 3).value(1);
}

QString Node::metaValue() const
{
    return splitKey(key, 3).value(2);
}

QList<Node> Holder::parents() const
{
    QList<Node> result;
    for (const auto& node : nodes) {
        if (node.type == "inheritance") {
            result.append(node);
        }
    }
    return result;
}

QList<Node> Holder::permissions() const
{
    QList<Node> result;
    for (const auto& node : nodes) {
        if (node.type == "permission" || node.type == "regex_permission") {
            result.append(node);
        }
    }
    std::sort(result.begin(), result.end(), [](const Node& a, const Node& b) { return a.key < b.key; });
    return result;
}

QList<Node> Holder::chatMeta() const
{
    QList<Node> result;
    for (const auto& node : nodes) {
        if (node.type == "prefix" || node.type == "suffix" || node.type == "meta") {
            result.append(node);
        }
    }
    return result;
}

int Group::weight() const
{
    for (const auto& node : nodes) {
        if (node.type == "weight" && node.context.isEmpty()) {
            return splitKey(node.key, 2).value(1).toInt();
        }
    }
    return 0;
}

QString Group::displayName() const
{
    for (const auto& node : nodes) {
        if (node.type == "display_name" && node.context.isEmpty()) {
            return splitKey(node.key, 2).value(1);
        }
    }
    return {};
}

std::optional<Data> Data::parse(const QByteArray& json, QString* error)
{
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = parseError.errorString();
        }
        return std::nullopt;
    }
    const auto root = document.object();
    Data data;
    data.generatedAt = QDateTime::fromString(root.value("metadata").toObject().value("generatedAt").toString(), "yyyy-MM-dd HH:mm:ss t");

    const auto groups = root.value("groups").toObject();
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        Group group;
        group.name = it.key();
        group.nodes = parseNodes(it.value().toObject().value("nodes"));
        data.groups.append(group);
    }
    std::sort(data.groups.begin(), data.groups.end(), [](const Group& a, const Group& b) {
        return a.weight() != b.weight() ? a.weight() > b.weight() : a.name < b.name;
    });

    const auto users = root.value("users").toObject();
    for (auto it = users.begin(); it != users.end(); ++it) {
        const auto object = it.value().toObject();
        User user;
        user.uuid = it.key();
        user.username = object.value("username").toString();
        user.primaryGroup = object.value("primaryGroup").toString();
        user.nodes = parseNodes(object.value("nodes"));
        data.users.append(user);
    }
    std::sort(data.users.begin(), data.users.end(),
              [](const User& a, const User& b) { return a.identifier().compare(b.identifier(), Qt::CaseInsensitive) < 0; });

    const auto tracks = root.value("tracks").toObject();
    for (auto it = tracks.begin(); it != tracks.end(); ++it) {
        Track track;
        track.name = it.key();
        for (const auto& group : it.value().toObject().value("groups").toArray()) {
            track.groups << group.toString();
        }
        data.tracks.append(track);
    }
    return data;
}

std::optional<Data> Data::load(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return std::nullopt;
    }
    QByteArray json;
    if (!GZip::unzip(file.readAll(), json)) {
        if (error) {
            *error = QObject::tr("The export is not compressed with gzip.");
        }
        return std::nullopt;
    }
    return parse(json, error);
}

const Group* Data::group(const QString& name) const
{
    for (const auto& group : groups) {
        if (group.name.compare(name, Qt::CaseInsensitive) == 0) {
            return &group;
        }
    }
    return nullptr;
}

const User* Data::user(const QString& uuid) const
{
    for (const auto& user : users) {
        if (user.uuid == uuid) {
            return &user;
        }
    }
    return nullptr;
}

const Track* Data::track(const QString& name) const
{
    for (const auto& track : tracks) {
        if (track.name.compare(name, Qt::CaseInsensitive) == 0) {
            return &track;
        }
    }
    return nullptr;
}

QString argument(const QString& text)
{
    if (!text.contains(' ') && !text.isEmpty()) {
        return text;
    }
    auto escaped = text;
    escaped.replace('"', "\\\"");
    return "\"" + escaped + "\"";
}

Manager::Manager(ServerInstance* instance) : QObject(instance), m_instance(instance)
{
    m_autoRefresh.setInterval(s_refreshMs);
    connect(&m_autoRefresh, &QTimer::timeout, this, &Manager::refresh);
    m_exportTimeout.setSingleShot(true);
    m_exportTimeout.setInterval(60 * 1000);
    connect(&m_exportTimeout, &QTimer::timeout, this, [this] { failExport(tr("LuckPerms didn't finish the export within a minute.")); });
    // changes come in bursts; refresh once they are done
    m_afterChange.setSingleShot(true);
    m_afterChange.setInterval(1500);
    connect(&m_afterChange, &QTimer::timeout, this, &Manager::refresh);
    m_replyWindow.setSingleShot(true);
    m_replyWindow.setInterval(3000);
    connect(instance, &ServerInstance::serverStateChanged, this, &Manager::serverStateChanged);
}

bool Manager::isInstalled() const
{
    for (const auto& file : QDir(m_instance->modsRoot()).entryInfoList({ "*.jar" }, QDir::Files)) {
        if (file.fileName().contains("luckperms", Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

QString Manager::command() const
{
    return m_instance->serverType() == Server::Type::Velocity ? "lpv" : "lp";
}

bool Manager::isLive() const
{
    return m_instance->serverState() == ServerInstance::ServerState::Running;
}

QStringList Manager::dataFolders() const
{
    QStringList folders;
    const auto root = m_instance->gameRoot();
    for (const auto& folder : { "plugins/LuckPerms", "plugins/luckperms", "config/luckperms" }) {
        const auto path = FS::PathCombine(root, folder);
        if (QDir(path).exists() && !folders.contains(QDir(path).canonicalPath())) {
            folders << path;
        }
    }
    return folders;
}

void Manager::watch(bool watch)
{
    m_watchers = qMax(0, m_watchers + (watch ? 1 : -1));
    if (m_watchers == 0) {
        m_autoRefresh.stop();
        return;
    }
    if (!m_autoRefresh.isActive()) {
        m_autoRefresh.start();
        refresh();
    }
}

void Manager::refresh()
{
    if (!isLive()) {
        loadLastExport();
        emit changed();
        return;
    }
    if (!m_exporting) {
        startExport();
    }
}

void Manager::startExport()
{
    // the export won't overwrite a file
    for (const auto& folder : dataFolders()) {
        QFile::remove(FS::PathCombine(folder, s_exportName + ".json.gz"));
    }
    if (!m_exportPath.isEmpty()) {
        QFile::remove(m_exportPath);
    }
    m_retried = false;
    if (!m_instance->sendCommand(command() + " export " + s_exportName)) {
        return;
    }
    m_exporting = true;
    m_exportTimeout.start();
    emit changed();
}

void Manager::finishExport(const QString& path)
{
    m_exporting = false;
    m_exportTimeout.stop();
    m_exportPath = path;
    QString error;
    if (auto data = Data::load(path, &error)) {
        m_data = std::move(data);
        m_updated = QDateTime::currentDateTime();
        m_error.clear();
    } else {
        m_error = tr("Couldn't read the export: %1").arg(error);
    }
    emit changed();
}

void Manager::failExport(const QString& error)
{
    m_exporting = false;
    m_exportTimeout.stop();
    m_error = error;
    emit changed();
}

void Manager::loadLastExport()
{
    QStringList candidates;
    if (!m_exportPath.isEmpty()) {
        candidates << m_exportPath;
    }
    for (const auto& folder : dataFolders()) {
        candidates << FS::PathCombine(folder, s_exportName + ".json.gz");
    }
    for (const auto& path : candidates) {
        QFileInfo file(path);
        if (!file.exists()) {
            continue;
        }
        // only read it again when it changed
        if (m_data && m_updated.isValid() && file.lastModified() <= m_updated) {
            return;
        }
        if (auto data = Data::load(path)) {
            m_data = std::move(data);
            m_updated = file.lastModified();
            m_exportPath = path;
        }
        return;
    }
}

bool Manager::run(const QStringList& commands)
{
    if (!isLive()) {
        return false;
    }
    m_replies.clear();
    for (const auto& text : commands) {
        if (!m_instance->sendCommand(command() + " " + text)) {
            return false;
        }
    }
    m_replyWindow.start();
    m_afterChange.start();
    emit repliesChanged();
    return true;
}

bool Manager::consumeLine(const QString& line)
{
    const auto marker = line.indexOf("[LP] ");
    if (marker < 0) {
        return false;
    }
    const auto message = line.mid(marker + 5).trimmed();
    if (m_exporting) {
        if (message.startsWith("EXPORT >")) {
            return true;
        }
        if (message.startsWith("Successfully exported to ")) {
            auto path = message.mid(QString("Successfully exported to ").size()).trimmed();
            if (path.endsWith('.')) {
                path.chop(1);
            }
            finishExport(path);
            return true;
        }
        if (message.startsWith("Error: File ") && message.contains(" already exists")) {
            // someone made a file of that name; it is ours to replace
            auto path = message.mid(QString("Error: File ").size());
            path = path.left(path.indexOf(" already exists"));
            QFile::remove(path);
            if (!m_retried) {
                m_retried = true;
                m_instance->sendCommand(command() + " export " + s_exportName);
            } else {
                failExport(message);
            }
            return true;
        }
    }
    if (m_replyWindow.isActive()) {
        m_replies << message;
        emit repliesChanged();
    }
    return false;
}

void Manager::serverStateChanged()
{
    const auto state = m_instance->serverState();
    if (state == ServerInstance::ServerState::Running && m_watchers > 0) {
        refresh();
    } else if (state == ServerInstance::ServerState::Stopped || state == ServerInstance::ServerState::Stopping) {
        m_exporting = false;
        m_exportTimeout.stop();
    }
    emit changed();
}

}  // namespace Server::LuckPerms
