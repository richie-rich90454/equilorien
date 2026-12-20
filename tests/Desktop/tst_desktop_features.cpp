#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QSet>
#include <QTemporaryDir>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

#include "Application/Workspace.h"
#include "Persistence/Connection.h"
#include "Persistence/Repositories.h"
#include "app/AppSettings.h"
#include "app/FirstLaunch.h"
#include "core/ApplicationWorkspaceFacade.h"
#include "core/ReminderEngine.h"
#include "pages/CalendarPage.h"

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

} // namespace

class DesktopFeaturesTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();

    void sessionLifecycle();
    void reminderEngineHonorsClockQuietHoursAndMute();
    void remindersPersistSnoozeAndComplete();
    void scenarioEditResetExportAndCompare();
    void gradeSimulatorUsesRecordedPolicy();
    void preparationAllocationIsProduced();
    void calendarViewSwitchingAndLocking();
    void firstLaunchChoicesAreExplicit();
    void externalImportAddsCalendarEvents();
    void undoRedoRoundTrip();
    void revisedPlanPreviewAndApply();
    void recurrenceExceptionEditing();
    void shortcutsAreConfigurable();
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

void DesktopFeaturesTest::gradeSimulatorUsesRecordedPolicy()
{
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

QTEST_MAIN(DesktopFeaturesTest)

#include "tst_desktop_features.moc"
