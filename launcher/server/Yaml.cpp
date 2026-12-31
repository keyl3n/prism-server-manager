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

#include "Yaml.h"

#include <QMap>
#include <QObject>
#include <QRegularExpression>
#include <QSet>

namespace Server::Yaml {

namespace {

bool isBlank(QChar c)
{
    return c == ' ' || c == '\t';
}

QString spaces(int count)
{
    return QString(qMax(0, count), ' ');
}

int leadingSpaces(const QString& line)
{
    int i = 0;
    while (i < line.size() && line[i] == ' ') {
        i++;
    }
    return i;
}

int leadingBlanks(const QString& text)
{
    int i = 0;
    while (i < text.size() && isBlank(text[i])) {
        i++;
    }
    return i;
}

QString trimmedRight(const QString& text)
{
    auto end = text.size();
    while (end > 0 && isBlank(text[end - 1])) {
        end--;
    }
    return text.left(end);
}

/// Blank lines and comment lines, which belong to no value
bool isTrivia(const QString& line)
{
    const auto text = line.trimmed();
    return text.isEmpty() || text.startsWith('#') || text == "---" || text == "...";
}

bool isListItem(const QString& line, int indent)
{
    return line.size() > indent && line[indent] == '-' && (line.size() == indent + 1 || isBlank(line[indent + 1]));
}

/// Characters that can't be in a plain scalar or a single-quoted one
bool isControl(QChar c)
{
    const auto code = c.unicode();
    return code < 0x20 || code == 0x7f || code == 0x85 || code == 0x2028 || code == 0x2029 || code == 0xfeff;
}

bool hasControl(const QString& text)
{
    for (const auto c : text) {
        if (isControl(c)) {
            return true;
        }
    }
    return false;
}

QString doubleQuote(const QString& text)
{
    QString out = "\"";
    for (const auto c : text) {
        switch (c.unicode()) {
            case '\\':
                out += "\\\\";
                break;
            case '"':
                out += "\\\"";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\r':
                out += "\\r";
                break;
            case 0x85:
                out += "\\N";
                break;
            case 0x2028:
                out += "\\L";
                break;
            case 0x2029:
                out += "\\P";
                break;
            case 0xfeff:
                out += "\\uFEFF";
                break;
            default:
                if (isControl(c)) {
                    out += "\\x" + QString::number(c.unicode(), 16).rightJustified(2, '0').toUpper();
                } else {
                    out += c;
                }
        }
    }
    return out + "\"";
}

/// The escapes of a double-quoted scalar
QString unescape(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); i++) {
        const auto c = text[i];
        if (c != '\\' || i + 1 >= text.size()) {
            out += c;
            continue;
        }
        const auto escape = text[++i];
        switch (escape.unicode()) {
            case '0':
                out += QChar(0);
                break;
            case 'a':
                out += QChar(7);
                break;
            case 'b':
                out += QChar(8);
                break;
            case 't':
            case '\t':
                out += '\t';
                break;
            case 'n':
                out += '\n';
                break;
            case 'v':
                out += QChar(11);
                break;
            case 'f':
                out += QChar(12);
                break;
            case 'r':
                out += '\r';
                break;
            case 'e':
                out += QChar(27);
                break;
            case ' ':
                out += ' ';
                break;
            case '"':
                out += '"';
                break;
            case '/':
                out += '/';
                break;
            case '\\':
                out += '\\';
                break;
            case 'N':
                out += QChar(0x85);
                break;
            case '_':
                out += QChar(0xa0);
                break;
            case 'L':
                out += QChar(0x2028);
                break;
            case 'P':
                out += QChar(0x2029);
                break;
            case 'x':
            case 'u':
            case 'U': {
                const int digits = escape == 'x' ? 2 : escape == 'u' ? 4 : 8;
                bool ok = false;
                const auto code = text.size() - (i + 1) >= digits ? text.mid(i + 1, digits).toUInt(&ok, 16) : 0;
                if (ok) {
                    const auto character = static_cast<char32_t>(code);
                    out += QString::fromUcs4(&character, 1);
                    i += digits;
                } else {
                    out += '\\';
                    out += escape;
                }
                break;
            }
            default:
                out += '\\';
                out += escape;
        }
    }
    return out;
}

/// Joins the lines of a quoted or plain scalar: a line break is a space, and each empty line in between a line break
QString fold(const QStringList& pieces, const QList<bool>& escapedBreaks)
{
    if (pieces.isEmpty()) {
        return {};
    }
    QString out = pieces[0];
    const auto count = pieces.size();
    qsizetype i = 1;
    while (i < count) {
        if (escapedBreaks[i - 1]) {
            out += pieces[i];
            i++;
            continue;
        }
        auto next = i;
        while (next < count - 1 && pieces[next].isEmpty()) {
            next++;
        }
        out += next > i ? QString(next - i, '\n') : QString(" ");
        out += pieces[next];
        i = next + 1;
    }
    return out;
}

/// The text of a quoted scalar (without its quotes), which may go over several lines
QString decodeQuoted(const QString& inner, QChar quote)
{
    const auto lines = inner.split('\n');
    QStringList pieces;
    QList<bool> escapedBreaks;
    for (qsizetype i = 0; i < lines.size(); i++) {
        auto line = lines[i];
        if (i > 0) {
            line = line.mid(leadingBlanks(line));
        }
        bool escaped = false;
        if (i < lines.size() - 1) {
            if (quote == '"') {
                int backslashes = 0;
                while (backslashes < line.size() && line[line.size() - 1 - backslashes] == '\\') {
                    backslashes++;
                }
                if (backslashes % 2 == 1) {
                    line.chop(1);
                    escaped = true;
                } else {
                    // whitespace before the line break goes, unless it is escaped
                    while (!line.isEmpty() && isBlank(line.back())) {
                        int before = 0;
                        while (before < line.size() - 1 && line[line.size() - 2 - before] == '\\') {
                            before++;
                        }
                        if (before % 2 == 1) {
                            break;
                        }
                        line.chop(1);
                    }
                }
            } else {
                line = trimmedRight(line);
            }
        }
        pieces << (quote == '"' ? unescape(line) : QString(line).replace("''", "'"));
        escapedBreaks << escaped;
    }
    return fold(pieces, escapedBreaks);
}

/// Where the closing quote of a quoted scalar that starts at "from - 1" is, or -1
int closingQuote(const QString& text, int from, QChar quote)
{
    for (int i = from; i < text.size(); i++) {
        if (quote == '"') {
            if (text[i] == '\\') {
                i++;
            } else if (text[i] == '"') {
                return i;
            }
        } else if (text[i] == '\'') {
            if (i + 1 < text.size() && text[i + 1] == '\'') {
                i++;
            } else {
                return i;
            }
        }
    }
    return -1;
}

/// The colon after the key of "key: value" that starts at "start", or -1 if the text isn't one
int keyColon(const QString& line, int start)
{
    if (start >= line.size()) {
        return -1;
    }
    auto isSeparator = [&line](int colon) { return colon + 1 >= line.size() || isBlank(line[colon + 1]); };
    const auto first = line[start];
    if (first == '"' || first == '\'') {
        const int close = closingQuote(line, start + 1, first);
        if (close < 0) {
            return -1;
        }
        int i = close + 1;
        while (i < line.size() && isBlank(line[i])) {
            i++;
        }
        return i < line.size() && line[i] == ':' && isSeparator(i) ? i : -1;
    }
    if (first == '[' || first == '{' || first == '#') {
        return -1;
    }
    for (int i = start; i < line.size(); i++) {
        if (line[i] == '#' && i > start && isBlank(line[i - 1])) {
            return -1;
        }
        if (line[i] == ':' && isSeparator(i)) {
            return i;
        }
    }
    return -1;
}

QString decodeKey(const QString& raw)
{
    const auto key = raw.trimmed();
    if (key.size() >= 2 && key.startsWith('"') && key.endsWith('"')) {
        return unescape(key.mid(1, key.size() - 2));
    }
    if (key.size() >= 2 && key.startsWith('\'') && key.endsWith('\'')) {
        return key.mid(1, key.size() - 2).replace("''", "'");
    }
    return key;
}

bool isPlainKey(const QString& key)
{
    if (!isPlainSafe(key)) {
        return false;
    }
    for (const auto c : key) {
        if (c == ':' || c == '#' || c == ',' || c == '[' || c == ']' || c == '{' || c == '}') {
            return false;
        }
    }
    return true;
}

QString encodeKey(const QString& key)
{
    return isPlainKey(key) ? key : doubleQuote(key);
}

const QSet<QString>& specialWords()
{
    // what YAML 1.1 (and with it SnakeYAML) reads as booleans and null
    static const QSet<QString> s_words{ "yes",   "Yes",   "YES", "no", "No", "NO",  "true", "True", "TRUE", "false",
                                        "False", "FALSE", "on",  "On", "ON", "off", "Off",  "OFF",  "~",    "null",
                                        "Null",  "NULL",  "y",   "Y",  "n",  "N",   "<<",   "=" };
    return s_words;
}

}  // namespace

// --- reading -------------------------------------------------------------------------------------------------------------

class Parser {
   public:
    /// crlf: which lines ended with \r\n; comment and blank lines keep their own line ending
    Parser(QStringList lines, QList<bool> crlf) : m_lines(std::move(lines)), m_crlf(std::move(crlf)) {}

    bool parse(Document& document)
    {
        const int first = peek();
        if (first < 0) {
            document.m_root = Node::makeMap();
            document.m_end = takePending();
            return true;
        }
        const int indent = leadingSpaces(m_lines[first]);
        const auto content = m_lines[first].mid(indent);
        NodePtr root;
        if (content.startsWith('{')) {
            // an empty file written by a YAML library: {}
            m_pos = first + 1;
            QString comment;
            root = parseFlow(content, first, comment);
            if (root && !root->isMap()) {
                return fail(first, QObject::tr("The file must be made of keys and values."));
            }
            if (root) {
                root->m_flow = root->m_entries.isEmpty();
            }
        } else if (isListItem(m_lines[first], indent)) {
            return fail(first, QObject::tr("The file must be made of keys and values, not a list."));
        } else {
            root = parseMap(indent);
        }
        if (!root) {
            return false;
        }
        const int rest = peek();
        if (!m_error.isEmpty()) {
            return false;
        }
        if (rest >= 0) {
            return fail(rest, QObject::tr("This line is indented less than the first one."));
        }
        document.m_root = root;
        document.m_rootIndent = indent;
        document.m_end = takePending();
        document.m_mapIndent = mostCommon(m_mapIndents, 2);
        document.m_listIndent = mostCommon(m_listIndents, 2);
        return true;
    }

    QString error() const { return m_error; }

   private:
    static int mostCommon(const QMap<int, int>& counts, int fallback)
    {
        int best = fallback;
        int bestCount = 0;
        for (auto it = counts.begin(); it != counts.end(); ++it) {
            if (it.value() > bestCount) {
                best = it.key();
                bestCount = it.value();
            }
        }
        return best;
    }

    bool fail(int line, const QString& message)
    {
        if (m_error.isEmpty()) {
            m_error = QObject::tr("Line %1: %2").arg(line + 1).arg(message);
        }
        return false;
    }

    QStringList takePending()
    {
        auto pending = m_pending;
        m_pending.clear();
        return pending;
    }

    /// Moves past blank and comment lines, which wait for the next value. Returns the next line with content, or -1.
    int peek()
    {
        while (m_pos < m_lines.size() && isTrivia(m_lines[m_pos])) {
            m_pending << m_lines[m_pos] + (m_crlf.value(m_pos) ? "\r" : "");
            m_pos++;
        }
        if (m_pos >= m_lines.size()) {
            return -1;
        }
        const auto& line = m_lines[m_pos];
        const int indent = leadingSpaces(line);
        if (indent < line.size() && line[indent] == '\t') {
            fail(m_pos, QObject::tr("YAML can't be indented with tabs, only with spaces."));
            return -1;
        }
        return m_pos;
    }

    NodePtr parseMap(int indent)
    {
        auto node = Node::makeMap();
        while (true) {
            const int i = peek();
            if (i < 0) {
                break;
            }
            const auto line = m_lines[i];
            const int lineIndent = leadingSpaces(line);
            if (lineIndent < indent) {
                break;
            }
            if (lineIndent > indent) {
                fail(i, QObject::tr("This line is indented more than the keys before it."));
                return nullptr;
            }
            if (isListItem(line, lineIndent)) {
                fail(i, QObject::tr("A list item can't be here, among keys."));
                return nullptr;
            }
            if (line.mid(lineIndent).startsWith("? ")) {
                fail(i, QObject::tr("Complex keys (\"? \") aren't supported."));
                return nullptr;
            }
            const int colon = keyColon(line, lineIndent);
            if (colon < 0) {
                fail(i, QObject::tr("Expected \"key: value\"."));
                return nullptr;
            }
            Node::Entry entry;
            entry.before = takePending();
            entry.rawKey = line.mid(lineIndent, colon - lineIndent);
            entry.key = decodeKey(entry.rawKey);
            m_pos = i + 1;
            entry.value = parseValue(lineIndent, line.mid(colon + 1), i, entry.comment, entry.separator, true);
            if (!entry.value) {
                return nullptr;
            }
            node->m_entries.append(entry);
        }
        return m_error.isEmpty() ? node : nullptr;
    }

    NodePtr parseList(int indent)
    {
        auto node = Node::makeList();
        while (true) {
            const int i = peek();
            if (i < 0) {
                break;
            }
            const auto line = m_lines[i];
            const int lineIndent = leadingSpaces(line);
            if (lineIndent < indent) {
                break;
            }
            if (lineIndent > indent) {
                fail(i, QObject::tr("This line is indented more than the list items before it."));
                return nullptr;
            }
            if (!isListItem(line, lineIndent)) {
                // the next key of a map whose list is at the map's own indentation
                break;
            }
            Node::Item item;
            item.before = takePending();
            m_pos = i + 1;
            const auto rest = line.mid(lineIndent + 1);
            const int lead = leadingBlanks(rest);
            const auto content = rest.mid(lead);
            const int column = lineIndent + 1 + lead;
            if (!content.isEmpty() && (isListItem(content, 0) || keyColon(content, 0) >= 0)) {
                // "- - item" or "- key: value": the rest of the line starts a list or a map
                m_lines[i] = spaces(column) + content;
                m_pos = i;
                item.separator = rest.left(lead);
                item.value = isListItem(content, 0) ? parseList(column) : parseMap(column);
            } else {
                item.value = parseValue(lineIndent, rest, i, item.comment, item.separator, false);
            }
            if (!item.value) {
                return nullptr;
            }
            node->m_items.append(item);
        }
        return m_error.isEmpty() ? node : nullptr;
    }

    /// The value after "key:" or "-": on the same line, or a block on the lines after it
    NodePtr parseValue(int parentIndent, const QString& rest, int line, QString& comment, QString& separator, bool inMap)
    {
        const int lead = leadingBlanks(rest);
        const auto value = rest.mid(lead);
        if (value.isEmpty() || value.startsWith('#')) {
            // also keeps spaces at the end of the line
            comment = rest;
            const int next = peek();
            if (next >= 0) {
                const auto& nextLine = m_lines[next];
                const int nextIndent = leadingSpaces(nextLine);
                const bool item = isListItem(nextLine, nextIndent);
                if (nextIndent > parentIndent || (nextIndent == parentIndent && item && inMap)) {
                    auto child = item ? parseList(nextIndent) : parseMap(nextIndent);
                    if (child) {
                        child->m_indent = nextIndent - parentIndent;
                        if (inMap) {
                            (item ? m_listIndents : m_mapIndents)[nextIndent - parentIndent]++;
                        }
                    }
                    return child;
                }
            }
            return m_error.isEmpty() ? Node::makeNull() : nullptr;
        }
        separator = rest.left(lead);
        const auto first = value[0];
        if (first == '|' || first == '>') {
            return parseBlockScalar(parentIndent, value, line, comment);
        }
        if (first == '"' || first == '\'') {
            return parseQuoted(value, line, comment);
        }
        if (first == '[' || first == '{') {
            return parseFlow(value, line, comment);
        }
        return parsePlain(parentIndent, value, line, comment);
    }

    NodePtr parsePlain(int parentIndent, const QString& value, int line, QString& comment)
    {
        int hash = -1;
        for (int i = 1; i < value.size(); i++) {
            if (value[i] == '#' && isBlank(value[i - 1])) {
                hash = i;
                break;
            }
        }
        const auto text = trimmedRight(hash < 0 ? value : value.left(hash));
        if (hash >= 0) {
            comment = value.mid(text.size());
        }
        // spaces at the end stay as they were while the value doesn't change
        QStringList rawLines{ hash < 0 ? value : text };
        QStringList pieces{ text };
        // a long plain value may go on over the next lines, indented more than its key
        while (hash < 0 && m_pos < m_lines.size()) {
            const auto& next = m_lines[m_pos];
            if (isTrivia(next) || leadingSpaces(next) <= parentIndent) {
                break;
            }
            auto content = next.mid(leadingSpaces(next));
            if (keyColon(content, 0) >= 0 || isListItem(content, 0)) {
                fail(m_pos, QObject::tr("This line is indented as if it continued the value of line %1.").arg(line + 1));
                return nullptr;
            }
            for (int i = 1; i < content.size(); i++) {
                if (content[i] == '#' && isBlank(content[i - 1])) {
                    hash = i;
                    break;
                }
            }
            if (hash >= 0) {
                const auto kept = trimmedRight(content.left(hash));
                comment = content.mid(kept.size());
                rawLines << trimmedRight(next.left(next.size() - content.size() + kept.size()));
                content = kept;
            } else {
                rawLines << next;
            }
            pieces << content.trimmed();
            m_pos++;
        }
        auto node = Node::makeNull();
        node->m_raw = rawLines.join('\n');
        if (pieces.size() == 1 && (text == "~" || text == "null" || text == "Null" || text == "NULL")) {
            return node;
        }
        node->m_type = Node::Type::Scalar;
        node->m_text = pieces.join(' ');
        node->m_style = Node::Style::Plain;
        node->m_rawText = node->m_text;
        node->m_rawStyle = Node::Style::Plain;
        return node;
    }

    NodePtr parseQuoted(const QString& value, int line, QString& comment)
    {
        const auto quote = value[0];
        QStringList rawLines{ value };
        int close = closingQuote(value, 1, quote);
        while (close < 0) {
            if (m_pos >= m_lines.size()) {
                fail(line, QObject::tr("The quote isn't closed."));
                return nullptr;
            }
            rawLines << m_lines[m_pos++];
            close = closingQuote(rawLines.last(), 0, quote);
        }
        const auto after = rawLines.last().mid(close + 1);
        const auto afterText = after.trimmed();
        if (!afterText.isEmpty() && !(afterText.startsWith('#') && isBlank(after[0]))) {
            fail(line + rawLines.size() - 1, QObject::tr("Unexpected text after the closing quote."));
            return nullptr;
        }
        comment = afterText.isEmpty() ? QString() : after;
        rawLines.last() = rawLines.last().left(close + 1);
        const auto raw = rawLines.join('\n');

        auto node = Node::makeNull();
        node->m_type = Node::Type::Scalar;
        node->m_text = decodeQuoted(raw.mid(1, raw.size() - 2), quote);
        node->m_style = quote == '"' ? Node::Style::DoubleQuoted : Node::Style::SingleQuoted;
        // spaces after the closing quote stay while the value doesn't change
        node->m_raw = afterText.isEmpty() ? raw + after : raw;
        node->m_rawText = node->m_text;
        node->m_rawStyle = node->m_style;
        return node;
    }

    NodePtr parseBlockScalar(int parentIndent, const QString& value, int line, QString& comment)
    {
        enum class Chomping { Clip, Strip, Keep } chomping = Chomping::Clip;
        int explicitIndent = 0;
        int i = 1;
        for (; i < value.size() && !isBlank(value[i]); i++) {
            const auto c = value[i];
            if (c == '-') {
                chomping = Chomping::Strip;
            } else if (c == '+') {
                chomping = Chomping::Keep;
            } else if (c.isDigit() && c != '0') {
                explicitIndent = c.digitValue();
            } else {
                fail(line, QObject::tr("\"%1\" isn't a valid block scalar header.").arg(value.trimmed()));
                return nullptr;
            }
        }
        const auto after = value.mid(i);
        if (!after.trimmed().isEmpty() && !after.trimmed().startsWith('#')) {
            fail(line, QObject::tr("Unexpected text after \"%1\".").arg(value.left(i)));
            return nullptr;
        }
        const bool onlySpaces = after.trimmed().isEmpty();
        comment = onlySpaces ? QString() : after;

        int contentIndent = explicitIndent > 0 ? parentIndent + explicitIndent : -1;
        QList<int> lines;
        while (m_pos < m_lines.size()) {
            const auto& text = m_lines[m_pos];
            if (text.trimmed().isEmpty()) {
                lines << m_pos++;
                continue;
            }
            const int indent = leadingSpaces(text);
            if (contentIndent < 0) {
                if (indent <= parentIndent) {
                    break;
                }
                contentIndent = indent;
            }
            if (indent < contentIndent) {
                break;
            }
            lines << m_pos++;
        }
        // blank lines at the end separate it from what comes next
        int trailingEmpty = 0;
        while (!lines.isEmpty() && m_lines[lines.last()].trimmed().isEmpty()) {
            lines.removeLast();
            m_pos--;
            trailingEmpty++;
        }
        if (chomping == Chomping::Keep) {
            for (int k = 0; k < trailingEmpty; k++) {
                lines << m_pos++;
            }
        }

        QStringList content;
        QStringList rawLines{ onlySpaces ? value : value.left(i) };
        for (const int index : lines) {
            const auto& text = m_lines[index];
            content << (text.trimmed().isEmpty() ? QString() : text.mid(contentIndent));
            rawLines << text;
        }
        QString text;
        int keptEmpty = 0;
        if (chomping == Chomping::Keep) {
            while (!content.isEmpty() && content.last().isEmpty()) {
                content.removeLast();
                keptEmpty++;
            }
        }
        if (value[0] == '|') {
            text = content.join('\n');
        } else {
            bool first = true;
            bool previousMoreIndented = false;
            int empty = 0;
            for (const auto& piece : content) {
                if (piece.isEmpty()) {
                    empty++;
                    continue;
                }
                const bool moreIndented = isBlank(piece[0]);
                if (first) {
                    text = QString(empty, '\n') + piece;
                    first = false;
                } else if (!moreIndented && !previousMoreIndented) {
                    text += (empty == 0 ? QString(" ") : QString(empty, '\n')) + piece;
                } else {
                    text += QString(empty + 1, '\n') + piece;
                }
                previousMoreIndented = moreIndented;
                empty = 0;
            }
        }
        if (!content.isEmpty() && chomping != Chomping::Strip) {
            text += '\n';
        }
        if (chomping == Chomping::Keep) {
            text += QString(keptEmpty, '\n');
        }

        auto node = Node::makeNull();
        node->m_type = Node::Type::Scalar;
        node->m_text = text;
        node->m_style = value[0] == '|' ? Node::Style::Literal : Node::Style::Folded;
        node->m_raw = rawLines.join('\n');
        node->m_rawText = text;
        node->m_rawStyle = node->m_style;
        return node;
    }

    NodePtr parseFlow(const QString& value, int line, QString& comment);

    // flow collections: [a, b] and {a: b}, read from one string
    NodePtr flowValue(const QString& text, int& pos, const QString& stops);
    NodePtr flowList(const QString& text, int& pos);
    NodePtr flowMap(const QString& text, int& pos);
    QString flowError;

    QStringList m_lines;
    QList<bool> m_crlf;
    int m_pos = 0;
    QStringList m_pending;
    QString m_error;
    QMap<int, int> m_mapIndents;
    QMap<int, int> m_listIndents;
};

// --- writing -------------------------------------------------------------------------------------------------------------

class Writer {
   public:
    explicit Writer(const Document& document) : m_document(document), m_cr(document.m_newline == "\r\n" ? "\r" : "") {}

    /// comment and blank lines keep the line ending they had; lines with values get the file's usual one
    QStringList lines;

    void content(const QString& line) { lines << line + m_cr; }

    void writeMap(const Node& node, int indent, const QString* firstPrefix = nullptr)
    {
        bool first = true;
        for (const auto& entry : node.m_entries) {
            lines << entry.before;
            const auto prefix = first && firstPrefix ? *firstPrefix : spaces(indent);
            first = false;
            const auto key = entry.rawKey.isEmpty() ? encodeKey(entry.key) : entry.rawKey;
            const auto& value = *entry.value;
            const auto head = prefix + key + ":";
            if (isBlock(value)) {
                content(head + entry.comment);
                if (value.isMap()) {
                    writeMap(value, indent + (value.m_indent > 0 ? value.m_indent : m_document.m_mapIndent));
                } else {
                    writeList(value, indent + (value.m_indent >= 0 ? value.m_indent : m_document.m_listIndent));
                }
            } else {
                writeInline(head, entry.separator, value, entry.comment);
            }
        }
    }

    void writeList(const Node& node, int indent, const QString* firstPrefix = nullptr)
    {
        bool first = true;
        for (const auto& item : node.m_items) {
            lines << item.before;
            const auto dash = (first && firstPrefix ? *firstPrefix : spaces(indent)) + "-";
            first = false;
            const auto& value = *item.value;
            if (!isBlock(value)) {
                writeInline(dash, item.separator, value, item.comment);
                continue;
            }
            if (!item.comment.isEmpty()) {
                content(dash + item.comment);
                if (value.isMap()) {
                    writeMap(value, indent + 2);
                } else {
                    writeList(value, indent + 2);
                }
                continue;
            }
            const auto separator = item.separator.isEmpty() ? QString(" ") : item.separator;
            const auto prefix = dash + separator;
            const int childIndent = indent + 1 + separator.size();
            if (value.isMap()) {
                writeMap(value, childIndent, &prefix);
            } else {
                writeList(value, childIndent, &prefix);
            }
        }
    }

    /// A non-empty map or list that is written over lines of its own
    static bool isBlock(const Node& node)
    {
        if (node.isMap()) {
            return !node.m_entries.isEmpty() && !(node.m_flow && isFlowOnly(node));
        }
        if (node.isList()) {
            return !node.m_items.isEmpty() && !(node.m_flow && isFlowOnly(node));
        }
        return false;
    }

    /// Whether a flow collection only holds what can stay in flow style
    static bool isFlowOnly(const Node& node)
    {
        for (const auto& entry : node.m_entries) {
            if (!isFlowChild(*entry.value)) {
                return false;
            }
        }
        for (const auto& item : node.m_items) {
            if (!isFlowChild(*item.value)) {
                return false;
            }
        }
        return true;
    }

    static bool isFlowChild(const Node& node)
    {
        if (node.isScalar()) {
            return !node.m_text.contains('\n') || node.m_style == Node::Style::DoubleQuoted;
        }
        if (node.isMap() || node.isList()) {
            return node.size() == 0 || (node.m_flow && isFlowOnly(node));
        }
        return true;
    }

    static QString scalarText(const Node& node)
    {
        if (!node.m_raw.isEmpty() && node.m_text == node.m_rawText && node.m_style == node.m_rawStyle) {
            return node.m_raw;
        }
        switch (node.m_style) {
            case Node::Style::Plain:
                // set as a plain number or boolean, or checked to be plain text when it was set
                return node.m_text;
            case Node::Style::SingleQuoted:
                return quote(node.m_text, Node::Style::SingleQuoted);
            default:
                return doubleQuote(node.m_text);
        }
    }

    /// A value written on the line of its key or dash; it can go over several lines
    static QString inlineText(const Node& node)
    {
        switch (node.type()) {
            case Node::Type::Null:
                return node.m_raw;
            case Node::Type::Scalar:
                return scalarText(node);
            case Node::Type::List:
            case Node::Type::Map: {
                if (node.size() == 0 && !node.m_flow) {
                    return node.isMap() ? "{}" : "[]";
                }
                const auto text = flowText(node);
                return text == node.m_rawCanonical && !node.m_raw.isEmpty() ? node.m_raw : text;
            }
        }
        return {};
    }

    static QString flowText(const Node& node)
    {
        auto child = [](const Node& value) -> QString {
            if (value.isNull()) {
                return value.m_raw.isEmpty() ? QString("null") : value.m_raw;
            }
            if (value.isScalar()) {
                if (value.m_style == Node::Style::Plain) {
                    // flow collections can't hold these in plain text
                    for (const auto c : value.m_text) {
                        if (c == ',' || c == '[' || c == ']' || c == '{' || c == '}') {
                            return doubleQuote(value.m_text);
                        }
                    }
                }
                const auto text = scalarText(value);
                return text.contains('\n') ? doubleQuote(value.m_text) : text;
            }
            return flowText(value);
        };
        QStringList parts;
        if (node.isList()) {
            for (const auto& item : node.m_items) {
                parts << child(*item.value);
            }
            return "[" + parts.join(", ") + "]";
        }
        for (const auto& entry : node.m_entries) {
            const auto key = entry.rawKey.isEmpty() ? encodeKey(entry.key) : entry.rawKey.trimmed();
            parts << key + ": " + child(*entry.value);
        }
        return "{" + parts.join(", ") + "}";
    }

   private:
    void writeInline(const QString& head, const QString& separator, const Node& value, const QString& comment)
    {
        const auto text = inlineText(value);
        if (text.isEmpty()) {
            content(head + comment);
            return;
        }
        // spaces kept after an empty value don't belong after one that was filled in
        const auto after = comment.trimmed().isEmpty() ? QString() : comment;
        const auto gap = separator.isEmpty() ? QString(" ") : separator;
        const auto parts = text.split('\n');
        if (parts.size() == 1) {
            content(head + gap + text + after);
            return;
        }
        // the comment of a block scalar is on its first line, after | or >
        const bool header = value.isScalar() && (value.m_style == Node::Style::Literal || value.m_style == Node::Style::Folded);
        content(head + gap + parts[0] + (header ? after : QString()));
        for (int i = 1; i < parts.size(); i++) {
            content(parts[i] + (!header && i == parts.size() - 1 ? after : QString()));
        }
    }

    const Document& m_document;
    const QString m_cr;
};

NodePtr Parser::parseFlow(const QString& value, int line, QString& comment)
{
    // the collection ends where its brackets close, which may be some lines later
    QStringList rawLines{ value };
    int depth = 0;
    QChar quote;
    int end = -1;
    int start = 0;
    while (end < 0) {
        const auto& text = rawLines.last();
        for (int i = start; i < text.size(); i++) {
            const auto c = text[i];
            if (!quote.isNull()) {
                if (quote == '"' && c == '\\') {
                    i++;
                } else if (c == quote) {
                    if (quote == '\'' && i + 1 < text.size() && text[i + 1] == '\'') {
                        i++;
                    } else {
                        quote = QChar();
                    }
                }
                continue;
            }
            if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '[' || c == '{') {
                depth++;
            } else if (c == ']' || c == '}') {
                if (--depth == 0) {
                    end = i;
                    break;
                }
            }
        }
        if (end >= 0) {
            break;
        }
        if (m_pos >= m_lines.size()) {
            fail(line, QObject::tr("The brackets aren't closed."));
            return nullptr;
        }
        rawLines << m_lines[m_pos++];
        start = 0;
    }
    const auto after = rawLines.last().mid(end + 1);
    const auto afterText = after.trimmed();
    if (!afterText.isEmpty() && !afterText.startsWith('#')) {
        fail(line + rawLines.size() - 1, QObject::tr("Unexpected text after the closing bracket."));
        return nullptr;
    }
    comment = afterText.isEmpty() ? QString() : after;
    rawLines.last() = rawLines.last().left(end + 1);
    const auto raw = rawLines.join('\n');
    const auto trailingSpaces = afterText.isEmpty() ? after : QString();

    QString flat = raw;
    flat.replace('\n', ' ');
    int pos = 0;
    flowError.clear();
    auto node = flowValue(flat, pos, QString());
    if (!node || !flowError.isEmpty()) {
        fail(line, flowError.isEmpty() ? QObject::tr("This list or map can't be read.") : flowError);
        return nullptr;
    }
    node->m_raw = raw + trailingSpaces;
    node->m_rawCanonical = Writer::flowText(*node);
    return node;
}

NodePtr Parser::flowValue(const QString& text, int& pos, const QString& stops)
{
    while (pos < text.size() && text[pos].isSpace()) {
        pos++;
    }
    if (pos >= text.size()) {
        return Node::makeNull();
    }
    const auto c = text[pos];
    if (c == '[') {
        return flowList(text, pos);
    }
    if (c == '{') {
        return flowMap(text, pos);
    }
    auto node = Node::makeNull();
    if (c == '"' || c == '\'') {
        const int close = closingQuote(text, pos + 1, c);
        if (close < 0) {
            flowError = QObject::tr("A quote isn't closed.");
            return nullptr;
        }
        node->m_type = Node::Type::Scalar;
        node->m_raw = text.mid(pos, close - pos + 1);
        node->m_text = decodeQuoted(text.mid(pos + 1, close - pos - 1), c);
        node->m_style = c == '"' ? Node::Style::DoubleQuoted : Node::Style::SingleQuoted;
        pos = close + 1;
    } else {
        const int start = pos;
        while (pos < text.size()) {
            const auto d = text[pos];
            if (stops.contains(d)) {
                break;
            }
            if (d == ':' && (pos + 1 >= text.size() || text[pos + 1].isSpace() || QString(",]}").contains(text[pos + 1]))) {
                break;
            }
            pos++;
        }
        const auto plain = text.mid(start, pos - start).trimmed();
        if (plain.isEmpty()) {
            return node;
        }
        node->m_type = Node::Type::Scalar;
        node->m_text = plain;
        node->m_raw = plain;
        node->m_style = Node::Style::Plain;
    }
    node->m_rawText = node->m_text;
    node->m_rawStyle = node->m_style;
    return node;
}

NodePtr Parser::flowList(const QString& text, int& pos)
{
    auto node = Node::makeList();
    node->m_flow = true;
    pos++;
    while (true) {
        while (pos < text.size() && text[pos].isSpace()) {
            pos++;
        }
        if (pos >= text.size()) {
            flowError = QObject::tr("A list isn't closed with ].");
            return nullptr;
        }
        if (text[pos] == ']') {
            pos++;
            return node;
        }
        auto value = flowValue(text, pos, ",]");
        if (!value) {
            return nullptr;
        }
        Node::Item item;
        item.value = value;
        node->m_items.append(item);
        while (pos < text.size() && text[pos].isSpace()) {
            pos++;
        }
        if (pos < text.size() && text[pos] == ',') {
            pos++;
        } else if (pos >= text.size() || text[pos] != ']') {
            flowError = QObject::tr("Expected , or ] in a list.");
            return nullptr;
        }
    }
}

NodePtr Parser::flowMap(const QString& text, int& pos)
{
    auto node = Node::makeMap();
    node->m_flow = true;
    pos++;
    while (true) {
        while (pos < text.size() && text[pos].isSpace()) {
            pos++;
        }
        if (pos >= text.size()) {
            flowError = QObject::tr("A map isn't closed with }.");
            return nullptr;
        }
        if (text[pos] == '}') {
            pos++;
            return node;
        }
        const int keyStart = pos;
        auto key = flowValue(text, pos, ",}");
        if (!key || !(key->isScalar() || key->isNull())) {
            if (flowError.isEmpty()) {
                flowError = QObject::tr("The keys of a map must be text.");
            }
            return nullptr;
        }
        Node::Entry entry;
        entry.key = key->text();
        entry.rawKey = text.mid(keyStart, pos - keyStart).trimmed();
        while (pos < text.size() && text[pos].isSpace()) {
            pos++;
        }
        if (pos < text.size() && text[pos] == ':') {
            pos++;
            entry.value = flowValue(text, pos, ",}");
            if (!entry.value) {
                return nullptr;
            }
        } else {
            entry.value = Node::makeNull();
        }
        node->m_entries.append(entry);
        while (pos < text.size() && text[pos].isSpace()) {
            pos++;
        }
        if (pos < text.size() && text[pos] == ',') {
            pos++;
        } else if (pos >= text.size() || text[pos] != '}') {
            flowError = QObject::tr("Expected , or } in a map.");
            return nullptr;
        }
    }
}

// --- nodes ---------------------------------------------------------------------------------------------------------------

NodePtr Node::makeNull()
{
    return std::make_shared<Node>();
}

NodePtr Node::makeScalar(const QString& text, Style style)
{
    auto node = makeNull();
    node->setText(text, style);
    return node;
}

NodePtr Node::makeList(const QStringList& texts)
{
    auto node = makeNull();
    node->m_type = Type::List;
    node->setStrings(texts);
    return node;
}

NodePtr Node::makeMap()
{
    auto node = makeNull();
    node->m_type = Type::Map;
    return node;
}

NodePtr Node::clone() const
{
    auto node = std::make_shared<Node>(*this);
    for (auto& entry : node->m_entries) {
        entry.value = entry.value->clone();
    }
    for (auto& item : node->m_items) {
        item.value = item.value->clone();
    }
    return node;
}

void Node::clearContent()
{
    m_entries.clear();
    m_items.clear();
    m_text.clear();
    m_raw.clear();
    m_rawText.clear();
    m_rawCanonical.clear();
    m_flow = false;
    m_indent = -1;
}

void Node::becomeMap()
{
    if (m_type != Type::Map) {
        clearContent();
        m_type = Type::Map;
    }
}

void Node::becomeList()
{
    if (m_type != Type::List) {
        clearContent();
        m_type = Type::List;
    }
}

QString Node::text() const
{
    return m_type == Type::Scalar ? m_text : QString();
}

std::optional<bool> Node::toBool() const
{
    if (m_type != Type::Scalar) {
        return std::nullopt;
    }
    const auto text = m_text.trimmed().toLower();
    if (text == "true" || text == "yes" || text == "on") {
        return true;
    }
    if (text == "false" || text == "no" || text == "off") {
        return false;
    }
    return std::nullopt;
}

std::optional<qint64> Node::toInt() const
{
    if (m_type != Type::Scalar) {
        return std::nullopt;
    }
    bool ok = false;
    const auto value = m_text.trimmed().toLongLong(&ok);
    if (ok) {
        return value;
    }
    // 1000.0
    const auto number = m_text.trimmed().toDouble(&ok);
    if (ok && number == static_cast<double>(static_cast<qint64>(number))) {
        return static_cast<qint64>(number);
    }
    return std::nullopt;
}

std::optional<double> Node::toDouble() const
{
    if (m_type != Type::Scalar) {
        return std::nullopt;
    }
    bool ok = false;
    const auto value = m_text.trimmed().toDouble(&ok);
    return ok ? std::optional<double>(value) : std::nullopt;
}

void Node::setText(const QString& text, Style styleIfNew)
{
    if (m_type == Type::Scalar && m_text == text) {
        return;
    }
    auto style = m_type == Type::Scalar ? m_style : styleIfNew;
    if (m_type != Type::Scalar) {
        clearContent();
        m_type = Type::Scalar;
    }
    if (style == Style::Literal || style == Style::Folded) {
        style = Style::DoubleQuoted;
    }
    if (style == Style::Plain && !isPlainSafe(text)) {
        style = Style::DoubleQuoted;
    }
    if (style == Style::SingleQuoted && hasControl(text)) {
        style = Style::DoubleQuoted;
    }
    m_text = text;
    m_style = style;
}

void Node::setBool(bool value)
{
    if (m_type == Type::Scalar && m_style == Style::Plain && toBool() == value) {
        return;
    }
    clearContent();
    m_type = Type::Scalar;
    m_text = value ? "true" : "false";
    m_style = Style::Plain;
}

void Node::setInt(qint64 value)
{
    if (m_type == Type::Scalar && m_style == Style::Plain && toInt() == value) {
        return;
    }
    clearContent();
    m_type = Type::Scalar;
    m_text = QString::number(value);
    m_style = Style::Plain;
}

void Node::setDouble(double value)
{
    if (m_type == Type::Scalar && m_style == Style::Plain && toDouble() == value) {
        return;
    }
    clearContent();
    m_type = Type::Scalar;
    m_text = QString::number(value, 'g', 15);
    m_style = Style::Plain;
}

void Node::setNumber(const QString& text)
{
    if (m_type == Type::Scalar && m_style == Style::Plain && m_text == text) {
        return;
    }
    clearContent();
    m_type = Type::Scalar;
    m_text = text;
    m_style = Style::Plain;
}

void Node::setNull()
{
    clearContent();
    m_type = Type::Null;
}

int Node::size() const
{
    if (m_type == Type::Map) {
        return m_entries.size();
    }
    if (m_type == Type::List) {
        return m_items.size();
    }
    return 0;
}

NodePtr Node::item(int index) const
{
    if (m_type != Type::List || index < 0 || index >= m_items.size()) {
        return nullptr;
    }
    return m_items[index].value;
}

QStringList Node::strings() const
{
    if (m_type == Type::Scalar) {
        return { m_text };
    }
    QStringList texts;
    for (const auto& item : m_items) {
        texts << item.value->text();
    }
    return texts;
}

void Node::setStrings(const QStringList& texts)
{
    if (m_type != Type::List) {
        becomeList();
    }
    // new items are quoted like the ones there are
    auto style = Style::DoubleQuoted;
    for (const auto& item : m_items) {
        if (item.value->isScalar()) {
            style = item.value->m_style;
        }
    }
    for (int i = 0; i < texts.size(); i++) {
        if (i < m_items.size()) {
            m_items[i].value->setText(texts[i], style);
        } else {
            Item item;
            item.value = makeNull();
            item.value->setText(texts[i], style);
            m_items.append(item);
        }
    }
    while (m_items.size() > texts.size()) {
        m_items.removeLast();
    }
}

void Node::appendItem(NodePtr value)
{
    becomeList();
    Item item;
    item.value = std::move(value);
    m_items.append(item);
}

void Node::removeItem(int index)
{
    if (m_type == Type::List && index >= 0 && index < m_items.size()) {
        m_items.removeAt(index);
    }
}

QStringList Node::keys() const
{
    QStringList keys;
    for (const auto& entry : m_entries) {
        if (!keys.contains(entry.key)) {
            keys << entry.key;
        }
    }
    return keys;
}

bool Node::contains(const QString& key) const
{
    return indexOf(key) >= 0;
}

int Node::indexOf(const QString& key) const
{
    if (m_type != Type::Map) {
        return -1;
    }
    // like Java's YAML readers, the last of duplicate keys counts
    for (int i = m_entries.size() - 1; i >= 0; i--) {
        if (m_entries[i].key == key) {
            return i;
        }
    }
    return -1;
}

QString Node::comment(const QString& key) const
{
    const int index = indexOf(key);
    if (index < 0) {
        return {};
    }
    const auto& entry = m_entries[index];
    QStringList lines;
    // lines above an empty one are about the whole file or the entries before
    for (auto it = entry.before.crbegin(); it != entry.before.crend() && !it->trimmed().isEmpty(); ++it) {
        lines.prepend(it->trimmed());
    }
    lines.append(entry.comment.trimmed());

    static const QRegularExpression s_signs("^#+ ?");
    static const QRegularExpression s_word(R"([\p{L}\p{N}])", QRegularExpression::UseUnicodePropertiesOption);
    for (auto& line : lines) {
        line.remove(s_signs);
    }
    // rows of dashes and such only separate things
    lines.removeIf([](const QString& line) { return !line.contains(s_word); });
    return lines.join('\n');
}

NodePtr Node::get(const QString& key) const
{
    const int index = indexOf(key);
    return index >= 0 ? m_entries[index].value : nullptr;
}

NodePtr Node::child(const QString& key)
{
    becomeMap();
    if (auto value = get(key)) {
        return value;
    }
    return insert(-1, key, makeNull());
}

NodePtr Node::insert(int index, const QString& key, NodePtr value)
{
    becomeMap();
    const int existing = indexOf(key);
    if (existing >= 0) {
        m_entries[existing].value = value;
        return value;
    }
    Entry entry;
    entry.key = key;
    entry.value = value;
    if (index < 0 || index > m_entries.size()) {
        index = m_entries.size();
    }
    m_entries.insert(index, entry);
    return value;
}

bool Node::remove(const QString& key)
{
    if (m_type != Type::Map) {
        return false;
    }
    bool removed = false;
    for (int i = m_entries.size() - 1; i >= 0; i--) {
        if (m_entries[i].key == key) {
            m_entries.removeAt(i);
            removed = true;
        }
    }
    return removed;
}

bool Node::rename(const QString& from, const QString& to)
{
    if (from == to) {
        return contains(from);
    }
    const int index = indexOf(from);
    if (index < 0 || contains(to)) {
        return false;
    }
    m_entries[index].key = to;
    m_entries[index].rawKey.clear();
    return true;
}

void Node::move(int from, int to)
{
    const int count = size();
    if (from < 0 || from >= count || to < 0 || to >= count || from == to) {
        return;
    }
    if (m_type == Type::Map) {
        m_entries.move(from, to);
    } else if (m_type == Type::List) {
        m_items.move(from, to);
    }
}

NodePtr Node::at(const QStringList& path) const
{
    auto node = std::const_pointer_cast<Node>(shared_from_this());
    for (const auto& key : path) {
        node = node->get(key);
        if (!node) {
            return nullptr;
        }
    }
    return node;
}

NodePtr Node::ensure(const QStringList& path)
{
    auto node = shared_from_this();
    for (const auto& key : path) {
        node = node->child(key);
    }
    return node;
}

bool Node::removeAt(const QStringList& path)
{
    if (path.isEmpty()) {
        return false;
    }
    auto parent = at(path.mid(0, path.size() - 1));
    return parent && parent->remove(path.last());
}

// --- documents -----------------------------------------------------------------------------------------------------------

Document::Document() : m_root(Node::makeMap()) {}

std::optional<Document> Document::parse(const QString& text, QString* error)
{
    auto content = text;
    if (content.startsWith(QChar(0xfeff))) {
        content.remove(0, 1);
    }
    Document document;
    document.m_finalNewline = content.isEmpty() || content.endsWith('\n');
    auto lines = content.split('\n');
    if (content.endsWith('\n') || content.isEmpty()) {
        lines.removeLast();
    }
    // files can mix line endings (Paper writes its header comments with \r\n and the rest with \n)
    QList<bool> crlf;
    int crlfValues = 0;
    int lfValues = 0;
    int crlfAll = 0;
    for (int i = 0; i < lines.size(); i++) {
        auto& line = lines[i];
        const bool cr = line.endsWith('\r') && (i < lines.size() - 1 || document.m_finalNewline);
        if (cr) {
            line.chop(1);
            crlfAll++;
        }
        crlf << cr;
        if (!isTrivia(line)) {
            (cr ? crlfValues : lfValues)++;
        }
    }
    document.m_newline = (crlfValues + lfValues > 0 ? crlfValues > lfValues : crlfAll * 2 > lines.size()) ? "\r\n" : "\n";
    Parser parser(lines, crlf);
    if (!parser.parse(document)) {
        if (error) {
            *error = parser.error();
        }
        return std::nullopt;
    }
    return document;
}

QString Document::serialize() const
{
    Writer writer(*this);
    if (m_root->isMap() && m_root->size() == 0 && m_root->m_flow) {
        writer.content(spaces(m_rootIndent) + "{}");
    } else {
        writer.writeMap(*m_root, m_rootIndent);
    }
    const auto lines = writer.lines + m_end;
    if (lines.isEmpty()) {
        return {};
    }
    auto text = lines.join('\n');
    if (m_finalNewline) {
        text += '\n';
    } else if (text.endsWith('\r')) {
        text.chop(1);
    }
    return text;
}

bool isPlainSafe(const QString& text)
{
    if (text.isEmpty() || text != text.trimmed() || specialWords().contains(text)) {
        return false;
    }
    static const QString s_indicators = "-?:,[]{}#&*!|>'\"%@`";
    const auto first = text[0];
    if (s_indicators.contains(first) || first.isDigit() || first == '.' || first == '+') {
        // indicators, and what could be read as a number
        return false;
    }
    if (text.contains(": ") || text.contains(" #") || text.endsWith(':') || text.contains('\t')) {
        return false;
    }
    return !hasControl(text);
}

QString quote(const QString& text, Node::Style style)
{
    if (style == Node::Style::Plain && isPlainSafe(text)) {
        return text;
    }
    if (style == Node::Style::SingleQuoted && !hasControl(text)) {
        return "'" + QString(text).replace("'", "''") + "'";
    }
    return doubleQuote(text);
}

}  // namespace Server::Yaml
