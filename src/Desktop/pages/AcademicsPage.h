#pragma once

#include "widgets/CommonWidgets.h"

class QComboBox;
class QDoubleSpinBox;
class QPushButton;

namespace equilorien::desktop {

class AcademicsPage : public WorkspacePage {
    Q_OBJECT
public:
    explicit AcademicsPage(WorkspaceFacade *facade, QWidget *parent = nullptr);

    void refresh() override;

private:
    QWidget *buildCoursesTab();
    QWidget *buildGradingTab();
    QWidget *buildAssessmentsTab();
    QWidget *buildSensitivityTab();
    QWidget *buildSimulatorTab();
    QWidget *buildPreparationTab();
    void updateSimulatorState();

    MetricDisplay *m_projectedMetric = nullptr;
    MetricDisplay *m_goalMetric = nullptr;
    MetricDisplay *m_recordedMetric = nullptr;
    MetricDisplay *m_simulatedMetric = nullptr;
    DataTable *m_courseTable = nullptr;
    DataTable *m_assessmentTable = nullptr;
    DataTable *m_resultsTable = nullptr;
    QComboBox *m_simulatorCourse = nullptr;
    QDoubleSpinBox *m_simulatorScore = nullptr;
    QDoubleSpinBox *m_simulatorWeight = nullptr;
    QPushButton *m_simulateButton = nullptr;
};

} // namespace equilorien::desktop
