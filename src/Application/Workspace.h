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
    static core::Result<std::unique_ptr<Workspace>> open(
        const std::string& path,
        bool readOnly = false,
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
    [[nodiscard]] core::Result<std::vector<responsibilities::Responsibility>> listResponsibilities(
        std::int64_t limit = 500) const;
    [[nodiscard]] core::Result<responsibilities::Responsibility> addResponsibility(
        responsibilities::Responsibility responsibility);
    [[nodiscard]] core::Status updateResponsibility(const responsibilities::Responsibility& responsibility);
    [[nodiscard]] core::Status archiveResponsibility(const std::string& id);

    // --- academic records ---------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::CourseRecord>> listCourses(std::int64_t limit = 500) const;
    [[nodiscard]] core::Result<persistence::CourseRecord> addCourse(persistence::CourseRecord course);

    // --- calendar -----------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::CalendarEventRecord>> listEvents(
        core::Instant from,
        core::Instant to,
        std::int64_t limit = 500) const;
    [[nodiscard]] core::Result<persistence::CalendarEventRecord> addEvent(persistence::CalendarEventRecord event);

    // --- scenarios ---------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::ScenarioRecord>> listScenarios() const;
    // Records the current state revision as the scenario's baseline.
    [[nodiscard]] core::Result<persistence::ScenarioRecord> createScenario(std::string name);
    [[nodiscard]] core::Status renameScenario(const std::string& id, const std::string& name);
    [[nodiscard]] core::Result<persistence::ScenarioRecord> duplicateScenario(const std::string& id);
    [[nodiscard]] core::Status discardScenario(const std::string& id);
    [[nodiscard]] core::Result<std::vector<persistence::ScenarioChangeRecord>> listScenarioChanges(
        const std::string& scenarioId) const;
    [[nodiscard]] core::Status replaceScenarioChanges(
        const std::string& scenarioId,
        std::vector<persistence::ScenarioChangeRecord> changes);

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

    // --- participants ------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantRecord>> listParticipants() const;
    [[nodiscard]] core::Result<persistence::ParticipantRecord> addParticipant(
        std::string name,
        std::string timeZone);
    [[nodiscard]] core::Result<std::vector<persistence::ParticipantAvailabilityRecord>> listAvailability(
        core::Instant from,
        core::Instant to) const;
    [[nodiscard]] core::Status addAvailability(persistence::ParticipantAvailabilityRecord record);

    // --- assessments and grade records -------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::AssessmentRecord>> listAssessments(
        const std::string& courseId) const;
    [[nodiscard]] core::Result<persistence::AssessmentRecord> addAssessment(
        persistence::AssessmentRecord record);
    [[nodiscard]] core::Result<std::vector<persistence::GradeRecordRecord>> listGradeRecords(
        const std::string& courseId) const;
    [[nodiscard]] core::Result<persistence::GradeRecordRecord> addGradeRecord(
        persistence::GradeRecordRecord record);

    // --- decision runs -----------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::DecisionRunRecord>> listDecisionRuns() const;
    [[nodiscard]] core::Result<std::vector<persistence::DecisionResultRecord>> listDecisionResults(
        const std::string& runId) const;

    // --- sessions ----------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::PlannedSessionRecord>> listPlannedSessions(
        core::Instant from,
        core::Instant to) const;
    [[nodiscard]] core::Result<std::vector<persistence::ActualSessionRecord>> listActualSessions(
        core::Instant from,
        core::Instant to) const;
    [[nodiscard]] core::Result<std::optional<persistence::PlannedSessionRecord>> plannedSession(
        const std::string& id) const;
    [[nodiscard]] core::Result<persistence::ActualSessionRecord> startActualSession(
        const std::string& responsibilityId,
        std::optional<std::string> plannedSessionId,
        core::Instant startedAt);
    [[nodiscard]] core::Status finishActualSession(
        const std::string& sessionId,
        core::Instant endedAt,
        double progressFraction,
        const std::string& outcome);
    [[nodiscard]] core::Result<std::optional<persistence::ActualSessionRecord>> openActualSession() const;

    // --- calibration -------------------------------------------------------
    [[nodiscard]] core::Result<std::vector<persistence::CalibrationProposalRecord>>
    listCalibrationProposals() const;
    [[nodiscard]] core::Result<std::optional<persistence::CalibrationProposalRecord>> calibrationProposal(
        const std::string& id) const;
    [[nodiscard]] core::Status updateCalibrationProposal(
        const persistence::CalibrationProposalRecord& record);
    [[nodiscard]] core::Result<std::vector<persistence::DurationObservationRecord>>
    listDurationObservations() const;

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
    [[nodiscard]] core::Status setRecordedMetric(
        const std::string& responsibilityId,
        const std::string& key,
        double value,
        const std::string& unit);

private:
    Workspace(std::unique_ptr<persistence::Connection> connection, WorkspaceInfo info, StateRevision revision);

    [[nodiscard]] core::Status requireWritable() const;
    // Scenario metadata edits do not change the plan, so the edited scenario
    // keeps its baseline at the current revision.
    [[nodiscard]] core::Status rebaseScenario(const std::string& id);

    std::unique_ptr<persistence::Connection> connection_;
    WorkspaceInfo info_;
    StateRevision revision_{StateRevision::initial()};
    UndoStack undoStack_;
};

} // namespace equilorien::application
