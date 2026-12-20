#pragma once

#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// A confidence dimension is an honest description of one aspect of a
// recommendation. It is never combined into a single invented percentage.
enum class ConfidenceLevel {
    High,
    Medium,
    Low,
    Unknown
};

[[nodiscard]] const char* toString(ConfidenceLevel level) noexcept;

struct ConfidenceDimension {
    std::string id;
    std::string label;
    ConfidenceLevel level{ConfidenceLevel::Unknown};
    std::string detail;
};

// Everything the report is allowed to claim must be supplied as evidence.
struct ConfidenceInputs {
    int requiredInputs{0};
    int knownInputs{0};
    int estimatedInputs{0};
    int defaultedInputs{0};
    bool modelAssumptionsSatisfied{true};
    int validatorErrorCount{0};
    core::SolverStatus solverStatus{core::SolverStatus::InvalidInput};
    // nullopt means stability has not been analyzed, which is reported as
    // unknown rather than assumed to be good.
    std::optional<bool> recommendationStable;
};

struct ConfidenceReport {
    std::vector<ConfidenceDimension> dimensions;

    [[nodiscard]] const ConfidenceDimension* find(const std::string& id) const;
};

// Produces data completeness, estimation quality, model applicability,
// schedule feasibility, solution quality and recommendation stability.
[[nodiscard]] ConfidenceReport buildConfidenceReport(const ConfidenceInputs& inputs);

} // namespace equilorien::decisions
