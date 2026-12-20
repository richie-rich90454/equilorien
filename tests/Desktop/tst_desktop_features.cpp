#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QSet>
#include <QTemporaryDir>
#include <QTime>
#include <QtTest>

#include "Application/Workspace.h"
#include "Persistence/Connection.h"
#include "Persistence/Repositories.h"
#include "app/AppSettings.h"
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
