// Uncertainty and decision scenarios: minimax regret, Pareto frontier,
// lexicographic objectives, recovery without double counting, and the
// distinction between unknown and zero.

#include "CorpusManifest.h"

#include "Core/Types.h"
#include "Decisions/Comparison.h"
#include "Decisions/Recovery.h"
#include "Decisions/Uncertainty.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace equilorien;
namespace decisions = equilorien::decisions;
namespace core = equilorien::core;

namespace {

decisions::OutcomeEstimate estimate(double value)
{
    return decisions::OutcomeEstimate{value, std::nullopt, std::nullopt, "points", core::Availability::Known,
                                      "corpus"};
}

} // namespace

CORPUS_SCENARIO(decisions_minimax_regret, "decisions",
                "Three alternatives scored in two scenarios: A {10, 0}, B {5, 5}, C {0, 10}; no probabilities.",
                "Regret is measured against the best value in each scenario, not the raw value: regrets are "
                "recomputed independently and the recommended alternative minimizes the maximum regret (B).",
                "max regrets 10, 5, 10; recommended B", {
                    decisions::ScenarioMatrix matrix;
                    matrix.alternativeIds = {"A", "B", "C"};
                    matrix.scenarioIds = {"s1", "s2"};
                    matrix.values = {{10.0, 0.0}, {5.0, 5.0}, {0.0, 10.0}};

                    const auto result = decisions::minimaxRegret(matrix);
                    EXPECT_TRUE(result.hasValue());
                    if (!result.hasValue()) {
                        return;
                    }
                    const decisions::MinimaxRegretResult& regret = result.value();
                    EXPECT_EQ(regret.recommended, std::size_t{1});
                    EXPECT_NEAR(regret.maxRegrets[0], 10.0, 1e-12);
                    EXPECT_NEAR(regret.maxRegrets[1], 5.0, 1e-12);
                    EXPECT_NEAR(regret.maxRegrets[2], 10.0, 1e-12);

                    // Independent reference: column maxima and regrets.
                    std::vector<double> columnMax(matrix.scenarioIds.size(), -1e300);
                    for (const auto& row : matrix.values) {
                        for (std::size_t s = 0; s < row.size(); ++s) {
                            columnMax[s] = std::max(columnMax[s], row[s]);
                        }
                    }
                    std::size_t referenceChoice = 0;
                    double referenceBest = 1e300;
                    for (std::size_t a = 0; a < matrix.values.size(); ++a) {
                        double worst = 0.0;
                        for (std::size_t s = 0; s < matrix.scenarioIds.size(); ++s) {
                            const double expected = columnMax[s] - matrix.values[a][s];
                            EXPECT_NEAR(regret.regrets[a][s], expected, 1e-12);
                            worst = std::max(worst, expected);
                        }
                        if (worst < referenceBest) {
                            referenceBest = worst;
                            referenceChoice = a;
                        }
                    }
                    EXPECT_EQ(regret.recommended, referenceChoice);
                    EXPECT_NEAR(regret.maxRegrets[regret.recommended], referenceBest, 1e-12);
                })

CORPUS_SCENARIO(decisions_pareto_frontier, "decisions",
                "Four plan candidates on quality (higher better) and cost (lower better): A(8,5), B(6,2), "
                "C(8,3), D(5,5).",
                "Only non-dominated candidates are returned (B and C): A is beaten by C and D by A. Equal "
                "vectors would not dominate each other.",
                "frontier {B, C}", {
                    decisions::ComparisonSpec spec;
                    spec.dimensions = {{"quality", "Quality", "points", true, 0, 10, 0, false},
                                       {"cost", "Cost", "euro", false, 0, 10, 0, false}};
                    const std::vector<decisions::PlanCandidate> candidates{
                        {"A", "academic", {8, 5}, {}},
                        {"B", "academic", {6, 2}, {}},
                        {"C", "academic", {8, 3}, {}},
                        {"D", "academic", {5, 5}, {}},
                    };
                    const std::vector<std::string> frontier = decisions::paretoFrontier(candidates, spec);
                    EXPECT_EQ(frontier.size(), std::size_t{2});
                    const auto contains = [&frontier](const std::string& id) {
                        return std::find(frontier.begin(), frontier.end(), id) != frontier.end();
                    };
                    EXPECT_TRUE(contains("B"));
                    EXPECT_TRUE(contains("C"));
                    EXPECT_FALSE(contains("A"));
                    EXPECT_FALSE(contains("D"));
                })

CORPUS_SCENARIO(decisions_lexicographic_objective, "decisions",
                "Candidates A(quality 80, cost 90), B(90, 10), C(90, 5); quality has priority over cost, "
                "cost is lower-is-better.",
                "The first differing dimension decides: C and B (quality 90) come before A (80), and among them C "
                "wins on cost. Ranks are C=0, B=1, A=2.",
                "order C, B, A", {
                    decisions::ComparisonSpec spec;
                    spec.dimensions = {{"quality", "Quality", "points", true, 0, 100, 0, false},
                                       {"cost", "Cost", "euro", false, 0, 100, 0, false}};
                    spec.lexicographicOrder = {"quality", "cost"};
                    const std::vector<decisions::PlanCandidate> candidates{
                        {"A", "academic", {80, 90}, {}},
                        {"B", "academic", {90, 10}, {}},
                        {"C", "academic", {90, 5}, {}},
                    };
                    const auto ranked = decisions::rankLexicographically(candidates, spec);
                    EXPECT_TRUE(ranked.hasValue());
                    if (!ranked.hasValue()) {
                        return;
                    }
                    EXPECT_EQ(ranked.value().size(), std::size_t{3});
                    EXPECT_EQ(ranked.value()[0].id, std::string("C"));
                    EXPECT_EQ(ranked.value()[1].id, std::string("B"));
                    EXPECT_EQ(ranked.value()[2].id, std::string("A"));
                    EXPECT_EQ(ranked.value()[0].rank, std::size_t{0});
                    EXPECT_EQ(ranked.value()[1].rank, std::size_t{1});
                    EXPECT_EQ(ranked.value()[2].rank, std::size_t{2});
                })

CORPUS_SCENARIO(decisions_recovery_without_double_counting, "decisions",
                "Prepare now 65; limited preparation 70; a retake worth 90 after 30 minutes; effort 20/hour, "
                "opportunity cost 5, uncertainty penalty 2; BestOf.",
                "The recovered outcome is max(70, 90) = 90, never 70+90; net value subtracts each cost once "
                "(90-10-5-2 = 73) and the advantage over preparing now is 8.",
                "recovered 90, net 73, advantage 8", {
                    decisions::RecoveryComparison comparison;
                    comparison.prepareNow = estimate(65.0);
                    comparison.limitedPreparation = estimate(70.0);
                    comparison.recovery.id = "retake";
                    comparison.recovery.description = "retake the assessment";
                    comparison.recovery.requiredEffort = core::Duration::fromMinutes(30.0);
                    comparison.recovery.expectedScore = 90.0;
                    comparison.recovery.availability = core::Availability::Known;
                    comparison.policy = decisions::AttemptPolicy::BestOf;
                    comparison.effortCostPerHour = 20.0;
                    comparison.opportunityCost = 5.0;
                    comparison.uncertaintyPenalty = 2.0;

                    const decisions::RecoveryAssessment result = decisions::evaluateRecovery(comparison);
                    EXPECT_TRUE(result.feasible);
                    EXPECT_TRUE(result.recoveredOutcome.has_value());
                    EXPECT_TRUE(result.recoveryNetValue.has_value());
                    EXPECT_TRUE(result.advantageOverPrepareNow.has_value());
                    if (result.recoveredOutcome) {
                        EXPECT_NEAR(*result.recoveredOutcome, 90.0, 1e-12);
                        EXPECT_TRUE(*result.recoveredOutcome <= 90.0 + 1e-12); // never 160
                    }
                    if (result.recoveryNetValue) {
                        EXPECT_NEAR(*result.recoveryNetValue, 73.0, 1e-12);
                    }
                    if (result.advantageOverPrepareNow) {
                        EXPECT_NEAR(*result.advantageOverPrepareNow, 8.0, 1e-12);
                    }
                    EXPECT_EQ(result.futureEffort, core::Duration::fromMinutes(30));
                })

CORPUS_SCENARIO(decisions_unknown_vs_zero, "decisions",
                "A scenario whose values are all 0 with no probabilities, then with probabilities; an attempt "
                "list mixing a known 0 with an unknown value; a Metric that is unknown versus known 0.",
                "A zero is a value and an unknown is not: the expectation stays unavailable without "
                "probabilities but is exactly 0 with them; averaging ignores the unknown but returns the known 0; "
                "an all-unknown list returns nothing; Metric unknown has no value while known(0) does.",
                std::nullopt, {
                    EXPECT_FALSE(core::Metric<double>::unknown().hasValue());
                    EXPECT_TRUE(core::Metric<double>::known(0.0).hasValue());

                    decisions::ScenarioMatrix matrix;
                    matrix.alternativeIds = {"A"};
                    matrix.scenarioIds = {"s1", "s2"};
                    matrix.values = {{0.0, 0.0}};
                    matrix.probabilities = {std::nullopt, std::nullopt};

                    auto summary = decisions::summarizeScenario(matrix, 0);
                    EXPECT_TRUE(summary.hasValue());
                    if (summary.hasValue()) {
                        EXPECT_FALSE(summary.value().expected.has_value());
                        EXPECT_EQ(summary.value().expectedAvailability, core::Availability::Unknown);
                        EXPECT_NEAR(summary.value().worstCase, 0.0, 1e-12);
                    }

                    matrix.probabilities = std::vector<std::optional<double>>{0.0, 1.0};
                    summary = decisions::summarizeScenario(matrix, 0);
                    EXPECT_TRUE(summary.hasValue());
                    if (summary.hasValue()) {
                        EXPECT_TRUE(summary.value().expected.has_value());
                        if (summary.value().expected) {
                            EXPECT_NEAR(*summary.value().expected, 0.0, 1e-12);
                        }
                        EXPECT_EQ(summary.value().expectedAvailability, core::Availability::Known);
                    }

                    const std::vector<decisions::AttemptOutcome> mixed{
                        {0.0, core::Availability::Known}, {5.0, core::Availability::Unknown}};
                    const auto average = decisions::applyAttemptPolicy(decisions::AttemptPolicy::Average, mixed);
                    EXPECT_TRUE(average.has_value());
                    if (average) {
                        EXPECT_NEAR(*average, 0.0, 1e-12);
                    }

                    const std::vector<decisions::AttemptOutcome> allUnknown{
                        {5.0, core::Availability::Unknown}};
                    EXPECT_FALSE(
                        decisions::applyAttemptPolicy(decisions::AttemptPolicy::Average, allUnknown).has_value());
                })
