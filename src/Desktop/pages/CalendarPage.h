#pragma once

#include <QDate>
#include <QPair>

#include "widgets/CommonWidgets.h"

class QCalendarWidget;
class QComboBox;
class QLabel;
class QStackedWidget;
class QTimer;

namespace equilorien::desktop {

class DataTable;
class WeekGridWidget;

class CalendarPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit CalendarPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

private:
    void applyView();
    void shiftRange(int direction);
    void goToToday();
    void updateRangeLabel();
    void updateMonthSummary();
    void populateAgenda();
    QPair<QDate, QDate> visibleRange() const;
    QDate weekStart() const;

    QDate m_anchorDate;
    QComboBox *m_viewCombo = nullptr;
    QLabel *m_rangeHint = nullptr;
    QStackedWidget *m_views = nullptr;
    WeekGridWidget *m_grid = nullptr;
    QCalendarWidget *m_month = nullptr;
    QLabel *m_monthSummary = nullptr;
    DataTable *m_agenda = nullptr;
    QTimer *m_clock = nullptr;
    QList<ScheduleEntry> m_entries;
};

} // namespace equilorien::desktop
