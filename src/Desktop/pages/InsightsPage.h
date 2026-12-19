#pragma once

#include "widgets/CommonWidgets.h"

class QLabel;
class QPushButton;

namespace equilorien::desktop {

class CurveChart;
class DataTable;

class InsightsPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit InsightsPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

private:
    void updateActions();

    MetricDisplay *m_durationAccuracy = nullptr;
    MetricDisplay *m_calibration = nullptr;
    MetricDisplay *m_workload = nullptr;
    DataTable *m_proposals = nullptr;
    CurveChart *m_workloadChart = nullptr;
    QLabel *m_actionNote = nullptr;
    QPushButton *m_accept = nullptr;
    QPushButton *m_reject = nullptr;
    QPushButton *m_modify = nullptr;
    QPushButton *m_reset = nullptr;
};

} // namespace equilorien::desktop
