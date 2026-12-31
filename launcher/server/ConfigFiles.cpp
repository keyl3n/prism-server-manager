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

#include "ConfigFiles.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringDecoder>
#include <algorithm>

#include "FileSystem.h"

namespace Server {

namespace {

struct Text {
    Q_DECLARE_TR_FUNCTIONS(ConfigFiles)
};

const QSet<QString> s_extensions = { "yml", "yaml", "json", "json5", "toml", "properties", "conf", "cfg", "ini", "txt", "hocon", "lang" };

/// Files next to the server that it writes for itself, or that can make the computer run something
const QSet<QString> s_excluded = { "usercache.json", "usernamecache.json", "version_history.json", "user_jvm_args.txt", "eula.txt",
                                   "win_args.txt",   "unix_args.txt",      "fabric-server-launcher.properties" };

/// Folders with settings
bool isConfigFolder(const QString& first)
{
    return first == "plugins" || first == "config" || first == "defaultconfigs" || first == "mods";
}

QString revisionOf(const QByteArray& data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
}

struct Decoded {
    QString text;
    bool utf8 = true;
    bool bom = false;
    bool crlf = false;
};

std::optional<Decoded> decode(const QByteArray& data)
{
    if (data.contains('\0')) {
        return std::nullopt;
    }
    Decoded result;
    result.bom = data.startsWith("\xEF\xBB\xBF");
    const auto content = result.bom ? data.mid(3) : data;
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    result.text = utf8(content);
    if (utf8.hasError()) {
        // old .properties files and files saved by old editors
        result.utf8 = false;
        result.text = QString::fromLatin1(content);
    }
    result.crlf = result.text.contains("\r\n");
    return result;
}

void set(ConfigFiles::Problem* problem, ConfigFiles::Problem value)
{
    if (problem) {
        *problem = value;
    }
}

}  // namespace

ConfigFiles::Kind ConfigFiles::kindOf(const QString& path)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "yml" || suffix == "yaml") {
        return Kind::Yaml;
    }
    return suffix == "json" ? Kind::Json : Kind::Text;
}

bool ConfigFiles::isAllowed(const QString& path) const
{
    // colons would be drives or hidden streams of Windows, which also ignores dots and spaces at the end of names
    static const QRegularExpression s_forbidden(R"([\\:*?"<>|\x00-\x1f])");
    if (path.isEmpty() || path.startsWith('/') || path.contains(s_forbidden)) {
        return false;
    }
    const auto parts = path.split('/');
    for (const auto& part : parts) {
        // this includes "." and "..", and the folders where the manager and Paper keep their own files
        if (part.isEmpty() || part.startsWith('.') || part.endsWith('.') || part.endsWith(' ')) {
            return false;
        }
    }
    if (!s_extensions.contains(QFileInfo(parts.last()).suffix().toLower())) {
        return false;
    }
    if (parts.size() == 1) {
        return !s_excluded.contains(path.toLower());
    }
    return isConfigFolder(parts.first()) || (parts.size() > 2 && parts[0] == m_level && parts[1] == "serverconfig");
}

std::optional<QString> ConfigFiles::resolve(const QString& path) const
{
    if (!isAllowed(path)) {
        return std::nullopt;
    }
    const auto root = QFileInfo(m_root).canonicalFilePath();
    const auto file = QFileInfo(FS::PathCombine(m_root, path)).canonicalFilePath();
    // links may lead elsewhere
    if (root.isEmpty() || !file.startsWith(root + '/') || !isAllowed(file.mid(root.size() + 1))) {
        return std::nullopt;
    }
    return file;
}

QList<ConfigFiles::File> ConfigFiles::list() const
{
    constexpr int maxFiles = 5000;
    constexpr int maxDepth = 10;
    QList<File> files;
    const QDir root(m_root);

    const auto add = [this, &files, &root](const QFileInfo& info) {
        const auto path = root.relativeFilePath(info.absoluteFilePath());
        if (files.size() < maxFiles && resolve(path)) {
            files.append({ path, kindOf(path), info.size(), info.lastModified() });
        }
    };
    const std::function<void(const QString&, int)> addFolder = [&](const QString& folder, int depth) {
        const auto entries = QDir(folder).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
        for (const auto& entry : entries) {
            if (entry.isDir()) {
                // links could go in circles
                if (depth < maxDepth && !entry.isSymLink() && !entry.isJunction() && !entry.fileName().startsWith('.')) {
                    addFolder(entry.absoluteFilePath(), depth + 1);
                }
            } else {
                add(entry);
            }
        }
    };

    for (const auto& entry : root.entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase)) {
        add(entry);
    }
    for (const auto* folder : { "config", "defaultconfigs", "plugins", "mods" }) {
        addFolder(root.absoluteFilePath(folder), 1);
    }
    addFolder(root.absoluteFilePath(m_level + "/serverconfig"), 1);
    return files;
}

std::optional<ConfigFiles::Content> ConfigFiles::read(const QString& path, Problem* problem) const
{
    set(problem, Problem::None);
    const auto resolved = resolve(path);
    if (!resolved) {
        set(problem, isAllowed(path) && !QFileInfo::exists(FS::PathCombine(m_root, path)) ? Problem::NotFound : Problem::NotAllowed);
        return std::nullopt;
    }
    QFile file(*resolved);
    if (file.size() > maxSize) {
        set(problem, Problem::TooLarge);
        return std::nullopt;
    }
    if (!file.open(QFile::ReadOnly)) {
        set(problem, Problem::NotFound);
        return std::nullopt;
    }
    const auto data = file.readAll();
    auto decoded = decode(data);
    if (!decoded) {
        set(problem, Problem::NotText);
        return std::nullopt;
    }
    return Content{ decoded->text.replace("\r\n", "\n"), revisionOf(data) };
}

std::optional<QString> ConfigFiles::write(const QString& path, const QString& text, const QString& revision, Problem* problem) const
{
    set(problem, Problem::None);
    const auto resolved = resolve(path);
    if (!resolved) {
        set(problem, isAllowed(path) && !QFileInfo::exists(FS::PathCombine(m_root, path)) ? Problem::NotFound : Problem::NotAllowed);
        return std::nullopt;
    }
    Decoded old;
    {
        QFile file(*resolved);
        if (file.size() > maxSize || text.size() > maxSize) {
            set(problem, Problem::TooLarge);
            return std::nullopt;
        }
        if (!file.open(QFile::ReadOnly)) {
            set(problem, Problem::NotFound);
            return std::nullopt;
        }
        const auto data = file.readAll();
        if (!revision.isEmpty() && revisionOf(data) != revision) {
            set(problem, Problem::Changed);
            return std::nullopt;
        }
        if (auto decoded = decode(data)) {
            old = *decoded;
        }
    }

    // written the way it was: some plugins are picky about it, and so are people who compare versions
    auto content = text;
    content.replace("\r\n", "\n");
    if (old.crlf) {
        content.replace("\n", "\r\n");
    }
    const bool fitsLatin1 = std::ranges::all_of(content, [](QChar c) { return c.unicode() < 256; });
    auto data = old.utf8 || !fitsLatin1 ? content.toUtf8() : content.toLatin1();
    if (old.bom) {
        data.prepend("\xEF\xBB\xBF");
    }
    QSaveFile file(*resolved);
    if (!file.open(QSaveFile::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        set(problem, Problem::CantWrite);
        return std::nullopt;
    }
    return revisionOf(data);
}

QString ConfigFiles::describe(Problem problem, const QString& path)
{
    switch (problem) {
        case Problem::None:
            break;
        case Problem::NotAllowed:
            return Text::tr("%1 can't be edited here.").arg(path);
        case Problem::NotFound:
            return Text::tr("%1 doesn't exist anymore or can't be read.").arg(path);
        case Problem::TooLarge:
            return Text::tr("%1 is too large to be edited here.").arg(path);
        case Problem::NotText:
            return Text::tr("%1 isn't a text file.").arg(path);
        case Problem::Changed:
            return Text::tr("%1 was changed by something else since it was opened.").arg(path);
        case Problem::CantWrite:
            return Text::tr("%1 couldn't be written. Another program may have it open.").arg(path);
    }
    return {};
}

QString ConfigFiles::findMistake(Kind kind, const QString& text)
{
    if (kind == Kind::Yaml) {
        QString error;
        return Yaml::Document::parse(text, &error) ? QString() : error;
    }
    if (kind == Kind::Json) {
        QJsonParseError error;
        const auto data = text.toUtf8();
        QJsonDocument::fromJson(data, &error);
        if (error.error != QJsonParseError::NoError && !data.trimmed().isEmpty()) {
            const auto line = data.left(error.offset).count('\n') + 1;
            return Text::tr("Line %1: %2").arg(line).arg(error.errorString());
        }
    }
    return {};
}

// --- YAML as a tree -------------------------------------------------------------------------------------------------------

QJsonObject yamlToJson(const Yaml::NodePtr& node)
{
    if (!node || node->isNull()) {
        return { { "type", "null" }, { "text", "" } };
    }
    if (node->isMap()) {
        QJsonArray entries;
        for (const auto& key : node->keys()) {
            entries.append(QJsonObject{ { "key", key }, { "comment", node->comment(key) }, { "value", yamlToJson(node->get(key)) } });
        }
        return { { "type", "map" }, { "entries", entries } };
    }
    if (node->isList()) {
        QJsonArray items;
        for (int i = 0; i < node->size(); i++) {
            items.append(yamlToJson(node->item(i)));
        }
        return { { "type", "list" }, { "items", items } };
    }
    // quoted ones are text, whatever they look like
    const bool plain = node->style() == Yaml::Node::Style::Plain;
    if (plain && node->toBool()) {
        return { { "type", "bool" }, { "text", *node->toBool() ? "true" : "false" } };
    }
    return { { "type", plain && node->toDouble() ? "number" : "text" }, { "text", node->text() } };
}

Yaml::NodePtr yamlAt(const Yaml::NodePtr& root, const QStringList& path)
{
    auto node = root;
    for (const auto& part : path) {
        if (!node) {
            return nullptr;
        }
        if (node->isMap()) {
            node = node->get(part);
        } else if (node->isList()) {
            bool ok = false;
            const int index = part.toInt(&ok);
            node = ok && index >= 0 && index < node->size() ? node->item(index) : nullptr;
        } else {
            return nullptr;
        }
    }
    return node;
}

std::optional<YamlChange> YamlChange::fromJson(const QJsonObject& object)
{
    YamlChange change;
    const auto action = object["action"].toString();
    if (action == "add") {
        change.action = Action::Add;
    } else if (action == "remove") {
        change.action = Action::Remove;
    } else if (action != "set") {
        return std::nullopt;
    }
    for (const auto& part : object["path"].toArray()) {
        if (!part.isString()) {
            return std::nullopt;
        }
        change.path.append(part.toString());
    }
    change.text = object["text"].toString();
    return change;
}

bool YamlChange::apply(Yaml::Document& document) const
{
    const auto setScalar = [this](const Yaml::NodePtr& node, bool untyped) {
        static const QRegularExpression s_number(R"(^-?(0|[1-9]\d*)(\.\d+)?$)");
        const bool wasPlain = node->isScalar() && node->style() == Yaml::Node::Style::Plain;
        const bool typed = untyped || (wasPlain && (node->toBool() || node->toDouble()));
        if (typed && (text == "true" || text == "false")) {
            node->setBool(text == "true");
        } else if (typed && s_number.match(text).hasMatch()) {
            node->setNumber(text);
        } else {
            node->setText(text);
        }
    };

    if (action == Action::Remove) {
        if (path.isEmpty()) {
            return false;
        }
        const auto parent = yamlAt(document.root(), path.mid(0, path.size() - 1));
        if (!parent) {
            return false;
        }
        if (parent->isMap()) {
            return parent->remove(path.last());
        }
        bool ok = false;
        const int index = path.last().toInt(&ok);
        if (!parent->isList() || !ok || index < 0 || index >= parent->size()) {
            return false;
        }
        parent->removeItem(index);
        return true;
    }

    const auto node = yamlAt(document.root(), path);
    if (!node) {
        return false;
    }
    if (action == Action::Add) {
        if (!node->isList() && !node->isNull()) {
            return false;
        }
        // like the other items: a list of numbers gets another number
        const auto last = node->isList() && node->size() > 0 ? node->item(node->size() - 1) : nullptr;
        const bool untyped = last && last->isScalar() && last->style() == Yaml::Node::Style::Plain && (last->toBool() || last->toDouble());
        auto item = Yaml::Node::makeScalar(text, last && last->isScalar() ? last->style() : Yaml::Node::Style::DoubleQuoted);
        if (untyped) {
            setScalar(item, true);
        }
        node->appendItem(item);
        return true;
    }
    if (node->isMap() || node->isList()) {
        return false;
    }
    setScalar(node, node->isNull());
    return true;
}

}  // namespace Server
