#include "Allocation/Types.h"

#include <set>

namespace equilorien::allocation {

namespace {

core::Status invalid(const std::string& message)
{
    return core::Status{core::makeError(core::ErrorCode::InvalidArgument, message, "allocation")};
}

} // namespace

core::Status validateProblem(const AllocationProblem& problem)
{
    if (problem.budget.isNegative()) {
        return invalid("budget must not be negative");
    }
    if (problem.tolerance < 0.0) {
        return invalid("tolerance must not be negative");
    }

    std::set<std::string> ids;
    for (const auto& candidate : problem.candidates) {
        if (candidate.id.empty()) {
            return invalid("candidate id must not be empty");
        }
        if (!ids.insert(candidate.id).second) {
            return invalid("duplicate candidate id: " + candidate.id);
        }
        if (candidate.increment.isZero() || candidate.increment.isNegative()) {
            return invalid("candidate " + candidate.id + " has a non-positive increment");
        }
        if (candidate.maximum < candidate.effectiveMinimum()) {
            return invalid("candidate " + candidate.id + " has maximum below its effective minimum");
        }
        if (candidate.effectiveMinimum().isNegative()) {
            return invalid("candidate " + candidate.id + " has a negative minimum");
        }
        if (!std::isfinite(candidate.objectiveScale)) {
            return invalid("candidate " + candidate.id + " has a non-finite objective scale");
        }
    }
    return {};
}

BenefitFunction makeBenefitFunction(const decisions::BenefitModel& model,
                                    const responsibilities::Responsibility& responsibility,
                                    const decisions::EvaluationContext& context)
{
    return [&model, responsibility, context](const AllocationCandidate& candidate, core::Duration effort) {
        const decisions::EffortAllocation allocation{effort, candidate.id};
        const decisions::OutcomeEstimate estimate = model.evaluate(responsibility, allocation, context);
        if (estimate.availability == core::Availability::Unknown ||
            estimate.availability == core::Availability::NotApplicable) {
            return 0.0;
        }
        return estimate.expectedValue * candidate.objectiveScale;
    };
}

} // namespace equilorien::allocation
