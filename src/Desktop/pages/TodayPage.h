#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTimer;

namespace equilorien::desktop {

class MetricDisplay;

class TodayPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit TodayPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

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
    QLabel *m_recommendation = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_deferButton = nullptr;
    QTimer *m_clock = nullptr;

    QList<ScheduleEntry> m_entries;
    QList<ResponsibilitySummary> m_responsibilities;
    QString m_recommendedEntryId;
    QString m_recommendedEntryKind;
};

} // namespace equilorien::desktop
