#include "Decisions/Confidence.h"

#include <algorithm>

namespace equilorien::decisions {

const char* toString(ConfidenceLevel level) noexcept
{
    switch (level) {
    case ConfidenceLevel::High: return "high";
    case ConfidenceLevel::Medium: return "medium";
    case ConfidenceLevel::Low: return "low";
    case ConfidenceLevel::Unknown: return "unknown";
    }
    return "unknown";
}

const ConfidenceDimension* ConfidenceReport::find(const std::string& id) const
{
    const auto found = std::find_if(dimensions.begin(), dimensions.end(),
                                    [&id](const ConfidenceDimension& dimension) { return dimension.id == id; });
    return found == dimensions.end() ? nullptr : &*found;
}

namespace {

ConfidenceDimension dataCompleteness(const ConfidenceInputs& inputs)
{
    ConfidenceDimension dimension;
    dimension.id = "data-completeness";
    dimension.label = "Data completeness";
    if (inputs.requiredInputs <= 0) {
        dimension.level = ConfidenceLevel::Unknown;
        dimension.detail = "No input requirements were declared.";
        return dimension;
    }
    const int known = std::clamp(inputs.knownInputs, 0, inputs.requiredInputs);
    const double ratio = static_cast<double>(known) / static_cast<double>(inputs.requiredInputs);
    dimension.level = ratio >= 1.0    ? ConfidenceLevel::High
                      : ratio >= 0.75 ? ConfidenceLevel::Medium
                                      : ConfidenceLevel::Low;
    dimension.detail =
        std::to_string(known) + " of " + std::to_string(inputs.requiredInputs) + " relevant inputs are known.";
    return dimension;
}

ConfidenceDimension estimationQuality(const ConfidenceInputs& inputs)
{
    ConfidenceDimension dimension;
    dimension.id = "estimation-quality";
    dimension.label = "Estimation quality";
    if (inputs.defaultedInputs > 0) {
        dimension.level = ConfidenceLevel::Low;
        dimension.detail = std::to_string(inputs.defaultedInputs) +
                           " input(s) use a fallback assumption instead of a supplied or observed value.";
    } else if (inputs.estimatedInputs > 0) {
        dimension.level = ConfidenceLevel::Medium;
        dimension.detail = std::to_string(inputs.estimatedInputs) + " input(s) are estimates, not observations.";
    } else {
        dimension.level = ConfidenceLevel::High;
        dimension.detail = "All values in use are authoritative.";
    }
    return dimension;
}

ConfidenceDimension modelApplicability(const ConfidenceInputs& inputs)
{
    ConfidenceDimension dimension;
    dimension.id = "model-applicability";
    dimension.label = "Model applicability";
    dimension.level = inputs.modelAssumptionsSatisfied ? ConfidenceLevel::High : ConfidenceLevel::Low;
    dimension.detail = inputs.modelAssumptionsSatisfied
                           ? "The model's assumptions are satisfied by the inputs."
                           : "The model's assumptions are not satisfied; the result is indicative only.";
    return dimension;
}

ConfidenceDimension scheduleFeasibility(const ConfidenceInputs& inputs)
{
    ConfidenceDimension dimension;
    dimension.id = "schedule-feasibility";
    dimension.label = "Schedule feasibility";
    if (inputs.validatorErrorCount > 0) {
        dimension.level = ConfidenceLevel::Low;
        dimension.detail =
            std::to_string(inputs.validatorErrorCount) + " independent validation error(s) were reported.";
        return dimension;
    }
    switch (inputs.solverStatus) {
    case core::SolverStatus::ProvenOptimal:
    case core::SolverStatus::FeasibleWithBound:
    case core::SolverStatus::FeasibleHeuristic:
        dimension.level = ConfidenceLevel::High;
        dimension.detail = "The independent validator reported no errors.";
        break;
    case core::SolverStatus::Infeasible:
        dimension.level = ConfidenceLevel::Low;
        dimension.detail = "No feasible plan exists under the stated constraints.";
        break;
    case core::SolverStatus::NoFeasibleWithinLimit:
    case core::SolverStatus::Cancelled:
    case core::SolverStatus::Stale:
    case core::SolverStatus::InvalidInput:
        dimension.level = ConfidenceLevel::Unknown;
        dimension.detail = std::string("Feasibility is unknown: ") + core::toString(inputs.solverStatus) + ".";
        break;
    }
    return dimension;
}

ConfidenceDimension solutionQuality(const ConfidenceInputs& inputs)
{
    ConfidenceDimension dimension;
    dimension.id = "solution-quality";
    dimension.label = "Solution quality";
    switch (inputs.solverStatus) {
    case core::SolverStatus::ProvenOptimal:
        dimension.level = ConfidenceLevel::High;
        dimension.detail = "Proven optimal for the specified model.";
        break;
    case core::SolverStatus::FeasibleWithBound:
        dimension.level = ConfidenceLevel::Medium;
        dimension.detail = "Feasible with an established bound; optimality is not proven.";
        break;
    case core::SolverStatus::FeasibleHeuristic:
        dimension.level = ConfidenceLevel::Medium;
        dimension.detail = "Feasible heuristic result; no optimality is claimed.";
        break;
    case core::SolverStatus::Infeasible:
        dimension.level = ConfidenceLevel::Low;
        dimension.detail = "Infeasibility was proven; there is no solution.";
        break;
    case core::SolverStatus::NoFeasibleWithinLimit:
    case core::SolverStatus::Cancelled:
    case core::SolverStatus::Stale:
    case core::SolverStatus::InvalidInput:
        dimension.level = ConfidenceLevel::Unknown;
        dimension.detail = std::string("No usable result: ") + core::toString(inputs.solverStatus) + ".";
        break;
    }
    return dimension;
}

ConfidenceDimension recommendationStability(const ConfidenceInputs& inputs)
{
    ConfidenceDimension dimension;
    dimension.id = "recommendation-stability";
    dimension.label = "Recommendation stability";
    if (!inputs.recommendationStable.has_value()) {
        dimension.level = ConfidenceLevel::Unknown;
        dimension.detail = "Stability under plausible alternative assumptions has not been analyzed.";
    } else if (*inputs.recommendationStable) {
        dimension.level = ConfidenceLevel::High;
        dimension.detail = "The recommendation does not change under the analyzed alternatives.";
    } else {
        dimension.level = ConfidenceLevel::Low;
        dimension.detail = "The recommendation changes under at least one plausible alternative.";
    }
    return dimension;
}

} // namespace

ConfidenceReport buildConfidenceReport(const ConfidenceInputs& inputs)
{
    ConfidenceReport report;
    report.dimensions = {
        dataCompleteness(inputs),    estimationQuality(inputs), modelApplicability(inputs),
        scheduleFeasibility(inputs), solutionQuality(inputs),   recommendationStability(inputs),
    };
    return report;
}

} // namespace equilorien::decisions
