#include "pages/AcademicsPage.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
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
    auto *categoryTable = new DataTable({tr("Category"), tr("Weight"), tr("Recorded"), tr("Dropped")},
                                        tr("No grading categories loaded."), categories);
    categories->contentLayout()->addWidget(categoryTable);
    layout->addWidget(categories);

    auto *results = new SectionCard(tr("Recorded results"), page);
    results->setSubtitle(tr("These values are recorded facts, not projections."));
    m_resultsTable = new DataTable({tr("Assessment"), tr("Category"), tr("Score"), tr("Weight"), tr("Date")},
                                   tr("No recorded results yet."), results);
    results->contentLayout()->addWidget(m_resultsTable);
    layout->addWidget(results, 1);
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
    card->setSubtitle(tr("Shows how much a result would have to change to move the projected grade. This is a model-based estimate."));
    auto *metrics = new QHBoxLayout;
    metrics->setSpacing(10);
    metrics->addWidget(new MetricDisplay(tr("Current projection"), card));
    metrics->addWidget(new MetricDisplay(tr("Goal"), card));
    metrics->addWidget(new MetricDisplay(tr("Buffer to goal"), card));
    card->contentLayout()->addLayout(metrics);
    card->contentLayout()->addWidget(note(tr("Sensitivity needs recorded results and a grading policy from the workspace."), card));
    layout->addWidget(card);
    layout->addStretch(1);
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
    card->contentLayout()->addWidget(m_simulateButton);
    layout->addWidget(card);
    layout->addStretch(1);
    return page;
}

QWidget *AcademicsPage::buildPreparationTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *card = new SectionCard(tr("Preparation allocation"), page);
    card->setSubtitle(tr("Allocation is a model-based suggestion. Recorded preparation time stays separate."));
    auto *table = new DataTable({tr("Course"), tr("Estimated need"), tr("Allocated"), tr("Unallocated")},
                                tr("No preparation estimates yet."), card);
    card->contentLayout()->addWidget(table);
    layout->addWidget(card, 1);
    return page;
}

void AcademicsPage::refresh()
{
    const QList<CourseSummary> courses = m_facade->courses();

    m_courseTable->clear();
    m_simulatorCourse->clear();
    int projected = 0;
    int goals = 0;
    int current = 0;
    for (const CourseSummary &course : courses) {
        appendRow(m_courseTable, {course.code, course.title,
                                  course.hasCurrentGrade ? formatPercent(course.currentPercent, 1) : notAvailable(),
                                  course.hasProjection ? formatPercent(course.projectedPercent, 1) : notAvailable(),
                                  course.hasGoal ? formatPercent(course.goalPercent, 1) : notAvailable()});
        m_simulatorCourse->addItem(course.code.isEmpty() ? course.title : course.code, course.id);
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
}

void AcademicsPage::updateSimulatorState()
{
    const bool hasCourses = m_simulatorCourse->count() > 0;
    m_simulatorCourse->setEnabled(hasCourses);
    m_simulatorScore->setEnabled(hasCourses);
    m_simulatorWeight->setEnabled(hasCourses);
    m_simulateButton->setEnabled(false);
    m_simulatedMetric->setUnavailable(hasCourses
        ? tr("Enter a score and weight once a grading policy is available.")
        : tr("No courses loaded."));
}

} // namespace equilorien::desktop
