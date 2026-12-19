#pragma once

#include "Core/Result.h"

#include <functional>
#include <string>
#include <vector>

namespace equilorien::scenarios {

struct SensitivitySample {
    double assumption{0.0};
    std::string outcome;
};

// A boundary located between two samples that produced different outcomes.
// left/right follow sample order, so for a descending sweep left may be the
// larger number.
struct SensitivityThreshold {
    double leftAssumption{0.0};
    double rightAssumption{0.0};
    std::string leftOutcome;
    std::string rightOutcome;
};

struct SensitivityReport {
    std::string assumption;
    std::vector<SensitivitySample> samples;
    std::vector<SensitivityThreshold> thresholds;

    [[nodiscard]] bool outcomeChanged() const noexcept { return !thresholds.empty(); }
};

// Evaluates one numeric assumption at evenly spaced values and reports where the
// caller-supplied outcome changes. Each boundary is refined by bisection between
// the two neighbouring samples; the reported interval brackets the threshold.
[[nodiscard]] core::Result<SensitivityReport> analyzeSensitivity(
    std::string assumption,
    double from,
    double to,
    int sampleCount,
    const std::function<std::string(double)>& evaluate);

} // namespace equilorien::scenarios
