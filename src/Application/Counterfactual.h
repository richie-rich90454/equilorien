#pragma once

#include "Application/PlanningPipeline.h"
#include "Core/Time.h"
#include "Core/Types.h"

#include <string>
#include <vector>

namespace equilorien::application {

// The structured decision questions of PLAN section 75. They are ordinary
// analysis operations over the planning pipeline: no language model is
// involved and every answer cites the runs it came from.
enum class CounterfactualOperation {
    // "What if I give <subject> another <amount>?"
    AdditionalTime,
    // "What do I lose by postponing <subject> by <amount>?"
    PostponementLoss,
    // "What is the smallest additional time that resolves the conflict?"
    MinimumTimeToResolveConflict,
    // "Which responsibility is most likely to change the outcome?"
    MostInfluentialResponsibility,
    // "Can I reach <targetObjective> without sacrificing <protectedWindowId>?"
    TargetWithoutProtectedWindow,
    // "How much of my workload is genuinely unavoidable?"
    UnavoidableWorkload
};

[[nodiscard]] const char* toString(CounterfactualOperation operation) noexcept;

struct CounterfactualQuery {
    CounterfactualOperation operation{CounterfactualOperation::AdditionalTime};
    // Assessment id for AdditionalTime, PostponementLoss and (optionally) the
    // other operations.
    std::string subject;
    // Extra time or postponement, depending on the operation.
    core::Duration amount{core::Duration::fromMinutes(15)};
    // Target in course-grade points, for TargetWithoutProtectedWindow.
    double targetObjective{0.0};
    // Protected window that must not be sacrificed.
    std::string protectedWindowId;
    // Upper bound of the linear search in MinimumTimeToResolveConflict.
    core::Duration searchLimit{core::Duration::fromMinutes(4 * 60)};
};

struct CounterfactualOutcome {
    CounterfactualOperation operation{CounterfactualOperation::AdditionalTime};
    std::string subject;
    // False when the query could not be evaluated at all (unknown subject,
    // unknown window, invalid baseline, ...). An evaluated query that reaches a
    // negative answer is answered=true and feasible=false.
    bool answered{false};
    // True when the alternative plan is executable and satisfies the question.
    bool feasible{false};
    core::SolverStatus status{core::SolverStatus::InvalidInput};
    double baselineObjective{0.0};
    double alternativeObjective{0.0};
    double objectiveDelta{0.0};
    // Operation-specific quantity:
    //   AdditionalTime / MostInfluentialResponsibility: the time added
    //   PostponementLoss: minutes of planned work lost
    //   MinimumTimeToResolveConflict: the smallest resolving extra budget
    //   TargetWithoutProtectedWindow: zero (see objectiveDelta)
    //   UnavoidableWorkload: minutes that cannot be avoided
    core::Duration amount;
    std::string conclusion;
    std::vector<std::string> evidence;
};

// Runs the declared operation against the pipeline. Deterministic: the same
// request and query produce the same outcome.
[[nodiscard]] CounterfactualOutcome analyzeCounterfactual(const PlanningPipelineRequest& request,
                                                          const CounterfactualQuery& query);

} // namespace equilorien::application
