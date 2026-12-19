#pragma once

#include "Core/Result.h"
#include "Core/Types.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

struct CandidatePlan {
    std::string id;
    double value{0.0};
    core::Availability availability{core::Availability::Known};
    std::vector<std::string> resourceIds;
};

struct PlanEvaluation {
    double value{0.0};
    std::vector<std::string> selectedIds;
    core::SolverStatus status{core::SolverStatus::FeasibleHeuristic};
    std::string basis;
};

// Evaluates the best feasible plan over the supplied candidates. Returning
// nullopt means no feasible plan was found, which is not proof that none
// exists.
using BestPlanEvaluator = std::function<std::optional<PlanEvaluation>(const std::vector<CandidatePlan>& available)>;

struct OpportunityCostEntry {
    std::string candidateId;
    std::optional<PlanEvaluation> displacedPlan;
    // best plan value - best plan value without this candidate. Absent when
    // no counterfactual plan is feasible.
    std::optional<double> opportunityCost;
};

struct OpportunityCostReport {
    std::optional<PlanEvaluation> bestPlan;
    std::vector<OpportunityCostEntry> entries;
    core::Availability availability{core::Availability::Unknown};
    std::string basis;
};

// Opportunity cost is measured against a feasible counterfactual plan, not
// against the next item in a sorted queue.
[[nodiscard]] OpportunityCostReport computeOpportunityCosts(
    const std::vector<CandidatePlan>& candidates,
    const BestPlanEvaluator& evaluator);

} // namespace equilorien::decisions
