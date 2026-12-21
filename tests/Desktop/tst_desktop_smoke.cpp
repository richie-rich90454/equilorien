#include <QStandardPaths>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "app/MainWindow.h"
#include "core/NullWorkspaceFacade.h"

#ifdef EQUILORIEN_HAS_BACKEND
#include "core/ApplicationWorkspaceFacade.h"

#include "Application/Workspace.h"
#include "Persistence/Connection.h"
#include "Persistence/Repositories.h"
#endif

#ifdef EQUILORIEN_HAS_INTEROP
#include "Interoperability/Ocr.h"
#include "widgets/TimetableImportDialog.h"
#endif
#include "widgets/WindowsOcr.h"

#include <QImage>
#include <QPainter>

#include <memory>
#include <string>
#include <vector>

using namespace equilorien::desktop;

class DesktopSmokeTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void allWorkspacesExist();
    void navigationSwitchesWorkspace();
    void commandPaletteAcceptsCommands();
    void workspaceAdapterPersistsResponsibilities();
    void workspaceAdapterRecordsSessionsAndDeferrals();
    void timetableDialogStartsWithoutEngine();
    void ocrEngineSelectionPrefersConfiguredLocalProcess();
    void windowsOcrReadsGeneratedTimetable();
    void scenarioRoundTrip();
    void scenarioApplyCommitsValidatedChanges();
    void staleScenarioApplyReportsConflict();
    void coordinationImportsAvailabilityText();
    void academicsSummariesUseRecordedGrades();
    void calibrationProposalRoundTrip();
    void decisionsListPersistedRuns();

private:
    NullWorkspaceFacade m_facade;
};

void DesktopSmokeTest::initTestCase()
{
    // Keep QSettings reads away from the developer's real configuration and
    // start from the documented defaults (English, light theme).
    QStandardPaths::setTestModeEnabled(true);
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("Equilorien"), QStringLiteral("Equilorien Desktop"));
    settings.clear();
    settings.sync();
}

void DesktopSmokeTest::allWorkspacesExist()
{
    MainWindow window(&m_facade);
    QCOMPARE(window.workspaceCount(), 9);
    QCOMPARE(window.workspaceName(0), QStringLiteral("Today"));
    QCOMPARE(window.workspaceName(1), QStringLiteral("Calendar"));
    QCOMPARE(window.workspaceName(2), QStringLiteral("Responsibilities"));
    QCOMPARE(window.workspaceName(3), QStringLiteral("Decisions"));
    QCOMPARE(window.workspaceName(4), QStringLiteral("Academics"));
    QCOMPARE(window.workspaceName(5), QStringLiteral("Scenarios"));
    QCOMPARE(window.workspaceName(6), QStringLiteral("Coordination"));
    QCOMPARE(window.workspaceName(7), QStringLiteral("Insights"));
    QCOMPARE(window.workspaceName(8), QStringLiteral("Settings"));
    QCOMPARE(window.currentWorkspaceIndex(), 0);
}

void DesktopSmokeTest::navigationSwitchesWorkspace()
{
    MainWindow window(&m_facade);
    for (int index = 0; index < window.workspaceCount(); ++index) {
        window.navigateTo(index);
        QCOMPARE(window.currentWorkspaceIndex(), index);
    }
    window.navigateTo(4);
    QCOMPARE(window.workspaceName(window.currentWorkspaceIndex()), QStringLiteral("Academics"));
    window.navigateTo(-1);
    QCOMPARE(window.currentWorkspaceIndex(), 4);
}

void DesktopSmokeTest::commandPaletteAcceptsCommands()
{
    CommandPalette palette;
    palette.setCommands({{QStringLiteral("page:0"), QStringLiteral("Go to Today")},
                         {QStringLiteral("action:quit"), QStringLiteral("Quit Equilorien")}});
    QCOMPARE(palette.selectedCommand(), QString());
}

void DesktopSmokeTest::workspaceAdapterPersistsResponsibilities()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("workspace.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    QVERIFY(facade.status().isOpen);
    QVERIFY(facade.canEdit());
    QVERIFY(facade.responsibilities().isEmpty());

    QVERIFY(facade
                .createResponsibility(
                    QStringLiteral("Chemistry preparation"),
                    QStringLiteral("academics"),
                    QStringLiteral("Not started"),
                    QDate(2026, 12, 24),
                    QStringLiteral("Titration practice"),
                    70,
                    55,
                    90)
                .isEmpty());

    const QList<ResponsibilitySummary> listed = facade.responsibilities();
    QCOMPARE(listed.size(), 1);
    QCOMPARE(listed.front().title, QStringLiteral("Chemistry preparation"));
    QCOMPARE(listed.front().dueDate, QDate(2026, 12, 24));
    QCOMPARE(listed.front().importance, 70.0);
    QCOMPARE(listed.front().urgency, 55.0);

    QVERIFY(facade.updateResponsibility(listed.front().id, QStringLiteral("Done"), QString()).isEmpty());
    QCOMPARE(facade.responsibilities().front().status, QStringLiteral("Done"));

    // Reopen: the value is authoritative on disk, not just in memory.
    ApplicationWorkspaceFacade reopened;
    QVERIFY(reopened.openOrCreate(path).isEmpty());
    QCOMPARE(reopened.responsibilities().size(), 1);
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::workspaceAdapterRecordsSessionsAndDeferrals()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("sessions.db"));

    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(path).isEmpty());
    QVERIFY(facade
                .createResponsibility(
                    QStringLiteral("Calculus problem set"),
                    QStringLiteral("academics"),
                    QStringLiteral("Not started"),
                    QDate(),
                    QString())
                .isEmpty());
    const QString responsibilityId = facade.responsibilities().front().id;

    QVERIFY(!facade.hasActiveSession());
    QVERIFY(facade.startSession(responsibilityId).isEmpty());
    QVERIFY(facade.hasActiveSession());
    QVERIFY(!facade.startSession(responsibilityId).isEmpty()); // one at a time
    const QString finishError = facade.finishActiveSession(0.5);
    QVERIFY2(finishError.isEmpty(), qPrintable(finishError));
    QVERIFY(!facade.hasActiveSession());

    QVERIFY(facade.deferEntry(responsibilityId).isEmpty());
    QVERIFY(facade.deferredEntries(QDate::currentDate()).contains(responsibilityId));

    // The deferral is authoritative on disk, not just in memory.
    ApplicationWorkspaceFacade reopened;
    QVERIFY(reopened.openOrCreate(path).isEmpty());
    QVERIFY(reopened.deferredEntries(QDate::currentDate()).contains(responsibilityId));
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::timetableDialogStartsWithoutEngine()
{
#ifdef EQUILORIEN_HAS_INTEROP
    TimetableImportDialog dialog;
    QVERIFY(dialog.confirmedCommitments().isEmpty());
#else
    QSKIP("Desktop was built without the interoperability module");
#endif
}

void DesktopSmokeTest::ocrEngineSelectionPrefersConfiguredLocalProcess()
{
#ifdef EQUILORIEN_HAS_INTEROP
    class StubEngine final : public equilorien::interoperability::OcrEngine {
    public:
        explicit StubEngine(std::string name) : m_name(std::move(name)) {}
        [[nodiscard]] std::string name() const override { return m_name; }
        [[nodiscard]] bool isAvailable() const override { return true; }
        [[nodiscard]] equilorien::core::Result<equilorien::interoperability::OcrResult> recognize(std::string_view) const override
        {
            equilorien::interoperability::OcrResult result;
            result.engineName = m_name;
            return result;
        }

    private:
        std::string m_name;
    };

    const auto adapter = []() -> std::unique_ptr<equilorien::interoperability::OcrEngine> {
        return std::make_unique<StubEngine>("windows");
    };

    equilorien::interoperability::OcrEngineSelection selection;
    selection.localProcess.engineName = "tesseract";
    selection.localProcess.executable = "tesseract";
    selection.runner = [](const std::string &, const std::vector<std::string> &) -> equilorien::core::Result<std::string> {
        return std::string("Monday 16:30");
    };
    selection.platformAdapter = adapter;
    selection.preferPlatformAdapter = false;
    QCOMPARE(QString::fromStdString(equilorien::interoperability::makeOcrEngine(std::move(selection))->name()),
             QStringLiteral("tesseract"));

    // The platform adapter is only used when it is explicitly preferred.
    selection = {};
    selection.platformAdapter = adapter;
    selection.preferPlatformAdapter = true;
    QCOMPARE(QString::fromStdString(equilorien::interoperability::makeOcrEngine(std::move(selection))->name()),
             QStringLiteral("windows"));
#else
    QSKIP("Desktop was built without the interoperability module");
#endif
}

void DesktopSmokeTest::windowsOcrReadsGeneratedTimetable()
{
    if (!WindowsOcr::isAvailable()) {
        QSKIP("Windows OCR is not available on this system");
    }
    const QString path = QFINDTESTDATA("fixtures/timetable.png");
    QVERIFY2(!path.isEmpty(), "timetable fixture not found");

    const WindowsOcrResult result = WindowsOcr::recognize(path);
    QVERIFY2(result.available, qPrintable(result.error));
    QVERIFY2(result.text.contains(QStringLiteral("Monday"), Qt::CaseInsensitive),
             qPrintable(QStringLiteral("recognized: '%1'").arg(result.text)));
    QVERIFY(result.text.contains(QStringLiteral("16:30")) || result.text.contains(QStringLiteral("16")));
}

void DesktopSmokeTest::scenarioRoundTrip()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("workspace.db"))).isEmpty());
    QVERIFY(facade.scenarios().isEmpty());

    QVERIFY(facade.createScenario(QStringLiteral("Exam plan")).isEmpty());
    QList<ScenarioSummary> listed = facade.scenarios();
    QCOMPARE(listed.size(), 1);
    const QString id = listed.front().id;
    QCOMPARE(listed.front().name, QStringLiteral("Exam plan"));

    QVERIFY(facade.renameScenario(id, QStringLiteral("Exam plan v2")).isEmpty());
    QCOMPARE(facade.scenarios().front().name, QStringLiteral("Exam plan v2"));

    QVERIFY(facade.duplicateScenario(id).isEmpty());
    listed = facade.scenarios();
    QCOMPARE(listed.size(), 2);

    QString copyId;
    for (const ScenarioSummary &scenario : listed) {
        if (scenario.id != id) {
            copyId = scenario.id;
        }
    }
    QVERIFY(!copyId.isEmpty());
    QVERIFY(facade.discardScenario(copyId).isEmpty());
    QCOMPARE(facade.scenarios().size(), 1);
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::scenarioApplyCommitsValidatedChanges()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("workspace.db"));
    {
        ApplicationWorkspaceFacade facade;
        QVERIFY(facade.openOrCreate(path).isEmpty());
        QVERIFY(facade
                    .createResponsibility(
                        QStringLiteral("Finish problem set"),
                        QStringLiteral("academics"),
                        QStringLiteral("Not started"),
                        QDate(),
                        QString(),
                        0,
                        0,
                        0)
                    .isEmpty());
        const QString responsibilityId = facade.responsibilities().front().id;

        QVERIFY(facade.createScenario(QStringLiteral("Complete it")).isEmpty());
        const QString scenarioId = facade.scenarios().front().id;

        // The overlay is written through the persistence layer, like a planner
        // that records changes without touching the real plan.
        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        equilorien::persistence::ScenarioChangeRepository changes(connection.value());
        equilorien::persistence::ScenarioChangeRecord change;
        change.scenarioId = scenarioId.toStdString();
        change.entityKind = "responsibility";
        change.entityId = responsibilityId.toStdString();
        change.fieldName = "status";
        change.oldValue = std::optional<std::string>{"inbox"};
        change.newValue = std::optional<std::string>{"completed"};
        change.valueKind = "text";
        QVERIFY(changes.insert(change).hasValue());

        QList<ScenarioChangeView> prepared;
        QVERIFY(facade.validateScenarioApply(scenarioId, &prepared).isEmpty());
        QCOMPARE(prepared.size(), 1);
        QVERIFY(facade.applyScenario(scenarioId).isEmpty());
        QCOMPARE(facade.responsibilities().front().status, QStringLiteral("Done"));
        QCOMPARE(facade.scenarios().front().status, QStringLiteral("applied"));
    }
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::staleScenarioApplyReportsConflict()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ApplicationWorkspaceFacade facade;
    QVERIFY(facade.openOrCreate(directory.filePath(QStringLiteral("workspace.db"))).isEmpty());

    QVERIFY(facade.createScenario(QStringLiteral("Stale plan")).isEmpty());
    const QString id = facade.scenarios().front().id;

    // Any later write advances the workspace revision, so the scenario's
    // recorded baseline no longer matches.
    QVERIFY(facade
                .createResponsibility(
                    QStringLiteral("Late change"),
                    QStringLiteral("general"),
                    QStringLiteral("Not started"),
                    QDate(),
                    QString(),
                    0,
                    0,
                    0)
                .isEmpty());

    QList<ScenarioChangeView> changes;
    const QString error = facade.validateScenarioApply(id, &changes);
    QVERIFY(!error.isEmpty());
    QVERIFY(error.contains(QStringLiteral("baseline")));
    QVERIFY(!facade.applyScenario(id).isEmpty());
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::coordinationImportsAvailabilityText()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("workspace.db"));
    {
        ApplicationWorkspaceFacade facade;
        QVERIFY(facade.openOrCreate(path).isEmpty());
        QVERIFY(facade.addParticipant(QStringLiteral("Ada"), QStringLiteral("Europe/Berlin")).isEmpty());

        QList<CoordinationSummary> participants = facade.coordination();
        QCOMPARE(participants.size(), 1);
        QCOMPARE(participants.front().availabilityWindows, 0);

        const QString text = QStringLiteral(
            "Monday: 16:00-18:00 available\nTuesday: unavailable because of the club");
        QVERIFY(facade.importAvailabilityFromText(participants.front().id, text).isEmpty());

        participants = facade.coordination();
        QCOMPARE(participants.front().availabilityWindows, 2);

        const QVector<QVector<int>> heatmap = facade.availabilityHeatmap(QDate::currentDate());
        QCOMPARE(heatmap.size(), 7);
        QCOMPARE(heatmap.front().size(), 24);
        int knownCells = 0;
        for (const auto &row : heatmap) {
            for (int value : row) {
                QVERIFY(value >= -1 && value <= 100);
                if (value >= 0) {
                    ++knownCells;
                }
            }
        }
        QVERIFY(knownCells > 0);
    }
    {
        // Reopen: the imported windows are persisted, not just in memory.
        ApplicationWorkspaceFacade reopened;
        QVERIFY(reopened.openOrCreate(path).isEmpty());
        QCOMPARE(reopened.coordination().front().availabilityWindows, 2);
    }
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::academicsSummariesUseRecordedGrades()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("workspace.db"));
    {
        ApplicationWorkspaceFacade facade;
        QVERIFY(facade.openOrCreate(path).isEmpty());
        QCOMPARE(facade.courses().size(), 0);

        auto workspace = equilorien::application::Workspace::open(path.toStdString());
        QVERIFY(workspace.hasValue());
        equilorien::persistence::CourseRecord course;
        course.code = QStringLiteral("CHEM-AP").toStdString();
        course.title = QStringLiteral("AP Chemistry").toStdString();
        const auto storedCourse = workspace.value()->addCourse(course);
        QVERIFY(storedCourse.hasValue());

        equilorien::persistence::GradeRecordRecord grade;
        grade.courseId = storedCourse.value().id;
        grade.pointsEarned = 45.0;
        grade.pointsPossible = 50.0;
        grade.percentage = 90.0;
        QVERIFY(workspace.value()->addGradeRecord(grade).hasValue());

        const QList<CourseSummary> courses = facade.courses();
        QCOMPARE(courses.size(), 1);
        QVERIFY(courses.front().hasCurrentGrade);
        QVERIFY(courses.front().currentPercent > 0.0);
        // No grading policy or goal is stored, so nothing is projected.
        QVERIFY(!courses.front().hasGoal);
    }
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::calibrationProposalRoundTrip()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("workspace.db"));
    {
        ApplicationWorkspaceFacade facade;
        QVERIFY(facade.openOrCreate(path).isEmpty());

        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        QVERIFY(connection.value()
                    .execute("INSERT INTO calibration_models(id, model_key, name) "
                             "VALUES('duration.estimate', 'duration.estimate', 'Duration estimate');")
                    .ok());
        equilorien::persistence::CalibrationProposalRepository repository(connection.value());
        equilorien::persistence::CalibrationProposalRecord record;
        record.calibrationModelId = "duration.estimate";
        record.status = "submitted";
        record.payload = "1.25";
        record.rationale = "Recorded sessions ran longer than estimated.";
        const auto inserted = repository.insert(record);
        QVERIFY(inserted.hasValue());

        const QList<InsightSummary> insights = facade.insights();
        QCOMPARE(insights.size(), 1);
        const QString id = insights.front().id;
        QCOMPARE(insights.front().state, QStringLiteral("submitted"));

        QVERIFY(facade.acceptCalibration(id).isEmpty());
        QCOMPARE(facade.insights().front().state, QStringLiteral("accepted"));
        // The state machine rejects an invalid transition instead of overwriting it.
        QVERIFY(!facade.rejectCalibration(id).isEmpty());
        QCOMPARE(facade.insights().front().state, QStringLiteral("accepted"));

        QVERIFY(facade.resetCalibration(id).isEmpty());
        QCOMPARE(facade.insights().front().state, QStringLiteral("reset"));
    }
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

void DesktopSmokeTest::decisionsListPersistedRuns()
{
#ifdef EQUILORIEN_HAS_BACKEND
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("workspace.db"));
    {
        ApplicationWorkspaceFacade facade;
        QVERIFY(facade.openOrCreate(path).isEmpty());
        QVERIFY(facade.decisions().isEmpty());

        auto connection = equilorien::persistence::Connection::open(
            path.toStdString(), equilorien::persistence::OpenMode::ReadWrite);
        QVERIFY(connection.hasValue());
        equilorien::persistence::DecisionRunRepository runs(connection.value());
        equilorien::persistence::DecisionRunRecord run;
        run.question = "Which revision topic first?";
        const auto storedRun = runs.insert(run);
        QVERIFY(storedRun.hasValue());

        equilorien::persistence::DecisionResultRepository results(connection.value());
        equilorien::persistence::DecisionResultRecord result;
        result.runId = storedRun.value().id;
        result.optionLabel = "Stoichiometry";
        result.score = 0.8;
        QVERIFY(results.insert(result).hasValue());

        const QList<DecisionSummary> decisions = facade.decisions();
        QCOMPARE(decisions.size(), 1);
        QCOMPARE(decisions.front().title, QStringLiteral("Which revision topic first?"));
        QCOMPARE(decisions.front().alternativeCount, 1);
    }
#else
    QSKIP("Desktop was built without the application backend");
#endif
}

QTEST_MAIN(DesktopSmokeTest)

#include "tst_desktop_smoke.moc"
