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

#include <QList>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>

/**
 * YAML for the configuration files of plugins, which people write by hand and fill with comments.
 *
 * A file is read into a tree that can be changed and written back with its comments, blank lines,
 * quotes and indentation kept; only what changed is written differently. It reads the YAML that
 * configuration files use: block maps and lists, plain and quoted scalars over one or more lines, block
 * scalars (| and >) and flow collections ([a, b] and {a: b}). Anchors, aliases and tags are kept as
 * text, and a file holds one document.
 */
namespace Server::Yaml {

class Node;
using NodePtr = std::shared_ptr<Node>;

class Node : public std::enable_shared_from_this<Node> {
   public:
    enum class Type { Null, Scalar, List, Map };
    enum class Style { Plain, SingleQuoted, DoubleQuoted, Literal, Folded };

    static NodePtr makeNull();
    static NodePtr makeScalar(const QString& text, Style style = Style::DoubleQuoted);
    static NodePtr makeList(const QStringList& texts = {});
    static NodePtr makeMap();

    Type type() const { return m_type; }
    bool isNull() const { return m_type == Type::Null; }
    bool isScalar() const { return m_type == Type::Scalar; }
    bool isList() const { return m_type == Type::List; }
    bool isMap() const { return m_type == Type::Map; }
    Style style() const { return m_style; }
    /// A copy that can go elsewhere in the tree
    NodePtr clone() const;

    // --- scalars ---

    /// The text of a scalar; empty for anything else
    QString text() const;
    /// true/yes/on and false/no/off, like the YAML 1.1 that Java plugins read
    std::optional<bool> toBool() const;
    std::optional<qint64> toInt() const;
    std::optional<double> toDouble() const;
    /**
     * Makes this a scalar with this text. A scalar keeps how it was quoted where the new text allows it;
     * anything else gets the given style.
     */
    void setText(const QString& text, Style styleIfNew = Style::DoubleQuoted);
    /// Plain true or false
    void setBool(bool value);
    void setInt(qint64 value);
    void setDouble(double value);
    /// A number as it was typed: 1.10 doesn't become 1.1
    void setNumber(const QString& text);
    void setNull();

    // --- lists and maps ---

    /// The number of items of a list or entries of a map
    int size() const;

    // --- lists ---

    NodePtr item(int index) const;
    /// The texts of a list's scalar items. A scalar counts as a list of one, which is how plugins read it.
    QStringList strings() const;
    /// Makes this a list of these texts. Items that stay keep their comments and quotes.
    void setStrings(const QStringList& texts);
    void appendItem(NodePtr value);
    void removeItem(int index);

    // --- maps ---

    QStringList keys() const;
    bool contains(const QString& key) const;
    /// The value of a key, nullptr if it isn't there
    NodePtr get(const QString& key) const;
    /// The value of a key, which is added (with no value) if it is missing. Makes this a map.
    NodePtr child(const QString& key);
    int indexOf(const QString& key) const;
    /// What the comments right above an entry and behind it say, without the # signs
    QString comment(const QString& key) const;
    /// Adds an entry at a position (-1 for the end); replaces the value of an existing key
    NodePtr insert(int index, const QString& key, NodePtr value);
    bool remove(const QString& key);
    /// Gives an entry another key, keeping its position and comments. False if the new key is taken.
    bool rename(const QString& from, const QString& to);
    /// Moves an entry of a map or an item of a list
    void move(int from, int to);

    // --- paths of map keys ---

    NodePtr at(const QStringList& path) const;
    /// The node at a path, made of maps where something is missing
    NodePtr ensure(const QStringList& path);
    bool removeAt(const QStringList& path);

   private:
    friend class Parser;
    friend class Writer;
    friend class Document;

    struct Entry {
        QString key;
        QString rawKey;  //!< how the key was written, kept while it stays the same
        NodePtr value;
        QStringList before;       //!< comment and blank lines in front of it
        QString comment;          //!< the comment after it on its line, with the space before it
        QString separator = " ";  //!< between the colon and a value on the same line
    };
    struct Item {
        NodePtr value;
        QStringList before;
        QString comment;
        QString separator = " ";  //!< between the dash and the value
    };

    void becomeMap();
    void becomeList();
    void clearContent();

    Type m_type = Type::Null;
    QString m_text;
    Style m_style = Style::Plain;
    QList<Entry> m_entries;
    QList<Item> m_items;

    /// How a scalar, an empty value or a flow collection was written, used while it is unchanged
    QString m_raw;
    QString m_rawText;
    Style m_rawStyle = Style::Plain;
    /// flow collections: how the read value is written again, to tell whether it changed
    QString m_rawCanonical;
    bool m_flow = false;
    /// How far the entries or items of this node were indented from their parent; -1 for the file's usual
    int m_indent = -1;
};

class Document {
   public:
    /// An empty document
    Document();

    /// Reads a document. The error tells the line of a problem.
    static std::optional<Document> parse(const QString& text, QString* error = nullptr);
    /// The document as YAML text
    QString serialize() const;

    /// The top level map
    NodePtr root() const { return m_root; }

   private:
    friend class Parser;
    friend class Writer;

    NodePtr m_root;
    int m_rootIndent = 0;
    /// comment and blank lines after the last entry
    QStringList m_end;
    QString m_newline = "\n";
    bool m_finalNewline = true;
    /// the usual indentation of maps and lists under a key, for the ones that are new
    int m_mapIndent = 2;
    int m_listIndent = 2;
};

/// Whether this can be written without quotes: plain text that YAML doesn't read as a number, boolean or null
bool isPlainSafe(const QString& text);
/// A scalar as YAML in a style; styles that can't hold the text fall back to double quotes
QString quote(const QString& text, Node::Style style = Node::Style::DoubleQuoted);

}  // namespace Server::Yaml
