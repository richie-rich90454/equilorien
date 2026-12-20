// Grouped/shared-preparation allocation: the group benefit is a function of
// the group total, so it must never be equal to the sum of independent
// candidate benefits just by construction.

#include "TestHarness.h"

#include "Allocation/Allocator.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace equilorien;
using namespace equilorien::allocation;

namespace {

AllocationCandidate makeCandidate(
    const std::string& id,
    int blocks,
    const std::string& groupId = "",
    int incrementMinutes = 15,
    int minimum = 0)
{
    return AllocationCandidate{
        id,
        id,
        "academic",
        groupId,
        core::Duration::fromMinutes(minimum),
        core::Duration::fromMinutes(blocks * incrementMinutes),
        core::Duration::fromMinutes(incrementMinutes),
        minimum > 0,
        1.0};
}

BenefitFunction tableBenefit(const std::map<std::string, std::vector<double>>& blocks)
{
    return [blocks](const AllocationCandidate& candidate, core::Duration effort) {
        const auto found = blocks.find(candidate.id);
        if (found == blocks.end()) {
            return 0.0;
        }
        const auto count = static_cast<std::size_t>(std::max(0.0, effort.minutes() / 15.0));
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

double sqrtBenefit(core::Duration effort)
{
    return std::sqrt(std::max(0.0, effort.minutes()) / 30.0) * 5.0;
}

// Exhaustive search over small grouped instances.
double bruteForce(
    const AllocationProblem& problem,
    const BenefitFunction& benefit,
    const GroupBenefitFunction& groupBenefit)
{
    std::map<std::string, core::Duration> allocation;
    double best = -1.0;

    const auto evaluate = [&]() {
        std::map<std::string, core::Duration> totals;
        core::Duration used{};
        double value = 0.0;
        for (const auto& candidate : problem.candidates) {
            const core::Duration effort = allocation[candidate.id];
            used += effort;
            if (candidate.groupId.empty()) {
                value += benefit(candidate, effort);
            } else {
                totals[candidate.groupId] += effort;
            }
        }
        if (used > problem.budget) {
            return;
        }
        for (const auto& [groupId, total] : totals) {
            value += groupBenefit(groupId, total);
        }
        best = std::max(best, value);
    };

    const std::function<void(std::size_t)> recurse = [&](std::size_t index) {
        if (index == problem.candidates.size()) {
            evaluate();
            return;
        }
        const auto& candidate = problem.candidates[index];
        for (core::Duration effort = candidate.effectiveMinimum(); effort <= candidate.maximum;
             effort += candidate.increment) {
            allocation[candidate.id] = effort;
            recurse(index + 1);
        }
    };
    recurse(0);
    return best;
}

} // namespace

TEST(grouped_allocation_differs_from_independent_allocation)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(60);
    problem.candidates.push_back(makeCandidate("weak-acids", 4, "chemistry"));
    problem.candidates.push_back(makeCandidate("titrations", 4, "chemistry"));

    const BenefitFunction independent = [](const AllocationCandidate&, core::Duration effort) {
        return sqrtBenefit(effort);
    };
    const GroupBenefitFunction shared = [](const std::string&, core::Duration total) {
        return sqrtBenefit(total);
    };

    const AllocationResult separate = solveDynamicProgram(problem, independent);
    const AllocationResult grouped = solveGroupedDynamicProgram(problem, independent, shared);

    EXPECT_TRUE(separate.status == core::SolverStatus::ProvenOptimal);
    EXPECT_TRUE(grouped.status == core::SolverStatus::ProvenOptimal);
    EXPECT_TRUE(std::fabs(separate.objectiveValue - grouped.objectiveValue) > 1e-6);
    EXPECT_EQ(grouped.groups.size(), std::size_t{1});
    EXPECT_NEAR(grouped.groups.front().benefit, sqrtBenefit(core::Duration::fromMinutes(60)), 1e-9);
    EXPECT_NEAR(grouped.objectiveValue, grouped.groups.front().benefit, 1e-9);
}

TEST(group_benefit_is_counted_once)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(60);
    problem.candidates.push_back(makeCandidate("a", 4, "shared"));
    problem.candidates.push_back(makeCandidate("b", 4, "shared"));

    const BenefitFunction independent = [](const AllocationCandidate&, core::Duration) { return 5.0; };
    const GroupBenefitFunction shared = [](const std::string&, core::Duration) { return 5.0; };

    const AllocationResult result = solveGroupedDynamicProgram(problem, independent, shared);
    EXPECT_TRUE(result.status == core::SolverStatus::ProvenOptimal);
    EXPECT_NEAR(result.objectiveValue, 5.0, 1e-12);
    EXPECT_EQ(result.groups.size(), std::size_t{1});
    EXPECT_NEAR(result.groups.front().benefit, 5.0, 1e-12);
}

TEST(grouped_exact_solver_matches_brute_force)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(75);
    problem.candidates.push_back(makeCandidate("a", 4, "group"));
    problem.candidates.push_back(makeCandidate("b", 4, "group"));
    problem.candidates.push_back(makeCandidate("c", 4));

    const BenefitFunction independent = tableBenefit({
        {"a", {1.0, 1.0, 1.0, 1.0}},
        {"b", {1.0, 1.0, 1.0, 1.0}},
        {"c", {2.0, 1.0, 0.5, 0.2}},
    });
    const GroupBenefitFunction shared = [](const std::string&, core::Duration total) {
        // Deliberately non-concave: a plateau followed by a jump.
        const double minutes = total.minutes();
        return minutes < 30.0 ? minutes / 30.0 : (minutes < 60.0 ? 1.0 : 4.0);
    };

    const double expected = bruteForce(problem, independent, shared);
    const AllocationResult result = solveGroupedDynamicProgram(problem, independent, shared);
    EXPECT_TRUE(result.status == core::SolverStatus::ProvenOptimal);
    EXPECT_NEAR(result.objectiveValue, expected, 1e-9);

    const AllocationResult greedy = solveGroupedMarginal(problem, independent, shared);
    EXPECT_TRUE(greedy.status == core::SolverStatus::FeasibleHeuristic);
    EXPECT_TRUE(greedy.objectiveValue <= result.objectiveValue + 1e-9);
}

TEST(grouped_mandatory_minimums_that_exceed_the_budget_are_infeasible)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(10);
    problem.candidates.push_back(makeCandidate("a", 4, "group", 15, 15));
    const BenefitFunction independent = [](const AllocationCandidate&, core::Duration) { return 1.0; };
    const GroupBenefitFunction shared = [](const std::string&, core::Duration total) {
        return total.minutes();
    };

    EXPECT_TRUE(solveGroupedDynamicProgram(problem, independent, shared).status == core::SolverStatus::Infeasible);
    EXPECT_TRUE(solveGroupedMarginal(problem, independent, shared).status == core::SolverStatus::Infeasible);
}

TEST(grouped_solver_reports_the_state_limit_honestly)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(600);
    problem.candidates.push_back(makeCandidate("a", 40, "group"));
    problem.candidates.push_back(makeCandidate("b", 40, "group"));
    const BenefitFunction independent = [](const AllocationCandidate&, core::Duration effort) {
        return effort.minutes();
    };
    const GroupBenefitFunction shared = [](const std::string&, core::Duration total) {
        return total.minutes();
    };

    const AllocationResult result = solveGroupedDynamicProgram(problem, independent, shared, 64);
    EXPECT_TRUE(result.status == core::SolverStatus::NoFeasibleWithinLimit);
}

TEST(grouped_solver_is_deterministic)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(90);
    problem.candidates.push_back(makeCandidate("a", 4, "group"));
    problem.candidates.push_back(makeCandidate("b", 4, "group"));
    const BenefitFunction independent = [](const AllocationCandidate&, core::Duration effort) {
        return effort.minutes();
    };
    const GroupBenefitFunction shared = [](const std::string&, core::Duration total) {
        return std::min(10.0, total.minutes() / 10.0);
    };

    const AllocationResult first = solveGroupedDynamicProgram(problem, independent, shared);
    const AllocationResult second = solveGroupedDynamicProgram(problem, independent, shared);
    EXPECT_NEAR(first.objectiveValue, second.objectiveValue, 1e-12);
    for (std::size_t i = 0; i < first.entries.size(); ++i) {
        EXPECT_EQ(first.entries[i].allocated.seconds(), second.entries[i].allocated.seconds());
    }
    EXPECT_TRUE(findEntry(first, "a") != nullptr);
}

TEST(grouped_solvers_delegate_when_no_group_is_declared)
{
    AllocationProblem problem;
    problem.budget = core::Duration::fromMinutes(45);
    problem.candidates.push_back(makeCandidate("a", 3));
    problem.candidates.push_back(makeCandidate("b", 3));
    const BenefitFunction benefit = tableBenefit({{"a", {3.0, 2.0, 1.0}}, {"b", {2.0, 2.0, 1.0}}});
    const GroupBenefitFunction shared = [](const std::string&, core::Duration) { return 0.0; };

    const AllocationResult reference = solveDynamicProgram(problem, benefit);
    const AllocationResult grouped = solveGroupedDynamicProgram(problem, benefit, shared);
    EXPECT_NEAR(grouped.objectiveValue, reference.objectiveValue, 1e-12);
    EXPECT_TRUE(grouped.groups.empty());

    const AllocationResult marginal = solveGroupedMarginal(problem, benefit, shared);
    EXPECT_TRUE(marginal.status == core::SolverStatus::ProvenOptimal);
    EXPECT_NEAR(marginal.objectiveValue, solveMarginal(problem, benefit).objectiveValue, 1e-12);
}
