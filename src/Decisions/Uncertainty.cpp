#include "Decisions/Uncertainty.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {
namespace {

std::optional<core::Error> validateMatrix(const ScenarioMatrix& matrix)
{
    if (matrix.alternativeIds.size() != matrix.values.size()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "scenario matrix rows do not match the alternative count",
            "decisions.uncertainty");
    }
    for (const std::vector<double>& row : matrix.values) {
        if (row.size() != matrix.scenarioIds.size()) {
            return core::makeError(
                core::ErrorCode::InvalidArgument,
                "scenario matrix columns do not match the scenario count",
                "decisions.uncertainty");
        }
    }
    if (!matrix.probabilities.empty() && matrix.probabilities.size() != matrix.scenarioIds.size()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "probability entries do not match the scenario count",
            "decisions.uncertainty");
    }
    return std::nullopt;
}

} // namespace

bool IntervalValue::contains(double value) const noexcept
{
    return value >= lower && value <= upper;
}

double IntervalValue::width() const noexcept
{
    return upper - lower;
}

double conservativeValue(const IntervalValue& interval)
{
    return interval.lower;
}

double worstCaseValue(const IntervalValue& interval)
{
    return interval.lower;
}

std::optional<double> expectedValue(
    const IntervalValue& interval,
    std::optional<double> probabilityOfLower)
{
    if (!probabilityOfLower || *probabilityOfLower < 0.0 || *probabilityOfLower > 1.0) {
        return std::nullopt;
    }
    return *probabilityOfLower * interval.lower + (1.0 - *probabilityOfLower) * interval.upper;
}

core::Result<ScenarioSummary> summarizeScenario(
    const ScenarioMatrix& matrix,
    std::size_t alternativeIndex)
{
    if (const auto error = validateMatrix(matrix)) {
        return *error;
    }
    if (alternativeIndex >= matrix.values.size() || matrix.values[alternativeIndex].empty()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "alternative index is out of range or has no scenarios",
            "decisions.uncertainty");
    }

    const std::vector<double>& row = matrix.values[alternativeIndex];
    ScenarioSummary summary;
    summary.worstCase = *std::min_element(row.begin(), row.end());
    summary.bestCase = *std::max_element(row.begin(), row.end());

    bool hasAllProbabilities = !matrix.probabilities.empty();
    double probabilitySum = 0.0;
    for (const std::optional<double>& probability : matrix.probabilities) {
        if (!probability) {
            hasAllProbabilities = false;
            break;
        }
        probabilitySum += *probability;
    }

    if (!hasAllProbabilities) {
        summary.expected = std::nullopt;
        summary.expectedAvailability = core::Availability::Unknown;
        summary.basis = "no complete probability model supplied; an interval or scenario set is not a distribution";
    } else if (std::fabs(probabilitySum - 1.0) > 1e-6) {
        summary.expected = std::nullopt;
        summary.expectedAvailability = core::Availability::Unknown;
        summary.basis = "declared probabilities do not sum to one; they are not renormalized silently";
    } else {
        double expected = 0.0;
        for (std::size_t i = 0; i < row.size(); ++i) {
            expected += *matrix.probabilities[i] * row[i];
        }
        summary.expected = expected;
        summary.expectedAvailability = core::Availability::Known;
        summary.basis = "expected value under the supplied probability model";
    }
    return summary;
}

core::Result<MinimaxRegretResult> minimaxRegret(const ScenarioMatrix& matrix)
{
    if (!matrix.valuesComparable) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "minimax regret requires values that are comparable in one unit",
            "decisions.uncertainty");
    }
    if (const auto error = validateMatrix(matrix)) {
        return *error;
    }
    if (matrix.values.empty() || matrix.scenarioIds.empty()) {
        return core::makeError(
            core::ErrorCode::InvalidArgument,
            "minimax regret requires at least one alternative and one scenario",
            "decisions.uncertainty");
    }

    const std::size_t alternatives = matrix.values.size();
    const std::size_t scenarios = matrix.scenarioIds.size();

    std::vector<double> bestPerScenario(scenarios, -std::numeric_limits<double>::infinity());
    for (std::size_t theta = 0; theta < scenarios; ++theta) {
        for (std::size_t x = 0; x < alternatives; ++x) {
            bestPerScenario[theta] = std::max(bestPerScenario[theta], matrix.values[x][theta]);
        }
    }

    MinimaxRegretResult result;
    result.regrets.assign(alternatives, std::vector<double>(scenarios, 0.0));
    result.maxRegrets.assign(alternatives, 0.0);

    for (std::size_t x = 0; x < alternatives; ++x) {
        double worstRegret = 0.0;
        for (std::size_t theta = 0; theta < scenarios; ++theta) {
            const double regret = bestPerScenario[theta] - matrix.values[x][theta];
            result.regrets[x][theta] = regret;
            worstRegret = std::max(worstRegret, regret);
        }
        result.maxRegrets[x] = worstRegret;
    }

    result.recommended = 0;
    for (std::size_t x = 1; x < alternatives; ++x) {
        if (result.maxRegrets[x] < result.maxRegrets[result.recommended]) {
            result.recommended = x;
        }
    }
    result.availability = core::Availability::Known;
    result.basis = "R(x,theta) = V*(theta) - V(x,theta); minimizes the maximum regret over "
        + std::to_string(alternatives) + " alternative(s) and " + std::to_string(scenarios)
        + " scenario(s); no probabilities are used";
    return result;
}

} // namespace equilorien::decisions
