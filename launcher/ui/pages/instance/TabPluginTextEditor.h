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

#include <QDialog>
#include <QMap>
#include <QTextEdit>
#include <QWidget>
#include <climits>

#include "TabPluginWidgets.h"

class QHBoxLayout;
class QLineEdit;
class QMenu;
class QStackedWidget;
class QTableWidget;
class QTextBlock;
class QTimer;
class QToolButton;

namespace TabPluginUi {

/**
 * Minecraft text edited the way a word processor edits text: pick colors and styles instead of typing
 * & codes. Each paragraph is one line. The text is read from and written as codes; lines that weren't
 * changed keep the codes they were written with.
 */
class MinecraftTextEdit : public QTextEdit {
    Q_OBJECT
   public:
    enum class Style { Bold, Italic, Underline, Strikethrough, Obfuscated };

    explicit MinecraftTextEdit(bool multiLine, QWidget* parent = nullptr);
    bool isMultiLine() const { return m_multiLine; }

    /// Shows lines of codes, without counting it as an edit
    void setCodeLines(const QStringList& lines);
    /// The lines as codes
    QStringList codeLines() const;
    /// Centers the lines, like the header and footer of the player list
    void setCentered(bool centered);

    /// Colors the selection, or what is typed next; no color is the default white
    void applyColor(const std::optional<QColor>& color);
    /// Colors the selection (or the line) from one color to the other
    void applyGradient(const QColor& from, const QColor& to);
    void applyStyle(Style style, bool on);
    /// Whether the text at the cursor has a style
    bool hasStyle(Style style) const;
    std::optional<QColor> currentColor() const;
    /// Removes colors and styles from the selection
    void clearFormatting();
    /// Inserts text at the cursor. Text with codes in it comes in with its colors; plain text takes the ones around it.
    void insertCode(const QString& code);

   signals:
    /// the user changed the text or its look
    void edited();

   protected:
    void keyPressEvent(QKeyEvent* event) override;
    bool canInsertFromMimeData(const QMimeData* source) const override;
    void insertFromMimeData(const QMimeData* source) override;
    QMimeData* createMimeDataFromSelection() const override;

   private:
    QList<Server::TabPlugin::TextRun> runs(const QTextBlock& block, int from = 0, int to = INT_MAX) const;
    void insertRuns(QTextCursor& cursor, const QList<Server::TabPlugin::TextRun>& runs);
    void mergeFormat(const QTextCharFormat& format);
    void alignLines();
    void recolorGradients();

    bool m_multiLine;
    bool m_centered = false;
    bool m_setting = false;
    int m_gradients = 0;
    QStringList m_originals;
    QStringList m_originalKeys;
    QTimer* m_recolor;
};

/// Colors, gradients, styles and things to insert, for a MinecraftTextEdit
class FormatToolbar : public QWidget {
    Q_OBJECT
   public:
    FormatToolbar(Context* context, MinecraftTextEdit* editor, QWidget* parent = nullptr);
    /// Puts a widget at the right end, which stays usable while the rest is off
    void addTrailing(QWidget* widget);
    void setFormattingEnabled(bool enabled);

   private:
    QToolButton* button(const QString& text, const QString& tip);
    void updateStates();
    void fillInsertMenu();
    void pickColor();
    void pickGradient();

    Context* m_context;
    MinecraftTextEdit* m_editor;
    QHBoxLayout* m_layout;
    QMap<int, QToolButton*> m_styles;
    QList<QWidget*> m_formatting;
    QMenu* m_insert;
};

/// A field for lines of Minecraft text: the visual editor with its toolbar, which can also show the codes
class RichTextEdit : public QWidget {
    Q_OBJECT
   public:
    RichTextEdit(Context* context, bool multiLine, QWidget* parent = nullptr);
    QStringList lines() const;
    /// Shows lines without counting it as an edit
    void setLines(const QStringList& lines);
    void setCentered(bool centered);
    void setMinimumLines(int lines);
    bool showsCodes() const;

   signals:
    void edited();

   private:
    void showCodes(bool codes);

    MinecraftTextEdit* m_visual;
    LinesEdit* m_codes;
    QStackedWidget* m_stack;
    FormatToolbar* m_toolbar;
    QToolButton* m_codesButton;
};

/// The visual editor for one text, in a dialog
class TextFormatDialog : public QDialog {
    Q_OBJECT
   public:
    TextFormatDialog(Context* context, const QString& title, const QString& text, QWidget* parent = nullptr);
    QString text() const;
    /// Edits a text; nothing if the dialog was cancelled
    static std::optional<QString> edit(Context* context, QWidget* parent, const QString& title, const QString& text);

   private:
    MinecraftTextEdit* m_editor;
    QLineEdit* m_code;
};

/// A small button next to a field that edits its text in the visual editor
QToolButton* formatButton(Context* context, QLineEdit* edit, const QString& title, QWidget* parent = nullptr);
/// Edits the text in a column of the current row of a table in the visual editor (-1: the current column)
void formatTableCell(Context* context, QTableWidget* table, int column, const QString& title);

}  // namespace TabPluginUi
