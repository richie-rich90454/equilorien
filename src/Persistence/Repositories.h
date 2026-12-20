#pragma once

#include "Core/Result.h"
#include "Persistence/Connection.h"
#include "Persistence/Records.h"

#include <cstdint>
#include <optional>
#include <string>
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

} // namespace equilorien::persistence
