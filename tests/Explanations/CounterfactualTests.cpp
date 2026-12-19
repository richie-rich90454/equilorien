#include "Explanations/Counterfactual.h"
#include "TestHarness.h"

#include <string>

using namespace equilorien::explanations;

namespace {

ComparativeResult comparison(
    const std::string& alternative,
    double margin,
    bool substantive,
    bool feasible = true)
{
    ComparativeResult result;
    result.chosen = "Chosen";
    result.alternative = alternative;
    result.result = "recorded outcome for " + alternative;
    result.substantive = substantive;
    result.feasible = feasible;
    result.margin = margin;
    return result;
}

} // namespace

TEST(counterfactuals_include_every_alternative)
{
    ExplanationTrace trace;
    trace.comparisons.push_back(comparison("Plan A", 0.4, true));
    trace.comparisons.push_back(comparison("Plan B", 0.1, true));

    const auto explanations = explainWhyNotSelected(trace);
    EXPECT_EQ(explanations.size(), std::size_t{2});
    for (const Counterfactual& item : explanations) {
        EXPECT_FALSE(item.alternative.empty());
        EXPECT_TRUE(item.explanation.find(item.alternative) != std::string::npos);
    }
}

TEST(counterfactuals_label_ties_as_ties)
{
    ExplanationTrace trace;
    trace.comparisons.push_back(comparison("Plan A", 0.2, true));
    trace.comparisons.push_back(comparison("Plan B", 0.0, false));

    const auto explanations = explainWhyNotSelected(trace);
    EXPECT_EQ(explanations.size(), std::size_t{2});
    for (const Counterfactual& item : explanations) {
        if (item.alternative == "Plan B") {
            EXPECT_TRUE(item.tie);
            EXPECT_TRUE(item.explanation.find("tie-break") != std::string::npos);
            EXPECT_TRUE(item.explanation.find("not a substantive advantage") != std::string::npos);
        } else {
            EXPECT_FALSE(item.tie);
        }
    }
}

TEST(counterfactual_marks_the_nearest_useful_feasible_alternative)
{
    ExplanationTrace trace;
    trace.comparisons.push_back(comparison("Plan A", 0.5, true));
    trace.comparisons.push_back(comparison("Plan B", 0.1, true));
    trace.comparisons.push_back(comparison("Plan C", 0.05, true, false));
    trace.comparisons.push_back(comparison("Plan D", 0.0, false));

    const auto explanations = explainWhyNotSelected(trace);
    int nearestCount = 0;
    for (const Counterfactual& item : explanations) {
        if (item.nearestUseful) {
            ++nearestCount;
            EXPECT_EQ(item.alternative, std::string("Plan B"));
            EXPECT_FALSE(item.tie);
        }
    }
    EXPECT_EQ(nearestCount, 1);
}

TEST(counterfactual_never_marks_a_tie_as_nearest)
{
    ExplanationTrace trace;
    trace.comparisons.push_back(comparison("Plan A", 0.0, false));
    trace.comparisons.push_back(comparison("Plan B", 0.0, false));

    const auto explanations = explainWhyNotSelected(trace);
    for (const Counterfactual& item : explanations) {
        EXPECT_FALSE(item.nearestUseful);
    }
}

TEST(counterfactual_without_comparisons_is_empty)
{
    EXPECT_TRUE(explainWhyNotSelected(ExplanationTrace{}).empty());
}
