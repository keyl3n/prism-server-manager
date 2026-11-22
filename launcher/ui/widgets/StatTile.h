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
#include <QFrame>
#include <QList>
#include <functional>

class QLabel;

/// A recent history of one value, drawn as a line with a light area below it
class Sparkline : public QWidget {
    Q_OBJECT
   public:
    struct Point {
        QDateTime time;
        double value;
    };
    using Formatter = std::function<QString(double)>;

    explicit Sparkline(QWidget* parent = nullptr);

    /// points in time order; the x axis covers the last windowSeconds up to now, the y axis 0 to maximum
    void setPoints(QList<Point> points, double maximum);
    void setWindowSeconds(int seconds) { m_windowSeconds = seconds; }
    void setFormatter(Formatter formatter) { m_formatter = std::move(formatter); }
    void setEmptyText(const QString& text);

    QSize sizeHint() const override { return { 160, 56 }; }
    QSize minimumSizeHint() const override { return { 60, 40 }; }

   protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

   private:
    QPointF map(const Point& point, const QRectF& plot, const QDateTime& now) const;
    QRectF plotRect() const;
    bool isDark() const;

    QList<Point> m_points;
    double m_maximum = 1;
    int m_windowSeconds = 300;
    Formatter m_formatter;
    QString m_emptyText;
    int m_hovered = -1;
};

/// A labelled value with its recent history: label, value, an optional detail line and a sparkline
class StatTile : public QFrame {
    Q_OBJECT
   public:
    explicit StatTile(const QString& label, QWidget* parent = nullptr);

    void setValue(const QString& value, const QString& detail = QString());
    /// a short note with an icon, e.g. a warning; empty hides it
    void setNote(const QString& text, const QIcon& icon = QIcon());
    Sparkline* sparkline() const { return m_sparkline; }

   private:
    QLabel* m_label;
    QLabel* m_value;
    QLabel* m_detail;
    QLabel* m_noteIcon;
    QLabel* m_note;
    Sparkline* m_sparkline;
};
