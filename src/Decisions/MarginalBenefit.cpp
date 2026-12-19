#include "Decisions/MarginalBenefit.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace equilorien::decisions {
namespace {

bool hasUsableValue(const OutcomeEstimate& estimate)
{
    switch (estimate.availability) {
    case core::Availability::Known:
    case core::Availability::Estimated:
    case core::Availability::Defaulted:
    case core::Availability::Derived:
        return true;
    case core::Availability::Unknown:
    case core::Availability::NotApplicable:
        return false;
    }
    return false;
}

int availabilityRank(core::Availability availability)
{
    switch (availability) {
    case core::Availability::Known: return 0;
    case core::Availability::Derived: return 1;
    case core::Availability::Estimated: return 2;
    case core::Availability::Defaulted: return 3;
    case core::Availability::Unknown: return 4;
    case core::Availability::NotApplicable: return 5;
    }
    return 5;
}

core::Availability combine(core::Availability a, core::Availability b)
{
    return availabilityRank(a) >= availabilityRank(b) ? a : b;
}

} // namespace

core::Result<MarginalBenefitEstimate> estimateMarginalBenefit(
    const BenefitModel& model,
    const responsibilities::Responsibility& responsibility,
    const MarginalBenefitRequest& request,
    const EvaluationContext& context)
{
    if (request.delta.seconds() <= 0) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "marginal benefit requires a positive effort increment",
            "decisions.marginal-benefit");
    }
    if (request.baseEffort.isNegative()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "base effort must not be negative",
            "decisions.marginal-benefit");
    }

    const OutcomeEstimate atBase = model.evaluate(
        responsibility, EffortAllocation{request.baseEffort, request.actionId}, context);
    const OutcomeEstimate atShifted = model.evaluate(
        responsibility, EffortAllocation{request.baseEffort + request.delta, request.actionId}, context);

    MarginalBenefitEstimate estimate;

    if (!hasUsableValue(atBase) || !hasUsableValue(atShifted)) {
        estimate.availability = core::Availability::Unknown;
        estimate.unit = atBase.unit.empty() ? atShifted.unit : atBase.unit;
        estimate.basis = "benefit model produced no value at "
            + std::string(hasUsableValue(atBase) ? "t+dt" : "t")
            + "; marginal benefit is not interpolated";
        return estimate;
    }

    if (atBase.unit != atShifted.unit) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "benefit units differ between t and t+dt ('" + atBase.unit + "' vs '" + atShifted.unit + "')",
            "decisions.marginal-benefit");
    }

    const double dtMinutes = request.delta.minutes();
    const double u0 = atBase.expectedValue;
    const double u1 = atShifted.expectedValue;
    const double difference = u1 - u0;
    const double scale = std::max({1.0, std::fabs(u0), std::fabs(u1)});

    estimate.availability = combine(atBase.availability, atShifted.availability);
    estimate.unit = (atBase.unit.empty() ? std::string("benefit") : atBase.unit) + " per minute";

    if (std::fabs(difference) <= kMarginalBenefitTolerance * scale) {
        estimate.valuePerMinute = 0.0;
        estimate.basis = "finite difference within numerical tolerance over dt="
            + std::to_string(dtMinutes) + " min";
    } else {
        estimate.valuePerMinute = difference / dtMinutes;
        estimate.basis = "(U(t+dt)-U(t))/dt with dt=" + std::to_string(dtMinutes)
            + " min, U(t)=" + std::to_string(u0) + ", U(t+dt)=" + std::to_string(u1);
    }

    if (atBase.lowerBound && atBase.upperBound && atShifted.lowerBound && atShifted.upperBound) {
        // Conservative interval for the difference: shifted lower minus base
        // upper, and shifted upper minus base lower.
        estimate.lowerBound = (*atShifted.lowerBound - *atBase.upperBound) / dtMinutes;
        estimate.upperBound = (*atShifted.upperBound - *atBase.lowerBound) / dtMinutes;
    }

    return estimate;
}

} // namespace equilorien::decisions
