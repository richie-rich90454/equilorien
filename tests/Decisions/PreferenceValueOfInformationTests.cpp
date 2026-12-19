#include "Decisions/Preferences.h"
#include "Decisions/ValueOfInformation.h"
#include "TestHarness.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace equilorien::decisions;
using namespace equilorien::core;

Instant at(int minutes)
{
    return Instant(std::chrono::seconds(minutes * 60));
}

} // namespace

TEST(pairwise_preferences_have_a_direction)
{
    Preference preference;
    preference.kind = PreferenceKind::PairwiseComparison;
    preference.subjectA = "study";
    preference.subjectB = "chores";

    const auto preferred = comparePairwise(preference, "study", "chores");
    EXPECT_TRUE(preferred.has_value());
    if (preferred.has_value()) {
        EXPECT_EQ(*preferred, -1);
    }
    const auto reversed = comparePairwise(preference, "chores", "study");
    EXPECT_TRUE(reversed.has_value());
    if (reversed.has_value()) {
        EXPECT_EQ(*reversed, 1);
    }
    EXPECT_FALSE(comparePairwise(preference, "study", "sleep").has_value());
}

TEST(scoped_priorities_expire_and_are_context_bound)
{
    Preference preference;
    preference.kind = PreferenceKind::ScopedPriority;
    preference.subjectA = "exam";
    preference.subjectB = "project";
    preference.scopeContext = "finals";
    preference.scopeStart = at(10);
    preference.scopeEnd = at(20);

    EXPECT_FALSE(isActive(preference, at(5), "finals"));
    EXPECT_TRUE(isActive(preference, at(15), "finals"));
    EXPECT_FALSE(isActive(preference, at(15), "holiday"));
    EXPECT_FALSE(isActive(preference, at(25), "finals"));
}

TEST(other_preference_kinds_keep_their_meaning)
{
    Preference minimum;
    minimum.kind = PreferenceKind::MinimumAcceptableOutcome;
    minimum.minimumAcceptable = 70.0;
    EXPECT_TRUE(meetsMinimumAcceptable(minimum, 75.0));
    EXPECT_FALSE(meetsMinimumAcceptable(minimum, 65.0));

    Preference indifference;
    indifference.kind = PreferenceKind::Indifference;
    indifference.indifferenceBand = 2.0;
    EXPECT_TRUE(isIndifferent(indifference, 10.0, 11.5));
    EXPECT_FALSE(isIndifferent(indifference, 10.0, 13.0));

    Preference allocation;
    allocation.kind = PreferenceKind::ProtectedAllocation;
    allocation.protectedAllocation = Percentage(30.0);
    const auto protectedShare = protectedAllocation(allocation);
    EXPECT_TRUE(protectedShare.has_value());
    if (protectedShare.has_value()) {
        EXPECT_NEAR(protectedShare->value(), 30.0, 1e-12);
    }

    // Preferences are not predictions: a minimum acceptable outcome does not
    // produce a probability.
    EXPECT_FALSE(meetsMinimumAcceptable(indifference, 100.0));
}

TEST(value_of_information_ranks_only_inputs_that_change_the_decision)
{
    const EvaluationOutcome baseline{"study math", 100.0, Availability::Known};
    const std::vector<UncertainInput> inputs{
        UncertainInput{"grade-weight", "exam weight", {0.2, 0.4}},
        UncertainInput{"weather", "weather", {1.0, 2.0}},
    };
    const auto evaluator = [](const std::string& inputId, double value) -> EvaluationOutcome {
        if (inputId == "grade-weight" && value >= 0.4) {
            return EvaluationOutcome{"study physics", 120.0, Availability::Known};
        }
        return EvaluationOutcome{"study math", 100.0, Availability::Known};
    };

    const ValueOfInformationReport report = analyzeValueOfInformation(baseline, inputs, evaluator);
    EXPECT_EQ(report.baselineRecommendation, std::string("study math"));
    EXPECT_EQ(report.ranked.size(), std::size_t{2});
    EXPECT_EQ(report.ranked.front().inputId, std::string("grade-weight"));
    EXPECT_TRUE(report.ranked.front().changesRecommendation);
    EXPECT_NEAR(report.ranked.front().decisionImpact, 20.0, 1e-12);
    EXPECT_FALSE(report.ranked.front().prompt.empty());

    EXPECT_TRUE(std::find(report.ignorableInputIds.begin(), report.ignorableInputIds.end(), "weather")
        != report.ignorableInputIds.end());
    for (const ValueOfInformationEntry& entry : report.ranked) {
        if (!entry.changesRecommendation) {
            EXPECT_TRUE(entry.prompt.empty());
        }
    }
}

TEST(value_of_information_ignores_unknown_outcomes)
{
    const EvaluationOutcome baseline{"do A", 10.0, Availability::Known};
    const std::vector<UncertainInput> inputs{UncertainInput{"x", "x", {1.0, 2.0}}};
    const auto evaluator = [](const std::string&, double value) -> EvaluationOutcome {
        if (value > 1.0) {
            return EvaluationOutcome{"do B", 20.0, Availability::Unknown};
        }
        return EvaluationOutcome{"do A", 10.0, Availability::Known};
    };

    const ValueOfInformationReport report = analyzeValueOfInformation(baseline, inputs, evaluator);
    EXPECT_FALSE(report.ranked.front().changesRecommendation);
    EXPECT_TRUE(report.ranked.front().prompt.empty());
}
