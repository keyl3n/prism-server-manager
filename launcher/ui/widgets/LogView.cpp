// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "LogView.h"
#include <QEvent>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <cmath>

namespace {
// the 16 terminal colors (normal, then bright), tuned for dark and for light backgrounds
const QColor s_darkPalette[16] = {
    QColor("#000000"), QColor("#cd3131"), QColor("#0dbc79"), QColor("#e5e510"), QColor("#2472c8"), QColor("#bc3fbc"),
    QColor("#11a8cd"), QColor("#e5e5e5"), QColor("#666666"), QColor("#f14c4c"), QColor("#23d18b"), QColor("#f5f543"),
    QColor("#3b8eea"), QColor("#d670d6"), QColor("#29b8db"), QColor("#ffffff"),
};
const QColor s_lightPalette[16] = {
    QColor("#000000"), QColor("#cd3131"), QColor("#00bc00"), QColor("#949800"), QColor("#0451a5"), QColor("#bc05bc"),
    QColor("#0598bc"), QColor("#555555"), QColor("#666666"), QColor("#cd3131"), QColor("#14ce14"), QColor("#b5ba00"),
    QColor("#0451a5"), QColor("#bc05bc"), QColor("#0598bc"), QColor("#a5a5a5"),
};

double luminance(const QColor& color)
{
    auto channel = [](double value) { return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
    return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
}

double contrast(const QColor& a, const QColor& b)
{
    auto la = luminance(a);
    auto lb = luminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

/// Lightens or darkens a color until it can be read on the background, keeping its hue
QColor readable(QColor color, const QColor& background)
{
    constexpr double minimum = 3.0;
    if (contrast(color, background) >= minimum) {
        return color;
    }
    const bool darkBackground = luminance(background) < 0.2;
    auto hsl = color.toHsl();
    for (int step = 0; step < 24 && contrast(hsl, background) < minimum; step++) {
        const int lightness = darkBackground ? qMin(255, hsl.lightness() + 12) : qMax(0, hsl.lightness() - 12);
        hsl.setHsl(hsl.hslHue(), hsl.hslSaturation(), lightness);
    }
    return hsl.toRgb();
}

QColor mix(const QColor& a, const QColor& b, double amount)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount, a.greenF() + (b.greenF() - a.greenF()) * amount,
                            a.blueF() + (b.blueF() - a.blueF()) * amount);
}
}  // namespace

LogView::LogView(QWidget* parent) : QPlainTextEdit(parent)
{
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_defaultFormat = new QTextCharFormat(currentCharFormat());
    setUndoRedoEnabled(false);
}

LogView::~LogView()
{
    delete m_defaultFormat;
}

void LogView::setWordWrap(bool wrapping)
{
    if (wrapping) {
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setLineWrapMode(QPlainTextEdit::WidgetWidth);
    } else {
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setLineWrapMode(QPlainTextEdit::NoWrap);
    }
}

void LogView::setColorLines(bool colorLines)
{
    if (m_colorLines == colorLines)
        return;
    m_colorLines = colorLines;
    repopulate();
}

void LogView::setModel(QAbstractItemModel* model)
{
    if (m_model) {
        disconnect(m_model, &QAbstractItemModel::modelReset, this, &LogView::repopulate);
        disconnect(m_model, &QAbstractItemModel::rowsInserted, this, &LogView::rowsInserted);
        disconnect(m_model, &QAbstractItemModel::rowsAboutToBeInserted, this, &LogView::rowsAboutToBeInserted);
        disconnect(m_model, &QAbstractItemModel::rowsRemoved, this, &LogView::rowsRemoved);
    }
    m_model = model;
    if (m_model) {
        connect(m_model, &QAbstractItemModel::modelReset, this, &LogView::repopulate);
        connect(m_model, &QAbstractItemModel::rowsInserted, this, &LogView::rowsInserted);
        connect(m_model, &QAbstractItemModel::rowsAboutToBeInserted, this, &LogView::rowsAboutToBeInserted);
        connect(m_model, &QAbstractItemModel::rowsRemoved, this, &LogView::rowsRemoved);
        connect(m_model, &QAbstractItemModel::destroyed, this, &LogView::modelDestroyed);
    }
    repopulate();
}

QAbstractItemModel* LogView::model() const
{
    return m_model;
}

void LogView::modelDestroyed(QObject* model)
{
    if (m_model == model) {
        setModel(nullptr);
    }
}

void LogView::repopulate()
{
    auto doc = document();
    doc->clear();
    if (!m_model) {
        return;
    }
    rowsInserted(QModelIndex(), 0, m_model->rowCount() - 1);
}

void LogView::rowsAboutToBeInserted(const QModelIndex& parent, int first, int last)
{
    Q_UNUSED(parent)
    Q_UNUSED(first)
    Q_UNUSED(last)
    QScrollBar* bar = verticalScrollBar();
    int max_bar = bar->maximum();
    int val_bar = bar->value();
    if (m_scroll) {
        m_scroll = (max_bar - val_bar) <= 1;
    } else {
        m_scroll = val_bar == max_bar;
    }
}

void LogView::rowsInserted(const QModelIndex& parent, int first, int last)
{
    QTextDocument document;
    QTextCursor cursor(&document);

    cursor.movePosition(QTextCursor::End);
    cursor.beginEditBlock();
    for (int i = first; i <= last; i++) {
        auto idx = m_model->index(i, 0, parent);
        auto text = m_model->data(idx, Qt::DisplayRole).toString();
        QTextCharFormat format(*m_defaultFormat);
        auto font = m_model->data(idx, Qt::FontRole);
        if (font.isValid()) {
            format.setFont(font.value<QFont>());
        }
        auto fg = m_model->data(idx, Qt::ForegroundRole);
        if (fg.isValid() && m_colorLines) {
            format.setForeground(fg.value<QColor>());
        }
        auto bg = m_model->data(idx, Qt::BackgroundRole);
        if (bg.isValid() && m_colorLines) {
            format.setBackground(bg.value<QColor>());
        }
        if (!TerminalFormatting::hasCodes(text)) {
            cursor.insertText(text, format);
        } else if (!m_colorLines) {
            cursor.insertText(TerminalFormatting::strip(text), format);
        } else {
            // the colors and styles the server put into the line, on top of the color of its level
            for (const auto& span : TerminalFormatting::parse(text)) {
                cursor.insertText(span.text, styledFormat(format, span.style));
            }
        }
        cursor.insertBlock();
    }
    cursor.endEditBlock();

    QTextDocumentFragment fragment(&document);
    QTextCursor workCursor = textCursor();
    workCursor.movePosition(QTextCursor::End);
    workCursor.insertFragment(fragment);

    if (m_scroll && !m_scrolling) {
        m_scrolling = true;
        QMetaObject::invokeMethod(this, "scrollToBottom", Qt::QueuedConnection);
    }
}

QColor LogView::resolve(const TerminalFormatting::Color& color, const QColor& background) const
{
    if (color.isPalette()) {
        const bool dark = luminance(palette().color(QPalette::Base)) < 0.2;
        return readable((dark ? s_darkPalette : s_lightPalette)[qBound(0, color.index, 15)], background);
    }
    return readable(color.rgb, background);
}

QTextCharFormat LogView::styledFormat(const QTextCharFormat& base, const TerminalFormatting::Style& style) const
{
    QTextCharFormat format(base);
    const QColor surface = base.background().style() != Qt::NoBrush ? base.background().color() : palette().color(QPalette::Base);
    const QColor text = base.foreground().style() != Qt::NoBrush ? base.foreground().color() : palette().color(QPalette::Text);

    auto foregroundColor = style.foreground;
    // like most terminals: bold makes the eight basic colors bright, and is shown as bold type otherwise
    bool boldType = style.bold;
    if (style.bold && foregroundColor && foregroundColor->isPalette() && foregroundColor->index < 8) {
        foregroundColor->index += 8;
        boldType = false;
    }

    QColor background = style.background ? resolve(*style.background, surface) : surface;
    QColor foreground = foregroundColor ? resolve(*foregroundColor, background) : text;
    if (style.inverse) {
        std::swap(foreground, background);
    }
    if (style.faint) {
        foreground = mix(foreground, background, 0.4);
    }
    if (style.background || style.inverse) {
        format.setBackground(background);
    }
    format.setForeground(readable(foreground, background));
    if (boldType) {
        format.setFontWeight(QFont::Bold);
    }
    format.setFontItalic(style.italic);
    format.setFontUnderline(style.underline);
    format.setFontStrikeOut(style.strikeOut);
    return format;
}

void LogView::changeEvent(QEvent* event)
{
    QPlainTextEdit::changeEvent(event);
    // the colors depend on the background, so a new theme needs the lines drawn again
    if (event->type() == QEvent::PaletteChange && m_model) {
        repopulate();
    }
}

void LogView::rowsRemoved(const QModelIndex& parent, int first, int last)
{
    // TODO: some day... maybe
    Q_UNUSED(parent)
    Q_UNUSED(first)
    Q_UNUSED(last)
}

void LogView::scrollToBottom()
{
    m_scrolling = false;
    verticalScrollBar()->setSliderPosition(verticalScrollBar()->maximum());
}

void LogView::findNext(const QString& what, bool reverse)
{
    if (what.isEmpty())
        return;

    const QTextDocument::FindFlags flags(reverse ? QTextDocument::FindBackward : 0);

    if (find(what, flags))
        return;

    QTextCursor cursor = textCursor();

    if (reverse) {
        if (cursor.atEnd())
            return;

        cursor.movePosition(QTextCursor::End);
    } else {
        if (cursor.atStart())
            return;

        cursor.movePosition(QTextCursor::Start);
    }

    cursor = document()->find(what, cursor, flags);

    if (!cursor.isNull())
        setTextCursor(cursor);
}
