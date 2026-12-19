#pragma once

#include <QVector>
#include <QWidget>

namespace equilorien::desktop {

// Owner-drawn availability heatmap: seven day rows by hour columns.
// Values are 0..100, or -1 for "unknown". An empty matrix draws a neutral grid
// with an explicit "no availability data" message.
class AvailabilityGrid : public QWidget {
    Q_OBJECT
public:
    explicit AvailabilityGrid(QWidget *parent = nullptr);

    void setAvailability(const QVector<QVector<int>> &values);
    void clear();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<QVector<int>> m_values;
};

} // namespace equilorien::desktop
