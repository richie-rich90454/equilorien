#include "TestHarness.h"

#include "Allocation/Allocator.h"
#include "Allocation/Alternatives.h"
#include "Allocation/MinimumSacrifice.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::allocation;

namespace {

AllocationCandidate makeCandidate(const std::string& id, int blocks, int incrementMinutes = 15, int minimum = 0)
{
    return AllocationCandidate{
        id,
        id,
        "academic",
        "",
        core::Duration::fromMinutes(minimum),
        core::Duration::fromMinutes(blocks * incrementMinutes),
        core::Duration::fromMinutes(incrementMinutes),
        minimum > 0,
        1.0};
}

BenefitFunction tableBenefit(const std::map<std::string, std::vector<double>>& blocks, double minutesPerBlock = 15.0)
{
    return [blocks, minutesPerBlock](const AllocationCandidate& candidate, core::Duration effort) {
        const auto found = blocks.find(candidate.id);
        if (found == blocks.end()) {
            return 0.0;
        }
        const auto count = static_cast<std::size_t>(std::max(0.0, effort.minutes() / minutesPerBlock));
        double total = 0.0;
        for (std::size_t i = 0; i < count && i < found->second.size(); ++i) {
            total += found->second[i];
        }
        return total;
    };
}

const AllocationEntry* findEntry(const AllocationResult& result, const std::string& id)
{
    const auto found = std::find_if(result.entries.begin(), result.entries.end(), [&](const AllocationEntry& entry) {
        return entry.candidateId == id;
    });
    return found == result.entries.end() ? nullptr : &*found;
}

// The reference example from the specification: 150 minutes, four assessments
// with effective course weights 18%, 6%, 8% and 20% and marginal assessment
// score improvements per 15-minute block.
AllocationProblem referenceProblem(int minutes)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(minutes);
    problem.objectiveId = "combined-course-grade-improvement";
    problem.candidates.push_back(makeCandidate("chemistry", 6));
    problem.candidates.push_back(makeCandidate("calculus", 3));
    problem.candidates.push_back(makeCandidate("english", 2));
    problem.candidates.push_back(makeCandidate("history", 8));
    return problem;
}

BenefitFunction referenceBenefit()
{
    const std::map<std::string, std::vector<double>> weightedBlocks{
        {"chemistry", {0.72, 0.54, 0.45, 0.36, 0.27, 0.18}},
        {"calculus", {0.24, 0.12, 0.06}},
        {"english", {0.48, 0.16}},
        {"history", {0.60, 0.60, 0.40, 0.40, 0.30, 0.20, 0.10, 0.10}},
    };
    return tableBenefit(weightedBlocks);
}

} // namespace

TEST(reference_example_150_minutes)
{
    const AllocationProblem problem = referenceProblem(150);
    const BenefitFunction benefit = referenceBenefit();

    const AllocationResult greedy = solveMarginal(problem, benefit);
    const AllocationResult optimal = solveDynamicProgram(problem, benefit);

    EXPECT_TRUE(greedy.status == core::SolverStatus::ProvenOptimal);
    EXPECT_TRUE(optimal.status == core::SolverStatus::ProvenOptimal);
    EXPECT_NEAR(greedy.objectiveValue, 4.85, 1e-9);
    EXPECT_NEAR(optimal.objectiveValue, 4.85, 1e-9);

    EXPECT_NEAR(findEntry(optimal, "chemistry")->allocated.minutes(), 60.0, 1e-9);
    EXPECT_NEAR(findEntry(optimal, "history")->allocated.minutes(), 75.0, 1e-9);
    EXPECT_NEAR(findEntry(optimal, "english")->allocated.minutes(), 15.0, 1e-9);
    EXPECT_NEAR(findEntry(optimal, "calculus")->allocated.minutes(), 0.0, 1e-9);
}

TEST(reference_example_195_minutes_and_next_marginal)
{
    const AllocationProblem problem = referenceProblem(195);
    const BenefitFunction benefit = referenceBenefit();
    const AllocationResult optimal = solveDynamicProgram(problem, benefit);

    EXPECT_NEAR(optimal.objectiveValue, 5.56, 1e-9);
    EXPECT_NEAR(findEntry(optimal, "chemistry")->allocated.minutes(), 75.0, 1e-9);
    EXPECT_NEAR(findEntry(optimal, "calculus")->allocated.minutes(), 15.0, 1e-9);
    EXPECT_NEAR(findEntry(optimal, "english")->allocated.minutes(), 15.0, 1e-9);
    EXPECT_NEAR(findEntry(optimal, "history")->allocated.minutes(), 90.0, 1e-9);

    // The next 15-minute block is worth +0.18 (the sixth Chemistry block).
    AllocationProblem next = problem;
    next.budget = core::Duration::fromMinutes(210);
    const AllocationResult extended = solveDynamicProgram(next, benefit);
    EXPECT_NEAR(extended.objectiveValue - optimal.objectiveValue, 0.18, 1e-9);
}

TEST(greedy_is_not_optimal_for_threshold_benefits_but_dp_is)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(45);
    problem.candidates.push_back(makeCandidate("a", 3));
    problem.candidates.push_back(makeCandidate("b", 3));

    // A requires three blocks before its large payoff; greedy cannot see it.
    const std::map<std::string, std::vector<double>> blocks{
        {"a", {1.0, 1.0, 10.0}},
        {"b", {2.0, 2.0, 2.0}},
    };
    const BenefitFunction benefit = tableBenefit(blocks);

    const AllocationResult greedy = solveMarginal(problem, benefit);
    const AllocationResult optimal = solveDynamicProgram(problem, benefit);

    EXPECT_TRUE(greedy.status == core::SolverStatus::FeasibleHeuristic);
    EXPECT_NEAR(greedy.objectiveValue, 6.0, 1e-9);
    EXPECT_TRUE(optimal.status == core::SolverStatus::ProvenOptimal);
    EXPECT_NEAR(optimal.objectiveValue, 12.0, 1e-9);
    EXPECT_TRUE(optimal.objectiveValue > greedy.objectiveValue);
}

TEST(concave_problem_reports_proven_optimal_for_greedy)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(30);
    problem.candidates.push_back(makeCandidate("a", 4));
    const BenefitFunction benefit = tableBenefit({{"a", {4.0, 3.0, 2.0, 1.0}}});
    const AllocationResult result = solveMarginal(problem, benefit);
    EXPECT_TRUE(result.status == core::SolverStatus::ProvenOptimal);
    EXPECT_NEAR(result.objectiveValue, 7.0, 1e-9);
}

TEST(mandatory_minimums_that_exceed_the_budget_are_infeasible)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(10);
    problem.candidates.push_back(makeCandidate("a", 4, 15, 15));
    const BenefitFunction benefit = tableBenefit({{"a", {1.0, 1.0, 1.0, 1.0}}});

    const AllocationResult greedy = solveMarginal(problem, benefit);
    const AllocationResult optimal = solveDynamicProgram(problem, benefit);
    EXPECT_TRUE(greedy.status == core::SolverStatus::Infeasible);
    EXPECT_TRUE(optimal.status == core::SolverStatus::Infeasible);
}

TEST(duplicate_candidate_ids_are_rejected)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(30);
    problem.candidates.push_back(makeCandidate("a", 2));
    problem.candidates.push_back(makeCandidate("a", 2));
    const AllocationResult result = solveDynamicProgram(problem, tableBenefit({{"a", {1.0, 1.0}}}));
    EXPECT_TRUE(result.status == core::SolverStatus::InvalidInput);
}

TEST(pareto_front_excludes_dominated_vectors)
{
    const std::vector<std::vector<double>> vectors{{1, 0}, {0, 1}, {1, 1}, {0, 0}};
    const auto front = paretoFront(vectors);
    EXPECT_EQ(front.size(), std::size_t{1});
    EXPECT_EQ(front.front(), std::size_t{2});

    const std::vector<std::vector<double>> incomparable{{1, 0}, {0, 1}};
    EXPECT_EQ(paretoFront(incomparable).size(), std::size_t{2});
}

TEST(alternatives_are_distinct_and_trade_offs_are_reported)
{
    const AllocationProblem problem = referenceProblem(150);
    const auto alternatives = generateAlternatives(problem, referenceBenefit());
    EXPECT_TRUE(alternatives.size() >= 3);
    EXPECT_TRUE(alternatives.front().id == "objective");
    for (std::size_t i = 1; i < alternatives.size(); ++i) {
        EXPECT_FALSE(alternatives[i].tradeoffs.empty());
    }
}

TEST(minimum_sacrifice_reports_what_remains_unfinished)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(60);
    problem.candidates.push_back(makeCandidate("a", 4));
    problem.candidates.push_back(makeCandidate("b", 4));
    const BenefitFunction benefit = tableBenefit({{"a", {5.0, 4.0, 3.0, 2.0}}, {"b", {4.0, 3.0, 2.0, 1.0}}});
    const SacrificePlan plan = planMinimumSacrifice(
        problem,
        benefit,
        [](const AllocationCandidate&, core::Duration unfulfilled) { return unfulfilled.minutes(); });

    EXPECT_NEAR(plan.demand.minutes(), 120.0, 1e-9);
    EXPECT_NEAR(plan.shortfall.minutes(), 60.0, 1e-9);
    EXPECT_FALSE(plan.items.empty());
    EXPECT_NEAR(plan.totalConsequence, 60.0, 1e-9);
    for (std::size_t i = 1; i < plan.items.size(); ++i) {
        EXPECT_TRUE(plan.items[i - 1].consequence >= plan.items[i].consequence);
    }
}

TEST(value_function_is_non_decreasing)
{
    const AllocationProblem problem = referenceProblem(150);
    const AllocationResult result = solveDynamicProgram(problem, referenceBenefit());
    EXPECT_FALSE(result.valueFunction.empty());
    for (std::size_t i = 1; i < result.valueFunction.size(); ++i) {
        EXPECT_TRUE(result.valueFunction[i].second >= result.valueFunction[i - 1].second - 1e-9);
    }
}

TEST(results_are_deterministic)
{
    const AllocationProblem problem = referenceProblem(150);
    const BenefitFunction benefit = referenceBenefit();
    const AllocationResult first = solveDynamicProgram(problem, benefit);
    const AllocationResult second = solveDynamicProgram(problem, benefit);
    EXPECT_EQ(first.entries.size(), second.entries.size());
    for (std::size_t i = 0; i < first.entries.size(); ++i) {
        EXPECT_EQ(first.entries[i].candidateId, second.entries[i].candidateId);
        EXPECT_EQ(first.entries[i].allocated.seconds(), second.entries[i].allocated.seconds());
        EXPECT_NEAR(first.entries[i].benefit, second.entries[i].benefit, 1e-12);
    }
    EXPECT_NEAR(first.objectiveValue, second.objectiveValue, 1e-12);
}

int main()
{
    return equilorien::testing::runAll();
}
