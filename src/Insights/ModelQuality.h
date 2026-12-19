#pragma once

#include "Insights/Observations.h"

#include <cstddef>
#include <string>
#include <vector>

namespace equilorien::insights {

// Error summary of projections against recorded outcomes. Sample size is
// always reported so a perfect-looking error on two points is not mistaken
// for a validated model.
struct ErrorSummary {
    std::size_t count{0};
    double meanAbsoluteError{0.0};
    double rootMeanSquaredError{0.0};
    // Mean(projected - actual). Positive means the model over-projects.
    double bias{0.0};

    [[nodiscard]] bool hasSamples() const { return count > 0; }
};

struct GroupedErrorSummary {
    std::string key;
    ErrorSummary summary;
};

struct ModelQualityReport {
    // Duration errors are in minutes (estimated vs actual).
    ErrorSummary durationOverall;
    // Score errors are in points (projected vs recorded).
    ErrorSummary scoreOverall;
    std::vector<GroupedErrorSummary> durationByResponsibilityType;
    std::vector<GroupedErrorSummary> scoreByResponsibilityType;
};

// Builds an ErrorSummary from paired projected/actual values.
[[nodiscard]] ErrorSummary summarizeProjectionError(
    const std::vector<double>& projected,
    const std::vector<double>& actual);

// Evaluates duration projections (DurationObservation) and score projections
// (ProjectionObservation). Observations with non-positive durations are
// excluded from the duration summary.
[[nodiscard]] ModelQualityReport evaluateModelQuality(
    const std::vector<DurationObservation>& durationObservations,
    const std::vector<ProjectionObservation>& scoreObservations);

} // namespace equilorien::insights
