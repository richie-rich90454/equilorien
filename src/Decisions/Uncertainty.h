#pragma once

#include "Core/Result.h"
#include "Core/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace equilorien::decisions {

// An interval carries no probability. It is a range, not a distribution.
struct IntervalValue {
    double lower{0.0};
    double upper{0.0};

    [[nodiscard]] bool contains(double value) const noexcept;
    [[nodiscard]] double width() const noexcept;
};

// Conservative and worst-case readings of an interval coincide unless the
// caller supplies a more specific model: the guaranteed value is the lower end.
[[nodiscard]] double conservativeValue(const IntervalValue& interval);
[[nodiscard]] double worstCaseValue(const IntervalValue& interval);

// No expected value exists for an interval alone. When the caller explicitly
// supplies the probability of the lower endpoint, the two-point expectation
// p*lower + (1-p)*upper is returned. Otherwise nullopt.
[[nodiscard]] std::optional<double> expectedValue(
    const IntervalValue& interval,
    std::optional<double> probabilityOfLower = std::nullopt);

// A scenario matrix keeps probabilities optional. Values must share one unit
// for minimax regret to be meaningful.
struct ScenarioMatrix {
    std::vector<std::string> alternativeIds;
    std::vector<std::string> scenarioIds;
    std::vector<std::vector<double>> values; // [alternative][scenario]
    std::vector<std::optional<double>> probabilities; // per scenario
    bool valuesComparable{true};
    std::string unit;
};

struct ScenarioSummary {
    core::Availability availability{core::Availability::Known};
    double worstCase{0.0};
    double bestCase{0.0};
    std::optional<double> expected;
    core::Availability expectedAvailability{core::Availability::Unknown};
    std::string basis;
};

[[nodiscard]] core::Result<ScenarioSummary> summarizeScenario(
    const ScenarioMatrix& matrix,
    std::size_t alternativeIndex);

struct MinimaxRegretResult {
    // regrets[alternative][scenario] = V*(scenario) - V(alternative, scenario)
    std::vector<std::vector<double>> regrets;
    std::vector<double> maxRegrets;
    std::size_t recommended{0};
    core::Availability availability{core::Availability::Known};
    std::string basis;
};

// Minimax regret is applied only when values are comparable and every
// alternative is scored in every scenario. Probabilities are not required and
// are never inferred.
[[nodiscard]] core::Result<MinimaxRegretResult> minimaxRegret(const ScenarioMatrix& matrix);

} // namespace equilorien::decisions
