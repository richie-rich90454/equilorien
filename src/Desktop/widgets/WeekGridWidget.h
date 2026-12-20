#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QPointF>
#include <QWidget>

#include <optional>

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
    void entryMoved(const QString &id, const QDate &date, const QTime &time);
    void entryResized(const QString &id, int minutes);

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    QRectF headerRect() const;
    QRectF gridRect() const;
    std::optional<QRectF> entryRect(const ScheduleEntry &entry) const;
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

    QString m_dragId;
    QPointF m_pressPosition;
    QDate m_dragDate;
    QTime m_dragStart;
    int m_dragMinutes = 0;
    bool m_resizing = false;
    bool m_dragging = false;
};

} // namespace equilorien::desktop
