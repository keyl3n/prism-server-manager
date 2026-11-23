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

#include "TabPluginTextEditor.h"

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextBlock>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace TabPluginUi {

using Server::TabPlugin::TextRun;

namespace {
// what the editor keeps in the formats of its text, besides font and color
enum Property {
    ColorProperty = QTextFormat::UserProperty + 1,  //!< the chosen color, invalid for none
    GradientProperty,                               //!< the number of the gradient, 0 for none
    GradientFromProperty,
    GradientToProperty,
    ObfuscatedProperty,
};

const QColor s_defaultText(Qt::white);
const QColor s_obfuscated(0x50, 0x50, 0x55);
const QString s_codeMime = "application/x-prism-server-manager-tab-text";

/// the colors of the last gradient, offered for the next one
QColor s_gradientFrom("#ffaa00");
QColor s_gradientTo("#ff55ff");
/// whether fields show their codes instead of the visual editor
bool s_showCodes = false;

QTextCharFormat formatFor(const TextRun& run, int gradient)
{
    QTextCharFormat format;
    format.setProperty(ColorProperty, gradient ? QColor() : run.color.value_or(QColor()));
    format.setForeground(run.color.value_or(s_defaultText));
    format.setProperty(GradientProperty, gradient);
    format.setProperty(GradientFromProperty, gradient ? run.gradientFrom.value_or(QColor()) : QColor());
    format.setProperty(GradientToProperty, gradient ? run.gradientTo.value_or(QColor()) : QColor());
    format.setFontWeight(run.bold ? QFont::Bold : QFont::Normal);
    format.setFontItalic(run.italic);
    format.setFontUnderline(run.underline);
    format.setFontStrikeOut(run.strikethrough);
    format.setProperty(ObfuscatedProperty, run.obfuscated);
    format.setBackground(run.obfuscated ? QBrush(s_obfuscated) : QBrush(Qt::NoBrush));
    return format;
}

TextRun runFor(const QString& text, const QTextCharFormat& format)
{
    TextRun run;
    run.text = text;
    run.gradient = format.intProperty(GradientProperty);
    const auto from = format.property(GradientFromProperty).value<QColor>();
    const auto to = format.property(GradientToProperty).value<QColor>();
    if (run.gradient && from.isValid() && to.isValid()) {
        run.gradientFrom = from;
        run.gradientTo = to;
        run.color = format.foreground().color();
    } else {
        run.gradient = 0;
        const auto color = format.property(ColorProperty).value<QColor>();
        if (color.isValid()) {
            run.color = color;
        }
    }
    run.bold = format.fontWeight() >= QFont::Bold;
    run.italic = format.fontItalic();
    run.underline = format.fontUnderline();
    run.strikethrough = format.fontStrikeOut();
    run.obfuscated = format.boolProperty(ObfuscatedProperty);
    return run;
}

QIcon swatch(const QColor& color)
{
    QPixmap pixmap(14, 14);
    pixmap.fill(color);
    QPainter painter(&pixmap);
    painter.setPen(QColor(0x80, 0x80, 0x80));
    painter.drawRect(0, 0, 13, 13);
    return QIcon(pixmap);
}
}  // namespace

// --- the editor ----------------------------------------------------------------------------------------------------------

MinecraftTextEdit::MinecraftTextEdit(bool multiLine, QWidget* parent) : QTextEdit(parent), m_multiLine(multiLine)
{
    setAcceptRichText(false);
    setLineWrapMode(QTextEdit::NoWrap);
    setTabChangesFocus(true);
    setStyleSheet(
        "QTextEdit { background-color: #1d1d20; color: #ffffff; selection-background-color: #3d6fb0; selection-color: #ffffff; }");
    if (!multiLine) {
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        document()->setDocumentMargin(3);
        setFixedHeight(QFontMetrics(QFont(font().family(), font().pointSize(), QFont::Bold)).lineSpacing() + 2 * frameWidth() + 10);
    } else {
        setMinimumHeight(fontMetrics().lineSpacing() * 6 + 16);
    }
    m_recolor = new QTimer(this);
    m_recolor->setSingleShot(true);
    m_recolor->setInterval(40);
    connect(m_recolor, &QTimer::timeout, this, &MinecraftTextEdit::recolorGradients);
    connect(document(), &QTextDocument::contentsChanged, this, [this] {
        if (m_setting) {
            return;
        }
        m_recolor->start();
        emit edited();
    });
}

void MinecraftTextEdit::setCodeLines(const QStringList& lines)
{
    m_setting = true;
    m_originals = m_multiLine ? lines : QStringList{ lines.join(' ') };
    m_originalKeys.clear();
    for (const auto& line : m_originals) {
        m_originalKeys << Server::TabPlugin::lookKey(Server::TabPlugin::format(line));
    }
    document()->setUndoRedoEnabled(false);
    document()->clear();
    QTextCursor cursor(document());
    for (int i = 0; i < m_originals.size(); i++) {
        if (i > 0) {
            cursor.insertBlock();
        }
        insertRuns(cursor, Server::TabPlugin::format(m_originals[i]));
    }
    alignLines();
    document()->setUndoRedoEnabled(true);
    // typing goes on in the look of the end
    moveCursor(QTextCursor::End);
    m_setting = false;
}

QStringList MinecraftTextEdit::codeLines() const
{
    if (document()->isEmpty()) {
        return m_multiLine ? QStringList() : QStringList{ QString() };
    }
    QStringList lines;
    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        const auto blockRuns = runs(block);
        const auto key = Server::TabPlugin::lookKey(blockRuns);
        const auto index = lines.size();
        // lines that look as they did keep their codes, even if they moved
        if (index < m_originalKeys.size() && m_originalKeys[index] == key) {
            lines << m_originals[index];
        } else if (const auto found = m_originalKeys.indexOf(key); found >= 0) {
            lines << m_originals[found];
        } else {
            lines << Server::TabPlugin::toCode(blockRuns);
        }
    }
    return m_multiLine ? lines : QStringList{ lines.join(' ') };
}

void MinecraftTextEdit::setCentered(bool centered)
{
    m_centered = centered;
    const bool setting = m_setting;
    m_setting = true;
    alignLines();
    m_setting = setting;
}

void MinecraftTextEdit::alignLines()
{
    QTextCursor cursor(document());
    cursor.select(QTextCursor::Document);
    QTextBlockFormat format;
    format.setAlignment(m_centered ? Qt::AlignHCenter : Qt::AlignLeft);
    cursor.mergeBlockFormat(format);
}

QList<TextRun> MinecraftTextEdit::runs(const QTextBlock& block, int from, int to) const
{
    QList<TextRun> result;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto fragment = it.fragment();
        if (!fragment.isValid()) {
            continue;
        }
        const int start = qMax(fragment.position(), from);
        const int end = qMin(fragment.position() + fragment.length(), to);
        if (start >= end) {
            continue;
        }
        auto text = fragment.text().mid(start - fragment.position(), end - start);
        text.replace(QChar::LineSeparator, ' ');
        text.remove(QChar::ObjectReplacementCharacter);
        result << runFor(text, fragment.charFormat());
    }
    return result;
}

void MinecraftTextEdit::insertRuns(QTextCursor& cursor, const QList<TextRun>& runs)
{
    // the gradients get numbers of their own in this document
    QHash<int, int> gradients;
    for (const auto& run : runs) {
        int gradient = 0;
        if (run.gradient) {
            if (!gradients.contains(run.gradient)) {
                gradients.insert(run.gradient, ++m_gradients);
            }
            gradient = gradients.value(run.gradient);
        }
        cursor.insertText(run.text, formatFor(run, gradient));
    }
}

void MinecraftTextEdit::mergeFormat(const QTextCharFormat& format)
{
    // applies to the selection, and to what is typed next
    mergeCurrentCharFormat(format);
    setFocus();
}

void MinecraftTextEdit::applyColor(const std::optional<QColor>& color)
{
    QTextCharFormat format;
    format.setProperty(ColorProperty, color.value_or(QColor()));
    format.setForeground(color.value_or(s_defaultText));
    format.setProperty(GradientProperty, 0);
    mergeFormat(format);
}

void MinecraftTextEdit::applyGradient(const QColor& from, const QColor& to)
{
    auto cursor = textCursor();
    if (!cursor.hasSelection()) {
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    }
    if (!cursor.hasSelection()) {
        return;
    }
    QTextCharFormat format;
    format.setProperty(ColorProperty, QColor());
    format.setProperty(GradientProperty, ++m_gradients);
    format.setProperty(GradientFromProperty, from);
    format.setProperty(GradientToProperty, to);
    format.setForeground(from);
    cursor.mergeCharFormat(format);
    recolorGradients();
    setFocus();
}

void MinecraftTextEdit::applyStyle(Style style, bool on)
{
    QTextCharFormat format;
    switch (style) {
        case Style::Bold:
            format.setFontWeight(on ? QFont::Bold : QFont::Normal);
            break;
        case Style::Italic:
            format.setFontItalic(on);
            break;
        case Style::Underline:
            format.setFontUnderline(on);
            break;
        case Style::Strikethrough:
            format.setFontStrikeOut(on);
            break;
        case Style::Obfuscated:
            format.setProperty(ObfuscatedProperty, on);
            format.setBackground(on ? QBrush(s_obfuscated) : QBrush(Qt::NoBrush));
            break;
    }
    mergeFormat(format);
}

bool MinecraftTextEdit::hasStyle(Style style) const
{
    const auto format = currentCharFormat();
    switch (style) {
        case Style::Bold:
            return format.fontWeight() >= QFont::Bold;
        case Style::Italic:
            return format.fontItalic();
        case Style::Underline:
            return format.fontUnderline();
        case Style::Strikethrough:
            return format.fontStrikeOut();
        case Style::Obfuscated:
            return format.boolProperty(ObfuscatedProperty);
    }
    return false;
}

std::optional<QColor> MinecraftTextEdit::currentColor() const
{
    const auto run = runFor({}, currentCharFormat());
    return run.color;
}

void MinecraftTextEdit::clearFormatting()
{
    mergeFormat(formatFor(TextRun(), 0));
}

void MinecraftTextEdit::insertCode(const QString& code)
{
    auto cursor = textCursor();
    cursor.beginEditBlock();
    const auto lines = code.split('\n');
    for (int i = 0; i < lines.size(); i++) {
        if (i > 0) {
            cursor.insertBlock();
        }
        if (Server::TabPlugin::plainText(lines[i]) == lines[i]) {
            cursor.insertText(lines[i]);
        } else {
            insertRuns(cursor, Server::TabPlugin::format(lines[i]));
        }
    }
    cursor.endEditBlock();
    setTextCursor(cursor);
}

void MinecraftTextEdit::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!m_multiLine) {
            // lets a dialog take it as OK
            event->ignore();
            return;
        }
        // a new line, never a line break within one
        auto cursor = textCursor();
        cursor.insertBlock();
        setTextCursor(cursor);
        ensureCursorVisible();
        return;
    }
    QTextEdit::keyPressEvent(event);
}

bool MinecraftTextEdit::canInsertFromMimeData(const QMimeData* source) const
{
    return source->hasFormat(s_codeMime) || source->hasText();
}

void MinecraftTextEdit::insertFromMimeData(const QMimeData* source)
{
    auto code = source->hasFormat(s_codeMime) ? QString::fromUtf8(source->data(s_codeMime)) : source->text();
    code.replace("\r\n", "\n");
    if (!m_multiLine) {
        code.replace('\n', ' ');
    }
    insertCode(code);
}

QMimeData* MinecraftTextEdit::createMimeDataFromSelection() const
{
    const auto cursor = textCursor();
    if (!cursor.hasSelection()) {
        return QTextEdit::createMimeDataFromSelection();
    }
    // copies the codes, so the text can go into a config file or another field
    const int start = cursor.selectionStart();
    const int end = cursor.selectionEnd();
    QStringList lines;
    for (auto block = document()->findBlock(start); block.isValid() && block.position() <= end; block = block.next()) {
        lines << Server::TabPlugin::toCode(runs(block, start, end));
    }
    const auto code = lines.join('\n');
    auto* data = new QMimeData();
    data->setText(code);
    data->setData(s_codeMime, code.toUtf8());
    return data;
}

void MinecraftTextEdit::recolorGradients()
{
    // typing into a gradient spreads it over the new characters too
    const bool setting = m_setting;
    m_setting = true;
    QTextCursor cursor(document());
    bool editing = false;
    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        QMap<int, QList<int>> positions;
        QHash<int, QList<QColor>> stops;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            const auto format = fragment.charFormat();
            const int gradient = format.intProperty(GradientProperty);
            if (!fragment.isValid() || !gradient) {
                continue;
            }
            stops.insert(gradient,
                         { format.property(GradientFromProperty).value<QColor>(), format.property(GradientToProperty).value<QColor>() });
            for (int i = 0; i < fragment.length(); i++) {
                positions[gradient] << fragment.position() + i;
            }
        }
        for (auto it = positions.begin(); it != positions.end(); ++it) {
            const auto& chars = it.value();
            for (int i = 0; i < chars.size(); i++) {
                const auto color = Server::TabPlugin::gradientColor(stops.value(it.key()), i, chars.size());
                cursor.setPosition(chars[i]);
                cursor.setPosition(chars[i] + 1, QTextCursor::KeepAnchor);
                if (cursor.charFormat().foreground().color() == color) {
                    continue;
                }
                if (!editing) {
                    cursor.joinPreviousEditBlock();
                    editing = true;
                }
                QTextCharFormat format;
                format.setForeground(color);
                cursor.mergeCharFormat(format);
            }
        }
    }
    if (editing) {
        cursor.endEditBlock();
    }
    m_setting = setting;
}

// --- the toolbar ---------------------------------------------------------------------------------------------------------

FormatToolbar::FormatToolbar(Context* context, MinecraftTextEdit* editor, QWidget* parent)
    : QWidget(parent), m_context(context), m_editor(editor)
{
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(4);

    // the sixteen colors, in two rows like the codes 0-7 and 8-f
    auto* colors = new QWidget(this);
    auto* grid = new QGridLayout(colors);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(1);
    int index = 0;
    for (const auto& legacy : Server::TabPlugin::legacyColors()) {
        auto* swatchButton = new QToolButton(colors);
        swatchButton->setIcon(swatch(legacy.color));
        swatchButton->setIconSize(QSize(14, 14));
        swatchButton->setAutoRaise(true);
        swatchButton->setFocusPolicy(Qt::NoFocus);
        swatchButton->setToolTip(tr("%1 (&%2)").arg(legacy.name).arg(legacy.code));
        connect(swatchButton, &QToolButton::clicked, editor, [editor, color = legacy.color] { editor->applyColor(color); });
        grid->addWidget(swatchButton, index / 8, index % 8);
        index++;
    }
    m_layout->addWidget(colors);
    m_formatting << colors;

    auto* more = button(tr("Color..."), tr("Any color, written as &#RRGGBB (shown in Minecraft 1.16 and newer)"));
    connect(more, &QToolButton::clicked, this, &FormatToolbar::pickColor);
    auto* gradient =
        button(tr("Gradient..."), tr("Colors the selected text (or the line) from one color to another: <#RRGGBB>text</#RRGGBB>"));
    connect(gradient, &QToolButton::clicked, this, &FormatToolbar::pickGradient);
    auto* none = button(tr("No Color"), tr("Back to the default color (&r)"));
    connect(none, &QToolButton::clicked, editor, [editor] { editor->applyColor(std::nullopt); });

    struct StyleButton {
        MinecraftTextEdit::Style style;
        QString text;
        QString tip;
    };
    const QList<StyleButton> styles{
        { MinecraftTextEdit::Style::Bold, "B", tr("Bold (&l)") },
        { MinecraftTextEdit::Style::Italic, "I", tr("Italic (&o)") },
        { MinecraftTextEdit::Style::Underline, "U", tr("Underlined (&n)") },
        { MinecraftTextEdit::Style::Strikethrough, "S", tr("Strikethrough (&m)") },
        { MinecraftTextEdit::Style::Obfuscated, tr("Magic"), tr("Obfuscated (&k): the letters keep changing in the game") },
    };
    for (const auto& style : styles) {
        auto* toggle = button(style.text, style.tip);
        toggle->setCheckable(true);
        auto font = toggle->font();
        font.setBold(style.style == MinecraftTextEdit::Style::Bold);
        font.setItalic(style.style == MinecraftTextEdit::Style::Italic);
        font.setUnderline(style.style == MinecraftTextEdit::Style::Underline);
        font.setStrikeOut(style.style == MinecraftTextEdit::Style::Strikethrough);
        toggle->setFont(font);
        if (style.style != MinecraftTextEdit::Style::Obfuscated) {
            // the same square for all of them, whatever their fonts make of the size
            const int side = fontMetrics().height() + 8;
            toggle->setFixedSize(side, side);
        }
        connect(toggle, &QToolButton::clicked, editor, [editor, which = style.style](bool on) { editor->applyStyle(which, on); });
        m_styles.insert(static_cast<int>(style.style), toggle);
    }
    auto* clear = button(tr("Clear"), tr("Removes colors and styles from the selected text"));
    connect(clear, &QToolButton::clicked, editor, &MinecraftTextEdit::clearFormatting);

    auto* insert = button(tr("Insert"), tr("Placeholders, animations, conditions and symbols"));
    m_insert = new QMenu(insert);
    insert->setMenu(m_insert);
    insert->setPopupMode(QToolButton::InstantPopup);
    connect(m_insert, &QMenu::aboutToShow, this, &FormatToolbar::fillInsertMenu);
    m_layout->addStretch(1);

    connect(editor, &QTextEdit::currentCharFormatChanged, this, &FormatToolbar::updateStates);
    connect(editor, &QTextEdit::cursorPositionChanged, this, &FormatToolbar::updateStates);
    updateStates();
}

QToolButton* FormatToolbar::button(const QString& text, const QString& tip)
{
    auto* tool = new QToolButton(this);
    tool->setText(text);
    tool->setToolTip(tip);
    tool->setFocusPolicy(Qt::NoFocus);
    tool->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_layout->addWidget(tool);
    m_formatting << tool;
    return tool;
}

void FormatToolbar::addTrailing(QWidget* widget)
{
    m_layout->addWidget(widget);
}

void FormatToolbar::setFormattingEnabled(bool enabled)
{
    for (auto* widget : m_formatting) {
        widget->setEnabled(enabled);
    }
}

void FormatToolbar::updateStates()
{
    for (auto it = m_styles.begin(); it != m_styles.end(); ++it) {
        QSignalBlocker blocker(it.value());
        it.value()->setChecked(m_editor->hasStyle(static_cast<MinecraftTextEdit::Style>(it.key())));
    }
}

void FormatToolbar::pickColor()
{
    const auto color = QColorDialog::getColor(m_editor->currentColor().value_or(Qt::white), this, tr("Text Color"));
    if (color.isValid()) {
        m_editor->applyColor(color);
    }
}

void FormatToolbar::pickGradient()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Gradient"));
    auto* layout = new QFormLayout(&dialog);
    layout->addRow(new QLabel(tr("The selected text (or the whole line) goes from the first color to the second."), &dialog));
    auto from = s_gradientFrom;
    auto to = s_gradientTo;
    auto* fromButton = new QPushButton(&dialog);
    auto* toButton = new QPushButton(&dialog);
    auto* preview = new QLabel(&dialog);
    preview->setTextFormat(Qt::RichText);
    preview->setStyleSheet("QLabel { background-color: #1d1d20; padding: 6px; }");
    auto update = [&] {
        fromButton->setIcon(swatch(from));
        fromButton->setText(from.name());
        toButton->setIcon(swatch(to));
        toButton->setText(to.name());
        preview->setText(
            Server::TabPlugin::toHtml(QString("&l<#%1>Gradient text example</#%2>").arg(from.name().mid(1), to.name().mid(1))));
    };
    connect(fromButton, &QPushButton::clicked, &dialog, [&] {
        const auto color = QColorDialog::getColor(from, &dialog, tr("Start Color"));
        if (color.isValid()) {
            from = color;
            update();
        }
    });
    connect(toButton, &QPushButton::clicked, &dialog, [&] {
        const auto color = QColorDialog::getColor(to, &dialog, tr("End Color"));
        if (color.isValid()) {
            to = color;
            update();
        }
    });
    layout->addRow(tr("From:"), fromButton);
    layout->addRow(tr("To:"), toButton);
    layout->addRow(preview);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addRow(buttons);
    update();
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    s_gradientFrom = from;
    s_gradientTo = to;
    m_editor->applyGradient(from, to);
}

void FormatToolbar::fillInsertMenu()
{
    m_insert->clear();
    auto add = [this](QMenu* menu, const QString& label, const QString& text) {
        // the placeholder shows on the right, where shortcuts usually are
        auto* action = menu->addAction(label.isEmpty() ? text : label + "\t" + text);
        connect(action, &QAction::triggered, m_editor, [this, text] {
            auto cursor = m_editor->textCursor();
            cursor.insertText(text);
            m_editor->setTextCursor(cursor);
            m_editor->setFocus();
        });
    };
    struct Placeholder {
        QString text;
        QString label;
    };
    const QList<QPair<QString, QList<Placeholder>>> groups{
        { tr("Player"),
          { { "%player%", tr("Name") },
            { "%displayname%", tr("Display name") },
            { "%group%", tr("Group") },
            { "%ping%", tr("Ping") },
            { "%health%", tr("Health") },
            { "%world%", tr("World") },
            { "%deaths%", tr("Deaths") },
            { "%player-version%", tr("Minecraft version") },
            { "%uuid%", tr("UUID") },
            { "%bedrock%", tr("Bedrock player (true or false)") },
            { "%vanished%", tr("Vanished (true or false)") } } },
        { tr("Server"),
          { { "%online%", tr("Players online") },
            { "%worldonline%", tr("Players in the same world") },
            { "%staffonline%", tr("Staff online (tab.staff)") },
            { "%nonstaffonline%", tr("Players online without tab.staff") },
            { "%tps%", tr("TPS") },
            { "%mspt%", tr("Milliseconds per tick") },
            { "%memory-used%", tr("Memory used (MB)") },
            { "%memory-max%", tr("Memory available (MB)") },
            { "%memory-used-gb%", tr("Memory used (GB)") },
            { "%memory-max-gb%", tr("Memory available (GB)") },
            { "%time%", tr("Time") },
            { "%date%", tr("Date") } } },
        { tr("Proxy"),
          { { "%server%", tr("Server of the player") },
            { "%serveronline%", tr("Players on the same server") },
            { "%online_<server>%", tr("Players on a server") } } },
        { tr("LuckPerms"),
          { { "%luckperms-prefix%", tr("Prefix") },
            { "%luckperms-suffix%", tr("Suffix") },
            { "%luckperms-prefixes%", tr("All prefixes") },
            { "%luckperms-suffixes%", tr("All suffixes") } } },
    };
    auto* placeholders = m_insert->addMenu(tr("Placeholder"));
    for (const auto& [name, entries] : groups) {
        auto* menu = placeholders->addMenu(name);
        for (const auto& entry : entries) {
            add(menu, entry.label, entry.text);
        }
    }
    add(placeholders, tr("A % sign"), "%%");

    auto* animations = m_insert->addMenu(tr("Animation"));
    for (const auto& name : m_context->animationNames()) {
        add(animations, name, QString("%animation:%1%").arg(name));
    }
    animations->setEnabled(!animations->isEmpty());
    auto* conditions = m_insert->addMenu(tr("Condition"));
    for (const auto& name : m_context->conditionNames()) {
        add(conditions, name, QString("%condition:%1%").arg(name));
    }
    conditions->setEnabled(!conditions->isEmpty());

    auto* symbols = m_insert->addMenu(tr("Symbol"));
    const QString characters = QString::fromUtf8("❤★☆●•◆▶◀»«✔✘⚔☀☁☂☠✦✪⚡☺♦♣♠♥✎⌚⏳⬛█▌░▒▓━┃");
    for (const auto character : characters) {
        add(symbols, {}, QString(character));
    }
}

// --- a field -------------------------------------------------------------------------------------------------------------

RichTextEdit::RichTextEdit(Context* context, bool multiLine, QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    m_visual = new MinecraftTextEdit(multiLine, this);
    m_toolbar = new FormatToolbar(context, m_visual, this);
    m_codesButton = new QToolButton(this);
    m_codesButton->setText(tr("Codes"));
    m_codesButton->setCheckable(true);
    m_codesButton->setFocusPolicy(Qt::NoFocus);
    m_codesButton->setToolTip(tr("Shows the text with its & codes, to type them yourself"));
    m_toolbar->addTrailing(m_codesButton);
    layout->addWidget(m_toolbar);
    m_stack = new QStackedWidget(this);
    m_codes = new LinesEdit(this);
    m_codes->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_stack->addWidget(m_visual);
    m_stack->addWidget(m_codes);
    layout->addWidget(m_stack, 1);

    connect(m_visual, &MinecraftTextEdit::edited, this, &RichTextEdit::edited);
    connect(m_codes, &LinesEdit::edited, this, &RichTextEdit::edited);
    connect(m_codesButton, &QToolButton::toggled, this, &RichTextEdit::showCodes);
    if (s_showCodes) {
        m_codesButton->setChecked(true);
    }
}

bool RichTextEdit::showsCodes() const
{
    return m_stack->currentWidget() == m_codes;
}

QStringList RichTextEdit::lines() const
{
    return showsCodes() ? m_codes->lines() : m_visual->codeLines();
}

void RichTextEdit::setLines(const QStringList& lines)
{
    if (lines == this->lines()) {
        return;
    }
    m_visual->setCodeLines(lines);
    m_codes->setLines(lines);
}

void RichTextEdit::setCentered(bool centered)
{
    m_visual->setCentered(centered);
}

void RichTextEdit::setMinimumLines(int lines)
{
    const int height = fontMetrics().lineSpacing() * lines + 16;
    m_visual->setMinimumHeight(height);
    m_codes->setMinimumHeight(height);
}

void RichTextEdit::showCodes(bool codes)
{
    s_showCodes = codes;
    if (codes == showsCodes()) {
        return;
    }
    if (codes) {
        m_codes->setLines(m_visual->codeLines());
        m_stack->setCurrentWidget(m_codes);
    } else {
        m_visual->setCodeLines(m_codes->lines());
        m_stack->setCurrentWidget(m_visual);
    }
    m_toolbar->setFormattingEnabled(!codes);
}

// --- a dialog ------------------------------------------------------------------------------------------------------------

TextFormatDialog::TextFormatDialog(Context* context, const QString& title, const QString& text, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(title.isEmpty() ? tr("Text") : title);
    auto* layout = new QVBoxLayout(this);
    auto* hint =
        new QLabel(tr("Select text and pick a color or style, or pick one and type. Placeholders, animations and symbols are under "
                      "Insert."),
                   this);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    m_editor = new MinecraftTextEdit(false, this);
    layout->addWidget(new FormatToolbar(context, m_editor, this));
    layout->addWidget(m_editor);
    auto* codes = new QFormLayout();
    m_code = new QLineEdit(this);
    m_code->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_code->setToolTip(tr("The text as it goes into the file. It can be changed here too."));
    codes->addRow(tr("As codes:"), m_code);
    layout->addLayout(codes);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    m_editor->setCodeLines({ text });
    m_code->setText(text);
    connect(m_editor, &MinecraftTextEdit::edited, this, [this] { m_code->setText(this->text()); });
    connect(m_code, &QLineEdit::textEdited, this, [this](const QString& code) { m_editor->setCodeLines({ code }); });
    resize(760, sizeHint().height());
    m_editor->setFocus();
}

QString TextFormatDialog::text() const
{
    return m_editor->codeLines().value(0);
}

std::optional<QString> TextFormatDialog::edit(Context* context, QWidget* parent, const QString& title, const QString& text)
{
    TextFormatDialog dialog(context, title, text, parent);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return dialog.text();
}

QToolButton* formatButton(Context* context, QLineEdit* edit, const QString& title, QWidget* parent)
{
    auto* button = new QToolButton(parent);
    button->setIcon(QIcon::fromTheme("appearance"));
    if (button->icon().isNull()) {
        button->setText("Aa");
    }
    button->setToolTip(QObject::tr("Colors and styles..."));
    QObject::connect(button, &QToolButton::clicked, edit, [context, edit, title] {
        if (auto text = TextFormatDialog::edit(context, edit->window(), title, edit->text()); text && *text != edit->text()) {
            edit->setText(*text);
        }
    });
    return button;
}

void formatTableCell(Context* context, QTableWidget* table, int column, const QString& title)
{
    const int row = table->currentRow();
    column = column >= 0 ? column : table->currentColumn();
    if (row < 0 || column < 0) {
        return;
    }
    auto* item = table->item(row, column);
    if (!item) {
        item = new QTableWidgetItem();
        table->setItem(row, column, item);
    }
    if (!(item->flags() & Qt::ItemIsEditable)) {
        return;
    }
    if (auto text = TextFormatDialog::edit(context, table->window(), title, item->text()); text && *text != item->text()) {
        item->setText(*text);
    }
}

}  // namespace TabPluginUi
