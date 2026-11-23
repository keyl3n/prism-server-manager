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

#include "TabPlugin.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>

#include "FileSystem.h"
#include "archive/ArchiveReader.h"
#include "server/ServerInstance.h"
#include "server/ServerType.h"

namespace Server::TabPlugin {

const QList<File>& allFiles()
{
    static const QList<File> s_files{ File::Config, File::Groups, File::Users, File::Animations, File::Messages };
    return s_files;
}

QString fileName(File file)
{
    switch (file) {
        case File::Config:
            return "config.yml";
        case File::Groups:
            return "groups.yml";
        case File::Users:
            return "users.yml";
        case File::Animations:
            return "animations.yml";
        case File::Messages:
            return "messages.yml";
    }
    return {};
}

const QStringList& properties()
{
    static const QStringList s_properties{ "tabprefix", "customtabname", "tabsuffix", "tagprefix", "tagsuffix" };
    return s_properties;
}

// --- files ---------------------------------------------------------------------------------------------------------------

void Files::setFolder(const QString& folder)
{
    m_folder = folder;
}

QString Files::path(File file) const
{
    return FS::PathCombine(m_folder, fileName(file));
}

void Files::load()
{
    for (const auto file : allFiles()) {
        load(file);
    }
}

void Files::load(File file)
{
    auto& current = state(file);
    current = State();
    QFile handle(path(file));
    current.exists = handle.exists();
    QString text;
    if (current.exists) {
        if (!handle.open(QIODevice::ReadOnly)) {
            current.error = QObject::tr("%1 can't be opened: %2").arg(fileName(file), handle.errorString());
            remember(file);
            return;
        }
        text = QString::fromUtf8(handle.readAll());
    }
    QString error;
    if (auto document = Yaml::Document::parse(text, &error)) {
        current.document = std::move(document);
    } else {
        current.error = error;
        current.brokenText = text;
    }
    remember(file);
}

void Files::remember(File file)
{
    auto& current = state(file);
    const QFileInfo info(path(file));
    current.modified = info.exists() ? info.lastModified() : QDateTime();
    current.size = info.exists() ? info.size() : -1;
    // what counts as unchanged: the text the file gets, which is what it had for anything YAML writes the same way
    current.loaded = text(file);
}

bool Files::exists(File file) const
{
    return state(file).exists;
}

Yaml::Document* Files::document(File file)
{
    auto& current = state(file);
    return current.document ? &*current.document : nullptr;
}

Yaml::NodePtr Files::root(File file)
{
    auto* doc = document(file);
    return doc ? doc->root() : nullptr;
}

QString Files::error(File file) const
{
    return state(file).error;
}

QString Files::text(File file) const
{
    const auto& current = state(file);
    return current.document ? current.document->serialize() : current.brokenText;
}

bool Files::setText(File file, const QString& text)
{
    auto& current = state(file);
    auto content = text;
    // text editors use \n; keep the line endings of a file that uses \r\n
    if (this->text(file).contains("\r\n") && !content.contains("\r\n")) {
        content.replace("\n", "\r\n");
    }
    QString error;
    if (auto document = Yaml::Document::parse(content, &error)) {
        current.document = std::move(document);
        current.brokenText.clear();
        current.error.clear();
        return true;
    }
    current.document.reset();
    current.brokenText = content;
    current.error = error;
    return false;
}

bool Files::isModified(File file) const
{
    return text(file) != state(file).loaded;
}

bool Files::isModified() const
{
    for (const auto file : allFiles()) {
        if (isModified(file)) {
            return true;
        }
    }
    return false;
}

bool Files::changedOnDisk(File file) const
{
    const auto& current = state(file);
    const QFileInfo info(path(file));
    if (info.exists() != current.exists) {
        return true;
    }
    return info.exists() && (info.lastModified() != current.modified || info.size() != current.size);
}

QString Files::diskText(File file) const
{
    QFile handle(path(file));
    if (!handle.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(handle.readAll());
}

bool Files::save(QString* error)
{
    for (const auto file : allFiles()) {
        if (!save(file, error)) {
            return false;
        }
    }
    return true;
}

bool Files::save(File file, QString* error)
{
    if (!isModified(file)) {
        return true;
    }
    const auto content = text(file).toUtf8();
    if (!FS::ensureFolderPathExists(m_folder)) {
        if (error) {
            *error = QObject::tr("The folder %1 can't be made.").arg(m_folder);
        }
        return false;
    }
    QSaveFile handle(path(file));
    if (!handle.open(QIODevice::WriteOnly) || handle.write(content) != content.size() || !handle.commit()) {
        if (error) {
            *error = QObject::tr("%1 can't be saved: %2").arg(fileName(file), handle.errorString());
        }
        return false;
    }
    state(file).exists = true;
    remember(file);
    return true;
}

// --- groups.yml and users.yml ------------------------------------------------------------------------------------------

namespace {
const QStringList s_sections{ "per-world", "per-server" };

Scope::Kind kindOf(const QString& section)
{
    return section == "per-world" ? Scope::Kind::World : Scope::Kind::Server;
}

/// A map under a key, made if it is missing or isn't a map
Yaml::NodePtr ensureMap(const Yaml::NodePtr& parent, const QString& key)
{
    auto node = parent->get(key);
    if (node && node->isMap()) {
        return node;
    }
    return parent->insert(-1, key, Yaml::Node::makeMap());
}

/// Removes scope maps and sections that became empty
void tidy(const Yaml::NodePtr& root)
{
    for (const auto& section : s_sections) {
        auto sectionNode = root->get(section);
        if (!sectionNode || !sectionNode->isMap()) {
            continue;
        }
        for (const auto& name : sectionNode->keys()) {
            auto scopeNode = sectionNode->get(name);
            if (scopeNode && scopeNode->isMap() && scopeNode->size() == 0) {
                sectionNode->remove(name);
            }
        }
        if (sectionNode->size() == 0) {
            root->remove(section);
        }
    }
}
}  // namespace

QString Scope::section() const
{
    switch (kind) {
        case Kind::World:
            return "per-world";
        case Kind::Server:
            return "per-server";
        case Kind::Global:
            break;
    }
    return {};
}

QString Scope::displayName() const
{
    switch (kind) {
        case Kind::World:
            return QObject::tr("World: %1").arg(name);
        case Kind::Server:
            return QObject::tr("Server: %1").arg(name);
        case Kind::Global:
            break;
    }
    return QObject::tr("Everywhere");
}

QStringList holders(const Yaml::NodePtr& root)
{
    QStringList names;
    if (!root || !root->isMap()) {
        return names;
    }
    for (const auto& key : root->keys()) {
        if (!s_sections.contains(key)) {
            names << key;
        }
    }
    for (const auto& section : s_sections) {
        auto sectionNode = root->get(section);
        if (!sectionNode || !sectionNode->isMap()) {
            continue;
        }
        for (const auto& scopeName : sectionNode->keys()) {
            auto scopeNode = sectionNode->get(scopeName);
            if (!scopeNode || !scopeNode->isMap()) {
                continue;
            }
            for (const auto& holder : scopeNode->keys()) {
                if (!names.contains(holder)) {
                    names << holder;
                }
            }
        }
    }
    return names;
}

QList<Scope> scopes(const Yaml::NodePtr& root, const QString& holder)
{
    QList<Scope> result{ Scope() };
    if (!root || !root->isMap()) {
        return result;
    }
    for (const auto& section : s_sections) {
        auto sectionNode = root->get(section);
        if (!sectionNode || !sectionNode->isMap()) {
            continue;
        }
        for (const auto& scopeName : sectionNode->keys()) {
            auto scopeNode = sectionNode->get(scopeName);
            if (scopeNode && scopeNode->isMap() && scopeNode->contains(holder)) {
                result.append({ kindOf(section), scopeName });
            }
        }
    }
    return result;
}

QStringList scopeNames(const Yaml::NodePtr& root, Scope::Kind kind)
{
    if (!root || kind == Scope::Kind::Global) {
        return {};
    }
    auto sectionNode = root->get(Scope{ kind, {} }.section());
    return sectionNode && sectionNode->isMap() ? sectionNode->keys() : QStringList();
}

Yaml::NodePtr holderNode(const Yaml::NodePtr& root, const QString& holder, const Scope& scope)
{
    if (!root) {
        return nullptr;
    }
    auto node = scope.kind == Scope::Kind::Global ? root->get(holder) : root->at({ scope.section(), scope.name, holder });
    return node && node->isMap() ? node : nullptr;
}

std::optional<QString> property(const Yaml::NodePtr& root, const QString& holder, const Scope& scope, const QString& name)
{
    auto node = holderNode(root, holder, scope);
    auto value = node ? node->get(name) : nullptr;
    if (!value || value->isNull()) {
        return std::nullopt;
    }
    return value->isScalar() ? value->text() : value->strings().join('\n');
}

void setProperty(const Yaml::NodePtr& root,
                 const QString& holder,
                 const Scope& scope,
                 const QString& name,
                 const std::optional<QString>& value)
{
    if (!root) {
        return;
    }
    if (!value) {
        if (auto node = holderNode(root, holder, scope)) {
            node->remove(name);
        }
        return;
    }
    addScope(root, holder, scope);
    holderNode(root, holder, scope)->child(name)->setText(*value);
}

void addScope(const Yaml::NodePtr& root, const QString& holder, const Scope& scope)
{
    if (!root) {
        return;
    }
    if (scope.kind == Scope::Kind::Global) {
        ensureMap(root, holder);
        return;
    }
    ensureMap(ensureMap(ensureMap(root, scope.section()), scope.name), holder);
}

void removeScope(const Yaml::NodePtr& root, const QString& holder, const Scope& scope)
{
    if (!root) {
        return;
    }
    if (scope.kind == Scope::Kind::Global) {
        root->remove(holder);
        return;
    }
    if (auto scopeNode = root->at({ scope.section(), scope.name }); scopeNode && scopeNode->isMap()) {
        scopeNode->remove(holder);
    }
    tidy(root);
}

void addHolder(const Yaml::NodePtr& root, const QString& holder)
{
    addScope(root, holder, Scope());
}

void removeHolder(const Yaml::NodePtr& root, const QString& holder)
{
    if (!root) {
        return;
    }
    root->remove(holder);
    for (const auto& section : s_sections) {
        auto sectionNode = root->get(section);
        if (!sectionNode || !sectionNode->isMap()) {
            continue;
        }
        for (const auto& scopeName : sectionNode->keys()) {
            if (auto scopeNode = sectionNode->get(scopeName); scopeNode && scopeNode->isMap()) {
                scopeNode->remove(holder);
            }
        }
    }
    tidy(root);
}

bool renameHolder(const Yaml::NodePtr& root, const QString& from, const QString& to)
{
    if (!root || to.isEmpty() || holders(root).contains(to) || s_sections.contains(to)) {
        return false;
    }
    root->rename(from, to);
    for (const auto& section : s_sections) {
        auto sectionNode = root->get(section);
        if (!sectionNode || !sectionNode->isMap()) {
            continue;
        }
        for (const auto& scopeName : sectionNode->keys()) {
            if (auto scopeNode = sectionNode->get(scopeName); scopeNode && scopeNode->isMap()) {
                scopeNode->rename(from, to);
            }
        }
    }
    return true;
}

// --- text ----------------------------------------------------------------------------------------------------------------

namespace {
// Minecraft's text colors, &0 to &f
const QColor s_legacyColors[16] = {
    QColor::fromRgb(0x000000u), QColor::fromRgb(0x0000aau), QColor::fromRgb(0x00aa00u), QColor::fromRgb(0x00aaaau),
    QColor::fromRgb(0xaa0000u), QColor::fromRgb(0xaa00aau), QColor::fromRgb(0xffaa00u), QColor::fromRgb(0xaaaaaau),
    QColor::fromRgb(0x555555u), QColor::fromRgb(0x5555ffu), QColor::fromRgb(0x55ff55u), QColor::fromRgb(0x55ffffu),
    QColor::fromRgb(0xff5555u), QColor::fromRgb(0xff55ffu), QColor::fromRgb(0xffff55u), QColor::fromRgb(0xffffffu),
};

// the marks around the text of a gradient that format() turns into TextRun::gradient
const QChar s_gradientStart(0xe000);
const QChar s_gradientEnd(0xe001);
}  // namespace

const QList<LegacyColor>& legacyColors()
{
    static const QList<LegacyColor> s_colors{
        { '0', QObject::tr("Black"), s_legacyColors[0] },      { '1', QObject::tr("Dark Blue"), s_legacyColors[1] },
        { '2', QObject::tr("Dark Green"), s_legacyColors[2] }, { '3', QObject::tr("Dark Aqua"), s_legacyColors[3] },
        { '4', QObject::tr("Dark Red"), s_legacyColors[4] },   { '5', QObject::tr("Dark Purple"), s_legacyColors[5] },
        { '6', QObject::tr("Gold"), s_legacyColors[6] },       { '7', QObject::tr("Gray"), s_legacyColors[7] },
        { '8', QObject::tr("Dark Gray"), s_legacyColors[8] },  { '9', QObject::tr("Blue"), s_legacyColors[9] },
        { 'a', QObject::tr("Green"), s_legacyColors[10] },     { 'b', QObject::tr("Aqua"), s_legacyColors[11] },
        { 'c', QObject::tr("Red"), s_legacyColors[12] },       { 'd', QObject::tr("Light Purple"), s_legacyColors[13] },
        { 'e', QObject::tr("Yellow"), s_legacyColors[14] },    { 'f', QObject::tr("White"), s_legacyColors[15] },
    };
    return s_colors;
}

QColor gradientColor(const QList<QColor>& stops, qsizetype index, qsizetype count)
{
    if (stops.isEmpty()) {
        return {};
    }
    if (stops.size() == 1 || count <= 1) {
        return stops.first();
    }
    const double position = static_cast<double>(index) / static_cast<double>(count - 1) * static_cast<double>(stops.size() - 1);
    const int segment = qMin(static_cast<int>(position), static_cast<int>(stops.size()) - 2);
    const double t = position - segment;
    const auto& from = stops[segment];
    const auto& to = stops[segment + 1];
    // TAB rounds each channel to a whole number
    return QColor(qRound(from.red() + (to.red() - from.red()) * t), qRound(from.green() + (to.green() - from.green()) * t),
                  qRound(from.blue() + (to.blue() - from.blue()) * t));
}

namespace {
const QHash<QString, int>& namedColors()
{
    static const QHash<QString, int> s_names{ { "black", 0 },    { "dark_blue", 1 },   { "dark_green", 2 }, { "dark_aqua", 3 },
                                              { "dark_red", 4 }, { "dark_purple", 5 }, { "gold", 6 },       { "gray", 7 },
                                              { "grey", 7 },     { "dark_gray", 8 },   { "dark_grey", 8 },  { "blue", 9 },
                                              { "green", 10 },   { "aqua", 11 },       { "red", 12 },       { "light_purple", 13 },
                                              { "yellow", 14 },  { "white", 15 } };
    return s_names;
}

bool isHex(const QString& text)
{
    static const QRegularExpression s_hex("^[0-9a-fA-F]{6}$");
    return s_hex.match(text).hasMatch();
}

/// A color of a MiniMessage tag: a name or #RRGGBB
std::optional<QColor> tagColor(const QString& text)
{
    if (text.startsWith('#') && isHex(text.mid(1))) {
        return QColor("#" + text.mid(1));
    }
    if (namedColors().contains(text)) {
        return s_legacyColors[namedColors().value(text)];
    }
    return std::nullopt;
}

QString hexCode(const QColor& color)
{
    return "§#" + color.name().mid(1);
}

/// The text with each visible character in its own color of a gradient, written as §#RRGGBB codes.
/// A gradient between two colors is marked, so format() knows where it is.
QString gradient(const QString& text, const QList<QColor>& stops, bool marked = false)
{
    // formatting codes stay, and apply to every character after them
    QList<QPair<QChar, QString>> characters;
    QString formats;
    for (qsizetype i = 0; i < text.size(); i++) {
        const auto c = text[i];
        if ((c == '&' || c == u'§') && i + 1 < text.size()) {
            const auto code = text[i + 1].toLower();
            if (QString("klmno").contains(code)) {
                formats += QString("§") + code;
                i++;
                continue;
            }
            if (code == 'r') {
                formats.clear();
                i++;
                continue;
            }
        }
        characters.append({ c, formats });
    }
    if (characters.isEmpty() || stops.isEmpty()) {
        return {};
    }
    QString out;
    const auto count = characters.size();
    for (qsizetype i = 0; i < count; i++) {
        out += hexCode(gradientColor(stops, i, count)) + characters[i].second + characters[i].first;
    }
    if (marked && stops.size() == 2) {
        return s_gradientStart + stops[0].name().mid(1) + stops[1].name().mid(1) + out + s_gradientEnd;
    }
    return out;
}

/// Turns the gradients TAB and MiniMessage know into colors per character
QString expandGradients(QString text)
{
    static const QRegularExpression s_patterns[] = {
        // <#RRGGBB>text</#RRGGBB>, where the text has no other <#RRGGBB> in it
        QRegularExpression("<#([0-9a-fA-F]{6})>((?:(?!<#[0-9a-fA-F]{6}>).)*?)</#([0-9a-fA-F]{6})>"),
        // {#RRGGBB>}text{#RRGGBB<}
        QRegularExpression("\\{#([0-9a-fA-F]{6})>\\}(.*?)\\{#([0-9a-fA-F]{6})<\\}"),
        // <$#RRGGBB>text<$#RRGGBB>
        QRegularExpression("<\\$#([0-9a-fA-F]{6})>(.*?)<\\$#([0-9a-fA-F]{6})>"),
        // <gradient:#RRGGBB>text</gradient:#RRGGBB>
        QRegularExpression("<gradient:#([0-9a-fA-F]{6})>(.*?)</gradient:#([0-9a-fA-F]{6})>"),
    };
    for (const auto& pattern : s_patterns) {
        while (true) {
            const auto match = pattern.match(text);
            if (!match.hasMatch()) {
                break;
            }
            text.replace(match.capturedStart(), match.capturedLength(),
                         gradient(match.captured(2), { QColor("#" + match.captured(1)), QColor("#" + match.captured(3)) }, true));
        }
    }
    // MiniMessage: <gradient:red:#00ff00:blue>text</gradient> and <rainbow>text</rainbow>
    static const QRegularExpression s_miniGradient("<gradient((?::[#a-zA-Z0-9_]+)+)>(.*?)(</gradient>|$)");
    while (true) {
        const auto match = s_miniGradient.match(text);
        if (!match.hasMatch()) {
            break;
        }
        QList<QColor> stops;
        for (const auto& part : match.captured(1).split(':', Qt::SkipEmptyParts)) {
            if (auto color = tagColor(part.toLower())) {
                stops << *color;
            }
        }
        if (stops.size() == 1) {
            stops << stops.first();
        }
        text.replace(match.capturedStart(), match.capturedLength(),
                     stops.isEmpty() ? match.captured(2) : gradient(match.captured(2), stops, true));
    }
    static const QRegularExpression s_rainbow("<rainbow(?::!?\\d+)?>(.*?)(</rainbow>|$)");
    while (true) {
        const auto match = s_rainbow.match(text);
        if (!match.hasMatch()) {
            break;
        }
        QList<QColor> stops;
        for (int hue = 0; hue <= 360; hue += 60) {
            stops << QColor::fromHsv(hue % 360, 255, 255);
        }
        text.replace(match.capturedStart(), match.capturedLength(), gradient(match.captured(1), stops));
    }
    return text;
}
}  // namespace

QList<TextRun> format(const QString& input)
{
    const auto text = expandGradients(input);
    QList<TextRun> runs;
    TextRun style;
    QString current;
    QList<TextRun> tagStack;

    auto flush = [&] {
        if (current.isEmpty()) {
            return;
        }
        auto run = style;
        run.text = current;
        if (!runs.isEmpty()) {
            auto& last = runs.last();
            if (last.color == run.color && last.bold == run.bold && last.italic == run.italic && last.underline == run.underline &&
                last.strikethrough == run.strikethrough && last.obfuscated == run.obfuscated && last.gradient == run.gradient) {
                last.text += current;
                current.clear();
                return;
            }
        }
        runs.append(run);
        current.clear();
    };
    // a color code in the old style ends bold, italics and the rest
    auto setLegacyColor = [&](const QColor& color) {
        flush();
        const auto previous = style;
        style = TextRun();
        style.color = color;
        style.gradient = previous.gradient;
        style.gradientFrom = previous.gradientFrom;
        style.gradientTo = previous.gradientTo;
    };
    int gradients = 0;

    for (qsizetype i = 0; i < text.size(); i++) {
        const auto c = text[i];
        if (c == s_gradientStart && i + 12 < text.size()) {
            flush();
            style.gradient = ++gradients;
            style.gradientFrom = QColor("#" + text.mid(i + 1, 6));
            style.gradientTo = QColor("#" + text.mid(i + 7, 6));
            i += 12;
            continue;
        }
        if (c == s_gradientEnd) {
            flush();
            style.gradient = 0;
            style.gradientFrom.reset();
            style.gradientTo.reset();
            continue;
        }
        if ((c == '&' || c == u'§') && i + 1 < text.size()) {
            const auto code = text[i + 1].toLower();
            if (code == '#' && isHex(text.mid(i + 2, 6))) {
                setLegacyColor(QColor("#" + text.mid(i + 2, 6)));
                i += 7;
                continue;
            }
            if (code == 'x' && i + 13 < text.size()) {
                // &x&R&R&G&G&B&B
                QString hex;
                bool valid = true;
                for (int k = 0; k < 6 && valid; k++) {
                    const auto prefix = text[i + 2 + k * 2];
                    valid = prefix == '&' || prefix == u'§';
                    hex += text[i + 3 + k * 2];
                }
                if (valid && isHex(hex)) {
                    setLegacyColor(QColor("#" + hex));
                    i += 13;
                    continue;
                }
            }
            const int legacy = QString("0123456789abcdef").indexOf(code);
            if (legacy >= 0) {
                setLegacyColor(s_legacyColors[legacy]);
                i++;
                continue;
            }
            if (QString("klmnor").contains(code)) {
                flush();
                switch (code.unicode()) {
                    case 'k':
                        style.obfuscated = true;
                        break;
                    case 'l':
                        style.bold = true;
                        break;
                    case 'm':
                        style.strikethrough = true;
                        break;
                    case 'n':
                        style.underline = true;
                        break;
                    case 'o':
                        style.italic = true;
                        break;
                    default:
                        style = TextRun();
                }
                i++;
                continue;
            }
        }
        if (c == '#' && isHex(text.mid(i + 1, 6)) && !(i > 0 && (text[i - 1] == '<' || text[i - 1] == ':'))) {
            setLegacyColor(QColor(text.mid(i, 7)));
            i += 6;
            continue;
        }
        if (c == '{' && text.mid(i, 2) == "{#" && isHex(text.mid(i + 2, 6)) && text.mid(i + 8, 1) == "}") {
            setLegacyColor(QColor("#" + text.mid(i + 2, 6)));
            i += 8;
            continue;
        }
        if (c == '#' && text.mid(i, 2) == "#<" && isHex(text.mid(i + 2, 6)) && text.mid(i + 8, 1) == ">") {
            setLegacyColor(QColor("#" + text.mid(i + 2, 6)));
            i += 8;
            continue;
        }
        if (c == '<') {
            const auto end = text.indexOf('>', i + 1);
            if (end > i + 1) {
                const auto tag = text.mid(i + 1, end - i - 1).toLower();
                const bool closing = tag.startsWith('/');
                const auto name = closing ? tag.mid(1) : tag;
                const auto base = name.section(':', 0, 0);
                static const QStringList s_decorations{ "b",  "bold",          "i",   "italic",    "em", "u", "underlined",
                                                        "st", "strikethrough", "obf", "obfuscated" };
                std::optional<QColor> color = tagColor(name);
                if (!color && (base == "color" || base == "colour" || base == "c")) {
                    color = tagColor(name.section(':', 1, 1));
                }
                const bool known = color || s_decorations.contains(base) || base == "reset" || base == "color" || base == "colour" ||
                                   base == "c" || base == "r";
                if (known) {
                    flush();
                    if (closing) {
                        if (!tagStack.isEmpty()) {
                            style = tagStack.takeLast();
                        }
                    } else if (base == "reset" || base == "r") {
                        style = TextRun();
                        tagStack.clear();
                    } else {
                        tagStack.append(style);
                        if (color) {
                            style.color = color;
                        } else if (base == "b" || base == "bold") {
                            style.bold = true;
                        } else if (base == "i" || base == "italic" || base == "em") {
                            style.italic = true;
                        } else if (base == "u" || base == "underlined") {
                            style.underline = true;
                        } else if (base == "st" || base == "strikethrough") {
                            style.strikethrough = true;
                        } else if (base == "obf" || base == "obfuscated") {
                            style.obfuscated = true;
                        }
                    }
                    i = end;
                    continue;
                }
            }
        }
        current += c;
    }
    flush();
    return runs;
}

QString plainText(const QString& text)
{
    QString out;
    for (const auto& run : format(text)) {
        out += run.text;
    }
    return out;
}

namespace {
QString colorCode(const QColor& color)
{
    for (const auto& legacy : legacyColors()) {
        if (legacy.color.rgb() == color.rgb()) {
            return QString("&") + legacy.code;
        }
    }
    return "&#" + color.name().mid(1);
}

/// The style codes of what a run has and "before" hasn't
QString addedStyles(const TextRun& before, const TextRun& run)
{
    QString codes;
    if (run.obfuscated && !before.obfuscated) {
        codes += "&k";
    }
    if (run.bold && !before.bold) {
        codes += "&l";
    }
    if (run.strikethrough && !before.strikethrough) {
        codes += "&m";
    }
    if (run.underline && !before.underline) {
        codes += "&n";
    }
    if (run.italic && !before.italic) {
        codes += "&o";
    }
    return codes;
}

bool losesStyle(const TextRun& before, const TextRun& run)
{
    return (before.bold && !run.bold) || (before.italic && !run.italic) || (before.underline && !run.underline) ||
           (before.strikethrough && !run.strikethrough) || (before.obfuscated && !run.obfuscated);
}
}  // namespace

QString toCode(const QList<TextRun>& runs)
{
    QString code;
    // how the text after the codes so far looks
    TextRun state;
    bool colorKnown = true;
    for (qsizetype i = 0; i < runs.size(); i++) {
        const auto& run = runs[i];
        if (run.gradient && run.gradientFrom && run.gradientTo) {
            // <#RRGGBB>text</#RRGGBB>, with the styles of its parts inside
            QString inner;
            TextRun inside;
            auto end = i;
            for (; end < runs.size() && runs[end].gradient == run.gradient; end++) {
                const auto& part = runs[end];
                if (losesStyle(inside, part)) {
                    inner += "&r" + addedStyles(TextRun(), part);
                } else {
                    inner += addedStyles(inside, part);
                }
                inner += part.text;
                inside = part;
            }
            code += QString("<#%1>%2</#%3>").arg(run.gradientFrom->name().mid(1), inner, run.gradientTo->name().mid(1));
            state = inside;
            colorKnown = false;
            i = end - 1;
            continue;
        }
        if (run.text.isEmpty()) {
            continue;
        }
        if (!colorKnown || run.color != state.color || losesStyle(state, run)) {
            // a color code ends the styles before it; &r goes back to no color
            code += run.color ? colorCode(*run.color) : QString("&r");
            code += addedStyles(TextRun(), run);
        } else {
            code += addedStyles(state, run);
        }
        code += run.text;
        state = run;
        colorKnown = true;
    }
    return code;
}

QString lookKey(const QList<TextRun>& runs)
{
    // the parts of a gradient count by the gradient's colors, not their own
    auto describe = [](const TextRun& run) {
        QString key = run.gradient && run.gradientFrom && run.gradientTo ? "g" + run.gradientFrom->name() + run.gradientTo->name()
                                                                         : "c" + (run.color ? run.color->name() : QString("-"));
        key += QString("%1%2%3%4%5").arg(run.bold).arg(run.italic).arg(run.underline).arg(run.strikethrough).arg(run.obfuscated);
        return key;
    };
    QStringList parts;
    QString last;
    QString text;
    for (const auto& run : runs) {
        if (run.text.isEmpty()) {
            continue;
        }
        const auto key = describe(run);
        if (key != last && !text.isEmpty()) {
            parts << last + QChar(0x1f) + text;
            text.clear();
        }
        last = key;
        text += run.text;
    }
    if (!text.isEmpty()) {
        parts << last + QChar(0x1f) + text;
    }
    return parts.join(QChar(0x1e));
}

QString toHtml(const QString& text)
{
    QString html;
    for (const auto& run : format(text)) {
        QStringList css{ QString("color:%1").arg(run.color.value_or(QColor(Qt::white)).name()) };
        if (run.bold) {
            css << "font-weight:bold";
        }
        if (run.italic) {
            css << "font-style:italic";
        }
        QStringList decorations;
        if (run.underline) {
            decorations << "underline";
        }
        if (run.strikethrough) {
            decorations << "line-through";
        }
        if (!decorations.isEmpty()) {
            css << "text-decoration:" + decorations.join(' ');
        }
        // obfuscated text changes all the time in the game; show it as blocks
        auto shown = run.obfuscated ? QString(run.text.size(), u'▓') : run.text;
        html += QString("<span style=\"%1\">%2</span>").arg(css.join(';'), shown.toHtmlEscaped());
    }
    return html;
}

QString withAnimations(QString text, const std::function<QString(const QString& name)>& firstFrame)
{
    static const QRegularExpression s_animation("%animation:([^%]+)%");
    // animations may use animations; stop after a few rounds in case they use each other
    for (int round = 0; round < 4; round++) {
        bool replaced = false;
        auto it = s_animation.globalMatch(text);
        QString out;
        qsizetype last = 0;
        while (it.hasNext()) {
            const auto match = it.next();
            const auto frame = firstFrame(match.captured(1));
            out += text.mid(last, match.capturedStart() - last);
            out += frame.isNull() ? match.captured(0) : frame;
            replaced |= !frame.isNull();
            last = match.capturedEnd();
        }
        out += text.mid(last);
        text = out;
        if (!replaced) {
            break;
        }
    }
    return text;
}

// --- players -------------------------------------------------------------------------------------------------------------

QList<KnownPlayer> knownPlayers(const QString& serverFolder)
{
    QList<KnownPlayer> players;
    QFile file(FS::PathCombine(serverFolder, "usercache.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return players;
    }
    for (const auto& value : QJsonDocument::fromJson(file.readAll()).array()) {
        const auto object = value.toObject();
        const KnownPlayer player{ object.value("name").toString(), object.value("uuid").toString() };
        if (!player.name.isEmpty()) {
            players.append(player);
        }
    }
    std::sort(players.begin(), players.end(),
              [](const KnownPlayer& a, const KnownPlayer& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    return players;
}

// --- the plugin ----------------------------------------------------------------------------------------------------------

Manager::Manager(ServerInstance* instance) : QObject(instance), m_instance(instance)
{
    m_replyWindow.setSingleShot(true);
    m_replyWindow.setInterval(4000);
}

std::optional<Manager::Jar> Manager::findJar() const
{
    static const QRegularExpression s_version("^version:\\s*['\"]?([^'\"\\s#]+)", QRegularExpression::MultilineOption);
    static const QRegularExpression s_main("^main:\\s*['\"]?me\\.neznamy\\.tab\\.", QRegularExpression::MultilineOption);
    for (const auto& file : QDir(m_instance->modsRoot()).entryInfoList({ "*.jar" }, QDir::Files)) {
        if (!file.fileName().contains("tab", Qt::CaseInsensitive)) {
            continue;
        }
        auto& jar = m_jars[file.filePath()];
        if (jar.path != file.filePath() || jar.modified != file.lastModified() || jar.size != file.size()) {
            jar = Jar{ file.filePath(), file.lastModified(), file.size(), false, {} };
            MMCZip::ArchiveReader reader(file.filePath());
            reader.parse([&jar](MMCZip::ArchiveReader::File* entry, bool& stop) {
                const auto name = entry->filename();
                if (name.startsWith("me/neznamy/tab/")) {
                    jar.isTab = true;
                } else if (name == "plugin.yml" || name == "bungee.yml") {
                    const auto text = QString::fromUtf8(entry->readAll());
                    if (s_main.match(text).hasMatch()) {
                        jar.isTab = true;
                        jar.version = s_version.match(text).captured(1);
                    }
                } else if (name == "fabric.mod.json" || name == "velocity-plugin.json") {
                    const auto object = QJsonDocument::fromJson(entry->readAll()).object();
                    if (object.value("id").toString() == "tab" && jar.version.isEmpty()) {
                        jar.isTab = true;
                        jar.version = object.value("version").toString();
                    }
                }
                stop = jar.isTab && !jar.version.isEmpty();
                return true;
            });
            if (jar.isTab && (jar.version.isEmpty() || jar.version.contains('$'))) {
                static const QRegularExpression s_fileVersion("(\\d+\\.\\d+(?:\\.\\d+)?)");
                jar.version = s_fileVersion.match(file.fileName()).captured(1);
            }
        }
        if (jar.isTab) {
            return jar;
        }
    }
    return std::nullopt;
}

bool Manager::isInstalled() const
{
    return findJar().has_value();
}

QString Manager::version() const
{
    auto jar = findJar();
    return jar ? jar->version : QString();
}

QString Manager::jarPath() const
{
    auto jar = findJar();
    return jar ? jar->path : QString();
}

QString Manager::dataFolder() const
{
    const auto root = m_instance->gameRoot();
    static const QStringList s_candidates{ "plugins/TAB", "plugins/tab", "config/tab", "config/TAB" };
    for (const auto& candidate : s_candidates) {
        const auto path = FS::PathCombine(root, candidate);
        if (QFileInfo::exists(FS::PathCombine(path, "config.yml"))) {
            return path;
        }
    }
    for (const auto& candidate : s_candidates) {
        const auto path = FS::PathCombine(root, candidate);
        if (QDir(path).exists()) {
            return path;
        }
    }
    const auto& info = Server::info(m_instance->serverType());
    if (info.content == Server::Content::Mods) {
        return FS::PathCombine(root, "config/tab");
    }
    return FS::PathCombine(root, m_instance->serverType() == Server::Type::Velocity ? "plugins/tab" : "plugins/TAB");
}

bool Manager::hasFiles() const
{
    return QFileInfo::exists(FS::PathCombine(dataFolder(), "config.yml"));
}

QString Manager::defaultFile(File file) const
{
    const auto path = jarPath();
    if (path.isEmpty()) {
        return {};
    }
    MMCZip::ArchiveReader reader(path);
    auto entry = reader.goToFile("config/" + fileName(file));
    return entry ? QString::fromUtf8(entry->readAll()) : QString();
}

bool Manager::createDefaultFiles(QString* error) const
{
    const auto folder = dataFolder();
    if (!FS::ensureFolderPathExists(folder)) {
        if (error) {
            *error = tr("The folder %1 can't be made.").arg(folder);
        }
        return false;
    }
    for (const auto file : allFiles()) {
        const auto path = FS::PathCombine(folder, fileName(file));
        if (QFileInfo::exists(path)) {
            continue;
        }
        const auto content = defaultFile(file).toUtf8();
        if (content.isEmpty()) {
            if (error) {
                *error = tr("The TAB jar has no %1 in it.").arg(fileName(file));
            }
            return false;
        }
        QSaveFile handle(path);
        if (!handle.open(QIODevice::WriteOnly) || handle.write(content) != content.size() || !handle.commit()) {
            if (error) {
                *error = tr("%1 can't be written: %2").arg(fileName(file), handle.errorString());
            }
            return false;
        }
    }
    return true;
}

bool Manager::isProxy() const
{
    return Server::info(m_instance->serverType()).proxy;
}

QString Manager::command() const
{
    return isProxy() ? "btab" : "tab";
}

bool Manager::isLive() const
{
    return m_instance->serverState() == ServerInstance::ServerState::Running;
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
    emit repliesChanged();
    return true;
}

std::optional<QString> Manager::replyIn(const QString& line)
{
    // Bukkit, Fabric and Forge: "[12:00:00 INFO]: [TAB] ..."; Velocity logs as the plugin: "[12:00:00 INFO] [tab]: ..."
    static const QStringList s_markers{ "[TAB] ", "[tab]: ", "[TAB]: " };
    for (const auto& marker : s_markers) {
        const auto index = line.indexOf(marker);
        if (index < 0) {
            continue;
        }
        auto message = line.mid(index + marker.size()).trimmed();
        // most messages start with TAB's own [TAB]
        if (message.startsWith("[TAB] ")) {
            message = message.mid(6);
        }
        return message;
    }
    return std::nullopt;
}

void Manager::consumeLine(const QString& line)
{
    if (!m_replyWindow.isActive()) {
        return;
    }
    auto reply = replyIn(line);
    if (!reply && (line.contains("Unknown or incomplete command") || line.contains("Unknown command"))) {
        // the server doesn't know the command: TAB isn't running
        reply = line.mid(line.indexOf("]: ") >= 0 ? line.indexOf("]: ") + 3 : 0).trimmed();
    }
    if (!reply) {
        return;
    }
    m_replies << *reply;
    // long answers like "/tab cpu" come over several lines
    m_replyWindow.start();
    emit repliesChanged();
}

}  // namespace Server::TabPlugin
