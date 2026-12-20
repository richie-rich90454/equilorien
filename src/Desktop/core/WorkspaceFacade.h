#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QVector>

namespace equilorien::desktop {

// The desktop presentation layer never talks to the persistence or domain
// modules directly. It reads through this narrow, read-only facade. A backend
// adapter is wired in later; the pages and their public constructors stay the
// same when that happens.
//
// Contract for every implementation:
//  * Never fabricate data. When a value is unknown, return an empty list or an
//    invalid QDate/QTime and let the page show an honest empty state.
//  * Return empty results when no workspace is open.
//  * Results are snapshots. Pages call refresh() when they are shown or when
//    the user asks for it, so an implementation does not need signals.
struct WorkspaceStatus {
    bool isOpen = false;
    QString name;
    QString location;
};

struct ScheduleEntry {
    QString id;
    QString title;
    QDate date;            // invalid when unknown
    QTime start;           // invalid for all-day entries
    int durationMinutes = 0;
    QString kind;          // "responsibility", "assessment", "meeting", ...
};

struct ResponsibilitySummary {
    QString id;
    QString title;
    QString category;
    QString status;
    QDate dueDate;         // invalid when no due date is set
    double urgency = 0.0;   // 0..100, recorded value only; 0 means not recorded
    double importance = 0.0;
};

struct CourseSummary {
    QString id;
    QString code;
    QString title;
    bool hasCurrentGrade = false;
    double currentPercent = 0.0;
    bool hasProjection = false;
    double projectedPercent = 0.0;
    bool hasGoal = false;
    double goalPercent = 0.0;
};

struct DecisionSummary {
    QString id;
    QString title;
    QString status;
    int alternativeCount = 0;
};

struct ScenarioSummary {
    QString id;
    QString name;
    bool isBaseline = false;
    int changeCount = 0;
    QString status;
};

// One stored scenario change: an entity field moving from old to new.
struct ScenarioChangeView {
    QString entityKind;
    QString entityId;
    QString field;
    QString oldValue;
    QString newValue;
};

struct CoordinationSummary {
    QString id;
    QString title;
    QString detail;
    QString timeZone;
    int availabilityWindows = 0;
};

struct InsightSummary {
    QString id;
    QString title;
    QString detail;
    QString kind;
    QString state;
};

struct AssessmentSummary {
    QString id;
    QString courseId;
    QString courseCode;
    QString title;
    QString kind;
    QDate dueDate; // invalid when no due date is set
    QString status;
    bool hasRecordedScore = false;
    double recordedScore = 0.0;
};

class WorkspaceFacade {
public:
    virtual ~WorkspaceFacade() = default;

    virtual WorkspaceStatus status() const = 0;
    // Whether the connected workspace can accept edits. Pages disable editing
    // actions when this is false instead of pretending a change was saved.
    virtual bool canEdit() const = 0;
    virtual QList<ScheduleEntry> schedule(const QDate &from, const QDate &to) const = 0;
    virtual QList<ResponsibilitySummary> responsibilities() const = 0;
    virtual QList<CourseSummary> courses() const = 0;
    virtual QList<DecisionSummary> decisions() const = 0;
    virtual QList<ScenarioSummary> scenarios() const = 0;
    virtual QList<CoordinationSummary> coordination() const = 0;
    virtual QList<InsightSummary> insights() const = 0;
    virtual QList<AssessmentSummary> assessments() const = 0;

    // --- mutations ---------------------------------------------------------
    // Return an empty string on success, otherwise a user-facing error.
    // Implementations must never report success when nothing was stored.
    virtual QString createResponsibility(
        const QString &title,
        const QString &category,
        const QString &status,
        const QDate &dueDate,
        const QString &notes,
        int importance = 0,
        int urgency = 0,
        int estimatedMinutes = 0) = 0;
    virtual QString updateResponsibility(
        const QString &id,
        const QString &status,
        const QString &category) = 0;

    // --- scenarios ---------------------------------------------------------
    // Stored changes of one scenario, i.e. its difference from the baseline.
    virtual QList<ScenarioChangeView> scenarioChanges(const QString &scenarioId) const = 0;
    virtual QString createScenario(const QString &name) = 0;
    virtual QString duplicateScenario(const QString &id) = 0;
    virtual QString renameScenario(const QString &id, const QString &name) = 0;
    virtual QString discardScenario(const QString &id) = 0;
    // Validates an apply without writing. On success `changes` is filled. A
    // stale baseline returns a conflict message and nothing may be committed.
    virtual QString validateScenarioApply(const QString &id, QList<ScenarioChangeView> *changes) = 0;
    // Commits a previously validated change set; the caller confirms first.
    virtual QString applyScenario(const QString &id) = 0;

    // --- coordination ------------------------------------------------------
    virtual QString addParticipant(const QString &name, const QString &timeZone) = 0;
    virtual QString importAvailabilityFromText(const QString &participantId, const QString &text) = 0;

    // --- insights ----------------------------------------------------------
    virtual QString acceptCalibration(const QString &id) = 0;
    virtual QString rejectCalibration(const QString &id) = 0;
    virtual QString modifyCalibration(const QString &id, double multiplier) = 0;
    virtual QString resetCalibration(const QString &id) = 0;

    // Opens or creates a workspace database at `path`. Empty on success.
    virtual QString openWorkspace(const QString &path) = 0;

    // --- backups ------------------------------------------------------------
    struct BackupEntry {
        QString path;
        QDate date;
        qint64 sizeBytes = 0;
    };
    virtual QList<BackupEntry> backups() const = 0;
    virtual QString createBackup() = 0;
    virtual QString restoreBackupTo(const QString &backupPath, const QString &targetPath) = 0;

    // --- live sessions ------------------------------------------------------
    virtual bool hasActiveSession() const = 0;
    virtual QDateTime activeSessionStartedAt() const = 0;
    // Starts a session for a schedule entry (a planned session or a
    // responsibility). Empty on success.
    virtual QString startSession(const QString &entryId) = 0;
    virtual QString finishActiveSession(double progressFraction = 0.0) = 0;
    // Postpones an entry for the rest of the day without changing the plan.
    virtual QString deferEntry(const QString &entryId) = 0;
    virtual QStringList deferredEntries(const QDate &date) const = 0;

    // Seven rows (Monday..Sunday) by 24 hour columns. Each cell is 0..100
    // shared availability among participants with recorded data, or -1 when
    // nothing is known for that cell.
    virtual QVector<QVector<int>> availabilityHeatmap(const QDate &weekStart) const = 0;
};

} // namespace equilorien::desktop
