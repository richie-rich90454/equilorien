#pragma once

#include <QColor>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

namespace equilorien::desktop {

// A compact grouped bar chart drawn with QPainter. It shows only the values it
// was given: an empty value is a gap, never a zero bar.
class BarChart : public QWidget {
    Q_OBJECT
public:
    struct Series {
        QString label;
        QColor color;
        QVector<double> values; // aligned with the categories; NaN is a gap
    };

    explicit BarChart(QWidget *parent = nullptr);

    void setCategories(const QStringList &categories);
    void setSeries(const QVector<Series> &series);
    void setAxisTitles(const QString &categoryAxis, const QString &valueAxis);
    void setEmptyMessage(const QString &message);
    void clear();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QStringList m_categories;
    QVector<Series> m_series;
    QString m_categoryAxis;
    QString m_valueAxis;
    QString m_emptyMessage;
};

} // namespace equilorien::desktop
