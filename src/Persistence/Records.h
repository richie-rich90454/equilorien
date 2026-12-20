#pragma once

// Persistence-local record structs. These deliberately do NOT reuse the domain
// types of other modules: the storage layer stays decoupled from domain logic
// and maps at the edges.

#include "Core/Time.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::persistence {

// Timestamps are stored as INTEGER Unix seconds (UTC) and exposed as
// core::Instant. `revision` backs optimistic concurrency control.

struct PreferenceRecord {
    std::string key;
    std::string value;
    core::Instant updatedAt{};
    std::int64_t revision{1};
};

struct ResponsibilityRecord {
    std::string id;
    std::string title;
    std::string description;
    std::optional<std::string> typeId;
    std::optional<std::string> categoryId;
    std::optional<std::string> domainId;
    std::optional<std::string> parentId;
    std::string ownerId;
    std::string status{"inbox"};
    std::string schedulingBehavior{"flexible"};
    std::string notes;
    std::optional<core::Instant> earliestStart;
    std::optional<core::Instant> targetDate;
    std::optional<core::Instant> deadline;
    std::string deadlineType{"unknown"};
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::optional<core::Instant> archivedAt;
    std::int64_t revision{1};
};

struct CourseRecord {
    std::string id;
    std::optional<std::string> termId;
    std::string code;
    std::string title;
    std::string instructor;
    double credits{0.0};
    std::string status{"active"};
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::optional<core::Instant> archivedAt;
    std::int64_t revision{1};
};

struct CalendarEventRecord {
    std::string id;
    std::string calendarId;
    std::string title;
    std::string description;
    core::Instant startsAt{};
    core::Instant endsAt{};
    bool allDay{false};
    std::string location;
    std::string status{"confirmed"};
    // External identity from an ICS import. Empty when the record was created
    // locally. (calendarId, externalUid, externalRecurrenceId) identifies it.
    std::string externalUid;
    std::string externalRecurrenceId;
    std::int64_t externalSequence{0};
    std::string externalLastModified;
    std::string externalDtstamp;
    std::string externalSource;
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::optional<core::Instant> deletedAt;
    std::int64_t revision{1};
};

// --- attachments ------------------------------------------------------------
// An external file is referenced by a path relative to the database directory
// whenever possible, so the workspace stays portable. Embedded content is kept
// in the database itself (binary-safe std::string).
struct AttachmentRecord {
    std::string id;
    std::string responsibilityId;
    std::string fileName;
    std::string mimeType{"application/octet-stream"};
    std::int64_t sizeBytes{0};
    std::string storagePath;
    std::string checksum;
    std::string contentKind{"external"}; // external, embedded
    std::optional<std::string> embeddedContent;
    core::Instant createdAt{};
    std::optional<core::Instant> updatedAt;
    std::optional<core::Instant> deletedAt;
    std::int64_t revision{1};
};

// --- responsibility metrics -------------------------------------------------
// A declared metric on a responsibility. `numericValue` and `textValue` are
// independent: a missing numeric value is nullopt, never 0, so "unknown" and
// "measured as zero" stay distinguishable.
struct ResponsibilityMetricRecord {
    std::string id;
    std::string responsibilityId;
    std::string metricKey; // importance, urgency, estimated_effort, preparedness, ...
    std::optional<double> numericValue;
    std::optional<std::string> textValue;
    std::string unit;
    std::string availability{"unknown"};
    std::string provenanceSource{"user"};
    std::string provenanceAuthor;
    std::optional<core::Instant> observedAt;
    std::string modelVersion;
    bool overridden{false};
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::int64_t revision{1};
};

// --- academics --------------------------------------------------------------
struct AssessmentRecord {
    std::string id;
    std::string courseId;
    std::string title;
    std::string kind{"other"};
    std::string classification;
    std::string category;
    std::optional<core::Instant> availableAt;
    std::optional<core::Instant> dueAt;
    std::optional<double> maxPoints;
    double weight{0.0};
    std::string status{"planned"};
    std::optional<double> preparedness;
    std::optional<double> expectedPercentage;
    std::optional<double> targetPercentage;
    std::optional<double> ceilingPercentage;
    std::int64_t preparationMinutes{0};
    std::optional<std::string> recoveryPolicyId;
    bool extraCredit{false};
    std::optional<double> recordedScore;
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::optional<core::Instant> archivedAt;
    std::int64_t revision{1};
};

struct GradeRecordRecord {
    std::string id;
    std::string courseId;
    std::optional<std::string> assessmentId;
    std::optional<std::string> attemptId;
    double pointsEarned{0.0};
    double pointsPossible{0.0};
    std::optional<double> percentage;
    std::string letterGrade;
    bool exempt{false};
    bool extraCredit{false};
    core::Instant recordedAt{};
    core::Instant createdAt{};
};

// --- scenarios --------------------------------------------------------------
struct ScenarioRecord {
    std::string id;
    std::string name;
    std::string description;
    std::optional<std::string> basePlanId;
    std::int64_t baselineRevision{0};
    std::string status{"draft"};
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::int64_t revision{1};
};

struct ScenarioChangeRecord {
    std::string id;
    std::string scenarioId;
    std::string entityKind;
    std::string entityId;
    std::string changeKind{"update"};
    std::string fieldName;
    std::optional<std::string> oldValue;
    std::optional<std::string> newValue;
    std::string valueKind{"text"};
    std::string payload;
    core::Instant createdAt{};
};

// --- participants -----------------------------------------------------------
struct ParticipantRecord {
    std::string id;
    std::string name;
    std::string email;
    std::string timeZone{"UTC"};
    std::string emailVisibility{"private"};
    std::string contactVisibility{"private"};
    std::int64_t capacityMinutes{0};
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::optional<core::Instant> archivedAt;
    std::int64_t revision{1};
};

struct ParticipantAvailabilityRecord {
    std::string id;
    std::string participantId;
    core::Instant startsAt{};
    core::Instant endsAt{};
    std::string status{"available"}; // state: available, tentative, unavailable
    std::string source{"manual"};
    std::optional<core::Instant> confirmedAt;
    bool shareable{true};
    std::string privacy{"private"};
    std::string recurrenceDescriptor; // local recurrence, kept as an opaque descriptor
    core::Instant createdAt{};
    std::int64_t revision{1};
};

// --- sessions ---------------------------------------------------------------
struct PlannedSessionRecord {
    std::string id;
    std::string responsibilityId;
    core::Instant startsAt{};
    core::Instant endsAt{};
    std::int64_t plannedMinutes{0};
    std::string status{"planned"};
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::int64_t revision{1};
};

struct ActualSessionRecord {
    std::string id;
    std::string responsibilityId;
    std::optional<std::string> plannedSessionId;
    core::Instant startedAt{};
    std::optional<core::Instant> endedAt;
    std::int64_t minutes{0};
    double progressFraction{0.0};
    bool interrupted{false};
    std::string notes;
    std::string outcome;
    core::Instant createdAt{};
    std::optional<core::Instant> updatedAt;
    std::int64_t revision{1};
};

struct EffortTotals {
    std::int64_t totalMinutes{0};
    std::int64_t sessionCount{0};
};

// --- decisions --------------------------------------------------------------
struct DecisionRunRecord {
    std::string id;
    std::string question;
    std::string objective;
    std::string modelVersion;
    std::string status{"draft"};
    std::string solverStatus{"feasible_heuristic"};
    std::string assumptionsJson;
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::optional<core::Instant> completedAt{};
    std::int64_t revision{1};
};

struct DecisionResultRecord {
    std::string id;
    std::string runId;
    std::string optionId;    // when empty on insert, an option is created from optionLabel
    std::string optionLabel; // only used when optionId is empty
    std::optional<double> score;
    std::optional<std::int64_t> scoreRank;
    std::string rationale;
    core::Instant createdAt{};
};

// --- calibration ------------------------------------------------------------
struct DurationObservationRecord {
    std::string id;
    std::optional<std::string> responsibilityId;
    std::string contextKey;
    double observedMinutes{0.0};
    core::Instant observedAt{};
    core::Instant createdAt{};
};

struct CalibrationProposalRecord {
    std::string id;
    std::string calibrationModelId;
    std::optional<core::Instant> proposedAt;
    std::string status{"proposed"}; // proposed, submitted, accepted, rejected, modified, reset
    std::string payload;
    std::string rationale;
    std::string supportingObservationIds; // opaque JSON array text
    core::Instant createdAt{};
    std::optional<core::Instant> updatedAt;
    std::int64_t revision{1};
};

// --- models -----------------------------------------------------------------
// A named benefit model. `formula` is opaque canonical text owned by the
// caller that evaluates it; storage never interprets it and never invents
// parameters. `modelKey` is a stable unique key, `name` is the display name.
struct BenefitModelRecord {
    std::string id;
    std::string modelKey;
    std::string name;
    std::string description;
    std::string formula;
    core::Instant createdAt{};
    core::Instant updatedAt{};
};

// --- follow-ups -------------------------------------------------------------
// An operational follow-up with an explicit state and optional recurrence.
// `state` is one of pending, acknowledged, dismissed, completed. Transition
// timestamps are null until the transition happened.
struct FollowUpRecord {
    std::string id;
    std::string responsibilityId;
    std::optional<std::string> originReminderId;
    std::string title;
    std::string notes;
    core::Instant dueAt{};
    std::string state{"pending"};
    std::string recurrence;
    std::int64_t recurrenceInterval{1};
    std::int64_t reminderMinutes{0};
    std::optional<core::Instant> acknowledgedAt;
    std::optional<core::Instant> dismissedAt;
    std::optional<core::Instant> completedAt;
    std::optional<core::Instant> rescheduledFrom;
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::int64_t revision{1};
};

// --- coordination profiles --------------------------------------------------
struct ParticipantSkillRecord {
    std::string id;
    std::string participantId;
    std::string skill;
    int level{1}; // 1..5, the participant's own declared proficiency
    core::Instant createdAt{};
};

struct ParticipantRoleRecord {
    std::string id;
    std::string name;
    std::string description;
};

// A recurring weekly obligation in the participant's local wall clock.
struct ParticipantCommitmentRecord {
    std::string id;
    std::string participantId;
    std::string description;
    int weekday{1}; // ISO 1..7
    int startMinute{0};
    int endMinute{0};
    std::string untilDate{"9999-12-31"};
    bool negotiable{false};
    bool approvedToMove{false};
    core::Instant createdAt{};
};

struct ParticipantPreferenceRecord {
    std::string participantId;
    int maxWeeklySessions{4};
    std::string preferredSubject;
    std::string interests; // comma-separated declared interests
    core::Instant updatedAt{};
};

struct StudentRequestRecord {
    std::string id;
    std::string studentId;
    std::string subject;
    int preferredMinutes{60};
    int minimumMinutes{30};
    std::string status{"open"}; // open, scheduled, canceled, completed
    std::string notes;
    core::Instant createdAt{};
    core::Instant updatedAt{};
};

struct TutoringAssignmentRecord {
    std::string id;
    std::string tutorId;
    std::string studentId;
    std::optional<std::string> requestId;
    std::string subject;
    core::Instant startsAt{};
    core::Instant endsAt{};
    int minutes{0};
    double score{0.0};
    std::string state{"applied"}; // applied, canceled, completed
    std::string rationale;
    core::Instant createdAt{};
    core::Instant updatedAt{};
};

// --- resources --------------------------------------------------------------
struct ResourceRecord {
    std::string id;
    std::string name;
    std::string kind{"room"};
    int capacity{1};
    std::string location;
    std::string features; // comma-separated declared features
    int setupMinutes{0};
    core::Instant createdAt{};
    core::Instant updatedAt{};
    std::optional<core::Instant> archivedAt{};
};

struct ResourceAvailabilityRecord {
    std::string id;
    std::string resourceId;
    core::Instant startsAt{};
    core::Instant endsAt{};
    core::Instant createdAt{};
};

struct ResourceBookingRecord {
    std::string id;
    std::string resourceId;
    core::Instant startsAt{};
    core::Instant endsAt{};
    std::string purpose;
    core::Instant createdAt{};
};

// One declared burden measurement per participant. `metricKey` names what was
// measured; the value is a real number in that metric's own unit.
struct FairnessObservationRecord {
    std::string id;
    std::optional<std::string> groupId;
    std::string participantId;
    std::string metricKey;
    double metricValue{0.0};
    core::Instant observedAt{};
    core::Instant createdAt{};
};

// A saved club/coordination group with its members and optional leader.
struct CoordinationGroupRecord {
    std::string id;
    std::string name;
    std::string description;
    std::optional<std::string> leaderId;
    std::vector<std::string> memberIds;
    core::Instant createdAt{};
    core::Instant updatedAt{};
};

// --- coordination requests --------------------------------------------------
struct CoordinationRequestRecord {
    std::string id;
    std::string title;
    std::string description;
    std::optional<std::string> requestedBy;
    std::optional<core::Instant> startsAt;
    std::optional<core::Instant> endsAt;
    std::string status{"open"};
    core::Instant createdAt{};
    core::Instant updatedAt{};
};

struct CoordinationResponseRecord {
    std::string id;
    std::string requestId;
    std::string participantId;
    std::string response{"pending"}; // pending, accepted, declined, tentative
    std::optional<core::Instant> respondedAt;
    std::string message;
};

struct MeetingRequirementRecord {
    std::string id;
    std::string requestId;
    std::string requirementKind;
    std::string value;
    core::Instant createdAt{};
};

struct ParticipantAssignmentRecord {
    std::string id;
    std::string requestId;
    std::string participantId;
    std::optional<std::string> roleId;
    core::Instant assignedAt{};
};

// A paged listing result.
template <typename T>
struct Page {
    std::vector<T> items;
    std::int64_t total{0};
};

} // namespace equilorien::persistence
