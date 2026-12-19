#include "Scenarios/Sensitivity.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace equilorien::scenarios {
namespace {

constexpr int refinementIterations = 60;
constexpr double relativeTolerance = 1e-9;

SensitivityThreshold refineBoundary(
    double left,
    double right,
    std::string leftOutcome,
    std::string rightOutcome,
    const std::function<std::string(double)>& evaluate)
{
    for (int iteration = 0; iteration < refinementIterations; ++iteration) {
        const double scale = std::max({1.0, std::abs(left), std::abs(right)});
        if (std::abs(right - left) <= relativeTolerance * scale) {
            break;
        }
        const double middle = (left + right) / 2.0;
        const std::string middleOutcome = evaluate(middle);
        if (middleOutcome == leftOutcome) {
            left = middle;
        } else {
            right = middle;
            rightOutcome = middleOutcome;
        }
    }
    return SensitivityThreshold{left, right, std::move(leftOutcome), std::move(rightOutcome)};
}

} // namespace

core::Result<SensitivityReport> analyzeSensitivity(
    std::string assumption,
    double from,
    double to,
    int sampleCount,
    const std::function<std::string(double)>& evaluate)
{
    if (sampleCount < 2) {
        return core::makeError(
            core::ErrorCode::InvalidArgument, "at least two samples are required", assumption);
    }
    if (from == to) {
        return core::makeError(
            core::ErrorCode::InvalidArgument, "the sampled range is empty", assumption);
    }
    if (!evaluate) {
        return core::makeError(
            core::ErrorCode::InvalidArgument, "no evaluation callback was supplied", assumption);
    }
    if (!std::isfinite(from) || !std::isfinite(to)) {
        return core::makeError(
            core::ErrorCode::InvalidArgument, "the sampled range must be finite", assumption);
    }

    SensitivityReport report;
    report.assumption = std::move(assumption);

    const double step = (to - from) / static_cast<double>(sampleCount - 1);
    for (int index = 0; index < sampleCount; ++index) {
        const double value = from + step * static_cast<double>(index);
        report.samples.push_back(SensitivitySample{value, evaluate(value)});
    }

    for (std::size_t index = 0; index + 1 < report.samples.size(); ++index) {
        const SensitivitySample& left = report.samples[index];
        const SensitivitySample& right = report.samples[index + 1];
        if (left.outcome == right.outcome) {
            continue;
        }
        report.thresholds.push_back(refineBoundary(
            left.assumption, right.assumption, left.outcome, right.outcome, evaluate));
    }

    return report;
}

} // namespace equilorien::scenarios
