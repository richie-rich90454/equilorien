#pragma once

#include "core/WorkspaceFacade.h"

#include "Application/PlanRevision.h"
#include "Core/Result.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace equilorien::application {
class Workspace;
}

namespace equilorien::desktop {

// Connects the Qt presentation layer to a real SQLite-backed workspace.
// Read-only by contract: when a query fails the facade returns no data rather
// than invented data, and mutations report the actual error.
class ApplicationWorkspaceFacade final : public WorkspaceFacade {
public:
    ApplicationWorkspaceFacade();
    ~ApplicationWorkspaceFacade() override;
    ApplicationWorkspaceFacade(const ApplicationWorkspaceFacade &) = delete;
    ApplicationWorkspaceFacade &operator=(const ApplicationWorkspaceFacade &) = delete;

    // Opens an existing Equilorien database or creates a new one at `path`.
    // Returns an empty string on success.
    QString openOrCreate(const QString &path);
    bool hasWorkspace() const;

    WorkspaceStatus status() const override;
    bool canEdit() const override;
    QList<ScheduleEntry> schedule(const QDate &from, const QDate &to) const override;
    QList<DurationAccuracyView> durationAccuracy() const override;
    TodayRecommendationView todayRecommendation() const override;
    QList<ResponsibilitySummary> responsibilities() const override;
    QList<CourseSummary> courses() const override;
    QList<DecisionSummary> decisions() const override;
    QList<ScenarioSummary> scenarios() const override;
    QList<CoordinationSummary> coordination() const override;
    QList<InsightSummary> insights() const override;
    QList<AssessmentSummary> assessments() const override;
    QString saveAssessmentInputs(const AssessmentSummary &assessment) override;
    QString createResponsibility(
        const QString &title,
        const QString &category,
        const QString &status,
        const QDate &dueDate,
        const QString &notes,
        int importance = 0,
        int urgency = 0,
        int estimatedMinutes = 0) override;
    QString updateResponsibility(const QString &id, const QString &status, const QString &category) override;

    QList<QPair<QString, QString>> responsibilityProfiles() const override;
    ProfileEditorView responsibilityProfileEditor(const QString &profileId) const override;
    CreateResponsibilityResult createResponsibilityFromProfile(
        const QString &profileId, const QMap<QString, QString> &values) override;
    QMap<QString, QString> responsibilityProfileValues(const QString &responsibilityId) const override;
    QList<ResponsibilityTypeView> responsibilityTypes() const override;
    ResponsibilityTypeDraft responsibilityTypeDraft(const QString &profileId) const override;
    QString saveResponsibilityType(const ResponsibilityTypeDraft &draft,
                                   QString *savedId = nullptr, int *newVersion = nullptr) override;
    QList<ScenarioChangeView> scenarioChanges(const QString &scenarioId) const override;
    QString createScenario(const QString &name) override;
    QString duplicateScenario(const QString &id) override;
    QString renameScenario(const QString &id, const QString &name) override;
    QString discardScenario(const QString &id) override;
    QString validateScenarioApply(const QString &id, QList<ScenarioChangeView> *changes) override;
    QString applyScenario(const QString &id) override;
    QString addParticipant(const QString &name, const QString &timeZone) override;
    QString importAvailabilityFromText(const QString &participantId, const QString &text) override;
    QString exportAvailabilityRequest(const QString &participantId, const QDate &begin,
                                      const QDate &end, const QString &path) override;
    QString exportAvailabilityForm(const QString &participantId, const QDate &begin,
                                   const QDate &end, const QString &path) override;
    QString importAvailabilityPackage(const QString &participantId, const QString &path) override;
    MeetingPlanView planMeeting(const QStringList &participantIds, int durationMinutes,
                                const QDate &from, const QDate &to, int minimumQuorum,
                                const QString &mode) const override;
    QString recordMeetingBurden(const QStringList &attendingIds, int minutes) override;
    QList<ParticipantProfileView> participantProfiles() const override;
    QString addParticipantSkill(const QString& participantId, const QString& skill, int level) override;
    QString addParticipantRole(const QString& participantId, const QString& role) override;
    QString addParticipantCommitment(const QString& participantId, const QString& description, int weekday,
                                     const QTime& begin, const QTime& end, bool negotiable) override;
    QString setTutoringPreference(const QString& participantId, int maxWeeklySessions, const QString& preferredSubject,
                                  const QString& interests) override;
    QList<StudentRequestView> studentRequests() const override;
    QString addStudentRequest(const QString& studentId, const QString& subject, int preferredMinutes,
                              int minimumMinutes) override;
    QString removeStudentRequest(const QString& id) override;
    TutoringAllocationView planTutoring(const QDate& from, const QDate& to, int granularityMinutes) const override;
    QString applyTutoringMatch(const TutoringMatchView& match) override;
    QList<TutoringAssignmentView> tutoringAssignments() const override;
    QString cancelTutoringAssignment(const QString& id) override;
    TutoringAllocationView tutoringRescheduleOptions(const QString& id, const QDate& from,
                                                     const QDate& to) const override;
    QString reassignTutoring(const QString& sourceAssignmentId, const QDateTime& start, int minutes) override;
    ClubAllocationView planClubGroups(int minSize, int preferredSize, int maxSize, bool leaderRequired,
                                      bool requireSharedAvailability, const QString& leaderSkills, const QDate& from,
                                      const QDate& to) const override;
    QString applyClubGroups(const QList<ClubGroupProposalView>& groups) override;
    QList<ResourceSummary> resources() const override;
    QString addResource(const QString& name, const QString& kind, int capacity, const QString& location,
                        const QString& features, int setupMinutes) override;
    QString addResourceAvailability(const QString& resourceId, const QDateTime& from, const QDateTime& to) override;
    RoomAllocationView planRooms(const QList<RoomRequestInput>& requests) const override;
    QString bookRooms(const QList<RoomOptionView>& options) override;
    QStringList coordinationConflicts() const override;
    QList<CoordinationSummary> coordinationFairness() const override;
    QString acceptCalibration(const QString &id) override;
    QString rejectCalibration(const QString &id) override;
    QString modifyCalibration(const QString &id, double multiplier) override;
    QString resetCalibration(const QString &id) override;
    QString openWorkspace(const QString &path) override;
    QString openWorkspaceReadOnly(const QString &path) override;
    QString importExternalData(const QString &path) override;
    QString seedDemonstration() override;
    CsvRecordPreviewView previewRecordImport(const QString &path, const QString &kind,
                                             const QMap<QString, QString> &mapping,
                                             const QString &duplicatePolicy,
                                             const QString &missingPolicy) const override;
    QString applyRecordImport(const QString &path, const QString &kind,
                              const QMap<QString, QString> &mapping, const QString &duplicatePolicy,
                              const QString &missingPolicy, QString *importId = nullptr) override;
    QStringList importBatches() const override;
    QString revertImport(const QString &importId) override;
    QString exportRecordsToFile(const QString &kind, const QString &path) const override;

    QList<WorkspaceFacade::BackupEntry> backups() const override;
    QString createBackup() override;
    QString restoreBackupTo(const QString &backupPath, const QString &targetPath) override;
    bool automaticBackupEnabled() const override;
    int backupRetention() const override;
    QString configureAutomaticBackup(bool enabled, int retention) override;
    bool hasActiveSession() const override;
    QDateTime activeSessionStartedAt() const override;
    QString startSession(const QString &entryId) override;
    QString finishActiveSession(double progressFraction = 0.0) override;
    QString deferEntry(const QString &entryId) override;
    QStringList deferredEntries(const QDate &date) const override;
    QVector<QVector<int>> availabilityHeatmap(const QDate &weekStart) const override;

    QList<SessionEntry> sessions(const QDate &from, const QDate &to) const override;
    QString pauseActiveSession(double progressFraction) override;
    QString extendEntry(const QString &entryId, int extraMinutes) override;
    QString editEntryDuration(const QString &entryId, int minutes) override;
    QString splitRemaining(const QString &entryId, int firstMinutes) override;
    QString moveEntry(const QString &entryId, const QDate &date, const QTime &start) override;
    QString lockEntry(const QString &entryId, bool locked) override;
    QString createEvent(const QString &title, const QDate &date, const QTime &start, int minutes) override;
    QString recordActualSession(const QString &sessionId, int minutes, double progressFraction) override;

    PlanRevisionView previewPlanRevision(const QString &entryId, int extraMinutes) override;
    QString applyPlanRevision() override;
    QString applyPlanRevisionSubset(const QList<int> &selectedIndices,
                                    QString *validationReport = nullptr) override;

    bool hasRecurrenceSeries(const QString &eventId) const override;
    QString createRecurrenceSeries(const QString &eventId, const QDate &date, const QTime &time,
                                   int minutes, const QString &frequency, int interval) override;
    QList<RecurrenceOccurrenceView> recurrenceOccurrences(
        const QString &eventId, const QDate &from, const QDate &to) const override;
    QString excludeOccurrence(const QString &eventId, const QDate &nominal) override;
    QString moveOccurrence(const QString &eventId, const QDate &nominal, const QDate &movedTo) override;
    QString restoreOccurrence(const QString &eventId, const QDate &nominal) override;

    QList<ReminderView> reminders(const QDate &from, const QDate &to) const override;
    QString createReminder(const QString &responsibilityId, const QDateTime &when) override;
    QString snoozeReminder(const QString &id, int minutes) override;
    QString completeReminder(const QString &id) override;
    bool responsibilityRemindersEnabled(const QString &responsibilityId) const override;
    QString setResponsibilityRemindersEnabled(const QString &responsibilityId, bool enabled) override;
    QPair<QTime, QTime> quietHours() const override;
    QString setQuietHours(const QTime &start, const QTime &end) override;

    QList<FollowUpView> followUps(const QDate &from, const QDate &to) const override;
    QList<FollowUpView> openFollowUps() const override;
    QString createFollowUp(const QString &responsibilityId, const QString &title,
                           const QDateTime &dueAt, const QString &recurrence, int interval) override;
    QString acknowledgeFollowUp(const QString &id) override;
    QString dismissFollowUp(const QString &id) override;
    QString completeFollowUp(const QString &id) override;
    QString rescheduleFollowUp(const QString &id, const QDateTime &dueAt) override;
    QString removeFollowUp(const QString &id) override;

    QList<GradingCategoryView> gradingCategories(const QString &courseId) const override;
    bool hasGradingPolicy(const QString &courseId) const override;
    GradeSimulation simulateGrade(
        const QString &courseId, double scorePercent, double weightPercent) const override;
    QList<GradeSensitivityView> gradeSensitivity(const QString &courseId) const override;
    PreparationPlanView preparationPlan(int availableMinutes) const override;

    QList<PreparationObjectiveView> preparationObjectives() const override;
    QString preparationCurveFamily() const override;
    QString savePreparationCurveFamily(const QString &family) override;
    PreparationRunView runPreparation(int availableMinutes, const QString &objectiveId) const override;
    PreparationFrontierView preparationFrontier(int availableMinutes, const QString &objectiveId) const override;

    int startPreparationRun(int availableMinutes, const QString &objectiveId) override;
    int startPreparationFrontier(int availableMinutes, const QString &objectiveId) override;
    int startExternalImport(const QString &path) override;
    int startBackupVerification(const QString &path) override;
    BackgroundJobView backgroundJob(int jobId) const override;
    void cancelBackgroundJob(int jobId) override;
    PreparationRunView preparationRunResult(int jobId) const override;
    PreparationFrontierView preparationFrontierResult(int jobId) const override;
    QString externalImportResult(int jobId) override;
    QString backupVerificationResult(int jobId) const override;
    QList<CourseGoalView> courseGoals() const override;
    QString saveCourseGoal(const CourseGoalView &goal) override;
    QString removeCourseGoal(const QString &courseId) override;
    QList<TopicMasteryView> topicMastery() const override;
    QString saveTopicMastery(const QString &courseId, const QString &topic, double mastery) override;
    QList<SharedTopicView> sharedTopics() const override;
    QStringList preparationPlacement(int totalMinutes) const override;
    SpacingPreferenceView spacingPreference() const override;
    QString saveSpacingPreference(const SpacingPreferenceView &preference) override;
    QList<PreferenceQuestionView> preferenceQuestions() const override;
    QList<PreferenceStatementView> preferences() const override;
    QString savePreference(const PreferenceStatementView &preference) override;
    QString removePreference(int index) override;
    CounterfactualOutcomeView runCounterfactual(const CounterfactualRequestView &request) const override;

    QString updateScenarioChange(const QString &scenarioId, int changeIndex, const QString &newValue) override;
    QString addScenarioChange(const QString &scenarioId, const QString &entityKind,
                              const QString &entityId, const QString &field,
                              const QString &newValue) override;
    QString resetScenario(const QString &id) override;
    QString exportScenarioReport(const QString &id, const QString &path) const override;

    QList<ScenarioTemplateView> scenarioTemplates() const override;
    QList<ScenarioFieldView> scenarioFields() const override;
    QString addScenarioTemplateChange(const QString &scenarioId, const QString &templateId,
                                      const QString &entityId, const QStringList &values) override;
    QList<ScenarioEffectView> scenarioEffects(const QString &scenarioId) const override;
    ScenarioComparisonView compareScenarios(const QString &leftId, const QString &rightId) const override;

    QList<DecisionAlternativeView> decisionAlternatives() const override;
    ConfidenceReportView decisionConfidence(const QString &responsibilityId,
                                            const QString &modelId) const override;
    ExplanationView decisionExplanation(const QString &responsibilityId,
                                        const QString &modelId) const override;
    QList<RecoveryPolicyView> recoveryPolicies() const override;

    QList<BenefitModelView> benefitModels() const override;
    QString saveBenefitModel(const QString &id, const QString &name, const QString &description,
                             const QString &formula) override;
    QString removeBenefitModel(const QString &id) override;
    MarginalBenefitCurve marginalBenefitCurve(const QString &modelId, const QString &responsibilityId,
                                              int stepMinutes = 15) const override;

    bool canUndo() const override;
    bool canRedo() const override;
    QString undoLabel() const override;
    QString redoLabel() const override;
    QString undo() override;
    QString redo() override;

private:
    // Clears the undo history when the workspace changed outside the command
    // path (an import, a background session end, an applied scenario), so the
    // stack never claims it can undo past an action it does not know.
    void synchronizeHistory() const;
    QString runCommand(std::string label, std::function<core::Status()> execute,
                       std::function<core::Status()> undo);

    std::unique_ptr<application::Workspace> m_workspace;
    QString m_activeSessionId;
    QDateTime m_activeSessionStartedAt;
    mutable std::uint64_t m_historyRevision{0};
    std::optional<application::PlanRevisionPreview> m_pendingRevision;
    // Bounded worker pool and the jobs submitted to it. Defined in the
    // implementation so the thread machinery stays out of the header.
    struct BackgroundJobs;
    std::unique_ptr<BackgroundJobs> m_backgroundJobs;
};

} // namespace equilorien::desktop
