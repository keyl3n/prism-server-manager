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

#include <QColor>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <array>
#include <functional>
#include <optional>

#include "server/Yaml.h"

class ServerInstance;

/**
 * TAB, the plugin (and mod) by NEZNAMY for the tab list, nametags, scoreboards, boss bars and more.
 *
 * Everything about it is set in its YAML files: config.yml, groups.yml, users.yml, animations.yml and
 * messages.yml. They are edited directly, which works while the server is stopped, and "/tab reload"
 * applies them while it runs. The other commands of TAB act on online players.
 */
namespace Server::TabPlugin {

enum class File { Config, Groups, Users, Animations, Messages };
const QList<File>& allFiles();
QString fileName(File file);

/// What groups and players can have: tabprefix, customtabname, tabsuffix, tagprefix and tagsuffix
const QStringList& properties();

/// The files of TAB in its folder, read for editing
class Files {
   public:
    void setFolder(const QString& folder);
    QString folder() const { return m_folder; }
    QString path(File file) const;

    /// Reads all files again, throwing away changes
    void load();
    /// Reads one file again, throwing away its changes
    void load(File file);

    bool exists(File file) const;
    /// The document of a file, or nullptr while its YAML has a mistake
    Yaml::Document* document(File file);
    Yaml::NodePtr root(File file);
    /// Why the file can't be read, empty if it can
    QString error(File file) const;
    /// The text the file gets when it is saved
    QString text(File file) const;
    /// Replaces a file's text, e.g. from a text editor. Returns false if the YAML has a mistake (see error()).
    bool setText(File file, const QString& text);

    bool isModified(File file) const;
    bool isModified() const;
    /// Whether the file changed on disk since it was read
    bool changedOnDisk(File file) const;
    /// What is on disk now
    QString diskText(File file) const;

    /// Writes the files that changed. Returns false and why if one couldn't be written.
    bool save(QString* error = nullptr);
    bool save(File file, QString* error = nullptr);

   private:
    struct State {
        std::optional<Yaml::Document> document;
        QString brokenText;  //!< the text while it can't be read
        QString error;
        QString loaded;  //!< the text when it was read or saved
        bool exists = false;
        QDateTime modified;
        qint64 size = -1;
    };
    State& state(File file) { return m_files[static_cast<int>(file)]; }
    const State& state(File file) const { return m_files[static_cast<int>(file)]; }
    void remember(File file);

    QString m_folder;
    std::array<State, 5> m_files;
};

// --- groups.yml and users.yml ------------------------------------------------------------------------------------------

/// Where values apply: everywhere, or in some worlds or on some servers of a proxy ("world1;world2", "lobby-*")
struct Scope {
    enum class Kind { Global, World, Server };
    Kind kind = Kind::Global;
    QString name;

    bool operator==(const Scope& other) const = default;
    /// "per-world" or "per-server"
    QString section() const;
    QString displayName() const;
};

/// The groups or players a file has values for: the ones everywhere first, then the ones only in some worlds or servers
QStringList holders(const Yaml::NodePtr& root);
/// Everywhere, and the worlds and servers a group or player has values in
QList<Scope> scopes(const Yaml::NodePtr& root, const QString& holder);
/// All worlds or servers of the file
QStringList scopeNames(const Yaml::NodePtr& root, Scope::Kind kind);
/// The values of a group or player in a scope; nullptr if it has none there
Yaml::NodePtr holderNode(const Yaml::NodePtr& root, const QString& holder, const Scope& scope);
/// A property, or nothing if it isn't set (which is different from being set to "")
std::optional<QString> property(const Yaml::NodePtr& root, const QString& holder, const Scope& scope, const QString& property);
void setProperty(const Yaml::NodePtr& root,
                 const QString& holder,
                 const Scope& scope,
                 const QString& property,
                 const std::optional<QString>& value);
void addScope(const Yaml::NodePtr& root, const QString& holder, const Scope& scope);
void removeScope(const Yaml::NodePtr& root, const QString& holder, const Scope& scope);
void addHolder(const Yaml::NodePtr& root, const QString& holder);
/// Removes a group or player everywhere
void removeHolder(const Yaml::NodePtr& root, const QString& holder);
/// Renames a group or player everywhere. False if the new name is taken.
bool renameHolder(const Yaml::NodePtr& root, const QString& from, const QString& to);

// --- text --------------------------------------------------------------------------------------------------------------

/// A piece of text in one look
struct TextRun {
    QString text;
    /// for gradients, the color of this part of it
    std::optional<QColor> color;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    bool obfuscated = false;
    /// the parts of one gradient share a number; 0 outside of gradients
    int gradient = 0;
    std::optional<QColor> gradientFrom;
    std::optional<QColor> gradientTo;
};

/// A color of the & codes
struct LegacyColor {
    QChar code;
    QString name;
    QColor color;
};
/// The sixteen colors of &0 to &f
const QList<LegacyColor>& legacyColors();
/// The color of a character of a gradient, the way TAB colors them
QColor gradientColor(const QList<QColor>& stops, qsizetype index, qsizetype count);

/**
 * How Minecraft shows text written for TAB: & and § codes, the hex colors TAB knows (&#RRGGBB, #RRGGBB,
 * {#RRGGBB}, #<RRGGBB>, &x&R&R&G&G&B&B), its gradients (<#RRGGBB>text</#RRGGBB>, {#RRGGBB>}text{#RRGGBB<},
 * <$#RRGGBB>text<$#RRGGBB>, <gradient:#RRGGBB>text</gradient:#RRGGBB>) and the common MiniMessage tags.
 * Placeholders stay as they are.
 */
QList<TextRun> format(const QString& text);
/// The text without any codes
QString plainText(const QString& text);
/**
 * Text for TAB that looks like the runs: & codes for the sixteen colors and the styles, &#RRGGBB for other
 * colors and <#RRGGBB>text</#RRGGBB> for gradients. format() reads it back as the same runs.
 */
QString toCode(const QList<TextRun>& runs);
/// The same for runs that look the same, however they were written
QString lookKey(const QList<TextRun>& runs);
/// The text as HTML in its colors, for drawing on a dark background
QString toHtml(const QString& text);
/// Puts the first frame of animations in place of %animation:name%
QString withAnimations(QString text, const std::function<QString(const QString& name)>& firstFrame);

// --- players -----------------------------------------------------------------------------------------------------------

struct KnownPlayer {
    QString name;
    QString uuid;
};
/// The players in the usercache.json of a server folder
QList<KnownPlayer> knownPlayers(const QString& serverFolder);

// --- the plugin --------------------------------------------------------------------------------------------------------

/**
 * Finds TAB among the plugins or mods of a server, knows where its files are, and sends it commands.
 * The answers TAB prints to the console are collected for a few seconds after each command.
 */
class Manager : public QObject {
    Q_OBJECT
   public:
    explicit Manager(ServerInstance* instance);

    /// true if the TAB plugin or mod is installed
    bool isInstalled() const;
    /// the version of the installed TAB, if it says
    QString version() const;
    QString jarPath() const;
    /// Where TAB keeps its files: plugins/TAB, plugins/tab on Velocity or config/tab for mods (even before they exist)
    QString dataFolder() const;
    /// Whether TAB has written its config.yml yet
    bool hasFiles() const;
    /// Writes the files TAB comes with that are missing, to set it up before the server first runs it
    bool createDefaultFiles(QString* error = nullptr) const;
    /// The text of a file TAB comes with
    QString defaultFile(File file) const;

    /// true on proxies (Velocity), where some features and the "btab" command are
    bool isProxy() const;
    /// "tab", or "btab" on proxies
    QString command() const;
    /// true while the server runs, so commands work
    bool isLive() const;

    /// Sends TAB commands (without "tab"). Returns false if the server isn't running.
    bool run(const QStringList& commands);
    /// What TAB answered to the last commands
    QStringList replies() const { return m_replies; }

    /// Looks at a line of server output for TAB's answers. Lines are never hidden.
    void consumeLine(const QString& line);

    /// TAB's answer in a line of console output, or nothing if the line isn't from TAB
    static std::optional<QString> replyIn(const QString& line);

   signals:
    void repliesChanged();

   private:
    struct Jar {
        QString path;
        QDateTime modified;
        qint64 size = -1;
        bool isTab = false;
        QString version;
    };
    std::optional<Jar> findJar() const;

    ServerInstance* m_instance;
    mutable QHash<QString, Jar> m_jars;
    QStringList m_replies;
    QTimer m_replyWindow;
};

}  // namespace Server::TabPlugin
