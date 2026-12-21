#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QMap>
#include <QPair>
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
    bool locked = false;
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

// One field of a responsibility profile, as the registry declares it.
struct ProfileFieldView {
    QString id;
    QString label;
    QString section;
    QString description;
    // text, longtext, integer, decimal, duration, date, datetime, percentage,
    // percentage-points, boolean, enumeration, ordinal, reference, list
    QString kind;
    bool required = false;
    bool advanced = false;
    QStringList enumerationValues;
    QString unit;
    QString defaultValue;
};

struct ProfileEditorView {
    QString profileId;
    QString displayName;
    QString category;
    QStringList sections;
    QList<ProfileFieldView> fields;
};

struct CreateResponsibilityResult {
    QString id;
    QString error;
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

// One planned allocation or one recorded session. `actual` distinguishes the
// two so the interface never mixes planned time with recorded history.
struct SessionEntry {
    QString id;
    QString responsibilityId;
    QString title;
    QDate date;
    QTime start;
    int minutes = 0;
    bool actual = false;
    bool locked = false;
    double progress = 0.0;
    QString outcome;
};

// One occurrence of a stored recurrence series. `excluded` occurrences are
// listed so they can be restored.
struct RecurrenceOccurrenceView {
    QString nominalDate; // ISO date the rule generated
    QString actualDate;  // ISO date after a modification
    bool moved = false;
    bool excluded = false;
};

// A revised plan shown to the user before anything is written. It is computed
// by the scheduling repair API; applying it is a separate, confirmed step.
struct PlanRevisionView {
    bool available = false;
    bool proposed = false;
    QString reason;
    QString summary;
    QString disruption;
    int movedSessions = 0;
    int addedSessions = 0;
};

struct ReminderView {
    QString id;
    QString responsibilityId;
    QString title;
    QDateTime remindAt;
    QString status; // pending, snoozed, completed
    QString channel;
};

// One stored follow-up. `state` is pending, acknowledged, dismissed or
// completed; `recurrence` is empty (one-off), daily, weekly or monthly.
struct FollowUpView {
    QString id;
    QString responsibilityId;
    QString title;
    QDateTime dueAt;
    QString state;
    QString recurrence;
    int recurrenceInterval = 1;
    bool overdue = false;
};

struct GradingCategoryView {
    QString name;
    double weight = 0.0;
    int dropLowest = 0;
};

struct GradeSimulation {
    bool available = false;
    bool hasCurrent = false;
    double currentPercent = 0.0;
    double simulatedPercent = 0.0;
    QString detail;
};

struct GradeSensitivityView {
    QString assessmentId;
    QString title;
    double deltaPercent = 0.0;
    bool nonlinear = false;
    bool hasEffectiveWeight = false;
    double effectiveWeight = 0.0;
};

struct PreparationAllocationView {
    QString assessmentId;
    QString title;
    int allocatedMinutes = 0;
    double baseScore = 0.0;
    double score = 0.0;
    double courseGradePoints = 0.0;
    double nextMarginal = 0.0;
};

struct PreparationPlanView {
    QList<PreparationAllocationView> entries;
    QString status;
    QString statusDetail;
    QStringList assumptions;
    QStringList missingInformation;
    QStringList alternativeSummaries;
};

// --- validated academic planning -------------------------------------------

struct PreparationObjectiveView {
    QString id;
    QString label;
};

struct PreparationActionView {
    QString assessmentId;
    QString description;
    int minutes = 0;
};

struct PreparationSessionView {
    QString assessmentId;
    QString title;
    int minutes = 0;
    QString rationale;
};

struct PreparationSensitivityView {
    QString assumption;
    double from = 0.0;
    double to = 0.0;
    QString outcome;
};

// One run of the validated planning pipeline, not just an allocation.
struct PreparationRunView {
    bool available = false;
    QString objectiveLabel;
    QString status;
    QString statusDetail;
    QString feasibility;
    bool executable = false;
    int revisions = 0;
    double objectiveValue = 0.0;
    QList<PreparationAllocationView> allocation;
    QList<ScheduleEntry> placed;
    QString validationVerdict;
    QStringList validationIssues;
    QList<QPair<QString, int>> remaining;
    QList<PreparationActionView> actions;
    QStringList topics;
    QStringList consequences;
    QStringList residualRisks;
    QStringList recoveryOpportunities;
    QStringList assumptions;
    QStringList missingInformation;
    QStringList sacrifices;
    QStringList alternativeSummaries;
    QList<PreparationSensitivityView> sensitivity;
    QList<PreparationSessionView> suggestedSessions;
};

struct PreparationFrontierPointView {
    int budgetMinutes = 0;
    double objective = 0.0;
    int allocatedMinutes = 0;
    double nextMarginal = 0.0;
    bool solved = false;
};

struct PreparationFrontierView {
    QList<PreparationFrontierPointView> points;
    QString note;
};

// A stored course goal. `mode` is target, minimum or lexicographic.
struct CourseGoalView {
    QString courseId;
    QString courseLabel;
    double targetPercent = 90.0;
    double minimumPercent = 0.0;
    QString mode;
    double importance = 1.0;
};

struct TopicMasteryView {
    QString courseId;
    QString topic;
    double mastery = 0.0;
    QString observedAt;
};

struct SharedTopicView {
    QString topic;
    QStringList courseIds;
    double lowestMastery = 0.0;
};

struct SpacingPreferenceView {
    int minimumSessionMinutes = 25;
    int maximumSessionMinutes = 50;
    int minimumGapMinutes = 10;
    int maximumSessionsPerDay = 2;
};

// One elicitation question. The options are concrete plans, not weights.
struct PreferenceQuestionView {
    QString left;
    QString right;
    QString consequence;
};

// A recorded preference statement. `kind` is pairwise, minimum or protected.
struct PreferenceStatementView {
    QString kind;
    QString left;
    QString right;
    QString chosen;
    QString subject;
    double value = 0.0;
    QString scope;
};

struct CounterfactualRequestView {
    QString operation;
    QString subject;
    int amountMinutes = 15;
    double targetObjective = 0.0;
    QString protectedWindowId;
    QDateTime protectedFrom;
    QDateTime protectedTo;
};

struct CounterfactualOutcomeView {
    bool answered = false;
    bool feasible = false;
    QString operation;
    QString subject;
    QString conclusion;
    QStringList evidence;
    double baselineObjective = 0.0;
    double alternativeObjective = 0.0;
    double objectiveDelta = 0.0;
    int amountMinutes = 0;
};

// --- scenario completion ----------------------------------------------------

struct ScenarioTemplateView {
    QString id;
    QString name;
    QString description;
    QString entityKind;
    QStringList fieldIds;
    QStringList fieldLabels;
    QStringList fieldKinds;
    QStringList fieldDefaults;
};

struct ScenarioFieldView {
    QString entityKind;
    QString field;
    QString label;
    // text, integer, decimal, date, enumeration, duration or boolean
    QString kind;
    QStringList choices;
};

// One classified consequence of a scenario. `kind` is direct, propagated,
// inferred or unavailable.
struct ScenarioEffectView {
    QString entityKind;
    QString entityId;
    QString kind;
    QString field;
    QString oldValue;
    QString newValue;
    QStringList causalPath;
    QString explanation;
};

struct DecisionAlternativeView {
    QString runId;
    QString optionId;
    QString label;
    bool hasScore = false;
    double score = 0.0;
    bool hasRank = false;
    int rank = 0;
    QString rationale;
};

// A stored benefit model. `formula` is the canonical model text; the desktop
// parses and evaluates it, and never substitutes a different model.
struct BenefitModelView {
    QString id;
    QString modelKey;
    QString name;
    QString description;
    QString formula;
};

// One sampled point of a marginal-benefit curve. `marginalPerMinute` is the
// finite difference rate at `minutes`; `cumulativeBenefit` is U(minutes).
// `available` is false when the model produced no usable value there.
struct MarginalBenefitPoint {
    int minutes = 0;
    bool available = false;
    double marginalPerMinute = 0.0;
    double cumulativeBenefit = 0.0;
};

struct MarginalBenefitCurve {
    bool available = false;
    QString modelName;
    QString responsibilityId;
    QString unit;
    QString basis;
    int remainingMinutes = 0;
    QList<MarginalBenefitPoint> points;
};

// One feasible meeting slot produced by the coordination optimizer.
struct MeetingOptionView {
    QDateTime start;
    QString startsAt;
    QString endsAt;
    int durationMinutes = 0;
    QString attending;
    QString absent;
    QString room;
    double score = 0.0;
    bool needsNegotiation = false;
    QStringList reasons;
};

struct MeetingPlanView {
    bool available = false;
    QString statusText;
    QString explanation;
    QList<MeetingOptionView> alternatives;
};

// --- coordination profiles and allocation -----------------------------------
// A participant's declared coordination profile. Every field is stored data;
// empty strings mean "not declared", never a default guess.
struct ParticipantProfileView {
    QString id;
    QString name;
    QString timeZone;
    QString roles;
    QString skills;
    QString commitments;
    bool hasPreference = false;
    int maxWeeklySessions = 0;
    QString preferredSubject;
    QString interests;
};

struct StudentRequestView {
    QString id;
    QString studentId;
    QString studentName;
    QString subject;
    int preferredMinutes = 0;
    int minimumMinutes = 0;
    QString status;
};

struct TutoringMatchView {
    QString tutorId;
    QString tutorName;
    QString studentId;
    QString studentName;
    QString subject;
    QDateTime start;
    int minutes = 0;
    double score = 0.0;
    QString reasons;
    QStringList alternatives;
};

// A tutoring optimization result. `status` is the solver status; `bound`
// explains what the min-cost model proves and what it only relaxes.
struct TutoringAllocationView {
    bool available = false;
    QString status;
    QString explanation;
    bool matchingOptimal = false;
    long long matchingCost = 0;
    QString bound;
    QList<TutoringMatchView> matches;
    QStringList unassigned;
};

struct TutoringAssignmentView {
    QString id;
    QString tutorId;
    QString studentId;
    QString tutorName;
    QString studentName;
    QString subject;
    QDateTime start;
    int minutes = 0;
    QString state;
    QString rationale;
};

struct ClubGroupProposalView {
    QStringList memberIds;
    QString members;
    QString leaderId;
    QString leader;
    bool preserved = false;
    QString explanation;
};

struct ClubAllocationView {
    bool available = false;
    QStringList warnings;
    QList<ClubGroupProposalView> groups;
    QStringList unassigned;
};

struct RoomRequestInput {
    QDateTime start;
    int minutes = 60;
    int attendees = 1;
    QStringList features;
    QString location;
};

struct RoomOptionView {
    QString resourceId;
    QString resourceName;
    QDateTime start;
    int minutes = 0;
    QString reasons;
};

struct RoomAllocationView {
    bool available = false;
    QString status;
    QString explanation;
    QList<RoomOptionView> options;
    QStringList unassigned;
    QStringList conflicts;
};

struct ResourceSummary {
    QString id;
    QString name;
    QString kind;
    int capacity = 0;
    QString location;
    QString features;
    int setupMinutes = 0;
    int availabilityWindows = 0;
    int bookings = 0;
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

    // Profile-driven creation. The registry supplies the fields, sections,
    // defaults and validation; the returned id is empty on failure with the
    // reason in `error`.
    virtual QList<QPair<QString, QString>> responsibilityProfiles() const { return {}; }
    virtual ProfileEditorView responsibilityProfileEditor(const QString &profileId) const
    {
        Q_UNUSED(profileId);
        return {};
    }
    virtual CreateResponsibilityResult createResponsibilityFromProfile(
        const QString &profileId, const QMap<QString, QString> &values)
    {
        Q_UNUSED(profileId);
        Q_UNUSED(values);
        return {QString(), QStringLiteral("Not connected.")};
    }
    // Values stored for a responsibility created from a profile, keyed by
    // field id. Empty when the responsibility has no profile record.
    virtual QMap<QString, QString> responsibilityProfileValues(const QString &responsibilityId) const
    {
        Q_UNUSED(responsibilityId);
        return {};
    }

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
    // Runs the meeting optimizer over stored participants and availability.
    // `mode` is one of full, quorum, least-disruptive, fair, urgent.
    // `minimumQuorum` 0 means every required participant.
    virtual MeetingPlanView planMeeting(const QStringList &participantIds, int durationMinutes,
                                        const QDate &from, const QDate &to, int minimumQuorum,
                                        const QString &mode) const = 0;

    // --- coordination profiles ---------------------------------------------
    virtual QList<ParticipantProfileView> participantProfiles() const = 0;
    virtual QString addParticipantSkill(const QString& participantId, const QString& skill, int level) = 0;
    virtual QString addParticipantRole(const QString& participantId, const QString& role) = 0;
    virtual QString addParticipantCommitment(const QString& participantId, const QString& description, int weekday,
                                             const QTime& begin, const QTime& end, bool negotiable) = 0;
    virtual QString setTutoringPreference(const QString& participantId, int maxWeeklySessions,
                                          const QString& preferredSubject, const QString& interests) = 0;
    virtual QList<StudentRequestView> studentRequests() const = 0;
    virtual QString addStudentRequest(const QString& studentId, const QString& subject, int preferredMinutes,
                                      int minimumMinutes) = 0;
    virtual QString removeStudentRequest(const QString& id) = 0;

    // --- tutoring allocation -----------------------------------------------
    // Builds the tutoring model from stored profiles, requests and availability,
    // runs the min-cost matching engine and reports every explanation field.
    virtual TutoringAllocationView planTutoring(const QDate& from, const QDate& to, int granularityMinutes) const = 0;
    // Stores the chosen match, marks its request scheduled and records the
    // declared burdens. Empty on success.
    virtual QString applyTutoringMatch(const TutoringMatchView& match) = 0;
    virtual QList<TutoringAssignmentView> tutoringAssignments() const = 0;
    virtual QString cancelTutoringAssignment(const QString& id) = 0;
    // Re-optimizes a cancelled (or applied) session for the same pair.
    virtual TutoringAllocationView tutoringRescheduleOptions(const QString& id, const QDate& from,
                                                             const QDate& to) const = 0;
    // Stores a new assignment for the pair, keeping the cancellation history.
    virtual QString reassignTutoring(const QString& sourceAssignmentId, const QDateTime& start, int minutes) = 0;

    // --- club groups -------------------------------------------------------
    virtual ClubAllocationView planClubGroups(int minSize, int preferredSize, int maxSize, bool leaderRequired,
                                              bool requireSharedAvailability, const QString& leaderSkills,
                                              const QDate& from, const QDate& to) const = 0;
    // Replaces the stored groups with the chosen allocation, in one transaction.
    virtual QString applyClubGroups(const QList<ClubGroupProposalView>& groups) = 0;

    // --- rooms and shared resources ---------------------------------------
    virtual QList<ResourceSummary> resources() const = 0;
    virtual QString addResource(const QString& name, const QString& kind, int capacity, const QString& location,
                                const QString& features, int setupMinutes) = 0;
    virtual QString addResourceAvailability(const QString& resourceId, const QDateTime& from, const QDateTime& to) = 0;
    virtual RoomAllocationView planRooms(const QList<RoomRequestInput>& requests) const = 0;
    // Books every chosen room option in one transaction.
    virtual QString bookRooms(const QList<RoomOptionView>& options) = 0;

    // --- honesty checks ----------------------------------------------------
    // Stored conflicts: overlapping room bookings, double-booked tutoring
    // assignments and commitments that overlap each other.
    virtual QStringList coordinationConflicts() const = 0;
    // Accumulated declared burden per participant from stored observations.
    virtual QList<CoordinationSummary> coordinationFairness() const = 0;

    // --- insights ----------------------------------------------------------
    virtual QString acceptCalibration(const QString &id) = 0;
    virtual QString rejectCalibration(const QString &id) = 0;
    virtual QString modifyCalibration(const QString &id, double multiplier) = 0;
    virtual QString resetCalibration(const QString &id) = 0;

    // Opens or creates a workspace database at `path`. Empty on success.
    virtual QString openWorkspace(const QString &path) = 0;
    // Opens an existing database without write access. Empty on success.
    virtual QString openWorkspaceReadOnly(const QString &path) = 0;
    // Imports ICS calendar or CSV table data through the interoperability
    // layer. Empty on success.
    virtual QString importExternalData(const QString &path) = 0;
    // Fills a freshly opened workspace with demonstration data generated from
    // the real domain APIs. Empty on success.
    virtual QString seedDemonstration() = 0;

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

    // --- session management -------------------------------------------------
    // Planned allocations and recorded sessions in one range. Callers tell
    // them apart by SessionEntry::actual.
    virtual QList<SessionEntry> sessions(const QDate &from, const QDate &to) const = 0;
    // Ends the running session as paused so it can be resumed later. The
    // recorded history keeps the elapsed time and the progress.
    virtual QString pauseActiveSession(double progressFraction) = 0;
    virtual QString extendEntry(const QString &entryId, int extraMinutes) = 0;
    virtual QString editEntryDuration(const QString &entryId, int minutes) = 0;
    // Shortens the entry to firstMinutes and creates a new planned entry for
    // the remainder directly after it.
    virtual QString splitRemaining(const QString &entryId, int firstMinutes) = 0;
    virtual QString moveEntry(const QString &entryId, const QDate &date, const QTime &start) = 0;
    virtual QString lockEntry(const QString &entryId, bool locked) = 0;
    // Creates a plain calendar event. Used by calendar paste and quick entry.
    virtual QString createEvent(const QString &title, const QDate &date, const QTime &start, int minutes) = 0;
    // Corrects the recorded duration of a finished session.
    virtual QString recordActualSession(const QString &sessionId, int minutes, double progressFraction) = 0;

    // --- revised plan -------------------------------------------------------
    // Previews a repair after `entryId` overran by `extraMinutes`. Reads only;
    // the preview is kept by the implementation until applyPlanRevision() or
    // another request replaces it.
    virtual PlanRevisionView previewPlanRevision(const QString &entryId, int extraMinutes) = 0;
    // Commits the last preview after the user confirmed it. Refuses a preview
    // computed from an outdated workspace state.
    virtual QString applyPlanRevision() = 0;

    // --- recurrence series --------------------------------------------------
    // A series is stored beside one calendar event. Its exceptions and moved
    // occurrences are part of the rule, not duplicated rows.
    virtual bool hasRecurrenceSeries(const QString &eventId) const = 0;
    virtual QString createRecurrenceSeries(const QString &eventId, const QDate &date, const QTime &time,
                                           int minutes, const QString &frequency, int interval) = 0;
    virtual QList<RecurrenceOccurrenceView> recurrenceOccurrences(
        const QString &eventId, const QDate &from, const QDate &to) const = 0;
    virtual QString excludeOccurrence(const QString &eventId, const QDate &nominal) = 0;
    virtual QString moveOccurrence(const QString &eventId, const QDate &nominal, const QDate &movedTo) = 0;
    virtual QString restoreOccurrence(const QString &eventId, const QDate &nominal) = 0;

    // --- reminders ----------------------------------------------------------
    // Reminders are stored in the workspace and delivered only while the
    // application runs; there is no background daemon.
    virtual QList<ReminderView> reminders(const QDate &from, const QDate &to) const = 0;
    virtual QString createReminder(const QString &responsibilityId, const QDateTime &when) = 0;
    virtual QString snoozeReminder(const QString &id, int minutes) = 0;
    virtual QString completeReminder(const QString &id) = 0;
    virtual bool responsibilityRemindersEnabled(const QString &responsibilityId) const = 0;
    virtual QString setResponsibilityRemindersEnabled(const QString &responsibilityId, bool enabled) = 0;
    // Invalid times mean quiet hours are off.
    virtual QPair<QTime, QTime> quietHours() const = 0;
    virtual QString setQuietHours(const QTime &start, const QTime &end) = 0;

    // --- follow-ups ---------------------------------------------------------
    // Follow-ups survive restarts until they are dismissed or completed.
    virtual QList<FollowUpView> followUps(const QDate &from, const QDate &to) const = 0;
    // Every pending or acknowledged follow-up, earliest due first.
    virtual QList<FollowUpView> openFollowUps() const = 0;
    virtual QString createFollowUp(const QString &responsibilityId, const QString &title,
                                   const QDateTime &dueAt, const QString &recurrence, int interval) = 0;
    virtual QString acknowledgeFollowUp(const QString &id) = 0;
    virtual QString dismissFollowUp(const QString &id) = 0;
    virtual QString completeFollowUp(const QString &id) = 0;
    virtual QString rescheduleFollowUp(const QString &id, const QDateTime &dueAt) = 0;
    virtual QString removeFollowUp(const QString &id) = 0;

    // --- academics ----------------------------------------------------------
    virtual QList<GradingCategoryView> gradingCategories(const QString &courseId) const = 0;
    virtual bool hasGradingPolicy(const QString &courseId) const = 0;
    // Evaluates the stored policy with one hypothetical entry added. It never
    // writes: recorded grades stay untouched.
    virtual GradeSimulation simulateGrade(
        const QString &courseId, double scorePercent, double weightPercent) const = 0;
    virtual QList<GradeSensitivityView> gradeSensitivity(const QString &courseId) const = 0;
    virtual PreparationPlanView preparationPlan(int availableMinutes) const = 0;

    // Every objective of PLAN section 28, in a stable order.
    virtual QList<PreparationObjectiveView> preparationObjectives() const { return {}; }
    // Allocates, places inside the workspace calendar, validates independently
    // and revises. The result is never marked executable before validation.
    virtual PreparationRunView runPreparation(int availableMinutes, const QString &objectiveId) const
    {
        Q_UNUSED(availableMinutes);
        Q_UNUSED(objectiveId);
        return {};
    }
    // Re-solves the same formulation at several budgets for the marginal
    // benefit simulator.
    virtual PreparationFrontierView preparationFrontier(int availableMinutes, const QString &objectiveId) const
    {
        Q_UNUSED(availableMinutes);
        Q_UNUSED(objectiveId);
        return {};
    }
    virtual QList<CourseGoalView> courseGoals() const { return {}; }
    virtual QString saveCourseGoal(const CourseGoalView &goal) { Q_UNUSED(goal); return QStringLiteral("Not connected."); }
    virtual QString removeCourseGoal(const QString &courseId) { Q_UNUSED(courseId); return QStringLiteral("Not connected."); }
    virtual QList<TopicMasteryView> topicMastery() const { return {}; }
    virtual QString saveTopicMastery(const QString &courseId, const QString &topic, double mastery)
    {
        Q_UNUSED(courseId);
        Q_UNUSED(topic);
        Q_UNUSED(mastery);
        return QStringLiteral("Not connected.");
    }
    virtual QList<SharedTopicView> sharedTopics() const { return {}; }
    virtual QStringList preparationPlacement(int totalMinutes) const
    {
        Q_UNUSED(totalMinutes);
        return {};
    }
    virtual SpacingPreferenceView spacingPreference() const { return {}; }
    virtual QString saveSpacingPreference(const SpacingPreferenceView &preference)
    {
        Q_UNUSED(preference);
        return QStringLiteral("Not connected.");
    }
    virtual QList<PreferenceQuestionView> preferenceQuestions() const { return {}; }
    virtual QList<PreferenceStatementView> preferences() const { return {}; }
    virtual QString savePreference(const PreferenceStatementView &preference)
    {
        Q_UNUSED(preference);
        return QStringLiteral("Not connected.");
    }
    virtual QString removePreference(int index) { Q_UNUSED(index); return QStringLiteral("Not connected."); }
    virtual CounterfactualOutcomeView runCounterfactual(const CounterfactualRequestView &request) const
    {
        Q_UNUSED(request);
        return {};
    }

    // --- scenarios (extended) -----------------------------------------------
    // Replaces the new value of one stored change, keeping its old value.
    virtual QString updateScenarioChange(const QString &scenarioId, int changeIndex, const QString &newValue) = 0;
    // Records a change from the current state: the old value is captured by
    // the workspace, never supplied by the caller.
    virtual QString addScenarioChange(const QString &scenarioId, const QString &entityKind,
                                      const QString &entityId, const QString &field,
                                      const QString &newValue) = 0;
    // Removes every stored change, returning the scenario to the baseline.
    virtual QString resetScenario(const QString &id) = 0;
    // Writes a human-readable report of the scenario and its changes.
    virtual QString exportScenarioReport(const QString &id, const QString &path) const = 0;

    // --- scenario completion -------------------------------------------------
    virtual QList<ScenarioTemplateView> scenarioTemplates() const { return {}; }
    virtual QList<ScenarioFieldView> scenarioFields() const { return {}; }
    // Instantiates a guided template against the real baseline. `values` are
    // canonical strings in the field's typed form.
    virtual QString addScenarioTemplateChange(const QString &scenarioId, const QString &templateId,
                                              const QString &entityId, const QStringList &values)
    {
        Q_UNUSED(scenarioId);
        Q_UNUSED(templateId);
        Q_UNUSED(entityId);
        Q_UNUSED(values);
        return QStringLiteral("Not connected.");
    }
    // Direct changes, propagated consequences, inferred effects and unavailable
    // information, classified through the real domain relationships.
    virtual QList<ScenarioEffectView> scenarioEffects(const QString &scenarioId) const
    {
        Q_UNUSED(scenarioId);
        return {};
    }

    // --- decisions ----------------------------------------------------------
    virtual QList<DecisionAlternativeView> decisionAlternatives() const = 0;

    // --- benefit models -----------------------------------------------------
    virtual QList<BenefitModelView> benefitModels() const = 0;
    // Creates when `id` is empty, updates otherwise. Empty on success.
    virtual QString saveBenefitModel(const QString &id, const QString &name, const QString &description,
                                     const QString &formula) = 0;
    virtual QString removeBenefitModel(const QString &id) = 0;
    // Samples the stored model over the responsibility's remaining effort.
    // `stepMinutes` must be positive. Returns available=false with a reason in
    // `basis` when the model or the responsibility data cannot produce a curve.
    virtual MarginalBenefitCurve marginalBenefitCurve(const QString &modelId, const QString &responsibilityId,
                                                      int stepMinutes = 15) const = 0;

    // --- undo and redo ------------------------------------------------------
    virtual bool canUndo() const = 0;
    virtual bool canRedo() const = 0;
    virtual QString undoLabel() const = 0;
    virtual QString redoLabel() const = 0;
    virtual QString undo() = 0;
    virtual QString redo() = 0;

    // Seven rows (Monday..Sunday) by 24 hour columns. Each cell is 0..100
    // shared availability among participants with recorded data, or -1 when
    // nothing is known for that cell.
    virtual QVector<QVector<int>> availabilityHeatmap(const QDate &weekStart) const = 0;
};

} // namespace equilorien::desktop
