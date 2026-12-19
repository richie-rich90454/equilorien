#include "Decisions/OpportunityCost.h"
#include "TestHarness.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace equilorien::decisions;
using namespace equilorien::core;

std::optional<PlanEvaluation> greedyPlan(const std::vector<CandidatePlan>& available)
{
    if (available.empty()) {
        return std::nullopt;
    }
    std::vector<CandidatePlan> sorted = available;
    std::sort(sorted.begin(), sorted.end(), [](const CandidatePlan& a, const CandidatePlan& b) {
        return a.value > b.value;
    });

    PlanEvaluation evaluation;
    std::set<std::string> used;
    for (const CandidatePlan& candidate : sorted) {
        bool conflict = false;
        for (const std::string& resource : candidate.resourceIds) {
            conflict = conflict || used.count(resource) != 0;
        }
        if (conflict) {
            continue;
        }
        used.insert(candidate.resourceIds.begin(), candidate.resourceIds.end());
        evaluation.selectedIds.push_back(candidate.id);
        evaluation.value += candidate.value;
    }
    evaluation.status = SolverStatus::ProvenOptimal;
    evaluation.basis = "greedy feasible combination";
    return evaluation;
}

} // namespace

TEST(opportunity_cost_uses_a_feasible_counterfactual_plan)
{
    const std::vector<CandidatePlan> candidates{
        CandidatePlan{"A", 10.0, Availability::Known, {"room"}},
        CandidatePlan{"B", 9.0, Availability::Known, {"room"}},
        CandidatePlan{"C", 8.0, Availability::Known, {"lab"}},
    };

    const OpportunityCostReport report = computeOpportunityCosts(candidates, greedyPlan);
    EXPECT_TRUE(report.bestPlan.has_value());
    EXPECT_EQ(report.availability, Availability::Known);
    if (report.bestPlan.has_value()) {
        EXPECT_NEAR(report.bestPlan->value, 18.0, 1e-12); // A + C
    }

    EXPECT_EQ(report.entries.size(), candidates.size());
    for (const OpportunityCostEntry& entry : report.entries) {
        if (entry.candidateId == "A") {
            EXPECT_TRUE(entry.displacedPlan.has_value());
            EXPECT_TRUE(entry.opportunityCost.has_value());
            if (entry.displacedPlan.has_value()) {
                // B + C, not merely the next item B.
                EXPECT_NEAR(entry.displacedPlan->value, 17.0, 1e-12);
                EXPECT_EQ(entry.displacedPlan->selectedIds.size(), std::size_t{2});
            }
            if (entry.opportunityCost.has_value()) {
                EXPECT_NEAR(*entry.opportunityCost, 1.0, 1e-12);
            }
        } else if (entry.candidateId == "B") {
            if (entry.opportunityCost.has_value()) {
                EXPECT_NEAR(*entry.opportunityCost, 0.0, 1e-12);
            }
        } else if (entry.candidateId == "C") {
            if (entry.opportunityCost.has_value()) {
                EXPECT_NEAR(*entry.opportunityCost, 8.0, 1e-12);
            }
        }
    }
}

TEST(opportunity_cost_without_evaluator_is_unknown)
{
    const OpportunityCostReport report = computeOpportunityCosts({}, BestPlanEvaluator{});
    EXPECT_EQ(report.availability, Availability::Unknown);
    EXPECT_TRUE(report.entries.empty());
}
