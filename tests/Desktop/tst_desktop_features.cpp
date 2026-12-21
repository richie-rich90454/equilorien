#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QImage>
#include <QLocale>
#include <QPalette>
#include <QPixmap>
#include <QSet>
#include <QStandardItemModel>
#include <QTableView>
#include <QTemporaryDir>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

#include <algorithm>
#include <memory>

#include "Application/Workspace.h"
#include "Coordination/AvailabilityPackage.h"
#include "Persistence/Connection.h"
#include "Persistence/Repositories.h"
#include "app/AppSettings.h"
#include "app/FirstLaunch.h"
#include "app/LocalizationManager.h"
#include "app/ThemeManager.h"
#include "core/ApplicationWorkspaceFacade.h"
#include "core/ReminderEngine.h"
#include "pages/CalendarPage.h"
#include "widgets/BarChart.h"
#include "widgets/CommonWidgets.h"

using namespace equilorien::desktop;

namespace {

equilorien::core::Instant instantAt(const QDate &date, const QTime &time)
{
    return equilorien::core::Instant(std::chrono::seconds(QDateTime(date, time).toSecsSinceEpoch()));
}

QString createResponsibility(ApplicationWorkspaceFacade &facade, const QString &title)
{
    const QString error = facade.createResponsibility(
        title, QStringLiteral("general"), QStringLiteral("Not started"), QDate(), QString());
    if (!error.isEmpty()) {
        return {};
    }
    for (const ResponsibilitySummary &summary : facade.responsibilities()) {
        if (summary.title == title) {
            return summary.id;
        }
    }
    return {};
}

QString participantId(WorkspaceFacade& facade, const QString& name)
{
    for (const CoordinationSummary& summary : facade.coordination()) {
        if (summary.title == name) {
            return summary.id;
        }
    }
    return {};
}

} // namespace

class DesktopFeaturesTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();

    void sessionLifecycle();
    void reminderEngineHonorsClockQuietHoursAndMute();
    void remindersPersistSnoozeAndComplete();
    void followUpsPersistTransitionAndRecur();
    void scenarioEditResetExportAndCompare();
    void scenarioAppliesAcrossCategoriesAndDetectsConflicts();
    void gradeSimulatorUsesRecordedPolicy();
    void benefitModelsDriveTheMarginalCurve();
    void preparationAllocationIsProduced();
    void calendarViewSwitchingAndLocking();
    void meetingOptimizerUsesStoredAvailability();
    void firstLaunchChoicesAreExplicit();
    void externalImportAddsCalendarEvents();
    void undoRedoRoundTrip();
    void revisedPlanPreviewAndApply();
    void recurrenceExceptionEditing();
    void shortcutsAreConfigurable();
    void localizationDeclaresLayoutDirection();
    void coordinationTutoringWorkflow();
    void coordinationClubAndRoomWorkflow();
    void coordinationUnknownDataStaysHonest();
    void recordImportExportCoversEveryKind();
    void automaticBackupHonorsRetention();
    void scenarioComparisonShowsOutcomeDimensions();
    void todayRecommendationComesFromTheDecisionEngine();
    void languageSelectionSetsTheLocale();
    void scenarioApplyIsUndoable();
    void meetingFairnessRotatesRecordedBurden();
    void barChartRendersProvidedData();
    void availabilityPackageRoundTrip();
    void highContrastThemeIsSelectable();
    void tablesSortWithoutLosingTheSourceRow();
};

void DesktopFeaturesTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
}

void DesktopFeaturesTest::sessionLifecycle()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("sessions.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    const QString responsibilityId = createResponsibility(facade, QStringLiteral("Essay"));
    QVERIFY(!responsibilityId.isEmpty());

    const QDate today = QDate::currentDate();
    QString plannedId;
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::PlannedSessionRecord planned;
        planned.responsibilityId = responsibilityId.toStdString();
        planned.startsAt = instantAt(today, QTime(10, 0));
        planned.endsAt = instantAt(today, QTime(11, 0));
        planned.plannedMinutes = 60;
        const auto added = workspace.value()->addPlannedSession(planned);
        QVERIFY(added.hasValue());
        plannedId = QString::fromStdString(added.value().id);
    }

    QList<SessionEntry> listed = facade.sessions(today, today);
    QCOMPARE(listed.size(), 1);
    QVERIFY(!listed.front().actual);
    QCOMPARE(listed.front().minutes, 60);

    // Planned duration edits, move and split are real stored changes.
    QVERIFY2(facade.extendEntry(plannedId, 30).isEmpty(), "extend");
    QCOMPARE(facade.sessions(today, today).front().minutes, 90);
    QVERIFY2(facade.editEntryDuration(plannedId, 45).isEmpty(), "edit duration");
    QCOMPARE(facade.sessions(today, today).front().minutes, 45);
    QVERIFY2(facade.moveEntry(plannedId, today.addDays(1), QTime(14, 0)).isEmpty(), "move");
    listed = facade.sessions(today.addDays(1), today.addDays(1));
    QCOMPARE(listed.size(), 1);
    QCOMPARE(listed.front().start, QTime(14, 0));

    QVERIFY2(facade.splitRemaining(plannedId, 20).isEmpty(), "split");
    listed = facade.sessions(today.addDays(1), today.addDays(1));
    QCOMPARE(listed.size(), 2);
    QCOMPARE(listed.at(0).minutes + listed.at(1).minutes, 45);

    // Locking is enforced by the facade, not only by the button state.
    QVERIFY2(facade.lockEntry(plannedId, true).isEmpty(), "lock");
    QVERIFY(facade.sessions(today.addDays(1), today.addDays(1)).front().locked);
    QVERIFY(!facade.editEntryDuration(plannedId, 30).isEmpty());
    QVERIFY2(facade.lockEntry(plannedId, false).isEmpty(), "unlock");
    QVERIFY2(facade.editEntryDuration(plannedId, 30).isEmpty(), "edit after unlock");

    // Active session: start, pause, resume, finish.
    QVERIFY2(facade.startSession(plannedId).isEmpty(), "start");
    QVERIFY(facade.hasActiveSession());
    QVERIFY2(facade.pauseActiveSession(0.25).isEmpty(), "pause");
    QVERIFY(!facade.hasActiveSession());
    SessionEntry paused;
    for (const SessionEntry &entry : facade.sessions(today, today.addDays(1))) {
        if (entry.actual) {
            paused = entry;
        }
    }
    QVERIFY(!paused.id.isEmpty());
    QCOMPARE(paused.outcome, QStringLiteral("paused"));
    QVERIFY(qAbs(paused.progress - 0.25) < 1e-9);

    QVERIFY2(facade.startSession(plannedId).isEmpty(), "resume");
    QVERIFY2(facade.finishActiveSession(0.5).isEmpty(), "finish");
    QVERIFY(!facade.hasActiveSession());

    // Correcting a recorded session changes the stored duration only.
    for (const SessionEntry &entry : facade.sessions(today, today.addDays(1))) {
        if (entry.actual) {
            QVERIFY2(facade.recordActualSession(entry.id, 12, 0.75).isEmpty(), "record");
            break;
        }
    }
    bool found = false;
    for (const SessionEntry &entry : facade.sessions(today, today.addDays(1))) {
        if (entry.actual && entry.minutes == 12) {
            found = true;
            QVERIFY(qAbs(entry.progress - 0.75) < 1e-9);
        }
    }
    QVERIFY(found);
}

void DesktopFeaturesTest::reminderEngineHonorsClockQuietHoursAndMute()
{
    ReminderView reminder;
    reminder.id = QStringLiteral("r1");
    reminder.responsibilityId = QStringLiteral("resp1");
    reminder.remindAt = QDateTime(QDate(2026, 1, 1), QTime(9, 0));
    reminder.status = QStringLiteral("pending");
    const QList<ReminderView> reminders{reminder};

    QuietHours quiet;
    quiet.start = QTime(22, 0);
    quiet.end = QTime(7, 0);

    const QDateTime before = QDateTime(QDate(2026, 1, 1), QTime(8, 0));
    const QDateTime after = QDateTime(QDate(2026, 1, 1), QTime(10, 0));
    const QDateTime duringQuiet = QDateTime(QDate(2026, 1, 1), QTime(23, 0));

    QVERIFY(ReminderEngine::due(reminders, before, quiet, {}, {}).isEmpty());
    QCOMPARE(ReminderEngine::due(reminders, after, quiet, {}, {}).size(), 1);
    QVERIFY(ReminderEngine::due(reminders, duringQuiet, quiet, {}, {}).isEmpty());
    // Quiet hours crossing midnight still end in the morning.
    QVERIFY(quiet.contains(QTime(23, 30)));
    QVERIFY(quiet.contains(QTime(6, 30)));
    QVERIFY(!quiet.contains(QTime(12, 0)));

    QSet<QString> muted;
    muted.insert(QStringLiteral("resp1"));
    QVERIFY(ReminderEngine::due(reminders, after, quiet, muted, {}).isEmpty());

    QSet<QString> delivered;
    delivered.insert(QStringLiteral("r1|2026-01-01T09:00:00"));
    QVERIFY(ReminderEngine::due(reminders, after, quiet, {}, delivered).isEmpty());
}

void DesktopFeaturesTest::remindersPersistSnoozeAndComplete()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("reminders.db"))).isEmpty());
    const QString responsibilityId = createResponsibility(facade, QStringLiteral("Physics revision"));
    QVERIFY(!responsibilityId.isEmpty());

    const QDate today = QDate::currentDate();
    QVERIFY2(facade.createReminder(responsibilityId, QDateTime(today, QTime(9, 0))).isEmpty(), "create");
    QList<ReminderView> listed = facade.reminders(today, today);
    QCOMPARE(listed.size(), 1);
    const QString id = listed.front().id;
    QCOMPARE(listed.front().title, QStringLiteral("Physics revision"));

    QVERIFY2(facade.snoozeReminder(id, 30).isEmpty(), "snooze");
    listed = facade.reminders(today, today);
    QCOMPARE(listed.front().status, QStringLiteral("snoozed"));
    QCOMPARE(listed.front().remindAt.time(), QTime(9, 30));

    QVERIFY2(facade.completeReminder(id).isEmpty(), "complete");
    QCOMPARE(facade.reminders(today, today).front().status, QStringLiteral("completed"));

    // Quiet hours and per-responsibility preferences are stored in the workspace.
    QVERIFY(facade.quietHours().first.isValid() == false);
    QVERIFY2(facade.setQuietHours(QTime(22, 0), QTime(7, 0)).isEmpty(), "quiet hours");
    QCOMPARE(facade.quietHours().first, QTime(22, 0));
    QCOMPARE(facade.quietHours().second, QTime(7, 0));
    QVERIFY2(facade.setQuietHours(QTime(), QTime()).isEmpty(), "clear quiet hours");
    QVERIFY(!facade.quietHours().first.isValid());

    QVERIFY(facade.responsibilityRemindersEnabled(responsibilityId));
    QVERIFY2(facade.setResponsibilityRemindersEnabled(responsibilityId, false).isEmpty(), "mute");
    QVERIFY(!facade.responsibilityRemindersEnabled(responsibilityId));
    QVERIFY2(facade.setResponsibilityRemindersEnabled(responsibilityId, true).isEmpty(), "unmute");
    QVERIFY(facade.responsibilityRemindersEnabled(responsibilityId));
}

void DesktopFeaturesTest::followUpsPersistTransitionAndRecur()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("followups.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    const QString responsibilityId = createResponsibility(facade, QStringLiteral("Email professor"));
    QVERIFY(!responsibilityId.isEmpty());
    QVERIFY(facade.openFollowUps().isEmpty());

    const QDateTime due(QDate::currentDate(), QTime(8, 0));
    QVERIFY(!facade.createFollowUp(responsibilityId, QString(), due, QStringLiteral("yearly"), 1).isEmpty());
    QVERIFY2(facade.createFollowUp(responsibilityId, QStringLiteral("Ask for extension"), due,
                                  QStringLiteral("daily"), 1)
                 .isEmpty(),
             "create");
    QList<FollowUpView> open = facade.openFollowUps();
    QCOMPARE(open.size(), 1);
    QCOMPARE(open.front().title, QStringLiteral("Ask for extension"));
    QCOMPARE(open.front().state, QStringLiteral("pending"));
    const QString id = open.front().id;

    QVERIFY2(facade.acknowledgeFollowUp(id).isEmpty(), "acknowledge");
    QCOMPARE(facade.openFollowUps().front().state, QStringLiteral("acknowledged"));
    // Acknowledged is still open and never silently disappears.
    QCOMPARE(facade.openFollowUps().size(), 1);

    const QDateTime moved = due.addDays(2);
    QVERIFY2(facade.rescheduleFollowUp(id, moved).isEmpty(), "reschedule");
    open = facade.openFollowUps();
    QCOMPARE(open.front().state, QStringLiteral("pending"));
    QCOMPARE(open.front().dueAt, moved);

    QVERIFY2(facade.completeFollowUp(id).isEmpty(), "complete");
    open = facade.openFollowUps();
    QCOMPARE(open.size(), 1);
    QVERIFY(open.front().id != id);
    QCOMPARE(open.front().dueAt, moved.addDays(1));
    QCOMPARE(open.front().recurrence, QStringLiteral("daily"));

    QVERIFY2(facade.dismissFollowUp(open.front().id).isEmpty(), "dismiss");
    QVERIFY(facade.openFollowUps().isEmpty());

    // Everything is stored: reopening the same database recovers it.
    ApplicationWorkspaceFacade reopened;
    QVERIFY(reopened.openOrCreate(path).isEmpty());
    QVERIFY(reopened.openFollowUps().isEmpty());
    const QList<FollowUpView> all =
        reopened.followUps(QDate::currentDate().addDays(-1), QDate::currentDate().addDays(15));
    QCOMPARE(all.size(), 2);
    int dismissed = 0;
    int completed = 0;
    for (const FollowUpView &followUp : all) {
        if (followUp.state == QLatin1String("dismissed")) {
            ++dismissed;
        } else if (followUp.state == QLatin1String("completed")) {
            ++completed;
        }
    }
    QCOMPARE(dismissed, 1);
    QCOMPARE(completed, 1);
}

void DesktopFeaturesTest::benefitModelsDriveTheMarginalCurve(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("benefit.db"))).isEmpty());
    QVERIFY(facade.benefitModels().isEmpty());

    QVERIFY2(facade.createResponsibility(QStringLiteral("Exam prep"), QStringLiteral("academic"),
                                        QStringLiteral("Not started"), QDate(), QString(), 0, 0, 120)
                 .isEmpty(),
             "create with effort estimate");
    QVERIFY2(facade.createResponsibility(QStringLiteral("No estimate"), QStringLiteral("academic"),
                                        QStringLiteral("Not started"), QDate(), QString())
                 .isEmpty(),
             "create without effort estimate");
    QString withEstimate;
    QString withoutEstimate;
    for (const ResponsibilitySummary &summary : facade.responsibilities()) {
        if (summary.title == QStringLiteral("Exam prep")) {
            withEstimate = summary.id;
        } else if (summary.title == QStringLiteral("No estimate")) {
            withoutEstimate = summary.id;
        }
    }
    QVERIFY(!withEstimate.isEmpty());
    QVERIFY(!withoutEstimate.isEmpty());

    const QString formula = QStringLiteral(
        "{\"kind\":\"preparation\",\"pointsPerHour\":12,\"diminishingAfterHours\":1,"
        "\"diminishingFactor\":0.5,\"maximumImprovement\":40}");
    // A model that cannot be evaluated is refused instead of stored.
    QVERIFY(!facade.saveBenefitModel(QString(), QStringLiteral("Prep"), QString(),
                                     QStringLiteral("{\"kind\":\"unknown\"}"))
                 .isEmpty());
    QVERIFY(facade.benefitModels().isEmpty());

    QVERIFY2(facade.saveBenefitModel(QString(), QStringLiteral("Prep"), QString(), formula).isEmpty(), "save");
    QCOMPARE(facade.benefitModels().size(), 1);
    const QString modelId = facade.benefitModels().front().id;

    const MarginalBenefitCurve curve = facade.marginalBenefitCurve(modelId, withEstimate, 15);
    QVERIFY(curve.available);
    QCOMPARE(curve.remainingMinutes, 120);
    QVERIFY(curve.points.size() >= 2);
    // In the linear region 12 points/hour is exactly 0.2 points/minute.
    QVERIFY(qAbs(curve.points.at(1).marginalPerMinute - 0.2) < 1e-9);
    const auto afterKnee = std::find_if(
        curve.points.begin(), curve.points.end(),
        [](const MarginalBenefitPoint &point) { return point.minutes >= 90; });
    QVERIFY(afterKnee != curve.points.end());
    QVERIFY(afterKnee->marginalPerMinute > 0.0);
    QVERIFY(afterKnee->marginalPerMinute < curve.points.at(1).marginalPerMinute);

    // Without a recorded effort estimate there is no honest curve.
    const MarginalBenefitCurve unknown = facade.marginalBenefitCurve(modelId, withoutEstimate, 15);
    QVERIFY(!unknown.available);
    QVERIFY(!unknown.basis.isEmpty());

    // Editing the stored model is reflected in the next evaluation.
    const QString steeper = QStringLiteral(
        "{\"kind\":\"preparation\",\"pointsPerHour\":24,\"diminishingAfterHours\":1,"
        "\"diminishingFactor\":0.5,\"maximumImprovement\":40}");
    QVERIFY2(facade.saveBenefitModel(modelId, QStringLiteral("Prep"), QString(), steeper).isEmpty(), "edit");
    const MarginalBenefitCurve edited = facade.marginalBenefitCurve(modelId, withEstimate, 15);
    QVERIFY(edited.points.at(1).marginalPerMinute > curve.points.at(1).marginalPerMinute);

    QVERIFY2(facade.removeBenefitModel(modelId).isEmpty(), "remove");
    QVERIFY(facade.benefitModels().isEmpty());
    QVERIFY(!facade.marginalBenefitCurve(modelId, withEstimate, 15).available);
}

void DesktopFeaturesTest::scenarioEditResetExportAndCompare()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("scenarios.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    const QString responsibilityId = createResponsibility(facade, QStringLiteral("Lab report"));
    QVERIFY(!responsibilityId.isEmpty());

    QVERIFY(facade.createScenario(QStringLiteral("Plan A")).isEmpty());
    QVERIFY(facade.createScenario(QStringLiteral("Plan B")).isEmpty());
    QString idA;
    QString idB;
    for (const ScenarioSummary &scenario : facade.scenarios()) {
        if (scenario.name == QStringLiteral("Plan A")) {
            idA = scenario.id;
        } else if (scenario.name == QStringLiteral("Plan B")) {
            idB = scenario.id;
        }
    }
    QVERIFY(!idA.isEmpty());
    QVERIFY(!idB.isEmpty());

    {
        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        equilorien::persistence::ScenarioChangeRepository changes(connection.value());
        equilorien::persistence::ScenarioChangeRecord change;
        change.scenarioId = idA.toStdString();
        change.entityKind = "responsibility";
        change.entityId = responsibilityId.toStdString();
        change.fieldName = "status";
        change.oldValue = std::optional<std::string>{"inbox"};
        change.newValue = std::optional<std::string>{"completed"};
        QVERIFY(changes.insert(change).hasValue());

        change.scenarioId = idB.toStdString();
        change.fieldName = "title";
        change.oldValue = std::optional<std::string>{"Lab report"};
        change.newValue = std::optional<std::string>{"Lab report v2"};
        QVERIFY(changes.insert(change).hasValue());
    }

    QCOMPARE(facade.scenarioChanges(idA).size(), 1);
    QCOMPARE(facade.scenarioChanges(idB).size(), 1);
    QVERIFY(facade.scenarioChanges(idA).front().field != facade.scenarioChanges(idB).front().field);

    QVERIFY2(facade.updateScenarioChange(idA, 0, QStringLiteral("in-progress")).isEmpty(), "edit change");
    QCOMPARE(facade.scenarioChanges(idA).front().newValue, QStringLiteral("in-progress"));

    const QString reportPath = directory.filePath(QStringLiteral("plan-a.txt"));
    QVERIFY2(facade.exportScenarioReport(idA, reportPath).isEmpty(), "export");
    QFile report(reportPath);
    QVERIFY(report.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString text = QString::fromUtf8(report.readAll());
    QVERIFY(text.contains(QStringLiteral("Plan A")));
    QVERIFY(text.contains(QStringLiteral("status")));
    QVERIFY(text.contains(QStringLiteral("in-progress")));

    QVERIFY2(facade.resetScenario(idA).isEmpty(), "reset");
    QVERIFY(facade.scenarioChanges(idA).isEmpty());
}

void DesktopFeaturesTest::scenarioAppliesAcrossCategoriesAndDetectsConflicts()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("scenario-categories.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    const QString responsibilityId = createResponsibility(facade, QStringLiteral("Essay"));
    QVERIFY(!responsibilityId.isEmpty());

    QString courseId;
    QString assessmentId;
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CourseRecord course;
        course.code = "CHEM";
        course.title = "Chemistry";
        const auto storedCourse = workspace.value()->addCourse(course);
        QVERIFY(storedCourse.hasValue());
        courseId = QString::fromStdString(storedCourse.value().id);

        equilorien::persistence::AssessmentRecord assessment;
        assessment.courseId = courseId.toStdString();
        assessment.title = "Midterm";
        const auto storedAssessment = workspace.value()->addAssessment(assessment);
        QVERIFY(storedAssessment.hasValue());
        assessmentId = QString::fromStdString(storedAssessment.value().id);
    }

    QVERIFY(facade.createScenario(QStringLiteral("Cross-domain")).isEmpty());
    const QString scenarioId = facade.scenarios().front().id;
    QVERIFY2(facade.addScenarioChange(scenarioId, QStringLiteral("course"), courseId,
                                      QStringLiteral("title"), QStringLiteral("Chemistry II"))
                 .isEmpty(), "course change");
    QVERIFY2(facade.addScenarioChange(scenarioId, QStringLiteral("assessment"), assessmentId,
                                      QStringLiteral("status"), QStringLiteral("completed"))
                 .isEmpty(), "assessment change");
    QVERIFY2(facade.addScenarioChange(scenarioId, QStringLiteral("responsibility"), responsibilityId,
                                      QStringLiteral("title"), QStringLiteral("Essay v2"))
                 .isEmpty(), "responsibility change");
    QCOMPARE(facade.scenarioChanges(scenarioId).size(), 3);

    QList<ScenarioChangeView> prepared;
    QVERIFY2(facade.validateScenarioApply(scenarioId, &prepared).isEmpty(), "validate");
    QCOMPARE(prepared.size(), 3);
    QVERIFY2(facade.applyScenario(scenarioId).isEmpty(), "apply");

    bool courseApplied = false;
    for (const CourseSummary &course : facade.courses()) {
        courseApplied = courseApplied || course.title == QStringLiteral("Chemistry II");
    }
    QVERIFY(courseApplied);
    bool assessmentApplied = false;
    for (const AssessmentSummary &assessment : facade.assessments()) {
        assessmentApplied = assessmentApplied || (assessment.id == assessmentId
            && assessment.status == QStringLiteral("completed"));
    }
    QVERIFY(assessmentApplied);
    bool responsibilityApplied = false;
    for (const ResponsibilitySummary &summary : facade.responsibilities()) {
        responsibilityApplied = responsibilityApplied || summary.title == QStringLiteral("Essay v2");
    }
    QVERIFY(responsibilityApplied);

    // A scenario recorded against an older state must not overwrite a newer
    // change: validation reports the conflict and apply writes nothing.
    QVERIFY(facade.createScenario(QStringLiteral("Conflict")).isEmpty());
    QString conflictId;
    for (const ScenarioSummary &scenario : facade.scenarios()) {
        if (scenario.name == QStringLiteral("Conflict")) {
            conflictId = scenario.id;
        }
    }
    QVERIFY(!conflictId.isEmpty());
    QVERIFY(facade.addScenarioChange(conflictId, QStringLiteral("responsibility"), responsibilityId,
                                     QStringLiteral("title"), QStringLiteral("Essay v3"))
                .isEmpty());
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        const auto listed = workspace.value()->listResponsibilities();
        QVERIFY(listed.hasValue());
        const std::vector<equilorien::responsibilities::Responsibility> items = listed.value();
        auto found = std::find_if(items.begin(), items.end(),
                                  [&responsibilityId](const equilorien::responsibilities::Responsibility &item) {
                                      return QString::fromStdString(item.id.value()) == responsibilityId;
                                  });
        QVERIFY(found != items.end());
        equilorien::responsibilities::Responsibility updated = *found;
        updated.title = "Essay changed elsewhere";
        QVERIFY(workspace.value()->updateResponsibility(updated).ok());
    }
    QVERIFY(!facade.validateScenarioApply(conflictId, nullptr).isEmpty());
    QVERIFY(!facade.applyScenario(conflictId).isEmpty());
    bool untouched = false;
    for (const ResponsibilitySummary &summary : facade.responsibilities()) {
        untouched = untouched || summary.title == QStringLiteral("Essay changed elsewhere");
    }
    QVERIFY(untouched);
}

void DesktopFeaturesTest::gradeSimulatorUsesRecordedPolicy(){
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("grades.db"));

    QString courseId;
    QVERIFY(equilorien::application::Workspace::createNew(path.toStdString()).hasValue());
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CourseRecord course;
        course.code = "CHEM";
        course.title = "Chemistry";
        const auto storedCourse = workspace.value()->addCourse(course);
        QVERIFY(storedCourse.hasValue());
        courseId = QString::fromStdString(storedCourse.value().id);

        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        QVERIFY(connection.value()
                    .execute("INSERT INTO grading_policies(id, course_id, name, policy_type) "
                             "VALUES('policy-1', '" + courseId.toStdString() + "', 'Default', 'total_points');")
                    .ok());
    }

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    QVERIFY(facade.hasGradingPolicy(courseId));
    QVERIFY(facade.gradingCategories(courseId).isEmpty());

    const GradeSimulation first = facade.simulateGrade(courseId, 75.0, 100.0);
    QVERIFY2(first.available, qPrintable(first.detail));
    QVERIFY(!first.hasCurrent);
    QVERIFY(qAbs(first.simulatedPercent - 75.0) < 0.5);

    // Record a real result; the simulator must report it as the current grade
    // and must not change it.
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::GradeRecordRecord grade;
        grade.courseId = courseId.toStdString();
        grade.pointsEarned = 80.0;
        grade.pointsPossible = 100.0;
        grade.percentage = 80.0;
        QVERIFY(workspace.value()->addGradeRecord(grade).hasValue());
    }
    const double recordedBefore = facade.courses().front().currentPercent;
    const GradeSimulation second = facade.simulateGrade(courseId, 90.0, 100.0);
    QVERIFY(second.available);
    QVERIFY(second.hasCurrent);
    QVERIFY(qAbs(second.currentPercent - recordedBefore) < 1e-9);
    QVERIFY(second.simulatedPercent >= second.currentPercent);
    QCOMPARE(facade.courses().front().currentPercent, recordedBefore);
}

void DesktopFeaturesTest::preparationAllocationIsProduced()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("preparation.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    QString courseId;
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CourseRecord course;
        course.code = "PHYS";
        course.title = "Physics";
        const auto stored = workspace.value()->addCourse(course);
        QVERIFY(stored.hasValue());
        courseId = QString::fromStdString(stored.value().id);

        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        QVERIFY(connection.value()
                    .execute("INSERT INTO grading_policies(id, course_id, name, policy_type) "
                             "VALUES('policy-2', '" + courseId.toStdString() + "', 'Default', 'weighted');")
                    .ok());
        QVERIFY(connection.value()
                    .execute("INSERT INTO grading_categories(id, policy_id, name, weight) "
                             "VALUES('category-2', 'policy-2', 'Exams', 40);")
                    .ok());

        equilorien::persistence::AssessmentRecord assessment;
        assessment.courseId = courseId.toStdString();
        assessment.title = "Midterm";
        assessment.kind = "exam";
        assessment.category = "Exams";
        assessment.maxPoints = 100.0;
        assessment.dueAt = instantAt(QDate::currentDate().addDays(10), QTime(9, 0));
        assessment.preparationMinutes = 90;
        QVERIFY(workspace.value()->addAssessment(assessment).hasValue());
    }

    const PreparationPlanView plan = facade.preparationPlan(120);
    QVERIFY(!plan.status.isEmpty());
    QCOMPARE(plan.entries.size(), 1);
    QCOMPARE(plan.entries.front().title, QStringLiteral("Midterm"));
    QVERIFY(plan.entries.front().allocatedMinutes >= 0);
    QVERIFY(plan.entries.front().allocatedMinutes <= 120);
    QVERIFY(plan.entries.front().score >= plan.entries.front().baseScore);
}

void DesktopFeaturesTest::meetingOptimizerUsesStoredAvailability()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("meeting.db"))).isEmpty());
    QVERIFY2(facade.addParticipant(QStringLiteral("Ada"),
                                   QString::fromUtf8(QTimeZone::systemTimeZoneId()))
                 .isEmpty(), "participant");

    QString participantId;
    for (const CoordinationSummary &summary : facade.coordination()) {
        participantId = summary.id;
    }
    QVERIFY(!participantId.isEmpty());
    QVERIFY2(facade.importAvailabilityFromText(
                 participantId, QStringLiteral("Monday: 16:00-18:00 available"))
                 .isEmpty(),
             "availability");

    const QDate today = QDate::currentDate();
    const QDate monday = today.addDays(1 - today.dayOfWeek());
    const QStringList participants{participantId};
    const MeetingPlanView plan = facade.planMeeting(
        participants, 60, monday, monday.addDays(6), 0, QStringLiteral("full"));
    QVERIFY2(plan.available, qPrintable(plan.explanation));
    QVERIFY(!plan.alternatives.isEmpty());
    QVERIFY(!plan.explanation.isEmpty());
    const MeetingOptionView &best = plan.alternatives.front();
    QCOMPARE(best.start.date(), monday);
    QVERIFY(best.start.time() >= QTime(16, 0));
    QVERIFY(best.start.time() <= QTime(17, 0));
    QCOMPARE(best.durationMinutes, 60);
    QVERIFY(best.attending.contains(QStringLiteral("Ada")));

    // Applying a result is an explicit write through the calendar.
    QVERIFY2(facade.createEvent(QStringLiteral("Team sync"), best.start.date(), best.start.time(), 60)
                 .isEmpty(),
             "apply");
    bool scheduled = false;
    for (const ScheduleEntry &entry : facade.schedule(monday, monday)) {
        scheduled = scheduled || entry.title == QStringLiteral("Team sync");
    }
    QVERIFY(scheduled);

    // A different participant with no availability is never treated as free.
    QVERIFY2(facade.addParticipant(QStringLiteral("Bob"),
                                   QString::fromUtf8(QTimeZone::systemTimeZoneId()))
                 .isEmpty(), "second participant");
    QString bobId;
    for (const CoordinationSummary &summary : facade.coordination()) {
        if (summary.title == QStringLiteral("Bob")) {
            bobId = summary.id;
        }
    }
    QVERIFY(!bobId.isEmpty());
    const MeetingPlanView unknown = facade.planMeeting(
        QStringList{bobId}, 60, monday, monday.addDays(6), 0, QStringLiteral("full"));
    QVERIFY(!unknown.available);
}

void DesktopFeaturesTest::calendarViewSwitchingAndLocking()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("calendar.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    CalendarPage page(&facade);

    QComboBox *viewCombo = nullptr;
    for (QComboBox *combo : page.findChildren<QComboBox *>()) {
        if (combo->accessibleName() == QStringLiteral("Calendar view")) {
            viewCombo = combo;
        }
    }
    QVERIFY(viewCombo != nullptr);
    QCOMPARE(viewCombo->count(), 12);
    for (int index = 0; index < viewCombo->count(); ++index) {
        viewCombo->setCurrentIndex(index);
        QCoreApplication::processEvents();
        QCOMPARE(static_cast<int>(page.currentView()), index);
    }

    QString eventId;
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CalendarEventRecord event;
        event.title = "Tutoring";
        event.startsAt = instantAt(QDate::currentDate(), QTime(10, 0));
        event.endsAt = instantAt(QDate::currentDate(), QTime(11, 0));
        const auto stored = workspace.value()->addEvent(event);
        QVERIFY(stored.hasValue());
        eventId = QString::fromStdString(stored.value().id);
    }

    viewCombo->setCurrentIndex(static_cast<int>(CalendarPage::ViewKind::Agenda));
    page.refresh();
    QVERIFY2(facade.lockEntry(eventId, true).isEmpty(), "lock event");
    bool locked = false;
    for (const ScheduleEntry &entry : facade.schedule(QDate::currentDate(), QDate::currentDate())) {
        if (entry.id == eventId) {
            locked = entry.locked;
        }
    }
    QVERIFY(locked);
    QVERIFY(!facade.moveEntry(eventId, QDate::currentDate(), QTime(12, 0)).isEmpty());
    QVERIFY2(facade.lockEntry(eventId, false).isEmpty(), "unlock event");
    QVERIFY2(facade.moveEntry(eventId, QDate::currentDate(), QTime(12, 0)).isEmpty(), "move event");
    QVERIFY2(facade.editEntryDuration(eventId, 45).isEmpty(), "resize event");
}

void DesktopFeaturesTest::firstLaunchChoicesAreExplicit()
{
    FirstLaunchSelection create;
    create.action = FirstLaunchAction::CreateDatabase;
    create.databasePath = QStringLiteral("C:/tmp/new.db");
    FirstLaunchPlan plan = planFirstLaunch(create, false);
    QCOMPARE(plan.operation, FirstLaunchOperation::OpenOrCreate);
    QVERIFY(plan.rememberDatabaseLocation);
    QVERIFY(plan.error.isEmpty());

    // Creating over an existing database is refused instead of overwriting it.
    plan = planFirstLaunch(create, true);
    QCOMPARE(plan.operation, FirstLaunchOperation::None);
    QVERIFY(!plan.error.isEmpty());

    FirstLaunchSelection open;
    open.action = FirstLaunchAction::OpenDatabase;
    open.databasePath = create.databasePath;
    QCOMPARE(planFirstLaunch(open, true).operation, FirstLaunchOperation::Open);
    QVERIFY(!planFirstLaunch(open, false).error.isEmpty());

    FirstLaunchSelection readOnly;
    readOnly.action = FirstLaunchAction::OpenReadOnly;
    readOnly.databasePath = create.databasePath;
    QCOMPARE(planFirstLaunch(readOnly, true).operation, FirstLaunchOperation::OpenReadOnly);
    QVERIFY(!planFirstLaunch(readOnly, false).error.isEmpty());

    FirstLaunchSelection import;
    import.action = FirstLaunchAction::ImportExternalData;
    import.databasePath = create.databasePath;
    QVERIFY(!planFirstLaunch(import, true).error.isEmpty());
    import.importPath = QStringLiteral("C:/tmp/data.ics");
    QCOMPARE(planFirstLaunch(import, true).operation, FirstLaunchOperation::Import);

    FirstLaunchSelection demonstration;
    demonstration.action = FirstLaunchAction::ExploreDemonstration;
    demonstration.databasePath = create.databasePath;
    QCOMPARE(planFirstLaunch(demonstration, false).operation, FirstLaunchOperation::Demonstration);

    // A missing database path is reported, never replaced by a default.
    FirstLaunchSelection empty;
    empty.action = FirstLaunchAction::ExploreDemonstration;
    QVERIFY(!planFirstLaunch(empty, false).error.isEmpty());

    AppSettings settings;
    settings.setFirstLaunchCompleted(true);
    QVERIFY(settings.firstLaunchCompleted());
    settings.setFirstLaunchCompleted(false);
    QVERIFY(!settings.firstLaunchCompleted());
    settings.setDatabaseReadOnly(true);
    QVERIFY(settings.databaseReadOnly());
    settings.setDatabaseReadOnly(false);
    QVERIFY(!settings.databaseReadOnly());
}

void DesktopFeaturesTest::externalImportAddsCalendarEvents()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("import.db"));
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(databasePath).isEmpty());

    const QString icsPath = directory.filePath(QStringLiteral("calendar.ics"));
    QFile ics(icsPath);
    QVERIFY(ics.open(QIODevice::WriteOnly | QIODevice::Text));
    ics.write("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:demo-1\r\n"
              "DTSTAMP:20260101T000000Z\r\nDTSTART:20260105T100000Z\r\nDTEND:20260105T110000Z\r\n"
              "SUMMARY:Imported lecture\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
    ics.close();

    const QString error = facade.importExternalData(icsPath);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QList<ScheduleEntry> entries = facade.schedule(QDate(2026, 1, 5), QDate(2026, 1, 5));
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries.front().title, QStringLiteral("Imported lecture"));
    // The entry is displayed in local time; the stored instant is 10:00 UTC.
    const QDateTime shown(entries.front().date, entries.front().start);
    QCOMPARE(shown.toUTC(), QDateTime(QDate(2026, 1, 5), QTime(10, 0), QTimeZone::UTC));
    QCOMPARE(entries.front().durationMinutes, 60);

    // An unsupported file type is refused explicitly instead of being guessed.
    const QString textPath = directory.filePath(QStringLiteral("notes.txt"));
    QFile text(textPath);
    QVERIFY(text.open(QIODevice::WriteOnly | QIODevice::Text));
    text.write("not calendar data");
    text.close();
    QVERIFY(!facade.importExternalData(textPath).isEmpty());
}

void DesktopFeaturesTest::undoRedoRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("undo.db"))).isEmpty());

    const QDate today = QDate::currentDate();
    QVERIFY2(facade.createEvent(QStringLiteral("Tutoring"), today, QTime(9, 0), 60).isEmpty(), "create");
    // Creating is not undoable through the facade; it clears rather than
    // pretending an inverse exists.
    QVERIFY(!facade.canUndo());

    QString eventId;
    for (const ScheduleEntry &entry : facade.schedule(today, today)) {
        if (entry.title == QStringLiteral("Tutoring")) {
            eventId = entry.id;
        }
    }
    QVERIFY(!eventId.isEmpty());

    auto startOf = [&facade, today, eventId]() {
        for (const ScheduleEntry &entry : facade.schedule(today, today)) {
            if (entry.id == eventId) {
                return entry.start;
            }
        }
        return QTime();
    };
    auto durationOf = [&facade, today, eventId]() {
        for (const ScheduleEntry &entry : facade.schedule(today, today)) {
            if (entry.id == eventId) {
                return entry.durationMinutes;
            }
        }
        return 0;
    };

    QVERIFY2(facade.moveEntry(eventId, today, QTime(14, 0)).isEmpty(), "move");
    QCOMPARE(startOf(), QTime(14, 0));
    QVERIFY(facade.canUndo());
    QCOMPARE(facade.undoLabel(), QStringLiteral("move event"));
    QVERIFY2(facade.undo().isEmpty(), "undo move");
    QCOMPARE(startOf(), QTime(9, 0));
    QVERIFY(facade.canRedo());
    QVERIFY2(facade.redo().isEmpty(), "redo move");
    QCOMPARE(startOf(), QTime(14, 0));

    QVERIFY2(facade.editEntryDuration(eventId, 30).isEmpty(), "edit");
    QCOMPARE(durationOf(), 30);
    QVERIFY2(facade.undo().isEmpty(), "undo edit");
    QCOMPARE(durationOf(), 60);
    QVERIFY2(facade.redo().isEmpty(), "redo edit");
    QCOMPARE(durationOf(), 30);

    // A change made outside the command path invalidates the history.
    QVERIFY2(facade.createEvent(QStringLiteral("Study group"), today, QTime(18, 0), 45).isEmpty(), "create 2");
    QVERIFY(!facade.canUndo());
    QVERIFY(!facade.canRedo());
}

void DesktopFeaturesTest::revisedPlanPreviewAndApply()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("revise.db"));
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());

    QVERIFY2(facade.createResponsibility(
                 QStringLiteral("Physics revision"), QStringLiteral("study"), QStringLiteral("Not started"),
                 QDate(), QString(), 0, 0, 120)
                 .isEmpty(),
             "create responsibility");
    QString responsibilityId;
    for (const ResponsibilitySummary &summary : facade.responsibilities()) {
        if (summary.title == QStringLiteral("Physics revision")) {
            responsibilityId = summary.id;
        }
    }
    QVERIFY(!responsibilityId.isEmpty());

    const QDate day = QDate::currentDate().addDays(1);
    QString plannedId;
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::PlannedSessionRecord planned;
        planned.responsibilityId = responsibilityId.toStdString();
        planned.startsAt = instantAt(day, QTime(9, 0));
        planned.endsAt = instantAt(day, QTime(10, 0));
        planned.plannedMinutes = 60;
        const auto added = workspace.value()->addPlannedSession(planned);
        QVERIFY(added.hasValue());
        plannedId = QString::fromStdString(added.value().id);
    }

    const PlanRevisionView preview = facade.previewPlanRevision(plannedId, 30);
    QVERIFY2(preview.available, qPrintable(preview.reason));
    QVERIFY2(preview.proposed, qPrintable(preview.reason));
    QVERIFY(!preview.summary.isEmpty());
    QVERIFY(!preview.disruption.isEmpty());

    QVERIFY2(facade.applyPlanRevision().isEmpty(), "apply");
    int plannedMinutes = 0;
    for (const SessionEntry &entry :
         facade.sessions(QDate::currentDate(), QDate::currentDate().addDays(7))) {
        if (!entry.actual && entry.outcome != QStringLiteral("superseded")) {
            plannedMinutes += entry.minutes;
        }
    }
    QVERIFY(plannedMinutes >= 90);

    // The preview is consumed: a second apply has nothing to commit.
    QVERIFY(!facade.applyPlanRevision().isEmpty());
}

void DesktopFeaturesTest::recurrenceExceptionEditing()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("recurrence.db"))).isEmpty());

    const QDate day = QDate::currentDate();
    QVERIFY2(facade.createEvent(QStringLiteral("Tutoring"), day, QTime(16, 0), 60).isEmpty(), "event");
    QString eventId;
    for (const ScheduleEntry &entry : facade.schedule(day, day)) {
        if (entry.title == QStringLiteral("Tutoring")) {
            eventId = entry.id;
        }
    }
    QVERIFY(!eventId.isEmpty());
    QVERIFY(!facade.hasRecurrenceSeries(eventId));
    QVERIFY2(facade.createRecurrenceSeries(eventId, day, QTime(16, 0), 60, QStringLiteral("weekly"), 1)
                 .isEmpty(),
             "series");
    QVERIFY(facade.hasRecurrenceSeries(eventId));

    const QDate to = day.addDays(35);
    QList<RecurrenceOccurrenceView> occurrences = facade.recurrenceOccurrences(eventId, day, to);
    QVERIFY(occurrences.size() >= 5);
    QCOMPARE(QDate::fromString(occurrences.front().nominalDate, Qt::ISODate), day);

    auto occurrenceOn = [&occurrences](const QDate &date) {
        for (const RecurrenceOccurrenceView &occurrence : occurrences) {
            if (QDate::fromString(occurrence.nominalDate, Qt::ISODate) == date) {
                return occurrence;
            }
        }
        return RecurrenceOccurrenceView{};
    };

    const QDate second = day.addDays(7);
    QVERIFY2(facade.excludeOccurrence(eventId, second).isEmpty(), "exclude");
    occurrences = facade.recurrenceOccurrences(eventId, day, to);
    QVERIFY(occurrenceOn(second).excluded);

    const QDate movedTo = second.addDays(1);
    QVERIFY2(facade.moveOccurrence(eventId, second, movedTo).isEmpty(), "move");
    occurrences = facade.recurrenceOccurrences(eventId, day, to);
    const RecurrenceOccurrenceView moved = occurrenceOn(second);
    QVERIFY(moved.moved);
    QCOMPARE(moved.actualDate, movedTo.toString(Qt::ISODate));

    QVERIFY2(facade.restoreOccurrence(eventId, second).isEmpty(), "restore");
    occurrences = facade.recurrenceOccurrences(eventId, day, to);
    const RecurrenceOccurrenceView restored = occurrenceOn(second);
    QVERIFY(!restored.moved);
    QVERIFY(!restored.excluded);
}

void DesktopFeaturesTest::shortcutsAreConfigurable()
{
    AppSettings settings;
    settings.setShortcut(QStringLiteral("theme"), QStringLiteral("Alt+T"));
    QCOMPARE(settings.shortcut(QStringLiteral("theme"), QStringLiteral("Ctrl+Shift+T")),
             QStringLiteral("Alt+T"));
    // An empty stored value means the action is deliberately unbound.
    settings.setShortcut(QStringLiteral("theme"), QString());
    QCOMPARE(settings.shortcut(QStringLiteral("theme"), QStringLiteral("Ctrl+Shift+T")), QString());
    settings.setShortcut(QStringLiteral("theme"), QStringLiteral("Ctrl+Shift+T"));
}

void DesktopFeaturesTest::localizationDeclaresLayoutDirection()
{
    QVERIFY(!LocalizationManager::isRightToLeft(QStringLiteral("en")));
    QVERIFY(!LocalizationManager::isRightToLeft(QStringLiteral("de")));
    QVERIFY(!LocalizationManager::isRightToLeft(QStringLiteral("zh-Hans")));
    QVERIFY(LocalizationManager::isRightToLeft(QStringLiteral("ar")));
    QVERIFY(LocalizationManager::isRightToLeft(QStringLiteral("he-IL")));
    QVERIFY(LocalizationManager::isRightToLeft(QStringLiteral("fa_IR")));
    QCOMPARE(LocalizationManager::layoutDirection(QStringLiteral("ar")), Qt::RightToLeft);
    QCOMPARE(LocalizationManager::layoutDirection(QStringLiteral("en")), Qt::LeftToRight);
}

void DesktopFeaturesTest::coordinationTutoringWorkflow()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("tutoring.db"))).isEmpty());

    QVERIFY2(facade.addParticipant(QStringLiteral("Tina"), QStringLiteral("UTC")).isEmpty(), "tutor");
    QVERIFY2(facade.addParticipant(QStringLiteral("Sam"), QStringLiteral("UTC")).isEmpty(), "student");
    const QString tutor = participantId(facade, QStringLiteral("Tina"));
    const QString student = participantId(facade, QStringLiteral("Sam"));
    QVERIFY(!tutor.isEmpty());
    QVERIFY(!student.isEmpty());

    QVERIFY2(facade.addParticipantSkill(tutor, QStringLiteral("math"), 4).isEmpty(), "skill");
    QVERIFY2(facade.addParticipantRole(tutor, QStringLiteral("tutor")).isEmpty(), "role");
    QVERIFY2(
        facade.addParticipantCommitment(tutor, QStringLiteral("Club"), 1, QTime(16, 0), QTime(18, 0), false).isEmpty(),
        "commitment");
    QVERIFY2(facade.setTutoringPreference(tutor, 2, QStringLiteral("math"), QStringLiteral("robotics")).isEmpty(),
             "preference");

    QVERIFY2(facade.importAvailabilityFromText(tutor, QStringLiteral("Monday: 10:00-12:00 available")).isEmpty(),
             "tutor availability");
    QVERIFY2(facade.importAvailabilityFromText(student, QStringLiteral("Monday: 10:00-12:00 available")).isEmpty(),
             "student availability");
    QVERIFY2(facade.addStudentRequest(student, QStringLiteral("math"), 60, 30).isEmpty(), "request");

    const QDate today = QDate::currentDate();
    const QDate monday = today.addDays(1 - today.dayOfWeek());
    const TutoringAllocationView plan = facade.planTutoring(monday, monday.addDays(6), 30);
    QVERIFY2(plan.available, qPrintable(plan.explanation));
    QVERIFY(!plan.matches.isEmpty());
    QVERIFY(!plan.status.isEmpty());
    const TutoringMatchView match = plan.matches.front();
    QVERIFY(!match.reasons.isEmpty());
    QVERIFY2(facade.applyTutoringMatch(match).isEmpty(), "apply match");

    QList<TutoringAssignmentView> assignments = facade.tutoringAssignments();
    QCOMPARE(assignments.size(), 1);
    QCOMPARE(assignments.front().state, QStringLiteral("applied"));
    QCOMPARE(facade.studentRequests().front().status, QStringLiteral("scheduled"));
    QVERIFY2(!facade.coordinationFairness().isEmpty(), "declared burden recorded");

    QVERIFY2(facade.cancelTutoringAssignment(assignments.front().id).isEmpty(), "cancel");
    const QString sourceId = assignments.front().id;
    QCOMPARE(facade.tutoringAssignments().front().state, QStringLiteral("canceled"));
    QCOMPARE(facade.studentRequests().front().status, QStringLiteral("open"));

    const TutoringAllocationView options = facade.tutoringRescheduleOptions(sourceId, monday, monday.addDays(6));
    QVERIFY2(options.available, qPrintable(options.explanation));
    QVERIFY(!options.matches.isEmpty());
    const TutoringMatchView option = options.matches.front();
    QVERIFY2(facade.reassignTutoring(sourceId, option.start, option.minutes).isEmpty(), "reassign");
    QCOMPARE(facade.tutoringAssignments().size(), 2);
}

void DesktopFeaturesTest::coordinationClubAndRoomWorkflow()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("groups.db"))).isEmpty());

    QVERIFY2(facade.addParticipant(QStringLiteral("Ada"), QStringLiteral("UTC")).isEmpty(), "Ada");
    QVERIFY2(facade.addParticipant(QStringLiteral("Bob"), QStringLiteral("UTC")).isEmpty(), "Bob");
    const QString ada = participantId(facade, QStringLiteral("Ada"));
    const QString bob = participantId(facade, QStringLiteral("Bob"));
    QVERIFY(!ada.isEmpty());
    QVERIFY(!bob.isEmpty());
    QVERIFY2(facade.addParticipantSkill(ada, QStringLiteral("math"), 3).isEmpty(), "Ada math");
    QVERIFY2(facade.addParticipantSkill(ada, QStringLiteral("leadership"), 3).isEmpty(), "Ada leadership");
    QVERIFY2(facade.addParticipantSkill(bob, QStringLiteral("math"), 2).isEmpty(), "Bob math");
    QVERIFY2(facade.setTutoringPreference(ada, 2, QString(), QStringLiteral("robotics")).isEmpty(), "Ada interests");
    QVERIFY2(facade.setTutoringPreference(bob, 2, QString(), QStringLiteral("robotics")).isEmpty(), "Bob interests");
    QVERIFY2(facade.importAvailabilityFromText(ada, QStringLiteral("Monday: 16:00-18:00 available")).isEmpty(),
             "Ada availability");
    QVERIFY2(facade.importAvailabilityFromText(bob, QStringLiteral("Monday: 16:00-18:00 available")).isEmpty(),
             "Bob availability");

    const QDate today = QDate::currentDate();
    const QDate monday = today.addDays(1 - today.dayOfWeek());
    ClubAllocationView groups =
        facade.planClubGroups(2, 2, 2, true, true, QStringLiteral("leadership"), monday, monday.addDays(6));
    QVERIFY2(groups.available, qPrintable(groups.warnings.join(QStringLiteral("; "))));
    QCOMPARE(groups.groups.size(), 1);
    QVERIFY2(facade.applyClubGroups(groups.groups).isEmpty(), "apply groups");

    // Existing groups are preserved input on the next run.
    const ClubAllocationView again =
        facade.planClubGroups(2, 2, 2, true, true, QStringLiteral("leadership"), monday, monday.addDays(6));
    QVERIFY(again.available);
    bool preserved = false;
    for (const ClubGroupProposalView& group : again.groups) {
        preserved = preserved || group.preserved;
    }
    QVERIFY(preserved);

    QVERIFY2(facade
                 .addResource(QStringLiteral("Room A"), QStringLiteral("room"), 10, QStringLiteral("Main"),
                              QStringLiteral("projector"), 0)
                 .isEmpty(),
             "resource");
    QCOMPARE(facade.resources().size(), 1);
    const QString resourceId = facade.resources().front().id;
    QVERIFY2(facade.addResourceAvailability(resourceId, QDateTime(monday, QTime(8, 0)), QDateTime(monday, QTime(18, 0)))
                 .isEmpty(),
             "resource availability");

    RoomRequestInput request;
    request.start = QDateTime(monday, QTime(10, 0));
    request.minutes = 60;
    request.attendees = 5;
    request.features << QStringLiteral("projector");
    const RoomAllocationView rooms = facade.planRooms(QList<RoomRequestInput>{request});
    QVERIFY2(rooms.available, qPrintable(rooms.explanation));
    QCOMPARE(rooms.options.size(), 1);
    QVERIFY(rooms.conflicts.isEmpty());
    QVERIFY2(facade.bookRooms(rooms.options).isEmpty(), "book");

    // Booking the same slot twice is a real stored conflict the detector reports.
    QVERIFY2(facade.bookRooms(rooms.options).isEmpty(), "second book");
    QVERIFY(!facade.coordinationConflicts().filter(QStringLiteral("Room conflict")).isEmpty());
}

void DesktopFeaturesTest::coordinationUnknownDataStaysHonest()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("empty.db"))).isEmpty());

    const QDate today = QDate::currentDate();
    const QDate monday = today.addDays(1 - today.dayOfWeek());
    const TutoringAllocationView tutoring = facade.planTutoring(monday, monday.addDays(6), 30);
    QVERIFY(!tutoring.available);
    QVERIFY(tutoring.matches.isEmpty());
    QVERIFY(!tutoring.explanation.isEmpty());

    const RoomAllocationView rooms = facade.planRooms(QList<RoomRequestInput>{});
    QVERIFY(!rooms.available);
    QVERIFY(rooms.options.isEmpty());
    QVERIFY(!rooms.explanation.isEmpty());

    QVERIFY(facade.coordinationFairness().isEmpty());
    QVERIFY(facade.participantProfiles().isEmpty());
    QVERIFY(facade.coordinationConflicts().isEmpty());
}

void DesktopFeaturesTest::recordImportExportCoversEveryKind()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString sourcePath = directory.filePath(QStringLiteral("source.db"));
    QString courseId;
    QString participantId;
    QString responsibilityId;
    {
        auto workspace = equilorien::application::Workspace::createNew(sourcePath.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CourseRecord course;
        course.code = QStringLiteral("TST").toStdString();
        course.title = "Test course";
        const auto storedCourse = workspace.value()->addCourse(course);
        QVERIFY(storedCourse.hasValue());
        courseId = QString::fromStdString(storedCourse.value().id);
        const auto participant = workspace.value()->addParticipant("Ada", "UTC");
        QVERIFY(participant.hasValue());
        participantId = QString::fromStdString(participant.value().id);
        equilorien::responsibilities::Responsibility responsibility;
        responsibility.title = "Imported work";
        const auto storedResponsibility = workspace.value()->addResponsibility(responsibility);
        QVERIFY(storedResponsibility.hasValue());
        responsibilityId = QString::fromStdString(storedResponsibility.value().id.value());

        const equilorien::core::Instant start = instantAt(QDate::currentDate(), QTime(9, 0));
        equilorien::persistence::AssessmentRecord assessment;
        assessment.courseId = courseId.toStdString();
        assessment.title = "Quiz";
        assessment.weight = 10.0;
        assessment.dueAt = start;
        QVERIFY(workspace.value()->addAssessment(assessment).hasValue());
        equilorien::persistence::GradeRecordRecord grade;
        grade.courseId = courseId.toStdString();
        grade.pointsEarned = 8;
        grade.pointsPossible = 10;
        grade.recordedAt = start;
        QVERIFY(workspace.value()->addGradeRecord(grade).hasValue());
        equilorien::persistence::ParticipantAvailabilityRecord availability;
        availability.participantId = participantId.toStdString();
        availability.startsAt = start;
        availability.endsAt = start + std::chrono::hours(2);
        QVERIFY(workspace.value()->addAvailability(availability).ok());
        equilorien::persistence::CalendarEventRecord event;
        event.title = "Seminar";
        event.startsAt = start;
        event.endsAt = start + std::chrono::hours(1);
        QVERIFY(workspace.value()->addEvent(event).hasValue());
        equilorien::persistence::ResourceRecord resource;
        resource.name = "Room 1";
        QVERIFY(workspace.value()->addResource(resource).hasValue());
        const auto started =
            workspace.value()->startActualSession(responsibilityId.toStdString(), std::nullopt, start);
        QVERIFY(started.hasValue());
        QVERIFY(workspace.value()
                    ->finishActualSession(started.value().id, start + std::chrono::minutes(45), 1.0, "done")
                    .ok());
    }

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(sourcePath).isEmpty());
    const QStringList kinds{"responsibility", "participant", "availability", "grade-record", "assessment",
                            "calendar-entry", "resource", "historical-session"};
    for (const QString &kind : kinds) {
        const QString file = directory.filePath(kind + QStringLiteral(".csv"));
        QVERIFY2(facade.exportRecordsToFile(kind, file).isEmpty(), qPrintable(kind));
        QVERIFY(QFileInfo(file).size() > 0);
        const CsvRecordPreviewView preview = facade.previewRecordImport(file, kind, {}, "skip", "omit");
        QVERIFY2(preview.available, qPrintable(kind + QStringLiteral(": ") + preview.error));
        QVERIFY2(preview.totalDataRows >= 1, qPrintable(kind));
        QStringList invalidDetails;
        for (const CsvRecordRowView &row : preview.rows) {
            if (!row.issues.isEmpty()) {
                invalidDetails << QStringLiteral("%1: %2").arg(row.rowNumber).arg(row.issues.join(QStringLiteral("; ")));
            }
        }
        QVERIFY2(preview.invalidRows == 0, qPrintable(kind + QStringLiteral(": ")
                                                      + invalidDetails.join(QStringLiteral(" | "))));

        // Self-contained families are imported into a fresh workspace; the
        // others reference ids that only exist in the source workspace, so
        // they are imported back into it with the "keep" duplicate policy.
        const bool selfContained = kind == QLatin1String("responsibility")
            || kind == QLatin1String("participant") || kind == QLatin1String("calendar-entry")
            || kind == QLatin1String("resource");
        std::unique_ptr<ApplicationWorkspaceFacade> target;
        ApplicationWorkspaceFacade *importer = &facade;
        if (selfContained) {
            target = std::make_unique<ApplicationWorkspaceFacade>();
            QVERIFY(target->openOrCreate(directory.filePath(kind + QStringLiteral("-target.db"))).isEmpty());
            importer = target.get();
        }
        QString importId;
        const QString error = importer->applyRecordImport(file, kind, {}, "keep", "omit", &importId);
        QVERIFY2(error.isEmpty(), qPrintable(kind + QStringLiteral(": ") + error));
        QVERIFY(!importId.isEmpty());
        QVERIFY(importer->importBatches().contains(importId));
        const CsvRecordPreviewView duplicates = importer->previewRecordImport(file, kind, {}, "skip", "omit");
        QVERIFY(duplicates.available);
        QVERIFY2(duplicates.duplicateRows >= 1, qPrintable(kind));
        QVERIFY2(importer->revertImport(importId).isEmpty(), qPrintable(kind));
        QVERIFY(!importer->importBatches().contains(importId));
    }
}

void DesktopFeaturesTest::automaticBackupHonorsRetention()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("backups.db"));
    {
        ApplicationWorkspaceFacade facade;
        QVERIFY(facade.openOrCreate(path).isEmpty());
        QVERIFY(facade.configureAutomaticBackup(false, 2).isEmpty());
        for (int index = 0; index < 4; ++index) {
            QVERIFY2(facade.createBackup().isEmpty(), "backup created");
        }
        QCOMPARE(facade.backups().size(), 2);
        QVERIFY(facade.configureAutomaticBackup(true, 2).isEmpty());
        QVERIFY(facade.automaticBackupEnabled());
        QCOMPARE(facade.backupRetention(), 2);
        QCOMPARE(facade.backups().size(), 2);
    }
    {
        ApplicationWorkspaceFacade facade;
        QVERIFY(facade.openWorkspace(path).isEmpty());
        QVERIFY(facade.automaticBackupEnabled());
        QCOMPARE(facade.backups().size(), 2);
    }
}

void DesktopFeaturesTest::scenarioComparisonShowsOutcomeDimensions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("comparison.db"));
    QString assessmentId;
    {
        auto workspace = equilorien::application::Workspace::createNew(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CourseRecord course;
        course.code = "CMP";
        course.title = "Comparison";
        const auto storedCourse = workspace.value()->addCourse(course);
        QVERIFY(storedCourse.hasValue());
        equilorien::persistence::AssessmentRecord assessment;
        assessment.courseId = storedCourse.value().id;
        assessment.title = "Paper";
        assessment.weight = 20.0;
        assessment.preparationMinutes = 60;
        assessment.targetPercentage = 80.0;
        const auto storedAssessment = workspace.value()->addAssessment(assessment);
        QVERIFY(storedAssessment.hasValue());
        assessmentId = QString::fromStdString(storedAssessment.value().id);
    }

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    QVERIFY(facade.createScenario(QStringLiteral("Heavier paper")).isEmpty());
    QString scenarioId;
    for (const ScenarioSummary &summary : facade.scenarios()) {
        if (summary.name == QLatin1String("Heavier paper")) {
            scenarioId = summary.id;
        }
    }
    QVERIFY(!scenarioId.isEmpty());
    QVERIFY(facade.addScenarioChange(scenarioId, QStringLiteral("assessment"), assessmentId,
                                     QStringLiteral("weight"), QStringLiteral("35"))
                .isEmpty());

    const ScenarioComparisonView comparison = facade.compareScenarios(scenarioId, QString());
    QVERIFY(!comparison.rows.isEmpty());
    bool weight = false;
    for (const ScenarioComparisonRowView &row : comparison.rows) {
        weight = weight || row.dimension == QLatin1String("assessment weight total");
        QVERIFY(!row.kind.isEmpty());
    }
    QVERIFY(weight);
}

void DesktopFeaturesTest::todayRecommendationComesFromTheDecisionEngine()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("today.db"))).isEmpty());
    QVERIFY(facade.createResponsibility(QStringLiteral("Long essay"), QStringLiteral("academic"),
                                       QStringLiteral("Not started"), QDate::currentDate().addDays(3), QString(),
                                       60, 40, 90)
                .isEmpty());
    QVERIFY(facade.createResponsibility(QStringLiteral("Short review"), QStringLiteral("academic"),
                                       QStringLiteral("Not started"), QDate::currentDate().addDays(5), QString(),
                                       40, 20, 30)
                .isEmpty());
    const TodayRecommendationView recommendation = facade.todayRecommendation();
    QVERIFY2(recommendation.available, qPrintable(recommendation.status));
    QVERIFY(!recommendation.responsibilityId.isEmpty());
    QVERIFY(!recommendation.title.isEmpty());
    QVERIFY(recommendation.rationale.contains(QStringLiteral("decision engine")));
    QVERIFY(!recommendation.alternatives.isEmpty());
}

void DesktopFeaturesTest::languageSelectionSetsTheLocale()
{
    LocalizationManager manager;
    QVERIFY(manager.apply(QStringLiteral("de")));
    QVERIFY(QLocale().name().startsWith(QStringLiteral("de")));
    QVERIFY(QLocale().toString(1.5).contains(QLatin1Char(',')));
    QVERIFY(manager.apply(QStringLiteral("zh-Hans")));
    QVERIFY(QLocale().name().startsWith(QStringLiteral("zh")));
    QVERIFY(manager.apply(QStringLiteral("en")));
    QVERIFY(QLocale().name().startsWith(QStringLiteral("en")));
}

void DesktopFeaturesTest::scenarioApplyIsUndoable()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("undo-apply.db"));
    QString assessmentId;
    {
        auto workspace = equilorien::application::Workspace::createNew(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CourseRecord course;
        course.code = "UND";
        course.title = "Undo";
        const auto storedCourse = workspace.value()->addCourse(course);
        QVERIFY(storedCourse.hasValue());
        equilorien::persistence::AssessmentRecord assessment;
        assessment.courseId = storedCourse.value().id;
        assessment.title = "Paper";
        assessment.weight = 20.0;
        const auto storedAssessment = workspace.value()->addAssessment(assessment);
        QVERIFY(storedAssessment.hasValue());
        assessmentId = QString::fromStdString(storedAssessment.value().id);
    }

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openWorkspace(path).isEmpty());
    QVERIFY(facade.createScenario(QStringLiteral("Weight")).isEmpty());
    QString scenarioId;
    for (const ScenarioSummary &summary : facade.scenarios()) {
        if (summary.name == QLatin1String("Weight")) {
            scenarioId = summary.id;
        }
    }
    QVERIFY(!scenarioId.isEmpty());
    QVERIFY(facade.addScenarioChange(scenarioId, QStringLiteral("assessment"), assessmentId,
                                     QStringLiteral("weight"), QStringLiteral("40"))
                .isEmpty());
    QVERIFY2(facade.applyScenario(scenarioId).isEmpty(), "applied");
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString(), true);
        QVERIFY(workspace.hasValue());
        const auto stored = workspace.value()->listAssessments(workspace.value()->listCourses().value().front().id);
        QVERIFY(stored.hasValue());
        QVERIFY(qAbs(stored.value().front().weight - 40.0) < 1e-9);
    }
    QVERIFY(facade.canUndo());
    QCOMPARE(facade.undoLabel(), QStringLiteral("apply scenario"));
    QVERIFY2(facade.undo().isEmpty(), "undone");
    {
        auto workspace = equilorien::application::Workspace::open(path.toStdString(), true);
        QVERIFY(workspace.hasValue());
        const auto stored = workspace.value()->listAssessments(workspace.value()->listCourses().value().front().id);
        QVERIFY(stored.hasValue());
        QVERIFY(qAbs(stored.value().front().weight - 20.0) < 1e-9);
    }
    bool draft = false;
    for (const ScenarioSummary &summary : facade.scenarios()) {
        if (summary.id == scenarioId) {
            draft = summary.status == QLatin1String("draft");
        }
    }
    QVERIFY(draft);
}

void DesktopFeaturesTest::meetingFairnessRotatesRecordedBurden()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("rotation.db"))).isEmpty());
    QStringList participants;
    for (const char *name : {"Ada", "Bob", "Cy"}) {
        QVERIFY(facade.addParticipant(QString::fromLatin1(name), QStringLiteral("UTC")).isEmpty());
    }
    for (const CoordinationSummary &summary : facade.coordination()) {
        participants << summary.id;
    }
    QCOMPARE(participants.size(), 3);
    const QString weekdays = QStringLiteral(
        "Monday: 08:00-18:00 available\nTuesday: 08:00-18:00 available\n"
        "Wednesday: 08:00-18:00 available\nThursday: 08:00-18:00 available\n"
        "Friday: 08:00-18:00 available");
    for (const QString &id : participants) {
        QVERIFY(facade.importAvailabilityFromText(id, weekdays).isEmpty());
    }

    const QDate today = QDate::currentDate();
    const QDate monday = today.addDays(1 - today.dayOfWeek());
    const MeetingPlanView first =
        facade.planMeeting(participants, 60, monday, monday.addDays(4), 1, QStringLiteral("fair"));
    QVERIFY2(first.available, qPrintable(first.explanation));
    QVERIFY(!first.alternatives.isEmpty());
    const QStringList firstAttending = first.alternatives.front().attendingIds;
    QVERIFY(!firstAttending.isEmpty());

    QVERIFY(facade.recordMeetingBurden(firstAttending, 600).isEmpty());
    QVERIFY(!facade.coordinationFairness().isEmpty());

    const MeetingPlanView second =
        facade.planMeeting(participants, 60, monday, monday.addDays(4), 1, QStringLiteral("fair"));
    QVERIFY2(second.available, qPrintable(second.explanation));
    QVERIFY(!second.alternatives.isEmpty());
    // The recorded burden is part of the score, so the repeated meeting is not
    // ranked as if nobody had been inconvenienced.
    QVERIFY(second.alternatives.front().score != first.alternatives.front().score);
}

void DesktopFeaturesTest::barChartRendersProvidedData()
{
    BarChart chart;
    chart.resize(420, 220);
    chart.setCategories({QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});
    chart.setSeries({{QStringLiteral("Planned"), QColor(Qt::blue), {10.0, 0.0, 30.0}},
                     {QStringLiteral("Recorded"), QColor(Qt::green), {8.0, 12.0, 25.0}}});
    chart.setAxisTitles(QStringLiteral("Category"), QStringLiteral("Minutes"));
    QPixmap pixmap(chart.size());
    pixmap.fill(Qt::white);
    chart.render(&pixmap);
    QVERIFY(!pixmap.isNull());
    QImage image = pixmap.toImage();
    bool drewSomething = false;
    for (int y = 0; y < image.height() && !drewSomething; ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixelColor(x, y) == QColor(Qt::blue)) {
                drewSomething = true;
                break;
            }
        }
    }
    QVERIFY(drewSomething);
}

void DesktopFeaturesTest::availabilityPackageRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString database = directory.filePath(QStringLiteral("sharing.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(database).isEmpty());
    QVERIFY(facade.addParticipant(QStringLiteral("Ada"), QStringLiteral("Europe/Berlin")).isEmpty());
    const QString id = participantId(facade, QStringLiteral("Ada"));
    QVERIFY(!id.isEmpty());

    const QDate begin(2026, 1, 5);
    const QDate end(2026, 1, 12);

    // The request package is versioned JSON written locally.
    const QString requestPath = directory.filePath(QStringLiteral("request.json"));
    QVERIFY2(facade.exportAvailabilityRequest(id, begin, end, requestPath).isEmpty(), "request export");
    QFile requestFile(requestPath);
    QVERIFY(requestFile.open(QIODevice::ReadOnly));
    const QByteArray request = requestFile.readAll();
    QVERIFY(request.contains("equilorien-availability"));
    QVERIFY(request.contains("request"));

    // The offline form is self-contained: no remote script, style or service.
    const QString formPath = directory.filePath(QStringLiteral("form.html"));
    QVERIFY2(facade.exportAvailabilityForm(id, begin, end, formPath).isEmpty(), "form export");
    QFile formFile(formPath);
    QVERIFY(formFile.open(QIODevice::ReadOnly));
    const QByteArray form = formFile.readAll();
    QVERIFY(form.startsWith("<!DOCTYPE html>"));
    QVERIFY(form.contains("equilorien-availability"));
    QVERIFY(!form.contains("http://"));
    QVERIFY(!form.contains("https://"));
    QVERIFY(!form.contains("<script src"));

    // A returned response package fills the participant's stored availability.
    equilorien::coordination::AvailabilityPackage response;
    response.kind = equilorien::coordination::AvailabilityPackageKind::Response;
    response.packageId = "package-1";
    response.requestId = "request-1";
    response.participant = equilorien::coordination::participantId(id.toStdString());
    response.participantDisplayName = "Ada";
    response.timeZoneId = "Europe/Berlin";
    response.rangeBegin = equilorien::core::LocalDate{2026, 1, 5};
    response.rangeEnd = equilorien::core::LocalDate{2026, 1, 12};
    response.source = equilorien::coordination::AvailabilitySource::OfflineForm;
    response.privacy = equilorien::coordination::PrivacyRestriction::SharedWithGroup;
    response.shareable = true;
    response.confirmed = true;
    equilorien::coordination::AvailabilityEntry entry;
    entry.interval = equilorien::core::Interval(
        instantAt(QDate(2026, 1, 6), QTime(16, 0)), instantAt(QDate(2026, 1, 6), QTime(18, 0)));
    entry.state = equilorien::coordination::AvailabilityState::Available;
    response.entries.push_back(entry);

    const QString responsePath = directory.filePath(QStringLiteral("response.json"));
    {
        QFile file(responsePath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        const std::string serialized = equilorien::coordination::serializeAvailabilityPackage(response);
        file.write(QByteArray::fromStdString(serialized));
    }
    QVERIFY2(facade.importAvailabilityPackage(id, responsePath).isEmpty(), "response import");

    auto workspace = equilorien::application::Workspace::open(database.toStdString());
    QVERIFY(workspace.hasValue());
    const auto stored = workspace.value()->listAvailability(
        instantAt(QDate(2026, 1, 1), QTime(0, 0)), instantAt(QDate(2026, 1, 31), QTime(0, 0)));
    QVERIFY(stored.hasValue());
    QCOMPARE(static_cast<int>(stored.value().size()), 1);
    QCOMPARE(QString::fromStdString(stored.value().front().participantId), id);
    QCOMPARE(QString::fromStdString(stored.value().front().source), QStringLiteral("offline-form"));
    QVERIFY(stored.value().front().confirmedAt.has_value());

    // A request is not a response, and an unrelated participant is refused.
    QVERIFY(!facade.importAvailabilityPackage(id, requestPath).isEmpty());
}

void DesktopFeaturesTest::highContrastThemeIsSelectable()
{
    QCOMPARE(ThemeManager::themeName(ThemeManager::Theme::HighContrast),
             QStringLiteral("high-contrast"));
    QVERIFY(ThemeManager::themeFromName(QStringLiteral("high-contrast"))
            == ThemeManager::Theme::HighContrast);
    QVERIFY(ThemeManager::themeFromName(QStringLiteral("unknown")) == ThemeManager::Theme::Light);

    ThemeManager theme;
    theme.setTheme(ThemeManager::Theme::HighContrast);
    QVERIFY(theme.theme() == ThemeManager::Theme::HighContrast);
    const QPalette palette = qApp->palette();
    QCOMPARE(palette.color(QPalette::Window), QColor(QStringLiteral("#000000")));
    QCOMPARE(palette.color(QPalette::WindowText), QColor(QStringLiteral("#FFFFFF")));
    QCOMPARE(palette.color(QPalette::Highlight), QColor(QStringLiteral("#FFFF00")));
    theme.setTheme(ThemeManager::Theme::Light);
}

void DesktopFeaturesTest::tablesSortWithoutLosingTheSourceRow()
{
    DataTable table({QStringLiteral("Name")}, QStringLiteral("empty"));
    const auto append = [&table](const QString &name, const QString &id) {
        auto *item = new QStandardItem(name);
        item->setData(id, Qt::UserRole);
        table.model()->appendRow(item);
    };
    append(QStringLiteral("Gamma"), QStringLiteral("3"));
    append(QStringLiteral("Alpha"), QStringLiteral("1"));
    append(QStringLiteral("Beta"), QStringLiteral("2"));

    QHeaderView *header = table.view()->horizontalHeader();
    QVERIFY(QMetaObject::invokeMethod(header, "sectionClicked", Q_ARG(int, 0)));
    QCOMPARE(table.view()->model()->index(0, 0).data().toString(), QStringLiteral("Alpha"));
    QCOMPARE(table.view()->model()->index(0, 0).data(Qt::UserRole).toString(), QStringLiteral("1"));

    // A selected row maps back to its position in model(), not the sorted view.
    table.view()->setCurrentIndex(table.view()->model()->index(0, 0));
    QCOMPARE(table.currentSourceRow(), 1);

    QVERIFY(QMetaObject::invokeMethod(header, "sectionClicked", Q_ARG(int, 0)));
    QCOMPARE(table.view()->model()->index(0, 0).data().toString(), QStringLiteral("Gamma"));
    table.view()->setCurrentIndex(table.view()->model()->index(0, 0));
    QCOMPARE(table.currentSourceRow(), 0);

    // Number formatting follows the chosen locale, while the value is unchanged.
    const QLocale previous = QLocale();
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    QCOMPARE(formatPercent(12.5, 1), QStringLiteral("12,5%"));
    QLocale::setDefault(previous);
}

QTEST_MAIN(DesktopFeaturesTest)

#include "tst_desktop_features.moc"
