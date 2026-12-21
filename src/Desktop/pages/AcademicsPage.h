#pragma once

#include "widgets/CommonWidgets.h"

class QComboBox;
class QDateTimeEdit;
class QDoubleSpinBox;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;
class QTimer;

namespace equilorien::desktop {

class BarChart;
class CurveChart;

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
    QWidget *buildGoalsTab();
    QWidget *buildPreferencesTab();
    QWidget *buildCounterfactualTab();

    void updateSimulatorState();
    void runSimulation();
    void loadAssessmentInputs();
    void saveAssessmentInputs();
    void refreshGrading();
    void refreshSensitivity();

    void runPreparation();
    // Fills the preparation tables from one completed run.
    void showPreparationRun(const PreparationRunView &run);
    void scheduleSimulatorUpdate();
    void updateSimulator();
    // Polls the background jobs from the timer; never blocks.
    void pollJobs();
    void showFrontier(const PreparationFrontierView &frontier);
    void showNextMarginal(const PreparationRunView &run);
    void refreshGoals();
    void saveGoal();
    void saveTopic();
    void refreshPlacement();
    void refreshPreferences();
    void savePairwisePreference();
    void saveMinimumPreference();
    void saveProtectedPreference();
    void removePreference();
    void runCounterfactual();
    void updateCounterfactualState();

    MetricDisplay *m_projectedMetric = nullptr;
    MetricDisplay *m_goalMetric = nullptr;
    MetricDisplay *m_recordedMetric = nullptr;
    MetricDisplay *m_simulatedMetric = nullptr;
    DataTable *m_courseTable = nullptr;
    DataTable *m_assessmentTable = nullptr;
    QComboBox *m_assessmentEdit = nullptr;
    QDoubleSpinBox *m_assessmentExpected = nullptr;
    QDoubleSpinBox *m_assessmentTarget = nullptr;
    QDoubleSpinBox *m_assessmentCeiling = nullptr;
    QDoubleSpinBox *m_assessmentPreparedness = nullptr;
    QSpinBox *m_assessmentPreparation = nullptr;
    QComboBox *m_assessmentRecovery = nullptr;
    QLabel *m_assessmentNote = nullptr;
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
    BarChart *m_sensitivityChart = nullptr;

    // Validated planning pipeline.
    QSpinBox *m_preparationMinutes = nullptr;
    QComboBox *m_preparationObjective = nullptr;
    QComboBox *m_curveFamily = nullptr;
    QPushButton *m_planButton = nullptr;
    DataTable *m_preparationTable = nullptr;
    DataTable *m_placedTable = nullptr;
    DataTable *m_remainingTable = nullptr;
    QPlainTextEdit *m_preparationNote = nullptr;
    QLabel *m_validationVerdict = nullptr;
    QProgressBar *m_jobProgress = nullptr;
    QLabel *m_jobState = nullptr;
    QPushButton *m_cancelPreparation = nullptr;
    QTimer *m_jobTimer = nullptr;
    int m_preparationJobId = 0;
    int m_frontierJobId = 0;
    int m_marginalJobId = 0;

    // Marginal-benefit simulator.
    QSlider *m_simulatorBudget = nullptr;
    QSpinBox *m_simulatorBudgetValue = nullptr;
    QTimer *m_simulatorTimer = nullptr;
    DataTable *m_frontierTable = nullptr;
    DataTable *m_nextMarginalTable = nullptr;
    QLabel *m_frontierNote = nullptr;
    CurveChart *m_frontierChart = nullptr;

    // Goals, topics and spacing.
    QComboBox *m_goalCourse = nullptr;
    QDoubleSpinBox *m_goalTarget = nullptr;
    QDoubleSpinBox *m_goalMinimum = nullptr;
    QDoubleSpinBox *m_goalImportance = nullptr;
    QComboBox *m_goalMode = nullptr;
    DataTable *m_goalTable = nullptr;
    QComboBox *m_topicCourse = nullptr;
    QLineEdit *m_topicName = nullptr;
    QDoubleSpinBox *m_topicMastery = nullptr;
    DataTable *m_topicTable = nullptr;
    DataTable *m_sharedTopicTable = nullptr;
    DataTable *m_recoveryTable = nullptr;
    QSpinBox *m_spacingMinimum = nullptr;
    QSpinBox *m_spacingMaximum = nullptr;
    QSpinBox *m_spacingGap = nullptr;
    QSpinBox *m_spacingSessions = nullptr;
    QPlainTextEdit *m_placementPreview = nullptr;

    // Preference elicitation.
    QComboBox *m_questionChoice = nullptr;
    QComboBox *m_preferenceAssessment = nullptr;
    QDoubleSpinBox *m_minimumOutcome = nullptr;
    QSpinBox *m_protectedMinutes = nullptr;
    DataTable *m_preferenceTable = nullptr;

    // Counterfactual workflow.
    QComboBox *m_counterfactualOperation = nullptr;
    QComboBox *m_counterfactualSubject = nullptr;
    QSpinBox *m_counterfactualAmount = nullptr;
    QDoubleSpinBox *m_counterfactualTarget = nullptr;
    QLineEdit *m_protectedWindowId = nullptr;
    QDateTimeEdit *m_protectedFrom = nullptr;
    QDateTimeEdit *m_protectedTo = nullptr;
    QPushButton *m_counterfactualRun = nullptr;
    QLabel *m_counterfactualResult = nullptr;
    QPlainTextEdit *m_counterfactualEvidence = nullptr;
};

} // namespace equilorien::desktop
