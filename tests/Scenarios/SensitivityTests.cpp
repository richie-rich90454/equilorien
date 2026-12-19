#include "Scenarios/Sensitivity.h"
#include "TestHarness.h"

#include <algorithm>
#include <cmath>
#include <string>

using namespace equilorien::scenarios;

TEST(sensitivity_samples_the_assumption_and_finds_a_threshold)
{
    auto report = analyzeSensitivity(
        "weekly budget",
        0.0,
        10.0,
        5,
        [](double value) { return value < 5.0 ? std::string("low") : std::string("high"); });

    EXPECT_TRUE(report.hasValue());
    if (!report) {
        return;
    }
    EXPECT_EQ(report.value().assumption, std::string("weekly budget"));
    EXPECT_EQ(report.value().samples.size(), std::size_t{5});
    EXPECT_TRUE(report.value().outcomeChanged());
    EXPECT_EQ(report.value().thresholds.size(), std::size_t{1});
    if (report.value().thresholds.empty()) {
        return;
    }

    const SensitivityThreshold& threshold = report.value().thresholds.front();
    EXPECT_TRUE(threshold.leftOutcome != threshold.rightOutcome);
    const double lower = std::min(threshold.leftAssumption, threshold.rightAssumption);
    const double upper = std::max(threshold.leftAssumption, threshold.rightAssumption);
    EXPECT_TRUE(lower <= 5.0);
    EXPECT_TRUE(upper >= 5.0);
    EXPECT_NEAR(upper, 5.0, 1e-6);
}

TEST(sensitivity_reports_no_threshold_for_a_constant_outcome)
{
    auto report = analyzeSensitivity(
        "budget", 0.0, 4.0, 5, [](double) { return std::string("always feasible"); });

    EXPECT_TRUE(report.hasValue());
    if (report) {
        EXPECT_FALSE(report.value().outcomeChanged());
        EXPECT_TRUE(report.value().thresholds.empty());
    }
}

TEST(sensitivity_supports_a_descending_sweep)
{
    auto report = analyzeSensitivity(
        "budget", 10.0, 0.0, 5, [](double value) { return value >= 5.0 ? std::string("high") : std::string("low"); });

    EXPECT_TRUE(report.hasValue());
    if (!report) {
        return;
    }
    EXPECT_TRUE(report.value().outcomeChanged());
    if (!report.value().thresholds.empty()) {
        const SensitivityThreshold& threshold = report.value().thresholds.front();
        const double lower = std::min(threshold.leftAssumption, threshold.rightAssumption);
        const double upper = std::max(threshold.leftAssumption, threshold.rightAssumption);
        EXPECT_TRUE(lower <= 5.0);
        EXPECT_TRUE(upper >= 5.0);
    }
}

TEST(sensitivity_validates_its_inputs)
{
    const auto evaluate = [](double) { return std::string("x"); };
    EXPECT_FALSE(analyzeSensitivity("a", 0.0, 10.0, 1, evaluate).hasValue());
    EXPECT_FALSE(analyzeSensitivity("a", 5.0, 5.0, 5, evaluate).hasValue());
    EXPECT_FALSE(analyzeSensitivity("a", 0.0, 10.0, 5, {}).hasValue());
}
