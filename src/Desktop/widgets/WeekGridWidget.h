#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QWidget>

#include "core/WorkspaceFacade.h"

namespace equilorien::desktop {

// Owner-drawn day/week time grid. Draws the hour grid, scheduled entries, the
// current-time indicator and a keyboard focus cell. It never creates entries:
// what is drawn comes from the facade.
class WeekGridWidget : public QWidget {
    Q_OBJECT
public:
    explicit WeekGridWidget(QWidget *parent = nullptr);

    void setDays(const QDate &startDate, int dayCount);
    void setEntries(const QList<ScheduleEntry> &entries);
    void setNow(const QDateTime &now);
    void goToToday();

    QDate focusedDate() const;
    int focusedMinutes() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void focusedDateChanged(const QDate &date);

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    QRectF headerRect() const;
    QRectF gridRect() const;
    int minutesAt(double y) const;
    double yForMinutes(int minutes) const;
    int dayAt(double x) const;
    void moveFocus(int dayDelta, int minuteDelta);
    void announceFocus();

    QDate m_startDate;
    int m_dayCount = 7;
    QList<ScheduleEntry> m_entries;
    QDateTime m_now;
    QDate m_focusDate;
    int m_focusMinutes = 9 * 60;
};

} // namespace equilorien::desktop
