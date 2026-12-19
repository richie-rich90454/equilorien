#pragma once

#include "Core/Result.h"
#include "Decisions/Models.h"

#include <optional>
#include <string>

namespace equilorien::decisions {

// Marginal benefit is the finite difference of the declared benefit model:
//
//     MB(t, dt) = (U(t + dt) - U(t)) / dt
//
// with dt expressed in minutes. It is a rate, never a bare score, and it is
// only reported when the model actually produced a value at both points.
struct MarginalBenefitRequest {
    core::Duration baseEffort; // t
    core::Duration delta;      // dt, must be positive
    std::string actionId;
};

struct MarginalBenefitEstimate {
    double valuePerMinute{0.0};
    std::optional<double> lowerBound;
    std::optional<double> upperBound;
    core::Availability availability{core::Availability::Unknown};
    std::string unit;
    std::string basis;
};

// Relative tolerance for treating a finite difference as numerically zero.
inline constexpr double kMarginalBenefitTolerance = 1e-9;

// Returns InvalidArgument for a non-positive dt, negative base effort, or
// mismatched benefit units. When the model is unavailable at either point the
// estimate is returned with Availability::Unknown and no fabricated value;
// the numeric field stays at zero but must be read together with availability.
[[nodiscard]] core::Result<MarginalBenefitEstimate> estimateMarginalBenefit(
    const BenefitModel& model,
    const responsibilities::Responsibility& responsibility,
    const MarginalBenefitRequest& request,
    const EvaluationContext& context);

} // namespace equilorien::decisions
