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

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <climits>

namespace Server {

/**
 * A Java-style .properties file (server.properties).
 *
 * Comments, blank lines and the order of entries are preserved; only entries that are
 * changed get rewritten. Values are escaped the same way java.util.Properties#store does.
 */
class ServerProperties {
   public:
    static ServerProperties parse(const QByteArray& data);
    QByteArray serialize() const;

    /// Loads the file at path. Returns false if it doesn't exist or can't be read (the model is then empty).
    bool load(const QString& path);
    /// Writes the file atomically. Returns false on error.
    bool save(const QString& path) const;

    bool contains(const QString& key) const;
    QString value(const QString& key, const QString& defaultValue = {}) const;
    int intValue(const QString& key, int defaultValue) const;
    bool boolValue(const QString& key, bool defaultValue) const;
    void setValue(const QString& key, const QString& value);
    void remove(const QString& key);
    /// keys in file order
    QStringList keys() const;

    static QString unescape(const QString& text);
    static QString escapeKey(const QString& key);
    static QString escapeValue(const QString& value);

   private:
    struct Line {
        QString raw;    //!< original text (all physical lines), used when unchanged
        QString key;    //!< empty for comments and blank lines
        QString value;  //!< unescaped value
        bool dirty = false;
    };
    QList<Line> m_lines;
};

/// Description of a known server.properties key, used by the editor.
struct PropertySpec {
    enum class Kind { Bool, Int, String, Enum, Password };

    QString key;
    Kind kind;
    QString defaultValue;
    QString category;
    QString description;
    QStringList options = {};  //!< allowed values for Enum
    int min = 0;
    int max = INT_MAX;
    bool editableEnum = false;  //!< Enum also accepts free text (e.g. custom level types)
};

const QList<PropertySpec>& javaPropertySpecs();
const QList<PropertySpec>& bedrockPropertySpecs();
/// The name of a property for people: "World seed"
QString propertyName(const QString& key);

}  // namespace Server
