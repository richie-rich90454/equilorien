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
};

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
