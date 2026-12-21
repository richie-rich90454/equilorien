#pragma once

#include "Application/StateRevision.h"
#include "Application/UndoStack.h"
#include "Core/Result.h"
#include "Persistence/Database.h"
#include "Persistence/Records.h"
#include "Responsibilities/Responsibility.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::persistence {
class Connection;
}

namespace equilorien::application {

struct WorkspaceInfo {
    std::string path;
    bool readOnly{false};
    persistence::DatabaseStatus databaseStatus;
};

// An open authoritative workspace: one SQLite connection, one undo history and
// one monotonic state revision. All writes pass through here so that the
// revision can never advance behind the caller's back.
class Workspace {
public:
    // Creates a new Equilorien database. Never overwrites an existing file.
    static core::Result<std::unique_ptr<Workspace>> createNew(const std::string& path);

    // Opens an existing Equilorien database. Refuses unrelated, newer or
    // corrupted files instead of adopting them.
    static core::Result<std::unique_ptr<Workspace>> open(const std::string& path, bool readOnly = false,
                                                         bool migrateOlder = false);

    ~Workspace();
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;
    Workspace(Workspace&&) noexcept;
    Workspace& operator=(Workspace&&) noexcept;

    [[nodiscard]] const WorkspaceInfo& info() const noexcept { return info_; }
    [[nodiscard]] bool readOnly() const noexcept { return info_.readOnly; }
    [[nodiscard]] StateRevision revision() const noexcept { return revision_; }
    [[nodiscard]] UndoStack& undoStack() noexcept { return undoStack_; }

    // --- responsibilities ---------------------------------------------------
    [[nodiscard]] core::Result<std::vector<responsibilities::Responsibility>>
    listResponsibilities(std::int64_t limit = 500) const;
    [[nodiscard]] core::Result<responsibilities::Responsibility>
    addResponsibility(responsibilities::Responsibility responsibility);
    [[nodiscard]] core::Status updateResponsibility(const responsibilities::Responsibility& responsibility);
    [[nodiscard]] core::Status archiveResponsibility(const std::string& id);

    // --- academic records ---------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::CourseRecord>> listCourses(std::int64_t limit = 500) const;
    [[nodiscard]] core::Result<persistence::CourseRecord> addCourse(persistence::CourseRecord course);

    // --- calendar -----------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::CalendarEventRecord>>
    listEvents(core::Instant from, core::Instant to, std::int64_t limit = 500) const;
    [[nodiscard]] core::Result<persistence::CalendarEventRecord> addEvent(persistence::CalendarEventRecord event);
    [[nodiscard]] core::Status updateEvent(const persistence::CalendarEventRecord& event);
    [[nodiscard]] core::Status removeEvent(const std::string& id);

    // --- scenarios ---------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::ScenarioRecord>> listScenarios() const;
    // Records the current state revision as the scenario's baseline.
    [[nodiscard]] core::Result<persistence::ScenarioRecord> createScenario(std::string name);
    [[nodiscard]] core::Status renameScenario(const std::string& id, const std::string& name);
    [[nodiscard]] core::Result<persistence::ScenarioRecord> duplicateScenario(const std::string& id);
    [[nodiscard]] core::Status discardScenario(const std::string& id);
    [[nodiscard]] core::Result<std::vector<persistence::ScenarioChangeRecord>>
    listScenarioChanges(const std::string& scenarioId) const;
    [[nodiscard]] core::Status replaceScenarioChanges(const std::string& scenarioId,
                                                      std::vector<persistence::ScenarioChangeRecord> changes);
    // Records one change relative to the current state. The old value is read
    // here, never supplied by the caller, so a stale scenario cannot claim a
    // baseline it never saw. An existing change for the same entity and field
    // keeps its old value and gets the new one.
    [[nodiscard]] core::Status addScenarioChange(const std::string& scenarioId, const std::string& entityKind,
                                                 const std::string& entityId, const std::string& fieldName,
                                                 const std::string& newValue);

    // A scenario validated against the current state. Committing it is a
    // separate, explicit step: validateScenarioApply never writes.
    struct ScenarioApplyPlan {
        std::string scenarioId;
        std::string scenarioName;
        std::uint64_t baselineRevision{0};
        std::uint64_t currentRevision{0};
        std::vector<persistence::ScenarioChangeRecord> changes;
    };
    [[nodiscard]] core::Result<ScenarioApplyPlan> validateScenarioApply(const std::string& id) const;
    // Re-validates, then applies the supported changes. A stale baseline is a
    // Conflict error and nothing is written.
    [[nodiscard]] core::Status applyScenario(const std::string& id);
    // Writes the recorded old values back and returns the scenario to draft.
    // Refuses when the workspace no longer holds the values the apply produced.
    [[nodiscard]] core::Status revertScenarioApply(const std::string& id);

    // --- participants ------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantRecord>> listParticipants() const;
    [[nodiscard]] core::Result<persistence::ParticipantRecord> addParticipant(std::string name, std::string timeZone);
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantAvailabilityRecord>>
    listAvailability(core::Instant from, core::Instant to) const;
    [[nodiscard]] core::Status addAvailability(persistence::ParticipantAvailabilityRecord record);
    [[nodiscard]] core::Status removeAvailability(const std::string& id);
    [[nodiscard]] core::Status archiveParticipant(const std::string& id);

    // --- coordination profiles --------------------------------------------
    // Empty participantId lists every participant's skills.
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantSkillRecord>>
    listParticipantSkills(const std::string& participantId = {}) const;
    [[nodiscard]] core::Result<persistence::ParticipantSkillRecord>
    addParticipantSkill(const std::string& participantId, const std::string& skill, int level);
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantRoleRecord>>
    listParticipantRoles(const std::string& participantId) const;
    [[nodiscard]] core::Status addParticipantRole(const std::string& participantId, const std::string& role);
    [[nodiscard]] core::Result<persistence::ParticipantCommitmentRecord>
    addCommitment(persistence::ParticipantCommitmentRecord record);
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantCommitmentRecord>>
    listCommitments(const std::string& participantId = {}) const;
    [[nodiscard]] core::Status removeCommitment(const std::string& id);
    [[nodiscard]] core::Result<persistence::ParticipantPreferenceRecord>
    setParticipantPreference(persistence::ParticipantPreferenceRecord record);
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantPreferenceRecord>>
    listParticipantPreferences() const;

    // --- tutoring requests and history ------------------------------------
    [[nodiscard]] core::Result<persistence::StudentRequestRecord>
    addStudentRequest(persistence::StudentRequestRecord record);
    [[nodiscard]] core::Result<std::vector<persistence::StudentRequestRecord>> listStudentRequests() const;
    [[nodiscard]] core::Status updateStudentRequest(persistence::StudentRequestRecord record);
    [[nodiscard]] core::Status removeStudentRequest(const std::string& id);
    [[nodiscard]] core::Result<std::vector<persistence::TutoringAssignmentRecord>> listTutoringAssignments() const;
    // Stores the assignment, marks its request scheduled and records the
    // declared burdens in one transaction.
    [[nodiscard]] core::Result<persistence::TutoringAssignmentRecord>
    applyTutoringAssignment(persistence::TutoringAssignmentRecord assignment,
                            std::vector<persistence::FairnessObservationRecord> observations);
    // Cancels the assignment and reopens its request, in one transaction.
    [[nodiscard]] core::Status cancelTutoringAssignment(const std::string& id);
    // Records a new assignment for the cancelled session's pair and window,
    // leaving the cancellation in the history.
    [[nodiscard]] core::Result<persistence::TutoringAssignmentRecord>
    reassignTutoringSession(const std::string& canceledId, core::Instant startsAt, core::Instant endsAt, int minutes,
                            const std::string& rationale);
    [[nodiscard]] core::Result<std::vector<persistence::FairnessObservationRecord>> listFairnessObservations() const;
    // Appends declared burden observations, e.g. after a meeting was scheduled.
    [[nodiscard]] core::Status
    addFairnessObservations(std::vector<persistence::FairnessObservationRecord> observations);

    // --- coordination groups and resources --------------------------------
    [[nodiscard]] core::Status
    replaceCoordinationGroups(const std::vector<persistence::CoordinationGroupRecord>& groups);
    [[nodiscard]] core::Result<std::vector<persistence::CoordinationGroupRecord>> listCoordinationGroups() const;
    [[nodiscard]] core::Result<persistence::ResourceRecord> addResource(persistence::ResourceRecord record);
    [[nodiscard]] core::Status archiveResource(const std::string& id);
    [[nodiscard]] core::Result<std::vector<persistence::ResourceRecord>> listResources() const;
    [[nodiscard]] core::Result<persistence::ResourceAvailabilityRecord>
    addResourceAvailability(persistence::ResourceAvailabilityRecord record);
    [[nodiscard]] core::Result<std::vector<persistence::ResourceAvailabilityRecord>>
    listResourceAvailability(core::Instant from, core::Instant to) const;
    [[nodiscard]] core::Status addResourceBookings(std::vector<persistence::ResourceBookingRecord> bookings);
    [[nodiscard]] core::Result<std::vector<persistence::ResourceBookingRecord>>
    listResourceBookings(core::Instant from, core::Instant to) const;

    // --- assessments and grade records -------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::AssessmentRecord>>
    listAssessments(const std::string& courseId) const;
    [[nodiscard]] core::Result<persistence::AssessmentRecord> addAssessment(persistence::AssessmentRecord record);
    [[nodiscard]] core::Status updateAssessment(const persistence::AssessmentRecord& record);
    [[nodiscard]] core::Result<std::vector<persistence::GradeRecordRecord>>
    listGradeRecords(const std::string& courseId) const;
    [[nodiscard]] core::Result<persistence::GradeRecordRecord> addGradeRecord(persistence::GradeRecordRecord record);
    // Used by an import revert: the row is deleted, not hidden.
    [[nodiscard]] core::Status removeAssessment(const std::string& id);
    [[nodiscard]] core::Status removeGradeRecord(const std::string& id);
    // Every stored recovery policy, across courses.
    [[nodiscard]] core::Result<std::vector<persistence::RecoveryPolicyRecord>> listRecoveryPolicies() const;

    // --- decision runs -----------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::DecisionRunRecord>> listDecisionRuns() const;
    [[nodiscard]] core::Result<std::vector<persistence::DecisionResultRecord>>
    listDecisionResults(const std::string& runId) const;

    // --- benefit models ----------------------------------------------------
    // A stored model is authoritative input: the desktop evaluates it, it is
    // never replaced by a hard-coded default when it exists.
    [[nodiscard]] core::Result<std::vector<persistence::BenefitModelRecord>> listBenefitModels() const;
    [[nodiscard]] core::Result<std::optional<persistence::BenefitModelRecord>>
    benefitModel(const std::string& id) const;
    [[nodiscard]] core::Result<persistence::BenefitModelRecord>
    saveBenefitModel(persistence::BenefitModelRecord record);
    [[nodiscard]] core::Status removeBenefitModel(const std::string& id);

    // --- sessions ----------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::PlannedSessionRecord>>
    listPlannedSessions(core::Instant from, core::Instant to) const;
    [[nodiscard]] core::Result<std::vector<persistence::ActualSessionRecord>>
    listActualSessions(core::Instant from, core::Instant to) const;
    [[nodiscard]] core::Result<std::optional<persistence::PlannedSessionRecord>>
    plannedSession(const std::string& id) const;
    [[nodiscard]] core::Result<persistence::ActualSessionRecord>
    startActualSession(const std::string& responsibilityId, std::optional<std::string> plannedSessionId,
                       core::Instant startedAt);
    [[nodiscard]] core::Status finishActualSession(const std::string& sessionId, core::Instant endedAt,
                                                   double progressFraction, const std::string& outcome);
    [[nodiscard]] core::Result<std::optional<persistence::ActualSessionRecord>> openActualSession() const;
    [[nodiscard]] core::Result<std::optional<persistence::ActualSessionRecord>>
    actualSession(const std::string& id) const;
    [[nodiscard]] core::Status updateActualSession(const persistence::ActualSessionRecord& record);
    [[nodiscard]] core::Status removeActualSession(const std::string& id);

    // Planned sessions are the future allocation. Editing, moving, splitting and
    // locking them never touches the recorded history.
    [[nodiscard]] core::Result<persistence::PlannedSessionRecord>
    addPlannedSession(persistence::PlannedSessionRecord record);
    [[nodiscard]] core::Status updatePlannedSession(const persistence::PlannedSessionRecord& record);

    // --- reminders ---------------------------------------------------------
    struct ReminderRecord {
        std::string id;
        std::optional<std::string> responsibilityId;
        std::optional<std::string> eventId;
        core::Instant remindAt{};
        std::string channel{"in_app"};
        std::string status{"pending"};
        core::Instant createdAt{};
        core::Instant updatedAt{};
    };
    [[nodiscard]] core::Result<std::vector<ReminderRecord>> listReminders(core::Instant from, core::Instant to) const;
    [[nodiscard]] core::Result<ReminderRecord> addReminder(ReminderRecord record);
    [[nodiscard]] core::Status updateReminder(const ReminderRecord& record);
    [[nodiscard]] core::Status removeReminder(const std::string& id);

    // --- follow-ups --------------------------------------------------------
    // A follow-up keeps an explicit state across restarts. Completing a
    // recurring follow-up stores the next occurrence in the same transaction.
    [[nodiscard]] core::Result<std::vector<persistence::FollowUpRecord>> listFollowUps(core::Instant from,
                                                                                       core::Instant to) const;
    [[nodiscard]] core::Result<std::vector<persistence::FollowUpRecord>> listOpenFollowUps() const;
    [[nodiscard]] core::Result<persistence::FollowUpRecord> addFollowUp(persistence::FollowUpRecord record);
    [[nodiscard]] core::Status transitionFollowUp(const std::string& id, const std::string& state, core::Instant at);
    [[nodiscard]] core::Status rescheduleFollowUp(const std::string& id, core::Instant dueAt);
    [[nodiscard]] core::Status removeFollowUp(const std::string& id);

    // --- grading policy ----------------------------------------------------
    struct GradingCategoryInfo {
        std::string name;
        double weight{0.0};
        std::optional<int> dropLowest;
    };
    [[nodiscard]] core::Result<std::vector<GradingCategoryInfo>>
    listGradingCategories(const std::string& courseId) const;
    [[nodiscard]] core::Result<std::string> gradingPolicyType(const std::string& courseId) const;

    // --- calibration -------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::CalibrationProposalRecord>> listCalibrationProposals() const;
    [[nodiscard]] core::Result<std::optional<persistence::CalibrationProposalRecord>>
    calibrationProposal(const std::string& id) const;
    [[nodiscard]] core::Status updateCalibrationProposal(const persistence::CalibrationProposalRecord& record);
    [[nodiscard]] core::Result<std::vector<persistence::DurationObservationRecord>> listDurationObservations() const;

    // --- preferences --------------------------------------------------------
    [[nodiscard]] core::Result<std::string> preference(const std::string& key, const std::string& fallback) const;
    [[nodiscard]] core::Status setPreference(const std::string& key, const std::string& value);

    // Declared metrics recorded for a responsibility. Absent means not
    // recorded; it never means zero.
    struct RecordedMetrics {
        std::optional<double> importance;
        std::optional<double> urgency;
        std::optional<double> estimatedEffortMinutes;
    };
    [[nodiscard]] core::Result<RecordedMetrics> recordedMetrics(const std::string& responsibilityId) const;
    [[nodiscard]] core::Status setRecordedMetric(const std::string& responsibilityId, const std::string& key,
                                                 double value, const std::string& unit);

private:
    Workspace(std::unique_ptr<persistence::Connection> connection, WorkspaceInfo info, StateRevision revision);

    [[nodiscard]] core::Status requireWritable() const;
    // Scenario metadata edits do not change the plan, so the edited scenario
    // keeps its baseline at the current revision.
    [[nodiscard]] core::Status rebaseScenario(const std::string& id);
    // Shared by apply and revert: `reverse` writes the stored old values and
    // checks that the workspace still holds the new ones.
    [[nodiscard]] core::Result<ScenarioApplyPlan> validateScenarioApplyFor(const std::string& id, bool reverse) const;
    [[nodiscard]] core::Status applyScenarioInternal(const std::string& id, bool reverse);

    std::unique_ptr<persistence::Connection> connection_;
    WorkspaceInfo info_;
    StateRevision revision_{StateRevision::initial()};
    UndoStack undoStack_;
};

} // namespace equilorien::application
