#include "Allocation/MinimumSacrifice.h"
#include "Allocation/Allocator.h"

#include <algorithm>
#include <map>

namespace equilorien::allocation {

SacrificePlan planMinimumSacrifice(
    const AllocationProblem& problem,
    const BenefitFunction& benefit,
    const ConsequenceFunction& consequence)
{
    SacrificePlan plan;
    plan.capacity = problem.budget;

    AllocationResult allocation = solveDynamicProgram(problem, benefit);
    if (allocation.status == core::SolverStatus::NoFeasibleWithinLimit) {
        allocation = solveMarginal(problem, benefit);
    }
    plan.allocation = allocation;

    std::map<std::string, core::Duration> allocated;
    for (const auto& entry : allocation.entries) {
        allocated[entry.candidateId] = entry.allocated;
    }

    core::Duration demand{};
    for (const auto& candidate : problem.candidates) {
        demand += candidate.maximum;
    }
    plan.demand = demand;
    if (problem.budget < demand) {
        plan.shortfall = demand - problem.budget;
    }

    for (const auto& candidate : problem.candidates) {
        const core::Duration given = allocated.count(candidate.id) ? allocated[candidate.id] : core::Duration{};
        core::Duration unfulfilled = candidate.maximum - given;
        if (unfulfilled.isNegative()) {
            unfulfilled = core::Duration{};
        }
        const double cost = (unfulfilled.isZero() || !consequence) ? 0.0 : consequence(candidate, unfulfilled);
        if (unfulfilled.isZero()) {
            continue;
        }
        std::string reason;
        if (given < candidate.effectiveMinimum()) {
            reason = "mandatory minimum could not be satisfied";
        } else if (given.isZero()) {
            reason = "no effort allocated; full consequence";
        } else {
            reason = "partially completed; remaining consequence";
        }
        plan.items.push_back(SacrificeItem{
            candidate.id,
            candidate.maximum,
            given,
            unfulfilled,
            cost,
            std::move(reason)});
        plan.totalConsequence += cost;
    }

    std::sort(plan.items.begin(), plan.items.end(), [](const SacrificeItem& a, const SacrificeItem& b) {
        if (a.consequence != b.consequence) {
            return a.consequence > b.consequence;
        }
        return a.candidateId < b.candidateId;
    });

    return plan;
}

} // namespace equilorien::allocation
