#include <QComboBox>
#include <QDateTime>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QtTest>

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

QTEST_MAIN(AcademicWorkflowsTest)

#include "tst_academic_workflows.moc"


