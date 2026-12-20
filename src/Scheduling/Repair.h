#pragma once

#include "Core/Result.h"
#include "Scheduling/Scheduler.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::scheduling {

enum class ChangeKind {
    Overrun,
    Cancellation,
    NewCommitment,
    MovedDeadline,
    EarlyCompletion
};

// One external change that invalidates part of the incumbent plan.
struct ScheduleChange {
    ChangeKind kind{ChangeKind::Overrun};
    EntityId entityId;
    core::Duration delta;
    std::optional<core::Interval> newInterval; // NewCommitment
    std::optional<core::Instant> newDeadline;  // MovedDeadline
    std::vector<std::string> participantIds;   // NewCommitment
    std::string note;
};

// Policies for what repair may not move. Absolute locks and externally
// confirmed commitments are structural: they live in the input, not in the
// plan, so repair always keeps them. Only the temporary freeze window and the
// soft stability preference are tunable here.
struct FreezePolicy {
    // Sessions beginning before this instant are frozen (temporary freeze).
    std::optional<core::Instant> freezeUntil;
    // Prefer stability: moving entries carries a cost in the materiality test.
    bool softStability{true};
};

// Separately reported disruption measures. They deliberately have different
// units and are never summed into one number.
struct DisruptionMeasures {
    int movedEntries{0};
    core::Duration totalMinutesMoved;
    std::vector<std::string> affectedParticipants; // sorted, unique
    int brokenContinuity{0};
    int addedSwitches{0};
    std::vector<std::string> repeatedlyMovedResponsibilities; // sorted, unique
};

struct RepairRequest {
    SchedulingInput input; // current input, before applying changes
    Plan incumbent;
    std::vector<ScheduleChange> changes;
    FreezePolicy freeze;
    // A candidate must be better by at least this much to be proposed.
    double materialityThreshold{1.0};
    // Only used when FreezePolicy::softStability is set.
    double stabilityPenaltyPerMinute{0.0};
    // How often each responsibility was moved before; used to report repeated churn.
    std::map<std::string, int> previousMoveCounts;
};

struct RepairResult {
    bool proposed{false};
    Plan plan;             // the incumbent when nothing is proposed
    SchedulingInput input; // input after the changes were applied
    DisruptionMeasures disruption;
    double incumbentCost{0.0};
    double repairedCost{0.0};
    std::string reason;
};

// Applies the changes, repairs locally inside the freeze horizon, and expands
// the affected horizon only when the local repair fails. A repaired plan is
// only proposed when it is valid and materially better (or the incumbent is no
// longer valid).
[[nodiscard]] core::Result<RepairResult> repairPlan(const RepairRequest& request);

} // namespace equilorien::scheduling
