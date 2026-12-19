#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"
#include "Scheduling/Entities.h"
#include "Scheduling/TimeWindows.h"

#include <string>
#include <vector>

namespace equilorien::scheduling {

struct SchedulingInput {
    core::Interval horizon;
    // Empty means the whole horizon is available.
    std::vector<core::Interval> availabilityWindows;
    std::vector<FixedEvent> fixedEvents;
    std::vector<LockedEntry> lockedEntries;
    std::vector<ProtectedWindow> protectedWindows;
    std::vector<Activity> activities;
    std::vector<ActivityDependency> dependencies;
    std::vector<Resource> resources;
    std::vector<Constraint> constraints;
    core::Duration minimumWindowLength;
};

struct PlanSession {
    std::string id;
    std::string activityId;
    core::Interval interval;
    std::vector<std::string> resourceIds;
    std::vector<std::string> participantIds;
    core::Duration effort;
};

struct UnallocatedActivity {
    std::string activityId;
    core::Duration remaining;
    std::string reason;
};

struct Plan {
    std::vector<PlanSession> sessions;
    std::vector<UnallocatedActivity> unallocated;
    double softCost{0.0};
    core::SolverStatus status{core::SolverStatus::FeasibleHeuristic};
};

// Deterministic topological order (Kahn, ties broken by input order). A cycle
// is reported as an error instead of looping.
[[nodiscard]] core::Result<std::vector<std::string>> topologicalOrder(
    const std::vector<Activity>& activities,
    const std::vector<ActivityDependency>& dependencies);

// Availability minus fixed events, locked entries and hard protected windows.
[[nodiscard]] TimeWindowSet freeWindows(const SchedulingInput& input);

// Deterministic greedy construction. The status is a heuristic verdict:
// Infeasible only when the remaining work provably cannot fit, otherwise
// NoFeasibleWithinLimit when work is left unplaced.
[[nodiscard]] core::Result<Plan> buildSchedule(const SchedulingInput& input);

// Shared soft-objective evaluation used by scheduling and repair. Only soft
// constraints with a defined score contribute; unscored ones are reported by
// the validator instead of being silently converted.
[[nodiscard]] double evaluatePlanCost(const SchedulingInput& input, const Plan& plan);

} // namespace equilorien::scheduling
