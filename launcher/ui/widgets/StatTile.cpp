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

#include "StatTile.h"

#include <QHBoxLayout>
#include <cmath>
#include <limits>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QVBoxLayout>

namespace {
// the series color, stepped separately for light and dark surfaces (validated for 3:1 contrast on both)
const QColor s_seriesLight("#2a78d6");
const QColor s_seriesDark("#3987e5");

QColor mix(const QColor& a, const QColor& b, double amount)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount, a.greenF() + (b.greenF() - a.greenF()) * amount,
                            a.blueF() + (b.blueF() - a.blueF()) * amount);
}

// room for the 2px line, the 4px end dot and its 2px ring
constexpr double s_padding = 6;
}  // namespace

Sparkline::Sparkline(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void Sparkline::setPoints(QList<Point> points, double maximum)
{
    m_points = std::move(points);
    m_maximum = maximum > 0 ? maximum : 1;
    if (m_hovered >= m_points.size()) {
        m_hovered = -1;
    }
    update();
}

void Sparkline::setEmptyText(const QString& text)
{
    m_emptyText = text;
    update();
}

bool Sparkline::isDark() const
{
    return palette().color(QPalette::Base).lightness() < 128;
}

QRectF Sparkline::plotRect() const
{
    return QRectF(rect()).adjusted(s_padding, s_padding, -s_padding, -1);
}

QPointF Sparkline::map(const Point& point, const QRectF& plot, const QDateTime& now) const
{
    const double age = static_cast<double>(point.time.msecsTo(now)) / 1000.0;
    const double x = plot.right() - plot.width() * qBound(0.0, age / m_windowSeconds, 1.0);
    const double y = plot.bottom() - plot.height() * qBound(0.0, point.value / m_maximum, 1.0);
    return { x, y };
}

void Sparkline::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QColor surface = palette().color(QPalette::Base);
    const QColor ink = palette().color(QPalette::Text);
    const QColor series = isDark() ? s_seriesDark : s_seriesLight;
    const QColor muted = mix(surface, ink, 0.45);
    const QColor baseline = mix(surface, ink, 0.18);

    painter.fillRect(rect(), surface);
    const auto plot = plotRect();

    // the recessive baseline the area grows from
    painter.setPen(QPen(baseline, 1));
    painter.drawLine(QPointF(plot.left(), plot.bottom() - 0.5), QPointF(plot.right(), plot.bottom() - 0.5));

    if (m_points.isEmpty()) {
        if (!m_emptyText.isEmpty()) {
            painter.setPen(muted);
            painter.drawText(rect(), Qt::AlignCenter, m_emptyText);
        }
        return;
    }

    const auto now = QDateTime::currentDateTimeUtc();
    QPolygonF line;
    line.reserve(m_points.size());
    for (const auto& point : m_points) {
        line.append(map(point, plot, now));
    }

    // area: a 10% wash of the series color
    QPainterPath area;
    area.moveTo(line.first().x(), plot.bottom());
    for (const auto& point : line) {
        area.lineTo(point);
    }
    area.lineTo(line.last().x(), plot.bottom());
    area.closeSubpath();
    QColor wash = series;
    wash.setAlphaF(0.10);
    painter.fillPath(area, wash);

    // line: 2px, round joins and caps
    painter.setPen(QPen(series, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPolyline(line);

    auto drawDot = [&](const QPointF& center) {
        // 2px ring in the surface color, then the 8px dot
        painter.setPen(Qt::NoPen);
        painter.setBrush(surface);
        painter.drawEllipse(center, 6, 6);
        painter.setBrush(series);
        painter.drawEllipse(center, 4, 4);
    };

    if (m_hovered >= 0 && m_hovered < line.size()) {
        const auto point = line.at(m_hovered);
        painter.setPen(QPen(muted, 1));
        painter.drawLine(QPointF(point.x(), plot.top()), QPointF(point.x(), plot.bottom()));
        drawDot(point);
    } else {
        // the current value
        drawDot(line.last());
    }
}

void Sparkline::mouseMoveEvent(QMouseEvent* event)
{
    if (m_points.isEmpty()) {
        return;
    }
    const auto plot = plotRect();
    const auto now = QDateTime::currentDateTimeUtc();
    const double x = event->position().x();
    int nearest = -1;
    double distance = std::numeric_limits<double>::max();
    for (int i = 0; i < m_points.size(); i++) {
        double d = std::abs(map(m_points.at(i), plot, now).x() - x);
        if (d < distance) {
            distance = d;
            nearest = i;
        }
    }
    if (nearest != m_hovered) {
        m_hovered = nearest;
        update();
    }
    if (m_hovered >= 0) {
        const auto& point = m_points.at(m_hovered);
        auto value = m_formatter ? m_formatter(point.value) : QLocale().toString(point.value, 'f', 1);
        auto time = QLocale().toString(point.time.toLocalTime().time(), QLocale::ShortFormat);
        // values lead, labels follow
        QToolTip::showText(event->globalPosition().toPoint(), QString("<b>%1</b> &middot; %2").arg(value.toHtmlEscaped(), time), this);
    }
}

void Sparkline::leaveEvent(QEvent* event)
{
    m_hovered = -1;
    QToolTip::hideText();
    update();
    QWidget::leaveEvent(event);
}

StatTile::StatTile(const QString& label, QWidget* parent) : QFrame(parent)
{
    setFrameShape(QFrame::StyledPanel);
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);

    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(2);

    m_label = new QLabel(label, this);
    m_label->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(m_label);

    m_value = new QLabel(QStringLiteral("–"), this);
    QFont valueFont = m_value->font();
    valueFont.setPointSizeF(valueFont.pointSizeF() * 1.6);
    valueFont.setWeight(QFont::DemiBold);
    m_value->setFont(valueFont);
    layout->addWidget(m_value);

    m_detail = new QLabel(this);
    m_detail->setForegroundRole(QPalette::PlaceholderText);
    m_detail->setWordWrap(true);
    layout->addWidget(m_detail);

    auto* noteRow = new QHBoxLayout();
    m_noteIcon = new QLabel(this);
    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    noteRow->addWidget(m_noteIcon);
    noteRow->addWidget(m_note, 1);
    layout->addLayout(noteRow);
    m_noteIcon->hide();
    m_note->hide();

    m_sparkline = new Sparkline(this);
    layout->addWidget(m_sparkline, 1);
}

void StatTile::setValue(const QString& value, const QString& detail)
{
    m_value->setText(value);
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
    setAccessibleName(QString("%1: %2 %3").arg(m_label->text(), value, detail).trimmed());
}

void StatTile::setNote(const QString& text, const QIcon& icon)
{
    m_note->setText(text);
    m_note->setVisible(!text.isEmpty());
    m_noteIcon->setPixmap(icon.isNull() ? QPixmap() : icon.pixmap(16, 16));
    m_noteIcon->setVisible(!text.isEmpty() && !icon.isNull());
}
