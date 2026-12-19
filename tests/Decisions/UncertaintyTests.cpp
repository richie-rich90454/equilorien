#include "Decisions/Uncertainty.h"
#include "TestHarness.h"

#include <optional>
#include <vector>

namespace {

using namespace equilorien::decisions;
using namespace equilorien::core;

} // namespace

TEST(interval_is_not_a_probability_distribution)
{
    const IntervalValue interval{10.0, 20.0};
    EXPECT_TRUE(interval.contains(15.0));
    EXPECT_NEAR(interval.width(), 10.0, 1e-12);
    EXPECT_NEAR(conservativeValue(interval), 10.0, 1e-12);
    EXPECT_NEAR(worstCaseValue(interval), 10.0, 1e-12);

    EXPECT_FALSE(expectedValue(interval).has_value());
    const std::optional<double> midpoint = expectedValue(interval, 0.5);
    EXPECT_TRUE(midpoint.has_value());
    if (midpoint.has_value()) {
        EXPECT_NEAR(*midpoint, 15.0, 1e-12);
    }
}

TEST(scenario_summary_only_has_expectation_with_probabilities)
{
    ScenarioMatrix matrix;
    matrix.alternativeIds = {"A"};
    matrix.scenarioIds = {"s1", "s2"};
    matrix.values = {{10.0, 20.0}};
    matrix.probabilities = {std::nullopt, std::nullopt};

    const auto summary = summarizeScenario(matrix, 0);
    EXPECT_TRUE(summary.hasValue());
    if (summary.hasValue()) {
        EXPECT_NEAR(summary.value().worstCase, 10.0, 1e-12);
        EXPECT_NEAR(summary.value().bestCase, 20.0, 1e-12);
        EXPECT_FALSE(summary.value().expected.has_value());
        EXPECT_EQ(summary.value().expectedAvailability, Availability::Unknown);
    }

    matrix.probabilities = std::vector<std::optional<double>>{0.5, 0.5};
    const auto withProbabilities = summarizeScenario(matrix, 0);
    EXPECT_TRUE(withProbabilities.hasValue());
    if (withProbabilities.hasValue()) {
        EXPECT_TRUE(withProbabilities.value().expected.has_value());
        if (withProbabilities.value().expected.has_value()) {
            EXPECT_NEAR(*withProbabilities.value().expected, 15.0, 1e-12);
        }
        EXPECT_EQ(withProbabilities.value().expectedAvailability, Availability::Known);
    }
}

TEST(minimax_regret_uses_regret_not_raw_value)
{
    ScenarioMatrix matrix;
    matrix.alternativeIds = {"A", "B", "C"};
    matrix.scenarioIds = {"s1", "s2"};
    matrix.values = {
        {10.0, 0.0},
        {5.0, 5.0},
        {0.0, 10.0},
    };

    const auto result = minimaxRegret(matrix);
    EXPECT_TRUE(result.hasValue());
    if (!result.hasValue()) {
        return;
    }
    const MinimaxRegretResult& regret = result.value();
    EXPECT_EQ(regret.recommended, std::size_t{1});
    EXPECT_NEAR(regret.maxRegrets[0], 10.0, 1e-12);
    EXPECT_NEAR(regret.maxRegrets[1], 5.0, 1e-12);
    EXPECT_NEAR(regret.maxRegrets[2], 10.0, 1e-12);
    EXPECT_NEAR(regret.regrets[1][0], 5.0, 1e-12);
    EXPECT_NEAR(regret.regrets[1][1], 5.0, 1e-12);
    EXPECT_NEAR(regret.regrets[0][0], 0.0, 1e-12);
    EXPECT_NEAR(regret.regrets[2][1], 0.0, 1e-12);
}

TEST(minimax_regret_requires_comparable_values)
{
    ScenarioMatrix matrix;
    matrix.alternativeIds = {"A", "B"};
    matrix.scenarioIds = {"s1"};
    matrix.values = {{1.0}, {2.0}};
    matrix.valuesComparable = false;

    const auto result = minimaxRegret(matrix);
    EXPECT_FALSE(result.hasValue());
    if (!result.hasValue()) {
        EXPECT_EQ(result.error().code, ErrorCode::InvalidArgument);
    }
}

TEST(minimax_regret_rejects_malformed_matrices)
{
    ScenarioMatrix matrix;
    matrix.alternativeIds = {"A"};
    matrix.scenarioIds = {"s1", "s2"};
    matrix.values = {{1.0}};

    const auto result = minimaxRegret(matrix);
    EXPECT_FALSE(result.hasValue());
}
