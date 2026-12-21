#pragma once

#include "Application/AcademicPlanner.h"
#include "Core/Time.h"
#include "Core/Types.h"
#include "Explanations/Trace.h"
#include "Scheduling/Entities.h"
#include "Scheduling/Scheduler.h"
#include "Scheduling/Validator.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace equilorien::application {

// Version of the allocation + placement + validation pipeline. Stored with
// every result so that an old recommendation can be recognized as old.
inline constexpr const char* kPlanningModelVersion = "equilorien-planning-1";

// One run of the planning pipeline. Allocation and scheduling stay distinct
// (PLAN section 50): the allocator decides how much effort each assessment
// deserves, the scheduler decides when it happens, and the validator checks the
// placement independently of both.
struct PlanningPipelineRequest {
    PreparationRequest preparation;
    // Availability, fixed events, locked entries, protected windows, resources,
    // constraints and any pre-existing activities. The horizon must be bounded.
    scheduling::SchedulingInput schedule;
    // Hard deadline per assessment id.
    std::map<std::string, core::Instant> deadlines;
    // Participants attached to every derived preparation activity.
    std::vector<std::string> participantIds;
    // Resources required by every derived preparation activity.
    std::vector<std::string> requiredResourceIds;
    core::Duration minimumSessionLength{core::Duration::fromMinutes(15)};
    // Number of allocation revisions attempted after an infeasible or
    // incomplete placement. Zero means one allocation attempt only.
    int maxRevisionIterations{3};
    // Cooperative cancellation checked between stages (after allocation, after
    // scheduling, after validation and before each revision). A cancelled run
    // reports SolverStatus::Cancelled and is never executable.
    std::function<bool()> cancelled;
    // Stage progress in 0..1 with a short description. Optional.
    std::function<void(double, const std::string&)> progress;
};

struct PlanningPipelineResult {
    PreparationPlan allocation;
    scheduling::Plan schedule;
    scheduling::ValidationReport validation;
    core::SolverStatus status{core::SolverStatus::InvalidInput};
    std::string statusDetail;
    // Work the final schedule could not place, plus work the revision loop
    // removed from the allocation request because it could not be placed.
    std::vector<scheduling::UnallocatedActivity> remaining;
    // Revisions actually performed.
    int revisions{0};
    // True only when the final schedule passed independent validation without
    // errors. Unfinished work is reported separately in `remaining`.
    bool executable{false};
    std::string inputSnapshotHash;
    std::string modelVersion{kPlanningModelVersion};
    explanations::ExplanationTrace evidence;
};

// Deterministic hash of everything that can change the result. Two requests
// with the same hash must produce the same plan on the same model version.
[[nodiscard]] std::string planningSnapshotHash(const PlanningPipelineRequest& request);

// Allocates, schedules inside the available windows, validates independently
// and revises the allocation within the declared iteration budget. A proposed
// allocation is never marked executable before it has been scheduled and
// validated.
[[nodiscard]] PlanningPipelineResult runPlanningPipeline(const PlanningPipelineRequest& request);

} // namespace equilorien::application
