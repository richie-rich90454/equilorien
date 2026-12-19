#include "Decisions/OpportunityCost.h"

#include <algorithm>
#include <string>
#include <vector>

namespace equilorien::decisions {

OpportunityCostReport computeOpportunityCosts(
    const std::vector<CandidatePlan>& candidates,
    const BestPlanEvaluator& evaluator)
{
    OpportunityCostReport report;
    if (!evaluator) {
        report.availability = core::Availability::Unknown;
        report.basis = "no plan evaluator supplied";
        return report;
    }

    report.bestPlan = evaluator(candidates);

    bool allCounterfactualsKnown = true;
    for (const CandidatePlan& candidate : candidates) {
        std::vector<CandidatePlan> remaining;
        remaining.reserve(candidates.size() - 1);
        for (const CandidatePlan& other : candidates) {
            if (other.id != candidate.id) {
                remaining.push_back(other);
            }
        }

        OpportunityCostEntry entry;
        entry.candidateId = candidate.id;
        entry.displacedPlan = evaluator(remaining);
        if (report.bestPlan && entry.displacedPlan) {
            entry.opportunityCost = report.bestPlan->value - entry.displacedPlan->value;
        } else {
            allCounterfactualsKnown = false;
        }
        report.entries.push_back(std::move(entry));
    }

    if (!report.bestPlan) {
        report.availability = core::Availability::Unknown;
        report.basis = "no feasible best plan was found; absence is not proof of infeasibility";
    } else if (allCounterfactualsKnown) {
        report.availability = core::Availability::Known;
        report.basis = "opportunity cost = best plan value - best plan value without the candidate";
    } else {
        report.availability = core::Availability::Estimated;
        report.basis = "some counterfactual plans were infeasible or unavailable";
    }
    return report;
}

} // namespace equilorien::decisions
