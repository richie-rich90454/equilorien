#include "pages/AcademicsPage.h"

#include <QComboBox>
#include <QDateTimeEdit>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItem>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "widgets/BarChart.h"
#include "widgets/CurveChart.h"

namespace equilorien::desktop {
namespace {

QLabel *note(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

void appendRow(DataTable *table, const QStringList &values)
{
    QList<QStandardItem *> row;
    for (const QString &value : values) {
        auto *item = new QStandardItem(value);
        item->setEditable(false);
        row << item;
    }
    table->model()->appendRow(row);
}

QPlainTextEdit *readOnlyText(QWidget *parent, int minimumHeight)
{
    auto *text = new QPlainTextEdit(parent);
    text->setReadOnly(true);
    text->setMinimumHeight(minimumHeight);
    return text;
}

QStringList joinedSections(const QList<QPair<QString, QStringList>> &sections)
{
    QStringList lines;
    for (const auto &[title, items] : sections) {
        if (items.isEmpty()) {
            continue;
        }
        if (!lines.isEmpty()) {
            lines << QString();
        }
        lines << title;
        for (const QString &item : items) {
            lines << QStringLiteral("  - ") + item;
        }
    }
    return lines;
}

} // namespace

AcademicsPage::AcademicsPage(WorkspaceFacade *facade, QWidget *parent)
    : WorkspacePage(facade, parent)
{
    setObjectName(QStringLiteral("pageContent"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    layout->addWidget(new PageHeader(tr("Academics"),
                                     tr("Courses, recorded results, projections and goals."), this));
    layout->addWidget(new Banner(
        tr("Recorded results are facts. Projections, sensitivity and simulations are estimates and are labeled separately."),
        Banner::Tone::Info, this));

    auto *tabs = new QTabWidget(this);
    tabs->addTab(buildCoursesTab(), tr("Courses"));
    tabs->addTab(buildGradingTab(), tr("Grading"));
    tabs->addTab(buildAssessmentsTab(), tr("Assessments"));
    tabs->addTab(buildSensitivityTab(), tr("Sensitivity"));
    tabs->addTab(buildSimulatorTab(), tr("Simulator"));
    tabs->addTab(buildPreparationTab(), tr("Preparation"));
    tabs->addTab(buildGoalsTab(), tr("Goals & topics"));
    tabs->addTab(buildPreferencesTab(), tr("Preferences"));
    tabs->addTab(buildCounterfactualTab(), tr("Counterfactuals"));
    layout->addWidget(tabs, 1);

    refresh();
}

QWidget *AcademicsPage::buildCoursesTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *metrics = new QHBoxLayout;
    metrics->setSpacing(10);
    m_projectedMetric = new MetricDisplay(tr("Projected grade"), page);
    m_goalMetric = new MetricDisplay(tr("Goal"), page);
    m_recordedMetric = new MetricDisplay(tr("Recorded average"), page);
    metrics->addWidget(m_projectedMetric);
    metrics->addWidget(m_goalMetric);
    metrics->addWidget(m_recordedMetric);
    layout->addLayout(metrics);

    m_courseTable = new DataTable({tr("Course"), tr("Title"), tr("Current"), tr("Projected"), tr("Goal")},
                                  tr("No courses loaded. Open a workspace to load your courses."), page);
    layout->addWidget(m_courseTable, 1);
    return page;
}

QWidget *AcademicsPage::buildGradingTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *categories = new SectionCard(tr("Grading categories"), page);
    m_gradingCourse = new QComboBox(categories);
    m_gradingCourse->setAccessibleName(tr("Course whose grading categories are shown"));
    categories->contentLayout()->addWidget(m_gradingCourse);
    m_categoryTable = new DataTable({tr("Category"), tr("Weight"), tr("Drop lowest")},
                                    tr("No grading policy is stored for this course."), categories);
    categories->contentLayout()->addWidget(m_categoryTable);
    layout->addWidget(categories);

    auto *results = new SectionCard(tr("Recorded results"), page);
    results->setSubtitle(tr("These values are recorded facts, not projections."));
    m_resultsTable = new DataTable({tr("Assessment"), tr("Category"), tr("Score"), tr("Weight"), tr("Date")},
                                   tr("No recorded results yet."), results);
    results->contentLayout()->addWidget(m_resultsTable);
    layout->addWidget(results, 1);

    connect(m_gradingCourse, &QComboBox::currentIndexChanged, this, [this](int) { refreshGrading(); });
    return page;
}

QWidget *AcademicsPage::buildAssessmentsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    layout->addWidget(note(tr("Upcoming assessments come from the workspace schedule. Nothing is inferred."), page));
    m_assessmentTable = new DataTable({tr("Assessment"), tr("Date"), tr("Time"), tr("Duration")},
                                      tr("No upcoming assessments in the next 90 days."), page);
    layout->addWidget(m_assessmentTable, 1);

    auto *inputCard = new SectionCard(tr("Advanced assessment inputs"), page);
    inputCard->setSubtitle(tr("Only values with a stored field are editable. Leave a value unset instead of guessing."));
    auto *form = new QFormLayout;
    m_assessmentEdit = new QComboBox(inputCard);
    const auto optionalSpin = [](QWidget *parent) {
        auto *spin = new QDoubleSpinBox(parent);
        spin->setRange(-1.0, 100.0);
        spin->setDecimals(1);
        spin->setSpecialValueText(QObject::tr("Not set"));
        spin->setSuffix(QStringLiteral("%"));
        return spin;
    };
    m_assessmentExpected = optionalSpin(inputCard);
    m_assessmentTarget = optionalSpin(inputCard);
    m_assessmentCeiling = optionalSpin(inputCard);
    m_assessmentPreparedness = optionalSpin(inputCard);
    m_assessmentPreparation = new QSpinBox(inputCard);
    m_assessmentPreparation->setRange(0, 24 * 60);
    m_assessmentPreparation->setSingleStep(15);
    m_assessmentPreparation->setSuffix(tr(" min"));
    m_assessmentRecovery = new QComboBox(inputCard);
    form->addRow(tr("Assessment"), m_assessmentEdit);
    form->addRow(tr("Expected score"), m_assessmentExpected);
    form->addRow(tr("Target score"), m_assessmentTarget);
    form->addRow(tr("Best plausible score"), m_assessmentCeiling);
    form->addRow(tr("Preparedness"), m_assessmentPreparedness);
    form->addRow(tr("Preparation planned"), m_assessmentPreparation);
    form->addRow(tr("Recovery policy"), m_assessmentRecovery);
    inputCard->contentLayout()->addLayout(form);
    auto *saveInputs = new QPushButton(tr("Save assessment inputs"), inputCard);
    inputCard->contentLayout()->addWidget(saveInputs);
    m_assessmentNote = note(QString(), inputCard);
    inputCard->contentLayout()->addWidget(m_assessmentNote);
    layout->addWidget(inputCard);

    connect(m_assessmentEdit, &QComboBox::currentIndexChanged, this, [this](int) { loadAssessmentInputs(); });
    connect(saveInputs, &QPushButton::clicked, this, &AcademicsPage::saveAssessmentInputs);
    return page;
}

QWidget *AcademicsPage::buildSensitivityTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *card = new SectionCard(tr("Grade sensitivity"), page);
    card->setSubtitle(tr("How much one percentage point on an assessment moves the course grade, re-evaluated by the grading engine. This is a model-based estimate."));
    m_sensitivityCourse = new QComboBox(card);
    m_sensitivityCourse->setAccessibleName(tr("Course whose grade sensitivity is shown"));
    card->contentLayout()->addWidget(m_sensitivityCourse);
    m_sensitivityTable = new DataTable({tr("Assessment"), tr("Change per point"), tr("Effective weight"), tr("Method")},
                                        tr("No recorded results to analyze for this course."), card);
    card->contentLayout()->addWidget(m_sensitivityTable);
    m_sensitivityChart = new BarChart(card);
    m_sensitivityChart->setAxisTitles(tr("Assessment"), tr("Percentage points"));
    m_sensitivityChart->setEmptyMessage(tr("No recorded results to analyze for this course."));
    card->contentLayout()->addWidget(m_sensitivityChart);
    layout->addWidget(card);
    layout->addStretch(1);

    connect(m_sensitivityCourse, &QComboBox::currentIndexChanged, this, [this](int) { refreshSensitivity(); });
    return page;
}

QWidget *AcademicsPage::buildSimulatorTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    layout->addWidget(new Banner(
        tr("Simulator - nothing entered here changes recorded grades or the real plan."),
        Banner::Tone::Warning, page));

    auto *card = new SectionCard(tr("What-if grade"), page);
    auto *form = new QFormLayout;
    m_simulatorCourse = new QComboBox(card);
    m_simulatorScore = new QDoubleSpinBox(card);
    m_simulatorScore->setRange(0.0, 100.0);
    m_simulatorScore->setDecimals(1);
    m_simulatorScore->setSuffix(QStringLiteral("%"));
    m_simulatorWeight = new QDoubleSpinBox(card);
    m_simulatorWeight->setRange(0.0, 100.0);
    m_simulatorWeight->setDecimals(1);
    m_simulatorWeight->setSuffix(QStringLiteral("%"));
    m_simulateButton = new QPushButton(tr("Calculate"), card);
    m_simulateButton->setEnabled(false);
    m_simulateButton->setToolTip(tr("A grading policy from the workspace is required."));
    form->addRow(tr("Course"), m_simulatorCourse);
    form->addRow(tr("Hypothetical score"), m_simulatorScore);
    form->addRow(tr("Weight"), m_simulatorWeight);
    card->contentLayout()->addLayout(form);
    m_simulatedMetric = new MetricDisplay(tr("Simulated grade"), card);
    card->contentLayout()->addWidget(m_simulatedMetric);
    m_simulatorNote = note(QString(), card);
    card->contentLayout()->addWidget(m_simulatorNote);
    card->contentLayout()->addWidget(m_simulateButton);
    layout->addWidget(card);
    layout->addStretch(1);

    connect(m_simulateButton, &QPushButton::clicked, this, &AcademicsPage::runSimulation);
    connect(m_simulatorCourse, &QComboBox::currentIndexChanged, this, [this](int) { updateSimulatorState(); });
    return page;
}

QWidget *AcademicsPage::buildPreparationTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *card = new SectionCard(tr("Validated preparation plan"), page);
    card->setSubtitle(tr("Allocation, placement, independent validation and revision - not an allocation alone."));
    auto *controls = new QHBoxLayout;
    m_preparationMinutes = new QSpinBox(card);
    m_preparationMinutes->setRange(0, 24 * 60);
    m_preparationMinutes->setValue(120);
    m_preparationMinutes->setSuffix(tr(" min"));
    m_preparationMinutes->setAccessibleName(tr("Available preparation minutes"));
    m_preparationObjective = new QComboBox(card);
    m_preparationObjective->setAccessibleName(tr("Academic optimization objective"));
    m_curveFamily = new QComboBox(card);
    m_curveFamily->setAccessibleName(tr("Preparation benefit curve family"));
    m_curveFamily->addItem(tr("Linear"), QStringLiteral("linear"));
    m_curveFamily->addItem(tr("Diminishing returns"), QStringLiteral("diminishing"));
    m_curveFamily->addItem(tr("Threshold"), QStringLiteral("threshold"));
    m_curveFamily->setToolTip(tr("The curve family is a shape assumption for how study time maps to score. "
                                "Control-point curves need explicit points and are edited in Decisions."));
    m_planButton = new QPushButton(tr("Run validated plan"), card);
    controls->addWidget(new QLabel(tr("Available time"), card));
    controls->addWidget(m_preparationMinutes);
    controls->addWidget(new QLabel(tr("Objective"), card));
    controls->addWidget(m_preparationObjective, 1);
    controls->addWidget(new QLabel(tr("Curve"), card));
    controls->addWidget(m_curveFamily);
    controls->addWidget(m_planButton);
    card->contentLayout()->addLayout(controls);

    auto *jobRow = new QHBoxLayout;
    m_jobProgress = new QProgressBar(card);
    m_jobProgress->setRange(0, 100);
    m_jobProgress->setTextVisible(true);
    m_jobProgress->setVisible(false);
    m_jobState = note(QString(), card);
    m_cancelPreparation = new QPushButton(tr("Cancel"), card);
    m_cancelPreparation->setEnabled(false);
    jobRow->addWidget(m_jobProgress, 1);
    jobRow->addWidget(m_cancelPreparation);
    card->contentLayout()->addLayout(jobRow);
    card->contentLayout()->addWidget(m_jobState);

    m_validationVerdict = note(QString(), card);
    card->contentLayout()->addWidget(m_validationVerdict);

    m_preparationTable = new DataTable({tr("Assessment"), tr("Allocated"), tr("Score before"),
                                        tr("Score after"), tr("Course-grade points"), tr("Next marginal")},
                                       tr("No preparation estimates yet."), card);
    card->contentLayout()->addWidget(m_preparationTable);
    m_placedTable = new DataTable({tr("Session"), tr("Date"), tr("Start"), tr("Minutes")},
                                  tr("Nothing has been placed in the calendar yet."), card);
    card->contentLayout()->addWidget(m_placedTable);
    m_remainingTable = new DataTable({tr("Assessment"), tr("Unallocated minutes")},
                                     tr("Every allocated minute was placed."), card);
    card->contentLayout()->addWidget(m_remainingTable);
    m_preparationNote = readOnlyText(card, 150);
    card->contentLayout()->addWidget(m_preparationNote);
    layout->addWidget(card, 3);

    auto *simulator = new SectionCard(tr("Marginal-benefit simulator"), page);
    simulator->setSubtitle(tr("Move the budget and the frontier and the next marginal per assessment are recomputed by the solver."));
    auto *budgetRow = new QHBoxLayout;
    m_simulatorBudget = new QSlider(Qt::Horizontal, simulator);
    m_simulatorBudget->setRange(0, 24 * 60);
    m_simulatorBudget->setValue(120);
    m_simulatorBudgetValue = new QSpinBox(simulator);
    m_simulatorBudgetValue->setRange(0, 24 * 60);
    m_simulatorBudgetValue->setValue(120);
    m_simulatorBudgetValue->setSuffix(tr(" min"));
    budgetRow->addWidget(m_simulatorBudget, 1);
    budgetRow->addWidget(m_simulatorBudgetValue);
    simulator->contentLayout()->addLayout(budgetRow);
    m_frontierNote = note(QString(), simulator);
    simulator->contentLayout()->addWidget(m_frontierNote);
    m_frontierChart = new CurveChart(simulator);
    m_frontierChart->setAxisTitles(tr("Budget (minutes)"), tr("Objective value"));
    m_frontierChart->setSeriesLabel(tr("Solved frontier"));
    m_frontierChart->setEmptyMessage(tr("No solved frontier points yet."));
    simulator->contentLayout()->addWidget(m_frontierChart);
    m_frontierTable = new DataTable({tr("Budget"), tr("Objective"), tr("Allocated"), tr("Next marginal")},
                                    tr("No frontier yet."), simulator);
    simulator->contentLayout()->addWidget(m_frontierTable);
    m_nextMarginalTable = new DataTable({tr("Assessment"), tr("Next 15 minutes worth")},
                                        tr("No assessments to compare."), simulator);
    simulator->contentLayout()->addWidget(m_nextMarginalTable);
    layout->addWidget(simulator, 2);

    m_simulatorTimer = new QTimer(this);
    m_simulatorTimer->setSingleShot(true);
    m_simulatorTimer->setInterval(250);
    connect(m_simulatorTimer, &QTimer::timeout, this, &AcademicsPage::updateSimulator);
    m_jobTimer = new QTimer(this);
    m_jobTimer->setInterval(100);
    connect(m_jobTimer, &QTimer::timeout, this, &AcademicsPage::pollJobs);
    connect(m_cancelPreparation, &QPushButton::clicked, this, [this] {
        if (m_preparationJobId != 0) {
            m_facade->cancelBackgroundJob(m_preparationJobId);
        }
        for (const int id : {m_frontierJobId, m_marginalJobId}) {
            if (id != 0) {
                m_facade->cancelBackgroundJob(id);
            }
        }
    });
    connect(m_simulatorBudget, &QSlider::valueChanged, this, [this](int value) {
        const QSignalBlocker blocker(m_simulatorBudgetValue);
        m_simulatorBudgetValue->setValue(value);
        scheduleSimulatorUpdate();
    });
    connect(m_simulatorBudgetValue, &QSpinBox::valueChanged, this, [this](int value) {
        const QSignalBlocker blocker(m_simulatorBudget);
        m_simulatorBudget->setValue(value);
        scheduleSimulatorUpdate();
    });
    connect(m_preparationObjective, &QComboBox::currentIndexChanged, this, [this](int) {
        m_preparationTable->clear();
        m_nextMarginalTable->clear();
        scheduleSimulatorUpdate();
    });
    connect(m_curveFamily, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString error = m_facade->savePreparationCurveFamily(m_curveFamily->currentData().toString());
        if (!error.isEmpty()) {
            m_validationVerdict->setText(error);
        }
        scheduleSimulatorUpdate();
    });
    connect(m_planButton, &QPushButton::clicked, this, &AcademicsPage::runPreparation);
    return page;
}

QWidget *AcademicsPage::buildGoalsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *goalCard = new SectionCard(tr("Course goals"), page);
    goalCard->setSubtitle(tr("A target is an objective, not a guarantee. Minimum and lexicographic goals also act as a floor."));
    auto *goalForm = new QFormLayout;
    m_goalCourse = new QComboBox(goalCard);
    m_goalTarget = new QDoubleSpinBox(goalCard);
    m_goalTarget->setRange(0.0, 100.0);
    m_goalTarget->setValue(90.0);
    m_goalTarget->setSuffix(QStringLiteral("%"));
    m_goalMinimum = new QDoubleSpinBox(goalCard);
    m_goalMinimum->setRange(0.0, 100.0);
    m_goalMinimum->setSuffix(QStringLiteral("%"));
    m_goalImportance = new QDoubleSpinBox(goalCard);
    m_goalImportance->setRange(0.0, 1.0);
    m_goalImportance->setSingleStep(0.05);
    m_goalImportance->setValue(1.0);
    m_goalMode = new QComboBox(goalCard);
    m_goalMode->addItem(tr("Target"), QStringLiteral("target"));
    m_goalMode->addItem(tr("Minimum"), QStringLiteral("minimum"));
    m_goalMode->addItem(tr("Lexicographic"), QStringLiteral("lexicographic"));
    goalForm->addRow(tr("Course"), m_goalCourse);
    goalForm->addRow(tr("Target grade"), m_goalTarget);
    goalForm->addRow(tr("Minimum grade"), m_goalMinimum);
    goalForm->addRow(tr("Importance"), m_goalImportance);
    goalForm->addRow(tr("Mode"), m_goalMode);
    goalCard->contentLayout()->addLayout(goalForm);
    auto *goalButtons = new QHBoxLayout;
    auto *saveGoalButton = new QPushButton(tr("Save goal"), goalCard);
    auto *clearGoalButton = new QPushButton(tr("Clear goal"), goalCard);
    goalButtons->addWidget(saveGoalButton);
    goalButtons->addWidget(clearGoalButton);
    goalButtons->addStretch(1);
    goalCard->contentLayout()->addLayout(goalButtons);
    m_goalTable = new DataTable({tr("Course"), tr("Target"), tr("Minimum"), tr("Mode"), tr("Importance")},
                                tr("No course goals yet."), goalCard);
    goalCard->contentLayout()->addWidget(m_goalTable);
    layout->addWidget(goalCard, 2);

    auto *topicCard = new SectionCard(tr("Topic mastery and shared preparation"), page);
    topicCard->setSubtitle(tr("A preparation session on a shared topic counts once, not once per assessment."));
    auto *topicForm = new QFormLayout;
    m_topicCourse = new QComboBox(topicCard);
    m_topicName = new QLineEdit(topicCard);
    m_topicName->setPlaceholderText(tr("For example: titration calculations"));
    m_topicMastery = new QDoubleSpinBox(topicCard);
    m_topicMastery->setRange(0.0, 100.0);
    m_topicMastery->setSuffix(QStringLiteral("%"));
    topicForm->addRow(tr("Course"), m_topicCourse);
    topicForm->addRow(tr("Topic"), m_topicName);
    topicForm->addRow(tr("Mastery"), m_topicMastery);
    topicCard->contentLayout()->addLayout(topicForm);
    auto *saveTopicButton = new QPushButton(tr("Save mastery"), topicCard);
    topicCard->contentLayout()->addWidget(saveTopicButton);
    m_topicTable = new DataTable({tr("Course"), tr("Topic"), tr("Mastery"), tr("Observed")},
                                 tr("No topic mastery recorded."), topicCard);
    topicCard->contentLayout()->addWidget(m_topicTable);
    m_sharedTopicTable = new DataTable({tr("Shared topic"), tr("Courses"), tr("Lowest mastery")},
                                       tr("No shared topics yet."), topicCard);
    topicCard->contentLayout()->addWidget(m_sharedTopicTable);
    layout->addWidget(topicCard, 3);

    auto *spacingCard = new SectionCard(tr("Preparation spacing"), page);
    spacingCard->setSubtitle(tr("Six short sessions are not assumed equivalent to one long one; these limits decide the split."));
    auto *spacingForm = new QFormLayout;
    m_spacingMinimum = new QSpinBox(spacingCard);
    m_spacingMinimum->setRange(5, 240);
    m_spacingMinimum->setSuffix(tr(" min"));
    m_spacingMaximum = new QSpinBox(spacingCard);
    m_spacingMaximum->setRange(5, 480);
    m_spacingMaximum->setSuffix(tr(" min"));
    m_spacingGap = new QSpinBox(spacingCard);
    m_spacingGap->setRange(0, 240);
    m_spacingGap->setSuffix(tr(" min"));
    m_spacingSessions = new QSpinBox(spacingCard);
    m_spacingSessions->setRange(1, 8);
    // Recovery is part of the academic workspace, not a hidden engine detail:
    // the policy list comes from the stored course records.
    m_recoveryTable = new DataTable({tr("Course"), tr("Policy"), tr("Description"), tr("Max recovery")},
                                    tr("No recovery policies stored."), page);
    layout->addWidget(m_recoveryTable, 1);
    spacingForm->addRow(tr("Shortest session"), m_spacingMinimum);
    spacingForm->addRow(tr("Longest session"), m_spacingMaximum);
    spacingForm->addRow(tr("Gap between sessions"), m_spacingGap);
    spacingForm->addRow(tr("Sessions per day"), m_spacingSessions);
    spacingCard->contentLayout()->addLayout(spacingForm);
    auto *placementRow = new QHBoxLayout;
    auto *saveSpacingButton = new QPushButton(tr("Save spacing"), spacingCard);
    auto *previewButton = new QPushButton(tr("Preview placement"), spacingCard);
    placementRow->addWidget(saveSpacingButton);
    placementRow->addWidget(previewButton);
    placementRow->addStretch(1);
    spacingCard->contentLayout()->addLayout(placementRow);
    m_placementPreview = readOnlyText(spacingCard, 110);
    spacingCard->contentLayout()->addWidget(m_placementPreview);
    layout->addWidget(spacingCard, 2);

    connect(saveGoalButton, &QPushButton::clicked, this, &AcademicsPage::saveGoal);
    connect(clearGoalButton, &QPushButton::clicked, this, [this] {
        const QString courseId = m_goalCourse->currentData().toString();
        if (courseId.isEmpty()) {
            return;
        }
        const QString error = m_facade->removeCourseGoal(courseId);
        m_goalTable->setEmptyMessage(error.isEmpty() ? tr("Goal cleared.") : error);
        refreshGoals();
    });
    connect(saveTopicButton, &QPushButton::clicked, this, &AcademicsPage::saveTopic);
    connect(saveSpacingButton, &QPushButton::clicked, this, [this] {
        SpacingPreferenceView preference;
        preference.minimumSessionMinutes = m_spacingMinimum->value();
        preference.maximumSessionMinutes = m_spacingMaximum->value();
        preference.minimumGapMinutes = m_spacingGap->value();
        preference.maximumSessionsPerDay = m_spacingSessions->value();
        const QString error = m_facade->saveSpacingPreference(preference);
        m_placementPreview->setPlainText(error.isEmpty() ? tr("Spacing preference saved.") : error);
        refreshPlacement();
    });
    connect(previewButton, &QPushButton::clicked, this, &AcademicsPage::refreshPlacement);
    return page;
}

QWidget *AcademicsPage::buildPreferencesTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *questionCard = new SectionCard(tr("What would you prefer?"), page);
    questionCard->setSubtitle(tr("Concrete plans, not abstract weights. A recorded choice selects the matching objective."));
    m_questionChoice = new QComboBox(questionCard);
    questionCard->contentLayout()->addWidget(m_questionChoice);
    auto *pairButtons = new QHBoxLayout;
    auto *preferLeft = new QPushButton(tr("Prefer the first"), questionCard);
    auto *preferRight = new QPushButton(tr("Prefer the second"), questionCard);
    auto *indifferent = new QPushButton(tr("Indifferent"), questionCard);
    pairButtons->addWidget(preferLeft);
    pairButtons->addWidget(preferRight);
    pairButtons->addWidget(indifferent);
    pairButtons->addStretch(1);
    questionCard->contentLayout()->addLayout(pairButtons);
    layout->addWidget(questionCard);

    auto *outcomeRow = new QHBoxLayout;
    auto *minimumCard = new SectionCard(tr("Minimum acceptable outcome"), page);
    m_preferenceAssessment = new QComboBox(minimumCard);
    m_minimumOutcome = new QDoubleSpinBox(minimumCard);
    m_minimumOutcome->setRange(0.0, 100.0);
    m_minimumOutcome->setSuffix(QStringLiteral("%"));
    minimumCard->contentLayout()->addWidget(m_preferenceAssessment);
    minimumCard->contentLayout()->addWidget(m_minimumOutcome);
    auto *saveMinimum = new QPushButton(tr("Protect this minimum"), minimumCard);
    minimumCard->contentLayout()->addWidget(saveMinimum);
    outcomeRow->addWidget(minimumCard, 1);

    auto *protectedCard = new SectionCard(tr("Protected allocation"), page);
    m_protectedMinutes = new QSpinBox(protectedCard);
    m_protectedMinutes->setRange(0, 24 * 60);
    m_protectedMinutes->setSingleStep(15);
    m_protectedMinutes->setSuffix(tr(" min"));
    protectedCard->contentLayout()->addWidget(m_protectedMinutes);
    auto *saveProtected = new QPushButton(tr("Protect this time"), protectedCard);
    protectedCard->contentLayout()->addWidget(saveProtected);
    outcomeRow->addWidget(protectedCard, 1);
    layout->addLayout(outcomeRow);

    auto *storedCard = new SectionCard(tr("Recorded preferences"), page);
    m_preferenceTable = new DataTable({tr("Kind"), tr("Scope"), tr("Subject or choice"), tr("Value")},
                                      tr("No preferences recorded."), storedCard);
    storedCard->contentLayout()->addWidget(m_preferenceTable);
    auto *removeButton = new QPushButton(tr("Remove selected"), storedCard);
    storedCard->contentLayout()->addWidget(removeButton);
    layout->addWidget(storedCard, 1);

    connect(preferLeft, &QPushButton::clicked, this, [this] {
        m_questionChoice->setProperty("chosen", 0);
        savePairwisePreference();
    });
    connect(preferRight, &QPushButton::clicked, this, [this] {
        m_questionChoice->setProperty("chosen", 1);
        savePairwisePreference();
    });
    connect(indifferent, &QPushButton::clicked, this, [this] {
        m_questionChoice->setProperty("chosen", 2);
        savePairwisePreference();
    });
    connect(saveMinimum, &QPushButton::clicked, this, &AcademicsPage::saveMinimumPreference);
    connect(saveProtected, &QPushButton::clicked, this, &AcademicsPage::saveProtectedPreference);
    connect(removeButton, &QPushButton::clicked, this, &AcademicsPage::removePreference);
    return page;
}

QWidget *AcademicsPage::buildCounterfactualTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *card = new SectionCard(tr("Structured counterfactual"), page);
    card->setSubtitle(tr("Each question is a declared analysis operation over the planning pipeline. No language model is involved."));
    auto *form = new QFormLayout;
    m_counterfactualOperation = new QComboBox(card);
    m_counterfactualOperation->addItem(tr("What if I give more time?"), QStringLiteral("additional-time"));
    m_counterfactualOperation->addItem(tr("What do I lose by postponing?"), QStringLiteral("postponement-loss"));
    m_counterfactualOperation->addItem(tr("Smallest time that resolves the conflict"),
                                       QStringLiteral("minimum-time-to-resolve"));
    m_counterfactualOperation->addItem(tr("Which responsibility changes the outcome most?"),
                                       QStringLiteral("most-influential-responsibility"));
    m_counterfactualOperation->addItem(tr("Can I reach the target without sacrificing a protected window?"),
                                       QStringLiteral("target-without-protected-window"));
    m_counterfactualOperation->addItem(tr("How much workload is unavoidable?"),
                                       QStringLiteral("unavoidable-workload"));
    m_counterfactualSubject = new QComboBox(card);
    m_counterfactualAmount = new QSpinBox(card);
    m_counterfactualAmount->setRange(0, 24 * 60);
    m_counterfactualAmount->setSingleStep(15);
    m_counterfactualAmount->setValue(15);
    m_counterfactualAmount->setSuffix(tr(" min"));
    m_counterfactualTarget = new QDoubleSpinBox(card);
    m_counterfactualTarget->setRange(-1e6, 1e6);
    m_counterfactualTarget->setDecimals(3);
    m_protectedWindowId = new QLineEdit(card);
    m_protectedWindowId->setPlaceholderText(tr("Protected window id"));
    m_protectedFrom = new QDateTimeEdit(QDateTime::currentDateTime(), card);
    m_protectedFrom->setCalendarPopup(true);
    m_protectedTo = new QDateTimeEdit(QDateTime::currentDateTime().addSecs(2 * 3600), card);
    m_protectedTo->setCalendarPopup(true);
    form->addRow(tr("Question"), m_counterfactualOperation);
    form->addRow(tr("Assessment"), m_counterfactualSubject);
    form->addRow(tr("Amount"), m_counterfactualAmount);
    form->addRow(tr("Target objective"), m_counterfactualTarget);
    form->addRow(tr("Protected window"), m_protectedWindowId);
    form->addRow(tr("Window from"), m_protectedFrom);
    form->addRow(tr("Window to"), m_protectedTo);
    card->contentLayout()->addLayout(form);
    m_counterfactualRun = new QPushButton(tr("Run analysis"), card);
    card->contentLayout()->addWidget(m_counterfactualRun);
    m_counterfactualResult = note(QString(), card);
    card->contentLayout()->addWidget(m_counterfactualResult);
    m_counterfactualEvidence = readOnlyText(card, 180);
    card->contentLayout()->addWidget(m_counterfactualEvidence);
    layout->addWidget(card, 1);

    connect(m_counterfactualOperation, &QComboBox::currentIndexChanged, this,
            [this](int) { updateCounterfactualState(); });
    connect(m_counterfactualRun, &QPushButton::clicked, this, &AcademicsPage::runCounterfactual);
    return page;
}

void AcademicsPage::refresh()
{
    const QList<CourseSummary> courses = m_facade->courses();

    m_courseTable->clear();
    {
        const QSignalBlocker gradingBlocker(m_gradingCourse);
        const QSignalBlocker simulatorBlocker(m_simulatorCourse);
        const QSignalBlocker sensitivityBlocker(m_sensitivityCourse);
        m_gradingCourse->clear();
        m_simulatorCourse->clear();
        m_sensitivityCourse->clear();
        for (const CourseSummary &course : courses) {
            const QString label = course.code.isEmpty() ? course.title : course.code;
            m_gradingCourse->addItem(label, course.id);
            m_simulatorCourse->addItem(label, course.id);
            m_sensitivityCourse->addItem(label, course.id);
        }
    }
    int projected = 0;
    int goals = 0;
    int current = 0;
    for (const CourseSummary &course : courses) {
        appendRow(m_courseTable, {course.code, course.title,
                                  course.hasCurrentGrade ? formatPercent(course.currentPercent, 1) : notAvailable(),
                                  course.hasProjection ? formatPercent(course.projectedPercent, 1) : notAvailable(),
                                  course.hasGoal ? formatPercent(course.goalPercent, 1) : notAvailable()});
        projected += course.hasProjection ? 1 : 0;
        goals += course.hasGoal ? 1 : 0;
        current += course.hasCurrentGrade ? 1 : 0;
    }

    if (courses.isEmpty()) {
        m_projectedMetric->setUnavailable(tr("No courses loaded."));
        m_goalMetric->setUnavailable(tr("No courses loaded."));
        m_recordedMetric->setUnavailable(tr("No results loaded."));
    } else {
        m_projectedMetric->setUnavailable(tr("Projections exist for %1 of %2 courses; see the table.").arg(projected).arg(courses.size()));
        m_goalMetric->setUnavailable(tr("Goals exist for %1 of %2 courses; see the table.").arg(goals).arg(courses.size()));
        if (current > 0) {
            m_recordedMetric->setValue(tr("%1 of %2 courses").arg(current).arg(courses.size()),
                                       tr("Courses with a recorded grade."));
        } else {
            m_recordedMetric->setUnavailable(tr("No recorded results loaded."));
        }
    }

    const QList<AssessmentSummary> assessments = m_facade->assessments();
    m_assessmentTable->clear();
    m_resultsTable->clear();
    for (const AssessmentSummary &assessment : assessments) {
        appendRow(m_assessmentTable, {assessment.title,
                                      assessment.dueDate.isValid() ? formatDate(assessment.dueDate) : notAvailable(),
                                      notAvailable(),
                                      notAvailable()});
        if (assessment.hasRecordedScore) {
            appendRow(m_resultsTable, {assessment.title,
                                       assessment.kind.isEmpty() ? notAvailable() : assessment.kind,
                                       QString::number(assessment.recordedScore),
                                       notAvailable(),
                                       assessment.dueDate.isValid() ? formatDate(assessment.dueDate) : notAvailable()});
        }
    }

    {
        const QSignalBlocker editBlocker(m_assessmentEdit);
        const QSignalBlocker recoveryBlocker(m_assessmentRecovery);
        const QString currentId = m_assessmentEdit->currentData().toString();
        m_assessmentEdit->clear();
        for (const AssessmentSummary &assessment : assessments) {
            m_assessmentEdit->addItem(
                assessment.courseCode.isEmpty()
                    ? assessment.title
                    : QStringLiteral("%1 - %2").arg(assessment.courseCode, assessment.title),
                assessment.id);
        }
        if (!currentId.isEmpty()) {
            const int index = m_assessmentEdit->findData(currentId);
            if (index >= 0) {
                m_assessmentEdit->setCurrentIndex(index);
            }
        }
        m_assessmentRecovery->clear();
        m_assessmentRecovery->addItem(tr("No recovery policy"), QString());
        for (const RecoveryPolicyView &policy : m_facade->recoveryPolicies()) {
            m_assessmentRecovery->addItem(
                QStringLiteral("%1 (%2)").arg(policy.name, policy.courseLabel), policy.id);
        }
    }
    loadAssessmentInputs();

    {
        const QSignalBlocker blocker(m_preparationObjective);
        const QString selected = m_preparationObjective->currentData().toString();
        m_preparationObjective->clear();
        for (const PreparationObjectiveView &objective : m_facade->preparationObjectives()) {
            m_preparationObjective->addItem(objective.label, objective.id);
        }
        const int index = m_preparationObjective->findData(selected);
        m_preparationObjective->setCurrentIndex(index >= 0 ? index : 0);
    }
    {
        const QSignalBlocker blocker(m_curveFamily);
        const int index = m_curveFamily->findData(m_facade->preparationCurveFamily());
        m_curveFamily->setCurrentIndex(index >= 0 ? index : 0);
    }
    {
        const QSignalBlocker blocker(m_counterfactualSubject);
        m_counterfactualSubject->clear();
        m_counterfactualSubject->addItem(tr("(whole workload)"), QString());
        for (const AssessmentSummary &assessment : assessments) {
            m_counterfactualSubject->addItem(
                assessment.courseCode.isEmpty() ? assessment.title
                                                : tr("%1 - %2").arg(assessment.courseCode, assessment.title),
                assessment.id);
        }
    }

    updateSimulatorState();
    refreshGrading();
    refreshSensitivity();
    refreshGoals();
    refreshPreferences();
    updateCounterfactualState();
}

void AcademicsPage::refreshGrading()
{
    m_categoryTable->clear();
    const QString courseId = m_gradingCourse->currentData().toString();
    if (courseId.isEmpty()) {
        m_categoryTable->setEmptyMessage(tr("No courses loaded."));
        return;
    }
    const QList<GradingCategoryView> categories = m_facade->gradingCategories(courseId);
    for (const GradingCategoryView &category : categories) {
        appendRow(m_categoryTable, {category.name,
                                    formatPercent(category.weight, 1),
                                    category.dropLowest > 0 ? QString::number(category.dropLowest) : tr("None")});
    }
    m_categoryTable->setEmptyMessage(m_facade->hasGradingPolicy(courseId)
        ? tr("The stored policy has no weighted categories.")
        : tr("No grading policy is stored for this course."));
}

void AcademicsPage::refreshSensitivity()
{
    m_sensitivityTable->clear();
    const QString courseId = m_sensitivityCourse->currentData().toString();
    m_sensitivityChart->clear();
    if (courseId.isEmpty()) {
        return;
    }
    QStringList categories;
    QVector<double> deltas;
    for (const GradeSensitivityView &view : m_facade->gradeSensitivity(courseId)) {
        appendRow(m_sensitivityTable,
                  {view.title,
                   QStringLiteral("%1 pp").arg(view.deltaPercent, 0, 'f', 2),
                   view.hasEffectiveWeight ? formatPercent(view.effectiveWeight, 1) : notAvailable(),
                   view.nonlinear ? tr("Re-evaluated (nonlinear policy)") : tr("Exact effective weight")});
        categories << view.title;
        deltas << view.deltaPercent;
    }
    m_sensitivityChart->setCategories(categories);
    m_sensitivityChart->setSeries(
        {{tr("Change per point"), palette().color(QPalette::Highlight), deltas}});
}

void AcademicsPage::runSimulation()
{
    const QString courseId = m_simulatorCourse->currentData().toString();
    if (courseId.isEmpty()) {
        return;
    }
    const GradeSimulation simulation =
        m_facade->simulateGrade(courseId, m_simulatorScore->value(), m_simulatorWeight->value());
    if (!simulation.available) {
        m_simulatedMetric->setUnavailable(simulation.detail);
        m_simulatorNote->setText(simulation.detail);
        return;
    }
    m_simulatedMetric->setValue(formatPercent(simulation.simulatedPercent, 1),
                                simulation.hasCurrent
                                    ? tr("Recorded current grade: %1").arg(formatPercent(simulation.currentPercent, 1))
                                    : tr("No recorded grade yet."));
    m_simulatorNote->setText(simulation.detail);
}

void AcademicsPage::runPreparation()
{
    const QString objectiveId = m_preparationObjective->currentData().toString();
    const int jobId = m_facade->startPreparationRun(m_preparationMinutes->value(), objectiveId);
    if (jobId == 0) {
        // A build without the job runner still produces the same result; it
        // just cannot be cancelled.
        showPreparationRun(m_facade->runPreparation(m_preparationMinutes->value(), objectiveId));
        return;
    }
    m_preparationJobId = jobId;
    m_planButton->setEnabled(false);
    m_cancelPreparation->setEnabled(true);
    m_jobProgress->setVisible(true);
    m_jobProgress->setValue(0);
    m_jobState->setText(tr("The preparation plan runs in the background; the window stays responsive."));
    m_jobTimer->start();
}

void AcademicsPage::showPreparationRun(const PreparationRunView &run)
{
    m_preparationTable->clear();
    m_placedTable->clear();
    m_remainingTable->clear();
    if (!run.available) {
        m_validationVerdict->setText(run.status);
        m_preparationNote->setPlainText(run.statusDetail);
        return;
    }
    for (const PreparationAllocationView &entry : run.allocation) {
        appendRow(m_preparationTable,
                  {entry.title, formatDuration(entry.allocatedMinutes),
                   formatPercent(entry.baseScore * 100.0, 1), formatPercent(entry.score * 100.0, 1),
                   QStringLiteral("%1 pp").arg(entry.courseGradePoints, 0, 'f', 2),
                   QStringLiteral("%1 pp").arg(entry.nextMarginal, 0, 'f', 2)});
    }
    for (const ScheduleEntry &entry : run.placed) {
        appendRow(m_placedTable, {entry.title,
                                  entry.date.isValid() ? formatDate(entry.date) : notAvailable(),
                                  entry.start.isValid() ? formatTime(entry.start) : notAvailable(),
                                  formatDuration(entry.durationMinutes)});
    }
    for (const auto &[title, minutes] : run.remaining) {
        appendRow(m_remainingTable, {title, formatDuration(minutes)});
    }

    m_validationVerdict->setText(tr("%1 Objective: %2. Feasibility: %3. Executable: %4. Revisions: %5.")
                                     .arg(run.validationVerdict, run.objectiveLabel, run.feasibility,
                                          run.executable ? tr("yes") : tr("no"))
                                     .arg(run.revisions));
    QStringList actionLines;
    for (const PreparationActionView &action : run.actions) {
        actionLines << tr("%1 (%2)").arg(action.description, formatDuration(action.minutes));
    }
    QStringList sessionLines;
    for (const PreparationSessionView &session : run.suggestedSessions) {
        sessionLines << tr("%1: %2 - %3").arg(session.title, formatDuration(session.minutes), session.rationale);
    }
    QStringList sensitivityLines;
    for (const PreparationSensitivityView &sensitivity : run.sensitivity) {
        sensitivityLines << tr("%1 from %2 to %3: %4")
                                .arg(sensitivity.assumption)
                                .arg(sensitivity.from, 0, 'f', 2)
                                .arg(sensitivity.to, 0, 'f', 2)
                                .arg(sensitivity.outcome);
    }
    QStringList validationLines = run.validationIssues;
    QStringList statusLines;
    if (!run.status.isEmpty()) {
        statusLines << tr("Pipeline status: %1").arg(run.status);
    }
    if (!run.statusDetail.isEmpty()) {
        statusLines << run.statusDetail;
    }
    const QStringList lines = joinedSections({
        {tr("Status"), statusLines},
        {tr("Preparation actions"), actionLines},
        {tr("Relevant learning topics"), run.topics},
        {tr("Academic consequences"), run.consequences},
        {tr("Residual risk"), run.residualRisks},
        {tr("Recovery opportunities"), run.recoveryOpportunities},
        {tr("Suggested session placement"), sessionLines},
        {tr("Sensitivity"), sensitivityLines},
        {tr("Explicit sacrifices"), run.sacrifices},
        {tr("Missing information"), run.missingInformation},
        {tr("Assumptions"), run.assumptions},
        {tr("Validator issues"), validationLines},
        {tr("Alternative allocations"), run.alternativeSummaries},
    });
    m_preparationNote->setPlainText(lines.isEmpty() ? tr("No allocation notes.") : lines.join(QLatin1Char('\n')));
    updateSimulator();
}

void AcademicsPage::scheduleSimulatorUpdate()
{
    if (m_simulatorTimer != nullptr) {
        m_simulatorTimer->start();
    }
}

void AcademicsPage::updateSimulator()
{
    const QString objectiveId = m_preparationObjective->currentData().toString();
    const int budget = m_simulatorBudgetValue->value();
    // A sweep for an older budget is no longer relevant.
    if (m_frontierJobId != 0) {
        m_facade->cancelBackgroundJob(m_frontierJobId);
        m_frontierJobId = 0;
    }
    if (m_marginalJobId != 0) {
        m_facade->cancelBackgroundJob(m_marginalJobId);
        m_marginalJobId = 0;
    }
    const int jobId = m_facade->startPreparationFrontier(budget, objectiveId);
    if (jobId == 0) {
        showFrontier(m_facade->preparationFrontier(budget, objectiveId));
        showNextMarginal(m_facade->runPreparation(budget, objectiveId));
        return;
    }
    m_frontierJobId = jobId;
    m_frontierNote->setText(tr("Re-solving the frontier in the background..."));
    m_jobTimer->start();
}

void AcademicsPage::showFrontier(const PreparationFrontierView &frontier)
{
    m_frontierTable->clear();
    QVector<QPointF> points;
    for (const PreparationFrontierPointView &point : frontier.points) {
        appendRow(m_frontierTable, {formatDuration(point.budgetMinutes),
                                    QString::number(point.objective, 'f', 2),
                                    formatDuration(point.allocatedMinutes),
                                    QStringLiteral("%1 pp").arg(point.nextMarginal, 0, 'f', 2)});
        if (point.solved) {
            points.append(QPointF(point.budgetMinutes, point.objective));
        }
    }
    m_frontierChart->setPoints(points);
    m_frontierNote->setText(frontier.note);
}

void AcademicsPage::showNextMarginal(const PreparationRunView &run)
{
    m_nextMarginalTable->clear();
    for (const PreparationAllocationView &entry : run.allocation) {
        appendRow(m_nextMarginalTable,
                  {entry.title, QStringLiteral("%1 pp").arg(entry.nextMarginal, 0, 'f', 2)});
    }
    if (!run.available) {
        m_nextMarginalTable->setEmptyMessage(run.status);
    }
}

void AcademicsPage::pollJobs()
{
    bool active = false;
    if (m_preparationJobId != 0) {
        const BackgroundJobView job = m_facade->backgroundJob(m_preparationJobId);
        if (job.running) {
            active = true;
            m_jobProgress->setValue(static_cast<int>(job.progress * 100.0));
            if (!job.detail.isEmpty()) {
                m_jobState->setText(job.detail);
            }
        } else {
            if (job.completed) {
                m_jobProgress->setValue(100);
                showPreparationRun(m_facade->preparationRunResult(m_preparationJobId));
                m_jobState->setText(tr("The preparation plan was computed off the GUI thread."));
            } else if (job.stale) {
                m_jobState->setText(job.error);
            } else if (job.cancelled) {
                m_jobState->setText(tr("The preparation plan was cancelled."));
            } else {
                m_jobState->setText(job.error.isEmpty() ? tr("The preparation plan failed.") : job.error);
            }
            m_preparationJobId = 0;
            m_planButton->setEnabled(true);
            m_cancelPreparation->setEnabled(false);
        }
    }
    if (m_frontierJobId != 0) {
        const BackgroundJobView job = m_facade->backgroundJob(m_frontierJobId);
        if (job.running) {
            active = true;
            m_frontierNote->setText(tr("Re-solving the frontier: %1%").arg(job.progress * 100.0, 0, 'f', 0));
        } else {
            if (job.completed) {
                showFrontier(m_facade->preparationFrontierResult(m_frontierJobId));
                const int marginalJob =
                    m_facade->startPreparationRun(m_simulatorBudgetValue->value(),
                                                  m_preparationObjective->currentData().toString());
                if (marginalJob == 0) {
                    showNextMarginal(m_facade->runPreparation(
                        m_simulatorBudgetValue->value(), m_preparationObjective->currentData().toString()));
                } else {
                    m_marginalJobId = marginalJob;
                }
            } else if (job.cancelled) {
                m_frontierNote->setText(tr("The frontier sweep was cancelled."));
            } else {
                m_frontierNote->setText(job.stale ? job.error : job.error);
            }
            m_frontierJobId = 0;
        }
    }
    if (m_marginalJobId != 0) {
        const BackgroundJobView job = m_facade->backgroundJob(m_marginalJobId);
        if (job.running) {
            active = true;
        } else {
            if (job.completed) {
                showNextMarginal(m_facade->preparationRunResult(m_marginalJobId));
            }
            m_marginalJobId = 0;
        }
    }
    if (!active) {
        m_jobTimer->stop();
        m_jobProgress->setVisible(false);
    }
    m_cancelPreparation->setEnabled(active);
}

void AcademicsPage::refreshGoals()
{
    const QList<CourseSummary> courses = m_facade->courses();
    {
        const QSignalBlocker goalBlocker(m_goalCourse);
        const QSignalBlocker topicBlocker(m_topicCourse);
        const QSignalBlocker preferenceBlocker(m_preferenceAssessment);
        m_goalCourse->clear();
        m_topicCourse->clear();
        m_preferenceAssessment->clear();
        for (const CourseSummary &course : courses) {
            const QString label = course.code.isEmpty() ? course.title : course.code;
            m_goalCourse->addItem(label, course.id);
            m_topicCourse->addItem(label, course.id);
        }
        for (const AssessmentSummary &assessment : m_facade->assessments()) {
            m_preferenceAssessment->addItem(assessment.title, assessment.id);
        }
    }
    m_goalTable->clear();
    for (const CourseGoalView &goal : m_facade->courseGoals()) {
        appendRow(m_goalTable, {goal.courseLabel, formatPercent(goal.targetPercent, 1),
                                formatPercent(goal.minimumPercent, 1), goal.mode,
                                QString::number(goal.importance, 'f', 2)});
    }
    m_topicTable->clear();
    for (const TopicMasteryView &topic : m_facade->topicMastery()) {
        appendRow(m_topicTable, {topic.courseId.left(8), topic.topic, formatPercent(topic.mastery * 100.0, 0),
                                 topic.observedAt});
    }
    m_sharedTopicTable->clear();
    for (const SharedTopicView &topic : m_facade->sharedTopics()) {
        appendRow(m_sharedTopicTable,
                  {topic.topic, QString::number(topic.courseIds.size()),
                   formatPercent(topic.lowestMastery * 100.0, 0)});
    }
    m_recoveryTable->clear();
    for (const RecoveryPolicyView &policy : m_facade->recoveryPolicies()) {
        appendRow(m_recoveryTable, {policy.courseLabel, policy.name, policy.description,
                                    formatPercent(policy.maxRecoveryFraction * 100.0, 0)});
    }
    const SpacingPreferenceView spacing = m_facade->spacingPreference();
    m_spacingMinimum->setValue(spacing.minimumSessionMinutes);
    m_spacingMaximum->setValue(spacing.maximumSessionMinutes);
    m_spacingGap->setValue(spacing.minimumGapMinutes);
    m_spacingSessions->setValue(spacing.maximumSessionsPerDay);
}

void AcademicsPage::saveGoal()
{
    CourseGoalView goal;
    goal.courseId = m_goalCourse->currentData().toString();
    goal.courseLabel = m_goalCourse->currentText();
    goal.targetPercent = m_goalTarget->value();
    goal.minimumPercent = m_goalMinimum->value();
    goal.mode = m_goalMode->currentData().toString();
    goal.importance = m_goalImportance->value();
    const QString error = m_facade->saveCourseGoal(goal);
    m_goalTable->setEmptyMessage(error.isEmpty() ? tr("Goal saved.") : error);
    refreshGoals();
}

void AcademicsPage::saveTopic()
{
    const QString error = m_facade->saveTopicMastery(
        m_topicCourse->currentData().toString(), m_topicName->text(), m_topicMastery->value() / 100.0);
    m_topicTable->setEmptyMessage(error.isEmpty() ? tr("Mastery saved.") : error);
    refreshGoals();
}

void AcademicsPage::loadAssessmentInputs()
{
    const QString id = m_assessmentEdit->currentData().toString();
    AssessmentSummary summary;
    for (const AssessmentSummary &candidate : m_facade->assessments()) {
        if (candidate.id == id) {
            summary = candidate;
            break;
        }
    }
    const bool has = !summary.id.isEmpty();
    for (QWidget *field : {static_cast<QWidget *>(m_assessmentExpected),
                           static_cast<QWidget *>(m_assessmentTarget),
                           static_cast<QWidget *>(m_assessmentCeiling),
                           static_cast<QWidget *>(m_assessmentPreparedness),
                           static_cast<QWidget *>(m_assessmentPreparation),
                           static_cast<QWidget *>(m_assessmentRecovery)}) {
        field->setEnabled(has);
    }
    m_assessmentExpected->setValue(summary.hasExpected ? summary.expectedPercent : -1.0);
    m_assessmentTarget->setValue(summary.hasTarget ? summary.targetPercent : -1.0);
    m_assessmentCeiling->setValue(summary.hasCeiling ? summary.ceilingPercent : -1.0);
    m_assessmentPreparedness->setValue(summary.hasPreparedness ? summary.preparedness * 100.0 : -1.0);
    m_assessmentPreparation->setValue(summary.preparationMinutes);
    const int recoveryIndex = m_assessmentRecovery->findData(summary.recoveryPolicyId);
    m_assessmentRecovery->setCurrentIndex(recoveryIndex < 0 ? 0 : recoveryIndex);
    m_assessmentNote->setText(has ? QString() : tr("No assessment is available to edit."));
}

void AcademicsPage::saveAssessmentInputs()
{
    const QString id = m_assessmentEdit->currentData().toString();
    AssessmentSummary summary;
    for (const AssessmentSummary &candidate : m_facade->assessments()) {
        if (candidate.id == id) {
            summary = candidate;
            break;
        }
    }
    if (summary.id.isEmpty()) {
        m_assessmentNote->setText(tr("No assessment is available to edit."));
        return;
    }
    summary.hasExpected = m_assessmentExpected->value() >= 0.0;
    summary.expectedPercent = m_assessmentExpected->value();
    summary.hasTarget = m_assessmentTarget->value() >= 0.0;
    summary.targetPercent = m_assessmentTarget->value();
    summary.hasCeiling = m_assessmentCeiling->value() >= 0.0;
    summary.ceilingPercent = m_assessmentCeiling->value();
    summary.hasPreparedness = m_assessmentPreparedness->value() >= 0.0;
    summary.preparedness = m_assessmentPreparedness->value() / 100.0;
    summary.preparationMinutes = m_assessmentPreparation->value();
    summary.recoveryPolicyId = m_assessmentRecovery->currentData().toString();
    const QString error = m_facade->saveAssessmentInputs(summary);
    if (error.isEmpty()) {
        refresh();
    }
    m_assessmentNote->setText(error.isEmpty() ? tr("Assessment inputs saved.") : error);
}

void AcademicsPage::refreshPlacement()
{
    const int total = m_simulatorBudgetValue->value();
    const QStringList lines = m_facade->preparationPlacement(total);
    m_placementPreview->setPlainText(lines.isEmpty()
        ? tr("Open a workspace to preview the placement.")
        : lines.join(QLatin1Char('\n')));
}

void AcademicsPage::refreshPreferences()
{
    const QSignalBlocker blocker(m_questionChoice);
    m_questionChoice->clear();
    for (const PreferenceQuestionView &question : m_facade->preferenceQuestions()) {
        m_questionChoice->addItem(tr("%1  vs  %2\n%3").arg(question.left, question.right, question.consequence),
                                  question.left + QLatin1Char('\x1f') + question.right);
    }
    m_preferenceTable->clear();
    for (const PreferenceStatementView &preference : m_facade->preferences()) {
        QString subject = preference.subject;
        if (preference.kind == QLatin1String("pairwise")) {
            subject = preference.chosen.isEmpty()
                ? tr("%1 vs %2 (indifferent)").arg(preference.left, preference.right)
                : tr("%1 over %2").arg(preference.chosen, preference.chosen == preference.left
                                                                 ? preference.right
                                                                 : preference.left);
        }
        appendRow(m_preferenceTable, {preference.kind, preference.scope, subject,
                                      QString::number(preference.value, 'f', 2)});
    }
}

void AcademicsPage::savePairwisePreference()
{
    const QString packed = m_questionChoice->currentData().toString();
    if (packed.isEmpty()) {
        return;
    }
    const QStringList parts = packed.split(QLatin1Char('\x1f'));
    const int chosen = m_questionChoice->property("chosen").toInt();
    PreferenceStatementView preference;
    preference.kind = QStringLiteral("pairwise");
    preference.left = parts.value(0);
    preference.right = parts.value(1);
    preference.chosen = chosen == 0 ? preference.left : (chosen == 1 ? preference.right : QString());
    preference.scope = QStringLiteral("permanent");
    const QString error = m_facade->savePreference(preference);
    m_preferenceTable->setEmptyMessage(error.isEmpty() ? tr("Preference recorded.") : error);
    refreshPreferences();
}

void AcademicsPage::saveMinimumPreference()
{
    PreferenceStatementView preference;
    preference.kind = QStringLiteral("minimum");
    preference.subject = m_preferenceAssessment->currentData().toString();
    preference.value = m_minimumOutcome->value() / 100.0;
    preference.scope = QStringLiteral("term");
    const QString error = m_facade->savePreference(preference);
    m_preferenceTable->setEmptyMessage(error.isEmpty() ? tr("Minimum protected.") : error);
    refreshPreferences();
}

void AcademicsPage::saveProtectedPreference()
{
    PreferenceStatementView preference;
    preference.kind = QStringLiteral("protected");
    preference.subject = m_preferenceAssessment->currentData().toString();
    preference.value = m_protectedMinutes->value();
    preference.scope = QStringLiteral("week");
    const QString error = m_facade->savePreference(preference);
    m_preferenceTable->setEmptyMessage(error.isEmpty() ? tr("Allocation protected.") : error);
    refreshPreferences();
}

void AcademicsPage::removePreference()
{
    const QString error = m_facade->removePreference(m_preferenceTable->currentSourceRow());
    m_preferenceTable->setEmptyMessage(error.isEmpty() ? tr("Preference removed.") : error);
    refreshPreferences();
}

void AcademicsPage::updateCounterfactualState()
{
    const QString operation = m_counterfactualOperation->currentData().toString();
    const bool needsSubject = operation == QLatin1String("additional-time") ||
                              operation == QLatin1String("postponement-loss");
    const bool needsAmount = needsSubject;
    const bool needsWindow = operation == QLatin1String("target-without-protected-window");
    m_counterfactualSubject->setEnabled(needsSubject);
    m_counterfactualAmount->setEnabled(needsAmount);
    m_counterfactualTarget->setEnabled(needsWindow);
    m_protectedWindowId->setEnabled(needsWindow);
    m_protectedFrom->setEnabled(needsWindow);
    m_protectedTo->setEnabled(needsWindow);
    if (!needsSubject) {
        m_counterfactualSubject->setToolTip(tr("This question is evaluated over the whole workload."));
    }
    if (!needsWindow) {
        m_protectedWindowId->setToolTip(tr("Only the protected-window question uses a window."));
    }
}

void AcademicsPage::runCounterfactual()
{
    CounterfactualRequestView request;
    request.operation = m_counterfactualOperation->currentData().toString();
    request.subject = m_counterfactualSubject->currentData().toString();
    request.amountMinutes = m_counterfactualAmount->value();
    request.targetObjective = m_counterfactualTarget->value();
    request.protectedWindowId = m_protectedWindowId->text();
    request.protectedFrom = m_protectedFrom->dateTime();
    request.protectedTo = m_protectedTo->dateTime();
    const CounterfactualOutcomeView outcome = m_facade->runCounterfactual(request);
    const QString conclusion = outcome.conclusion.isEmpty() ? tr("No analysis was returned.") : outcome.conclusion;
    m_counterfactualResult->setText(
        tr("%1 Answered: %2. Feasible: %3. Baseline %4, alternative %5, delta %6.")
            .arg(conclusion, outcome.answered ? tr("yes") : tr("no"),
                 outcome.feasible ? tr("yes") : tr("no"))
            .arg(outcome.baselineObjective, 0, 'f', 3)
            .arg(outcome.alternativeObjective, 0, 'f', 3)
            .arg(outcome.objectiveDelta, 0, 'f', 3));
    m_counterfactualEvidence->setPlainText(outcome.evidence.join(QLatin1Char('\n')));
}

void AcademicsPage::updateSimulatorState()
{
    const bool hasCourses = m_simulatorCourse->count() > 0;
    const QString courseId = m_simulatorCourse->currentData().toString();
    const bool hasPolicy = hasCourses && m_facade->hasGradingPolicy(courseId);
    m_simulatorCourse->setEnabled(hasCourses);
    m_simulatorScore->setEnabled(hasPolicy);
    m_simulatorWeight->setEnabled(hasPolicy);
    m_simulateButton->setEnabled(hasPolicy);
    m_simulateButton->setToolTip(hasPolicy
        ? tr("Recalculate with the stored grading policy.")
        : tr("A grading policy from the workspace is required."));
    if (!hasCourses) {
        m_simulatedMetric->setUnavailable(tr("No courses loaded."));
    } else if (!hasPolicy) {
        m_simulatedMetric->setUnavailable(tr("No grading policy is stored for this course."));
    } else {
        m_simulatedMetric->setUnavailable(tr("Enter a score and weight, then Calculate."));
    }
}

} // namespace equilorien::desktop
