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

#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

#include "Yaml.h"

namespace Server {

/**
 * The configuration files of a server and its plugins or mods, for editing them.
 *
 * Paths are relative to the folder of the server and use slashes. Only files that hold settings can be opened: nothing
 * outside of the folder, and nothing that tells the computer to run a program, because the web panel lets people edit them
 * who may not do that.
 */
class ConfigFiles {
    Q_GADGET
   public:
    enum class Kind { Yaml, Json, Text };

    struct File {
        QString path;
        Kind kind = Kind::Text;
        qint64 size = 0;
        QDateTime changed;
    };
    struct Content {
        QString text;
        /// changes with the content, to notice when somebody else saved the file in the meantime
        QString revision;
    };
    enum class Problem { None, NotAllowed, NotFound, TooLarge, NotText, Changed, CantWrite };

    static constexpr qint64 maxSize = 4 * 1024 * 1024;

    /// The name of the world folder is needed for the configs that some mods keep in there
    explicit ConfigFiles(QString gameRoot, QString levelName = "world") : m_root(std::move(gameRoot)), m_level(std::move(levelName)) {}

    QList<File> list() const;
    std::optional<Content> read(const QString& path, Problem* problem = nullptr) const;
    /// Writes the file if it still has the revision, and returns the new one. An empty revision overwrites everything.
    std::optional<QString> write(const QString& path, const QString& text, const QString& revision, Problem* problem = nullptr) const;

    static Kind kindOf(const QString& path);
    /// What went wrong, in words
    static QString describe(Problem problem, const QString& path);
    /// The first mistake in the text of a file with its line, or nothing. Only for YAML and JSON.
    static QString findMistake(Kind kind, const QString& text);

    /// The full path of a file that may be edited
    std::optional<QString> resolve(const QString& path) const;

   private:
    bool isAllowed(const QString& path) const;

    QString m_root;
    QString m_level;
};

/// YAML as a tree for the editors: {"type": "map", "entries": [{"key", "comment", "value"}]}, {"type": "list", "items": [...]},
/// {"type": "bool" | "number" | "text" | "null", "text"}
QJsonObject yamlToJson(const Yaml::NodePtr& node);

/// One change of an editor
struct YamlChange {
    enum class Action { Set, Add, Remove };
    Action action = Action::Set;
    /// keys of maps and indexes of lists
    QStringList path;
    /// The new value for Set, or the new item of the list for Add. "true", "12" and such are written without quotes if the value
    /// was one of them before, or if there was none.
    QString text;

    static std::optional<YamlChange> fromJson(const QJsonObject& object);
    /// False if there is nothing at the path
    bool apply(Yaml::Document& document) const;
};

/// The node at a path of keys and indexes
Yaml::NodePtr yamlAt(const Yaml::NodePtr& root, const QStringList& path);

}  // namespace Server
