#pragma once

#include "widgets/CommonWidgets.h"

class QComboBox;
class QDoubleSpinBox;
class QPushButton;
class QSpinBox;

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
    void runSimulation();
    void refreshGrading();
    void refreshSensitivity();
    void runPreparation();

    MetricDisplay *m_projectedMetric = nullptr;
    MetricDisplay *m_goalMetric = nullptr;
    MetricDisplay *m_recordedMetric = nullptr;
    MetricDisplay *m_simulatedMetric = nullptr;
    DataTable *m_courseTable = nullptr;
    DataTable *m_assessmentTable = nullptr;
    DataTable *m_resultsTable = nullptr;
    QComboBox *m_gradingCourse = nullptr;
    DataTable *m_categoryTable = nullptr;
    QComboBox *m_simulatorCourse = nullptr;
    QDoubleSpinBox *m_simulatorScore = nullptr;
    QDoubleSpinBox *m_simulatorWeight = nullptr;
    QPushButton *m_simulateButton = nullptr;
    QLabel *m_simulatorNote = nullptr;
    QComboBox *m_sensitivityCourse = nullptr;
    DataTable *m_sensitivityTable = nullptr;
    QSpinBox *m_preparationMinutes = nullptr;
    QPushButton *m_planButton = nullptr;
    DataTable *m_preparationTable = nullptr;
    QLabel *m_preparationNote = nullptr;
};

} // namespace equilorien::desktop
