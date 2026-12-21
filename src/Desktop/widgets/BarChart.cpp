#include "widgets/BarChart.h"

#include <QFontMetrics>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace equilorien::desktop {

BarChart::BarChart(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(140);
}

void BarChart::setCategories(const QStringList &categories)
{
    m_categories = categories;
    update();
}

void BarChart::setSeries(const QVector<Series> &series)
{
    m_series = series;
    update();
}

void BarChart::setAxisTitles(const QString &categoryAxis, const QString &valueAxis)
{
    m_categoryAxis = categoryAxis;
    m_valueAxis = valueAxis;
    update();
}

void BarChart::setEmptyMessage(const QString &message)
{
    m_emptyMessage = message;
    update();
}

void BarChart::clear()
{
    m_categories.clear();
    m_series.clear();
    update();
}

QSize BarChart::sizeHint() const { return {480, 200}; }

QSize BarChart::minimumSizeHint() const { return {240, 140}; }

void BarChart::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), palette().base());

    const QRectF content = QRectF(rect()).adjusted(12, 12, -12, -12);
    bool hasValue = false;
    double maximum = 0.0;
    for (const Series &series : m_series) {
        for (const double value : series.values) {
            if (std::isfinite(value)) {
                hasValue = true;
                maximum = std::max(maximum, std::abs(value));
            }
        }
    }
    if (!hasValue || m_categories.isEmpty()) {
        painter.setPen(palette().color(QPalette::Disabled, QPalette::Text));
        painter.drawText(content, Qt::AlignCenter | Qt::TextWordWrap,
                         m_emptyMessage.isEmpty() ? tr("No data to chart.") : m_emptyMessage);
        return;
    }

    const QFontMetrics metrics(font());
    const int legendHeight = 18;
    const int labelHeight = metrics.height() * 2;
    const int axisWidth = 44;
    const QRectF plot = content.adjusted(axisWidth, legendHeight, 0, -labelHeight);

    // Grid and value axis.
    painter.setPen(QPen(palette().color(QPalette::Mid), 1, Qt::DotLine));
    constexpr int kTicks = 4;
    for (int tick = 0; tick <= kTicks; ++tick) {
        const double fraction = static_cast<double>(tick) / kTicks;
        const double y = plot.bottom() - fraction * plot.height();
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRectF(0, y - 8, axisWidth - 4, 16), Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(maximum * fraction, 'g', 3));
        painter.setPen(QPen(palette().color(QPalette::Mid), 1, Qt::DotLine));
    }
    if (!m_valueAxis.isEmpty()) {
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRectF(0, content.top(), axisWidth, 16), Qt::AlignLeft,
                         m_valueAxis);
    }

    // Legend.
    qreal legendX = content.left();
    for (const Series &series : m_series) {
        painter.fillRect(QRectF(legendX, content.top(), 10, 10), series.color);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRectF(legendX + 14, content.top() - 2, 140, 14), Qt::AlignLeft | Qt::AlignVCenter,
                         series.label);
        legendX += 14 + metrics.horizontalAdvance(series.label) + 18;
    }

    const int categoryCount = static_cast<int>(m_categories.size());
    const int seriesCount = std::max(1, static_cast<int>(m_series.size()));
    const double groupWidth = plot.width() / std::max(1, categoryCount);
    const double barWidth = std::max(2.0, (groupWidth * 0.7) / seriesCount);
    for (int category = 0; category < categoryCount; ++category) {
        const double groupLeft = plot.left() + category * groupWidth + groupWidth * 0.15;
        for (int index = 0; index < seriesCount; ++index) {
            const Series &series = m_series[index];
            if (category >= static_cast<int>(series.values.size()) || !std::isfinite(series.values[category])) {
                continue;
            }
            const double value = series.values[category];
            const double height = maximum > 0.0 ? std::abs(value) / maximum * plot.height() : 0.0;
            const QRectF bar(groupLeft + index * barWidth, plot.bottom() - height, barWidth * 0.9, height);
            painter.fillRect(bar, series.color);
        }
        painter.setPen(palette().color(QPalette::Text));
        const QRectF label(plot.left() + category * groupWidth, plot.bottom() + 2, groupWidth, labelHeight);
        painter.drawText(label, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                         metrics.elidedText(m_categories[category], Qt::ElideRight,
                                            static_cast<int>(groupWidth)));
    }
    if (!m_categoryAxis.isEmpty()) {
        painter.drawText(QRectF(plot.left(), content.bottom() - metrics.height(), plot.width(), metrics.height()),
                         Qt::AlignHCenter, m_categoryAxis);
    }
}

} // namespace equilorien::desktop
