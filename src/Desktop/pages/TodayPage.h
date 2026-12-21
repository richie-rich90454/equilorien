#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTimer;

namespace equilorien::desktop {

class BarChart;
class MetricDisplay;
class ReminderPanel;
class SessionPanel;

class TodayPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit TodayPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

signals:
    void openResponsibilityRequested(const QString &responsibilityId);

private:
    void updateDerived();
    void updateDueList();

    MetricDisplay *m_nowMetric = nullptr;
    MetricDisplay *m_nextMetric = nullptr;
    MetricDisplay *m_usableMetric = nullptr;
    MetricDisplay *m_dueMetric = nullptr;

    QLabel *m_nowLabel = nullptr;
    QLabel *m_nextLabel = nullptr;
    QLabel *m_realismLabel = nullptr;
    QProgressBar *m_realismBar = nullptr;
    QListWidget *m_dueList = nullptr;
    QLabel *m_dueEmpty = nullptr;
    BarChart *m_workloadChart = nullptr;
    QLabel *m_recommendation = nullptr;
    QLabel *m_recommendationWhy = nullptr;
    QLabel *m_recommendationAlternatives = nullptr;
    QLabel *m_recommendationThreats = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_deferButton = nullptr;
    QTimer *m_clock = nullptr;
    SessionPanel *m_sessions = nullptr;
    ReminderPanel *m_reminders = nullptr;

    QList<ScheduleEntry> m_entries;
    QList<ResponsibilitySummary> m_responsibilities;
    QString m_recommendedEntryId;
    QString m_recommendedEntryKind;
};

} // namespace equilorien::desktop
