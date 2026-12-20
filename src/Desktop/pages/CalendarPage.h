#pragma once

#include <QDate>
#include <QPair>
#include <QSet>

#include "widgets/CommonWidgets.h"

class QCalendarWidget;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace equilorien::desktop {

class AvailabilityGrid;
class DataTable;
class WeekGridWidget;

class CalendarPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit CalendarPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

    // View identifiers, also used as combo box order.
    enum class ViewKind {
        Day,
        TwoDays,
        ThreeDays,
        Workweek,
        Week,
        Month,
        Year,
        Timeline,
        Agenda,
        Workload,
        Academic,
        MultiPerson
    };
    ViewKind currentView() const;

private:
    void applyView();
    void shiftRange(int direction);
    void goToToday();
    void updateRangeLabel();
    void updateMonthSummary();
    void populateAgenda();
    void populateTimeline();
    void populateYear();
    void populateWorkload();
    void populateAcademic();
    void populateAvailability();
    void applyFilters();
    void lockSelected();
    void editOccurrences();
    void copySelected();
    void pasteClipboard();
    void relocateEntry(const QString &id, const QDate &date, const QTime &time);
    void resizeEntry(const QString &id, int minutes);
    QPair<QDate, QDate> visibleRange() const;
    QDate weekStart() const;
    int gridDayCount() const;
    QSet<QString> conflictIds() const;
    void updateLockAction();

    QDate m_anchorDate;
    QComboBox *m_viewCombo = nullptr;
    QLineEdit *m_search = nullptr;
    QComboBox *m_kindFilter = nullptr;
    QLabel *m_rangeHint = nullptr;
    QLabel *m_feedback = nullptr;
    QStackedWidget *m_views = nullptr;
    WeekGridWidget *m_grid = nullptr;
    QCalendarWidget *m_month = nullptr;
    QLabel *m_monthSummary = nullptr;
    DataTable *m_agenda = nullptr;
    DataTable *m_timeline = nullptr;
    DataTable *m_year = nullptr;
    DataTable *m_workload = nullptr;
    DataTable *m_academic = nullptr;
    AvailabilityGrid *m_availability = nullptr;
    QPushButton *m_lockButton = nullptr;
    QPushButton *m_occurrenceButton = nullptr;
    QTimer *m_clock = nullptr;
    QList<ScheduleEntry> m_entries;
    QList<ScheduleEntry> m_visible;
    struct ClipboardEntry {
        QString title;
        int minutes = 0;
    };
    QList<ClipboardEntry> m_clipboard;
};

} // namespace equilorien::desktop
