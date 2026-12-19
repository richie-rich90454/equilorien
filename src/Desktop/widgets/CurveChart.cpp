#include "widgets/CurveChart.h"

#include <QCoreApplication>
#include <QFontMetrics>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>

#include <algorithm>
#include <cmath>

namespace equilorien::desktop {
namespace {

constexpr int kLeftMargin = 52;
constexpr int kRightMargin = 18;
constexpr int kTopMargin = 30;
constexpr int kBottomMargin = 40;

QString number(double value)
{
    return QLocale().toString(value, 'f', std::abs(value) < 10.0 ? 1 : 0);
}

} // namespace

CurveChart::CurveChart(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(minimumSizeHint());
    setAccessibleName(QCoreApplication::translate("CurveChart", "Chart"));
}

void CurveChart::setStyle(Style style)
{
    m_style = style;
    update();
}

void CurveChart::setPoints(const QVector<QPointF> &points)
{
    m_points = points;
    update();
}

void CurveChart::setAxisTitles(const QString &xTitle, const QString &yTitle)
{
    m_xTitle = xTitle;
    m_yTitle = yTitle;
    update();
}

void CurveChart::setSeriesLabel(const QString &label)
{
    m_seriesLabel = label;
    update();
}

void CurveChart::setEmptyMessage(const QString &message)
{
    m_emptyMessage = message;
    update();
}

void CurveChart::clear()
{
    m_points.clear();
    update();
}

QSize CurveChart::sizeHint() const
{
    return {520, 280};
}

QSize CurveChart::minimumSizeHint() const
{
    return {280, 170};
}

void CurveChart::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF chartRect(kLeftMargin, kTopMargin,
                           std::max(10, width() - kLeftMargin - kRightMargin),
                           std::max(10, height() - kTopMargin - kBottomMargin));

    const QColor axisColor = palette().color(QPalette::Mid);
    const QColor textColor = palette().color(QPalette::PlaceholderText);
    const QColor accent = palette().color(QPalette::Highlight);
    const QFont smallFont = font();
    painter.setFont(smallFont);

    // Axes and baseline.
    painter.setPen(QPen(axisColor, 1.0));
    painter.drawLine(chartRect.bottomLeft(), chartRect.bottomRight());
    painter.drawLine(chartRect.bottomLeft(), chartRect.topLeft());

    if (m_points.isEmpty()) {
        painter.setPen(QPen(axisColor, 1.0, Qt::DashLine));
        painter.drawLine(chartRect.topLeft(), chartRect.bottomRight());
        painter.setPen(textColor);
        const QString message = m_emptyMessage.isEmpty()
            ? QCoreApplication::translate("CurveChart", "No data to display")
            : m_emptyMessage;
        painter.drawText(chartRect, Qt::AlignCenter | Qt::TextWordWrap, message);
    } else {
        double xMin = m_points.first().x();
        double xMax = xMin;
        double yMin = std::min(0.0, m_points.first().y());
        double yMax = std::max(0.0, m_points.first().y());
        for (const QPointF &point : m_points) {
            xMin = std::min(xMin, point.x());
            xMax = std::max(xMax, point.x());
            yMin = std::min(yMin, point.y());
            yMax = std::max(yMax, point.y());
        }
        if (xMax - xMin < 1e-9) {
            xMax = xMin + 1.0;
        }
        if (yMax - yMin < 1e-9) {
            yMax = yMin + 1.0;
        }

        const auto toWidget = [&](const QPointF &point) {
            const double x = chartRect.left() + (point.x() - xMin) / (xMax - xMin) * chartRect.width();
            const double y = chartRect.bottom() - (point.y() - yMin) / (yMax - yMin) * chartRect.height();
            return QPointF(x, y);
        };

        // Horizontal grid with value labels.
        for (int i = 0; i <= 4; ++i) {
            const double t = i / 4.0;
            const double y = chartRect.bottom() - t * chartRect.height();
            painter.setPen(QPen(axisColor, 1.0, Qt::DotLine));
            painter.drawLine(QPointF(chartRect.left(), y), QPointF(chartRect.right(), y));
            painter.setPen(textColor);
            const QString label = number(yMin + t * (yMax - yMin));
            painter.drawText(QRectF(0, y - 8, kLeftMargin - 8, 16),
                             Qt::AlignRight | Qt::AlignVCenter, label);
        }

        if (m_style == Style::Bars) {
            const double slot = chartRect.width() / std::max<qsizetype>(1, m_points.size());
            const double barWidth = std::max(4.0, slot * 0.55);
            painter.setPen(Qt::NoPen);
            painter.setBrush(accent);
            for (qsizetype i = 0; i < m_points.size(); ++i) {
                const QPointF top = toWidget(m_points.at(i));
                const double x = chartRect.left() + i * slot + (slot - barWidth) / 2.0;
                painter.drawRoundedRect(QRectF(x, top.y(), barWidth, chartRect.bottom() - top.y()), 3, 3);
            }
        } else {
            QPainterPath linePath;
            QPainterPath fillPath;
            for (qsizetype i = 0; i < m_points.size(); ++i) {
                const QPointF point = toWidget(m_points.at(i));
                if (i == 0) {
                    linePath.moveTo(point);
                    fillPath.moveTo(point.x(), chartRect.bottom());
                    fillPath.lineTo(point);
                } else {
                    linePath.lineTo(point);
                    fillPath.lineTo(point);
                }
            }
            fillPath.lineTo(toWidget(m_points.last()).x(), chartRect.bottom());
            fillPath.closeSubpath();

            QColor fill = accent;
            fill.setAlpha(32);
            painter.fillPath(fillPath, fill);
            painter.setPen(QPen(accent, 2.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(linePath);

            painter.setBrush(accent);
            painter.setPen(Qt::NoPen);
            for (const QPointF &point : m_points) {
                painter.drawEllipse(toWidget(point), 3.5, 3.5);
            }
        }
    }

    // Axis titles.
    painter.setPen(textColor);
    if (!m_xTitle.isEmpty()) {
        painter.drawText(QRectF(chartRect.left(), height() - kBottomMargin + 18, chartRect.width(), 18),
                         Qt::AlignCenter, m_xTitle);
    }
    if (!m_yTitle.isEmpty()) {
        painter.save();
        painter.translate(12, chartRect.center().y());
        painter.rotate(-90);
        painter.drawText(QRectF(-chartRect.height() / 2.0, -9, chartRect.height(), 18),
                         Qt::AlignCenter, m_yTitle);
        painter.restore();
    }

    if (!m_seriesLabel.isEmpty()) {
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(QRectF(kLeftMargin, 4, chartRect.width(), 20),
                         Qt::AlignLeft | Qt::AlignVCenter, m_seriesLabel);
    }
}

} // namespace equilorien::desktop
