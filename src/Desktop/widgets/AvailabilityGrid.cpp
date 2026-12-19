#include "widgets/AvailabilityGrid.h"

#include <QCoreApplication>
#include <QLocale>
#include <QPainter>
#include <QPaintEvent>
#include <QTime>

#include <algorithm>

namespace equilorien::desktop {
namespace {

constexpr int kDays = 7;
constexpr int kStartHour = 8;
constexpr int kEndHour = 22;
constexpr double kHeaderHeight = 40.0;
constexpr double kDayLabelWidth = 44.0;

} // namespace

AvailabilityGrid::AvailabilityGrid(QWidget *parent)
    : QWidget(parent)
{
    setAccessibleName(QCoreApplication::translate("AvailabilityGrid", "Availability heatmap"));
    setMinimumSize(minimumSizeHint());
}

void AvailabilityGrid::setAvailability(const QVector<QVector<int>> &values)
{
    m_values = values;
    update();
}

void AvailabilityGrid::clear()
{
    m_values.clear();
    update();
}

QSize AvailabilityGrid::sizeHint() const
{
    return {680, 300};
}

QSize AvailabilityGrid::minimumSizeHint() const
{
    return {420, 220};
}

void AvailabilityGrid::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QColor border = palette().color(QPalette::Mid);
    const QColor text = palette().color(QPalette::WindowText);
    const QColor muted = palette().color(QPalette::PlaceholderText);
    const QColor accent = palette().color(QPalette::Highlight);
    const QColor base = palette().color(QPalette::Base);

    const int hours = kEndHour - kStartHour;
    const double cellWidth = std::max(6.0, (width() - kDayLabelWidth) / hours);
    const double cellHeight = std::max(6.0, (height() - kHeaderHeight) / kDays);

    QFont small = font();
    small.setPointSizeF(std::max(7.0, small.pointSizeF() - 1.5));
    painter.setFont(small);

    // Hour header.
    painter.setPen(muted);
    for (int hour = kStartHour; hour < kEndHour; hour += 2) {
        const QRectF label(kDayLabelWidth + (hour - kStartHour) * cellWidth, 0,
                           cellWidth * 2, 20);
        painter.drawText(label, Qt::AlignLeft | Qt::AlignVCenter,
                         QLocale().toString(QTime(hour, 0), QLocale::ShortFormat));
    }

    // Day labels and cells.
    for (int day = 0; day < kDays; ++day) {
        const double top = kHeaderHeight + day * cellHeight;
        painter.setPen(text);
        painter.drawText(QRectF(0, top, kDayLabelWidth - 6, cellHeight),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QLocale().dayName(day + 1, QLocale::ShortFormat));

        for (int hour = 0; hour < hours; ++hour) {
            const QRectF cell(kDayLabelWidth + hour * cellWidth, top, cellWidth, cellHeight);
            painter.fillRect(cell, base);

            const int value = (day < m_values.size() && hour < m_values.at(day).size())
                ? m_values.at(day).at(hour)
                : -1;
            if (value >= 0) {
                QColor heat = accent;
                heat.setAlpha(static_cast<int>(30 + std::clamp(value, 0, 100) * 1.9));
                painter.fillRect(cell.adjusted(1, 1, -1, -1), heat);
            } else {
                painter.setPen(QPen(border, 1.0));
                painter.drawRect(cell);
            }
        }
    }

    painter.setPen(QPen(border, 1.0));
    painter.drawRect(QRectF(kDayLabelWidth, kHeaderHeight,
                            hours * cellWidth, kDays * cellHeight));

    if (m_values.isEmpty()) {
        const QRectF message(kDayLabelWidth, kHeaderHeight, hours * cellWidth, kDays * cellHeight);
        painter.setPen(Qt::NoPen);
        QColor veil = base;
        veil.setAlpha(225);
        painter.setBrush(veil);
        painter.drawRoundedRect(message.adjusted(20, 20, -20, -20), 6, 6);
        painter.setPen(muted);
        painter.drawText(message, Qt::AlignCenter | Qt::TextWordWrap,
                         QCoreApplication::translate("AvailabilityGrid",
                                                     "No availability data. Participant time windows appear here once a workspace provides them."));
    } else {
        painter.setPen(muted);
        painter.drawText(QRectF(kDayLabelWidth, 20, width() - kDayLabelWidth - 4, 20),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QCoreApplication::translate("AvailabilityGrid", "Lighter is less available, stronger is more available."));
    }
}

} // namespace equilorien::desktop
