#pragma once

#include "Core/Result.h"
#include "Core/Time.h"
#include "Core/Types.h"
#include "Scheduling/Entities.h"
#include "Scheduling/SolverBudget.h"
#include "Scheduling/TimeWindows.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::scheduling {

// Planning context of a run: what produced this plan and under which
// assumptions. It is part of the canonical plan, not of the interface.
struct PlanningContext {
    std::string planId;
    std::string scenarioId;
    core::Instant generatedAt{};
    std::string timeZoneId{"UTC"};
    std::map<std::string, std::string> attributes;
};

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
    // Revision of the state this input was derived from. A result computed for
    // an older revision is Stale and must not overwrite newer state.
    std::uint64_t sourceRevision{0};
    PlanningContext context;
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

// Result of the (possibly multi-objective) objective evaluation. The value is
// the scalar of the named objective; the bound is only set when a search
// actually established one.
struct ObjectiveResult {
    std::string name{"soft-cost"};
    double value{0.0};
    std::optional<double> bound;
    bool provenOptimal{false};
};

struct SoftConstraintViolation {
    std::string constraintId;
    std::string entityId;
    double penalty{0.0};
    std::string reason;
};

struct Plan {
    // Existing fields, kept unchanged for existing callers.
    std::vector<PlanSession> sessions;
    std::vector<UnallocatedActivity> unallocated;
    double softCost{0.0};
    core::SolverStatus status{core::SolverStatus::FeasibleHeuristic};

    // Canonical representation (PLAN.md section 56).
    PlanningContext context;
    std::uint64_t sourceRevision{0};
    ObjectiveResult objective;
    std::vector<SoftConstraintViolation> unsatisfiedSoft;
    std::vector<std::string> assumptions;
    std::string modelVersion{"equilorien-scheduling-1"};
    std::string explanation;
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

// Budgeted construction. Cancellation yields a Cancelled plan (retaining the
// partial best candidate); an exhausted deadline yields the best partial plan
// with an honest status. When currentRevision is given and differs from
// input.sourceRevision the result is Stale.
[[nodiscard]] core::Result<Plan> buildSchedule(const SchedulingInput& input,
                                              const SolverBudget& budget,
                                              std::optional<std::uint64_t> currentRevision = std::nullopt);

// Shared soft-objective evaluation used by scheduling and repair. Only soft
// constraints with a defined score contribute; unscored ones are reported by
// the validator instead of being silently converted.
[[nodiscard]] double evaluatePlanCost(const SchedulingInput& input, const Plan& plan);

struct PlanObjective {
    ObjectiveResult result;
    std::vector<SoftConstraintViolation> violations;
};

// Same scoring as evaluatePlanCost, additionally reporting every unsatisfied
// soft constraint with its penalty and a human-readable reason.
[[nodiscard]] PlanObjective evaluatePlanObjective(const SchedulingInput& input, const Plan& plan);

} // namespace equilorien::scheduling
