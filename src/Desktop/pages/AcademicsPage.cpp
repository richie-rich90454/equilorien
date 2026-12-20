#include "pages/AcademicsPage.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItem>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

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

    auto *card = new SectionCard(tr("Preparation allocation"), page);
    card->setSubtitle(tr("Allocation is a model-based suggestion from Application::AcademicPlanner. Recorded preparation time stays separate."));
    auto *controls = new QHBoxLayout;
    m_preparationMinutes = new QSpinBox(card);
    m_preparationMinutes->setRange(0, 24 * 60);
    m_preparationMinutes->setValue(120);
    m_preparationMinutes->setSuffix(tr(" min"));
    m_preparationMinutes->setAccessibleName(tr("Available preparation minutes"));
    m_planButton = new QPushButton(tr("Plan"), card);
    controls->addWidget(new QLabel(tr("Available time"), card));
    controls->addWidget(m_preparationMinutes);
    controls->addWidget(m_planButton);
    controls->addStretch(1);
    card->contentLayout()->addLayout(controls);
    m_preparationTable = new DataTable({tr("Assessment"), tr("Allocated"), tr("Score before"),
                                        tr("Score after"), tr("Course-grade points")},
                                       tr("No preparation estimates yet."), card);
    card->contentLayout()->addWidget(m_preparationTable);
    m_preparationNote = note(QString(), card);
    card->contentLayout()->addWidget(m_preparationNote);
    layout->addWidget(card, 1);

    connect(m_planButton, &QPushButton::clicked, this, &AcademicsPage::runPreparation);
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

    updateSimulatorState();
    refreshGrading();
    refreshSensitivity();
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
    if (courseId.isEmpty()) {
        return;
    }
    for (const GradeSensitivityView &view : m_facade->gradeSensitivity(courseId)) {
        appendRow(m_sensitivityTable,
                  {view.title,
                   QStringLiteral("%1 pp").arg(view.deltaPercent, 0, 'f', 2),
                   view.hasEffectiveWeight ? formatPercent(view.effectiveWeight, 1) : notAvailable(),
                   view.nonlinear ? tr("Re-evaluated (nonlinear policy)") : tr("Exact effective weight")});
    }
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
    const PreparationPlanView plan = m_facade->preparationPlan(m_preparationMinutes->value());
    m_preparationTable->clear();
    for (const PreparationAllocationView &entry : plan.entries) {
        appendRow(m_preparationTable,
                  {entry.title,
                   formatDuration(entry.allocatedMinutes),
                   formatPercent(entry.baseScore * 100.0, 1),
                   formatPercent(entry.score * 100.0, 1),
                   QStringLiteral("%1 pp").arg(entry.courseGradePoints, 0, 'f', 2)});
    }
    QStringList notes;
    if (!plan.status.isEmpty()) {
        notes << tr("Solver: %1").arg(plan.status);
    }
    if (!plan.statusDetail.isEmpty()) {
        notes << plan.statusDetail;
    }
    notes += plan.assumptions;
    notes += plan.missingInformation;
    m_preparationNote->setText(notes.isEmpty() ? tr("No allocation notes.") : notes.join(QLatin1Char('\n')));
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
