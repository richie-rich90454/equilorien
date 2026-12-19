#pragma once

#include <QPointF>
#include <QVector>
#include <QWidget>

namespace equilorien::desktop {

// Owner-drawn chart used for marginal-benefit curves and workload bars.
// With no points it draws only the axes and an honest empty message.
class CurveChart : public QWidget {
    Q_OBJECT
public:
    enum class Style { Line, Bars };

    explicit CurveChart(QWidget *parent = nullptr);

    void setStyle(Style style);
    void setPoints(const QVector<QPointF> &points);
    void setAxisTitles(const QString &xTitle, const QString &yTitle);
    void setSeriesLabel(const QString &label);
    void setEmptyMessage(const QString &message);
    void clear();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<QPointF> m_points;
    Style m_style = Style::Line;
    QString m_xTitle;
    QString m_yTitle;
    QString m_seriesLabel;
    QString m_emptyMessage;
};

} // namespace equilorien::desktop
