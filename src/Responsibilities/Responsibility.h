#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::responsibilities {

using ResponsibilityId = core::StrongId<struct ResponsibilityTag>;
using ProjectId = core::StrongId<struct ProjectTag>;
using DependencyId = core::StrongId<struct DependencyTag>;

// Lifecycle states have explicit semantics: submitted is not graded, and a
// blocked responsibility must not receive an infeasible work session.
enum class LifecycleState {
    Inbox,
    Active,
    Planned,
    InProgress,
    Paused,
    Blocked,
    AwaitingOther,
    Completed,
    Submitted,
    AwaitingEvaluation,
    Cancelled,
    Expired,
    Archived
};

enum class DeadlineType {
    None,
    Hard,
    Flexible,
    Recurring,
    Unknown
};

enum class SchedulingBehavior {
    Fixed,
    Flexible,
    Divisible,
    ContiguousOnly,
    Recurring
};

enum class DependencyType {
    FinishToStart,
    StartToStart,
    FinishToFinish,
    SoftPrerequisite,
    InformationDependency,
    SharedPreparation,
    SharedResource,
    MutuallyExclusive,
    ParentChild,
    ParticipantDependency,
    Substitution,
    RecoveryAttempt
};

// Three-point effort estimate. The three values keep their declared meaning;
// they are not silently converted into a distribution.
struct EffortEstimate {
    core::Duration optimistic;
    core::Duration typical;
    core::Duration conservative;

    [[nodiscard]] bool isPlausible() const
    {
        return !typical.isNegative() && optimistic <= typical && typical <= conservative;
    }
};

struct Progress {
    // 0..1 fraction of the work believed complete.
    double fraction{0.0};
    bool reachedCompletionThreshold{false};
};

struct Dependency {
    DependencyId id;
    ResponsibilityId prerequisite;
    ResponsibilityId dependent;
    DependencyType type{DependencyType::FinishToStart};
    core::Duration minimumLag;
    std::optional<core::Duration> maximumLag;
    bool hard{true};
};

// Something the responsibility needs in order to happen. Quantity and unit are
// kept together because "2" alone is meaningless.
struct ResourceRequirement {
    std::string id;
    std::string name;
    double quantity{1.0};
    std::string unit;
    bool required{true};
    std::optional<core::Instant> availableFrom;
};

enum class ConstraintKind {
    TimeWindow,
    Resource,
    Eligibility,
    Approval,
    Location,
    Policy,
    Other
};

// A requirement that limits when or how the work may be done. A hard
// constraint is blocking; a soft one is a preference.
struct Constraint {
    std::string id;
    ConstraintKind kind{ConstraintKind::Other};
    std::string description;
    bool hard{true};
    std::optional<core::Instant> notBefore;
    std::optional<core::Instant> notAfter;
};

// A document or reference kept with the responsibility. The content lives
// elsewhere; this records what it is and where it came from.
struct Attachment {
    std::string id;
    std::string name;
    std::string uri;
    std::string mediaType;
    std::optional<core::Instant> addedAt;
};

// The universal responsibility entity. Only the title is mandatory at
// creation; everything else may be enriched later.
struct Responsibility {
    ResponsibilityId id;
    std::string title;
    std::string description;
    // Profile preset identifier (e.g. "academic.major-assessment"). Custom
    // types are ordinary string identifiers, not new C++ classes.
    std::string typeId;
    std::string categoryId;
    std::string domainId;
    std::optional<ResponsibilityId> parentId;
    std::string ownerId;
    LifecycleState status{LifecycleState::Inbox};

    core::Instant createdAt{};
    std::optional<core::Instant> earliestStart;
    std::optional<core::Instant> targetDate;
    std::optional<core::Instant> deadline;
    DeadlineType deadlineType{DeadlineType::Unknown};

    core::Metric<EffortEstimate> estimatedEffort;
    core::Metric<core::Duration> remainingEffort;
    core::Duration actualEffort;
    Progress progress;
    core::Metric<core::Ordinal> importance;

    SchedulingBehavior scheduling{SchedulingBehavior::Flexible};
    std::string notes;

    // Enrichable universal fields. They are empty until the user supplies
    // them, and an empty list means "not declared", not "none required".
    std::vector<ResourceRequirement> resources;
    std::vector<Constraint> constraints;
    std::vector<Attachment> attachments;
    // Where each piece of information came from (user, import, observation).
    std::vector<core::Provenance> provenance;

    [[nodiscard]] bool isOpen() const
    {
        return status != LifecycleState::Completed && status != LifecycleState::Cancelled
            && status != LifecycleState::Expired && status != LifecycleState::Archived;
    }
};

struct LifecycleTransition {
    LifecycleState from;
    LifecycleState to;
};

// Returns an error when the transition is not semantically permitted.
[[nodiscard]] core::Status validateLifecycleTransition(LifecycleState from, LifecycleState to);

// Terminal states can only be left through an explicit reopen into Inbox.
[[nodiscard]] bool isTerminalState(LifecycleState state);
// Closed states represent finished work; some of them may still be reopened.
[[nodiscard]] bool isClosedState(LifecycleState state);
// A prerequisite is resolved once its work is finished, even if the grade has
// not arrived yet.
[[nodiscard]] bool isFinishedState(LifecycleState state);
// Whether the state may receive a work session at all (blocked, paused and
// waiting states may not).
[[nodiscard]] bool canStartWork(LifecycleState state);
// Submitted work is not graded: it still awaits an evaluation.
[[nodiscard]] bool requiresEvaluation(LifecycleState state);

[[nodiscard]] const char* toString(LifecycleState state);
[[nodiscard]] const char* toString(DependencyType type);
[[nodiscard]] const char* toString(ConstraintKind kind);
[[nodiscard]] bool isOrderingDependency(DependencyType type);

} // namespace equilorien::responsibilities
