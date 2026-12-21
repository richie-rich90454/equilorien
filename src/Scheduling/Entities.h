#pragma once

#include "Core/Time.h"
#include "Core/Types.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::scheduling {

// Scheduling entities use opaque string identifiers so that the module can be
// composed with the other Equilorien modules without importing their tag
// types. Referential integrity is checked by the validator, not by the type.
using EntityId = std::string;

// An immovable appointment or commitment.
struct FixedEvent {
    EntityId id;
    std::string title;
    core::Interval interval;
    std::vector<std::string> participantIds;
    bool externallyConfirmed{false};
};

// A plan entry that is frozen: an absolute lock, or an entry inside a freeze
// horizon. Locked entries are excluded from free windows.
struct LockedEntry {
    EntityId id;
    EntityId activityId; // empty when the entry is a plain commitment
    core::Interval interval;
    std::vector<std::string> participantIds;
    std::vector<std::string> resourceIds;
    bool absoluteLock{true};
};

// Time that must stay free (hard) or that is merely preferred free (soft).
struct ProtectedWindow {
    EntityId id;
    core::Interval interval;
    std::string reason;
    bool hard{true};
};

// Preparation timing preferences (PLAN 22). They shape how an activity is
// broken into sessions. Every value defaults to "no preference", which leaves
// the scheduler's behaviour unchanged.
struct SessionShape {
    // Preferred length of one session, clamped to the activity's minimum and
    // maximum. Zero means no preference.
    core::Duration preferredLength;
    // Minimum rest between two sessions of the same activity.
    core::Duration minimumGap;
    // At most this many sessions of the activity per UTC day. Zero = unlimited.
    int maximumSessionsPerDay{0};
    // Minutes-equivalent cost of each session beyond the first: setup and
    // context switching are paid per session, not per minute.
    double switchingPenaltyMinutes{0.0};
    // Retention half-life in hours. Zero disables the retention term.
    double retentionHalfLifeHours{0.0};
    // Minutes-equivalent cost of the retention lost between the last session
    // and the deadline. Only used when retentionHalfLifeHours > 0.
    double retentionPenaltyMinutes{0.0};

    [[nodiscard]] bool isDefault() const
    {
        return preferredLength.isZero() && minimumGap.isZero() && maximumSessionsPerDay == 0
            && switchingPenaltyMinutes == 0.0 && retentionHalfLifeHours == 0.0;
    }
};

// A work item derived from a responsibility.
struct Activity {
    EntityId id;
    std::string responsibilityId;
    std::string title;
    core::Duration remainingEffort;
    core::Duration minSessionLength;
    core::Duration maxSessionLength; // zero = no maximum
    bool contiguousOnly{false};
    std::optional<core::Instant> earliestStart;
    std::optional<core::Instant> deadline;
    std::vector<std::string> requiredResourceIds;
    std::vector<std::string> participantIds;
    core::Duration setupBuffer;
    core::Duration travelBuffer;
    core::Duration transitionBuffer;
    // How the work may be split and spaced. Default values keep the previous
    // behaviour exactly.
    SessionShape shape;
};

// An agreed commitment at a particular time (PLAN 6.2 and 36). It is not a
// Responsibility (nothing to do), an Event (a mere occurrence) or a Session
// (work allocated to a responsibility): it is a time the participants agreed
// to, which may still be negotiable.
enum class AppointmentKind {
    Fixed,      // an immovable constraint
    Negotiable  // a decision variable that may be moved with consequences
};

enum class ConfirmationState {
    Unknown,
    Unconfirmed,
    Tentative,
    Confirmed,
    Declined
};

struct Appointment {
    EntityId id;
    std::string title;
    core::Interval agreedTime;
    std::vector<std::string> participantIds;
    std::string location;
    // Preparation and travel are part of the commitment, not of the meeting.
    core::Duration requiredPreparation;
    core::Duration travel;
    bool attendanceRequired{true};
    AppointmentKind kind{AppointmentKind::Fixed};
    // How much notice a cancellation needs; zero means none declared.
    core::Duration cancellationNotice;
    bool reschedulable{false};
    core::Ordinal participantInconvenience{core::Ordinal::Low};
    std::string alternativeArrangements;
    ConfirmationState confirmation{ConfirmationState::Unknown};

    [[nodiscard]] bool isMovable() const
    {
        return kind == AppointmentKind::Negotiable && reschedulable
            && confirmation != ConfirmationState::Confirmed;
    }

    // A commitment that cannot move is a scheduling constraint; a movable one
    // is a decision variable and must not be silently frozen into the calendar.
    [[nodiscard]] std::optional<FixedEvent> asConstraint() const
    {
        if (isMovable()) {
            return std::nullopt;
        }
        return FixedEvent{id, title, agreedTime, participantIds,
                          confirmation == ConfirmationState::Confirmed};
    }
};

// A temporal condition that affects an outcome (PLAN 6.2). A Deadline owns no
// work: it relates to a subject (a responsibility, an assessment, a project or
// a submission) and changes what happens when that subject is late.
enum class DeadlineKind {
    Hard,
    Soft,
    Recurring,
    InformationOnly,
    Unknown
};

struct Deadline {
    EntityId id;
    std::string label;
    core::Instant at{};
    DeadlineKind kind{DeadlineKind::Unknown};
    // The entity this deadline constrains, kept as an explicit kind plus id so
    // a deadline is never mistaken for the entity itself.
    std::string subjectKind;
    std::string subjectId;
    bool affectsEligibility{false};
    // Time after `at` during which lateness is tolerated.
    std::optional<core::Duration> gracePeriod;
    std::string timeZoneId{"UTC"};

    // A deadline is a condition on an outcome: it answers whether a completion
    // instant is late, it does not own the work that must be completed.
    [[nodiscard]] bool isLate(core::Instant completion) const
    {
        return completion > at + gracePeriod.value_or(core::Duration::zero()).value();
    }
};

[[nodiscard]] inline const char* toString(AppointmentKind kind)
{
    return kind == AppointmentKind::Fixed ? "fixed" : "negotiable";
}

[[nodiscard]] inline const char* toString(ConfirmationState state)
{
    switch (state) {
    case ConfirmationState::Unknown: return "unknown";
    case ConfirmationState::Unconfirmed: return "unconfirmed";
    case ConfirmationState::Tentative: return "tentative";
    case ConfirmationState::Confirmed: return "confirmed";
    case ConfirmationState::Declined: return "declined";
    }
    return "unknown";
}

[[nodiscard]] inline const char* toString(DeadlineKind kind)
{
    switch (kind) {
    case DeadlineKind::Hard: return "hard";
    case DeadlineKind::Soft: return "soft";
    case DeadlineKind::Recurring: return "recurring";
    case DeadlineKind::InformationOnly: return "information-only";
    case DeadlineKind::Unknown: return "unknown";
    }
    return "unknown";
}

enum class DependencyKind {
    FinishToStart,
    StartToStart
};

struct ActivityDependency {
    EntityId prerequisiteId;
    EntityId dependentId;
    DependencyKind kind{DependencyKind::FinishToStart};
    core::Duration minimumLag;
    bool hard{true};
};

struct Resource {
    EntityId id;
    std::string name;
    int capacity{1};
    // Empty availability means "available whenever the plan horizon allows".
    std::vector<core::Interval> availability;
};

enum class ConstraintKind {
    Deadline,
    EarliestStart,
    Precedence,
    ResourceCapacity,
    Contiguous,
    ProtectedTime,
    MaxSessionLength,
    MinSessionLength,
    ParticipantAvailability,
    Custom
};

enum class ConstraintStrength {
    Hard,
    Soft
};
enum class UnsatisfiedBehavior {
    Reject,
    Penalize,
    Report
};

// A declared requirement. Hard and soft constraints are never silently
// converted: the scheduler either enforces a hard constraint or refuses the
// input, while soft constraints only contribute a penalty.
struct Constraint {
    EntityId id;
    ConstraintKind kind{ConstraintKind::Custom};
    std::vector<EntityId> affectedEntityIds;
    std::string source;
    ConstraintStrength strength{ConstraintStrength::Hard};
    std::map<std::string, std::string> parameters;
    double penalty{0.0};
    UnsatisfiedBehavior behavior{UnsatisfiedBehavior::Reject};
};

[[nodiscard]] inline const char* toString(ConstraintKind kind)
{
    switch (kind) {
    case ConstraintKind::Deadline: return "deadline";
    case ConstraintKind::EarliestStart: return "earliest-start";
    case ConstraintKind::Precedence: return "precedence";
    case ConstraintKind::ResourceCapacity: return "resource-capacity";
    case ConstraintKind::Contiguous: return "contiguous";
    case ConstraintKind::ProtectedTime: return "protected-time";
    case ConstraintKind::MaxSessionLength: return "max-session-length";
    case ConstraintKind::MinSessionLength: return "min-session-length";
    case ConstraintKind::ParticipantAvailability: return "participant-availability";
    case ConstraintKind::Custom: return "custom";
    }
    return "unknown";
}

[[nodiscard]] inline const char* toString(ConstraintStrength strength)
{
    return strength == ConstraintStrength::Hard ? "hard" : "soft";
}

} // namespace equilorien::scheduling
