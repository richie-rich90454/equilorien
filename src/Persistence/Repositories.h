#pragma once

#include "Core/Result.h"
#include "Persistence/Connection.h"
#include "Persistence/Records.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace equilorien::persistence {

// Repository conventions
// -----------------------
// - insert: fills generated fields (id when empty, timestamps) and returns the
//   stored record.
// - get: Result<optional<Record>>; nullopt means "no such row".
// - update: optimistic. Fails with ErrorCode::Conflict when the caller's
//   `revision` no longer matches the row; on success the revision is bumped.
// - remove: soft delete where the table has archival semantics.
// - list: stable ordering by created_at then id.

class PreferenceRepository {
public:
    explicit PreferenceRepository(Connection& connection) : connection_(&connection) {}

    core::Status upsert(PreferenceRecord& record);
    core::Result<std::optional<PreferenceRecord>> get(const std::string& key) const;
    core::Result<std::vector<PreferenceRecord>> list() const;
    core::Status remove(const std::string& key);

private:
    Connection* connection_;
};

class ResponsibilityRepository {
public:
    explicit ResponsibilityRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResponsibilityRecord> insert(ResponsibilityRecord record);
    core::Result<std::optional<ResponsibilityRecord>> get(const std::string& id) const;
    core::Result<Page<ResponsibilityRecord>> list(const std::string& statusFilter = {},
                                                  std::int64_t limit = 100, std::int64_t offset = 0) const;
    core::Status update(ResponsibilityRecord record);
    // Archives instead of deleting; history stays intact.
    core::Status archive(const std::string& id);
    // Hard delete for rows that were never referenced.
    core::Status remove(const std::string& id);

    // --- structure owned by one responsibility --------------------------------
    core::Result<std::vector<ResponsibilityDependencyRecord>> listDependencies(
        const std::string& responsibilityId) const;
    core::Result<ResponsibilityDependencyRecord> addDependency(ResponsibilityDependencyRecord record);
    core::Status removeDependency(const std::string& id);

    core::Result<std::vector<ResponsibilityComponentRecord>> listComponents(
        const std::string& responsibilityId) const;
    // Upsert keyed by (responsibility_id, name).
    core::Result<ResponsibilityComponentRecord> upsertComponent(ResponsibilityComponentRecord record);
    core::Status removeComponent(const std::string& id);

    core::Result<std::vector<ResponsibilityNoteRecord>> listNotes(const std::string& responsibilityId) const;
    core::Result<ResponsibilityNoteRecord> addNote(ResponsibilityNoteRecord record);
    core::Status updateNote(ResponsibilityNoteRecord record);
    core::Status removeNote(const std::string& id); // soft delete (deleted_at)

    core::Result<std::vector<ResponsibilityProfileRecord>> listProfiles(
        const std::string& responsibilityId) const;
    // Upsert keyed by (responsibility_id, name).
    core::Result<ResponsibilityProfileRecord> upsertProfile(ResponsibilityProfileRecord record);
    // A zero version means "next version for this profile".
    core::Result<ResponsibilityProfileVersionRecord> addProfileVersion(
        ResponsibilityProfileVersionRecord record);
    core::Result<std::vector<ResponsibilityProfileVersionRecord>> listProfileVersions(
        const std::string& profileId) const;
    core::Status removeProfile(const std::string& id);

private:
    Connection* connection_;
};

class CourseRepository {
public:
    explicit CourseRepository(Connection& connection) : connection_(&connection) {}

    core::Result<CourseRecord> insert(CourseRecord record);
    core::Result<std::optional<CourseRecord>> get(const std::string& id) const;
    core::Result<Page<CourseRecord>> list(std::int64_t limit = 100, std::int64_t offset = 0) const;
    core::Status update(CourseRecord record);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class CalendarEventRepository {
public:
    explicit CalendarEventRepository(Connection& connection) : connection_(&connection) {}

    core::Result<CalendarEventRecord> insert(CalendarEventRecord record);
    core::Result<std::optional<CalendarEventRecord>> get(const std::string& id) const;
    // Looks up a live event by its external ICS identity.
    core::Result<std::optional<CalendarEventRecord>> findByExternalIdentity(
        const std::string& calendarId, const std::string& uid,
        const std::string& recurrenceId = {}) const;
    core::Result<Page<CalendarEventRecord>> listInRange(core::Instant from, core::Instant to,
                                                       std::int64_t limit = 100, std::int64_t offset = 0) const;
    core::Status update(CalendarEventRecord record);
    core::Status remove(const std::string& id); // soft delete (deleted_at)

    // --- recurrence owned by one event ---------------------------------------
    core::Result<RecurrenceRuleRecord> addRecurrenceRule(RecurrenceRuleRecord record);
    core::Result<std::vector<RecurrenceRuleRecord>> listRecurrenceRules(const std::string& eventId) const;
    core::Status removeRecurrenceRule(const std::string& id);
    core::Result<RecurrenceExceptionRecord> addRecurrenceException(RecurrenceExceptionRecord record);
    core::Result<std::vector<RecurrenceExceptionRecord>> listRecurrenceExceptions(const std::string& ruleId) const;
    core::Status removeRecurrenceException(const std::string& id);

private:
    Connection* connection_;
};

// Returns the default calendar, creating it when `createIfMissing` is true.
core::Result<std::string> defaultCalendarId(Connection& connection, bool createIfMissing = true);

// --- responsibility metrics -------------------------------------------------
class ResponsibilityMetricRepository {
public:
    explicit ResponsibilityMetricRepository(Connection& connection) : connection_(&connection) {}

    // Upsert keyed by (responsibility_id, metric_key). A null numeric value
    // stays NULL: it is never coerced to 0.
    core::Result<ResponsibilityMetricRecord> upsert(ResponsibilityMetricRecord record);
    core::Result<std::vector<ResponsibilityMetricRecord>> listForResponsibility(
        const std::string& responsibilityId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- academics --------------------------------------------------------------
class AssessmentRepository {
public:
    explicit AssessmentRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AssessmentRecord> insert(AssessmentRecord record);
    core::Result<std::optional<AssessmentRecord>> get(const std::string& id) const;
    core::Result<std::vector<AssessmentRecord>> listByCourse(const std::string& courseId) const;
    core::Status update(AssessmentRecord record);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

    // --- components and attempts owned by one assessment ---------------------
    core::Result<std::vector<AssessmentComponentRecord>> listComponents(const std::string& assessmentId) const;
    core::Result<AssessmentComponentRecord> addComponent(AssessmentComponentRecord record);
    core::Status removeComponent(const std::string& id);

    core::Result<std::vector<AssessmentAttemptRecord>> listAttempts(const std::string& assessmentId) const;
    core::Result<AssessmentAttemptRecord> addAttempt(AssessmentAttemptRecord record);
    core::Status updateAttempt(AssessmentAttemptRecord record);
    core::Status removeAttempt(const std::string& id);

private:
    Connection* connection_;
};

class GradeRecordRepository {
public:
    explicit GradeRecordRepository(Connection& connection) : connection_(&connection) {}

    core::Result<GradeRecordRecord> insert(GradeRecordRecord record);
    core::Result<std::optional<GradeRecordRecord>> get(const std::string& id) const;
    core::Result<std::vector<GradeRecordRecord>> listRecordedByCourse(const std::string& courseId) const;
    core::Result<std::vector<GradeRecordRecord>> listAll(std::int64_t limit = 100000,
                                                        std::int64_t offset = 0) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- scenarios --------------------------------------------------------------
class ScenarioRepository {
public:
    explicit ScenarioRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ScenarioRecord> insert(ScenarioRecord record);
    core::Result<std::optional<ScenarioRecord>> get(const std::string& id) const;
    core::Result<std::vector<ScenarioRecord>> list() const;
    core::Status update(ScenarioRecord record);
    core::Status rename(const std::string& id, const std::string& name, std::int64_t expectedRevision);
    // Copies the scenario metadata (not its changes) under a new id.
    core::Result<ScenarioRecord> duplicate(const std::string& id);
    // Deletes the scenario; its changes cascade.
    core::Status discard(const std::string& id);

    // --- results and plan references owned by one scenario -------------------
    core::Result<ScenarioResultRecord> addResult(ScenarioResultRecord record);
    core::Result<std::vector<ScenarioResultRecord>> listResults(const std::string& scenarioId) const;
    core::Status removeResult(const std::string& id);
    core::Result<ScenarioPlanReferenceRecord> addPlanReference(ScenarioPlanReferenceRecord record);
    core::Result<std::vector<ScenarioPlanReferenceRecord>> listPlanReferences(
        const std::string& scenarioId) const;
    core::Status removePlanReference(const std::string& id);

private:
    Connection* connection_;
};

class ScenarioChangeRepository {
public:
    explicit ScenarioChangeRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ScenarioChangeRecord> insert(ScenarioChangeRecord record);
    core::Result<std::vector<ScenarioChangeRecord>> listForScenario(const std::string& scenarioId) const;
    // All-or-nothing: deletes the existing changes and writes the new set in
    // one transaction. On any failure the previous set is untouched.
    core::Status replaceForScenario(const std::string& scenarioId, std::vector<ScenarioChangeRecord> changes);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- participants -----------------------------------------------------------
class ParticipantRepository {
public:
    explicit ParticipantRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ParticipantRecord> insert(ParticipantRecord record);
    core::Result<std::optional<ParticipantRecord>> get(const std::string& id) const;
    core::Result<std::vector<ParticipantRecord>> list() const;
    core::Status update(ParticipantRecord record);
    core::Status archive(const std::string& id);

private:
    Connection* connection_;
};

class ParticipantAvailabilityRepository {
public:
    explicit ParticipantAvailabilityRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ParticipantAvailabilityRecord> insert(ParticipantAvailabilityRecord record);
    core::Result<std::optional<ParticipantAvailabilityRecord>> get(const std::string& id) const;
    core::Status update(ParticipantAvailabilityRecord record);
    core::Status remove(const std::string& id);
    // Half-open overlap: starts_at < to AND ends_at > from.
    core::Result<std::vector<ParticipantAvailabilityRecord>> listOverlapping(core::Instant from,
                                                                             core::Instant to) const;

private:
    Connection* connection_;
};

// --- sessions ---------------------------------------------------------------
class PlannedSessionRepository {
public:
    explicit PlannedSessionRepository(Connection& connection) : connection_(&connection) {}

    core::Result<PlannedSessionRecord> insert(PlannedSessionRecord record);
    core::Result<std::optional<PlannedSessionRecord>> get(const std::string& id) const;
    core::Result<std::vector<PlannedSessionRecord>> listInRange(core::Instant from, core::Instant to) const;
    core::Status update(PlannedSessionRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ActualSessionRepository {
public:
    explicit ActualSessionRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ActualSessionRecord> insert(ActualSessionRecord record);
    core::Result<std::optional<ActualSessionRecord>> get(const std::string& id) const;
    core::Result<std::vector<ActualSessionRecord>> listInRange(core::Instant from, core::Instant to) const;
    core::Result<EffortTotals> effortTotals(core::Instant from, core::Instant to) const;
    core::Status update(ActualSessionRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- decisions --------------------------------------------------------------
class DecisionRunRepository {
public:
    explicit DecisionRunRepository(Connection& connection) : connection_(&connection) {}

    core::Result<DecisionRunRecord> insert(DecisionRunRecord record);
    core::Result<std::optional<DecisionRunRecord>> get(const std::string& id) const;
    core::Result<std::vector<DecisionRunRecord>> list() const;
    core::Status update(DecisionRunRecord record);
    core::Status remove(const std::string& id);

    // --- assumptions recorded with one run -----------------------------------
    core::Result<DecisionAssumptionRecord> addAssumption(DecisionAssumptionRecord record);
    core::Result<std::vector<DecisionAssumptionRecord>> listAssumptions(const std::string& runId) const;
    core::Status removeAssumption(const std::string& id);

private:
    Connection* connection_;
};

class DecisionResultRepository {
public:
    explicit DecisionResultRepository(Connection& connection) : connection_(&connection) {}

    // Creates the option from optionLabel when optionId is empty, then stores
    // the scored result. (run_id, option_id) is unique.
    core::Result<DecisionResultRecord> insert(DecisionResultRecord record);
    core::Result<std::optional<DecisionResultRecord>> get(const std::string& id) const;
    core::Result<std::vector<DecisionResultRecord>> listByRun(const std::string& runId) const;

    // --- explanations attached to one result ---------------------------------
    core::Result<DecisionExplanationRecord> addExplanation(DecisionExplanationRecord record);
    core::Result<std::vector<DecisionExplanationRecord>> listExplanations(const std::string& resultId) const;
    core::Status removeExplanation(const std::string& id);

private:
    Connection* connection_;
};

// --- models -----------------------------------------------------------------
class BenefitModelRepository {
public:
    explicit BenefitModelRepository(Connection& connection) : connection_(&connection) {}

    core::Result<BenefitModelRecord> insert(BenefitModelRecord record);
    core::Result<std::optional<BenefitModelRecord>> get(const std::string& id) const;
    core::Result<std::optional<BenefitModelRecord>> findByKey(const std::string& modelKey) const;
    core::Result<std::vector<BenefitModelRecord>> list() const;
    core::Status update(BenefitModelRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- follow-ups -------------------------------------------------------------
class FollowUpRepository {
public:
    explicit FollowUpRepository(Connection& connection) : connection_(&connection) {}

    core::Result<FollowUpRecord> insert(FollowUpRecord record);
    core::Result<std::optional<FollowUpRecord>> get(const std::string& id) const;
    // Half-open [from, to) on due_at.
    core::Result<std::vector<FollowUpRecord>> listInRange(core::Instant from, core::Instant to) const;
    // Pending and acknowledged follow-ups, earliest due first.
    core::Result<std::vector<FollowUpRecord>> listOpen() const;
    // Optimistic: fails with Conflict on a stale revision and bumps it.
    core::Status update(FollowUpRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- coordination profiles -------------------------------------------------
class ParticipantRoleRepository {
public:
    explicit ParticipantRoleRepository(Connection& connection) : connection_(&connection) {}

    // Finds the role by name or creates it; assignment is idempotent.
    core::Result<ParticipantRoleRecord> ensure(const std::string& name, const std::string& description = {});
    core::Result<std::vector<ParticipantRoleRecord>> list() const;
    core::Result<std::vector<ParticipantRoleRecord>> listForParticipant(const std::string& participantId) const;
    core::Status assign(const std::string& participantId, const std::string& roleId);
    core::Status unassign(const std::string& participantId, const std::string& roleId);

private:
    Connection* connection_;
};

class ParticipantSkillRepository {
public:
    explicit ParticipantSkillRepository(Connection& connection) : connection_(&connection) {}

    // Upsert keyed by (participant_id, skill): the declared level is replaced.
    core::Result<ParticipantSkillRecord> upsert(ParticipantSkillRecord record);
    core::Result<std::vector<ParticipantSkillRecord>> listForParticipant(const std::string& participantId) const;
    core::Result<std::vector<ParticipantSkillRecord>> listAll() const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ParticipantCommitmentRepository {
public:
    explicit ParticipantCommitmentRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ParticipantCommitmentRecord> insert(ParticipantCommitmentRecord record);
    core::Result<std::optional<ParticipantCommitmentRecord>> get(const std::string& id) const;
    core::Result<std::vector<ParticipantCommitmentRecord>> listForParticipant(
        const std::string& participantId) const;
    core::Result<std::vector<ParticipantCommitmentRecord>> listAll() const;
    core::Status update(ParticipantCommitmentRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ParticipantPreferenceRepository {
public:
    explicit ParticipantPreferenceRepository(Connection& connection) : connection_(&connection) {}

    // Upsert keyed by participant_id.
    core::Result<ParticipantPreferenceRecord> upsert(ParticipantPreferenceRecord record);
    core::Result<std::optional<ParticipantPreferenceRecord>> get(const std::string& participantId) const;
    core::Result<std::vector<ParticipantPreferenceRecord>> list() const;
    core::Status remove(const std::string& participantId);

private:
    Connection* connection_;
};

class StudentRequestRepository {
public:
    explicit StudentRequestRepository(Connection& connection) : connection_(&connection) {}

    core::Result<StudentRequestRecord> insert(StudentRequestRecord record);
    core::Result<std::optional<StudentRequestRecord>> get(const std::string& id) const;
    core::Result<std::vector<StudentRequestRecord>> listAll() const;
    core::Result<std::vector<StudentRequestRecord>> listOpen() const;
    core::Result<std::optional<StudentRequestRecord>> findOpenForStudent(const std::string& studentId) const;
    core::Status update(StudentRequestRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class TutoringAssignmentRepository {
public:
    explicit TutoringAssignmentRepository(Connection& connection) : connection_(&connection) {}

    core::Result<TutoringAssignmentRecord> insert(TutoringAssignmentRecord record);
    core::Result<std::optional<TutoringAssignmentRecord>> get(const std::string& id) const;
    core::Result<std::vector<TutoringAssignmentRecord>> listAll() const;
    core::Result<std::vector<TutoringAssignmentRecord>> listByState(const std::string& state) const;
    core::Result<std::vector<TutoringAssignmentRecord>> listForPair(const std::string& tutorId,
                                                                    const std::string& studentId) const;
    core::Status update(TutoringAssignmentRecord record);

private:
    Connection* connection_;
};

// --- resources --------------------------------------------------------------
class ResourceRepository {
public:
    explicit ResourceRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResourceRecord> insert(ResourceRecord record);
    core::Result<std::optional<ResourceRecord>> get(const std::string& id) const;
    core::Result<std::vector<ResourceRecord>> list() const;
    core::Status update(ResourceRecord record);
    core::Status archive(const std::string& id);

private:
    Connection* connection_;
};

class ResourceAvailabilityRepository {
public:
    explicit ResourceAvailabilityRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResourceAvailabilityRecord> insert(ResourceAvailabilityRecord record);
    core::Result<std::vector<ResourceAvailabilityRecord>> listOverlapping(core::Instant from,
                                                                         core::Instant to) const;
    core::Result<std::vector<ResourceAvailabilityRecord>> listForResource(const std::string& resourceId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ResourceBookingRepository {
public:
    explicit ResourceBookingRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResourceBookingRecord> insert(ResourceBookingRecord record);
    core::Result<std::vector<ResourceBookingRecord>> listOverlapping(core::Instant from, core::Instant to) const;
    core::Result<std::vector<ResourceBookingRecord>> listForResource(const std::string& resourceId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- fairness ---------------------------------------------------------------
class FairnessObservationRepository {
public:
    explicit FairnessObservationRepository(Connection& connection) : connection_(&connection) {}

    core::Result<FairnessObservationRecord> insert(FairnessObservationRecord record);
    core::Result<std::vector<FairnessObservationRecord>> listAll() const;
    core::Result<std::vector<FairnessObservationRecord>> listForParticipant(
        const std::string& participantId) const;

private:
    Connection* connection_;
};

// --- coordination groups ----------------------------------------------------
class CoordinationGroupRepository {
public:
    explicit CoordinationGroupRepository(Connection& connection) : connection_(&connection) {}

    // Writes all groups and their members in one transaction. An empty list
    // still succeeds; existing groups are replaced only when `replace` is true.
    core::Status replaceAll(const std::vector<CoordinationGroupRecord>& groups);
    core::Result<std::vector<CoordinationGroupRecord>> list() const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- coordination requests --------------------------------------------------
// A meeting/coordination request with its per-participant responses,
// requirements and confirmed assignments.
class CoordinationRequestRepository {
public:
    explicit CoordinationRequestRepository(Connection& connection) : connection_(&connection) {}

    core::Result<CoordinationRequestRecord> insert(CoordinationRequestRecord record);
    core::Result<std::optional<CoordinationRequestRecord>> get(const std::string& id) const;
    core::Result<std::vector<CoordinationRequestRecord>> list() const;
    core::Status update(CoordinationRequestRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class CoordinationResponseRepository {
public:
    explicit CoordinationResponseRepository(Connection& connection) : connection_(&connection) {}

    // Upsert keyed by (request_id, participant_id).
    core::Result<CoordinationResponseRecord> upsert(CoordinationResponseRecord record);
    core::Result<std::vector<CoordinationResponseRecord>> listForRequest(const std::string& requestId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class MeetingRequirementRepository {
public:
    explicit MeetingRequirementRepository(Connection& connection) : connection_(&connection) {}

    core::Result<MeetingRequirementRecord> insert(MeetingRequirementRecord record);
    core::Result<std::vector<MeetingRequirementRecord>> listForRequest(const std::string& requestId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ParticipantAssignmentRepository {
public:
    explicit ParticipantAssignmentRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ParticipantAssignmentRecord> insert(ParticipantAssignmentRecord record);
    core::Result<std::vector<ParticipantAssignmentRecord>> listForRequest(const std::string& requestId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- calibration ------------------------------------------------------------
class DurationObservationRepository {
public:
    explicit DurationObservationRepository(Connection& connection) : connection_(&connection) {}

    core::Result<DurationObservationRecord> insert(DurationObservationRecord record);
    core::Result<std::vector<DurationObservationRecord>> listForResponsibility(
        const std::optional<std::string>& responsibilityId = std::nullopt) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class CalibrationProposalRepository {
public:
    explicit CalibrationProposalRepository(Connection& connection) : connection_(&connection) {}

    core::Result<CalibrationProposalRecord> insert(CalibrationProposalRecord record);
    core::Result<std::optional<CalibrationProposalRecord>> get(const std::string& id) const;
    core::Result<std::vector<CalibrationProposalRecord>> listByModel(const std::string& calibrationModelId) const;
    // Optimistic; use it for state transitions (submitted/accepted/rejected/...).
    core::Status update(CalibrationProposalRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- workspace --------------------------------------------------------------
// The workspace row is the database's own identity, not a user entity; the
// repository exposes it plus the metadata key/value bag. There is exactly one
// workspace row per database.
class WorkspaceRepository {
public:
    explicit WorkspaceRepository(Connection& connection) : connection_(&connection) {}

    // Returns the workspace row, creating it on first use.
    core::Result<WorkspaceRecord> ensure(const std::string& name,
                                         const std::string& defaultTimeZone = "UTC");
    core::Result<std::optional<WorkspaceRecord>> get() const;
    core::Status update(WorkspaceRecord record);

    core::Status setMetadata(const std::string& key, const std::string& value);
    core::Result<std::optional<WorkspaceMetadataRecord>> getMetadata(const std::string& key) const;
    core::Result<std::vector<WorkspaceMetadataRecord>> listMetadata() const;
    core::Status removeMetadata(const std::string& key);

private:
    Connection* connection_;
};

// --- responsibility taxonomy ------------------------------------------------
class ResponsibilityTypeRepository {
public:
    explicit ResponsibilityTypeRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResponsibilityTypeRecord> insert(ResponsibilityTypeRecord record);
    core::Result<std::optional<ResponsibilityTypeRecord>> get(const std::string& id) const;
    core::Result<std::vector<ResponsibilityTypeRecord>> list(bool includeArchived = false) const;
    core::Status update(ResponsibilityTypeRecord record);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ResponsibilityCategoryRepository {
public:
    explicit ResponsibilityCategoryRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResponsibilityCategoryRecord> insert(ResponsibilityCategoryRecord record);
    core::Result<std::optional<ResponsibilityCategoryRecord>> get(const std::string& id) const;
    core::Result<std::vector<ResponsibilityCategoryRecord>> list(bool includeArchived = false) const;
    core::Status update(ResponsibilityCategoryRecord record);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ResponsibilityDomainRepository {
public:
    explicit ResponsibilityDomainRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResponsibilityDomainRecord> insert(ResponsibilityDomainRecord record);
    core::Result<std::optional<ResponsibilityDomainRecord>> get(const std::string& id) const;
    core::Result<std::vector<ResponsibilityDomainRecord>> list(bool includeArchived = false) const;
    core::Status update(ResponsibilityDomainRecord record);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- projects ---------------------------------------------------------------
class ProjectRepository {
public:
    explicit ProjectRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ProjectRecord> insert(ProjectRecord record);
    core::Result<std::optional<ProjectRecord>> get(const std::string& id) const;
    core::Result<std::vector<ProjectRecord>> list(const std::string& statusFilter = {},
                                                  bool includeArchived = false) const;
    core::Status update(ProjectRecord record);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class MilestoneRepository {
public:
    explicit MilestoneRepository(Connection& connection) : connection_(&connection) {}

    core::Result<MilestoneRecord> insert(MilestoneRecord record);
    core::Result<std::optional<MilestoneRecord>> get(const std::string& id) const;
    core::Result<std::vector<MilestoneRecord>> listByProject(const std::string& projectId) const;
    core::Status update(MilestoneRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class DeliverableRepository {
public:
    explicit DeliverableRepository(Connection& connection) : connection_(&connection) {}

    core::Result<DeliverableRecord> insert(DeliverableRecord record);
    core::Result<std::optional<DeliverableRecord>> get(const std::string& id) const;
    core::Result<std::vector<DeliverableRecord>> listByProject(const std::string& projectId) const;
    core::Status update(DeliverableRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class AcceptanceCriterionRepository {
public:
    explicit AcceptanceCriterionRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AcceptanceCriterionRecord> insert(AcceptanceCriterionRecord record);
    core::Result<std::vector<AcceptanceCriterionRecord>> listForDeliverable(const std::string& deliverableId) const;
    core::Status update(AcceptanceCriterionRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- calendars and availability ---------------------------------------------
class CalendarRepository {
public:
    explicit CalendarRepository(Connection& connection) : connection_(&connection) {}

    core::Result<CalendarRecord> insert(CalendarRecord record);
    core::Result<std::optional<CalendarRecord>> get(const std::string& id) const;
    core::Result<std::vector<CalendarRecord>> list(bool includeArchived = false) const;
    core::Status update(CalendarRecord record);
    // Makes this calendar the only default, in one transaction.
    core::Status setDefault(const std::string& id);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class AvailabilityWindowRepository {
public:
    explicit AvailabilityWindowRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AvailabilityWindowRecord> insert(AvailabilityWindowRecord record);
    core::Result<std::optional<AvailabilityWindowRecord>> get(const std::string& id) const;
    core::Result<std::vector<AvailabilityWindowRecord>> listAll() const;
    core::Result<std::vector<AvailabilityWindowRecord>> listForCalendar(const std::string& calendarId) const;
    core::Status update(AvailabilityWindowRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class TimeConstraintRepository {
public:
    explicit TimeConstraintRepository(Connection& connection) : connection_(&connection) {}

    core::Result<TimeConstraintRecord> insert(TimeConstraintRecord record);
    core::Result<std::optional<TimeConstraintRecord>> get(const std::string& id) const;
    core::Result<std::vector<TimeConstraintRecord>> listForResponsibility(
        const std::string& responsibilityId) const;
    // Half-open overlap: starts_at < to AND ends_at > from.
    core::Result<std::vector<TimeConstraintRecord>> listOverlapping(core::Instant from,
                                                                    core::Instant to) const;
    core::Status update(TimeConstraintRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class ProtectedWindowRepository {
public:
    explicit ProtectedWindowRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ProtectedWindowRecord> insert(ProtectedWindowRecord record);
    core::Result<std::optional<ProtectedWindowRecord>> get(const std::string& id) const;
    core::Result<std::vector<ProtectedWindowRecord>> listAll() const;
    core::Result<std::vector<ProtectedWindowRecord>> listOverlapping(core::Instant from,
                                                                     core::Instant to) const;
    core::Status update(ProtectedWindowRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- appointments and deadlines ---------------------------------------------
// An appointment is a commitment at an agreed time; its participants are part
// of it and are written in the same transaction as the appointment itself.
class AppointmentRepository {
public:
    explicit AppointmentRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AppointmentRecord> insert(AppointmentRecord record);
    core::Result<std::optional<AppointmentRecord>> get(const std::string& id) const;
    core::Result<std::vector<AppointmentRecord>> listInRange(core::Instant from, core::Instant to) const;
    core::Status update(AppointmentRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// A deadline is attached to a subject (a responsibility, assessment, project
// or submission) and is listed by that subject. It is not the subject itself.
class DeadlineRepository {
public:
    explicit DeadlineRepository(Connection& connection) : connection_(&connection) {}

    core::Result<DeadlineRecord> insert(DeadlineRecord record);
    core::Result<std::optional<DeadlineRecord>> get(const std::string& id) const;
    core::Result<std::vector<DeadlineRecord>> listForSubject(const std::string& subjectKind,
                                                             const std::string& subjectId) const;
    core::Result<std::vector<DeadlineRecord>> listUpTo(core::Instant limit) const;
    core::Status update(DeadlineRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- plans ------------------------------------------------------------------
// A plan owns its ordered entries and its revision history: none of them has
// meaning outside the plan, so they are exposed through this one aggregate.
class PlanRepository {
public:
    explicit PlanRepository(Connection& connection) : connection_(&connection) {}

    core::Result<PlanRecord> insert(PlanRecord record);
    core::Result<std::optional<PlanRecord>> get(const std::string& id) const;
    core::Result<std::vector<PlanRecord>> list() const;
    core::Status update(PlanRecord record);
    core::Status archive(const std::string& id);
    core::Status remove(const std::string& id);

    core::Result<PlanEntryRecord> addEntry(PlanEntryRecord record);
    core::Result<std::vector<PlanEntryRecord>> listEntries(const std::string& planId) const;
    core::Status removeEntry(const std::string& id);

    // A zero revision means "next revision for this plan".
    core::Result<ScheduleRevisionRecord> addRevision(ScheduleRevisionRecord record);
    core::Result<std::vector<ScheduleRevisionRecord>> listRevisions(const std::string& planId) const;

private:
    Connection* connection_;
};

class ReminderRepository {
public:
    explicit ReminderRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ReminderRecord> insert(ReminderRecord record);
    core::Result<std::optional<ReminderRecord>> get(const std::string& id) const;
    // Pending reminders due at or before `upTo`, earliest first.
    core::Result<std::vector<ReminderRecord>> listDue(core::Instant upTo) const;
    core::Status update(ReminderRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- academic structure -----------------------------------------------------
class AcademicTermRepository {
public:
    explicit AcademicTermRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AcademicTermRecord> insert(AcademicTermRecord record);
    core::Result<std::optional<AcademicTermRecord>> get(const std::string& id) const;
    core::Result<std::vector<AcademicTermRecord>> list() const;
    core::Status update(AcademicTermRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// A grading policy owns its categories and each category its components.
class GradingPolicyRepository {
public:
    explicit GradingPolicyRepository(Connection& connection) : connection_(&connection) {}

    core::Result<GradingPolicyRecord> insert(GradingPolicyRecord record);
    core::Result<std::optional<GradingPolicyRecord>> get(const std::string& id) const;
    core::Result<std::vector<GradingPolicyRecord>> listByCourse(const std::string& courseId) const;
    core::Status update(GradingPolicyRecord record);
    core::Status remove(const std::string& id);

    core::Result<GradingCategoryRecord> upsertCategory(GradingCategoryRecord record);
    core::Result<std::vector<GradingCategoryRecord>> listCategories(const std::string& policyId) const;
    core::Status removeCategory(const std::string& id);

    core::Result<GradingComponentRecord> upsertComponent(GradingComponentRecord record);
    core::Result<std::vector<GradingComponentRecord>> listComponents(const std::string& categoryId) const;
    core::Status removeComponent(const std::string& id);

private:
    Connection* connection_;
};

class RecoveryPolicyRepository {
public:
    explicit RecoveryPolicyRepository(Connection& connection) : connection_(&connection) {}

    core::Result<RecoveryPolicyRecord> insert(RecoveryPolicyRecord record);
    core::Result<std::optional<RecoveryPolicyRecord>> get(const std::string& id) const;
    core::Result<std::vector<RecoveryPolicyRecord>> listByCourse(const std::string& courseId) const;
    core::Status update(RecoveryPolicyRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class AcademicGoalRepository {
public:
    explicit AcademicGoalRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AcademicGoalRecord> insert(AcademicGoalRecord record);
    core::Result<std::optional<AcademicGoalRecord>> get(const std::string& id) const;
    core::Result<std::vector<AcademicGoalRecord>> list() const;
    core::Status update(AcademicGoalRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// A topic owns its prerequisite graph and the links to the assessments that
// test it.
class TopicRepository {
public:
    explicit TopicRepository(Connection& connection) : connection_(&connection) {}

    core::Result<TopicRecord> insert(TopicRecord record);
    core::Result<std::optional<TopicRecord>> get(const std::string& id) const;
    core::Result<std::vector<TopicRecord>> listByCourse(const std::string& courseId) const;
    core::Status update(TopicRecord record);
    core::Status remove(const std::string& id);

    core::Status addPrerequisite(const std::string& topicId, const std::string& prerequisiteTopicId);
    core::Result<std::vector<std::string>> listPrerequisites(const std::string& topicId) const;
    core::Status removePrerequisite(const std::string& topicId, const std::string& prerequisiteTopicId);

    // Upsert keyed by (assessment_id, topic_id).
    core::Status linkAssessment(const std::string& assessmentId, const std::string& topicId,
                                double weight = 1.0);
    core::Result<std::vector<std::pair<std::string, double>>> listTopicsForAssessment(
        const std::string& assessmentId) const;
    core::Status unlinkAssessment(const std::string& assessmentId, const std::string& topicId);

private:
    Connection* connection_;
};

class MasteryObservationRepository {
public:
    explicit MasteryObservationRepository(Connection& connection) : connection_(&connection) {}

    core::Result<MasteryObservationRecord> insert(MasteryObservationRecord record);
    core::Result<std::vector<MasteryObservationRecord>> listForTopic(const std::string& topicId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

class PreparationObservationRepository {
public:
    explicit PreparationObservationRepository(Connection& connection) : connection_(&connection) {}

    core::Result<PreparationObservationRecord> insert(PreparationObservationRecord record);
    core::Result<std::vector<PreparationObservationRecord>> listForTopic(const std::string& topicId) const;
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- model catalog ----------------------------------------------------------
class MetricDefinitionRepository {
public:
    explicit MetricDefinitionRepository(Connection& connection) : connection_(&connection) {}

    core::Result<MetricDefinitionRecord> insert(MetricDefinitionRecord record);
    core::Result<std::optional<MetricDefinitionRecord>> get(const std::string& id) const;
    core::Result<std::optional<MetricDefinitionRecord>> findByKey(const std::string& metricKey) const;
    core::Result<std::vector<MetricDefinitionRecord>> list() const;
    core::Status update(MetricDefinitionRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// duration_models, consequence_models and recovery_models differ only in what
// their formulas mean, not in their columns; one typed repository over the
// three tables avoids three identical copies. benefit_models keeps its own
// repository because it is also read by the benefit workflow.
class ModelCatalogRepository {
public:
    explicit ModelCatalogRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ModelDefinitionRecord> insert(ModelKind kind, ModelDefinitionRecord record);
    core::Result<std::optional<ModelDefinitionRecord>> get(ModelKind kind, const std::string& id) const;
    core::Result<std::optional<ModelDefinitionRecord>> findByKey(ModelKind kind,
                                                                 const std::string& modelKey) const;
    core::Result<std::vector<ModelDefinitionRecord>> list(ModelKind kind) const;
    core::Status update(ModelKind kind, ModelDefinitionRecord record);
    core::Status remove(ModelKind kind, const std::string& id);

private:
    Connection* connection_;
};

class DecisionPreferenceRepository {
public:
    explicit DecisionPreferenceRepository(Connection& connection) : connection_(&connection) {}

    core::Result<DecisionPreferenceRecord> insert(DecisionPreferenceRecord record);
    core::Result<std::optional<DecisionPreferenceRecord>> get(const std::string& id) const;
    core::Result<std::optional<DecisionPreferenceRecord>> findByName(const std::string& name) const;
    core::Result<std::vector<DecisionPreferenceRecord>> list() const;
    core::Status update(DecisionPreferenceRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// --- allocation -------------------------------------------------------------
class ResourceBudgetRepository {
public:
    explicit ResourceBudgetRepository(Connection& connection) : connection_(&connection) {}

    core::Result<ResourceBudgetRecord> insert(ResourceBudgetRecord record);
    core::Result<std::optional<ResourceBudgetRecord>> get(const std::string& id) const;
    core::Result<std::vector<ResourceBudgetRecord>> list() const;
    core::Status update(ResourceBudgetRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

// An allocation run owns its entries and candidate alternatives.
class AllocationRunRepository {
public:
    explicit AllocationRunRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AllocationRunRecord> insert(AllocationRunRecord record);
    core::Result<std::optional<AllocationRunRecord>> get(const std::string& id) const;
    core::Result<std::vector<AllocationRunRecord>> list() const;
    core::Status update(AllocationRunRecord record);
    core::Status remove(const std::string& id);

    core::Result<AllocationEntryRecord> addEntry(AllocationEntryRecord record);
    core::Result<std::vector<AllocationEntryRecord>> listEntries(const std::string& runId) const;
    core::Status removeEntry(const std::string& id);

    core::Result<AllocationAlternativeRecord> addAlternative(AllocationAlternativeRecord record);
    core::Result<std::vector<AllocationAlternativeRecord>> listAlternatives(const std::string& runId) const;
    core::Status removeAlternative(const std::string& id);

private:
    Connection* connection_;
};

class CalibrationModelRepository {
public:
    explicit CalibrationModelRepository(Connection& connection) : connection_(&connection) {}

    core::Result<CalibrationModelRecord> insert(CalibrationModelRecord record);
    core::Result<std::optional<CalibrationModelRecord>> get(const std::string& id) const;
    core::Result<std::optional<CalibrationModelRecord>> findByKey(const std::string& modelKey) const;
    core::Result<std::vector<CalibrationModelRecord>> list() const;
    core::Status update(CalibrationModelRecord record);
    core::Status remove(const std::string& id);

private:
    Connection* connection_;
};

} // namespace equilorien::persistence
