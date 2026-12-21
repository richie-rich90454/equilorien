#include <QComboBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <optional>

#include "Application/Workspace.h"
#include "Persistence/Repositories.h"
#include "core/ApplicationWorkspaceFacade.h"
#ifdef EQUILORIEN_HAS_INTEROP
#include "widgets/TimetableImportDialog.h"
#endif

using namespace equilorien::desktop;

namespace {

equilorien::core::Instant inDays(int days)
{
    return equilorien::core::Instant(
        std::chrono::seconds(QDateTime::currentDateTime().addDays(days).toSecsSinceEpoch()));
}

struct Seed {
    QString courseId;
    QString otherCourseId;
    QString assessmentId;
    QString responsibilityId;
};

std::optional<Seed> seed(const QString& path)
{
    auto workspace = equilorien::application::Workspace::createNew(path.toStdString());
    if (!workspace) {
        return std::nullopt;
    }
    Seed result;

    equilorien::persistence::CourseRecord course;
    course.code = "CHEM";
    course.title = "Chemistry";
    course.credits = 3.0;
    const auto storedCourse = workspace.value()->addCourse(course);
    if (!storedCourse) {
        return std::nullopt;
    }
    result.courseId = QString::fromStdString(storedCourse.value().id);

    equilorien::persistence::CourseRecord other;
    other.code = "HIST";
    other.title = "History";
    other.credits = 2.0;
    const auto storedOther = workspace.value()->addCourse(other);
    if (!storedOther) {
        return std::nullopt;
    }
    result.otherCourseId = QString::fromStdString(storedOther.value().id);

    equilorien::persistence::AssessmentRecord assessment;
    assessment.courseId = result.courseId.toStdString();
    assessment.title = "Midterm";
    assessment.kind = "exam";
    assessment.weight = 20.0;
    assessment.dueAt = inDays(2);
    assessment.preparationMinutes = 120;
    assessment.preparedness = 0.4;
    assessment.targetPercentage = 85.0;
    assessment.status = "planned";
    const auto storedAssessment = workspace.value()->addAssessment(assessment);
    if (!storedAssessment) {
        return std::nullopt;
    }
    result.assessmentId = QString::fromStdString(storedAssessment.value().id);

    equilorien::responsibilities::Responsibility responsibility;
    responsibility.title = "Lab report";
    responsibility.typeId = "academic.major-assessment";
    responsibility.categoryId = "academic";
    const auto storedResponsibility = workspace.value()->addResponsibility(responsibility);
    if (!storedResponsibility) {
        return std::nullopt;
    }
    result.responsibilityId = QString::fromStdString(storedResponsibility.value().id.value());
    return result;
}

QString firstObjectiveId(ApplicationWorkspaceFacade& facade, int index = 0)
{
    const auto objectives = facade.preparationObjectives();
    return index >= 0 && index < objectives.size() ? objectives[index].id : QString();
}

} // namespace

class AcademicWorkflowsTest : public QObject {
    Q_OBJECT
private slots:
    void validatedPipelineRunsFromTheDesktopFacade();
    void objectiveSelectionChangesTheAllocation();
    void simulatorFrontierRecomputes();
    void adaptiveEditorComesFromTheRegistry();
    void goalsAndMasteryPersist();
    void counterfactualWorkflowIsStructured();
    void typedScenarioAppliesAndRollsBack();
    void dependencyExplanationClassifiesEffects();
    void ocrAdapterConfigurationIsExposed();
    void customTypesAreComposedAndVersioned();
    void preparationRunCarriesConfidenceReport();
    void preparationJobsAreAsynchronousAndCancellable();
    void curveFamilyChangesTheAllocation();
    void durationAccuracyComparesPlannedAndRecorded();
    void decisionExplanationHasThreeLevels();
    void assessmentInputsRoundTrip();
};

void AcademicWorkflowsTest::validatedPipelineRunsFromTheDesktopFacade()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("academic.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    QCOMPARE(facade.preparationObjectives().size(), 11);

    const PreparationRunView run = facade.runPreparation(90, firstObjectiveId(facade));
    QVERIFY(run.available);
    QVERIFY2(run.executable, qPrintable(run.validationVerdict));
    QVERIFY(!run.allocation.isEmpty());
    QVERIFY(!run.placed.isEmpty());
    QVERIFY(run.validationVerdict.contains(QStringLiteral("Passed")));
    QVERIFY(!run.actions.isEmpty());
    QVERIFY(!run.consequences.isEmpty());
    QVERIFY(!run.recoveryOpportunities.isEmpty());
    QVERIFY(!run.sensitivity.isEmpty());
    QVERIFY(!run.suggestedSessions.isEmpty());
}

void AcademicWorkflowsTest::objectiveSelectionChangesTheAllocation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("objectives.db"));
    QVERIFY(seed(path).has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());

    const auto objectives = facade.preparationObjectives();
    int capacityIndex = -1;
    for (int index = 0; index < objectives.size(); ++index) {
        if (objectives[index].label.contains(QStringLiteral("capacity"))) {
            capacityIndex = index;
        }
    }
    QVERIFY(capacityIndex >= 0);

    const PreparationRunView plain = facade.runPreparation(200, objectives.front().id);
    const PreparationRunView capacity = facade.runPreparation(200, objectives[capacityIndex].id);
    QVERIFY(plain.available && capacity.available);
    QVERIFY(plain.objectiveLabel != capacity.objectiveLabel);
    int plainTotal = 0;
    int capacityTotal = 0;
    for (const auto& entry : plain.allocation) {
        plainTotal += entry.allocatedMinutes;
    }
    for (const auto& entry : capacity.allocation) {
        capacityTotal += entry.allocatedMinutes;
    }
    QVERIFY(plainTotal != capacityTotal);
}

void AcademicWorkflowsTest::simulatorFrontierRecomputes()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("frontier.db"));
    QVERIFY(seed(path).has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    const PreparationFrontierView frontier = facade.preparationFrontier(90, firstObjectiveId(facade));
    QVERIFY(frontier.points.size() >= 5);
    QVERIFY(!frontier.note.isEmpty());
    for (int index = 1; index < frontier.points.size(); ++index) {
        QVERIFY(frontier.points[index].objective >= frontier.points[index - 1].objective - 1e-9);
        QVERIFY(frontier.points[index].allocatedMinutes <= frontier.points[index].budgetMinutes);
    }
}

void AcademicWorkflowsTest::adaptiveEditorComesFromTheRegistry()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("profiles.db"));
    QVERIFY(seed(path).has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    const auto profiles = facade.responsibilityProfiles();
    QVERIFY(!profiles.isEmpty());

    const QString profileId = profiles.front().first;
    const ProfileEditorView editor = facade.responsibilityProfileEditor(profileId);
    QCOMPARE(editor.profileId, profileId);
    QVERIFY(!editor.fields.isEmpty());
    QVERIFY(!editor.sections.isEmpty());

    QMap<QString, QString> values;
    values.insert(QStringLiteral("title"), QStringLiteral("Adaptive responsibility"));
    for (const ProfileFieldView& field : editor.fields) {
        if (!field.required) {
            continue;
        }
        if (field.kind == QLatin1String("integer") || field.kind == QLatin1String("duration")) {
            values.insert(field.id, QStringLiteral("30"));
        } else if (field.kind == QLatin1String("decimal") || field.kind == QLatin1String("percentage") ||
                   field.kind == QLatin1String("percentage-points")) {
            values.insert(field.id, QStringLiteral("1.5"));
        } else if (field.kind == QLatin1String("date")) {
            values.insert(field.id, QDate::currentDate().toString(Qt::ISODate));
        } else if (field.kind == QLatin1String("datetime")) {
            values.insert(field.id, QDateTime::currentDateTime().toString(Qt::ISODate));
        } else if (field.kind == QLatin1String("boolean")) {
            values.insert(field.id, QStringLiteral("true"));
        } else if (field.kind == QLatin1String("enumeration") || field.kind == QLatin1String("ordinal")) {
            values.insert(field.id, field.enumerationValues.isEmpty() ? QStringLiteral("value")
                                                                     : field.enumerationValues.value(0));
        } else {
            values.insert(field.id, QStringLiteral("value"));
        }
    }
    const CreateResponsibilityResult created = facade.createResponsibilityFromProfile(profileId, values);
    QVERIFY2(created.error.isEmpty(), qPrintable(created.error));
    QVERIFY(!created.id.isEmpty());
    QVERIFY(!facade.responsibilityProfileValues(created.id).isEmpty());
}

void AcademicWorkflowsTest::goalsAndMasteryPersist()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("goals.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());

    CourseGoalView goal;
    goal.courseId = seeded->courseId;
    goal.courseLabel = QStringLiteral("CHEM");
    goal.targetPercent = 93.0;
    goal.minimumPercent = 90.0;
    goal.mode = QStringLiteral("lexicographic");
    goal.importance = 0.8;
    QVERIFY2(facade.saveCourseGoal(goal).isEmpty(), "goal saved");
    const auto goals = facade.courseGoals();
    QCOMPARE(goals.size(), 1);
    QCOMPARE(goals.front().courseId, seeded->courseId);
    QVERIFY(qAbs(goals.front().targetPercent - 93.0) < 1e-9);

    QVERIFY2(facade.saveTopicMastery(seeded->courseId, QStringLiteral("titrations"), 0.4).isEmpty(), "topic 1");
    QVERIFY2(facade.saveTopicMastery(seeded->courseId, QStringLiteral("titrations"), 0.6).isEmpty(), "topic 2");
    QVERIFY2(facade.saveTopicMastery(seeded->otherCourseId, QStringLiteral("titrations"), 0.3).isEmpty(), "topic 3");
    QCOMPARE(facade.topicMastery().size(), 2);

    bool found = false;
    for (const SharedTopicView& topic : facade.sharedTopics()) {
        if (topic.topic == QLatin1String("titrations")) {
            found = true;
            QCOMPARE(topic.courseIds.size(), 2);
            QVERIFY(qAbs(topic.lowestMastery - 0.3) < 1e-9);
        }
    }
    QVERIFY(found);
}

void AcademicWorkflowsTest::assessmentInputsRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("assessment-inputs.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());

    AssessmentSummary summary;
    for (const AssessmentSummary& candidate : facade.assessments()) {
        if (candidate.id == seeded->assessmentId) {
            summary = candidate;
        }
    }
    QVERIFY(!summary.id.isEmpty());
    QVERIFY(summary.hasTarget);
    QCOMPARE(summary.targetPercent, 85.0);
    QVERIFY(summary.hasPreparedness);
    QCOMPARE(summary.preparationMinutes, 120);
    QVERIFY(!summary.hasExpected);

    summary.hasExpected = true;
    summary.expectedPercent = 70.0;
    summary.hasCeiling = true;
    summary.ceilingPercent = 95.0;
    summary.hasPreparedness = true;
    summary.preparedness = 0.75;
    summary.preparationMinutes = 180;
    QVERIFY2(facade.saveAssessmentInputs(summary).isEmpty(), "inputs saved");

    AssessmentSummary reloaded;
    for (const AssessmentSummary& candidate : facade.assessments()) {
        if (candidate.id == seeded->assessmentId) {
            reloaded = candidate;
        }
    }
    QVERIFY(reloaded.hasExpected);
    QCOMPARE(reloaded.expectedPercent, 70.0);
    QVERIFY(reloaded.hasCeiling);
    QCOMPARE(reloaded.ceilingPercent, 95.0);
    QCOMPARE(reloaded.preparedness, 0.75);
    QCOMPARE(reloaded.preparationMinutes, 180);

    // Clearing a field removes the stored value instead of defaulting it.
    reloaded.hasExpected = false;
    QVERIFY2(facade.saveAssessmentInputs(reloaded).isEmpty(), "inputs cleared");
    for (const AssessmentSummary& candidate : facade.assessments()) {
        if (candidate.id == seeded->assessmentId) {
            QVERIFY(!candidate.hasExpected);
        }
    }
}

void AcademicWorkflowsTest::counterfactualWorkflowIsStructured()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("counterfactual.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());

    CounterfactualRequestView request;
    request.operation = QStringLiteral("additional-time");
    request.subject = seeded->assessmentId;
    request.amountMinutes = 15;
    const CounterfactualOutcomeView outcome = facade.runCounterfactual(request);
    QVERIFY(outcome.answered);
    QVERIFY(!outcome.conclusion.isEmpty());
    QVERIFY(!outcome.evidence.isEmpty());
}

void AcademicWorkflowsTest::typedScenarioAppliesAndRollsBack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("scenario.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    QVERIFY(facade.createScenario(QStringLiteral("Weight change")).isEmpty());

    QString scenarioId;
    for (const ScenarioSummary& summary : facade.scenarios()) {
        if (summary.name == QLatin1String("Weight change")) {
            scenarioId = summary.id;
        }
    }
    QVERIFY(!scenarioId.isEmpty());

    QVERIFY2(facade.addScenarioChange(scenarioId, QStringLiteral("assessment"), seeded->assessmentId,
                                     QStringLiteral("weight"), QStringLiteral("25"))
                 .isEmpty(),
             "typed change added");
    QVERIFY2(facade.applyScenario(scenarioId).isEmpty(), "scenario applied");

    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString(), true);
        QVERIFY(workspace.hasValue());
        const auto stored = workspace.value()->listAssessments(seeded->courseId.toStdString());
        QVERIFY(stored.hasValue());
        QVERIFY(qAbs(stored.value().front().weight - 25.0) < 1e-9);
    }

    // A second scenario whose stored old value no longer matches must be
    // rejected, and nothing may be written by the rejected apply.
    QVERIFY(facade.createScenario(QStringLiteral("Stale change")).isEmpty());
    QString staleId;
    for (const ScenarioSummary& summary : facade.scenarios()) {
        if (summary.name == QLatin1String("Stale change")) {
            staleId = summary.id;
        }
    }
    QVERIFY(!staleId.isEmpty());
    QVERIFY(facade.addScenarioChange(staleId, QStringLiteral("assessment"), seeded->assessmentId,
                                     QStringLiteral("weight"), QStringLiteral("40"))
                .isEmpty());
    {
        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        equilorien::persistence::AssessmentRepository repository(connection.value());
        auto record = repository.get(seeded->assessmentId.toStdString());
        QVERIFY(record.hasValue());
        QVERIFY(record.value().has_value());
        equilorien::persistence::AssessmentRecord updated = record.value().value();
        updated.weight = 30.0;
        QVERIFY(repository.update(updated).ok());
    }
    QVERIFY(!facade.applyScenario(staleId).isEmpty());
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString(), true);
        QVERIFY(workspace.hasValue());
        const auto stored = workspace.value()->listAssessments(seeded->courseId.toStdString());
        QVERIFY(stored.hasValue());
        QVERIFY(qAbs(stored.value().front().weight - 30.0) < 1e-9);
    }
}

void AcademicWorkflowsTest::dependencyExplanationClassifiesEffects()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("dependencies.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    QVERIFY(!facade.scenarioTemplates().isEmpty());
    QVERIFY(!facade.scenarioFields().isEmpty());
    QVERIFY(facade.createScenario(QStringLiteral("Course rename")).isEmpty());

    QString scenarioId;
    for (const ScenarioSummary& summary : facade.scenarios()) {
        if (summary.name == QLatin1String("Course rename")) {
            scenarioId = summary.id;
        }
    }
    QVERIFY(!scenarioId.isEmpty());
    QVERIFY(facade.addScenarioChange(scenarioId, QStringLiteral("course"), seeded->courseId,
                                     QStringLiteral("title"), QStringLiteral("Chemistry Honors"))
                .isEmpty());

    const auto effects = facade.scenarioEffects(scenarioId);
    bool direct = false;
    bool propagated = false;
    for (const ScenarioEffectView& effect : effects) {
        direct = direct || effect.kind == QLatin1String("direct change");
        propagated = propagated || effect.kind == QLatin1String("propagated consequence");
        if (effect.kind == QLatin1String("propagated consequence")) {
            QVERIFY(!effect.explanation.isEmpty());
            QVERIFY(!effect.causalPath.isEmpty());
        }
    }
    QVERIFY(direct);
    QVERIFY(propagated);
}

void AcademicWorkflowsTest::ocrAdapterConfigurationIsExposed()
{
#ifdef EQUILORIEN_HAS_INTEROP
    TimetableImportDialog dialog;
    bool executableField = false;
    bool argumentsField = false;
    for (QLineEdit* edit : dialog.findChildren<QLineEdit*>()) {
        executableField = executableField || edit->placeholderText().contains(QStringLiteral("OCR program"));
        argumentsField = argumentsField || edit->placeholderText().contains(QStringLiteral("{image}"));
    }
    QVERIFY(executableField);
    QVERIFY(argumentsField);
#else
    QSKIP("This build has no interoperability module.");
#endif
}

namespace {

QMap<QString, QString> requiredValues(const ProfileEditorView &editor)
{
    QMap<QString, QString> values;
    for (const ProfileFieldView &field : editor.fields) {
        if (!field.required) {
            continue;
        }
        if (field.kind == QLatin1String("integer") || field.kind == QLatin1String("duration")) {
            values.insert(field.id, QStringLiteral("30"));
        } else if (field.kind == QLatin1String("decimal") || field.kind == QLatin1String("percentage")
                   || field.kind == QLatin1String("percentage-points")) {
            values.insert(field.id, QStringLiteral("1.5"));
        } else if (field.kind == QLatin1String("date")) {
            values.insert(field.id, QDate::currentDate().toString(Qt::ISODate));
        } else if (field.kind == QLatin1String("datetime")) {
            values.insert(field.id, QDateTime::currentDateTime().toString(Qt::ISODate));
        } else if (field.kind == QLatin1String("boolean")) {
            values.insert(field.id, QStringLiteral("true"));
        } else if (field.kind == QLatin1String("enumeration") || field.kind == QLatin1String("ordinal")) {
            values.insert(field.id, field.enumerationValues.value(0, QStringLiteral("value")));
        } else {
            values.insert(field.id, QStringLiteral("value"));
        }
    }
    return values;
}

BackgroundJobView waitForJob(ApplicationWorkspaceFacade &facade, int jobId, int timeoutMs = 120000)
{
    BackgroundJobView view = facade.backgroundJob(jobId);
    QElapsedTimer timer;
    timer.start();
    while (view.running && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents();
        QTest::qWait(10);
        view = facade.backgroundJob(jobId);
    }
    return view;
}

} // namespace

void AcademicWorkflowsTest::customTypesAreComposedAndVersioned()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("custom-types.db"));
    QVERIFY(seed(path).has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    const QList<QPair<QString, QString>> profiles = facade.responsibilityProfiles();
    QVERIFY(!profiles.isEmpty());

    ResponsibilityTypeDraft draft = facade.responsibilityTypeDraft(profiles.front().first);
    QVERIFY(!draft.fields.isEmpty());
    draft.displayName = QStringLiteral("Custom lab type");
    draft.category = QStringLiteral("academic");
    ProfileFieldView extra;
    extra.id = QStringLiteral("customNote");
    extra.label = QStringLiteral("Custom note");
    extra.kind = QStringLiteral("text");
    extra.section = QStringLiteral("Fields");
    draft.fields.push_back(extra);
    draft.completionThreshold = 0.8;

    QString savedId;
    int version = 0;
    QVERIFY2(facade.saveResponsibilityType(draft, &savedId, &version).isEmpty(), "type saved");
    QVERIFY(!savedId.isEmpty());
    QCOMPARE(version, 1);
    bool listed = false;
    for (const auto &entry : facade.responsibilityProfiles()) {
        listed = listed || (entry.first == savedId && entry.second == QLatin1String("Custom lab type"));
    }
    QVERIFY(listed);

    const ProfileEditorView editor = facade.responsibilityProfileEditor(savedId);
    QCOMPARE(editor.profileId, savedId);
    QMap<QString, QString> values = requiredValues(editor);
    values.insert(QStringLiteral("title"), QStringLiteral("Custom lab"));
    values.insert(QStringLiteral("customNote"), QStringLiteral("first value"));
    const CreateResponsibilityResult created = facade.createResponsibilityFromProfile(savedId, values);
    QVERIFY2(created.error.isEmpty(), qPrintable(created.error));
    QVERIFY(!created.id.isEmpty());

    // Revise the type: the field is removed in version 2. The responsibility
    // created against version 1 keeps its stored interpretation.
    ResponsibilityTypeDraft revised = facade.responsibilityTypeDraft(savedId);
    QList<ProfileFieldView> keptFields;
    for (const ProfileFieldView &field : revised.fields) {
        if (field.id != QLatin1String("customNote")) {
            keptFields.push_back(field);
        }
    }
    revised.fields = keptFields;
    int secondVersion = 0;
    const QString saveError = facade.saveResponsibilityType(revised, &savedId, &secondVersion);
    QVERIFY2(saveError.isEmpty(), qPrintable(saveError));
    QCOMPARE(secondVersion, 2);
    QVERIFY(!facade.responsibilityProfileEditor(savedId).fields.isEmpty());
    QMap<QString, QString> stored = facade.responsibilityProfileValues(created.id);
    QCOMPARE(stored.value(QStringLiteral("customNote")), QStringLiteral("first value"));
}

void AcademicWorkflowsTest::preparationRunCarriesConfidenceReport()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("confidence.db"));
    QVERIFY(seed(path).has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    const PreparationRunView run = facade.runPreparation(90, firstObjectiveId(facade));
    QVERIFY(run.available);
    QVERIFY(run.confidence.available);
    QCOMPARE(run.confidence.dimensions.size(), 6);
    QSet<QString> ids;
    for (const ConfidenceDimensionView &dimension : run.confidence.dimensions) {
        ids.insert(dimension.id);
        QVERIFY(!dimension.label.isEmpty());
        QVERIFY(!dimension.level.isEmpty());
        QVERIFY(!dimension.detail.isEmpty());
    }
    for (const char *expected : {"data-completeness", "estimation-quality", "model-applicability",
                                 "schedule-feasibility", "solution-quality", "recommendation-stability"}) {
        QVERIFY(ids.contains(QString::fromLatin1(expected)));
    }
}

void AcademicWorkflowsTest::preparationJobsAreAsynchronousAndCancellable()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("jobs.db"));
    QVERIFY(seed(path).has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    const int jobId = facade.startPreparationRun(90, firstObjectiveId(facade));
    QVERIFY(jobId != 0);
    // The result is only obtained by polling a job handle: the GUI thread is
    // never blocked on the solver (JobRunnerTests proves the worker thread).
    QCOMPARE(facade.backgroundJob(jobId).id, jobId);
    const BackgroundJobView done = waitForJob(facade, jobId);
    QVERIFY2(done.completed, qPrintable(done.error));
    const PreparationRunView run = facade.preparationRunResult(jobId);
    QVERIFY(run.available);
    QVERIFY(!run.allocation.isEmpty());

    const int frontier = facade.startPreparationFrontier(1440, firstObjectiveId(facade));
    QVERIFY(frontier != 0);
    facade.cancelBackgroundJob(frontier);
    const BackgroundJobView cancelled = waitForJob(facade, frontier);
    QVERIFY(cancelled.cancelled || cancelled.completed);
    if (cancelled.cancelled) {
        QVERIFY(!facade.backgroundJob(frontier).running);
        QVERIFY(!facade.backgroundJob(frontier).completed);
    }
}

void AcademicWorkflowsTest::curveFamilyChangesTheAllocation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("curves.db"));
    QVERIFY(seed(path).has_value());

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    QVERIFY(facade.savePreparationCurveFamily(QStringLiteral("linear")).isEmpty());
    const PreparationRunView linear = facade.runPreparation(30, firstObjectiveId(facade));
    QVERIFY(facade.savePreparationCurveFamily(QStringLiteral("threshold")).isEmpty());
    QCOMPARE(facade.preparationCurveFamily(), QStringLiteral("threshold"));
    const PreparationRunView threshold = facade.runPreparation(30, firstObjectiveId(facade));
    QVERIFY(linear.available && threshold.available);
    QVERIFY(!linear.allocation.isEmpty() && !threshold.allocation.isEmpty());
    bool differs = linear.allocation.size() != threshold.allocation.size();
    for (int index = 0; index < linear.allocation.size() && index < threshold.allocation.size(); ++index) {
        differs = differs || qAbs(linear.allocation[index].score - threshold.allocation[index].score) > 1e-9;
    }
    QVERIFY(differs);
}

void AcademicWorkflowsTest::durationAccuracyComparesPlannedAndRecorded()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("accuracy.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        const equilorien::core::Instant start =
            equilorien::core::Instant(std::chrono::seconds(QDateTime::currentDateTime().addSecs(-3600).toSecsSinceEpoch()));
        equilorien::persistence::PlannedSessionRecord planned;
        planned.responsibilityId = seeded->responsibilityId.toStdString();
        planned.startsAt = start;
        planned.endsAt = start + std::chrono::minutes(60);
        planned.plannedMinutes = 60;
        QVERIFY(workspace.value()->addPlannedSession(planned).hasValue());
        const auto started = workspace.value()->startActualSession(
            seeded->responsibilityId.toStdString(), std::nullopt, start);
        QVERIFY(started.hasValue());
        QVERIFY(workspace.value()->finishActualSession(started.value().id, start + std::chrono::minutes(90), 0.5,
                                                       "overran")
                    .ok());
    }

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    const QList<DurationAccuracyView> accuracy = facade.durationAccuracy();
    QCOMPARE(accuracy.size(), 1);
    QCOMPARE(accuracy.front().plannedMinutes, 60);
    QCOMPARE(accuracy.front().actualMinutes, 90);
    QCOMPARE(accuracy.front().recordedSessions, 1);
}

void AcademicWorkflowsTest::decisionExplanationHasThreeLevels()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("explanation.db"));
    const auto seeded = seed(path);
    QVERIFY(seeded.has_value());
    {
        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        equilorien::persistence::RecoveryPolicyRepository repository(connection.value());
        equilorien::persistence::RecoveryPolicyRecord policy;
        policy.courseId = seeded->courseId.toStdString();
        policy.name = "Retake";
        policy.description = "One retake allowed";
        policy.maxRecoveryFraction = 0.5;
        QVERIFY(repository.insert(policy).hasValue());
    }

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    QVERIFY(facade.saveBenefitModel(QString(), QStringLiteral("Curve"), QString(),
                                   QStringLiteral("{\"kind\":\"preparation\",\"pointsPerHour\":10}"))
                .isEmpty());
    QString modelId;
    for (const BenefitModelView &model : facade.benefitModels()) {
        modelId = model.id;
    }
    const ExplanationView explanation = facade.decisionExplanation(seeded->responsibilityId, modelId);
    QVERIFY(explanation.available);
    QVERIFY(!explanation.concise.isEmpty());
    QVERIFY(!explanation.detailed.isEmpty());
    QVERIFY(!explanation.mathematical.isEmpty());
    QVERIFY(explanation.concise != explanation.mathematical);
    QVERIFY(!explanation.constraints.isEmpty());
    QVERIFY(!facade.recoveryPolicies().isEmpty());

    const ConfidenceReportView confidence = facade.decisionConfidence(seeded->responsibilityId, modelId);
    QVERIFY(confidence.available);
    QCOMPARE(confidence.dimensions.size(), 6);
}

QTEST_MAIN(AcademicWorkflowsTest)

#include "tst_academic_workflows.moc"


