#include "Scenarios/Comparison.h"
#include "TestHarness.h"

#include <string>
#include <vector>

using namespace equilorien::scenarios;

TEST(comparison_reports_only_differing_dimensions)
{
    const std::vector<std::string> dimensions{"cost", "risk", "comfort"};
    const std::vector<ScenarioProfile> profiles{
        ScenarioProfile{"A",
            {{"cost", Value::integer(10)},
                {"risk", Value::text("low")},
                {"comfort", Value::integer(5)}}},
        ScenarioProfile{"B",
            {{"cost", Value::integer(12)},
                {"risk", Value::text("low")},
                {"comfort", Value::integer(5)}}}};

    const auto comparisons = compareScenarios(dimensions, profiles);
    EXPECT_EQ(comparisons.size(), std::size_t{1});
    if (comparisons.empty()) {
        return;
    }
    EXPECT_EQ(comparisons.front().dimension, std::string("cost"));
    EXPECT_EQ(comparisons.front().values.size(), std::size_t{2});
    EXPECT_EQ(comparisons.front().distinguishingScenarioIds.size(), std::size_t{1});
    if (!comparisons.front().distinguishingScenarioIds.empty()) {
        EXPECT_EQ(comparisons.front().distinguishingScenarioIds.front(), std::string("B"));
    }
}

TEST(comparison_ignores_dimensions_that_nobody_declares)
{
    const std::vector<std::string> dimensions{"cost", "prestige"};
    const std::vector<ScenarioProfile> profiles{
        ScenarioProfile{"A", {{"cost", Value::integer(10)}}},
        ScenarioProfile{"B", {{"cost", Value::integer(10)}}}};

    const auto comparisons = compareScenarios(dimensions, profiles);
    EXPECT_TRUE(comparisons.empty());
}

TEST(comparison_reports_presence_versus_absence)
{
    const std::vector<std::string> dimensions{"risk"};
    const std::vector<ScenarioProfile> profiles{
        ScenarioProfile{"A", {}},
        ScenarioProfile{"B", {{"risk", Value::text("high")}}}};

    const auto comparisons = compareScenarios(dimensions, profiles);
    EXPECT_EQ(comparisons.size(), std::size_t{1});
    if (comparisons.empty()) {
        return;
    }
    EXPECT_EQ(comparisons.front().values.front().value.kind(), ValueKind::Absent);
    EXPECT_EQ(comparisons.front().values.back().value, Value::text("high"));
}

TEST(comparison_across_three_scenarios_lists_every_distinguishing_profile)
{
    const std::vector<std::string> dimensions{"duration"};
    const std::vector<ScenarioProfile> profiles{
        ScenarioProfile{"A", {{"duration", Value::integer(30)}}},
        ScenarioProfile{"B", {{"duration", Value::integer(45)}}},
        ScenarioProfile{"C", {{"duration", Value::integer(30)}}}};

    const auto comparisons = compareScenarios(dimensions, profiles);
    EXPECT_EQ(comparisons.size(), std::size_t{1});
    if (comparisons.empty()) {
        return;
    }
    EXPECT_EQ(comparisons.front().distinguishingScenarioIds.size(), std::size_t{1});
    if (!comparisons.front().distinguishingScenarioIds.empty()) {
        EXPECT_EQ(comparisons.front().distinguishingScenarioIds.front(), std::string("B"));
    }
}
